#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>

#include "python/qgis_python.h"
#include "python/sicnu_python_api.h"
#include "python/sicnu_python_runner.h"
#include "python/sicnu_app_interface.h"
#include "python/isolated/python_plugin_adapter.h"
#include "python_ipc_server.h"
#include "python_worker_process.h"
#include "app_interface_bridge.h"
#include "python_worker_process_pool.h"
#include "plugin_host.h"
#include "processing/framework/algorithm_engine.h"
#include "processing/framework/atomic_algorithm_registry.h"
#include "operators/framework/json_params_converter.h"

#include <QEventLoop>
#include <QTimer>

#include "active_view_host.h"
#include "project_context.h"
#include "data/data_manager.h"
#include "data/asset_types.h"

#include <qgsapplication.h>
#include <qgsproject.h>
#include <qgsrasterlayer.h>
#include <qgsmapcanvas.h>
#include <qgslayertreeview.h>
#include <qgsmessagebar.h>

#include <QMainWindow>
#include <QMenuBar>
#include <QDir>
#include <QFileInfo>
#include <QMap>
#include <QTemporaryDir>

#include <vector>
#include <gdal.h>
#include <cpl_conv.h>
#include <QJsonObject>

// Synthesise a small GeoTIFF per distinct `relative` path and cache it for the
// process lifetime, so the test does not depend on a committed sample raster
// under data/samples/.
static QString syntheticSample( const QString &relative )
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
    (void) GDALRasterIO( band, GF_Write, 0, row, W, 1, line.data(), W, 1, GDT_Float32, 0, 0 );
  GDALClose( ds );
  cache.insert( relative, path );
  return path;
}

static QString fixturePath( const QString &relativePath )
{
  // Sample rasters under data/samples/ are no longer committed; redirect those
  // to a synthesised GeoTIFF. Other paths (plugins/, etc.) resolve normally.
  if ( relativePath.startsWith( QLatin1String( "samples/" ) ) ||
       relativePath == QLatin1String( "phr_xs.tif" ) )
  {
    return syntheticSample( relativePath );
  }
  return QDir( QString::fromUtf8( TEST_DATA_DIR ) ).filePath( relativePath );
}

int main( int argc, char *argv[] )
{
  QgsApplication application( argc, argv, true );
  QgsApplication::initQgis();
  const int result = Catch::Session().run( argc, argv );
  QgsProject::instance()->clear();
  QgsApplication::exitQgis();
  return result;
}

TEST_CASE( "SicnuAppInterface implements QgisInterface facade", "[python][iface]" )
{
  REQUIRE( QgisPython::instance().initialize() );

  QMainWindow mainWindow;
  QgsMapCanvas canvas;
  QgsMessageBar messageBar;
  ActiveViewHost host( &canvas, nullptr, nullptr, nullptr, nullptr,
                       sicnu::display::DisplayViewId(), &mainWindow );
  host.setMessageBar( &messageBar );

  SicnuAppInterface iface( &mainWindow, &host, nullptr );

  CHECK( iface.mainWindow() == &mainWindow );
  CHECK( iface.mapCanvas() == &canvas );
  CHECK( iface.messageBar() == &messageBar );
  CHECK( iface.activeViewHost() == &host );
  CHECK( iface.pluginMenu() != nullptr );
  CHECK( iface.pluginToolBar() != nullptr );

  QAction testAction( QStringLiteral( "Test Plugin Action" ), &mainWindow );
  iface.addPluginToMenu( QStringLiteral( "Test Submenu" ), &testAction );
  CHECK( iface.addToolBarIcon( &testAction ) == 0 );
}

TEST_CASE( "SicnuAppInterface injected plugin menu takes priority over lazy menuBar creation", "[python][iface]" )
{
  REQUIRE( QgisPython::instance().initialize() );

  QMainWindow mainWindow;
  SicnuAppInterface iface( &mainWindow, nullptr, nullptr );

  QMenu injectedMenu( QStringLiteral( "插件" ) );
  iface.setPluginMenu( &injectedMenu );

  CHECK( iface.pluginMenu() == &injectedMenu );
  // The lazy QMainWindow::menuBar() fallback must not run when a menu is
  // injected: the real menu bar stays empty.
  CHECK( mainWindow.menuBar()->actions().isEmpty() );
}

TEST_CASE( "PluginHost scans and loads Python plugin directory", "[python][plugin_host]" )
{
  REQUIRE( QgisPython::instance().initialize() );

  QMainWindow mainWindow;
  QgsMapCanvas canvas;
  QgsLayerTreeView treeView;
  QgsMessageBar messageBar;
  ActiveViewHost host( &canvas, &treeView, nullptr, nullptr, nullptr,
                       sicnu::display::DisplayViewId(), &mainWindow );
  host.setMessageBar( &messageBar );

  SicnuAppInterface iface( &mainWindow, &host, nullptr );
  PluginHost pluginHost( 2 );
  pluginHost.setAppInterface( &iface );

  const QString pluginDir = fixturePath( QStringLiteral( "plugins" ) );
  pluginHost.loadPlugins( pluginDir );

  CHECK( pluginHost.isPluginLoaded( QStringLiteral( "Sample Python Plugin" ) ) );
  CHECK( pluginHost.loadedPlugins().contains( QStringLiteral( "Sample Python Plugin" ) ) );

  SicnuPluginInterface *plugin = pluginHost.plugin( QStringLiteral( "Sample Python Plugin" ) );
  REQUIRE( plugin != nullptr );
  CHECK( plugin->name() == QStringLiteral( "Sample Python Plugin" ) );
  CHECK( plugin->version() == QStringLiteral( "1.0" ) );

  pluginHost.unloadAll();
  CHECK_FALSE( pluginHost.isPluginLoaded( QStringLiteral( "Sample Python Plugin" ) ) );
}

