#include <QJsonArray>
#include <QJsonObject>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "agent/agent_copilot_dock_widget.h"
#include "agent/llm_streaming_client.h"
#include "agent/tool_catalog/agent_tool_catalog.h"
#include "app/application_language.h"
#include "support/application_translations.h"
#include "data/data_manager.h"
#include "operators/framework/rs_operator_context.h"
#include "operators/framework/rs_operator_registry.h"
#include "platform/portable.h"
#include "processing/framework/atomic_algorithm_registry.h"
#include "processing/framework/task_center.h"
#include "processing/gdal/gdal_dataset_wrapper.h"

#include <QApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QPixmap>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QLabel>
#include <QMetaObject>
#include <QPushButton>
#include <QScopeGuard>
#include <QSettings>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QThread>
#include <QTranslator>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "runtime/observability/trace.h"

#include <gdal_priv.h>
#include <ogr_spatialref.h>
#include <qgsproject.h>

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

// Defined in the Pi acceptance helper block at the bottom of this file; the
// generated test above uses it for its env-gated screenshot evidence.
void piAcceptanceGrabWidget( QWidget *widget, const QString &screenshotDir, const QString &name );

void ensureQtApp()
{
  // Disable the OS credential store before constructing the product dock.
  qputenv( "SICNU_LLM_KEYCHAIN", "0" );
  // Keep Unicode temporary paths in Qt and report setup failures inside Catch2.
  // This process-wide root outlives every dock and per-case settings object.
  static QTemporaryDir settingsRoot;
  REQUIRE( settingsRoot.isValid() );
  QSettings::setDefaultFormat( QSettings::IniFormat );
  QSettings::setPath( QSettings::IniFormat, QSettings::UserScope, settingsRoot.path() );
  if ( !QApplication::instance() )
  {
    static int argc = 1;
    static char appName[] = "test_python_agent_gui_delivery";
    static char *argv[] = { appName, nullptr };
    new QApplication( argc, argv );
  }
  QCoreApplication::setOrganizationName( QStringLiteral( "sicnu-tests" ) );
  QCoreApplication::setApplicationName( QStringLiteral( "python-agent-gui-delivery" ) );
  QSettings().setValue( QStringLiteral( "agent/conversationBackend" ), QStringLiteral( "native" ) );
}

} // namespace

TEST_CASE( "Approved Python GUI calls deliver the raster, lineage and terminal task row",
           "[agent][ui][python][real]" )
{
  ensureQtApp();
  const QByteArray environmentRoot = QByteArray::fromStdString( sicnu::portable::envUtf8( "SICNU_TEST_PYTHON_ENV_ROOT" ) );
  if ( environmentRoot.isEmpty() )
    SKIP( "Requires an explicitly prepared SICNU_TEST_PYTHON_ENV_ROOT; no implicit package installation." );
  const bool chinese = GENERATE( false, true );
  const bool piBackend = GENERATE( false, true );
  CAPTURE( chinese, piBackend );
  const QString piPrefix = qEnvironmentVariable( "SICNU_TEST_PI_PRODUCT_PREFIX" );
  if ( piBackend && piPrefix.isEmpty() )
  {
    if ( qEnvironmentVariableIntValue( "SICNU_TEST_REQUIRE_PI" ) == 1 )
      FAIL( "The required Pi GUI proof has no explicit installed product prefix." );
    SKIP( "Pi GUI integration requires an explicit installed Pi prefix." );
  }
  QSettings().setValue( QStringLiteral( "agent/conversationBackend" ), piBackend ? QStringLiteral( "pi" ) : QStringLiteral( "native" ) );
  QTemporaryDir workspace;
  REQUIRE( workspace.isValid() );
  const QString previousProjectFile = QgsProject::instance()->fileName();
  const auto restoreProjectFile = qScopeGuard( [&] { QgsProject::instance()->setFileName( previousProjectFile ); } );
  REQUIRE( QgsProject::instance()->write( workspace.filePath( QStringLiteral( "ndvi-conversation.qgs" ) ) ) );
  const std::map<QByteArray, QByteArray> settings = {
    { "SICNU_PYTHON_ENV_ROOT", environmentRoot },
    { "SICNU_PYTHON_EXECUTION", "trusted_local" },
    { "SICNU_MCP_WORKSPACE", workspace.path().toUtf8() },
    { "SICNU_CHECKPOINT_DIR", workspace.filePath( "checkpoints" ).toUtf8() },
    { "SICNU_WORKER_EXECUTION", "off" },
    { "SICNU_LANG", "" } };
  std::map<QByteArray, std::optional<QByteArray>> previous;
  const auto restoreEnvironment = qScopeGuard( [&] {
    for ( const auto &[name, value] : previous )
      (void)setEnvironmentUtf8( name.constData(), value );
  } );
  for ( const auto &[name, value] : settings )
  {
    previous[name] = qEnvironmentVariableIsSet( name.constData() )
                       ? std::optional<QByteArray>( QByteArray::fromStdString( sicnu::portable::envUtf8( name.constData() ) ) ) : std::nullopt;
    REQUIRE( setEnvironmentUtf8( name.constData(), value ) );
  }
  REQUIRE( QString::fromStdString( sicnu::portable::envUtf8( "SICNU_MCP_WORKSPACE" ) ) == workspace.path() );

  QSettings uiSettings;
  const QString languageKey = QStringLiteral( "preferences/uiLanguage" );
  const bool hadLanguagePreference = uiSettings.contains( languageKey );
  const QVariant previousLanguage = uiSettings.value( languageKey );
  exprs_test::removeApplicationTranslators();
  uiSettings.setValue( languageKey, chinese ? QStringLiteral( "zh_CN" ) : QStringLiteral( "en" ) );
  // Declare this before every data object and widget so translators remain
  // installed through their destruction, including on a failed assertion.
  const auto restoreTranslations = qScopeGuard( [&] {
    exprs_test::removeApplicationTranslators();
    if ( hadLanguagePreference )
      uiSettings.setValue( languageKey, previousLanguage );
    else
      uiSettings.remove( languageKey );
  } );
  const QString appliedLanguage = SicnuUi::installUiTranslations(
    *qApp, { QStringLiteral( SICNU_TEST_TRANSLATIONS_DIR ) } );
  REQUIRE( appliedLanguage == ( chinese ? QStringLiteral( "zh_CN" ) : QStringLiteral( "en" ) ) );
  if ( chinese )
  {
    REQUIRE( qApp->findChild<QTranslator *>( QStringLiteral( "sicnuAppTranslator" ) ) != nullptr );
    REQUIRE( qApp->findChild<QTranslator *>( QStringLiteral( "sicnuQtTranslator" ) ) != nullptr );
  }

  AtomicAlgorithmRegistry::instance().initialize();
  auto probe = sicnu::operators::RSOperatorRegistry::instance().create( "python:environment" );
  REQUIRE( probe != nullptr );
  Json::Value probeParams( Json::objectValue );
  probeParams["action"] = "probe";
  sicnu::operators::RSOperatorContext context;
  const auto environment = probe->run( probeParams, context );
  INFO( environment.toStyledString() );
  REQUIRE( environment["ready"].asBool() );

  DataManager data;
  auto &center = sicnu::TaskCenter::instance();
  center.setCatalog( &data );
  const auto resetCatalog = qScopeGuard( [&] { center.setCatalog( nullptr ); } );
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
    REQUIRE( raster->GetRasterBand( 1 )->RasterIO( GF_Write, 0, 0, 4, 3, pixels.data(),
                                                4, 3, GDT_Float32, 0, 0 ) == CE_None );
  };
  const QString before = workspace.filePath( "before.tif" );
  const QString after = workspace.filePath( "after.tif" );
  const QString output = workspace.filePath( "change_mask.tif" );
  writeInput( before, { .1f, .2f, -9999.f, .4f, .5f, .6f, .7f, .8f, .9f, .1f, -9999.f, .2f } );
  writeInput( after, { .4f, .25f, .8f, .8f, .55f, .9f, .72f, .5f, .85f, -9999.f, .9f, .21f } );
  QList<AssetId> inputAssets;
  for ( const auto &path : { before, after } )
  {
    RegisterRequest request;
    request.source.providerKey = QStringLiteral( "gdal" );
    request.source.canonicalSource = path;
    const auto registered = data.registerSource( request );
    REQUIRE_FALSE( registered.assetId.isNull() );
    inputAssets.append( registered.assetId );
  }

  Json::Value params( Json::objectValue );
  params["profile_id"] = "geospatial-v1";
  params["inputs"].append( before.toStdString() );
  params["inputs"].append( after.toStdString() );
  params["output"] = output.toStdString();
  params["script"] = R"PY(import numpy as np
