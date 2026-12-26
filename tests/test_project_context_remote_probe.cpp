// test_project_context_remote_probe.cpp - end-to-end proof that the #66 host
// (ProjectContext) wires a NetworkProbe into the DataManager's remote-map
// providers, so a remote-map asset registers Ready (not Offline) when the
// service answers.
//
// This is the integration test that closes #66: the unit tests
// (test_remote_map_capabilities_parser, test_network_probe) prove the parser +
// probe logic in isolation; this test proves the host wiring connects them to
// the DataManager.
#include <catch2/catch_test_macros.hpp>

#include <QByteArray>
#include <QFileInfo>
#include <QHostAddress>
#include <QMap>
#include <QString>
#include <QTcpServer>
#include <QTcpSocket>
#include <QThread>
#include <atomic>
#include <QTemporaryDir>

#include <vector>

#include <gdal.h>
#include <cpl_conv.h>

#include <qgsapplication.h>
#include <qgslayertree.h>
#include <qgsmapcanvas.h>
#include <qgsmaplayerstore.h>
#include <qgsproject.h>

#include "app/display/network_probe.h"
#include "app/project_context.h"
#include "data/asset_types.h"
#include "data/data_asset.h"
#include "data/data_manager.h"
#include "data/internal/network_probe.h"
#include "data/source_descriptor.h"

using sicnu::app::ProjectContext;
using sicnu::data::AssetState;
using sicnu::data::RemoteMapService;
using sicnu::data::SourceDescriptor;
using sicnu::display::CapabilitiesFetcher;
using sicnu::display::CapabilitiesResponse;
using sicnu::display::QgisNetworkProbe;

namespace
{

void ensureQgisApplication()
{
  if ( QCoreApplication::instance() )
    return;
  static int argc = 1;
  static char applicationName[] = "test_project_context_remote_probe";
  static char *argv[] = { applicationName, nullptr };
  static auto *application = new QgsApplication( argc, argv, true );
  (void)application;
  QgsApplication::initQgis();
}

// Synthesise a small GeoTIFF per distinct `relative` path and cache them (plus
// the holding temp dir) for the process lifetime, so tests do not depend on a
// committed sample raster under data/samples/. Distinct relative paths yield
// distinct files so the Data Manager does not dedup them by SourceKey.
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

const QByteArray kWmsCaps = QByteArrayLiteral(
  "<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
  "<WMS_Capabilities version=\"1.3.0\" xmlns=\"http://www.opengis.net/wms\">"
  "  <Capability>"
  "    <Request><GetMap><Format>image/png</Format></GetMap></Request>"
  "    <Layer>"
  "      <CRS>EPSG:4326</CRS>"
  "      <EX_GeographicBoundingBox>-180 -90 180 90</EX_GeographicBoundingBox>"
  "      <Layer><Name>imagery</Name></Layer>"
  "    </Layer>"
  "  </Capability>"
  "</WMS_Capabilities>" );

/// A stub fetcher that always returns the canned WMS capabilities — simulates
/// a reachable, healthy WMS service. The probe built on it is what
/// ProjectContext receives.
class ReachableWmsFetcher final : public CapabilitiesFetcher
{
  public:
    std::optional<CapabilitiesResponse>
    fetch( const QString &url, const QString &authConfigId ) const override
    {
      (void)url;
      (void)authConfigId;
      CapabilitiesResponse response;
      response.httpStatus = 200;
      response.body = kWmsCaps;
      response.contentType = QStringLiteral( "text/xml" );
      return response;
    }
};

SourceDescriptor wmsSource()
{
  SourceDescriptor descriptor;
  descriptor.providerKey = QStringLiteral( "wms" );
  descriptor.canonicalSource = QStringLiteral( "https://demo.example/wms" );
  descriptor.dataOptions.insert( QStringLiteral( "layers" ),
                                 QStringLiteral( "imagery" ) );
  descriptor.dataOptions.insert( QStringLiteral( "crs" ),
                                 QStringLiteral( "EPSG:4326" ) );
  return descriptor;
}

SourceDescriptor wmsSourceAt( const QString &baseUrl )
{
  SourceDescriptor descriptor = wmsSource();
  descriptor.canonicalSource = baseUrl;
  return descriptor;
}

/// Loopback HTTP fixture answering every GET with the canned WMS
/// capabilities document. The server MUST live on its own thread: the
/// production probe fetches through QgsBlockingNetworkRequest, whose
/// main-thread wait is a QWaitCondition sleep — NOT a nested event loop —
/// so a main-thread server is never serviced while the probe is in flight
/// and every probe times out with zero connections accepted. (The previous
/// main-thread fixture documented the opposite assumption; it was written
/// against a nested-event-loop model the vendored blocking request does
/// not implement.)
class LoopbackWmsServer
{
    class Worker : public QObject
    {
      public:
        std::atomic<int> connections{ 0 };

