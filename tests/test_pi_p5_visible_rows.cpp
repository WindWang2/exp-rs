// P5 visible-row evidence harness (pi-sdk-1-12-and-acceptance-closure-202612).
//
// The dev four-way harness (test_python_agent_gui_delivery.cpp) proves result
// card + asset + mask oracle and en/zh labels, but three sub-items of the
// "结果界面 / 双语" acceptance rows had no executable step anywhere:
//   1. clicking the result card's show-on-map action (agentShowResult ->
//      showResultOnMapRequested -> ActiveViewHost::displayAsset(id, true),
//      the exact seam wired in src/app/main_window_docks.cpp:1025);
//   2. an application-level exit/reopen: a SECOND process opens the saved
//      project and still finds the delivered result readable;
//   3. the bilingual failure dialog of that display path
//      (QMessageBox::warning(tr("Add to Display"), tr("Cannot add the data
//      assets to the current view.")), main_window_docks.cpp:1031-1034)
//      plus the localized Python task titles.
// This harness adds exactly those steps with offscreen QWidget::grab()
// screenshots under SICNU_PI_P5_VISIBLE_EVIDENCE; the release probe
// (scripts/pi_p5_release_probe.sh) drives it as two extra per-language
// processes around the four-way delivery and enforces the exact screenshot
// inventory (fail closed).
//
// Phases (env-selected, one process each — the exit/reopen proof needs two):
//   SICNU_PI_P5_VISIBLE_PHASE=deliver  full model-driven Pi delivery, then
//       show-on-map click, error dialog, task titles, project save.
//   SICNU_PI_P5_VISIBLE_PHASE=reopen   fresh process: read the saved project,
//       assert the result asset is registered and GDAL-readable, display it
//       again on the canvas.
// Shared env: SICNU_PI_P5_VISIBLE_PROJECT (project file), …_EVIDENCE
// (screenshot dir), …_LANG=en|zh_CN, SICNU_TEST_PYTHON_ENV_ROOT,
// SICNU_TEST_PI_PRODUCT_PREFIX (Pi backend, REQUIRE semantics via
// SICNU_PI_P5_VISIBLE_REQUIRE=1). Missing env SKIPs so regular suites are
// unaffected; with …_REQUIRE=1 a missing prerequisite FAILs instead — the
// probe's contract that a required visible-row proof cannot pass vacuously.

#include <QJsonObject>
#include <QJsonDocument>
#include <catch2/catch_test_macros.hpp>

#include "agent/agent_copilot_dock_widget.h"
#include "agent/llm_streaming_client.h"
#include "app/active_view_host.h"
#include "app/application_language.h"
#include "app/data_project_serializer.h"
#include "app/project_context.h"
#include "data/data_manager.h"
#include "operators/framework/rs_operator_context.h"
#include "operators/framework/rs_operator_registry.h"
#include "platform/portable.h"
#include "processing/framework/atomic_algorithm_registry.h"
#include "processing/framework/task_center.h"
#include "processing/gdal/gdal_dataset_wrapper.h"
#include "support/application_translations.h"

#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QJsonArray>
#include <QLabel>
#include <QMessageBox>
#include <QMetaObject>
#include <QPushButton>
#include <QScopeGuard>
#include <QSettings>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTimer>

#include <gdal_priv.h>
#include <ogr_spatialref.h>
#include <qgsapplication.h>
#include <qgsmapcanvas.h>
#include <qgsmaplayer.h>
#include <qgslayertreeview.h>
#include <qgsproject.h>

#include <memory>
#include <optional>

using namespace sicnu::agent;
using namespace sicnu::data;
using namespace sicnu::processing;

