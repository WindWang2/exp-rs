// dataset_store_samples.cpp — sample/annotation/label-schema persistence for
// the dataset store (ADR 0135). Split from dataset_store.cpp to keep each
// concern readable; shares the private Impl/StoreStmt plumbing.
//
// Mutability contract: samples and annotations attach to a dataset VERSION
// and may only change while that version is Draft. Committed/deprecated
// versions refuse writes with `dataset.not_draft` — the frozen-state rule
// that makes version references meaningful.
#include <QReadWriteLock>
#include "dataset_store_impl.h"

#include "../data/execution_fingerprint.h"
#include "../data/query_cursor.h"
#include "runtime/observability/fault_point.h"
#include "annotation.h"
#include "label_schema.h"
#include "sample.h"

#include <QCryptographicHash>

namespace sicnu::dataset
{

namespace
{

/// Content digest of a label schema row (#1387): the ONE canonical form of
/// the parsed document — never the stored text bytes, which would bind the
/// digest to whichever serializer wrote the row. An unparsable row keeps the
/// raw-bytes digest: its content IS its bytes, and "different bytes ⇒
/// different digest" must survive there too (rows written by
/// DatasetStore::saveLabelSchema always parse).
QString labelSchemaRowDigest( const QString &storedText )
{
    const QJsonObject document = textToJson( storedText );
    if ( document.isEmpty() && storedText != QLatin1String( "{}" ) )
    {
        return QString::fromUtf8(
            QCryptographicHash::hash( storedText.toUtf8(), QCryptographicHash::Sha256 ).toHex() );
    }
    return QString::fromUtf8(
        QCryptographicHash::hash( sicnu::data::canonicalizeJsonRfc8785( document ),
                                  QCryptographicHash::Sha256 )
            .toHex() );
}

/// Loads the version status while the caller holds the mutex; nullopt when
/// the version row does not exist (or is corrupt — fail-conservative).
std::optional<DatasetVersionStatus> versionStatusLocked( sqlite3 *db,
                                                         const QString &versionId )
{
    StoreStmt stmt( db, QStringLiteral(
        "SELECT status FROM dataset_versions WHERE id=?" ) );
    if ( !stmt )
        return std::nullopt;
    stmt.bind( 1, versionId );
    if ( !stmt.stepRow() )
        return std::nullopt;
    return datasetVersionStatusFromString( stmt.text( 0 ) );
}

Diagnostic notDraft( const QString &versionId )
{
    return storeDiag( QStringLiteral( "dataset.not_draft" ),
                      QStringLiteral( "version %1 is not a draft; samples and annotations"
                                      " are frozen once committed" )
                          .arg( versionId ) );
}

} // namespace

// --- label schemas --------------------------------------------------------------

sicnu::data::Result<void> DatasetStore::saveLabelSchema( const LabelSchema &schema )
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
    const auto validated = schema.validate();
    if ( !validated )
        return Result::failure( validated.diagnostics() );

    const QString json = jsonToText( schema.toJson() );
    // Published vocabularies are immutable: identical re-save is idempotent,
    // a differing re-save of the same (id, version) is a conflict. The check
    // and the insert are ONE statement (#1457): the old SELECT-then-INSERT
    // was a cross-connection TOCTOU — the losing writer of a dual-process
    // first-save hit the PK and surfaced as a bare store_write_failed
    // instead of the typed conflict path (the shape #1390 fixed for
    // saveSplitManifest). ON CONFLICT DO NOTHING makes the race impossible;
    // changes()==0 means a competing row exists and the content comparison
    // below decides idempotent vs conflict.
    StoreStmt insert( m_impl->db, QStringLiteral(
        "INSERT INTO label_schemas(schema_id, version, json, created_ms) VALUES(?,?,?,?)"
        " ON CONFLICT(schema_id, version) DO NOTHING" ) );
    if ( !insert )
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_query_failed" ),
                                           insert.error( m_impl->db ) ) );
    insert.bind( 1, schema.schemaId() );
    insert.bind( 2, qint64( schema.version() ) );
    insert.bind( 3, json );
    insert.bind( 4, QDateTime::currentMSecsSinceEpoch() );
    if ( !insert.step() )
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_write_failed" ),
                                           insert.error( m_impl->db ) ) );
    if ( insert.changes( m_impl->db ) == 1 )
        return Result::success(); // first write won; the row is ours

    StoreStmt existing( m_impl->db, QStringLiteral(
        "SELECT json FROM label_schemas WHERE schema_id=? AND version=?" ) );
    if ( !existing )
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_query_failed" ),
                                           existing.error( m_impl->db ) ) );
    existing.bind( 1, schema.schemaId() );
    existing.bind( 2, qint64( schema.version() ) );
    if ( !existing.stepRow() || existing.stepFailed() )
        // Cannot normally happen (the upsert just reported the row); treat
        // as a store fault rather than guessing idempotence.
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_query_failed" ),
                                           existing.error( m_impl->db ) ) );
    // Canonical-content identity (#1387): the competing row may have been
    // written by a different serializer spelling of the SAME document — the
    // digest helper canonicalizes the parsed form, so only a genuinely
    // different vocabulary reports a conflict.
    if ( labelSchemaRowDigest( existing.text( 0 ) ) == labelSchemaRowDigest( json ) )
        return Result::success();
    return Result::failure( storeDiag(
        QStringLiteral( "dataset.conflict" ),
        QStringLiteral( "label schema %1@%2 already exists with different content" )
            .arg( schema.schemaId() )
            .arg( schema.version() ) ) );
}

