/***************************************************************************
  tests/test_stac_cog_validation.cpp — STAC COG badge validation suite
  (track 02 WP D).

  Seams under test (public surface only):
  * sicnu::geo::validateCogRemote — the bounded range-validation entry over
    the ADR 0139 local range-request fixture (pass / fail / unreachable)
  * StacBrowserDialog badge column — five badge states, one assertion each
    (pass / fail / checking / not-applicable / unreachable), generation
    cancel on hide, bounded in-flight bookkeeping

  The ADR 0139 fixture serves image/tiff; a tiny inline responder in this
  file covers the declared-JSON content-type branch (badge not-applicable
  from the KERNEL, distinct from the no-COG-asset dialog case).
 ***************************************************************************/

#include "support/exprs_test_env.h"
#include <atomic>
#include <QHostAddress>
#include <QTcpSocket>
#include <QTcpServer>
#include <catch2/catch_test_macros.hpp>

#include <QApplication>
#include <QJsonObject>
#include <QPointer>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QTcpServer>
#include <QTcpSocket>

#include <atomic>
#include <cstring>
#include <thread>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "app/dialogs/stac_browser_dialog.h"
#include "geospatial/cog/cog_presets.h"
#include "geospatial/cog/cog_remote.h"
#include "geospatial/raster/raster_writer.h"
#include "geospatial/convert/raster_convert.h"
#include "support/http_range_server.h"
#include <cstdlib>

#include "support/sicnu_test_portability.h"

#include <qgsapplication.h>
#include <qgsmapcanvas.h>

namespace fs = std::filesystem;

namespace
{
void ensureQgisApplication()
{
  if ( QApplication::instance() )
    return;
  static int argc = 1;
  static char applicationName[] = "test_stac_cog_validation";
  static char *argv[] = { applicationName, nullptr };
  static auto *application = new QgsApplication( argc, argv, true );
  ( void ) application;
  QgsApplication::initQgis();
}

std::string scratch( const std::string &name )
{
  const fs::path dir = fs::temp_directory_path() / "sicnu_test_stac_cog" / name;
  std::error_code ec;
  fs::remove_all( dir, ec );
  fs::create_directories( dir );
  return dir.string();
}

std::vector<unsigned char> readFileBytes( const std::string &path )
{
  std::ifstream in( path, std::ios::binary );
  return std::vector<unsigned char>( ( std::istreambuf_iterator<char>( in ) ),
                                     std::istreambuf_iterator<char>() );
}

std::string makeCogFile( const std::string &dir )
{
  const std::string plain = ( fs::path( dir ) / "plain.tif" ).string();
  {
    sicnu::geo::RasterWriter writer = sicnu::geo::RasterWriter::create(
      plain, 64, 64, { {} }, sicnu::geo::RasterWriteOptions{} );
    sicnu::geo::RasterWindow full;
    full.width = 64;
    full.height = 64;
    std::vector<double> values( 64ull * 64, 1.0 );
    writer.writeWindow( 1, full, values.data() );
    writer.finalize();
  }
  const std::string cog = ( fs::path( dir ) / "cog.tif" ).string();
  sicnu::geo::makeCog( plain, cog, sicnu::geo::CogPreset::LosslessScientific );
  return cog;
}

std::string makePlainTif( const std::string &dir )
{
  // Distinct from makeCogFile's intermediate "plain.tif": both helpers can
  // target the same scratch directory in one case.
  const std::string plain = ( fs::path( dir ) / "plain_source.tif" ).string();
  sicnu::geo::RasterWriter writer = sicnu::geo::RasterWriter::create(
    plain, 64, 64, { {} }, sicnu::geo::RasterWriteOptions{} );
  sicnu::geo::RasterWindow full;
  full.width = 64;
  full.height = 64;
  std::vector<double> values( 64ull * 64, 1.0 );
  writer.writeWindow( 1, full, values.data() );
  writer.finalize();
  return plain;
}

/// STAC item feature with a single COG-like asset pointing at @p href.
QVariantMap featureWithCogAsset( const QString &itemId, const QString &href )
{
  QVariantMap asset;
  asset.insert( QStringLiteral( "href" ), href );
  asset.insert( QStringLiteral( "type" ), QStringLiteral( "image/tiff; application=geotiff" ) );
  QVariantMap assets;
  assets.insert( QStringLiteral( "image" ), asset );
  QVariantMap feature;
  feature.insert( QStringLiteral( "id" ), itemId );
  feature.insert( QStringLiteral( "properties" ), QVariantMap{} );
  feature.insert( QStringLiteral( "assets" ), assets );
  return feature;
}

/// Minimal single-shot loopback responder that answers ONE GET with a fixed
/// Content-Type — the kernel not-applicable branch needs a declared JSON
/// media type, which the shared image/tiff fixture never emits.
class OneShotJsonServer
{
  public:
    OneShotJsonServer()
    {
      REQUIRE( m_server.listen( QHostAddress::LocalHost ) );
      m_port = m_server.serverPort();
      // QTcpServer instead of raw sockets so the fixture links on the
      // canonical Windows toolchain too (#2814). Serving runs on a
      // dedicated thread with BLOCKING socket waits: the COG validator's
      // not-applicable probe drives its connection without spinning the
      // test's event loop, so a signal-driven fixture would answer nothing
      // (the validator would see "unreachable" — observed, then fixed).
      m_thread = std::thread( [this] {
        while ( !m_stop.load() )
        {
          if ( m_server.waitForNewConnection( 200 ) )
          {
            if ( QTcpSocket *socket = m_server.nextPendingConnection() )
            {
              socket->waitForReadyRead( 5000 ); // drain the request head
              socket->write( m_response );
              socket->waitForBytesWritten( 5000 );
              socket->disconnectFromHost();
              if ( socket->state() != QTcpSocket::UnconnectedState )
                socket->waitForDisconnected( 5000 );
              delete socket;
              return;
            }
          }
        }
      } );
    }
    ~OneShotJsonServer()
    {
      m_stop.store( true );
      if ( m_thread.joinable() )
        m_thread.join();
      m_server.close();
    }
    std::string url() const { return "http://127.0.0.1:" + std::to_string( m_port ) + "/meta.json"; }

