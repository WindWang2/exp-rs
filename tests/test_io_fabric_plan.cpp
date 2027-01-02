/***************************************************************************
  tests/test_io_fabric_plan.cpp — fabric 10.0: query planner, bounded
  execution, range-cache prefetch and offline mirror over synthetic scenes.
 ***************************************************************************/

#include "geospatial/fabric/mirror.h"
#include "geospatial/fabric/object_store.h"
#include "support/http_range_server.h"
#include "geospatial/fabric/prefetch.h"
#include "geospatial/fabric/query_planner.h"
#include "geospatial/remote/offline_gate.h"
#include "geospatial/remote/range_cache.h"
#include "geospatial/raster/raster_writer.h"
#include "geospatial/raster/raster_reader.h"

#include <catch2/catch_test_macros.hpp>

#include <gdal.h>

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace sicnu::geo;

namespace
{

std::string scratchDir( const char *name )
{
  std::string path = ( std::filesystem::temp_directory_path() / "sicnu_fabric_tests" /
                       ( std::string( "plan_" ) + name ) )
                       .string();
  std::filesystem::remove_all( path );
  std::filesystem::create_directories( path );
  return path;
}

AssetRecord sceneRecord( const std::string &id, const std::string &path, const std::string &instant,
                         double cloud )
{
  AssetRecord record;
  record.id = id;
  record.path = path;
  record.datetimeUtc = instant;
  record.hasCloudCover = true;
  record.cloudCover = cloud;
  record.hasBbox = true;
  record.minX = 0.0;
  record.minY = 0.0;
  record.maxX = 32.0;
  record.maxY = 32.0;
  record.mediaType = "image/tiff";
  record.roles = { "data" };
  return record;
}

} // namespace

TEST_CASE( "plans are inspectable, costed, and honestly empty when nothing matches",
           "[io][fabric][plan]" )
{
  const std::string dir = scratchDir( "inspect" );
  const std::string scene = dir + "/s1.tif";
  {
    RasterWriter writer = RasterWriter::create(
      scene, 32, 32, { RasterBandSpec {} },
      { "GTiff", { "TILED=YES", "BLOCKXSIZE=32", "BLOCKYSIZE=32" }, true } );
    writer.setCrs( Crs::fromAuthid( "EPSG:4326" ) );
    writer.setGeotransform( { 0.0, 1.0, 0.0, 32.0, 0.0, -1.0 } );
    std::vector<double> raster( 32ull * 32, 5.0 );
    writer.writeWindow( 1, { 0, 0, 32, 32 }, raster.data() );
    writer.finalize();
  }

  FabricIntent intent;
  intent.records = { sceneRecord( "s1", scene, "2024-01-01T00:00:00Z", 2.0 ) };
  intent.sceneBudget = 8;
  intent.grid.explicitGrid = true;
  intent.grid.crs.valid = true;
  intent.grid.crs.authid = "EPSG:4326";
  intent.grid.scaleX = 1.0;
  intent.grid.scaleY = 1.0;
  intent.grid.minX = 0.0;
  intent.grid.minY = 0.0;
  intent.grid.maxX = 32.0;
  intent.grid.maxY = 32.0;
  intent.chunkShape = { 1, 16, 16, 1 };
  intent.hasWindow = true;
  intent.windowW = 32;
  intent.windowH = 32;

  const FabricPlan plan = planFabric( intent );
  const Json::Value json = plan.toJson();
  CHECK( json["windowPlan"].asBool() );
  CHECK( json["cost"]["scenes"].asUInt64() == 1 );
  CHECK( json["cost"]["chunks"].asUInt64() == 4 );   // 2×2 spatial tiles
  CHECK( json["cost"]["estimatedBytes"].asUInt64() == 32ull * 32 * 8 );
  CHECK( json["grid"]["crs"].asString() == "EPSG:4326" );
  CHECK( json["selectedAssets"].size() == 1 );
  CHECK( json["selectedAssets"][0]["displayPath"].asString().find( "s1.tif" ) != std::string::npos );

  bool stagesSeen[5] = { false, false, false, false, false };
  for ( const Json::Value &stage : json["stages"] )
  {
    const std::string name = stage["name"].asString();
    if ( name == "catalog_query" )
      stagesSeen[0] = true;
    if ( name == "asset_selection" )
      stagesSeen[1] = true;
    if ( name == "grid_planning" )
      stagesSeen[2] = true;
    if ( name == "chunk_planning" )
      stagesSeen[3] = true;
    if ( name == "identity_cache" )
      stagesSeen[4] = true;
  }
    CHECK( ( stagesSeen[0] && stagesSeen[1] && stagesSeen[2] && stagesSeen[3] &&
            stagesSeen[4] ) );

  // Window execution: exact values back, provenance complete.
  FabricExecutionReport report;
  const VirtualCubeWindowResult window = executeWindow( plan, {}, report );
  CHECK( window.values.size() == 32ull * 32 );
  CHECK( window.values[0] == 5.0 );
  CHECK( report.chunksExecuted == 1 );
  CHECK( report.assetsFailed == 0 );

  // An intent matching nothing yields a VALID empty plan — stages skipped,
  // never faked.
  FabricIntent empty = intent;
  empty.query.collections = { "no-such-collection" };
  empty.hasWindow = false;
  const FabricPlan emptyPlan = planFabric( empty );
  CHECK( emptyPlan.selectedAssets().empty() );
  CHECK( emptyPlan.cost().scenes == 0 );
  const Json::Value emptyJson = emptyPlan.toJson();
  CHECK( emptyJson["cost"]["chunks"].asUInt64() == 0 );

  // Typed intent violations.
  FabricIntent invalid;
  invalid.sceneBudget = 8;
  REQUIRE_THROWS_AS( planFabric( invalid ), GeoError );   // no source at all
  FabricIntent both = intent;
  both.records = intent.records;
  both.catalogUri = "/tmp/also-given";
  REQUIRE_THROWS_AS( planFabric( both ), GeoError );   // two sources
}

