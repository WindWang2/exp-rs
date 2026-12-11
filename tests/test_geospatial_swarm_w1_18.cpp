/***************************************************************************
  tests/test_geospatial_swarm_w1_18.cpp — Cluster W1-18 regression cases.

  Covers the geospatial fabric's honesty fixes:

    * catalog: page size honors maxRecordsPerPage, missing roots refuse,
      skipped/unreadable walk entries reach CatalogPage::statsJson, the
      link-following walk honors localMaxDepth and marks walkTruncated at
      both the visited cap and the depth cap;
    * fabric intent parsing: present-but-wrong-shaped bounds/query.bbox/
      collections/ids/slice.extent/bandRoles refuse instead of degrading
      to "no filter";
    * chunk plans: spatial slices that miss the grid (right/below AND
      left/above) refuse, multidim slices reject zero/non-finite
      geotransform scales and out-of-int64 quotients;
    * virtual cube: window bounds cannot overflow int, cross-CRS assets
      refuse negotiation;
    * window execution: source traffic (not the output window) drives the
      budget verdict and report.bytesRead;
    * mirror: a corrupt manifest refuses to be overwritten, and a mirrored
      chunk's geotransform uses the clamped source-window origin.
 ***************************************************************************/

#include "geospatial/fabric/catalog_service.h"
#include "geospatial/fabric/chunk_plan.h"
#include "geospatial/fabric/mirror.h"
#include "geospatial/fabric/query_planner.h"
#include "geospatial/fabric/virtual_cube.h"
#include "geospatial/raster/raster_reader.h"
#include "geospatial/raster/raster_writer.h"

#include <catch2/catch_test_macros.hpp>

#include <json/json.h>

#include <array>
#include <climits>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace sicnu::geo;

namespace
{

std::string scratchDir( const char *name )
{
  std::string path = ( std::filesystem::temp_directory_path() / "sicnu_w1_18" /
                       ( std::string( "w1_18_" ) + name ) )
                       .string();
  std::filesystem::remove_all( path );
  std::filesystem::create_directories( path );
  return path;
}

void writeFile( const std::string &path, const std::string &content )
{
  std::ofstream out( path, std::ios::binary );
  out << content;
}

std::string itemJson( const std::string &id, const std::string &assetHref )
{
  Json::Value item;
  item["type"] = "Feature";
  item["stac_version"] = "1.0.0";
  item["id"] = id;
  item["collection"] = "scenes";
  item["bbox"] = Json::Value( Json::arrayValue );
  item["bbox"].append( 0.0 );
  item["bbox"].append( 0.0 );
  item["bbox"].append( 1.0 );
  item["bbox"].append( 1.0 );
  item["properties"]["datetime"] = "2024-01-01T00:00:00Z";
  Json::Value data;
  data["href"] = assetHref;
  data["type"] = "image/tiff";
  data["roles"] = Json::Value( Json::arrayValue );
  data["roles"].append( "data" );
  Json::Value assets;
  assets["data"] = data;
  item["assets"] = assets;
  return Json::writeString( Json::StreamWriterBuilder(), item );
}

VirtualCubeGrid explicitGrid( double minX, double minY, double maxX, double maxY )
{
  VirtualCubeGrid grid;
  grid.explicitGrid = true;
  grid.crs.valid = true;
  grid.crs.authid = "EPSG:4326";
  grid.scaleX = 1.0;
  grid.scaleY = 1.0;
  grid.minX = minX;
  grid.minY = minY;
  grid.maxX = maxX;
  grid.maxY = maxY;
  return grid;
}

AssetRecord cubeAsset( const std::string &id, const std::string &path, double minX,
                       double minY, double maxX, double maxY )
{
  AssetRecord record;
  record.id = id;
  record.path = path;
  record.datetimeUtc = "2024-01-01T00:00:00Z";
  record.hasBbox = true;
  record.minX = minX;
  record.minY = minY;
  record.maxX = maxX;
  record.maxY = maxY;
  return record;
}

void writeRaster( const std::string &path, int size, const std::string &authid,
                  const std::array<double, 6> &gt )
{
  RasterWriter writer = RasterWriter::create(
    path, size, size, { RasterBandSpec {} },
    { "GTiff", { "TILED=YES", "BLOCKXSIZE=16", "BLOCKYSIZE=16" }, true } );
  if ( !authid.empty() )
    writer.setCrs( Crs::fromAuthid( authid ) );
  writer.setGeotransform( gt );
  std::vector<double> raster( static_cast<std::size_t>( size ) * size );
  for ( std::size_t i = 0; i < raster.size(); ++i )
    raster[i] = double( i % 251 );
  writer.writeWindow( 1, { 0, 0, size, size }, raster.data() );
  writer.finalize();
}

/// Plan + scene for the mirror/execution cases (a 32×32 ramp).
struct PlanFixture
{
  std::string dir;
  std::string scene;
  std::string mirrorDir;
  std::vector<AssetRecord> records;

