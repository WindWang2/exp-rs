// test_agent_swarm_p2_spatial_tools.cpp — regression cases for the agent
// spatial-tools P2 findings (issue #2163, goal-01 R2):
//   F-S-agent-spatial-tools-02-01 — spatial:sample_pixels lon/lat mode
//                     negates OGRErr: transformTo() returns OGRERR_NONE (0)
//                     on success, `!0` is true, so every successfully
//                     transformed point reports "coordinate transform failed".
//   F-S-agent-spatial-tools-02-02 — spatial:compare_rasters declares rasters
//                     incomparable on size mismatch only: two same-size
//                     rasters in different CRSs are pixel-compared anyway and
//                     can return identical/different.
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <json/json.h>

#include "agent/spatial_tools/sample_tools.h"
#include "agent/spatial_tools/spatial_tool.h"

#include <gdal.h>
#include <gdal_priv.h>
#include <ogr_spatialref.h>
#include <cpl_conv.h>

#include <QTemporaryDir>

namespace
{

void ensureGdalDrivers()
{
    static const bool kRegistered = [] {
        GDALAllRegister();
        OGRRegisterAll();
        return true;
    }();
    ( void )kRegistered;
}

/// 64x64 Float32 GeoTIFF in UTM 50N, constant value, real geotransform.
std::string createProjectedRaster( const QString &path, float value, const char *wkt )
{
    ensureGdalDrivers();
    GDALDriver *driver = GetGDALDriverManager()->GetDriverByName( "GTiff" );
    REQUIRE( driver != nullptr );
    GDALDataset *ds = driver->Create( path.toUtf8().constData(), 64, 64, 1, GDT_Float32, nullptr );
    REQUIRE( ds != nullptr );

    double geoTransform[6] = { 500000.0, 10.0, 0.0, 5000000.0, 0.0, -10.0 };
    ds->SetGeoTransform( geoTransform );
    if ( wkt )
        ds->SetProjection( wkt );

    float row[64];
    for ( int y = 0; y < 64; ++y )
    {
        for ( int x = 0; x < 64; ++x )
            row[x] = value;
        ds->GetRasterBand( 1 )->RasterIO( GF_Write, 0, y, 64, 1, row, 64, 1, GDT_Float32, 0, 0 );
    }
    GDALClose( ds );
    return path.toStdString();
}

Json::Value samplePixelsInput( const std::string &path )
{
    // Center of the fixture raster in its own CRS (pixel 32,32):
    // x = 500000 + 32*10 + 5 = 500325, y = 5000000 - 32*10 - 5 = 4999675.
    Json::Value input( Json::objectValue );
    input["path"] = path;
    Json::Value points( Json::arrayValue );
    Json::Value pt( Json::objectValue );
    pt["x"] = 500325.0;
    pt["y"] = 4999675.0;
    points.append( pt );
    input["points"] = points;
    return input;
}

} // namespace

TEST_CASE( "F-S-agent-spatial-tools-02-01: lon/lat sampling succeeds when the transform succeeds",
           "[agent][swarm_p2][spatial_tools]" )
{
    sicnu::agent::spatial_tools::SpatialToolRegistry::instance().registerBuiltinTools();
    auto tool = sicnu::agent::spatial_tools::SpatialToolRegistry::instance().find(
        "spatial:sample_pixels" );
    REQUIRE( tool.has_value() );

    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    OGRSpatialReference utm;
    REQUIRE( utm.importFromEPSG( 32650 ) == OGRERR_NONE );
    char *wkt = nullptr;
    utm.exportToWkt( &wkt );
    const std::string path = createProjectedRaster( dir.filePath( "utm.tif" ), 42.0f, wkt );
    CPLFree( wkt );

    // Raster center projected to EPSG:4326 by GDAL itself — the exact input
    // the tool must transform back into the raster CRS.
    double lon = 500325.0;
    double lat = 4999675.0;
    {
        OGRSpatialReference wgs84;
        REQUIRE( wgs84.importFromEPSG( 4326 ) == OGRERR_NONE );
        OGRCoordinateTransformation *toWgs =
            OGRCreateCoordinateTransformation( &utm, &wgs84 );
        REQUIRE( toWgs != nullptr );
        REQUIRE( toWgs->Transform( 1, &lon, &lat ) );
        delete toWgs;
    }

    Json::Value input = samplePixelsInput( path );
    input["crs"] = "EPSG:4326";
    Json::Value points( Json::arrayValue );
    Json::Value pt( Json::objectValue );
    pt["lon"] = lon;
    pt["lat"] = lat;
    points.append( pt );
    input["points"] = points;

    const auto result = ( *tool )->execute( input );
    INFO( "result = " << result.output.toStyledString() << " error=" << result.error );
    REQUIRE( result.success );

    // Master behavior (red): the successful transform is read as a failure —
    // the sample carries "coordinate transform failed". Fixed behavior: the
    // transformed coordinate resolves to the fixture's constant pixel value.
    REQUIRE( result.output["samples"].isArray() );
    REQUIRE( static_cast<int>( result.output["samples"].size() ) == 1 );
    const Json::Value &sample = result.output["samples"][0];
    CHECK( sample["error"].empty() );
    CHECK( sample["value"].asDouble() == Catch::Approx( 42.0 ).margin( 1e-6 ) );
}

