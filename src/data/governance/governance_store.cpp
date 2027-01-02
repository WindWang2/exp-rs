// governance_store.cpp — see governance_store.h for the contract.
#include "governance_store.h"
#include "secret_locator_store.h"
#include "workspace_service.h"

#include "data/query_cursor.h"
#include "runtime/observability/fault_point.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QReadWriteLock>

#include <sqlite3.h>

#include <QHash>

#include <algorithm>
#include <atomic>
#include <memory>
#include <mutex>
#include <utility>

namespace sicnu::workspace
{

namespace
{

#define SICNU_GOVERNANCE_SCHEMA_VERSION "1"

/// Cursor payload parts are joined with the QueryCursor field separator, so a
/// free-text sort key (a display name) that contains it would corrupt the
/// framing. Percent-escape the separator (and the escape itself) on the way in
/// and out: an escaped part always round-trips to exactly one field.
QString escapeCursorPart( const QString &part )
{
    QString escaped;
    escaped.reserve( part.size() );
    for ( const QChar ch : part )
    {
        if ( ch == QChar( 0x1f ) )
            escaped += QStringLiteral( "%1F" );
        else if ( ch == QLatin1Char( '%' ) )
            escaped += QStringLiteral( "%25" );
        else
            escaped += ch;
    }
    return escaped;
}

QString unescapeCursorPart( const QString &part )
{
    QString plain;
    plain.reserve( part.size() );
    for ( int i = 0; i < part.size(); ++i )
    {
        if ( part.at( i ) == QLatin1Char( '%' ) && i + 2 < part.size() )
        {
            const QString hex = part.mid( i + 1, 2 );
            bool ok = false;
            const int code = hex.toInt( &ok, 16 );
            if ( ok && code >= 0 && code <= 0xff )
            {
                plain += QChar( code );
                i += 2;
                continue;
            }
        }
        plain += part.at( i );
    }
    return plain;
}

// Column lists kept in one place so SELECTs and UPSERTs never drift.
#define GOV_ASSET_COLS \
    "asset_id, source_key, canonical_source, kind, state, persistence, display_name," \
    " parent_collection_id, acquisition_ms, revision, metadata_json, content_fingerprint," \
    " size_bytes, mtime_ms, verified_ms, format, crs, band_count, band_roles, sensor," \
    " modality, availability, created_ms, updated_ms"

Diagnostic govDiag( QString code, QString message, DiagnosticSeverity severity = DiagnosticSeverity::Error )
{
    return Diagnostic{ std::move( code ), std::move( message ), severity };
}

QString jsonToText( const QJsonObject &object )
{
    return QJsonDocument( object ).toJson( QJsonDocument::Compact );
}

QJsonObject textToJson( const QString &text )
{
    if ( text.isEmpty() )
        return {};
    QJsonParseError error{};
    const QJsonDocument doc = QJsonDocument::fromJson( text.toUtf8(), &error );
    return doc.object();
}

class Stmt
{
  public:
    Stmt( sqlite3 *db, const QString &sql )
        : m_db( db )
    {
        if ( sqlite3_prepare_v2( db, sql.toUtf8().constData(), -1, &m_stmt, nullptr ) != SQLITE_OK )
            m_stmt = nullptr;
    }
    explicit Stmt( sqlite3 *db, const char *sql )
        : m_db( db )
    {
        if ( sqlite3_prepare_v2( db, sql, -1, &m_stmt, nullptr ) != SQLITE_OK )
            m_stmt = nullptr;
    }
    ~Stmt() { if ( m_stmt ) sqlite3_finalize( m_stmt ); }
    Stmt( const Stmt & ) = delete;
    Stmt &operator=( const Stmt & ) = delete;
    explicit operator bool() const { return m_stmt != nullptr; }
    sqlite3_stmt *get() const { return m_stmt; }
    bool step() const
    {
        m_lastRc = sqlite3_step( m_stmt );
        return m_lastRc == SQLITE_DONE;
    }
    bool stepRow() const
    {
        m_lastRc = sqlite3_step( m_stmt );
        return m_lastRc == SQLITE_ROW;
    }
    bool stepFailed() const
    {
        return m_lastRc != SQLITE_ROW && m_lastRc != SQLITE_DONE && m_lastRc != SQLITE_OK;
    }
    int lastRc() const { return m_lastRc; }
    QString error() const
    {
        return m_db ? QString::fromUtf8( sqlite3_errmsg( m_db ) ) : QString();
    }
    void reset()
    {
        sqlite3_reset( m_stmt );
        sqlite3_clear_bindings( m_stmt );
        m_lastRc = SQLITE_OK;
    }
    void bind( int idx, const QString &v ) const
    {
        sqlite3_bind_text( m_stmt, idx, v.toUtf8().constData(), -1, SQLITE_TRANSIENT );
    }
    void bind( int idx, qint64 v ) const { sqlite3_bind_int64( m_stmt, idx, v ); }
    QString text( int col ) const
    {
        const unsigned char *p = sqlite3_column_text( m_stmt, col );
        return p ? QString::fromUtf8( reinterpret_cast<const char *>( p ) ) : QString();
    }
    qint64 i64( int col ) const { return sqlite3_column_int64( m_stmt, col ); }

  private:
    sqlite3 *m_db = nullptr;
    sqlite3_stmt *m_stmt = nullptr;
    mutable int m_lastRc = SQLITE_OK;
};

// Non-owning statement view over the Impl prepare-once cache: same read API
// as Stmt without the per-call prepare/finalize cost.
class StmtView
{
  public:
    explicit StmtView( sqlite3_stmt *stmt, sqlite3 *db = nullptr )
        : m_stmt( stmt ), m_db( db ) {}
    explicit operator bool() const { return m_stmt != nullptr; }
    bool stepRow() const
    {
        m_lastRc = sqlite3_step( m_stmt );
        return m_lastRc == SQLITE_ROW;
    }
    bool stepFailed() const
    {
        return m_lastRc != SQLITE_ROW && m_lastRc != SQLITE_DONE && m_lastRc != SQLITE_OK;
    }
    int lastRc() const { return m_lastRc; }
    QString error() const
    {
        return m_db ? QString::fromUtf8( sqlite3_errmsg( m_db ) ) : QString();
    }
    void reset()
    {
        sqlite3_reset( m_stmt );
        sqlite3_clear_bindings( m_stmt );
        m_lastRc = SQLITE_OK;
    }
    void bind( int idx, const QString &v ) const
    {
        sqlite3_bind_text( m_stmt, idx, v.toUtf8().constData(), -1, SQLITE_TRANSIENT );
    }
    QString text( int col ) const
    {
        const unsigned char *p = sqlite3_column_text( m_stmt, col );
        return p ? QString::fromUtf8( reinterpret_cast<const char *>( p ) ) : QString();
    }
    qint64 i64( int col ) const { return sqlite3_column_int64( m_stmt, col ); }

  private:
    sqlite3_stmt *m_stmt = nullptr;
    sqlite3 *m_db = nullptr;
    mutable int m_lastRc = SQLITE_OK;
};

// Mirrors an entity's header tags into the relational `tags` projection inside
// an open write transaction. The entity reads keep serving their tags_json
// blob, while query()'s tag filter and allTags() read the tags table; without
// this sync an entity upsert left the two views disagreeing (#2165: querying
// a result/run tag always returned an empty page because the rows were never
// written).
bool syncEntityTags( sqlite3 *db, const QString &entityKind, const QString &entityId,
                     const QStringList &tags, QString *errorOut )
{
    Stmt del( db, "DELETE FROM tags WHERE entity_kind=? AND entity_id=?" );
    Stmt ins( db, "INSERT OR IGNORE INTO tags(entity_kind, entity_id, tag) VALUES(?,?,?)" );
    if ( !del || !ins )
    {
        if ( errorOut )
            *errorOut = del ? ins.error() : del.error();
        return false;
    }
    del.bind( 1, entityKind );
    del.bind( 2, entityId );
    if ( !del.step() )
    {
        if ( errorOut )
            *errorOut = del.error();
        return false;
    }
    for ( const QString &tag : tags )
    {
        if ( tag.isEmpty() )
            continue;
        ins.reset();
        ins.bind( 1, entityKind );
        ins.bind( 2, entityId );
        ins.bind( 3, tag );
        if ( !ins.step() )
        {
            if ( errorOut )
                *errorOut = ins.error();
            return false;
        }
    }
    return true;
}

QString likeContains( const QString &raw )
{
    return ( QString( raw )
                 .replace( QLatin1Char( '\\' ), QLatin1String( "\\\\" ) )
                 .replace( QLatin1Char( '%' ), QLatin1String( "\\%" ) )
                 .replace( QLatin1Char( '_' ), QLatin1String( "\\_" ) ) );
}

// Run states that no longer intentionally anchor their outputs; shared by
// orphanResults() and entityCounts() so the two can never drift.
#define GOV_ORPHAN_RUN_STATES "'Failed','Canceled','Interrupted'"

QStringList splitRoles( const QString &joined )
{
    QStringList out;
    for ( const QStringView part : QStringView( joined ).split( u',' ) )
    {
        const QString trimmed = part.trimmed().toString();
        if ( !trimmed.isEmpty() )
            out.append( trimmed );
    }
    return out;
}

// Entity tags are free text, so comma-joining is not a lossless encoding.
// New rows store a JSON array in tags_json; legacy comma-joined rows are
// still decoded with the old best-effort splitter for compatibility.
QString tagsToText( const QStringList &tags )
{
    QJsonArray array;
    for ( const QString &tag : tags )
    {
        if ( !tag.isEmpty() )
            array.append( tag );
    }
    return QJsonDocument( array ).toJson( QJsonDocument::Compact );
}

QStringList tagsFromText( const QString &text )
{
    if ( text.isEmpty() )
        return {};
    QJsonParseError error{};
    const QJsonDocument doc = QJsonDocument::fromJson( text.toUtf8(), &error );
    if ( error.error == QJsonParseError::NoError && doc.isArray() )
    {
        QStringList out;
        const QJsonArray array = doc.array();
        for ( const QJsonValue &value : array )
        {
            const QString tag = value.toString();
            if ( !tag.isEmpty() )
                out.append( tag );
        }
        return out;
    }
    return splitRoles( text );
}

} // namespace

struct GovernanceStore::Impl
{
    sqlite3 *db = nullptr;
    // Recursive so a document restore can hold the connection lock while the
    // clear and each upsert lock it again on the same thread (UI3-01-F02).
    mutable std::recursive_mutex mutex;
    // 0 = no write transaction. 1 = the outer BEGIN IMMEDIATE. Deeper levels
    // are SAVEPOINTs joined into that outer transaction. Mutable: FULL,
    // IOERR, NOMEM, BUSY, and INTERRUPT make SQLite roll the transaction
    // back itself, and a const exec has to drop a depth SQLite already closed.
    mutable int txnDepth = 0;
    QString schemaVersion;
    bool readOnly = false;
    // R15-B (TSan): written under Impl::mutex by every reader, read by
    // stepFailed() without it — atomic so the store-level flag is race-free.
    mutable std::atomic<bool> stepFailed{ false };
    // Text of the last failing sqlite call (empty when nothing failed); lets
    // writers build actionable diagnostics instead of opaque failures.
    mutable QString lastError;

    // R15-B (B07 tail, #1448/#1457, PR #1481 Thread #14): a scan loop that
    // ended on an ERROR (CORRUPT/IOERR/BUSY) is not "no more rows". Raises the
    // store's stepFailed() flag (reset at the start of each public read) so a
    // caller can tell a complete answer from a silently partial one.
    template <typename S>
    void noteScan( const S &stmt, const char *where ) const
    {
        if ( !stmt.stepFailed() )
            return;
        stepFailed = true;
        lastError = stmt.error();
        qWarning( "governance_store.scan_failed(%s): %s", where, qUtf8Printable( lastError ) );
    }

    void notePrepareFailed( const char *where ) const
    {
        stepFailed = true;
        lastError = QString::fromUtf8( sqlite3_errmsg( db ) );
        qWarning( "governance_store.prepare_failed(%s): %s", where, qUtf8Printable( lastError ) );
    }

    // SQLite returns to autocommit on its own after FULL/IOERR/NOMEM/BUSY/
    // INTERRUPT. A stale txnDepth would make the next beginWrite emit
    // SAVEPOINT, and RELEASE would then commit. Non-zero get_autocommit
    // means no transaction is open.
    void closeTxnDepthIfAutocommit() const
    {
        if ( db && sqlite3_get_autocommit( db ) != 0 )
            txnDepth = 0;
    }

    bool exec( const char *sql ) const
    {
        char *err = nullptr;
        if ( sqlite3_exec( db, sql, nullptr, nullptr, &err ) != SQLITE_OK )
        {
            lastError = err ? QString::fromUtf8( err ) : QStringLiteral( "unknown sqlite error" );
            sqlite3_free( err );
            closeTxnDepthIfAutocommit();
            return false;
        }
        lastError.clear();
        return true;
    }

    bool exec( const QString &sql ) const { return exec( sql.toUtf8().constData() ); }

    // Checked COMMIT (issue #758-1): a failed commit used to be discarded,
    // leaving the connection inside an open transaction — every later
    // BEGIN IMMEDIATE then failed with "cannot start a transaction within a
    // transaction", cascading through the whole session. A failed commit now
    // rolls back and reports failure.
    bool commit() const
    {
        if ( !SICNU_FAULT_POINT( "governance_store.commit" ) && exec( "COMMIT" ) )
            return true;
        exec( "ROLLBACK" );
        closeTxnDepthIfAutocommit();
        return false;
    }

    // Join an outer write transaction when one is already open on this
    // connection. A lone writer still gets its own BEGIN IMMEDIATE / COMMIT.
    bool beginWrite()
    {
        closeTxnDepthIfAutocommit();
        if ( txnDepth > 0 )
        {
            const QByteArray sql = "SAVEPOINT gov_" + QByteArray::number( txnDepth );
            if ( !exec( sql.constData() ) )
                return false;
            ++txnDepth;
            return true;
        }
        if ( !exec( "BEGIN IMMEDIATE" ) )
            return false;
        txnDepth = 1;
        return true;
    }

    bool commitWrite()
    {
        // RELEASE with no open transaction commits the next implicit one.
        closeTxnDepthIfAutocommit();
        if ( txnDepth <= 0 )
            return false;
        if ( txnDepth == 1 )
        {
            txnDepth = 0;
            return commit();
        }
        const QByteArray sql = "RELEASE gov_" + QByteArray::number( txnDepth - 1 );
        if ( !exec( sql.constData() ) )
        {
            rollbackWrite();
            return false;
        }
        --txnDepth;
        return true;
    }

    void rollbackWrite()
    {
        closeTxnDepthIfAutocommit();
        if ( txnDepth <= 0 )
            return;
        if ( txnDepth == 1 )
        {
            txnDepth = 0;
            exec( "ROLLBACK" );
            closeTxnDepthIfAutocommit();
            return;
        }
        const QByteArray to = "ROLLBACK TO gov_" + QByteArray::number( txnDepth - 1 );
        const QByteArray rel = "RELEASE gov_" + QByteArray::number( txnDepth - 1 );
        exec( to.constData() );
        exec( rel.constData() );
        // An auto-rollback inside either exec already zeroed the depth.
        // Do not decrement that into a fake nested transaction.
        if ( txnDepth <= 0 )
            return;
        --txnDepth;
    }

    // Prepare-once statement cache for the per-row sub-SELECTs in the read
    // hot paths (issue #758-4: a 100k mirror used to pay ~2-3 prepares per
    // row). Reused strictly under the connection mutex; reset + clear
    // bindings before every use.
    sqlite3_stmt *cached( const char *sql ) const
    {
        const auto it = stmtCache.constFind( QLatin1String( sql ) );
        if ( it != stmtCache.constEnd() )
        {
            sqlite3_reset( it.value() );
            sqlite3_clear_bindings( it.value() );
            return it.value();
        }
        sqlite3_stmt *stmt = nullptr;
        if ( sqlite3_prepare_v2( db, sql, -1, &stmt, nullptr ) != SQLITE_OK )
            return nullptr;
        stmtCache.insert( QLatin1String( sql ), stmt );
        return stmt;
    }

    mutable QHash<QString, sqlite3_stmt *> stmtCache;

