// tests/test_wms_capabilities_ocr_p1_2779.cpp
//
// OCR P1 #2779 — WMS GetCapabilities responses must be capped at the receive
// stage. A malicious origin can answer with an arbitrarily large body; before
// the cap, QNetworkReply buffered every byte and readAll() copied it again.
// The loopback fixture serves an oversized plain-200 capabilities answer; the
// download must stop with a typed error instead of buffering the payload.

#include <catch2/catch_test_macros.hpp>

#include <QByteArray>
#include <QHostAddress>
#include <QObject>
#include <QTcpServer>
#include <QTcpSocket>

#include <qgsapplication.h>
#include <qgsauthorizationsettings.h>

#include <qgswmscapabilities.h>

namespace
{

void ensureQgisApplication()
{
  if ( QCoreApplication::instance() )
    return;
  static int argc = 1;
  static char applicationName[] = "test_wms_capabilities_ocr_p1_2779";
  static char *argv[] = { applicationName, nullptr };
  static auto *application = new QgsApplication( argc, argv, true );
  ( void )application;
  QgsApplication::initQgis();
}

const QByteArray kSmallCaps = QByteArrayLiteral(
  "<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
  "<WMS_Capabilities version=\"1.3.0\">"
  "  <Capability><Layer><Name>ok</Name></Layer></Capability>"
  "</WMS_Capabilities>" );

/// Loopback HTTP fixture for the capabilities GET. `oversizePayloadBytes > 0`
/// switches the served body from the small document to a plain-200 filler of
/// exactly that many bytes — the shape a hostile origin would use to exhaust
/// the client. Writes stay inside Qt's async output buffer, so the serve path
/// never blocks the test's main thread even when the client aborts early.
class LoopbackCapabilitiesServer
{
  public:
    explicit LoopbackCapabilitiesServer( qint64 oversizePayloadBytes = 0 )
        : mOversizeBytes( oversizePayloadBytes )
    {
      m_server = new QTcpServer;
      REQUIRE( m_server->listen( QHostAddress::LocalHost, 0 ) );
      QObject::connect( m_server, &QTcpServer::newConnection, [this]() {
        while ( QTcpSocket *socket = m_server->nextPendingConnection() )
        {
          QObject::connect( socket, &QTcpSocket::readyRead, socket, [socket, this]() {
            socket->readAll(); // consume the request head; the answer never varies
            respond( socket );
          } );
          respond( socket ); // data already buffered ahead of acceptance
        }
      } );
    }

    ~LoopbackCapabilitiesServer() { delete m_server; }

    QString baseUrl() const
    {
      return QStringLiteral( "http://127.0.0.1:%1/wms" ).arg( m_server->serverPort() );
    }

  private:
    void respond( QTcpSocket *socket ) const
    {
      const QByteArray head = QByteArrayLiteral( "HTTP/1.1 200 OK\r\n"
                                                 "Content-Type: text/xml\r\n"
                                                 "Content-Length: " ) +
                              QByteArray::number( mOversizeBytes > 0 ? mOversizeBytes : kSmallCaps.size() ) +
                              QByteArrayLiteral( "\r\nConnection: close\r\n\r\n" );
      socket->write( head );
      if ( mOversizeBytes > 0 )
      {
        // Stream the filler in bounded chunks so the fixture stays responsive
        // while the client bails out.
        qint64 remaining = mOversizeBytes;
        const QByteArray chunk( 4096, 'A' );
        while ( remaining > 0 )
        {
          const qint64 take = qMin<qint64>( remaining, chunk.size() );
          socket->write( chunk.constData(), take );
          remaining -= take;
        }
      }
      else
      {
        socket->write( kSmallCaps );
      }
      socket->flush();
      socket->disconnectFromHost();
    }

    QTcpServer *m_server = nullptr;
    qint64 mOversizeBytes = 0;
};

} // namespace

TEST_CASE( "an oversized GetCapabilities answer is refused with a typed limit error (#2779)",
           "[ocr_p1_2779]" )
{
  ensureQgisApplication();

  // Far beyond the 8 MiB capabilities budget; the fixture writes through
  // Qt's async buffer so the client's abort cuts the stream mid-flight.
  LoopbackCapabilitiesServer server( 24ll * 1024 * 1024 );

  QgsAuthorizationSettings auth;
  QgsWmsCapabilitiesDownload download( server.baseUrl(), auth, true );

  bool finished = false;
  QObject::connect( &download, &QgsWmsCapabilitiesDownload::downloadFinished,
                    &download, [&finished] { finished = true; } );

  REQUIRE( finished == false );
  const bool ok = download.downloadCapabilities();
  REQUIRE( finished );

  CHECK( !ok );
  CHECK( download.response().size() <= 8ll * 1024 * 1024 );
  CHECK( download.lastError().contains( QStringLiteral( "limit" ) ) );
}

TEST_CASE( "a well-formed capabilities answer under the budget still downloads (#2779)",
           "[ocr_p1_2779]" )
{
  ensureQgisApplication();

  LoopbackCapabilitiesServer server;
  QgsAuthorizationSettings auth;
  QgsWmsCapabilitiesDownload download( server.baseUrl(), auth, true );

  const bool ok = download.downloadCapabilities();

  REQUIRE( ok );
  CHECK( download.response() == kSmallCaps );
  CHECK( download.lastError().isEmpty() );
}