std::optional<LabelSchema> DatasetStore::labelSchema( const QString &schemaId,
                                                      quint64 version ) const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    if ( !m_impl )
        return std::nullopt;
    QMutexLocker lock( &m_impl->mutex );
    StoreStmt stmt( m_impl->db, QStringLiteral(
        "SELECT json FROM label_schemas WHERE schema_id=? AND version=?" ) );
    if ( !stmt )
        return std::nullopt;
    stmt.bind( 1, schemaId );
    stmt.bind( 2, qint64( version ) );
    if ( !stmt.stepRow() )
        return std::nullopt;
    const auto parsed = LabelSchema::fromJson( textToJson( stmt.text( 0 ) ) );
    return parsed ? std::optional<LabelSchema>( parsed.value() ) : std::nullopt;
}

QVector<QPair<quint64, QString>> DatasetStore::labelSchemaVersions( const QString &schemaId,
    QString *scanError ) const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    QVector<QPair<quint64, QString>> versions;
    if ( !m_impl )
    {
        noteScanError( scanError, QStringLiteral( "store is not open" ) );
        return versions;
    }
    QMutexLocker lock( &m_impl->mutex );
    StoreStmt stmt( m_impl->db, QStringLiteral(
        "SELECT version, json FROM label_schemas WHERE schema_id=? ORDER BY version" ) );
    if ( !stmt )
    {
        noteScanError( scanError, stmt.error( m_impl->db ) );
        return versions;
    }
    stmt.bind( 1, schemaId );
    while ( stmt.stepRow() )
    {
        // Content digest of the stored document (change detection without a
        // dedicated column; the document is immutable per (id, version)).
        // Canonicalizing the PARSED document (#1387) keeps the digest bound
        // to content, not to the stored bytes' serializer.
        versions.append( qMakePair( quint64( stmt.i64( 0 ) ),
                                    labelSchemaRowDigest( stmt.text( 1 ) ) ) );
    }
    // R15-B (B07 tail, #1448/#1457): a scan that ended on an ERROR is not
    // "no more rows" — refuse the partial result instead of returning it.
    if ( stmt.stepFailed() )
    {
        noteScanError( scanError, stmt.error( m_impl->db ) );
        return {};
    }
    return versions;
}

// --- samples --------------------------------------------------------------------

sicnu::data::Result<void> DatasetStore::addSamples( const QVector<SampleRecord> &samples )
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
    if ( samples.isEmpty() )
        return Result::success();

    // All samples in one batch must target the same draft version.
    const QString versionId = samples.first().datasetVersionId();
    for ( const SampleRecord &sample : samples )
    {
        if ( sample.datasetVersionId() != versionId )
            return Result::failure( storeDiag( QStringLiteral( "dataset.invalid_argument" ),
                                               QStringLiteral( "batch mixes dataset versions" ) ) );
        const auto validated = validateSample( sample );
        if ( !validated )
            return Result::failure( validated.diagnostics() );
    }
    // R24-B (#811 playbook): the draft gate runs INSIDE the BEGIN IMMEDIATE
    // transaction — with the check outside, a concurrent commitVersion on a
    // second connection serialized between the check and this begin() let
    // samples land in a committed version (frozen-state contract broken with
    // no error anywhere).
    if ( !m_impl->begin( nullptr ) )
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_write_failed" ),
                                           QStringLiteral( "cannot begin transaction" ) ) );
    {
        const auto status = versionStatusLocked( m_impl->db, versionId );
        if ( !status )
        {
            m_impl->rollback();
            return Result::failure( storeDiag( QStringLiteral( "dataset.not_found" ),
                                               QStringLiteral( "version %1 does not exist" )
                                                   .arg( versionId ) ) );
        }
        if ( *status != DatasetVersionStatus::Draft )
        {
            m_impl->rollback();
            return Result::failure( notDraft( versionId ) );
        }
    }
    // EN-25-F07: a Pair payload pins two member samples by id, and the
    // promoter's existence checks run OUTSIDE this write transaction — a
    // concurrent removeSample could slip between them and commit a pair
    // pointing at deleted members. Re-verify the references here, inside
    // BEGIN IMMEDIATE under the store mutex, where the outcome cannot
    // interleave with a concurrent removal. References satisfied by an
    // earlier/later row in this same batch count as present.
    {
        QSet<QString> batchIds;
        QVector<const SampleRecord *> pairRecords;
        for ( const SampleRecord &record : samples )
        {
            batchIds.insert( record.sampleId() );
            if ( record.kind() == SampleKind::Pair )
                pairRecords.append( &record );
        }
        if ( !pairRecords.isEmpty() )
        {
            StoreStmt lookup( m_impl->db, QStringLiteral(
                "SELECT 1 FROM samples WHERE dataset_version_id=? AND sample_id=?" ) );
            if ( !lookup )
            {
                const QString message = lookup.error( m_impl->db );
                m_impl->rollback();
                return Result::failure( storeDiag( QStringLiteral( "dataset.store_query_failed" ),
                                                   message ) );
            }
            for ( const SampleRecord *pairRecord : pairRecords )
            {
                const auto &payload = std::get<PairSample>( pairRecord->payload() );
                for ( const QString &ref : { payload.primaryRef, payload.secondaryRef } )
                {
                    if ( batchIds.contains( ref ) )
                        continue;
                    lookup.reset();
                    lookup.bind( 1, versionId );
                    lookup.bind( 2, ref );
                    if ( lookup.stepRow() )
                        continue;
                    if ( lookup.stepFailed() )
                    {
                        const QString message = lookup.error( m_impl->db );
                        m_impl->rollback();
                        return Result::failure( storeDiag(
                            QStringLiteral( "dataset.store_query_failed" ), message ) );
                    }
                    m_impl->rollback();
                    return Result::failure( storeDiag(
                        QStringLiteral( "dataset.sample_not_found" ),
                        QStringLiteral( "pair sample %1 references missing member %2" )
                            .arg( pairRecord->sampleId(), ref ) ) );
                }
            }
        }
    }
    qint64 nextOrder = 0;
    {
        StoreStmt maxOrder( m_impl->db, QStringLiteral(
            "SELECT COALESCE(MAX(roword),0) FROM samples WHERE dataset_version_id=?" ) );
        if ( !maxOrder )
        {
            // R24-B: a failed prepare is not "order starts at 0" — restarting
            // roword silently duplicated pagination order for later rows.
            // Capture the error BEFORE rollback (ROLLBACK resets it).
            const QString message = maxOrder.error( m_impl->db );
            m_impl->rollback();
            return Result::failure( storeDiag( QStringLiteral( "dataset.store_query_failed" ),
                                               message ) );
        }
        maxOrder.bind( 1, versionId );
        if ( maxOrder.stepRow() )
            nextOrder = maxOrder.i64( 0 ) + 1;
        else if ( maxOrder.stepFailed() )
        {
            const QString message = maxOrder.error( m_impl->db );
            m_impl->rollback();
            return Result::failure( storeDiag( QStringLiteral( "dataset.store_query_failed" ),
                                               message ) );
        }
    }
    StoreStmt insert( m_impl->db, QStringLiteral(
        "INSERT INTO samples(dataset_version_id, sample_id, kind, group_id, time_ms,"
        " weight, json, roword) VALUES(?,?,?,?,?,?,?,?)" ) );
    if ( !insert )
    {
        const QString message = insert.error( m_impl->db );
        m_impl->rollback();
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_query_failed" ),
                                           message ) );
    }
    for ( const SampleRecord &sample : samples )
    {
        insert.reset();
        insert.bind( 1, versionId );
        insert.bind( 2, sample.sampleId() );
        insert.bind( 3, sampleKindToString( sample.kind() ) );
        insert.bind( 4, sample.groupId() );
        insert.bind( 5, sample.timeUtc().isValid() ? sample.timeUtc().toMSecsSinceEpoch()
                                                : qint64( 0 ) );
        insert.bind( 6, sample.weight() );
        insert.bind( 7, jsonToText( sample.toJson() ) );
        insert.bind( 8, nextOrder++ );
        if ( !insert.step() )
        {
            // The PRIMARY KEY(version, sample_id) makes duplicates loud, but
            // ONLY constraint failures are idempotency conflicts. IOERR/FULL/
            // BUSY/CORRUPT are storage failures; mislabelling them as a
            // duplicate would tell callers the batch can be treated as an
            // already-ingested conflict. Capture sqlite state BEFORE rollback
            // (ROLLBACK resets it).
            const int sqliteCode = sqlite3_errcode( m_impl->db );
            const int extendedSqliteCode = sqlite3_extended_errcode( m_impl->db );
            const QString message = insert.error( m_impl->db );
            m_impl->rollback();
            if ( ( sqliteCode & 0xff ) == SQLITE_CONSTRAINT && extendedSqliteCode != SQLITE_CONSTRAINT_TRIGGER )
            {
                return Result::failure( storeDiag(
                    QStringLiteral( "dataset.conflict" ),
                    QStringLiteral( "sample %1 duplicates an existing sample or violates"
                                    " a constraint: %2" )
                        .arg( sample.sampleId(), message ) ) );
            }
            return Result::failure( storeDiag(
                QStringLiteral( "dataset.store_write_failed" ),
                QStringLiteral( "sample %1 could not be stored: %2" )
                    .arg( sample.sampleId(), message ) ) );
        }
    }
    if ( !m_impl->commit( nullptr ) )
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_write_failed" ),
                                           QStringLiteral( "commit failed" ) ) );
    return Result::success();
}

