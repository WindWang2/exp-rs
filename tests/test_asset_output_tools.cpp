// test_asset_output_tools.cpp — Outputs management track (GOAL 05 / WP-B):
// asset:list_outputs / asset:export / asset:discard over a seeded
// DataManager + WorkspaceService mirror, plus the host admission contract
// (export/discard require approval; nothing executes before it).
#include <catch2/catch_test_macros.hpp>

#include <json/json.h>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QSignalSpy>
#include <QString>
#include <QTemporaryDir>

#include <gdal.h>

#include <set>
#include <sstream>
#include <vector>

#include "agent/runtime/agent_tool_host.h"
#include "agent/spatial_tools/governance_tools.h"
#include "agent/spatial_tools/spatial_tool.h"
#include "agent/tool_catalog/agent_tool_catalog.h"
#include "agent/workspace_state.h"
#include "data/data_manager.h"
#include "data/derivation_record.h"
#include "data/governance/governance_store.h"
#include "data/governance/governance_types.h"
#include "data/governance/workspace_service.h"
#include "processing/framework/execution_id.h"
#include "processing/framework/output_committer.h"
#include "processing/framework/output_export.h"
#include "processing/framework/output_retention.h"
#include "processing/framework/task_center.h"
#include "support/qsettings_redirect.h"

using sicnu::data::AssetId;
using sicnu::data::AssetKind;
using sicnu::data::DataManager;
using sicnu::data::DerivationInput;
using sicnu::data::DerivationRecord;
using sicnu::AlgorithmOutputRequest;
using sicnu::OutputCommitter;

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

// Synthesise a small GeoTIFF (same recipe as test_output_committer) —
// the committer's structural validation opens it with GDAL.
QString syntheticSample( const QString &relative )
{
    static QTemporaryDir dir;
    static QMap<QString, QString> cache;
    auto it = cache.constFind( relative );
    if ( it != cache.constEnd() )
        return it.value();

    GDALAllRegister();
    const QString path = dir.path() + QLatin1Char( '/' ) +
                         QString::number( cache.size() ) + QStringLiteral( ".tif" );
    GDALDriverH driver = GDALGetDriverByName( "GTiff" );
    REQUIRE( driver != nullptr );
    constexpr int W = 16, H = 16;
    GDALDatasetH ds = GDALCreate( driver, path.toUtf8().constData(), W, H, 1, GDT_Float32, nullptr );
    REQUIRE( ds != nullptr );
    double gt[6] = { 0.0, 1.0, 0.0, static_cast<double>( H ), 0.0, -1.0 };
    GDALSetGeoTransform( ds, gt );
    GDALSetProjection(
        ds, "GEOGCS[\"WGS 84\",DATUM[\"WGS_1984\",SPHEROID[\"WGS 84\",6378137,298.257223563]],"
            "PRIMEM[\"Greenwich\",0],UNIT[\"degree\",0.0174532925199433]]" );
    GDALRasterBandH band = GDALGetRasterBand( ds, 1 );
    std::vector<float> line( W, 1.0f );
    for ( int row = 0; row < H; ++row )
        GDALRasterIO( band, GF_Write, 0, row, W, 1, line.data(), W, 1, GDT_Float32, 0, 0 );
    GDALClose( ds );
    cache.insert( relative, path );
    return path;
}

/// Commits one real output through the production OutputCommitter so the
/// governance mirror and provenance are the authoritative shape.
AssetId commitOutput( QTemporaryDir &dir, OutputCommitter &committer, DataManager &manager,
                      const QString &stableName, const QString &taskReference,
                      const QVector<DerivationInput> &inputs = {} )
{
    AlgorithmOutputRequest request;
    request.kind = AssetKind::Raster;
    const QString tempPath = dir.filePath( stableName + QStringLiteral( ".scratch.tif" ) );
    REQUIRE( QFile::copy( syntheticSample( stableName ), tempPath ) );
    request.tempPath = tempPath;
    request.stablePath = dir.filePath( stableName );
    request.autoLoad = false;

    DerivationRecord derivation;
    derivation.algorithmId = QStringLiteral( "sicnu:fixture" );
    derivation.algorithmVersion = QStringLiteral( "1.0.0" );
    derivation.inputs = inputs;
    derivation.outputAssetId = AssetId();
    derivation.taskReference = taskReference;
    request.derivation = derivation;

    const sicnu::CommitResult result = committer.commit( request );
    REQUIRE( result );
    REQUIRE( manager.provenance( result.value() ).has_value() );
    return result.value();
}

} // namespace