namespace {

bool setEnvironmentUtf8( const char *name, const std::optional<QByteArray> &value )
{
#ifdef Q_OS_WIN
  const std::wstring wideName = QString::fromLatin1( name ).toStdWString();
  const std::wstring wideValue = value ? QString::fromUtf8( *value ).toStdWString() : std::wstring();
  return _wputenv_s( wideName.c_str(), wideValue.c_str() ) == 0;
#else
  return value ? qputenv( name, *value ) : qunsetenv( name );
#endif
}

void ensureQtApp()
{
  qputenv( "SICNU_LLM_KEYCHAIN", "0" );
  static QTemporaryDir settingsRoot;
  REQUIRE( settingsRoot.isValid() );
  QSettings::setDefaultFormat( QSettings::IniFormat );
  QSettings::setPath( QSettings::IniFormat, QSettings::UserScope, settingsRoot.path() );
  if ( !QApplication::instance() )
  {
    // QgsApplication (not plain QApplication): this harness constructs a real
    // QgsMapCanvas for the show-on-map proof — same bootstrap as
    // test_r31_t02_gui, the dock+Pi+canvas precedent.
    QCoreApplication::setAttribute( Qt::AA_DontUseNativeDialogs );
    static int argc = 1;
    static char appName[] = "test_pi_p5_visible_rows";
    static char *argv[] = { appName, nullptr };
    new QgsApplication( argc, argv, true );
    QgsApplication::initQgis();
  }
  QCoreApplication::setOrganizationName( QStringLiteral( "sicnu-tests" ) );
  QCoreApplication::setApplicationName( QStringLiteral( "pi-p5-visible-rows" ) );
}

void grabWidget( QWidget *widget, const QString &evidenceDir, const QString &name )
{
  REQUIRE( QDir().mkpath( evidenceDir ) );
  const QPixmap shot = widget->grab();
  REQUIRE( !shot.isNull() );
  QFile file( QDir( evidenceDir ).filePath( name ) );
  REQUIRE( file.open( QIODevice::WriteOnly ) );
  REQUIRE( shot.save( &file, "PNG" ) );
}

void spinEvents( QElapsedTimer &deadline, qint64 timeoutMs )
{
  while ( deadline.elapsed() < timeoutMs )
    QCoreApplication::processEvents( QEventLoop::AllEvents, 20 );
}

} // namespace