TEST_CASE( "PythonWorkerProcess & PythonIpcServer start subprocess and achieve Ping/Pong handshake", "[python][isolated]" )
{
  using namespace sicnu::python::isolated;

  PythonIpcServer server;
  QString socketName = QString( "sicnu_py_test_%1" ).arg( QCoreApplication::applicationPid() );

  REQUIRE( server.listen( socketName ) );
  REQUIRE( server.isListening() );

  PythonWorkerProcess worker;
  QString scriptPath = QDir( QString::fromUtf8( TEST_DATA_DIR ) ).filePath( QStringLiteral( "../src/python/scripts/worker_daemon.py" ) );

  REQUIRE( worker.startWorker( socketName, QString(), scriptPath ) );
  REQUIRE( worker.isRunning() );

  // Wait for client connection
  QEventLoop loop;
  QObject::connect( &server, &PythonIpcServer::clientConnected, &loop, &QEventLoop::quit );
  QTimer::singleShot( 5000, &loop, &QEventLoop::quit );
  loop.exec();

  // Send ping request
  bool receivedPong = false;
  QJsonObject pingParams;
  server.sendRequest( QStringLiteral( "ping" ), pingParams, [&]( const QJsonObject &result, bool isErr ) {
    if ( !isErr && result[QStringLiteral( "status" )].toString() == QStringLiteral( "pong" ) )
    {
      receivedPong = true;
    }
    loop.quit();
  } );

  QTimer::singleShot( 5000, &loop, &QEventLoop::quit );
  loop.exec();

  CHECK( receivedPong );

  // Test unknown method error (must NOT return status: ok)
  bool receivedUnknownError = false;
  server.sendRequest( QStringLiteral( "non_existent_method" ), QJsonObject(), [&]( const QJsonObject &result, bool isErr ) {
    if ( isErr && result.contains( QStringLiteral( "message" ) ) && result[QStringLiteral( "message" )].toString().contains( QStringLiteral( "Method not found" ) ) )
    {
      receivedUnknownError = true;
    }
    loop.quit();
  } );
  QTimer::singleShot( 5000, &loop, &QEventLoop::quit );
  loop.exec();
  CHECK( receivedUnknownError );

  // Test processing.execute_algorithm with an unknown algorithm id
  bool receivedUnknownAlgoError = false;
  QJsonObject unknownAlgoParams;
  unknownAlgoParams[QStringLiteral( "id" )] = QStringLiteral( "py:nonexistent" );
  server.sendRequest( QStringLiteral( "processing.execute_algorithm" ), unknownAlgoParams, [&]( const QJsonObject &result, bool isErr ) {
    if ( isErr && result.contains( QStringLiteral( "message" ) ) && result[QStringLiteral( "message" )].toString().contains( QStringLiteral( "Unknown algorithm" ) ) )
    {
      receivedUnknownAlgoError = true;
    }
    loop.quit();
  } );
  QTimer::singleShot( 5000, &loop, &QEventLoop::quit );
  loop.exec();
  CHECK( receivedUnknownAlgoError );

  worker.stopWorker();
  server.close();
}

TEST_CASE( "PythonIpcServer sendRequestAndAwait correlates responses and fails fast without a client", "[python][isolated][await]" )
{
  using namespace sicnu::python::isolated;

  SECTION( "No client connected fails immediately" )
  {
    PythonIpcServer server;
    QJsonObject result;
    bool isError = false;
    CHECK( server.sendRequestAndAwait( QStringLiteral( "ping" ), QJsonObject(), result, isError, 1000 )
           == AwaitStatus::NoClient );
  }

  SECTION( "Real worker round trip and error passthrough" )
  {
    PythonIpcServer server;
    QString socketName = QString( "sicnu_py_await_%1" ).arg( QCoreApplication::applicationPid() );
    REQUIRE( server.listen( socketName ) );

    PythonWorkerProcess worker;
    QString scriptPath = QDir( QString::fromUtf8( TEST_DATA_DIR ) ).filePath( QStringLiteral( "../src/python/scripts/worker_daemon.py" ) );
    REQUIRE( worker.startWorker( socketName, QString(), scriptPath ) );

    QEventLoop loop;
    QObject::connect( &server, &PythonIpcServer::clientConnected, &loop, &QEventLoop::quit );
    QTimer::singleShot( 5000, &loop, &QEventLoop::quit );
    loop.exec();

    QJsonObject result;
    bool isError = false;
    CHECK( server.sendRequestAndAwait( QStringLiteral( "ping" ), QJsonObject(), result, isError, 5000 )
           == AwaitStatus::Ok );
    CHECK( !isError );
    CHECK( result[QStringLiteral( "status" )].toString() == QStringLiteral( "pong" ) );

    QJsonObject errResult;
    bool errIsError = false;
    CHECK( server.sendRequestAndAwait( QStringLiteral( "non_existent_method" ), QJsonObject(), errResult, errIsError, 5000 )
           == AwaitStatus::Ok );
    CHECK( errIsError );
    CHECK( errResult[QStringLiteral( "message" )].toString().contains( QStringLiteral( "Method not found" ) ) );

    worker.stopWorker();
    server.close();
  }
}

