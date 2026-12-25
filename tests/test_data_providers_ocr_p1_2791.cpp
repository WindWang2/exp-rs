#include <catch2/catch_test_macros.hpp>

#include <QCoreApplication>
#include <QHostAddress>
#include <QTcpServer>
#include <QTcpSocket>

#include <cpl_conv.h>

#include <atomic>
#include <future>
#include <string>
#include <thread>

#include "data/source_descriptor.h"
#include "data/providers/gdal_raster_source_provider.h"
#include "geospatial/remote/offline_gate.h"

using sicnu::data::AssetState;
using sicnu::data::SourceDescriptor;
using sicnu::data::providers::GdalRasterSourceProvider;

namespace
{

template <typename Fn>
auto resolveOnWorker( Fn &&fn ) -> decltype( fn() )
{
  std::promise<decltype( fn() )> promise;
  auto future = promise.get_future();
  std::thread worker( [&promise, &fn] { promise.set_value( fn() ); } );
  auto result = future.get();
  worker.join();
  return result;
}

/// Scoped process-policy engagement (the guarded safe-open branch).
struct EngagedPrivatePolicy
{
  EngagedPrivatePolicy() { sicnu::geo::offline::setBlockPrivateNetworks( true ); }
  ~EngagedPrivatePolicy() { sicnu::geo::offline::setBlockPrivateNetworks( false ); }
};

/// Loopback listener that only counts and closes connections: evidence that
/// a spelling did (red) or did not (green) reach the socket.
class ConnectionCounter
{
  public:
    bool start()
    {
      if ( !m_server.listen( QHostAddress::LocalHost ) )
        return false;
      m_stop = false;
      m_thread = std::thread( [this] {
        while ( !m_stop.load() )
        {
          if ( m_server.waitForNewConnection( 50 ) )
          {
            while ( QTcpSocket *socket = m_server.nextPendingConnection() )
            {
              m_count.fetch_add( 1 );
              socket->abort();
            }
          }
        }
      } );
      return true;
    }

    quint16 port() const { return m_server.serverPort(); }

    void stop()
    {
      m_stop = true;
      if ( m_thread.joinable() )
        m_thread.join();
      m_server.close();
    }

    int count() const { return m_count.load(); }

  private:
    QTcpServer m_server;
    std::thread m_thread;
    std::atomic<bool> m_stop { false };
    std::atomic<int> m_count { 0 };
};

} // namespace

TEST_CASE( "/vsicurl_streaming/ is normalized before the safe-open contract (#2791)",
           "[ocr_p1_2791]" )
{
  static int argc = 1;
  static char argv0[] = "test_data_providers_ocr_p1_2791";
  static char *argv[] = { argv0, nullptr };
  if ( !QCoreApplication::instance() )
    new QCoreApplication( argc, argv );

  // A public target is required: the provider's own private-host check runs
  // for BOTH spellings, so a loopback literal never reaches the contract
  // under test. 198.51.100.1 is RFC 5737 TEST-NET-2 (unroutable, no real
  // endpoint) — the repo's existing remote fixtures use it for the same
  // reason. The guarded path that opens it after the fix is capped so the
  // resolve stays bounded.
  CPLSetConfigOption( "GDAL_HTTP_CONNECT_TIMEOUT", "1500" );

  EngagedPrivatePolicy engaged;

  const GdalRasterSourceProvider provider;
  SourceDescriptor source;
  source.canonicalSource = QStringLiteral( "/vsicurl_streaming/https://198.51.100.1/scene.tif" );

  const auto resolved = resolveOnWorker( [&] { return provider.resolve( source ); } );

  REQUIRE( resolved );
  CHECK( resolved.value().state == AssetState::Missing );
  bool sawSchemeRefused = false;
  bool sawNormalizedOutcome = false;
  for ( const auto &diagnostic : resolved.diagnostics() )
  {
    // Master handed the streaming spelling verbatim to a contract that only
    // accepts bare URLs or /vsicurl/ — every legitimate public streaming
    // raster failed with scheme_refused.
    if ( diagnostic.code == QStringLiteral( "remote.open.scheme_refused" ) )
      sawSchemeRefused = true;
    // After normalization the bare URL rides the guarded path: with the
    // range cache freshly installed the open is attempted (and fails
    // unreachable), which the provider reports as unreadable — any outcome
    // EXCEPT the scheme contract refusal proves the prefix was stripped.
    if ( diagnostic.code == QStringLiteral( "source.unreadable" ) ||
         diagnostic.code == QStringLiteral( "remote.open.cache_unavailable" ) ||
         diagnostic.code == QStringLiteral( "remote.open.guard_unavailable" ) )
      sawNormalizedOutcome = true;
  }
  CHECK( !sawSchemeRefused );
  CHECK( sawNormalizedOutcome );
}

TEST_CASE( "a /vsirangecache/-wrapped spelling keeps the gate's private refusal (#2791 hardening)",
           "[ocr_p1_2791]" )
{
  static int argc = 1;
  static char argv0[] = "test_data_providers_ocr_p1_2791";
  static char *argv[] = { argv0, nullptr };
  if ( !QCoreApplication::instance() )
    new QCoreApplication( argc, argv );

  ConnectionCounter server;
  REQUIRE( server.start() );

  // Phase 6 adversarial review P1-3: `/vsirangecache/` as the outer wrapper
  // of an http payload must not come back double-wrapped
  // (`/vsirangecache//vsirangecache/<url>` — unopenable, a regression vs
  // master); the guarded path re-applies the cache wrapper itself. A public
  // target would discriminate the reassembly end to end, but public targets
  // cannot be served from a loopback-only host, and the loopback target's
  // private refusal fires before the reassembly — so this case pins the
  // nearest observable contract: the wrapper must not hide the payload from
  // the gate (private refusal + zero dials, exactly like the bare form).
  EngagedPrivatePolicy engaged;

  SourceDescriptor source;
  source.canonicalSource =
    QStringLiteral( "/vsirangecache/http://127.0.0.1:%1/scene.tif" ).arg( server.port() );

  const GdalRasterSourceProvider provider;
  const auto resolved = resolveOnWorker( [&] { return provider.resolve( source ); } );

  server.stop();

  REQUIRE( resolved );
  CHECK( resolved.value().state == AssetState::Missing );
  bool sawPrivateRefusal = false;
  for ( const auto &diagnostic : resolved.diagnostics() )
  {
    if ( diagnostic.code == QStringLiteral( "remote.open.private_target" ) )
      sawPrivateRefusal = true;
  }
  CHECK( sawPrivateRefusal );
  CHECK( server.count() == 0 );
}