  explicit PlanFixture( const char *name, int assetCount = 1 )
    : dir( scratchDir( name ) ), scene( dir + "/s0.tif" ),
      mirrorDir( dir + "/mirror" )
  {
    writeRaster( scene, 32, "EPSG:4326", { 0.0, 1.0, 0.0, 32.0, 0.0, -1.0 } );
    for ( int i = 0; i < assetCount; ++i )
      records.push_back( cubeAsset( "s" + std::to_string( i ), scene, 0.0, 0.0, 32.0, 32.0 ) );
  }

  FabricPlan plan( double gridMinX, double gridMinY, double gridMaxX, double gridMaxY,
                   int windowW = 0, int windowH = 0,
                   std::uint64_t budget = 256ull * 1024 * 1024 ) const
  {
    FabricIntent intent;
    intent.records = records;
    intent.sceneBudget = static_cast<int>( records.size() );
    intent.grid = explicitGrid( gridMinX, gridMinY, gridMaxX, gridMaxY );
    intent.chunkShape = { 1, 16, 16, 1 };
    intent.executionBudgetBytes = budget;
    if ( windowW > 0 && windowH > 0 )
    {
      intent.hasWindow = true;
      intent.windowX = 0;
      intent.windowY = 0;
      intent.windowW = windowW;
      intent.windowH = windowH;
    }
    return planFabric( intent );
  }
};

} // namespace

TEST_CASE( "catalog pages honor maxRecordsPerPage and report walk health",
           "[io][fabric][w1_18]" )
{
  const std::string root = scratchDir( "page" );
  writeFile( root + "/aaa-stray.json", R"({"type":"Catalog","id":"stray"})" );
  writeFile( root + "/broken.json", "{ not json" );
  for ( int i = 0; i < 4; ++i )
    writeFile( root + "/item-" + std::to_string( i ) + ".json",
               itemJson( "item-" + std::to_string( i ), "p" + std::to_string( i ) + ".tif" ) );

  CatalogServiceOptions options;
  options.maxRecordsPerPage = 2;   // hard per-page memory ceiling
  options.localMaxFiles = 100;
  const CatalogService service = openCatalogService( root, options );
  CatalogQuery query;
  query.limit = 10;                // caller asks for more than the ceiling
  const CatalogPage page = service.searchPage( query, {} );

  CHECK( page.records.size() == 2 );
  CHECK( page.next.hasMore );
  // The stray parsed to no item; the broken file could not be read at all.
  CHECK( page.skippedFiles == 1 );
  CHECK( page.unreadableFiles == 1 );
  const Json::Value stats = page.statsJson();
  CHECK( stats["skippedFiles"].asUInt64() == 1 );
  CHECK( stats["unreadableFiles"].asUInt64() == 1 );
  CHECK_FALSE( stats["walkTruncated"].asBool() );
}

TEST_CASE( "catalog open refuses a missing local root", "[io][fabric][w1_18]" )
{
  REQUIRE_THROWS_AS( openCatalogService( "/definitely/not/here/w1_18" ), GeoError );
}

TEST_CASE( "link-following catalog walk honors localMaxDepth and reports truncation",
           "[io][fabric][w1_18]" )
{
  const std::string root = scratchDir( "depth" );
  std::filesystem::create_directories( root + "/d1/d2" );
  writeFile( root + "/catalog.json",
             R"({"type":"Catalog","id":"root","links":[{"rel":"child","href":"d1/catalog.json"}]})" );
  writeFile( root + "/d1/catalog.json",
             R"({"type":"Catalog","id":"d1","links":[{"rel":"child","href":"d2/catalog.json"}]})" );
  writeFile( root + "/d1/d2/catalog.json",
             R"({"type":"Catalog","id":"d2","links":[{"rel":"item","href":"item.json"}]})" );
  writeFile( root + "/d1/d2/item.json", itemJson( "deep", "a.tif" ) );

  CatalogServiceOptions options;
  options.localMaxDepth = 1;
  const CatalogService service = openCatalogService( root, options );
  const CatalogPage page = service.searchPage( {}, {} );

  CHECK( page.records.empty() );
  CHECK( page.walkTruncated );
  CHECK( page.truncatedByCap );
  CHECK( page.skippedFiles >= 1 );
}