TEST_CASE( "PythonAppInterfaceProxy registers UI action over IPC and routes click callbacks", "[python][isolated][ui]" )
{
  using namespace sicnu::python::isolated;

  PythonIpcServer server;
  QString socketName = QString( "sicnu_py_ui_%1" ).arg( QCoreApplication::applicationPid() );

  REQUIRE( server.listen( socketName ) );

  QMenu parentMenu;
  AppInterfaceBridge bridge( nullptr, nullptr, &parentMenu );
  bridge.bindIpcServer( &server );

  PythonWorkerProcess worker;
  // EN-24-F08: the worker's test-only ui.test_register_action surface is
  // gated behind this opt-in flag (forwarded through the spawn allowlist).
  qputenv( "SICNU_WORKER_TEST_UI", "1" );
  QString scriptPath = QDir( QString::fromUtf8( TEST_DATA_DIR ) ).filePath( QStringLiteral( "../src/python/scripts/worker_daemon.py" ) );

  REQUIRE( worker.startWorker( socketName, QString(), scriptPath ) );

  QEventLoop loop;
  QObject::connect( &server, &PythonIpcServer::clientConnected, &loop, &QEventLoop::quit );
  QTimer::singleShot( 5000, &loop, &QEventLoop::quit );
  loop.exec();

  // Ask Python worker to register a test UI action
  bool actionRegistered = false;
  QJsonObject params;
  params[QStringLiteral( "callback_id" )] = QStringLiteral( "cb_ui_test_001" );

  server.sendRequest( QStringLiteral( "ui.test_register_action" ), params, [&]( const QJsonObject &result, bool isErr ) {
    if ( !isErr )
    {
      actionRegistered = true;
    }
    loop.quit();
  } );

  QTimer::singleShot( 5000, &loop, &QEventLoop::quit );
  loop.exec();

  CHECK( actionRegistered );
  CHECK( bridge.registeredActionCount() == 1 );
  CHECK( parentMenu.actions().size() == 1 );

  // Trigger C++ action click to verify RPC callback to Python
  bool callbackTriggered = false;
  QObject::connect( &bridge, &AppInterfaceBridge::actionTriggered, [&]( const QString &cbId ) {
    if ( cbId == QStringLiteral( "cb_ui_test_001" ) )
    {
      callbackTriggered = true;
    }
  } );

  QAction *action = parentMenu.actions().first();
  action->trigger();

  CHECK( callbackTriggered );

  worker.stopWorker();
  server.close();
}

TEST_CASE( "PythonWorkerProcessPool detects worker crash and auto-heals pre-warmed worker process", "[python][isolated][fault]" )
{
  using namespace sicnu::python::isolated;

  QString scriptPath = QDir( QString::fromUtf8( TEST_DATA_DIR ) ).filePath( QStringLiteral( "../src/python/scripts/worker_daemon.py" ) );

  PythonWorkerProcessPool pool( 2 );
  REQUIRE( pool.initialize( QString(), scriptPath ) );

  QEventLoop loop;
  QTimer::singleShot( 500, &loop, &QEventLoop::quit );
  loop.exec();

  WorkerNode *node = nullptr;
  for ( int i = 0; i < 50; ++i )
  {
    node = pool.acquireWorker();
    if ( node )
      break;
    QEventLoop waitLoop;
    QTimer::singleShot( 100, &waitLoop, &QEventLoop::quit );
    waitLoop.exec();
  }
  REQUIRE( node != nullptr );
  REQUIRE( node->server != nullptr );
  REQUIRE( node->server->hasClient() );

  int targetId = node->id;
  bool crashDetected = false;
  bool autoHealed = false;

  QEventLoop faultLoop;

  QObject::connect( &pool, &PythonWorkerProcessPool::workerCrashed, [&]( int id, const QString &reason ) {
    Q_UNUSED( reason );
    if ( id == targetId )
    {
      crashDetected = true;
    }
  } );

  QObject::connect( &pool, &PythonWorkerProcessPool::workerRestarted, [&]( int id ) {
    if ( id == targetId )
    {
      autoHealed = true;
      faultLoop.quit();
    }
  } );

  // Send crash_test command to simulate crash/segfault
  QJsonObject crashParams;
  node->server->sendRequest( QStringLiteral( "crash_test" ), crashParams );

  QTimer::singleShot( 6000, &faultLoop, &QEventLoop::quit );
  faultLoop.exec();

  CHECK( crashDetected );
  CHECK( autoHealed );
  CHECK( pool.activeWorkerCount() == 2 );

  pool.disconnect();
  pool.shutdown();
}