TEST_CASE( "window plans estimate remote calls from asset intersections",
           "[io][fabric][plan][cost]" )
{
  auto intersecting = sceneRecord( "intersecting", "/virtual/intersecting.tif",
                                   "2024-01-01T00:00:00Z", 1.0 );
  auto inside = sceneRecord( "inside", "/virtual/inside.tif", "2024-01-01T00:00:00Z", 1.0 );
  inside.minX = 8.0;
  inside.minY = 20.0;
  inside.maxX = 12.0;
  inside.maxY = 28.0;
  auto right = sceneRecord( "right", "/virtual/right.tif", "2024-01-01T00:00:00Z", 1.0 );
  right.minX = 16.0;
  right.maxX = 32.0;
  auto below = sceneRecord( "below", "/virtual/below.tif", "2024-01-01T00:00:00Z", 1.0 );
  below.maxY = 16.0;
  auto noBbox = sceneRecord( "no-bbox", "/virtual/no-bbox.tif", "2024-01-01T00:00:00Z", 1.0 );
  noBbox.hasBbox = false;

  FabricIntent intent;
  intent.records = { intersecting, inside, right, below, noBbox };
  intent.sceneBudget = 8;
  intent.grid.explicitGrid = true;
  intent.grid.crs.valid = true;
  intent.grid.crs.authid = "EPSG:4326";
  intent.grid.scaleX = 1.0;
  intent.grid.scaleY = 1.0;
  intent.grid.minX = 0.0;
  intent.grid.minY = 0.0;
  intent.grid.maxX = 32.0;
  intent.grid.maxY = 32.0;
  intent.chunkShape = { 1, 16, 16, 1 };
  intent.hasWindow = true;
  intent.windowX = 0;
  intent.windowY = 0;
  intent.windowW = 16;
  intent.windowH = 16;

  const FabricPlan plan = planFabric( intent );
  CHECK( plan.cost().scenes == 5 );
  CHECK( plan.cost().estimatedRemoteCalls == 2 );
}

