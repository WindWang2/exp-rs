// dataset_store.cpp — SQLite implementation of the dataset store.
//
// Uses the SQLite C API directly, mirroring ArtifactStore/GovernanceStore
// (headers stay Qt-only, the store keeps one connection guarded by a mutex).
//
// Storage layout (schema version 1):
//   ds_meta(key TEXT PK, value TEXT)
//   datasets(id TEXT PK, name, description, created_ms)
//   dataset_versions(id TEXT PK, dataset_id, parent_version_id, status,
//                    quality_level, note, created_ms, committed_ms,
//                    manifest_json, fingerprint, staged)
//   dataset_lineage(from_kind, from_id, edge_kind, to_kind, to_id, created_ms)
//
// The `staged` column records "manifest validated + fingerprint stamped,
// commit not yet observed". commitVersion clears it in the SAME transaction
// that flips status to committed, so a crash can only leave a staged draft —
// which staleStagedDrafts() reports.
#include <QReadWriteLock>
#include "dataset_store.h"

#include "dataset_fingerprint.h"
#include "dataset_store_impl.h"
#include "runtime/observability/fault_point.h"
#include "runtime/observability/trace.h"

#include <chrono>

#include <QDateTime>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMutex>
#include <QMutexLocker>
#include <QSet>

#include <sqlite3.h>

#include <QUuid>

namespace sicnu::dataset
{

namespace
{

#define DATASET_VERSION_COLS     "id, dataset_id, parent_version_id, status, quality_level, note,"     " created_ms, committed_ms, manifest_json, fingerprint, staged"

#define DATASET_LINEAGE_COLS     "from_kind, from_id, edge_kind, to_kind, to_id"

// The shared statement helper now lives in dataset_store_impl.h.
using Stmt = StoreStmt;

/// Parses one row of DATASET_VERSION_COLS. nullopt on a corrupt row
/// (unparsable vocabulary) — corruption surfaces as "absent", never as a
/// fabricated draft.
std::optional<DatasetVersionRecord> recordFromRow( const Stmt &stmt )
{
    DatasetVersionRecord record;
    record.setVersionId( stmt.text( 0 ) );
    record.setDatasetId( stmt.text( 1 ) );
    record.setParentVersionId( stmt.text( 2 ) );
    const auto status = datasetVersionStatusFromString( stmt.text( 3 ) );
    if ( !status || record.versionId().isEmpty() )
        return std::nullopt;
    record.setStatus( *status );
    const auto quality = datasetQualityLevelFromString( stmt.text( 4 ) );
    if ( !quality )
        return std::nullopt;
    record.setQualityLevel( *quality );
    record.setNote( stmt.text( 5 ) );
    record.setCreatedAtUtc( QDateTime::fromMSecsSinceEpoch( stmt.i64( 6 ) ) );
    record.setCommittedAtUtc( QDateTime::fromMSecsSinceEpoch( stmt.i64( 7 ) ) );
    record.setManifestJson( stmt.text( 8 ) );
    record.setFingerprint( stmt.text( 9 ) );
    return record;
}

/// Rolls back a store transaction when an early return leaves it open.
/// Successful paths dismiss the guard immediately before COMMIT (Impl::commit
/// itself performs rollback-on-commit-failure).
template <typename ImplT>
class StoreTransactionRollback
{
  public:
    explicit StoreTransactionRollback( ImplT *impl )
        : m_impl( impl )
    {
    }
    ~StoreTransactionRollback()
    {
        if ( m_impl )
            m_impl->rollback();
    }
    StoreTransactionRollback( const StoreTransactionRollback & ) = delete;
    StoreTransactionRollback &operator=( const StoreTransactionRollback & ) = delete;
    void dismiss() { m_impl = nullptr; }

  private:
    ImplT *m_impl;
};

} // namespace

DatasetStore::~DatasetStore()
{
    close();
}

bool DatasetStore::open( const QString &dbPath, QString *errorOut )
{
    QWriteLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    close();

    sqlite3 *db = nullptr;
    if ( sqlite3_open_v2( dbPath.toUtf8().constData(), &db,
                          SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr ) != SQLITE_OK )
    {
        if ( errorOut )
            *errorOut = db ? QString::fromUtf8( sqlite3_errmsg( db ) )
                           : QStringLiteral( "cannot open %1" ).arg( dbPath );
        if ( db )
            sqlite3_close_v2( db );
        return false;
    }

    m_impl = new Impl;
    m_impl->db = db;
    m_storePath = dbPath;

    if ( !m_impl->exec( "PRAGMA journal_mode=WAL", errorOut ) ||
         !m_impl->exec( "PRAGMA synchronous=NORMAL", errorOut ) ||
         !m_impl->exec( "PRAGMA busy_timeout=5000", errorOut ) )
    {
        close();
        return false;
    }

    // Schema gate BEFORE DDL (#1390): read-only forward tolerance must not
    // mutate a newer store via CREATE TABLE IF NOT EXISTS / index creation
    // — the same discipline ExperimentStore::open already follows. Only
    // ds_meta (the gate's own carrier) is created up front.
    if ( !m_impl->exec(
             "CREATE TABLE IF NOT EXISTS ds_meta("
             "key TEXT PRIMARY KEY, value TEXT NOT NULL)",
             errorOut ) )
    {
        close();
        return false;
    }
    QString existing;
    bool gateReadFailed = false;
    {
        QMutexLocker lock( &m_impl->mutex );
        Stmt stmt( db, QStringLiteral( "SELECT value FROM ds_meta WHERE key='schema_version'" ) );
        if ( !stmt )
            gateReadFailed = true;
        else if ( stmt.stepRow() )
            existing = stmt.text( 0 );
        else if ( stmt.stepFailed() )
            gateReadFailed = true;
    }
    if ( gateReadFailed )
    {
        // R24-B (#1448/#1457 discipline, applied to the schema gate): a
        // FAILED gate read is not a fresh store. Falling through to the
        // stamp path on an I/O / corruption error let this binary
        // INSERT OR REPLACE a possibly-NEWER schema stamp with its own and
        // then write v1 rows into a layout it does not understand.
        if ( errorOut )
            *errorOut = QStringLiteral( "cannot read the schema gate of %1 — "
                                        "refusing to initialize or stamp the store" )
                            .arg( dbPath );
        close();
        return false;
    }
    if ( !existing.isEmpty() && existing != QLatin1String( kDatasetStoreSchemaVersion ) )
    {
        // Forward tolerance: newer schema → read-only (writes fail). The
        // remaining DDL is SKIPPED — this binary does not understand the
        // newer layout and must not add its own objects to it.
        m_impl->readOnly = true;
        return true;
    }

    // Safe creation: IF NOT EXISTS on every object; an existing schema stamp
    // is never rewritten by open (that would mask a foreign/older store).
    if ( !m_impl->exec(
             "CREATE TABLE IF NOT EXISTS datasets("
             "id TEXT PRIMARY KEY, name TEXT NOT NULL,"
             "description TEXT NOT NULL DEFAULT '',"
             "created_ms INTEGER NOT NULL)",
             errorOut ) ||
         !m_impl->exec(
             "CREATE TABLE IF NOT EXISTS dataset_versions("
             "id TEXT PRIMARY KEY, dataset_id TEXT NOT NULL,"
             "parent_version_id TEXT NOT NULL DEFAULT '',"
             "status TEXT NOT NULL, quality_level TEXT NOT NULL DEFAULT 'unassessed',"
             "note TEXT NOT NULL DEFAULT '',"
             "created_ms INTEGER NOT NULL, committed_ms INTEGER NOT NULL DEFAULT 0,"
             "manifest_json TEXT NOT NULL DEFAULT '',"
             "fingerprint TEXT NOT NULL DEFAULT '',"
             "staged INTEGER NOT NULL DEFAULT 0)",
             errorOut ) ||
         !m_impl->exec(
             "CREATE INDEX IF NOT EXISTS idx_versions_dataset"
             " ON dataset_versions(dataset_id, created_ms)",
             errorOut ) ||
         !m_impl->exec(
             "CREATE TABLE IF NOT EXISTS dataset_lineage(" DATASET_LINEAGE_COLS
             ", created_ms INTEGER NOT NULL,"
             " PRIMARY KEY(from_kind, from_id, edge_kind, to_kind, to_id))",
             errorOut ) ||
         !m_impl->exec(
             "CREATE INDEX IF NOT EXISTS idx_lineage_from"
             " ON dataset_lineage(from_kind, from_id)",
             errorOut ) ||
         !m_impl->exec(
             "CREATE INDEX IF NOT EXISTS idx_lineage_to"
             " ON dataset_lineage(to_kind, to_id)",
             errorOut ) ||
         !m_impl->exec(
             "CREATE TABLE IF NOT EXISTS label_schemas("
             "schema_id TEXT NOT NULL, version INTEGER NOT NULL,"
             "json TEXT NOT NULL, created_ms INTEGER NOT NULL,"
             "PRIMARY KEY(schema_id, version))",
             errorOut ) ||
         !m_impl->exec(
             "CREATE TABLE IF NOT EXISTS samples("
             "dataset_version_id TEXT NOT NULL, sample_id TEXT NOT NULL,"
             "kind TEXT NOT NULL, group_id TEXT NOT NULL DEFAULT '',"
             "time_ms INTEGER NOT NULL DEFAULT 0, weight REAL NOT NULL DEFAULT 1.0,"
             "json TEXT NOT NULL, roword INTEGER NOT NULL,"
             "PRIMARY KEY(dataset_version_id, sample_id))",
             errorOut ) ||
         !m_impl->exec(
             "CREATE INDEX IF NOT EXISTS idx_samples_page"
             " ON samples(dataset_version_id, roword)",
             errorOut ) ||
         !m_impl->exec(
             "CREATE INDEX IF NOT EXISTS idx_samples_group"
             " ON samples(group_id)",
             errorOut ) ||
         !m_impl->exec(
             "CREATE TABLE IF NOT EXISTS annotations("
             "annotation_id TEXT NOT NULL, revision INTEGER NOT NULL,"
             "target_sample_id TEXT NOT NULL, dataset_version_id TEXT NOT NULL,"
             "json TEXT NOT NULL, created_ms INTEGER NOT NULL,"
             "PRIMARY KEY(annotation_id, revision))",
             errorOut ) ||
         !m_impl->exec(
             "CREATE INDEX IF NOT EXISTS idx_annotations_sample"
             " ON annotations(target_sample_id)",
             errorOut ) ||
         !m_impl->exec(
             "CREATE INDEX IF NOT EXISTS idx_annotations_version"
             " ON annotations(dataset_version_id)",
             errorOut ) ||
         !m_impl->exec(
             "CREATE TABLE IF NOT EXISTS split_manifests("
             "manifest_id TEXT NOT NULL, dataset_version_id TEXT NOT NULL,"
             "fingerprint TEXT NOT NULL, json TEXT NOT NULL, created_ms INTEGER NOT NULL,"
             "PRIMARY KEY(manifest_id))",
             errorOut ) ||
         !m_impl->exec(
             "CREATE INDEX IF NOT EXISTS idx_splits_version"
             " ON split_manifests(dataset_version_id)",
             errorOut ) ||
         !m_impl->exec(
             "CREATE TABLE IF NOT EXISTS leakage_reports("
             "split_manifest_id TEXT NOT NULL, report_digest TEXT NOT NULL,"
             "json TEXT NOT NULL, created_ms INTEGER NOT NULL,"
             "PRIMARY KEY(split_manifest_id, report_digest))",
             errorOut ) ||
         !m_impl->exec(
             "CREATE INDEX IF NOT EXISTS idx_leakage_split"
             " ON leakage_reports(split_manifest_id, created_ms)",
             errorOut ) ||
         !m_impl->exec(
             "CREATE TABLE IF NOT EXISTS sample_facets("
             "dataset_version_id TEXT NOT NULL, sample_id TEXT NOT NULL,"
             "facet TEXT NOT NULL, value TEXT NOT NULL,"
             "PRIMARY KEY(dataset_version_id, sample_id, facet, value))",
             errorOut ) ||
         !m_impl->exec(
             "CREATE INDEX IF NOT EXISTS idx_facets_query"
             " ON sample_facets(dataset_version_id, facet, value)",
             errorOut ) ||
         !m_impl->exec(
             "CREATE TABLE IF NOT EXISTS quality_summaries("
             "dataset_version_id TEXT NOT NULL PRIMARY KEY,"
             "sample_count INTEGER NOT NULL, max_roword INTEGER NOT NULL,"
             "json TEXT NOT NULL, updated_ms INTEGER NOT NULL)",
             errorOut ) ||
         !m_impl->exec(
             "CREATE TABLE IF NOT EXISTS version_tags("
             "dataset_id TEXT NOT NULL, tag TEXT NOT NULL,"
             "version_id TEXT NOT NULL, created_ms INTEGER NOT NULL,"
             "PRIMARY KEY(dataset_id, tag))",
             errorOut ) ||
         !m_impl->exec(
             "CREATE INDEX IF NOT EXISTS idx_version_tags_version"
             " ON version_tags(version_id)",
             errorOut ) ||
         !m_impl->exec(
             "CREATE TABLE IF NOT EXISTS qa_reports("
             "id INTEGER PRIMARY KEY AUTOINCREMENT,"
             "dataset_version_id TEXT NOT NULL,"
             "split_manifest_id TEXT NOT NULL DEFAULT '',"
             "overall TEXT NOT NULL DEFAULT 'unknown',"
             "json TEXT NOT NULL, created_ms INTEGER NOT NULL)",
             errorOut ) ||
         !m_impl->exec(
             "CREATE INDEX IF NOT EXISTS idx_qa_reports_version"
             " ON qa_reports(dataset_version_id, id)",
             errorOut ) )
    {
        close();
        return false;
    }

    // Empty stamp on a fresh store (the gate above already returned for a
    // newer foreign stamp).
    if ( existing.isEmpty() )
    {
        if ( !m_impl->exec(
                 QStringLiteral(
                     "INSERT OR REPLACE INTO ds_meta(key,value) VALUES('schema_version','%1')" )
                     .arg( kDatasetStoreSchemaVersion )
                     .toUtf8()
                     .constData(),
                 errorOut ) )
        {
            close();
            return false;
        }
    }
    return true;
}

void DatasetStore::close()
{
    QWriteLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    if ( !m_impl )
        return;
    {
        // Quiesce before closing (#1457): every store operation holds this
        // mutex while touching the connection, so an in-flight query must
        // finish before the handle is closed and the Impl (mutex included)
        // is deleted. close_v2 matches the Artifact/Governance store fix and
        // degrades gracefully instead of leaking on a stale statement.
        QMutexLocker lock( &m_impl->mutex );
        if ( m_impl->db )
            sqlite3_close_v2( m_impl->db );
    }
    delete m_impl;
    m_impl = nullptr;
    m_storePath.clear();
}

bool DatasetStore::isReadOnly() const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    return !m_impl || m_impl->readOnly;
}