TEST_CASE( "PythonWorkerProcessPool re-dispatches in-flight request after worker crash", "[python][isolated][fault][recovery]" )
{
  using namespace sicnu::python::isolated;

  QString scriptPath = QDir( QString::fromUtf8( TEST_DATA_DIR ) ).filePath( QStringLiteral( "../src/python/scripts/worker_daemon.py" ) );

  PythonWorkerProcessPool pool( 2 );
  REQUIRE( pool.initialize( QString(), scriptPath ) );

  QEventLoop loop;
  QTimer::singleShot( 500, &loop, &QEventLoop::quit );
  loop.exec();

  WorkerNode *node = nullptr;
  for ( int i = 0; i < 50; ++i )
  {
    node = pool.acquireWorker();
    if ( node )
      break;
    QEventLoop waitLoop;
    QTimer::singleShot( 100, &waitLoop, &QEventLoop::quit );
    waitLoop.exec();
  }
  REQUIRE( node != nullptr );
  REQUIRE( node->server != nullptr );
  REQUIRE( node->server->hasClient() );

  const int targetId = node->id;
  bool crashDetected = false;
  int restarts = 0;
  QEventLoop faultLoop;

  QObject::connect( &pool, &PythonWorkerProcessPool::workerCrashed, [&]( int id, const QString & ) {
    if ( id == targetId )
      crashDetected = true;
  } );
  QObject::connect( &pool, &PythonWorkerProcessPool::workerRestarted, [&]( int id ) {
    if ( id == targetId )
      ++restarts;
  } );

  // crash_test never answers: the request is still in flight when the worker
  // dies, so the pool must re-dispatch it to the restarted worker. That second
  // worker also crashes on crash_test, exhausting the retry budget, and the
  // original callback finally receives an error response.
  int callbackCalls = 0;
  bool callbackIsError = false;
  node->server->sendRequest( QStringLiteral( "crash_test" ), QJsonObject(),
    [&]( const QJsonObject &, bool isError ) {
      ++callbackCalls;
      callbackIsError = isError;
      faultLoop.quit();
    } );

  QTimer::singleShot( 15000, &faultLoop, &QEventLoop::quit );
  faultLoop.exec();

  CHECK( crashDetected );
  CHECK( restarts == 2 ); // original crash + crash of the re-dispatched request
  CHECK( callbackCalls == 1 );
  CHECK( callbackIsError ); // retries exhausted -> terminal error, not a hang
  CHECK( pool.poolHealth().totalRestarts == 2 );
  CHECK( pool.activeWorkerCount() == 2 );

  pool.disconnect();
  pool.shutdown();
}

TEST_CASE( "PythonPluginAdapter initializes and unloads Python plugin over PythonWorkerProcessPool out-of-process IPC", "[python][adapter][isolated]" )
{
  using namespace sicnu::python::isolated;

  QString scriptPath = QDir( QString::fromUtf8( TEST_DATA_DIR ) ).filePath( QStringLiteral( "../src/python/scripts/worker_daemon.py" ) );

  PythonWorkerProcessPool pool( 2 );
  REQUIRE( pool.initialize( QString(), scriptPath ) );

  QEventLoop loop;
  QTimer::singleShot( 500, &loop, &QEventLoop::quit );
  loop.exec();

  QMainWindow mainWindow;
  QgsMapCanvas canvas;
  QgsMessageBar messageBar;
  ActiveViewHost host( &canvas, nullptr, nullptr, nullptr, nullptr,
                       sicnu::display::DisplayViewId(), &mainWindow );
  host.setMessageBar( &messageBar );

  SicnuAppInterface iface( &mainWindow, &host, nullptr );

  const QString pluginDir = fixturePath( QStringLiteral( "plugins/sample_plugin" ) );
  sicnu::data::DataManager *dataManager = iface.projectContext() ? &iface.projectContext()->dataManager() : nullptr;
  PythonPluginAdapter adapter( pluginDir,
                               QStringLiteral( "sample_plugin" ),
                               QStringLiteral( "Sample Python Plugin" ),
                               QStringLiteral( "Sample Description" ),
                               QStringLiteral( "1.0" ),
                               dataManager,
                               iface.pluginMenu(),
                               iface.activeViewHost(),
                               &pool );

  REQUIRE( adapter.initialize( &iface ) );

  // Unload plugin
  adapter.unload();

  pool.disconnect();
  pool.shutdown();
}

