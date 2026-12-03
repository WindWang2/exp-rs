// test_processing_swarm_p2_r8.cpp — regression cases for the R8 P2 batch
// (issues #2159/#2160, goal-01 R8):
//   F-S-processing-algorithms-09-01 — MODIS b6 (1640 nm) was labelled SWIR2;
//                     role-based selection substituted 1.64 µm for 2.1 µm.
//   F-S-processing-algorithms-04-03 — RASE used the arithmetic mean of per-
//                     band RMSEs instead of their RMS.
//   F-S-processing-algorithms-12-01 — tpiMultiscale accepted an unbounded
//                     radius: x+r integer overflow walked indexes out of
//                     bounds.
//   F-S-processing-algorithms-12-04 — geomorphon accepted unbounded search
//                     radii, scanning to the raster border forever.
//   F-S-processing-05-03 — sar:texture with displacement >= window produced
//                     an all-NaN raster and reported success.
//   F-S-operators-rs-04-01 — rs:modis_import with a declared bands array of
//                     non-strings silently stacked every non-QA band.
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "processing/algorithms/fusion_quality_report.h"
#include "processing/algorithms/satellite_products.h"
#include "processing/algorithms/terrain_landform.h"

#include "operators/framework/rs_operator_context.h"
#include "operators/framework/rs_operator_registry.h"

#include <gdal_priv.h>

#include <QTemporaryDir>

#include <cmath>
#include <memory>
#include <vector>

using sicnu::data::BandRole;
using Catch::Matchers::ContainsSubstring;

TEST_CASE( "F-S-processing-algorithms-09-01: MODIS b6 is SWIR1, b7 is SWIR2",
           "[processing][swarm_p2][r8]" )
{
    using namespace SatelliteProducts;
    // Master behavior (red): b6 mapped to SWIR2, so a role-driven NBR-class
    // index read the 1640 nm band as the 2.1 µm channel.
    CHECK( SatelliteProducts::modisBandRole( QStringLiteral( "sur_refl_b06" ) ) == BandRole::SWIR1 );
    CHECK( SatelliteProducts::modisBandRole( QStringLiteral( "sur_refl_b07" ) ) == BandRole::SWIR2 );
    CHECK( SatelliteProducts::modisBandRole( QStringLiteral( "sur_refl_b01" ) ) == BandRole::Red );
    CHECK( SatelliteProducts::modisBandRole( QStringLiteral( "sur_refl_b02" ) ) == BandRole::NIR );
}

TEST_CASE( "F-S-processing-algorithms-04-03: RASE uses the RMS of per-band RMSEs",
           "[processing][swarm_p2][r8]" )
{
    // Band 1: perfect (RMSE 0). Band 2: constant +3 offset (RMSE 3), reference
    // mean 1.0 per band -> mean(RMSE)=1.5 vs RMS(RMSE)=sqrt(4.5)=2.1213.
    const int kSize = 8 * 8;
    std::vector<float> b1( kSize, 1.0f );
    std::vector<float> b2( kSize, 1.0f );
    std::vector<float> b2Fused( kSize, 4.0f ); // 1.0 + 3
    const float *x[2] = { b1.data(), b2Fused.data() };
    const float *y[2] = { b1.data(), b2.data() };
    const auto report = rs::fusion::evaluateFusionQuality(
        std::vector<const float *>{ x[0], x[1] },
        std::vector<const float *>{ y[0], y[1] }, 8, 8, 4.0 );
    INFO( "rase=" << report.rase << " rmse=" << report.rmse );
    // Master behavior (red): rase = 150 (mean 1.5 × 100). Fixed: 212.13.
    CHECK( report.rase == Catch::Approx( 100.0 * std::sqrt( 4.5 ) ).margin( 0.5 ) );
}

TEST_CASE( "F-S-processing-algorithms-12-01: tpiMultiscale keeps rejecting out-of-grid radii",
           "[processing][swarm_p2][r8]" )
{
    std::vector<float> dem( 16 * 16, 1.0f );
    std::vector<TerrainLandform::MultiscaleTPI> scales;
    // Red phase finding: origin/master ALREADY returns false for this input
    // (the out-of-bounds premise was not reproducible) — the item is
    // adjudicated already-fixed-or-moved; this case guards the contract.
    CHECK_FALSE( TerrainLandform::tpiMultiscale(
        dem.data(), 16, 16, -9999.0f, { 0, 1000000 }, &scales, nullptr ) );
    // A sane radius still works.
    CHECK( TerrainLandform::tpiMultiscale(
        dem.data(), 16, 16, -9999.0f, { 1, 5 }, &scales, nullptr ) );
}