  private:
    QTcpServer m_server;
    std::thread m_thread;
    std::atomic<bool> m_stop{ false };
    int m_port = 0;
    static constexpr const char *m_response =
      "HTTP/1.1 200 OK\r\n"
      "Content-Type: application/json\r\n"
      "Content-Length: 2\r\n"
      "Accept-Ranges: bytes\r\n"
      "Connection: close\r\n"
      "\r\n"
      "{}";
};

/// RAII env override for SICNU_COG_ALLOW_PRIVATE (the loopback fixture
/// needs it; production code reads the variable per call, no caching).
class ScopedEnvFlag
{
  public:
    ScopedEnvFlag( const char *name, const char *value )
      : mName( name ), mHadValue( std::getenv( name ) != nullptr )
    {
      if ( mHadValue )
        mOldValue = std::getenv( name );
      sicnu_test::setEnv( name, value );
    }
    ~ScopedEnvFlag()
    {
      if ( mHadValue )
        sicnu_test::setEnv( mName, mOldValue );
      else
        sicnu_test::unsetEnv( mName );
    }
    ScopedEnvFlag( const ScopedEnvFlag & ) = delete;
    ScopedEnvFlag &operator=( const ScopedEnvFlag & ) = delete;

  private:
    std::string mName;
    bool mHadValue;
    std::string mOldValue;
};

} // namespace