TEST_CASE( "asset:list_outputs lists committed outputs with execution identity",
           "[agent][asset_output_tools]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    DataManager manager;
    OutputCommitter committer( &manager );
    const AssetId asset1 = commitOutput( dir, committer, manager,
                                         QStringLiteral( "ndvi_a.tif" ), QStringLiteral( "task-11" ) );
    const AssetId asset2 = commitOutput( dir, committer, manager,
                                         QStringLiteral( "ndvi_b.tif" ), QStringLiteral( "task-12" ) );

    sicnu::workspace::WorkspaceService workspace;
    REQUIRE( workspace.openStore( dir.filePath( QStringLiteral( "gov.db" ) ) ) );
    workspace.bindDataManager( &manager );
    REQUIRE( workspace.mirrorAllAssets() == 2 );

    sicnu::agent::spatial_tools::registerGovernanceTools();
    auto &services = sicnu::agent::AgentServices::instance();
    services.setDataManager( &manager );
    services.setWorkspaceService( &workspace );
    auto &registry = sicnu::agent::spatial_tools::SpatialToolRegistry::instance();

    SECTION( "both outputs appear with wire-form execution ids" )
    {
        const auto toolopt = registry.find( "asset:list_outputs" );
        REQUIRE( toolopt.has_value() );
        const auto out = toolopt->get()->execute( parseInput( QStringLiteral( "{}" ) ) );
        REQUIRE( out.success );
        REQUIRE( out.output["total"].asInt64() == 2 );
        REQUIRE( out.output["outputs"].size() == 2 );
        // Same-ms commits tie-break by assetId — assert by identity, not index.
        std::set<std::pair<std::string, std::string>> seen;
        for ( const Json::Value &entry : out.output["outputs"] )
            seen.insert( { entry["executionId"].asString(), entry["assetId"].asString() } );
        REQUIRE( seen.count( { "task-11", asset1.toString().toStdString() } ) == 1 );
        REQUIRE( seen.count( { "task-12", asset2.toString().toStdString() } ) == 1 );
        for ( const Json::Value &entry : out.output["outputs"] )
            REQUIRE( entry["state"].asString() == "committed" );
    }

    SECTION( "filtering by executionId and pagination clamp" )
    {
        const auto page1 = registry.find( "asset:list_outputs" )->get()->execute(
            parseInput( QStringLiteral( "{\"executionId\":\"task-11\"}" ) ) );
        REQUIRE( page1.success );
        REQUIRE( page1.output["total"].asInt64() == 1 );
        REQUIRE( page1.output["outputs"][0]["assetId"].asString() == asset1.toString().toStdString() );

        const auto clamped = registry.find( "asset:list_outputs" )->get()->execute(
            parseInput( QStringLiteral( "{\"limit\":10000}" ) ) );
        REQUIRE( clamped.success );
        REQUIRE( clamped.output["outputs"].size() <= 100 );
    }

    SECTION( "unknown state value is a typed refusal" )
    {
        const auto out = registry.find( "asset:list_outputs" )->get()->execute(
            parseInput( QStringLiteral( "{\"state\":\"vanished\"}" ) ) );
        REQUIRE( !out.success );
        REQUIRE( out.errorCode == "INVALID_PARAMETER" );
    }

    services.setDataManager( nullptr );
    services.setWorkspaceService( nullptr );
}

