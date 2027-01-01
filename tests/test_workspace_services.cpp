// test_workspace_services.cpp — Workspace Governance 3.0 services:
// relink, validation, metadata pipeline, import center, repro bundle,
// snapshot, cleanup, undo/redo.
#include <catch2/catch_test_macros.hpp>

#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTimer>
#include <QTemporaryDir>
#include <QThread>
#include <QVector>

#include <atomic>
#include <chrono>
#include <future>
#include <optional>
#include <thread>
#include <algorithm>
#include <vector>

#include <gdal.h>
#include <sqlite3.h>
#include <memory>

#include "data/data_manager.h"
#include "data/data_asset.h"
#include "data/governance/import_center.h"
#include "data/governance/metadata_pipeline.h"
#include "data/governance/relink_service.h"
#include "data/governance/repro_bundle.h"
#include "data/governance/workspace_lifecycle.h"
#include "data/governance/workspace_service.h"
#include "data/governance/workspace_validator.h"
#include "runtime/observability/fault_registry.h"

using namespace sicnu::workspace;
using sicnu::data::DataManager;
using sicnu::data::RegisterRequest;
using sicnu::data::RegisterResult;
using sicnu::data::SourceDescriptor;

namespace {

/// Connects to a finished(report) signal before the worker is started, then
/// runs one bounded Qt event-loop wait. wait() reports whether the signal —
/// not merely the timeout — fired, so a hung worker fails instead of falling
/// through with default payloads.
template <typename Owner, typename Report>
class FinishedReportWaiter
{
  public:
    using Signal = void ( Owner::* )( const Report & );

    FinishedReportWaiter( Owner *owner, Signal signal, Report *reportOut )
        : m_reportOut( reportOut )
    {
        QObject::connect( owner, signal, &m_loop,
                          [this]( const Report &report ) {
                              if ( m_reportOut )
                                  *m_reportOut = report;
                              m_fired = true;
                              m_loop.quit();
                          } );
    }

    bool wait( int timeoutMs = 30000 )
    {
        if ( m_fired )
            return true;
        QTimer timeout;
        timeout.setSingleShot( true );
        bool timedOut = false;
        QObject::connect( &timeout, &QTimer::timeout, &m_loop, [&]() {
            timedOut = true;
            m_loop.quit();
        } );
        timeout.start( timeoutMs );
        m_loop.exec();
        return m_fired && !timedOut;
    }

  private:
    Report *m_reportOut = nullptr;
    QEventLoop m_loop;
    bool m_fired = false;
};

QCoreApplication &testApp()
{
    static int argc = 0;
    // X-UI-07-F09: a function-local static app is destroyed by __cxa_atexit
    // after main — ahead of the earlier-constructed Qt/QGIS globals whose
    // teardown still assumes a live app (reverse-construction order). The
    // app is intentionally leaked instead, matching the ensureApp() pattern
    // in test_r22_workbench_async_runner.cpp.
    static QCoreApplication *app = new QCoreApplication( argc, nullptr );
    return *app;
}

QString makeRaster( const QString &name, bool withCrs = true, float fill = 3.5f )
{
    static QTemporaryDir dir;
    const QString path = QDir( dir.path() ).filePath( name );
    if ( QFileInfo::exists( path ) )
        return path;
    GDALAllRegister();
    GDALDriverH driver = GDALGetDriverByName( "GTiff" );
    REQUIRE( driver != nullptr );
    constexpr int W = 8, H = 8;
    GDALDatasetH ds = GDALCreate( driver, path.toUtf8().constData(), W, H, 1, GDT_Float32, nullptr );
    REQUIRE( ds != nullptr );
    double gt[6] = { 0.0, 1.0, 0.0, ( double ) H, 0.0, -1.0 };
    GDALSetGeoTransform( ds, gt );
    if ( withCrs )
        GDALSetProjection( ds,
            "GEOGCS[\"WGS 84\",DATUM[\"WGS_1984\",SPHEROID[\"WGS 84\",6378137,298.257223563]],"
            "PRIMEM[\"Greenwich\",0],UNIT[\"degree\",0.0174532925199433]]" );
    GDALRasterBandH band = GDALGetRasterBand( ds, 1 );
    std::vector<float> line( W, fill );
    for ( int row = 0; row < H; ++row )
        GDALRasterIO( band, GF_Write, 0, row, W, 1, line.data(), W, 1, GDT_Float32, 0, 0 );
    GDALClose( ds );
    return path;
}

struct Fixture
{
    DataManager manager;
    WorkspaceService service;
    RelinkService relink;
    WorkspaceValidator validator;
    MetadataPipeline pipeline;
    ImportCenter importer;
    CleanupService cleanup;
    SnapshotService snapshots;
    WorkspaceTransactionStack transactions;

    Fixture()
        : relink( manager, service )
        , validator( manager, service )
        , pipeline( service )
        , importer( service )
        , cleanup( service )
        , snapshots( service )
        , transactions( service )
    {
        testApp();
        service.bindDataManager( &manager );
        pipeline.bindDataManager( &manager );
        importer.bindDataManager( &manager );
        static int instance = 0;
        const QString storeDir = QDir::temp().filePath(
            QStringLiteral( "ws3-services-%1-%2" ).arg( QCoreApplication::applicationPid() ).arg( ++instance ) );
        REQUIRE( QDir().mkpath( storeDir ) );
        const QString storePath = QDir( storeDir ).filePath( QStringLiteral( "gov.db" ) );
        REQUIRE( service.openStore( storePath ) );
        service.store().setMeta( QStringLiteral( "db_path" ), storePath );
    }
    ~Fixture() { service.closeStore(); }
};

RegisterResult registerFile( DataManager &manager, const QString &path )
{
    SourceDescriptor source;
    source.providerKey = QStringLiteral( "gdal" );
    source.canonicalSource = path;
    return manager.registerSource( RegisterRequest{ source } );
}

} // namespace

TEST_CASE( "RelinkService detects missing sources and relinks through relocate", "[workspace][relink]" )
{
    Fixture fx;
    QTemporaryDir dir;
    const QString original = makeRaster( QStringLiteral( "relink-a.tif" ) );
    const RegisterResult registered = registerFile( fx.manager, original );
    REQUIRE( !registered.assetId.isNull() );

    // Move the payload away: the locator is now stale, identity intact.
    const QString moved = QDir( dir.path() ).filePath( QStringLiteral( "relink-b.tif" ) );
    REQUIRE( QFile::rename( original, moved ) );

    const QVector<MissingAsset> missing = fx.relink.scanMissing();
    REQUIRE( missing.size() == 1 );
    REQUIRE( missing.first().assetId == registered.assetId.toString() );
    REQUIRE( missing.first().kind == QLatin1String( "raster" ) );

    // Identity survives the move: relink keeps the same AssetId.
    REQUIRE( fx.relink.relinkAsset( registered.assetId.toString(), moved ) );
    const std::optional<sicnu::data::AssetSnapshot> snapshot = fx.manager.asset( registered.assetId );
    REQUIRE( snapshot.has_value() );
    REQUIRE( snapshot->source().canonicalSource == moved );
    // Governance mirror follows.
    REQUIRE( fx.service.store().assetById( registered.assetId.toString() )->canonicalSource == moved );
}