std::optional<SampleRecord> DatasetStore::sampleById( const DatasetVersionId &versionId,
                                                      const SampleId &sampleId ) const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    if ( !m_impl )
        return std::nullopt;
    QMutexLocker lock( &m_impl->mutex );
    StoreStmt stmt( m_impl->db, QStringLiteral(
        "SELECT json FROM samples WHERE dataset_version_id=? AND sample_id=?" ) );
    if ( !stmt )
        return std::nullopt;
    stmt.bind( 1, versionId.toString() );
    stmt.bind( 2, sampleId.toString() );
    if ( !stmt.stepRow() )
        return std::nullopt;
    const auto parsed = SampleRecord::fromJson( textToJson( stmt.text( 0 ) ) );
    return parsed ? std::optional<SampleRecord>( parsed.value() ) : std::nullopt;
}

sicnu::data::Result<QPair<qint64, QVector<SampleRecord>>> DatasetStore::samplesPage(
    const DatasetVersionId &versionId, qint64 offset, qint64 limit ) const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    using Result = sicnu::data::Result<QPair<qint64, QVector<SampleRecord>>>;
    if ( !m_impl )
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_closed" ),
                                           QStringLiteral( "store is not open" ) ) );
    limit = qBound<qint64>( qint64( 1 ), limit, kMaxPageSize );
    offset = qMax<qint64>( 0, offset );

    QMutexLocker lock( &m_impl->mutex );
    qint64 total = 0;
    {
        StoreStmt count( m_impl->db, QStringLiteral(
            "SELECT COUNT(*) FROM samples WHERE dataset_version_id=?" ) );
        // The count feeds pagination math: a failed prepare/step must refuse
        // the page instead of reporting total=0 as a clean empty result
        // (#1448 — count fail-open was the last silent-total path here).
        if ( !count )
            return Result::failure( storeDiag( QStringLiteral( "dataset.store_query_failed" ),
                                               count.error( m_impl->db ) ) );
        count.bind( 1, versionId.toString() );
        if ( !count.stepRow() || count.stepFailed() )
            return Result::failure( storeDiag( QStringLiteral( "dataset.store_query_failed" ),
                                               count.error( m_impl->db ) ) );
        total = count.i64( 0 );
    }
    StoreStmt stmt( m_impl->db, QStringLiteral(
        "SELECT json FROM samples WHERE dataset_version_id=? ORDER BY roword LIMIT ? OFFSET ?" ) );
    if ( !stmt )
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_query_failed" ),
                                           stmt.error( m_impl->db ) ) );
    stmt.bind( 1, versionId.toString() );
    stmt.bind( 2, limit );
    stmt.bind( 3, offset );
    QVector<SampleRecord> records;
    while ( stmt.stepRow() )
    {
        // A corrupt sample row fails the page loudly: primary data must not
        // silently shrink (fail-conservative, ADR 0130).
        auto parsed = SampleRecord::fromJson( textToJson( stmt.text( 0 ) ) );
        if ( !parsed )
            return Result::failure( storeDiag(
                QStringLiteral( "dataset.corrupt_sample" ),
                parsed.diagnostics().isEmpty()
                    ? QStringLiteral( "corrupt sample row" )
                    : parsed.diagnostics().first().message ) );
        records.append( parsed.value() );
    }
    // Checked AFTER the loop: inside it stepRow() has already returned ROW,
    // so an in-body test could never fire — a mid-scan ERROR (CORRUPT/IOERR)
    // silently truncated the page as success (#1448/#1457, same repair as
    // ExperimentStore::listRunsByCursor).
    if ( stmt.stepFailed() )
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_query_failed" ),
                                           stmt.error( m_impl->db ) ) );
    return Result::success( qMakePair( total, records ) );
}