TEST_CASE( "link-following catalog walk marks the visited cap as truncation",
           "[io][fabric][w1_18]" )
{
  const std::string root = scratchDir( "visited" );
  writeFile( root + "/catalog.json",
             R"({"type":"Catalog","id":"root","links":[
                 {"rel":"child","href":"a.json"},
                 {"rel":"child","href":"b.json"},
                 {"rel":"child","href":"c.json"}]})" );

  CatalogServiceOptions options;
  options.localMaxFiles = 1;   // the visited set exceeds it after the root
  const CatalogService service = openCatalogService( root, options );
  const CatalogPage page = service.searchPage( {}, {} );

  CHECK( page.records.empty() );
  CHECK( page.walkTruncated );
  CHECK( page.truncatedByCap );
}

TEST_CASE( "fabric intent refuses present-but-malformed filter shapes",
           "[io][fabric][w1_18]" )
{
  REQUIRE_THROWS_AS( fabricIntentFromJson( [ ] {
    Json::Value json;
    json["bounds"] = Json::Value( Json::arrayValue );
    json["bounds"].append( 1.0 );
    json["bounds"].append( 2.0 );
    json["bounds"].append( 3.0 );
    return json;
  }() ), GeoError );

  REQUIRE_THROWS_AS( fabricIntentFromJson( [ ] {
    Json::Value json;
    json["query"]["ids"] = "not-an-array";
    return json;
  }() ), GeoError );

  REQUIRE_THROWS_AS( fabricIntentFromJson( [ ] {
    Json::Value json;
    json["query"]["collections"] = 7;
    return json;
  }() ), GeoError );

  REQUIRE_THROWS_AS( fabricIntentFromJson( [ ] {
    Json::Value json;
    json["slice"]["extent"] = Json::Value( Json::arrayValue );
    json["slice"]["extent"].append( 1.0 );
    json["slice"]["extent"].append( 2.0 );
    json["slice"]["extent"].append( 3.0 );
    return json;
  }() ), GeoError );

  REQUIRE_THROWS_AS( fabricIntentFromJson( [ ] {
    Json::Value json;
    json["slice"]["bandRoles"] = "red";
    return json;
  }() ), GeoError );

  // Valid shapes still parse; the nested bbox replaces the top-level bounds
  // instead of concatenating into an 8-element bbox.
  FabricIntent valid = fabricIntentFromJson( [ ] {
    Json::Value json;
    json["catalog"] = "/tmp/w1_18_catalog";
    json["bounds"] = Json::Value( Json::arrayValue );
    for ( const double value : { 1.0, 2.0, 3.0, 4.0 } )
      json["bounds"].append( value );
    json["query"]["bbox"] = Json::Value( Json::arrayValue );
    for ( const double value : { 5.0, 6.0, 7.0, 8.0 } )
      json["query"]["bbox"].append( value );
    return json;
  }() );
  REQUIRE( valid.query.bbox.size() == 4 );
  CHECK( valid.query.bbox[0] == 5.0 );
  CHECK( valid.query.bbox[3] == 8.0 );
}

