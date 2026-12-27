// tests/test_wms_redirect_ocr_p1_2844.cpp
//
// OCR P1 #2844 — a WMS manual redirect must not replay the connection's
// Basic credentials to a different origin. Two loopback servers: the origin
// answers 302 to a second loopback PORT (different authority), which records
// every request header it receives. Red: the redirected request carries the
// Authorization header. Green: the cross-origin hop is followed
// unauthenticated; the same-origin control still authenticates.

#include <catch2/catch_test_macros.hpp>

#include <QByteArray>
#include <QHostAddress>
#include <QObject>
#include <QTcpServer>
#include <QTcpSocket>

#include <qgsapplication.h>
#include <qgsauthorizationsettings.h>

#include <qgswmscapabilities.h>

#include <vector>

namespace
{

void ensureQgisApplication()
{
  if ( QCoreApplication::instance() )
    return;
  static int argc = 1;
  static char applicationName[] = "test_wms_redirect_ocr_p1_2844";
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

/// Minimal scripted loopback HTTP server: every GET gets @p behavior.
class ScriptedServer
{
  public:
    enum class Mode
    {
      Answer200,          ///< small capabilities answer
      RedirectThen200,    ///< 302 to redirectTarget, then small answer
    };

    ScriptedServer()
    {
      m_server = new QTcpServer;
      REQUIRE( m_server->listen( QHostAddress::LocalHost, 0 ) );
      QObject::connect( m_server, &QTcpServer::newConnection, [this]() {
        while ( QTcpSocket *socket = m_server->nextPendingConnection() )
        {
          QObject::connect( socket, &QTcpSocket::readyRead, socket, [socket, this]() {
            m_buffer += socket->readAll();
            if ( !m_buffer.contains( "\r\n\r\n" ) )
              return;
            const int headEnd = m_buffer.indexOf( "\r\n\r\n" );
            const QByteArray head = m_buffer.left( headEnd );
            m_buffer.clear();
            RequestRecord record;
            const QList<QByteArray> lines = head.split( '\n' );
            if ( !lines.isEmpty() && lines.first().startsWith( "GET " ) )
            {
              const QByteArray line = lines.first().mid( 4 );
              const int sp = line.indexOf( ' ' );
              record.path = QString::fromUtf8( line.left( sp > 0 ? sp : line.size() ) );
            }
            // HTTP field names are case-insensitive. Qt 6.8 emits lowercase
            // "authorization", so a byte-exact search for "Authorization:"
            // makes the fixture blind to the very header it is measuring.
            for ( const QByteArray &rawLine : lines.mid( 1 ) )
            {
              const QByteArray line = rawLine.endsWith( '\r' ) ? rawLine.left( rawLine.size() - 1 ) : rawLine;
              const int colon = line.indexOf( ':' );
              if ( colon <= 0 )
                continue;
              if ( line.left( colon ).trimmed().toLower() == "authorization" )
                record.authorization = QString::fromUtf8( line.mid( colon + 1 ).trimmed() );
            }
            m_lastPath = record.path;
            m_lastAuthorization = record.authorization;
            m_requestRecords.push_back( record );
            ++m_requests;
            respond( socket );
          } );
        }
      } );
    }

    ~ScriptedServer() { delete m_server; }

    QString baseUrl() const
    {
      return QStringLiteral( "http://127.0.0.1:%1/wms" ).arg( m_server->serverPort() );
    }

    void setBehavior( Mode mode ) { m_mode = mode; }
    void setRedirectTarget( const QString &url ) { m_redirectTarget = url.toUtf8(); }

    int requests() const { return m_requests; }
    QString lastPath() const { return m_lastPath; }
    QString lastAuthorization() const { return m_lastAuthorization; }
    QString authorizationForPath( const QString &path ) const
    {
      for ( auto it = m_requestRecords.crbegin(); it != m_requestRecords.crend(); ++it )
        if ( it->path == path )
          return it->authorization;
      return {};
    }

  private:
    struct RequestRecord
    {
      QString path;
      QString authorization;
    };

    void respond( QTcpSocket *socket )
    {
      if ( m_mode == Mode::RedirectThen200 && m_requests == 1 )
      {
        const QByteArray response = QByteArrayLiteral( "HTTP/1.1 302 Found\r\nLocation: " ) +
                                    m_redirectTarget +
                                    QByteArrayLiteral( "\r\nContent-Length: 0\r\nConnection: close\r\n\r\n" );
        socket->write( response );
      }
      else
      {
        const QByteArray response = QByteArrayLiteral( "HTTP/1.1 200 OK\r\n"
                                                       "Content-Type: text/xml\r\n"
                                                       "Content-Length: " ) +
                                    QByteArray::number( kSmallCaps.size() ) +
                                    QByteArrayLiteral( "\r\nConnection: close\r\n\r\n" ) + kSmallCaps;
        socket->write( response );
      }
      socket->flush();
      socket->disconnectFromHost();
    }

    QTcpServer *m_server = nullptr;
    Mode m_mode = Mode::Answer200;
    QByteArray m_redirectTarget;
    QByteArray m_buffer;
    QString m_lastPath;
    QString m_lastAuthorization;
    std::vector<RequestRecord> m_requestRecords;
    int m_requests = 0;
};

} // namespace

TEST_CASE( "a cross-origin capabilities redirect carries no credentials (#2844)",
           "[ocr_p1_2844]" )
{
  ensureQgisApplication();

  ScriptedServer origin;
  ScriptedServer target;
  origin.setBehavior( ScriptedServer::Mode::RedirectThen200 );
  origin.setRedirectTarget( target.baseUrl() + QStringLiteral( "/caps" ) );

  QgsAuthorizationSettings auth(
    QStringLiteral( "CANARY-USER" ), QStringLiteral( "CANARY-PASS" ) );
  QgsWmsCapabilitiesDownload download( origin.baseUrl(), auth, true );

  const bool ok = download.downloadCapabilities();

  // The redirect was followed to the second authority and answered there.
  REQUIRE( target.requests() >= 1 );
  CHECK( target.lastPath().contains( QStringLiteral( "caps" ) ) );
  REQUIRE( ok );
  CHECK( download.response() == kSmallCaps );

  // The decisive assertion: the second hop never saw the Basic secret.
  INFO( "target authorization header: '" + target.lastAuthorization().toStdString() + "'" );
  CHECK( target.lastAuthorization().isEmpty() );
  CHECK( target.lastAuthorization().toStdString().find( "Q0FOQVJZ" ) == std::string::npos );
}

TEST_CASE( "a same-origin capabilities redirect still authenticates (#2844)",
           "[ocr_p1_2844]" )
{
  ensureQgisApplication();

  ScriptedServer origin;
  origin.setBehavior( ScriptedServer::Mode::RedirectThen200 );
  origin.setRedirectTarget( origin.baseUrl() + QStringLiteral( "/caps2" ) );

  QgsAuthorizationSettings auth(
    QStringLiteral( "CANARY-USER" ), QStringLiteral( "CANARY-PASS" ) );
  QgsWmsCapabilitiesDownload download( origin.baseUrl(), auth, true );

  const bool ok = download.downloadCapabilities();

  REQUIRE( ok );
  CHECK( download.response() == kSmallCaps );
  // Same authority (same host:port): the Basic credentials legitimately ride
  // along on the redirected hop. Assert the header on the redirected path
  // itself: the first /wms request always carries it, so a shared "last seen"
  // value would not prove that the second hop replayed it.
  const QString redirectedAuthorization =
    origin.authorizationForPath( QStringLiteral( "/wms/caps2" ) );
  INFO( "redirected authorization header: '" + redirectedAuthorization.toStdString() + "'" );
  CHECK( redirectedAuthorization.contains( QLatin1String( "Basic " ) ) );
}

TEST_CASE( "credentials stay off an attacker origin across a two-hop chain (#2844)",
           "[ocr_p1_2844]" )
{
  ensureQgisApplication();

  // origin --302--> attacker/caps --302--> attacker/caps2. The second hop is
  // same-origin as the FIRST hop's target, so anchoring the guard on the
  // previous hop re-enables credentials exactly there (the Phase 6
  // adversarial-review gap); anchoring on the original authority keeps them
  // off.
  ScriptedServer origin;
  ScriptedServer attacker;
  origin.setBehavior( ScriptedServer::Mode::RedirectThen200 );
  origin.setRedirectTarget( attacker.baseUrl() + QStringLiteral( "/caps" ) );
  attacker.setBehavior( ScriptedServer::Mode::RedirectThen200 );
  attacker.setRedirectTarget( attacker.baseUrl() + QStringLiteral( "/caps2" ) );

  QgsAuthorizationSettings auth(
    QStringLiteral( "CANARY-USER" ), QStringLiteral( "CANARY-PASS" ) );
  QgsWmsCapabilitiesDownload download( origin.baseUrl(), auth, true );

  const bool ok = download.downloadCapabilities();

  // The chain was followed to the second attacker path and answered there.
  REQUIRE( attacker.requests() >= 2 );
  CHECK( attacker.lastPath().contains( QStringLiteral( "caps2" ) ) );
  REQUIRE( ok );
  CHECK( download.response() == kSmallCaps );

  // The decisive assertion: the attacker-origin SECOND hop never saw the
  // Basic secret either.
  const QString secondHopAuthorization =
    attacker.authorizationForPath( QStringLiteral( "/wms/caps2" ) );
  INFO( "attacker second-hop authorization header: '" + secondHopAuthorization.toStdString() + "'" );
  CHECK( secondHopAuthorization.isEmpty() );
  CHECK( secondHopAuthorization.toStdString().find( "Q0FOQVJZ" ) == std::string::npos );
}