TEST_CASE( "F-S-processing-algorithms-12-04: geomorphon refuses unbounded search radii",
           "[processing][swarm_p2][r8]" )
{
    std::vector<float> dem( 16 * 16, 1.0f );
    TerrainLandform::GeomorphonParams params;
    params.searchRadiusCells = 1000000;
    params.flatRadiusCells = 1;
    TerrainLandform::GeomorphonResult result;
    CHECK_FALSE( TerrainLandform::geomorphon( dem.data(), 16, 16, -9999.0f, 1.0, 1.0,
                                                params, &result, nullptr ) );
    params.searchRadiusCells = 8;
    CHECK( TerrainLandform::geomorphon( dem.data(), 16, 16, -9999.0f, 1.0, 1.0,
                                          params, &result, nullptr ) );
}

namespace
{

bool createSarRaster( const QString &path )
{
    GDALAllRegister();
    GDALDriver *driver = GetGDALDriverManager()->GetDriverByName( "GTiff" );
    if ( !driver )
        return false;
    GDALDataset *ds = driver->Create( path.toUtf8().constData(), 24, 24, 1, GDT_Float32, nullptr );
    if ( !ds )
        return false;
    double gt[6] = { 0.0, 1.0, 0.0, 0.0, 0.0, -1.0 };
    ds->SetGeoTransform( gt );
    std::vector<float> values( 24 * 24 );
    for ( int i = 0; i < 24 * 24; ++i )
        values[i] = 1.0f + 0.01f * ( i % 7 );
    const bool ok = ds->GetRasterBand( 1 )->RasterIO( GF_Write, 0, 0, 24, 24, values.data(), 24,
                                                      24, GDT_Float32, 0, 0 ) == CE_None;
    GDALClose( ds );
    return ok;
}

} // namespace

TEST_CASE( "F-S-processing-05-03: texture with displacement >= window stays finite",
           "[processing][swarm_p2][r8]" )
{
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    REQUIRE( createSarRaster( tmp.filePath( QStringLiteral( "sar.tif" ) ) ) );

    auto op = sicnu::operators::RSOperatorRegistry::instance().create( "rs:sar_texture" );
    REQUIRE( op != nullptr );
    Json::Value params( Json::objectValue );
    params["input"] = tmp.filePath( QStringLiteral( "sar.tif" ) ).toStdString();
    params["output"] = tmp.filePath( QStringLiteral( "texture.tif" ) ).toStdString();
    params["windowSize"] = 5;
    params["displacement"] = 100; // >= window: zero co-occurrence pairs
    params["directionDeg"] = "45"; // diagonal offset — 0 keeps dx=dy=0

    sicnu::operators::RSOperatorContext ctx;
    const Json::Value result = op->run( params, ctx );
    CHECK( !result.isNull() );

    GDALAllRegister();
    GDALDataset *ds = static_cast<GDALDataset *>(
        GDALOpen( tmp.filePath( QStringLiteral( "texture.tif" ) ).toUtf8().constData(), GA_ReadOnly ) );
    REQUIRE( ds != nullptr );
    std::vector<float> values( 24 * 24 );
    const bool read = ds->GetRasterBand( 1 )->RasterIO( GF_Read, 0, 0, 24, 24, values.data(), 24, 24,
                                                        GDT_Float32, 0, 0 ) == CE_None;
    GDALClose( ds );
    REQUIRE( read );
    int finite = 0;
    for ( float v : values )
        if ( std::isfinite( v ) )
            ++finite;
    INFO( "finite=" << finite << "/" << values.size() );
    // Master behavior (red): every pixel is NaN. Fixed: the displacement is
    // clamped below the window and the texture is defined everywhere.
    CHECK( finite > static_cast<int>( values.size() ) / 2 );
}

TEST_CASE( "F-S-operators-rs-04-01: modis import refuses a non-string bands array",
           "[processing][swarm_p2][r8]" )
{
    auto op = sicnu::operators::RSOperatorRegistry::instance().create( "rs:modis_import" );
    REQUIRE( op != nullptr );
    Json::Value params( Json::objectValue );
    params["input"] = "/nonexistent/modis.hdf";
    params["output"] = "/tmp/out.tif";
    Json::Value bands( Json::arrayValue );
    bands.append( 5 ); // integers: no named band matches
    params["bands"] = bands;

    sicnu::operators::RSOperatorContext ctx;
    // Master behavior (red): the empty parsed list fell back to ALL non-QA
    // bands. Fixed: typed refusal before any IO.
    REQUIRE_THROWS_WITH( op->run( params, ctx ),
                         ContainsSubstring( "bands must be an array of band-name strings" ) );

    // Mixed declarations are equally malformed: partially ignoring a declared
    // selection changes what gets stacked (review P3).
    Json::Value mixed( Json::arrayValue );
    mixed.append( "B1" );
    mixed.append( 5 );
    params["bands"] = mixed;
    REQUIRE_THROWS_WITH( op->run( params, ctx ),
                         ContainsSubstring( "bands must be an array of band-name strings" ) );
}
