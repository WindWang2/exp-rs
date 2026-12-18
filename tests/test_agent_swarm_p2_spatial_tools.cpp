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

/// 3x3 Float32 GeoTIFF in @p epsg. Pixel (1, 1) is @p mark and every other
/// pixel is 0. 1000 m north-up pixels, placed so (@p easting, @p northing)
/// is the center of pixel (1, 1) — half a kilometre of slack around that
/// known projected coordinate.
std::string createMarkedProjectedRaster( const QString &path, int epsg, double easting,
                                         double northing, float mark )
{
    ensureGdalDrivers();
    GDALDriver *driver = GetGDALDriverManager()->GetDriverByName( "GTiff" );
    REQUIRE( driver != nullptr );
    GDALDataset *ds = driver->Create( path.toUtf8().constData(), 3, 3, 1, GDT_Float32, nullptr );
    REQUIRE( ds != nullptr );

    const double pixel = 1000.0;
    double geoTransform[6] = { easting - 1.5 * pixel, pixel, 0.0,
                               northing + 1.5 * pixel, 0.0, -pixel };
    REQUIRE( ds->SetGeoTransform( geoTransform ) == CE_None );
    OGRSpatialReference srs;
    REQUIRE( srs.importFromEPSG( epsg ) == OGRERR_NONE );
    char *wkt = nullptr;
    REQUIRE( srs.exportToWkt( &wkt ) == OGRERR_NONE );
    ds->SetProjection( wkt );
    CPLFree( wkt );

    std::vector<float> zeros( 3, 0.0f );
    GDALRasterBand *band = ds->GetRasterBand( 1 );
    for ( int y = 0; y < 3; ++y )
        band->RasterIO( GF_Write, 0, y, 3, 1, zeros.data(), 3, 1, GDT_Float32, 0, 0 );
    band->RasterIO( GF_Write, 1, 1, 1, 1, &mark, 1, 1, GDT_Float32, 0, 0 );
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

    // Raster center projected to EPSG:4326 in traditional GIS order
    // (lon, lat). Leaving the strategy unset follows GDAL 3 authority order
    // (lat, lon); that swapped pair used to cancel the same swap in the tool
    // (#2733). Do not swap these expected values to match that bug.
    double lon = 500325.0;
    double lat = 4999675.0;
    {
        OGRSpatialReference wgs84;
        REQUIRE( wgs84.importFromEPSG( 4326 ) == OGRERR_NONE );
        utm.SetAxisMappingStrategy( OAMS_TRADITIONAL_GIS_ORDER );
        wgs84.SetAxisMappingStrategy( OAMS_TRADITIONAL_GIS_ORDER );
        OGRCoordinateTransformation *toWgs =
            OGRCreateCoordinateTransformation( &utm, &wgs84 );
        REQUIRE( toWgs != nullptr );
        REQUIRE( toWgs->Transform( 1, &lon, &lat ) );
        delete toWgs;
    }
    // Known projected coordinate (500325 E, 4999675 N) in EPSG:32650 is
    // 117.004 E, 45.151 N. |lon| > 90, so a latitude-first read cannot
    // transform it. Pixel (32, 32) is that same projected point.
    CHECK( lon == Catch::Approx( 117.004134 ).margin( 0.01 ) );
    CHECK( lat == Catch::Approx( 45.150552 ).margin( 0.01 ) );
    CHECK( lon > 90.0 );
    CHECK( lat > 0.0 );
    CHECK( lat < 90.0 );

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
    CHECK( sample["pixel"]["x"].asInt() == 32 );
    CHECK( sample["pixel"]["y"].asInt() == 32 );
}

TEST_CASE( "spatial:sample_pixels reads EPSG:4326 as lon/lat (#2733)",
           "[agent][swarm_p2][spatial_tools]" )
{
    sicnu::agent::spatial_tools::SpatialToolRegistry::instance().registerBuiltinTools();
    auto tool = sicnu::agent::spatial_tools::SpatialToolRegistry::instance().find(
        "spatial:sample_pixels" );
    REQUIRE( tool.has_value() );

    QTemporaryDir dir;
    REQUIRE( dir.isValid() );

    auto sampleAt = [&]( const std::string &path, double lon, double lat ) {
        Json::Value input( Json::objectValue );
        input["path"] = path;
        input["crs"] = "EPSG:4326";
        Json::Value points( Json::arrayValue );
        Json::Value pt( Json::objectValue );
        pt["lon"] = lon;
        pt["lat"] = lat;
        points.append( pt );
        input["points"] = points;
        return ( *tool )->execute( input );
    };

    // Beijing {lon:116.4, lat:39.9} → EPSG:32650 (448709.38 E, 4416830.56 N).
    // |lon| > 90 must transform. Authority order reads 116.4 as a latitude
    // and the transform fails. The swapped pair must not hit this pixel.
    const std::string beijing = createMarkedProjectedRaster(
        dir.filePath( "beijing.tif" ), 32650, 448709.3801924679, 4416830.562310584, 42.0f );
    const auto beijingHit = sampleAt( beijing, 116.4, 39.9 );
    INFO( "beijing = " << beijingHit.output.toStyledString() << " error=" << beijingHit.error );
    REQUIRE( beijingHit.success );
    REQUIRE( beijingHit.output["samples"].isArray() );
    REQUIRE( static_cast<int>( beijingHit.output["samples"].size() ) == 1 );
    const Json::Value &beijingSample = beijingHit.output["samples"][0];
    CHECK( beijingSample["error"].empty() );
    CHECK( beijingSample["value"].asDouble() == Catch::Approx( 42.0 ).margin( 1e-6 ) );
    CHECK( beijingSample["pixel"]["x"].asInt() == 1 );
    CHECK( beijingSample["pixel"]["y"].asInt() == 1 );

    const auto beijingSwapped = sampleAt( beijing, 39.9, 116.4 );
    REQUIRE( beijingSwapped.success );
    const Json::Value &beijingSwappedSample = beijingSwapped.output["samples"][0];
    CHECK( beijingSwappedSample["error"].asString() == "coordinate transform failed" );
    CHECK( beijingSwappedSample["status"].asString() != "ok" );

    // Paris {lon:2.35, lat:48.86} → EPSG:32631 (452324.39 E, 5412096.50 N).
    // Both numbers are valid latitudes, so a lat/lon swap still transforms —
    // it just lands somewhere else. The swapped pair must miss this pixel.
    const std::string paris = createMarkedProjectedRaster(
        dir.filePath( "paris.tif" ), 32631, 452324.3882197747, 5412096.502914137, 7.0f );
    const auto parisHit = sampleAt( paris, 2.35, 48.86 );
    INFO( "paris = " << parisHit.output.toStyledString() << " error=" << parisHit.error );
    REQUIRE( parisHit.success );
    const Json::Value &parisSample = parisHit.output["samples"][0];
    CHECK( parisSample["error"].empty() );
    CHECK( parisSample["value"].asDouble() == Catch::Approx( 7.0 ).margin( 1e-6 ) );
    CHECK( parisSample["pixel"]["x"].asInt() == 1 );
    CHECK( parisSample["pixel"]["y"].asInt() == 1 );

    const auto parisSwapped = sampleAt( paris, 48.86, 2.35 );
    REQUIRE( parisSwapped.success );
    const Json::Value &parisSwappedSample = parisSwapped.output["samples"][0];
    CHECK( parisSwappedSample["status"].asString() == "out_of_bounds" );
    CHECK( parisSwappedSample["value"].empty() );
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
