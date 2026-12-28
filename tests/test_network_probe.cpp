// test_network_probe.cpp - the #66 concrete QgisNetworkProbe with an injected
// stub fetcher (no live HTTP).
//
// The probe delegates all I/O to a CapabilitiesFetcher interface so its
// state-mapping logic (HTTP status / XML body -> AssetState + structure) is
// unit-testable without the network. The production QgsBlockingCapabilitiesFetcher
// (QgsNetworkAccessManager::blockingGet) is a thin wrapper verified by the
// end-to-end ProjectContext test, not here.
#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <cstdlib>
#include <memory>
#include <optional>

#include <QByteArray>
#include <QCoreApplication>
#include <QDebug>
#include <QElapsedTimer>
#include <QHostAddress>
#include <QMap>
#include <QString>
#include <QTcpServer>
#include <QTcpSocket>
#include <QThread>

#include <qgsapplication.h>

#include "app/display/network_probe.h"
#include "data/asset_types.h"
#include "data/data_asset.h"

using sicnu::data::AssetState;
using sicnu::data::RemoteMapService;
using sicnu::display::CapabilitiesFetcher;
using sicnu::display::CapabilitiesResponse;
using sicnu::display::QgisNetworkProbe;

namespace
{

/// A minimal WMS 1.3.0 GetCapabilities body the parser can extract fields from.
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

/// Records what the probe asked for (URL + authConfigId) and returns a canned
/// response. Mirrors how the production fetcher is consumed.
class StubFetcher final : public CapabilitiesFetcher
{
  public:
    CapabilitiesResponse response;
    bool returnNothing = false; // simulate a network error / timeout
    mutable QString lastUrl;
    mutable QString lastAuthConfigId;

    std::optional<CapabilitiesResponse>
    fetch( const QString &url, const QString &authConfigId ) const override
    {
      lastUrl = url;
      lastAuthConfigId = authConfigId;
      if ( returnNothing )
        return std::nullopt;
      return response;
    }
};

QMap<QString, QString> wmsOptions()
{
  // The probe receives the caller's options; for WMS it advertises layers/crs.
  return { { QStringLiteral( "layers" ), QStringLiteral( "imagery" ) },
           { QStringLiteral( "crs" ), QStringLiteral( "EPSG:4326" ) } };
}

} // namespace

TEST_CASE( "QgisNetworkProbe reports Ready for a reachable WMS service",
           "[remote_map][network_probe]" )
{
  StubFetcher fetcher;
  fetcher.response.httpStatus = 200;
  fetcher.response.body = kWmsCaps;
  fetcher.response.contentType = QStringLiteral( "text/xml" );

  QgisNetworkProbe probe( &fetcher );
  const auto outcome = probe.probe( RemoteMapService::Wms,
                                    QStringLiteral( "https://demo/wms" ),
                                    wmsOptions() );

  CHECK( outcome.state == AssetState::Ready );
  REQUIRE( outcome.structure.valid );
  CHECK( outcome.structure.service == RemoteMapService::Wms );
  CHECK( outcome.structure.layerNames == QStringList{ QStringLiteral( "imagery" ) } );
  CHECK( outcome.structure.imageFormat == QStringLiteral( "image/png" ) );
  // The probe built a GetCapabilities URL from the base.
  CHECK( fetcher.lastUrl.contains( QStringLiteral( "GetCapabilities" ) ) );
  CHECK( fetcher.lastUrl.startsWith( QStringLiteral( "https://demo/wms" ) ) );
}

TEST_CASE( "QgisNetworkProbe reports AuthenticationRequired on 401/403",
           "[remote_map][network_probe]" )
{
  StubFetcher fetcher;
  fetcher.response.httpStatus = 401;
  fetcher.response.body = QByteArrayLiteral( "Unauthorized" );

  QgisNetworkProbe probe( &fetcher );
  const auto outcome = probe.probe( RemoteMapService::Wms,
                                    QStringLiteral( "https://demo/wms" ),
                                    wmsOptions() );

  // A 401/403 means the service demands credentials; the probe surfaces it as
  // AuthenticationRequired (not Offline/Error) so the host can prompt.
  CHECK( outcome.state == AssetState::AuthenticationRequired );
  CHECK( outcome.structure.service == RemoteMapService::Wms );
}