import rasterio
assert isinstance(inputs, tuple) and all(isinstance(path, str) for path in inputs)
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
  const QString callId = QStringLiteral( "python-gui-delivery" );
  const QJsonObject envelope{
    { QStringLiteral( "id" ), callId },
    { QStringLiteral( "type" ), QStringLiteral( "function" ) },
    { QStringLiteral( "function" ), QJsonObject{
      { QStringLiteral( "name" ), QStringLiteral( "python_run_script" ) },
      { QStringLiteral( "arguments" ), QString::fromStdString( Json::writeString( writer, params ) ) } } } };

  const QString checkpointDirectory = workspace.filePath( QStringLiteral( "pi-conversations" ) );
  AgentCopilotDockWidget dock( nullptr, center, piPrefix, checkpointDirectory );
  dock.setContext( &data, nullptr );
  const char *translationContext = dock.metaObject()->className();
  const QString completedLabel = QCoreApplication::translate( translationContext, "Completed" );
  const QString succeededLabel = QCoreApplication::translate( translationContext, "Succeeded" );
  if ( chinese )
  {
    CHECK( completedLabel != QStringLiteral( "Completed" ) );
    CHECK( succeededLabel != QStringLiteral( "Succeeded" ) );
  }
  else
  {
    CHECK( completedLabel == QStringLiteral( "Completed" ) );
    CHECK( succeededLabel == QStringLiteral( "Succeeded" ) );
  }
  // A local model fixture requests the real registered Python tool. Approval,
  // execution and transactional publication use the current GUI authorities.
  QTcpServer server;
  REQUIRE( server.listen( QHostAddress::LocalHost ) );
  bool finalAnswerReceived = false;
  int followUpRequests = 0;
  QList<QJsonObject> modelRequests;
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
        modelRequests.append( QJsonDocument::fromJson( received->mid( headerEnd + 4, contentLength ) ).object() );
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
          delta[QStringLiteral( "content" )] = QStringLiteral( "NDVI result delivered" );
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
  profile.modelName = QStringLiteral( "local-final-prose" );
  profile.apiKey = QStringLiteral( "public-loopback-fixture-key" );
  profile.id = QStringLiteral( "local-python-gui-model" );
  profile.name = QStringLiteral( "Local Python GUI model" );
  LlmConfigManager::setActiveProfile( profile );

  long taskId = -1;
  int pythonTaskAdds = 0;
  bool hostCompletedSignal = false;
  QObject observer;
  QObject::connect( &center, &sicnu::TaskCenter::taskAdded, &observer, [&]( const sicnu::AlgorithmTaskInfo &info ) {
    if ( info.algorithmId == QStringLiteral( "python:run_script" ) )
    {
      taskId = info.taskId;
      ++pythonTaskAdds;
    }
  } );
  QObject::connect( &center, &sicnu::TaskCenter::taskUpdated, &observer, [&]( const sicnu::AlgorithmTaskInfo &info ) {
    if ( info.taskId == taskId && info.status == sicnu::TaskStatus::Completed )
      hostCompletedSignal = true;
  } );
  const auto cancelPending = qScopeGuard( [&] {
    dock.stopForProjectChange( 5000 );
    if ( taskId >= 0 && !sicnu::isTerminalStatus( center.getTaskInfo( taskId ).status ) )
    {
      center.cancelTask( taskId );
      center.waitForTask( taskId, std::chrono::seconds( 5 ) );
    }
  } );
  const auto cardJson = [&] {
    const auto *details = dock.findChild<QLabel *>( QStringLiteral( "ToolCallCardDetails" ) );
    return details ? details->text().toStdString() : std::string( "No tool call card details" );
  };
  dock.sendPrompt( QStringLiteral( "Compute the NDVI change mask with Python" ) );
  // The user card also proves admission when a backend settles synchronously
  // before the test can observe isRunActive(). Do not exit before admission.
  bool runStarted = dock.isRunActive()
                 || dock.findChild<QLabel *>( QStringLiteral( "agentUserMessage" ) ) != nullptr;
#ifdef Q_OS_WIN
  // Approval revalidation and script preflight each run a bounded Python
  // probe. Allow both probes and the script process to finish on a cold host.
  constexpr int approvalTimeoutMs = 900000;
#else
  constexpr int approvalTimeoutMs = 120000;
#endif
  QElapsedTimer approvalDeadline;
  approvalDeadline.start();
  while ( !dock.findChild<QWidget *>( QStringLiteral( "planApprovalCard" ) ) && approvalDeadline.elapsed() < approvalTimeoutMs )
  {
    QCoreApplication::processEvents( QEventLoop::AllEvents, 50 );
    runStarted |= dock.isRunActive();
    if ( runStarted && !dock.isRunActive() )
      break;

  }
  auto *approval = dock.findChild<QWidget *>( QStringLiteral( "planApprovalCard" ) );
  INFO( dock.runInspectorSummary().toStdString() );
  INFO( cardJson() );
  REQUIRE( approval != nullptr );
  QPushButton *runButton = nullptr;
  for ( auto *button : approval->findChildren<QPushButton *>() )
    if ( button->property( "primary" ).toBool() )
      runButton = button;
  REQUIRE( runButton != nullptr );
  CHECK( taskId == -1 );
  CHECK_FALSE( QFileInfo::exists( output ) );
  runButton->click();

#ifdef Q_OS_WIN
  // Approval revalidation and script preflight each run a bounded Python
  // probe. Allow both probes and the script process to finish on a cold host.
  constexpr int deliveryTimeoutMs = 900000;
#else
  constexpr int deliveryTimeoutMs = 120000;
#endif
  QElapsedTimer deadline;
  deadline.start();
  while ( ( !finalAnswerReceived || dock.isRunActive() ) && deadline.elapsed() < deliveryTimeoutMs )
  {
    QCoreApplication::processEvents( QEventLoop::AllEvents, 20 );
    for ( auto *label : dock.findChildren<QLabel *>() )
      finalAnswerReceived |= label->text().contains( QStringLiteral( "NDVI result delivered" ) );
    if ( taskId >= 0 && center.getTaskInfo( taskId ).status == sicnu::TaskStatus::Failed )
      break;

  }
  INFO( dock.runInspectorSummary().toStdString() );
  INFO( cardJson() );
  REQUIRE( taskId >= 0 );
  const auto task = center.getTaskInfo( taskId );
  INFO( task.errorMessage.toStdString() );
  REQUIRE( hostCompletedSignal );
  REQUIRE( task.status == sicnu::TaskStatus::Completed );
  CHECK( task.resultPayload["statistics"]["valid_pixels"].asInt() == 9 );
  CHECK( task.resultPayload["statistics"]["changed_pixels"].asInt() == 4 );
  CHECK( followUpRequests == 2 );
  CHECK( finalAnswerReceived );
  CHECK_FALSE( dock.isRunActive() );
  CHECK( dock.runInspectorSummary().contains( QStringLiteral( "stage=%1" ).arg( completedLabel ) ) );
  CHECK( runButton->text() == completedLabel );
  auto *title = dock.findChild<QLabel *>( QStringLiteral( "ToolCallCardTitle" ) );
  REQUIRE( title != nullptr );
  CHECK( title->text().contains( succeededLabel ) );

  REQUIRE( QFileInfo::exists( output ) );
  const auto asset = data.findByPath( output );
  REQUIRE( asset.has_value() );
  REQUIRE( data.assets().size() == 3 );
  auto *details = dock.findChild<QLabel *>( QStringLiteral( "ToolCallCardDetails" ) );
  REQUIRE( details != nullptr );
  CHECK( details->text().contains( output ) );
  CHECK( details->text().contains( asset->id().toString() ) );
  const auto provenance = data.provenance( asset->id() );
  REQUIRE( provenance.has_value() );
  REQUIRE( provenance->inputs.size() == 2 );
  for ( const auto &input : inputAssets )
    CHECK( std::any_of( provenance->inputs.cbegin(), provenance->inputs.cend(),
                       [&]( const DerivationInput &edge ) { return edge.assetId == input; } ) );
  CHECK_FALSE( provenance->parameters.contains( QStringLiteral( "script" ) ) );
  const auto execution = provenance->parameters.value( QStringLiteral( "python_execution" ) ).toObject();
  CHECK( execution.value( QStringLiteral( "profile_id" ) ).toString() == QStringLiteral( "geospatial-v1" ) );
  CHECK( execution.value( QStringLiteral( "python_version" ) ).toString().startsWith( QStringLiteral( "3.12." ) ) );
  CHECK( execution.value( QStringLiteral( "script_sha256" ) ).toString().size() == 64 );
  CHECK( execution.value( QStringLiteral( "environment_sha256" ) ).toString().size() == 64 );
  CHECK( QDir( workspace.path() ).entryList( { ".exprs-python-*" }, QDir::Dirs | QDir::Hidden ).isEmpty() );
  std::unique_ptr<GDALDataset, decltype( close )> raster(
    static_cast<GDALDataset *>( GDALOpen( output.toUtf8().constData(), GA_ReadOnly ) ), close );
  REQUIRE( raster != nullptr );
  REQUIRE( raster->GetRasterXSize() == 4 );
  REQUIRE( raster->GetRasterYSize() == 3 );
  CHECK( raster->GetRasterBand( 1 )->GetNoDataValue() == 255 );
  CHECK( raster->GetRasterBand( 1 )->GetRasterDataType() == GDT_Byte );
  std::array<double, 6> actualGrid;
  REQUIRE( raster->GetGeoTransform( actualGrid.data() ) == CE_None );
  CHECK( actualGrid == grid );
  OGRSpatialReference actualCrs( raster->GetProjectionRef() ), expectedCrs;
  REQUIRE( expectedCrs.importFromEPSG( 32648 ) == OGRERR_NONE );
  CHECK( actualCrs.IsSame( &expectedCrs ) );
  std::array<unsigned char, 12> actual;
  REQUIRE( raster->GetRasterBand( 1 )->RasterIO( GF_Read, 0, 0, 4, 3, actual.data(),
                                              4, 3, GDT_Byte, 0, 0 ) == CE_None );
  const std::array<unsigned char, 12> expected = { 1, 0, 255, 1, 0, 1, 0, 1, 0, 255, 255, 0 };
  CHECK( actual == expected );

  // A new Chinese dock restores the completed English Pi conversation from
  // the same saved project. Initialization must not contact the model or
  // replay the native write. Only a new explicit prompt may continue it.
  const QString fourWayScreenshotDir = qEnvironmentVariable( "SICNU_PI_P4_SCREENSHOT_DIR" );
  if ( !fourWayScreenshotDir.isEmpty() )
    piAcceptanceGrabWidget( &dock, fourWayScreenshotDir,
                            QStringLiteral( "fourway-%1-%2.png" ).arg( chinese ? QStringLiteral( "zh_CN" ) : QStringLiteral( "en" ),
                                                                       piBackend ? QStringLiteral( "pi" ) : QStringLiteral( "native" ) ) );
  if ( piBackend && !chinese )
  {
    REQUIRE( pythonTaskAdds == 1 );
    const int requestsBeforeRestore = followUpRequests;
    const auto taskCountBeforeRestore = center.allTasks().size();
    exprs_test::removeApplicationTranslators();
    uiSettings.setValue( languageKey, QStringLiteral( "zh_CN" ) );
    REQUIRE( SicnuUi::installUiTranslations( *qApp, { QStringLiteral( SICNU_TEST_TRANSLATIONS_DIR ) } ) == QStringLiteral( "zh_CN" ) );
    AgentCopilotDockWidget restored( nullptr, center, piPrefix, checkpointDirectory );
    restored.setContext( &data, nullptr );
    auto *restoreButton = restored.findChild<QPushButton *>( QStringLiteral( "agentRestoreConversation" ) );
    REQUIRE( restoreButton != nullptr );
    CHECK( restoreButton->text() != QStringLiteral( "Restore conversation" ) );
    restoreButton->click();
    QElapsedTimer restoreDeadline;
    restoreDeadline.start();
    while ( restored.isRunActive() && restoreDeadline.elapsed() < approvalTimeoutMs )
    {
      QCoreApplication::processEvents( QEventLoop::AllEvents, 50 );

    }
    INFO( restored.runInspectorSummary().toStdString() );
    REQUIRE_FALSE( restored.isRunActive() );
    CHECK( followUpRequests == requestsBeforeRestore );
    CHECK( pythonTaskAdds == 1 );
    CHECK( center.allTasks().size() == taskCountBeforeRestore );
    CHECK( data.assets().size() == 3 );
    bool restoredUserText = false;
    for ( auto *label : restored.findChildren<QLabel *>( QStringLiteral( "agentUserMessage" ) ) )
      restoredUserText |= label->text().contains( QStringLiteral( "Compute the NDVI change mask with Python" ) );
    REQUIRE( restoredUserText );
    restored.sendPrompt( QStringLiteral( "Summarize the earlier result. Do not run any tools." ) );
    QElapsedTimer resumedDeadline;
    resumedDeadline.start();
    while ( restored.isRunActive() && resumedDeadline.elapsed() < 120000 )
    {
      QCoreApplication::processEvents( QEventLoop::AllEvents, 20 );

    }
    INFO( restored.runInspectorSummary().toStdString() );
    REQUIRE_FALSE( restored.isRunActive() );
    REQUIRE( followUpRequests == requestsBeforeRestore + 1 );
    CHECK( pythonTaskAdds == 1 );
    CHECK( center.allTasks().size() == taskCountBeforeRestore );
    CHECK( data.assets().size() == 3 );
    REQUIRE( modelRequests.size() == followUpRequests );
    const QByteArray resumedMessages = QJsonDocument( modelRequests.last().value( QStringLiteral( "messages" ) ).toArray() ).toJson( QJsonDocument::Compact );
    CHECK( resumedMessages.contains( asset->id().toString().toUtf8() ) );
    CHECK( resumedMessages.contains( "Summarize the earlier result" ) );
    CHECK( resumedMessages.contains( "zh_CN" ) );
  }
}

