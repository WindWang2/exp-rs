// tests/test_interaction_tools.cpp
#include <catch2/catch_test_macros.hpp>

#include <QApplication>
#include <QMetaType>
#include <QString>
#include <QVariantMap>

#include <chrono>
#include <thread>
#include <memory>
#include <cmath>
#include <atomic>

#include "agent/interaction_tool_registry.h"
#include "agent/view_control_service.h"
#include "agent/mcp_server.h"
#include "data/asset_types.h"
#include "data/data_manager.h"
#include "processing/framework/tool_call_dispatcher.h"
#include "processing/framework/json_params_converter.h"
#include "processing/gdal/gdal_dataset_wrapper.h"

#include <qgsapplication.h>
#include <qgscoordinatereferencesystem.h>
#include <qgsgeometry.h>
#include <qgsmapcanvas.h>
#include <qgsproject.h>
#include <qgsrectangle.h>
#include <qgsrasterlayer.h>
#include <qgsvectorlayer.h>

#include <QTemporaryDir>

#include <array>
#include <vector>

using namespace sicnu::agent;
using namespace sicnu::processing;

// Helper to ensure QgsApplication / QApplication is initialized
struct TestAppFixture {
  TestAppFixture() {
    if ( !QCoreApplication::instance() ) {
      static int argc = 1;
      static char appName[] = "test_interaction_tools";
      static char *argv[] = { appName, nullptr };
      s_app = new QApplication( argc, argv );
      QgsApplication::initQgis();
    }
  }

  static QApplication *s_app;
};
QApplication *TestAppFixture::s_app = nullptr;

// Helper subclass of McpServer to expose handlers for testing
class TestInteractionMcpServer : public McpServer {
public:
  TestInteractionMcpServer() : McpServer() {}

  QVariantMap testListInteractionTools() { return handleListInteractionTools(); }
  QVariantMap testGetInteractionSchema( const QString &name ) { return handleGetInteractionSchema( name ); }
};

TEST_CASE( "InteractionToolRegistry discovery and schema export", "[agent][interaction][discovery]" )
{
  TestAppFixture fixture;
  auto &registry = InteractionToolRegistry::instance();
  registry.reset();

  ViewControlService service;
  registry.registerBuiltinTools( &service );

  SECTION( "builtin tools are registered" )
  {
    REQUIRE( registry.toolCount() >= 8 );
    REQUIRE( registry.hasTool( "view:get_state" ) );
    REQUIRE( registry.hasTool( "view:set_extent" ) );
    REQUIRE( registry.hasTool( "view:zoom_to_layer" ) );
    REQUIRE( registry.hasTool( "view:zoom_to_asset" ) );
    REQUIRE( registry.hasTool( "view:fit_all" ) );
    REQUIRE( registry.hasTool( "view:set_scale" ) );
    REQUIRE( registry.hasTool( "roi:set" ) );
    REQUIRE( registry.hasTool( "roi:clear" ) );
    REQUIRE( registry.hasTool( "canvas:draw_roi" ) );
  }

  SECTION( "findTool supports underscore name normalization" )
  {
    auto toolOpt = registry.findTool( "view_get_state" );
    REQUIRE( toolOpt.has_value() );
    REQUIRE( toolOpt->name == "view:get_state" );
    REQUIRE( toolOpt->category == "view" );

    auto roiOpt = registry.findTool( "roi_set" );
    REQUIRE( roiOpt.has_value() );
    REQUIRE( roiOpt->name == "roi:set" );
  }

  SECTION( "exportOpenAiToolDefinitions formats valid OpenAI function array" )
  {
    const Json::Value definitions = registry.exportOpenAiToolDefinitions();
    REQUIRE( definitions.isArray() );
    REQUIRE( definitions.size() >= 8 );

    bool foundSetExtent = false;
    for ( const auto &item : definitions )
    {
      REQUIRE( item.isMember( "type" ) );
      REQUIRE( item["type"].asString() == "function" );
      REQUIRE( item.isMember( "function" ) );
      const Json::Value &func = item["function"];
      REQUIRE( func.isMember( "name" ) );
      REQUIRE( func.isMember( "description" ) );
      REQUIRE( func.isMember( "parameters" ) );

      if ( func["name"].asString() == "view_set_extent" || func["name"].asString() == "view:set_extent" )
      {
        foundSetExtent = true;
        const Json::Value &params = func["parameters"];
        REQUIRE( params.isMember( "type" ) );
        REQUIRE( params["type"].asString() == "object" );
        REQUIRE( params.isMember( "properties" ) );
        REQUIRE( params["properties"].isMember( "bbox" ) );
        REQUIRE( params["properties"].isMember( "extent" ) );
      }
    }
    REQUIRE( foundSetExtent );
  }

  SECTION( "exportSystemPromptCatalog creates Markdown documentation table" )
  {
    const std::string catalog = registry.exportSystemPromptCatalog();
    REQUIRE_FALSE( catalog.empty() );
    REQUIRE( catalog.find( "| Category | Tool Name | Description |" ) != std::string::npos );
    REQUIRE( catalog.find( "`view:set_extent`" ) != std::string::npos );
    REQUIRE( catalog.find( "`roi:set`" ) != std::string::npos );
  }

  SECTION( "dynamic registration and unregistration" )
  {
    InteractionToolDefinition customTool;
    customTool.name = "custom:ping";
    customTool.displayName = "Custom Ping";
    customTool.category = "custom";
    customTool.description = "Test custom tool";
    customTool.inputSchema = Json::Value( Json::objectValue );
    customTool.inputSchema["type"] = "object";
    customTool.inputSchema["properties"]["token"]["type"] = "string";
    customTool.inputSchema["required"].append( "token" );
    customTool.handler = []( const Json::Value & ) {
      Json::Value res( Json::objectValue );
      res["status"] = "success";
      res["pong"] = true;
      return res;
    };

    registry.registerTool( customTool );
    REQUIRE( registry.hasTool( "custom:ping" ) );

    const Json::Value missingRes = registry.execute( "custom:ping", Json::Value( Json::objectValue ) );
    REQUIRE( missingRes["status"].asString() == "error" );
    REQUIRE( missingRes["errorMessage"].asString().find( "Missing required parameter: token" ) != std::string::npos );

    Json::Value validParams( Json::objectValue );
    validParams["token"] = "ok";
    const Json::Value execRes = registry.execute( "custom:ping", validParams );
    REQUIRE( execRes["status"].asString() == "success" );
    REQUIRE( execRes["pong"].asBool() == true );

    REQUIRE( registry.unregisterTool( "custom:ping" ) );
    REQUIRE_FALSE( registry.hasTool( "custom:ping" ) );
  }
}

