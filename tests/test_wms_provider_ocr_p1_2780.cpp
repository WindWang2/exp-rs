// tests/test_wms_provider_ocr_p1_2780.cpp
//
// OCR P1 #2780 — a WMS-T time URI may legally carry a single instant
// ("time=2026-01-01T00:00:00Z"). The request builders split the value on '/'
// and read part 2 unconditionally; on a one-element list that is an
// out-of-bounds QList::at (assert abort in debug, OOB read in release), and
// the correct request is a start==end instant. The provider is built from an
// in-memory capabilities document; the GetMap goes to a loopback server that
// captures the outgoing query — no real endpoint, no request leaves the
// process beyond 127.0.0.1. block() runs on the application thread: draw()
// only warns about it (QgsDebugError), and the image download handler's
// nested event loop services the loopback server's sockets.

#include <catch2/catch_test_macros.hpp>

#include <QByteArray>
#include <QDomDocument>
#include <QHostAddress>
#include <QObject>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUrl>
#include <QUrlQuery>

#include <qgsapplication.h>
#include <qgscoordinatetransformcontext.h>
#include <qgsrasterblock.h>
#include <qgsrectangle.h>

#include <qgswmscapabilities.h>
#include <qgswmsprovider.h>

namespace
{

void ensureQgisApplication()
{
  if ( QCoreApplication::instance() )
    return;
  static int argc = 1;
  static char applicationName[] = "test_wms_provider_ocr_p1_2780";
  static char *argv[] = { applicationName, nullptr };
  static auto *application = new QgsApplication( argc, argv, true );
  ( void )application;
  QgsApplication::initQgis();
}

const QByteArray kWmstCaps = QByteArrayLiteral(
  "<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
  "<WMS_Capabilities version=\"1.3.0\""
  " xmlns=\"http://www.opengis.net/wms\""
  " xmlns:xlink=\"http://www.w3.org/1999/xlink\">"
  "  <Capability>"
  "    <Request>"
  "      <GetMap>"
  "        <Format>image/png</Format>"
  "        <DCPType><HTTP><Get><OnlineResource xlink:href=\"http://replace-me/wms\"/></Get></HTTP></DCPType>"
  "      </GetMap>"
  "    </Request>"
  "    <Layer queryable=\"1\">"
  "      <Name>demo</Name>"
  "      <Title>demo</Title>"
  "      <CRS>EPSG:4326</CRS>"
  "      <BoundingBox CRS=\"EPSG:4326\" minx=\"-180\" miny=\"-90\" maxx=\"180\" maxy=\"90\"/>"
  "      <EX_GeographicBoundingBox>"
  "        <westBoundLongitude>-180</westBoundLongitude>"
  "        <eastBoundLongitude>180</eastBoundLongitude>"
  "        <southBoundLatitude>-90</southBoundLatitude>"
  "        <northBoundLatitude>90</northBoundLatitude>"
  "      </EX_GeographicBoundingBox>"
  "    </Layer>"
  "  </Capability>"
  "</WMS_Capabilities>" );

const QByteArray kTinyPng = QByteArray::fromBase64(
  "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mP8z8BQDwAEhQGAhKmMIQAAAABJRU5ErkJggg==" );

/// Loopback server capturing the query of the FIRST GetMap request and
/// answering a tiny PNG so block() completes.
class CapturingMapServer
{
  public:
    CapturingMapServer()
    {
      m_server = new QTcpServer;
      REQUIRE( m_server->listen( QHostAddress::LocalHost, 0 ) );
      QObject::connect( m_server, &QTcpServer::newConnection, [this]() {
        while ( QTcpSocket *socket = m_server->nextPendingConnection() )
        {
          m_connections.fetch_add( 1 );
          QObject::connect( socket, &QTcpSocket::readyRead, socket, [socket, this]() {
            m_lastRequest += socket->readAll();
            if ( !m_lastRequest.contains( "\r\n\r\n" ) )
              return;
            const int headEnd = m_lastRequest.indexOf( "\r\n\r\n" );
            const QByteArray head = m_lastRequest.left( headEnd );
            if ( m_query.isEmpty() && head.startsWith( "GET " ) )
            {
              const QByteArray line = head.mid( 4 );
              const int sp = line.indexOf( ' ' );
              m_query = line.left( sp > 0 ? sp : line.size() );
            }
            const QByteArray response = QByteArrayLiteral( "HTTP/1.1 200 OK\r\n"
                                                           "Content-Type: image/png\r\n"
                                                           "Content-Length: " ) +
                                        QByteArray::number( kTinyPng.size() ) +
                                        QByteArrayLiteral( "\r\nConnection: close\r\n\r\n" ) + kTinyPng;
            socket->write( response );
            socket->flush();
            socket->disconnectFromHost();
          } );
        }
      } );
    }