QString DatasetStore::schemaVersion() const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    return m_impl ? m_impl->schemaVersion() : QString();
}

bool DatasetStore::checkpointForBackup()
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    if ( !m_impl )
        return false;
    QMutexLocker lock( &m_impl->mutex );
    Stmt stmt( m_impl->db, QStringLiteral( "PRAGMA wal_checkpoint(TRUNCATE)" ) );
    // busy != 0 means the checkpoint did not complete — the file is not yet
    // safely copyable.
    return stmt && stmt.stepRow() && stmt.i64( 0 ) == 0;
}

// --- datasets ----------------------------------------------------------------

sicnu::data::Result<QString> DatasetStore::createDataset( const DatasetId &datasetId,
                                                          const QString &name,
                                                          const QString &description )
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    using Result = sicnu::data::Result<QString>;
    if ( !m_impl )
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_closed" ),
                                           QStringLiteral( "store is not open" ) ) );
    QMutexLocker lock( &m_impl->mutex );
    if ( isReadOnly() )
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_read_only" ),
                                           QStringLiteral( "store is read-only" ) ) );
    if ( datasetId.isNull() || name.isEmpty() )
        return Result::failure( storeDiag( QStringLiteral( "dataset.invalid_argument" ),
                                           QStringLiteral( "dataset id and name are required" ) ) );

    const QString id = datasetId.toString();
    {
        Stmt exists( m_impl->db, QStringLiteral( "SELECT 1 FROM datasets WHERE id=?" ) );
        if ( !exists )
            return Result::failure( storeDiag( QStringLiteral( "dataset.store_query_failed" ),
                                               exists.error( m_impl->db ) ) );
        exists.bind( 1, id );
        if ( exists.stepRow() )
            return Result::failure( storeDiag( QStringLiteral( "dataset.conflict" ),
                                               QStringLiteral( "dataset %1 already exists" ).arg( id ) ) );
    }
    Stmt insert( m_impl->db, QStringLiteral(
        "INSERT INTO datasets(id, name, description, created_ms) VALUES(?,?,?,?)" ) );
    if ( !insert )
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_query_failed" ),
                                           insert.error( m_impl->db ) ) );
    insert.bind( 1, id );
    insert.bind( 2, name );
    insert.bind( 3, description );
    insert.bind( 4, QDateTime::currentMSecsSinceEpoch() );
    if ( !insert.step() )
    {
        // The pre-check SELECT above races a concurrent writer inserting the
        // same id between the check and this INSERT: the PK violation must
        // surface as dataset.conflict (the same diagnostic the losing
        // sequential caller gets), never as an opaque store_write_failed
        // (risk A6; same mapping template as tag_conflict below).
        const int code = sqlite3_errcode( m_impl->db );
        const QString message = insert.error( m_impl->db );
        if ( code == SQLITE_CONSTRAINT )
            return Result::failure( storeDiag(
                QStringLiteral( "dataset.conflict" ),
                QStringLiteral( "dataset %1 already exists" ).arg( id ) ) );
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_write_failed" ),
                                           message ) );
    }
    return Result::success( id );
}

std::optional<QVariantMap> DatasetStore::datasetById( const DatasetId &datasetId ) const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    if ( !m_impl )
        return std::nullopt;
    QMutexLocker lock( &m_impl->mutex );
    Stmt stmt( m_impl->db, QStringLiteral(
        "SELECT id, name, description, created_ms FROM datasets WHERE id=?" ) );
    if ( !stmt )
        return std::nullopt;
    stmt.bind( 1, datasetId.toString() );
    if ( !stmt.stepRow() )
        return std::nullopt;
    QVariantMap row;
    row.insert( QStringLiteral( "id" ), stmt.text( 0 ) );
    row.insert( QStringLiteral( "name" ), stmt.text( 1 ) );
    row.insert( QStringLiteral( "description" ), stmt.text( 2 ) );
    row.insert( QStringLiteral( "created_ms" ), stmt.i64( 3 ) );
    return row;
}