sicnu::data::Result<DatasetStore::SampleCursorPage> DatasetStore::samplesPageCursor(
    const DatasetVersionId &versionId, const QString &cursor, qint64 limit ) const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    using Result = sicnu::data::Result<SampleCursorPage>;
    if ( !m_impl )
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_closed" ),
                                           QStringLiteral( "store is not open" ) ) );
    limit = qBound<qint64>( qint64( 1 ), limit, kMaxPageSize );

    // Decode the resume point. The cursor echoes the version id so a stale
    // or shuffled cursor fails typed instead of paging a different version.
    qint64 afterRoword = -1;
    QString afterSampleId;
    if ( !cursor.isEmpty() )
    {
        const auto decoded = sicnu::data::QueryCursor::decode( cursor );
        if ( !decoded )
            return Result::failure( decoded.diagnostics() );
        const QStringList &parts = decoded.value();
        if ( parts.size() != 3 || parts.first() != versionId.toString() )
            return Result::failure( storeDiag(
                QStringLiteral( "dataset.cursor_mismatch" ),
                QStringLiteral( "cursor was issued for a different version" ) ) );
        bool rowordOk = false;
        afterRoword = parts.at( 1 ).toLongLong( &rowordOk );
        if ( !rowordOk )
            return Result::failure( storeDiag( QStringLiteral( "data.cursor_invalid" ),
                                               QStringLiteral( "cursor keyset is not numeric" ) ) );
        afterSampleId = parts.at( 2 );
    }

    QMutexLocker lock( &m_impl->mutex );
    SampleCursorPage page;
    {
        StoreStmt count( m_impl->db, QStringLiteral(
            "SELECT COUNT(*) FROM samples WHERE dataset_version_id=?" ) );
        if ( !count )
            return Result::failure( storeDiag( QStringLiteral( "dataset.store_query_failed" ),
                                               count.error( m_impl->db ) ) );
        count.bind( 1, versionId.toString() );
        if ( !count.stepRow() || count.stepFailed() )
            return Result::failure( storeDiag( QStringLiteral( "dataset.store_query_failed" ),
                                               count.error( m_impl->db ) ) );
        page.total = count.i64( 0 );
    }

    StoreStmt stmt( m_impl->db, cursor.isEmpty()
        ? QStringLiteral(
            "SELECT roword, sample_id, json FROM samples"
            " WHERE dataset_version_id=? ORDER BY roword, sample_id LIMIT ?" )
        : QStringLiteral(
            "SELECT roword, sample_id, json FROM samples"
            " WHERE dataset_version_id=? AND (roword > ? OR (roword = ? AND sample_id > ?))"
            " ORDER BY roword, sample_id LIMIT ?" ) );
    if ( !stmt )
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_query_failed" ),
                                           stmt.error( m_impl->db ) ) );
    stmt.bind( 1, versionId.toString() );
    if ( !cursor.isEmpty() )
    {
        stmt.bind( 2, afterRoword );
        stmt.bind( 3, afterRoword );
        stmt.bind( 4, afterSampleId );
        stmt.bind( 5, limit );
    }
    else
    {
        stmt.bind( 2, limit );
    }
    while ( stmt.stepRow() )
    {
        const qint64 roword = stmt.i64( 0 );
        const QString sampleId = stmt.text( 1 );
        auto parsed = SampleRecord::fromJson( textToJson( stmt.text( 2 ) ) );
        if ( !parsed )
        {
            // Same fail-conservative rule as samplesPage: primary data never
            // silently shrinks past a corrupt row.
            return Result::failure( storeDiag(
                QStringLiteral( "dataset.corrupt_sample" ),
                parsed.diagnostics().isEmpty()
                    ? QStringLiteral( "corrupt sample row" )
                    : parsed.diagnostics().first().message ) );
        }
        page.samples.append( parsed.value() );
        page.nextCursor = sicnu::data::QueryCursor::encode(
            { versionId.toString(), QString::number( roword ), sampleId } );
    }
    if ( stmt.stepFailed() )
        // Checked BEFORE the exhaustion rule: a mid-scan step ERROR
        // (CORRUPT/IOERR) must not clear the cursor and end the walk as
        // "done" — that would silently drop the tail of the table (#1448).
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_query_failed" ),
                                           stmt.error( m_impl->db ) ) );
    if ( int( page.samples.size() ) < limit )
        page.nextCursor.clear(); // exhausted: the walk terminates cleanly
    return Result::success( page );
}