    bool createSchema()
    {
        exec( "PRAGMA journal_mode=WAL" );
        exec( "PRAGMA synchronous=NORMAL" );
        exec( "PRAGMA busy_timeout=5000" );

        const char *schema =
            "BEGIN;"
            "CREATE TABLE IF NOT EXISTS gov_meta("
            "  key TEXT PRIMARY KEY, value TEXT NOT NULL);"
            // Asset mirror + governance enrichment.
            "CREATE TABLE IF NOT EXISTS assets("
            "  asset_id TEXT PRIMARY KEY,"
            "  source_key TEXT NOT NULL DEFAULT '',"
            "  canonical_source TEXT NOT NULL DEFAULT '',"
            "  kind TEXT NOT NULL DEFAULT '',"
            "  state TEXT NOT NULL DEFAULT '',"
            "  persistence TEXT NOT NULL DEFAULT '',"
            "  display_name TEXT NOT NULL DEFAULT '',"
            "  parent_collection_id TEXT NOT NULL DEFAULT '',"
            "  acquisition_ms INTEGER NOT NULL DEFAULT 0,"
            "  revision INTEGER NOT NULL DEFAULT 1,"
            "  metadata_json TEXT NOT NULL DEFAULT '',"
            "  content_fingerprint TEXT NOT NULL DEFAULT '',"
            "  size_bytes INTEGER NOT NULL DEFAULT -1,"
            "  mtime_ms INTEGER NOT NULL DEFAULT 0,"
            "  verified_ms INTEGER NOT NULL DEFAULT 0,"
            "  format TEXT NOT NULL DEFAULT '',"
            "  crs TEXT NOT NULL DEFAULT '',"
            "  band_count INTEGER NOT NULL DEFAULT -1,"
            "  band_roles TEXT NOT NULL DEFAULT '',"
            "  sensor TEXT NOT NULL DEFAULT '',"
            "  modality TEXT NOT NULL DEFAULT '',"
            "  availability TEXT NOT NULL DEFAULT 'unverified',"
            "  created_ms INTEGER NOT NULL DEFAULT 0,"
            "  updated_ms INTEGER NOT NULL DEFAULT 0);"
            "CREATE INDEX IF NOT EXISTS idx_gov_assets_kind_state ON assets(kind, state);"
            "CREATE INDEX IF NOT EXISTS idx_gov_assets_sensor ON assets(sensor);"
            "CREATE INDEX IF NOT EXISTS idx_gov_assets_modality ON assets(modality);"
            "CREATE INDEX IF NOT EXISTS idx_gov_assets_acquisition ON assets(acquisition_ms);"
            "CREATE INDEX IF NOT EXISTS idx_gov_assets_crs ON assets(crs);"
            "CREATE INDEX IF NOT EXISTS idx_gov_assets_source ON assets(canonical_source);"
            "CREATE INDEX IF NOT EXISTS idx_gov_assets_fingerprint ON assets(content_fingerprint);"
            // Sort-support indexes (Data Scale 13.0): every query() ORDER BY
            // variant is (sort key, primary key) so the paged SELECT is
            // index-driven (no sorter, no full-table scan) and the keyset seek
            // of the cursor continuation is an index range scan instead of an
            // OFFSET walk. Additive IF NOT EXISTS: existing stores gain them on
            // open; the logical schema is unchanged, so schema_version stays.
            "CREATE INDEX IF NOT EXISTS idx_gov_assets_updated ON assets(updated_ms, asset_id);"
            "CREATE INDEX IF NOT EXISTS idx_gov_assets_name ON assets(display_name COLLATE NOCASE, asset_id);"
            "CREATE INDEX IF NOT EXISTS idx_gov_assets_acq ON assets(acquisition_ms, asset_id);"
            "CREATE TABLE IF NOT EXISTS aliases("
            "  path TEXT PRIMARY KEY,"
            "  asset_id TEXT NOT NULL);"
            "CREATE INDEX IF NOT EXISTS idx_gov_aliases_asset ON aliases(asset_id);"
            // Tags for ANY governed entity kind.
            "CREATE TABLE IF NOT EXISTS tags("
            "  entity_kind TEXT NOT NULL,"
            "  entity_id TEXT NOT NULL,"
            "  tag TEXT NOT NULL,"
            "  PRIMARY KEY(entity_kind, entity_id, tag));"
            "CREATE INDEX IF NOT EXISTS idx_gov_tags_tag ON tags(tag);"
            // Datasets (user/domain datasets; collections stay in DataManager).
            "CREATE TABLE IF NOT EXISTS datasets("
            "  dataset_id TEXT PRIMARY KEY,"
            "  kind TEXT NOT NULL DEFAULT 'group',"
            "  name TEXT NOT NULL DEFAULT '',"
            "  revision INTEGER NOT NULL DEFAULT 1,"
            "  status TEXT NOT NULL DEFAULT '',"
            "  metadata_json TEXT NOT NULL DEFAULT '',"
            "  created_ms INTEGER NOT NULL DEFAULT 0,"
            "  updated_ms INTEGER NOT NULL DEFAULT 0);"
            "CREATE INDEX IF NOT EXISTS idx_gov_datasets_updated ON datasets(updated_ms, dataset_id);"
            "CREATE TABLE IF NOT EXISTS dataset_members("
            "  dataset_id TEXT NOT NULL,"
            "  asset_id TEXT NOT NULL,"
            "  position INTEGER NOT NULL DEFAULT 0,"
            "  PRIMARY KEY(dataset_id, asset_id));"
            "CREATE INDEX IF NOT EXISTS idx_members_asset ON dataset_members(asset_id);"
            // Results + lifecycle.
            "CREATE TABLE IF NOT EXISTS results("
            "  result_id TEXT PRIMARY KEY,"
            "  semantic_type TEXT NOT NULL DEFAULT 'other',"
            "  name TEXT NOT NULL DEFAULT '',"
            "  status TEXT NOT NULL DEFAULT 'draft',"
            "  revision INTEGER NOT NULL DEFAULT 1,"
            "  producer_json TEXT NOT NULL DEFAULT '',"
            "  run_id TEXT NOT NULL DEFAULT '',"
            "  metrics_json TEXT NOT NULL DEFAULT '',"
            "  quality_json TEXT NOT NULL DEFAULT '',"
            "  metadata_json TEXT NOT NULL DEFAULT '',"
            "  tags_json TEXT NOT NULL DEFAULT '',"
            "  superseded_by TEXT NOT NULL DEFAULT '',"
            "  validation_notes TEXT NOT NULL DEFAULT '',"
            "  created_ms INTEGER NOT NULL DEFAULT 0,"
            "  updated_ms INTEGER NOT NULL DEFAULT 0);"
            "CREATE INDEX IF NOT EXISTS idx_gov_results_status ON results(status);"
            "CREATE INDEX IF NOT EXISTS idx_gov_results_semantic ON results(semantic_type);"
            "CREATE INDEX IF NOT EXISTS idx_gov_results_run ON results(run_id);"
            "CREATE INDEX IF NOT EXISTS idx_gov_results_updated ON results(updated_ms, result_id);"
            "CREATE TABLE IF NOT EXISTS result_inputs("
            "  result_id TEXT NOT NULL,"
            "  asset_id TEXT NOT NULL,"
            "  revision INTEGER NOT NULL DEFAULT 0,"
            "  role TEXT NOT NULL DEFAULT 'input',"
            "  PRIMARY KEY(result_id, asset_id, role));"
            "CREATE INDEX IF NOT EXISTS idx_gov_result_inputs_asset ON result_inputs(asset_id);"
            "CREATE TABLE IF NOT EXISTS result_artifacts("
            "  result_id TEXT NOT NULL,"
            "  path TEXT NOT NULL,"
            "  role TEXT NOT NULL DEFAULT 'primary',"
            "  digest TEXT NOT NULL DEFAULT '',"
            "  size_bytes INTEGER NOT NULL DEFAULT -1,"
            "  PRIMARY KEY(result_id, path, role));"
            // Run index (mirror of workflow checkpoints for queryability).
            "CREATE TABLE IF NOT EXISTS runs("
            "  run_id TEXT PRIMARY KEY,"
            "  workflow_id TEXT NOT NULL DEFAULT '',"
            "  state TEXT NOT NULL DEFAULT '',"
            "  name TEXT NOT NULL DEFAULT '',"
            "  started_ms INTEGER NOT NULL DEFAULT 0,"
            "  finished_ms INTEGER NOT NULL DEFAULT 0,"
            "  definition_json TEXT NOT NULL DEFAULT '',"
            "  summary_json TEXT NOT NULL DEFAULT '',"
            "  metadata_json TEXT NOT NULL DEFAULT '',"
            "  tags_json TEXT NOT NULL DEFAULT '',"
            "  updated_ms INTEGER NOT NULL DEFAULT 0);"
            "CREATE INDEX IF NOT EXISTS idx_gov_runs_workflow ON runs(workflow_id);"
            "CREATE INDEX IF NOT EXISTS idx_gov_runs_updated ON runs(updated_ms, run_id);"
            "CREATE TABLE IF NOT EXISTS run_outputs("
            "  run_id TEXT NOT NULL,"
            "  asset_id TEXT NOT NULL,"
            "  PRIMARY KEY(run_id, asset_id));"
            "CREATE INDEX IF NOT EXISTS idx_run_outputs_asset ON run_outputs(asset_id);"
            // Experiments.
            "CREATE TABLE IF NOT EXISTS experiments("
            "  experiment_id TEXT PRIMARY KEY,"
            "  name TEXT NOT NULL DEFAULT '',"
            "  objective TEXT NOT NULL DEFAULT '',"
            "  metadata_json TEXT NOT NULL DEFAULT '',"
            "  tags_json TEXT NOT NULL DEFAULT '',"
            "  created_ms INTEGER NOT NULL DEFAULT 0,"
            "  updated_ms INTEGER NOT NULL DEFAULT 0);"
            "CREATE TABLE IF NOT EXISTS experiment_variants("
            "  experiment_id TEXT NOT NULL,"
            "  variant_key TEXT NOT NULL,"
            "  variant_json TEXT NOT NULL DEFAULT '',"
            "  PRIMARY KEY(experiment_id, variant_key));"
            "CREATE TABLE IF NOT EXISTS experiment_runs("
            "  experiment_id TEXT NOT NULL,"
            "  run_id TEXT NOT NULL,"
            "  PRIMARY KEY(experiment_id, run_id));"
            // Queryable lineage graph.
            "CREATE TABLE IF NOT EXISTS lineage_edges("
            "  output_asset_id TEXT NOT NULL,"
            "  input_asset_id TEXT NOT NULL,"
            "  input_revision INTEGER NOT NULL DEFAULT 0,"
            "  operator_id TEXT NOT NULL DEFAULT '',"
            "  run_id TEXT NOT NULL DEFAULT '',"
            "  step_id TEXT NOT NULL DEFAULT '',"
            "  fingerprint TEXT NOT NULL DEFAULT '',"
            "  PRIMARY KEY(output_asset_id, input_asset_id, operator_id, run_id, step_id));"
            "CREATE INDEX IF NOT EXISTS idx_gov_lineage_input ON lineage_edges(input_asset_id);"
            // Smart collections (dynamic predicates, no copied membership).
            "CREATE TABLE IF NOT EXISTS smart_collections("
            "  collection_id TEXT PRIMARY KEY,"
            "  name TEXT NOT NULL DEFAULT '',"
            "  predicate_json TEXT NOT NULL DEFAULT '[]',"
            "  metadata_json TEXT NOT NULL DEFAULT '',"
            "  created_ms INTEGER NOT NULL DEFAULT 0,"
            "  updated_ms INTEGER NOT NULL DEFAULT 0);"
            // Exports and relocation mappings.
            "CREATE TABLE IF NOT EXISTS exports("
            "  export_id TEXT PRIMARY KEY,"
            "  kind TEXT NOT NULL DEFAULT '',"
            "  target TEXT NOT NULL DEFAULT '',"
            "  result_id TEXT NOT NULL DEFAULT '',"
            "  name TEXT NOT NULL DEFAULT '',"
            "  metadata_json TEXT NOT NULL DEFAULT '',"
            "  created_ms INTEGER NOT NULL DEFAULT 0,"
            "  updated_ms INTEGER NOT NULL DEFAULT 0);"
            "CREATE TABLE IF NOT EXISTS path_mappings("
            "  kind TEXT NOT NULL,"
            "  from_path TEXT NOT NULL,"
            "  to_path TEXT NOT NULL,"
            "  PRIMARY KEY(kind, from_path));"
            // Audit log (append-only).
            "CREATE TABLE IF NOT EXISTS audit_log("
            "  seq INTEGER PRIMARY KEY AUTOINCREMENT,"
            "  ts_ms INTEGER NOT NULL,"
            "  actor TEXT NOT NULL DEFAULT '',"
            "  action TEXT NOT NULL DEFAULT '',"
            "  entity_kind TEXT NOT NULL DEFAULT '',"
            "  entity_id TEXT NOT NULL DEFAULT '',"
            "  detail_json TEXT NOT NULL DEFAULT '');"
            "CREATE INDEX IF NOT EXISTS idx_gov_audit_entity ON audit_log(entity_kind, entity_id);"
            // RIO-11 (#1803): gov_audit was a trigger-fed byte-for-byte
            // duplicate of audit_log (double write, double growth). The
            // single audit authority is audit_log; legacy duplicates are
            // migrated away right after the schema runs (below).
            "INSERT OR REPLACE INTO gov_meta(key,value) VALUES('schema_version','"
            SICNU_GOVERNANCE_SCHEMA_VERSION "');"
            "COMMIT;";
        if ( !exec( schema ) )
            return false;

        // RIO-11 (#1803): retire the legacy duplicate-copy trigger/table and
        // bound the audit log. audit_log is the superset (gov_audit was
        // trigger-fed FROM it), so dropping gov_audit loses nothing.
        if ( !exec( "DROP TRIGGER IF EXISTS trg_audit_log_gov_audit;"
                    "DROP TABLE IF EXISTS gov_audit;" ) )
            return false;
        // Bounded retention: keep the newest 100000 entries. A log that
        // never rolls over is an unbounded file the governance store
        // rewrites on every open.
        if ( !exec( "DELETE FROM audit_log WHERE seq <= "
                    "(SELECT COALESCE(MAX(seq),0) FROM audit_log) - 100000;" ) )
            return false;
        return true;
    }

    // --- readers ------------------------------------------------------------
    GovernedAsset readAsset( const Stmt &s ) const
    {
        GovernedAsset a;
        a.assetId = s.text( 0 );
        a.sourceKey = s.text( 1 );
        // Reverse the persistence-time redaction (#2849): rows holding a
        // sicnu-ref marker resolve back to the real locator through the
        // secure store. Consumers never see the redacted form in memory.
        {
            const QString persisted = s.text( 2 );
            const QString resolved = sicnu::data::secretlocator::resolveLocator( persisted );
            // Keep the in-memory pair consistent: when the canonical locator
            // resolves, the sourceKey's redacted suffix resolves with it, so
            // consumers comparing providerKey|canonicalSource never mismatch.
            if ( resolved != persisted && a.sourceKey.endsWith( persisted ) )
            {
                a.sourceKey.chop( persisted.size() );
                a.sourceKey += resolved;
            }
            a.canonicalSource = resolved;
        }
        a.kind = s.text( 3 );
        a.state = s.text( 4 );
        a.persistence = s.text( 5 );
        a.displayName = s.text( 6 );
        a.parentCollectionId = s.text( 7 );
        a.acquisitionMs = s.i64( 8 );
        a.revision = static_cast<quint64>( s.i64( 9 ) );
        a.metadata = textToJson( s.text( 10 ) );
        a.contentFingerprint = s.text( 11 );
        a.sizeBytes = s.i64( 12 );
        a.mtimeMs = s.i64( 13 );
        a.verifiedMs = s.i64( 14 );
        a.format = s.text( 15 );
        a.crs = s.text( 16 );
        a.bandCount = s.i64( 17 );
        a.bandRoles = s.text( 18 );
        a.sensor = s.text( 19 );
        a.modality = s.text( 20 );
        a.availability = s.text( 21 );
        {
            StmtView al( cached( "SELECT path FROM aliases WHERE asset_id=?" ), db );
            if ( al )
            {
                al.bind( 1, a.assetId );
                while ( al.stepRow() )
                    a.aliases.append( al.text( 0 ) );
                if ( al.stepFailed() )
                    stepFailed = true;
            }
            else
                notePrepareFailed( "readAsset.aliases" );
            StmtView tg( cached( "SELECT tag FROM tags WHERE entity_kind='asset' AND entity_id=?" ), db );
            if ( tg )
            {
                tg.bind( 1, a.assetId );
                while ( tg.stepRow() )
                    a.tags.append( tg.text( 0 ) );
                if ( tg.stepFailed() )
                    stepFailed = true;
            }
            else
                notePrepareFailed( "readAsset.tags" );
        }
        a.createdAtMs = s.i64( 22 );
        a.updatedAtMs = s.i64( 23 );
        return a;
    }

    DatasetRecord readDataset( const Stmt &s ) const
    {
        DatasetRecord d;
        d.id = DatasetId::fromString( s.text( 0 ) ).value_or( DatasetId() );
        d.kind = datasetKindFromString( s.text( 1 ) ).value_or( DatasetKind::Group );
        d.header.name = s.text( 2 );
        d.header.revision = static_cast<quint64>( s.i64( 3 ) );
        d.header.metadata = textToJson( s.text( 5 ) );
        d.header.createdAtMs = s.i64( 6 );
        d.header.updatedAtMs = s.i64( 7 );
        {
            StmtView m( cached( "SELECT asset_id FROM dataset_members WHERE dataset_id=? ORDER BY position" ), db );
            if ( m )
            {
                m.bind( 1, d.id.toString() );
                while ( m.stepRow() )
                    d.memberAssetIds.append( m.text( 0 ) );
                if ( m.stepFailed() )
                    stepFailed = true;
            }
            StmtView tg( cached( "SELECT tag FROM tags WHERE entity_kind='dataset' AND entity_id=?" ), db );
            if ( tg )
            {
                tg.bind( 1, d.id.toString() );
                while ( tg.stepRow() )
                    d.header.tags.append( tg.text( 0 ) );
                if ( tg.stepFailed() )
                    stepFailed = true;
            }
        }
        return d;
    }

    ResultRecord readResult( const Stmt &s ) const
    {
        ResultRecord r;
        r.id = ResultId::fromString( s.text( 0 ) ).value_or( ResultId() );
        r.semanticType = resultSemanticTypeFromString( s.text( 1 ) ).value_or( ResultSemanticType::Other );
        r.header.name = s.text( 2 );
        r.status = resultStatusFromString( s.text( 3 ) ).value_or( ResultStatus::Draft );
        r.header.revision = static_cast<quint64>( s.i64( 4 ) );
        r.producer = textToJson( s.text( 5 ) );
        r.metrics = textToJson( s.text( 7 ) );
        r.quality = textToJson( s.text( 8 ) );
        r.header.metadata = textToJson( s.text( 9 ) );
        r.header.tags = tagsFromText( s.text( 10 ) );
        r.supersededBy = s.text( 11 );
        r.validationNotes = s.text( 12 );
        r.header.createdAtMs = s.i64( 13 );
        r.header.updatedAtMs = s.i64( 14 );
        {
            StmtView i( cached( "SELECT asset_id, revision, role FROM result_inputs WHERE result_id=?" ), db );
            if ( i )
            {
                i.bind( 1, r.id.toString() );
                while ( i.stepRow() )
                {
                    ResultInput in;
                    in.assetId = i.text( 0 );
                    in.revision = static_cast<quint64>( i.i64( 1 ) );
                    in.role = i.text( 2 );
                    r.inputs.append( in );
                }
                noteScan( i, "readResult.inputs" ); // R15-B (B07 tail)
            }
            else
                notePrepareFailed( "readResult.inputs" );
            StmtView a( cached( "SELECT path, role, digest, size_bytes FROM result_artifacts WHERE result_id=?" ), db );
            if ( a )
            {
                a.bind( 1, r.id.toString() );
                while ( a.stepRow() )
                {
                    ResultArtifact art;
                    art.path = a.text( 0 );
                    art.role = a.text( 1 );
                    art.contentDigest = a.text( 2 );
                    art.sizeBytes = a.i64( 3 );
                    r.artifacts.append( art );
                }
                noteScan( a, "readResult.artifacts" ); // R15-B (B07 tail)
            }
            else
                notePrepareFailed( "readResult.artifacts" );
        }
        return r;
    }

    RunRecord readRun( const Stmt &s ) const
    {
        RunRecord r;
        r.id = s.text( 0 );
        r.workflowId = s.text( 1 );
        r.state = s.text( 2 );
        r.header.name = s.text( 3 );
        r.startedMs = s.i64( 4 );
        r.finishedMs = s.i64( 5 );
        r.definition = textToJson( s.text( 6 ) );
        r.summary = textToJson( s.text( 7 ) );
        r.header.metadata = textToJson( s.text( 8 ) );
        r.header.tags = tagsFromText( s.text( 9 ) );
        r.header.updatedAtMs = s.i64( 10 );
        {
            StmtView o( cached( "SELECT asset_id FROM run_outputs WHERE run_id=?" ), db );
            if ( o )
            {
                o.bind( 1, r.id );
                while ( o.stepRow() )
                    r.outputAssetIds.append( o.text( 0 ) );
                noteScan( o, "readRun.outputs" ); // R15-B (B07 tail)
            }
            else
                notePrepareFailed( "readRun.outputs" );
        }
        return r;
    }

    ExperimentRecord readExperiment( const Stmt &s ) const
    {
        ExperimentRecord e;
        e.id = ExperimentId::fromString( s.text( 0 ) ).value_or( ExperimentId() );
        e.header.name = s.text( 1 );
        e.objective = s.text( 2 );
        e.header.metadata = textToJson( s.text( 3 ) );
        e.header.tags = tagsFromText( s.text( 4 ) );
        e.header.createdAtMs = s.i64( 5 );
        e.header.updatedAtMs = s.i64( 6 );
        {
            StmtView v( cached( "SELECT variant_key, variant_json FROM experiment_variants WHERE experiment_id=?" ), db );
            if ( v )
            {
                v.bind( 1, e.id.toString() );
                while ( v.stepRow() )
                {
                    ExperimentVariant variant;
                    variant.key = v.text( 0 );
                    variant.value = textToJson( v.text( 1 ) );
                    e.variants.append( variant );
                }
                noteScan( v, "readExperiment.variants" ); // R15-B (B07 tail)
            }
            else
                notePrepareFailed( "readExperiment.variants" );
            StmtView r( cached( "SELECT run_id FROM experiment_runs WHERE experiment_id=?" ), db );
            if ( r )
            {
                r.bind( 1, e.id.toString() );
                while ( r.stepRow() )
                    e.runIds.append( r.text( 0 ) );
                noteScan( r, "readExperiment.runs" ); // R15-B (B07 tail)
            }
            else
                notePrepareFailed( "readExperiment.runs" );
        }
        return e;
    }

    SmartCollectionRecord readSmart( const Stmt &s ) const
    {
        SmartCollectionRecord c;
        c.id = SmartCollectionId::fromString( s.text( 0 ) ).value_or( SmartCollectionId() );
        c.header.name = s.text( 1 );
        QJsonParseError error{};
        const QJsonDocument doc = QJsonDocument::fromJson( s.text( 2 ).toUtf8(), &error );
        const QJsonArray predicates = doc.object().value( QLatin1String( "predicates" ) ).toArray();
        for ( const auto &v : predicates )
            c.predicates.append( SmartPredicate{ v.toObject().value( QLatin1String( "field" ) ).toString(),
                                                 v.toObject().value( QLatin1String( "op" ) ).toString(),
                                                 v.toObject().value( QLatin1String( "value" ) ).toString() } );
        c.header.metadata = textToJson( s.text( 3 ) );
        return c;
    }

    ExportRecord readExport( const Stmt &s ) const
    {
        ExportRecord e;
        e.id = ExportId::fromString( s.text( 0 ) ).value_or( ExportId() );
        e.kind = s.text( 1 );
        e.target = s.text( 2 );
        e.resultId = s.text( 3 );
        e.header.name = s.text( 4 );
        e.header.metadata = textToJson( s.text( 5 ) );
        e.header.createdAtMs = s.i64( 6 );
        return e;
    }
};

GovernanceStore::~GovernanceStore()
{
    close();
}

bool GovernanceStore::open( const QString &dbPath, QString *errorOut )
{
    QWriteLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    close();
    m_storePath = dbPath;
    m_impl = new Impl;
    if ( sqlite3_open_v2( dbPath.toUtf8().constData(), &m_impl->db,
                          SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr ) != SQLITE_OK )
    {
        if ( errorOut )
            *errorOut = QStringLiteral( "cannot open governance store %1" ).arg( dbPath );
        close();
        return false;
    }
    // Busy policy applies to EVERY connection from the first statement on —
    // the read-only path below skips createSchema(), which used to be the only
    // place busy_timeout was set (issue #752: concurrent access degraded from
    // a 5 s retry to an immediate SQLITE_BUSY there).
    m_impl->exec( "PRAGMA busy_timeout=5000" );
    // Forward tolerance: a newer schema opens read-only, never auto-deleted.
    {
        Stmt v( m_impl->db, "SELECT value FROM gov_meta WHERE key='schema_version'" );
        if ( v && v.stepRow() )
        {
            bool ok = false;
            const int version = v.text( 0 ).toInt( &ok );
            if ( ok && version > 1 )
            {
                m_impl->readOnly = true;
                m_impl->schemaVersion = v.text( 0 );
                if ( errorOut )
                    *errorOut = QStringLiteral( "governance schema %1 is newer than supported; opened read-only" )
                                    .arg( v.text( 0 ) );
                return true;
            }
        }
        // swarm-review DAT-6: a failed schema probe must not fall through to
        // createSchema() as "old database" — the version is UNKNOWN, and
        // createSchema's INSERT OR REPLACE would stamp '1' over a store we
        // could not read (possibly a v2 one). Fail closed instead, exactly
        // like WorkspaceCatalog/ArtifactStore/DatasetStore (#1448/#1457
        // doctrine: an unreadable store is an error, never a blank one).
        if ( v && v.stepFailed() )
        {
            if ( errorOut )
                *errorOut = QStringLiteral( "cannot read governance schema version (%1)" )
                                .arg( v.error() );
            close();
            return false;
        }
    }
    if ( !m_impl->createSchema() )
    {
        if ( errorOut )
            *errorOut = QStringLiteral( "cannot create governance schema" );
        close();
        return false;
    }
    m_impl->schemaVersion = QStringLiteral( SICNU_GOVERNANCE_SCHEMA_VERSION );
    return true;
}

void GovernanceStore::close()
{
    QWriteLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    if ( !m_impl )
        return;
    {
        std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
        // Finalize cached statements before the connection close.
        for ( sqlite3_stmt *stmt : m_impl->stmtCache )
            sqlite3_finalize( stmt );
        m_impl->stmtCache.clear();
        if ( m_impl->db )
            sqlite3_close_v2( m_impl->db );
    }
    delete m_impl;
    m_impl = nullptr;
    m_storePath.clear();
}

bool GovernanceStore::isReadOnly() const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    return m_impl ? m_impl->readOnly : false;
}

QString GovernanceStore::schemaVersion() const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    return m_impl ? m_impl->schemaVersion : QString();
}

bool GovernanceStore::stepFailed() const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    return m_impl ? m_impl->stepFailed.load() : false;
}