TEST_CASE( "relinkAsset checks the stored fingerprint only when asked", "[workspace][relink]" )
{
    Fixture fx;
    const QString original = makeRaster( QStringLiteral( "fp-src.tif" ) );
    const RegisterResult registered = registerFile( fx.manager, original );
    REQUIRE( !registered.assetId.isNull() );
    fx.service.mirrorAllAssets();
    const QString assetId = registered.assetId.toString();
    const auto row = fx.service.store().assetById( assetId );
    REQUIRE( row.has_value() );
    REQUIRE( row->contentFingerprint.isEmpty() );

    QTemporaryDir dir;
    const QString moved = QDir( dir.path() ).filePath( QStringLiteral( "fp-moved.tif" ) );
    REQUIRE( QFile::copy( original, moved ) );
    // #2165: verification without a stored baseline is fail-closed. It used
    // to skip the check and relocate anyway, reporting success for a
    // comparison that never happened.
    QVector<sicnu::data::Diagnostic> emptyDiags;
    REQUIRE_FALSE( fx.relink.relinkAsset( assetId, moved, &emptyDiags, true ) );
    bool sawUnavailable = false;
    for ( const sicnu::data::Diagnostic &d : emptyDiags )
        sawUnavailable |= d.code == QLatin1String( "relink.fingerprint_unavailable" );
    REQUIRE( sawUnavailable );
    REQUIRE( fx.manager.asset( registered.assetId )->source().canonicalSource == original );

    // Verification off still allows the relocation.
    REQUIRE( fx.relink.relinkAsset( assetId, moved, nullptr, false ) );

    const QString stored = WorkspaceService::contentFingerprint( moved );
    REQUIRE( stored.size() == 64 );
    REQUIRE( fx.service.noteAssetVerified( assetId, stored, QFileInfo( moved ).size(),
                                           QFileInfo( moved ).lastModified().toMSecsSinceEpoch() ) );

    // A missing target yields an empty digest. Verification must refuse
    // instead of relocating past a fingerprint that cannot be checked.
    const QString missing = QDir( dir.path() ).filePath( QStringLiteral( "fp-missing.tif" ) );
    REQUIRE_FALSE( QFileInfo::exists( missing ) );
    QVector<sicnu::data::Diagnostic> unreadable;
    REQUIRE_FALSE( fx.relink.relinkAsset( assetId, missing, &unreadable, true ) );
    bool sawUnreadable = false;
    for ( const sicnu::data::Diagnostic &d : unreadable )
        sawUnreadable |= d.code == QLatin1String( "relink.fingerprint_unreadable" );
    REQUIRE( sawUnreadable );
    REQUIRE( fx.manager.asset( registered.assetId )->source().canonicalSource == moved );

    const QString other = makeRaster( QStringLiteral( "fp-other.tif" ), true, 9.0f );
    REQUIRE( WorkspaceService::contentFingerprint( other ) != stored );

    QVector<sicnu::data::Diagnostic> mismatch;
    REQUIRE_FALSE( fx.relink.relinkAsset( assetId, other, &mismatch, true ) );
    bool sawMismatch = false;
    for ( const sicnu::data::Diagnostic &d : mismatch )
        sawMismatch |= d.code == QLatin1String( "relink.fingerprint_mismatch" );
    REQUIRE( sawMismatch );
    REQUIRE( fx.manager.asset( registered.assetId )->source().canonicalSource == moved );

    // The same target is accepted when verification is off.
    REQUIRE( fx.relink.relinkAsset( assetId, other, nullptr, false ) );
    REQUIRE( fx.manager.asset( registered.assetId )->source().canonicalSource == other );
}

TEST_CASE( "RelinkService applyRootMove remaps a whole external root", "[workspace][relink]" )
{
    Fixture fx;
    QTemporaryDir oldRoot, newRoot;
    QDir( oldRoot.path() ).mkpath( QStringLiteral( "site" ) );
    QDir( newRoot.path() ).mkpath( QStringLiteral( "site" ) );
    const QString original = makeRaster( QStringLiteral( "rootmove.tif" ) );
    const QString oldPath = QDir( oldRoot.filePath( QStringLiteral( "site" ) ) ).filePath( QStringLiteral( "x.tif" ) );
    const QString newPath = QDir( newRoot.filePath( QStringLiteral( "site" ) ) ).filePath( QStringLiteral( "x.tif" ) );
    REQUIRE( QFile::copy( original, oldPath ) );

    const RegisterResult registered = registerFile( fx.manager, oldPath );
    REQUIRE( !registered.assetId.isNull() );
    REQUIRE( QFile::rename( oldPath, newPath ) );
    REQUIRE( fx.relink.scanMissing().size() == 1 );

    // Without fingerprint verification the target exists -> relinked.
    const RelinkOutcome outcome =
        fx.relink.applyRootMove( oldRoot.path(), newRoot.path(), false );
    REQUIRE( outcome.relinked == 1 );
    REQUIRE( outcome.failed == 0 );
    REQUIRE( fx.manager.asset( registered.assetId )->source().canonicalSource == newPath );
    // Mapping recorded for future relocation support.
    REQUIRE( fx.service.store().pathMappings().size() == 1 );
}

TEST_CASE( "WorkspaceValidator reports missing, changed and CRS findings", "[workspace][validator]" )
{
    Fixture fx;
    QTemporaryDir dir;
    const QString withCrs = makeRaster( QStringLiteral( "val-crs.tif" ) );
    const QString noCrs = makeRaster( QStringLiteral( "val-nocrs.tif" ), false );

    const RegisterResult okAsset = registerFile( fx.manager, withCrs );
    const RegisterResult crsless = registerFile( fx.manager, noCrs );
    REQUIRE( !okAsset.assetId.isNull() );
    REQUIRE( !crsless.assetId.isNull() );

    // Mirror rows + record a verified state for the ok asset.
    fx.service.mirrorAllAssets();
    REQUIRE( fx.service.noteAssetVerified( okAsset.assetId.toString(),
                                           WorkspaceService::contentFingerprint( withCrs ),
                                           QFileInfo( withCrs ).size(),
                                           QFileInfo( withCrs ).lastModified().toMSecsSinceEpoch() ) );

    // First pass: everything present — the CRS-less raster is reported.
    ValidationOptions options;
    options.verifyFingerprints = false;
    const ValidationReport crsReport = fx.validator.validateProject( options );
    bool crsReported = false;
    for ( const GovernanceDiagnostic &d : crsReport.diagnostics )
        crsReported |= d.kind == DiagnosticKind::CrsMissing;
    REQUIRE( crsReported );

    // Second pass: remove a payload -> missing-file finding.
    REQUIRE( QFile::remove( noCrs ) );
    const ValidationReport report = fx.validator.validateProject( options );

    bool missingReported = false;
    for ( const GovernanceDiagnostic &d : report.diagnostics )
        missingReported |= d.kind == DiagnosticKind::MissingFile;
    REQUIRE( missingReported );
    REQUIRE( report.summary.errors >= 1 );

    // Every diagnostic is machine-readable: stable code + entity anchor.
    for ( const GovernanceDiagnostic &d : report.diagnostics )
    {
        REQUIRE( !d.code.isEmpty() );
        REQUIRE( !d.entityKind.isEmpty() );
    }

    // JSON serialization is well-formed.
    const QJsonObject json = report.toJson();
    REQUIRE( json.value( QLatin1String( "diagnostics" ) ).toArray().size() == ( int ) report.diagnostics.size() );
}