        void startServing( quint16 *portOut )
        {
          m_server = new QTcpServer( this );
          if ( !m_server->listen( QHostAddress::LocalHost, 0 ) )
          {
            *portOut = 0;
            return;
          }
          *portOut = m_server->serverPort();
          QObject::connect( m_server, &QTcpServer::newConnection, this, [this]() {
            while ( QTcpSocket *socket = m_server->nextPendingConnection() )
            {
              connections.fetch_add( 1 );
              const auto respond = [socket]() {
                if ( socket->bytesAvailable() <= 0 )
                  return;
                socket->readAll(); // consume the request head; the payload never varies
                const QByteArray body = kWmsCaps;
                QByteArray response = QByteArrayLiteral( "HTTP/1.1 200 OK\r\n"
                                                         "Content-Type: text/xml\r\n"
                                                         "Content-Length: " ) +
                                      QByteArray::number( body.size() ) +
                                      QByteArrayLiteral( "\r\nConnection: close\r\n\r\n" ) + body;
                socket->write( response );
                socket->flush();
                socket->disconnectFromHost();
              };
              QObject::connect( socket, &QTcpSocket::readyRead, socket, respond );
              // Data already buffered ahead of the connection acceptance never
              // re-emits readyRead — answer it directly.
              respond();
            }
          } );
        }

      private:
        QTcpServer *m_server = nullptr;
    };

  public:
    LoopbackWmsServer()
    {
      m_worker = new Worker;
      m_worker->moveToThread( &m_thread );
      QObject::connect( &m_thread, &QThread::finished, m_worker, &QObject::deleteLater );
      m_thread.start();
      // BlockingQueuedConnection: create the server inside the worker thread
      // (Qt object-affinity rules) and learn the port synchronously.
      QMetaObject::invokeMethod( m_worker, [this]() {
        quint16 p = 0;
        m_worker->startServing( &p );
        m_port = p;
      }, Qt::BlockingQueuedConnection );
      REQUIRE( m_port != 0 );
    }

    ~LoopbackWmsServer()
    {
      m_thread.quit();
      m_thread.wait();
    }

    QString baseUrl() const
    {
      return QStringLiteral( "http://127.0.0.1:%1/wms" ).arg( m_port );
    }

    int connections() const { return m_worker->connections.load(); }

  private:
    QThread m_thread;
    Worker *m_worker = nullptr;
    quint16 m_port = 0;
};

} // namespace