TEST_CASE( "PythonAppInterfaceProxy handles catalog.get_active_layer, canvas.get_state, ui.push_message_bar over IPC", "[python][isolated][api]" )
{
  using namespace sicnu::python::isolated;

  PythonIpcServer server;
  QMenu parentMenu;
  QgsMapCanvas canvas;
  QgsMessageBar messageBar;
  ActiveViewHost activeViewHost( &canvas, nullptr, nullptr, nullptr, nullptr, sicnu::display::DisplayViewId(), nullptr );
  activeViewHost.setMessageBar( &messageBar );

  AppInterfaceBridge bridge( nullptr, &activeViewHost, &parentMenu );
  bridge.bindIpcServer( &server );

  // Test canvas.get_state IPC message handling
  QJsonObject canvasMsg;
  canvasMsg[QStringLiteral( "method" )] = QStringLiteral( "canvas.get_state" );
  canvasMsg[QStringLiteral( "id" )] = 101;
  bridge.handleIpcMessage( canvasMsg );

  // Test ui.push_message_bar IPC message handling (string + int level passthrough)
  QJsonObject msgBarMsg;
  msgBarMsg[QStringLiteral( "method" )] = QStringLiteral( "ui.push_message_bar" );
  msgBarMsg[QStringLiteral( "id" )] = 102;
  QJsonObject msgParams;
  msgParams[QStringLiteral( "title" )] = QStringLiteral( "Test Title" );
  msgParams[QStringLiteral( "text" )] = QStringLiteral( "Test Text" );
  msgParams[QStringLiteral( "level" )] = QStringLiteral( "warning" );
  msgBarMsg[QStringLiteral( "params" )] = msgParams;
  bridge.handleIpcMessage( msgBarMsg );

  QJsonObject msgBarMsgInt;
  msgBarMsgInt[QStringLiteral( "method" )] = QStringLiteral( "ui.push_message_bar" );
  msgBarMsgInt[QStringLiteral( "id" )] = 105;
  QJsonObject msgParamsInt;
  msgParamsInt[QStringLiteral( "title" )] = QStringLiteral( "Critical Title" );
  msgParamsInt[QStringLiteral( "text" )] = QStringLiteral( "Critical Text" );
  msgParamsInt[QStringLiteral( "level" )] = static_cast<int>( Qgis::MessageLevel::Critical );
  msgBarMsgInt[QStringLiteral( "params" )] = msgParamsInt;
  bridge.handleIpcMessage( msgBarMsgInt );

  // Test catalog.get_active_layer IPC message handling
  QJsonObject layerMsg;
  layerMsg[QStringLiteral( "method" )] = QStringLiteral( "catalog.get_active_layer" );
  layerMsg[QStringLiteral( "id" )] = 103;
  bridge.handleIpcMessage( layerMsg );

  // Test processing.register_algorithm IPC message handling
  QJsonObject regAlgoMsg;
  regAlgoMsg[QStringLiteral( "method" )] = QStringLiteral( "processing.register_algorithm" );
  regAlgoMsg[QStringLiteral( "id" )] = 104;
  QJsonObject algoParams;
  algoParams[QStringLiteral( "id" )] = QStringLiteral( "py:test_ndvi" );
  algoParams[QStringLiteral( "name" )] = QStringLiteral( "Test Python NDVI" );
  algoParams[QStringLiteral( "group" )] = QStringLiteral( "Python Plugins" );
  regAlgoMsg[QStringLiteral( "params" )] = algoParams;
  bridge.handleIpcMessage( regAlgoMsg );

  auto foundAlgo = sicnu::processing::AtomicAlgorithmRegistry::instance().findAdapter( "py:test_ndvi" );
  CHECK( foundAlgo != nullptr );
  if ( foundAlgo )
  {
    CHECK( foundAlgo->descriptor().displayName == "Test Python NDVI" );
  }

  CHECK( bridge.registeredActionCount() == 0 );
}

TEST_CASE( "AppInterfaceBridge consolidates QGIS query routing and JSON serialization", "[python][bridge]" )
{
  sicnu::python::isolated::AppInterfaceBridge bridge;

  SECTION( "Null ActiveViewHost produces clean fallback summaries" )
  {
    auto layerSummary = bridge.getActiveLayerSummary();
    CHECK( !layerSummary.isValid );
    QJsonObject layerJson = layerSummary.toJsonObject();
    CHECK( layerJson[QStringLiteral( "status" )].toString() == QStringLiteral( "no_active_layer" ) );

    auto canvasSummary = bridge.getCanvasViewportSummary();
    CHECK( !canvasSummary.isValid );
    QJsonObject canvasJson = canvasSummary.toJsonObject();
    CHECK( canvasJson[QStringLiteral( "status" )].toString() == QStringLiteral( "no_canvas" ) );

    CHECK( bridge.activeLayer() == nullptr );
    CHECK_FALSE( bridge.openPath( QStringLiteral( "" ) ) );
    CHECK_FALSE( bridge.pushMessageBarAlert( QStringLiteral( "Title" ), QStringLiteral( "Message" ) ) );
    CHECK_FALSE( bridge.pushMessageBarAlert( QStringLiteral( "Title" ), QStringLiteral( "Message" ),
                                             static_cast<int>( Qgis::MessageLevel::Warning ) ) );
  }

  SECTION( "ActiveViewHost integration maps queries correctly" )
  {
    QgsMapCanvas canvas;
    ActiveViewHost host( &canvas, nullptr, nullptr, nullptr, nullptr,
                         sicnu::display::DisplayViewId(), nullptr );
    bridge.setActiveViewHost( &host );
    CHECK( bridge.activeViewHost() == &host );

    auto canvasSummary = bridge.getCanvasViewportSummary();
    CHECK( canvasSummary.isValid );
    QJsonObject canvasJson = canvasSummary.toJsonObject();
    CHECK( canvasJson[QStringLiteral( "status" )].toString() == QStringLiteral( "ok" ) );
    CHECK( canvasJson.contains( QStringLiteral( "extent" ) ) );
    CHECK( canvasJson.contains( QStringLiteral( "scale" ) ) );
  }

  SECTION( "Host without canvas yields no_canvas status" )
  {
    ActiveViewHost host( nullptr, nullptr, nullptr, nullptr, nullptr,
                         sicnu::display::DisplayViewId(), nullptr );
    bridge.setActiveViewHost( &host );
    auto canvasSummary = bridge.getCanvasViewportSummary();
    CHECK( !canvasSummary.isValid );
    CHECK( canvasSummary.toJsonObject()[QStringLiteral( "status" )].toString()
           == QStringLiteral( "no_canvas" ) );
  }

  SECTION( "dispatchIpcMessage handles JSON-RPC request and response payload generation headlessly (ADR 0025)" )
  {
    sicnu::data::DataManager dataManager;
    bridge.setDataManager( &dataManager );

    QJsonObject req;
    req[QStringLiteral( "method" )] = QStringLiteral( "catalog.get_active_layer" );
    QJsonObject res;
    CHECK( bridge.dispatchIpcMessage( req, res ) );
    CHECK( res[QStringLiteral( "status" )].toString() == QStringLiteral( "no_active_layer" ) );

    QJsonObject reqCanvas;
    reqCanvas[QStringLiteral( "method" )] = QStringLiteral( "canvas.get_state" );
    QJsonObject resCanvas;
    CHECK( bridge.dispatchIpcMessage( reqCanvas, resCanvas ) );
    CHECK( resCanvas[QStringLiteral( "status" )].toString() == QStringLiteral( "no_canvas" ) );

    QJsonObject reqUnknown;
    reqUnknown[QStringLiteral( "method" )] = QStringLiteral( "unknown.method" );
    QJsonObject resUnknown;
    CHECK_FALSE( bridge.dispatchIpcMessage( reqUnknown, resUnknown ) );
  }
}

