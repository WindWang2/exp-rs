// tests/test_asset_export_background.cpp — asset:export split execution
// (background-export track): the copilot export runs as main-thread snapshot
// → worker packaging (into a tool-owned staging destination) → main-thread
// commit. The envelope and error codes stay field-for-field identical to the
// inline path; cancellation leaves the destination untouched with no staging
// residue; the GUI thread stays responsive while the worker packages.
#include <catch2/catch_test_macros.hpp>

#include <json/json.h>

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QThread>
#include <QTimer>
#include <QTemporaryDir>
#include <QtConcurrent/QtConcurrent>

#include <gdal.h>
#include <gdal_priv.h>

#include <atomic>
#include <memory>
#include <sstream>
#include <vector>

#include "agent/spatial_tools/governance_tools.h"
#include "agent/spatial_tools/spatial_tool.h"
#include "agent/workspace_state.h"
#include "data/data_manager.h"
#include "data/derivation_record.h"
#include "data/governance/governance_types.h"
#include "data/governance/workspace_service.h"
#include "processing/framework/output_committer.h"
#include "processing/framework/output_export.h"
#include "support/qsettings_redirect.h"

using sicnu::data::AssetId;
using sicnu::data::AssetKind;
using sicnu::data::DataManager;
using sicnu::data::DerivationRecord;
using sicnu::AlgorithmOutputRequest;
using sicnu::OutputCommitter;

using sicnu::agent::AgentServices;
using sicnu::agent::spatial_tools::AssetExportOutcome;
using sicnu::agent::spatial_tools::commitAssetExportStage;
using sicnu::agent::spatial_tools::prepareAssetExportStage;
using sicnu::agent::spatial_tools::runAssetExportStage;
using sicnu::agent::spatial_tools::SpatialToolResult;

namespace
{

exprs_test::QSettingsUserRootRedirect settingsRedirect;

Json::Value parseInput( const QString &json )
{
    Json::Value parsed;
    Json::CharReaderBuilder builder;
    std::string errors;
    std::istringstream stream( json.toStdString() );
    Json::parseFromStream( builder, stream, &parsed, &errors );
    return parsed;
}

/// Small GeoTIFF (the production OutputCommitter validates structurally
/// through GDAL — same recipe as test_asset_output_tools).
QString syntheticSample( const QString &path )
{
    GDALAllRegister();
    GDALDriverH driver = GDALGetDriverByName( "GTiff" );
    REQUIRE( driver != nullptr );
    constexpr int W = 16, H = 16;
    GDALDatasetH ds = GDALCreate( driver, path.toUtf8().constData(), W, H, 1, GDT_Float32, nullptr );
    REQUIRE( ds != nullptr );
    double gt[6] = { 0.0, 1.0, 0.0, static_cast<double>( H ), 0.0, -1.0 };
    GDALSetGeoTransform( ds, gt );
    std::vector<float> line( W, 1.0f );
    GDALRasterBandH band = GDALGetRasterBand( ds, 1 );
    for ( int row = 0; row < H; ++row )
        GDALRasterIO( band, GF_Write, 0, row, W, 1, line.data(), W, 1, GDT_Float32, 0, 0 );
    GDALClose( ds );
    return path;
}

/// Large uniform GeoTIFF: heavy enough (copied + sha256-hashed by the export
/// kernel) that the packaging keeps running while the GUI thread pumps its
/// event loop.
QString syntheticLargeSample( const QString &path, int side )
{
    GDALAllRegister();
    GDALDriverH driver = GDALGetDriverByName( "GTiff" );
    REQUIRE( driver != nullptr );
    GDALDatasetH ds = GDALCreate( driver, path.toUtf8().constData(), side, side, 1, GDT_Float32, nullptr );
    REQUIRE( ds != nullptr );
    double gt[6] = { 0.0, 1.0, 0.0, static_cast<double>( side ), 0.0, -1.0 };
    GDALSetGeoTransform( ds, gt );
    std::vector<float> line( side, 1.0f );
    GDALRasterBandH band = GDALGetRasterBand( ds, 1 );
    for ( int row = 0; row < side; ++row )
        GDALRasterIO( band, GF_Write, 0, row, side, 1, line.data(), side, 1, GDT_Float32, 0, 0 );
    GDALClose( ds );
    return path;
}

/// Writes a plain MB-sized payload file (race fixture occupancy).
QString writePayload( const QString &path, int megabytes )
{
    QFile file( path );
    REQUIRE( file.open( QIODevice::WriteOnly | QIODevice::Truncate ) );
    const QByteArray chunk( 1024 * 1024, 'A' );
    for ( int i = 0; i < megabytes; ++i )
        REQUIRE( file.write( chunk ) == chunk.size() );
    file.close();
    return path;
}

/// Commits one real output through the production OutputCommitter so the
/// governance mirror and provenance are the authoritative shape.
AssetId commitOutput( QTemporaryDir &dir, OutputCommitter &committer, DataManager &manager,
                      const QString &stableName, const QString &taskReference,
                      const QString &sourceSample )
{
    AlgorithmOutputRequest request;
    request.kind = AssetKind::Raster;
    const QString tempPath = dir.filePath( stableName + QStringLiteral( ".scratch.tif" ) );
    REQUIRE( QFile::copy( sourceSample, tempPath ) );
    request.tempPath = tempPath;
    request.stablePath = dir.filePath( stableName );
    request.autoLoad = false;

    DerivationRecord derivation;
    derivation.algorithmId = QStringLiteral( "sicnu:fixture" );
    derivation.algorithmVersion = QStringLiteral( "1.0.0" );
    derivation.outputAssetId = AssetId();
    derivation.taskReference = taskReference;
    request.derivation = derivation;

    const sicnu::CommitResult result = committer.commit( request );
    REQUIRE( result );
    REQUIRE( manager.provenance( result.value() ).has_value() );
    return result.value();
}

/// Common environment: seeded governed store + services pointing at it.
struct ExportEnv
{
    QTemporaryDir dir;
    QTemporaryDir outside;
    DataManager manager;
    OutputCommitter committer{ &manager };
    sicnu::workspace::WorkspaceService workspace;
    AssetId asset;