// =============================================================================
// Pi acceptance driver (P4). Added by the pi-p4-p5-acceptance-default track.
// The existing generated 4-way test above keeps its original behavior; this
// section only ADDS an env-gated single-language driver used by
// scripts/pi_p4_acceptance.py:
//   - SICNU_PI_P4_ACCEPTANCE=1  gate; without it the case SKIPs so the
//     regular suite is unaffected.
//   - SICNU_PI_P4_LANGUAGE=en|zh_CN  selects the UI language.
//   - SICNU_PI_P4_REAL=1  real-model branch (see below); default fixture.
//   - SICNU_PI_P4_EVIDENCE=<path>  de-identified JSON evidence for the report.
// Fixture branch: staged host-Node Pi prefix speaking the real
// pi/product-runtime protocol.mjs/checkpoint.mjs (same technique as
// tests/test_r31_t02_gui.cpp) driving the product dock, approval gate,
// Task Center commit, GDAL 4x3 NDVI oracle, result card and
// agent.run.metrics (cost unpriced).
// Real branch: requires an explicit installed Pi product prefix
// (SICNU_TEST_PI_PRODUCT_PREFIX), a prepared managed Python environment
// (SICNU_TEST_PYTHON_ENV_ROOT) and the real-model credentials via the three
// SICNU_PI_P4_* environment variables named in DECISIONS D5. Values are
// injected through LlmConfigManager only; they are never logged or written
// into evidence, and live no longer than the process (with the keychain
// disabled for tests, the injected profile lands in the redirected
// process-local settings store, which is blanked again before the run ends).
// =============================================================================

namespace {

bool piAcceptanceUntil( const std::function<bool()> &predicate, int timeoutMs )
{
  QElapsedTimer timer;
  timer.start();
  while ( !predicate() && timer.elapsed() < timeoutMs )
  {
    QCoreApplication::processEvents( QEventLoop::AllEvents, 20 );
    QThread::msleep( 5 );
  }
  return predicate();
}

struct PiAcceptanceScopedEnv
{
  const char *key;
  bool hadPrev;
  QByteArray prev;
  PiAcceptanceScopedEnv( const char *k, const QByteArray &val )
    : key( k ), hadPrev( qEnvironmentVariableIsSet( k ) ), prev( qgetenv( k ) )
  {
    qputenv( key, val );
  }
  ~PiAcceptanceScopedEnv()
  {
    if ( hadPrev )
      qputenv( key, prev );
    else
      qunsetenv( key );
  }
};

struct PiAcceptanceDatasetCloser
{
  void operator()( GDALDataset *dataset ) const { if ( dataset ) GDALClose( dataset ); }
};
using PiAcceptanceDataset = std::unique_ptr<GDALDataset, PiAcceptanceDatasetCloser>;

QString piAcceptanceSha256Hex( const QByteArray &data )
{
  return QString::fromLatin1( QCryptographicHash::hash( data, QCryptographicHash::Sha256 ).toHex() );
}

void piAcceptanceWriteFile( const QString &path, const QByteArray &data, bool executable = false )
{
  REQUIRE( QDir().mkpath( QFileInfo( path ).absolutePath() ) );
  QFile file( path );
  REQUIRE( file.open( QIODevice::WriteOnly ) );
  REQUIRE( file.write( data ) == data.size() );
  file.close();
  if ( executable )
    QFile::setPermissions( path, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner );
}

QByteArray piAcceptanceReadFile( const QString &path )
{
  QFile file( path );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  return file.readAll();
}

bool piAcceptanceWriteRedNirGeoTiff( const QString &path, float redValue, float nirValue )
{
  ensureGdalInit();
  GDALDriver *driver = GetGDALDriverManager()->GetDriverByName( "GTiff" );
  if ( !driver )
    return false;
  PiAcceptanceDataset dataset( driver->Create( path.toUtf8().constData(), 4, 3, 2, GDT_Float32, nullptr ) );
  if ( !dataset )
    return false;
  const std::array<double, 6> grid = { 300000, 10, 0, 4000000, 0, -10 };
  if ( dataset->SetGeoTransform( const_cast<double *>( grid.data() ) ) != CE_None )
    return false;
  OGRSpatialReference crs;
  if ( crs.importFromEPSG( 32648 ) != OGRERR_NONE )
    return false;
  char *wkt = nullptr;
  if ( crs.exportToWkt( &wkt ) != OGRERR_NONE )
    return false;
  const bool projected = dataset->SetProjection( wkt ) == CE_None;
  CPLFree( wkt );
  if ( !projected )
    return false;
  const std::vector<float> red( 12, redValue );
  const std::vector<float> nir( 12, nirValue );
  return dataset->GetRasterBand( 1 )->RasterIO( GF_Write, 0, 0, 4, 3, const_cast<float *>( red.data() ), 4, 3, GDT_Float32, 0, 0 ) == CE_None
      && dataset->GetRasterBand( 2 )->RasterIO( GF_Write, 0, 0, 4, 3, const_cast<float *>( nir.data() ), 4, 3, GDT_Float32, 0, 0 ) == CE_None;
}

QString piAcceptanceHostNode()
{
#ifdef SICNU_TEST_HOST_NODE_EXECUTABLE
  const QString compiled = QStringLiteral( SICNU_TEST_HOST_NODE_EXECUTABLE );
  if ( !compiled.isEmpty() && QFileInfo::exists( compiled ) )
    return compiled;
#endif
  return QStandardPaths::findExecutable( QStringLiteral( "node" ) );
}

// pi_process.cpp's shipping target and node executable name (SICNU_PI_NATIVE_TARGET
// / SICNU_PI_NODE_EXECUTABLE, pi_process.cpp:44-54): a staged fixture must carry
// the same pair the running product verifies, mirroring test_r31_t02_gui.
#if defined( Q_OS_WIN )
constexpr auto kPiAcceptanceNativeTarget = "x86_64-pc-windows-msvc";
constexpr auto kPiAcceptanceNodeExecutableName = "node.exe";
#elif defined( Q_OS_LINUX ) && defined( Q_PROCESSOR_X86_64 )
constexpr auto kPiAcceptanceNativeTarget = "x86_64-unknown-linux-gnu";
constexpr auto kPiAcceptanceNodeExecutableName = "node";
#else
constexpr auto kPiAcceptanceNativeTarget = "x86_64-pc-windows-msvc";
constexpr auto kPiAcceptanceNodeExecutableName = "node.exe";
#endif

// Stages a Pi install prefix whose node.exe is the host Node binary and whose
// wrapper is a controlled main.mjs importing the real pi/product-runtime
// protocol.mjs and checkpoint.mjs. The receipts carry the pinned
// pi_version/node_version and the compile-time recipe digest, so the product
// PiProcess verification accepts the prefix unchanged.
struct PiAcceptanceStagedPrefix
{
  QTemporaryDir root;
  QString prefix;