    ~CapturingMapServer() { delete m_server; }

    QString baseUrl() const
    {
      return QStringLiteral( "http://127.0.0.1:%1/wms" ).arg( m_server->serverPort() );
    }

    /// The captured request path+query of the first GET, if any.
    QString query() const { return m_query; }

    int connections() const { return m_connections.load(); }

  private:
    QTcpServer *m_server = nullptr;
    QByteArray m_lastRequest;
    QString m_query;
    std::atomic<int> m_connections { 0 };
};

} // namespace

TEST_CASE( "a single-instant WMS-T time value builds a start==end TIME request (#2780)",
           "[ocr_p1_2780]" )
{
  ensureQgisApplication();

  CapturingMapServer server;

  QDomDocument capsDoc;
  const QByteArray capsText = QByteArray( kWmstCaps ).replace( "http://replace-me/wms", server.baseUrl().toUtf8() );
  REQUIRE( capsDoc.setContent( capsText ) );
  QgsWmsCapabilities caps{ QgsCoordinateTransformContext() };
  QgsWmsParserSettings parserSettings;
  REQUIRE( caps.parseResponse( capsText, parserSettings ) );

  const QString uri = QStringLiteral(
                        "url=%1&type=wmst&layers=demo&styles=&format=image/png&crs=EPSG:4326"
                        "&ignoreGetMapUrl=1&timeDimensionExtent=2026-01-01T00:00:00Z/2026-12-31T00:00:00Z"
                        "&time=2026-01-01T00:00:00Z" )
                        .arg( server.baseUrl() );

  // The URI contract itself: the provider ctor's first gate is parseUri.
  QgsWmsSettings settingsProbe;
  REQUIRE( settingsProbe.parseUri( uri ) );

  const QgsWmsCapabilitiesProperty property = caps.capabilitiesProperty();
  INFO( "parsed layers: " + std::to_string( property.capability.layers.size() ) );
  if ( !property.capability.layers.isEmpty() )
  {
    REQUIRE( property.capability.layers.first().name == QStringLiteral( "demo" ) );
  }

  // One 16x16 GetMap over the layer extent: the URL build runs
  // addWmstParameters() on the single-instant time value. draw() runs on the
  // application thread here (it only logs a warning); its download handler's
  // nested event loop services the loopback server, so no extra loop is
  // needed on this side.
  const QgsRectangle extent( -1.0, -1.0, 1.0, 1.0 );
  QgsWmsProvider provider( uri, QgsDataProvider::ProviderOptions(), &caps );
  INFO( "provider extent: " + provider.extent().toString( 2 ).toStdString() );
  INFO( "provider error: '" + provider.error().summary().toStdString() + "'" );
  REQUIRE( provider.isValid() );
  std::unique_ptr<QgsRasterBlock> block( provider.block( 1, extent, 16, 16 ) );
  INFO( "post-block error: '" + provider.lastError().toStdString() + "'" );
  INFO( "server connections: " + std::to_string( server.connections() ) );

  const QString query = server.query();
  REQUIRE( !query.isEmpty() );
  // Parse through QUrl so percent-encoded items decode correctly.
  const QUrl requestUrl( server.baseUrl() + query );
  const QUrlQuery parsed( requestUrl );
  const QString timeValue = QUrl::fromPercentEncoding(
    parsed.queryItemValue( QStringLiteral( "TIME" ) ).toUtf8() );

  // The contract: one legal instant, not a broken/garbled range. Master read
  // timeParts.at(1) out of bounds (assert abort) and never sent TIME at all.
  INFO( "captured query: " + query.toStdString() );
  CHECK( timeValue == QStringLiteral( "2026-01-01T00:00:00Z" ) );
  CHECK_FALSE( timeValue.contains( QLatin1Char( '/' ) ) );
  CHECK( parsed.allQueryItemValues( QStringLiteral( "TIME" ) ).size() == 1 );
}