sicnu::data::Result<QPair<qint64, QVector<QVariantMap>>> DatasetStore::listDatasets(
    qint64 offset, qint64 limit ) const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    using Result = sicnu::data::Result<QPair<qint64, QVector<QVariantMap>>>;
    if ( !m_impl )
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_closed" ),
                                           QStringLiteral( "store is not open" ) ) );
    limit = qBound<qint64>( qint64( 1 ), limit, kMaxPageSize );
    offset = qMax<qint64>( 0, offset );

    QMutexLocker lock( &m_impl->mutex );
    qint64 total = 0;
    {
        Stmt count( m_impl->db, QStringLiteral( "SELECT COUNT(*) FROM datasets" ) );
        // A failed count must refuse the listing: total=0 with a partial row
        // set would read as "catalog is empty" to every caller (#1448).
        if ( !count )
            return Result::failure( storeDiag( QStringLiteral( "dataset.store_query_failed" ),
                                               count.error( m_impl->db ) ) );
        if ( !count.stepRow() || count.stepFailed() )
            return Result::failure( storeDiag( QStringLiteral( "dataset.store_query_failed" ),
                                               count.error( m_impl->db ) ) );
        total = count.i64( 0 );
    }
    Stmt stmt( m_impl->db, QStringLiteral(
        "SELECT id, name, description, created_ms FROM datasets ORDER BY name, id"
        " LIMIT ? OFFSET ?" ) );
    if ( !stmt )
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_query_failed" ),
                                           stmt.error( m_impl->db ) ) );
    stmt.bind( 1, limit );
    stmt.bind( 2, offset );
    QVector<QVariantMap> rows;
    while ( stmt.stepRow() )
    {
        QVariantMap row;
        row.insert( QStringLiteral( "id" ), stmt.text( 0 ) );
        row.insert( QStringLiteral( "name" ), stmt.text( 1 ) );
        row.insert( QStringLiteral( "description" ), stmt.text( 2 ) );
        row.insert( QStringLiteral( "created_ms" ), stmt.i64( 3 ) );
        rows.append( row );
    }
    // After the loop, not inside: stepRow() returning ROW means an in-body
    // check never fires — a mid-scan ERROR must fail the listing instead of
    // returning a silently partial catalog page (#1448/#1457).
    if ( stmt.stepFailed() )
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_query_failed" ),
                                           stmt.error( m_impl->db ) ) );
    return Result::success( qMakePair( total, rows ) );
}

qint64 DatasetStore::datasetCount( QString *scanError ) const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    if ( !m_impl )
    {
        noteScanError( scanError, QStringLiteral( "store is not open" ) );
        return 0;
    }
    QMutexLocker lock( &m_impl->mutex );
    Stmt count( m_impl->db, QStringLiteral( "SELECT COUNT(*) FROM datasets" ) );
    if ( count && count.stepRow() )
        return count.i64( 0 );
    // R15-B (B07 tail): 0 is also the "unreadable" answer; report which.
    noteScanError( scanError, count ? count.error( m_impl->db ) : QStringLiteral( "count prepare failed" ) );
    return 0;
}

sicnu::data::Result<void> DatasetStore::deleteDataset( const DatasetId &datasetId )
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    using Result = sicnu::data::Result<void>;
    if ( !m_impl )
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_closed" ),
                                           QStringLiteral( "store is not open" ) ) );
    QMutexLocker lock( &m_impl->mutex );
    if ( isReadOnly() )
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_read_only" ),
                                           QStringLiteral( "store is read-only" ) ) );

    {
        Stmt exists( m_impl->db, QStringLiteral( "SELECT 1 FROM datasets WHERE id=?" ) );
        if ( !exists )
            return Result::failure( storeDiag( QStringLiteral( "dataset.store_query_failed" ),
                                               exists.error( m_impl->db ) ) );
        exists.bind( 1, datasetId.toString() );
        if ( !exists.stepRow() )
            return Result::failure( storeDiag( QStringLiteral( "dataset.not_found" ),
                                               QStringLiteral( "dataset %1 does not exist" )
                                                   .arg( datasetId.toString() ) ) );
    }
    if ( !m_impl->begin( nullptr ) )
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_write_failed" ),
                                           QStringLiteral( "cannot begin transaction" ) ) );
    // A dataset with non-draft versions is never row-deleted: references from
    // runs/lineage outlive the caller's intention. Deprecate instead.
    // The check MUST run inside the write transaction (X-DATA-01-F04):
    // outside it, another connection could promote the last draft in the
    // window between the probe and BEGIN, and the cascade below would then
    // delete a freshly committed version with all its samples and splits.
    {
        Stmt committed( m_impl->db, QStringLiteral(
            "SELECT COUNT(*) FROM dataset_versions WHERE dataset_id=? AND status!='draft'" ) );
        if ( !committed )
        {
            m_impl->rollback();
            return Result::failure( storeDiag( QStringLiteral( "dataset.store_query_failed" ),
                                               committed.error( m_impl->db ) ) );
        }
        committed.bind( 1, datasetId.toString() );
        if ( committed.stepRow() && committed.i64( 0 ) > 0 )
        {
            m_impl->rollback();
            return Result::failure( storeDiag(
                QStringLiteral( "dataset.delete_refused" ),
                QStringLiteral( "dataset %1 has non-draft versions; deprecate instead" )
                    .arg( datasetId.toString() ) ) );
        }
    }

    {
        // Draft rows of this dataset may carry samples/annotations and the
        // later facet/quality/split tables (#1173); a header-only delete would
        // strand them forever (no FKs by design). Cascade order: dependents of
        // split_manifests first, then version-scoped rows, then versions/header.
        const QString versionSub = QStringLiteral(
            " (SELECT id FROM dataset_versions WHERE dataset_id=?)" );
        Stmt leakage( m_impl->db, QStringLiteral(
            "DELETE FROM leakage_reports WHERE split_manifest_id IN"
            " (SELECT manifest_id FROM split_manifests WHERE dataset_version_id IN" )
            + versionSub + QStringLiteral( ")" ) );
        Stmt splits( m_impl->db, QStringLiteral(
            "DELETE FROM split_manifests WHERE dataset_version_id IN" ) + versionSub );
        Stmt facets( m_impl->db, QStringLiteral(
            "DELETE FROM sample_facets WHERE dataset_version_id IN" ) + versionSub );
        Stmt quality( m_impl->db, QStringLiteral(
            "DELETE FROM quality_summaries WHERE dataset_version_id IN" ) + versionSub );
        Stmt samples( m_impl->db, QStringLiteral(
            "DELETE FROM samples WHERE dataset_version_id IN" ) + versionSub );
        Stmt annotations( m_impl->db, QStringLiteral(
            "DELETE FROM annotations WHERE dataset_version_id IN" ) + versionSub );
        Stmt qaReports( m_impl->db, QStringLiteral(
            "DELETE FROM qa_reports WHERE dataset_version_id IN" ) + versionSub );
        Stmt versions( m_impl->db, QStringLiteral(
            "DELETE FROM dataset_versions WHERE dataset_id=?" ) );
        Stmt header( m_impl->db, QStringLiteral( "DELETE FROM datasets WHERE id=?" ) );
        Stmt tags( m_impl->db, QStringLiteral(
            "DELETE FROM version_tags WHERE dataset_id=?" ) );
        // Drop edges whose endpoints are this dataset or one of its versions
        // (same transaction as deleteExperiment's experiment_lineage cleanup).
        // The version subquery must run before those rows are deleted.
        // Edges that touch neither id are left in place.
        Stmt lineage( m_impl->db, QStringLiteral(
            "DELETE FROM dataset_lineage WHERE"
            " (from_kind='dataset' AND from_id=?)"
            " OR (to_kind='dataset' AND to_id=?)"
            " OR (from_kind='dataset_version' AND from_id IN"
            " (SELECT id FROM dataset_versions WHERE dataset_id=?))"
            " OR (to_kind='dataset_version' AND to_id IN"
            " (SELECT id FROM dataset_versions WHERE dataset_id=?))" ) );
        if ( !leakage || !splits || !facets || !quality || !samples || !annotations
             || !versions || !header || !tags || !qaReports || !lineage )
        {
            m_impl->rollback();
            return Result::failure( storeDiag( QStringLiteral( "dataset.store_write_failed" ),
                                               QStringLiteral( "statement prepare failed" ) ) );
        }
        const QString id = datasetId.toString();
        leakage.bind( 1, id );
        splits.bind( 1, id );
        facets.bind( 1, id );
        quality.bind( 1, id );
        samples.bind( 1, id );
        annotations.bind( 1, id );
        versions.bind( 1, id );
        header.bind( 1, id );
        tags.bind( 1, id );
        qaReports.bind( 1, id );
        lineage.bind( 1, id );
        lineage.bind( 2, id );
        lineage.bind( 3, id );
        lineage.bind( 4, id );
        if ( !lineage.step() || !leakage.step() || !splits.step() || !facets.step()
             || !quality.step() || !samples.step() || !annotations.step()
             || !qaReports.step() || !versions.step() || !header.step() || !tags.step() )
        {
            m_impl->rollback();
            return Result::failure( storeDiag( QStringLiteral( "dataset.store_write_failed" ),
                                               header.error( m_impl->db ) ) );
        }
    }
    // #774: the deletion only exists once the transaction commits — returning
    // success with the transaction still open leaked the SQLite write lock
    // and stranded every later writer.
    if ( !m_impl->commit( nullptr ) )
    {
        m_impl->rollback();
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_write_failed" ),
                                           QStringLiteral( "cannot commit dataset deletion" ) ) );
    }
    return Result::success();
}

// --- versions ------------------------------------------------------------------