TEST_CASE( "top-K selection honors the quality policy over a larger match set",
           "[io][fabric][plan][selection]" )
{
  const std::string dir = scratchDir( "topk" );
  std::vector<AssetRecord> records;
  for ( int i = 0; i < 20; ++i )
  {
    const std::string scene = dir + "/s" + std::to_string( i ) + ".tif";
    RasterWriter writer = RasterWriter::create(
      scene, 32, 32, { RasterBandSpec {} },
      { "GTiff", { "TILED=YES", "BLOCKXSIZE=32", "BLOCKYSIZE=32" }, true } );
    writer.setCrs( Crs::fromAuthid( "EPSG:4326" ) );
    writer.setGeotransform( { 0.0, 1.0, 0.0, 32.0, 0.0, -1.0 } );
    std::vector<double> raster( 32ull * 32, double( i ) );
    writer.writeWindow( 1, { 0, 0, 32, 32 }, raster.data() );
    writer.finalize();
    records.push_back( sceneRecord( "s" + std::to_string( i ), scene,
                                    "2024-01-01T00:00:0" + std::to_string( i % 10 ) + "Z",
                                    double( 100 - i ) ) );   // earlier scenes: fewer clouds
  }

  // Make the two cleanest records a real tie: s19 is dated newest while s18
  // has the same cloud cover but no resolvable instant. The instant-desc
  // tie-break must put s19 ahead of s18 before all cloudier scenes.
  records[18].cloudCover = records[19].cloudCover;
  records[18].datetimeUtc.clear();

  FabricIntent intent;
  intent.records = records;
  intent.sceneBudget = 5;
  intent.grid.explicitGrid = true;
  intent.grid.crs.valid = true;
  intent.grid.crs.authid = "EPSG:4326";
  intent.grid.scaleX = 1.0;
  intent.grid.scaleY = 1.0;
  intent.grid.minX = 0.0;
  intent.grid.minY = 0.0;
  intent.grid.maxX = 32.0;
  intent.grid.maxY = 32.0;

  const FabricPlan plan = planFabric( intent );
  REQUIRE( plan.selectedAssets().size() == 5 );
  CHECK( plan.cost().catalogMatches == 20 );
  // The five CLEANEST scenes win (cloud asc). In the cloud tie, the dated
  // newer s19 beats undated s18 before cloudier scenes are considered.
  CHECK( plan.selectedAssets()[0].id == "s19" );
  CHECK( plan.selectedAssets()[1].id == "s18" );
  CHECK( plan.selectedAssets()[4].id == "s15" );
  CHECK( plan.cost().catalogMatchesTruncated );
}

TEST_CASE( "prefetch warms the range cache within budget and cancel stops it",
           "[io][fabric][plan][prefetch]" )
{
  const std::string dir = scratchDir( "prefetch" );
  std::vector<AssetRecord> records;
  for ( int i = 0; i < 2; ++i )
  {
    const std::string scene = dir + "/s" + std::to_string( i ) + ".tif";
    RasterWriter writer = RasterWriter::create(
      scene, 32, 32,
      { [] {
        RasterBandSpec band;
        band.noDataValue = -9999.0;
        band.hasNoData = true;
        return band;
      }() },
      { "GTiff", { "TILED=YES", "BLOCKXSIZE=16", "BLOCKYSIZE=16" }, true } );
    writer.setCrs( Crs::fromAuthid( "EPSG:4326" ) );
    writer.setGeotransform( { 0.0, 1.0, 0.0, 32.0, 0.0, -1.0 } );
    std::vector<double> raster( 32ull * 32, double( i + 1 ) );
    writer.writeWindow( 1, { 0, 0, 32, 32 }, raster.data() );
    writer.finalize();
    records.push_back( sceneRecord( "s" + std::to_string( i ), scene,
                                    "2024-01-0" + std::to_string( i + 1 ) + "T00:00:00Z",
                                    double( i ) ) );
  }

  FabricIntent intent;
  intent.records = records;
  intent.sceneBudget = 4;
  intent.grid.explicitGrid = true;
  intent.grid.crs.valid = true;
  intent.grid.crs.authid = "EPSG:4326";
  intent.grid.scaleX = 1.0;
  intent.grid.scaleY = 1.0;
  intent.grid.minX = 0.0;
  intent.grid.minY = 0.0;
  intent.grid.maxX = 32.0;
  intent.grid.maxY = 32.0;
  intent.chunkShape = { 1, 16, 16, 1 };

  const FabricPlan plan = planFabric( intent );
  // 4 spatial tiles × 2 time steps (each scene is one step).
  REQUIRE( plan.chunkPlan().chunkCountTotal() == 8 );

  // Without the range cache installed, prefetch refuses (a no-op would
  // masquerade as work).
  RemoteRangeCache::uninstall();
  REQUIRE_THROWS_AS( prefetchChunks( plan ), GeoError );

  RemoteRangeCache::install( {} );
  PrefetchOptions options;
  options.chunkWindow = 2;
  const PrefetchReport warmed = prefetchChunks( plan, options );
  CHECK( warmed.failed == 0 );
  CHECK( warmed.warmed + warmed.cacheHits == 8 );
  // Local assets never pull origin bytes — every chunk is a cache-hit
  // ("already local" is the same outcome as "already cached").
  CHECK( warmed.cacheHits == 8 );
  CHECK( warmed.bytesPulled == 0 );

  // Second pass: identical — the cache story is asset-side, not time-side.
  const PrefetchReport cached = prefetchChunks( plan, options );
  CHECK( cached.cacheHits == 8 );
  CHECK( cached.bytesPulled == 0 );

  // A zero-chunk budget skips everything (and says so).
  PrefetchOptions starved;
  starved.maxBytes = 1;
  // Local chunks never breach a byte budget (they pull nothing) — the
  // report stays honest rather than inventing skips.
  const PrefetchReport starvedReport = prefetchChunks( plan, starved );
  CHECK( starvedReport.cacheHits == 8 );
  CHECK( starvedReport.budgetExhausted == false );

  CancelToken cancel;
  cancel.cancel();
  const PrefetchReport cancelledReport = prefetchChunks( plan, options, cancel );
  // R33-T03: a pre-cancelled walk still accounts every chunk exactly once —
  // all 8 are skipped-cancelled (a silent zero here used to hide the
  // un-walked remainder at window boundaries).
  CHECK( cancelledReport.warmed == 0 );
  CHECK( cancelledReport.cacheHits == 0 );
  CHECK( cancelledReport.skippedCancel == 8 );
  RemoteRangeCache::uninstall();
}