TEST_CASE( "asset:export copies with a sha256 manifest and refuses overlapping destinations",
           "[agent][asset_output_tools]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    QTemporaryDir outside;
    REQUIRE( outside.isValid() );
    DataManager manager;
    OutputCommitter committer( &manager );
    const AssetId asset1 = commitOutput( dir, committer, manager,
                                         QStringLiteral( "ndvi_a.tif" ), QStringLiteral( "task-21" ) );

    sicnu::workspace::WorkspaceService workspace;
    REQUIRE( workspace.openStore( dir.filePath( QStringLiteral( "gov.db" ) ) ) );
    workspace.bindDataManager( &manager );
    REQUIRE( workspace.mirrorAllAssets() == 1 );

    sicnu::agent::spatial_tools::registerGovernanceTools();
    auto &services = sicnu::agent::AgentServices::instance();
    services.setDataManager( &manager );
    services.setWorkspaceService( &workspace );
    auto &registry = sicnu::agent::spatial_tools::SpatialToolRegistry::instance();

    SECTION( "export writes the manifest with matching sha256" )
    {
        const QString dest = outside.filePath( QStringLiteral( "delivery" ) );
        const Json::Value input = parseInput( QStringLiteral( "{\"destPath\":\"%1\",\"assetIds\":[\"%2\"],"
                                                             "\"verify\":true}" )
                                                  .arg( dest, asset1.toString() ) );
        const auto out = registry.find( "asset:export" )->get()->execute( input );
        REQUIRE( out.success );
        REQUIRE( out.output["status"].asString() == "EXPORT_OK" );
        REQUIRE( out.output["copied"].asInt64() == 1 );

        const std::string manifestPath = out.output["manifestPath"].asString();
        const std::string manifestText = [&]
        {
            QFile manifestFile( QString::fromStdString( manifestPath ) );
            if ( !manifestFile.open( QIODevice::ReadOnly ) )
                return std::string();
            return manifestFile.readAll().toStdString();
        }();
        const auto parsed = sicnu::outputs::parseManifestJson( manifestText );
        REQUIRE( parsed.has_value() );
        REQUIRE( parsed->entries.size() == 1 );
        REQUIRE( parsed->entries[0].assetId == asset1.toString().toStdString() );
        // sha256 consistency: manifest digest == digest of the exported bytes.
        const std::string exportedFile = ( QDir( dest ).filePath( QStringLiteral( "ndvi_a.tif" ) ) )
                                             .toStdString();
        REQUIRE( parsed->entries[0].sha256 == sicnu::outputs::sha256HexFile( exportedFile ) );
        REQUIRE( parsed->entries[0].sha256 == sicnu::outputs::sha256HexFile(
                                                   dir.filePath( QStringLiteral( "ndvi_a.tif" ) )
                                                       .toStdString() ) );
        REQUIRE( sicnu::outputs::verifyExportedTree( manifestPath ).empty() );
        REQUIRE( out.output["verified"].asBool() );
    }

    SECTION( "a destination overlapping the governed tree is refused" )
    {
        const QString dest = dir.filePath( QStringLiteral( "inside" ) ); // parent of the source
        const Json::Value input = parseInput( QStringLiteral( "{\"destPath\":\"%1\",\"assetIds\":[\"%2\"]}" )
                                                  .arg( dest, asset1.toString() ) );
        const auto out = registry.find( "asset:export" )->get()->execute( input );
        REQUIRE( !out.success );
        REQUIRE( out.errorCode == "EXPORT_DEST_INVALID" );
        REQUIRE( !QDir( dest ).exists() );
    }

    SECTION( "unbounded export and unknown asset ids are typed refusals" )
    {
        const QString dest = outside.filePath( QStringLiteral( "delivery2" ) );
        const auto unbounded = registry.find( "asset:export" )->get()->execute(
            parseInput( QStringLiteral( "{\"destPath\":\"%1\"}" ).arg( dest ) ) );
        REQUIRE( !unbounded.success );
        REQUIRE( unbounded.errorCode == "INVALID_PARAMETER" );

        const auto unknown = registry.find( "asset:export" )->get()->execute(
            parseInput( QStringLiteral( "{\"destPath\":\"%1\",\"assetIds\":[\"nope\"]}" ).arg( dest ) ) );
        REQUIRE( !unknown.success );
        REQUIRE( unknown.errorCode == "NOT_FOUND" );
        REQUIRE( !QDir( dest ).exists() );
    }

    services.setDataManager( nullptr );
    services.setWorkspaceService( nullptr );
}