    ExportEnv()
    {
        REQUIRE( dir.isValid() );
        REQUIRE( outside.isValid() );
        const QString sample = syntheticSample( dir.filePath( QStringLiteral( "sample_src.tif" ) ) );
        asset = commitOutput( dir, committer, manager, QStringLiteral( "payload_a.tif" ),
                              QStringLiteral( "task-4401" ), sample );
        REQUIRE( workspace.openStore( dir.filePath( QStringLiteral( "gov.db" ) ) ) );
        workspace.bindDataManager( &manager );
        REQUIRE( workspace.mirrorAllAssets() >= 1 );
        auto &services = sicnu::agent::AgentServices::instance();
        services.setDataManager( &manager );
        services.setWorkspaceService( &workspace );
    }
    ~ExportEnv()
    {
        auto &services = sicnu::agent::AgentServices::instance();
        services.setDataManager( nullptr );
        services.setWorkspaceService( nullptr );
    }
};

/// The two QtConcurrent worker cases deliver their outcome through queued
/// QFutureWatcher signals — a QCoreApplication must exist for the event
/// loop to pump them (one app per process, the suite-wide pattern).
void ensureApp()
{
    if ( QCoreApplication::instance() )
        return;
    static int argc = 1;
    static char appName[] = "test_asset_export_background";
    static char *argv[] = { appName, nullptr };
    static QCoreApplication app( argc, argv );
}

int stagingResidue( const QDir &parent )
{
    return parent.entryList( QStringList { QStringLiteral( ".exp-rs-copilot-*" ) },
                             QDir::Dirs | QDir::Files )
        .size();
}
} // namespace