sicnu::data::Result<DatasetVersionRecord> DatasetStore::createDraftVersion(
    const DatasetManifest &manifest, const QString &note )
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    using Result = sicnu::data::Result<DatasetVersionRecord>;
    if ( !m_impl )
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_closed" ),
                                           QStringLiteral( "store is not open" ) ) );
    QMutexLocker lock( &m_impl->mutex );
    if ( isReadOnly() )
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_read_only" ),
                                           QStringLiteral( "store is read-only" ) ) );

    QString datasetId;
    QString versionId;
    QString parentId;
    if ( !canonicalId( manifest.datasetId(), &datasetId ) ||
         !canonicalId( manifest.versionId(), &versionId ) )
        return Result::failure( storeDiag( QStringLiteral( "dataset.manifest_invalid" ),
                                           QStringLiteral( "manifest requires valid ids" ) ) );
    const bool hasParent = canonicalId( manifest.parentVersionId(), &parentId );

    // Existence, duplicate and lineage validation must observe the same
    // write-serialized state as the INSERT. BEGIN IMMEDIATE is what stops a
    // concurrent deleteDataset/commit on another connection from interleaving
    // between those checks and the row insertion.
    if ( !m_impl->begin( nullptr ) )
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_write_failed" ),
                                           QStringLiteral( "cannot begin transaction" ) ) );
    StoreTransactionRollback transactionRollback( m_impl );

    {
        Stmt exists( m_impl->db, QStringLiteral( "SELECT 1 FROM datasets WHERE id=?" ) );
        if ( !exists )
            return Result::failure( storeDiag( QStringLiteral( "dataset.store_query_failed" ),
                                               exists.error( m_impl->db ) ) );
        exists.bind( 1, datasetId );
        const bool existsRow = exists.stepRow();
        if ( !existsRow && exists.stepFailed() )
            return Result::failure( storeDiag( QStringLiteral( "dataset.store_query_failed" ),
                                               exists.error( m_impl->db ) ) );
        if ( !existsRow )
            return Result::failure( storeDiag( QStringLiteral( "dataset.not_found" ),
                                               QStringLiteral( "dataset %1 does not exist" ).arg( datasetId ) ) );
    }
    {
        Stmt duplicate( m_impl->db, QStringLiteral( "SELECT 1 FROM dataset_versions WHERE id=?" ) );
        if ( !duplicate )
            return Result::failure( storeDiag( QStringLiteral( "dataset.store_query_failed" ),
                                               duplicate.error( m_impl->db ) ) );
        duplicate.bind( 1, versionId );
        const bool duplicateRow = duplicate.stepRow();
        if ( !duplicateRow && duplicate.stepFailed() )
            return Result::failure( storeDiag( QStringLiteral( "dataset.store_query_failed" ),
                                               duplicate.error( m_impl->db ) ) );
        if ( duplicateRow )
            return Result::failure( storeDiag( QStringLiteral( "dataset.conflict" ),
                                               QStringLiteral( "version %1 already exists" ).arg( versionId ) ) );
    }
    if ( hasParent )
    {
        // M1 lineage contract: a dangling or cross-dataset parent link would
        // fork the DAG silently. The parent must exist inside THIS dataset,
        // and its own ancestry must terminate within the depth bound — a
        // loop in a corrupt store is refused at write time, never discovered
        // at query time.
        QString parentDatasetId;
        {
            Stmt parent( m_impl->db, QStringLiteral(
                "SELECT dataset_id FROM dataset_versions WHERE id=?" ) );
            if ( !parent )
                return Result::failure( storeDiag( QStringLiteral( "dataset.store_query_failed" ),
                                                   parent.error( m_impl->db ) ) );
            parent.bind( 1, parentId );
            const bool parentRow = parent.stepRow();
            if ( !parentRow && parent.stepFailed() )
                return Result::failure( storeDiag( QStringLiteral( "dataset.store_query_failed" ),
                                                   parent.error( m_impl->db ) ) );
            if ( !parentRow )
                return Result::failure( storeDiag(
                    QStringLiteral( "dataset.parent_not_found" ),
                    QStringLiteral( "parent version %1 does not exist" ).arg( parentId ) ) );
            parentDatasetId = parent.text( 0 );
        }
        if ( parentDatasetId != datasetId )
            return Result::failure( storeDiag(
                QStringLiteral( "dataset.parent_dataset_mismatch" ),
                QStringLiteral( "parent version %1 belongs to dataset %2, not %3" )
                    .arg( parentId, parentDatasetId, datasetId ) ) );
        QString cursor = parentId;
        QSet<QString> visited;
        while ( !cursor.isEmpty() )
        {
            if ( visited.contains( cursor ) || visited.size() > kMaxVersionLineageDepth )
                return Result::failure( storeDiag(
                    QStringLiteral( "dataset.version_cycle" ),
                    QStringLiteral( "parent lineage of %1 loops or exceeds %2 versions" )
                        .arg( parentId )
                        .arg( kMaxVersionLineageDepth ) ) );
            visited.insert( cursor );
            Stmt up( m_impl->db, QStringLiteral(
                "SELECT parent_version_id FROM dataset_versions WHERE id=?" ) );
            if ( !up )
                return Result::failure( storeDiag( QStringLiteral( "dataset.store_query_failed" ),
                                                   up.error( m_impl->db ) ) );
            up.bind( 1, cursor );
            const bool upRow = up.stepRow();
            if ( !upRow && up.stepFailed() )
                return Result::failure( storeDiag(
                    QStringLiteral( "dataset.store_query_failed" ),
                    QStringLiteral( "reading parent lineage of %1 failed: %2" )
                        .arg( parentId, up.error( m_impl->db ) ) ) );
            cursor = upRow ? up.text( 0 ) : QString();
        }
    }

    DatasetVersionRecord record;
    record.setVersionId( versionId );
    record.setDatasetId( datasetId );
    record.setParentVersionId( hasParent ? parentId : QString() );
    record.setStatus( DatasetVersionStatus::Draft );
    record.setQualityLevel( DatasetQualityLevel::Unassessed );
    record.setCreatedAtUtc( QDateTime::currentDateTimeUtc() );
    record.setNote( note );
    record.setManifestJson( jsonToText( manifest.toJson() ) );

    Stmt insert( m_impl->db, QStringLiteral(
        "INSERT INTO dataset_versions(id, dataset_id, parent_version_id, status,"
        " quality_level, note, created_ms, manifest_json, fingerprint, staged)"
        " VALUES(?,?,?,?,?,?,?,?,?,0)" ) );
    if ( !insert )
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_query_failed" ),
                                           insert.error( m_impl->db ) ) );
    insert.bind( 1, record.versionId() );
    insert.bind( 2, record.datasetId() );
    insert.bind( 3, record.parentVersionId() );
    insert.bind( 4, datasetVersionStatusToString( record.status() ) );
    insert.bind( 5, datasetQualityLevelToString( record.qualityLevel() ) );
    insert.bind( 6, record.note() );
    insert.bind( 7, record.createdAtUtc().toMSecsSinceEpoch() );
    insert.bind( 8, record.manifestJson() );
    insert.bind( 9, QString() );
    if ( !insert.step() )
    {
        // Concurrent draft with the same version id raced past the duplicate
        // pre-check: map the PK violation to dataset.conflict like the
        // sequential path (risk A6).
        const int code = sqlite3_errcode( m_impl->db );
        const QString message = insert.error( m_impl->db );
        if ( ( code & 0xff ) == SQLITE_CONSTRAINT )
            return Result::failure( storeDiag(
                QStringLiteral( "dataset.conflict" ),
                QStringLiteral( "version %1 already exists" ).arg( versionId ) ) );
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_write_failed" ),
                                           message ) );
    }
    if ( insert.changes( m_impl->db ) != 1 )
    {
        return Result::failure( storeDiag(
            QStringLiteral( "dataset.store_write_failed" ),
            QStringLiteral( "inserting draft version %1 did not write exactly one row" )
                .arg( versionId ) ) );
    }
    transactionRollback.dismiss();
    if ( !m_impl->commit( nullptr ) )
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_write_failed" ),
                                           QStringLiteral( "cannot commit draft version" ) ) );
    return Result::success( record );
}

sicnu::data::Result<void> DatasetStore::addSourceAssetsToDraft(
    const DatasetVersionId &versionId, const QVector<SourceAssetRef> &assets )
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    using Result = sicnu::data::Result<void>;
    if ( !m_impl )
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_closed" ),
                                           QStringLiteral( "store is not open" ) ) );
    QMutexLocker lock( &m_impl->mutex );
    if ( isReadOnly() )
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_read_only" ),
                                           QStringLiteral( "store is read-only" ) ) );

    // R24-B (#811 playbook): read-validate-write share one BEGIN IMMEDIATE
    // transaction. The old shape read the row and checked mutability OUTSIDE
    // any transaction and never verified the UPDATE matched a row, so (a) a
    // concurrent commit between check and UPDATE silently matched 0 rows and
    // still returned success (lost update), and (b) a concurrent
    // stageVersion/commitVersion could interleave between the read and the
    // manifest write.
    if ( !m_impl->begin( nullptr ) )
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_write_failed" ),
                                           QStringLiteral( "cannot begin transaction" ) ) );
    std::optional<DatasetVersionRecord> current;
    {
        Stmt stmt( m_impl->db, QStringLiteral(
            "SELECT " DATASET_VERSION_COLS " FROM dataset_versions WHERE id=?" ) );
        if ( !stmt )
        {
            const QString message = stmt.error( m_impl->db );
            m_impl->rollback();
            return Result::failure( storeDiag( QStringLiteral( "dataset.store_query_failed" ),
                                               message ) );
        }
        stmt.bind( 1, versionId.toString() );
        if ( stmt.stepRow() )
            current = recordFromRow( stmt );
        else if ( stmt.stepFailed() )
        {
            // #1703-3: an I/O error is not absence — reporting it as
            // dataset.not_found sent callers hunting identity bugs that
            // were really SQLite failures (same contract as #1448/#1457).
            const QString message = stmt.error( m_impl->db );
            m_impl->rollback();
            return Result::failure( storeDiag( QStringLiteral( "dataset.store_query_failed" ),
                                               QStringLiteral( "reading version %1 failed: %2" )
                                                   .arg( versionId.toString(), message ) ) );
        }
    }
    if ( !current )
    {
        m_impl->rollback();
        return Result::failure( storeDiag( QStringLiteral( "dataset.not_found" ),
                                           QStringLiteral( "version %1 does not exist" )
                                               .arg( versionId.toString() ) ) );
    }
    if ( !current->isMutable() )
    {
        m_impl->rollback();
        return Result::failure( storeDiag( QStringLiteral( "dataset.not_draft" ),
                                           QStringLiteral( "only draft versions can be modified" ) ) );
    }

    const QJsonObject stored = textToJson( current->manifestJson() );
    const auto parsed = DatasetManifest::fromJson( stored );
    if ( !parsed )
    {
        m_impl->rollback();
        return Result::failure( parsed.diagnostics() );
    }

    DatasetManifest manifest = parsed.value();
    bool changed = false;

    for ( const auto &asset : assets )
    {
        if ( asset.assetId.isEmpty() )
            continue;
        bool exists = false;
        for ( const auto &existing : manifest.sourceAssets() )
        {
            if ( existing.assetId == asset.assetId &&
                 existing.revision == asset.revision &&
                 existing.role == asset.role &&
                 existing.bandReferences == asset.bandReferences )
            {
                exists = true;
                break;
            }
        }
        if ( !exists )
        {
            manifest.sourceAssets().append( asset );
            changed = true;
        }
    }

    if ( !changed )
    {
        m_impl->rollback();
        return Result::success();
    }

    const QString updatedJson = jsonToText( manifest.toJson() );
    Stmt update( m_impl->db, QStringLiteral(
        "UPDATE dataset_versions SET manifest_json=?, staged=0 WHERE id=? AND status='draft'" ) );
    if ( !update )
    {
        const QString message = update.error( m_impl->db );
        m_impl->rollback();
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_query_failed" ),
                                           message ) );
    }
    update.bind( 1, updatedJson );
    update.bind( 2, versionId.toString() );
    if ( !update.step() )
    {
        const QString message = update.error( m_impl->db );
        m_impl->rollback();
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_write_failed" ),
                                           message ) );
    }
    if ( update.changes( m_impl->db ) != 1 )
    {
        m_impl->rollback();
        return Result::failure( storeDiag( QStringLiteral( "dataset.conflict" ),
                                           QStringLiteral( "version %1 left draft state during"
                                                           " source-asset update" )
                                               .arg( versionId.toString() ) ) );
    }
    if ( !m_impl->commit( nullptr ) )
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_write_failed" ),
                                           QStringLiteral( "commit failed" ) ) );
    return Result::success();
}