TEST_CASE( "asset:discard refuses confirm-less calls and lineage-referenced artifacts",
           "[agent][asset_output_tools]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    DataManager manager;
    OutputCommitter committer( &manager );
    // asset1 <- lineage <- asset2 (asset2 was derived FROM asset1).
    const AssetId inputAsset = commitOutput( dir, committer, manager,
                                             QStringLiteral( "ndvi_src.tif" ), QStringLiteral( "task-31" ) );
    sicnu::data::DerivationInput derivedFrom;
    derivedFrom.assetId = inputAsset;
    derivedFrom.revision = sicnu::data::AssetRevision::initial();
    const AssetId derivedAsset = commitOutput( dir, committer, manager,
                                               QStringLiteral( "ndvi_out.tif" ), QStringLiteral( "task-32" ),
                                               QVector<sicnu::data::DerivationInput>{ derivedFrom } );

    sicnu::workspace::WorkspaceService workspace;
    REQUIRE( workspace.openStore( dir.filePath( QStringLiteral( "gov.db" ) ) ) );
    workspace.bindDataManager( &manager );
    REQUIRE( workspace.mirrorAllAssets() == 2 );

    sicnu::agent::spatial_tools::registerGovernanceTools();
    auto &services = sicnu::agent::AgentServices::instance();
    services.setDataManager( &manager );
    services.setWorkspaceService( &workspace );
    auto &registry = sicnu::agent::spatial_tools::SpatialToolRegistry::instance();

    const QString sourceOfInput = dir.filePath( QStringLiteral( "ndvi_src.tif" ) );

    SECTION( "confirm=false is a typed refusal; nothing is deleted" )
    {
        const auto out = registry.find( "asset:discard" )->get()->execute(
            parseInput( QStringLiteral( "{\"assetIds\":[\"%1\"],\"confirm\":false}" )
                            .arg( derivedAsset.toString() ) ) );
        REQUIRE( !out.success );
        REQUIRE( out.errorCode == "CONFIRM_REQUIRED" );
        REQUIRE( QFile::exists( sourceOfInput ) );
    }

    SECTION( "whole refusal when a selected artifact is lineage-referenced" )
    {
        // Deterministic lineage edge: derivedAsset consumed inputAsset.
        sicnu::workspace::GovernanceStore::LineageEdge edge;
        edge.outputAssetId = derivedAsset.toString();
        edge.inputAssetId = inputAsset.toString();
        edge.operatorId = QStringLiteral( "sicnu:fixture" );
        REQUIRE( workspace.store().addLineageEdges( { edge }, false ) );

        const auto out = registry.find( "asset:discard" )->get()->execute(
            parseInput( QStringLiteral( "{\"assetIds\":[\"%1\"],\"confirm\":true}" )
                            .arg( inputAsset.toString() ) ) );
        REQUIRE( !out.success );
        REQUIRE( out.errorCode == "LINEAGE_REFERENCED" );
        // No partial discard: BOTH artifacts still exist and stay registered.
        REQUIRE( QFile::exists( sourceOfInput ) );
        REQUIRE( manager.asset( inputAsset ).has_value() );
        REQUIRE( manager.asset( derivedAsset ).has_value() );
    }

    SECTION( "unreferenced artifacts are discarded (catalog + file)" )
    {
        const auto out = registry.find( "asset:discard" )->get()->execute(
            parseInput( QStringLiteral( "{\"assetIds\":[\"%1\"],\"confirm\":true}" )
                            .arg( derivedAsset.toString() ) ) );
        REQUIRE( out.success );
        REQUIRE( out.output["discarded"].size() == 1 );
        REQUIRE( manager.asset( derivedAsset ).has_value() == false );
        REQUIRE( QFile::exists( dir.filePath( QStringLiteral( "ndvi_out.tif" ) ) ) == false );
        // The lineage-referenced sibling is untouched.
        REQUIRE( QFile::exists( sourceOfInput ) );
    }

    services.setDataManager( nullptr );
    services.setWorkspaceService( nullptr );
}