TEST_CASE( "MetadataPipeline verifies incrementally and is cancellable", "[workspace][pipeline]" )
{
    Fixture fx;
    QTemporaryDir dir;
    for ( int i = 0; i < 5; ++i )
        registerFile( fx.manager, makeRaster( QStringLiteral( "pipe-%1.tif" ).arg( i ) ) );
    fx.service.mirrorAllAssets();
    REQUIRE( fx.service.store().assetCount() == 5 );

    MetadataPipeline::Config config;
    config.refreshStructure = true;
    config.recomputeFingerprints = true;

    MetadataPipeline::Summary firstSummary;
    FinishedReportWaiter<MetadataPipeline, MetadataPipeline::Summary> firstWait(
        &fx.pipeline, &MetadataPipeline::finished, &firstSummary );
    REQUIRE( fx.pipeline.start( config ) );
    const bool firstFinished = firstWait.wait();
    if ( !firstFinished )
        fx.pipeline.cancel();
    REQUIRE( firstFinished );
    REQUIRE_FALSE( fx.pipeline.isRunning() );
    REQUIRE( firstSummary.scanned == 5 );
    REQUIRE( firstSummary.verified == 5 );
    REQUIRE( firstSummary.enriched == 5 );
    REQUIRE( firstSummary.failed == 0 );
    REQUIRE_FALSE( firstSummary.cancelled );

    // Fingerprints recorded -> incremental pass skips everything. Keep the
    // optional/vector hops guarded: a missing mirror row must fail here, not
    // crash before the assertion can report the regression.
    const QVector<GovernedAsset> firstRows = fx.service.store().allAssets( 1 );
    REQUIRE_FALSE( firstRows.isEmpty() );
    const std::optional<GovernedAsset> storedAsset = fx.service.store().assetById( firstRows.first().assetId );
    REQUIRE( storedAsset.has_value() );
    REQUIRE( storedAsset->contentFingerprint.size() == 64 );

    MetadataPipeline::Summary secondSummary;
    FinishedReportWaiter<MetadataPipeline, MetadataPipeline::Summary> secondWait(
        &fx.pipeline, &MetadataPipeline::finished, &secondSummary );
    REQUIRE( fx.pipeline.start() );
    const bool secondFinished = secondWait.wait();
    if ( !secondFinished )
        fx.pipeline.cancel();
    REQUIRE( secondFinished );
    REQUIRE( secondSummary.scanned == 5 );
    REQUIRE( secondSummary.skipped == 5 );
    REQUIRE( secondSummary.verified == 0 );
    REQUIRE( secondSummary.failed == 0 );
    REQUIRE_FALSE( secondSummary.cancelled );

    // Single-flight and cooperative cancellation need a pass with enough real
    // work that the cancel cannot be mistaken for natural completion. The
    // duplicate start is deterministic even on a fast worker: m_running is
    // cleared by a queued owning-thread callback, which cannot run while this
    // synchronous test body is still executing.
    constexpr int cancelFileCount = 40;
    for ( int i = 0; i < cancelFileCount; ++i )
        registerFile( fx.manager, makeRaster( QStringLiteral( "pipe-cancel-%1.tif" ).arg( i ) ) );
    fx.service.mirrorAllAssets();
    REQUIRE( fx.service.store().assetCount() == 5 + cancelFileCount );

    MetadataPipeline::Config cancelConfig;
    cancelConfig.recomputeFingerprints = true;
    MetadataPipeline::Summary cancelSummary;
    FinishedReportWaiter<MetadataPipeline, MetadataPipeline::Summary> cancelWait(
        &fx.pipeline, &MetadataPipeline::finished, &cancelSummary );
    REQUIRE( fx.pipeline.start( cancelConfig ) );
    REQUIRE_FALSE( fx.pipeline.start( cancelConfig ) );
    fx.pipeline.cancel();
    const bool cancelFinished = cancelWait.wait();
    if ( !cancelFinished )
        fx.pipeline.cancel();
    REQUIRE( cancelFinished );
    REQUIRE( cancelSummary.scanned == 5 + cancelFileCount );
    REQUIRE( cancelSummary.cancelled );
}

TEST_CASE( "ImportCenter scans, dedupes and registers a folder", "[workspace][import]" )
{
    Fixture fx;
    QTemporaryDir dir;
    QDir( dir.path() ).mkpath( QStringLiteral( "tree/nested" ) );
    const QString raster = makeRaster( QStringLiteral( "imp-a.tif" ) );
    REQUIRE( QFile::copy( raster, QDir( dir.filePath( QStringLiteral( "tree" ) ) ).filePath( QStringLiteral( "a.tif" ) ) ) );
    REQUIRE( QFile::copy( raster, QDir( dir.filePath( QStringLiteral( "tree/nested" ) ) ).filePath( QStringLiteral( "b.tif" ) ) ) );
    QFile junk( QDir( dir.filePath( QStringLiteral( "tree" ) ) ).filePath( QStringLiteral( "notes.txt" ) ) );
    REQUIRE( junk.open( QIODevice::WriteOnly ) );
    junk.write( "x" );
    junk.close();

    ImportScanOptions options;
    options.root = dir.path();
    options.recursive = true;

    ImportScanReport firstReport;
    FinishedReportWaiter<ImportCenter, ImportScanReport> firstWait(
        &fx.importer, &ImportCenter::finished, &firstReport );
    REQUIRE( fx.importer.startScan( options ) );
    const bool firstFinished = firstWait.wait();
    if ( !firstFinished )
        fx.importer.cancel();
    REQUIRE( firstFinished );

    REQUIRE( firstReport.discovered == 2 );
    REQUIRE( firstReport.registered == 2 );
    REQUIRE( firstReport.failed == 0 );
    REQUIRE( firstReport.duplicates == 0 );
    REQUIRE( firstReport.cancelled == false );
    REQUIRE( fx.service.store().assetCount() == 2 );

    // Second scan deduplicates against the durable index: neither file may
    // enter the catalog a second time.
    ImportScanReport secondReport;
    FinishedReportWaiter<ImportCenter, ImportScanReport> secondWait(
        &fx.importer, &ImportCenter::finished, &secondReport );
    REQUIRE( fx.importer.startScan( options ) );
    const bool secondFinished = secondWait.wait();
    if ( !secondFinished )
        fx.importer.cancel();
    REQUIRE( secondFinished );

    REQUIRE( secondReport.discovered == 2 );
    REQUIRE( secondReport.registered == 0 );
    REQUIRE( secondReport.failed == 0 );
    REQUIRE( secondReport.duplicates == 2 );
    REQUIRE( secondReport.cancelled == false );
    REQUIRE( fx.service.store().assetCount() == 2 );
    REQUIRE( fx.manager.assets().size() == 2 );
}

TEST_CASE( "ImportCenter registers remote locators without network access", "[workspace][import][remote]" )
{
    Fixture fx;
    const QStringList urls = {
        QStringLiteral( "https://example.org/cog-a.tif" ),
        QStringLiteral( "https://example.org/cog-b.tif" ),
        QStringLiteral( "https://example.org/cog-a.tif" ),  // duplicate
    };
    const ImportScanReport report = fx.importer.importRemote( urls );
    REQUIRE( report.registered == 2 );
    REQUIRE( report.duplicates == 1 );
    REQUIRE( report.failed == 0 );
    // Remote rows are governed and searchable immediately.
    WorkspaceQuery q;
    q.set = EntitySet::Assets;
    q.text = QStringLiteral( "example.org" );
    REQUIRE( fx.service.query( q ).total == 2 );
    // A repeat pass is a no-op (durable dedup).
    const ImportScanReport second = fx.importer.importRemote( urls );
    REQUIRE( second.registered == 0 );
    REQUIRE( second.duplicates == 3 );
}