sicnu::data::Result<DatasetVersionRecord> DatasetStore::stageVersion(
    const DatasetVersionId &versionId )
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    using Result = sicnu::data::Result<DatasetVersionRecord>;
    if ( !m_impl )
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_closed" ),
                                           QStringLiteral( "store is not open" ) ) );
    QMutexLocker lock( &m_impl->mutex );
    if ( isReadOnly() )
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_read_only" ),
                                           QStringLiteral( "store is read-only" ) ) );

    // R24-B (#811 playbook): the whole read-validate-stage-write runs inside
    // one BEGIN IMMEDIATE transaction. The old non-transactional shape could
    // overwrite a concurrent draft edit (e.g. addSourceAssetsToDraft) with
    // the stale manifest snapshot read before the race.
    if ( !m_impl->begin( nullptr ) )
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_write_failed" ),
                                           QStringLiteral( "cannot begin transaction" ) ) );
    std::optional<DatasetVersionRecord> current;
    {
        Stmt stmt( m_impl->db, QStringLiteral(
            "SELECT " DATASET_VERSION_COLS " FROM dataset_versions WHERE id=?" ) );
        if ( !stmt )
        {
            const QString message = stmt.error( m_impl->db );
            m_impl->rollback();
            return Result::failure( storeDiag( QStringLiteral( "dataset.store_query_failed" ),
                                               message ) );
        }
        stmt.bind( 1, versionId.toString() );
        if ( stmt.stepRow() )
            current = recordFromRow( stmt );
        else if ( stmt.stepFailed() )
        {
            // #1703-3: an I/O error is not absence — reporting it as
            // dataset.not_found sent callers hunting identity bugs that
            // were really SQLite failures (same contract as #1448/#1457).
            const QString message = stmt.error( m_impl->db );
            m_impl->rollback();
            return Result::failure( storeDiag( QStringLiteral( "dataset.store_query_failed" ),
                                               QStringLiteral( "reading version %1 failed: %2" )
                                                   .arg( versionId.toString(), message ) ) );
        }
    }
    if ( !current )
    {
        m_impl->rollback();
        return Result::failure( storeDiag( QStringLiteral( "dataset.not_found" ),
                                           QStringLiteral( "version %1 does not exist" )
                                               .arg( versionId.toString() ) ) );
    }
    if ( !current->isMutable() )
    {
        m_impl->rollback();
        return Result::failure( storeDiag( QStringLiteral( "dataset.not_draft" ),
                                           QStringLiteral( "only draft versions can be staged" ) ) );
    }

    // Validate via a full parse round-trip: the staged document must load
    // under exactly the reader contract consumers will use.
    const QJsonObject stored = textToJson( current->manifestJson() );
    const auto parsed = DatasetManifest::fromJson( stored );
    if ( !parsed )
    {
        m_impl->rollback();
        return Result::failure( parsed.diagnostics() );
    }

    // Canonical staged document: fingerprint excluded (stamping happens at
    // commit; a staged draft makes no content promise).
    DatasetManifest staged = parsed.value();
    staged.setFingerprint( QString() );
    const QString stagedText = jsonToText( staged.toJson() );

    Stmt update( m_impl->db, QStringLiteral(
        "UPDATE dataset_versions SET manifest_json=?, staged=1"
        " WHERE id=? AND status='draft'" ) );
    if ( !update )
    {
        const QString message = update.error( m_impl->db );
        m_impl->rollback();
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_query_failed" ),
                                           message ) );
    }
    update.bind( 1, stagedText );
    update.bind( 2, current->versionId() );
    if ( !update.step() )
    {
        const QString message = update.error( m_impl->db );
        m_impl->rollback();
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_write_failed" ),
                                           message ) );
    }
    if ( update.changes( m_impl->db ) != 1 )
    {
        m_impl->rollback();
        return Result::failure( storeDiag( QStringLiteral( "dataset.conflict" ),
                                           QStringLiteral( "version left draft state during staging" ) ) );
    }
    if ( !m_impl->commit( nullptr ) )
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_write_failed" ),
                                           QStringLiteral( "commit failed" ) ) );

    auto record = *current;
    record.setManifestJson( stagedText );
    return Result::success( record );
}

sicnu::data::Result<DatasetVersionRecord> DatasetStore::commitVersion(
    const DatasetVersionId &versionId )
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    // Unified-trace adapter (Verification Platform 8.0): the Dataset link of
    // the chain. One record per commit with the version id as the artifact
    // identity. Disabled path = one relaxed atomic load.
    if ( !sicnu::runtime::observability::trace::Trace::enabled() )
        return commitVersionImpl( versionId );
    const auto started = std::chrono::steady_clock::now();
    const auto result = commitVersionImpl( versionId );
    sicnu::runtime::observability::trace::TraceEvent trace;
    trace.event = "dataset_commit";
    trace.phase = "end";
    trace.artifact = versionId.toString().toStdString();
    trace.durationUs = std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now() - started ).count();
    if ( result )
        trace.status = "ok";
    else
        trace.status = "error";
    sicnu::runtime::observability::trace::Trace::publish( trace );
    return result;
}

sicnu::data::Result<DatasetVersionRecord> DatasetStore::commitVersionImpl(
    const DatasetVersionId &versionId )
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    using Result = sicnu::data::Result<DatasetVersionRecord>;
    if ( !m_impl )
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_closed" ),
                                           QStringLiteral( "store is not open" ) ) );
    QMutexLocker lock( &m_impl->mutex );
    if ( isReadOnly() )
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_read_only" ),
                                           QStringLiteral( "store is read-only" ) ) );

    // R24-B (#811 playbook): the whole read-validate-fingerprint-commit runs
    // inside one BEGIN IMMEDIATE transaction. The old shape read the row,
    // checked draft+staged and parsed/canonicalized the manifest BEFORE
    // taking the write lock, so a concurrent addSourceAssetsToDraft on a
    // second connection could commit between that read and this begin():
    // the UPDATE below then matched (status was still 'draft'), froze the
    // STALE manifest (the concurrent asset edit was silently lost) and
    // bypassed the staged gate the edit had reset.
    if ( !m_impl->begin( nullptr ) )
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_write_failed" ),
                                           QStringLiteral( "cannot begin transaction" ) ) );
    std::optional<DatasetVersionRecord> current;
    {
        Stmt stmt( m_impl->db, QStringLiteral(
            "SELECT " DATASET_VERSION_COLS " FROM dataset_versions WHERE id=?" ) );
        if ( !stmt )
        {
            const QString message = stmt.error( m_impl->db );
            m_impl->rollback();
            return Result::failure( storeDiag( QStringLiteral( "dataset.store_query_failed" ),
                                               message ) );
        }
        stmt.bind( 1, versionId.toString() );
        if ( stmt.stepRow() )
            current = recordFromRow( stmt );
        else if ( stmt.stepFailed() )
        {
            // #1703-3: an I/O error is not absence — reporting it as
            // dataset.not_found sent callers hunting identity bugs that
            // were really SQLite failures (same contract as #1448/#1457).
            const QString message = stmt.error( m_impl->db );
            m_impl->rollback();
            return Result::failure( storeDiag( QStringLiteral( "dataset.store_query_failed" ),
                                               QStringLiteral( "reading version %1 failed: %2" )
                                                   .arg( versionId.toString(), message ) ) );
        }
    }
    if ( !current )
    {
        m_impl->rollback();
        return Result::failure( storeDiag( QStringLiteral( "dataset.not_found" ),
                                           QStringLiteral( "version %1 does not exist" )
                                               .arg( versionId.toString() ) ) );
    }
    if ( current->status() != DatasetVersionStatus::Draft )
    {
        m_impl->rollback();
        return Result::failure( storeDiag( QStringLiteral( "dataset.not_draft" ),
                                           QStringLiteral( "only draft versions can be committed" ) ) );
    }
    // Commit REQUIRES a staged draft: staging is where the manifest is
    // validated under exactly the reader contract consumers use. Committing
    // an unstaged (never-validated) document would freeze unreadable content
    // into an immutable version - a fake success.
    {
        Stmt stagedCheck( m_impl->db, QStringLiteral(
            "SELECT 1 FROM dataset_versions WHERE id=? AND staged=1 AND status='draft'" ) );
        if ( !stagedCheck )
        {
            const QString message = stagedCheck.error( m_impl->db );
            m_impl->rollback();
            return Result::failure( storeDiag( QStringLiteral( "dataset.store_query_failed" ),
                                               message ) );
        }
        stagedCheck.bind( 1, current->versionId() );
        if ( !stagedCheck.stepRow() )
        {
            m_impl->rollback();
            return Result::failure( storeDiag(
                QStringLiteral( "dataset.not_staged" ),
                QStringLiteral( "version %1 must be staged (validated) before commit" )
                    .arg( current->versionId() ) ) );
        }
    }

    // Second gate, defense-in-depth: the staged document must still parse
    // under the strict reader (a foreign writer could have touched the row).
    const QJsonObject stagedManifest = textToJson( current->manifestJson() );
    if ( stagedManifest.isEmpty() )
    {
        m_impl->rollback();
        return Result::failure( storeDiag( QStringLiteral( "dataset.manifest_invalid" ),
                                           QStringLiteral( "draft manifest is not staged JSON" ) ) );
    }
    const auto validated = DatasetManifest::fromJson( stagedManifest );
    if ( !validated )
    {
        m_impl->rollback();
        return Result::failure( validated.diagnostics() );
    }

    // Fingerprint covers the CANONICAL re-serialization of the validated
    // manifest (without the fingerprint field): the committed document is
    // byte-identical to what was validated.
    DatasetManifest canonical = validated.value();
    canonical.setFingerprint( QString() );
    const QJsonObject canonicalJson = canonical.toJson();
    const QString canonicalText = jsonToText( canonicalJson );
    const QString fingerprint = makeDatasetFingerprint( canonicalJson ).toHex();
    QJsonObject committedJson = canonicalJson;
    committedJson.insert( QStringLiteral( "fingerprint" ), fingerprint );
    const QString committedText = jsonToText( committedJson );

    {
        Stmt update( m_impl->db, QStringLiteral(
            "UPDATE dataset_versions SET manifest_json=?, fingerprint=?,"
            " status='committed', staged=0, committed_ms=?"
            " WHERE id=? AND status='draft' AND staged=1" ) );
        if ( !update )
        {
            // Capture the sqlite error BEFORE rollback (ROLLBACK resets the
            // connection error string).
            const QString message = update.error( m_impl->db );
            m_impl->rollback();
            return Result::failure( storeDiag( QStringLiteral( "dataset.store_write_failed" ),
                                               message ) );
        }
        update.bind( 1, committedText );
        update.bind( 2, fingerprint );
        update.bind( 3, QDateTime::currentMSecsSinceEpoch() );
        update.bind( 4, current->versionId() );
        if ( !update.step() )
        {
            const QString message = update.error( m_impl->db );
            m_impl->rollback();
            return Result::failure( storeDiag( QStringLiteral( "dataset.store_write_failed" ),
                                               message ) );
        }
        if ( update.changes( m_impl->db ) != 1 )
        {
            m_impl->rollback();
            return Result::failure( storeDiag( QStringLiteral( "dataset.conflict" ),
                                               QStringLiteral( "version left draft state during commit" ) ) );
        }
    }
    if ( SICNU_FAULT_POINT( "dataset_store.commit" ) )
    {
        // Injected commit failure (Verification Platform 8.0 fault matrix,
        // test-only arming): take exactly the real commit-failure branch and
        // roll the transaction back so the store stays consistent.
        m_impl->rollback();
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_write_failed" ),
                                           QStringLiteral( "commit transaction failed" ) ) );
    }
    if ( !m_impl->commit( nullptr ) )
    {
        // A failed COMMIT can leave the transaction active (e.g. SQLITE_BUSY):
        // roll back explicitly so the shared connection never leaks its write
        // lock (same convention as deleteDataset, #774).
        m_impl->rollback();
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_write_failed" ),
                                           QStringLiteral( "commit transaction failed" ) ) );
    }

    auto record = *current;
    record.setStatus( DatasetVersionStatus::Committed );
    record.setCommittedAtUtc( QDateTime::currentDateTimeUtc() );
    record.setManifestJson( committedText );
    record.setFingerprint( fingerprint );
    return Result::success( record );
}