TEST_CASE( "asset:export and asset:discard do not execute before host approval; "
           "asset:list_outputs is read-admitted",
           "[agent][asset_output_tools][approval]" )
{
    qputenv( "SICNU_LLM_KEYCHAIN", "0" );
    QSettings::setDefaultFormat( QSettings::IniFormat );
    static int argc = 1;
    static char name[] = "test_asset_output_tools";
    static char *argv[] = { name, nullptr };
    if ( !QCoreApplication::instance() ) new QCoreApplication( argc, argv );
    QCoreApplication::setOrganizationName( QStringLiteral( "sicnu-tests" ) );
    QCoreApplication::setApplicationName( QStringLiteral( "asset-output-tools" ) );

    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    QTemporaryDir outside;
    REQUIRE( outside.isValid() );
    DataManager manager;
    OutputCommitter committer( &manager );
    const AssetId asset1 = commitOutput( dir, committer, manager,
                                         QStringLiteral( "ndvi_h.tif" ), QStringLiteral( "task-41" ) );

    sicnu::workspace::WorkspaceService workspace;
    REQUIRE( workspace.openStore( dir.filePath( QStringLiteral( "gov.db" ) ) ) );
    workspace.bindDataManager( &manager );
    REQUIRE( workspace.mirrorAllAssets() == 1 );

    sicnu::agent::spatial_tools::registerGovernanceTools();
    auto &services = sicnu::agent::AgentServices::instance();
    services.setDataManager( &manager );
    services.setWorkspaceService( &workspace );

    sicnu::agent::tool_catalog::AgentToolCatalog::instance().initializeDefaults();
    sicnu::agent::tool_catalog::AgentToolCatalog::instance().invalidateCache();
    sicnu::agent::runtime::AgentToolHost host( sicnu::TaskCenter::instance() );
    REQUIRE( host.setContext( &manager ) );
    const auto catalog = host.catalogSnapshot();
    REQUIRE( catalog.error.isEmpty() );
    // All three outputs tools are catalog-admitted for the copilot surface
    // (snapshot.tools is a QJsonArray of {name, canonicalId, …} entries).
    const auto catalogHasTool = [&]( const QString &canonicalId )
    {
        for ( const auto &entry : catalog.tools )
            if ( entry.toObject().value( QStringLiteral( "canonicalId" ) ).toString() == canonicalId )
                return true;
        return false;
    };
    REQUIRE( catalogHasTool( QStringLiteral( "asset:list_outputs" ) ) );
    REQUIRE( catalogHasTool( QStringLiteral( "asset:export" ) ) );
    REQUIRE( catalogHasTool( QStringLiteral( "asset:discard" ) ) );

    QString token;
    QJsonObject result;
    QJsonObject approvalPlan;
    QObject::connect( &host, &sicnu::agent::runtime::AgentToolHost::approvalRequested, &host,
                      [&]( const QString &, const QString &value, const QJsonObject &plan, const QJsonObject & )
                      {
                          token = value;
                          approvalPlan = plan;
                      } );
    QObject::connect( &host, &sicnu::agent::runtime::AgentToolHost::toolCompleted, &host,
                      [&]( const QString &, const QString &, const QJsonObject &value ) { result = value; } );

    REQUIRE( host.beginRun( QStringLiteral( "outputs-approval" ), catalog.revision ) );

    // discard: approval must gate execution — the artifact survives until the
    // approval is resolved.
    const QJsonObject discardCall = {
        { QStringLiteral( "id" ), QStringLiteral( "one" ) },
        { QStringLiteral( "type" ), QStringLiteral( "function" ) },
        { QStringLiteral( "function" ),
          QJsonObject{ { QStringLiteral( "name" ), QStringLiteral( "asset:discard" ) },
                       { QStringLiteral( "arguments" ),
                         QJsonObject{ { QLatin1String( "assetIds" ),
                                        QJsonArray{ asset1.toString() } },
                                      { QLatin1String( "confirm" ), true } } } } } };
    host.requestTool( QStringLiteral( "outputs-approval" ), discardCall, catalog.revision );
    REQUIRE( !token.isEmpty() );
    CHECK( result.isEmpty() );
    CHECK( QFile::exists( dir.filePath( QStringLiteral( "ndvi_h.tif" ) ) ) );
    // The approval plan carries the asset-write category.
    CHECK( approvalPlan.value( QStringLiteral( "steps" ) ).toArray()
               .at( 0 ).toObject()
               .value( QStringLiteral( "category" ) )
               .toString() == QStringLiteral( "asset-write" ) );
    host.resolveApproval( token, true );

    const QString source = dir.filePath( QStringLiteral( "ndvi_h.tif" ) );
    for ( int i = 0; i < 200 && result.isEmpty(); ++i )
        QCoreApplication::processEvents( QEventLoop::AllEvents, 10 );
    REQUIRE( !result.isEmpty() );
    CHECK( result.value( QStringLiteral( "status" ) ) == QStringLiteral( "success" ) );
    CHECK( QFile::exists( source ) == false );

    host.finishConversation( QStringLiteral( "outputs-approval" ) );
    REQUIRE( host.isRunIdle( QStringLiteral( "outputs-approval" ) ) );
    sicnu::TaskCenter::instance().shutdownForTests();
    services.setDataManager( nullptr );
    services.setWorkspaceService( nullptr );
}