TEST_CASE( "Interaction tools schema validation and error reporting", "[agent][interaction][validation]" )
{
  TestAppFixture fixture;
  auto &registry = InteractionToolRegistry::instance();
  registry.reset();

  QgsMapCanvas canvas;
  canvas.setDestinationCrs( QgsCoordinateReferenceSystem::fromEpsgId( 3857 ) );
  canvas.setExtent( QgsRectangle( 0, 0, 1000, 1000 ) );

  ViewControlService service( nullptr, &canvas );
  registry.registerBuiltinTools( &service );

  SECTION( "missing required parameters report structured errors" )
  {
    // view:set_scale requires 'scale'
    Json::Value emptyParams( Json::objectValue );
    Json::Value scaleRes = registry.execute( "view:set_scale", emptyParams );
    REQUIRE( scaleRes["status"].asString() == "error" );
    REQUIRE( scaleRes.isMember( "errorMessage" ) );
    REQUIRE_FALSE( scaleRes["errorMessage"].asString().empty() );

    // view:zoom_to_layer requires 'layer_id'
    Json::Value layerRes = registry.execute( "view:zoom_to_layer", emptyParams );
    REQUIRE( layerRes["status"].asString() == "error" );
    REQUIRE( layerRes.isMember( "errorMessage" ) );

    // view:zoom_to_asset requires 'asset_id'
    Json::Value assetRes = registry.execute( "view:zoom_to_asset", emptyParams );
    REQUIRE( assetRes["status"].asString() == "error" );
    REQUIRE( assetRes.isMember( "errorMessage" ) );
  }

  SECTION( "unregistered tool returns error status" )
  {
    Json::Value res = registry.execute( "view:unknown_action", Json::Value() );
    REQUIRE( res["status"].asString() == "error" );
    REQUIRE( res["errorMessage"].asString().find( "not registered" ) != std::string::npos );
  }
}