qint64 DatasetStore::sampleCount( const DatasetVersionId &versionId, QString *scanError ) const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    if ( !m_impl )
    {
        noteScanError( scanError, QStringLiteral( "store is not open" ) );
        return 0;
    }
    QMutexLocker lock( &m_impl->mutex );
    StoreStmt count( m_impl->db, QStringLiteral(
        "SELECT COUNT(*) FROM samples WHERE dataset_version_id=?" ) );
    if ( !count )
    {
        noteScanError( scanError, count.error( m_impl->db ) );
        return 0;
    }
    count.bind( 1, versionId.toString() );
    if ( count.stepRow() )
        return count.i64( 0 );
    noteScanError( scanError, count.error( m_impl->db ) ); // R15-B (B07 tail)
    return 0;
}

QVector<QString> DatasetStore::sampleGroupIds( const DatasetVersionId &versionId,
                                               qint64 limit,
    QString *scanError ) const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    QVector<QString> groups;
    if ( !m_impl )
    {
        noteScanError( scanError, QStringLiteral( "store is not open" ) );
        return groups;
    }
    QMutexLocker lock( &m_impl->mutex );
    StoreStmt stmt( m_impl->db, QStringLiteral(
        "SELECT DISTINCT group_id FROM samples WHERE dataset_version_id=? AND group_id!=''"
        " ORDER BY group_id LIMIT ?" ) );
    if ( !stmt )
    {
        noteScanError( scanError, stmt.error( m_impl->db ) );
        return groups;
    }
    stmt.bind( 1, versionId.toString() );
    stmt.bind( 2, qBound<qint64>( qint64( 1 ), limit, 100000 ) );
    while ( stmt.stepRow() )
        groups.append( stmt.text( 0 ) );
    // R15-B (B07 tail, #1448/#1457): a scan that ended on an ERROR is not
    // "no more rows" — refuse the partial result instead of returning it.
    if ( stmt.stepFailed() )
    {
        noteScanError( scanError, stmt.error( m_impl->db ) );
        return {};
    }
    return groups;
}

sicnu::data::Result<void> DatasetStore::removeSample( const DatasetVersionId &versionId,
                                                      const SampleId &sampleId )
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
    // #1171 + #1457: the delete must take the sample's facet rows with it —
    // every facet query reads sample_facets with no join to samples, so
    // orphaned rows kept counting ghosts in facetDistribution / crossCounts /
    // names forever. Both deletes run in ONE transaction (dataset_store.h:10):
    // the base row goes first so a missing sample reports not_found with the
    // facets untouched (rollback), and a failed facet delete rolls the base
    // row back instead of leaving the #1171 half-applied state.
    // R24-B (#811 playbook, same as addSamples): the draft gate runs inside
    // the transaction so a concurrent commit cannot slip between check and
    // delete.
    if ( !m_impl->begin( nullptr ) )
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_write_failed" ),
                                           QStringLiteral( "cannot begin transaction" ) ) );
    {
        const auto status = versionStatusLocked( m_impl->db, versionId.toString() );
        if ( !status )
        {
            m_impl->rollback();
            return Result::failure( storeDiag( QStringLiteral( "dataset.not_found" ),
                                               QStringLiteral( "version %1 does not exist" )
                                                   .arg( versionId.toString() ) ) );
        }
        if ( *status != DatasetVersionStatus::Draft )
        {
            m_impl->rollback();
            return Result::failure( notDraft( versionId.toString() ) );
        }
    }
    {
        // Annotations are immutable evidence chains and are indexed by the
        // sample they describe. Deleting the sample underneath them would
        // create orphan rows that label QA cannot join back to the version;
        // there is no cascade that can preserve that evidence, so removal is
        // a typed conflict instead.
        StoreStmt references( m_impl->db, QStringLiteral(
            "SELECT 1 FROM annotations WHERE dataset_version_id=? AND target_sample_id=? LIMIT 1" ) );
        if ( !references )
        {
            const QString message = references.error( m_impl->db );
            m_impl->rollback();
            return Result::failure( storeDiag( QStringLiteral( "dataset.store_query_failed" ),
                                               message ) );
        }
        references.bind( 1, versionId.toString() );
        references.bind( 2, sampleId.toString() );
        const bool referenced = references.stepRow();
        if ( !referenced && references.stepFailed() )
        {
            const QString message = references.error( m_impl->db );
            m_impl->rollback();
            return Result::failure( storeDiag( QStringLiteral( "dataset.store_query_failed" ),
                                               message ) );
        }
        if ( referenced )
        {
            m_impl->rollback();
            return Result::failure( storeDiag(
                QStringLiteral( "dataset.sample_has_annotations" ),
                QStringLiteral( "sample %1 in version %2 is referenced by annotations"
                                " and cannot be removed" )
                    .arg( sampleId.toString(), versionId.toString() ) ) );
        }
    }
    StoreStmt stmt( m_impl->db, QStringLiteral(
        "DELETE FROM samples WHERE dataset_version_id=? AND sample_id=?" ) );
    if ( !stmt )
    {
        // Capture the sqlite error BEFORE rollback: a successful ROLLBACK
        // resets the connection's error string (same ordering as the step
        // failure branch below) so the diagnostic would read "not an error".
        const QString message = stmt.error( m_impl->db );
        m_impl->rollback();
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_query_failed" ),
                                           message ) );
    }
    stmt.bind( 1, versionId.toString() );
    stmt.bind( 2, sampleId.toString() );
    if ( !stmt.step() )
    {
        // Capture the sqlite error BEFORE rollback: a successful ROLLBACK
        // resets the connection's error string (same ordering as
        // commitVersionImpl) so the diagnostic would read "not an error".
        const QString message = stmt.error( m_impl->db );
        m_impl->rollback();
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_write_failed" ),
                                           message ) );
    }
    if ( stmt.changes( m_impl->db ) != 1 )
    {
        m_impl->rollback();
        return Result::failure( storeDiag( QStringLiteral( "dataset.not_found" ),
                                           QStringLiteral( "sample %1 not in version %2" )
                                               .arg( sampleId.toString(), versionId.toString() ) ) );
    }
    StoreStmt facetStmt( m_impl->db, QStringLiteral(
        "DELETE FROM sample_facets WHERE dataset_version_id=? AND sample_id=?" ) );
    if ( !facetStmt )
    {
        // Same capture-before-rollback ordering: keep the prepare cause
        // (damaged schema / refused DELETE) visible to the caller.
        const QString message = facetStmt.error( m_impl->db );
        m_impl->rollback();
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_query_failed" ),
                                           message ) );
    }
    facetStmt.bind( 1, versionId.toString() );
    facetStmt.bind( 2, sampleId.toString() );
    // Injected facet-delete failure (test-only arming): routes through the
    // REAL failure branch — rollback — so the already-executed base-row
    // delete is undone and the store keeps the sample whole (#1457).
    // Evaluated exactly once: a NextN fault must not be consumed twice.
    const bool injected = SICNU_FAULT_POINT( "dataset_store.remove_sample" );
    if ( !facetStmt.step() || injected )
    {
        const QString message =
            injected ? QStringLiteral( "injected facet-delete fault" )
                     : facetStmt.error( m_impl->db );
        m_impl->rollback();
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_write_failed" ),
                                           message ) );
    }
    if ( !m_impl->commit( nullptr ) )
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_write_failed" ),
                                           QStringLiteral( "commit failed" ) ) );
    return Result::success();
}