TEST_CASE( "QgisNetworkProbe reports Offline on network error / timeout",
           "[remote_map][network_probe]" )
{
  StubFetcher fetcher;
  fetcher.returnNothing = true; // fetcher returns nullopt (no reply / timeout)

  QgisNetworkProbe probe( &fetcher );
  const auto outcome = probe.probe( RemoteMapService::Wms,
                                    QStringLiteral( "https://demo/wms" ),
                                    wmsOptions() );

  // An unreachable service is Offline (the conservative NoNetworkProbe contract),
  // NOT Error (which is reserved for malformed-service responses).
  CHECK( outcome.state == AssetState::Offline );
  CHECK( outcome.structure.service == RemoteMapService::Wms );
}

TEST_CASE( "QgisNetworkProbe reports Error on a non-capabilities 200 body",
           "[remote_map][network_probe]" )
{
  StubFetcher fetcher;
  fetcher.response.httpStatus = 200;
  // 200 OK but the body is not a WMS Capabilities document (e.g. an error
  // page). The parser marks it invalid; the probe surfaces Error.
  fetcher.response.body = QByteArrayLiteral( "<html>error</html>" );

  QgisNetworkProbe probe( &fetcher );
  const auto outcome = probe.probe( RemoteMapService::Wms,
                                    QStringLiteral( "https://demo/wms" ),
                                    wmsOptions() );

  CHECK( outcome.state == AssetState::Error );
  CHECK_FALSE( outcome.structure.valid );
}

TEST_CASE( "QgisNetworkProbe forwards authConfigId to the fetcher (credential discipline)",
           "[remote_map][network_probe]" )
{
  StubFetcher fetcher;
  fetcher.response.httpStatus = 200;
  fetcher.response.body = kWmsCaps;

  QgisNetworkProbe probe( &fetcher );
  QMap<QString, QString> options = wmsOptions();
  options.insert( QStringLiteral( "authConfigId" ),
                  QStringLiteral( "abc123" ) );
  ( void )probe.probe( RemoteMapService::Wms,
                       QStringLiteral( "https://demo/wms" ), options );

  // The probe NEVER handles credential material; it carries the authConfigId
  // through to the fetcher, which applies it via QgsAuthManager.
  CHECK( fetcher.lastAuthConfigId == QStringLiteral( "abc123" ) );
}

TEST_CASE( "QgisNetworkProbe reports Ready for a reachable XYZ tile template",
           "[remote_map][network_probe]" )
{
  StubFetcher fetcher;
  fetcher.response.httpStatus = 200;
  fetcher.response.body = QByteArrayLiteral( "tile-bytes" );

  QgisNetworkProbe probe( &fetcher );
  QMap<QString, QString> options;
  options.insert( QStringLiteral( "zMin" ), QStringLiteral( "0" ) );
  options.insert( QStringLiteral( "zMax" ), QStringLiteral( "18" ) );
  const auto outcome =
      probe.probe( RemoteMapService::Xyz,
                   QStringLiteral( "https://demo/{z}/{x}/{y}.png" ), options );

  CHECK( outcome.state == AssetState::Ready );
  CHECK( outcome.structure.service == RemoteMapService::Xyz );
  // The probe substituted a real z/x/y triplet to fetch a single tile.
  CHECK( fetcher.lastUrl.contains( QStringLiteral( ".png" ) ) );
  CHECK_FALSE( fetcher.lastUrl.contains( QStringLiteral( "{z}" ) ) );
}