sicnu::data::Result<DatasetVersionRecord> DatasetStore::deprecateVersion(
    const DatasetVersionId &versionId )
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    using Result = sicnu::data::Result<DatasetVersionRecord>;
    if ( !m_impl )
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_closed" ),
                                           QStringLiteral( "store is not open" ) ) );
    QMutexLocker lock( &m_impl->mutex );
    if ( isReadOnly() )
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_read_only" ),
                                           QStringLiteral( "store is read-only" ) ) );

    std::optional<DatasetVersionRecord> current;
    {
        Stmt stmt( m_impl->db, QStringLiteral(
            "SELECT " DATASET_VERSION_COLS " FROM dataset_versions WHERE id=?" ) );
        if ( !stmt )
            return Result::failure( storeDiag( QStringLiteral( "dataset.store_query_failed" ),
                                               stmt.error( m_impl->db ) ) );
        stmt.bind( 1, versionId.toString() );
        if ( stmt.stepRow() )
            current = recordFromRow( stmt );
        else if ( stmt.stepFailed() )
            // #1703-3: an I/O error is not absence — reporting it as
            // dataset.not_found sent callers hunting identity bugs that
            // were really SQLite failures (same contract as #1448/#1457).
            return Result::failure( storeDiag( QStringLiteral( "dataset.store_query_failed" ),
                                               QStringLiteral( "reading version %1 failed: %2" )
                                                   .arg( versionId.toString(), stmt.error( m_impl->db ) ) ) );
    }
    if ( !current )
        return Result::failure( storeDiag( QStringLiteral( "dataset.not_found" ),
                                           QStringLiteral( "version %1 does not exist" )
                                               .arg( versionId.toString() ) ) );
    if ( current->status() != DatasetVersionStatus::Committed )
        return Result::failure( storeDiag( QStringLiteral( "dataset.not_committed" ),
                                           QStringLiteral( "only committed versions can be deprecated" ) ) );

    Stmt update( m_impl->db, QStringLiteral(
        "UPDATE dataset_versions SET status='deprecated' WHERE id=? AND status='committed'" ) );
    if ( !update )
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_query_failed" ),
                                           update.error( m_impl->db ) ) );
    update.bind( 1, current->versionId() );
    if ( !update.step() || update.changes( m_impl->db ) != 1 )
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_write_failed" ),
                                           update.error( m_impl->db ) ) );

    auto record = *current;
    record.setStatus( DatasetVersionStatus::Deprecated );
    return Result::success( record );
}

std::optional<DatasetVersionRecord> DatasetStore::versionById( const DatasetVersionId &versionId ) const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    if ( !m_impl )
        return std::nullopt;
    QMutexLocker lock( &m_impl->mutex );
    Stmt stmt( m_impl->db, QStringLiteral(
        "SELECT " DATASET_VERSION_COLS " FROM dataset_versions WHERE id=?" ) );
    if ( !stmt )
        return std::nullopt;
    stmt.bind( 1, versionId.toString() );
    if ( !stmt.stepRow() )
        return std::nullopt;
    return recordFromRow( stmt );
}

QVector<DatasetVersionRecord> DatasetStore::versionsOfDataset( const DatasetId &datasetId,
    QString *scanError ) const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    QVector<DatasetVersionRecord> records;
    if ( !m_impl )
    {
        noteScanError( scanError, QStringLiteral( "store is not open" ) );
        return records;
    }
    QMutexLocker lock( &m_impl->mutex );
    Stmt stmt( m_impl->db, QStringLiteral(
        "SELECT " DATASET_VERSION_COLS " FROM dataset_versions WHERE dataset_id=?"
        " ORDER BY created_ms, id" ) );
    if ( !stmt )
    {
        noteScanError( scanError, stmt.error( m_impl->db ) );
        return records;
    }
    stmt.bind( 1, datasetId.toString() );
    while ( stmt.stepRow() )
    {
        if ( auto record = recordFromRow( stmt ) )
            records.append( std::move( *record ) );
    }
    // R15-B (B07 tail, #1448/#1457): a scan that ended on an ERROR is not
    // "no more rows" — refuse the partial result instead of returning it.
    if ( stmt.stepFailed() )
    {
        noteScanError( scanError, stmt.error( m_impl->db ) );
        return {};
    }
    return records;
}

std::optional<DatasetVersionRecord> DatasetStore::latestCommittedVersion( const DatasetId &datasetId ) const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    if ( !m_impl )
        return std::nullopt;
    QMutexLocker lock( &m_impl->mutex );
    Stmt stmt( m_impl->db, QStringLiteral(
        "SELECT " DATASET_VERSION_COLS " FROM dataset_versions"
        " WHERE dataset_id=? AND status IN ('committed','deprecated')"
        " ORDER BY committed_ms DESC, id DESC LIMIT 1" ) );
    if ( !stmt )
        return std::nullopt;
    stmt.bind( 1, datasetId.toString() );
    if ( !stmt.stepRow() )
        return std::nullopt;
    return recordFromRow( stmt );
}

QVector<DatasetVersionRecord> DatasetStore::staleStagedDrafts( QString *scanError ) const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    QVector<DatasetVersionRecord> records;
    if ( !m_impl )
    {
        noteScanError( scanError, QStringLiteral( "store is not open" ) );
        return records;
    }
    QMutexLocker lock( &m_impl->mutex );
    Stmt stmt( m_impl->db, QStringLiteral(
        "SELECT " DATASET_VERSION_COLS " FROM dataset_versions"
        " WHERE staged=1 AND status='draft'" ) );
    if ( !stmt )
    {
        noteScanError( scanError, stmt.error( m_impl->db ) );
        return records;
    }
    while ( stmt.stepRow() )
    {
        if ( auto record = recordFromRow( stmt ) )
            records.append( std::move( *record ) );
    }
    // R15-B (B07 tail, #1448/#1457): a scan that ended on an ERROR is not
    // "no more rows" — refuse the partial result instead of returning it.
    if ( stmt.stepFailed() )
    {
        noteScanError( scanError, stmt.error( m_impl->db ) );
        return {};
    }
    return records;
}