TEST_CASE( "prefetch pulls REAL origin bytes through the range cache and honors a byte budget",
           "[io][fabric][plan][prefetch][integration]" )
{
  // A real remote source over the range cache's native protocol (http(s)):
  // the only way the budget machinery (telemetry-measured origin bytes) is
  // exercised for truth. Local assets pull zero and prove nothing here.
  const std::string dir = scratchDir( "prefetchhttp" );
  const std::string scenePath = dir + "/scene.tif";
  {
    sicnu::geo::RasterWriter writer =
      sicnu::geo::RasterWriter::create( scenePath, 64, 64, { sicnu::geo::RasterBandSpec {} },
                                        { "GTiff", { "TILED=YES", "BLOCKXSIZE=32", "BLOCKYSIZE=32" },
                                          true } );
    writer.setCrs( sicnu::geo::Crs::fromAuthid( "EPSG:4326" ) );
    writer.setGeotransform( { 0.0, 1.0, 0.0, 64.0, 0.0, -1.0 } );
    std::vector<double> raster( 64ull * 64 );
    for ( std::size_t i = 0; i < raster.size(); ++i )
      raster[i] = static_cast<double>( i % 251 );
    writer.writeWindow( 1, { 0, 0, 64, 64 }, raster.data() );
    writer.finalize();
  }
  std::ifstream sceneFile( scenePath, std::ios::binary );
  const std::vector<unsigned char> payload( ( std::istreambuf_iterator<char>( sceneFile ) ),
                                            std::istreambuf_iterator<char>() );
  REQUIRE( payload.size() > 4096 );

  testsupport::HttpRangeServer server( payload, testsupport::ServerBehavior::Normal );
  REQUIRE( server.port() > 0 );

  sicnu::geo::AssetRecord record;
  record.id = "scene";
  record.path = server.url();
  record.datetimeUtc = "2024-01-01T00:00:00Z";
  record.hasCloudCover = true;
  record.cloudCover = 0.0;
  record.hasBbox = true;
  record.minX = 0.0;
  record.minY = 0.0;
  record.maxX = 64.0;
  record.maxY = 64.0;

  FabricIntent intent;
  intent.records = { record };
  intent.sceneBudget = 2;
  intent.grid.explicitGrid = true;
  intent.grid.crs.valid = true;
  intent.grid.crs.authid = "EPSG:4326";
  intent.grid.scaleX = 1.0;
  intent.grid.scaleY = 1.0;
  intent.grid.minX = 0.0;
  intent.grid.minY = 0.0;
  intent.grid.maxX = 64.0;
  intent.grid.maxY = 64.0;
  intent.chunkShape = { 1, 32, 32, 1 };
  // #3050: a short read now stores the whole containing block
  // (fetchStart+blockSize). With the default 64 KiB block the ~18 KiB
  // fixture fits one block and the first metadata open caches the entire
  // file, leaving nothing for the prefetch budget machinery to pull. A
  // 4 KiB block keeps the fixture multi-block so origin bytes are real.
  sicnu::geo::RangeCacheConfig cacheConfig;
  cacheConfig.blockSize = 4096;
  RemoteRangeCache::install( cacheConfig );
  struct CacheGuard { ~CacheGuard() { RemoteRangeCache::uninstall(); } } cacheGuard;
  const FabricPlan plan = planFabric( std::move( intent ) );
  REQUIRE( plan.chunkPlan().chunkCountTotal() == 4 );

  REQUIRE( plan.chunkPlan().materializeChunks( 0, 1 ).front().estimatedBytes > 0 );
  RemoteRangeCache::clearEntries();
  PrefetchOptions options;
  options.chunkWindow = 4;

  const PrefetchReport warmed = prefetchChunks( plan, options );
  CHECK( warmed.failed == 0 );
  // #3050: a short read stores the whole containing block, so the walk no
  // longer re-fetches prefix blocks; real origin bytes (~12.7 KB after the
  // metadata block) stay under the default budget (first-chunk estimate ×
  // count = 16 KB) and every chunk is warmed or a cache hit. ACCOUNTED,
  // never silent. The budget skip itself is exercised by the starved run.
  CHECK( warmed.warmed + warmed.cacheHits + warmed.skippedBudget == 4 );
  CHECK( warmed.warmed >= 1 );
  CHECK( warmed.bytesPulled > 0 );   // REAL origin bytes, not a local no-op
  CHECK( warmed.bytesPulled < payload.size() * 2 );   // bounded, not a full crawl
  CHECK( warmed.budgetExhausted == false );   // whole-block fetch stays under the default bound

  // An explicit generous budget completes the whole plan.
  PrefetchOptions generous;
  generous.chunkWindow = 4;
  generous.maxBytes = payload.size() * 4;
  const PrefetchReport full = prefetchChunks( plan, generous );
  CHECK( full.failed == 0 );
  CHECK( full.warmed + full.cacheHits + full.skippedBudget == 4 );
  CHECK( full.budgetExhausted == false );

  // A tiny budget: the first pull exhausts it — the remainder is
  // skipped-budget (counted, not silent).
  PrefetchOptions starved;
  starved.maxBytes = 1;
  RemoteRangeCache::clearEntries();
  const PrefetchReport starvedReport = prefetchChunks( plan, starved );
  CHECK( starvedReport.skippedBudget + starvedReport.warmed == 4 );
  CHECK( starvedReport.skippedBudget >= 1 );
  CHECK( starvedReport.budgetExhausted );
}