TEST_CASE( "asset:export split: refusal envelopes are produced by the snapshot stage",
           "[ui3][asset_export_bg]" )
{
    ExportEnv env;
    const QString dest = env.outside.filePath( QStringLiteral( "delivery" ) );

    SECTION( "missing selection stays INVALID_PARAMETER with nothing created" )
    {
        SpatialToolResult inlineResult;
        const auto stage = prepareAssetExportStage(
          parseInput( QStringLiteral( "{\"destPath\":\"%1\"}" ).arg( dest ) ), &inlineResult );
        REQUIRE_FALSE( stage.has_value() );
        REQUIRE( inlineResult.errorCode == "INVALID_PARAMETER" );
        REQUIRE( !QDir( dest ).exists() );
    }

    SECTION( "unknown assetIds stay NOT_FOUND" )
    {
        SpatialToolResult inlineResult;
        const auto stage = prepareAssetExportStage(
          parseInput( QStringLiteral( "{\"destPath\":\"%1\",\"assetIds\":[\"nope\"]}" ).arg( dest ) ),
          &inlineResult );
        REQUIRE_FALSE( stage.has_value() );
        REQUIRE( inlineResult.errorCode == "NOT_FOUND" );
    }

    SECTION( "a destination overlapping the governed tree stays EXPORT_DEST_INVALID" )
    {
        SpatialToolResult inlineResult;
        const auto stage = prepareAssetExportStage(
          parseInput( QStringLiteral( "{\"destPath\":\"%1\",\"executionId\":\"task-4401\"}" )
                        .arg( env.dir.filePath( QStringLiteral( "inside" ) ) ) ),
          &inlineResult );
        REQUIRE_FALSE( stage.has_value() );
        REQUIRE( inlineResult.errorCode == "EXPORT_DEST_INVALID" );
    }

    SECTION( "a pre-existing destination refuses with the kernel envelope" )
    {
        REQUIRE( QDir( dest ).mkpath( "." ) );
        SpatialToolResult inlineResult;
        const auto stage = prepareAssetExportStage(
          parseInput( QStringLiteral( "{\"destPath\":\"%1\",\"executionId\":\"task-4401\"}" ).arg( dest ) ),
          &inlineResult );
        REQUIRE_FALSE( stage.has_value() );
        REQUIRE( inlineResult.errorCode == "EXPORT_DEST_INVALID" );
        REQUIRE( inlineResult.error.rfind( "destination already exists", 0 ) == 0 );
    }

    SECTION( "an empty destPath refuses with the same envelope as master's overlap gate" )
    {
        // pathsOverlap() yields Unknown for an empty canonical destination,
        // so master's loop refused before its kernel could ever report
        // "destination is empty" — the split path keeps that exact shape,
        // with the kernel-shaped empty refusal kept as unreachable-in-
        // practice defense in depth behind the loop.
        SpatialToolResult inlineResult;
        const auto stage = prepareAssetExportStage(
          parseInput( QStringLiteral( "{\"destPath\":\"\",\"executionId\":\"task-4401\"}" ) ),
          &inlineResult );
        REQUIRE_FALSE( stage.has_value() );
        REQUIRE( inlineResult.errorCode == "EXPORT_DEST_INVALID" );
        REQUIRE( inlineResult.error.rfind( "destination cannot be resolved safely", 0 ) == 0 );
        REQUIRE( inlineResult.errorCategory == "validation" );
        REQUIRE( inlineResult.retryable == false );
    }
}