QVector<DatasetVersionRecord> DatasetStore::versionChildren( const DatasetVersionId &versionId,
                                                             qint64 limit,
    QString *scanError ) const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    QVector<DatasetVersionRecord> records;
    if ( !m_impl )
    {
        noteScanError( scanError, QStringLiteral( "store is not open" ) );
        return records;
    }
    QMutexLocker lock( &m_impl->mutex );
    Stmt stmt( m_impl->db, QStringLiteral(
        "SELECT " DATASET_VERSION_COLS " FROM dataset_versions WHERE parent_version_id=?"
        " ORDER BY created_ms, id LIMIT ?" ) );
    if ( !stmt )
    {
        noteScanError( scanError, stmt.error( m_impl->db ) );
        return records;
    }
    stmt.bind( 1, versionId.toString() );
    stmt.bind( 2, limit );
    while ( stmt.stepRow() )
    {
        if ( auto record = recordFromRow( stmt ) )
            records.append( std::move( *record ) );
    }
    // R15-B (B07 tail, #1448/#1457): a scan that ended on an ERROR is not
    // "no more rows" — refuse the partial result instead of returning it.
    if ( stmt.stepFailed() )
    {
        noteScanError( scanError, stmt.error( m_impl->db ) );
        return {};
    }
    return records;
}

sicnu::data::Result<QVector<DatasetVersionRecord>> DatasetStore::versionAncestors(
    const DatasetVersionId &versionId, qint64 maxDepth ) const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    using Result = sicnu::data::Result<QVector<DatasetVersionRecord>>;
    if ( !m_impl )
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_closed" ),
                                           QStringLiteral( "store is not open" ) ) );
    if ( maxDepth < 1 )
        return Result::failure( storeDiag( QStringLiteral( "dataset.version_depth_invalid" ),
                                           QStringLiteral( "maxDepth must be >= 1" ) ) );
    QMutexLocker lock( &m_impl->mutex );
    QVector<DatasetVersionRecord> chain;
    QSet<QString> visited;
    QString cursor = versionId.toString();
    while ( !cursor.isEmpty() )
    {
        if ( visited.contains( cursor ) || visited.size() > maxDepth )
            return Result::failure( storeDiag(
                QStringLiteral( "dataset.version_cycle" ),
                QStringLiteral( "lineage of %1 loops or exceeds %2 versions" )
                    .arg( versionId.toString() )
                    .arg( maxDepth ) ) );
        visited.insert( cursor );
        Stmt stmt( m_impl->db, QStringLiteral(
            "SELECT " DATASET_VERSION_COLS " FROM dataset_versions WHERE id=?" ) );
        if ( !stmt )
            return Result::failure( storeDiag( QStringLiteral( "dataset.store_query_failed" ),
                                               stmt.error( m_impl->db ) ) );
        stmt.bind( 1, cursor );
        if ( !stmt.stepRow() )
            return Result::failure( storeDiag(
                QStringLiteral( "dataset.parent_not_found" ),
                chain.isEmpty()
                    ? QStringLiteral( "version %1 does not exist" ).arg( cursor )
                    : QStringLiteral( "ancestor %1 does not exist (dangling parent link)" )
                          .arg( cursor ) ) );
        const auto record = recordFromRow( stmt );
        if ( !record )
            return Result::failure( storeDiag(
                QStringLiteral( "dataset.version_row_corrupt" ),
                QStringLiteral( "version row %1 is corrupt" ).arg( cursor ) ) );
        cursor = record->parentVersionId();
        chain.append( std::move( *record ) );
    }
    return Result::success( chain );
}

sicnu::data::Result<DatasetVersionRecord> DatasetStore::createDerivedVersion(
    const DatasetVersionId &parentId, const QString &note )
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    using Result = sicnu::data::Result<DatasetVersionRecord>;
    // The parent is read first without the write lock: committed (and
    // deprecated) manifests are immutable, so nothing can change between
    // the read and the createDraftVersion transaction below.
    const auto parent = versionById( parentId );
    if ( !parent )
        return Result::failure( storeDiag( QStringLiteral( "dataset.not_found" ),
                                           QStringLiteral( "version %1 does not exist" )
                                               .arg( parentId.toString() ) ) );
    if ( parent->isMutable() )
        return Result::failure( storeDiag(
            QStringLiteral( "dataset.derive_requires_committed" ),
            QStringLiteral( "version %1 is still a draft; commit it before deriving" )
                .arg( parentId.toString() ) ) );

    const auto parsed = DatasetManifest::fromJson( textToJson( parent->manifestJson() ) );
    if ( !parsed )
        return Result::failure( storeDiag(
            QStringLiteral( "dataset.version_row_corrupt" ),
            QStringLiteral( "manifest of %1 does not parse: %2" )
                .arg( parentId.toString(),
                      parsed.diagnostics().isEmpty()
                          ? QStringLiteral( "unknown error" )
                          : parsed.diagnostics().first().message ) ) );

    DatasetManifest derived = parsed.value();
    derived.setVersionId( DatasetVersionId::generate().toString() );
    derived.setParentVersionId( parent->versionId() );
    derived.setFingerprint( QString() ); // stamped by the usual commit path
    derived.setCreatedAtUtc( QDateTime::currentDateTimeUtc() ); // fresh birth, not inherited
    return createDraftVersion( derived, note );
}

// --- version tags (12.0) --------------------------------------------------------

namespace
{

bool validVersionTag( const QString &tag )
{
    if ( tag.isEmpty() || tag != tag.trimmed() || tag.size() > 128 )
        return false;
    for ( const QChar ch : tag )
    {
        if ( ch.unicode() < 0x20 || ch.unicode() == 0x7F )
            return false;
    }
    return true;
}

} // namespace

sicnu::data::Result<void> DatasetStore::addVersionTag( const DatasetId &datasetId,
                                                       const QString &tag,
                                                       const DatasetVersionId &versionId )
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    using Result = sicnu::data::Result<void>;
    if ( !m_impl )
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_closed" ),
                                           QStringLiteral( "store is not open" ) ) );
    if ( !validVersionTag( tag ) )
        return Result::failure( storeDiag( QStringLiteral( "dataset.tag_invalid" ),
                                           QStringLiteral( "tag must be 1..128 chars without "
                                                           "whitespace edges or control chars" ) ) );

    // Committed content is immutable, so the eligibility read does not need
    // the write lock: nothing can demote a committed version between this
    // check and the insert below.
    const auto version = versionById( versionId );
    if ( !version || version->datasetId() != datasetId.toString() )
        return Result::failure( storeDiag(
            QStringLiteral( "dataset.not_found" ),
            QStringLiteral( "version %1 does not exist in dataset %2" )
                .arg( versionId.toString(), datasetId.toString() ) ) );
    if ( version->isMutable() )
        return Result::failure( storeDiag(
            QStringLiteral( "dataset.not_committed" ),
            QStringLiteral( "only committed versions can be tagged" ) ) );

    QMutexLocker lock( &m_impl->mutex );
    if ( isReadOnly() )
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_read_only" ),
                                           QStringLiteral( "store is read-only" ) ) );
    if ( !m_impl->begin( nullptr ) )
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_write_failed" ),
                                           QStringLiteral( "cannot begin transaction" ) ) );
    {
        Stmt insert( m_impl->db, QStringLiteral(
            "INSERT INTO version_tags(dataset_id, tag, version_id, created_ms)"
            " VALUES(?, ?, ?, ?)" ) );
        if ( !insert )
        {
            m_impl->rollback();
            return Result::failure( storeDiag( QStringLiteral( "dataset.store_write_failed" ),
                                               insert.error( m_impl->db ) ) );
        }
        insert.bind( 1, datasetId.toString() );
        insert.bind( 2, tag );
        insert.bind( 3, versionId.toString() );
        insert.bind( 4, QDateTime::currentMSecsSinceEpoch() );
        if ( !insert.step() )
        {
            // Read the error code AND message BEFORE rolling back: a
            // successful rollback resets the connection's error state.
            const int code = sqlite3_errcode( m_impl->db );
            const QString message = insert.error( m_impl->db );
            m_impl->rollback();
            if ( code == SQLITE_CONSTRAINT )
            {
                // UNIQUE(dataset_id, tag): the name is already pinned.
                return Result::failure( storeDiag(
                    QStringLiteral( "dataset.tag_conflict" ),
                    QStringLiteral( "tag %1 is already pinned; remove it first to move it" )
                        .arg( tag ) ) );
            }
            return Result::failure(
                storeDiag( QStringLiteral( "dataset.store_write_failed" ), message ) );
        }
    }
    if ( !m_impl->commit( nullptr ) )
    {
        m_impl->rollback();
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_write_failed" ),
                                           QStringLiteral( "commit transaction failed" ) ) );
    }
    return Result::success();
}

sicnu::data::Result<void> DatasetStore::removeVersionTag( const DatasetId &datasetId,
                                                          const QString &tag )
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    using Result = sicnu::data::Result<void>;
    if ( !m_impl )
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_closed" ),
                                           QStringLiteral( "store is not open" ) ) );
    if ( !validVersionTag( tag ) )
        return Result::failure( storeDiag( QStringLiteral( "dataset.tag_invalid" ),
                                           QStringLiteral( "tag must be 1..128 chars without "
                                                           "whitespace edges or control chars" ) ) );
    QMutexLocker lock( &m_impl->mutex );
    if ( isReadOnly() )
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_read_only" ),
                                           QStringLiteral( "store is read-only" ) ) );
    if ( !m_impl->begin( nullptr ) )
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_write_failed" ),
                                           QStringLiteral( "cannot begin transaction" ) ) );
    {
        Stmt remove( m_impl->db, QStringLiteral(
            "DELETE FROM version_tags WHERE dataset_id=? AND tag=?" ) );
        if ( !remove )
        {
            m_impl->rollback();
            return Result::failure( storeDiag( QStringLiteral( "dataset.store_write_failed" ),
                                               remove.error( m_impl->db ) ) );
        }
        remove.bind( 1, datasetId.toString() );
        remove.bind( 2, tag );
        if ( !remove.step() )
        {
            m_impl->rollback();
            return Result::failure( storeDiag( QStringLiteral( "dataset.store_write_failed" ),
                                               remove.error( m_impl->db ) ) );
        }
        if ( remove.changes( m_impl->db ) != 1 )
        {
            m_impl->rollback();
            return Result::failure( storeDiag( QStringLiteral( "dataset.not_found" ),
                                               QStringLiteral( "tag %1 is not pinned" )
                                                   .arg( tag ) ) );
        }
    }
    if ( !m_impl->commit( nullptr ) )
    {
        m_impl->rollback();
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_write_failed" ),
                                           QStringLiteral( "commit transaction failed" ) ) );
    }
    return Result::success();
}