  void stage( const QString &nodeExecutable, const QByteArray &mainMjs )
  {
    REQUIRE( root.isValid() );
    prefix = root.filePath( QStringLiteral( "pi-acceptance-fixture" ) );
    const QString sourceDir = QStringLiteral( SICNU_SOURCE_DIR );

    // The pinned SDK lock is renamed on every vendored release; require the
    // exactly-one match in vendor/pi instead of a literal that drifts away.
    const QStringList lockCandidates = QDir( QDir( sourceDir ).filePath( QStringLiteral( "vendor/pi" ) ) )
      .entryList( { QStringLiteral( "pi-*-runtime.lock.json" ) }, QDir::Files, QDir::Name );
    REQUIRE( lockCandidates.size() == 1 );
    const QStringList kRecipeKeys{
      QStringLiteral( "vendor/node/runtime.lock.json" ),
      QStringLiteral( "vendor/pi/package-lock.json" ),
      QStringLiteral( "vendor/pi/package.json" ),
      QStringLiteral( "vendor/pi/patches/0001-model-runtime-auth-context.dist.patch" ),
      QStringLiteral( "vendor/pi/patches/0001-model-runtime-auth-context.source.patch" ),
      QStringLiteral( "vendor/pi/patches/manifest.json" ),
      QStringLiteral( "vendor/pi/" ) + lockCandidates.first(),
    };

    QJsonArray sdkFiles;
    const auto addSdkFile = [&]( const QString &relPath, const QByteArray &bytes, bool executable = false ) {
      piAcceptanceWriteFile( QDir( prefix ).filePath( relPath ), bytes, executable );
      sdkFiles.append( QJsonObject{
        { QStringLiteral( "path" ), relPath },
        { QStringLiteral( "size" ), static_cast<double>( bytes.size() ) },
        { QStringLiteral( "sha256" ), piAcceptanceSha256Hex( bytes ) },
      } );
    };

    addSdkFile( QStringLiteral( "libexec/sicnu-geo-rs/node/" ) + QString::fromLatin1( kPiAcceptanceNodeExecutableName ),
                piAcceptanceReadFile( nodeExecutable ), true );

    QJsonObject recipes;
    for ( const QString &key : kRecipeKeys )
    {
      const QByteArray data = piAcceptanceReadFile( QDir( sourceDir ).filePath( key ) );
      recipes.insert( key, piAcceptanceSha256Hex( data ) );
      addSdkFile( QStringLiteral( "share/sicnu-geo-rs/pi/" ) + key, data );
    }
    REQUIRE( QDir().mkpath( QDir( prefix ).filePath( QStringLiteral( "libexec/sicnu-geo-rs/pi-agent" ) ) ) );

    const QString recipeDigest = piAcceptanceSha256Hex( QJsonDocument( recipes ).toJson( QJsonDocument::Compact ) );
    REQUIRE( recipeDigest == QStringLiteral( SICNU_PI_RECIPE_DIGEST ) );

    const QJsonObject sdkReceipt{
      { QStringLiteral( "schema" ), QStringLiteral( "sicnu.pi-runtime/1" ) },
      { QStringLiteral( "target" ), QString::fromLatin1( kPiAcceptanceNativeTarget ) },
      { QStringLiteral( "pi_version" ), QString::fromLatin1( SICNU_PI_SDK_VERSION ) },
      { QStringLiteral( "node_version" ), QString::fromLatin1( SICNU_PI_NODE_VERSION ) },
      { QStringLiteral( "recipes" ), recipes },
      { QStringLiteral( "files" ), sdkFiles },
    };
    const QByteArray sdkBytes = QJsonDocument( sdkReceipt ).toJson( QJsonDocument::Compact );
    piAcceptanceWriteFile( QDir( prefix ).filePath( QStringLiteral( "share/sicnu-geo-rs/pi-runtime.json" ) ), sdkBytes );

    QJsonArray productFiles;
    QJsonArray sources;
    // version.mjs ships with the wrapper since the pinned-version
    // centralization: checkpoint.mjs imports it, so the staged harness needs
    // the real file to boot.
    for ( const QString &name : { QStringLiteral( "checkpoint.mjs" ),
                                  QStringLiteral( "controlled-session.mjs" ),
                                  QStringLiteral( "main.mjs" ),
                                  QStringLiteral( "protocol.mjs" ),
                                  QStringLiteral( "version.mjs" ) } )
    {
      QByteArray data;
      if ( name == QLatin1String( "main.mjs" ) )
        data = mainMjs;
      else if ( name == QLatin1String( "controlled-session.mjs" ) )
        data = QByteArray( "// Controlled session stubbed in Linux host-Node harness without Pi SDK.\n" );
      else
        data = piAcceptanceReadFile( QDir( sourceDir ).filePath( QStringLiteral( "pi/product-runtime/" ) + name ) );
      const QString relPath = QStringLiteral( "libexec/sicnu-geo-rs/pi-product/" ) + name;
      piAcceptanceWriteFile( QDir( prefix ).filePath( relPath ), data );
      productFiles.append( QJsonObject{
        { QStringLiteral( "path" ), relPath },
        { QStringLiteral( "size" ), static_cast<double>( data.size() ) },
        { QStringLiteral( "sha256" ), piAcceptanceSha256Hex( data ) },
      } );
      sources.append( QJsonObject{
        { QStringLiteral( "path" ), QStringLiteral( "pi/product-runtime/" ) + name },
        { QStringLiteral( "sha256" ), piAcceptanceSha256Hex( data ) },
      } );
    }

    const QJsonObject productReceipt{
      { QStringLiteral( "schema" ), QStringLiteral( "sicnu.pi-product/1" ) },
      { QStringLiteral( "protocol_version" ), 1 },
      { QStringLiteral( "entry" ), QStringLiteral( "libexec/sicnu-geo-rs/pi-product/main.mjs" ) },
      { QStringLiteral( "requires_sdk" ), QJsonObject{
        { QStringLiteral( "target" ), QString::fromLatin1( kPiAcceptanceNativeTarget ) },
        { QStringLiteral( "pi_version" ), QString::fromLatin1( SICNU_PI_SDK_VERSION ) },
        { QStringLiteral( "node_version" ), QString::fromLatin1( SICNU_PI_NODE_VERSION ) },
        { QStringLiteral( "recipe_digest" ), recipeDigest },
        { QStringLiteral( "receipt_sha256" ), piAcceptanceSha256Hex( sdkBytes ) },
      } },
      { QStringLiteral( "files" ), productFiles },
      { QStringLiteral( "sources" ), sources },
    };
    piAcceptanceWriteFile( QDir( prefix ).filePath( QStringLiteral( "share/sicnu-geo-rs/pi-product.json" ) ),
                           QJsonDocument( productReceipt ).toJson( QJsonDocument::Compact ) );
  }
};

// Controlled Pi wrapper: drives the real product protocol.mjs (PrivateSession,
// JsonLineDecoder, redaction, budgets) and checkpoint.mjs over sicnu.pi/1. On
// the first prompt it requests the registered rs:spectral_index NDVI tool with
// the PARAMS-borne paths; after the host tool result it answers with the
// committed assetId. A restored checkpoint answers prose without any tool call.
QByteArray piAcceptanceBuildControlledMainJs()
{
  return QByteArray( R"JS(
import { readFile } from 'node:fs/promises';
import { createHash } from 'node:crypto';
import { JsonLineDecoder, PrivateSession, ProtocolError, LIMITS } from './protocol.mjs';
import { restoreCheckpoint } from './checkpoint.mjs';

class FakeSessionManager {
  #header;
  #entries;
  #leafId;
  #seq;
  constructor(header, entries, leafId) {
    this.#header = header;
    this.#entries = entries;
    this.#leafId = leafId;
    this.#seq = entries.length;
  }
  static inMemory(cwd, _unused, items = []) {
    const header = items.length ? { ...items[0], cwd } : {
      type: 'session', version: 3, id: 'sdk-fixture-1', timestamp: '2026-11-16T00:00:00.000Z', cwd,
    };
    const entries = items.length > 1 ? structuredClone(items.slice(1)) : [];
    const leafId = entries.length ? entries[entries.length - 1].id : null;
    return new FakeSessionManager(header, entries, leafId);
  }
  resetLeaf() { this.#leafId = null; }
  branch(id) { this.#leafId = id; }
  getHeader() { return this.#header; }
  getEntries() { return this.#entries; }
  getLeafId() { return this.#leafId; }
  appendMessage(message) {
    const id = 'm-' + (++this.#seq);
    this.#entries.push({ type: 'message', id, parentId: this.#leafId, timestamp: '2026-11-16T00:00:00.000Z', message });
    this.#leafId = id;
  }
  buildSessionContext() {
    const byId = new Map(this.#entries.map((e) => [e.id, e]));
    const active = [];
    for (let id = this.#leafId; id !== null; id = byId.get(id)?.parentId ?? null) active.push(byId.get(id));
    active.reverse();
    return { messages: active.filter((e) => e.type === 'message').map((e) => e.message) };
  }
}

async function createMockControlled({ cwd, profile, tools, checkpoint, checkpointBindings, onToolRequest }) {
  if (process.env.OPENAI_API_KEY || process.argv.includes(profile.apiKey)) {
    throw new Error('SECRET_LEAK');
  }
  let manager;
  let restored = false;
  if (checkpoint) {
    manager = restoreCheckpoint(FakeSessionManager, checkpoint, {
      conversationId: checkpointBindings.conversationId,
      projectId: checkpointBindings.projectId,
      systemPromptSha256: checkpointBindings.systemPromptSha256,
      toolRevision: checkpointBindings.toolRevision,
      sdkReceiptSha256: checkpointBindings.sdkReceiptSha256,
      allowedToolNames: checkpointBindings.allowedToolNames,
      currentOwnedCwd: cwd,
    });
    restored = true;
  } else {
    manager = FakeSessionManager.inMemory(cwd);
  }

  const sessionSubscribers = new Set();
  const agentSubscribers = new Set();
  const emitSession = (ev) => { for (const fn of sessionSubscribers) fn(ev); };
  const session = {
    isIdle: true,
    sessionManager: manager,
    agent: {
      async streamFunction() {
        return {
          push() {},
          async *[Symbol.asyncIterator]() {},
          async result() { return { usage: { input: 24, output: 12, cacheRead: 0, cacheWrite: 0, totalTokens: 36 } }; },
        };
      },
      subscribe(fn) { agentSubscribers.add(fn); return () => agentSubscribers.delete(fn); },
    },
    subscribe(fn) { sessionSubscribers.add(fn); return () => sessionSubscribers.delete(fn); },
    async abort() {},
    dispose() {},
  };

  return {
    session,
    async prompt(rawText) {
      session.isIdle = false;
      const turn = JSON.parse(rawText);
      const userText = turn.userText || rawText;
      const marker = userText.indexOf('PARAMS:');
      const params = marker >= 0 ? JSON.parse(userText.slice(marker + 7)) : {};
      if (params.expectedLang && turn.replyLanguage !== params.expectedLang) {
        throw new Error('LANGUAGE_MISMATCH');
      }

      const stream = await session.agent.streamFunction({}, {}, {});
      for await (const _chunk of stream) {}
      await stream.result();

      const u = { input: 24, output: 12, cacheRead: 0, cacheWrite: 0, totalTokens: 36, cost: { input: 0, output: 0, cacheRead: 0, cacheWrite: 0, total: 0 } };
      manager.appendMessage({ role: 'user', content: rawText, timestamp: 1 });

      let answer;
      if (restored) {
        const priorEntries = manager.getEntries().length - 1;
        answer = 'RESTORED_FOLLOWUP:prior=' + priorEntries;
      } else {
        const spectral = tools.find((t) => t.canonicalId === 'rs:spectral_index');
        if (!spectral) throw new Error('MISSING_SPECTRAL_TOOL');
        for (const fn of agentSubscribers) await fn({ type: 'tool_execution_start' });
        const callArgs = { input: params.input, output: params.output, index: 'NDVI', red: 1, nir: 2 };
        manager.appendMessage({
          role: 'assistant',
          content: [{ type: 'toolCall', id: 'pi-call-ndvi-1', name: spectral.name, arguments: callArgs }],
          api: 'openai-completions', provider: 'exp-rs-product', model: 'fixture-pi-model', usage: u, stopReason: 'toolUse', timestamp: 2,
        });
        const result = await onToolRequest({
          toolCallId: 'pi-call-ndvi-1',
          canonicalId: 'rs:spectral_index',
          arguments: callArgs,
        });
        const ok = result && (result.status === 'success' || result.status === 'ok');
        manager.appendMessage({
          role: 'toolResult',
          toolCallId: 'pi-call-ndvi-1',
          toolName: spectral.name,
          content: [{ type: 'text', text: JSON.stringify(result || {}) }],
          isError: !ok,
          timestamp: 3,
        });
        answer = ok ? ('PI_DELIVERED:' + (result.assetId || 'ok')) : 'PI_TOOL_ERROR';
      }

      manager.appendMessage({
        role: 'assistant',
        content: [{ type: 'text', text: answer }],
        api: 'openai-completions', provider: 'exp-rs-product', model: 'fixture-pi-model', usage: u, stopReason: 'stop', timestamp: 4,
      });
      emitSession({ type: 'message_update', assistantMessageEvent: { type: 'text_delta', delta: answer } });
      session.isIdle = true;
      emitSession({ type: 'agent_settled', aborted: false });
    },
  };
}

async function run() {
  const sdkBytes = await readFile(new URL('../../../share/sicnu-geo-rs/pi-runtime.json', import.meta.url));
  const sdkReceiptSha256 = createHash('sha256').update(sdkBytes).digest('hex');
  const sdk = JSON.parse(sdkBytes.toString('utf8'));
  const decoder = new JsonLineDecoder();
  let stopped = false;
  const protocol = new PrivateSession({
    metadata: { nodeVersion: sdk.node_version, piVersion: sdk.pi_version, sdkReceiptSha256 },
    createSession: createMockControlled,
    emit(frame) {
      const line = `${JSON.stringify(frame)}\n`;
      if (Buffer.byteLength(line) - 1 > LIMITS.frameBytes) throw new ProtocolError('OUTPUT_BACKPRESSURE');
      process.stdout.write(line);
    },
  });
  const terminate = async (reason, code = 0) => {
    if (stopped) return;
    stopped = true;
    try { await protocol.disconnect(reason); } catch {}
    await new Promise((done) => process.stdout.write('', done));
    process.exit(code);
  };
  for await (const chunk of process.stdin) {
    for (const frame of decoder.push(chunk)) {
      await protocol.accept(frame);
      if (frame.type === 'shutdown') { await terminate('shutdown', 0); return; }
    }
  }
  await terminate('eof', 0);
}

run().catch(() => { process.exit(1); });
)JS" );
}

void piAcceptanceWriteEvidence( const QString &path, const QJsonObject &evidence )
{
  if ( path.isEmpty() )
    return;
  piAcceptanceWriteFile( path, QJsonDocument( evidence ).toJson( QJsonDocument::Indented ) );
}

// Offscreen evidence screenshot (GOAL autonomy: QWidget::grab()). No-op unless
// SICNU_PI_P4_SCREENSHOT_DIR is set; never writes outside that directory.
void piAcceptanceGrabWidget( QWidget *widget, const QString &screenshotDir, const QString &name )
{
  if ( screenshotDir.isEmpty() || widget == nullptr )
    return;
  const QPixmap shot = widget->grab();
  REQUIRE( QDir().mkpath( screenshotDir ) );
  const QString path = QDir( screenshotDir ).filePath( name );
  REQUIRE( shot.save( path, "PNG" ) );
  INFO( path.toStdString() );
}

namespace trace = sicnu::runtime::observability::trace;

} // namespace

TEST_CASE( "Pi acceptance drives one bilingual NDVI delivery through the product Pi backend",
           "[agent][ui][pi][acceptance]" )
{
  ensureQtApp();
  if ( qEnvironmentVariable( "SICNU_PI_P4_ACCEPTANCE" ) != QLatin1String( "1" ) )
    SKIP( "Acceptance driver runs only with SICNU_PI_P4_ACCEPTANCE=1." );
  const bool realModel = qEnvironmentVariable( "SICNU_PI_P4_REAL" ) == QLatin1String( "1" );
  const QString language = qEnvironmentVariable( "SICNU_PI_P4_LANGUAGE" );
  if ( language != QLatin1String( "en" ) && language != QLatin1String( "zh_CN" ) )
    SKIP( "SICNU_PI_P4_LANGUAGE must be exactly en or zh_CN." );
  const bool chinese = language == QLatin1String( "zh_CN" );
  const QString evidencePath = qEnvironmentVariable( "SICNU_PI_P4_EVIDENCE" );

  QElapsedTimer totalTimer;
  totalTimer.start();

  if ( realModel )
  {
    // ----- Real-model branch -------------------------------------------------
    // Requires the three prepared stages and real credentials from env vars.
    QStringList missing;
    for ( const char *name : { "SICNU_TEST_PI_PRODUCT_PREFIX", "SICNU_TEST_PYTHON_ENV_ROOT",
                               "SICNU_PI_P4_API_KEY", "SICNU_PI_P4_BASE_URL", "SICNU_PI_P4_MODEL" } )
      if ( qEnvironmentVariable( name ).isEmpty() )
        missing << QLatin1String( name );
    if ( !missing.isEmpty() )
    {
      const std::string reason = "Real-model branch requires prepared stages and credentials; missing: "
        + missing.join( QStringLiteral( ", " ) ).toStdString();
      SKIP( reason.c_str() );
    }

    const QString piPrefix = qEnvironmentVariable( "SICNU_TEST_PI_PRODUCT_PREFIX" );
    const QByteArray environmentRoot = QByteArray::fromStdString( sicnu::portable::envUtf8( "SICNU_TEST_PYTHON_ENV_ROOT" ) );

    const QString realPreviousBackend = QSettings().value( QStringLiteral( "agent/conversationBackend" ) ).toString();
    QSettings().setValue( QStringLiteral( "agent/conversationBackend" ), QStringLiteral( "pi" ) );
    const auto restoreRealBackend = qScopeGuard( [&] {
      QSettings().setValue( QStringLiteral( "agent/conversationBackend" ),
                            realPreviousBackend.isEmpty() ? QStringLiteral( "native" ) : realPreviousBackend );
    } );
    QTemporaryDir workspace;
    REQUIRE( workspace.isValid() );
    PiAcceptanceScopedEnv envWorkspace( "SICNU_MCP_WORKSPACE", workspace.path().toUtf8() );
    PiAcceptanceScopedEnv envPythonRoot( "SICNU_PYTHON_ENV_ROOT", environmentRoot );
    PiAcceptanceScopedEnv envPythonExec( "SICNU_PYTHON_EXECUTION", "trusted_local" );
    PiAcceptanceScopedEnv envCheckpoint( "SICNU_CHECKPOINT_DIR", workspace.filePath( "checkpoints" ).toUtf8() );
    PiAcceptanceScopedEnv envWorker( "SICNU_WORKER_EXECUTION", "off" );
    PiAcceptanceScopedEnv envLang( "SICNU_LANG", "" );

    QSettings uiSettings;
    const QString languageKey = QStringLiteral( "preferences/uiLanguage" );
    const bool hadLanguagePreference = uiSettings.contains( languageKey );
    const QVariant previousLanguage = uiSettings.value( languageKey );
    exprs_test::removeApplicationTranslators();
    uiSettings.setValue( languageKey, language );
    const auto restoreTranslations = qScopeGuard( [&] {
      exprs_test::removeApplicationTranslators();
      if ( hadLanguagePreference )
        uiSettings.setValue( languageKey, previousLanguage );
      else
        uiSettings.remove( languageKey );
    } );
    const QString appliedLanguage = SicnuUi::installUiTranslations( *qApp, { QStringLiteral( SICNU_TEST_TRANSLATIONS_DIR ) } );
    REQUIRE( appliedLanguage == language );

    const std::array<double, 6> grid = { 300000, 10, 0, 4000000, 0, -10 };
    // The real branch writes the canonical two-input change-mask workspace used
    // by the generated test above; the real model must propose python_run_script.
    AtomicAlgorithmRegistry::instance().initialize();
    auto *driver = GetGDALDriverManager()->GetDriverByName( "GTiff" );
    REQUIRE( driver != nullptr );
    const auto writeInput = [&]( const QString &path, std::array<float, 12> pixels ) {
      PiAcceptanceDataset raster( driver->Create( path.toUtf8().constData(), 4, 3, 1, GDT_Float32, nullptr ) );
      REQUIRE( raster != nullptr );
      auto transform = grid;
      REQUIRE( raster->SetGeoTransform( transform.data() ) == CE_None );
      OGRSpatialReference crs;
      REQUIRE( crs.importFromEPSG( 32648 ) == OGRERR_NONE );
      char *wkt = nullptr;
      REQUIRE( crs.exportToWkt( &wkt ) == OGRERR_NONE );
      REQUIRE( raster->SetProjection( wkt ) == CE_None );
      CPLFree( wkt );
      REQUIRE( raster->GetRasterBand( 1 )->SetNoDataValue( -9999 ) == CE_None );
      REQUIRE( raster->GetRasterBand( 1 )->RasterIO( GF_Write, 0, 0, 4, 3, pixels.data(), 4, 3, GDT_Float32, 0, 0 ) == CE_None );
    };
    const QString before = workspace.filePath( "before.tif" );
    const QString after = workspace.filePath( "after.tif" );
    const QString output = workspace.filePath( "change_mask.tif" );
    writeInput( before, { .1f, .2f, -9999.f, .4f, .5f, .6f, .7f, .8f, .9f, .1f, -9999.f, .2f } );
    writeInput( after, { .4f, .25f, .8f, .8f, .55f, .9f, .72f, .5f, .85f, -9999.f, .9f, .21f } );

    DataManager data;
    auto &center = sicnu::TaskCenter::instance();
    center.setCatalog( &data );
    const auto resetCatalog = qScopeGuard( [&] { center.setCatalog( nullptr ); } );
    QList<AssetId> inputAssets;
    for ( const auto &path : { before, after } )
    {
      RegisterRequest request;
      request.source.providerKey = QStringLiteral( "gdal" );
      request.source.canonicalSource = path;
      const auto registered = data.registerSource( request );
      REQUIRE_FALSE( registered.assetId.isNull() );
      inputAssets.append( registered.assetId );
    }

    const QString scriptText = R"PY(import numpy as np
import rasterio
assert isinstance(inputs, tuple) and all(isinstance(path, str) for path in inputs)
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
    const QString prompt = QStringLiteral(
      "Compute the NDVI change mask for the two registered rasters. Call the "
      "python_run_script tool once with profile_id \"geospatial-v1\", inputs "
      "[\"%1\", \"%2\"], output \"%3\", and exactly this script:\n%4" )
      .arg( before, after, output, scriptText );

    const std::shared_ptr<trace::ITraceSink> previousSink = trace::Trace::sink();
    const auto ringSink = std::make_shared<trace::RingTraceSink>( 64 );
    trace::Trace::install( ringSink );
    const auto restoreSink = qScopeGuard( [&] { trace::Trace::install( previousSink ); } );

    const QString checkpointDirectory = workspace.filePath( QStringLiteral( "pi-conversations" ) );
    AgentCopilotDockWidget dock( nullptr, center, piPrefix, checkpointDirectory );
    dock.setContext( &data, nullptr );

    // Credentials come from env vars; with the keychain disabled for tests the
    // injected profile lives in the redirected process-local settings store
    // only, and is blanked again before the run ends.
    LlmProviderProfile profile;
    profile.baseUrl = qEnvironmentVariable( "SICNU_PI_P4_BASE_URL" );
    profile.modelName = qEnvironmentVariable( "SICNU_PI_P4_MODEL" );
    profile.apiKey = qEnvironmentVariable( "SICNU_PI_P4_API_KEY" );
    profile.id = QStringLiteral( "pi-p4-real" );
    profile.name = QStringLiteral( "Pi P4 real model" );
    // TE-11-F06: restore the prior active profile on EVERY exit path — any
    // failed REQUIRE between here and the cleanup line used to leave the
    // credential-bearing real-model profile installed in settings.
    const LlmProviderProfile prevActiveProfile = LlmConfigManager::activeProfile();
    const auto restoreActiveProfile = qScopeGuard( [prevActiveProfile] {
      LlmConfigManager::setActiveProfile( prevActiveProfile );
    } );
    ( void )restoreActiveProfile;
    LlmConfigManager::setActiveProfile( profile );

    long taskId = -1;
    bool hostCompletedSignal = false;
    QObject observer;
    QObject::connect( &center, &sicnu::TaskCenter::taskAdded, &observer, [&]( const sicnu::AlgorithmTaskInfo &info ) {
      if ( info.algorithmId == QStringLiteral( "python:run_script" ) )
        taskId = info.taskId;
    } );
    QObject::connect( &center, &sicnu::TaskCenter::taskUpdated, &observer, [&]( const sicnu::AlgorithmTaskInfo &info ) {
      if ( info.taskId == taskId && info.status == sicnu::TaskStatus::Completed )
        hostCompletedSignal = true;
    } );
    const auto cancelPending = qScopeGuard( [&] {
      dock.stopForProjectChange( 5000 );
      if ( taskId >= 0 && !sicnu::isTerminalStatus( center.getTaskInfo( taskId ).status ) )
      {
        center.cancelTask( taskId );
        center.waitForTask( taskId, std::chrono::seconds( 5 ) );
      }
    } );

    dock.sendPrompt( prompt );
    REQUIRE( piAcceptanceUntil( [&] {
      if ( dock.findChild<QWidget *>( QStringLiteral( "planApprovalCard" ) ) != nullptr )
        return true;
      return dock.isRunActive() ? false : true;
    }, 900000 ) );
    auto *approval = dock.findChild<QWidget *>( QStringLiteral( "planApprovalCard" ) );
    REQUIRE( approval != nullptr );
    QPushButton *runButton = dock.findChild<QPushButton *>( QStringLiteral( "agentApproveOperation" ) );
    if ( !runButton )
    {
      // The real branch runs on the same dock build as the generated fixture;
      // fall back to the card's primary button if the named control moved.
      for ( auto *button : approval->findChildren<QPushButton *>() )
        if ( button->property( "primary" ).toBool() )
          runButton = button;
    }
    REQUIRE( runButton != nullptr );
    CHECK( taskId == -1 );
    runButton->click();

    REQUIRE( piAcceptanceUntil( [&] { return hostCompletedSignal && !dock.isRunActive(); }, 900000 ) );
    REQUIRE( taskId >= 0 );
    const auto task = center.getTaskInfo( taskId );
    INFO( task.errorMessage.toStdString() );
    REQUIRE( task.status == sicnu::TaskStatus::Completed );
    CHECK( task.resultPayload["statistics"]["valid_pixels"].asInt() == 9 );
    CHECK( task.resultPayload["statistics"]["changed_pixels"].asInt() == 4 );

    REQUIRE( QFileInfo::exists( output ) );
    const auto asset = data.findByPath( output );
    REQUIRE( asset.has_value() );
    REQUIRE( data.assets().size() == 3 );
    const auto provenance = data.provenance( asset->id() );
    REQUIRE( provenance.has_value() );
    REQUIRE( provenance->inputs.size() == 2 );
    for ( const auto &input : inputAssets )
      CHECK( std::any_of( provenance->inputs.cbegin(), provenance->inputs.cend(),
                         [&]( const DerivationInput &edge ) { return edge.assetId == input; } ) );
    const auto execution = provenance->parameters.value( QStringLiteral( "python_execution" ) ).toObject();
    CHECK( execution.value( QStringLiteral( "profile_id" ) ).toString() == QStringLiteral( "geospatial-v1" ) );
    CHECK( execution.value( QStringLiteral( "script_sha256" ) ).toString()
           == piAcceptanceSha256Hex( scriptText.toUtf8() ) );
    CHECK( execution.value( QStringLiteral( "environment_sha256" ) ).toString().size() == 64 );

    PiAcceptanceDataset raster(
      static_cast<GDALDataset *>( GDALOpen( output.toUtf8().constData(), GA_ReadOnly ) ) );
    REQUIRE( raster != nullptr );
    CHECK( raster->GetRasterBand( 1 )->GetNoDataValue() == 255 );
    CHECK( raster->GetRasterBand( 1 )->GetRasterDataType() == GDT_Byte );
    std::array<double, 6> actualGrid;
    REQUIRE( raster->GetGeoTransform( actualGrid.data() ) == CE_None );
    CHECK( actualGrid == grid );
    OGRSpatialReference actualCrs( raster->GetProjectionRef() ), expectedCrs;
    REQUIRE( expectedCrs.importFromEPSG( 32648 ) == OGRERR_NONE );
    CHECK( actualCrs.IsSame( &expectedCrs ) );
    std::array<unsigned char, 12> actual;
    REQUIRE( raster->GetRasterBand( 1 )->RasterIO( GF_Read, 0, 0, 4, 3, actual.data(), 4, 3, GDT_Byte, 0, 0 ) == CE_None );
    const std::array<unsigned char, 12> expected = { 1, 0, 255, 1, 0, 1, 0, 1, 0, 255, 255, 0 };
    CHECK( actual == expected );

    bool foundRealMetrics = false;
    QJsonObject metricsSnapshot;
    for ( const auto &event : ringSink->snapshot() )
    {
      if ( event.event != "agent.run.metrics" )
        continue;
      const QJsonObject detail = QJsonDocument::fromJson( QByteArray::fromStdString( event.detail ) ).object();
      if ( detail.value( QStringLiteral( "backend" ) ).toString() != QLatin1String( "pi" ) )
        continue;
      foundRealMetrics = true;
      metricsSnapshot = detail;
      CHECK( detail.value( QStringLiteral( "schema" ) ).toString() == QLatin1String( "sicnu.agent-metrics/1" ) );
      CHECK( detail.value( QStringLiteral( "status" ) ).toString() == QLatin1String( "ok" ) );
      CHECK( detail.value( QStringLiteral( "cost_status" ) ).toString() == QLatin1String( "unpriced" ) );
      CHECK( detail.value( QStringLiteral( "cost" ) ).isNull() );
      CHECK( detail.value( QStringLiteral( "first_model_delta_us" ) ).toDouble() > 0 );
      CHECK( detail.value( QStringLiteral( "elapsed_us" ) ).toDouble() > 0 );
      CHECK( detail.value( QStringLiteral( "tokens" ) ).toObject().value( QStringLiteral( "totalTokens" ) ).toDouble() > 0 );
      const QByteArray encoded = QByteArray::fromStdString( trace::encodeNdjson( event ) );
      CHECK_FALSE( encoded.contains( profile.apiKey.toUtf8() ) );
      CHECK_FALSE( encoded.contains( profile.baseUrl.toUtf8() ) );
      CHECK_FALSE( encoded.contains( profile.modelName.toUtf8() ) );
    }
    REQUIRE( foundRealMetrics );

    QJsonObject evidence{
      { QStringLiteral( "schema" ), QStringLiteral( "sicnu.pi-p4-acceptance/1" ) },
      { QStringLiteral( "mode" ), QStringLiteral( "real" ) },
      { QStringLiteral( "scenario" ), QStringLiteral( "python_run_script" ) },
      { QStringLiteral( "language" ), appliedLanguage },
      { QStringLiteral( "pi_version" ), QString::fromLatin1( SICNU_PI_SDK_VERSION ) },
      { QStringLiteral( "status" ), QStringLiteral( "passed" ) },
      { QStringLiteral( "oracle" ), QJsonObject{
        { QStringLiteral( "valid_pixels_9" ), true },
        { QStringLiteral( "changed_pixels_4" ), true },
        { QStringLiteral( "all_12_pixels_mask" ), true },
        { QStringLiteral( "nodata_255" ), true },
        { QStringLiteral( "datatype_byte" ), true },
        { QStringLiteral( "grid_preserved" ), true },
        { QStringLiteral( "epsg_32648" ), true },
        { QStringLiteral( "output_geotiff" ), true },
        { QStringLiteral( "asset_id" ), asset->id().toString() },
        { QStringLiteral( "lineage_inputs_2" ), true },
        { QStringLiteral( "script_identity" ), true },
        { QStringLiteral( "environment_identity" ), true },
      } },
      { QStringLiteral( "metrics" ), metricsSnapshot },
      { QStringLiteral( "task" ), QJsonObject{
        { QStringLiteral( "algorithm_id" ), QStringLiteral( "python:run_script" ) },
        { QStringLiteral( "native_id" ), static_cast<double>( taskId ) },
        { QStringLiteral( "status" ), QStringLiteral( "completed" ) } } },
      { QStringLiteral( "durations_ms" ), QJsonObject{
        { QStringLiteral( "total" ), static_cast<double>( totalTimer.elapsed() ) } } },
    };
    piAcceptanceWriteEvidence( evidencePath, evidence );
    // Blank the injected profile so no credential outlives the run in the
    // redirected settings store.
    LlmProviderProfile realCleanup;
    realCleanup.id = QStringLiteral( "acceptance-cleanup" );
    LlmConfigManager::setActiveProfile( realCleanup );
    return;
  }

  // ----- Fixture branch (staged host-Node Pi prefix, real product protocol) --
  const QString nodeBin = piAcceptanceHostNode();
  if ( nodeBin.isEmpty() )
    SKIP( "No host Node binary found to run the staged Pi acceptance fixture." );

  AtomicAlgorithmRegistry::instance().initialize();
  sicnu::agent::tool_catalog::AgentToolCatalog::instance().initializeDefaults();

  PiAcceptanceStagedPrefix stagedPrefix;
  stagedPrefix.stage( nodeBin, piAcceptanceBuildControlledMainJs() );

  QTemporaryDir workspace;
  REQUIRE( workspace.isValid() );
  PiAcceptanceScopedEnv envWorkspace( "SICNU_MCP_WORKSPACE", workspace.path().toUtf8() );
  PiAcceptanceScopedEnv envWorker( "SICNU_WORKER_EXECUTION", "off" );
  PiAcceptanceScopedEnv envLang( "SICNU_LANG", "" );

  const QString projectPath = workspace.filePath( chinese ? QStringLiteral( "acceptance_zh.qgs" )
                                                          : QStringLiteral( "acceptance_en.qgs" ) );
  const QString previousProjectFile = QgsProject::instance()->fileName();
  const auto restoreProjectFile = qScopeGuard( [&] { QgsProject::instance()->setFileName( previousProjectFile ); } );
  REQUIRE( QgsProject::instance()->write( projectPath ) );

  QSettings uiSettings;
  const QString languageKey = QStringLiteral( "preferences/uiLanguage" );
  const bool hadLanguagePreference = uiSettings.contains( languageKey );
  const QVariant previousLanguage = uiSettings.value( languageKey );
  exprs_test::removeApplicationTranslators();
  uiSettings.setValue( languageKey, language );
  const auto restoreTranslations = qScopeGuard( [&] {
    exprs_test::removeApplicationTranslators();
    if ( hadLanguagePreference )
      uiSettings.setValue( languageKey, previousLanguage );
    else
      uiSettings.remove( languageKey );
  } );
  const QString appliedLanguage = SicnuUi::installUiTranslations( *qApp, { QStringLiteral( SICNU_TEST_TRANSLATIONS_DIR ) } );
  REQUIRE( appliedLanguage == language );

  const QString previousBackend = QSettings().value( QStringLiteral( "agent/conversationBackend" ) ).toString();
  QSettings().setValue( QStringLiteral( "agent/conversationBackend" ), QStringLiteral( "pi" ) );
  const auto restoreBackend = qScopeGuard( [&] {
    QSettings().setValue( QStringLiteral( "agent/conversationBackend" ),
                          previousBackend.isEmpty() ? QStringLiteral( "native" ) : previousBackend );
  } );

  const QString inputTif = workspace.filePath( QStringLiteral( "acceptance_red_nir.tif" ) );
  const QString outputTif = workspace.filePath( QStringLiteral( "acceptance_ndvi.tif" ) );
  REQUIRE( piAcceptanceWriteRedNirGeoTiff( inputTif, 0.2f, 0.6f ) );

  DataManager data;
  auto &center = sicnu::TaskCenter::instance();
  center.setCatalog( &data );
  const auto resetCatalog = qScopeGuard( [&] { center.setCatalog( nullptr ); } );
  RegisterRequest inputRequest;
  inputRequest.source.providerKey = QStringLiteral( "gdal" );
  inputRequest.source.canonicalSource = inputTif;
  const auto inputRegistered = data.registerSource( inputRequest );
  REQUIRE_FALSE( inputRegistered.assetId.isNull() );

  const std::shared_ptr<trace::ITraceSink> previousSink = trace::Trace::sink();
  const auto ringSink = std::make_shared<trace::RingTraceSink>( 64 );
  trace::Trace::install( ringSink );
  const auto restoreSink = qScopeGuard( [&] { trace::Trace::install( previousSink ); } );

  const QString checkpointDirectory = workspace.filePath( QStringLiteral( "pi-conversations" ) );
  AgentCopilotDockWidget dock( nullptr, center, stagedPrefix.prefix, checkpointDirectory );
  dock.setContext( &data, nullptr );
  const char *translationContext = dock.metaObject()->className();
  const QString completedLabel = QCoreApplication::translate( translationContext, "Completed" );
  const QString succeededLabel = QCoreApplication::translate( translationContext, "Succeeded" );
  if ( chinese )
  {
    CHECK( completedLabel != QStringLiteral( "Completed" ) );
    CHECK( succeededLabel != QStringLiteral( "Succeeded" ) );
  }
  else
  {
    CHECK( completedLabel == QStringLiteral( "Completed" ) );
    CHECK( succeededLabel == QStringLiteral( "Succeeded" ) );
  }

  // AS-015-safe loopback profile with a synthetic key; the controlled wrapper
  // never contacts any endpoint, and the key must not leak into the UI/trace.
  const QByteArray fixtureApiKey = QByteArray( "sk-pi-acceptance-not-for-logs" );
  LlmProviderProfile profile;
  profile.baseUrl = QStringLiteral( "http://127.0.0.1:11434/v1" );
  profile.modelName = QStringLiteral( "fixture-pi-model" );
  profile.apiKey = QString::fromUtf8( fixtureApiKey );
  profile.id = QStringLiteral( "pi-p4-acceptance-fixture" );
  profile.name = QStringLiteral( "Pi P4 acceptance fixture" );
  LlmConfigManager::setActiveProfile( profile );

  long spectralTaskId = -1;
  bool taskCompleted = false;
  QObject observer;
  QObject::connect( &center, &sicnu::TaskCenter::taskAdded, &observer, [&]( const sicnu::AlgorithmTaskInfo &info ) {
    if ( info.algorithmId == QStringLiteral( "rs:spectral_index" ) )
      spectralTaskId = info.taskId;
  } );
  QObject::connect( &center, &sicnu::TaskCenter::taskUpdated, &observer, [&]( const sicnu::AlgorithmTaskInfo &info ) {
    if ( info.taskId == spectralTaskId && info.status == sicnu::TaskStatus::Completed )
      taskCompleted = true;
  } );

  const QJsonObject promptParams{
    { QStringLiteral( "input" ), inputTif },
    { QStringLiteral( "output" ), outputTif },
    { QStringLiteral( "expectedLang" ), appliedLanguage },
  };
  QElapsedTimer settleTimer;
  dock.sendPrompt( QStringLiteral( "Run rs:spectral_index NDVI workflow PARAMS:" )
                   + QString::fromUtf8( QJsonDocument( promptParams ).toJson( QJsonDocument::Compact ) ) );
  REQUIRE( piAcceptanceUntil( [&] {
    if ( dock.findChild<QPushButton *>( QStringLiteral( "agentApproveOperation" ) ) != nullptr )
      return true;
    return dock.isRunActive() ? false : true;
  }, 120000 ) );
  auto *approveButton = dock.findChild<QPushButton *>( QStringLiteral( "agentApproveOperation" ) );
  REQUIRE( approveButton != nullptr );
  CHECK( spectralTaskId == -1 );
  CHECK_FALSE( QFileInfo::exists( outputTif ) );
  const QString screenshotDir = qEnvironmentVariable( "SICNU_PI_P4_SCREENSHOT_DIR" );
  piAcceptanceGrabWidget( dock.findChild<QWidget *>( QStringLiteral( "planApprovalCard" ) ), screenshotDir,
                          QStringLiteral( "approval-%1.png" ).arg( language ) );
  piAcceptanceGrabWidget( &dock, screenshotDir, QStringLiteral( "approval-full-%1.png" ).arg( language ) );
  approveButton->click();

  settleTimer.start();
  REQUIRE( piAcceptanceUntil( [&] { return taskCompleted && !dock.isRunActive(); }, 120000 ) );
  CHECK( spectralTaskId > 0 );
  piAcceptanceGrabWidget( &dock, screenshotDir, QStringLiteral( "result-%1.png" ).arg( language ) );

  const auto *details = dock.findChild<QLabel *>( QStringLiteral( "ToolCallCardDetails" ) );
  REQUIRE( details != nullptr );
  const QJsonObject resultJson = QJsonDocument::fromJson( details->text().toUtf8() ).object();
  const QString committedPath = resultJson.value( QStringLiteral( "output" ) ).toString();
  const QString committedAssetId = resultJson.value( QStringLiteral( "assetId" ) ).toString();
  REQUIRE_FALSE( committedAssetId.isEmpty() );
  REQUIRE( QFileInfo::exists( committedPath ) );

  auto *showButton = dock.findChild<QPushButton *>( QStringLiteral( "agentShowResult" ) );
  REQUIRE( showButton != nullptr );
  QString shownAsset;
  QObject::connect( &dock, &AgentCopilotDockWidget::showResultOnMapRequested,
                    &observer, [&]( const QString &assetId ) { shownAsset = assetId; } );
  showButton->click();
  CHECK( shownAsset == committedAssetId );

  ensureGdalInit();
  PiAcceptanceDataset outputDataset(
    static_cast<GDALDataset *>( GDALOpen( committedPath.toUtf8().constData(), GA_ReadOnly ) ) );
  REQUIRE( outputDataset != nullptr );
  CHECK( outputDataset->GetRasterXSize() == 4 );
  CHECK( outputDataset->GetRasterYSize() == 3 );
  std::vector<float> pixels( 12, 0.0f );
  REQUIRE( outputDataset->GetRasterBand( 1 )->RasterIO( GF_Read, 0, 0, 4, 3, pixels.data(), 4, 3, GDT_Float32, 0, 0 ) == CE_None );
  bool allTwelvePixelsNdvHalf = true;
  for ( const float pixel : pixels )
    allTwelvePixelsNdvHalf &= std::abs( pixel - 0.5f ) < 1e-4;
  CHECK( allTwelvePixelsNdvHalf );
  std::array<double, 6> actualGrid;
  REQUIRE( outputDataset->GetGeoTransform( actualGrid.data() ) == CE_None );
  const std::array<double, 6> grid = { 300000, 10, 0, 4000000, 0, -10 };
  CHECK( actualGrid == grid );
  OGRSpatialReference actualCrs( outputDataset->GetProjectionRef() ), expectedCrs;
  REQUIRE( expectedCrs.importFromEPSG( 32648 ) == OGRERR_NONE );
  CHECK( actualCrs.IsSame( &expectedCrs ) );
  REQUIRE( outputDataset->GetDriver() != nullptr );
  CHECK( QLatin1String( outputDataset->GetDriver()->GetDescription() ) == QLatin1String( "GTiff" ) );

  const auto committedAsset = data.findByPath( committedPath );
  REQUIRE( committedAsset.has_value() );
  CHECK( committedAsset->id().toString() == committedAssetId );
  const auto provenance = data.provenance( committedAsset->id() );
  REQUIRE( provenance.has_value() );
  CHECK( provenance->inputs.size() == 1 );
  CHECK( provenance->inputs.first().assetId == inputRegistered.assetId );

  bool sawDeliveredBubble = false;
  for ( const QLabel *label : dock.findChildren<QLabel *>() )
  {
    CHECK_FALSE( label->text().contains( QString::fromUtf8( fixtureApiKey ) ) );
    if ( label->text().contains( QStringLiteral( "PI_DELIVERED:" ) ) )
      sawDeliveredBubble = true;
  }
  CHECK( sawDeliveredBubble );

  bool foundPiMetrics = false;
  QJsonObject metricsSnapshot;
  for ( const auto &event : ringSink->snapshot() )
  {
    if ( event.event != "agent.run.metrics" )
      continue;
    const QJsonObject detail = QJsonDocument::fromJson( QByteArray::fromStdString( event.detail ) ).object();
    if ( detail.value( QStringLiteral( "backend" ) ).toString() != QLatin1String( "pi" ) )
      continue;
    foundPiMetrics = true;
    metricsSnapshot = detail;
    CHECK( detail.value( QStringLiteral( "schema" ) ).toString() == QLatin1String( "sicnu.agent-metrics/1" ) );
    CHECK( detail.value( QStringLiteral( "status" ) ).toString() == QLatin1String( "ok" ) );
    CHECK( detail.value( QStringLiteral( "cost_status" ) ).toString() == QLatin1String( "unpriced" ) );
    CHECK( detail.value( QStringLiteral( "cost" ) ).isNull() );
    CHECK( detail.value( QStringLiteral( "first_model_delta_us" ) ).toDouble() > 0 );
    CHECK( detail.value( QStringLiteral( "elapsed_us" ) ).toDouble() > 0 );
    CHECK( detail.value( QStringLiteral( "tokens" ) ).toObject().value( QStringLiteral( "totalTokens" ) ).toDouble() > 0 );
    CHECK( detail.value( QStringLiteral( "usage_coverage" ) ).toString() == QLatin1String( "reported" ) );
    const QByteArray encoded = QByteArray::fromStdString( trace::encodeNdjson( event ) );
    CHECK_FALSE( encoded.contains( fixtureApiKey ) );
    CHECK_FALSE( encoded.contains( profile.baseUrl.toUtf8() ) );
    CHECK_FALSE( encoded.contains( profile.modelName.toUtf8() ) );
    CHECK_FALSE( encoded.contains( "Run rs:spectral_index" ) );
  }
  REQUIRE( foundPiMetrics );

  // Restore from checkpoint in a fresh dock: history returns, no replay.
  const qsizetype tasksBeforeRestore = center.allTasks().size();
  const qsizetype assetsBeforeRestore = data.assets().size();
  AgentCopilotDockWidget restoredDock( nullptr, center, stagedPrefix.prefix, checkpointDirectory );
  restoredDock.setContext( &data, nullptr );
  auto *restoreButton = restoredDock.findChild<QPushButton *>( QStringLiteral( "agentRestoreConversation" ) );
  REQUIRE( restoreButton != nullptr );
  restoreButton->click();
  REQUIRE( piAcceptanceUntil( [&] { return !restoredDock.isRunActive(); }, 120000 ) );
  bool sawRestoredAnswer = false;
  for ( const QLabel *label : restoredDock.findChildren<QLabel *>() )
    if ( label->text().contains( QStringLiteral( "PI_DELIVERED:" ) ) )
      sawRestoredAnswer = true;
  CHECK( sawRestoredAnswer );
  CHECK( center.allTasks().size() == tasksBeforeRestore );
  CHECK( data.assets().size() == assetsBeforeRestore );
  restoredDock.sendPrompt( QStringLiteral( "Follow-up after restore" ) );
  REQUIRE( piAcceptanceUntil( [&] { return !restoredDock.isRunActive(); }, 120000 ) );
  bool sawRestoredFollowUp = false;
  for ( const QLabel *label : restoredDock.findChildren<QLabel *>() )
    if ( label->text().contains( QStringLiteral( "RESTORED_FOLLOWUP:prior=" ) ) )
      sawRestoredFollowUp = true;
  CHECK( sawRestoredFollowUp );
  CHECK( center.allTasks().size() == tasksBeforeRestore );
  CHECK( data.assets().size() == assetsBeforeRestore );
  piAcceptanceGrabWidget( &restoredDock, screenshotDir, QStringLiteral( "restored-%1.png" ).arg( language ) );

  QJsonObject evidence{
    { QStringLiteral( "schema" ), QStringLiteral( "sicnu.pi-p4-acceptance/1" ) },
    { QStringLiteral( "mode" ), QStringLiteral( "fixture" ) },
    { QStringLiteral( "scenario" ), QStringLiteral( "rs:spectral_index" ) },
    { QStringLiteral( "language" ), appliedLanguage },
    { QStringLiteral( "pi_version" ), QString::fromLatin1( SICNU_PI_SDK_VERSION ) },
    { QStringLiteral( "status" ), QStringLiteral( "passed" ) },
    { QStringLiteral( "oracle" ), QJsonObject{
      { QStringLiteral( "all_12_pixels_ndvi_half" ), allTwelvePixelsNdvHalf },
      { QStringLiteral( "grid_preserved" ), actualGrid == grid },
      { QStringLiteral( "epsg_32648" ), true },
      { QStringLiteral( "output_geotiff" ), true },
      { QStringLiteral( "asset_id" ), committedAssetId },
      { QStringLiteral( "lineage_input_registered" ), true },
      { QStringLiteral( "approval_gate" ), true },
      { QStringLiteral( "show_result_action" ), shownAsset == committedAssetId },
      { QStringLiteral( "restore_without_replay" ), sawRestoredAnswer },
      { QStringLiteral( "bilingual_applied" ), appliedLanguage == language },
    } },
    { QStringLiteral( "metrics" ), metricsSnapshot },
    { QStringLiteral( "tool_call_ids" ), QJsonArray{ QStringLiteral( "pi-call-ndvi-1" ) } },
    { QStringLiteral( "task" ), QJsonObject{
      { QStringLiteral( "algorithm_id" ), QStringLiteral( "rs:spectral_index" ) },
      { QStringLiteral( "native_id" ), static_cast<double>( spectralTaskId ) },
      { QStringLiteral( "status" ), QStringLiteral( "completed" ) } } },
    { QStringLiteral( "durations_ms" ), QJsonObject{
      { QStringLiteral( "settle" ), static_cast<double>( settleTimer.elapsed() ) },
      { QStringLiteral( "total" ), static_cast<double>( totalTimer.elapsed() ) } } },
  };
  piAcceptanceWriteEvidence( evidencePath, evidence );
  // Blank the fixture profile so the redirected settings store holds no
  // endpoint/key pairing after the run.
  LlmProviderProfile fixtureCleanup;
  fixtureCleanup.id = QStringLiteral( "acceptance-cleanup" );
  LlmConfigManager::setActiveProfile( fixtureCleanup );
}