TEST_CASE( "ReproBundleExporter writes manifest with mode-dependent content", "[workspace][bundle]" )
{
    Fixture fx;
    QTemporaryDir dir;
    const QString raster = makeRaster( QStringLiteral( "bundle.tif" ) );
    REQUIRE( registerFile( fx.manager, raster ).assetId.isNull() == false );
    fx.service.mirrorAllAssets();
    REQUIRE( fx.service.noteAssetVerified(
        fx.service.store().allAssets( 1 ).first().assetId,
        WorkspaceService::contentFingerprint( raster ),
        QFileInfo( raster ).size(), QFileInfo( raster ).lastModified().toMSecsSinceEpoch() ) );

    ReproBundleOptions options;
    options.outputDir = dir.filePath( QStringLiteral( "bundle-metadata" ) );
    options.mode = ReproBundleOptions::Mode::MetadataOnly;
    const ReproBundleReport report = ReproBundleExporter( fx.manager, fx.service ).exportBundle( options );
    REQUIRE( report.ok );
    REQUIRE( report.inputCount == 1 );

    QFile manifest( report.manifestPath );
    REQUIRE( manifest.open( QIODevice::ReadOnly ) );
    const QJsonObject parsed = QJsonDocument::fromJson( manifest.readAll() ).object();
    REQUIRE( parsed.value( QLatin1String( "kind" ) ).toString() == QLatin1String( "exp_rs_repro_bundle" ) );
    REQUIRE( parsed.value( QLatin1String( "mode" ) ).toString() == QLatin1String( "metadata_only" ) );

    QFile inputs( QDir( options.outputDir ).filePath( QStringLiteral( "inputs.json" ) ) );
    REQUIRE( inputs.open( QIODevice::ReadOnly ) );
    const QJsonObject inputsJson = QJsonDocument::fromJson( inputs.readAll() ).object();
    REQUIRE( inputsJson.value( QLatin1String( "inputs" ) ).toArray().first().toObject()
                 .value( QLatin1String( "contentFingerprint" ) ).toString().size() == 64 );
}

TEST_CASE( "ReproBundleExporter re-hashes local bytes instead of trusting a stale mirror "
           "[F-S-data-05-01]",
           "[workspace][bundle]" )
{
    Fixture fx;
    QTemporaryDir dir;
    const QString source = makeRaster( QStringLiteral( "bundle-stale-src.tif" ), true, 7.0f );
    const QString raster = dir.filePath( QStringLiteral( "bundle-stale.tif" ) );
    REQUIRE( QFile::copy( source, raster ) );

    const RegisterResult registered = registerFile( fx.manager, raster );
    REQUIRE( !registered.assetId.isNull() );
    fx.service.mirrorAllAssets();

    const QString stale = WorkspaceService::contentFingerprint( raster );
    REQUIRE( stale.size() == 64 );
    REQUIRE( fx.service.noteAssetVerified( registered.assetId.toString(), stale,
                                           QFileInfo( raster ).size(),
                                           QFileInfo( raster ).lastModified().toMSecsSinceEpoch() ) );

    // Rewrite the source out of band: the governance mirror still holds the
    // pre-rewrite digest, but MetadataOnly promises the LOCAL bytes.
    {
        QFile file( raster );
        REQUIRE( file.open( QIODevice::Append ) );
        file.write( "rewritten-out-of-band" );
    }
    const QString fresh = WorkspaceService::contentFingerprint( raster );
    REQUIRE( fresh != stale );

    ReproBundleOptions options;
    options.outputDir = dir.filePath( QStringLiteral( "bundle-stale" ) );
    options.mode = ReproBundleOptions::Mode::MetadataOnly;
    const ReproBundleReport report =
        ReproBundleExporter( fx.manager, fx.service ).exportBundle( options );
    REQUIRE( report.ok );

    QFile inputs( QDir( options.outputDir ).filePath( QStringLiteral( "inputs.json" ) ) );
    REQUIRE( inputs.open( QIODevice::ReadOnly ) );
    const QJsonObject inputsJson = QJsonDocument::fromJson( inputs.readAll() ).object();
    CHECK( inputsJson.value( QLatin1String( "inputs" ) ).toArray().first().toObject()
               .value( QLatin1String( "contentFingerprint" ) ).toString() == fresh );
}


TEST_CASE( "ReproBundleExporter refuses a non-empty target and never mixes generations (#2836)",
           "[workspace][bundle][p1-2836]" )
{
    Fixture fx;
    QTemporaryDir dir;
    const QString source = makeRaster( QStringLiteral( "bundle-2836.tif" ), true, 5.0f );
    const RegisterResult registered = registerFile( fx.manager, source );
    REQUIRE( !registered.assetId.isNull() );
    fx.service.mirrorAllAssets();

    ReproBundleOptions options;
    options.outputDir = dir.filePath( QStringLiteral( "bundle-used" ) );
    options.mode = ReproBundleOptions::Mode::MetadataOnly;
    const ReproBundleReport first = ReproBundleExporter( fx.manager, fx.service ).exportBundle( options );
    REQUIRE( first.ok );

    // Snapshot the first generation's manifest bytes.
    QFile manifest( first.manifestPath );
    REQUIRE( manifest.open( QIODevice::ReadOnly ) );
    const QByteArray originalBytes = manifest.readAll();
    manifest.close();
    REQUIRE( originalBytes.size() > 0 );

    // Second export at the same directory: refused before a single byte is
    // touched — the old generation must survive byte-identical.
    const ReproBundleReport second = ReproBundleExporter( fx.manager, fx.service ).exportBundle( options );
    REQUIRE_FALSE( second.ok );
    REQUIRE( second.warnings.join( QLatin1Char( '\n' ) ).contains( QStringLiteral( "not empty" ) ) );

    QFile reread( first.manifestPath );
    REQUIRE( reread.open( QIODevice::ReadOnly ) );
    CHECK( reread.readAll() == originalBytes );

    // No staging debris survives a successful or refused export.
    const QStringList entries = QDir( dir.path() ).entryList( QDir::NoDotAndDotDot | QDir::AllEntries );
    for ( const QString &entry : entries )
        CHECK_FALSE( entry.contains( QStringLiteral( ".tmp" ) ) );
}

TEST_CASE( "Smart collections reject predicates the query vocabulary cannot express "
           "[F-S-data-05-02]",
           "[workspace][smart]" )
{
    Fixture fx;
    for ( int i = 0; i < 3; ++i )
    {
        GovernedAsset asset;
        asset.assetId = sicnu::data::AssetId::generate().toString();
        asset.canonicalSource = QStringLiteral( "/data/smart-%1.tif" ).arg( i );
        asset.kind = QStringLiteral( "raster" );
        asset.state = QStringLiteral( "Ready" );
        asset.displayName = QStringLiteral( "smart-%1" ).arg( i );
        asset.sensor = QStringLiteral( "MS" );
        REQUIRE( fx.service.store().upsertAsset( asset ).operator bool() );
    }

    SmartPredicate unknownField;
    unknownField.field = QStringLiteral( "format" );
    unknownField.op = QStringLiteral( "eq" );
    unknownField.value = QStringLiteral( "tif" );
    const SmartCollectionId unknownId =
        fx.service.createSmartCollection( QStringLiteral( "unknown-field" ), { unknownField } );
    REQUIRE( !unknownId.isNull() );
    // Pre-fix the predicate was silently dropped and the whole library came
    // back as the "match".
    CHECK( fx.service.evaluateSmartCollection( unknownId.toString() ).total == 0 );

    SmartPredicate unsupportedOp;
    unsupportedOp.field = QStringLiteral( "sensor" );
    unsupportedOp.op = QStringLiteral( "contains" );
    unsupportedOp.value = QStringLiteral( "M" );
    const SmartCollectionId opId =
        fx.service.createSmartCollection( QStringLiteral( "unsupported-op" ), { unsupportedOp } );
    REQUIRE( !opId.isNull() );
    CHECK( fx.service.evaluateSmartCollection( opId.toString() ).total == 0 );

    SmartPredicate expressible;
    expressible.field = QStringLiteral( "kind" );
    expressible.op = QStringLiteral( "eq" );
    expressible.value = QStringLiteral( "raster" );
    const SmartCollectionId goodId =
        fx.service.createSmartCollection( QStringLiteral( "expressible" ), { expressible } );
    REQUIRE( !goodId.isNull() );
    CHECK( fx.service.evaluateSmartCollection( goodId.toString() ).total == 3 );
}