bool GovernanceStore::checkpointForBackup()
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    if ( !m_impl )
        return false;
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    // TRUNCATE folds the WAL into the DB file and resets the log, so the DB
    // file alone is a consistent snapshot (issue #751). sqlite3_exec is NOT
    // enough: the checkpoint reports blockedness in its result ROW (busy /
    // log pages / checkpointed pages), not as an error, and a blocked or
    // partial checkpoint leaves recent commits in the WAL. Step the statement
    // and require busy == 0; anything else refuses the DB-alone copy. (There
    // is deliberately no PASSIVE fallback — PASSIVE commonly completes zero
    // frames under contention and would silently re-open the torn-copy hole.)
    Stmt s( m_impl->db, "PRAGMA wal_checkpoint(TRUNCATE)" );
    if ( !s )
        return false;
    if ( !s.stepRow() )
        return false;
    return s.i64( 0 ) == 0; // 0 = no reader/writer blocked the reset
}

bool GovernanceStore::openSnapshot( const QString &dbPath, const GovernanceStore &source )
{
    GovernanceStore target;
    target.m_impl = new Impl;
    target.m_storePath = dbPath;
    sqlite3 *&db = target.m_impl->db;
    if ( sqlite3_open_v2( dbPath.toUtf8().constData(), &db,
                          SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr ) != SQLITE_OK )
        return false;
    sqlite3_busy_timeout( db, 5000 );
    {
        // open() runs schema migrations and audit retention. Inspect an
        // existing destination without modifying it before the backup commits.
        Stmt table( db, "SELECT 1 FROM sqlite_master WHERE type='table' AND name NOT GLOB 'sqlite_*' LIMIT 1" );
        if ( !table )
            return false;
        if ( table.stepRow() )
        {
            Stmt version( db, "SELECT value FROM gov_meta WHERE key='schema_version'" );
            if ( !version || !version.stepRow() || version.text( 0 ) != QLatin1String( SICNU_GOVERNANCE_SCHEMA_VERSION ) )
                return false;
        }
        else if ( table.stepFailed() )
            return false;
    }

    // Serialize the copy and handle swap against all writers to the live
    // store. A distinct source is the service's private in-memory staging DB.
    QWriteLocker guard( &m_lifecycle );
    {
        QReadLocker sourceGuard( &source == this ? nullptr : &source.m_lifecycle );
        if ( !source.m_impl )
            return false;
        std::lock_guard<std::recursive_mutex> lock( source.m_impl->mutex );
        sqlite3_backup *backup = sqlite3_backup_init( db, "main", source.m_impl->db, "main" );
        if ( !backup )
            return false;
        const int step = sqlite3_backup_step( backup, -1 );
        const int finish = sqlite3_backup_finish( backup );
        if ( step != SQLITE_DONE || finish != SQLITE_OK )
            return false;
    }

    target.m_impl->schemaVersion = QStringLiteral( SICNU_GOVERNANCE_SCHEMA_VERSION );
    target.m_impl->exec( "PRAGMA journal_mode=WAL" );
    target.m_impl->exec( "PRAGMA synchronous=NORMAL" );
    std::swap( m_impl, target.m_impl );
    m_storePath.swap( target.m_storePath );
    return true;
}

Result<void> GovernanceStore::upsertAsset( const GovernedAsset &asset )
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    return upsertAssets( { asset } );
}

namespace
{

/// Persistence-time secret separation (#2849). Rewrites  asset in place:
/// a canonicalSource carrying presigning credentials is replaced by its
/// deterministic redacted identity and the real locator is filed in the
/// user-local secure store. The sourceKey embeds the canonical locator as
/// a suffix (provider|canonical by construction) — the same substitution
/// keeps it consistent AND secret-free. Fails closed: when the secure
/// store cannot be written the caller must not persist anything, since
/// the alternative is either leaking the secret into SQLite or silently
/// dropping it and breaking reopen.
[[nodiscard]] bool sanitizeAssetSecrets( GovernedAsset &asset, QString *error )
{
    using namespace sicnu::data::secretlocator;
    if ( !locatorHasEmbeddedSecret( asset.canonicalSource ) )
        return true;
    QString storeKey;
    const QString redacted = redactLocator( asset.canonicalSource, &storeKey );
    if ( storeKey.isEmpty() || !storeSecret( storeKey, asset.canonicalSource ) )
    {
        if ( error )
            *error = QStringLiteral( "secure store unavailable — refusing to persist a credential-bearing locator" );
        return false;
    }
    if ( asset.sourceKey.endsWith( asset.canonicalSource ) )
    {
        asset.sourceKey.chop( asset.canonicalSource.size() );
        asset.sourceKey += redacted;
    }
    asset.canonicalSource = redacted;
    return true;
}

} // namespace

Result<void> GovernanceStore::upsertAssets( const QVector<GovernedAsset> &requested )
{
    // Secret separation (#2849): sanitize BEFORE anything durable happens.
    QVector<GovernedAsset> assets = requested;
    for ( GovernedAsset &asset : assets )
    {
        QString sanitizeError;
        if ( !sanitizeAssetSecrets( asset, &sanitizeError ) )
            return Result<void>::failure( govDiag( QStringLiteral( "store.secret_store" ), sanitizeError ) );
    }

    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    if ( !m_impl )
        return Result<void>::failure( govDiag( QStringLiteral( "store.closed" ), QStringLiteral( "governance store not open" ) ) );
    if ( m_impl->readOnly )
        return Result<void>::failure( govDiag( QStringLiteral( "store.read_only" ), QStringLiteral( "store opened read-only (newer schema)" ) ) );
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    QVector<QPair<QString, QString>> collisions;
    if ( !m_impl->beginWrite() )
        return Result<void>::failure( govDiag( QStringLiteral( "store.begin" ), m_impl->lastError ) );
    {
        Stmt up( m_impl->db,
            "INSERT INTO assets(" GOV_ASSET_COLS ") VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)"
            " ON CONFLICT(asset_id) DO UPDATE SET"
            "  source_key=excluded.source_key, canonical_source=excluded.canonical_source,"
            "  kind=excluded.kind, state=excluded.state, persistence=excluded.persistence,"
            "  display_name=excluded.display_name, parent_collection_id=excluded.parent_collection_id,"
            "  acquisition_ms=excluded.acquisition_ms, revision=excluded.revision,"
            "  metadata_json=excluded.metadata_json, content_fingerprint=excluded.content_fingerprint,"
            "  size_bytes=excluded.size_bytes, mtime_ms=excluded.mtime_ms,"
            "  verified_ms=excluded.verified_ms, format=excluded.format, crs=excluded.crs,"
            "  band_count=excluded.band_count, band_roles=excluded.band_roles,"
            "  sensor=excluded.sensor, modality=excluded.modality,"
            "  availability=excluded.availability, updated_ms=excluded.updated_ms" );
        Stmt delAlias( m_impl->db, "DELETE FROM aliases WHERE asset_id=?" );
        Stmt insAlias( m_impl->db, "INSERT OR REPLACE INTO aliases(path, asset_id) VALUES(?,?)" );
        if ( !up || !delAlias || !insAlias )
        {
            m_impl->rollbackWrite();
            return Result<void>::failure( govDiag( QStringLiteral( "store.prepare" ), QStringLiteral( "asset upsert prepare failed" ) ) );
        }
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        // Two-phase batch: every asset's row is upserted and its previous
        // alias ownership released BEFORE any new alias claim is probed, so a
        // same-batch path move (A hands /p to B in one call) resolves by the
        // batch's final state instead of by row order.
        for ( const GovernedAsset &asset : assets )
        {
            up.reset();
            up.bind( 1, asset.assetId );
            up.bind( 2, asset.sourceKey );
            up.bind( 3, asset.canonicalSource );
            up.bind( 4, asset.kind );
            up.bind( 5, asset.state );
            up.bind( 6, asset.persistence );
            up.bind( 7, asset.displayName );
            up.bind( 8, asset.parentCollectionId );
            up.bind( 9, asset.acquisitionMs );
            up.bind( 10, static_cast<qint64>( asset.revision ) );
            up.bind( 11, jsonToText( asset.metadata ) );
            up.bind( 12, asset.contentFingerprint );
            up.bind( 13, asset.sizeBytes );
            up.bind( 14, asset.mtimeMs );
            up.bind( 15, asset.verifiedMs );
            up.bind( 16, asset.format );
            up.bind( 17, asset.crs );
            up.bind( 18, asset.bandCount );
            up.bind( 19, asset.bandRoles );
            up.bind( 20, asset.sensor );
            up.bind( 21, asset.modality );
            up.bind( 22, asset.availability.isEmpty() ? QStringLiteral( "unverified" ) : asset.availability );
            // ON CONFLICT deliberately leaves created_ms untouched, so the
            // original creation stamp survives every update.
            up.bind( 23, now );
            up.bind( 24, now );
            if ( !up.step() )
            {
                m_impl->rollbackWrite();
                return Result<void>::failure( govDiag( QStringLiteral( "store.upsert_asset" ),
                                                       QStringLiteral( "asset %1 failed" ).arg( asset.assetId ) ) );
            }
            delAlias.reset();
            delAlias.bind( 1, asset.assetId );
            if ( !delAlias.step() )
            {
                m_impl->rollbackWrite();
                return Result<void>::failure( govDiag( QStringLiteral( "store.upsert_asset" ),
                                                       QStringLiteral( "alias delete failed for asset %1" )
                                                           .arg( asset.assetId ) ) );
            }
        }
        // Alias ownership is single-writer for canonical paths AND
        // secondary aliases (issue #758-2 symmetry): a collision (two
        // assets claiming one path) is surfaced as a diagnostic and the
        // existing owner is kept, instead of a silent INSERT OR REPLACE
        // steal between sibling assets.
        for ( const GovernedAsset &asset : assets )
        {
            if ( !asset.canonicalSource.isEmpty() )
            {
                StmtView owner( m_impl->cached( "SELECT asset_id FROM aliases WHERE path=?" ) );
                bool foreign = false;
                if ( owner )
                {
                    owner.bind( 1, asset.canonicalSource );
                    foreign = owner.stepRow() && owner.text( 0 ) != asset.assetId;
                }
                if ( foreign )
                    collisions.append( qMakePair( asset.canonicalSource, owner.text( 0 ) ) );
                else
                {
                    insAlias.reset();
                    insAlias.bind( 1, asset.canonicalSource );
                    insAlias.bind( 2, asset.assetId );
                    if ( !insAlias.step() )
                    {
                        m_impl->rollbackWrite();
                        return Result<void>::failure( govDiag(
                            QStringLiteral( "store.upsert_asset" ),
                            QStringLiteral( "alias %1 write failed for asset %2: %3" )
                                .arg( asset.canonicalSource, asset.assetId, m_impl->lastError ) ) );
                    }
                }
            }
            for ( const QString &alias : asset.aliases )
            {
                if ( alias == asset.canonicalSource || alias.isEmpty() )
                    continue;
                StmtView owner( m_impl->cached( "SELECT asset_id FROM aliases WHERE path=?" ) );
                bool foreign = false;
                if ( owner )
                {
                    owner.bind( 1, alias );
                    foreign = owner.stepRow() && owner.text( 0 ) != asset.assetId;
                }
                if ( foreign )
                {
                    collisions.append( qMakePair( alias, owner.text( 0 ) ) );
                    continue;
                }
                insAlias.reset();
                insAlias.bind( 1, alias );
                insAlias.bind( 2, asset.assetId );
                if ( !insAlias.step() )
                {
                    m_impl->rollbackWrite();
                    return Result<void>::failure( govDiag(
                        QStringLiteral( "store.upsert_asset" ),
                        QStringLiteral( "alias %1 write failed for asset %2: %3" )
                            .arg( alias, asset.assetId, m_impl->lastError ) ) );
                }
            }
        }
    }
    if ( !m_impl->commitWrite() )
        return Result<void>::failure( govDiag( QStringLiteral( "store.commit" ),
                                               m_impl->lastError.isEmpty() ? QStringLiteral( "transaction commit failed" )
                                                                           : m_impl->lastError ) );
    QVector<Diagnostic> diagnostics;
    for ( const QPair<QString, QString> &collision : collisions )
        diagnostics.append( govDiag(
            QStringLiteral( "store.alias_collision" ),
            QStringLiteral( "%1 is already owned by asset %2; ownership was kept for %2" )
                .arg( collision.first, collision.second ),
            DiagnosticSeverity::Warning ) );
    return Result<void>::success( diagnostics );
}

Result<void> WorkspaceService::persistAssetVerifications( const QVector<GovernedAsset> &rows,
                                                         const QVector<bool> &writeStructure )
{
    if ( rows.isEmpty() )
        return Result<void>::success();
    QReadLocker lifecycleGuard( &m_store.m_lifecycle );
    if ( !m_store.m_impl )
        return Result<void>::failure( govDiag( QStringLiteral( "store.closed" ),
                                               QStringLiteral( "governance store not open" ) ) );
    if ( m_store.m_impl->readOnly )
        return Result<void>::failure( govDiag( QStringLiteral( "store.read_only" ),
                                               QStringLiteral( "store opened read-only (newer schema)" ) ) );
    std::lock_guard<std::recursive_mutex> lock( m_store.m_impl->mutex );
    if ( !m_store.m_impl->beginWrite() )
        return Result<void>::failure( govDiag( QStringLiteral( "store.begin" ), m_store.m_impl->lastError ) );

    // Identity columns (revision, state, display name, source) stay as the
    // mirror last wrote them. Structure columns are touched only for rows
    // this pass actually refreshed.
    Stmt verify( m_store.m_impl->db,
        "UPDATE assets SET content_fingerprint=?, size_bytes=?, mtime_ms=?, verified_ms=?,"
        " availability=? WHERE asset_id=?" );
    Stmt enrich( m_store.m_impl->db,
        "UPDATE assets SET content_fingerprint=?, size_bytes=?, mtime_ms=?, verified_ms=?,"
        " availability=?, format=?, crs=?, band_count=?, sensor=?, modality=? WHERE asset_id=?" );
    if ( !verify || !enrich )
    {
        m_store.m_impl->rollbackWrite();
        return Result<void>::failure( govDiag( QStringLiteral( "store.prepare" ),
                                               QStringLiteral( "asset verification prepare failed" ) ) );
    }
    for ( int i = 0; i < rows.size(); ++i )
    {
        const GovernedAsset &row = rows.at( i );
        const bool structure = i < writeStructure.size() && writeStructure.at( i );
        const QString availability = row.availability.isEmpty() ? QStringLiteral( "unverified" )
                                                                : row.availability;
        QString error;
        bool stepped = false;
        if ( structure )
        {
            enrich.reset();
            enrich.bind( 1, row.contentFingerprint );
            enrich.bind( 2, row.sizeBytes );
            enrich.bind( 3, row.mtimeMs );
            enrich.bind( 4, row.verifiedMs );
            enrich.bind( 5, availability );
            enrich.bind( 6, row.format );
            enrich.bind( 7, row.crs );
            enrich.bind( 8, row.bandCount );
            enrich.bind( 9, row.sensor );
            enrich.bind( 10, row.modality );
            enrich.bind( 11, row.assetId );
            stepped = enrich.step();
            if ( !stepped )
                error = enrich.error();
        }
        else
        {
            verify.reset();
            verify.bind( 1, row.contentFingerprint );
            verify.bind( 2, row.sizeBytes );
            verify.bind( 3, row.mtimeMs );
            verify.bind( 4, row.verifiedMs );
            verify.bind( 5, availability );
            verify.bind( 6, row.assetId );
            stepped = verify.step();
            if ( !stepped )
                error = verify.error();
        }
        if ( !stepped || sqlite3_changes( m_store.m_impl->db ) <= 0 )
        {
            m_store.m_impl->rollbackWrite();
            if ( error.isEmpty() )
                error = QStringLiteral( "verification update matched no row for %1" ).arg( row.assetId );
            return Result<void>::failure( govDiag( QStringLiteral( "store.verify_asset" ), error ) );
        }
    }
    if ( !m_store.m_impl->commitWrite() )
        return Result<void>::failure( govDiag( QStringLiteral( "store.commit" ),
                                               m_store.m_impl->lastError.isEmpty()
                                                   ? QStringLiteral( "transaction commit failed" )
                                                   : m_store.m_impl->lastError ) );
    return Result<void>::success();
}

QVector<GovernanceStore::AssetReference> GovernanceStore::collectAssetReferences(
    const QString &assetId, qint64 limit ) const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    // Evidence for the removeAsset guard (12.0): every row that would be
    // silently unlinked by a cascade removal, one bounded query per
    // relationship family. Read-only, so the store mutex is the only
    // serialization needed.
    QVector<AssetReference> references;
    if ( !m_impl || assetId.isEmpty() || limit <= 0 )
        return references;
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    m_impl->stepFailed = false; // R15-B: per-call scan status
    const qint64 capped = qMin<qint64>( limit, 10000 );
    auto collect = [ & ]( const char *sql, const QString &kind, bool detailFromThirdColumn )
    {
        Stmt stmt( m_impl->db, sql );
        if ( !stmt )
            return;
        stmt.bind( 1, assetId );
        stmt.bind( 2, capped );
        while ( stmt.stepRow() )
        {
            AssetReference reference;
            reference.kind = kind;
            reference.entityId = stmt.text( 0 );
            reference.detail = detailFromThirdColumn ? stmt.text( 2 ) : QString();
            if ( qint64( references.size() ) < capped )
                references.append( reference );
        }
        m_impl->noteScan( stmt, "collectAssetReferences" ); // R15-B (B07 tail)
    };
    collect( "SELECT dataset_id, asset_id, '' FROM dataset_members WHERE asset_id=? LIMIT ?",
             QStringLiteral( "dataset_member" ), false );
    collect( "SELECT result_id, asset_id, role FROM result_inputs WHERE asset_id=? LIMIT ?",
             QStringLiteral( "result_input" ), true );
    collect( "SELECT run_id, asset_id, '' FROM run_outputs WHERE asset_id=? LIMIT ?",
             QStringLiteral( "run_output" ), false );
    // Incoming lineage edges belong to SURVIVING downstream consumers (the
    // direction-aware rule, issue #758-6): removing the asset would leave
    // their provenance dangling, so they are references too.
    collect( "SELECT output_asset_id, input_asset_id, operator_id FROM lineage_edges"
             " WHERE input_asset_id=? LIMIT ?",
             QStringLiteral( "lineage_downstream" ), true );
    return references;
}

Result<void> GovernanceStore::removeAsset( const QString &assetId, RemoveAssetPolicy policy )
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    if ( !m_impl )
        return Result<void>::failure( govDiag( QStringLiteral( "store.closed" ), QStringLiteral( "governance store not open" ) ) );
    if ( m_impl->readOnly )
        return Result<void>::failure( govDiag( QStringLiteral( "store.read_only" ), QStringLiteral( "store opened read-only" ) ) );
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    if ( !m_impl->beginWrite() )
        return Result<void>::failure( govDiag( QStringLiteral( "store.begin" ), m_impl->lastError ) );
    {
        // Reference guard (12.0): checked INSIDE the write transaction so a
        // reference created between plan and execute still stops the removal.
        // An asset still feeding a dataset membership, a result input, a run
        // output or a downstream consumer is never silently unlinked —
        // callers resolve the references first (or choose Cascade
        // explicitly, e.g. the slot mirroring an already-decided authority).
        if ( policy == RemoveAssetPolicy::Refuse )
        {
            const char *guards[] = {
                "SELECT 1 FROM dataset_members WHERE asset_id=? LIMIT 1",
                "SELECT 1 FROM result_inputs WHERE asset_id=? LIMIT 1",
                "SELECT 1 FROM run_outputs WHERE asset_id=? LIMIT 1",
                "SELECT 1 FROM lineage_edges WHERE input_asset_id=? LIMIT 1",
            };
            const char *kinds[] = { "dataset_member", "result_input", "run_output",
                                    "lineage_downstream" };
            for ( int i = 0; i < 4; ++i )
            {
                Stmt guard( m_impl->db, guards[i] );
                if ( !guard )
                {
                    m_impl->rollbackWrite();
                    return Result<void>::failure( govDiag( QStringLiteral( "store.prepare" ),
                                                           QStringLiteral( "reference guard prepare failed" ) ) );
                }
                guard.bind( 1, assetId );
                if ( guard.stepRow() )
                {
                    m_impl->rollbackWrite();
                    return Result<void>::failure( govDiag(
                        QStringLiteral( "store.asset_referenced" ),
                        QStringLiteral( "asset %1 is still referenced (%2); resolve the"
                                        " references or pass the cascade policy explicitly" )
                            .arg( assetId, QLatin1String( kinds[i] ) ) ) );
                }
                if ( guard.stepFailed() )
                {
                    m_impl->rollbackWrite();
                    m_impl->stepFailed = true;
                    return Result<void>::failure( govDiag(
                        QStringLiteral( "store.guard_failed" ),
                        QStringLiteral( "reference guard step failed: %1" ).arg( guard.error() ) ) );
                }
            }
        }
        Stmt a( m_impl->db, "DELETE FROM assets WHERE asset_id=?" );
        Stmt al( m_impl->db, "DELETE FROM aliases WHERE asset_id=?" );
        Stmt t( m_impl->db, "DELETE FROM tags WHERE entity_kind='asset' AND entity_id=?" );
        // Direction-aware lineage deletion (issue #758-6): only the removed
        // asset's OWN outgoing provenance (edges where it is the output) is
        // dropped. Edges where it is an input belong to SURVIVING downstream
        // consumers — deleting those truncated their provenance (the
        // DataManager DerivationRecord still explained it; the store and
        // repro bundles no longer did).
        Stmt lo( m_impl->db, "DELETE FROM lineage_edges WHERE output_asset_id=?" );
        // Referencing rows in the relationship tables would otherwise survive
        // as phantom references: the readers below (dataset members, result
        // inputs, run outputs) would return ids that no longer resolve. The
        // schema has no FKs, so they are removed explicitly in the same txn.
        Stmt dm( m_impl->db, "DELETE FROM dataset_members WHERE asset_id=?" );
        Stmt ri( m_impl->db, "DELETE FROM result_inputs WHERE asset_id=?" );
        Stmt ro( m_impl->db, "DELETE FROM run_outputs WHERE asset_id=?" );
        if ( !a || !al || !t || !lo || !dm || !ri || !ro )
        {
            m_impl->rollbackWrite();
            return Result<void>::failure( govDiag( QStringLiteral( "store.prepare" ), QStringLiteral( "remove prepare failed" ) ) );
        }
        a.bind( 1, assetId );
        if ( !a.step() )
        {
            m_impl->rollbackWrite();
            return Result<void>::failure( govDiag( QStringLiteral( "store.remove_asset" ),
                                                   QStringLiteral( "asset delete failed for %1" ).arg( assetId ) ) );
        }
        const bool removed = sqlite3_changes( m_impl->db ) > 0;
        al.bind( 1, assetId );
        if ( !al.step() )
        {
            m_impl->rollbackWrite();
            return Result<void>::failure( govDiag( QStringLiteral( "store.remove_asset" ),
                                                   QStringLiteral( "alias delete failed for %1" ).arg( assetId ) ) );
        }
        t.bind( 1, assetId );
        if ( !t.step() )
        {
            m_impl->rollbackWrite();
            return Result<void>::failure( govDiag( QStringLiteral( "store.remove_asset" ),
                                                   QStringLiteral( "tag delete failed for %1" ).arg( assetId ) ) );
        }
        lo.bind( 1, assetId );
        if ( !lo.step() )
        {
            m_impl->rollbackWrite();
            return Result<void>::failure( govDiag( QStringLiteral( "store.remove_asset" ),
                                                   QStringLiteral( "lineage delete failed for %1" ).arg( assetId ) ) );
        }
        dm.bind( 1, assetId );
        if ( !dm.step() )
        {
            m_impl->rollbackWrite();
            return Result<void>::failure( govDiag( QStringLiteral( "store.remove_asset" ),
                                                   QStringLiteral( "dataset member delete failed for %1" ).arg( assetId ) ) );
        }
        ri.bind( 1, assetId );
        if ( !ri.step() )
        {
            m_impl->rollbackWrite();
            return Result<void>::failure( govDiag( QStringLiteral( "store.remove_asset" ),
                                                   QStringLiteral( "result input delete failed for %1" ).arg( assetId ) ) );
        }
        ro.bind( 1, assetId );
        if ( !ro.step() )
        {
            m_impl->rollbackWrite();
            return Result<void>::failure( govDiag( QStringLiteral( "store.remove_asset" ),
                                                   QStringLiteral( "run output delete failed for %1" ).arg( assetId ) ) );
        }
        if ( !m_impl->commitWrite() )
            return Result<void>::failure( govDiag( QStringLiteral( "store.commit" ),
                                                   m_impl->lastError.isEmpty() ? QStringLiteral( "transaction commit failed" )
                                                                               : m_impl->lastError ) );
        if ( !removed )
            return Result<void>::failure( govDiag( QStringLiteral( "store.unknown_asset" ),
                                                   QStringLiteral( "no asset %1" ).arg( assetId ) ) );
    }
    return Result<void>::success();
}

