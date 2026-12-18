/***************************************************************************
  tests/test_geospatial_swarm_w4_31.cpp — issue-sweep regressions for the
  Qt-free geospatial catalog/fabric units covered by cluster W4-31.
 ***************************************************************************/

#include "geospatial/catalog/asset_query.h"
#include "geospatial/cog/cog_validator.h"
#include "geospatial/crs/crs_policy.h"
#include "geospatial/crs/grid_descriptor.h"
#include "geospatial/doctor/data_doctor.h"
#include "geospatial/doctor/env_doctor.h"
#include "geospatial/gdal_guard.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#include <gdal.h>

#include <filesystem>
#include <fstream>
#include <string>
#include <utility>
#include <vector>

using namespace sicnu::geo;

namespace
{

std::string scratchDir( const std::string &name )
{
  const std::filesystem::path dir = std::filesystem::temp_directory_path()
                                    / "sicnu_geospatial_swarm_w4_31" / name;
  std::error_code ec;
  std::filesystem::remove_all( dir, ec );
  std::filesystem::create_directories( dir );
  return dir.string();
}

} // namespace

TEST_CASE( "asset query: summary latest uses the interval end [F-S-geospatial-02-05]",
           "[geospatial][w4-31]" )
{
  AssetRecord record;
  record.id = "interval";
  record.startUtc = "2026-01-01T00:00:00Z";
  record.endUtc = "2026-01-31T00:00:00Z";

  const AssetQuerySummary summary = summarizeAssets( { record }, AssetQuery{} );
  CHECK( summary.earliestUtc == "2026-01-01T00:00:00Z" );
  CHECK( summary.latestUtc == "2026-01-31T00:00:00Z" );
  CHECK( summary.withoutDatetime == 0 );
}

TEST_CASE( "asset query: malformed bbox metadata is rejected [F-S-geospatial-02-06]",
           "[geospatial][w4-31]" )
{
  AssetRecord record;
  record.id = "boxed";
  record.hasBbox = true;
  record.minX = 10.0;
  record.minY = 20.0;
  record.maxX = 11.0;
  record.maxY = 21.0;
  const Json::Value valid = record.toJson();

  Json::Value missing = valid;
  missing.removeMember( "bbox" );
  CHECK_THROWS_AS( AssetRecord::fromJson( missing ), GeoError );

  Json::Value malformed = valid;
  Json::Value bbox( Json::arrayValue );
  bbox.append( "west" );
  bbox.append( 20.0 );
  bbox.append( 11.0 );
  bbox.append( 21.0 );
  malformed["bbox"] = bbox;
  CHECK_THROWS_AS( AssetRecord::fromJson( malformed ), GeoError );
}

TEST_CASE( "asset query: unparseable interval dates do not match temporal filters [F-S-geospatial-02-07]",
           "[geospatial][w4-31]" )
{
  AssetRecord record;
  record.id = "bad-interval";
  record.startUtc = "not-a-time";
  record.endUtc = "2026-02-01T00:00:00Z";

  AssetQuery query;
  query.temporalEndUtc = "2026-01-15T00:00:00Z";
  CHECK( queryAssets( { record }, query ).totalMatches == 0 );

  AssetRecord valid = record;
  valid.startUtc = "2026-01-01T00:00:00Z";
  CHECK( queryAssets( { valid }, query ).totalMatches == 1 );
}

TEST_CASE( "asset query: count-off hard cap stops at the first excess match [R1-geospatial-P3-01]",
           "[geospatial][w4-31]" )
{
  const std::vector<AssetRecord> records( 50 );
  AssetQueryOptions options;
  options.limit = 1;
  options.hardCap = 3;
  options.countMatches = false;

  try
  {
    (void)queryAssets( records, AssetQuery{}, options );
    FAIL( "the hard cap must reject the over-cap result" );
  }
  catch ( const GeoError &error )
  {
    REQUIRE( error.code() == ErrorCode::ResourceExhausted );
    CHECK( error.details()["matches_at_least"].asUInt64() == 4 );
  }
}

TEST_CASE( "cog validator: overview coverage uses the smallest level [R1-geospatial-P3-02]",
           "[geospatial][w4-31]" )
{
  const std::string dir = scratchDir( "cog_overview_order" );
  const std::string path = dir + "/ordered.tif";
  ensureGdalRegistered();
  GDALDriverH driver = GDALGetDriverByName( "GTiff" );
  REQUIRE( driver != nullptr );
  const char *options[] = { "TILED=YES", "BLOCKXSIZE=256", "BLOCKYSIZE=256",
                            "COMPRESS=LZW", nullptr };
  GDALDatasetH dataset = GDALCreate( driver, path.c_str(), 2048, 2048, 1, GDT_Byte,
                                     const_cast<char **>( options ) );
  REQUIRE( dataset != nullptr );
  const int factors[] = { 8, 2 }; // small level first, larger level last
  REQUIRE( GDALBuildOverviews( dataset, "NEAREST", 2, factors, 0, nullptr,
                               nullptr, nullptr ) == CE_None );
  REQUIRE( GDALClose( dataset ) == CE_None );

  const CogValidationReport report = validateCog( path );
  bool overviewsPass = false;
  for ( const Json::Value &check : report.checks )
  {
    if ( check["check"].asString() == "overviews" )
      overviewsPass = check["verdict"].asString() == "pass";
  }
  CHECK( overviewsPass );
}