TEST_CASE( "AppInterfaceBridge headless asset seam via DataManager", "[python][bridge][headless]" )
{
  using namespace sicnu::python::isolated;

  sicnu::data::DataManager dataManager;
  AppInterfaceBridge bridge( &dataManager );

  const QString demPath = fixturePath( QStringLiteral( "samples/dem_sample.tif" ) );

  SECTION( "openPath registers the asset headlessly and auto-sets the active asset" )
  {
    REQUIRE( bridge.openPath( demPath ) );
    CHECK( !bridge.activeAssetId().isNull() );
    CHECK( dataManager.asset( bridge.activeAssetId() ).has_value() );

    const auto summary = bridge.getActiveLayerSummary();
    REQUIRE( summary.isValid );
    CHECK( summary.source == demPath );
    CHECK( summary.type == QStringLiteral( "raster" ) );
    CHECK( !summary.crs.isEmpty() );
    CHECK( summary.toJsonObject()[QStringLiteral( "status" )].toString() == QStringLiteral( "ok" ) );
  }

  SECTION( "setActiveAsset validates against the catalog" )
  {
    CHECK( bridge.getActiveLayerSummary().toJsonObject()[QStringLiteral( "status" )].toString()
           == QStringLiteral( "no_active_layer" ) );

    CHECK_FALSE( bridge.setActiveAsset( sicnu::data::AssetId() ) );
    CHECK_FALSE( bridge.setActiveAsset( sicnu::data::AssetId::generate() ) );

    REQUIRE( bridge.openPath( demPath ) );
    const sicnu::data::AssetId registeredId = bridge.activeAssetId();
    CHECK( bridge.setActiveAsset( registeredId ) );
    CHECK( bridge.activeAssetId() == registeredId );
    CHECK( bridge.getActiveLayerSummary().isValid );
  }

  SECTION( "Null view host degrades canvas and message bar gracefully" )
  {
    const auto canvasSummary = bridge.getCanvasViewportSummary();
    CHECK( !canvasSummary.isValid );
    CHECK( canvasSummary.toJsonObject()[QStringLiteral( "status" )].toString()
           == QStringLiteral( "no_canvas" ) );
    CHECK( bridge.activeLayer() == nullptr );
    CHECK_FALSE( bridge.pushMessageBarAlert( QStringLiteral( "Title" ), QStringLiteral( "Message" ) ) );
  }
}

