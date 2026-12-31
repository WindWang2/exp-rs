// repro_bundle.cpp — see repro_bundle.h for the contract.
#include "repro_bundle.h"

#include "workspace_service.h"

#include "data_asset.h"
#include "data_manager.h"
#include "geospatial/util/url_redaction.h"

#include "geospatial/util/atomic_fs.h"
#include "platform/portable.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <filesystem>

#include <gdal.h>
#include <gdal_version.h>

namespace sicnu::workspace
{

using sicnu::data::AssetSnapshot;

namespace
{

QJsonObject writeJson( const QString &path, const QJsonObject &document, QStringList *warnings )
{
    QFile file( path );
    if ( !file.open( QIODevice::WriteOnly | QIODevice::Truncate ) )
    {
        if ( warnings )
            warnings->append( QStringLiteral( "cannot write %1" ).arg( path ) );
        return {};
    }
    const QByteArray payload = QJsonDocument( document ).toJson( QJsonDocument::Indented );
    // A short write (disk full) used to return the document and the exporter
    // reported ok when warnings stayed empty.
    if ( file.write( payload ) != static_cast<qint64>( payload.size() ) || !file.flush() )
    {
        if ( warnings )
            warnings->append( QStringLiteral( "cannot write %1" ).arg( path ) );
        return {};
    }
    return document;
}

QJsonObject environmentSummary()
{
    QJsonObject env;
    env.insert( QStringLiteral( "gdal" ), QString::fromUtf8( GDALVersionInfo( "RELEASE_NAME" ) ) );
    env.insert( QStringLiteral( "qt" ), QString::fromUtf8( qVersion() ) );
#if defined( Q_PROCESSOR_X86_64 )
    env.insert( QStringLiteral( "arch" ), QStringLiteral( "x86_64" ) );
#endif
#ifdef Q_OS_LINUX
    env.insert( QStringLiteral( "os" ), QStringLiteral( "linux" ) );
#elif defined( Q_OS_MACOS )
    env.insert( QStringLiteral( "os" ), QStringLiteral( "macos" ) );
#elif defined( Q_OS_WIN )
    env.insert( QStringLiteral( "os" ), QStringLiteral( "windows" ) );
#endif
    return env;
}

QString modeToString( ReproBundleOptions::Mode mode )
{
    switch ( mode )
    {
        case ReproBundleOptions::Mode::ReferenceOnly: return QStringLiteral( "reference_only" );
        case ReproBundleOptions::Mode::MetadataOnly: return QStringLiteral( "metadata_only" );
        case ReproBundleOptions::Mode::Portable: return QStringLiteral( "portable" );
    }
    return QStringLiteral( "reference_only" );
}

QString assetKindName( sicnu::data::AssetKind kind )
{
    switch ( kind )
    {
        case sicnu::data::AssetKind::Raster: return QStringLiteral( "raster" );
        case sicnu::data::AssetKind::Vector: return QStringLiteral( "vector" );
        case sicnu::data::AssetKind::RemoteMap: return QStringLiteral( "remote_map" );
        case sicnu::data::AssetKind::VirtualRaster: return QStringLiteral( "virtual_raster" );
    }
    return QStringLiteral( "raster" );
}

} // namespace

ReproBundleExporter::ReproBundleExporter( sicnu::data::DataManager &dataManager, WorkspaceService &service )
    : m_dataManager( dataManager )
    , m_service( service )
{
}

ReproBundleReport ReproBundleExporter::exportBundle( const ReproBundleOptions &options ) const
{
    // Local, mutable copy: the budget degradation below is bundle-scoped and
    // must never mutate the caller's options struct (issue #758-7 const_cast UB).
    ReproBundleOptions bundleOptions = options;
    ReproBundleReport report;
    if ( bundleOptions.outputDir.isEmpty() )
    {
        report.warnings.append( QStringLiteral( "output directory is empty" ) );
        return report;
    }
    // #2836: never write a new bundle generation into a directory that
    // already holds one — truncating inputs/workflows/manifest one file at a
    // time left mixed generations on any I/O failure or crash. A non-empty
    // target is refused outright (the issue-sanctioned fail-closed contract);
    // an absent or empty target still exports, but entirely into a unique
    // sibling staging directory that is renamed into place only after every
    // byte landed.
    const QString finalOutputDir = bundleOptions.outputDir;
    const QDir finalDir( finalOutputDir );
    if ( finalDir.exists() )
    {
        const QStringList occupants = finalDir.entryList( QDir::NoDotAndDotDot | QDir::AllEntries );
        if ( !occupants.isEmpty() )
        {
            report.warnings.append(
                QStringLiteral( "output directory %1 is not empty; refusing to overwrite an existing bundle generation" )
                    .arg( finalOutputDir ) );
            return report;
        }
    }
    const QString stagingDir = QString::fromStdString(
        sicnu::geo::atomic_fs::reservedStagedPathFor( finalOutputDir.toStdString() ) );
    bundleOptions.outputDir = stagingDir;
    if ( !QDir().mkpath( bundleOptions.outputDir ) )
    {
        report.warnings.append( QStringLiteral( "cannot create %1" ).arg( bundleOptions.outputDir ) );
        return report;
    }

    // ---- inputs ---------------------------------------------------------------
    QJsonArray inputArray;
    qint64 copiedBytes = 0;
    for ( const AssetSnapshot &snapshot : m_dataManager.assets() )
    {
        if ( snapshot.persistence() == sicnu::data::PersistencePolicy::TaskTemporary )
            continue;
        QJsonObject input;
        input.insert( QStringLiteral( "assetId" ), snapshot.id().toString() );
        input.insert( QStringLiteral( "kind" ), assetKindName( snapshot.kind() ) );
        input.insert( QStringLiteral( "displayName" ), snapshot.displayName() );
        // OCR P1 #2849: inputs.json is a SHAREABLE artifact — a presigned
        // locator would leak a long-lived credential into every bundle. The
        // redacted identity keeps the URL readable; local paths are identity.
        input.insert( QStringLiteral( "locator" ),
                      QString::fromStdString( sicnu::url::redact( snapshot.source().canonicalSource.toStdString() ) ) );
        input.insert( QStringLiteral( "revision" ), ( qint64 ) snapshot.revision().value() );
        const std::optional<GovernedAsset> row = m_service.store().assetById( snapshot.id().toString() );
        if ( row )
        {
            if ( row->sizeBytes >= 0 )
                input.insert( QStringLiteral( "sizeBytes" ), row->sizeBytes );
            if ( !row->sensor.isEmpty() )
                input.insert( QStringLiteral( "sensor" ), row->sensor );
            if ( !row->modality.isEmpty() )
                input.insert( QStringLiteral( "modality" ), row->modality );
        }
        // MetadataOnly/Portable promise a digest of the LOCAL bytes
        // ("checksums/sizes — digest pass over local files"). Hash the file
        // itself: the governance mirror's fingerprint can be empty or stale
        // after an out-of-band rewrite, and copying a fresh digest into the
        // bundle while the entry carried the stale one made the bundle claim
        // ok (#2165). Non-local assets cannot be re-hashed here and keep their
        // stored fingerprint.
        const bool localFile = snapshot.storageKind() == sicnu::data::StorageKind::File
                               || snapshot.storageKind() == sicnu::data::StorageKind::TemporaryFile;
        QString computedDigest;
        if ( bundleOptions.mode != ReproBundleOptions::Mode::ReferenceOnly && localFile )
            computedDigest = WorkspaceService::contentFingerprint( snapshot.source().canonicalSource );
        if ( bundleOptions.mode != ReproBundleOptions::Mode::ReferenceOnly )
        {
            if ( localFile )
            {
                if ( computedDigest.isEmpty() )
                    report.warnings.append(
                        QStringLiteral( "cannot fingerprint %1; inputs.json carries no content digest for it" )
                            .arg( snapshot.source().canonicalSource ) );
                else
                    input.insert( QStringLiteral( "contentFingerprint" ), computedDigest );
            }
            else if ( row && !row->contentFingerprint.isEmpty() )
            {
                input.insert( QStringLiteral( "contentFingerprint" ), row->contentFingerprint );
            }
        }
        if ( bundleOptions.mode == ReproBundleOptions::Mode::Portable
             && snapshot.storageKind() == sicnu::data::StorageKind::File )
        {
            const QString &digest = computedDigest;
            const QString suffix = QFileInfo( snapshot.source().canonicalSource ).suffix();
            const QString relative = digest.isEmpty()
                                         ? QStringLiteral( "data/unhashed_%1" ).arg( inputArray.size() )
                                         : QStringLiteral( "data/%1.%2" ).arg( digest, suffix.isEmpty() ? QStringLiteral( "bin" ) : suffix );
            const QString destination = QDir( bundleOptions.outputDir ).filePath( relative );
            // EN-29-F06: the digest name alone does not vouch for whatever
            // sits at the destination — a previous interrupted export can
            // leave a truncated partial, and a directory or foreign file can
            // occupy the path. Trust an existing blob only when it is a
            // regular file of the source's size; otherwise drop it and copy.
            // A non-empty directory cannot be removed here: the copy below
            // fails and the input degrades to a reference with a warning,
            // never a false bundlePath.
            const qint64 sourceSize = QFileInfo( snapshot.source().canonicalSource ).size();
            bool exists = QFileInfo( destination ).isFile() && sourceSize >= 0
                          && QFileInfo( destination ).size() == sourceSize;
            if ( !exists && QFileInfo::exists( destination ) )
            {
                QFile::remove( destination );
                exists = QFileInfo( destination ).isFile() && sourceSize >= 0
                         && QFileInfo( destination ).size() == sourceSize;
            }
            if ( exists || ( QDir().mkpath( QFileInfo( destination ).absolutePath() )
                             && QFile::copy( snapshot.source().canonicalSource, destination ) ) )
            {
                if ( !exists )
                {
                    const qint64 bytes = QFileInfo( destination ).size();
                    copiedBytes += bytes;
                    ++report.copiedCount;
                    if ( copiedBytes > bundleOptions.portableMaxBytes )
                    {
                        report.warnings.append(
                            QStringLiteral( "portable copy budget exceeded; remaining inputs are references" ) );
                        // Stop copying; the rest degrade to reference-only entries.
                        bundleOptions.mode = ReproBundleOptions::Mode::MetadataOnly;
                    }
                }
                input.insert( QStringLiteral( "bundlePath" ), relative );
            }
            else
                report.warnings.append( QStringLiteral( "copy failed for %1" ).arg( snapshot.source().canonicalSource ) );
        }
        inputArray.append( input );
        ++report.inputCount;
    }
    writeJson( QDir( bundleOptions.outputDir ).filePath( QStringLiteral( "inputs.json" ) ),
               QJsonObject{ { QLatin1String( "inputs" ), inputArray } }, &report.warnings );

    // ---- workflows ------------------------------------------------------------
    // runs()/results() default to kMaxPageSize (500) and drop the rest with
    // no signal. limit <= 0 is the serialization path and returns every row.
    // A scan that stops on a sqlite error is a partial answer: do not report
    // success for it.
    QJsonArray workflowArray;
    const QVector<RunRecord> runs = m_service.store().runs( 0 );
    if ( m_service.store().stepFailed() )
        report.warnings.append( QStringLiteral( "run scan failed; workflows.json is incomplete" ) );
    for ( const RunRecord &run : runs )
    {
        QJsonObject runJson;
        runJson.insert( QStringLiteral( "runId" ), run.id );
        runJson.insert( QStringLiteral( "workflowId" ), run.workflowId );
        runJson.insert( QStringLiteral( "state" ), run.state );
        runJson.insert( QStringLiteral( "startedMs" ), run.startedMs );
        runJson.insert( QStringLiteral( "finishedMs" ), run.finishedMs );
        runJson.insert( QStringLiteral( "summary" ), run.summary );
        workflowArray.append( runJson );
        ++report.workflowCount;
    }
    writeJson( QDir( bundleOptions.outputDir ).filePath( QStringLiteral( "workflows.json" ) ),
               QJsonObject{ { QLatin1String( "runs" ), workflowArray } }, &report.warnings );

    // ---- results --------------------------------------------------------------
    QJsonArray resultArray;
    const QVector<ResultRecord> results = m_service.store().results( 0 );
    if ( m_service.store().stepFailed() )
        report.warnings.append( QStringLiteral( "result scan failed; results.json is incomplete" ) );
    for ( const ResultRecord &result : results )
    {
        QJsonObject resultJson;
        resultJson.insert( QStringLiteral( "id" ), result.id.toString() );
        resultJson.insert( QStringLiteral( "semanticType" ), resultSemanticTypeToString( result.semanticType ) );
        resultJson.insert( QStringLiteral( "status" ), resultStatusToString( result.status ) );
        resultJson.insert( QStringLiteral( "producer" ), result.producer );
        resultJson.insert( QStringLiteral( "metrics" ), result.metrics );
        QJsonArray inputs;
        for ( const ResultInput &input : result.inputs )
        {
            QJsonObject inputJson;
            inputJson.insert( QStringLiteral( "assetId" ), input.assetId );
            inputJson.insert( QStringLiteral( "revision" ), ( qint64 ) input.revision );
            inputs.append( inputJson );
        }
        resultJson.insert( QStringLiteral( "inputs" ), inputs );
        QJsonArray artifacts;
        for ( const ResultArtifact &artifact : result.artifacts )
        {
            QJsonObject artifactJson;
            artifactJson.insert( QStringLiteral( "path" ), artifact.path );
            artifactJson.insert( QStringLiteral( "digest" ), artifact.contentDigest );
            artifacts.append( artifactJson );
        }
        resultJson.insert( QStringLiteral( "artifacts" ), artifacts );
        resultArray.append( resultJson );
        ++report.resultCount;
    }
    writeJson( QDir( bundleOptions.outputDir ).filePath( QStringLiteral( "results.json" ) ),
               QJsonObject{ { QLatin1String( "results" ), resultArray } }, &report.warnings );

    // ---- provenance slice ------------------------------------------------------
    QJsonArray edgeArray;
    for ( const AssetSnapshot &snapshot : m_dataManager.assets() )
    {
        for ( const GovernanceStore::LineageEdge &edge :
              m_service.store().directEdges( snapshot.id().toString(), true, -1 ) )
        {
            QJsonObject edgeJson;
            edgeJson.insert( QStringLiteral( "output" ), edge.outputAssetId );
            edgeJson.insert( QStringLiteral( "input" ), edge.inputAssetId );
            edgeJson.insert( QStringLiteral( "inputRevision" ), ( qint64 ) edge.inputRevision );
            edgeJson.insert( QStringLiteral( "operatorId" ), edge.operatorId );
            edgeJson.insert( QStringLiteral( "runId" ), edge.runId );
            edgeJson.insert( QStringLiteral( "fingerprint" ), edge.fingerprint );
            edgeArray.append( edgeJson );
        }
    }
    writeJson( QDir( bundleOptions.outputDir ).filePath( QStringLiteral( "provenance.json" ) ),
               QJsonObject{ { QLatin1String( "edges" ), edgeArray } }, &report.warnings );

    // ---- manifest ---------------------------------------------------------------
    QJsonObject manifest;
    manifest.insert( QStringLiteral( "formatVersion" ), 1 );
    manifest.insert( QStringLiteral( "kind" ), QStringLiteral( "exp_rs_repro_bundle" ) );
    manifest.insert( QStringLiteral( "mode" ), modeToString( bundleOptions.mode ) );
    manifest.insert( QStringLiteral( "createdAtUtc" ),
                     QDateTime::currentDateTimeUtc().toString( Qt::ISODateWithMs ) );
    manifest.insert( QStringLiteral( "projectId" ), m_service.store().meta( QStringLiteral( "project_id" ) ) );
    manifest.insert( QStringLiteral( "softwareVersion" ), QStringLiteral( "SICNU GEO RS workspace-3.0" ) );
    if ( bundleOptions.includeEnvironment )
        manifest.insert( QStringLiteral( "environment" ), environmentSummary() );
    manifest.insert( QStringLiteral( "inputs" ), report.inputCount );
    manifest.insert( QStringLiteral( "workflows" ), report.workflowCount );
    manifest.insert( QStringLiteral( "results" ), report.resultCount );
    writeJson( QDir( bundleOptions.outputDir ).filePath( QStringLiteral( "manifest.json" ) ), manifest, &report.warnings );

    // Publish the staged generation. rename(2) replaces an empty target
    // directory atomically; a never-existing target is a plain rename. Any
    // failure keeps the staging tree for diagnostics and reports not-ok.
    // The empty target (when present) is removed first — it carries no
    // content, so the remove+rename window loses nothing.
    std::error_code publishEc;
    bool published = false;
    if ( finalDir.exists() )
        std::filesystem::remove( sicnu::portable::pathFromUtf8( finalOutputDir.toStdString() ), publishEc );
    if ( !publishEc )
    {
        std::filesystem::rename( sicnu::portable::pathFromUtf8( stagingDir.toStdString() ),
                                 sicnu::portable::pathFromUtf8( finalOutputDir.toStdString() ), publishEc );
        published = !publishEc;
    }
    if ( !published )
    {
        report.warnings.append(
            QStringLiteral( "cannot publish staged bundle from %1 to %2" ).arg( stagingDir, finalOutputDir ) );
    }
    else
    {
        bundleOptions.outputDir = finalOutputDir;
    }
    report.manifestPath = QDir( published ? finalOutputDir : stagingDir ).filePath( QStringLiteral( "manifest.json" ) );
    report.copiedBytes = copiedBytes;
    report.ok = report.warnings.isEmpty();
    m_service.audit( QStringLiteral( "export" ), QStringLiteral( "project.repro_bundle" ),
                     QStringLiteral( "workspace" ), QString(),
                     QJsonObject{ { QLatin1String( "mode" ), modeToString( bundleOptions.mode ) },
                                  { QLatin1String( "inputs" ), report.inputCount } } );
    return report;
}

QJsonObject ReproBundleReport::toJson() const
{
    QJsonArray warningArray;
    for ( const QString &warning : warnings )
        warningArray.append( warning );
    return QJsonObject{ { QLatin1String( "ok" ), ok },
                        { QLatin1String( "manifestPath" ), manifestPath },
                        { QLatin1String( "inputs" ), inputCount },
                        { QLatin1String( "workflows" ), workflowCount },
                        { QLatin1String( "results" ), resultCount },
                        { QLatin1String( "copiedCount" ), copiedCount },
                        { QLatin1String( "copiedBytes" ), copiedBytes },
                        { QLatin1String( "warnings" ), warningArray } };
}

} // namespace sicnu::workspace