TEST_CASE( "Invalid extent and coordinate parameters validation", "[agent][interaction][extent]" )
{
  TestAppFixture fixture;
  QgsMapCanvas canvas;
  canvas.setDestinationCrs( QgsCoordinateReferenceSystem::fromEpsgId( 3857 ) );
  canvas.setExtent( QgsRectangle( 0, 0, 1000, 1000 ) );

  ViewControlService service( nullptr, &canvas );

  SECTION( "xmin >= xmax is rejected" )
  {
    Json::Value params( Json::objectValue );
    Json::Value bbox( Json::objectValue );
    bbox["xmin"] = 500.0;
    bbox["ymin"] = 100.0;
    bbox["xmax"] = 200.0; // xmax < xmin!
    bbox["ymax"] = 300.0;
    params["bbox"] = bbox;

    Json::Value res = service.setExtent( params );
    REQUIRE( res["status"].asString() == "error" );
    REQUIRE( res["errorMessage"].asString().find( "Invalid extent parameters" ) != std::string::npos );
  }

  SECTION( "ymin >= ymax is rejected" )
  {
    Json::Value params( Json::objectValue );
    Json::Value bbox( Json::objectValue );
    bbox["xmin"] = 100.0;
    bbox["ymin"] = 600.0;
    bbox["xmax"] = 200.0;
    bbox["ymax"] = 300.0; // ymax < ymin!
    params["bbox"] = bbox;

    Json::Value res = service.setExtent( params );
    REQUIRE( res["status"].asString() == "error" );
  }

  SECTION( "non-numeric and non-finite values are rejected" )
  {
    Json::Value params( Json::objectValue );
    Json::Value bbox( Json::objectValue );
    bbox["xmin"] = "invalid_number";
    bbox["ymin"] = 0.0;
    bbox["xmax"] = 100.0;
    bbox["ymax"] = 100.0;
    params["bbox"] = bbox;

    Json::Value res = service.setExtent( params );
    REQUIRE( res["status"].asString() == "error" );
  }

  SECTION( "invalid scale is rejected" )
  {
    Json::Value zeroScale( Json::objectValue );
    zeroScale["scale"] = 0.0;
    Json::Value resZero = service.setScale( zeroScale );
    REQUIRE( resZero["status"].asString() == "error" );

    Json::Value negScale( Json::objectValue );
    negScale["scale"] = -500.0;
    Json::Value resNeg = service.setScale( negScale );
    REQUIRE( resNeg["status"].asString() == "error" );
  }

  SECTION( "invalid ROI geometry WKT is rejected" )
  {
    Json::Value roiParams( Json::objectValue );
    roiParams["geometry"] = "INVALID_WKT_POLYGON((0 0))";
    Json::Value res = service.setRoi( roiParams );
    REQUIRE( res["status"].asString() == "error" );
  }
}