TEST_CASE( "SnapshotService snapshots project metadata and prunes old copies", "[workspace][snapshot]" )
{
    Fixture fx;
    QTemporaryDir dir;
    const QString projectFile = dir.filePath( QStringLiteral( "snap.qgs" ) );
    REQUIRE( QFile( projectFile ).open( QIODevice::WriteOnly ) );  // placeholder file
    const QString snapshotDir = dir.filePath( QStringLiteral( "snapshots" ) );

    for ( int i = 0; i < 3; ++i )
    {
        const SnapshotReport report = fx.snapshots.createSnapshot( projectFile, snapshotDir, 2 );
        INFO( report.error.toStdString() );
        REQUIRE( report.ok );
    }
    const int snapshotCount =
        QDir( snapshotDir ).entryList( QStringList{ QStringLiteral( "snap-*.snapshot" ) }, QDir::Dirs ).size();
    REQUIRE( snapshotCount == 2 );
}

TEST_CASE( "Snapshot preserves governed writes that live only in the WAL", "[workspace][snapshot][wal][issue751]" )
{
    Fixture fx;
    QTemporaryDir dir;
    const QString projectFile = dir.filePath( QStringLiteral( "wal.qgs" ) );
    REQUIRE( QFile( projectFile ).open( QIODevice::WriteOnly ) );
    const QString snapshotDir = dir.filePath( QStringLiteral( "snapshots" ) );

    // Governed writes with synchronous=NORMAL may sit only in the WAL at
    // snapshot time; the checkpoint must fold them into the DB copy.
    GovernedAsset tagged;
    tagged.assetId = QStringLiteral( "wal-asset-1" );
    tagged.canonicalSource = QStringLiteral( "/data/wal-asset-1.tif" );
    tagged.kind = QStringLiteral( "raster" );
    REQUIRE( fx.service.store().upsertAsset( tagged ).operator bool() );
    REQUIRE( fx.service.setAssetTags( QStringLiteral( "wal-asset-1" ),
                                      QStringList{ QStringLiteral( "wal-tag" ) } ) );

    const SnapshotReport report = fx.snapshots.createSnapshot( projectFile, snapshotDir, 2 );
    INFO( report.error.toStdString() );
    REQUIRE( report.ok );

    // Restore simulation: open the SNAPSHOT's DB copy (without sidecars, per
    // the restore contract) and verify every governed write is present.
    const QString snapshotDb = QDir( report.snapshotPath ).filePath( QStringLiteral( "gov.db" ) );
    REQUIRE( QFileInfo::exists( snapshotDb ) );
    WorkspaceService restored;
    REQUIRE( restored.openStore( snapshotDb ) );
    REQUIRE( restored.store().assetById( QStringLiteral( "wal-asset-1" ) ).has_value() );
    REQUIRE( restored.store().tagsOf( QStringLiteral( "asset" ), QStringLiteral( "wal-asset-1" ) )
                 .contains( QStringLiteral( "wal-tag" ) ) );
    restored.closeStore();
}

TEST_CASE( "Snapshot under a concurrent writer stays openable and consistent",
           "[workspace][snapshot][wal][concurrency]" )
{
    Fixture fx;
    QTemporaryDir dir;
    const QString projectFile = dir.filePath( QStringLiteral( "conc.qgs" ) );
    REQUIRE( QFile( projectFile ).open( QIODevice::WriteOnly ) );
    const QString snapshotDir = dir.filePath( QStringLiteral( "snapshots" ) );

    // A writer committing governed rows while the snapshot runs; the
    // checkpoint + copy must never produce a structurally broken DB.
    std::atomic<bool> stopWriter{ false };
    qint64 writerErrors = 0;
    std::thread writer( [&] {
        qint64 i = 0;
        while ( !stopWriter.load() )
        {
            GovernedAsset row;
            row.assetId = QStringLiteral( "writer-%1" ).arg( ++i );
            row.canonicalSource = QStringLiteral( "/data/%1.tif" ).arg( i );
            row.kind = QStringLiteral( "raster" );
            // The store is mutex-guarded; contention failures are counted,
            // never fatal (busy_timeout retries first).
            if ( !fx.service.store().upsertAsset( row ).operator bool() )
                ++writerErrors;
            QThread::msleep( 1 );
        }
    } );

    SnapshotReport report;
    for ( int i = 0; i < 4 && report.error.isEmpty(); ++i )
        report = fx.snapshots.createSnapshot( projectFile, snapshotDir, 4 );
    stopWriter.store( true );
    writer.join();

    INFO( report.error.toStdString() );
    if ( report.ok )
    {
        const QString snapshotDb = QDir( report.snapshotPath ).filePath( QStringLiteral( "gov.db" ) );
        WorkspaceService restored;
        REQUIRE( restored.openStore( snapshotDb ) );
        const GovernanceDiagnostic integrity = restored.store().integrityCheck();
        INFO( integrity.message.toStdString() );
        REQUIRE( integrity.severity != DiagnosticSeverity::Error );
        restored.closeStore();
    }
    else
    {
        // Fail-conservative refusal is acceptable under a hot writer, but the
        // reason must name the checkpoint, never a silent torn copy.
        REQUIRE( report.error.contains( QLatin1String( "checkpoint" ) ) );
    }
}

TEST_CASE( "CleanupService protects referenced rows and removes orphans only", "[workspace][cleanup]" )
{
    Fixture fx;
    // Orphan row: canonical source missing, no lineage, no results.
    GovernedAsset orphan;
    orphan.assetId = QStringLiteral( "orphan-1" );
    orphan.canonicalSource = QStringLiteral( "/definitely/not/there.tif" );
    orphan.kind = QStringLiteral( "raster" );
    REQUIRE( fx.service.store().upsertAsset( orphan ).operator bool() );

    CleanupReport plan = fx.cleanup.plan();
    REQUIRE( plan.candidates.size() == 1 );
    REQUIRE( plan.candidates.first().code == QLatin1String( "cleanup.orphan_row" ) );
    REQUIRE( plan.execute( fx.service ) == 1 );
    REQUIRE_FALSE( fx.service.store().assetById( QStringLiteral( "orphan-1" ) ).has_value() );
}