TEST_CASE( "cog validator: overview coverage requires both axes down to one tile",
           "[geospatial][w4-31][cog]" )
{
  ensureGdalRegistered();
  GDALDriverH driver = GDALGetDriverByName( "GTiff" );
  REQUIRE( driver != nullptr );
  const char *options[] = { "TILED=YES", "BLOCKXSIZE=256", "BLOCKYSIZE=256",
                            "COMPRESS=LZW", nullptr };

  const auto overviewCheck = []( const std::string &path ) {
    const CogValidationReport report = validateCog( path );
    for ( const Json::Value &check : report.checks )
    {
      if ( check["check"].asString() == "overviews" )
        return check;
    }
    return Json::Value();
  };
  const auto powerOfTwoBlock = []( int value ) {
    return value >= 128 && ( value & ( value - 1 ) ) == 0;
  };

  // 8192x512 with factor 2 is an overview of 4096x256: one axis is still
  // far above one tile. The old OR (smallestX <= 512 || smallestY <= 512)
  // treated the short axis as coverage.
  {
    const std::string dir = scratchDir( "cog_overview_one_axis" );
    const std::string path = dir + "/wide.tif";
    GDALDatasetH dataset = GDALCreate( driver, path.c_str(), 8192, 512, 1, GDT_Byte,
                                       const_cast<char **>( options ) );
    REQUIRE( dataset != nullptr );
    const int factors[] = { 2 };
    REQUIRE( GDALBuildOverviews( dataset, "NEAREST", 1, factors, 0, nullptr,
                                 nullptr, nullptr ) == CE_None );
    GDALRasterBandH band = GDALGetRasterBand( dataset, 1 );
    REQUIRE( GDALGetOverviewCount( band ) == 1 );
    GDALRasterBandH overview = GDALGetOverview( band, 0 );
    REQUIRE( overview != nullptr );
    REQUIRE( GDALGetRasterBandXSize( overview ) == 4096 );
    REQUIRE( GDALGetRasterBandYSize( overview ) == 256 );
    int blockX = 0;
    int blockY = 0;
    GDALGetBlockSize( overview, &blockX, &blockY );
    REQUIRE( powerOfTwoBlock( blockX ) );
    REQUIRE( powerOfTwoBlock( blockY ) );
    REQUIRE( GDALClose( dataset ) == CE_None );

    const Json::Value check = overviewCheck( path );
    REQUIRE( check.isObject() );
    CHECK( check["verdict"].asString() == "fail" );
    CHECK( check["detail"].asString().find( "levels down to one tile" ) == std::string::npos );
  }

  // 1024x1024 with factor 4 is a 256x256 overview: both axes are within one
  // tile, so that part of the check passes. Tiling and compression stay on
  // the same creation options as the other overview fixture.
  {
    const std::string dir = scratchDir( "cog_overview_both_axes" );
    const std::string path = dir + "/square.tif";
    GDALDatasetH dataset = GDALCreate( driver, path.c_str(), 1024, 1024, 1, GDT_Byte,
                                       const_cast<char **>( options ) );
    REQUIRE( dataset != nullptr );
    const int factors[] = { 4 };
    REQUIRE( GDALBuildOverviews( dataset, "NEAREST", 1, factors, 0, nullptr,
                                 nullptr, nullptr ) == CE_None );
    GDALRasterBandH band = GDALGetRasterBand( dataset, 1 );
    REQUIRE( GDALGetOverviewCount( band ) == 1 );
    GDALRasterBandH overview = GDALGetOverview( band, 0 );
    REQUIRE( overview != nullptr );
    REQUIRE( GDALGetRasterBandXSize( overview ) == 256 );
    REQUIRE( GDALGetRasterBandYSize( overview ) == 256 );
    int blockX = 0;
    int blockY = 0;
    GDALGetBlockSize( overview, &blockX, &blockY );
    REQUIRE( powerOfTwoBlock( blockX ) );
    REQUIRE( powerOfTwoBlock( blockY ) );
    REQUIRE( GDALClose( dataset ) == CE_None );

    const Json::Value check = overviewCheck( path );
    REQUIRE( check.isObject() );
    CHECK( check["verdict"].asString() == "pass" );
    CHECK( check["detail"].asString().find( "levels down to one tile" ) != std::string::npos );
  }
}

TEST_CASE( "crs transform: moves preserve geographic bounds handling [F-S-geospatial-02-10]",
           "[geospatial][w4-31]" )
{
  const Crs utm1 = Crs::fromAuthid( "EPSG:32601" );
  const Crs wgs84 = Crs::fromAuthid( "EPSG:4326" );
  CrsBoundingBox box;
  box.minX = -60000.0;
  box.maxX = 1060000.0;
  box.minY = 3000000.0;
  box.maxY = 4000000.0;

  CrsTransform original = CrsTransform::create( utm1, wgs84 );
  CrsTransform moved( std::move( original ) );
  CHECK( moved.forwardBounds( box, 32 ).crossesAntimeridian );

  CrsTransform assigned;
  assigned = CrsTransform::create( utm1, wgs84 );
  CHECK( assigned.forwardBounds( box, 32 ).crossesAntimeridian );
}