TEST_CASE( "CRS validation and coordinate transformation", "[agent][interaction][crs]" )
{
  TestAppFixture fixture;
  QgsMapCanvas canvas;
  // Canvas in Web Mercator EPSG:3857
  canvas.setDestinationCrs( QgsCoordinateReferenceSystem::fromEpsgId( 3857 ) );
  canvas.setExtent( QgsRectangle( 0, 0, 10000, 10000 ) );

  ViewControlService service( nullptr, &canvas );

  SECTION( "invalid CRS string is rejected with clear error" )
  {
    Json::Value params( Json::objectValue );
    Json::Value bbox( Json::objectValue );
    bbox["xmin"] = 10.0;
    bbox["ymin"] = 20.0;
    bbox["xmax"] = 30.0;
    bbox["ymax"] = 40.0;
    params["bbox"] = bbox;
    params["crs"] = "EPSG:99999999";

    Json::Value res = service.setExtent( params );
    REQUIRE( res["status"].asString() == "error" );
    REQUIRE( res["errorMessage"].asString().find( "Invalid or unsupported CRS" ) != std::string::npos );
  }

  SECTION( "valid CRS transformation reprojects extent to canvas CRS" )
  {
    // Provide extent in WGS84 (EPSG:4326)
    Json::Value params( Json::objectValue );
    Json::Value bbox( Json::objectValue );
    bbox["xmin"] = 100.0;
    bbox["ymin"] = 20.0;
    bbox["xmax"] = 105.0;
    bbox["ymax"] = 25.0;
    params["bbox"] = bbox;
    params["crs"] = "EPSG:4326";

    Json::Value res = service.setExtent( params );
    REQUIRE( res["status"].asString() == "success" );
    REQUIRE( res["crs"].asString() == "EPSG:3857" );

    // Verify canvas extent was reprojected into 3857 meter coordinates
    const QgsRectangle ext = canvas.extent();
    REQUIRE( ext.xMinimum() > 1000000.0 );
    REQUIRE( ext.xMaximum() > ext.xMinimum() );
    REQUIRE( ext.yMinimum() > 1000000.0 );
    REQUIRE( ext.yMaximum() > ext.yMinimum() );
  }

  SECTION( "ROI set and clear with CRS transformation" )
  {
    Json::Value roiParams( Json::objectValue );
    roiParams["geometry"] = "POLYGON((100 20, 105 20, 105 25, 100 25, 100 20))";
    roiParams["crs"] = "EPSG:4326";

    Json::Value res = service.setRoi( roiParams );
    REQUIRE( res["status"].asString() == "success" );
    REQUIRE( res["crs"].asString() == "EPSG:3857" );
    REQUIRE_FALSE( service.lastRoiWkt().isEmpty() );

    Json::Value state = service.getState();
    REQUIRE( state["status"].asString() == "success" );
    REQUIRE( state.isMember( "roi" ) );
    REQUIRE( state["roi"].isObject() );
    REQUIRE( state["roi"]["crs"].asString() == "EPSG:3857" );

    // Clear ROI
    Json::Value clearRes = service.clearRoi();
    REQUIRE( clearRes["status"].asString() == "success" );
    REQUIRE( service.lastRoiWkt().isEmpty() );

    Json::Value clearedState = service.getState();
    REQUIRE( clearedState["roi"].isNull() );
  }
}

TEST_CASE( "GUI thread safety and cross-thread invocation", "[agent][interaction][threading]" )
{
  TestAppFixture fixture;
  auto canvas = std::make_unique<QgsMapCanvas>();
  canvas->setDestinationCrs( QgsCoordinateReferenceSystem::fromEpsgId( 4326 ) );
  canvas->setExtent( QgsRectangle( 100, 20, 110, 30 ) );

  auto service = std::make_unique<ViewControlService>( nullptr, canvas.get() );

  SECTION( "calling ViewControlService from background thread marshals safely" )
  {
    struct Captured
    {
      Json::Value state;
      Json::Value setExtent;
      Json::Value setScale;
      std::atomic<bool> done{ false };
    };
    auto captured = std::make_unique<Captured>();
    Captured *capturedPtr = captured.get();
    ViewControlService *servicePtr = service.get();

    std::thread worker( [capturedPtr, servicePtr]() {
      // 1. Query state from background thread
      capturedPtr->state = servicePtr->getState();

      // 2. Set extent from background thread
      Json::Value extentParams( Json::objectValue );
      Json::Value bbox( Json::objectValue );
      bbox["xmin"] = 101.0;
      bbox["ymin"] = 21.0;
      bbox["xmax"] = 109.0;
      bbox["ymax"] = 29.0;
      extentParams["bbox"] = bbox;
      capturedPtr->setExtent = servicePtr->setExtent( extentParams );

      // 3. Set scale from background thread
      Json::Value scaleParams( Json::objectValue );
      scaleParams["scale"] = 25000.0;
      capturedPtr->setScale = servicePtr->setScale( scaleParams );

      capturedPtr->done = true;
    } );

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds( 10 );
    while ( !captured->done.load() && std::chrono::steady_clock::now() < deadline )
    {
      QCoreApplication::processEvents( QEventLoop::AllEvents, 50 );
      std::this_thread::sleep_for( std::chrono::milliseconds( 5 ) );
    }
    if ( !captured->done.load() )
    {
      // A marshalling deadlock cannot be joined or cancelled safely through
      // std::thread. Keep the objects it references alive, detach the stuck
      // worker, and fail deterministically instead of hanging the whole suite.
      (void) captured.release();
      (void) service.release();
      (void) canvas.release();
      worker.detach();
      FAIL( "timed out waiting for cross-thread ViewControlService marshalling" );
    }
    worker.join();

    REQUIRE( captured->state["status"].asString() == "success" );
    REQUIRE( captured->state["crs"].asString() == "EPSG:4326" );
    REQUIRE( captured->setExtent["status"].asString() == "success" );
    REQUIRE( captured->setExtent["extent"]["xmin"].asDouble() <= 101.0 );
    REQUIRE( captured->setExtent["extent"]["xmax"].asDouble() >= 109.0 );
    REQUIRE( captured->setScale["status"].asString() == "success" );
    REQUIRE( captured->setScale["scale"].asDouble() > 0.0 );
    REQUIRE( canvas->scale() > 0.0 );
  }
}