TEST_CASE( "the mirror materializes chunks, replays offline, and never mirrors the unprovable",
           "[io][fabric][plan][mirror][offline]" )
{
  const std::string dir = scratchDir( "mirror" );
  const std::string scene = dir + "/s0.tif";
  {
    RasterWriter writer = RasterWriter::create(
      scene, 32, 32, { RasterBandSpec {} },
      { "GTiff", { "TILED=YES", "BLOCKXSIZE=16", "BLOCKYSIZE=16" }, true } );
    writer.setCrs( Crs::fromAuthid( "EPSG:4326" ) );
    writer.setGeotransform( { 0.0, 1.0, 0.0, 32.0, 0.0, -1.0 } );
    std::vector<double> raster( 32ull * 32 );
    for ( std::size_t i = 0; i < raster.size(); ++i )
      raster[i] = double( i % 251 );
    writer.writeWindow( 1, { 0, 0, 32, 32 }, raster.data() );
    writer.finalize();
  }

  FabricIntent intent;
  intent.records = { sceneRecord( "s0", scene, "2024-01-01T00:00:00Z", 1.0 ) };
  intent.sceneBudget = 2;
  intent.grid.explicitGrid = true;
  intent.grid.crs.valid = true;
  intent.grid.crs.authid = "EPSG:4326";
  intent.grid.scaleX = 1.0;
  intent.grid.scaleY = 1.0;
  intent.grid.minX = 0.0;
  intent.grid.minY = 0.0;
  intent.grid.maxX = 32.0;
  intent.grid.maxY = 32.0;
  intent.chunkShape = { 1, 16, 16, 1 };
  intent.hasWindow = true;
  intent.windowW = 16;
  intent.windowH = 16;

  const FabricPlan plan = planFabric( intent );
  REQUIRE( plan.chunkPlan().chunkCountTotal() == 4 );

  const std::string mirrorDir = dir + "/mirror";
  MirrorOptions mirrorOptions;
  mirrorOptions.mirrorDirectory = mirrorDir;
  const MirrorReport report = mirrorChunks( plan, mirrorOptions );
  CHECK( report.mirrored == 4 );
  CHECK( report.skippedUnprovable == 0 );
  CHECK( report.bytesWritten > 0 );

  // Second pass: everything already-present (token-keyed proof).
  const MirrorReport again = mirrorChunks( plan, mirrorOptions );
  CHECK( again.alreadyPresent == 4 );
  CHECK( again.mirrored == 0 );

  // Window reads prefer the mirror when it answers the exact geometry.
  VirtualCubeReadOptions readOptions;
  readOptions.mirrorDirectory = mirrorDir;
  FabricExecutionReport execReport;
  const VirtualCubeWindowResult window = executeWindow( plan, readOptions, execReport );
  REQUIRE( window.provenance.size() == 1 );
  CHECK( !window.provenance[0].mirrorHit.empty() );
  CHECK( window.values[0] == 0.0 );
  // Buffer index 16 = row 1, col 0 of the 16-wide window = ramp linear 32.
  CHECK( window.values[16] == 32.0 );

  // Offline replay through the planner: same plan, offline gate on.
  offline::setEnabled( true );
  // Local records still PLAN offline (that is the doctrine).
  const FabricPlan offlinePlan = planFabric( intent );
  CHECK( offlinePlan.cost().scenes == 1 );
  offline::setEnabled( false );

  // The mirror inventory is queryable and bounded-honest.
  const Json::Value stats = mirrorStatsJson( mirrorDir );
  CHECK( stats["entries"].asUInt64() == 4 );
}