// --- annotations ----------------------------------------------------------------

sicnu::data::Result<void> DatasetStore::addAnnotation( const AnnotationRecord &annotation )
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
    const auto validated = validateAnnotation( annotation );
    if ( !validated )
        return Result::failure( validated.diagnostics() );

    // R24-B: the draft gate moved INTO the write transaction below (the
    // insert used to be bare autocommit with the check out here — a
    // concurrent commit on a second connection could slip between the two
    // and freeze an annotation into a committed version).

    // Schema-aware fail-fast: a non-empty class code must resolve inside the
    // referenced schema version. An unknown code is refused at ingest — a
    // stored annotation with a ghost code would silently poison every
    // consumer that joins labels through the ontology.
    if ( !annotation.classCode().isEmpty() )
    {
        auto refuse = []( const QString &detail ) {
            return Result::failure( storeDiag(
                QStringLiteral( "dataset.annotation_invalid" ), detail ) );
        };
        if ( annotation.labelSchemaId().isEmpty() )
            return refuse( QStringLiteral( "annotation %1: class_code '%2' requires a label schema" )
                               .arg( annotation.annotationId(), annotation.classCode() ) );
        StoreStmt schemaStmt( m_impl->db, QStringLiteral(
            "SELECT json FROM label_schemas WHERE schema_id=? AND version=?" ) );
        if ( !schemaStmt )
            return Result::failure( storeDiag( QStringLiteral( "dataset.store_query_failed" ),
                                               schemaStmt.error( m_impl->db ) ) );
        schemaStmt.bind( 1, annotation.labelSchemaId() );
        schemaStmt.bind( 2, static_cast<qint64>( annotation.labelSchemaVersion() ) );
        std::optional<LabelSchema> schema;
        const bool schemaRow = schemaStmt.stepRow();
        if ( !schemaRow && schemaStmt.stepFailed() )
        {
            return Result::failure( storeDiag(
                QStringLiteral( "dataset.store_query_failed" ),
                QStringLiteral( "reading label schema %1@%2 failed: %3" )
                    .arg( annotation.labelSchemaId() )
                    .arg( annotation.labelSchemaVersion() )
                    .arg( schemaStmt.error( m_impl->db ) ) ) );
        }
        if ( schemaRow )
        {
            const auto parsed = LabelSchema::fromJson( textToJson( schemaStmt.text( 0 ) ) );
            if ( parsed )
                schema = std::move( parsed.value() );
            else
            {
                return Result::failure( storeDiag(
                    QStringLiteral( "dataset.corrupt_label_schema" ),
                    QStringLiteral( "label schema %1@%2 is stored but not parseable" )
                        .arg( annotation.labelSchemaId() )
                        .arg( annotation.labelSchemaVersion() ) ) );
            }
        }
        if ( !schema )
            return refuse( QStringLiteral( "annotation %1: label schema %2@%3 not found" )
                               .arg( annotation.annotationId(), annotation.labelSchemaId() )
                               .arg( annotation.labelSchemaVersion() ) );
        if ( schema.value().classByCode( annotation.classCode() ) == nullptr )
            return refuse( QStringLiteral( "annotation %1: unknown class code '%2' under schema %3@%4" )
                               .arg( annotation.annotationId(), annotation.classCode(),
                                     annotation.labelSchemaId() )
                               .arg( annotation.labelSchemaVersion() ) );
    }

    if ( annotation.revision() == 1 )
    {
        // First revision must not collide with an existing chain head.
        StoreStmt existing( m_impl->db, QStringLiteral(
            "SELECT 1 FROM annotations WHERE annotation_id=? AND revision=1" ) );
        if ( !existing )
            return Result::failure( storeDiag( QStringLiteral( "dataset.store_query_failed" ),
                                               existing.error( m_impl->db ) ) );
        existing.bind( 1, annotation.annotationId() );
        if ( existing.stepRow() )
            return Result::failure( storeDiag( QStringLiteral( "dataset.conflict" ),
                                               QStringLiteral( "annotation %1 already exists" )
                                                   .arg( annotation.annotationId() ) ) );
    }
    else
    {
        // Chain integrity: revision n must continue the stored n-1 record.
        StoreStmt previous( m_impl->db, QStringLiteral(
            "SELECT json FROM annotations WHERE annotation_id=? AND revision=?" ) );
        if ( !previous )
            return Result::failure( storeDiag( QStringLiteral( "dataset.store_query_failed" ),
                                               previous.error( m_impl->db ) ) );
        previous.bind( 1, annotation.annotationId() );
        previous.bind( 2, annotation.parentRevision() );
        if ( !previous.stepRow() )
            return Result::failure( storeDiag(
                QStringLiteral( "dataset.annotation_chain_broken" ),
                QStringLiteral( "revision %1 claims parent %2 which is not stored" )
                    .arg( annotation.revision() )
                    .arg( annotation.parentRevision() ) ) );
        const auto parent = AnnotationRecord::fromJson( textToJson( previous.text( 0 ) ) );
        if ( !parent || !isContinuationOf( annotation, parent.value() ) )
            return Result::failure( storeDiag(
                QStringLiteral( "dataset.annotation_chain_broken" ),
                QStringLiteral( "revision %1 does not continue the stored chain" )
                    .arg( annotation.revision() ) ) );
    }

    // R24-B (#811 playbook): draft gate + insert share one BEGIN IMMEDIATE
    // transaction (the insert used to be bare autocommit).
    if ( !m_impl->begin( nullptr ) )
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_write_failed" ),
                                           QStringLiteral( "cannot begin transaction" ) ) );
    {
        const auto status = versionStatusLocked( m_impl->db, annotation.datasetVersionId() );
        if ( !status )
        {
            m_impl->rollback();
            return Result::failure( storeDiag( QStringLiteral( "dataset.not_found" ),
                                               QStringLiteral( "version %1 does not exist" )
                                                   .arg( annotation.datasetVersionId() ) ) );
        }
        if ( *status != DatasetVersionStatus::Draft )
        {
            m_impl->rollback();
            return Result::failure( notDraft( annotation.datasetVersionId() ) );
        }
    }
    {
        // Target integrity is part of the write transaction: the annotation
        // names BOTH a version and a sample, so the sample row must exist in
        // that same version when the insert commits. Checking outside the
        // transaction (or not at all) lets removeSample cross the check and
        // leaves invisible cross-version/orphan labels.
        StoreStmt target( m_impl->db, QStringLiteral(
            "SELECT 1 FROM samples WHERE dataset_version_id=? AND sample_id=?" ) );
        if ( !target )
        {
            const QString message = target.error( m_impl->db );
            m_impl->rollback();
            return Result::failure( storeDiag( QStringLiteral( "dataset.store_query_failed" ),
                                               message ) );
        }
        target.bind( 1, annotation.datasetVersionId() );
        target.bind( 2, annotation.targetSampleId() );
        const bool targetRow = target.stepRow();
        if ( !targetRow && target.stepFailed() )
        {
            const QString message = target.error( m_impl->db );
            m_impl->rollback();
            return Result::failure( storeDiag( QStringLiteral( "dataset.store_query_failed" ),
                                               message ) );
        }
        if ( !targetRow )
        {
            m_impl->rollback();
            return Result::failure( storeDiag(
                QStringLiteral( "dataset.sample_not_found" ),
                QStringLiteral( "annotation target sample %1 is not in version %2" )
                    .arg( annotation.targetSampleId(), annotation.datasetVersionId() ) ) );
        }
    }
    StoreStmt insert( m_impl->db, QStringLiteral(
        "INSERT INTO annotations(annotation_id, revision, target_sample_id,"
        " dataset_version_id, json, created_ms) VALUES(?,?,?,?,?,?)" ) );
    if ( !insert )
    {
        const QString message = insert.error( m_impl->db );
        m_impl->rollback();
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_query_failed" ),
                                           message ) );
    }
    insert.bind( 1, annotation.annotationId() );
    insert.bind( 2, annotation.revision() );
    insert.bind( 3, annotation.targetSampleId() );
    insert.bind( 4, annotation.datasetVersionId() );
    insert.bind( 5, jsonToText( annotation.toJson() ) );
    insert.bind( 6, QDateTime::currentMSecsSinceEpoch() );
    if ( !insert.step() )
    {
        const QString message = insert.error( m_impl->db );
        m_impl->rollback();
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_write_failed" ),
                                           message ) );
    }
    if ( !m_impl->commit( nullptr ) )
        return Result::failure( storeDiag( QStringLiteral( "dataset.store_write_failed" ),
                                           QStringLiteral( "commit failed" ) ) );
    return Result::success();
}