TEST_CASE( "ToolCallDispatcher interaction namespace routing and dispatch", "[agent][interaction][dispatcher]" )
{
  TestAppFixture fixture;
  QgsMapCanvas canvas;
  canvas.setDestinationCrs( QgsCoordinateReferenceSystem::fromEpsgId( 4326 ) );
  canvas.setExtent( QgsRectangle( 10, 10, 20, 20 ) );

  ViewControlService service( nullptr, &canvas );
  auto &registry = InteractionToolRegistry::instance();
  registry.reset();
  registry.registerBuiltinTools( &service );

  ToolCallDispatcher dispatcher;
  dispatcher.setInteractionActionHandler(
    [&]( const std::string &name, const Json::Value &args ) {
      return registry.execute( name, args );
    } );

  SECTION( "ToolCallDispatcher classifies view: and roi: actions as ToolCall" )
  {
    Json::Value viewEnvelope( Json::objectValue );
    viewEnvelope["name"] = "view:get_state";
    viewEnvelope["parameters"] = Json::Value( Json::objectValue );

    REQUIRE( dispatcher.classify( viewEnvelope ) == ToolCallClassification::ToolCall );
    REQUIRE( dispatcher.rejectionReason( viewEnvelope ).isEmpty() );

    Json::Value roiEnvelope( Json::objectValue );
    roiEnvelope["name"] = "roi:set";
    Json::Value roiArgs( Json::objectValue );
    roiArgs["geometry"] = "POLYGON((11 11, 15 11, 15 15, 11 15, 11 11))";
    roiEnvelope["parameters"] = roiArgs;

    REQUIRE( dispatcher.classify( roiEnvelope ) == ToolCallClassification::ToolCall );
    REQUIRE( dispatcher.rejectionReason( roiEnvelope ).isEmpty() );
  }

  SECTION( "ToolCallDispatcher dispatches view: and roi: calls synchronously" )
  {
    Json::Value extentEnvelope( Json::objectValue );
    extentEnvelope["name"] = "view:set_extent";
    Json::Value args( Json::objectValue );
    Json::Value bbox( Json::objectValue );
    bbox["xmin"] = 12.0;
    bbox["ymin"] = 12.0;
    bbox["xmax"] = 18.0;
    bbox["ymax"] = 18.0;
    args["bbox"] = bbox;
    extentEnvelope["parameters"] = args;

    const Json::Value result = dispatcher.dispatchAndAwait( extentEnvelope );
    REQUIRE( result["status"].asString() == "success" );
    REQUIRE( result["crs"].asString() == "EPSG:4326" );
    REQUIRE( canvas.extent().contains( QgsRectangle( 12.0, 12.0, 18.0, 18.0 ) ) );
  }

  SECTION( "ToolCallDispatcher preserves legacy canvas:draw_roi compatibility" )
  {
    Json::Value canvasEnvelope( Json::objectValue );
    canvasEnvelope["name"] = "canvas:draw_roi";
    Json::Value args( Json::objectValue );
    args["geometry"] = "POLYGON((12 12, 14 12, 14 14, 12 14, 12 12))";
    canvasEnvelope["parameters"] = args;

    const Json::Value result = dispatcher.dispatchAndAwait( canvasEnvelope );
    REQUIRE( result["status"].asString() == "success" );
    REQUIRE_FALSE( service.lastRoiWkt().isEmpty() );
  }
}