TEST_CASE( "CleanupService re-checks the payload before dropping a planned orphan "
           "[F-S-data-05-03]",
           "[workspace][cleanup]" )
{
    Fixture fx;
    QTemporaryDir dir;
    const QString restored = dir.filePath( QStringLiteral( "restored.tif" ) );

    GovernedAsset row;
    row.assetId = QStringLiteral( "restored-1" );
    row.canonicalSource = restored;
    row.kind = QStringLiteral( "raster" );
    row.state = QStringLiteral( "Ready" );
    row.displayName = QStringLiteral( "restored" );
    REQUIRE( fx.service.store().upsertAsset( row ).operator bool() );

    CleanupReport plan = fx.cleanup.plan();
    REQUIRE( plan.candidates.size() == 1 );
    REQUIRE( plan.candidates.first().code == QLatin1String( "cleanup.orphan_row" ) );

    // The source comes back between plan() and execute(): the planned row is
    // no longer an orphan and must survive (plan/execute equivalence).
    {
        QFile file( restored );
        REQUIRE( file.open( QIODevice::WriteOnly ) );
        file.write( "restored" );
    }
    CHECK( plan.execute( fx.service ) == 0 );
    CHECK( fx.service.store().assetById( QStringLiteral( "restored-1" ) ).has_value() );
}

TEST_CASE( "WorkspaceValidator fails honest when no fingerprint baseline exists "
           "[F-S-data-05-06]",
           "[workspace][validator]" )
{
    Fixture fx;
    const QString raster = makeRaster( QStringLiteral( "validate-nobase.tif" ), true, 7.0f );
    REQUIRE( !registerFile( fx.manager, raster ).assetId.isNull() );
    fx.service.mirrorAllAssets();

    ValidationOptions options;
    options.verifyFingerprints = true;
    const ValidationReport report = fx.validator.validateProject( options );

    bool sawUnavailable = false;
    for ( const GovernanceDiagnostic &diagnostic : report.diagnostics )
        sawUnavailable |= diagnostic.code == QLatin1String( "asset.fingerprint_unavailable" );
    REQUIRE( sawUnavailable );
}

TEST_CASE( "CleanupService never plans remote locators as orphan rows [F-S-data-05-04]",
           "[workspace][cleanup]" )
{
    Fixture fx;
    // importRemote registers s3/gs/az locators that QFileInfo cannot stat;
    // treating them as vanished local files deleted live catalog rows.
    for ( const QString &locator : { QStringLiteral( "s3://bucket/img.tif" ),
                                     QStringLiteral( "gs://bucket/img.tif" ),
                                     QStringLiteral( "az://container/img.tif" ) } )
    {
        GovernedAsset remote;
        remote.assetId = sicnu::data::AssetId::generate().toString();
        remote.canonicalSource = locator;
        remote.kind = QStringLiteral( "raster" );
        remote.state = QStringLiteral( "Ready" );
        remote.displayName = locator;
        REQUIRE( fx.service.store().upsertAsset( remote ).operator bool() );
    }

    const CleanupReport plan = fx.cleanup.plan();
    CHECK( plan.candidates.isEmpty() );
}

TEST_CASE( "Workspace transactions undo and redo governance mutations", "[workspace][transactions]" )
{
    Fixture fx;
    // Tag mutation round-trip.
    REQUIRE( fx.transactions.execute( std::make_unique<SetTagsCommand>(
        QStringLiteral( "asset" ), QStringLiteral( "t-1" ),
        QStringList{ QStringLiteral( "alpha" ) }, QStringLiteral( "test" ) ) ) );
    REQUIRE( fx.service.store().tagsOf( QStringLiteral( "asset" ), QStringLiteral( "t-1" ) )
                 .contains( QStringLiteral( "alpha" ) ) );
    REQUIRE( fx.transactions.undo() );
    REQUIRE( fx.service.store().tagsOf( QStringLiteral( "asset" ), QStringLiteral( "t-1" ) ).isEmpty() );
    REQUIRE( fx.transactions.redo() );
    REQUIRE( fx.service.store().tagsOf( QStringLiteral( "asset" ), QStringLiteral( "t-1" ) )
                 .contains( QStringLiteral( "alpha" ) ) );

    // Dataset membership removal (never deletes the asset itself).
    const DatasetId datasetId = fx.service.createDataset( QStringLiteral( "undo-ds" ), DatasetKind::Group,
                                                          QStringList{ QStringLiteral( "m-1" ) } );
    REQUIRE( !datasetId.isNull() );
    REQUIRE( fx.transactions.execute(
        std::make_unique<RemoveDatasetMemberCommand>( datasetId.toString(), QStringLiteral( "m-1" ),
                                                      QStringLiteral( "test" ) ) ) );
    REQUIRE( fx.service.dataset( datasetId.toString() )->memberAssetIds.isEmpty() );
    REQUIRE( fx.transactions.undo() );
    REQUIRE( fx.service.dataset( datasetId.toString() )->memberAssetIds
                 .contains( QStringLiteral( "m-1" ) ) );
}

TEST_CASE( "DataManager advances the asset revision on out-of-band content change",
           "[workspace][external_change][issue749]" )
{
    testApp();
    DataManager manager;
    const QString path = makeRaster( QStringLiteral( "external_change_%1.tif" )
                                         .arg( QCoreApplication::applicationPid() ) );
    const auto registered = registerFile( manager, path );
    REQUIRE( !registered.assetId.isNull() );
    const quint64 revisionBefore = manager.asset( registered.assetId )->revision().value();

    // Out-of-band rewrite by an external tool (any content change).
    {
        QFile file( path );
        REQUIRE( file.open( QIODevice::WriteOnly | QIODevice::Truncate ) );
        file.write( "externally replaced bytes" );
        file.close();
    }

    // The bounded watcher fires on the manager's thread: spin the event loop
    // until the revision advances (bounded wait, never a fixed sleep).
    const auto deadline = QDateTime::currentMSecsSinceEpoch() + 10000;
    while ( manager.asset( registered.assetId )->revision().value() == revisionBefore
            && QDateTime::currentMSecsSinceEpoch() < deadline )
    {
        QEventLoop spin;
        QTimer::singleShot( 50, &spin, &QEventLoop::quit );
        spin.exec();
    }
    REQUIRE( manager.asset( registered.assetId )->revision().value() > revisionBefore );
}

TEST_CASE( "ImportCenter cancel stops registration at a batch boundary",
           "[workspace][import][cancel][issue753]" )
{
    Fixture fx;
    QTemporaryDir dir;
    QDir( dir.path() ).mkpath( QStringLiteral( "tree" ) );
    const QString raster = makeRaster( QStringLiteral( "imp-cancel-src.tif" ) );
    constexpr int kFiles = 40;
    for ( int i = 0; i < kFiles; ++i )
        REQUIRE( QFile::copy( raster,
                              QDir( dir.filePath( QStringLiteral( "tree" ) ) )
                                  .filePath( QStringLiteral( "f%1.tif" ).arg( i ) ) ) );

    ImportScanOptions options;
    options.root = dir.path();
    options.registrationBatch = 1; // small chunks: cancel lands mid-registration

    ImportScanReport report;
    QEventLoop loop;
    QObject::connect( &fx.importer, &ImportCenter::finished, &loop,
                      [ & ]( const sicnu::workspace::ImportScanReport &r ) {
                          report = r;
                          loop.quit();
                      } );
    QTimer::singleShot( 30000, &loop, &QEventLoop::quit );
    REQUIRE( fx.importer.startScan( options ) );
    // Cancel as soon as the event loop starts processing: the scan must stop
    // at the next batch boundary with a truthful partial tally (issue #753),
    // not register the whole set behind a cancelled=true label.
    QTimer::singleShot( 0, &fx.importer, [ & ] { fx.importer.cancel(); } );
    loop.exec();

    REQUIRE( report.cancelled );
    REQUIRE( report.registered < kFiles );
}

