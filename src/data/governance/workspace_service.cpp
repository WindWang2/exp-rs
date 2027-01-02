// workspace_service.cpp — see workspace_service.h for the contract.
#include "workspace_service.h"
#include "secret_locator_store.h"

#include "asset_types.h"
#include "artifact_store.h"
#include "data_asset.h"
#include "data_manager.h"
#include "derivation_record.h"
#include "source_descriptor.h"

#include <QDateTime>
#include <QDir>
#include <QHash>
#include <QSet>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <memory>

namespace sicnu::workspace
{

using sicnu::data::AssetId;
using sicnu::data::AssetKind;
using sicnu::data::AssetSnapshot;
using sicnu::data::AssetState;
using sicnu::data::DataManager;
using sicnu::data::PersistencePolicy;

namespace
{

QString assetKindToString( AssetKind kind )
{
    switch ( kind )
    {
        case AssetKind::Raster: return QStringLiteral( "raster" );
        case AssetKind::Vector: return QStringLiteral( "vector" );
        case AssetKind::RemoteMap: return QStringLiteral( "remote_map" );
        case AssetKind::VirtualRaster: return QStringLiteral( "virtual_raster" );
    }
    return QStringLiteral( "raster" );
}

QString assetStateToString( AssetState state )
{
    switch ( state )
    {
        case AssetState::Registered: return QStringLiteral( "Registered" );
        case AssetState::Resolving: return QStringLiteral( "Resolving" );
        case AssetState::Ready: return QStringLiteral( "Ready" );
        case AssetState::Missing: return QStringLiteral( "Missing" );
        case AssetState::UnavailableSource: return QStringLiteral( "UnavailableSource" );
        case AssetState::Offline: return QStringLiteral( "Offline" );
        case AssetState::AuthenticationRequired: return QStringLiteral( "AuthenticationRequired" );
        case AssetState::Error: return QStringLiteral( "Error" );
        case AssetState::Stale: return QStringLiteral( "Stale" );
    }
    return QStringLiteral( "Registered" );
}

QString persistenceToString( PersistencePolicy policy )
{
    switch ( policy )
    {
        case PersistencePolicy::ProjectPersistent: return QStringLiteral( "project" );
        case PersistencePolicy::SessionTemporary: return QStringLiteral( "session" );
        case PersistencePolicy::TaskTemporary: return QStringLiteral( "task" );
    }
    return QStringLiteral( "project" );
}

QString tagsToText( const QStringList &tags )
{
    return tags.join( QLatin1Char( ',' ) );
}

QStringList tagsFromText( const QString &text )
{
    QStringList out;
    for ( const QStringView part : QStringView( text ).split( u',' ) )
    {
        const QString trimmed = part.trimmed().toString();
        if ( !trimmed.isEmpty() )
            out.append( trimmed );
    }
    return out;
}

// Bands metadata (roles) → compact summary used by the enrichment columns.
QString bandRolesSummary( const sicnu::data::RasterStructure &raster )
{
    QStringList roles;
    for ( const sicnu::data::RasterBandStructure &band : raster.bands )
    {
        if ( band.role != sicnu::data::BandRole::Unknown )
            roles.append( sicnu::data::bandRoleToString( band.role ) );
    }
    return roles.join( QLatin1Char( ',' ) );
}

} // namespace

WorkspaceService::WorkspaceService( QObject *parent )
    : QObject( parent )
{
}

WorkspaceService::~WorkspaceService()
{
    closeStore();
}

bool WorkspaceService::openStore( const QString &dbPath, QString *errorOut )
{
    m_lastIntegrityOkMs = -1;
    const bool pathChanged = dbPath != m_storePath;
    if ( pathChanged )
        clearCachedDocument(); // a cached document belongs to ITS project only
    if ( !m_store.open( dbPath, errorOut ) )
    {
        m_storePath = dbPath;
        return false;
    }
    m_storePath = dbPath;
    m_store.setMeta( QStringLiteral( "db_path" ), dbPath );
    m_store.setMeta( QStringLiteral( "opened_at" ),
                     QString::number( QDateTime::currentMSecsSinceEpoch() ) );
    return true;
}

bool WorkspaceService::saveStoreAs( const QString &dbPath )
{
    m_lastSaveFailure.clear();
    const bool live = storeIntegrityOk();
    if ( live && QFileInfo( dbPath ) == QFileInfo( m_storePath ) )
        return true;

    // The project write has already cached its v3 document. A live snapshot
    // additionally preserves index-only state such as audit and verification.
    WorkspaceService staged;
    bool copied = false;
    QString copyFailureCause;
    if ( live )
    {
        if ( !hasCachedProjectJson() )
            toProjectJson();
        // EN-29-F09 (ADR 0224, reading (a)): a store whose section scans
        // failed mid-save is not a trustworthy serialization source — refuse
        // instead of snapshotting a partial document, and stop routing
        // writes to the possibly-corrupt DB.
        if ( m_lastScanIncomplete )
        {
            m_lastSaveFailure = QStringLiteral(
                "workspace store save refused: a governed-state scan failed "
                "mid-save (corruption or I/O error); the store was closed to "
                "stop further writes — rebuild the governance index (re-open "
                "the project) before the next save" );
            m_store.close();
            m_lastIntegrityOkMs = -1;
            return false;
        }
        copied = m_store.openSnapshot( dbPath, m_store );
        if ( !copied )
            copyFailureCause = QStringLiteral( "read failed mid-copy" );
    }
    else if ( ( hasCachedProjectJson() || !m_v3Seen ) &&
              staged.openStore( QStringLiteral( ":memory:" ) ) )
    {
        // Rehydrate in isolation so a failed row never partially replaces
        // an existing destination. A first save of a v1 project starts empty.
        bool restored = true;
        if ( hasCachedProjectJson() )
        {
            const auto diagnostics = staged.fromProjectJson( m_cachedProjectJson );
            for ( const Diagnostic &d : diagnostics )
                if ( d.code == QLatin1String( "workspace.restore_failed" ) )
                    restored = false;
        }
        copied = restored && m_store.openSnapshot( dbPath, staged.store() );
        if ( !copied )
            copyFailureCause = restored
                ? QStringLiteral( "read failed mid-copy" )
                : QStringLiteral( "the cached governed document could not be rehydrated" );
    }
    else
    {
        // EN-29-F09 (review F4): neither source is available — name that
        // cause honestly instead of a mid-copy phrasing.
        copyFailureCause = QStringLiteral( "no live store and no recoverable governed document" );
    }

    m_storePath = dbPath;
    m_lastIntegrityOkMs = -1;
    if ( !copied )
    {
        // EN-29-F09 (ADR 0224, reading (a)): a failed snapshot refuses the
        // save with a typed, actionable error (cause named per path —
        // review F4) instead of continuing against a store that may be
        // corrupt. Keep the document and the catalog binding, but never
        // route B's future writes to A or to a partial index.
        m_lastSaveFailure = QStringLiteral(
            "workspace store save refused: the governance store could not "
            "be snapshotted to %1 (%2); the store was closed to stop "
            "further writes — rebuild the governance index (re-open the "
            "project) before the next save" ).arg( dbPath, copyFailureCause );
        m_store.close();
        return false;
    }
    m_store.setMeta( QStringLiteral( "db_path" ), dbPath );
    m_store.setMeta( QStringLiteral( "opened_at" ),
                     QString::number( QDateTime::currentMSecsSinceEpoch() ) );
    return true;
}

void WorkspaceService::closeStore()
{
    if ( m_dataManager )
        bindDataManager( nullptr );
    m_store.close();
}

void WorkspaceService::clearCachedDocument()
{
    m_cachedProjectJson = QJsonObject();
    m_hasCachedProjectJson = false;
    m_v3Seen = false;
}

bool WorkspaceService::storeIntegrityOk() const
{
    if ( !m_store.isOpen() || m_store.isReadOnly() )
        return false;
    // A passing quick_check walks every b-tree — hundreds of ms per save at
    // 100k entities, on the saving (GUI) thread. A positive probe is trusted
    // for a short window (kProbeCacheMs); a failing probe is never cached.
    // Corruption that appears inside the window still fails the store's own
    // writes (checked COMMIT contract) and the NEXT save's probe.
    static constexpr qint64 kProbeCacheMs = 2000;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if ( m_lastIntegrityOkMs >= 0 && now - m_lastIntegrityOkMs < kProbeCacheMs )
        return true;
    const GovernanceDiagnostic probe = m_store.integrityCheck();
    if ( probe.severity != DiagnosticSeverity::Error )
    {
        m_lastIntegrityOkMs = now;
        return true;
    }
    m_lastIntegrityOkMs = -1;
    return false;
}

QString WorkspaceService::defaultStorePathFor( const QString &projectFile )
{
    QFileInfo info( projectFile );
    return info.dir().filePath( info.completeBaseName() + QStringLiteral( ".governance.db" ) );
}

// --- DataManager mirroring ---------------------------------------------------

void WorkspaceService::bindDataManager( DataManager *manager )
{
    if ( m_assetAddedConn )
        QObject::disconnect( m_assetAddedConn );
    if ( m_assetChangedConn )
        QObject::disconnect( m_assetChangedConn );
    if ( m_assetRemovedConn )
        QObject::disconnect( m_assetRemovedConn );
    m_dataManager = manager;
    if ( !m_dataManager )
        return;

    m_assetAddedConn = connect( m_dataManager, &DataManager::assetAdded, this,
                                &WorkspaceService::onAssetAdded );
    m_assetChangedConn = connect( m_dataManager, &DataManager::assetChanged, this,
                                  &WorkspaceService::onAssetChanged );
    m_assetRemovedConn = connect( m_dataManager, &DataManager::assetRemoved, this,
                                  &WorkspaceService::onAssetRemoved );
}

qint64 WorkspaceService::mirrorAllAssets( bool reconcileGhosts )
{
    if ( !m_dataManager )
        return 0;
    const QVector<AssetSnapshot> snapshots = m_dataManager->assets();
    // `mirrored` counts rows the store actually COMMITTED: a staged batch is
    // credited only after its write succeeds (issue #1587 — callers publish
    // this number as "assets indexed" in diagnostics and audit, so a rejected
    // governance write must never inflate it). `prepared` remembers how many
    // rows were staged at all, for the failure evidence below.
    qint64 mirrored = 0;
    qint64 prepared = 0;
    qint64 failedAssetBatches = 0, failedEdgeBatches = 0, failedRuns = 0, failedRunOutputBatches = 0;
    qint64 ghostRemoveFailed = 0; // R24-B: reconcile-side removals that the store refused
    // Review-3 (N+1): batch store writes — one transaction per 256-row chunk
    // keeps bulk mirroring of large catalogs fast and memory bounded.
    constexpr int kBatchSize = 256;
    QVector<GovernedAsset> batch;
    QVector<GovernanceStore::LineageEdge> edgeBatch;
    QVector<QPair<QString, QString>> runOutputBatch;
    QHash<QString, RunRecord> runBatch;
    batch.reserve( kBatchSize );
    auto flush = [ & ]() {
        if ( !batch.isEmpty() )
        {
            const qint64 staged = batch.size();
            const Result<void> written = m_store.upsertAssets( batch );
            batch.clear();
            if ( written )
                mirrored += staged;
            else
                ++failedAssetBatches;
        }
        if ( !edgeBatch.isEmpty() )
        {
            if ( !m_store.addLineageEdges( edgeBatch, /*replaceOutgoing=*/true ) )
                ++failedEdgeBatches;
            edgeBatch.clear();
        }
        for ( auto it = runBatch.constBegin(); it != runBatch.constEnd(); ++it )
        {
            if ( !m_store.upsertRun( it.value() ) )  // runs are few; deduped per mirror
                ++failedRuns;
        }
        runBatch.clear();
        if ( !runOutputBatch.isEmpty() )
        {
            if ( !m_store.addRunOutputs( runOutputBatch ) )
                ++failedRunOutputBatches;
            runOutputBatch.clear();
        }
    };
    for ( const AssetSnapshot &snapshot : snapshots )
    {
        const std::optional<GovernedAsset> row = governedRowForSnapshot( snapshot );
        if ( row )
        {
            ++prepared;
            batch.append( *row );
        }
        // Run anchors collected into the same batch (review P1-13: per-asset
        // transactions defeated the bulk path). Truthful state policy
        // (issue #754): existing rows keep the observer-recorded state; new
        // rows start Unknown — the mirror never fabricates "Completed".
        if ( m_dataManager )
        {
            const std::optional<sicnu::data::DerivationRecord> record =
                m_dataManager->provenance( snapshot.id() );
            if ( record && !record->workflowRunId.isEmpty() )
            {
                RunRecord run;
                if ( const auto existing = runBatch.constFind( record->workflowRunId );
                     existing != runBatch.constEnd() )
                {
                    run = existing.value();
                }
                else if ( const std::optional<RunRecord> stored =
                              m_store.runById( record->workflowRunId ) )
                {
                    run = *stored;
                }
                else
                {
                    run.id = record->workflowRunId;
                    run.state = QStringLiteral( "Unknown" );
                }
                if ( run.workflowId.isEmpty() )
                    run.workflowId = record->workflowId;
                if ( run.header.name.isEmpty() )
                    run.header.name = record->workflowId.isEmpty()
                                          ? record->workflowRunId
                                          : record->workflowId;
                if ( run.finishedMs == 0 && record->completedAtUtc.isValid() )
                    run.finishedMs = record->completedAtUtc.toMSecsSinceEpoch();
                runBatch.insert( run.id, run );
                runOutputBatch.append( qMakePair( record->workflowRunId, snapshot.id().toString() ) );
            }
        }
        if ( batch.size() >= kBatchSize )
        {
            flush();
            batch.reserve( kBatchSize );
        }
    }
    flush();

    // Review P2-6: reconcile ghost rows — assets removed while the service
    // was unbound would otherwise live forever in the durable index. Row-only
    // deletion; opt-in so a shared headless store never loses other sessions.
    if ( reconcileGhosts )
    {
        QSet<QString> liveIds;
        liveIds.reserve( snapshots.size() );
        for ( const AssetSnapshot &snapshot : snapshots )
            liveIds.insert( snapshot.id().toString() );
        for ( const QString &storedId : m_store.assetIds() )
        {
            if ( !liveIds.contains( storedId ) )
                // Ghost reconciliation mirrors an already-decided authority:
                // the asset row is dead everywhere, cascade the relationship
                // cleanup explicitly (12.0 removeAsset guard defaults to
                // refuse for every other caller). R24-B: a refused cascade
                // leaves a stale governance row behind — count it for the
                // failure channel instead of discarding the Result.
                if ( !m_store.removeAsset( storedId,
                                           GovernanceStore::RemoveAssetPolicy::Cascade ) )
                    ++ghostRemoveFailed;
        }
    }
    // Failure channel (issue #1587): a mirror the store rejected must leave
    // durable evidence — silently dropping it is the exact defect class the
    // checked-writer hardening (issue #758-1) removed from the store, and the
    // truthful `mirrored` count alone would under-report why.
    if ( failedAssetBatches || failedEdgeBatches || failedRuns || failedRunOutputBatches
         || ghostRemoveFailed )
    {
        qWarning( "WorkspaceService: mirrorAllAssets store writes failed "
                  "(assetBatches=%lld edgeBatches=%lld runs=%lld runOutputBatches=%lld "
                  "ghostRemoveFailed=%lld; "
                  "%lld of %lld asset rows indexed)",
                  static_cast<long long>( failedAssetBatches ),
                  static_cast<long long>( failedEdgeBatches ),
                  static_cast<long long>( failedRuns ),
                  static_cast<long long>( failedRunOutputBatches ),
                  static_cast<long long>( ghostRemoveFailed ),
                  static_cast<long long>( mirrored ),
                  static_cast<long long>( prepared ) );
        audit( QStringLiteral( "system" ), QStringLiteral( "workspace.mirror_failed" ),
               QStringLiteral( "workspace" ), QString(),
               QJsonObject{ { QLatin1String( "failedAssetBatches" ), failedAssetBatches },
                            { QLatin1String( "failedEdgeBatches" ), failedEdgeBatches },
                            { QLatin1String( "failedRuns" ), failedRuns },
                            { QLatin1String( "failedRunOutputBatches" ), failedRunOutputBatches },
                            { QLatin1String( "ghostRemoveFailed" ), ghostRemoveFailed },
                            { QLatin1String( "mirrored" ), mirrored },
                            { QLatin1String( "prepared" ), prepared } } );
    }
    return mirrored;
}

bool WorkspaceService::mirrorAsset( const AssetId &id )
{
    if ( !m_dataManager )
        return false;
    const std::optional<AssetSnapshot> snapshot = m_dataManager->asset( id );
    if ( !snapshot )
        return false;
    const bool ok = mirrorSnapshot( *snapshot );
    syncDerivationLineage( *snapshot );
    return ok;
}

void WorkspaceService::onAssetAdded( const AssetId &id )
{
    if ( mirrorAsset( id ) )
        emit entityChanged( QStringLiteral( "asset" ), id.toString() );
}

void WorkspaceService::onAssetChanged( const AssetId &id )
{
    if ( mirrorAsset( id ) )
        emit entityChanged( QStringLiteral( "asset" ), id.toString() );
}

void WorkspaceService::onAssetRemoved( const AssetId &id )
{
    // Catalog removal only — never touches payload bytes. The DataManager is
    // the authority and has already decided the asset is gone; mirror that
    // decision with the explicit cascade policy (12.0 removeAsset guard).
    const Result<void> removed = m_store.removeAsset( id.toString(),
                                                      GovernanceStore::RemoveAssetPolicy::Cascade );
    if ( !removed )
    {
        const QString detail = removed.diagnostics().isEmpty()
                                   ? QStringLiteral( "unknown store error" )
                                   : removed.diagnostics().first().message;
        qWarning( "workspace_service.asset_remove_failed(%s): %s",
                  qUtf8Printable( id.toString() ), qUtf8Printable( detail ) );
        audit( QStringLiteral( "workspace" ), QStringLiteral( "asset.remove_failed" ),
               QStringLiteral( "asset" ), id.toString(),
               QJsonObject{ { QLatin1String( "error" ), detail } } );
        return;
    }
    emit entityChanged( QStringLiteral( "asset" ), id.toString() );
}

bool WorkspaceService::mirrorSnapshot( const AssetSnapshot &snapshot )
{
    const std::optional<GovernedAsset> row = governedRowForSnapshot( snapshot );
    if ( !row )
        return false;
    return m_store.upsertAsset( *row ).operator bool();
}

std::optional<GovernedAsset> WorkspaceService::governedRowForSnapshot( const AssetSnapshot &snapshot ) const
{
    GovernedAsset row;
    row.assetId = snapshot.id().toString();
    // OCR P1 #2849 / #2970: the row must carry the RAW canonical locator.
    // Persistence-time secret separation is the store layer's job —
    // GovernanceStore::upsertAssets sanitizeAssetSecrets files the real
    // locator in the secure store and persists only the resolvable
    // sicnu-ref redaction. Pre-applying the display redaction here (a
    // one-way `***` mask with no sicnu-ref marker) destroyed the round
    // trip: the masked text was archived as the "real" locator and
    // credentials were unrecoverable after reopen. Display redaction
    // (sicnu::url::redact) remains correct for outward artifacts like repro
    // bundles — never for the persistence input.
    const QString persistedLocator = snapshot.source().canonicalSource;
    // SourceKey itself is opaque; the identity text pairs provider and
    // canonical locator so the catalog can dedup on the same material.
    row.sourceKey = snapshot.source().providerKey + QLatin1Char( '|' ) + persistedLocator;
    row.canonicalSource = persistedLocator;
    row.kind = assetKindToString( snapshot.kind() );
    row.state = assetStateToString( snapshot.state() );
    row.persistence = persistenceToString( snapshot.persistence() );
    row.displayName = snapshot.displayName();
    if ( snapshot.parentCollectionId() )
        row.parentCollectionId = snapshot.parentCollectionId()->toString();
    if ( snapshot.acquisitionTime() )
        row.acquisitionMs = snapshot.acquisitionTime()->toMSecsSinceEpoch();
    row.revision = snapshot.revision().value();

    // Structure-derived enrichment when available.
    if ( const auto *raster = std::get_if<sicnu::data::RasterStructure>( &snapshot.structure() ) )
    {
        row.format = raster->driverName;
        row.crs = raster->crsWkt;
        row.bandCount = raster->bandCount;
        row.bandRoles = bandRolesSummary( *raster );
        QJsonObject extent;
        if ( raster->extent.valid )
        {
            extent.insert( QStringLiteral( "minX" ), raster->extent.minimumX );
            extent.insert( QStringLiteral( "minY" ), raster->extent.minimumY );
            extent.insert( QStringLiteral( "maxX" ), raster->extent.maximumX );
            extent.insert( QStringLiteral( "maxY" ), raster->extent.maximumY );
        }
        row.metadata.insert( QStringLiteral( "extent" ), extent );
        row.metadata.insert( QStringLiteral( "width" ), raster->width );
        row.metadata.insert( QStringLiteral( "height" ), raster->height );
    }
    else if ( const auto *vector = std::get_if<sicnu::data::VectorStructure>( &snapshot.structure() ) )
    {
        row.format = vector->driverName;
        if ( !vector->layers.isEmpty() )
        {
            row.crs = vector->layers.first().crsWkt;
            QJsonObject layers;
            layers.insert( QStringLiteral( "count" ), vector->layerCount );
            row.metadata.insert( QStringLiteral( "layers" ), layers );
        }
    }

    // Preserve enrichment columns the DataManager does not own when re-mirroring.
    if ( const std::optional<GovernedAsset> existing = m_store.assetById( row.assetId ) )
    {
        row.contentFingerprint = existing->contentFingerprint;
        row.sizeBytes = existing->sizeBytes;
        row.mtimeMs = existing->mtimeMs;
        row.verifiedMs = existing->verifiedMs;
        row.sensor = existing->sensor;
        row.modality = existing->modality;
        row.availability = existing->availability;
        row.bandCount = row.bandCount >= 0 ? row.bandCount : existing->bandCount;
        row.bandRoles = row.bandRoles.isEmpty() ? existing->bandRoles : row.bandRoles;
        row.format = row.format.isEmpty() ? existing->format : row.format;
        row.crs = row.crs.isEmpty() ? existing->crs : row.crs;
    }

    return row;
}

void WorkspaceService::collectDerivationLineage( const AssetSnapshot &snapshot,
                                                 QVector<GovernanceStore::LineageEdge> &edges )
{
    if ( !m_dataManager )
        return;
    const std::optional<sicnu::data::DerivationRecord> record =
        m_dataManager->provenance( snapshot.id() );
    if ( !record || record->inputs.isEmpty() )
        return;

    for ( const sicnu::data::DerivationInput &input : record->inputs )
    {
        GovernanceStore::LineageEdge edge;
        edge.outputAssetId = snapshot.id().toString();
        edge.inputAssetId = input.assetId.toString();
        edge.inputRevision = input.revision.value();
        edge.operatorId = record->algorithmId;
        edge.runId = record->workflowRunId;
        edge.stepId = record->stepId;
        edge.fingerprint = record->executionFingerprint;
        edges.append( edge );
    }
    // Run anchors are recorded by the caller: batched in mirrorAllAssets,
    // direct in syncDerivationLineage.
    if ( !record->workflowRunId.isEmpty() )
        syncRunAnchors( *record );
}

void WorkspaceService::syncDerivationLineage( const AssetSnapshot &snapshot )
{
    if ( !m_dataManager )
        return;
    QVector<GovernanceStore::LineageEdge> edges;
    collectDerivationLineage( snapshot, edges );
    if ( edges.isEmpty() )
        return;
    ( void ) m_store.addLineageEdges( edges, /*replaceOutgoing=*/true );
}

void WorkspaceService::syncRunAnchors( const sicnu::data::DerivationRecord &record )
{
    // Producer anchor: workflow/run bookkeeping. The run STATE is owned by
    // the workflow runtime (mirrored through the coordinator's run-state
    // observer); this asset-side anchor never fabricates one (issue #754):
    // an existing row keeps its recorded state, a brand-new row starts
    // "Unknown" until a real state arrives.
    if ( record.workflowRunId.isEmpty() )
        return;
    RunRecord run;
    if ( const std::optional<RunRecord> existing = m_store.runById( record.workflowRunId ) )
        run = *existing;
    else
    {
        run.id = record.workflowRunId;
        run.state = QStringLiteral( "Unknown" );
    }
    if ( run.workflowId.isEmpty() )
        run.workflowId = record.workflowId;
    if ( run.header.name.isEmpty() )
        run.header.name = record.workflowId.isEmpty() ? record.workflowRunId : record.workflowId;
    if ( run.finishedMs == 0 && record.completedAtUtc.isValid() )
        run.finishedMs = record.completedAtUtc.toMSecsSinceEpoch();
    // Anchor write failures are surfaced through the durable audit channel —
    // silently dropping them would recreate the exact defect class the
    // checked-writer hardening (issue #758-1) removed from the store.
    const auto upserted = m_store.upsertRun( run );
    const auto linked = m_store.linkRunOutput( record.workflowRunId, record.outputAssetId.toString() );
    if ( !upserted || !linked )
    {
        qWarning( "WorkspaceService: run anchor write failed for %s (upsert=%s link=%s)",
                  qPrintable( record.workflowRunId ),
                  upserted ? "ok" : "failed",
                  linked ? "ok" : "failed" );
        audit( QStringLiteral( "system" ), QStringLiteral( "run.anchor_failed" ),
               QStringLiteral( "run" ), record.workflowRunId,
               QJsonObject{ { QLatin1String( "upsert" ), upserted.operator bool() },
                            { QLatin1String( "link" ), linked.operator bool() },
                            { QLatin1String( "asset" ), record.outputAssetId.toString() } } );
    }
}

// --- asset enrichment ----------------------------------------------------------

bool WorkspaceService::setAssetTags( const QString &assetId, const QStringList &tags, const QString &actor )
{
    const bool ok = m_store.setTags( QStringLiteral( "asset" ), assetId, tags ).operator bool();
    if ( ok )
    {
        audit( actor, QStringLiteral( "asset.set_tags" ), QStringLiteral( "asset" ), assetId,
               QJsonObject{ { QLatin1String( "tags" ), QJsonArray::fromStringList( tags ) } } );
        emit entityChanged( QStringLiteral( "asset" ), assetId );
    }
    return ok;
}

bool WorkspaceService::bulkTagAssets( const QStringList &assetIds, const QString &tag, const QString &actor )
{
    QVector<QString> ids;
    ids.reserve( assetIds.size() );
    for ( const QString &id : assetIds )
        ids.append( id );
    const sicnu::data::Result<qint64> result = m_store.bulkTag( ids, QStringLiteral( "asset" ), tag );
    if ( result )
    {
        audit( actor, QStringLiteral( "asset.bulk_tag" ), QStringLiteral( "asset" ), QString(),
               QJsonObject{ { QLatin1String( "tag" ), tag },
                            { QLatin1String( "touched" ), result.value() },
                            { QLatin1String( "requested" ), ( qint64 ) assetIds.size() } } );
        emit entityChanged( QStringLiteral( "asset" ), QString() );
        return true;
    }
    return false;
}

bool WorkspaceService::noteAssetVerified( const QString &assetId, const QString &fingerprint,
                                          qint64 sizeBytes, qint64 mtimeMs )
{
    std::optional<GovernedAsset> row = m_store.assetById( assetId );
    if ( !row )
        return false;
    const bool contentChanged = !row->contentFingerprint.isEmpty()
                                && !fingerprint.isEmpty()
                                && row->contentFingerprint != fingerprint;
    const QString previousFingerprint = row->contentFingerprint;
    row->contentFingerprint = fingerprint.isEmpty() ? row->contentFingerprint : fingerprint;
    row->sizeBytes = sizeBytes;
    row->mtimeMs = mtimeMs;
    row->verifiedMs = QDateTime::currentMSecsSinceEpoch();
    // Content change invalidates the freshness stamp and ADVANCES the asset
    // revision (identity contract: observed change => new revision).
    row->availability = contentChanged ? QStringLiteral( "stale" ) : QStringLiteral( "fresh" );
    if ( contentChanged )
        row->revision = row->revision + 1;
    const bool ok = m_store.upsertAsset( *row ).operator bool();
    if ( ok && contentChanged )
        audit( QStringLiteral( "system" ), QStringLiteral( "asset.content_changed" ),
               QStringLiteral( "asset" ), assetId,
               QJsonObject{ { QLatin1String( "previousFingerprint" ), previousFingerprint },
                            { QLatin1String( "newFingerprint" ), row->contentFingerprint } } );
    return ok;
}

// --- datasets --------------------------------------------------------------------

DatasetId WorkspaceService::createDataset( const QString &name, DatasetKind kind,
                                           const QStringList &memberAssetIds, const QString &actor )
{
    DatasetRecord record;
    record.id = DatasetId::generate();
    record.kind = kind;
    record.header.name = name;
    record.header.createdAtMs = QDateTime::currentMSecsSinceEpoch();
    record.header.updatedAtMs = record.header.createdAtMs;
    record.memberAssetIds = memberAssetIds;
    if ( updateDataset( record, actor ) )
        return record.id;
    return DatasetId();
}

bool WorkspaceService::updateDataset( const DatasetRecord &record, const QString &actor )
{
    if ( !m_store.upsertDataset( record ).operator bool() )
        return false;
    audit( actor, QStringLiteral( "dataset.upsert" ), QStringLiteral( "dataset" ), record.id.toString(),
           QJsonObject{ { QLatin1String( "name" ), record.header.name },
                        { QLatin1String( "kind" ), datasetKindToString( record.kind ) },
                        { QLatin1String( "members" ), ( qint64 ) record.memberAssetIds.size() } } );
    emit entityChanged( QStringLiteral( "dataset" ), record.id.toString() );
    return true;
}

bool WorkspaceService::removeDataset( const QString &datasetId, const QString &actor )
{
    if ( !m_store.removeDataset( datasetId ).operator bool() )
        return false;
    audit( actor, QStringLiteral( "dataset.remove" ), QStringLiteral( "dataset" ), datasetId );
    emit entityChanged( QStringLiteral( "dataset" ), datasetId );
    return true;
}

// --- results ------------------------------------------------------------------------

ResultId WorkspaceService::registerResult( ResultRecord record, const QString &actor )
{
    if ( record.id.isNull() )
        record.id = ResultId::generate();
    record.header.createdAtMs = QDateTime::currentMSecsSinceEpoch();
    record.header.updatedAtMs = record.header.createdAtMs;
    // Lineage: result inputs mirror into the asset-level graph only when they
    // reference the produced artifact asset; results link producer anchors via
    // producer JSON (runs table), not via asset edges.
    if ( !m_store.upsertResult( record ).operator bool() )
        return ResultId();
    audit( actor, QStringLiteral( "result.register" ), QStringLiteral( "result" ), record.id.toString(),
           QJsonObject{ { QLatin1String( "semanticType" ), resultSemanticTypeToString( record.semanticType ) },
                        { QLatin1String( "name" ), record.header.name } } );
    emit entityChanged( QStringLiteral( "result" ), record.id.toString() );
    return record.id;
}

bool WorkspaceService::changeResultStatus( const QString &resultId, ResultStatus to,
                                           const QString &actor, const QString &notes )
{
    std::optional<ResultRecord> record = m_store.resultById( resultId );
    if ( !record )
        return false;
    if ( !isLegalResultTransition( record->status, to ) )
        return false;
    record->status = to;
    record->header.updatedAtMs = QDateTime::currentMSecsSinceEpoch();
    record->header.revision = record->header.revision + 1;
    if ( !notes.isEmpty() )
        record->validationNotes = notes;
    if ( !m_store.upsertResult( *record ).operator bool() )
        return false;
    audit( actor, QStringLiteral( "result.status" ), QStringLiteral( "result" ), resultId,
           QJsonObject{ { QLatin1String( "to" ), resultStatusToString( to ) },
                        { QLatin1String( "notes" ), notes } } );
    emit entityChanged( QStringLiteral( "result" ), resultId );
    return true;
}

QVector<ResultRecord> WorkspaceService::resultsDependingOnAsset( const QString &assetId ) const
{
    return m_store.resultsDependingOnAsset( assetId );
}

QVector<ResultRecord> WorkspaceService::orphanResults() const
{
    return m_store.orphanResults();
}

// --- runs ---------------------------------------------------------------------------

void WorkspaceService::recordRun( const RunRecord &run )
{
    // Mirror merge (issue #754): a lifecycle transition carries the run's
    // identity and state, not its whole document — everything the transition
    // did not state is preserved from the stored row, so a terminal update
    // can never zero out started_ms or wipe definition/summary/metadata/tags
    // (including data restored from the v3 project document).
    RunRecord effective = run;
    if ( const std::optional<RunRecord> existing = m_store.runById( run.id ) )
    {
        if ( effective.startedMs == 0 )
            effective.startedMs = existing->startedMs;
        if ( effective.finishedMs == 0 )
            effective.finishedMs = existing->finishedMs;
        if ( effective.workflowId.isEmpty() )
            effective.workflowId = existing->workflowId;
        if ( effective.header.name.isEmpty() )
            effective.header.name = existing->header.name;
        if ( effective.definition.isEmpty() )
            effective.definition = existing->definition;
        if ( effective.summary.isEmpty() )
            effective.summary = existing->summary;
        if ( effective.header.metadata.isEmpty() )
            effective.header.metadata = existing->header.metadata;
        if ( effective.header.tags.isEmpty() )
            effective.header.tags = existing->header.tags;
    }
    const Result<void> written = m_store.upsertRun( effective );
    if ( !written )
    {
        const QString detail = written.diagnostics().isEmpty()
                                   ? QStringLiteral( "unknown store error" )
                                   : written.diagnostics().first().message;
        qWarning( "workspace_service.record_run_failed(%s): %s",
                  qUtf8Printable( run.id ), qUtf8Printable( detail ) );
        audit( QStringLiteral( "workspace" ), QStringLiteral( "run.record_failed" ),
               QStringLiteral( "run" ), run.id,
               QJsonObject{ { QLatin1String( "error" ), detail } } );
        return;
    }
    emit entityChanged( QStringLiteral( "run" ), run.id );
}

// --- experiments ----------------------------------------------------------------------

ExperimentId WorkspaceService::createExperiment( const QString &name, const QString &objective,
                                                 const QString &actor )
{
    ExperimentRecord record;
    record.id = ExperimentId::generate();
    record.header.name = name;
    record.objective = objective;
    record.header.createdAtMs = QDateTime::currentMSecsSinceEpoch();
    record.header.updatedAtMs = record.header.createdAtMs;
    if ( !m_store.upsertExperiment( record ).operator bool() )
        return ExperimentId();
    audit( actor, QStringLiteral( "experiment.create" ), QStringLiteral( "experiment" ),
           record.id.toString(), QJsonObject{ { QLatin1String( "name" ), name } } );
    emit entityChanged( QStringLiteral( "experiment" ), record.id.toString() );
    return record.id;
}

bool WorkspaceService::updateExperiment( const ExperimentRecord &record, const QString &actor )
{
    if ( !m_store.upsertExperiment( record ).operator bool() )
        return false;
    audit( actor, QStringLiteral( "experiment.update" ), QStringLiteral( "experiment" ),
           record.id.toString() );
    emit entityChanged( QStringLiteral( "experiment" ), record.id.toString() );
    return true;
}

bool WorkspaceService::removeExperiment( const QString &experimentId, const QString &actor )
{
    if ( !m_store.removeExperiment( experimentId ).operator bool() )
        return false;
    audit( actor, QStringLiteral( "experiment.remove" ), QStringLiteral( "experiment" ), experimentId );
    emit entityChanged( QStringLiteral( "experiment" ), experimentId );
    return true;
}

// --- smart collections ------------------------------------------------------------------

SmartCollectionId WorkspaceService::createSmartCollection( const QString &name,
                                                           const QVector<SmartPredicate> &predicates,
                                                           const QString &actor )
{
    SmartCollectionRecord record;
    record.id = SmartCollectionId::generate();
    record.header.name = name;
    record.predicates = predicates;
    if ( !m_store.upsertSmartCollection( record ).operator bool() )
        return SmartCollectionId();
    audit( actor, QStringLiteral( "smart.create" ), QStringLiteral( "smart" ), record.id.toString(),
           QJsonObject{ { QLatin1String( "name" ), name },
                        { QLatin1String( "predicates" ), ( qint64 ) predicates.size() } } );
    emit entityChanged( QStringLiteral( "smart" ), record.id.toString() );
    return record.id;
}

bool WorkspaceService::removeSmartCollection( const QString &collectionId, const QString &actor )
{
    if ( !m_store.removeSmartCollection( collectionId ).operator bool() )
        return false;
    audit( actor, QStringLiteral( "smart.remove" ), QStringLiteral( "smart" ), collectionId );
    emit entityChanged( QStringLiteral( "smart" ), collectionId );
    return true;
}

WorkspacePage WorkspaceService::evaluateSmartCollection( const QString &collectionId,
                                                         qint64 offset, qint64 limit ) const
{
    const std::optional<SmartCollectionRecord> record = m_store.smartCollectionById( collectionId );
    if ( !record )
        return {};
    WorkspaceQuery q;
    q.set = EntitySet::Assets;
    q.offset = offset;
    q.limit = limit;
    // Predicates are an AND-group. A second equality on the same text field
    // must not replace the first; disagreeing values cannot both hold.
    QHash<QString, QString> pinnedText;
    for ( const SmartPredicate &p : record->predicates )
    {
        const QString field = p.field;
        // An empty op means eq. The query vocabulary below is equality-only:
        // an operator it cannot express is a MALFORMED predicate, and the
        // header contract says a malformed predicate set yields an empty page
        // — dropping the predicate and returning the whole library was a
        // silent wrong answer (#2165 / R1-data-P2-02).
        const bool equality = p.op.isEmpty() || p.op == QLatin1String( "eq" );
        const auto pinText = [ & ]( QString &slot ) -> bool {
            if ( !equality )
                return false;
            const auto it = pinnedText.constFind( field );
            if ( it != pinnedText.constEnd() )
                return it.value() == p.value;
            pinnedText.insert( field, p.value );
            slot = p.value;
            return true;
        };
        if ( field == QLatin1String( "sensor" ) )
        {
            if ( !pinText( q.sensor ) ) return {};
        }
        else if ( field == QLatin1String( "modality" ) )
        {
            if ( !pinText( q.modality ) ) return {};
        }
        else if ( field == QLatin1String( "crs" ) )
        {
            if ( !pinText( q.crs ) ) return {};
        }
        else if ( field == QLatin1String( "kind" ) )
        {
            if ( !pinText( q.kind ) ) return {};
        }
        else if ( field == QLatin1String( "state" ) )
        {
            if ( !pinText( q.state ) ) return {};
        }
        else if ( field == QLatin1String( "tag" ) )
        {
            if ( !pinText( q.tag ) ) return {};
        }
        else if ( field == QLatin1String( "text" ) )
        {
            if ( !pinText( q.text ) ) return {};
        }
        else if ( field == QLatin1String( "year" ) )
        {
            bool ok = false;
            const int year = p.value.toInt( &ok );
            const QDate startDate( year, 1, 1 );
            if ( !ok || !startDate.isValid() )
                return {}; // malformed year value
            const QDateTime start( startDate, QTime( 0, 0 ), Qt::UTC );
            const QDateTime end = start.addYears( 1 );
            qint64 from = 0;
            qint64 to = 0;
            if ( equality )
            {
                from = start.toMSecsSinceEpoch();
                to = end.toMSecsSinceEpoch() - 1;
            }
            else if ( p.op == QLatin1String( "gte" ) )
            {
                from = start.toMSecsSinceEpoch();
            }
            else if ( p.op == QLatin1String( "lte" ) )
            {
                to = end.toMSecsSinceEpoch() - 1;
            }
            else
                return {}; // unsupported operator for year
            // Intersect with bounds already pinned by earlier year predicates.
            if ( from > 0 && ( q.acquiredFromMs <= 0 || from > q.acquiredFromMs ) )
                q.acquiredFromMs = from;
            if ( to > 0 && ( q.acquiredToMs <= 0 || to < q.acquiredToMs ) )
                q.acquiredToMs = to;
            if ( q.acquiredFromMs > 0 && q.acquiredToMs > 0 && q.acquiredFromMs > q.acquiredToMs )
                return {}; // empty intersection
        }
        else
            return {}; // unknown field: the query cannot express this predicate
    }
    return m_store.query( q );
}

// --- lineage -----------------------------------------------------------------------------

QVariantMap WorkspaceService::impactAnalysis( const QString &assetId, int maxDepth ) const
{
    QVariantMap out;
    const QVector<QVariantMap> downstream = m_store.lineageDownstream( assetId, maxDepth );
    QStringList affectedAssets;
    for ( const QVariantMap &row : downstream )
        affectedAssets.append( row.value( QStringLiteral( "assetId" ) ).toString() );

    // Single join over the affected set (review P2-16: the per-asset query +
    // linear dedup loop stalled the store mutex on hub assets).
    QStringList affectedList;
    for ( const QString &asset : affectedAssets )
        affectedList.append( asset );
    QVariantList affectedResults;
    QSet<QString> seen;
    for ( const ResultRecord &result : m_store.resultsDependingOnAssets( affectedList ) )
    {
        const QString id = result.id.toString();
        if ( !seen.contains( id ) )
        {
            seen.insert( id );
            affectedResults.append( id );
        }
    }
    out.insert( QStringLiteral( "assetId" ), assetId );
    out.insert( QStringLiteral( "affectedAssets" ), affectedAssets );
    out.insert( QStringLiteral( "affectedResults" ), affectedResults );
    out.insert( QStringLiteral( "affectedAssetCount" ), ( qint64 ) affectedAssets.size() );
    out.insert( QStringLiteral( "affectedResultCount" ), ( qint64 ) affectedResults.size() );
    return out;
}

QVariantMap WorkspaceService::producerOf( const QString &assetId ) const
{
    QVariantMap out;
    out.insert( QStringLiteral( "assetId" ), assetId );
    const QVector<GovernanceStore::LineageEdge> edges = m_store.directEdges( assetId, true, 1 );
    if ( !edges.isEmpty() )
    {
        const GovernanceStore::LineageEdge &edge = edges.first();
        out.insert( QStringLiteral( "operatorId" ), edge.operatorId );
        out.insert( QStringLiteral( "runId" ), edge.runId );
        out.insert( QStringLiteral( "stepId" ), edge.stepId );
        out.insert( QStringLiteral( "executionFingerprint" ), edge.fingerprint );
    }
    if ( const std::optional<RunRecord> run = m_store.runById( edges.isEmpty() ? QString() : edges.first().runId ) )
    {
        out.insert( QStringLiteral( "workflowId" ), run->workflowId );
        out.insert( QStringLiteral( "runState" ), run->state );
    }
    return out;
}

// --- audit ---------------------------------------------------------------------------------

bool WorkspaceService::audit( const QString &actor, const QString &action,
                              const QString &entityKind, const QString &entityId,
                              const QJsonObject &detail )
{
    return m_store.appendAudit( actor, action, entityKind, entityId, detail ).operator bool();
}

// --- project document ------------------------------------------------------------------------

QJsonObject WorkspaceService::toProjectJson() const
{
    QJsonObject root;
    root.insert( QStringLiteral( "schemaVersion" ), 1 );

    // EN-29-F09: stepFailed() is reset at the start of each store read and
    // raised when THAT read ended on CORRUPT/IOERR/BUSY — checking right
    // after every section read classifies the document as partial instead
    // of writing a truncated governed state as complete.
    m_lastScanIncomplete = false;
    const auto scanFailedAfter = [ this ]() {
        if ( m_store.stepFailed() )
            m_lastScanIncomplete = true;
    };

    QJsonArray datasetArray;
    const QVector<DatasetRecord> datasetRecords = m_store.datasets( -1 );
    scanFailedAfter();
    for ( const DatasetRecord &ds : datasetRecords )
    {
        QJsonObject o;
        o.insert( QStringLiteral( "id" ), ds.id.toString() );
        o.insert( QStringLiteral( "kind" ), datasetKindToString( ds.kind ) );
        o.insert( QStringLiteral( "name" ), ds.header.name );
        o.insert( QStringLiteral( "revision" ), ( qint64 ) ds.header.revision );
        o.insert( QStringLiteral( "tags" ), QJsonArray::fromStringList( ds.header.tags ) );
        o.insert( QStringLiteral( "metadata" ), ds.header.metadata );
        QJsonArray members;
        for ( const QString &member : ds.memberAssetIds )
            members.append( member );
        o.insert( QStringLiteral( "members" ), members );
        datasetArray.append( o );
    }
    root.insert( QStringLiteral( "datasets" ), datasetArray );

    QJsonArray resultArray;
    const QVector<ResultRecord> resultRecords = m_store.results( -1 );
    scanFailedAfter();
    for ( const ResultRecord &r : resultRecords )
    {
        QJsonObject o;
        o.insert( QStringLiteral( "id" ), r.id.toString() );
        o.insert( QStringLiteral( "semanticType" ), resultSemanticTypeToString( r.semanticType ) );
        o.insert( QStringLiteral( "status" ), resultStatusToString( r.status ) );
        o.insert( QStringLiteral( "name" ), r.header.name );
        o.insert( QStringLiteral( "revision" ), ( qint64 ) r.header.revision );
        o.insert( QStringLiteral( "producer" ), r.producer );
        o.insert( QStringLiteral( "metrics" ), r.metrics );
        o.insert( QStringLiteral( "quality" ), r.quality );
        o.insert( QStringLiteral( "metadata" ), r.header.metadata );
        o.insert( QStringLiteral( "tags" ), QJsonArray::fromStringList( r.header.tags ) );
        o.insert( QStringLiteral( "supersededBy" ), r.supersededBy );
        o.insert( QStringLiteral( "validationNotes" ), r.validationNotes );
        QJsonArray inputs;
        for ( const ResultInput &in : r.inputs )
        {
            QJsonObject io;
            io.insert( QStringLiteral( "assetId" ), in.assetId );
            io.insert( QStringLiteral( "revision" ), ( qint64 ) in.revision );
            io.insert( QStringLiteral( "role" ), in.role );
            inputs.append( io );
        }
        o.insert( QStringLiteral( "inputs" ), inputs );
        QJsonArray artifacts;
        for ( const ResultArtifact &art : r.artifacts )
        {
            QJsonObject ao;
            ao.insert( QStringLiteral( "path" ), art.path );
            ao.insert( QStringLiteral( "role" ), art.role );
            ao.insert( QStringLiteral( "digest" ), art.contentDigest );
            ao.insert( QStringLiteral( "size" ), art.sizeBytes );
            artifacts.append( ao );
        }
        o.insert( QStringLiteral( "artifacts" ), artifacts );
        resultArray.append( o );
    }
    root.insert( QStringLiteral( "results" ), resultArray );

    QJsonArray runArray;
    const QVector<RunRecord> runRecords = m_store.runs( -1 );
    scanFailedAfter();
    for ( const RunRecord &r : runRecords )
    {
        QJsonObject o;
        o.insert( QStringLiteral( "id" ), r.id );
        o.insert( QStringLiteral( "workflowId" ), r.workflowId );
        o.insert( QStringLiteral( "state" ), r.state );
        o.insert( QStringLiteral( "name" ), r.header.name );
        o.insert( QStringLiteral( "startedMs" ), r.startedMs );
        o.insert( QStringLiteral( "finishedMs" ), r.finishedMs );
        o.insert( QStringLiteral( "summary" ), r.summary );
        o.insert( QStringLiteral( "definition" ), r.definition );
        o.insert( QStringLiteral( "metadata" ), r.header.metadata );
        o.insert( QStringLiteral( "tags" ), QJsonArray::fromStringList( r.header.tags ) );
        QJsonArray outputs;
        for ( const QString &output : r.outputAssetIds )
            outputs.append( output );
        o.insert( QStringLiteral( "outputs" ), outputs );
        runArray.append( o );
    }
    root.insert( QStringLiteral( "runs" ), runArray );

    QJsonArray experimentArray;
    const QVector<ExperimentRecord> experimentRecords = m_store.experiments( -1 );
    scanFailedAfter();
    for ( const ExperimentRecord &e : experimentRecords )
    {
        QJsonObject o;
        o.insert( QStringLiteral( "id" ), e.id.toString() );
        o.insert( QStringLiteral( "name" ), e.header.name );
        o.insert( QStringLiteral( "objective" ), e.objective );
        o.insert( QStringLiteral( "tags" ), QJsonArray::fromStringList( e.header.tags ) );
        QJsonArray variants;
        for ( const ExperimentVariant &v : e.variants )
        {
            QJsonObject vo;
            vo.insert( QStringLiteral( "key" ), v.key );
            vo.insert( QStringLiteral( "value" ), v.value );
            variants.append( vo );
        }
        o.insert( QStringLiteral( "variants" ), variants );
        o.insert( QStringLiteral( "runs" ), QJsonArray::fromStringList( e.runIds ) );
        experimentArray.append( o );
    }
    root.insert( QStringLiteral( "experiments" ), experimentArray );

    QJsonArray smartArray;
    const QVector<SmartCollectionRecord> smartRecords = m_store.smartCollections();
    scanFailedAfter();
    for ( const SmartCollectionRecord &c : smartRecords )
    {
        QJsonObject o;
        o.insert( QStringLiteral( "id" ), c.id.toString() );
        o.insert( QStringLiteral( "name" ), c.header.name );
        QJsonArray predicates;
        for ( const SmartPredicate &p : c.predicates )
        {
            QJsonObject po;
            po.insert( QStringLiteral( "field" ), p.field );
            po.insert( QStringLiteral( "op" ), p.op );
            po.insert( QStringLiteral( "value" ), p.value );
            predicates.append( po );
        }
        o.insert( QStringLiteral( "predicates" ), predicates );
        smartArray.append( o );
    }
    root.insert( QStringLiteral( "smartCollections" ), smartArray );

    QJsonArray exportArray;
    const QVector<ExportRecord> exportRecords = m_store.exports( -1 );
    scanFailedAfter();
    for ( const ExportRecord &e : exportRecords )
    {
        QJsonObject o;
        o.insert( QStringLiteral( "id" ), e.id.toString() );
        o.insert( QStringLiteral( "kind" ), e.kind );
        o.insert( QStringLiteral( "target" ), e.target );
        o.insert( QStringLiteral( "resultId" ), e.resultId );
        o.insert( QStringLiteral( "name" ), e.header.name );
        exportArray.append( o );
    }
    root.insert( QStringLiteral( "exports" ), exportArray );

    QJsonArray tagArray;
    const QVector<GovernanceStore::TagRow> tagRows = m_store.allTags();
    scanFailedAfter();
    for ( const GovernanceStore::TagRow &row : tagRows )
    {
        QJsonObject o;
        o.insert( QStringLiteral( "entityKind" ), row.entityKind );
        o.insert( QStringLiteral( "entityId" ), row.entityId );
        o.insert( QStringLiteral( "value" ), row.tag );
        tagArray.append( o );
    }
    root.insert( QStringLiteral( "tags" ), tagArray );

    QJsonArray mappingArray;
    const QVector<PathMapping> pathMappingRows = m_store.pathMappings();
    scanFailedAfter();
    for ( const PathMapping &m : pathMappingRows )
    {
        QJsonObject o;
        o.insert( QStringLiteral( "kind" ), m.kind );
        o.insert( QStringLiteral( "from" ), m.fromPath );
        o.insert( QStringLiteral( "to" ), m.toPath );
        mappingArray.append( o );
    }
    root.insert( QStringLiteral( "pathMappings" ), mappingArray );

    // Downgrade guard (review P0): remember the last serialized document so a
    // later save with the store unavailable can re-persist governed state.
    // EN-29-F09: a PARTIAL document (failed section scan) is never promoted
    // to the cached document — the cache stays last-known-complete.
    if ( !m_lastScanIncomplete )
    {
        m_cachedProjectJson = root;
        m_hasCachedProjectJson = true;
    }
    m_v3Seen = true;
    return root;
}

QVector<Diagnostic> WorkspaceService::fromProjectJson( const QJsonObject &root )
{
    QVector<Diagnostic> diagnostics;
    // A parsed v3 document marks the session: a later save must never silently
    // downgrade this project to v1 (issue #746), even when the store below is
    // unavailable — the cached document is re-persisted instead.
    m_v3Seen = true;
    m_cachedProjectJson = root;
    m_hasCachedProjectJson = true;

    // Failure channel (issue #752): every store write is checked and
    // aggregated into a workspace.restore_failed diagnostic. Forward
    // tolerance stays explicit — a closed store degrades the restore to a
    // cached-document-only read; a read-only store attempts the writes so
    // the failures are counted and reported, never silent.
    const bool storeOpen = m_store.isOpen();
    std::unique_ptr<GovernanceStore::RestoreBatch> batch;
    bool restoreOpen = false;
    bool clearFailed = false;
    // Live rows, read before clearDocumentEntities drops runs and run_outputs.
    // Old documents omit definition/metadata/outputs/tags; those absent keys
    // are filled from here. A key that is present, even when empty, is explicit.
    QHash<QString, RunRecord> preservedRuns;
    if ( !storeOpen )
    {
        diagnostics.append( Diagnostic{
            QStringLiteral( "workspace.store_unavailable" ),
            QStringLiteral( "governance store is not open; governed state was cached "
                            "from the document and was NOT restored into the store" ),
            DiagnosticSeverity::Warning } );
    }
    else if ( m_store.isReadOnly() )
    {
        diagnostics.append( Diagnostic{
            QStringLiteral( "workspace.store_read_only" ),
            QStringLiteral( "governance store is read-only (newer schema); governed "
                            "state cannot be restored into the store" ),
            DiagnosticSeverity::Warning } );
    }
    else
    {
        for ( const RunRecord &existing : m_store.runs( -1 ) )
            preservedRuns.insert( existing.id, existing );
        // UI3-01-F02: clear and every following upsert join ONE transaction.
        // A later failure rolls the whole restore back, so the document
        // tables cannot be left empty (or half-replaced) for the next save.
        batch = std::make_unique<GovernanceStore::RestoreBatch>( m_store );
        if ( !batch->began() )
        {
            diagnostics.append( Diagnostic{
                QStringLiteral( "workspace.restore_failed" ),
                QStringLiteral( "could not open a transaction for the document restore" ),
                DiagnosticSeverity::Warning } );
            batch.reset();
        }
        else
        {
            restoreOpen = true;
            // The project document is authoritative on read: stale local entity
            // rows (deleted elsewhere, DB restored from backup) must not
            // resurrect. Document-owned tables are cleared; the derived asset
            // mirror and lineage edges are kept (they are rebuilt from the
            // DataManager, not the doc).
            const Result<void> cleared = m_store.clearDocumentEntities();
            if ( !cleared )
            {
                clearFailed = true;
                diagnostics.append( Diagnostic{
                    QStringLiteral( "workspace.restore_failed" ),
                    QStringLiteral( "could not clear stale governed rows before restore: %1" )
                        .arg( cleared.diagnostics().isEmpty()
                                  ? QStringLiteral( "unknown store error" )
                                  : cleared.diagnostics().first().message ),
                    DiagnosticSeverity::Warning } );
            }
        }
    }

    qint64 failedDatasets = 0, failedResults = 0, failedRuns = 0, failedExperiments = 0,
           failedSmart = 0, failedExports = 0, failedMappings = 0, failedTags = 0;

    // Review P2-12: unknown top-level sections are reported, then skipped —
    // forward tolerance is explicit, not silent.
    static const QStringList kKnownSections = {
        QStringLiteral( "schemaVersion" ), QStringLiteral( "datasets" ), QStringLiteral( "results" ),
        QStringLiteral( "runs" ), QStringLiteral( "experiments" ), QStringLiteral( "smartCollections" ),
        QStringLiteral( "exports" ), QStringLiteral( "pathMappings" ), QStringLiteral( "tags" ),
    };
    for ( const QString &key : root.keys() )
    {
        if ( !kKnownSections.contains( key ) )
            diagnostics.append( Diagnostic{ QStringLiteral( "workspace.unknown_section" ),
                                            QStringLiteral( "skipped unknown workspace section '%1'" ).arg( key ),
                                            DiagnosticSeverity::Warning } );
    }

    // Datasets.
    for ( const auto &v : root.value( QLatin1String( "datasets" ) ).toArray() )
    {
        const QJsonObject o = v.toObject();
        const std::optional<DatasetId> id = DatasetId::fromString( o.value( QLatin1String( "id" ) ).toString() );
        const std::optional<DatasetKind> kind = datasetKindFromString( o.value( QLatin1String( "kind" ) ).toString() );
        if ( !id || !kind )
        {
            diagnostics.append( Diagnostic{ QStringLiteral( "workspace.dataset_invalid" ),
                                            QStringLiteral( "dataset entry skipped: malformed id/kind" ),
                                            DiagnosticSeverity::Warning } );
            continue;
        }
        DatasetRecord ds;
        ds.id = *id;
        ds.kind = *kind;
        ds.header.name = o.value( QLatin1String( "name" ) ).toString();
        ds.header.revision = ( quint64 ) qMax<qint64>( 1, o.value( QLatin1String( "revision" ) ).toInt( 1 ) );
        ds.header.tags = o.value( QLatin1String( "tags" ) ).toVariant().toStringList();
        ds.header.metadata = o.value( QLatin1String( "metadata" ) ).toObject();
        for ( const auto &m : o.value( QLatin1String( "members" ) ).toArray() )
            ds.memberAssetIds.append( m.toString() );
        if ( storeOpen && !m_store.upsertDataset( ds ) )
            ++failedDatasets;
    }

    // Results.
    for ( const auto &v : root.value( QLatin1String( "results" ) ).toArray() )
    {
        const QJsonObject o = v.toObject();
        const std::optional<ResultId> id = ResultId::fromString( o.value( QLatin1String( "id" ) ).toString() );
        if ( !id )
        {
            diagnostics.append( Diagnostic{ QStringLiteral( "workspace.result_invalid" ),
                                            QStringLiteral( "result entry skipped: malformed id" ),
                                            DiagnosticSeverity::Warning } );
            continue;
        }
        ResultRecord r;
        r.id = *id;
        r.semanticType = resultSemanticTypeFromString( o.value( QLatin1String( "semanticType" ) ).toString() )
                             .value_or( ResultSemanticType::Other );
        r.status = resultStatusFromString( o.value( QLatin1String( "status" ) ).toString() )
                       .value_or( ResultStatus::Draft );
        r.header.name = o.value( QLatin1String( "name" ) ).toString();
        r.header.revision = ( quint64 ) qMax<qint64>( 1, o.value( QLatin1String( "revision" ) ).toInt( 1 ) );
        r.producer = o.value( QLatin1String( "producer" ) ).toObject();
        r.metrics = o.value( QLatin1String( "metrics" ) ).toObject();
        r.quality = o.value( QLatin1String( "quality" ) ).toObject();
        r.header.metadata = o.value( QLatin1String( "metadata" ) ).toObject();
        r.header.tags = o.value( QLatin1String( "tags" ) ).toVariant().toStringList();
        r.supersededBy = o.value( QLatin1String( "supersededBy" ) ).toString();
        r.validationNotes = o.value( QLatin1String( "validationNotes" ) ).toString();
        for ( const auto &iv : o.value( QLatin1String( "inputs" ) ).toArray() )
        {
            const QJsonObject io = iv.toObject();
            ResultInput in;
            in.assetId = io.value( QLatin1String( "assetId" ) ).toString();
            in.revision = ( quint64 ) io.value( QLatin1String( "revision" ) ).toInt( 0 );
            in.role = io.value( QLatin1String( "role" ) ).toString( QStringLiteral( "input" ) );
            r.inputs.append( in );
        }
        for ( const auto &av : o.value( QLatin1String( "artifacts" ) ).toArray() )
        {
            const QJsonObject ao = av.toObject();
            ResultArtifact art;
            art.path = ao.value( QLatin1String( "path" ) ).toString();
            art.role = ao.value( QLatin1String( "role" ) ).toString( QStringLiteral( "primary" ) );
            art.contentDigest = ao.value( QLatin1String( "digest" ) ).toString();
            art.sizeBytes = ao.value( QLatin1String( "size" ) ).toInteger( -1 );
            r.artifacts.append( art );
        }
        if ( storeOpen && !m_store.upsertResult( r ) )
            ++failedResults;
    }

    // Runs.
    for ( const auto &v : root.value( QLatin1String( "runs" ) ).toArray() )
    {
        const QJsonObject o = v.toObject();
        RunRecord run;
        run.id = o.value( QLatin1String( "id" ) ).toString();
        if ( run.id.isEmpty() )
            continue;
        run.workflowId = o.value( QLatin1String( "workflowId" ) ).toString();
        run.state = o.value( QLatin1String( "state" ) ).toString();
        run.header.name = o.value( QLatin1String( "name" ) ).toString();
        run.startedMs = o.value( QLatin1String( "startedMs" ) ).toInteger( 0 );
        run.finishedMs = o.value( QLatin1String( "finishedMs" ) ).toInteger( 0 );
        run.summary = o.value( QLatin1String( "summary" ) ).toObject();
        const RunRecord *preserved = nullptr;
        const auto preservedIt = preservedRuns.constFind( run.id );
        if ( preservedIt != preservedRuns.constEnd() )
            preserved = &preservedIt.value();
        // Missing keys are not explicit empties: toObject()/toArray() would
        // wipe definition, metadata, outputs, and tags that an older document
        // never carried. A present key, including an empty object or array, clears.
        if ( o.contains( QLatin1String( "definition" ) ) )
            run.definition = o.value( QLatin1String( "definition" ) ).toObject();
        else if ( preserved )
            run.definition = preserved->definition;
        if ( o.contains( QLatin1String( "metadata" ) ) )
            run.header.metadata = o.value( QLatin1String( "metadata" ) ).toObject();
        else if ( preserved )
            run.header.metadata = preserved->header.metadata;
        if ( o.contains( QLatin1String( "tags" ) ) )
            run.header.tags = o.value( QLatin1String( "tags" ) ).toVariant().toStringList();
        else if ( preserved )
            run.header.tags = preserved->header.tags;
        if ( o.contains( QLatin1String( "outputs" ) ) )
        {
            for ( const auto &output : o.value( QLatin1String( "outputs" ) ).toArray() )
            {
                const QString assetId = output.toString();
                if ( !assetId.isEmpty() )
                    run.outputAssetIds.append( assetId );
            }
        }
        else if ( preserved )
            run.outputAssetIds = preserved->outputAssetIds;
        if ( storeOpen && !m_store.upsertRun( run ) )
            ++failedRuns;
    }

    // Experiments.
    for ( const auto &v : root.value( QLatin1String( "experiments" ) ).toArray() )
    {
        const QJsonObject o = v.toObject();
        const std::optional<ExperimentId> id = ExperimentId::fromString( o.value( QLatin1String( "id" ) ).toString() );
        if ( !id )
            continue;
        ExperimentRecord e;
        e.id = *id;
        e.header.name = o.value( QLatin1String( "name" ) ).toString();
        e.objective = o.value( QLatin1String( "objective" ) ).toString();
        e.header.tags = o.value( QLatin1String( "tags" ) ).toVariant().toStringList();
        for ( const auto &vv : o.value( QLatin1String( "variants" ) ).toArray() )
        {
            const QJsonObject vo = vv.toObject();
            e.variants.append( ExperimentVariant{ vo.value( QLatin1String( "key" ) ).toString(),
                                                  vo.value( QLatin1String( "value" ) ).toObject() } );
        }
        for ( const auto &rv : o.value( QLatin1String( "runs" ) ).toArray() )
            e.runIds.append( rv.toString() );
        if ( storeOpen && !m_store.upsertExperiment( e ) )
            ++failedExperiments;
    }

    // Smart collections.
    for ( const auto &v : root.value( QLatin1String( "smartCollections" ) ).toArray() )
    {
        const QJsonObject o = v.toObject();
        const std::optional<SmartCollectionId> id =
            SmartCollectionId::fromString( o.value( QLatin1String( "id" ) ).toString() );
        if ( !id )
            continue;
        SmartCollectionRecord c;
        c.id = *id;
        c.header.name = o.value( QLatin1String( "name" ) ).toString();
        for ( const auto &pv : o.value( QLatin1String( "predicates" ) ).toArray() )
        {
            const QJsonObject po = pv.toObject();
                c.predicates.append( SmartPredicate{ po.value( QLatin1String( "field" ) ).toString(),
                                                     po.value( QLatin1String( "op" ) ).toString(),
                                                     po.value( QLatin1String( "value" ) ).toString() } );
        }
        if ( storeOpen && !m_store.upsertSmartCollection( c ) )
            ++failedSmart;
    }

    // Exports.
    for ( const auto &v : root.value( QLatin1String( "exports" ) ).toArray() )
    {
        const QJsonObject o = v.toObject();
        const std::optional<ExportId> id = ExportId::fromString( o.value( QLatin1String( "id" ) ).toString() );
        if ( !id )
            continue;
        ExportRecord e;
        e.id = *id;
        e.kind = o.value( QLatin1String( "kind" ) ).toString();
        e.target = o.value( QLatin1String( "target" ) ).toString();
        e.resultId = o.value( QLatin1String( "resultId" ) ).toString();
        e.header.name = o.value( QLatin1String( "name" ) ).toString();
        if ( storeOpen && !m_store.upsertExport( e ) )
            ++failedExports;
    }

    // Path mappings.
    for ( const auto &v : root.value( QLatin1String( "pathMappings" ) ).toArray() )
    {
        const QJsonObject o = v.toObject();
        PathMapping m;
        m.kind = o.value( QLatin1String( "kind" ) ).toString( QStringLiteral( "externalRoot" ) );
        m.fromPath = o.value( QLatin1String( "from" ) ).toString();
        m.toPath = o.value( QLatin1String( "to" ) ).toString();
        if ( !m.fromPath.isEmpty() )
        {
            if ( storeOpen && !m_store.upsertPathMapping( m ) )
                ++failedMappings;
        }
    }

    // Tags of every entity kind.
    for ( const auto &v : root.value( QLatin1String( "tags" ) ).toArray() )
    {
        const QJsonObject o = v.toObject();
        const QString entityKind = o.value( QLatin1String( "entityKind" ) ).toString();
        const QString entityId = o.value( QLatin1String( "entityId" ) ).toString();
        const QString tag = o.value( QLatin1String( "value" ) ).toString();
        if ( entityKind.isEmpty() || entityId.isEmpty() || tag.isEmpty() )
            continue;
        if ( storeOpen && !m_store.addTag( entityKind, entityId, tag ) )
            ++failedTags;
    }

    {
        const qint64 failedTotal = failedDatasets + failedResults + failedRuns + failedExperiments
                                   + failedSmart + failedExports + failedMappings + failedTags;
        if ( failedTotal > 0 )
        {
            QString message = QStringLiteral( "%1 governed entit(y/ies) could not be restored into the "
                                              "store (datasets=%2 results=%3 runs=%4 experiments=%5 "
                                              "smartCollections=%6 exports=%7 pathMappings=%8 tags=%9)" )
                                  .arg( failedTotal )
                                  .arg( failedDatasets )
                                  .arg( failedResults )
                                  .arg( failedRuns )
                                  .arg( failedExperiments )
                                  .arg( failedSmart )
                                  .arg( failedExports )
                                  .arg( failedMappings )
                                  .arg( failedTags );
            if ( restoreOpen )
                message += QStringLiteral( " The restore was rolled back; the previous governed rows were kept." );
            diagnostics.append( Diagnostic{
                QStringLiteral( "workspace.restore_failed" ),
                message,
                DiagnosticSeverity::Warning } );
        }
        if ( restoreOpen )
        {
            if ( clearFailed || failedTotal > 0 )
                batch->rollback();
            else if ( !batch->commit() )
                diagnostics.append( Diagnostic{
                    QStringLiteral( "workspace.restore_failed" ),
                    QStringLiteral( "document restore was rolled back; the previous governed rows were kept" ),
                    DiagnosticSeverity::Warning } );
        }
    }
    return diagnostics;
}

QString WorkspaceService::contentFingerprint( const QString &path )
{
    QString error;
    const QString digest = sicnu::data::artifactContentDigest( path, &error );
    return error.isEmpty() ? digest : QString();
}

} // namespace sicnu::workspace