TEST_CASE( "AppInterfaceBridge serves the asset IPC chain without any QWidget", "[python][isolated][api][headless]" )
{
  using namespace sicnu::python::isolated;

  PythonIpcServer server;
  sicnu::data::DataManager dataManager;
  AppInterfaceBridge bridge( &dataManager );
  bridge.bindIpcServer( &server );

  const QString demPath = fixturePath( QStringLiteral( "samples/dem_sample.tif" ) );

  // data.add_layer registers through the Data Manager and auto-sets active.
  QJsonObject addMsg;
  addMsg[QStringLiteral( "method" )] = QStringLiteral( "data.add_layer" );
  addMsg[QStringLiteral( "id" )] = 201;
  QJsonObject addParams;
  addParams[QStringLiteral( "path" )] = demPath;
  addMsg[QStringLiteral( "params" )] = addParams;
  bridge.handleIpcMessage( addMsg );

  const sicnu::data::AssetId addedId = bridge.activeAssetId();
  REQUIRE( !addedId.isNull() );

  // catalog.get_active_layer resolves the active asset from the catalog.
  QJsonObject getMsg;
  getMsg[QStringLiteral( "method" )] = QStringLiteral( "catalog.get_active_layer" );
  getMsg[QStringLiteral( "id" )] = 202;
  bridge.handleIpcMessage( getMsg );
  const auto summary = bridge.getActiveLayerSummary();
  REQUIRE( summary.isValid );
  CHECK( summary.source == demPath );

  // catalog.set_active_layer with an unknown id fails cleanly and changes nothing.
  QJsonObject setMsg;
  setMsg[QStringLiteral( "method" )] = QStringLiteral( "catalog.set_active_layer" );
  setMsg[QStringLiteral( "id" )] = 203;
  QJsonObject setParams;
  setParams[QStringLiteral( "asset_id" )] = sicnu::data::AssetId::generate().toString();
  setMsg[QStringLiteral( "params" )] = setParams;
  bridge.handleIpcMessage( setMsg );
  CHECK( bridge.activeAssetId() == addedId );

  // catalog.set_active_layer with the registered id succeeds.
  setParams[QStringLiteral( "asset_id" )] = addedId.toString();
  setMsg[QStringLiteral( "params" )] = setParams;
  setMsg[QStringLiteral( "id" )] = 204;
  bridge.handleIpcMessage( setMsg );
  CHECK( bridge.activeAssetId() == addedId );

  // ui.add_plugin_menu with no menu host degrades without registering an action.
  QJsonObject menuMsg;
  menuMsg[QStringLiteral( "method" )] = QStringLiteral( "ui.add_plugin_menu" );
  menuMsg[QStringLiteral( "id" )] = 205;
  QJsonObject menuParams;
  menuParams[QStringLiteral( "menu_title" )] = QStringLiteral( "Plugins" );
  menuParams[QStringLiteral( "action_title" )] = QStringLiteral( "Headless Action" );
  menuParams[QStringLiteral( "callback_id" )] = QStringLiteral( "cb_headless_001" );
  menuMsg[QStringLiteral( "params" )] = menuParams;
  bridge.handleIpcMessage( menuMsg );
  CHECK( bridge.registeredActionCount() == 0 );
}

TEST_CASE( "SicnuAppInterface addRasterLayer returns opened layer regardless of host active layer selection", "[python][iface][contract]" )
{
  REQUIRE( QgisPython::instance().initialize() );

  QgsProject *project = QgsProject::instance();
  project->clear();

  QgsMapCanvas canvas;
  QgsLayerTreeView treeView;
  const sicnu::display::DisplayViewSpec viewSpec{
      &canvas, project->layerTreeRoot(), project->layerStore()};
  auto createdContext = sicnu::app::ProjectContext::create(viewSpec);
  REQUIRE( createdContext );
  std::unique_ptr<sicnu::app::ProjectContext> context = createdContext.take();

  ActiveViewHost activeViewHost( &canvas, &treeView, nullptr,
                                &context->dataManager(), &context->displayManager(),
                                context->mainViewId(), nullptr );
  activeViewHost.initLayerTree();

  SicnuAppInterface iface( nullptr, &activeViewHost, context.get() );

  const QString demPath = fixturePath( QStringLiteral( "samples/dem_sample.tif" ) );
  QgsRasterLayer *layer1 = iface.addRasterLayer( demPath, QStringLiteral( "DEM 1" ) );
  REQUIRE( layer1 != nullptr );
  CHECK( layer1->source() == demPath );

  // Force active layer on canvas to nullptr to verify addRasterLayer returns the newly opened layer
  canvas.setCurrentLayer( nullptr );

  QgsRasterLayer *layer2 = iface.addRasterLayer( demPath, QStringLiteral( "DEM 2" ) );
  REQUIRE( layer2 != nullptr );
  CHECK( layer2->source() == demPath );
  CHECK( layer2 != layer1 );
}