TEST_CASE( "asset:export split: packaging runs off the calling thread and the commit "
           "publishes the identical envelope",
           "[ui3][asset_export_bg]" )
{
    ensureApp();
    ExportEnv env;
    const QString dest = env.outside.filePath( QStringLiteral( "delivery" ) );

    SpatialToolResult inlineResult;
    auto stage = prepareAssetExportStage(
      parseInput( QStringLiteral( "{\"destPath\":\"%1\",\"assetIds\":[\"%2\"],\"verify\":true}" )
                    .arg( dest, env.asset.toString() ) ),
      &inlineResult );
    REQUIRE( stage.has_value() );

    // The host runs stage 2 on the QtConcurrent pool; mirror that here so
    // the thread-of-execution assertion is meaningful.
    QThread *workerThreadSeen = nullptr;
    auto outcome = std::make_shared<std::optional<AssetExportOutcome>>();
    auto *watcher = new QFutureWatcher<AssetExportOutcome>();
    QObject::connect( watcher, &QFutureWatcher<AssetExportOutcome>::finished, watcher,
                      [ &workerThreadSeen, outcome, watcher ] {
                          *outcome = watcher->result();
                          watcher->deleteLater();
                      } );
    watcher->setFuture( QtConcurrent::run( [ stage = *stage, &workerThreadSeen ]() {
        const auto seen = QThread::currentThread();
        const auto result = runAssetExportStage( stage, [ seen, &workerThreadSeen ] {
            workerThreadSeen = seen;
            return false;
        } );
        return result;
    } ) );
    QElapsedTimer runTimer;
    runTimer.start();
    while ( !outcome->has_value() )
    {
        REQUIRE( runTimer.elapsed() < 60000 );
        QCoreApplication::processEvents( QEventLoop::AllEvents, 20 );
    }
    const AssetExportOutcome theOutcome = **outcome;
    REQUIRE_FALSE( theOutcome.cancelled );
    REQUIRE( workerThreadSeen != nullptr );
    REQUIRE( workerThreadSeen != QThread::currentThread() );
    REQUIRE( theOutcome.kernelOk );
    REQUIRE( theOutcome.result.success );

    const SpatialToolResult committed = commitAssetExportStage( *stage, theOutcome );
    REQUIRE( committed.success );
    REQUIRE( committed.output["status"].asString() == "EXPORT_OK" );
    REQUIRE( committed.output["copied"].asInt64() == 1 );
    REQUIRE( committed.output["missing"].asInt64() == 0 );
    REQUIRE( committed.output["failed"].asInt64() == 0 );
    REQUIRE( committed.output["totalBytes"].asInt64() > 0 );
    REQUIRE( committed.output["destination"].asString() == dest.toStdString() );
    REQUIRE( committed.output["verified"].asBool() );
    const std::string manifestPath = committed.output["manifestPath"].asString();
    REQUIRE( manifestPath.rfind( dest.toStdString() + "/manifest.json", 0 ) == 0 );
    REQUIRE( sicnu::outputs::verifyExportedTree( manifestPath ).empty() );
    REQUIRE( stagingResidue( QDir( env.outside.path() ) ) == 0 );
}

TEST_CASE( "asset:export split: cancelling the worker keeps the destination untouched "
           "and removes the staging tree",
           "[ui3][asset_export_bg]" )
{
    ExportEnv env;
    const QString dest = env.outside.filePath( QStringLiteral( "delivery" ) );

    SpatialToolResult inlineResult;
    auto stage = prepareAssetExportStage(
      parseInput( QStringLiteral( "{\"destPath\":\"%1\",\"assetIds\":[\"%2\"]}" )
                    .arg( dest, env.asset.toString() ) ),
      &inlineResult );
    REQUIRE( stage.has_value() );

    std::atomic<int> polls( 0 );
    const auto outcome = runAssetExportStage( *stage, [&] {
        return polls.fetch_add( 1 ) >= 1; // fire once the kernel started copying
    } );
    REQUIRE( outcome.cancelled );
    REQUIRE( !QDir( dest ).exists() );
    REQUIRE( stagingResidue( QDir( env.outside.path() ) ) == 0 );
}

TEST_CASE( "asset:export split: the GUI thread stays responsive while a large tree "
           "packages in the background",
           "[ui3][asset_export_bg]" )
{
    ensureApp();
    ExportEnv env;
    // Add a heavy asset to the same execution: copied + hashed by the kernel,
    // heavy enough that packaging keeps running while the GUI pumps events.
    const QString heavy =
      syntheticLargeSample( env.dir.filePath( QStringLiteral( "heavy_src.tif" ) ), 4000 );
    ( void ) commitOutput( env.dir, env.committer, env.manager, QStringLiteral( "heavy.tif" ),
                           QStringLiteral( "task-4401" ), heavy );
    REQUIRE( env.workspace.mirrorAllAssets() >= 2 );

    const QString dest = env.outside.filePath( QStringLiteral( "delivery" ) );
    SpatialToolResult inlineResult;
    auto stage = prepareAssetExportStage(
      parseInput( QStringLiteral( "{\"destPath\":\"%1\",\"executionId\":\"task-4401\"}" ).arg( dest ) ),
      &inlineResult );
    REQUIRE( stage.has_value() );

    auto outcome = std::make_shared<std::optional<sicnu::agent::spatial_tools::AssetExportOutcome>>();
    auto *watcher = new QFutureWatcher<sicnu::agent::spatial_tools::AssetExportOutcome>();
    QObject::connect( watcher, &QFutureWatcher<sicnu::agent::spatial_tools::AssetExportOutcome>::finished,
                      watcher, [outcome, watcher] {
                          *outcome = watcher->result();
                          watcher->deleteLater();
                      } );
    watcher->setFuture( QtConcurrent::run( [stage = *stage]() {
        return runAssetExportStage( stage, nullptr );
    } ) );

    // Zero-ms timer on the calling (GUI) thread: while the worker packages,
    // the event loop must keep spinning.
    int ticks = 0;
    QTimer timer;
    timer.setInterval( 0 );
    QObject::connect( &timer, &QTimer::timeout, [&ticks] { ++ticks; } );
    timer.start();

    QElapsedTimer elapsed;
    elapsed.start();
    while ( !outcome->has_value() )
    {
        REQUIRE( elapsed.elapsed() < 120000 );
        QCoreApplication::processEvents( QEventLoop::AllEvents, 50 );
    }
    timer.stop();
    REQUIRE( ( *outcome )->kernelOk );
    REQUIRE( ticks >= 20 );

    const SpatialToolResult committed = commitAssetExportStage( *stage, **outcome );
    REQUIRE( committed.success );
    REQUIRE( committed.output["status"].asString() == "EXPORT_OK" );
    REQUIRE( committed.output["totalBytes"].asInt64() > 60LL * 1024 * 1024 );
}