TEST_CASE( "MCP Server interaction tool discovery and schemas", "[agent][interaction][mcp]" )
{
  TestAppFixture fixture;
  QgsMapCanvas canvas;
  canvas.setDestinationCrs( QgsCoordinateReferenceSystem::fromEpsgId( 4326 ) );
  ViewControlService service( nullptr, &canvas );

  auto &registry = InteractionToolRegistry::instance();
  registry.reset();
  registry.registerBuiltinTools( &service );

  TestInteractionMcpServer mcpServer;

  SECTION( "MCP list_interaction_tools returns registered GIS tools" )
  {
    const QVariantMap listRes = mcpServer.testListInteractionTools();
    REQUIRE( listRes.contains( "tools" ) );
    const QVariantList tools = listRes["tools"].toList();
    REQUIRE( tools.size() >= 8 );

    bool foundGetState = false;
    for ( const QVariant &t : tools )
    {
      const QVariantMap map = t.toMap();
      if ( map["name"].toString() == "view:get_state" )
      {
        foundGetState = true;
        REQUIRE( map["category"].toString() == "view" );
        REQUIRE( map.contains( "inputSchema" ) );
      }
    }
    REQUIRE( foundGetState );
  }

  SECTION( "MCP get_interaction_schema returns parameter schema" )
  {
    const QVariantMap schemaRes = mcpServer.testGetInteractionSchema( "view:set_extent" );
    REQUIRE( schemaRes["name"].toString() == "view:set_extent" );
    REQUIRE( schemaRes.contains( "inputSchema" ) );
    const QVariantMap schemaMap = schemaRes["inputSchema"].toMap();
    REQUIRE( schemaMap.contains( "properties" ) );
    const QVariantMap props = schemaMap["properties"].toMap();
    REQUIRE( props.contains( "bbox" ) );
    REQUIRE( props.contains( "extent" ) );
  }

  SECTION( "MCP get_interaction_schema throws for unknown tool" )
  {
    REQUIRE_THROWS( mcpServer.testGetInteractionSchema( "unknown:tool_name" ) );
  }
}

TEST_CASE( "InteractionToolRegistry data tools execution (#312)", "[agent][interaction][data]" )
{
  TestAppFixture fixture;
  auto &registry = InteractionToolRegistry::instance();
  registry.reset();

  ViewControlService service;
  registry.registerBuiltinTools( &service );

  SECTION( "data tools are registered and underscore normalized" )
  {
    REQUIRE( registry.hasTool( "data:list_layers" ) );
    REQUIRE( registry.hasTool( "data:describe_dataset" ) );
    REQUIRE( registry.hasTool( "data:get_lineage" ) );

    auto listLayersOpt = registry.findTool( "data_list_layers" );
    REQUIRE( listLayersOpt.has_value() );
    REQUIRE( listLayersOpt->name == "data:list_layers" );
    REQUIRE( listLayersOpt->category == "data" );

    auto describeOpt = registry.findTool( "data_describe_dataset" );
    REQUIRE( describeOpt.has_value() );
    REQUIRE( describeOpt->name == "data:describe_dataset" );

    auto lineageOpt = registry.findTool( "data_get_lineage" );
    REQUIRE( lineageOpt.has_value() );
    REQUIRE( lineageOpt->name == "data:get_lineage" );
  }

  SECTION( "data:list_layers and data:describe_dataset execute successfully" )
  {
    // Create a temporary memory layer in project
    auto *layer = new QgsVectorLayer( "Point?crs=EPSG:4326&field=name:string", "test_data_layer", "memory" );
    QgsProject::instance()->addMapLayer( layer );

    // Test execute data:list_layers (and data_list_layers)
    Json::Value listRes = registry.execute( "data_list_layers", Json::Value( Json::objectValue ) );
    REQUIRE( listRes.isMember( "status" ) );
    REQUIRE( listRes["status"].asString() == "success" );
    REQUIRE( listRes.isMember( "layers" ) );
    REQUIRE( listRes["layers"].isArray() );
    REQUIRE( listRes["layers"].size() >= 1 );

    // Test execute data:describe_dataset
    Json::Value descParams( Json::objectValue );
    descParams["layer_id"] = "test_data_layer";
    Json::Value descRes = registry.execute( "data:describe_dataset", descParams );
    REQUIRE( descRes.isMember( "status" ) );
    REQUIRE( descRes["status"].asString() == "success" );
    REQUIRE( descRes.isMember( "name" ) );
    REQUIRE( descRes["name"].asString() == "test_data_layer" );
    REQUIRE( descRes.isMember( "crs" ) );
    REQUIRE( descRes["crs"].asString() == "EPSG:4326" );
    REQUIRE( descRes.isMember( "geometry_type" ) );
    REQUIRE( descRes["geometry_type"].asString() == "Point" );

    QgsProject::instance()->removeMapLayer( layer->id() );
  }
}