TEST_CASE( "validateCogRemote passes a served COG with ranged access", "[stac_cog][remote][pass]" )
{
  ensureQgisApplication();
  // The loopback fixture needs the explicit opt-ins: the STAC client's
  // asset href egress policy (SICNU_STAC_ALLOW_PRIVATE) AND the COG
  // validator's private-host gate (SICNU_COG_ALLOW_PRIVATE) — the same
  // discipline the STAC client tests apply.
  ScopedEnvFlag stacPrivate( "SICNU_STAC_ALLOW_PRIVATE", "1" );
  ScopedEnvFlag cogPrivate( "SICNU_COG_ALLOW_PRIVATE", "1" );
  const std::string dir = scratch( "pass" );
  const std::string cog = makeCogFile( dir );
  sicnu::geo::testsupport::HttpRangeServer server( readFileBytes( cog ) );

  const sicnu::geo::CogRemoteReport report = sicnu::geo::validateCogRemote( server.url() );
  INFO( "remote validation reason: " << report.reason );
  CHECK( report.state == "pass" );
  CHECK( report.reason.empty() );
  CHECK( report.acceptsRanges );
  CHECK( server.rangedResponses() > 0 ); // structural reads went over ranges
  CHECK( server.bytesServed() < readFileBytes( cog ).size() * 2 ); // no whole-file binge
}

TEST_CASE( "validateCogRemote fails a structurally invalid raster with a reason", "[stac_cog][remote][fail]" )
{
  ensureQgisApplication();
  // The loopback fixture needs the explicit opt-ins: the STAC client's
  // asset href egress policy (SICNU_STAC_ALLOW_PRIVATE) AND the COG
  // validator's private-host gate (SICNU_COG_ALLOW_PRIVATE) — the same
  // discipline the STAC client tests apply.
  ScopedEnvFlag stacPrivate( "SICNU_STAC_ALLOW_PRIVATE", "1" );
  ScopedEnvFlag cogPrivate( "SICNU_COG_ALLOW_PRIVATE", "1" );
  const std::string dir = scratch( "fail" );
  const std::string plain = makePlainTif( dir );
  sicnu::geo::testsupport::HttpRangeServer server( readFileBytes( plain ) );

  const sicnu::geo::CogRemoteReport report = sicnu::geo::validateCogRemote( server.url() );
  CHECK( report.state == "fail" );
  CHECK_FALSE( report.reason.empty() );
}

TEST_CASE( "validateCogRemote fails a COG served without range support", "[stac_cog][remote][norange]" )
{
  ensureQgisApplication();
  // The loopback fixture needs the explicit opt-ins: the STAC client's
  // asset href egress policy (SICNU_STAC_ALLOW_PRIVATE) AND the COG
  // validator's private-host gate (SICNU_COG_ALLOW_PRIVATE) — the same
  // discipline the STAC client tests apply.
  ScopedEnvFlag stacPrivate( "SICNU_STAC_ALLOW_PRIVATE", "1" );
  ScopedEnvFlag cogPrivate( "SICNU_COG_ALLOW_PRIVATE", "1" );
  const std::string dir = scratch( "norange" );
  const std::string cog = makeCogFile( dir );
  sicnu::geo::testsupport::HttpRangeServer server(
    readFileBytes( cog ), sicnu::geo::testsupport::ServerBehavior::NoRange );

  const sicnu::geo::CogRemoteReport report = sicnu::geo::validateCogRemote( server.url() );
  CHECK( report.state == "fail" );
  CHECK( report.reason.find( "range" ) != std::string::npos );
}

TEST_CASE( "validateCogRemote reports unreachable for a failing origin", "[stac_cog][remote][unreachable]" )
{
  ensureQgisApplication();
  const std::string dir = scratch( "unreachable" );
  const std::string cog = makeCogFile( dir );
  sicnu::geo::testsupport::HttpRangeServer server(
    readFileBytes( cog ), sicnu::geo::testsupport::ServerBehavior::ServerError );

  const sicnu::geo::CogRemoteReport report = sicnu::geo::validateCogRemote( server.url() );
  CHECK( report.state == "unreachable" );
  CHECK_FALSE( report.reason.empty() );
}

TEST_CASE( "validateCogRemote reports not-applicable for a declared JSON asset", "[stac_cog][remote][notapplicable]" )
{
  OneShotJsonServer server;
  const sicnu::geo::CogRemoteReport report = sicnu::geo::validateCogRemote( server.url() );
  CHECK( report.state == "not-applicable" );
  CHECK( report.reason.find( "application/json" ) != std::string::npos );
}