std::optional<GovernedAsset> GovernanceStore::assetById( const QString &assetId ) const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    if ( !m_impl || assetId.isEmpty() )
        return std::nullopt;
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    Stmt s( m_impl->db, "SELECT " GOV_ASSET_COLS " FROM assets WHERE asset_id=?" );
    if ( !s )
        return std::nullopt;
    s.bind( 1, assetId );
    if ( !s.stepRow() )
        return std::nullopt;
    return m_impl->readAsset( s );
}

std::optional<GovernedAsset> GovernanceStore::assetByPath( const QString &path ) const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    if ( !m_impl || path.isEmpty() )
        return std::nullopt;
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    Stmt s( m_impl->db,
            "SELECT a.asset_id, a.source_key, a.canonical_source, a.kind, a.state, a.persistence,"
            " a.display_name, a.parent_collection_id, a.acquisition_ms, a.revision, a.metadata_json,"
            " a.content_fingerprint, a.size_bytes, a.mtime_ms, a.verified_ms, a.format, a.crs,"
            " a.band_count, a.band_roles, a.sensor, a.modality, a.availability, a.created_ms, a.updated_ms"
            " FROM assets a JOIN aliases al ON al.asset_id=a.asset_id WHERE al.path=?" );
    if ( !s )
        return std::nullopt;
    // Aliases are stored after sanitize/redactLocator. A raw presigned URL
    // never equals that sicnu-ref form, so the same asset is missed.
    QString lookup = path;
    if ( sicnu::data::secretlocator::locatorHasEmbeddedSecret( path ) )
        lookup = sicnu::data::secretlocator::redactLocator( path );
    s.bind( 1, lookup );
    if ( !s.stepRow() )
        return std::nullopt;
    return m_impl->readAsset( s );
}

QVector<GovernedAsset> GovernanceStore::assetsByFingerprint( const QString &digest, qint64 limit ) const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    QVector<GovernedAsset> out;
    if ( !m_impl || digest.isEmpty() )
        return out;
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    m_impl->stepFailed = false;
    Stmt s( m_impl->db,
            "SELECT " GOV_ASSET_COLS " FROM assets WHERE content_fingerprint=? LIMIT ?" );
    if ( !s )
        return out;
    s.bind( 1, digest );
    s.bind( 2, std::clamp<qint64>( limit, 1, kMaxPageSize ) );
    while ( s.stepRow() )
        out.append( m_impl->readAsset( s ) );
    if ( s.stepFailed() )
    {
        m_impl->stepFailed = true;
        qWarning( "governance_store.fingerprint_failed: %s", qUtf8Printable( s.error() ) );
    }
    return out;
}

QVector<GovernedAsset> GovernanceStore::allAssets( qint64 limit ) const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    QVector<GovernedAsset> out;
    if ( !m_impl )
        return out;
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    m_impl->stepFailed = false;
    if ( limit <= 0 )
    {
        Stmt s( m_impl->db, "SELECT " GOV_ASSET_COLS " FROM assets ORDER BY updated_ms DESC, asset_id" );
        if ( s )
        {
            while ( s.stepRow() )
                out.append( m_impl->readAsset( s ) );
            if ( s.stepFailed() )
            {
                m_impl->stepFailed = true;
                qWarning( "governance_store.all_assets_failed: %s", qUtf8Printable( s.error() ) );
            }
        }
        return out;
    }
    Stmt s( m_impl->db, "SELECT " GOV_ASSET_COLS " FROM assets ORDER BY updated_ms DESC, asset_id LIMIT ?" );
    if ( !s )
        return out;
    s.bind( 1, limit );
    while ( s.stepRow() )
        out.append( m_impl->readAsset( s ) );
    if ( s.stepFailed() )
    {
        m_impl->stepFailed = true;
        qWarning( "governance_store.all_assets_failed: %s", qUtf8Printable( s.error() ) );
    }
    return out;
}

QVector<QString> GovernanceStore::assetIds( qint64 limit ) const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    QVector<QString> out;
    if ( !m_impl )
        return out;
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    m_impl->stepFailed = false; // R15-B: per-call scan status
    // SQLite treats a negative LIMIT as unlimited; that is the explicit
    // full-export/reconciliation mode documented in the header.
    Stmt s( m_impl->db, "SELECT asset_id FROM assets LIMIT ?" );
    if ( !s )
        return out;
    s.bind( 1, limit > 0 ? limit : -1 );
    while ( s.stepRow() )
        out.append( s.text( 0 ) );
    m_impl->noteScan( s, "assetIds" ); // R15-B (B07 tail)
    return out;
}

qint64 GovernanceStore::assetCount() const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    if ( !m_impl )
        return 0;
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    m_impl->stepFailed = false;
    Stmt s( m_impl->db, "SELECT COUNT(*) FROM assets" );
    if ( !s || !s.stepRow() )
    {
        // COUNT(*) has no legitimate empty result: both a prepare failure
        // and a missing row mean the scan is unreadable, not that the store
        // is empty. Negative one is the failure sentinel; stepFailed()
        // carries the same signal for callers that already check scans.
        m_impl->stepFailed = true;
        m_impl->lastError = s.error();
        return -1;
    }
    return s.i64( 0 );
}

GovernanceStore::EntityCounts GovernanceStore::entityCounts() const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    EntityCounts counts;
    if ( !m_impl )
        return counts;
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    m_impl->stepFailed = false;
    // One row of real totals; the orphan condition mirrors orphanResults().
    Stmt s( m_impl->db,
            "SELECT (SELECT COUNT(*) FROM assets),"
            " (SELECT COUNT(*) FROM datasets),"
            " (SELECT COUNT(*) FROM results),"
            " (SELECT COUNT(*) FROM runs),"
            " (SELECT COUNT(*) FROM experiments),"
            " (SELECT COUNT(*) FROM smart_collections),"
            " (SELECT COUNT(*) FROM exports),"
            " (SELECT COUNT(*) FROM results r LEFT JOIN runs ru ON ru.run_id=r.run_id"
            "   WHERE r.run_id<>'' AND (ru.run_id IS NULL OR ru.state IN"
            "   (" GOV_ORPHAN_RUN_STATES ")))" );
    if ( !s || !s.stepRow() )
    {
        // The aggregate SELECT must produce exactly one row. Treat prepare,
        // step and impossible no-row outcomes as an unreadable store rather
        // than reporting a healthy empty workspace.
        m_impl->stepFailed = true;
        m_impl->lastError = s.error();
        return counts;
    }
    counts.assets = s.i64( 0 );
    counts.datasets = s.i64( 1 );
    counts.results = s.i64( 2 );
    counts.runs = s.i64( 3 );
    counts.experiments = s.i64( 4 );
    counts.smartCollections = s.i64( 5 );
    counts.exports = s.i64( 6 );
    counts.orphanResults = s.i64( 7 );
    // #2165: mirror orphanResults()' run-less branch — a result that declares
    // no run is an orphan unless its producer carries an operator anchor. The
    // producer JSON is parsed here because SQLite JSON1 support is not
    // guaranteed across builds.
    {
        Stmt r( m_impl->db, "SELECT producer_json FROM results WHERE run_id=''" );
        if ( !r )
        {
            m_impl->stepFailed = true;
            m_impl->lastError = r.error();
        }
        else
        {
            while ( r.stepRow() )
            {
                if ( textToJson( r.text( 0 ) )
                         .value( QLatin1String( "operatorId" ) )
                         .toString()
                         .isEmpty() )
                    ++counts.orphanResults;
            }
            m_impl->noteScan( r, "entityCounts.orphan" );
        }
    }
    return counts;
}

// --- tags -------------------------------------------------------------------

Result<void> GovernanceStore::setTags( const QString &entityKind, const QString &entityId, const QStringList &tags )
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    if ( !m_impl )
        return Result<void>::failure( govDiag( QStringLiteral( "store.closed" ), QStringLiteral( "governance store not open" ) ) );
    if ( m_impl->readOnly )
        return Result<void>::failure( govDiag( QStringLiteral( "store.read_only" ), QStringLiteral( "store opened read-only" ) ) );
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    if ( !m_impl->beginWrite() )
        return Result<void>::failure( govDiag( QStringLiteral( "store.begin" ), m_impl->lastError ) );
    {
        Stmt del( m_impl->db, "DELETE FROM tags WHERE entity_kind=? AND entity_id=?" );
        Stmt ins( m_impl->db, "INSERT OR IGNORE INTO tags(entity_kind, entity_id, tag) VALUES(?,?,?)" );
        if ( !del || !ins )
        {
            m_impl->rollbackWrite();
            return Result<void>::failure( govDiag( QStringLiteral( "store.prepare" ), QStringLiteral( "tag prepare failed" ) ) );
        }
        del.bind( 1, entityKind );
        del.bind( 2, entityId );
        if ( !del.step() )
        {
            m_impl->rollbackWrite();
            return Result<void>::failure( govDiag( QStringLiteral( "store.set_tags" ),
                                                   QStringLiteral( "tag delete failed for %1/%2: %3" )
                                                       .arg( entityKind, entityId, m_impl->lastError ) ) );
        }
        for ( const QString &tag : tags )
        {
            if ( tag.isEmpty() )
                continue;
            ins.reset();
            ins.bind( 1, entityKind );
            ins.bind( 2, entityId );
            ins.bind( 3, tag );
            if ( !ins.step() )
            {
                m_impl->rollbackWrite();
                return Result<void>::failure( govDiag( QStringLiteral( "store.set_tags" ),
                                                       QStringLiteral( "tag %1 write failed for %2/%3: %4" )
                                                           .arg( tag, entityKind, entityId, m_impl->lastError ) ) );
            }
        }
    }
    if ( !m_impl->commitWrite() )
        return Result<void>::failure( govDiag( QStringLiteral( "store.commit" ),
                                               m_impl->lastError.isEmpty() ? QStringLiteral( "transaction commit failed" )
                                                                           : m_impl->lastError ) );
    return Result<void>::success();
}

Result<void> GovernanceStore::addTag( const QString &entityKind, const QString &entityId, const QString &tag )
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    if ( !m_impl || m_impl->readOnly )
        return Result<void>::failure( govDiag( QStringLiteral( "store.unavailable" ), QStringLiteral( "store not writable" ) ) );
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    Stmt ins( m_impl->db, "INSERT OR IGNORE INTO tags(entity_kind, entity_id, tag) VALUES(?,?,?)" );
    if ( !ins )
        return Result<void>::failure( govDiag( QStringLiteral( "store.prepare" ), QStringLiteral( "tag prepare failed" ) ) );
    ins.bind( 1, entityKind );
    ins.bind( 2, entityId );
    ins.bind( 3, tag );
    // Checked write (issue #758-1): the insert is verified, not just the
    // commit — a silent step failure used to report success while dropping
    // the user's tag.
    if ( !m_impl->beginWrite() )
        return Result<void>::failure( govDiag( QStringLiteral( "store.begin" ), m_impl->lastError ) );
    if ( !ins.step() )
    {
        m_impl->rollbackWrite();
        return Result<void>::failure( govDiag( QStringLiteral( "store.add_tag" ),
                                               QStringLiteral( "tag write failed: %1" ).arg( m_impl->lastError ) ) );
    }
    if ( !m_impl->commitWrite() )
        return Result<void>::failure( govDiag( QStringLiteral( "store.commit" ),
                                               m_impl->lastError.isEmpty() ? QStringLiteral( "transaction commit failed" )
                                                                           : m_impl->lastError ) );
    return Result<void>::success();
}

QStringList GovernanceStore::tagsOf( const QString &entityKind, const QString &entityId ) const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    QStringList out;
    if ( !m_impl )
        return out;
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    m_impl->stepFailed = false; // R15-B: per-call scan status
    Stmt s( m_impl->db, "SELECT tag FROM tags WHERE entity_kind=? AND entity_id=?" );
    if ( !s )
        return out;
    s.bind( 1, entityKind );
    s.bind( 2, entityId );
    while ( s.stepRow() )
        out.append( s.text( 0 ) );
    m_impl->noteScan( s, "tagsOf" ); // R15-B (B07 tail)
    return out;
}

QVector<GovernanceStore::TagRow> GovernanceStore::allTags( qint64 limit ) const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    QVector<TagRow> out;
    if ( !m_impl )
        return out;
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    m_impl->stepFailed = false; // R15-B: per-call scan status
    Stmt s( m_impl->db, "SELECT entity_kind, entity_id, tag FROM tags ORDER BY entity_kind, entity_id, tag LIMIT ?" );
    if ( !s )
    {
        // ADR 0224 #1 (review F5): a prepare failure (dropped/damaged table)
        // must classify the section as scan-failed too — otherwise the
        // workspace serialization reports a COMPLETE document with the
        // section silently empty.
        m_impl->notePrepareFailed( "allTags" );
        return out;
    }
    s.bind( 1, limit > 0 ? limit : -1 );
    while ( s.stepRow() )
        out.append( TagRow{ s.text( 0 ), s.text( 1 ), s.text( 2 ) } );
    m_impl->noteScan( s, "allTags" ); // R15-B (B07 tail)
    return out;
}

Result<qint64> GovernanceStore::bulkTag( const QVector<QString> &entityIds, const QString &entityKind, const QString &tag )
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    if ( !m_impl || m_impl->readOnly )
        return Result<qint64>::failure( govDiag( QStringLiteral( "store.unavailable" ), QStringLiteral( "store not writable" ) ) );
    if ( tag.isEmpty() )
        return Result<qint64>::failure( govDiag( QStringLiteral( "store.empty_tag" ), QStringLiteral( "tag must not be empty" ) ) );
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    if ( !m_impl->beginWrite() )
        return Result<qint64>::failure( govDiag( QStringLiteral( "store.begin" ), m_impl->lastError ) );
    qint64 touched = 0;
    {
        Stmt ins( m_impl->db, "INSERT OR IGNORE INTO tags(entity_kind, entity_id, tag) VALUES(?,?,?)" );
        if ( !ins )
        {
            m_impl->rollbackWrite();
            return Result<qint64>::failure( govDiag( QStringLiteral( "store.prepare" ), QStringLiteral( "bulk tag prepare failed" ) ) );
        }
        for ( const QString &id : entityIds )
        {
            ins.reset();
            ins.bind( 1, entityKind );
            ins.bind( 2, id );
            ins.bind( 3, tag );
            if ( !ins.step() )
            {
                m_impl->rollbackWrite();
                return Result<qint64>::failure( govDiag( QStringLiteral( "store.bulk_tag" ),
                                                         QStringLiteral( "bulk tag failed for %1: %2" )
                                                             .arg( id, m_impl->lastError ) ) );
            }
            touched += sqlite3_changes( m_impl->db );
        }
    }
    if ( !m_impl->commitWrite() )
        return Result<qint64>::failure( govDiag( QStringLiteral( "store.commit" ),
                                                 m_impl->lastError.isEmpty() ? QStringLiteral( "transaction commit failed" )
                                                                             : m_impl->lastError ) );
    return Result<qint64>::success( touched );
}

// --- datasets ---------------------------------------------------------------

Result<void> GovernanceStore::upsertDataset( const DatasetRecord &dataset )
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    if ( !m_impl || m_impl->readOnly )
        return Result<void>::failure( govDiag( QStringLiteral( "store.unavailable" ), QStringLiteral( "store not writable" ) ) );
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    if ( !m_impl->beginWrite() )
        return Result<void>::failure( govDiag( QStringLiteral( "store.begin" ), m_impl->lastError ) );
    {
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        const QString idText = dataset.id.toString();
        Stmt up( m_impl->db,
            "INSERT INTO datasets(dataset_id, kind, name, revision, status, metadata_json, created_ms, updated_ms)"
            " VALUES(?,?,?,?,?,?,?,?)"
            " ON CONFLICT(dataset_id) DO UPDATE SET kind=excluded.kind, name=excluded.name,"
            " revision=excluded.revision, status=excluded.status, metadata_json=excluded.metadata_json,"
            " updated_ms=excluded.updated_ms" );
        Stmt clear( m_impl->db, "DELETE FROM dataset_members WHERE dataset_id=?" );
        Stmt ins( m_impl->db, "INSERT OR REPLACE INTO dataset_members(dataset_id, asset_id, position) VALUES(?,?,?)" );
        Stmt fix( m_impl->db, "UPDATE datasets SET created_ms=? WHERE dataset_id=? AND created_ms=0" );
        if ( !up || !clear || !ins || !fix )
        {
            m_impl->rollbackWrite();
            return Result<void>::failure( govDiag( QStringLiteral( "store.prepare" ), QStringLiteral( "dataset prepare failed" ) ) );
        }
        up.bind( 1, idText );
        up.bind( 2, datasetKindToString( dataset.kind ) );
        up.bind( 3, dataset.header.name );
        up.bind( 4, static_cast<qint64>( dataset.header.revision ) );
        up.bind( 5, QString() );
        up.bind( 6, jsonToText( dataset.header.metadata ) );
        up.bind( 7, now );
        up.bind( 8, now );
        if ( !up.step() )
        {
            m_impl->rollbackWrite();
            return Result<void>::failure( govDiag( QStringLiteral( "store.upsert_dataset" ), QStringLiteral( "dataset upsert failed" ) ) );
        }
        fix.bind( 1, now );
        fix.bind( 2, idText );
        if ( !fix.step() )
        {
            m_impl->rollbackWrite();
            return Result<void>::failure( govDiag( QStringLiteral( "store.upsert_dataset" ), QStringLiteral( "dataset created_ms fixup failed" ) ) );
        }
        clear.bind( 1, idText );
        if ( !clear.step() )
        {
            m_impl->rollbackWrite();
            return Result<void>::failure( govDiag( QStringLiteral( "store.upsert_dataset" ), QStringLiteral( "dataset member clear failed" ) ) );
        }
        int position = 0;
        for ( const QString &member : dataset.memberAssetIds )
        {
            ins.reset();
            ins.bind( 1, idText );
            ins.bind( 2, member );
            ins.bind( 3, position++ );
            if ( !ins.step() )
            {
                m_impl->rollbackWrite();
                return Result<void>::failure( govDiag( QStringLiteral( "store.upsert_dataset" ),
                                                       QStringLiteral( "dataset member %1 insert failed" ).arg( member ) ) );
            }
        }
        // Dataset tags have no tags_json column: the relational table IS the
        // only tags store, and query()'s dataset tag filter reads it (#2165).
        if ( !syncEntityTags( m_impl->db, QStringLiteral( "dataset" ), idText,
                              dataset.header.tags, &m_impl->lastError ) )
        {
            m_impl->rollbackWrite();
            return Result<void>::failure( govDiag( QStringLiteral( "store.upsert_dataset" ),
                                                   QStringLiteral( "dataset tag sync failed: %1" )
                                                       .arg( m_impl->lastError ) ) );
        }
    }
    if ( !m_impl->commitWrite() )
        return Result<void>::failure( govDiag( QStringLiteral( "store.commit" ),
                                               m_impl->lastError.isEmpty() ? QStringLiteral( "transaction commit failed" )
                                                                           : m_impl->lastError ) );
    return Result<void>::success();
}