TEST_CASE( "asset:discard refuses orphaned-but-referenced artifacts and reports file deletion",
           "[agent][asset_output_tools][orphan]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    DataManager manager;
    OutputCommitter committer( &manager );
    // asset1 <- lineage <- asset2; then asset1's FILE vanishes (orphan).
    const AssetId inputAsset = commitOutput( dir, committer, manager,
                                             QStringLiteral( "orphan_src.tif" ), QStringLiteral( "task-51" ) );
    sicnu::data::DerivationInput derivedFrom;
    derivedFrom.assetId = inputAsset;
    derivedFrom.revision = sicnu::data::AssetRevision::initial();
    const AssetId derivedAsset = commitOutput( dir, committer, manager,
                                               QStringLiteral( "orphan_out.tif" ), QStringLiteral( "task-52" ),
                                               QVector<sicnu::data::DerivationInput>{ derivedFrom } );

    sicnu::workspace::WorkspaceService workspace;
    REQUIRE( workspace.openStore( dir.filePath( QStringLiteral( "gov.db" ) ) ) );
    workspace.bindDataManager( &manager );
    REQUIRE( workspace.mirrorAllAssets() == 2 );

    sicnu::agent::spatial_tools::registerGovernanceTools();
    auto &services = sicnu::agent::AgentServices::instance();
    services.setDataManager( &manager );
    services.setWorkspaceService( &workspace );
    auto &registry = sicnu::agent::spatial_tools::SpatialToolRegistry::instance();

    // The lineage edge lives in the store INDEPENDENT of file existence.
    sicnu::workspace::GovernanceStore::LineageEdge edge;
    edge.outputAssetId = derivedAsset.toString();
    edge.inputAssetId = inputAsset.toString();
    edge.operatorId = QStringLiteral( "sicnu:fixture" );
    REQUIRE( workspace.store().addLineageEdges( { edge }, false ) );

    // Orphan the source: the record stays (state=orphaned), the file is gone.
    const QString sourceOfInput = dir.filePath( QStringLiteral( "orphan_src.tif" ) );
    REQUIRE( QFile::remove( sourceOfInput ) );

    SECTION( "orphaned is a file-state fact, not a lineage exemption" )
    {
        const auto out = registry.find( "asset:discard" )->get()->execute(
            parseInput( QStringLiteral( "{\"assetIds\":[\"%1\"],\"confirm\":true}" )
                            .arg( inputAsset.toString() ) ) );
        REQUIRE( !out.success );
        REQUIRE( out.errorCode == "LINEAGE_REFERENCED" );
        // No catalog entry was destroyed: downstream provenance survives.
        REQUIRE( manager.asset( inputAsset ).has_value() );
        REQUIRE( manager.asset( derivedAsset ).has_value() );
    }

    SECTION( "successful discard reports whether the file was deleted" )
    {
        const auto out = registry.find( "asset:discard" )->get()->execute(
            parseInput( QStringLiteral( "{\"assetIds\":[\"%1\"],\"confirm\":true}" )
                            .arg( derivedAsset.toString() ) ) );
        REQUIRE( out.success );
        REQUIRE( out.output["discarded"].size() == 1 );
        REQUIRE( out.output["discarded"][0]["assetId"].asString() == derivedAsset.toString().toStdString() );
        REQUIRE( out.output["discarded"][0]["fileDeleted"].asBool() );
        REQUIRE( QFile::exists( dir.filePath( QStringLiteral( "orphan_out.tif" ) ) ) == false );
    }

    services.setDataManager( nullptr );
    services.setWorkspaceService( nullptr );
}

