#include <catch2/catch_test_macros.hpp>

#include <QCoreApplication>
#include <QHostAddress>
#include <QTcpServer>
#include <QTcpSocket>

#include <atomic>
#include <cstring>
#include <future>
#include <thread>

#include "data/source_descriptor.h"
#include "data/providers/gdal_raster_source_provider.h"

using sicnu::data::AssetState;
using sicnu::data::SourceDescriptor;
using sicnu::data::providers::GdalRasterSourceProvider;

namespace
{

/// The safe-open gate only engages off the application thread
/// (shouldDeferNetworkRasterOpen defers app-thread calls) — exactly the
/// issue's trigger path: an embedder registering composite spellings from a
/// worker thread.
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

/// Loopback listener that only counts and closes connections: evidence that
/// the SSRF bypass did (red) or did not (green) reach the socket.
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

TEST_CASE( "nested /vsizip//vsicurl/ composite is refused by the safe-open gate before any dial (#2790)",
           "[ocr_p1_2790]" )
{
  static int argc = 1;
  static char argv0[] = "test_data_providers_ocr_p1_2790";
  static char *argv[] = { argv0, nullptr };
  if ( !QCoreApplication::instance() )
    new QCoreApplication( argc, argv );

  ConnectionCounter server;
  REQUIRE( server.start() );

  // policy-off library path: no blockPrivateNetworks, no range cache — the
  // branch the issue names as the bypass. The composite outermost spelling
  // (/vsizip/) must not hide the inner /vsicurl/ http payload from the gate.
  SourceDescriptor source;
  source.canonicalSource =
    QStringLiteral( "/vsizip//vsicurl/http://127.0.0.1:%1/scene.zip" ).arg( server.port() );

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
  // The decisive half of the contract: nothing connected to the loopback
  // listener while the resolve ran. Master raw-opened the composite, which
  // dialed the inner /vsicurl/ target.
  CHECK( server.count() == 0 );
}

TEST_CASE( "the /vsicurl?url= option form is gated like the slash form (#2790 hardening)",
           "[ocr_p1_2790]" )
{
  static int argc = 1;
  static char argv0[] = "test_data_providers_ocr_p1_2790";
  static char *argv[] = { argv0, nullptr };
  if ( !QCoreApplication::instance() )
    new QCoreApplication( argc, argv );

  ConnectionCounter server;
  REQUIRE( server.start() );

  // GDAL's option-form spelling hid the payload from every classifier and
  // from the unwrap (only "/vsicurl/" matched) — the gate never ran and a
  // policy-off library path raw-opened the target (Phase 6 adversarial
  // review). The option form must unwrap to its url= payload like the slash
  // form; a private/loopback target is then refused before any dial.
  SourceDescriptor source;
  source.canonicalSource =
    QStringLiteral( "/vsicurl?max_retry=3&url=http://127.0.0.1:%1/metadata" ).arg( server.port() );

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

TEST_CASE( "a composite spelling past the unwrap depth bound is refused, not raw-opened (#2790 hardening)",
           "[ocr_p1_2790]" )
{
  static int argc = 1;
  static char argv0[] = "test_data_providers_ocr_p1_2790";
  static char *argv[] = { argv0, nullptr };
  if ( !QCoreApplication::instance() )
    new QCoreApplication( argc, argv );

  ConnectionCounter server;
  REQUIRE( server.start() );

  // The classifiers unwrap at most 8 wrapper prefixes; a spelling with a
  // /vsicurl/ payload hidden behind 8 containers made both classifiers return
  // false — the offline gate, the deferral and the safe-open gate were all
  // skipped and the path raw-opened (Phase 6 adversarial review). Fail closed
  // instead.
  QString spelling;
  for ( int i = 0; i < 8; ++i )
    spelling += QStringLiteral( "/vsizip/" );
  spelling += QStringLiteral( "/vsicurl/http://127.0.0.1:%1/scene.zip" ).arg( server.port() );

  SourceDescriptor source;
  source.canonicalSource = spelling;

  const GdalRasterSourceProvider provider;
  const auto resolved = resolveOnWorker( [&] { return provider.resolve( source ); } );

  server.stop();

  REQUIRE( resolved );
  CHECK( resolved.value().state == AssetState::Missing );
  bool sawDepthRefusal = false;
  for ( const auto &diagnostic : resolved.diagnostics() )
  {
    if ( diagnostic.code == QStringLiteral( "remote.open.unwrap_depth_exceeded" ) )
      sawDepthRefusal = true;
  }
  CHECK( sawDepthRefusal );
  CHECK( server.count() == 0 );
}