TEST_CASE( "F-S-agent-spatial-tools-02-02: rasters in different CRSs are incomparable",
           "[agent][swarm_p2][spatial_tools]" )
{
    sicnu::agent::spatial_tools::SpatialToolRegistry::instance().registerBuiltinTools();
    auto tool = sicnu::agent::spatial_tools::SpatialToolRegistry::instance().find(
        "spatial:compare_rasters" );
    REQUIRE( tool.has_value() );

    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    OGRSpatialReference utm;
    REQUIRE( utm.importFromEPSG( 32650 ) == OGRERR_NONE );
    char *utmWkt = nullptr;
    utm.exportToWkt( &utmWkt );
    OGRSpatialReference wgs84;
    REQUIRE( wgs84.importFromEPSG( 4326 ) == OGRERR_NONE );
    char *wgsWkt = nullptr;
    wgs84.exportToWkt( &wgsWkt );

    // Same size, same pixel values, different CRS: a pixel-wise verdict is
    // meaningless without a resample into a common grid.
    const std::string pathA = createProjectedRaster( dir.filePath( "a.tif" ), 1.0f, utmWkt );
    const std::string pathB = createProjectedRaster( dir.filePath( "b.tif" ), 1.0f, wgsWkt );
    CPLFree( utmWkt );
    CPLFree( wgsWkt );

    Json::Value input( Json::objectValue );
    input["a"] = pathA;
    input["b"] = pathB;
    const auto result = ( *tool )->execute( input );
    INFO( "result = " << result.output.toStyledString() );
    REQUIRE( result.success );

    // Master behavior (red): only size gates comparability — the tool proceeds
    // and reports "identical" for rasters that do not even share a grid CRS.
    // Fixed behavior: verdict is "incomparable" with the CRS mismatch surfaced.
    CHECK( result.output["verdict"].asString() == "incomparable" );
    CHECK( result.output["grid"]["same_crs"].asBool() == false );
}

TEST_CASE( "F-S-agent-spatial-tools-02-02b: same-CRS rasters keep comparing normally",
           "[agent][swarm_p2][spatial_tools]" )
{
    sicnu::agent::spatial_tools::SpatialToolRegistry::instance().registerBuiltinTools();
    auto tool = sicnu::agent::spatial_tools::SpatialToolRegistry::instance().find(
        "spatial:compare_rasters" );
    REQUIRE( tool.has_value() );

    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    OGRSpatialReference utm;
    REQUIRE( utm.importFromEPSG( 32650 ) == OGRERR_NONE );
    char *utmWkt = nullptr;
    utm.exportToWkt( &utmWkt );
    const std::string pathA = createProjectedRaster( dir.filePath( "a.tif" ), 1.0f, utmWkt );
    const std::string pathB = createProjectedRaster( dir.filePath( "b.tif" ), 1.0f, utmWkt );
    CPLFree( utmWkt );

    Json::Value input( Json::objectValue );
    input["a"] = pathA;
    input["b"] = pathB;
    const auto result = ( *tool )->execute( input );
    REQUIRE( result.success );
    // The regression fix must not turn every comparison into "incomparable":
    // matching grids still compare and report identical values.
    CHECK( result.output["grid"]["same_crs"].asBool() == true );
    CHECK( result.output["verdict"].asString() == "identical" );
}

// AG-10-F02 (#2319/#2312): a failing spatial tool that attached partial
// output must not have it swallowed by the failure envelope — the JSON
// projection keeps the same "result" key the success branch uses.
TEST_CASE( "spatial tool failure envelope keeps the partial output [AG-10-F02]",
           "[agent][spatial-tools]" )
{
  sicnu::agent::spatial_tools::SpatialToolResult result =
    sicnu::agent::spatial_tools::SpatialToolResult::failure(
      "half the bands could not be read", "OUTPUT_INVALID", "artifact" );
  Json::Value partial( Json::objectValue );
  partial["bands_read"] = 3;
  partial["bands_failed"] = 2;
  result.output = partial;

  const Json::Value doc = result.toJson();
  REQUIRE( doc["success"].asBool() == false );
  REQUIRE( doc.isMember( "result" ) );
  CHECK( doc["result"]["bands_read"].asInt() == 3 );
  CHECK( doc["error"]["message"].asString() == "half the bands could not be read" );

  // A failure WITHOUT partial output stays exactly as before (additive wire).
  sicnu::agent::spatial_tools::SpatialToolResult bare =
    sicnu::agent::spatial_tools::SpatialToolResult::failure( "boom", "X", "y" );
  const Json::Value bareDoc = bare.toJson();
  CHECK_FALSE( bareDoc.isMember( "result" ) );
}