TEST_CASE( "StacBrowserDialog badges run the full state machine", "[stac_cog][dialog][badges]" )
{
  ensureQgisApplication();
  // The loopback fixture needs the explicit opt-ins: the STAC client's
  // asset href egress policy (SICNU_STAC_ALLOW_PRIVATE) AND the COG
  // validator's private-host gate (SICNU_COG_ALLOW_PRIVATE) — the same
  // discipline the STAC client tests apply.
  ScopedEnvFlag stacPrivate( "SICNU_STAC_ALLOW_PRIVATE", "1" );
  ScopedEnvFlag cogPrivate( "SICNU_COG_ALLOW_PRIVATE", "1" );
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );

  const std::string fileDir = scratch( "dialog" );
  const std::string cog = makeCogFile( fileDir );
  const std::string plain = makePlainTif( fileDir );
  sicnu::geo::testsupport::HttpRangeServer cogServer( readFileBytes( cog ) );
  sicnu::geo::testsupport::HttpRangeServer plainServer( readFileBytes( plain ) );
  sicnu::geo::testsupport::HttpRangeServer errorServer(
    readFileBytes( cog ), sicnu::geo::testsupport::ServerBehavior::ServerError );

  QgsMapCanvas canvas;
  StacBrowserDialog dialog( &canvas );

  // ── checking: set synchronously at schedule time ───────────────────────
  QVariantList features;
  features.append( featureWithCogAsset( QStringLiteral( "cog-item" ),
                                        QString::fromStdString( cogServer.url() ) ) );
  features.append( featureWithCogAsset( QStringLiteral( "plain-item" ),
                                        QString::fromStdString( plainServer.url() ) ) );
  features.append( featureWithCogAsset( QStringLiteral( "dead-item" ),
                                        QString::fromStdString( errorServer.url() ) ) );
  features.append( QVariantMap{ { QStringLiteral( "id" ), QStringLiteral( "no-cog-item" ) },
                                { QStringLiteral( "properties" ), QVariantMap{} },
                                { QStringLiteral( "assets" ), QVariantMap{} } } );

  // populateResults is private; drive the search-completed slot through the
// meta-object (m_awaitingAppend is false -> append=false), as a user click would.
  QMetaObject::invokeMethod( &dialog, "onSearchCompleted",
                             Q_ARG( QVariantList, features ),
                             Q_ARG( QString, QString() ), Q_ARG( QUrl, QUrl() ) );
  CHECK( dialog.cogBadgeForRow( 0 ) == dialog.tr( "checking" ) );

  // not-applicable lands synchronously (no COG-like asset, no network work).
  CHECK( dialog.cogBadgeForRow( 3 ) == dialog.tr( "not-applicable" ) );
  // Deterministic schedule accounting: the three COG-like rows are all
  // scheduled (concurrency itself is bounded by the pool's 2 workers,
  // inside the GOAL cap of 4); the not-applicable row never schedules.
  CHECK( dialog.cogValidationsInFlight() == 3 );

  // ── async landings ─────────────────────────────────────────────────────
  const bool settled = QTest::qWaitFor( [&dialog]() { return dialog.cogValidationsInFlight() == 0; },
                                        60000 );
  REQUIRE( settled );
  CHECK( dialog.cogBadgeForRow( 0 ) == dialog.tr( "pass" ) );
  CHECK( dialog.cogBadgeForRow( 1 ).startsWith( dialog.tr( "fail: " ) ) );
  CHECK( dialog.cogBadgeForRow( 2 ).startsWith( dialog.tr( "unreachable: " ) ) );
}