TEST_CASE( "Python algorithm executes end-to-end through the daemon executor registry", "[python][isolated][exec]" )
{
  using namespace sicnu::python::isolated;

  PythonIpcServer server;
  QString socketName = QString( "sicnu_py_exec_%1" ).arg( QCoreApplication::applicationPid() );
  REQUIRE( server.listen( socketName ) );

  AppInterfaceBridge bridge;
  bridge.bindIpcServer( &server );

  PythonWorkerProcess worker;
  QString scriptPath = QDir( QString::fromUtf8( TEST_DATA_DIR ) ).filePath( QStringLiteral( "../src/python/scripts/worker_daemon.py" ) );
  REQUIRE( worker.startWorker( socketName, QString(), scriptPath ) );

  QEventLoop loop;
  QObject::connect( &server, &PythonIpcServer::clientConnected, &loop, &QEventLoop::quit );
  QTimer::singleShot( 5000, &loop, &QEventLoop::quit );
  loop.exec();

  // Daemon-side helper registers py:echo_test through the public path
  // (executor map + IPC registration -> AlgorithmEngine adapter).
  QJsonObject regResult;
  bool regIsError = false;
  REQUIRE( server.sendRequestAndAwait( QStringLiteral( "processing.test_register_algorithm" ), QJsonObject(), regResult, regIsError, 5000 )
           == AwaitStatus::Ok );
  REQUIRE( !regIsError );

  QVariantMap execParams;
  execParams[QStringLiteral( "value" )] = 42;
  auto adapter = sicnu::processing::AtomicAlgorithmRegistry::instance().findAdapter( "py:echo_test" );
  REQUIRE( adapter != nullptr );
  Json::Value res = adapter->execute( sicnu::processing::variantToJsonValue( execParams ), nullptr );
  CHECK( !res.isMember( "error" ) );

  // An adapter registered over IPC with no daemon executor reports the daemon error.
  QJsonObject ghostMsg;
  ghostMsg[QStringLiteral( "method" )] = QStringLiteral( "processing.register_algorithm" );
  ghostMsg[QStringLiteral( "id" )] = 901;
  QJsonObject ghostParams;
  ghostParams[QStringLiteral( "id" )] = QStringLiteral( "py:ghost" );
  ghostParams[QStringLiteral( "name" )] = QStringLiteral( "Ghost" );
  ghostMsg[QStringLiteral( "params" )] = ghostParams;
  bridge.handleIpcMessage( ghostMsg );

  auto ghostAdapter = sicnu::processing::AtomicAlgorithmRegistry::instance().findAdapter( "py:ghost" );
  REQUIRE( ghostAdapter != nullptr );
  CHECK_THROWS_AS( ghostAdapter->execute( Json::Value( Json::objectValue ), nullptr ), std::runtime_error );

  worker.stopWorker();
  server.close();
}






TEST_CASE( "EN-23-F05: worker stdout is drained and discarded, not buffered unbounded",
           "[python][isolated][EN-23-F05]" )
{
  // A plugin/library printing heavily to stdout has no consumer: before the
  // drain, QProcess's internal buffer grew without bound (or the worker
  // blocked on a full pipe). The counter proves the host keeps draining.
  QTemporaryDir dir;
  const QString noisyScript = dir.filePath( "noisy_worker.py" );
  {
    QFile script( noisyScript );
    REQUIRE( script.open( QIODevice::WriteOnly | QIODevice::Truncate ) );
    script.write( "import sys, time\n"
                  "for _ in range(20000):\n"
                  "    sys.stdout.write('x' * 120)\n"
                  "sys.stdout.flush()\n"
                  "time.sleep(30)\n" );
  }

  PythonWorkerProcess worker;
  REQUIRE( worker.startWorker( QStringLiteral( "w2-noisy-stdout-socket" ), QString(), noisyScript ) );

  QEventLoop loop;
  QTimer::singleShot( 3000, &loop, &QEventLoop::quit );
  loop.exec();

  REQUIRE( worker.isRunning() );
  REQUIRE( worker.discardedStdoutBytes() > 1000000 );

  worker.stopWorker();
}

#ifdef Q_OS_UNIX
TEST_CASE( "EN-23-F04: a malformed response line fails its pending request typed",
           "[python][isolated][EN-23-F04]" )
{
  // The worker side of this fixture is a plain python client that connects
  // to the IPC socket and writes ONE syntactically invalid line (its "id"
  // is not even numeric). The server must fail the pending request with a
  // typed error immediately — not drop the line and hang the caller until
  // timeout.
  QTemporaryDir dir;
  const QString fakeWorker = dir.filePath( "fake_worker.py" );
  {
    QFile script( fakeWorker );
    REQUIRE( script.open( QIODevice::WriteOnly | QIODevice::Truncate ) );
    script.write( "import socket, sys, time\n"
                  "name = sys.argv[sys.argv.index('--socket') + 1]\n"
                  "c = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)\n"
                  "c.connect(name)\n"
                  "time.sleep(0.5)\n"
                  "c.sendall(b'{\"jsonrpc\": \"2.0\", \"id\": not-valid}\\n')\n"
                  "time.sleep(30)\n" );
  }

  using namespace sicnu::python::isolated;
  PythonIpcServer server;
  const QString socketName = QString( "sicnu_w2_malformed_%1" ).arg( QCoreApplication::applicationPid() );
  REQUIRE( server.listen( socketName ) );

  PythonWorkerProcess worker;
  REQUIRE( worker.startWorker( socketName, QString(), fakeWorker ) );

  QEventLoop loop;
  QObject::connect( &server, &PythonIpcServer::clientConnected, &loop, &QEventLoop::quit );
  QTimer::singleShot( 5000, &loop, &QEventLoop::quit );
  loop.exec();
  REQUIRE( server.hasClient() );

  bool callbackDone = false;
  bool isError = true;
  QString errorMessage;
  QTimer::singleShot( 8000, &loop, [ &loop ] { loop.quit(); } ); // failure budget
  server.sendRequest( QStringLiteral( "ping" ), QJsonObject(),
                      [ & ]( const QJsonObject &result, bool responseIsError ) {
                        callbackDone = true;
                        isError = responseIsError;
                        errorMessage = result[QStringLiteral( "message" )].toString();
                        loop.quit();
                      } );
  loop.exec();

  REQUIRE( callbackDone );           // pre-fix: only the 8 s budget quit fired
  REQUIRE( isError );                // typed protocol error, not a hang
  CHECK( errorMessage.contains( QStringLiteral( "malformed response" ) ) );

  worker.stopWorker();
  server.close();
}
#endif