TEST_CASE( "Visible P5 rows deliver, display and reopen through the product Pi backend",
           "[agent][ui][pi][visible_rows]" )
{
  ensureQtApp();
  const QString phase = qEnvironmentVariable( "SICNU_PI_P5_VISIBLE_PHASE" );
  const QString projectFile = qEnvironmentVariable( "SICNU_PI_P5_VISIBLE_PROJECT" );
  const QString evidenceDir = qEnvironmentVariable( "SICNU_PI_P5_VISIBLE_EVIDENCE" );
  const QString language = qEnvironmentVariable( "SICNU_PI_P5_VISIBLE_LANG" );
  const bool require = qEnvironmentVariableIntValue( "SICNU_PI_P5_VISIBLE_REQUIRE" ) == 1;
  if ( phase.isEmpty() || projectFile.isEmpty() || evidenceDir.isEmpty() || language.isEmpty() )
    SKIP( "Visible-row harness runs only with SICNU_PI_P5_VISIBLE_{PHASE,PROJECT,EVIDENCE,LANG} set." );
  if ( phase != QLatin1String( "deliver" ) && phase != QLatin1String( "reopen" ) )
    SKIP( "SICNU_PI_P5_VISIBLE_PHASE must be deliver or reopen." );
  const bool chinese = language == QLatin1String( "zh_CN" );
  const QString langTag = chinese ? QStringLiteral( "zh_CN" ) : QStringLiteral( "en" );

  QSettings uiSettings;
  const QString languageKey = QStringLiteral( "preferences/uiLanguage" );
  const bool hadLanguage = uiSettings.contains( languageKey );
  const QVariant previousLanguage = uiSettings.value( languageKey );
  exprs_test::removeApplicationTranslators();
  uiSettings.setValue( languageKey, language );
  const auto restoreTranslations = qScopeGuard( [&] {
    exprs_test::removeApplicationTranslators();
    if ( hadLanguage )
      uiSettings.setValue( languageKey, previousLanguage );
    else
      uiSettings.remove( languageKey );
  } );
  REQUIRE( SicnuUi::installUiTranslations( *qApp, { QStringLiteral( SICNU_TEST_TRANSLATIONS_DIR ) } ) == language );

  const QString piPrefix = qEnvironmentVariable( "SICNU_TEST_PI_PRODUCT_PREFIX" );
  const QByteArray environmentRoot = QByteArray::fromStdString( sicnu::portable::envUtf8( "SICNU_TEST_PYTHON_ENV_ROOT" ) );

  if ( phase == QLatin1String( "reopen" ) )
  {
    // ---- fresh process: open the saved project, the delivered result asset
    // must still be registered, GDAL-readable and displayable --------------
    if ( environmentRoot.isEmpty() && require )
      FAIL( "Reopen requires the managed python root for GDAL env parity." );
    REQUIRE( QFileInfo::exists( projectFile ) );
    QgsProject *project = QgsProject::instance();
    project->clear();
    QgsMapCanvas canvas;
    QgsLayerTreeView treeView;
    const sicnu::display::DisplayViewSpec viewSpec{ &canvas, project->layerTreeRoot(), project->layerStore() };
    auto created = sicnu::app::ProjectContext::create( viewSpec );
    REQUIRE( created.has_value() );
    std::unique_ptr<sicnu::app::ProjectContext> context = created.take();
    // Product open order (workbench/project_session_boundary.cpp 4a/4b and
    // cli_project_ops.cpp loadGovernedProject): the store opens BEFORE the
    // read, and the governed state is restored by the DataProjectSerializer
    // through the readProject signal. openWorkspaceStore's ghost reconcile
    // runs against the still-empty catalog, so reading WITHOUT the restore
    // hook would wipe the saved rows and lose the delivered asset.
    REQUIRE( context->openWorkspaceStore( projectFile ) );
    sicnu::app::DataProjectSerializer serializer;
    QObject::connect( project, &QgsProject::readProject, project,
                      [&]( const QDomDocument & document ) {
                        REQUIRE( static_cast<bool>( serializer.read( document, *project, *context ) ) );
                      } );
    REQUIRE( project->read( projectFile ) );
    // Idempotent: mirrors restored assets back into the governance store
    // (cli_project_ops.cpp closes loadGovernedProject the same way).
    context->workspaceService().mirrorAllAssets();

    const QString handoffPath = projectFile + QStringLiteral( ".visible-assets.json" );
    QFile handoff( handoffPath );
    REQUIRE( handoff.open( QIODevice::ReadOnly ) );
    const QJsonObject handoffObject = QJsonDocument::fromJson( handoff.readAll() ).object();
    const QString assetIdText = handoffObject.value( QStringLiteral( "assetId" ) ).toString();
    const QString outputPath = handoffObject.value( QStringLiteral( "outputPath" ) ).toString();
    REQUIRE( !assetIdText.isEmpty() );
    REQUIRE( !outputPath.isEmpty() );
    REQUIRE( QFileInfo::exists( outputPath ) );

    DataManager &data = context->dataManager();
    const auto assetId = AssetId::fromString( assetIdText );
    REQUIRE( assetId.has_value() );
    REQUIRE( data.asset( *assetId ).has_value() );

    ensureGdalInit();
    std::unique_ptr<GDALDataset, decltype( &GDALClose )> raster(
      static_cast<GDALDataset *>( GDALOpen( outputPath.toUtf8().constData(), GA_ReadOnly ) ), &GDALClose );
    REQUIRE( raster != nullptr );
    REQUIRE( raster->GetRasterXSize() == 4 );
    REQUIRE( raster->GetRasterYSize() == 3 );
    REQUIRE( raster->GetRasterBand( 1 )->GetNoDataValue() == 255 );

    ActiveViewHost host( &canvas, &treeView, nullptr, &data, &context->displayManager(),
                         context->mainViewId(), nullptr );
    host.initLayerTree();
    const auto redisplayed = host.displayAsset( *assetId, true );
    REQUIRE( redisplayed.has_value() );
    REQUIRE( context->displayManager().mapLayer( redisplayed.value() ) != nullptr );
    REQUIRE( project->count() >= 1 );
    grabWidget( &canvas, evidenceDir, QStringLiteral( "visible-%1-reopened.png" ).arg( langTag ) );
    return;
  }

  // ------------------------------ deliver phase --------------------------
  if ( piPrefix.isEmpty() || environmentRoot.isEmpty() )
  {
    if ( require )
      FAIL( "The required visible-row delivery has no Pi prefix or managed python root." );
    SKIP( "Visible-row delivery requires SICNU_TEST_PI_PRODUCT_PREFIX and SICNU_TEST_PYTHON_ENV_ROOT." );
  }
  QSettings().setValue( QStringLiteral( "agent/conversationBackend" ), QStringLiteral( "pi" ) );
  const auto restoreBackend = qScopeGuard( [] {
    QSettings().setValue( QStringLiteral( "agent/conversationBackend" ), QStringLiteral( "native" ) );
  } );

  // The delivery workspace lives BESIDE the saved project (not a
  // QTemporaryDir): the reopen phase is a SECOND process that must still find
  // the delivered raster after the deliver process exited — that durability
  // is exactly what the "正常退出/重开仍可读取" row demands.
  const QString workspaceRoot = QFileInfo( projectFile ).absolutePath() + QStringLiteral( "/visible-workspace" );
  QDir( workspaceRoot ).removeRecursively();
  REQUIRE( QDir().mkpath( workspaceRoot ) );
  const QString workspacePath = QDir( workspaceRoot ).absolutePath();
  const std::map<QByteArray, QByteArray> envSettings = {
    { "SICNU_PYTHON_ENV_ROOT", environmentRoot },
    { "SICNU_PYTHON_EXECUTION", "trusted_local" },
    { "SICNU_MCP_WORKSPACE", workspacePath.toUtf8() },
    { "SICNU_CHECKPOINT_DIR", QDir( workspacePath ).filePath( "checkpoints" ).toUtf8() },
    { "SICNU_WORKER_EXECUTION", "off" },
    { "SICNU_LANG", "" } };
  std::map<QByteArray, std::optional<QByteArray>> previous;
  const auto restoreEnvironment = qScopeGuard( [&] {
    for ( const auto &[name, value] : previous )
      (void)setEnvironmentUtf8( name.constData(), value );
  } );
  for ( const auto &[name, value] : envSettings )
  {
    previous[name] = qEnvironmentVariableIsSet( name.constData() )
                      ? std::optional<QByteArray>( QByteArray::fromStdString( sicnu::portable::envUtf8( name.constData() ) ) )
                      : std::nullopt;
    REQUIRE( setEnvironmentUtf8( name.constData(), value ) );
  }

  AtomicAlgorithmRegistry::instance().initialize();
  // The managed Python env must be prepared before the delivery (same check
  // the dev four-way harness makes, AFTER the runtime env pins are set); it
  // fails here instead of at the approval stage when the env root is stale.
  auto environmentProbe = sicnu::operators::RSOperatorRegistry::instance().create( "python:environment" );
  REQUIRE( environmentProbe != nullptr );
  Json::Value probeParams( Json::objectValue );
  probeParams["action"] = "probe";
  sicnu::operators::RSOperatorContext probeContext;
  const auto environmentStatus = environmentProbe->run( probeParams, probeContext );
  INFO( environmentStatus.toStyledString() );
  REQUIRE( environmentStatus["ready"].asBool() );
  auto &center = sicnu::TaskCenter::instance();
  ensureGdalInit();
  auto *driver = GetGDALDriverManager()->GetDriverByName( "GTiff" );
  REQUIRE( driver != nullptr );
  const std::array<double, 6> grid = { 300000, 10, 0, 4000000, 0, -10 };
  const auto close = []( GDALDataset *dataset ) { GDALClose( dataset ); };
  const auto writeInput = [&]( const QString &path, std::array<float, 12> pixels ) {
    std::unique_ptr<GDALDataset, decltype( close )> raster(
      driver->Create( path.toUtf8().constData(), 4, 3, 1, GDT_Float32, nullptr ), close );
    REQUIRE( raster != nullptr );
    auto transform = grid;
    REQUIRE( raster->SetGeoTransform( transform.data() ) == CE_None );
    OGRSpatialReference crs;
    REQUIRE( crs.importFromEPSG( 32648 ) == OGRERR_NONE );
    char *wkt = nullptr;
    REQUIRE( crs.exportToWkt( &wkt ) == OGRERR_NONE );
    const auto projected = raster->SetProjection( wkt );
    CPLFree( wkt );
    REQUIRE( projected == CE_None );
    REQUIRE( raster->GetRasterBand( 1 )->SetNoDataValue( -9999 ) == CE_None );
    REQUIRE( raster->GetRasterBand( 1 )->RasterIO( GF_Write, 0, 0, 4, 3, pixels.data(), 4, 3, GDT_Float32, 0, 0 ) == CE_None );
  };
  const QString before = QDir( workspacePath ).filePath( "before.tif" );
  const QString after = QDir( workspacePath ).filePath( "after.tif" );
  const QString output = QDir( workspacePath ).filePath( "change_mask.tif" );
  writeInput( before, { .1f, .2f, -9999.f, .4f, .5f, .6f, .7f, .8f, .9f, .1f, -9999.f, .2f } );
  writeInput( after, { .4f, .25f, .8f, .8f, .55f, .9f, .72f, .5f, .85f, -9999.f, .9f, .21f } );

  Json::Value params( Json::objectValue );
  params["profile_id"] = "geospatial-v1";
  params["inputs"].append( before.toStdString() );
  params["inputs"].append( after.toStdString() );
  params["output"] = output.toStdString();
  params["script"] = R"PY(import numpy as np
import rasterio
with rasterio.open(inputs[0]) as a, rasterio.open(inputs[1]) as b:
    before, after = a.read(1), b.read(1)
    valid = np.isfinite(before) & np.isfinite(after) & (before != a.nodata) & (after != b.nodata)
    mask = np.full(before.shape, 255, dtype=np.uint8)
    mask[valid] = (np.abs(after[valid] - before[valid]) > .2).astype(np.uint8)
    profile = a.profile.copy()
profile.update(dtype='uint8', nodata=255)
with rasterio.open(output, 'w', **profile) as target:
    target.write(mask, 1)
result.update(valid_pixels=int(valid.sum()), changed_pixels=int((mask == 1).sum()))
)PY";
  Json::StreamWriterBuilder writer;
  const QJsonObject envelope{
    { QStringLiteral( "id" ), QStringLiteral( "visible-rows-python-call" ) },
    { QStringLiteral( "type" ), QStringLiteral( "function" ) },
    { QStringLiteral( "function" ), QJsonObject{
      { QStringLiteral( "name" ), QStringLiteral( "python_run_script" ) },
      { QStringLiteral( "arguments" ), QString::fromStdString( Json::writeString( writer, params ) ) } } } };

  // Loopback model fixture: identical SSE shape to the dev four-way harness.
  QTcpServer server;
  REQUIRE( server.listen( QHostAddress::LocalHost ) );
  bool finalAnswerReceived = false;
  int followUpRequests = 0;
  QObject::connect( &server, &QTcpServer::newConnection, &server, [&] {
    while ( auto *socket = server.nextPendingConnection() )
    {
      QObject::connect( socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater );
      auto received = std::make_shared<QByteArray>();
      QObject::connect( socket, &QTcpSocket::readyRead, &server, [&, socket, received] {
        received->append( socket->readAll() );
        const auto headerEnd = received->indexOf( "\r\n\r\n" );
        if ( headerEnd < 0 || socket->property( "answered" ).toBool() )
          return;
        int contentLength = 0;
        for ( const auto &line : received->left( headerEnd ).split( '\n' ) )
          if ( line.toLower().startsWith( "content-length:" ) )
            contentLength = line.mid( 15 ).trimmed().toInt();
        if ( received->size() < headerEnd + 4 + contentLength )
          return;
        socket->setProperty( "answered", true );
        ++followUpRequests;
        QJsonObject delta;
        QString finish;
        if ( followUpRequests == 1 )
        {
          QJsonObject call = envelope;
          call[QStringLiteral( "index" )] = 0;
          delta[QStringLiteral( "tool_calls" )] = QJsonArray{ call };
          finish = QStringLiteral( "tool_calls" );
        }
        else
        {
          delta[QStringLiteral( "content" )] = QStringLiteral( "Visible rows delivered" );
          finish = QStringLiteral( "stop" );
        }
        const QByteArray body = "data: " + QJsonDocument( QJsonObject{
          { QStringLiteral( "choices" ), QJsonArray{ QJsonObject{
            { QStringLiteral( "delta" ), delta }, { QStringLiteral( "finish_reason" ), finish } } } } } )
          .toJson( QJsonDocument::Compact ) + "\n\ndata: [DONE]\n\n";
        socket->write( "HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\nContent-Length: "
                       + QByteArray::number( body.size() ) + "\r\nConnection: close\r\n\r\n" + body );
        socket->disconnectFromHost();
      } );
    }
  } );
  LlmProviderProfile profile;
  profile.baseUrl = QStringLiteral( "http://127.0.0.1:%1/v1" ).arg( server.serverPort() );
  profile.modelName = QStringLiteral( "local-visible-rows" );
  profile.apiKey = QStringLiteral( "public-loopback-fixture-key" );
  profile.id = QStringLiteral( "local-visible-rows-model" );
  profile.name = QStringLiteral( "Local visible rows model" );
  LlmConfigManager::setActiveProfile( profile );

  // The project canvas + display authorities this harness clicks against.
  QgsProject *project = QgsProject::instance();
  project->clear();
  REQUIRE( project->write( projectFile ) );
  REQUIRE( QDir().mkpath( QFileInfo( projectFile ).absolutePath() ) );
  QgsMapCanvas canvas;
  QgsLayerTreeView treeView;
  const sicnu::display::DisplayViewSpec viewSpec{ &canvas, project->layerTreeRoot(), project->layerStore() };
  auto createdContext = sicnu::app::ProjectContext::create( viewSpec );
  REQUIRE( createdContext.has_value() );
  std::unique_ptr<sicnu::app::ProjectContext> context = createdContext.take();
  REQUIRE( context->openWorkspaceStore( projectFile ) );
  DataManager &projectData = context->dataManager();
  // The delivery commits into the project-owned catalog: the Task Center
  // publishes there, so the saved workspace store carries the result asset.
  center.setCatalog( &projectData );
  const auto resetCatalog = qScopeGuard( [] { sicnu::TaskCenter::instance().setCatalog( nullptr ); } );
  for ( const auto &path : { before, after } )
  {
    RegisterRequest request;
    request.source.providerKey = QStringLiteral( "gdal" );
    request.source.canonicalSource = path;
    REQUIRE_FALSE( projectData.registerSource( request ).assetId.isNull() );
  }
  ActiveViewHost host( &canvas, &treeView, nullptr, &projectData, &context->displayManager(),
                       context->mainViewId(), nullptr );
  host.initLayerTree();

  const QString checkpointDirectory = QDir( workspacePath ).filePath( QStringLiteral( "pi-conversations" ) );
  AgentCopilotDockWidget dock( nullptr, center, piPrefix, checkpointDirectory );
  dock.setContext( &projectData, &canvas );

  // The shell seam (src/app/main_window_docks.cpp:1025-1035): result card
  // show-on-map action -> displayAsset(id, true); failure -> the bilingual
  // QMessageBox::warning the 双语 row calls the 错误弹窗. Translation context
  // mirrors the product: the strings live under the QgisDesktopWindow context
  // (resources/translations/sicnu_zh_CN.ts:25705).
  std::optional<sicnu::display::DisplayLayerId> lastDisplayed;
  QObject seam;
  bool dialogSeen = false;
  QString dialogTitle;
  QString dialogText;
  QObject::connect( &dock, &AgentCopilotDockWidget::showResultOnMapRequested, &seam, [&]( const QString &assetIdText ) {
    const auto assetId = AssetId::fromString( assetIdText );
    std::optional<sicnu::display::DisplayLayerId> displayed;
    if ( assetId )
    {
      const auto result = host.displayAsset( *assetId, true );
      if ( result.has_value() )
        displayed = result.value();
    }
    if ( !displayed.has_value() )
    {
      lastDisplayed.reset();
      QTimer::singleShot( 0, &seam, [&] {
        if ( auto *active = qApp->activeModalWidget() )
        {
          dialogTitle = active->windowTitle();
          if ( auto *box = qobject_cast<QMessageBox *>( active ) )
            dialogText = box->text();
          grabWidget( active, evidenceDir, QStringLiteral( "visible-%1-error-dialog.png" ).arg( langTag ) );
          active->close();
          dialogSeen = true;
        }
      } );
      QMessageBox::warning( &dock, QCoreApplication::translate( "QgisDesktopWindow", "Add to Display" ),
                            QCoreApplication::translate( "QgisDesktopWindow", "Cannot add the data assets to the current view." ) );
    }
    else
    {
      lastDisplayed = displayed;
    }
  } );

  long taskId = -1;
  QString taskName;
  long environmentTaskId = -1;
  QString environmentTaskName;
  QObject observer;
  QObject::connect( &center, &sicnu::TaskCenter::taskAdded, &observer, [&]( const sicnu::AlgorithmTaskInfo &info ) {
    if ( info.algorithmId == QStringLiteral( "python:run_script" ) )
    {
      taskId = info.taskId;
      taskName = info.algorithmName;
    }
    else if ( info.algorithmId == QStringLiteral( "python:environment" ) )
    {
      environmentTaskId = info.taskId;
      environmentTaskName = info.algorithmName;
    }
  } );
  const auto cancelPending = qScopeGuard( [&] {
    dock.stopForProjectChange( 5000 );
    if ( taskId >= 0 && !sicnu::isTerminalStatus( center.getTaskInfo( taskId ).status ) )
    {
      center.cancelTask( taskId );
      center.waitForTask( taskId, std::chrono::seconds( 5 ) );
    }
  } );

  dock.sendPrompt( QStringLiteral( "Compute the NDVI change mask with Python" ) );
  QElapsedTimer deadline;
  deadline.start();
  while ( !dock.findChild<QWidget *>( QStringLiteral( "planApprovalCard" ) ) && deadline.elapsed() < 120000 )
    QCoreApplication::processEvents( QEventLoop::AllEvents, 50 );
  auto *approval = dock.findChild<QWidget *>( QStringLiteral( "planApprovalCard" ) );
  INFO( dock.runInspectorSummary().toStdString() );
  REQUIRE( approval != nullptr );
  QPushButton *runButton = nullptr;
  for ( auto *button : approval->findChildren<QPushButton *>() )
    if ( button->property( "primary" ).toBool() )
      runButton = button;
  REQUIRE( runButton != nullptr );
  runButton->click();

  deadline.restart();
  while ( ( !finalAnswerReceived || dock.isRunActive() ) && deadline.elapsed() < 120000 )
  {
    QCoreApplication::processEvents( QEventLoop::AllEvents, 20 );
    for ( auto *label : dock.findChildren<QLabel *>() )
      finalAnswerReceived |= label->text().contains( QStringLiteral( "Visible rows delivered" ) );
  }
  INFO( dock.runInspectorSummary().toStdString() );
  REQUIRE( taskId >= 0 );
  const auto task = center.getTaskInfo( taskId );
  REQUIRE( task.status == sicnu::TaskStatus::Completed );
  REQUIRE( task.resultPayload["statistics"]["valid_pixels"].asInt() == 9 );
  REQUIRE( task.resultPayload["statistics"]["changed_pixels"].asInt() == 4 );
  REQUIRE( QFileInfo::exists( output ) );
  const auto asset = projectData.findByPath( output );
  REQUIRE( asset.has_value() );

  // ── 双语 · 任务标题：the user-visible task row renders through the
  // shell's canonical-title translation (rs_job_panel.cpp taskTitle(), the
  // RsJobPanel context; sicnu_zh_CN.ts localizes "Run Python script" ->
  // "运行 Python 脚本"). Task Center stores the raw catalog name.
  REQUIRE( !taskName.isEmpty() );
  const QString displayedTaskTitle = QCoreApplication::translate( "RsJobPanel", taskName.toUtf8().constData() );
  if ( chinese )
  {
    REQUIRE( displayedTaskTitle == QStringLiteral( "运行 Python 脚本" ) );
    REQUIRE( displayedTaskTitle != taskName ); // localization actually applied
  }
  else
  {
    REQUIRE( displayedTaskTitle == QStringLiteral( "Run Python script" ) );
  }
  // Screenshot the run monitor container (no chat pane, hence no model text —
  // the probe publishes these PNGs without the four-way masking step).
  auto *runInspector = dock.findChild<QWidget *>( QStringLiteral( "runInspectorContainer" ) );
  REQUIRE( runInspector != nullptr );
  grabWidget( runInspector, evidenceDir, QStringLiteral( "visible-%1-task-titles.png" ).arg( langTag ) );

  // ── 结果界面 · 单击结果卡加载主图：click the card's show-on-map action.
  auto *showButton = dock.findChild<QPushButton *>( QStringLiteral( "agentShowResult" ) );
  REQUIRE( showButton != nullptr );
  REQUIRE( canvas.layers().isEmpty() );
  showButton->click();
  deadline.restart();
  spinEvents( deadline, 10000 );
  REQUIRE( lastDisplayed.has_value() );
  REQUIRE( context->displayManager().mapLayer( *lastDisplayed ) != nullptr );
  REQUIRE( !canvas.layers().isEmpty() );
  grabWidget( &canvas, evidenceDir, QStringLiteral( "visible-%1-show-on-map.png" ).arg( langTag ) );

  // ── 结果界面 · 结果写入当前工程: the user keeps a delivered result through
  // the shell's promote seam (main_window_docks.cpp:826-830 ->
  // DataManager::promote); promoted outputs are the ones the serializer
  // persists into the project with their provenance (serializer :226), so
  // this is what makes the exit/reopen leg possible at all.
  REQUIRE( projectData.promote( asset->id() ) );

  // ── 双语 · 错误弹窗：break the backing file, remove the displayed layer so
  // the next click must reload from disk, click again -> warning dialog.
  REQUIRE( context->displayManager().removeLayer( *lastDisplayed ) );
  lastDisplayed.reset();
  const QByteArray originalBytes = [&] {
    QFile source( output );
    REQUIRE( source.open( QIODevice::ReadOnly ) );
    return source.readAll();
  }();
  REQUIRE( !originalBytes.isEmpty() );
  {
    QFile broken( output );
    REQUIRE( broken.open( QIODevice::WriteOnly | QIODevice::Truncate ) );
  }
  showButton->click();
  deadline.restart();
  spinEvents( deadline, 10000 );
  REQUIRE( dialogSeen );
  // sicnu_zh_CN.ts:25705 (QgisDesktopWindow context): the failure dialog is
  // fully localized in both directions.
  REQUIRE( dialogTitle == ( chinese ? QStringLiteral( "添加到显示" )
                                    : QStringLiteral( "Add to Display" ) ) );
  REQUIRE( dialogText == ( chinese ? QStringLiteral( "无法将数据资产添加到当前视图。" )
                                   : QStringLiteral( "Cannot add the data assets to the current view." ) ) );
  // Restore the valid raster so the reopen phase reads a real delivered file.
  {
    QFile restored( output );
    REQUIRE( restored.open( QIODevice::WriteOnly | QIODevice::Truncate ) );
    REQUIRE( restored.write( originalBytes ) == originalBytes.size() );
  }

  // ── 结果界面 · 结果写入当前工程：persist and hand off to the reopen phase.
  // The governance store mirrors assets explicitly (the same seam the agent
  // output tools use — src/cli/outputs_commands.cpp:86); without this call
  // the saved .governance.db carries no asset rows for the reopen process.
  // The committed-row count is asserted: a silently rejected governance
  // write must fail the deliver phase here, not the reopen phase later.
  const qint64 mirroredRows = context->workspaceService().mirrorAllAssets();
  INFO( "mirrored governance rows: " + QString::number( mirroredRows ).toStdString() );
  REQUIRE( mirroredRows >= 3 );
  // The save embeds the governed data section through the same writeProject
  // hook the shell and the CLI install (main_window.cpp:505).
  sicnu::app::DataProjectSerializer saveSerializer;
  QObject::connect( project, &QgsProject::writeProject, project,
                    [&]( QDomDocument & document ) {
                      (void)saveSerializer.write( document, *context );
                    } );
  REQUIRE( project->write( projectFile ) );
  REQUIRE( context->reopenWorkspaceStore( projectFile ) );
  QJsonObject handoffObject{
    { QStringLiteral( "assetId" ), asset->id().toString() },
    { QStringLiteral( "outputPath" ), output } };
  QFile handoff( projectFile + QStringLiteral( ".visible-assets.json" ) );
  REQUIRE( handoff.open( QIODevice::WriteOnly | QIODevice::Truncate ) );
  REQUIRE( handoff.write( QJsonDocument( handoffObject ).toJson( QJsonDocument::Indented ) ) > 0 );
}