TEST_CASE( "#1153: destroying ImportCenter mid-scan cannot deadlock the owner thread",
           "[workspace][import][cancel][issue1153]" )
{
    // The pre-fix worker hopped registration batches onto the owner with a
    // BlockingQueuedConnection; an owner that never pumps (panel teardown /
    // app exit) wedged the worker on the metacall semaphore and
    // ~QThreadPool's unbounded wait made the hang permanent. Regression: an
    // owner thread that starts a scan and is destroyed WITHOUT ever pumping
    // must complete its destruction under a deadline (the worker observes
    // cancel() inside the latch wait).
    // The application must be born on the main thread: run on its own (ctest
    // runs one case per process) the Fixture below would otherwise create the
    // function-static QCoreApplication on the async worker, and exit() then
    // destroys it after that thread is gone (SEGFAULT in ~QCoreApplication).
    testApp();
    std::future<bool> teardown = std::async( std::launch::async, [] {
        Fixture fx;
        QTemporaryDir dir;
        QDir( dir.path() ).mkpath( QStringLiteral( "tree" ) );
        const QString raster = makeRaster( QStringLiteral( "imp-deadlock-src.tif" ) );
        constexpr int kFiles = 8;
        for ( int i = 0; i < kFiles; ++i )
            QFile::copy( raster, QDir( dir.filePath( QStringLiteral( "tree" ) ) )
                                     .filePath( QStringLiteral( "f%1.tif" ).arg( i ) ) );

        ImportScanOptions options;
        options.root = dir.path();
        options.registrationBatch = 1;
        // Start the scan and destroy the center (Fixture dtor) without ever
        // running an event loop on this thread — the registration hops are
        // posted but undeliverable, the exact teardown window.
        fx.importer.startScan( options );
        QThread::msleep( 20 ); // let the worker reach its first latch wait
        return true; // Fixture (and its ImportCenter) destructs here
    } );

    // Pre-fix behaviour never satisfied this deadline (30 s pool wait, then
    // the unbounded ~QThreadPool wait). 10 s is generous for the fixed path
    // (milliseconds).
    REQUIRE( teardown.wait_for( std::chrono::seconds( 10 ) ) == std::future_status::ready );
    REQUIRE( teardown.get() );
}

TEST_CASE( "Run mirror records truthful states and preserves run documents (#754)",
           "[workspace][runs][issue754]" )
{
    Fixture fx;

    // The workflow-runtime observer records the run while it is Running.
    RunRecord running;
    running.id = QStringLiteral( "run-42" );
    running.workflowId = QStringLiteral( "cache_e2e" );
    running.state = QStringLiteral( "Running" );
    running.startedMs = 1234567;
    running.definition = QJsonObject{ { QLatin1String( "steps" ), 2 } };
    running.header.tags = QStringList{ QStringLiteral( "nightly" ) };
    fx.service.recordRun( running );

    // Terminal transition: real state, no start stamp — the merge must keep
    // the recorded startedMs, the definition and the tags, and store the
    // truthful terminal state.
    RunRecord finished;
    finished.id = QStringLiteral( "run-42" );
    finished.state = QStringLiteral( "Failed" );
    finished.finishedMs = 1239999;
    fx.service.recordRun( finished );

    const RunRecord stored = fx.service.run( QStringLiteral( "run-42" ) ).value();
    REQUIRE( stored.state == QLatin1String( "Failed" ) );
    REQUIRE( stored.startedMs == 1234567 );
    REQUIRE( stored.finishedMs == 1239999 );
    REQUIRE( stored.definition == QJsonObject{ { QLatin1String( "steps" ), 2 } } );
    REQUIRE( stored.header.tags.contains( QLatin1String( "nightly" ) ) );

    // A brand-new anchor (mirror path) starts Unknown, never fabricated
    // Completed.
    RunRecord anchor;
    anchor.id = QStringLiteral( "run-43" );
    anchor.state = QStringLiteral( "Unknown" );
    fx.service.recordRun( anchor );
    REQUIRE( fx.service.run( QStringLiteral( "run-43" ) )->state == QLatin1String( "Unknown" ) );

    // A result anchored only by a FAILED run is an orphan (its partial
    // output was not an intentional product). The results table anchors via
    // producer JSON's runId.
    ResultRecord partial;
    partial.id = ResultId::generate();
    partial.semanticType = ResultSemanticType::Classification;
    partial.header.name = QStringLiteral( "partial" );
    partial.producer = QJsonObject{ { QLatin1String( "operator" ), QStringLiteral( "rs:test" ) },
                                    { QLatin1String( "runId" ), QLatin1String( "run-42" ) } };
    REQUIRE( fx.service.store().upsertResult( partial ).operator bool() );
    const QVector<ResultRecord> orphans = fx.service.orphanResults();
    const bool failedRunResultIsOrphan =
        std::any_of( orphans.cbegin(), orphans.cend(),
                     [ & ]( const ResultRecord &r ) { return r.id == partial.id; } );
    REQUIRE( failedRunResultIsOrphan );

    // The same result under a Completed run is NOT an orphan.
    RunRecord done;
    done.id = QStringLiteral( "run-44" );
    done.state = QStringLiteral( "Completed" );
    fx.service.recordRun( done );
    ResultRecord intentional;
    intentional.id = ResultId::generate();
    intentional.header.name = QStringLiteral( "intentional" );
    intentional.producer = QJsonObject{ { QLatin1String( "runId" ), QLatin1String( "run-44" ) } };
    REQUIRE( fx.service.store().upsertResult( intentional ).operator bool() );
    const QVector<ResultRecord> orphansAfter = fx.service.orphanResults();
    REQUIRE( std::none_of( orphansAfter.cbegin(), orphansAfter.cend(),
                           [ & ]( const ResultRecord &r ) { return r.id == intentional.id; } ) );
}

// R20-02: a snapshot whose governance-DB copy fails must not report ok —
// the restore side would see a project file with no governance state.
TEST_CASE( "Snapshot reports failure and cleans up when the governance DB copy fails",
           "[workspace][snapshot][dbcopy]" )
{
    Fixture fx;
    QTemporaryDir dir;
    const QString projectFile = dir.filePath( QStringLiteral( "snap.qgs" ) );
    REQUIRE( QFile( projectFile ).open( QIODevice::WriteOnly ) );
    const QString snapshotDir = dir.filePath( QStringLiteral( "snapshots" ) );

    // Governed write so the store carries state worth snapshotting.
    GovernedAsset tagged;
    tagged.assetId = QStringLiteral( "snap-dbcopy-1" );
    tagged.canonicalSource = QStringLiteral( "/data/snap-dbcopy-1.tif" );
    tagged.kind = QStringLiteral( "raster" );
    REQUIRE( fx.service.store().upsertAsset( tagged ).operator bool() );

    // Make the DB file uncopyable for ANY user (root included): move the
    // real file aside and put a directory on its path. The open SQLite
    // handle keeps serving the moved inode, so the checkpoint succeeds and
    // createSnapshot reaches the copy step — which cannot read a directory.
    const QString dbPath = fx.service.store().storePath();
    const QString dbMoved = dbPath + QStringLiteral( ".real" );
    REQUIRE( QFile::rename( dbPath, dbMoved ) );
    REQUIRE( QDir().mkdir( dbPath ) );

    const SnapshotReport report = fx.snapshots.createSnapshot( projectFile, snapshotDir, 2 );

    // RED on master: report.ok stays true and the "snapshot" holds nothing
    // but the project file — a restore would silently lose all governance.
    CHECK_FALSE( report.ok );
    // "DB copy failed" pins the copy branch specifically (the checkpoint
    // refusal path above carries a different message).
    CHECK( report.error.contains( QStringLiteral( "DB copy failed" ) ) );
    CHECK( QDir( snapshotDir )
               .entryList( QStringList{ QStringLiteral( "snap-*.snapshot" ) }, QDir::Dirs )
               .isEmpty() );

    // Restore the store layout for fixture teardown.
    REQUIRE( QDir().rmdir( dbPath ) );
    REQUIRE( QFile::rename( dbMoved, dbPath ) );
}