TEST_CASE( "crs transform: ballpark fallback is surfaced in diagnostics [F-S-geospatial-02-11]",
           "[geospatial][w4-31]" )
{
  const auto customGeographic = []( const char *name, double semiMajor, double inverseFlattening ) {
    return Crs::fromWkt( std::string( "GEOGCRS[\"" ) + name + "\","
                         "DATUM[\"" + name + " datum\",ELLIPSOID[\"" + name + " ellipsoid\"," +
                         std::to_string( semiMajor ) + "," + std::to_string( inverseFlattening ) +
                         ",LENGTHUNIT[\"metre\",1]]],"
                         "PRIMEM[\"Greenwich\",0,ANGLEUNIT[\"degree\",0.0174532925199433]],"
                         "CS[ellipsoidal,2],AXIS[\"longitude\",east,ORDER[1],ANGLEUNIT[\"degree\",0.0174532925199433]],"
                         "AXIS[\"latitude\",north,ORDER[2],ANGLEUNIT[\"degree\",0.0174532925199433]]]" );
  };
  const Crs first = customGeographic( "SweepA", 6378137.0, 298.257222101 );
  const Crs second = customGeographic( "SweepB", 6378206.4, 294.9786982 );
  const CrsTransform ballpark = CrsTransform::create( first, second );
  CHECK( ballpark.diagnostics().ballpark );

  const CrsTransform exact = CrsTransform::create( Crs::fromAuthid( "EPSG:4326" ),
                                                   Crs::fromAuthid( "EPSG:3857" ) );
  CHECK_FALSE( exact.diagnostics().ballpark );
}

TEST_CASE( "crs authid: malformed EPSG spellings are case-insensitively refused [F-S-geospatial-02-12]",
           "[geospatial][w4-31]" )
{
  CHECK_THROWS_AS( Crs::fromAuthid( "epsg:3857-" ), GeoError );
  CHECK_THROWS_AS( Crs::fromAuthid( "EPSGA:4326x" ), GeoError );
  CHECK( Crs::fromAuthid( "epsg:3857" ).authid() == "EPSG:3857" );
  CHECK( Crs::fromAuthid( "epsga:4326" ).isValid() );
}

TEST_CASE( "grid descriptor: tiny pixel scales use relative tolerances [F-S-geospatial-02-13]",
           "[geospatial][w4-31]" )
{
  GridDescriptor grid;
  grid.kind = GridKind::NorthUp;
  grid.width = 8;
  grid.height = 8;
  grid.geotransform = { 0.0, 5e-7, 0.0, 0.0, 0.0, -5e-7 };

  const CrsPoint world = grid.pixelToWorld( 2.0, 3.0 );
  const CrsPoint pixel = grid.worldToPixel( world );
  CHECK( pixel.x == Catch::Approx( 2.0 ).margin( 1e-8 ) );
  CHECK( pixel.y == Catch::Approx( 3.0 ).margin( 1e-8 ) );

  GridDescriptor changed = grid;
  changed.geotransform[5] -= 1e-12;
  CHECK_FALSE( changed.matchesReference( grid, 1e-6 ).matches );
  CHECK( grid.matchesReference( grid, 1e-6 ).matches );
}

TEST_CASE( "doctor: remote paths do not get local existence errors [F-S-geospatial-02-14]",
           "[geospatial][w4-31]" )
{
  const DoctorReport report = runDoctor( "/vsicurl/" );
  bool existenceError = false;
  bool existenceInfo = false;
  for ( const Json::Value &finding : report.findings )
  {
    if ( finding["check"].asString() != "existence" )
      continue;
    existenceError = existenceError || finding["severity"].asString() == "error";
    existenceInfo = existenceInfo || finding["severity"].asString() == "info";
  }
  CHECK_FALSE( existenceError );
  CHECK( existenceInfo );
}

TEST_CASE( "env doctor: CMakeLists alone is not a runtime data payload [F-S-geospatial-03-11]",
           "[geospatial][w4-31]" )
{
  const std::string dir = scratchDir( "env_marker_only" );
  { std::ofstream out( dir + "/CMakeLists.txt" ); out << "# marker only\n"; }
  envcheck::EnvCheckOptions options;
  options.applicationDir = dir;
  options.currentDir = dir;
  const envcheck::EnvDoctorReport report = envcheck::runEnvironmentDoctor( options );
  bool runtimeOk = false;
  bool runtimeWarning = false;
  for ( const Json::Value &check : report.checks )
  {
    if ( check["check"].asString() != "runtime.data.dir" )
      continue;
    runtimeOk = runtimeOk || check["severity"].asString() == "ok";
    runtimeWarning = runtimeWarning || check["severity"].asString() == "warning";
  }
  CHECK_FALSE( runtimeOk );
  CHECK( runtimeWarning );
}
