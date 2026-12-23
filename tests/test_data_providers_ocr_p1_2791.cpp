#include <catch2/catch_test_macros.hpp>

#include <QCoreApplication>

#include <cpl_conv.h>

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