TEST_CASE( "chunk execution is time-correct, budgeted, and reports skips",
           "[io][fabric][plan][execute]" )
{
  const std::string dir = scratchDir( "exec" );
  std::vector<AssetRecord> records;
  for ( int i = 0; i < 3; ++i )
  {
    const std::string scene = dir + "/s" + std::to_string( i ) + ".tif";
    RasterWriter writer = RasterWriter::create(
      scene, 32, 32, { RasterBandSpec {} },
      { "GTiff", { "TILED=YES", "BLOCKXSIZE=16", "BLOCKYSIZE=16" }, true } );
    writer.setCrs( Crs::fromAuthid( "EPSG:4326" ) );
    writer.setGeotransform( { 0.0, 1.0, 0.0, 32.0, 0.0, -1.0 } );
    std::vector<double> raster( 32ull * 32, double( i + 3 ) );   // 3, 4, 5
    writer.writeWindow( 1, { 0, 0, 32, 32 }, raster.data() );
    writer.finalize();
    records.push_back( sceneRecord( "s" + std::to_string( i ), scene,
                                    "2024-01-0" + std::to_string( i + 1 ) + "T00:00:00Z", 0.0 ) );
  }

  FabricIntent intent;
  intent.records = records;
  intent.sceneBudget = 4;
  intent.grid.explicitGrid = true;
  intent.grid.crs.valid = true;
  intent.grid.crs.authid = "EPSG:4326";
  intent.grid.scaleX = 1.0;
  intent.grid.scaleY = 1.0;
  intent.grid.minX = 0.0;
  intent.grid.minY = 0.0;
  intent.grid.maxX = 32.0;
  intent.grid.maxY = 32.0;
  intent.chunkShape = { 1, 16, 16, 1 };
  // Quality: newest first → chunks in order s2 (5), s1 (4), s0 (3) × 4 tiles.

  const FabricPlan plan = planFabric( intent );
  REQUIRE( plan.chunkPlan().chunkCountTotal() == 12 );

  std::vector<std::pair<std::string, double>> seen;
  FabricExecutionReport report;
  const std::vector<FabricChunkOutcome> outcomes = executeChunks(
    plan, {}, 4,
    [ & ] ( const CubeChunkRequest &request, const VirtualCubeWindowResult &window ) {
      seen.push_back( { request.assetIdHint, window.values[0] } );
    },
    report );
  CHECK( outcomes.size() == 12 );
  CHECK( report.chunksExecuted == 12 );
  REQUIRE( seen.size() == 12 );
  // The FIRST chunk of each time step carries that step's own value.
  CHECK( seen[0].first == "s2" );
  CHECK( seen[0].second == 5.0 );
  CHECK( seen[4].first == "s1" );
  CHECK( seen[4].second == 4.0 );
  CHECK( seen[8].first == "s0" );
  CHECK( seen[8].second == 3.0 );

  // A tiny budget executes the head and skips the tail — reported, not thrown.
  FabricIntent starved = intent;
  starved.executionBudgetBytes = 16ull * 16 * 8 * 2;   // exactly two chunks' worth
  const FabricPlan starvedPlan = planFabric( starved );
  FabricExecutionReport starvedReport;
  std::size_t executed = 0;
  const std::vector<FabricChunkOutcome> starvedOutcomes = executeChunks(
    starvedPlan, {}, 16, nullptr, starvedReport );
  for ( const FabricChunkOutcome &outcome : starvedOutcomes )
    executed += outcome.ok ? 1 : 0;
  CHECK( executed == 2 );
  CHECK( starvedReport.budgetBreached );
}