TEST_CASE( "a failed document restore keeps the previous governed rows",
           "[workspace][ui3-01-f02]" )
{
    Fixture fx;
    const DatasetId kept = fx.service.createDataset( QStringLiteral( "keep-me" ), DatasetKind::Training );
    REQUIRE( !kept.isNull() );

    QJsonObject document = fx.service.toProjectJson();
    QJsonArray datasets;
    QJsonObject replacement;
    replacement.insert( QStringLiteral( "id" ), DatasetId::generate().toString() );
    replacement.insert( QStringLiteral( "kind" ), datasetKindToString( DatasetKind::Training ) );
    replacement.insert( QStringLiteral( "name" ), QStringLiteral( "replacement" ) );
    replacement.insert( QStringLiteral( "revision" ), 1 );
    datasets.append( replacement );
    document.insert( QStringLiteral( "datasets" ), datasets );

    // The outer restore commit is the only governance_store.commit during
    // fromProjectJson; joined upserts release savepoints instead. Failing
    // that commit must put the cleared rows back.
    const sicnu::runtime::observability::fault::ArmedFault fault( {
        "governance_store.commit",
        sicnu::runtime::observability::fault::Mode::NextN,
        1,
        {},
    } );
    const QVector<Diagnostic> diagnostics = fx.service.fromProjectJson( document );
    bool rolledBack = false;
    for ( const Diagnostic &diagnostic : diagnostics )
        rolledBack |= diagnostic.code == QLatin1String( "workspace.restore_failed" );
    REQUIRE( rolledBack );

    const QVector<DatasetRecord> rows = fx.service.datasets();
    REQUIRE( rows.size() == 1 );
    CHECK( rows[0].id == kept );
    CHECK( rows[0].header.name == QLatin1String( "keep-me" ) );
}

TEST_CASE( "Project round trip preserves epoch milliseconds and large artifact sizes", "[workspace][p1]" )
{
    Fixture source;
    RunRecord run;
    run.id = "epoch-run";
    run.startedMs = 1794412800123LL;
    run.finishedMs = 1794412860456LL;
    REQUIRE( source.service.store().upsertRun( run ).operator bool() );
    ResultRecord result;
    result.id = ResultId::generate();
    ResultArtifact artifact;
    artifact.path = "large.tif";
    artifact.sizeBytes = 5LL * 1024 * 1024 * 1024;
    result.artifacts.append( artifact );
    REQUIRE( source.service.store().upsertResult( result ).operator bool() );
    const QJsonObject wire = source.service.toProjectJson();
    Fixture restored;
    restored.service.fromProjectJson( wire );
    const auto loadedRun = restored.service.run( run.id );
    REQUIRE( loadedRun.has_value() );
    CHECK( loadedRun->startedMs == run.startedMs );
    CHECK( loadedRun->finishedMs == run.finishedMs );
    const auto loadedResult = restored.service.result( result.id.toString() );
    REQUIRE( loadedResult.has_value() );
    REQUIRE( loadedResult->artifacts.size() == 1 );
    CHECK( loadedResult->artifacts[0].sizeBytes == artifact.sizeBytes );
}

TEST_CASE( "ImportCenter cancellation within a batch reports exact counts and a clean restart", "[workspace][import][issue-1882]" )
{
    Fixture fx;
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const QString raster = makeRaster( QStringLiteral( "imp-batch-cancel-src.tif" ) );
    constexpr int count = 8;
    for ( int i = 0; i < count; ++i )
        REQUIRE( QFile::copy( raster, dir.filePath( QStringLiteral( "file%1.tif" ).arg( i ) ) ) );
    ImportScanOptions options;
    options.root = dir.path();
    options.registrationBatch = count;

    int actualRegistrations = 0;
    const auto cancelConnection = QObject::connect( &fx.manager, &DataManager::assetAdded, &fx.importer, [&] {
        ++actualRegistrations;
        // Cancel while the owner is still inside a registration chunk.
        if ( actualRegistrations == 1 )
            fx.importer.cancel();
    } );
    const auto scan = [&] {
        ImportScanReport report;
        bool finished = false;
        QEventLoop loop;
        const auto connection = QObject::connect( &fx.importer, &ImportCenter::finished, &loop,
            [&]( const ImportScanReport &result ) {
                report = result;
                finished = true;
                loop.quit();
            } );
        QTimer::singleShot( 5000, &loop, &QEventLoop::quit );
        REQUIRE( fx.importer.startScan( options ) );
        loop.exec();
        QObject::disconnect( connection );
        REQUIRE( finished );
        CHECK_FALSE( fx.importer.isRunning() );
        return report;
    };
    const auto cancelled = scan();
    CHECK( cancelled.cancelled );
    CHECK( actualRegistrations == 1 );
    CHECK( cancelled.registered == actualRegistrations );
    CHECK( cancelled.failed == 0 );
    QObject::disconnect( cancelConnection );

    options.registrationBatch = 2; // aggregate several independent result chunks
    const auto resumed = scan();
    CHECK_FALSE( resumed.cancelled );
    CHECK( resumed.registered == count - 1 );
    CHECK( resumed.duplicates == 1 );
    CHECK( resumed.failed == 0 );
}

TEST_CASE( "Mirror accounting excludes rejected writes and records durable failure evidence", "[workspace][mirror-failure]" )
{
    Fixture fixture;
    const auto registered = registerFile( fixture.manager, makeRaster( QStringLiteral( "mirror-rejection.tif" ) ) );
    REQUIRE_FALSE( registered.assetId.isNull() );
    sqlite3 *raw = nullptr;
    const QByteArray path = fixture.service.store().meta( QStringLiteral( "db_path" ) ).toUtf8();
    REQUIRE( sqlite3_open( path.constData(), &raw ) == SQLITE_OK );
    std::unique_ptr<sqlite3, decltype( &sqlite3_close )> connection( raw, &sqlite3_close );
    REQUIRE( sqlite3_exec( raw,
        "CREATE TRIGGER reject_mirror BEFORE INSERT ON assets BEGIN SELECT RAISE(ABORT, 'forced mirror failure'); END",
        nullptr, nullptr, nullptr ) == SQLITE_OK );
    CHECK( fixture.service.mirrorAllAssets() == 0 );
    const auto audit = fixture.service.store().auditTail();
    const auto failure = std::find_if( audit.begin(), audit.end(), []( const auto &entry ) {
        return entry.action == QLatin1String( "workspace.mirror_failed" );
    } );
    REQUIRE( failure != audit.end() );
    CHECK( failure->detail.value( QStringLiteral( "prepared" ) ).toInt() == 1 );
    CHECK( failure->detail.value( QStringLiteral( "mirrored" ) ).toInt() == 0 );
    CHECK( failure->detail.value( QStringLiteral( "failedAssetBatches" ) ).toInt() == 1 );
    REQUIRE( sqlite3_exec( raw, "DROP TRIGGER reject_mirror", nullptr, nullptr, nullptr ) == SQLITE_OK );
    CHECK( fixture.service.mirrorAllAssets() == 1 );
}