std::optional<DatasetVersionId> DatasetStore::versionByTag( const DatasetId &datasetId,
                                                            const QString &tag ) const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    if ( !m_impl || !validVersionTag( tag ) )
        return std::nullopt;
    QString versionText;
    {
        QMutexLocker lock( &m_impl->mutex );
        Stmt stmt( m_impl->db, QStringLiteral(
            "SELECT version_id FROM version_tags WHERE dataset_id=? AND tag=?" ) );
        if ( !stmt )
            return std::nullopt;
        stmt.bind( 1, datasetId.toString() );
        stmt.bind( 2, tag );
        if ( !stmt.stepRow() )
            return std::nullopt;
        versionText = stmt.text( 0 );
    }
    const auto versionId = DatasetVersionId::fromString( versionText );
    if ( !versionId )
        return std::nullopt;
    // The pinned version row must still exist; a dangling tag resolves to
    // nothing rather than fabricating an id.
    if ( !versionById( *versionId ) )
        return std::nullopt;
    return versionId;
}

QVector<DatasetStore::VersionTag> DatasetStore::versionTags( const DatasetId &datasetId,
                                                             qint64 limit,
    QString *scanError ) const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    QVector<VersionTag> tags;
    if ( !m_impl )
    {
        noteScanError( scanError, QStringLiteral( "store is not open" ) );
        return tags;
    }
    limit = qBound<qint64>( qint64( 1 ), limit, qint64( 1000 ) );
    QMutexLocker lock( &m_impl->mutex );
    Stmt stmt( m_impl->db, QStringLiteral(
        "SELECT tag, version_id, created_ms FROM version_tags"
        " WHERE dataset_id=? ORDER BY tag ASC LIMIT ?" ) );
    if ( !stmt )
    {
        noteScanError( scanError, stmt.error( m_impl->db ) );
        return tags;
    }
    stmt.bind( 1, datasetId.toString() );
    stmt.bind( 2, limit );
    while ( stmt.stepRow() )
    {
        VersionTag entry;
        entry.tag = stmt.text( 0 );
        const auto versionId = DatasetVersionId::fromString( stmt.text( 1 ) );
        if ( entry.tag.isEmpty() || !versionId )
        {
            noteScanError( scanError, QStringLiteral( "corrupt version_tags row" ) );
            return {}; // corrupt row: refuse to return a partial tag set
        }
        entry.versionId = *versionId;
        entry.createdAtUtc = QDateTime::fromMSecsSinceEpoch( stmt.i64( 2 ) );
        tags.append( entry );
    }
    // R15-B (B07 tail, #1448/#1457): a scan that ended on an ERROR is not
    // "no more rows" — refuse the partial result instead of returning it.
    if ( stmt.stepFailed() )
    {
        noteScanError( scanError, stmt.error( m_impl->db ) );
        return {};
    }
    return tags;
}

// --- lineage -----------------------------------------------------------------

sicnu::data::Result<void> DatasetStore::addLineageEdge( const QString &fromKind,
                                                        const QString &fromId,
                                                        const QString &edgeKind,
                                                        const QString &toKind,
                                                        const QString &toId )
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    using Result = sicnu::data::Result<void>;
    if ( !m_impl )
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_closed" ),
                                           QStringLiteral( "store is not open" ) ) );
    QMutexLocker lock( &m_impl->mutex );
    if ( isReadOnly() )
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_read_only" ),
                                           QStringLiteral( "store is read-only" ) ) );
    if ( fromKind.isEmpty() || fromId.isEmpty() || edgeKind.isEmpty() || toKind.isEmpty() ||
         toId.isEmpty() )
        return Result::failure( storeDiag( QStringLiteral( "dataset.invalid_argument" ),
                                           QStringLiteral( "lineage edges require kind+id on both ends" ) ) );

    Stmt insert( m_impl->db, QStringLiteral(
        "INSERT OR IGNORE INTO dataset_lineage(" DATASET_LINEAGE_COLS ", created_ms)"
        " VALUES(?,?,?,?,?,?)" ) );
    if ( !insert )
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_query_failed" ),
                                           insert.error( m_impl->db ) ) );
    insert.bind( 1, fromKind );
    insert.bind( 2, fromId );
    insert.bind( 3, edgeKind );
    insert.bind( 4, toKind );
    insert.bind( 5, toId );
    insert.bind( 6, QDateTime::currentMSecsSinceEpoch() );
    if ( !insert.step() )
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_write_failed" ),
                                           insert.error( m_impl->db ) ) );
    return Result::success();
}

namespace
{

QVector<DatasetStore::LineageEdge> queryEdgesLocked( sqlite3 *db, const QString &sql,
                                                     const QString &kind, const QString &id,
                                                     qint64 limit, QString *scanError )
{
    QVector<DatasetStore::LineageEdge> edges;
    Stmt stmt( db, sql );
    if ( !stmt )
    {
        noteScanError( scanError, stmt.error( db ) );
        return edges;
    }
    stmt.bind( 1, kind );
    stmt.bind( 2, id );
    stmt.bind( 3, limit );
    while ( stmt.stepRow() )
    {
        DatasetStore::LineageEdge edge;
        edge.fromKind = stmt.text( 0 );
        edge.fromId = stmt.text( 1 );
        edge.edgeKind = stmt.text( 2 );
        edge.toKind = stmt.text( 3 );
        edge.toId = stmt.text( 4 );
        edges.append( edge );
    }
    // R15-B (B07 tail): a mid-scan ERROR must not read as "no more edges".
    if ( stmt.stepFailed() )
    {
        noteScanError( scanError, stmt.error( db ) );
        return {};
    }
    return edges;
}

} // namespace

QVector<DatasetStore::LineageEdge> DatasetStore::outgoingEdges( const QString &kind,
                                                                const QString &id,
                                                                qint64 limit,
                                                                QString *scanError ) const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    if ( !m_impl )
    {
        noteScanError( scanError, QStringLiteral( "store is not open" ) );
        return {};
    }
    QMutexLocker lock( &m_impl->mutex );
    return queryEdgesLocked(
        m_impl->db,
        QStringLiteral(
            "SELECT " DATASET_LINEAGE_COLS " FROM dataset_lineage"
            " WHERE from_kind=? AND from_id=? LIMIT ?" ),
        kind, id, qBound<qint64>( qint64( 1 ), limit, qint64( 10000 ) ), scanError );
}

QVector<DatasetStore::LineageEdge> DatasetStore::incomingEdges( const QString &kind,
                                                                const QString &id,
                                                                qint64 limit,
                                                                QString *scanError ) const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    if ( !m_impl )
    {
        noteScanError( scanError, QStringLiteral( "store is not open" ) );
        return {};
    }
    QMutexLocker lock( &m_impl->mutex );
    return queryEdgesLocked(
        m_impl->db,
        QStringLiteral(
            "SELECT " DATASET_LINEAGE_COLS " FROM dataset_lineage"
            " WHERE to_kind=? AND to_id=? LIMIT ?" ),
        kind, id, qBound<qint64>( qint64( 1 ), limit, qint64( 10000 ) ), scanError );
}

QVector<DatasetStore::LineageEdge> DatasetStore::allLineageEdges( qint64 limit,
    QString *scanError ) const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    if ( !m_impl )
    {
        noteScanError( scanError, QStringLiteral( "store is not open" ) );
        return {};
    }
    QMutexLocker lock( &m_impl->mutex );
    QVector<LineageEdge> edges;
    StoreStmt stmt( m_impl->db, QStringLiteral(
        "SELECT " DATASET_LINEAGE_COLS " FROM dataset_lineage LIMIT ?" ) );
    if ( !stmt )
    {
        noteScanError( scanError, stmt.error( m_impl->db ) );
        return edges;
    }
    stmt.bind( 1, qBound<qint64>( qint64( 1 ), limit, qint64( 1000000 ) ) );
    while ( stmt.stepRow() )
    {
        LineageEdge edge;
        edge.fromKind = stmt.text( 0 );
        edge.fromId = stmt.text( 1 );
        edge.edgeKind = stmt.text( 2 );
        edge.toKind = stmt.text( 3 );
        edge.toId = stmt.text( 4 );
        edges.append( edge );
    }
    // R15-B (B07 tail, #1448/#1457): a scan that ended on an ERROR is not
    // "no more rows" — refuse the partial result instead of returning it.
    if ( stmt.stepFailed() )
    {
        noteScanError( scanError, stmt.error( m_impl->db ) );
        return {};
    }
    return edges;
}

qint64 DatasetStore::versionCount( QString *scanError ) const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    if ( !m_impl )
    {
        noteScanError( scanError, QStringLiteral( "store is not open" ) );
        return 0;
    }
    QMutexLocker lock( &m_impl->mutex );
    Stmt count( m_impl->db, QStringLiteral( "SELECT COUNT(*) FROM dataset_versions" ) );
    if ( count && count.stepRow() )
        return count.i64( 0 );
    // R15-B (B07 tail): 0 is also the "unreadable" answer; report which.
    noteScanError( scanError, count ? count.error( m_impl->db ) : QStringLiteral( "count prepare failed" ) );
    return 0;
}

qint64 DatasetStore::lineageEdgeCount( QString *scanError ) const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    if ( !m_impl )
    {
        noteScanError( scanError, QStringLiteral( "store is not open" ) );
        return 0;
    }
    QMutexLocker lock( &m_impl->mutex );
    Stmt count( m_impl->db, QStringLiteral( "SELECT COUNT(*) FROM dataset_lineage" ) );
    if ( count && count.stepRow() )
        return count.i64( 0 );
    // R15-B (B07 tail): 0 is also the "unreadable" answer; report which.
    noteScanError( scanError, count ? count.error( m_impl->db ) : QStringLiteral( "count prepare failed" ) );
    return 0;
}

} // namespace sicnu::dataset