std::optional<AnnotationRecord> DatasetStore::annotationTip( const QString &annotationId,
                                                             QString *scanError ) const
{
    if ( scanError )
        scanError->clear();
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    if ( !m_impl )
    {
        noteScanError( scanError, QStringLiteral( "store is not open" ) );
        return std::nullopt;
    }
    QMutexLocker lock( &m_impl->mutex );
    StoreStmt stmt( m_impl->db, QStringLiteral(
        "SELECT json FROM annotations WHERE annotation_id=? ORDER BY revision DESC LIMIT 1" ) );
    if ( !stmt )
    {
        noteScanError( scanError, stmt.error( m_impl->db ) );
        return std::nullopt;
    }
    stmt.bind( 1, annotationId );
    if ( !stmt.stepRow() )
    {
        // A scan that ended on an ERROR is not "annotation absent" (#2165).
        if ( stmt.stepFailed() )
            noteScanError( scanError, stmt.error( m_impl->db ) );
        return std::nullopt;
    }
    const auto parsed = AnnotationRecord::fromJson( textToJson( stmt.text( 0 ) ) );
    if ( !parsed )
    {
        noteScanError( scanError,
                       parsed.diagnostics().isEmpty()
                           ? QStringLiteral( "corrupt annotation row" )
                           : parsed.diagnostics().first().message );
        return std::nullopt;
    }
    return parsed.value();
}