TEST_CASE( "QgisNetworkProbe reports Offline when XYZ tile returns 404",
           "[remote_map][network_probe]" )
{
  StubFetcher fetcher;
  fetcher.response.httpStatus = 404;

  QgisNetworkProbe probe( &fetcher );
  const auto outcome =
      probe.probe( RemoteMapService::Xyz,
                   QStringLiteral( "https://demo/{z}/{x}/{y}.png" ), {} );

  // A 404 on the probe tile is treated as unreachable (the template may be
  // wrong, or the z-range off) rather than an auth issue.
  CHECK( outcome.state == AssetState::Offline );
}

TEST_CASE( "QgisNetworkProbe with no fetcher reports Offline (NoNetworkProbe parity)",
           "[remote_map][network_probe]" )
{
  // A null fetcher is the conservative default: behave like NoNetworkProbe so an
  // unwired host still registers assets Offline rather than crashing.
  QgisNetworkProbe probe( nullptr );
  const auto outcome = probe.probe( RemoteMapService::Wms,
                                    QStringLiteral( "https://demo/wms" ),
                                    wmsOptions() );

  CHECK( outcome.state == AssetState::Offline );
  CHECK( outcome.structure.service == RemoteMapService::Wms );
}

// ------------------------------------------------------------- #2842 ----

TEST_CASE( "probe refuses cloud-metadata and private hosts before any request (#2842)",
           "[network_probe][ssrf][p1-2842]" )
{
  StubFetcher fetcher;
  fetcher.response.httpStatus = 200;
  fetcher.response.body = kWmsCaps;
  const QgisNetworkProbe probe( &fetcher );

  for ( const QString &hostile : {
         QStringLiteral( "http://169.254.169.254/latest/meta-data" ),
         QStringLiteral( "http://127.0.0.1:8080/admin" ),
         QStringLiteral( "http://192.168.1.1/wms" ),
         QStringLiteral( "http://10.0.0.4/intranet" ) } )
  {
    const auto outcome = probe.probe( RemoteMapService::Wms, hostile, wmsOptions() );
    REQUIRE( outcome.state == AssetState::Error );
    // The refusal must happen BEFORE the network: the fetcher never ran.
    REQUIRE( fetcher.lastUrl.isEmpty() );
  }
}

TEST_CASE( "probe refuses non-http(s) schemes before any request (#2842)",
           "[network_probe][ssrf][p1-2842]" )
{
  StubFetcher fetcher;
  const QgisNetworkProbe probe( &fetcher );
  const auto outcome = probe.probe( RemoteMapService::Wms,
                                    QStringLiteral( "file:///etc/passwd" ), wmsOptions() );
  REQUIRE( outcome.state == AssetState::Error );
  REQUIRE( fetcher.lastUrl.isEmpty() );
}

TEST_CASE( "probe still reaches public http services (#2842 control)",
           "[network_probe][ssrf][p1-2842]" )
{
  StubFetcher fetcher;
  fetcher.response.httpStatus = 200;
  fetcher.response.body = kWmsCaps;
  const QgisNetworkProbe probe( &fetcher );
  const auto outcome = probe.probe( RemoteMapService::Wms,
                                    QStringLiteral( "https://tiles.example.com/wms" ), wmsOptions() );
  REQUIRE( outcome.state == AssetState::Ready );
  REQUIRE_FALSE( fetcher.lastUrl.isEmpty() );
}

// --------------------------------------- production fetcher over loopback ----