TEST_CASE( "asset:export split: a destination that appears between packaging and "
           "commit fails closed and leaves no staging residue",
           "[ui3][asset_export_bg]" )
{
    ExportEnv env;
    const QString dest = env.outside.filePath( QStringLiteral( "delivery" ) );

    SpatialToolResult inlineResult;
    auto stage = prepareAssetExportStage(
      parseInput( QStringLiteral( "{\"destPath\":\"%1\",\"assetIds\":[\"%2\"]}" )
                    .arg( dest, env.asset.toString() ) ),
      &inlineResult );
    REQUIRE( stage.has_value() );

    const auto outcome = runAssetExportStage( *stage, nullptr );
    REQUIRE( outcome.kernelOk );

    // A concurrent publisher wins the race before the commit. The directory
    // must be NON-empty: POSIX rename(2) would atomically replace an empty
    // destination directory (the kernel behaves the same), so only occupied
    // destinations trigger the fail-closed branch.
    REQUIRE( QDir( dest ).mkpath( "." ) );
    REQUIRE( writePayload( dest + QStringLiteral( "/occupied.txt" ), 1 ).isEmpty() == false );
    const SpatialToolResult committed = commitAssetExportStage( *stage, outcome );
    REQUIRE_FALSE( committed.success );
    REQUIRE( committed.errorCode == "EXPORT_DEST_INVALID" );
    REQUIRE( committed.error.rfind( "destination appeared concurrently", 0 ) == 0 );
    REQUIRE( stagingResidue( QDir( env.outside.path() ) ) == 0 );
}

TEST_CASE( "asset:export inline execute() keeps the exact envelope through the split "
           "composition (zip + verify fields included)",
           "[ui3][asset_export_bg]" )
{
    ExportEnv env;
    sicnu::agent::spatial_tools::registerGovernanceTools();
    auto &registry = sicnu::agent::spatial_tools::SpatialToolRegistry::instance();
    const auto tool = registry.find( "asset:export" );
    REQUIRE( tool.has_value() );

    const QString dest = env.outside.filePath( QStringLiteral( "delivery" ) );
    const auto out = tool->get()->execute(
      parseInput( QStringLiteral( "{\"destPath\":\"%1\",\"assetIds\":[\"%2\"],\"zip\":true,"
                                  "\"verify\":true}" )
                    .arg( dest, env.asset.toString() ) ) );
    REQUIRE( out.success );
    REQUIRE( out.output["status"].asString() == "EXPORT_OK" );
    REQUIRE( out.output["manifestPath"].asString().rfind( dest.toStdString() + "/manifest.json", 0 ) == 0 );
    REQUIRE( out.output["zipPath"].asString() == ( dest + QStringLiteral( ".zip" ) ).toStdString() );
    REQUIRE( out.output["verified"].asBool() );
    REQUIRE( QFile::exists( dest + QStringLiteral( ".zip" ) ) );
    REQUIRE( stagingResidue( QDir( env.outside.path() ) ) == 0 );
}