Result<void> GovernanceStore::removeDataset( const QString &datasetId )
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    if ( !m_impl || m_impl->readOnly )
        return Result<void>::failure( govDiag( QStringLiteral( "store.unavailable" ), QStringLiteral( "store not writable" ) ) );
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    if ( !m_impl->beginWrite() )
        return Result<void>::failure( govDiag( QStringLiteral( "store.begin" ), m_impl->lastError ) );
    {
        Stmt d( m_impl->db, "DELETE FROM datasets WHERE dataset_id=?" );
        Stmt m( m_impl->db, "DELETE FROM dataset_members WHERE dataset_id=?" );
        // The upsert mirrors header tags into the relational table (#2165);
        // a removed entity must not leave queryable tag rows behind.
        Stmt t( m_impl->db, "DELETE FROM tags WHERE entity_kind='dataset' AND entity_id=?" );
        if ( !d || !m || !t )
        {
            m_impl->rollbackWrite();
            return Result<void>::failure( govDiag( QStringLiteral( "store.prepare" ), QStringLiteral( "dataset remove prepare failed" ) ) );
        }
        d.bind( 1, datasetId );
        if ( !d.step() )
        {
            m_impl->rollbackWrite();
            return Result<void>::failure( govDiag( QStringLiteral( "store.remove_dataset" ),
                                                   QStringLiteral( "dataset delete failed for %1" ).arg( datasetId ) ) );
        }
        const bool removed = sqlite3_changes( m_impl->db ) > 0;
        t.bind( 1, datasetId );
        if ( !t.step() )
        {
            m_impl->rollbackWrite();
            return Result<void>::failure( govDiag( QStringLiteral( "store.remove_dataset" ),
                                                   QStringLiteral( "dataset tag delete failed for %1" ).arg( datasetId ) ) );
        }
        m.bind( 1, datasetId );
        if ( !m.step() )
        {
            m_impl->rollbackWrite();
            return Result<void>::failure( govDiag( QStringLiteral( "store.remove_dataset" ),
                                                   QStringLiteral( "dataset member delete failed for %1" ).arg( datasetId ) ) );
        }
        if ( !m_impl->commitWrite() )
            return Result<void>::failure( govDiag( QStringLiteral( "store.commit" ),
                                                   m_impl->lastError.isEmpty() ? QStringLiteral( "transaction commit failed" )
                                                                               : m_impl->lastError ) );
        if ( !removed )
            return Result<void>::failure( govDiag( QStringLiteral( "store.unknown_dataset" ),
                                                   QStringLiteral( "no dataset %1" ).arg( datasetId ) ) );
    }
    return Result<void>::success();
}

std::optional<DatasetRecord> GovernanceStore::datasetById( const QString &datasetId ) const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    if ( !m_impl || datasetId.isEmpty() )
        return std::nullopt;
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    Stmt s( m_impl->db, "SELECT dataset_id, kind, name, revision, status, metadata_json, created_ms, updated_ms"
                        " FROM datasets WHERE dataset_id=?" );
    if ( !s )
        return std::nullopt;
    s.bind( 1, datasetId );
    if ( !s.stepRow() )
        return std::nullopt;
    return m_impl->readDataset( s );
}

QVector<DatasetRecord> GovernanceStore::datasets( qint64 limit ) const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    QVector<DatasetRecord> out;
    if ( !m_impl )
        return out;
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    m_impl->stepFailed = false; // R15-B: per-call scan status
    const bool bounded = limit > 0;
    Stmt s( m_impl->db, bounded
            ? "SELECT dataset_id, kind, name, revision, status, metadata_json, created_ms, updated_ms"
              " FROM datasets ORDER BY updated_ms DESC, dataset_id LIMIT ?"
            : "SELECT dataset_id, kind, name, revision, status, metadata_json, created_ms, updated_ms"
              " FROM datasets ORDER BY updated_ms DESC, dataset_id" );
    if ( !s )
    {
        // ADR 0224 #1 (review F5): a prepare failure (dropped/damaged table)
        // must classify the section as scan-failed too — otherwise the
        // workspace serialization reports a COMPLETE document with the
        // section silently empty.
        m_impl->notePrepareFailed( "datasets" );
        return out;
    }
    if ( bounded )
        s.bind( 1, std::clamp<qint64>( limit, 1, kMaxPageSize ) );
    while ( s.stepRow() )
        out.append( m_impl->readDataset( s ) );
    m_impl->noteScan( s, "datasets" ); // R15-B (B07 tail)
    return out;
}

// --- results ----------------------------------------------------------------

Result<void> GovernanceStore::upsertResult( const ResultRecord &result )
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    if ( !m_impl || m_impl->readOnly )
        return Result<void>::failure( govDiag( QStringLiteral( "store.unavailable" ), QStringLiteral( "store not writable" ) ) );
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    if ( !m_impl->beginWrite() )
        return Result<void>::failure( govDiag( QStringLiteral( "store.begin" ), m_impl->lastError ) );
    {
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        const QString idText = result.id.toString();
        Stmt up( m_impl->db,
            "INSERT INTO results(result_id, semantic_type, name, status, revision, producer_json, run_id,"
            " metrics_json, quality_json, metadata_json, tags_json, superseded_by, validation_notes,"
            " created_ms, updated_ms) VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)"
            " ON CONFLICT(result_id) DO UPDATE SET semantic_type=excluded.semantic_type,"
            " name=excluded.name, status=excluded.status, revision=excluded.revision,"
            " producer_json=excluded.producer_json, run_id=excluded.run_id,"
            " metrics_json=excluded.metrics_json, quality_json=excluded.quality_json,"
            " metadata_json=excluded.metadata_json, tags_json=excluded.tags_json,"
            " superseded_by=excluded.superseded_by, validation_notes=excluded.validation_notes,"
            " updated_ms=excluded.updated_ms" );
        Stmt clearIn( m_impl->db, "DELETE FROM result_inputs WHERE result_id=?" );
        Stmt insIn( m_impl->db, "INSERT OR REPLACE INTO result_inputs(result_id, asset_id, revision, role) VALUES(?,?,?,?)" );
        Stmt clearArt( m_impl->db, "DELETE FROM result_artifacts WHERE result_id=?" );
        Stmt insArt( m_impl->db, "INSERT OR REPLACE INTO result_artifacts(result_id, path, role, digest, size_bytes) VALUES(?,?,?,?,?)" );
        Stmt fix( m_impl->db, "UPDATE results SET created_ms=? WHERE result_id=? AND created_ms=0" );
        if ( !up || !clearIn || !insIn || !clearArt || !insArt || !fix )
        {
            m_impl->rollbackWrite();
            return Result<void>::failure( govDiag( QStringLiteral( "store.prepare" ), QStringLiteral( "result prepare failed" ) ) );
        }
        up.bind( 1, idText );
        up.bind( 2, resultSemanticTypeToString( result.semanticType ) );
        up.bind( 3, result.header.name );
        up.bind( 4, resultStatusToString( result.status ) );
        up.bind( 5, static_cast<qint64>( result.header.revision ) );
        up.bind( 6, jsonToText( result.producer ) );
        up.bind( 7, result.producer.value( QLatin1String( "runId" ) ).toString() );
        up.bind( 8, jsonToText( result.metrics ) );
        up.bind( 9, jsonToText( result.quality ) );
        up.bind( 10, jsonToText( result.header.metadata ) );
        up.bind( 11, tagsToText( result.header.tags ) );
        up.bind( 12, result.supersededBy );
        up.bind( 13, result.validationNotes );
        up.bind( 14, now );
        up.bind( 15, now );
        if ( !up.step() )
        {
            m_impl->rollbackWrite();
            return Result<void>::failure( govDiag( QStringLiteral( "store.upsert_result" ), QStringLiteral( "result upsert failed" ) ) );
        }
        fix.bind( 1, now );
        fix.bind( 2, idText );
        if ( !fix.step() )
        {
            m_impl->rollbackWrite();
            return Result<void>::failure( govDiag( QStringLiteral( "store.upsert_result" ), QStringLiteral( "result created_ms fixup failed" ) ) );
        }
        clearIn.bind( 1, idText );
        if ( !clearIn.step() )
        {
            m_impl->rollbackWrite();
            return Result<void>::failure( govDiag( QStringLiteral( "store.upsert_result" ), QStringLiteral( "result input clear failed" ) ) );
        }
        for ( const ResultInput &in : result.inputs )
        {
            insIn.reset();
            insIn.bind( 1, idText );
            insIn.bind( 2, in.assetId );
            insIn.bind( 3, static_cast<qint64>( in.revision ) );
            insIn.bind( 4, in.role );
            if ( !insIn.step() )
            {
                m_impl->rollbackWrite();
                return Result<void>::failure( govDiag( QStringLiteral( "store.upsert_result" ),
                                                       QStringLiteral( "result input %1 insert failed" ).arg( in.assetId ) ) );
            }
        }
        clearArt.bind( 1, idText );
        if ( !clearArt.step() )
        {
            m_impl->rollbackWrite();
            return Result<void>::failure( govDiag( QStringLiteral( "store.upsert_result" ), QStringLiteral( "result artifact clear failed" ) ) );
        }
        for ( const ResultArtifact &art : result.artifacts )
        {
            insArt.reset();
            insArt.bind( 1, idText );
            insArt.bind( 2, art.path );
            insArt.bind( 3, art.role );
            insArt.bind( 4, art.contentDigest );
            insArt.bind( 5, art.sizeBytes );
            if ( !insArt.step() )
            {
                m_impl->rollbackWrite();
                return Result<void>::failure( govDiag( QStringLiteral( "store.upsert_result" ),
                                                       QStringLiteral( "result artifact %1 insert failed" ).arg( art.path ) ) );
            }
        }
        if ( !syncEntityTags( m_impl->db, QStringLiteral( "result" ), idText,
                              result.header.tags, &m_impl->lastError ) )
        {
            m_impl->rollbackWrite();
            return Result<void>::failure( govDiag( QStringLiteral( "store.upsert_result" ),
                                                   QStringLiteral( "result tag sync failed: %1" )
                                                       .arg( m_impl->lastError ) ) );
        }
    }
    if ( !m_impl->commitWrite() )
        return Result<void>::failure( govDiag( QStringLiteral( "store.commit" ),
                                               m_impl->lastError.isEmpty() ? QStringLiteral( "transaction commit failed" )
                                                                           : m_impl->lastError ) );
    return Result<void>::success();
}

Result<void> GovernanceStore::removeResult( const QString &resultId )
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    if ( !m_impl || m_impl->readOnly )
        return Result<void>::failure( govDiag( QStringLiteral( "store.unavailable" ), QStringLiteral( "store not writable" ) ) );
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    if ( !m_impl->beginWrite() )
        return Result<void>::failure( govDiag( QStringLiteral( "store.begin" ), m_impl->lastError ) );
    {
        Stmt r( m_impl->db, "DELETE FROM results WHERE result_id=?" );
        Stmt i( m_impl->db, "DELETE FROM result_inputs WHERE result_id=?" );
        Stmt a( m_impl->db, "DELETE FROM result_artifacts WHERE result_id=?" );
        // The upsert mirrors header tags into the relational table (#2165);
        // a removed entity must not leave queryable tag rows behind.
        Stmt t( m_impl->db, "DELETE FROM tags WHERE entity_kind='result' AND entity_id=?" );
        if ( !r || !i || !a || !t )
        {
            m_impl->rollbackWrite();
            return Result<void>::failure( govDiag( QStringLiteral( "store.prepare" ), QStringLiteral( "result remove prepare failed" ) ) );
        }
        r.bind( 1, resultId );
        if ( !r.step() )
        {
            m_impl->rollbackWrite();
            return Result<void>::failure( govDiag( QStringLiteral( "store.remove_result" ),
                                                   QStringLiteral( "result delete failed for %1" ).arg( resultId ) ) );
        }
        const bool removed = sqlite3_changes( m_impl->db ) > 0;
        t.bind( 1, resultId );
        if ( !t.step() )
        {
            m_impl->rollbackWrite();
            return Result<void>::failure( govDiag( QStringLiteral( "store.remove_result" ),
                                                   QStringLiteral( "result tag delete failed for %1" ).arg( resultId ) ) );
        }
        i.bind( 1, resultId );
        if ( !i.step() )
        {
            m_impl->rollbackWrite();
            return Result<void>::failure( govDiag( QStringLiteral( "store.remove_result" ),
                                                   QStringLiteral( "result input delete failed for %1" ).arg( resultId ) ) );
        }
        a.bind( 1, resultId );
        if ( !a.step() )
        {
            m_impl->rollbackWrite();
            return Result<void>::failure( govDiag( QStringLiteral( "store.remove_result" ),
                                                   QStringLiteral( "result artifact delete failed for %1" ).arg( resultId ) ) );
        }
        if ( !m_impl->commitWrite() )
            return Result<void>::failure( govDiag( QStringLiteral( "store.commit" ),
                                                   m_impl->lastError.isEmpty() ? QStringLiteral( "transaction commit failed" )
                                                                               : m_impl->lastError ) );
        if ( !removed )
            return Result<void>::failure( govDiag( QStringLiteral( "store.unknown_result" ),
                                                   QStringLiteral( "no result %1" ).arg( resultId ) ) );
    }
    return Result<void>::success();
}

std::optional<ResultRecord> GovernanceStore::resultById( const QString &resultId ) const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    if ( !m_impl || resultId.isEmpty() )
        return std::nullopt;
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    Stmt s( m_impl->db, "SELECT result_id, semantic_type, name, status, revision, producer_json, run_id,"
                        " metrics_json, quality_json, metadata_json, tags_json, superseded_by,"
                        " validation_notes, created_ms, updated_ms FROM results WHERE result_id=?" );
    if ( !s )
        return std::nullopt;
    s.bind( 1, resultId );
    if ( !s.stepRow() )
        return std::nullopt;
    return m_impl->readResult( s );
}

QVector<ResultRecord> GovernanceStore::results( qint64 limit ) const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    QVector<ResultRecord> out;
    if ( !m_impl )
        return out;
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    m_impl->stepFailed = false; // R15-B: per-call scan status
    const bool bounded = limit > 0;
    Stmt s( m_impl->db, bounded
            ? "SELECT result_id, semantic_type, name, status, revision, producer_json, run_id,"
              " metrics_json, quality_json, metadata_json, tags_json, superseded_by,"
              " validation_notes, created_ms, updated_ms FROM results"
              " ORDER BY updated_ms DESC, result_id LIMIT ?"
            : "SELECT result_id, semantic_type, name, status, revision, producer_json, run_id,"
              " metrics_json, quality_json, metadata_json, tags_json, superseded_by,"
              " validation_notes, created_ms, updated_ms FROM results"
              " ORDER BY updated_ms DESC, result_id" );
    if ( !s )
    {
        // ADR 0224 #1 (review F5): a prepare failure (dropped/damaged table)
        // must classify the section as scan-failed too — otherwise the
        // workspace serialization reports a COMPLETE document with the
        // section silently empty.
        m_impl->notePrepareFailed( "results" );
        return out;
    }
    if ( bounded )
        s.bind( 1, std::clamp<qint64>( limit, 1, kMaxPageSize ) );
    while ( s.stepRow() )
        out.append( m_impl->readResult( s ) );
    m_impl->noteScan( s, "results" ); // R15-B (B07 tail)
    return out;
}

QVector<ResultRecord> GovernanceStore::resultsDependingOnAsset( const QString &assetId ) const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    QVector<ResultRecord> out;
    if ( !m_impl || assetId.isEmpty() )
        return out;
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    m_impl->stepFailed = false; // R15-B: per-call scan status
    Stmt s( m_impl->db,
            "SELECT DISTINCT r.result_id, r.semantic_type, r.name, r.status, r.revision, r.producer_json,"
            " r.run_id, r.metrics_json, r.quality_json, r.metadata_json, r.tags_json, r.superseded_by,"
            " r.validation_notes, r.created_ms, r.updated_ms FROM results r"
            " JOIN result_inputs i ON i.result_id=r.result_id WHERE i.asset_id=?" );
    if ( !s )
        return out;
    s.bind( 1, assetId );
    while ( s.stepRow() )
        out.append( m_impl->readResult( s ) );
    m_impl->noteScan( s, "resultsDependingOnAsset" ); // R15-B (B07 tail)
    return out;
}

QVector<ResultRecord> GovernanceStore::resultsDependingOnAssets( const QStringList &assetIds ) const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    QVector<ResultRecord> out;
    if ( !m_impl || assetIds.isEmpty() )
        return out;
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    m_impl->stepFailed = false; // R15-B: per-call scan status
    // IN-lists are chunked at 500 (SQLite var limit headroom): the caller
    // passes a width-unbounded downstream set, and a single oversized
    // statement would fail to PREPARE past the engine's host-parameter limit
    // (999 on old builds, 32766/250000 on newer ones) — silently answering
    // "nothing depends on these assets". A result may consume inputs from
    // different chunks, so hits are deduplicated by id (first-seen order).
    constexpr int kChunkSize = 500;
    QSet<QString> seen;
    for ( int base = 0; base < assetIds.size(); base += kChunkSize )
    {
        const int count = qMin( kChunkSize, static_cast<int>( assetIds.size() ) - base );
        QStringList placeholders;
        for ( int i = 0; i < count; ++i )
            placeholders.append( QStringLiteral( "?" ) );
        Stmt s( m_impl->db,
                QStringLiteral( "SELECT DISTINCT r.result_id, r.semantic_type, r.name, r.status,"
                                " r.revision, r.producer_json, r.run_id, r.metrics_json,"
                                " r.quality_json, r.metadata_json, r.tags_json, r.superseded_by,"
                                " r.validation_notes, r.created_ms, r.updated_ms"
                                " FROM results r JOIN result_inputs i ON i.result_id=r.result_id"
                                " WHERE i.asset_id IN (%1)" ).arg( placeholders.join( QLatin1Char( ',' ) ) ) );
        if ( !s )
        {
            // Connection-level failure (OOM/corruption/schema loss): never
            // report chunks 0..N-1 as if they were the complete impact set.
            // The vector return type has no error channel, so fail closed
            // and expose the failure through stepFailed().
            m_impl->notePrepareFailed( "resultsDependingOnAssets" );
            return {};
        }
        int idx = 1;
        for ( int i = 0; i < count; ++i )
            s.bind( idx++, assetIds.at( base + i ) );
        while ( s.stepRow() )
        {
            const QString id = s.text( 0 );
            if ( seen.contains( id ) )
                continue;
            seen.insert( id );
            out.append( m_impl->readResult( s ) );
        }
        m_impl->noteScan( s, "resultsDependingOnAssets" ); // R15-B (B07 tail)
    }
    return out;
}

QVector<ResultRecord> GovernanceStore::orphanResults( qint64 limit ) const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    // An orphan result has neither a producing run row nor a registered
    // producing operator anchor in its producer JSON — and, truthfully
    // (issue #754), a run that FAILED/CANCELED/INTERRUPTED no longer
    // intentionally anchors its partial outputs either.
    QVector<ResultRecord> out;
    if ( !m_impl )
        return out;
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    m_impl->stepFailed = false; // R15-B: per-call scan status
    Stmt s( m_impl->db,
            "SELECT r.result_id, r.semantic_type, r.name, r.status, r.revision, r.producer_json,"
            " r.run_id, r.metrics_json, r.quality_json, r.metadata_json, r.tags_json, r.superseded_by,"
            " r.validation_notes, r.created_ms, r.updated_ms FROM results r"
            " LEFT JOIN runs ru ON ru.run_id=r.run_id"
            " WHERE (r.run_id<>'' AND (ru.run_id IS NULL OR ru.state IN"
            " (" GOV_ORPHAN_RUN_STATES ")))"
            // A run-less result has no JOIN anchor to fail; it is an orphan
            // unless its producer names an operator (checked below, since
            // SQLite JSON1 support is not guaranteed). #2165: the previous
            // r.run_id<>'' filter excluded these rows entirely, so health
            // reported zero orphans while dangling provenance existed.
            " OR r.run_id=''"
            " ORDER BY r.updated_ms DESC LIMIT ?" );
    if ( !s )
        return out;
    s.bind( 1, limit > 0 ? limit : -1 );
    while ( s.stepRow() )
    {
        const QString storedRunId = s.text( 6 );
        const ResultRecord result = m_impl->readResult( s );
        if ( storedRunId.isEmpty()
             && !result.producer.value( QLatin1String( "operatorId" ) ).toString().isEmpty() )
            continue; // producer anchor present: not an orphan
        out.append( result );
    }
    m_impl->noteScan( s, "orphanResults" ); // R15-B (B07 tail)
    return out;
}

// --- runs -------------------------------------------------------------------

