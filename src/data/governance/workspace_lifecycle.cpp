// workspace_lifecycle.cpp — see workspace_lifecycle.h for the contract.
#include "workspace_lifecycle.h"

#include "workspace_service.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>

namespace sicnu::workspace
{

// Need WAL checkpoint access before copying the DB file.
namespace
{
// Snapshot consistency contract (issue #751): the WAL is folded into the main
// DB file before the copy so the DB file alone is consistent. A failed
// checkpoint makes the caller refuse the DB copy (fail-conservative) instead
// of copying a hot WAL database with the log discarded.
bool checkpointStore( GovernanceStore &store )
{
    return store.checkpointForBackup();
}

/// Remote locator spellings (same vocabulary as RelinkService/Validator).
/// The cleanup plan must never call QFileInfo::exists() on them: a remote
/// asset imported via importRemote used to look like a vanished local file
/// and was planned as an orphan row (F-S-data-05-04, #2165).
bool isRemoteLocator( const QString &path )
{
    return path.startsWith( QLatin1String( "/vsi" ) )
           || path.startsWith( QLatin1String( "http://" ) )
           || path.startsWith( QLatin1String( "https://" ) )
           || path.startsWith( QLatin1String( "s3://" ) )
           || path.startsWith( QLatin1String( "gs://" ) )
           || path.startsWith( QLatin1String( "az://" ) );
}

void pruneSnapshots( const QString &snapshotDir, const QString &base, int keep, int *pruned )
{
    // keep < 0 makes (size - keep) larger than the list (and can itself
    // overflow). entries.at() then throws. Refuse the deletion instead.
    if ( keep < 0 )
        return;
    QDir dir( snapshotDir );
    const QStringList entries =
        dir.entryList( QStringList{ base + QStringLiteral( "-*.snapshot" ) }, QDir::Dirs, QDir::Name );
    const int excess = entries.size() - keep;
    for ( int i = 0; i < excess; ++i )
    {
        if ( dir.rmdir( entries.at( i ) ) || QDir( dir.filePath( entries.at( i ) ) ).removeRecursively() )
            ++( *pruned );
    }
}
} // namespace

// --- Snapshot -----------------------------------------------------------------

SnapshotService::SnapshotService( WorkspaceService &service )
    : m_service( service )
{
}

SnapshotReport SnapshotService::createSnapshot( const QString &projectFile, const QString &snapshotDir, int keep )
{
    SnapshotReport report;
    const QFileInfo projectInfo( projectFile );
    if ( !projectInfo.exists() )
    {
        report.error = QStringLiteral( "project file %1 does not exist" ).arg( projectFile );
        return report;
    }
    const QString base = projectInfo.completeBaseName();
    const QString stamp = QDateTime::currentDateTimeUtc().toString( QStringLiteral( "yyyyMMdd-HHmmss-zzz" ) );
    QString destination =
        QDir( snapshotDir ).filePath( base + QStringLiteral( "-" ) + stamp + QStringLiteral( ".snapshot" ) );
    // Millisecond stamps can collide when snapshots are taken in a tight loop;
    // disambiguate with a counter suffix instead of failing the copy.
    int uniquifier = 1;
    while ( QFileInfo::exists( destination ) )
    {
        destination = QDir( snapshotDir ).filePath(
            base + QStringLiteral( "-" ) + stamp + QStringLiteral( "-%1.snapshot" ).arg( ++uniquifier ) );
    }
    if ( !QDir().mkpath( destination ) )
    {
        report.error = QStringLiteral( "cannot create snapshot directory %1" ).arg( destination );
        return report;
    }

    // Project file (and any sidecar .governance.db).
    const QString projectCopy = QDir( destination ).filePath( projectInfo.fileName() );
    if ( !QFile::copy( projectFile, projectCopy ) )
    {
        report.error = QStringLiteral( "cannot copy project file" );
        QDir( destination ).removeRecursively();
        return report;
    }
    const QString dbPath = m_service.storePath();
    if ( !dbPath.isEmpty() && QFileInfo::exists( dbPath ) )
    {
        if ( !m_service.isStoreOpen() )
        {
            report.error = QStringLiteral(
                "governance store %1 exists but is not open; refusing a snapshot "
                "without governed state" ).arg( dbPath );
            QDir( destination ).removeRecursively();
            return report;
        }
        {
            if ( !checkpointStore( m_service.store() ) )
            {
                // Refuse rather than copy a database whose recent writes may
                // still live only in the WAL (snapshot would lose them, and a
                // concurrent writer could tear the copy). A read-only store
                // cannot run TRUNCATE either — snapshots need a writable
                // governance store by contract.
                report.error = QStringLiteral(
                    "governance store WAL could not be checkpointed; refusing "
                    "an inconsistent snapshot (retry with no active writers)" );
                QDir( destination ).removeRecursively();
                return report;
            }
            // R20-02: the DB copy gets the same failure handling as the
            // project-file copy above — an unchecked failure left ok=true
            // with a snapshot that holds NO governance state, and a restore
            // would silently lose every governed write.
            if ( !QFile::copy( dbPath, QDir( destination ).filePath( QFileInfo( dbPath ).fileName() ) ) )
            {
                report.error = QStringLiteral(
                    "cannot copy the governance store into the snapshot (DB copy failed "
                    "for %1)" ).arg( dbPath );
                QDir( destination ).removeRecursively();
                return report;
            }
            // After a successful TRUNCATE the log is folded into the main DB
            // file and reset — copying the DB file alone is the consistency
            // contract (issue #751). The -shm sidecar is never copied:
            // SQLite rebuilds and validates it, and it mutates under readers.
        }
    }

    pruneSnapshots( snapshotDir, base, keep, &report.pruned );

    report.snapshotPath = destination;
    report.ok = true;
    m_service.audit( QStringLiteral( "snapshot" ), QStringLiteral( "project.snapshot" ),
                     QStringLiteral( "workspace" ), QString(),
                     QJsonObject{ { QLatin1String( "path" ), destination } } );
    return report;
}

// --- Cleanup --------------------------------------------------------------------

CleanupService::CleanupService( WorkspaceService &service )
    : m_service( service )
{
}

CleanupReport CleanupService::plan( const CleanupOptions &options ) const
{
    CleanupReport report;
    const qint64 cutoff = options.olderThanMs;

    for ( const GovernedAsset &row : m_service.store().allAssets() )
    {
        if ( cutoff && row.updatedAtMs > cutoff )
            continue;
        const bool localMissing = ( row.sizeBytes >= 0 || !row.canonicalSource.isEmpty() )
                                  && !isRemoteLocator( row.canonicalSource )
                                  && !QFileInfo::exists( row.canonicalSource );
        // Protection direction (12.0, single source of truth): a row is
        // referenced when ANY relationship row still points at it — dataset
        // memberships, result inputs, run outputs or downstream lineage
        // edges. The same predicate guards removeAsset, so plan() and
        // execute() can never disagree about what is removable (O4).
        const bool referenced =
            !m_service.store().collectAssetReferences( row.assetId, 1 ).isEmpty();

        if ( localMissing && referenced )
        {
            // Missing payload but live consumers: protect and report.
            GovernanceDiagnostic d;
            d.kind = DiagnosticKind::MissingFile;
            d.severity = DiagnosticSeverity::Warning;
            d.code = QStringLiteral( "cleanup.protected_missing" );
            d.entityKind = QStringLiteral( "asset" );
            d.entityId = row.assetId;
            d.message = QStringLiteral( "payload missing but downstream references keep it protected" );
            report.candidates.append( d );
            ++report.protectedCount;
        }
        else if ( localMissing && !referenced )
        {
            GovernanceDiagnostic d;
            d.kind = DiagnosticKind::MissingFile;
            d.severity = DiagnosticSeverity::Info;
            d.code = QStringLiteral( "cleanup.orphan_row" );
            d.entityKind = QStringLiteral( "asset" );
            d.entityId = row.assetId;
            d.message = QStringLiteral( "orphan catalog row for %1 (payload gone, nothing references it)" )
                            .arg( row.canonicalSource );
            d.repairSuggestion = QStringLiteral( "Run cleanup.execute to drop the catalog row (files are never touched)." );
            report.candidates.append( d );
        }
    }

    if ( options.includeStaleResults )
    {
        // Bound the orphan family before hydrating diagnostics. Fetch one
        // extra row as a truncation sentinel rather than materializing every
        // orphan in a large governance store.
        const qint64 orphanCap = GovernanceStore::kMaxPageSize;
        const QVector<ResultRecord> orphans = m_service.store().orphanResults( orphanCap + 1 );
        report.truncated = report.truncated || orphans.size() > orphanCap;
        const qsizetype orphanCount = qMin<qsizetype>( orphans.size(), orphanCap );
        for ( qsizetype i = 0; i < orphanCount; ++i )
        {
            const ResultRecord &orphan = orphans.at( i );
            bool anyArtifactAlive = false;
            for ( const ResultArtifact &artifact : orphan.artifacts )
                anyArtifactAlive |= QFileInfo::exists( artifact.path );
            if ( anyArtifactAlive )
                continue;
            GovernanceDiagnostic d;
            d.kind = DiagnosticKind::OrphanResult;
            d.severity = DiagnosticSeverity::Info;
            d.code = QStringLiteral( "cleanup.orphan_result" );
            d.entityKind = QStringLiteral( "result" );
            d.entityId = orphan.id.toString();
            d.message = QStringLiteral( "result '%1' has a missing run and no surviving artifacts" )
                            .arg( orphan.header.name );
            report.candidates.append( d );
        }
    }
    return report;
}

int CleanupReport::execute( WorkspaceService &service )
{
    int removed = 0;
    for ( const GovernanceDiagnostic &candidate : candidates )
    {
        if ( candidate.code != QLatin1String( "cleanup.orphan_row" )
             && candidate.code != QLatin1String( "cleanup.orphan_result" ) )
            continue;
        // Re-validate at execution time with the SAME predicate plan() used
        // (plus the removeAsset guard as the final backstop): a reference
        // created after plan() must abort the removal (stale candidate
        // protection).
        if ( candidate.entityKind == QLatin1String( "asset" )
             && !service.store().collectAssetReferences( candidate.entityId, 1 ).isEmpty() )
            continue;
        if ( candidate.entityKind == QLatin1String( "asset" ) )
        {
            // Payload re-check (plan/execute equivalence): a source restored
            // between plan() and execute() is no longer an orphan row — its
            // catalog record must survive, not be dropped as "payload gone"
            // (#2165). The reference guard above is not a substitute: it says
            // nothing about the file.
            const std::optional<GovernedAsset> row =
                service.store().assetById( candidate.entityId );
            if ( row && QFileInfo::exists( row->canonicalSource ) )
                continue;
            if ( service.store().removeAsset( candidate.entityId ) )
            {
                ++removed;
                service.audit( QStringLiteral( "cleanup" ), QStringLiteral( "cleanup.remove_row" ),
                               QStringLiteral( "asset" ), candidate.entityId,
                               QJsonObject{ { QLatin1String( "reason" ), candidate.code } } );
            }
        }
        else if ( candidate.entityKind == QLatin1String( "result" ) )
        {
            if ( service.store().removeResult( candidate.entityId ) )
            {
                ++removed;
                service.audit( QStringLiteral( "cleanup" ), QStringLiteral( "cleanup.remove_row" ),
                               QStringLiteral( "result" ), candidate.entityId,
                               QJsonObject{ { QLatin1String( "reason" ), candidate.code } } );
            }
        }
    }
    removedRows = removed;
    return removed;
}

QJsonObject CleanupReport::toJson() const
{
    QJsonArray array;
    for ( const GovernanceDiagnostic &d : candidates )
    {
        QJsonObject o;
        o.insert( QStringLiteral( "code" ), d.code );
        o.insert( QStringLiteral( "entityKind" ), d.entityKind );
        o.insert( QStringLiteral( "entityId" ), d.entityId );
        o.insert( QStringLiteral( "message" ), d.message );
        array.append( o );
    }
    return QJsonObject{ { QLatin1String( "candidates" ), array },
                        { QLatin1String( "protected" ), protectedCount },
                        { QLatin1String( "removedRows" ), removedRows },
                        { QLatin1String( "truncated" ), truncated } };
}

// --- Transactions -----------------------------------------------------------------

WorkspaceTransactionStack::WorkspaceTransactionStack( WorkspaceService &service, QObject *parent )
    : QObject( parent )
    , m_service( service )
{
}

bool WorkspaceTransactionStack::execute( std::unique_ptr<WorkspaceCommand> command )
{
    if ( !command )
        return false;
    if ( !command->apply( m_service ) )
        return false;
    m_undo.push_back( std::move( command ) );
    m_redo.clear();
    emit changed();
    return true;
}

bool WorkspaceTransactionStack::undo()
{
    if ( m_undo.empty() )
        return false;
    std::unique_ptr<WorkspaceCommand> command = std::move( m_undo.back() );
    m_undo.pop_back();
    if ( !command->revert( m_service ) )
        return false;  // failed revert is dropped from the stack (state already partially restored)
    m_redo.push_back( std::move( command ) );
    emit changed();
    return true;
}

bool WorkspaceTransactionStack::redo()
{
    if ( m_redo.empty() )
        return false;
    std::unique_ptr<WorkspaceCommand> command = std::move( m_redo.back() );
    m_redo.pop_back();
    if ( !command->apply( m_service ) )
        return false;
    m_undo.push_back( std::move( command ) );
    emit changed();
    return true;
}

void WorkspaceTransactionStack::clear()
{
    m_undo.clear();
    m_redo.clear();
    emit changed();
}

// --- concrete commands --------------------------------------------------------------

SetTagsCommand::SetTagsCommand( QString entityKind, QString entityId, QStringList newTags, QString actor )
    : m_entityKind( std::move( entityKind ) )
    , m_entityId( std::move( entityId ) )
    , m_newTags( std::move( newTags ) )
    , m_actor( std::move( actor ) )
{
}

bool SetTagsCommand::setTags( WorkspaceService &service, const QStringList &tags )
{
    if ( m_entityKind == QLatin1String( "asset" ) )
        return service.setAssetTags( m_entityId, tags, m_actor );
    return service.store().setTags( m_entityKind, m_entityId, tags ).operator bool();
}

bool SetTagsCommand::apply( WorkspaceService &service )
{
    if ( !m_captured )
    {
        m_previousTags = service.store().tagsOf( m_entityKind, m_entityId );
        m_captured = true;
    }
    return setTags( service, m_newTags );
}

bool SetTagsCommand::revert( WorkspaceService &service )
{
    return m_captured && setTags( service, m_previousTags );
}

QString SetTagsCommand::describe() const
{
    return QStringLiteral( "set tags of %1 %2" ).arg( m_entityKind, m_entityId );
}

RemoveDatasetMemberCommand::RemoveDatasetMemberCommand( QString datasetId, QString assetId, QString actor )
    : m_datasetId( std::move( datasetId ) )
    , m_assetId( std::move( assetId ) )
    , m_actor( std::move( actor ) )
{
}

bool RemoveDatasetMemberCommand::apply( WorkspaceService &service )
{
    const std::optional<DatasetRecord> dataset = service.dataset( m_datasetId );
    if ( !dataset )
        return false;
    m_wasMember = dataset->memberAssetIds.contains( m_assetId );
    if ( !m_wasMember )
        return false;
    m_previousPosition = dataset->memberAssetIds.indexOf( m_assetId );
    DatasetRecord updated = *dataset;
    updated.memberAssetIds.removeAll( m_assetId );
    updated.header.revision = updated.header.revision + 1;
    return service.updateDataset( updated, m_actor );
}

bool RemoveDatasetMemberCommand::revert( WorkspaceService &service )
{
    if ( !m_wasMember )
        return false;
    const std::optional<DatasetRecord> dataset = service.dataset( m_datasetId );
    if ( !dataset || dataset->memberAssetIds.contains( m_assetId ) )
        return false;
    DatasetRecord updated = *dataset;
    updated.memberAssetIds.insert( qBound( 0, m_previousPosition, updated.memberAssetIds.size() ), m_assetId );
    updated.header.revision = updated.header.revision + 1;
    return service.updateDataset( updated, m_actor );
}

QString RemoveDatasetMemberCommand::describe() const
{
    return QStringLiteral( "remove %1 from dataset %2" ).arg( m_assetId, m_datasetId );
}

} // namespace sicnu::workspace
