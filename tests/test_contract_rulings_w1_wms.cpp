// tests/test_contract_rulings_w1_wms.cpp — ADR 0224 behavior contract for
// EN-20-F11: the WMS response-body caps.
//
// GetFeatureInfo was the last uncapped response body: the test drives the
// real provider identify() over a loopback origin that streams an oversized
// text/plain answer and asserts the receive-stage cap aborts it (reading (a)
// for this surface). The GetMap derived cap (reading (b)) is pinned by
// source markers — its behavioral distinction from the #2845 fixed cap only
// manifests above the 256 MiB floor (a ≥32-megapixel draw), which is the
// #2845-documented "no local harness for these GUI-thread handlers" territory;
// the markers pin formula, slack and abort semantics.
#include <catch2/catch_test_macros.hpp>

#include <QByteArray>
#include <QDomDocument>
#include <QHostAddress>
#include <QObject>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUrl>

#include <qgsapplication.h>
#include <qgscoordinatetransformcontext.h>
#include <qgsmessagelog.h>
#include <qgsrasterdataprovider.h>
#include <qgsrasteridentifyresult.h>
#include <qgsrectangle.h>

#include <qgswmscapabilities.h>
#include <qgswmsprovider.h>

#include <atomic>
#include <QStringList>

namespace
{

void ensureQgisApplication()
{
  if ( QCoreApplication::instance() )
    return;
  static int argc = 1;
  static char applicationName[] = "test_contract_rulings_w1_wms";
  static char *argv[] = { applicationName, nullptr };
  static auto *application = new QgsApplication( argc, argv, true );
  ( void )application;
  QgsApplication::initQgis();
}

const QByteArray kCapsTemplate = QByteArrayLiteral(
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
  "      <GetFeatureInfo>"
  "        <Format>text/plain</Format>"
  "        <DCPType><HTTP><Get><OnlineResource xlink:href=\"http://replace-me/wms\"/></Get></HTTP></DCPType>"
  "      </GetFeatureInfo>"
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

/// Loopback origin that answers EVERY request with an oversized text/plain
/// body: a large announced Content-Length streamed in chunks until the client
/// goes away. Counts how many bytes were pushed out.
class OversizedInfoServer
{
  public:
    OversizedInfoServer()
    {
      m_server = new QTcpServer;
      REQUIRE( m_server->listen( QHostAddress::LocalHost, 0 ) );
      QObject::connect( m_server, &QTcpServer::newConnection, [this]() {
        while ( QTcpSocket *socket = m_server->nextPendingConnection() )
        {
          m_requests.fetch_add( 1 );
          // Announce far beyond the cap and stream in chunks; the client's
          // receive cap must abort the transfer before the whole body lands.
          const QByteArray chunk( 1 << 20, 'x' );
          const qint64 announced = 256LL * 1024 * 1024;
          QObject::connect( socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater );
          const QByteArray head = QByteArrayLiteral( "HTTP/1.1 200 OK\r\n"
                                                     "Content-Type: text/plain\r\n"
                                                     "Content-Length: " ) +
                                   QByteArray::number( announced ) +
                                   QByteArrayLiteral( "\r\nConnection: close\r\n\r\n" );
          socket->write( head );
          // Stream the body; the abort surfaces as a broken pipe / write
          // error here, which the fixture treats as the expected end.
          QObject::connect( socket, &QTcpSocket::bytesWritten, socket, [socket, chunk, announced, this]( qint64 ) {
            if ( m_sentForCurrent.load() >= announced )
              return;
            if ( socket->state() == QAbstractSocket::ConnectedState )
            {
              socket->write( chunk );
              m_sentForCurrent.fetch_add( chunk.size() );
            }
          } );
          // Kick off the first chunk once the request actually arrives.
          QObject::connect( socket, &QTcpSocket::readyRead, socket, [socket, chunk, this]() {
            if ( !m_kicked )
            {
              m_kicked = true;
              socket->write( chunk );
              m_sentForCurrent.fetch_add( chunk.size() );
            }
          } );
        }
      } );
    }

    ~OversizedInfoServer() { delete m_server; }

    QString baseUrl() const
    {
      return QStringLiteral( "http://127.0.0.1:%1/wms" ).arg( m_server->serverPort() );
    }

    int requests() const { return m_requests.load(); }
    qint64 sentBytes() const { return m_sentForCurrent.load(); }

  private:
    QTcpServer *m_server = nullptr;
    std::atomic<int> m_requests { 0 };
    std::atomic<qint64> m_sentForCurrent { 0 };
    bool m_kicked = false;
};

} // namespace

TEST_CASE( "EN-20-F11: an oversized GetFeatureInfo answer is aborted at the "
           "receive-stage cap",
           "[contract_rulings][EN-20-F11]" )
{
  // Reading (a) / ADR 0224: FeatureInfo gets a FIXED byte cap binding at the
  // RECEIVE stage (the #2779 capabilities semantics). Reading (b)-style
  // "no cap / derive from the request shape" cannot bound this surface
  // (a FeatureInfo answer has no declared image geometry), so an
  // implementation without the receive cap streams the full oversized body
  // and the sentBytes() bound below fails.
  ensureQgisApplication();
  OversizedInfoServer server;

  const QByteArray capsText = QByteArray( kCapsTemplate ).replace( "http://replace-me/wms", server.baseUrl().toUtf8() );
  QgsWmsCapabilities caps{ QgsCoordinateTransformContext() };
  QgsWmsParserSettings parserSettings;
  REQUIRE( caps.parseResponse( capsText, parserSettings ) );

  const QString uri = QStringLiteral(
                        "url=%1&layers=demo&styles=&format=image/png&crs=EPSG:4326&ignoreGetMapUrl=1" )
                        .arg( server.baseUrl() );

  QgsWmsProvider provider( uri, QgsDataProvider::ProviderOptions(), &caps );
  REQUIRE( provider.isValid() );

  // The typed cap refusal is observable through the application message log.
  QStringList logMessages;
  // Context-guarded (review F7): dies with the provider, not a dangling ref.
  // The emit path fires messageReceivedWithFormat, not the deprecated
  // messageReceived(QString, QString, MessageLevel) overload.
  QObject::connect( QgsApplication::messageLog(),
                    &QgsMessageLog::messageReceivedWithFormat,
                    &provider, [&logMessages]( const QString & message, const QString &, Qgis::MessageLevel, Qgis::StringFormat ) {
                      logMessages.append( message );
                    } );

  // Identify inside the layer extent: the GetFeatureInfo request hits the
  // oversized origin; the receive cap must abort it (identify returns an
  // error result) without buffering the whole announced body.
  const QgsPointXY point( 0.0, 0.0 );
  const QgsRasterIdentifyResult result =
    provider.identify( point, Qgis::RasterIdentifyFormat::Text );
  CHECK( ( !result.isValid() || result.results().isEmpty() ) );

  // The receive cap stopped the transfer near the budget (4096 slack below
  // the 64 MiB cap), never at the announced 256 MiB.
  const qint64 capBytes = 64LL * 1024 * 1024;
  CHECK( server.requests() >= 1 );
  // +8 MiB slack (review F8): kernel socket buffers can legitimately hold
  // several MiB in flight between the client abort and the server's RST.
  CHECK( server.sentBytes() <= capBytes + ( 8LL << 20 ) );

  // The abort names the cap (the paste contract of this surface: never
  // silent about why an identify failed).
  bool capNamed = false;
  for ( const QString &message : logMessages )
  {
    if ( message.contains( QStringLiteral( "GetFeatureInfo request aborted" ) ) )
      capNamed = true;
  }
  CHECK( capNamed );
}

TEST_CASE( "EN-20-F11: the GetMap cap is derived from the target image with "
           "the fixed floor kept as bound",
           "[contract_rulings][EN-20-F11]" )
{
  // Reading (b) / ADR 0224 for GetMap: w×h×4×slack derived cap + abort, with
  // the #2845 fixed 256 MiB as the floor. The behavioral distinction from
  // the fixed cap only appears above that floor (≥32-megapixel draws — the
  // #2845-documented no-local-harness territory), so the formula, slack and
  // abort wiring are pinned at source level like the vendored-chain tests
  // before this one.
  QFile source( QStringLiteral( CMAKE_SOURCE_DIR ) + QStringLiteral( "/src/providers/wms/qgswmsprovider.cpp" ) );
  REQUIRE( source.open( QIODevice::ReadOnly ) );
  const QString text = QString::fromUtf8( source.readAll() );

  const int progressIndex = text.indexOf( QStringLiteral( "void QgsWmsImageDownloadHandler::cacheReplyProgress" ) );
  REQUIRE( progressIndex > 0 );
  const int functionEnd = text.indexOf( QStringLiteral( "void QgsWmsImageDownloadHandler::canceled" ), progressIndex );
  REQUIRE( functionEnd > progressIndex );
  const QString block = text.mid( progressIndex, functionEnd - progressIndex );

  CHECK( block.contains( QStringLiteral( "EN-20-F11" ) ) );
  CHECK( block.contains( QStringLiteral( "kImageBytesSlack" ) ) );
  CHECK( block.contains( QStringLiteral( "mCachedImage->width()" ) ) );
  CHECK( block.contains( QStringLiteral( "mCachedImage->height()" ) ) );
  CHECK( block.contains( QStringLiteral( "kMaxImageBytes" ) ) );
  CHECK( block.contains( QStringLiteral( "mCacheReply->abort()" ) ) );

  // The FeatureInfo receive cap helper exists and binds the redirect hop too.
  CHECK( text.contains( QStringLiteral( "kMaxFeatureInfoResponseBytes" ) ) );
  CHECK( text.contains( QStringLiteral( "enforceFeatureInfoReceiveCap( mIdentifyReply )" ) ) );
}