Result<void> GovernanceStore::upsertRun( const RunRecord &run )
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    if ( !m_impl || m_impl->readOnly )
        return Result<void>::failure( govDiag( QStringLiteral( "store.unavailable" ), QStringLiteral( "store not writable" ) ) );
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    if ( !m_impl->beginWrite() )
        return Result<void>::failure( govDiag( QStringLiteral( "store.begin" ), m_impl->lastError ) );
    {
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        Stmt up( m_impl->db,
            "INSERT INTO runs(run_id, workflow_id, state, name, started_ms, finished_ms, definition_json,"
            " summary_json, metadata_json, tags_json, updated_ms) VALUES(?,?,?,?,?,?,?,?,?,?,?)"
            " ON CONFLICT(run_id) DO UPDATE SET workflow_id=excluded.workflow_id, state=excluded.state,"
            " name=excluded.name, started_ms=excluded.started_ms, finished_ms=excluded.finished_ms,"
            " definition_json=excluded.definition_json, summary_json=excluded.summary_json,"
            " metadata_json=excluded.metadata_json, tags_json=excluded.tags_json,"
            " updated_ms=excluded.updated_ms" );
        if ( !up )
        {
            m_impl->rollbackWrite();
            return Result<void>::failure( govDiag( QStringLiteral( "store.prepare" ), QStringLiteral( "run prepare failed" ) ) );
        }
        up.bind( 1, run.id );
        up.bind( 2, run.workflowId );
        up.bind( 3, run.state );
        up.bind( 4, run.header.name );
        up.bind( 5, run.startedMs );
        up.bind( 6, run.finishedMs );
        up.bind( 7, jsonToText( run.definition ) );
        up.bind( 8, jsonToText( run.summary ) );
        up.bind( 9, jsonToText( run.header.metadata ) );
        up.bind( 10, tagsToText( run.header.tags ) );
        up.bind( 11, now );
        if ( !up.step() )
        {
            m_impl->rollbackWrite();
            return Result<void>::failure( govDiag( QStringLiteral( "store.upsert_run" ), QStringLiteral( "run upsert failed" ) ) );
        }
        if ( !syncEntityTags( m_impl->db, QStringLiteral( "run" ), run.id,
                              run.header.tags, &m_impl->lastError ) )
        {
            m_impl->rollbackWrite();
            return Result<void>::failure( govDiag( QStringLiteral( "store.upsert_run" ),
                                                   QStringLiteral( "run tag sync failed: %1" )
                                                       .arg( m_impl->lastError ) ) );
        }
        // Insert links the record carries. Do not delete existing rows: a
        // state transition often upserts a run with an empty output list,
        // and document restore already cleared run_outputs in this transaction.
        Stmt link( m_impl->db, "INSERT OR IGNORE INTO run_outputs(run_id, asset_id) VALUES(?,?)" );
        if ( !link )
        {
            m_impl->rollbackWrite();
            return Result<void>::failure( govDiag( QStringLiteral( "store.prepare" ),
                                                   QStringLiteral( "run outputs prepare failed" ) ) );
        }
        for ( const QString &assetId : run.outputAssetIds )
        {
            if ( assetId.isEmpty() )
                continue;
            link.reset();
            link.bind( 1, run.id );
            link.bind( 2, assetId );
            if ( !link.step() )
            {
                m_impl->rollbackWrite();
                return Result<void>::failure( govDiag( QStringLiteral( "store.upsert_run" ),
                                                       QStringLiteral( "run output %1 write failed: %2" )
                                                           .arg( assetId, link.error() ) ) );
            }
        }
    }
    if ( !m_impl->commitWrite() )
        return Result<void>::failure( govDiag( QStringLiteral( "store.commit" ),
                                               m_impl->lastError.isEmpty() ? QStringLiteral( "transaction commit failed" )
                                                                           : m_impl->lastError ) );
    return Result<void>::success();
}

std::optional<RunRecord> GovernanceStore::runById( const QString &runId ) const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    if ( !m_impl || runId.isEmpty() )
        return std::nullopt;
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    Stmt s( m_impl->db, "SELECT run_id, workflow_id, state, name, started_ms, finished_ms, definition_json,"
                        " summary_json, metadata_json, tags_json, updated_ms FROM runs WHERE run_id=?" );
    if ( !s )
        return std::nullopt;
    s.bind( 1, runId );
    if ( !s.stepRow() )
        return std::nullopt;
    return m_impl->readRun( s );
}

QVector<RunRecord> GovernanceStore::runs( qint64 limit ) const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    QVector<RunRecord> out;
    if ( !m_impl )
        return out;
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    m_impl->stepFailed = false; // R15-B: per-call scan status
    const bool bounded = limit > 0;
    Stmt s( m_impl->db, bounded
            ? "SELECT run_id, workflow_id, state, name, started_ms, finished_ms, definition_json,"
              " summary_json, metadata_json, tags_json, updated_ms FROM runs"
              " ORDER BY updated_ms DESC, run_id LIMIT ?"
            : "SELECT run_id, workflow_id, state, name, started_ms, finished_ms, definition_json,"
              " summary_json, metadata_json, tags_json, updated_ms FROM runs"
              " ORDER BY updated_ms DESC, run_id" );
    if ( !s )
    {
        // ADR 0224 #1 (review F5): a prepare failure (dropped/damaged table)
        // must classify the section as scan-failed too — otherwise the
        // workspace serialization reports a COMPLETE document with the
        // section silently empty.
        m_impl->notePrepareFailed( "runs" );
        return out;
    }
    if ( bounded )
        s.bind( 1, std::clamp<qint64>( limit, 1, kMaxPageSize ) );
    while ( s.stepRow() )
        out.append( m_impl->readRun( s ) );
    m_impl->noteScan( s, "runs" ); // R15-B (B07 tail)
    return out;
}

Result<void> GovernanceStore::addRunOutputs( const QVector<QPair<QString, QString>> &pairs )
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    if ( !m_impl || m_impl->readOnly )
        return Result<void>::failure( govDiag( QStringLiteral( "store.unavailable" ), QStringLiteral( "store not writable" ) ) );
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    if ( !m_impl->beginWrite() )
        return Result<void>::failure( govDiag( QStringLiteral( "store.begin" ), m_impl->lastError ) );
    {
        Stmt s( m_impl->db, "INSERT OR IGNORE INTO run_outputs(run_id, asset_id) VALUES(?,?)" );
        if ( !s )
        {
            m_impl->rollbackWrite();
            return Result<void>::failure( govDiag( QStringLiteral( "store.prepare" ), QStringLiteral( "run outputs prepare failed" ) ) );
        }
        for ( const QPair<QString, QString> &pair : pairs )
        {
            s.reset();
            s.bind( 1, pair.first );
            s.bind( 2, pair.second );
            if ( !s.step() )
            {
                m_impl->rollbackWrite();
                return Result<void>::failure( govDiag( QStringLiteral( "store.add_run_outputs" ),
                                                       QStringLiteral( "run output %1→%2 write failed: %3" )
                                                           .arg( pair.first, pair.second, m_impl->lastError ) ) );
            }
        }
    }
    if ( !m_impl->commitWrite() )
        return Result<void>::failure( govDiag( QStringLiteral( "store.commit" ),
                                               m_impl->lastError.isEmpty() ? QStringLiteral( "transaction commit failed" )
                                                                           : m_impl->lastError ) );
    return Result<void>::success();
}

Result<void> GovernanceStore::linkRunOutput( const QString &runId, const QString &assetId )
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    if ( !m_impl || m_impl->readOnly || runId.isEmpty() || assetId.isEmpty() )
        return Result<void>::failure( govDiag( QStringLiteral( "store.unavailable" ), QStringLiteral( "store not writable" ) ) );
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    Stmt s( m_impl->db, "INSERT OR IGNORE INTO run_outputs(run_id, asset_id) VALUES(?,?)" );
    if ( !s )
        return Result<void>::failure( govDiag( QStringLiteral( "store.prepare" ), QStringLiteral( "run output link prepare failed" ) ) );
    s.bind( 1, runId );
    s.bind( 2, assetId );
    if ( !m_impl->beginWrite() )
        return Result<void>::failure( govDiag( QStringLiteral( "store.begin" ), m_impl->lastError ) );
    if ( !s.step() || !m_impl->commitWrite() )
    {
        m_impl->rollbackWrite();
        return Result<void>::failure( govDiag( QStringLiteral( "store.link_run_output" ),
                                               QStringLiteral( "run output link failed: %1" )
                                                   .arg( m_impl->lastError.isEmpty() ? QStringLiteral( "step failed" ) : m_impl->lastError ) ) );
    }
    return Result<void>::success();
}

// --- experiments ------------------------------------------------------------

Result<void> GovernanceStore::upsertExperiment( const ExperimentRecord &experiment )
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    if ( !m_impl || m_impl->readOnly )
        return Result<void>::failure( govDiag( QStringLiteral( "store.unavailable" ), QStringLiteral( "store not writable" ) ) );
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    if ( !m_impl->beginWrite() )
        return Result<void>::failure( govDiag( QStringLiteral( "store.begin" ), m_impl->lastError ) );
    {
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        const QString idText = experiment.id.toString();
        Stmt up( m_impl->db,
            "INSERT INTO experiments(experiment_id, name, objective, metadata_json, tags_json, created_ms, updated_ms)"
            " VALUES(?,?,?,?,?,?,?)"
            " ON CONFLICT(experiment_id) DO UPDATE SET name=excluded.name, objective=excluded.objective,"
            " metadata_json=excluded.metadata_json, tags_json=excluded.tags_json, updated_ms=excluded.updated_ms" );
        Stmt clearV( m_impl->db, "DELETE FROM experiment_variants WHERE experiment_id=?" );
        Stmt insV( m_impl->db, "INSERT OR REPLACE INTO experiment_variants(experiment_id, variant_key, variant_json) VALUES(?,?,?)" );
        Stmt clearR( m_impl->db, "DELETE FROM experiment_runs WHERE experiment_id=?" );
        Stmt insR( m_impl->db, "INSERT OR IGNORE INTO experiment_runs(experiment_id, run_id) VALUES(?,?)" );
        Stmt fix( m_impl->db, "UPDATE experiments SET created_ms=? WHERE experiment_id=? AND created_ms=0" );
        if ( !up || !clearV || !insV || !clearR || !insR || !fix )
        {
            m_impl->rollbackWrite();
            return Result<void>::failure( govDiag( QStringLiteral( "store.prepare" ), QStringLiteral( "experiment prepare failed" ) ) );
        }
        up.bind( 1, idText );
        up.bind( 2, experiment.header.name );
        up.bind( 3, experiment.objective );
        up.bind( 4, jsonToText( experiment.header.metadata ) );
        up.bind( 5, tagsToText( experiment.header.tags ) );
        up.bind( 6, now );
        up.bind( 7, now );
        if ( !up.step() )
        {
            m_impl->rollbackWrite();
            return Result<void>::failure( govDiag( QStringLiteral( "store.upsert_experiment" ), QStringLiteral( "experiment upsert failed" ) ) );
        }
        fix.bind( 1, now );
        fix.bind( 2, idText );
        if ( !fix.step() )
        {
            m_impl->rollbackWrite();
            return Result<void>::failure( govDiag( QStringLiteral( "store.upsert_experiment" ),
                                                   QStringLiteral( "experiment created_ms fixup failed" ) ) );
        }
        clearV.bind( 1, idText );
        if ( !clearV.step() )
        {
            m_impl->rollbackWrite();
            return Result<void>::failure( govDiag( QStringLiteral( "store.upsert_experiment" ),
                                                   QStringLiteral( "variant clear failed for %1: %2" ).arg( idText, m_impl->lastError ) ) );
        }
        for ( const ExperimentVariant &variant : experiment.variants )
        {
            insV.reset();
            insV.bind( 1, idText );
            insV.bind( 2, variant.key );
            insV.bind( 3, jsonToText( variant.value ) );
            if ( !insV.step() )
            {
                m_impl->rollbackWrite();
                return Result<void>::failure( govDiag( QStringLiteral( "store.upsert_experiment" ),
                                                       QStringLiteral( "variant %1 write failed: %2" ).arg( variant.key, m_impl->lastError ) ) );
            }
        }
        clearR.bind( 1, idText );
        if ( !clearR.step() )
        {
            m_impl->rollbackWrite();
            return Result<void>::failure( govDiag( QStringLiteral( "store.upsert_experiment" ),
                                                   QStringLiteral( "run clear failed for %1: %2" ).arg( idText, m_impl->lastError ) ) );
        }
        for ( const QString &runId : experiment.runIds )
        {
            insR.reset();
            insR.bind( 1, idText );
            insR.bind( 2, runId );
            if ( !insR.step() )
            {
                m_impl->rollbackWrite();
                return Result<void>::failure( govDiag( QStringLiteral( "store.upsert_experiment" ),
                                                       QStringLiteral( "run %1 link failed: %2" ).arg( runId, m_impl->lastError ) ) );
            }
        }
        if ( !syncEntityTags( m_impl->db, QStringLiteral( "experiment" ), idText,
                              experiment.header.tags, &m_impl->lastError ) )
        {
            m_impl->rollbackWrite();
            return Result<void>::failure( govDiag( QStringLiteral( "store.upsert_experiment" ),
                                                   QStringLiteral( "experiment tag sync failed: %1" )
                                                       .arg( m_impl->lastError ) ) );
        }
    }
    if ( !m_impl->commitWrite() )
        return Result<void>::failure( govDiag( QStringLiteral( "store.commit" ),
                                               m_impl->lastError.isEmpty() ? QStringLiteral( "transaction commit failed" )
                                                                           : m_impl->lastError ) );
    return Result<void>::success();
}

Result<void> GovernanceStore::removeExperiment( const QString &experimentId )
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    if ( !m_impl || m_impl->readOnly )
        return Result<void>::failure( govDiag( QStringLiteral( "store.unavailable" ), QStringLiteral( "store not writable" ) ) );
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    if ( !m_impl->beginWrite() )
        return Result<void>::failure( govDiag( QStringLiteral( "store.begin" ), m_impl->lastError ) );
    {
        Stmt e( m_impl->db, "DELETE FROM experiments WHERE experiment_id=?" );
        Stmt v( m_impl->db, "DELETE FROM experiment_variants WHERE experiment_id=?" );
        Stmt r( m_impl->db, "DELETE FROM experiment_runs WHERE experiment_id=?" );
        // The upsert mirrors header tags into the relational table (#2165);
        // a removed entity must not leave queryable tag rows behind.
        Stmt t( m_impl->db, "DELETE FROM tags WHERE entity_kind='experiment' AND entity_id=?" );
        if ( !e || !v || !r || !t )
        {
            m_impl->rollbackWrite();
            return Result<void>::failure( govDiag( QStringLiteral( "store.prepare" ), QStringLiteral( "experiment remove prepare failed" ) ) );
        }
        e.bind( 1, experimentId );
        if ( !e.step() )
        {
            m_impl->rollbackWrite();
            return Result<void>::failure( govDiag( QStringLiteral( "store.remove_experiment" ),
                                                   QStringLiteral( "experiment delete failed for %1: %2" ).arg( experimentId, m_impl->lastError ) ) );
        }
        const bool removed = sqlite3_changes( m_impl->db ) > 0;
        t.bind( 1, experimentId );
        if ( !t.step() )
        {
            m_impl->rollbackWrite();
            return Result<void>::failure( govDiag( QStringLiteral( "store.remove_experiment" ),
                                                   QStringLiteral( "tag delete failed for %1: %2" ).arg( experimentId, m_impl->lastError ) ) );
        }
        v.bind( 1, experimentId );
        if ( !v.step() )
        {
            m_impl->rollbackWrite();
            return Result<void>::failure( govDiag( QStringLiteral( "store.remove_experiment" ),
                                                   QStringLiteral( "variant delete failed for %1: %2" ).arg( experimentId, m_impl->lastError ) ) );
        }
        r.bind( 1, experimentId );
        if ( !r.step() )
        {
            m_impl->rollbackWrite();
            return Result<void>::failure( govDiag( QStringLiteral( "store.remove_experiment" ),
                                                   QStringLiteral( "run delete failed for %1: %2" ).arg( experimentId, m_impl->lastError ) ) );
        }
        if ( !m_impl->commitWrite() )
            return Result<void>::failure( govDiag( QStringLiteral( "store.commit" ),
                                                   m_impl->lastError.isEmpty() ? QStringLiteral( "transaction commit failed" )
                                                                               : m_impl->lastError ) );
        if ( !removed )
            return Result<void>::failure( govDiag( QStringLiteral( "store.unknown_experiment" ),
                                                   QStringLiteral( "no experiment %1" ).arg( experimentId ) ) );
    }
    return Result<void>::success();
}

std::optional<ExperimentRecord> GovernanceStore::experimentById( const QString &experimentId ) const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    if ( !m_impl || experimentId.isEmpty() )
        return std::nullopt;
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    Stmt s( m_impl->db, "SELECT experiment_id, name, objective, metadata_json, tags_json, created_ms, updated_ms"
                        " FROM experiments WHERE experiment_id=?" );
    if ( !s )
        return std::nullopt;
    s.bind( 1, experimentId );
    if ( !s.stepRow() )
        return std::nullopt;
    return m_impl->readExperiment( s );
}

QVector<ExperimentRecord> GovernanceStore::experiments( qint64 limit ) const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    QVector<ExperimentRecord> out;
    if ( !m_impl )
        return out;
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    m_impl->stepFailed = false; // R15-B: per-call scan status
    const bool bounded = limit > 0;
    Stmt s( m_impl->db, bounded
            ? "SELECT experiment_id, name, objective, metadata_json, tags_json, created_ms, updated_ms"
              " FROM experiments ORDER BY updated_ms DESC, experiment_id LIMIT ?"
            : "SELECT experiment_id, name, objective, metadata_json, tags_json, created_ms, updated_ms"
              " FROM experiments ORDER BY updated_ms DESC, experiment_id" );
    if ( !s )
    {
        // ADR 0224 #1 (review F5): a prepare failure (dropped/damaged table)
        // must classify the section as scan-failed too — otherwise the
        // workspace serialization reports a COMPLETE document with the
        // section silently empty.
        m_impl->notePrepareFailed( "experiments" );
        return out;
    }
    if ( bounded )
        s.bind( 1, std::clamp<qint64>( limit, 1, kMaxPageSize ) );
    while ( s.stepRow() )
        out.append( m_impl->readExperiment( s ) );
    m_impl->noteScan( s, "experiments" ); // R15-B (B07 tail)
    return out;
}

// --- lineage ----------------------------------------------------------------

Result<void> GovernanceStore::addLineageEdges( const QVector<LineageEdge> &edges, bool replaceOutgoing )
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    if ( !m_impl || m_impl->readOnly )
        return Result<void>::failure( govDiag( QStringLiteral( "store.unavailable" ), QStringLiteral( "store not writable" ) ) );
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    if ( !m_impl->beginWrite() )
        return Result<void>::failure( govDiag( QStringLiteral( "store.begin" ), m_impl->lastError ) );
    {
        if ( replaceOutgoing )
        {
            // Re-derivation reconciliation: an output's provenance is exactly
            // its current record, so superseded outgoing edges are removed in
            // the same transaction instead of accumulating (review P2-21).
            QSet<QString> outputs;
            for ( const LineageEdge &edge : edges )
                outputs.insert( edge.outputAssetId );
            Stmt del( m_impl->db, "DELETE FROM lineage_edges WHERE output_asset_id=?" );
            if ( !del )
            {
                m_impl->rollbackWrite();
                return Result<void>::failure( govDiag( QStringLiteral( "store.prepare" ), QStringLiteral( "lineage delete prepare failed" ) ) );
            }
            for ( const QString &output : outputs )
            {
                del.reset();
                del.bind( 1, output );
                if ( !del.step() )
                {
                    m_impl->rollbackWrite();
                    return Result<void>::failure( govDiag( QStringLiteral( "store.add_lineage" ),
                                                           QStringLiteral( "lineage delete failed for %1" ).arg( output ) ) );
                }
            }
        }
        Stmt ins( m_impl->db,
            "INSERT OR IGNORE INTO lineage_edges(output_asset_id, input_asset_id, input_revision,"
            " operator_id, run_id, step_id, fingerprint) VALUES(?,?,?,?,?,?,?)" );
        if ( !ins )
        {
            m_impl->rollbackWrite();
            return Result<void>::failure( govDiag( QStringLiteral( "store.prepare" ), QStringLiteral( "lineage prepare failed" ) ) );
        }
        for ( const LineageEdge &edge : edges )
        {
            ins.reset();
            ins.bind( 1, edge.outputAssetId );
            ins.bind( 2, edge.inputAssetId );
            ins.bind( 3, static_cast<qint64>( edge.inputRevision ) );
            ins.bind( 4, edge.operatorId );
            ins.bind( 5, edge.runId );
            ins.bind( 6, edge.stepId );
            ins.bind( 7, edge.fingerprint );
            if ( !ins.step() )
            {
                m_impl->rollbackWrite();
                return Result<void>::failure( govDiag( QStringLiteral( "store.add_lineage" ),
                                                       QStringLiteral( "lineage insert failed for %1" ).arg( edge.outputAssetId ) ) );
            }
        }
    }
    if ( !m_impl->commitWrite() )
        return Result<void>::failure( govDiag( QStringLiteral( "store.commit" ),
                                               m_impl->lastError.isEmpty() ? QStringLiteral( "transaction commit failed" )
                                                                           : m_impl->lastError ) );
    return Result<void>::success();
}

QVector<QVariantMap> GovernanceStore::lineageUpstream( const QString &assetId, int maxDepth ) const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    QVector<QVariantMap> out;
    if ( !m_impl || assetId.isEmpty() )
        return out;
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    m_impl->stepFailed = false; // R15-B: per-call scan status
    // UNION dedups (node, depth); GROUP BY node collapses depth duplicates a
    // cycle would otherwise produce; the root never re-enters its own result.
    Stmt s( m_impl->db,
            "WITH RECURSIVE up(node, depth) AS ("
            "  SELECT ?, 0"
            "  UNION"
            "  SELECT e.input_asset_id, up.depth+1 FROM lineage_edges e"
            "   JOIN up ON e.output_asset_id=up.node WHERE up.depth < ?"
            ") SELECT node, MIN(depth) FROM up WHERE depth>0 AND node<>? GROUP BY node ORDER BY MIN(depth), node" );
    if ( !s )
        return out;
    s.bind( 1, assetId );
    s.bind( 2, std::clamp( maxDepth, 1, 64 ) );
    s.bind( 3, assetId );
    while ( s.stepRow() )
    {
        QVariantMap row;
        row.insert( QStringLiteral( "assetId" ), s.text( 0 ) );
        row.insert( QStringLiteral( "depth" ), s.i64( 1 ) );
        out.append( row );
    }
    m_impl->noteScan( s, "lineageUpstream" ); // R15-B (B07 tail)
    return out;
}