TEST_CASE( "StacBrowserDialog drop-lands stale badge results after hide", "[stac_cog][dialog][cancel]" )
{
  ensureQgisApplication();
  // The loopback fixture needs the explicit opt-ins: the STAC client's
  // asset href egress policy (SICNU_STAC_ALLOW_PRIVATE) AND the COG
  // validator's private-host gate (SICNU_COG_ALLOW_PRIVATE) — the same
  // discipline the STAC client tests apply.
  ScopedEnvFlag stacPrivate( "SICNU_STAC_ALLOW_PRIVATE", "1" );
  ScopedEnvFlag cogPrivate( "SICNU_COG_ALLOW_PRIVATE", "1" );
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const std::string fileDir = scratch( "cancel" );
  const std::string cog = makeCogFile( fileDir );
  // ServerBehavior::Slow (3 s per answer) keeps the landing OUT of the
  // pre-hide window: the badge is read as "checking" deterministically,
  // never racing a loopback answer that takes milliseconds normally.
  sicnu::geo::testsupport::HttpRangeServer server(
    readFileBytes( cog ), sicnu::geo::testsupport::ServerBehavior::Slow );

  QgsMapCanvas canvas;
  StacBrowserDialog dialog( &canvas );
  dialog.resize( 200, 200 );
  dialog.show(); // hide() below must run hideEvent — a never-shown dialog
                 // would skip the transition and never cancel the generation

  QVariantList features;
  features.append( featureWithCogAsset( QStringLiteral( "item" ),
                                        QString::fromStdString( server.url() ) ) );
  // populateResults is private; drive the search-completed slot through the
// meta-object (m_awaitingAppend is false -> append=false), as a user click would.
  QMetaObject::invokeMethod( &dialog, "onSearchCompleted",
                             Q_ARG( QVariantList, features ),
                             Q_ARG( QString, QString() ), Q_ARG( QUrl, QUrl() ) );
  const QString checking = dialog.cogBadgeForRow( 0 );
  REQUIRE( checking == dialog.tr( "checking" ) );
  dialog.hide(); // marks the generation stale: the landing must not claim a verdict

  const bool drained = QTest::qWaitFor( [&dialog]() { return dialog.cogValidationsInFlight() == 0; },
                                        60000 );
  REQUIRE( drained );
  // The stale landing lands as a terminal "—" (no verdict for this row) —
  // never a fake pass/fail and never a stuck "checking".
  CHECK( dialog.cogBadgeForRow( 0 ) == QStringLiteral( "—" ) );
}

TEST_CASE( "StacBrowserDialog stale COG landing does not overwrite a newer row", "[stac_cog][dialog][generation]" )
{
  ensureQgisApplication();
  ScopedEnvFlag stacPrivate( "SICNU_STAC_ALLOW_PRIVATE", "1" );
  ScopedEnvFlag cogPrivate( "SICNU_COG_ALLOW_PRIVATE", "1" );
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const std::string fileDir = scratch( "cross-generation" );
  const std::string cog = makeCogFile( fileDir );
  sicnu::geo::testsupport::HttpRangeServer server(
    readFileBytes( cog ), sicnu::geo::testsupport::ServerBehavior::Slow );

  QgsMapCanvas canvas;
  StacBrowserDialog dialog( &canvas );
  dialog.resize( 200, 200 );
  dialog.show();

  QVariantList firstFeatures;
  firstFeatures.append( featureWithCogAsset( QStringLiteral( "old-item" ),
                                             QString::fromStdString( server.url() ) ) );
  QMetaObject::invokeMethod( &dialog, "onSearchCompleted",
                             Q_ARG( QVariantList, firstFeatures ),
                             Q_ARG( QString, QString() ), Q_ARG( QUrl, QUrl() ) );
  REQUIRE( dialog.cogBadgeForRow( 0 ) == dialog.tr( "checking" ) );

  QVariantMap replacement;
  replacement.insert( QStringLiteral( "id" ), QStringLiteral( "new-item" ) );
  replacement.insert( QStringLiteral( "properties" ), QVariantMap{} );
  replacement.insert( QStringLiteral( "assets" ), QVariantMap{} );
  QVariantList secondFeatures{ replacement };
  QMetaObject::invokeMethod( &dialog, "onSearchCompleted",
                             Q_ARG( QVariantList, secondFeatures ),
                             Q_ARG( QString, QString() ), Q_ARG( QUrl, QUrl() ) );
  REQUIRE( dialog.cogBadgeForRow( 0 ) == dialog.tr( "not-applicable" ) );

  const bool drained = QTest::qWaitFor( [&dialog]() { return dialog.cogValidationsInFlight() == 0; },
                                        60000 );
  REQUIRE( drained );
  CHECK( dialog.cogBadgeForRow( 0 ) == dialog.tr( "not-applicable" ) );
}