TEST_CASE( "bare-number provenance task references normalize to the Execution Id wire form",
           "[agent][asset_output_tools][execution_id]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    DataManager manager;
    OutputCommitter committer( &manager );
    // PRODUCTION writes the BARE form (QString::number(taskId)) into
    // provenance.taskReference — the collector must normalize it, never
    // hand-build "task-".
    const AssetId asset = commitOutput( dir, committer, manager,
                                        QStringLiteral( "bare_ref.tif" ), QStringLiteral( "77" ) );

    sicnu::workspace::WorkspaceService workspace;
    REQUIRE( workspace.openStore( dir.filePath( QStringLiteral( "gov.db" ) ) ) );
    workspace.bindDataManager( &manager );
    REQUIRE( workspace.mirrorAllAssets() == 1 );

    sicnu::agent::spatial_tools::registerGovernanceTools();
    auto &services = sicnu::agent::AgentServices::instance();
    services.setDataManager( &manager );
    services.setWorkspaceService( &workspace );
    auto &registry = sicnu::agent::spatial_tools::SpatialToolRegistry::instance();

    const auto out = registry.find( "asset:list_outputs" )->get()->execute( parseInput( "{}" ) );
    REQUIRE( out.success );
    REQUIRE( out.output["total"].asInt64() == 1 );
    REQUIRE( out.output["outputs"][0]["executionId"].asString() == "task-77" );
    REQUIRE( out.output["outputs"][0]["assetId"].asString() == asset.toString().toStdString() );

    services.setDataManager( nullptr );
    services.setWorkspaceService( nullptr );
}

// ── Outputs management phase 4 (WP A): archived outputs stay readable ────