QVector<QVariantMap> GovernanceStore::lineageDownstream( const QString &assetId, int maxDepth ) const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    QVector<QVariantMap> out;
    if ( !m_impl || assetId.isEmpty() )
        return out;
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    m_impl->stepFailed = false; // R15-B: per-call scan status
    // UNION dedups (node, depth); GROUP BY node collapses depth duplicates;
    // the root never re-enters its own result.
    Stmt s( m_impl->db,
            "WITH RECURSIVE down(node, depth) AS ("
            "  SELECT ?, 0"
            "  UNION"
            "  SELECT e.output_asset_id, down.depth+1 FROM lineage_edges e"
            "   JOIN down ON e.input_asset_id=down.node WHERE down.depth < ?"
            ") SELECT node, MIN(depth) FROM down WHERE depth>0 AND node<>? GROUP BY node ORDER BY MIN(depth), node" );
    if ( !s )
        return out;
    s.bind( 1, assetId );
    s.bind( 2, std::clamp( maxDepth, 1, 64 ) );
    s.bind( 3, assetId );
    while ( s.stepRow() )
    {
        QVariantMap row;
        row.insert( QStringLiteral( "assetId" ), s.text( 0 ) );
        row.insert( QStringLiteral( "depth" ), s.i64( 1 ) );
        out.append( row );
    }
    m_impl->noteScan( s, "lineageDownstream" ); // R15-B (B07 tail)
    return out;
}

QVector<GovernanceStore::LineageEdge> GovernanceStore::directEdges( const QString &assetId, bool outgoing, qint64 limit ) const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    QVector<LineageEdge> out;
    if ( !m_impl || assetId.isEmpty() )
        return out;
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    m_impl->stepFailed = false; // R15-B: per-call scan status
    Stmt s( m_impl->db, outgoing
            ? "SELECT output_asset_id, input_asset_id, input_revision, operator_id, run_id, step_id, fingerprint"
              " FROM lineage_edges WHERE output_asset_id=? LIMIT ?"
            : "SELECT output_asset_id, input_asset_id, input_revision, operator_id, run_id, step_id, fingerprint"
              " FROM lineage_edges WHERE input_asset_id=? LIMIT ?" );
    if ( !s )
        return out;
    s.bind( 1, assetId );
    s.bind( 2, limit > 0 ? limit : -1 );
    while ( s.stepRow() )
    {
        LineageEdge e;
        e.outputAssetId = s.text( 0 );
        e.inputAssetId = s.text( 1 );
        e.inputRevision = static_cast<quint64>( s.i64( 2 ) );
        e.operatorId = s.text( 3 );
        e.runId = s.text( 4 );
        e.stepId = s.text( 5 );
        e.fingerprint = s.text( 6 );
        out.append( e );
    }
    m_impl->noteScan( s, "directEdges" ); // R15-B (B07 tail)
    return out;
}

// --- smart collections -------------------------------------------------------

Result<void> GovernanceStore::upsertSmartCollection( const SmartCollectionRecord &collection )
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    if ( !m_impl || m_impl->readOnly )
        return Result<void>::failure( govDiag( QStringLiteral( "store.unavailable" ), QStringLiteral( "store not writable" ) ) );
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    QJsonArray array;
    for ( const SmartPredicate &p : collection.predicates )
    {
        QJsonObject o;
        o.insert( QStringLiteral( "field" ), p.field );
        o.insert( QStringLiteral( "op" ), p.op );
        o.insert( QStringLiteral( "value" ), p.value );
        array.append( o );
    }
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    Stmt s( m_impl->db,
        "INSERT INTO smart_collections(collection_id, name, predicate_json, metadata_json, created_ms, updated_ms)"
        " VALUES(?,?,?,?,?,?)"
        " ON CONFLICT(collection_id) DO UPDATE SET name=excluded.name,"
        " predicate_json=excluded.predicate_json, metadata_json=excluded.metadata_json,"
        " updated_ms=excluded.updated_ms" );
    if ( !s )
        return Result<void>::failure( govDiag( QStringLiteral( "store.prepare" ), QStringLiteral( "smart collection prepare failed" ) ) );
    const QString idText = collection.id.toString();
    s.bind( 1, idText );
    s.bind( 2, collection.header.name );
    s.bind( 3, jsonToText( QJsonObject{ { QLatin1String( "predicates" ), array } } ) );
    s.bind( 4, jsonToText( collection.header.metadata ) );
    s.bind( 5, now );
    s.bind( 6, now );
    if ( !m_impl->beginWrite() )
        return Result<void>::failure( govDiag( QStringLiteral( "store.begin" ), m_impl->lastError ) );
    const bool ok = s.step();
    if ( !m_impl->commitWrite() )
        return Result<void>::failure( govDiag( QStringLiteral( "store.commit" ),
                                               m_impl->lastError.isEmpty() ? QStringLiteral( "transaction commit failed" )
                                                                           : m_impl->lastError ) );
    if ( !ok )
        return Result<void>::failure( govDiag( QStringLiteral( "store.upsert_smart" ), QStringLiteral( "smart collection upsert failed" ) ) );
    return Result<void>::success();
}

Result<void> GovernanceStore::removeSmartCollection( const QString &collectionId )
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    if ( !m_impl || m_impl->readOnly )
        return Result<void>::failure( govDiag( QStringLiteral( "store.unavailable" ), QStringLiteral( "store not writable" ) ) );
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    Stmt s( m_impl->db, "DELETE FROM smart_collections WHERE collection_id=?" );
    if ( !s )
        return Result<void>::failure( govDiag( QStringLiteral( "store.prepare" ), QStringLiteral( "smart collection prepare failed" ) ) );
    s.bind( 1, collectionId );
    if ( !m_impl->beginWrite() )
        return Result<void>::failure( govDiag( QStringLiteral( "store.begin" ), m_impl->lastError ) );
    const bool stepped = s.step();
    const bool removed = sqlite3_changes( m_impl->db ) > 0;
    if ( !stepped || !m_impl->commitWrite() )
    {
        m_impl->rollbackWrite();
        return Result<void>::failure( govDiag( QStringLiteral( "store.remove_smart" ),
                                               QStringLiteral( "smart collection remove failed: %1" )
                                                   .arg( m_impl->lastError.isEmpty()
                                                             ? QStringLiteral( "step failed" )
                                                             : m_impl->lastError ) ) );
    }
    if ( !removed )
        return Result<void>::failure( govDiag( QStringLiteral( "store.unknown_smart" ),
                                               QStringLiteral( "no smart collection %1" ).arg( collectionId ) ) );
    return Result<void>::success();
}

std::optional<SmartCollectionRecord> GovernanceStore::smartCollectionById( const QString &collectionId ) const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    if ( !m_impl || collectionId.isEmpty() )
        return std::nullopt;
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    Stmt s( m_impl->db, "SELECT collection_id, name, predicate_json, metadata_json, created_ms, updated_ms"
                        " FROM smart_collections WHERE collection_id=?" );
    if ( !s )
        return std::nullopt;
    s.bind( 1, collectionId );
    if ( !s.stepRow() )
        return std::nullopt;
    return m_impl->readSmart( s );
}

QVector<SmartCollectionRecord> GovernanceStore::smartCollections() const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    QVector<SmartCollectionRecord> out;
    if ( !m_impl )
        return out;
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    m_impl->stepFailed = false; // R15-B: per-call scan status
    Stmt s( m_impl->db, "SELECT collection_id, name, predicate_json, metadata_json, created_ms, updated_ms"
                        " FROM smart_collections ORDER BY name" );
    if ( !s )
    {
        // ADR 0224 #1 (review F5): a prepare failure (dropped/damaged table)
        // must classify the section as scan-failed too — otherwise the
        // workspace serialization reports a COMPLETE document with the
        // section silently empty.
        m_impl->notePrepareFailed( "smartCollections" );
        return out;
    }
    while ( s.stepRow() )
        out.append( m_impl->readSmart( s ) );
    m_impl->noteScan( s, "smartCollections" ); // R15-B (B07 tail)
    return out;
}

// --- exports / mappings ------------------------------------------------------

Result<void> GovernanceStore::upsertExport( const ExportRecord &record )
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    if ( !m_impl || m_impl->readOnly )
        return Result<void>::failure( govDiag( QStringLiteral( "store.unavailable" ), QStringLiteral( "store not writable" ) ) );
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    Stmt s( m_impl->db,
        "INSERT INTO exports(export_id, kind, target, result_id, name, metadata_json, created_ms, updated_ms)"
        " VALUES(?,?,?,?,?,?,?,?)"
        " ON CONFLICT(export_id) DO UPDATE SET kind=excluded.kind, target=excluded.target,"
        " result_id=excluded.result_id, name=excluded.name, metadata_json=excluded.metadata_json,"
        " updated_ms=excluded.updated_ms" );
    if ( !s )
        return Result<void>::failure( govDiag( QStringLiteral( "store.prepare" ), QStringLiteral( "export prepare failed" ) ) );
    const QString idText = record.id.toString();
    s.bind( 1, idText );
    s.bind( 2, record.kind );
    s.bind( 3, record.target );
    s.bind( 4, record.resultId );
    s.bind( 5, record.header.name );
    s.bind( 6, jsonToText( record.header.metadata ) );
    s.bind( 7, now );
    s.bind( 8, now );
    if ( !m_impl->beginWrite() )
        return Result<void>::failure( govDiag( QStringLiteral( "store.begin" ), m_impl->lastError ) );
    const bool ok = s.step();
    if ( !m_impl->commitWrite() )
        return Result<void>::failure( govDiag( QStringLiteral( "store.commit" ),
                                               m_impl->lastError.isEmpty() ? QStringLiteral( "transaction commit failed" )
                                                                           : m_impl->lastError ) );
    if ( !ok )
        return Result<void>::failure( govDiag( QStringLiteral( "store.upsert_export" ), QStringLiteral( "export upsert failed" ) ) );
    return Result<void>::success();
}

QVector<ExportRecord> GovernanceStore::exports( qint64 limit ) const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    QVector<ExportRecord> out;
    if ( !m_impl )
        return out;
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    m_impl->stepFailed = false; // R15-B: per-call scan status
    const bool bounded = limit > 0;
    Stmt s( m_impl->db, bounded
            ? "SELECT export_id, kind, target, result_id, name, metadata_json, created_ms, updated_ms"
              " FROM exports ORDER BY created_ms DESC LIMIT ?"
            : "SELECT export_id, kind, target, result_id, name, metadata_json, created_ms, updated_ms"
              " FROM exports ORDER BY created_ms DESC" );
    if ( !s )
    {
        // ADR 0224 #1 (review F5): a prepare failure (dropped/damaged table)
        // must classify the section as scan-failed too — otherwise the
        // workspace serialization reports a COMPLETE document with the
        // section silently empty.
        m_impl->notePrepareFailed( "exports" );
        return out;
    }
    if ( bounded )
        s.bind( 1, std::clamp<qint64>( limit, 1, kMaxPageSize ) );
    while ( s.stepRow() )
        out.append( m_impl->readExport( s ) );
    m_impl->noteScan( s, "exports" ); // R15-B (B07 tail)
    return out;
}

Result<void> GovernanceStore::upsertPathMapping( const PathMapping &mapping )
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    if ( !m_impl || m_impl->readOnly )
        return Result<void>::failure( govDiag( QStringLiteral( "store.unavailable" ), QStringLiteral( "store not writable" ) ) );
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    Stmt s( m_impl->db,
        "INSERT INTO path_mappings(kind, from_path, to_path) VALUES(?,?,?)"
        " ON CONFLICT(kind, from_path) DO UPDATE SET to_path=excluded.to_path" );
    if ( !s )
        return Result<void>::failure( govDiag( QStringLiteral( "store.prepare" ), QStringLiteral( "mapping prepare failed" ) ) );
    s.bind( 1, mapping.kind );
    s.bind( 2, mapping.fromPath );
    s.bind( 3, mapping.toPath );
    if ( !m_impl->beginWrite() )
        return Result<void>::failure( govDiag( QStringLiteral( "store.begin" ), m_impl->lastError ) );
    if ( !s.step() )
    {
        m_impl->rollbackWrite();
        return Result<void>::failure( govDiag( QStringLiteral( "store.upsert_path_mapping" ),
                                               QStringLiteral( "path mapping write failed: %1" ).arg( m_impl->lastError ) ) );
    }
    if ( !m_impl->commitWrite() )
        return Result<void>::failure( govDiag( QStringLiteral( "store.commit" ),
                                               m_impl->lastError.isEmpty() ? QStringLiteral( "transaction commit failed" )
                                                                           : m_impl->lastError ) );
    return Result<void>::success();
}

QVector<PathMapping> GovernanceStore::pathMappings( qint64 limit ) const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    QVector<PathMapping> out;
    if ( !m_impl )
        return out;
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    m_impl->stepFailed = false; // R15-B: per-call scan status
    Stmt s( m_impl->db, "SELECT kind, from_path, to_path FROM path_mappings LIMIT ?" );
    if ( !s )
    {
        // ADR 0224 #1 (review F5): a prepare failure (dropped/damaged table)
        // must classify the section as scan-failed too — otherwise the
        // workspace serialization reports a COMPLETE document with the
        // section silently empty.
        m_impl->notePrepareFailed( "pathMappings" );
        return out;
    }
    s.bind( 1, limit > 0 ? limit : -1 );
    while ( s.stepRow() )
        out.append( PathMapping{ s.text( 0 ), s.text( 1 ), s.text( 2 ) } );
    m_impl->noteScan( s, "pathMappings" ); // R15-B (B07 tail)
    return out;
}

// --- unified query -----------------------------------------------------------