TEST_CASE( "ProjectContext wires the NetworkProbe so a reachable WMS registers Ready",
           "[project_context][remote_probe]" )
{
  // #2842: the probe refuse-closed on private/loopback hosts by default;
  // this suite's loopback server is exactly the SSRF shape the guard blocks,
  // so the wiring proof opts in explicitly (the static latch reads the env
  // once, hence before the first probe in the process).
  qputenv( "SICNU_REMOTEMAP_ALLOW_PRIVATE", "1" );

  ensureQgisApplication();
  QgsProject *project = QgsProject::instance();
  project->clear();
  QgsMapCanvas canvas;
  QgsLayerTree tree;
  QgsMapLayerStore store;
  const sicnu::display::DisplayViewSpec viewSpec{ &canvas, &tree, &store };

  // Build a real probe on a stub fetcher (the host would build a
  // QgsBlockingCapabilitiesFetcher; here we stub to stay hermetic).
  ReachableWmsFetcher fetcher;
  QgisNetworkProbe probe( &fetcher );

  auto created = ProjectContext::createForTesting( viewSpec, &probe );
  REQUIRE( created );
  auto context = created.take();
  sicnu::data::DataManager &manager = context->dataManager();

  // Register a WMS source. With the probe wired, the asset resolves Ready with
  // the parsed structure — NOT Offline (the pre-#66 NoNetworkProbe default).
  const sicnu::data::RegisterResult registered =
      manager.registerSource( sicnu::data::RegisterRequest{ wmsSource() } );
  REQUIRE_FALSE( registered.assetId.isNull() );

  const auto snapshot = manager.asset( registered.assetId );
  REQUIRE( snapshot );
  CHECK( snapshot->state() == AssetState::Ready );
  CHECK( snapshot->kind() == sicnu::data::AssetKind::RemoteMap );
  const auto *structure =
      std::get_if<sicnu::data::RemoteMapStructure>( &snapshot->structure() );
  REQUIRE( structure != nullptr );
  CHECK( structure->valid );
  CHECK( structure->service == RemoteMapService::Wms );
  CHECK( structure->layerNames == QStringList{ QStringLiteral( "imagery" ) } );

  project->clear();
}

TEST_CASE( "ProjectContext default create() builds its own probe (production path)",
           "[project_context][remote_probe]" )
{
  // #2842: the probe refuse-closed on private/loopback hosts by default;
  // this suite's loopback server is exactly the SSRF shape the guard blocks,
  // so the wiring proof opts in explicitly (the static latch reads the env
  // once, hence before the first probe in the process).
  qputenv( "SICNU_REMOTEMAP_ALLOW_PRIVATE", "1" );

  // The production create() (no injected probe) builds a QgisNetworkProbe on a
  // QgsBlockingCapabilitiesFetcher. We can't exercise it against live HTTP
  // here, but we assert the construction succeeds and the context is usable —
  // the wiring is structurally sound (no crash, members initialize in order).
  ensureQgisApplication();
  QgsProject *project = QgsProject::instance();
  project->clear();
  QgsMapCanvas canvas;
  QgsLayerTree tree;
  QgsMapLayerStore store;
  const sicnu::display::DisplayViewSpec viewSpec{ &canvas, &tree, &store };

  auto created = ProjectContext::create( viewSpec );
  REQUIRE( created );
  auto context = created.take();
  // A local raster still registers fine through the production path (the probe
  // is irrelevant to local GDAL providers).
  SourceDescriptor raster;
  raster.providerKey = QStringLiteral( "gdal" );
  raster.canonicalSource =
      syntheticSample( QStringLiteral( "samples/dem_sample.tif" ) );
  const auto registered =
      context->dataManager().registerSource( sicnu::data::RegisterRequest{ raster } );
  REQUIRE_FALSE( registered.assetId.isNull() );
  CHECK( context->dataManager().asset( registered.assetId )->state() ==
         AssetState::Ready );

  // The probe wiring proof: a WMS served over loopback HTTP can ONLY resolve
  // Ready when create() really built a QgisNetworkProbe on a blocking
  // fetcher — an unwired host (NoNetworkProbe default) reports every service
  // Offline without ever attempting a connection, so this registration and
  // the connection count both fail in that regression.
  LoopbackWmsServer wmsServer;
  const auto wmsRegistered = context->dataManager().registerSource(
      sicnu::data::RegisterRequest{ wmsSourceAt( wmsServer.baseUrl() ) } );
  REQUIRE_FALSE( wmsRegistered.assetId.isNull() );
  const auto wmsSnapshot = context->dataManager().asset( wmsRegistered.assetId );
  REQUIRE( wmsSnapshot );
  CHECK( wmsSnapshot->state() == AssetState::Ready );
  const auto *wmsStructure =
      std::get_if<sicnu::data::RemoteMapStructure>( &wmsSnapshot->structure() );
  REQUIRE( wmsStructure != nullptr );
  CHECK( wmsStructure->valid );
  CHECK( wmsStructure->service == RemoteMapService::Wms );
  CHECK( wmsStructure->layerNames == QStringList{ QStringLiteral( "imagery" ) } );
  CHECK( wmsServer.connections() >= 1 );

  project->clear();
}