TEST_CASE( "asset:list_outputs and asset:export serve archived outputs from the cold dir",
           "[agent][asset_output_tools][archived]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    QTemporaryDir outside;
    REQUIRE( outside.isValid() );
    QTemporaryDir cold;
    REQUIRE( cold.isValid() );
    DataManager manager;
    OutputCommitter committer( &manager );
    const AssetId asset = commitOutput( dir, committer, manager,
                                        QStringLiteral( "ndvi_arch.tif" ), QStringLiteral( "task-41" ) );

    sicnu::workspace::WorkspaceService workspace;
    REQUIRE( workspace.openStore( dir.filePath( QStringLiteral( "gov.db" ) ) ) );
    workspace.bindDataManager( &manager );
    REQUIRE( workspace.mirrorAllAssets() == 1 );

    sicnu::agent::spatial_tools::registerGovernanceTools();
    auto &services = sicnu::agent::AgentServices::instance();
    services.setDataManager( &manager );
    services.setWorkspaceService( &workspace );
    auto &registry = sicnu::agent::spatial_tools::SpatialToolRegistry::instance();

    // Archive through the PRODUCTION action. The ledger sidecar lands next
    // to the store path (gov.db → stem gov → gov.qgz.output-archive.json),
    // exactly what loadArchiveLedgerNearStore derives.
    const QVector<sicnu::outputs::OutputRecord> snapshot =
        sicnu::agent::spatial_tools::collectOutputRecords( &manager, &workspace );
    REQUIRE( snapshot.size() == 1 );
    const std::string ledgerPath =
        ( dir.filePath( QStringLiteral( "gov.qgz.output-archive.json" ) ) ).toStdString();
    sicnu::outputs::ArchiveRequest archiveRequest;
    archiveRequest.coldDir = cold.path().toStdString();
    archiveRequest.nowMs = 1700000900000LL;
    const sicnu::outputs::ArchiveResult archived = sicnu::outputs::archiveOutputs(
        std::vector<sicnu::outputs::OutputRecord>( snapshot.cbegin(), snapshot.cend() ),
        archiveRequest, ledgerPath );
    REQUIRE( archived.ok );
    REQUIRE_FALSE( QFile::exists( QString::fromStdString( snapshot.front().path ) ) );

    const std::string assetIdText = asset.toString().toStdString();

    SECTION( "archived output lists state=archived with the cold path" )
    {
        const auto out = registry.find( "asset:list_outputs" )->get()->execute( parseInput( "{}" ) );
        REQUIRE( out.success );
        REQUIRE( out.output["outputs"].size() == 1 );
        REQUIRE( out.output["outputs"][0]["state"].asString() == "archived" );
    }
    SECTION( "gone cold copy lists state=archived-missing" )
    {
        REQUIRE( QDir( cold.path() ).entryList( QDir::Files ).size() >= 1 );
        for ( const QString &f : QDir( cold.path() ).entryList( QDir::Files ) )
            if ( f != QStringLiteral( "manifest.json" ) )
                REQUIRE( QFile::remove( cold.path() + QLatin1Char( '/' ) + f ) );
        const auto out = registry.find( "asset:list_outputs" )->get()->execute( parseInput( "{}" ) );
        REQUIRE( out.success );
        REQUIRE( out.output["outputs"][0]["state"].asString() == "archived-missing" );
    }
    SECTION( "archived output exports from the cold dir with verified bytes" )
    {
        const std::string dest = ( outside.path() + QStringLiteral( "/exported" ) ).toStdString();
        Json::Value input = parseInput( QStringLiteral( "{}" ) );
        input["assetIds"] = Json::Value( Json::arrayValue );
        input["assetIds"].append( assetIdText );
        input["destPath"] = dest;
        const auto out = registry.find( "asset:export" )->get()->execute( input );
        REQUIRE( out.success );
        REQUIRE( out.output["status"].asString() == "EXPORT_OK" );
        REQUIRE( out.output["copied"].asInt64() == 1 );
        REQUIRE( out.output["failed"].asInt64() == 0 );
        REQUIRE( QFileInfo( QString::fromStdString( dest + "/manifest.json" ) ).exists() );
    }
    SECTION( "corrupted cold copy exports as a typed failed entry" )
    {
        for ( const QString &f : QDir( cold.path() ).entryList( QDir::Files ) )
            if ( f != QStringLiteral( "manifest.json" ) )
            {
                QFile file( cold.path() + QLatin1Char( '/' ) + f );
                REQUIRE( file.open( QIODevice::WriteOnly | QIODevice::Truncate ) );
                REQUIRE( file.write( "tampered", 8 ) == 8 );
            }
        const std::string dest = ( outside.path() + QStringLiteral( "/exported2" ) ).toStdString();
        Json::Value input = parseInput( QStringLiteral( "{}" ) );
        input["assetIds"] = Json::Value( Json::arrayValue );
        input["assetIds"].append( assetIdText );
        input["destPath"] = dest;
        const auto out = registry.find( "asset:export" )->get()->execute( input );
        REQUIRE( out.success ); // partial delivery is a success envelope with status=partial
        REQUIRE( out.output["status"].asString() == "EXPORT_PARTIAL" );
        REQUIRE( out.output["failed"].asInt64() == 1 );
    }

    services.setDataManager( nullptr );
    services.setWorkspaceService( nullptr );
}