TEST_CASE( "the mirror honors the declared blockSize knob (#1456)",
           "[io][fabric][plan][mirror]" )
{
  // MirrorOptions::blockSize was never read: the writer hardcoded 64x64
  // tiles whatever the caller declared. The mirrored chunks must now carry
  // the declared block size.
  const std::string dir = scratchDir( "mirror-blocksize" );
  const std::string scene = dir + "/s0.tif";
  {
    RasterWriter writer = RasterWriter::create(
      scene, 32, 32, { RasterBandSpec {} },
      { "GTiff", { "TILED=YES", "BLOCKXSIZE=16", "BLOCKYSIZE=16" }, true } );
    writer.setCrs( Crs::fromAuthid( "EPSG:4326" ) );
    writer.setGeotransform( { 0.0, 1.0, 0.0, 32.0, 0.0, -1.0 } );
    std::vector<double> raster( 32ull * 32 );
    for ( std::size_t i = 0; i < raster.size(); ++i )
      raster[i] = double( i % 251 );
    writer.writeWindow( 1, { 0, 0, 32, 32 }, raster.data() );
    writer.finalize();
  }

  FabricIntent intent;
  intent.records = { sceneRecord( "s0", scene, "2024-01-01T00:00:00Z", 1.0 ) };
  intent.sceneBudget = 2;
  intent.grid.explicitGrid = true;
  intent.grid.crs.valid = true;
  intent.grid.crs.authid = "EPSG:4326";
  intent.grid.scaleX = 1.0;
  intent.grid.scaleY = 1.0;
  intent.grid.minX = 0.0;
  intent.grid.minY = 0.0;
  intent.grid.maxX = 32.0;
  intent.grid.maxY = 32.0;
  intent.chunkShape = { 1, 16, 16, 1 };
  intent.hasWindow = true;
  intent.windowW = 16;
  intent.windowH = 16;

  const FabricPlan plan = planFabric( intent );
  REQUIRE( plan.chunkPlan().chunkCountTotal() == 4 );

  const std::string mirrorDir = dir + "/mirror-bs";
  MirrorOptions mirrorOptions;
  mirrorOptions.mirrorDirectory = mirrorDir;
  mirrorOptions.blockSize = 32; // deliberately neither the old hardcode (64) nor the default (256)
  const MirrorReport report = mirrorChunks( plan, mirrorOptions );
  REQUIRE( report.mirrored == 4 );

  // Every mirrored chunk is tiled at the DECLARED size.
  const std::filesystem::path chunkDir = std::filesystem::path( mirrorDir ) / "chunks";
  int inspected = 0;
  for ( const auto &entry : std::filesystem::directory_iterator( chunkDir ) )
  {
    if ( entry.path().extension() != ".tif" )
      continue;
    GDALDatasetH handle = GDALOpen( entry.path().string().c_str(), GA_ReadOnly );
    REQUIRE( handle != nullptr );
    int blockX = 0;
    int blockY = 0;
    GDALGetBlockSize( GDALGetRasterBand( handle, 1 ), &blockX, &blockY );
    GDALClose( handle );
    CHECK( blockX == 32 );
    CHECK( blockY == 32 );
    ++inspected;
  }
  CHECK( inspected == 4 );
}