QVector<AnnotationRecord> DatasetStore::annotationHistory( const QString &annotationId,
    QString *scanError ) const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    QVector<AnnotationRecord> history;
    if ( !m_impl )
    {
        noteScanError( scanError, QStringLiteral( "store is not open" ) );
        return history;
    }
    QMutexLocker lock( &m_impl->mutex );
    StoreStmt stmt( m_impl->db, QStringLiteral(
        "SELECT json FROM annotations WHERE annotation_id=? ORDER BY revision" ) );
    if ( !stmt )
    {
        noteScanError( scanError, stmt.error( m_impl->db ) );
        return history;
    }
    stmt.bind( 1, annotationId );
    while ( stmt.stepRow() )
    {
        auto record = AnnotationRecord::fromJson( textToJson( stmt.text( 0 ) ) );
        if ( !record )
        {
            noteScanError( scanError,
                           record.diagnostics().isEmpty()
                               ? QStringLiteral( "corrupt annotation row" )
                               : record.diagnostics().first().message );
            return {};
        }
        history.append( record.value() );
    }
    // R15-B (B07 tail, #1448/#1457): a scan that ended on an ERROR is not
    // "no more rows" — refuse the partial result instead of returning it.
    if ( stmt.stepFailed() )
    {
        noteScanError( scanError, stmt.error( m_impl->db ) );
        return {};
    }
    return history;
}

QVector<AnnotationRecord> DatasetStore::annotationsOfSample( const QString &sampleId,
                                                             qint64 limit,
    QString *scanError,
    const QString &datasetVersionId ) const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    QVector<AnnotationRecord> tips;
    if ( !m_impl )
    {
        noteScanError( scanError, QStringLiteral( "store is not open" ) );
        return tips;
    }
    QMutexLocker lock( &m_impl->mutex );
    // #2784: sample identity is VERSION-scoped (the samples table's primary
    // key is (dataset_version_id, sample_id)) — an unscoped annotation query
    // let a newer version's labels flow into another version's QA catalog /
    // leakage audit. Bind the version when the caller passes one.
    StoreStmt stmt( m_impl->db, QStringLiteral(
        "SELECT json FROM annotations AS a WHERE target_sample_id=?"
        " AND (?='' OR a.dataset_version_id=?) AND revision ="
        " (SELECT MAX(revision) FROM annotations AS b WHERE b.annotation_id = a.annotation_id)"
        " ORDER BY created_ms, annotation_id LIMIT ?" ) );
    if ( !stmt )
    {
        noteScanError( scanError, stmt.error( m_impl->db ) );
        return tips;
    }
    stmt.bind( 1, sampleId );
    stmt.bind( 2, datasetVersionId );
    stmt.bind( 3, datasetVersionId );
    stmt.bind( 4, qBound<qint64>( qint64( 1 ), limit, qint64( 10000 ) ) );
    while ( stmt.stepRow() )
    {
        auto record = AnnotationRecord::fromJson( textToJson( stmt.text( 0 ) ) );
        if ( !record )
        {
            noteScanError( scanError,
                           record.diagnostics().isEmpty()
                               ? QStringLiteral( "corrupt annotation row" )
                               : record.diagnostics().first().message );
            return {};
        }
        tips.append( record.value() );
    }
    // R15-B (B07 tail, #1448/#1457): a scan that ended on an ERROR is not
    // "no more rows" — refuse the partial result instead of returning it.
    if ( stmt.stepFailed() )
    {
        noteScanError( scanError, stmt.error( m_impl->db ) );
        return {};
    }
    return tips;
}

std::optional<AnnotationRecord> DatasetStore::latestAnnotationTip( const QString &sampleId,
                                                                   QString *scanError,
                                                                   const QString &datasetVersionId ) const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    if ( !m_impl )
    {
        noteScanError( scanError, QStringLiteral( "store is not open" ) );
        return std::nullopt;
    }
    QMutexLocker lock( &m_impl->mutex );
    // A sample may carry several annotation chains; "the current label" is the
    // newest tip, not the first row of a revision-ascending scan (#2165).
    // #2784: version-scoped like annotationsOfSample — the newest tip of the
    // REQUESTED version, never another version's newer label.
    StoreStmt stmt( m_impl->db, QStringLiteral(
        "SELECT json FROM annotations AS a WHERE target_sample_id=?"
        " AND (?='' OR a.dataset_version_id=?) AND revision ="
        " (SELECT MAX(revision) FROM annotations AS b WHERE b.annotation_id = a.annotation_id)"
        " ORDER BY created_ms DESC, annotation_id DESC LIMIT 1" ) );
    if ( !stmt )
    {
        noteScanError( scanError, stmt.error( m_impl->db ) );
        return std::nullopt;
    }
    stmt.bind( 1, sampleId );
    stmt.bind( 2, datasetVersionId );
    stmt.bind( 3, datasetVersionId );
    if ( !stmt.stepRow() )
    {
        // A scan that ended on an ERROR is not "no labels".
        if ( stmt.stepFailed() )
            noteScanError( scanError, stmt.error( m_impl->db ) );
        return std::nullopt;
    }
    const auto record = AnnotationRecord::fromJson( textToJson( stmt.text( 0 ) ) );
    if ( !record )
    {
        noteScanError( scanError,
                       record.diagnostics().isEmpty()
                           ? QStringLiteral( "corrupt annotation row" )
                           : record.diagnostics().first().message );
        return std::nullopt;
    }
    return record.value();
}

} // namespace sicnu::dataset