namespace
{

void initQgisForLoopback()
{
  if ( QCoreApplication::instance() )
    return;
  static int argc = 1;
  static char applicationName[] = "test_network_probe";
  static char *argv[] = { applicationName, nullptr };
  static auto *application = new QgsApplication( argc, argv, true );
  ( void )application;
  QgsApplication::initQgis();
}

/// Loopback HTTP server serving kWmsCaps, running on its own QThread with its
/// own event loop. QgsNetworkAccessManager::blockingGet spins a nested event
/// loop on the CALLING thread, so a QTcpServer on that same (main) thread
/// would never accept — this is exactly the deadlock behind the historical
/// remote-probe case2 red (master-residual-deep-water R3 / #2883 D-036).
class LoopbackCapsServer
{
  public:
    LoopbackCapsServer()
    {
      m_thread = new QThread;
      m_worker = new QObject;
      m_worker->moveToThread( m_thread );
      QObject::connect( m_thread, &QThread::started, m_worker, [this]() {
        // parented to m_worker: destroyed on the worker thread via the
        // finished → deleteLater edge below, never touched from this thread
        auto *server = new QTcpServer( m_worker );
        QObject::connect( server, &QTcpServer::newConnection, server, [server]() {
          while ( QTcpSocket *socket = server->nextPendingConnection() )
          {
            const auto respond = [socket]() {
              if ( socket->bytesAvailable() <= 0 )
                return;
              socket->readAll();
              const QByteArray body = kWmsCaps;
              const QByteArray response = QByteArrayLiteral( "HTTP/1.1 200 OK\r\n"
                                                             "Content-Type: text/xml\r\n"
                                                             "Content-Length: " ) +
                                          QByteArray::number( body.size() ) +
                                          QByteArrayLiteral( "\r\nConnection: close\r\n\r\n" ) + body;
              socket->write( response );
              socket->flush();
              socket->disconnectFromHost();
            };
            QObject::connect( socket, &QTcpSocket::readyRead, server, respond );
            respond();
          }
        } );
        m_port = server->listen( QHostAddress::LocalHost ) ? server->serverPort() : quint16( 0 );
        m_listening = true;
      } );
      QObject::connect( m_thread, &QThread::finished, m_worker, &QObject::deleteLater );
      m_thread->start();

      QElapsedTimer timer;
      timer.start();
      while ( !m_listening && timer.elapsed() < 5000 )
        QThread::msleep( 5 );
    }

    ~LoopbackCapsServer()
    {
      if ( m_thread )
      {
        m_thread->quit();
        // the slots are non-blocking by construction; a thread that fails to
        // stop within the bound would make `delete m_thread` fatal, so treat
        // it as a test failure rather than risking undefined behaviour
        if ( !m_thread->wait( 5000 ) )
        {
          qCritical( "LoopbackCapsServer worker thread did not stop in time" );
          std::terminate();
        }
        delete m_thread;
      }
    }

    LoopbackCapsServer( const LoopbackCapsServer & ) = delete;
    LoopbackCapsServer &operator=( const LoopbackCapsServer & ) = delete;

    quint16 port() const { return m_port; }
    bool listening() const { return m_listening; }

  private:
    QThread *m_thread = nullptr;
    QObject *m_worker = nullptr;
    std::atomic<bool> m_listening{ false };
    std::atomic<quint16> m_port{ 0 };
};

} // namespace

TEST_CASE( "the production blocking fetcher fetches GetCapabilities over loopback",
           "[remote_map][network_probe][loopback]" )
{
  // The stub-based cases above pin the probe's state mapping against canned
  // bytes; none of them exercises the production fetcher itself. This case is
  // the unit-level minimal repro of that gap: the real
  // QgsBlockingCapabilitiesFetcher (QgsNetworkAccessManager::blockingGet)
  // against a real loopback HTTP server. Note the probe layer cannot be used
  // here: its #2842 SSRF guard refuses loopback hosts before any request.
  initQgisForLoopback();

  LoopbackCapsServer server;
  REQUIRE( server.listening() );
  REQUIRE( server.port() != 0 );

  const std::unique_ptr<CapabilitiesFetcher> fetcher =
      sicnu::display::makeProductionCapabilitiesFetcher();
  REQUIRE( fetcher );
  const QString url = QStringLiteral( "http://127.0.0.1:%1/wms?SERVICE=WMS&REQUEST=GetCapabilities" )
                        .arg( server.port() );
  const std::optional<CapabilitiesResponse> response = fetcher->fetch( url, QString() );

  REQUIRE( response.has_value() );
  CHECK( response->httpStatus == 200 );
  CHECK( response->contentType.contains( QStringLiteral( "text/xml" ) ) );
  CHECK( response->body.contains( "WMS_Capabilities" ) );
}