TEST_CASE( "a maxItems-capped catalog walk reports truncation even within sceneBudget",
           "[io][fabric][plan][selection]" )
{
  // #1456: the walk's truncation (query.maxItems stopped the catalog scan)
  // is a DIFFERENT truncation from the selector's (sceneBudget dropped
  // already-seen scenes). The old recompute overwrote the walk flag, so
  // maxItems <= sceneBudget planned as "not truncated" — downstream
  // believed the catalog was fully scanned when it had been capped.
  const std::string dir = scratchDir( "walkcap" );
  std::vector<AssetRecord> records;
  for ( int i = 0; i < 20; ++i )
  {
    const std::string scene = dir + "/s" + std::to_string( i ) + ".tif";
    RasterWriter writer = RasterWriter::create(
      scene, 32, 32, { RasterBandSpec {} },
      { "GTiff", { "TILED=YES", "BLOCKXSIZE=32", "BLOCKYSIZE=32" }, true } );
    writer.setCrs( Crs::fromAuthid( "EPSG:4326" ) );
    writer.setGeotransform( { 0.0, 1.0, 0.0, 32.0, 0.0, -1.0 } );
    std::vector<double> raster( 32ull * 32, double( i ) );
    writer.writeWindow( 1, { 0, 0, 32, 32 }, raster.data() );
    writer.finalize();
    records.push_back( sceneRecord( "s" + std::to_string( i ), scene,
                                    "2024-01-01T00:00:0" + std::to_string( i % 10 ) + "Z",
                                    double( 100 - i ) ) );
  }

  FabricIntent intent;
  intent.records = records;
  intent.query.maxItems = 3;  // the WALK stops here: 3 of 20 records seen
  intent.sceneBudget = 5;     // ...while the selector could have kept 5
  intent.grid.explicitGrid = true;
  intent.grid.crs.valid = true;
  intent.grid.crs.authid = "EPSG:4326";
  intent.grid.scaleX = 1.0;
  intent.grid.scaleY = 1.0;
  intent.grid.minX = 0.0;
  intent.grid.minY = 0.0;
  intent.grid.maxX = 32.0;
  intent.grid.maxY = 32.0;

  const FabricPlan plan = planFabric( intent );
  CHECK( plan.cost().catalogMatches == 3 );
  CHECK( plan.selectedAssets().size() == 3 );
  // RED on master: the recompute saw matches == selected.size() and
  // reported "not truncated" although the catalog scan was capped.
  CHECK( plan.cost().catalogMatchesTruncated );

  // maxItems == sceneBudget is the second masked shape: every seen record
  // is selected, yet the catalog scan itself was capped.
  FabricIntent equalCap = intent;
  equalCap.query.maxItems = 5;
  const FabricPlan equalPlan = planFabric( equalCap );
  CHECK( equalPlan.cost().catalogMatches == 5 );
  CHECK( equalPlan.selectedAssets().size() == 5 );
  CHECK( equalPlan.cost().catalogMatchesTruncated );

  // Uncapped walk (maxItems raised to the 1000 default — 0 is refused by
  // validation), selector within budget: the honest "not truncated".
  FabricIntent openIntent = intent;
  openIntent.query.maxItems = 1000;
  openIntent.sceneBudget = 64;
  const FabricPlan openPlan = planFabric( openIntent );
  CHECK( openPlan.cost().catalogMatches == 20 );
  CHECK_FALSE( openPlan.cost().catalogMatchesTruncated );
}