TEST_CASE( "EO chunk plans refuse spatial slices that miss the grid",
           "[io][fabric][w1_18]" )
{
  const std::string dir = scratchDir( "chunks" );
  const VirtualCube cube = VirtualCube::build(
    { cubeAsset( "a", dir + "/absent.tif", 0.0, 0.0, 8.0, 8.0 ) },
    explicitGrid( 0.0, 0.0, 8.0, 8.0 ), OverlapPolicy::FirstWins, {} );

  CubeChunkShape shape;
  shape.time = 1;
  shape.y = 4;
  shape.x = 4;
  shape.band = 1;

  CubeSlice beyond;
  beyond.hasSpatialSlice = true;
  beyond.minX = 100.0;
  beyond.minY = 100.0;
  beyond.maxX = 108.0;
  beyond.maxY = 108.0;
  REQUIRE_THROWS_AS( CubeChunkPlan::forVirtualCube( cube, shape, beyond ), GeoError );

  CubeSlice leftOfGrid;
  leftOfGrid.hasSpatialSlice = true;
  leftOfGrid.minX = -20.0;
  leftOfGrid.minY = 0.0;
  leftOfGrid.maxX = -10.0;
  leftOfGrid.maxY = 8.0;
  REQUIRE_THROWS_AS( CubeChunkPlan::forVirtualCube( cube, shape, leftOfGrid ), GeoError );

  CubeSlice huge;
  huge.hasSpatialSlice = true;
  huge.minX = -1.0e300;
  huge.minY = -1.0e300;
  huge.maxX = 1.0e300;
  huge.maxY = 1.0e300;
  REQUIRE_THROWS_AS( CubeChunkPlan::forVirtualCube( cube, shape, huge ), GeoError );

  CubeSlice inside;
  inside.hasSpatialSlice = true;
  inside.minX = 2.0;
  inside.minY = 2.0;
  inside.maxX = 6.0;
  inside.maxY = 6.0;
  CHECK_NOTHROW( CubeChunkPlan::forVirtualCube( cube, shape, inside ) );
}

TEST_CASE( "multidim chunk plans refuse degenerate geotransforms and huge slices",
           "[io][fabric][w1_18]" )
{
  MultidimCubeDescriptor descriptor;
  descriptor.path = "/absent.nc";
  descriptor.variable = "v";
  descriptor.dimensionNames = { "time", "y", "x" };
  for ( const std::string &name : descriptor.dimensionNames )
  {
    MultidimCubeAxis axis;
    axis.name = name;
    axis.size = 4;
    descriptor.axes.push_back( axis );
  }
  descriptor.hasGeoTransform = true;
  descriptor.geotransform = { 0.0, 0.0, 0.0, 0.0, 0.0, 1.0 };   // zero X scale

  CubeChunkShape shape;
  CubeSlice slice;
  slice.hasSpatialSlice = true;
  slice.minX = 0.0;
  slice.minY = 0.0;
  slice.maxX = 2.0;
  slice.maxY = 2.0;
  REQUIRE_THROWS_AS( CubeChunkPlan::forMultidimDescriptor( descriptor, shape, slice ), GeoError );

  descriptor.geotransform = { 0.0, 1.0, 0.0, 0.0, 0.0, -1.0 };
  CubeSlice huge;
  huge.hasSpatialSlice = true;
  huge.minX = -1.0e300;
  huge.minY = -1.0e300;
  huge.maxX = 1.0e300;
  huge.maxY = 1.0e300;
  REQUIRE_THROWS_AS( CubeChunkPlan::forMultidimDescriptor( descriptor, shape, huge ), GeoError );
}

TEST_CASE( "virtual cube window bounds cannot overflow int", "[io][fabric][w1_18]" )
{
  const std::string dir = scratchDir( "window" );
  const VirtualCube cube = VirtualCube::build(
    { cubeAsset( "a", dir + "/absent.tif", 0.0, 0.0, 8.0, 8.0 ) },
    explicitGrid( 0.0, 0.0, 8.0, 8.0 ), OverlapPolicy::FirstWins, {} );

  REQUIRE_THROWS_AS( cube.readWindow( INT_MAX, 0, 2, 2 ), GeoError );
  // xOff + width used to wrap negative and slip past the check.
  REQUIRE_THROWS_AS( cube.readWindow( INT_MAX - 1, 0, 2, 2 ), GeoError );
  REQUIRE_THROWS_AS( cube.readWindow( 0, INT_MAX - 1, 1, 2 ), GeoError );
}

TEST_CASE( "cross-CRS asset sets are refused instead of negotiated",
           "[io][fabric][w1_18]" )
{
  const std::string dir = scratchDir( "cross_crs" );
  const std::string a = dir + "/a.tif";
  const std::string b = dir + "/b.tif";
  writeRaster( a, 16, "EPSG:4326", { 0.0, 1.0, 0.0, 16.0, 0.0, -1.0 } );
  writeRaster( b, 16, "EPSG:3857", { 0.0, 1.0, 0.0, 16.0, 0.0, -1.0 } );

  // The probe must actually see the declared authids, otherwise this case
  // would be an empty exercise.
  CHECK( RasterReader::open( a ).metadata().crs.authid == "EPSG:4326" );
  CHECK( RasterReader::open( b ).metadata().crs.authid == "EPSG:3857" );

  std::vector<AssetRecord> assets = { cubeAsset( "a", a, 0.0, 0.0, 16.0, 16.0 ),
                                      cubeAsset( "b", b, 0.0, 0.0, 16.0, 16.0 ) };
  // Non-explicit grid: the build must negotiate, and the two declared CRS
  // values make resolution/union maths meaningless.
  REQUIRE_THROWS_AS( VirtualCube::build( assets, VirtualCubeGrid{}, OverlapPolicy::FirstWins, {} ),
                     GeoError );
}