TEST_CASE( "InteractionToolRegistry normalizes multi-colon tool names", "[agent][interaction_tools]" )
{
  TestAppFixture fixture;
  auto &registry = InteractionToolRegistry::instance();
  registry.reset();

  InteractionToolDefinition tool;
  tool.name = "gdal:sub:tool";
  tool.category = "gdal";
  tool.description = "Multi-colon test tool";
  tool.handler = []( const Json::Value & ) { return Json::Value( Json::objectValue ); };
  registry.registerTool( tool );

  const Json::Value defs = registry.exportOpenAiToolDefinitions();
  bool found = false;
  for ( const auto &item : defs )
  {
    if ( item["function"]["name"].asString() == "gdal_sub_tool" )
    {
      found = true;
      break;
    }
  }
  REQUIRE( found );
}


TEST_CASE( "data tools are backed by the DataManager catalog headless (#688)",
           "[agent][interaction][data]" )
{
  TestAppFixture fixture;
  auto &registry = InteractionToolRegistry::instance();
  registry.reset();

  // A committed temp raster in the DataManager catalog; NO QgsProject layer.
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const QString path = dir.filePath( QStringLiteral( "headless_scene.tif" ) );
  std::vector<std::vector<float>> bands( 2, std::vector<float>( 4, 7.0f ) );
  std::array<double, 6> gt = { 0, 1, 0, 0, 0, -1 };
  QString err;
  REQUIRE( writeGdalOutput( path, 2, 2, bands, gt, QStringLiteral( "EPSG:4326" ), &err ) );

  sicnu::data::DataManager manager;
  sicnu::data::RegisterRequest request;
  request.source.providerKey = QStringLiteral( "gdal" );
  request.source.canonicalSource = path;
  const auto registered = manager.registerSource( request );
  REQUIRE_FALSE( registered.assetId.isNull() );

  QgsProject::instance()->removeAllMapLayers();

  ViewControlService service;
  registry.registerBuiltinTools( &service, nullptr, &manager );

  SECTION( "data:list_layers reports catalog assets with empty QgsProject" )
  {
    Json::Value listRes = registry.execute( "data_list_layers", Json::Value( Json::objectValue ) );
    REQUIRE( listRes["status"].asString() == "success" );
    REQUIRE( listRes["layers"].size() == 1 );
    const Json::Value &layer = listRes["layers"][0];
    CHECK( layer["assetId"].asString() == registered.assetId.toString().toStdString() );
    CHECK( layer["revision"].asUInt64() == 1 );
    CHECK( layer["kind"].asString() == "raster" );
    CHECK( layer["bandCount"].asInt() == 2 );
    CHECK( layer["path"].asString() == path.toStdString() );
    CHECK_FALSE( layer.isMember( "displayed" ) );
  }

  SECTION( "data:describe_dataset describes the asset by id without a map layer" )
  {
    Json::Value descParams( Json::objectValue );
    descParams["layer_id"] = registered.assetId.toString().toStdString();
    Json::Value descRes = registry.execute( "data:describe_dataset", descParams );
    REQUIRE( descRes["status"].asString() == "success" );
    CHECK( descRes["assetId"].asString() == registered.assetId.toString().toStdString() );
    CHECK( descRes["width"].asInt() == 2 );
    CHECK( descRes["height"].asInt() == 2 );
    CHECK( descRes["band_count"].asInt() == 2 );
    CHECK( descRes["crs"].asString() == "EPSG:4326" );
    REQUIRE( descRes["bands"].size() == 2 );
  }

  SECTION( "a displayed layer for the same source merges instead of duplicating" )
  {
    auto *layer = new QgsRasterLayer( path, QStringLiteral( "headless_scene" ) );
    REQUIRE( layer->isValid() );
    QgsProject::instance()->addMapLayer( layer );

    Json::Value listRes = registry.execute( "data_list_layers", Json::Value( Json::objectValue ) );
    REQUIRE( listRes["status"].asString() == "success" );
    // One catalog row enriched with display state, not a second row.
    REQUIRE( listRes["layers"].size() == 1 );
    CHECK( listRes["layers"][0]["displayed"].asBool() );
    CHECK( listRes["layers"][0]["layerId"].asString() == layer->id().toStdString() );

    QgsProject::instance()->removeMapLayer( layer->id() );
  }

  QgsProject::instance()->removeAllMapLayers();
}