WorkspacePage GovernanceStore::query( const WorkspaceQuery &query, const QString &facetField ) const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    WorkspacePage out;
    if ( !m_impl )
        return out;
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    m_impl->stepFailed = false; // R15-B: per-call scan status

    const qint64 clampedLimit = std::clamp<qint64>( query.limit, 1, kMaxPageSize );
    const qint64 clampedOffset = std::max<qint64>( query.offset, 0 );
    QStringList where;
    QVector<QString> textBinds;
    QVector<qint64> intBinds;

    if ( query.set == EntitySet::Assets )
    {
        if ( !query.text.isEmpty() )
        {
            where << QStringLiteral( "(a.display_name LIKE ? ESCAPE '\\' OR a.canonical_source LIKE ? ESCAPE '\\')" );
            const QString pat = QLatin1Char( '%' ) + likeContains( query.text ) + QLatin1Char( '%' );
            textBinds << pat << pat;
        }
        if ( !query.kind.isEmpty() ) { where << QStringLiteral( "a.kind=?" ); textBinds << query.kind; }
        if ( !query.state.isEmpty() ) { where << QStringLiteral( "a.state=?" ); textBinds << query.state; }
        if ( !query.sensor.isEmpty() ) { where << QStringLiteral( "a.sensor=?" ); textBinds << query.sensor; }
        if ( !query.modality.isEmpty() ) { where << QStringLiteral( "a.modality=?" ); textBinds << query.modality; }
        if ( !query.crs.isEmpty() ) { where << QStringLiteral( "a.crs=?" ); textBinds << query.crs; }
        if ( !query.collectionId.isEmpty() ) { where << QStringLiteral( "a.parent_collection_id=?" ); textBinds << query.collectionId; }
        if ( !query.datasetId.isEmpty() )
        {
            where << QStringLiteral( "a.asset_id IN (SELECT asset_id FROM dataset_members WHERE dataset_id=?)" );
            textBinds << query.datasetId;
        }
        if ( !query.tag.isEmpty() )
        {
            where << QStringLiteral( "a.asset_id IN (SELECT entity_id FROM tags WHERE entity_kind='asset' AND tag=?)" );
            textBinds << query.tag;
        }
        if ( query.acquiredFromMs > 0 ) { where << QStringLiteral( "a.acquisition_ms>=?" ); intBinds << query.acquiredFromMs; }
        if ( query.acquiredToMs > 0 ) { where << QStringLiteral( "a.acquisition_ms<=?" ); intBinds << query.acquiredToMs; }
    }
    else if ( query.set == EntitySet::Results )
    {
        if ( !query.text.isEmpty() )
        {
            where << QStringLiteral( "r.name LIKE ? ESCAPE '\\'" );
            textBinds << ( QLatin1Char( '%' ) + likeContains( query.text ) + QLatin1Char( '%' ) );
        }
        if ( !query.kind.isEmpty() ) { where << QStringLiteral( "r.semantic_type=?" ); textBinds << query.kind; }
        if ( !query.state.isEmpty() ) { where << QStringLiteral( "r.status=?" ); textBinds << query.state; }
        if ( !query.runId.isEmpty() ) { where << QStringLiteral( "r.run_id=?" ); textBinds << query.runId; }
        if ( !query.tag.isEmpty() )
        {
            where << QStringLiteral( "r.result_id IN (SELECT entity_id FROM tags WHERE entity_kind='result' AND tag=?)" );
            textBinds << query.tag;
        }
    }
    else if ( query.set == EntitySet::Runs )
    {
        if ( !query.text.isEmpty() )
        {
            where << QStringLiteral( "(ru.name LIKE ? ESCAPE '\\' OR ru.workflow_id LIKE ? ESCAPE '\\')" );
            const QString pat = QLatin1Char( '%' ) + likeContains( query.text ) + QLatin1Char( '%' );
            textBinds << pat << pat;
        }
        if ( !query.state.isEmpty() ) { where << QStringLiteral( "ru.state=?" ); textBinds << query.state; }
        if ( !query.runId.isEmpty() ) { where << QStringLiteral( "ru.run_id=?" ); textBinds << query.runId; }
        if ( !query.tag.isEmpty() )
        {
            where << QStringLiteral( "ru.run_id IN (SELECT entity_id FROM tags WHERE entity_kind='run' AND tag=?)" );
            textBinds << query.tag;
        }
    }
    else // Datasets
    {
        if ( !query.text.isEmpty() )
        {
            where << QStringLiteral( "d.name LIKE ? ESCAPE '\\'" );
            textBinds << ( QLatin1Char( '%' ) + likeContains( query.text ) + QLatin1Char( '%' ) );
        }
        if ( !query.kind.isEmpty() ) { where << QStringLiteral( "d.kind=?" ); textBinds << query.kind; }
        if ( !query.datasetId.isEmpty() ) { where << QStringLiteral( "d.dataset_id=?" ); textBinds << query.datasetId; }
        if ( !query.tag.isEmpty() )
        {
            where << QStringLiteral( "d.dataset_id IN (SELECT entity_id FROM tags WHERE entity_kind='dataset' AND tag=?)" );
            textBinds << query.tag;
        }
    }

    const QString whereSql = where.isEmpty() ? QString() : QStringLiteral( " WHERE " ) + where.join( QStringLiteral( " AND " ) );
    auto bindAll = [ & ]( Stmt &s ) -> int {
        int idx = 1;
        for ( const QString &t : textBinds )
            s.bind( idx++, t );
        for ( const qint64 v : intBinds )
            s.bind( idx++, v );
        return idx;
    };

    // Facet branch: GROUP BY over the same WHERE, no paging.
    if ( !facetField.isEmpty() && query.set == EntitySet::Assets )
    {
        static const QHash<QString, QString> kFacetColumns = {
            { QStringLiteral( "kind" ), QStringLiteral( "a.kind" ) },
            { QStringLiteral( "state" ), QStringLiteral( "a.state" ) },
            { QStringLiteral( "sensor" ), QStringLiteral( "a.sensor" ) },
            { QStringLiteral( "modality" ), QStringLiteral( "a.modality" ) },
            { QStringLiteral( "crs" ), QStringLiteral( "a.crs" ) },
            { QStringLiteral( "format" ), QStringLiteral( "a.format" ) },
        };
        const QString column = kFacetColumns.value( facetField );
        if ( !column.isEmpty() )
        {
            out.facetField = facetField;
            Stmt s( m_impl->db, QStringLiteral( "SELECT %1 AS facet, COUNT(*) FROM assets a%2 GROUP BY facet ORDER BY COUNT(*) DESC LIMIT 64" )
                                     .arg( column, whereSql ) );
            if ( s )
            {
                bindAll( s );
                while ( s.stepRow() )
                {
                    const QString value = s.text( 0 );
                    if ( value.isEmpty() )
                        continue;
                    out.facets.append( FacetCount{ value, s.i64( 1 ) } );
                }
                m_impl->noteScan( s, "query" ); // R15-B (B07 tail)
            }
            return out;
        }
        if ( facetField == QLatin1String( "tag" ) )
        {
            out.facetField = facetField;
            Stmt s( m_impl->db, QStringLiteral( "SELECT t.tag, COUNT(*) FROM tags t WHERE t.entity_kind='asset'"
                                                " AND t.entity_id IN (SELECT a.asset_id FROM assets a%1)"
                                                " GROUP BY t.tag ORDER BY COUNT(*) DESC LIMIT 64" )
                                     .arg( whereSql ) );
            if ( s )
            {
                bindAll( s );
                while ( s.stepRow() )
                    out.facets.append( FacetCount{ s.text( 0 ), s.i64( 1 ) } );
                m_impl->noteScan( s, "query" ); // R15-B (B07 tail)
            }
            return out;
        }
    }

    // ORDER BY with a unique tiebreak. Every sort key gets its primary key as
    // the tiebreak: without it, rows sharing a sort key (a whole upsert batch
    // shares one updated_ms stamp) come back in an unspecified order SQLite
    // may change between queries — exactly the skip/duplicate hazard under
    // paging. Each (sort key, pk) pair is backed by a composite index created
    // in createSchema(), so the paged SELECT is index-driven and the keyset
    // seek below is a range scan rather than an OFFSET walk.
    QString orderBy;
    QString sortKeyColumn;  ///< qualified leading sort column
    QString sortKeyName;    ///< result column name of the sort key
    QString idName;         ///< result column name of the primary key
    bool sortKeyNumeric = true;
    bool sortDescending = true;

    QString from;
    QString cols;
    QString idCol;
    switch ( query.set )
    {
        case EntitySet::Assets:
            from = QStringLiteral( "assets a" );
            cols = QStringLiteral( "a.asset_id, a.kind, a.state, a.display_name, a.canonical_source, a.sensor,"
                                   " a.modality, a.crs, a.acquisition_ms, a.revision, a.size_bytes, a.format,"
                                   " a.content_fingerprint, a.availability, a.updated_ms" );
            idCol = QStringLiteral( "a.asset_id" );
            idName = QStringLiteral( "asset_id" );
            if ( query.sortBy == QLatin1String( "name" ) )
            {
                orderBy = QStringLiteral( "a.display_name COLLATE NOCASE ASC, a.asset_id ASC" );
                sortKeyColumn = QStringLiteral( "a.display_name" );
                sortKeyName = QStringLiteral( "display_name" );
                sortKeyNumeric = false;
                sortDescending = false;
            }
            else if ( query.sortBy == QLatin1String( "acquisition" ) )
            {
                orderBy = QStringLiteral( "a.acquisition_ms DESC, a.asset_id DESC" );
                sortKeyColumn = QStringLiteral( "a.acquisition_ms" );
                sortKeyName = QStringLiteral( "acquisition_ms" );
            }
            else
            {
                orderBy = QStringLiteral( "a.updated_ms DESC, a.asset_id DESC" );
                sortKeyColumn = QStringLiteral( "a.updated_ms" );
                sortKeyName = QStringLiteral( "updated_ms" );
            }
            break;
        case EntitySet::Results:
            from = QStringLiteral( "results r" );
            cols = QStringLiteral( "r.result_id, r.semantic_type, r.status, r.name, r.run_id, r.revision,"
                                   " r.updated_ms, r.metrics_json" );
            idCol = QStringLiteral( "r.result_id" );
            idName = QStringLiteral( "result_id" );
            orderBy = QStringLiteral( "r.updated_ms DESC, r.result_id DESC" );
            sortKeyColumn = QStringLiteral( "r.updated_ms" );
            sortKeyName = QStringLiteral( "updated_ms" );
            break;
        case EntitySet::Runs:
            from = QStringLiteral( "runs ru" );
            cols = QStringLiteral( "ru.run_id, ru.workflow_id, ru.state, ru.name, ru.started_ms, ru.finished_ms, ru.updated_ms" );
            idCol = QStringLiteral( "ru.run_id" );
            idName = QStringLiteral( "run_id" );
            orderBy = QStringLiteral( "ru.updated_ms DESC, ru.run_id DESC" );
            sortKeyColumn = QStringLiteral( "ru.updated_ms" );
            sortKeyName = QStringLiteral( "updated_ms" );
            break;
        case EntitySet::Datasets:
            from = QStringLiteral( "datasets d" );
            cols = QStringLiteral( "d.dataset_id, d.kind, d.name, d.revision, d.updated_ms" );
            idCol = QStringLiteral( "d.dataset_id" );
            idName = QStringLiteral( "dataset_id" );
            orderBy = QStringLiteral( "d.updated_ms DESC, d.dataset_id DESC" );
            sortKeyColumn = QStringLiteral( "d.updated_ms" );
            sortKeyName = QStringLiteral( "updated_ms" );
            break;
    }

    // Filter echo carried inside the cursor: the same filters, sort and entity
    // set must reproduce it, so a cursor replayed under different filters is
    // refused instead of resuming from a misinterpreted tuple. Digested so the
    // cursor stays short regardless of filter count.
    // #1186: bind the cursor to THIS store path so a replay against another
    // workspace with identical filters cannot silently continue.
    QString echoSource = QStringLiteral( "gov1|%1|%2|%3|%4" )
                             .arg( static_cast<int>( query.set ) )
                             .arg( query.sortBy, whereSql, m_storePath );
    for ( const QString &bind : textBinds )
        echoSource += QChar( 0x1f ) + bind;
    for ( const qint64 bind : intBinds )
        echoSource += QChar( 0x1f ) + QString::number( bind );
    const QString filterEcho = QString::fromUtf8(
        QCryptographicHash::hash( echoSource.toUtf8(), QCryptographicHash::Sha256 ).toHex() );

    // --- cursor decode -------------------------------------------------------
    QString cursorError;
    QString afterSortKey;
    QString afterId;
    bool haveCursor = false;
    if ( !query.cursor.isEmpty() )
    {
        const auto decoded = sicnu::data::QueryCursor::decode( query.cursor );
        if ( !decoded )
        {
            out.cursorError = QStringLiteral( "governance.cursor_invalid" );
            return out;
        }
        const QStringList &parts = decoded.value();
        if ( parts.size() != 3 || parts.at( 0 ) != filterEcho || parts.at( 2 ).isEmpty() )
        {
            out.cursorError = QStringLiteral( "governance.cursor_mismatch" );
            return out;
        }
        afterSortKey = unescapeCursorPart( parts.at( 1 ) );
        afterId = parts.at( 2 );
        haveCursor = true;
    }

    // --- count semantics -----------------------------------------------------
    // `total` is the real COUNT(*) of the filtered set and is computed for
    // every non-cursor query, so the legacy offset walk and its single-page
    // callers (project:search, CLI, smart collections) keep exact behaviour.
    // Cursor continuations do NOT rescan for a count: a deep walk would
    // otherwise pay O(rows) per page. They terminate on an empty nextCursor
    // instead and report total = 0.
    if ( !haveCursor )
    {
        Stmt s( m_impl->db, QStringLiteral( "SELECT COUNT(*) FROM %1%2" ).arg( from, whereSql ) );
        if ( !s )
            return out;
        bindAll( s );
        if ( s.stepRow() )
            out.total = s.i64( 0 );
    }

    // --- page ----------------------------------------------------------------
    // Fetch one row beyond the page so "a further row exists" is observable
    // without a second query: the continuation cursor is only minted when the
    // probe row exists, so the walk ends exactly at the last row (no trailing
    // empty fetch, and the page count stays ceil(rows / pageSize)).
    const qint64 fetchLimit = clampedLimit + 1;
    QString sql;
    if ( !haveCursor )
    {
        sql = QStringLiteral( "SELECT %1 FROM %2%3 ORDER BY %4 LIMIT ? OFFSET ?" )
                  .arg( cols, from, whereSql, orderBy );
    }
    else
    {
        // Keyset seek as a ROW-VALUE comparison: "(sort key, pk) < (?, ?)"
        // for a descending order (">" for ascending). The tiebreak shares the
        // sort key's direction, which is what lets one index walk serve both
        // the ORDER BY and the seek — a mixed-direction tiebreak forces a temp
        // B-tree sort per page, and the OR spelling of the same predicate
        // degrades to a multi-index scan.
        //
        // NUMERIC sorts: EXPLAIN QUERY PLAN on the store's own DB (the paged
        // SELECT's 15 columns over the 2-column index, so NOT covering) reports
        //   SEARCH a USING INDEX idx_gov_assets_updated
        //     ((updated_ms,asset_id)<(?,?))
        // with no sorter, so a page costs one index range scan plus its row
        // lookups. The composite (sort key, pk) indexes are what make that
        // possible; tests/test_data_scale.cpp asserts this exact plan.
        //
        // TEXT (name) sort: COLLATE NOCASE is kept inside the row value so the
        // seek orders exactly like the ORDER BY (case-variant names tiebreak
        // by id), but SQLite will not turn that comparison into an index range
        // — the plan is an ordered index scan with the predicate applied as a
        // filter, i.e. O(position) per page. Acceptable because no production caller pages deeply by
        // name (the workspace browser uses the default sort; project:search is
        // single-page); tests/test_data_scale.cpp pins the walk's correctness.
        const QString seek = sortKeyNumeric
                                 ? QStringLiteral( "(%1, %2) %3 (?, ?)" )
                                       .arg( sortKeyColumn, idCol,
                                             sortDescending ? QStringLiteral( "<" )
                                                            : QStringLiteral( ">" ) )
                                 : QStringLiteral( "(%1 COLLATE NOCASE, %2) %3 (?, ?)" )
                                       .arg( sortKeyColumn, idCol,
                                             sortDescending ? QStringLiteral( "<" )
                                                            : QStringLiteral( ">" ) );
        sql = QStringLiteral( "SELECT %1 FROM %2%3%4 ORDER BY %5 LIMIT ?" )
                  .arg( cols, from,
                        whereSql.isEmpty() ? QStringLiteral( " WHERE " )
                                           : whereSql + QStringLiteral( " AND " ),
                        seek, orderBy );
    }
    {
        Stmt s( m_impl->db, sql );
        if ( !s )
            return out;
        int idx = bindAll( s );
        if ( haveCursor )
        {
            if ( sortKeyNumeric )
            {
                bool ok = false;
                const qint64 key = afterSortKey.toLongLong( &ok );
                if ( !ok )
                {
                    out.items.clear();
                    out.cursorError = QStringLiteral( "governance.cursor_invalid" );
                    return out;
                }
                s.bind( idx++, key );
            }
            else
            {
                s.bind( idx++, afterSortKey );
            }
            // The id is escaped on mint for symmetry with the sort key: an id
            // containing the framing separator would otherwise decode to extra
            // parts and read as a filter mismatch (a silently truncated walk).
            s.bind( idx++, unescapeCursorPart( afterId ) );
        }
        s.bind( idx++, fetchLimit );
        if ( !haveCursor )
            s.bind( idx++, clampedOffset );
        while ( s.stepRow() )
        {
            QVariantMap row;
            const int columns = sqlite3_column_count( s.get() );
            for ( int c = 0; c < columns; ++c )
            {
                switch ( sqlite3_column_type( s.get(), c ) )
                {
                    case SQLITE_INTEGER:
                        row.insert( QString::fromUtf8( sqlite3_column_name( s.get(), c ) ), s.i64( c ) );
                        break;
                    default:
                        row.insert( QString::fromUtf8( sqlite3_column_name( s.get(), c ) ), s.text( c ) );
                        break;
                }
            }
            out.items.append( row );
        }
        if ( s.stepFailed() )
        {
            m_impl->stepFailed = true;
            qWarning( "governance_store.query_failed: %s", qUtf8Printable( s.error() ) );
        }
    }

    if ( static_cast<qint64>( out.items.size() ) > clampedLimit )
    {
        // The probe row exists: drop it and mint the continuation cursor from
        // the last kept row.
        out.items.resize( static_cast<int>( clampedLimit ) );
        const QVariantMap &last = out.items.last();
        const QString keyPart = sortKeyNumeric
                                    ? QString::number( last.value( sortKeyName ).toLongLong() )
                                    : last.value( sortKeyName ).toString();
        out.nextCursor = sicnu::data::QueryCursor::encode(
            { filterEcho, escapeCursorPart( keyPart ),
              escapeCursorPart( last.value( idName ).toString() ) } );
    }
    return out;
}

// --- audit log ---------------------------------------------------------------

Result<void> GovernanceStore::appendAudit( const QString &actor, const QString &action,
                                           const QString &entityKind, const QString &entityId,
                                           const QJsonObject &detail )
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    if ( !m_impl || m_impl->readOnly )
        return Result<void>::failure( govDiag( QStringLiteral( "store.unavailable" ), QStringLiteral( "store not writable" ) ) );
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    Stmt s( m_impl->db, "INSERT INTO audit_log(ts_ms, actor, action, entity_kind, entity_id, detail_json)"
                        " VALUES(?,?,?,?,?,?)" );
    if ( !s )
        return Result<void>::failure( govDiag( QStringLiteral( "store.prepare" ), QStringLiteral( "audit prepare failed" ) ) );
    s.bind( 1, QDateTime::currentMSecsSinceEpoch() );
    s.bind( 2, actor );
    s.bind( 3, action );
    s.bind( 4, entityKind );
    s.bind( 5, entityId );
    s.bind( 6, jsonToText( detail ) );
    if ( !m_impl->beginWrite() )
        return Result<void>::failure( govDiag( QStringLiteral( "store.begin" ), m_impl->lastError ) );
    if ( !s.step() )
    {
        m_impl->rollbackWrite();
        return Result<void>::failure( govDiag( QStringLiteral( "store.audit" ),
                                               m_impl->lastError.isEmpty() ? QStringLiteral( "audit append failed" )
                                                                           : m_impl->lastError ) );
    }
    if ( !m_impl->commitWrite() )
        return Result<void>::failure( govDiag( QStringLiteral( "store.commit" ),
                                               m_impl->lastError.isEmpty() ? QStringLiteral( "transaction commit failed" )
                                                                           : m_impl->lastError ) );
    return Result<void>::success();
}

QVector<GovernanceStore::AuditEntry> GovernanceStore::auditTail( qint64 limit ) const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    QVector<AuditEntry> out;
    if ( !m_impl )
        return out;
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    Stmt s( m_impl->db, "SELECT seq, ts_ms, actor, action, entity_kind, entity_id, detail_json"
                        " FROM audit_log ORDER BY seq DESC LIMIT ?" );
    if ( !s )
        return out;
    s.bind( 1, std::clamp<qint64>( limit, 1, 1000 ) );
    while ( s.stepRow() )
    {
        AuditEntry e;
        e.seq = s.i64( 0 );
        e.tsMs = s.i64( 1 );
        e.actor = s.text( 2 );
        e.action = s.text( 3 );
        e.entityKind = s.text( 4 );
        e.entityId = s.text( 5 );
        e.detail = textToJson( s.text( 6 ) );
        out.append( e );
    }
    if ( s.stepFailed() )
    {
        m_impl->stepFailed = true;
        qWarning( "governance_store.audit_tail_failed: %s", qUtf8Printable( s.error() ) );
    }
    return out;
}

// --- meta / integrity ---------------------------------------------------------

void GovernanceStore::setMeta( const QString &key, const QString &value )
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    if ( !m_impl || m_impl->readOnly )
        return;
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    Stmt s( m_impl->db, "INSERT OR REPLACE INTO gov_meta(key, value) VALUES(?,?)" );
    if ( !s )
        return;
    s.bind( 1, key );
    s.bind( 2, value );
    // Meta rows are advisory (opened_at/db_path), but the transaction is
    // rolled back on failure so a dangling transaction cannot cascade.
    if ( !m_impl->beginWrite() )
        return;
    if ( !s.step() || !m_impl->commitWrite() )
        m_impl->rollbackWrite();
}

QString GovernanceStore::meta( const QString &key ) const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    if ( !m_impl )
        return QString();
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    Stmt s( m_impl->db, "SELECT value FROM gov_meta WHERE key=?" );
    if ( !s )
        return QString();
    s.bind( 1, key );
    return s.stepRow() ? s.text( 0 ) : QString();
}

GovernanceDiagnostic GovernanceStore::integrityCheck() const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    GovernanceDiagnostic d;
    d.entityKind = QStringLiteral( "workspace" );
    d.kind = DiagnosticKind::StoreCorruption;
    d.code = QStringLiteral( "store.integrity_ok" );
    d.severity = DiagnosticSeverity::Info;
    d.message = QStringLiteral( "governance store integrity ok" );
    if ( !m_impl )
    {
        d.code = QStringLiteral( "store.closed" );
        d.severity = DiagnosticSeverity::Error;
        d.message = QStringLiteral( "governance store not open" );
        d.ok = false;
        return d;
    }
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    Stmt s( m_impl->db, "PRAGMA quick_check" );
    if ( !s )
    {
        d.code = QStringLiteral( "store.integrity_failed" );
        d.severity = DiagnosticSeverity::Error;
        d.message = QStringLiteral( "quick_check could not run" );
        d.ok = false;
        return d;
    }
    if ( !s.stepRow() || s.text( 0 ) != QLatin1String( "ok" ) )
    {
        d.code = QStringLiteral( "store.integrity_failed" );
        d.severity = DiagnosticSeverity::Error;
        d.message = s.text( 0 ).isEmpty() ? QStringLiteral( "quick_check reported corruption" ) : s.text( 0 );
        d.repairSuggestion = QStringLiteral( "Rebuild the governance index from the project document (project:rebuild-index)." );
        d.ok = false;
        return d;
    }
    return d;
}

struct GovernanceStore::RestoreBatch::State
{
    GovernanceStore *store = nullptr;
    QReadLocker lifecycle;
    std::unique_lock<std::recursive_mutex> lock;
    bool began = false;
    bool finished = false;

    explicit State( GovernanceStore &owner )
        : store( &owner )
        , lifecycle( &owner.m_lifecycle )
    {
        if ( !owner.m_impl || owner.m_impl->readOnly )
            return;
        lock = std::unique_lock<std::recursive_mutex>( owner.m_impl->mutex );
        began = owner.m_impl->beginWrite();
        if ( !began )
            lock.unlock();
    }
};

GovernanceStore::RestoreBatch::RestoreBatch( GovernanceStore &store )
    : m_state( std::make_unique<State>( store ) )
{
}

GovernanceStore::RestoreBatch::~RestoreBatch()
{
    rollback();
}

bool GovernanceStore::RestoreBatch::began() const
{
    return m_state && m_state->began;
}

bool GovernanceStore::RestoreBatch::commit()
{
    if ( !m_state || !m_state->began || m_state->finished )
        return false;
    m_state->finished = true;
    const bool ok = m_state->store->m_impl->commitWrite();
    if ( m_state->lock.owns_lock() )
        m_state->lock.unlock();
    return ok;
}

void GovernanceStore::RestoreBatch::rollback()
{
    if ( !m_state || !m_state->began || m_state->finished )
        return;
    m_state->finished = true;
    m_state->store->m_impl->rollbackWrite();
    if ( m_state->lock.owns_lock() )
        m_state->lock.unlock();
}

Result<void> GovernanceStore::clearDocumentEntities()
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    if ( !m_impl || m_impl->readOnly )
        return Result<void>::failure( govDiag( QStringLiteral( "store.unavailable" ), QStringLiteral( "store not writable" ) ) );
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    const char *tables[] = {
        "datasets", "dataset_members", "results", "result_inputs", "result_artifacts",
        "runs", "run_outputs", "experiments", "experiment_variants", "experiment_runs",
        "smart_collections", "exports", "path_mappings", "tags",
    };
    if ( !m_impl->beginWrite() )
        return Result<void>::failure( govDiag( QStringLiteral( "store.begin" ), m_impl->lastError ) );
    for ( const char *table : tables )
    {
        if ( !m_impl->exec( ( QStringLiteral( "DELETE FROM " ) + table ).toUtf8().constData() ) )
        {
            m_impl->rollbackWrite();
            return Result<void>::failure( govDiag( QStringLiteral( "store.clear" ),
                                                   QStringLiteral( "clear failed on %1: %2" )
                                                       .arg( table, m_impl->lastError ) ) );
        }
    }
    if ( !m_impl->commitWrite() )
        return Result<void>::failure( govDiag( QStringLiteral( "store.commit" ),
                                               m_impl->lastError.isEmpty() ? QStringLiteral( "transaction commit failed" )
                                                                           : m_impl->lastError ) );
    return Result<void>::success();
}

Result<void> GovernanceStore::clearOutgoingLineage( const QString &outputAssetId )
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    if ( !m_impl || m_impl->readOnly )
        return Result<void>::failure( govDiag( QStringLiteral( "store.unavailable" ), QStringLiteral( "store not writable" ) ) );
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    Stmt s( m_impl->db, "DELETE FROM lineage_edges WHERE output_asset_id=?" );
    if ( !s )
        return Result<void>::failure( govDiag( QStringLiteral( "store.prepare" ), QStringLiteral( "lineage clear prepare failed" ) ) );
    s.bind( 1, outputAssetId );
    if ( !m_impl->beginWrite() )
        return Result<void>::failure( govDiag( QStringLiteral( "store.begin" ), m_impl->lastError ) );
    if ( !s.step() )
    {
        m_impl->rollbackWrite();
        return Result<void>::failure( govDiag( QStringLiteral( "store.clear_lineage" ),
                                               QStringLiteral( "lineage clear failed: %1" ).arg( m_impl->lastError ) ) );
    }
    if ( !m_impl->commitWrite() )
        return Result<void>::failure( govDiag( QStringLiteral( "store.commit" ),
                                               m_impl->lastError.isEmpty() ? QStringLiteral( "transaction commit failed" )
                                                                           : m_impl->lastError ) );
    return Result<void>::success();
}

Result<void> GovernanceStore::clearAll()
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    if ( !m_impl || m_impl->readOnly )
        return Result<void>::failure( govDiag( QStringLiteral( "store.unavailable" ), QStringLiteral( "store not writable" ) ) );
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    const char *tables[] = {
        "assets", "aliases", "tags", "datasets", "dataset_members", "results",
        "result_inputs", "result_artifacts", "runs", "run_outputs", "experiments",
        "experiment_variants", "experiment_runs", "lineage_edges", "smart_collections",
        "exports", "path_mappings", "audit_log",
    };
    if ( !m_impl->beginWrite() )
        return Result<void>::failure( govDiag( QStringLiteral( "store.begin" ), m_impl->lastError ) );
    for ( const char *table : tables )
    {
        if ( !m_impl->exec( ( QStringLiteral( "DELETE FROM " ) + table ).toUtf8().constData() ) )
        {
            m_impl->rollbackWrite();
            return Result<void>::failure( govDiag( QStringLiteral( "store.clear" ),
                                                   QStringLiteral( "clear failed on %1: %2" )
                                                       .arg( table, m_impl->lastError ) ) );
        }
    }
    if ( !m_impl->commitWrite() )
        return Result<void>::failure( govDiag( QStringLiteral( "store.commit" ),
                                               m_impl->lastError.isEmpty() ? QStringLiteral( "transaction commit failed" )
                                                                           : m_impl->lastError ) );
    return Result<void>::success();
}

} // namespace sicnu::workspace