TEST_CASE( "executeWindow prices and reports the source traffic",
           "[io][fabric][w1_18]" )
{
  PlanFixture fixture( "window_source" );
  const FabricPlan plan = fixture.plan( 0.0, 0.0, 32.0, 32.0, 8, 8 );
  FabricExecutionReport report;
  const VirtualCubeWindowResult result =
    executeWindow( plan, VirtualCubeReadOptions{}, report, {} );

  REQUIRE( result.width == 8 );
  REQUIRE( result.height == 8 );
  // One 8×8 double window from the single source asset.
  CHECK( result.sourceBytes == 8ull * 8 * sizeof( double ) );
  CHECK( report.bytesRead == result.sourceBytes );
}

TEST_CASE( "executeWindow refuses when origin reads exceed the declared budget",
           "[io][fabric][w1_18]" )
{
  PlanFixture fixture( "window_budget", /*assetCount=*/2 );
  // Output window = 8*8*8 = 512 bytes <= 600, two identical assets each
  // read the same 8×8 origin window => 1024 source bytes > budget.
  const FabricPlan plan = fixture.plan( 0.0, 0.0, 32.0, 32.0, 8, 8, /*budget=*/600 );
  FabricExecutionReport report;
  REQUIRE_THROWS_AS( executeWindow( plan, VirtualCubeReadOptions{}, report, {} ), GeoError );
}

TEST_CASE( "a corrupt mirror manifest refuses to be overwritten",
           "[io][fabric][w1_18]" )
{
  PlanFixture fixture( "mirror_corrupt" );
  const FabricPlan plan = fixture.plan( 0.0, 0.0, 32.0, 32.0 );
  std::filesystem::create_directories( fixture.mirrorDir );
  MirrorOptions options;
  options.mirrorDirectory = fixture.mirrorDir;

  writeFile( fixture.mirrorDir + "/manifest.json", "{ not json" );
  REQUIRE_THROWS_AS( mirrorChunks( plan, options ), GeoError );

  writeFile( fixture.mirrorDir + "/manifest.json", "[]" );
  REQUIRE_THROWS_AS( mirrorChunks( plan, options ), GeoError );
}

TEST_CASE( "a mirrored chunk is georeferenced at its source-window origin",
           "[io][fabric][w1_18]" )
{
  PlanFixture fixture( "mirror_geotransform" );
  // Grid offset inside the 32×32 asset: the chunk's source window begins
  // at pixel (8,8), so its geotransform origin must be (8,24), not (8,24)
  // from the requested extent corner by coincidence — verify the actual
  // source-window maths through the asset's own gt.
  const FabricPlan plan = fixture.plan( 8.0, 8.0, 24.0, 24.0 );
  MirrorOptions options;
  options.mirrorDirectory = fixture.mirrorDir;
  const MirrorReport report = mirrorChunks( plan, options );
  REQUIRE( report.mirrored == 1 );

  std::string chunkPath;
  for ( const auto &entry : std::filesystem::directory_iterator( fixture.mirrorDir + "/chunks" ) )
  {
    if ( entry.path().extension() == ".tif" )
    {
      chunkPath = entry.path().string();
      break;
    }
  }
  REQUIRE_FALSE( chunkPath.empty() );

  const RasterReader reader = RasterReader::open( chunkPath );
  REQUIRE( reader.metadata().hasGeotransform );
  const std::array<double, 6> &gt = reader.metadata().geotransform;
  CHECK( gt[0] == 8.0 );    // gt[0] + xOff * gt[1] = 0 + 8*1
  CHECK( gt[3] == 24.0 );   // gt[3] + yOff * gt[5] = 32 + 8*(-1)
  CHECK( gt[1] == 1.0 );
  CHECK( gt[5] == -1.0 );
  CHECK( reader.metadata().width == 16 );
  CHECK( reader.metadata().height == 16 );
}
