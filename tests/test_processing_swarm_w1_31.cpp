/***************************************************************************
  tests/test_processing_swarm_w1_31.cpp — Cluster W1-31 regression cases.

  Covers processing-algorithm honesty:
    * the unmixing ridge scales with the Gram trace (small-magnitude data is
      not swamped by an absolute 1e-9 floor);
    * ALOS WORLD 3D / AW3D resolves as DEM before the SAR "ALOS" token;
    * positional band fallback refuses a role that has no in-range slot
      (swir2 no longer collides with swir1 on 5-band stacks);
    * STAC asset selection prefers analysis bands and excludes qa/scl/aot/
      visual, with an explicit asset-key override; "dem" needs a token
      boundary;
    * dInfReceiver never indexes outside the angle plane;
    * a geomorphon cell whose every direction is unsampled is NoData, not
      flat;
    * horizon sectors cover 360° evenly and report sector CENTRES;
    * the TPS bending energy is 8π·WᵀKW for U(r)=r²ln r and the control
      point count is bounded.
 ***************************************************************************/

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "processing/algorithms/spectral_unmixing.h"
#include "processing/algorithms/temporal/spatiotemporal_contracts.h"
#include "processing/algorithms/temporal/temporal_band_roles.h"
#include "processing/algorithms/temporal/temporal_stac_adapter.h"
#include "processing/algorithms/terrain_hydrology.h"
#include "processing/algorithms/terrain_landform.h"
#include "processing/algorithms/terrain_viewshed.h"
#include "processing/algorithms/tps_interpolator.h"

#include <json/json.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <utility>
#include <vector>

namespace
{

constexpr float kNoData = -9999.0f;

// Small Gaussian elimination for the TPS reference solve.
std::vector<double> solveDense( std::vector<double> a, std::vector<double> b, int n )
{
    for ( int col = 0; col < n; ++col )
    {
        int pivot = col;
        for ( int row = col + 1; row < n; ++row )
            if ( std::abs( a[static_cast<std::size_t>( row ) * n + col] )
                 > std::abs( a[static_cast<std::size_t>( pivot ) * n + col] ) )
                pivot = row;
        if ( pivot != col )
        {
            for ( int k = 0; k < n; ++k )
                std::swap( a[static_cast<std::size_t>( col ) * n + k],
                           a[static_cast<std::size_t>( pivot ) * n + k] );
            std::swap( b[static_cast<std::size_t>( col )],
                       b[static_cast<std::size_t>( pivot )] );
        }
        const double diag = a[static_cast<std::size_t>( col ) * n + col];
        REQUIRE( std::abs( diag ) > 1e-300 );
        for ( int row = col + 1; row < n; ++row )
        {
            const double factor = a[static_cast<std::size_t>( row ) * n + col] / diag;
            if ( factor == 0.0 )
                continue;
            for ( int k = col; k < n; ++k )
                a[static_cast<std::size_t>( row ) * n + k] -=
                  factor * a[static_cast<std::size_t>( col ) * n + k];
            b[static_cast<std::size_t>( row )] -= factor * b[static_cast<std::size_t>( col )];
        }
    }
    for ( int row = n - 1; row >= 0; --row )
    {
        double sum = b[static_cast<std::size_t>( row )];
        for ( int k = row + 1; k < n; ++k )
            sum -= a[static_cast<std::size_t>( row ) * n + k]
                   * b[static_cast<std::size_t>( k )];
        b[static_cast<std::size_t>( row )] = sum / a[static_cast<std::size_t>( row ) * n + row];
    }
    return b;
}

Json::Value stacAsset( const char *href, const char *type, const char *title = nullptr )
{
    Json::Value asset( Json::objectValue );
    asset["href"] = href;
    asset["type"] = type;
    if ( title )
        asset["title"] = title;
    return asset;
}

Json::Value stacItem( const Json::Value &assets, const char *platform )
{
    Json::Value item( Json::objectValue );
    item["id"] = "w131-item";
    item["properties"]["datetime"] = "2024-05-01T10:00:00Z";
    item["properties"]["platform"] = platform;
    item["assets"] = assets;
    return item;
}

} // namespace

// ---------------------------------------------------------------------------
// Unmixing: scale-relative ridge
// ---------------------------------------------------------------------------

TEST_CASE( "unmixing recovers abundances on small-magnitude endmembers",
           "[mixed][w1_31][unmix]" )
{
    // Two non-orthogonal endmembers at 1e-6 radiance scale. The old absolute
    // ridge floor (1e-9) was ~1e6x the Gram diagonal, so the LS solution was
    // dominated by the ridge and renormalization biased the mixture.
    const float scale = 1.0e-6f;
    const std::vector<float> endmembers = { scale, 0.9f * scale, scale, 0.1f * scale };
    const float a0 = 0.8f;
    const float a1 = 0.2f;
    const std::vector<float> pixel = {
        a0 * endmembers[0] + a1 * endmembers[2],
        a0 * endmembers[1] + a1 * endmembers[3],
    };

    SpectralUnmixing::UnmixResult result;
    QString error;
    REQUIRE( SpectralUnmixing::unmix( pixel.data(), 1, 2, endmembers.data(), 2, &result,
                                      &error ) );
    REQUIRE( result.abundances.size() == 2 );
    CHECK( result.abundances[0] == Catch::Approx( a0 ).margin( 2e-3 ) );
    CHECK( result.abundances[1] == Catch::Approx( a1 ).margin( 2e-3 ) );
}

// ---------------------------------------------------------------------------
// Modality clues: ALOS WORLD 3D is DEM, not SAR
// ---------------------------------------------------------------------------

TEST_CASE( "ALOS WORLD 3D resolves as DEM before the SAR token",
           "[mixed][w1_31][contracts]" )
{
    using sicnu::temporal::Modality;
    using sicnu::temporal::inferModalityFromClues;
    CHECK( inferModalityFromClues( QStringLiteral( "ALOS" ), QStringLiteral( "WORLD 3D" ),
                                   QString(), {} )
           == Modality::Dem );
    CHECK( inferModalityFromClues( QStringLiteral( "ALOS" ), QStringLiteral( "PALSAR" ),
                                   QString(), { QStringLiteral( "vv" ) } )
           == Modality::Sar );
}

// ---------------------------------------------------------------------------
// Temporal band roles: no clamped duplicate slots
// ---------------------------------------------------------------------------

TEST_CASE( "positional band fallback refuses roles without an in-range slot",
           "[mixed][w1_31][roles]" )
{
    using sicnu::temporal::positionalFallbackBand;
    // 5-band stack: swir2 used to clamp to band 5, colliding with swir1.
    CHECK( positionalFallbackBand( QStringLiteral( "swir1" ), 5 ) == 5 );
    CHECK( positionalFallbackBand( QStringLiteral( "swir2" ), 5 ) == 0 );
    CHECK( positionalFallbackBand( QStringLiteral( "swir2" ), 6 ) == 6 );
    // nir/red_edge have no slot on a 3-band raster.
    CHECK( positionalFallbackBand( QStringLiteral( "nir" ), 3 ) == 0 );
    CHECK( positionalFallbackBand( QStringLiteral( "red" ), 3 ) == 3 );
    CHECK( positionalFallbackBand( QStringLiteral( "nir" ), 4 ) == 4 );
}

// ---------------------------------------------------------------------------
// STAC asset selection and modality token
// ---------------------------------------------------------------------------

TEST_CASE( "STAC selection prefers analysis bands and honours an explicit asset key",
           "[mixed][w1_31][stac]" )
{
    Json::Value assets( Json::objectValue );
    assets["aot"] = stacAsset( "https://example.com/aot.tif", "image/tiff; application=geotiff" );
    assets["scl"] = stacAsset( "https://example.com/scl.tif", "image/tiff; application=geotiff" );
    assets["B04"] = stacAsset( "https://example.com/B04.tif", "image/tiff; application=geotiff" );
    assets["visual"] =
      stacAsset( "https://example.com/visual.tif", "image/tiff; application=geotiff" );
    assets["thumbnail"] = stacAsset( "https://example.com/thumb.jpg", "image/jpeg" );

    const Json::Value item = stacItem( assets, "Sentinel-2A" );
    sicnu::temporal::StacItem parsed;
    QString error;
    REQUIRE( sicnu::temporal::parseStacItem( item, &parsed, &error ) );
    CHECK( parsed.rasterAssetKey == QStringLiteral( "B04" ) );

    // Explicit override selects a non-preferred asset.
    sicnu::temporal::StacItem explicitPick;
    REQUIRE( sicnu::temporal::parseStacItem( item, &explicitPick, &error,
                                             QStringLiteral( "aot" ) ) );
    CHECK( explicitPick.rasterAssetKey == QStringLiteral( "aot" ) );

    // A missing explicit key refuses.
    sicnu::temporal::StacItem missing;
    CHECK_FALSE( sicnu::temporal::parseStacItem( item, &missing, &error,
                                                 QStringLiteral( "nope" ) ) );
}

TEST_CASE( "a title containing 'dem' as a substring is not a DEM product",
           "[mixed][w1_31][stac]" )
{
    Json::Value assets( Json::objectValue );
    Json::Value data = stacAsset( "https://example.com/data.tif",
                                  "image/tiff; application=geotiff",
                                  "recommended mosaic product" );
    data["roles"].append( "data" );
    assets["data"] = data;

    const Json::Value item = stacItem( assets, "Sentinel-2A" );
    sicnu::temporal::StacItem parsed;
    REQUIRE( sicnu::temporal::parseStacItem( item, &parsed, nullptr ) );
    CHECK( parsed.modality == QStringLiteral( "optical" ) );
}

// ---------------------------------------------------------------------------
// Terrain: dInf bounds, geomorphon no-data, horizon sector centres
// ---------------------------------------------------------------------------

TEST_CASE( "dInfReceiver refuses out-of-grid queries without indexing",
           "[mixed][w1_31][terrain]" )
{
    const std::vector<float> angles( 9, 45.0f );
    const auto outside = TerrainHydrology::dInfReceiver( angles.data(), 3, 3, kNoData, -1, 1 );
    CHECK( outside.first == -1 );
    CHECK( outside.second == 1 );
    const auto beyond = TerrainHydrology::dInfReceiver( angles.data(), 3, 3, kNoData, 3, 0 );
    CHECK( beyond.first == 3 );
    const auto inside = TerrainHydrology::dInfReceiver( angles.data(), 3, 3, kNoData, 1, 1 );
    CHECK( inside.first >= 0 );
    CHECK( inside.second >= 0 );
}

TEST_CASE( "geomorphon marks a direction-less cell as NoData, not flat",
           "[mixed][w1_31][terrain]" )
{
    const int w = 5;
    const int h = 5;
    std::vector<float> dem( static_cast<std::size_t>( w ) * h, kNoData );
    const std::size_t centre = 2 * static_cast<std::size_t>( w ) + 2;
    dem[centre] = 10.0f; // isolated valid cell surrounded by NoData

    TerrainLandform::GeomorphonParams params;
    params.searchRadiusCells = 2;
    params.flatRadiusCells = 0;
    params.flatThreshDeg = 2.0;
    TerrainLandform::GeomorphonResult result;
    REQUIRE( TerrainLandform::geomorphon( dem.data(), w, h, kNoData, 1.0, 1.0, params,
                                          &result ) );
    CHECK( result.form[centre] == 255 );
    CHECK( result.pattern[centre] == 65535 );
}

TEST_CASE( "horizon sectors cover 360 degrees evenly and report centres",
           "[mixed][w1_31][terrain]" )
{
    const int w = 9;
    const int h = 9;
    std::vector<float> dem( static_cast<std::size_t>( w ) * h, 0.0f );
    TerrainVisibility::HorizonProfile profile;
    // 25° does not divide 360: the effective width is 360/14.
    REQUIRE( TerrainVisibility::horizonProfile( dem.data(), w, h, kNoData, 1.0, 1.0, 4, 4,
                                                0.0, 0.0, 0.0, 25.0, &profile ) );
    REQUIRE( profile.azimuths.size() == 14 );
    const double expectedStep = 360.0 / 14.0;
    CHECK( profile.azimuthStepDeg == Catch::Approx( expectedStep ) );
    CHECK( profile.azimuths.front() == Catch::Approx( expectedStep / 2.0 ) );
    for ( std::size_t i = 1; i < profile.azimuths.size(); ++i )
        CHECK( profile.azimuths[i] - profile.azimuths[i - 1]
               == Catch::Approx( expectedStep ).margin( 1e-9 ) );
    CHECK( profile.azimuths.back() < 360.0 );
}

// ---------------------------------------------------------------------------
// TPS: bending-energy constant and control-point bound
// ---------------------------------------------------------------------------

TEST_CASE( "TPS bending energy matches the 8-pi WtKW identity",
           "[mixed][w1_31][tps]" )
{
    // Three knots; a non-affine target mapping so the weights are non-zero.
    const std::vector<std::pair<double, double>> src = {
        { 0.0, 0.0 }, { 1.0, 0.0 }, { 0.0, 1.0 }
    };
    const std::vector<std::pair<double, double>> dst = {
        { 0.0, 0.0 }, { 1.0, 0.5 }, { 0.0, 1.0 }
    };
    rs::algorithms::TpsInterpolator tps;
    REQUIRE( tps.fit( src, dst ) );

    // Reference: build K and the augmented system exactly as the kernel.
    const int n = 3;
    const int size = n + 3;
    std::vector<double> k( static_cast<std::size_t>( n ) * n, 0.0 );
    for ( int i = 0; i < n; ++i )
        for ( int j = 0; j < n; ++j )
        {
            const double r = std::hypot( src[i].first - src[j].first,
                                         src[i].second - src[j].second );
            k[static_cast<std::size_t>( i ) * n + j] =
              r > 1e-12 ? r * r * std::log( r ) : 0.0;
        }
    std::vector<double> a( static_cast<std::size_t>( size ) * size, 0.0 );
    for ( int i = 0; i < n; ++i )
    {
        for ( int j = 0; j < n; ++j )
            a[static_cast<std::size_t>( i ) * size + j] =
              k[static_cast<std::size_t>( i ) * n + j];
        a[static_cast<std::size_t>( i ) * size + n] = 1.0;
        a[static_cast<std::size_t>( i ) * size + n + 1] = src[i].first;
        a[static_cast<std::size_t>( i ) * size + n + 2] = src[i].second;
        a[static_cast<std::size_t>( n ) * size + i] = 1.0;
        a[static_cast<std::size_t>( n + 1 ) * size + i] = src[i].first;
        a[static_cast<std::size_t>( n + 2 ) * size + i] = src[i].second;
    }
    std::vector<double> rhsX( size, 0.0 );
    std::vector<double> rhsY( size, 0.0 );
    for ( int i = 0; i < n; ++i )
    {
        rhsX[static_cast<std::size_t>( i )] = dst[i].first;
        rhsY[static_cast<std::size_t>( i )] = dst[i].second;
    }
    const std::vector<double> wx = solveDense( a, rhsX, size );
    const std::vector<double> wy = solveDense( a, rhsY, size );
    double quadratic = 0.0;
    for ( int i = 0; i < n; ++i )
        for ( int j = 0; j < n; ++j )
        {
            quadratic += wx[i] * k[static_cast<std::size_t>( i ) * n + j] * wx[j];
            quadratic += wy[i] * k[static_cast<std::size_t>( i ) * n + j] * wy[j];
        }
    const double expected = 8.0 * std::numbers::pi * quadratic;
    CHECK( tps.computeBendingEnergy() == Catch::Approx( expected ).margin( 1e-9 ) );

    // The working set is bounded (2048 knots); over the cap refuses before
    // any O(n²)/O(n³) work.
    // TE-10-F04: use 2049 NON-collinear knots on a 2D grid with a non-affine
    // target mapping so removing the 2048 knot cap would let fit() SUCCEED.
    // Collinear points failed for rank deficiency regardless of the cap.
    std::vector<std::pair<double, double>> tooMany;
    std::vector<std::pair<double, double>> targets;
    tooMany.reserve( 2049 );
    targets.reserve( 2049 );
    for ( int i = 0; i < 2049; ++i )
    {
        const double x = static_cast<double>( i % 46 );
        const double y = static_cast<double>( i / 46 );
        tooMany.emplace_back( x, y );
        targets.emplace_back( x + 0.25 * x * y, y - 0.1 * x * y );
    }
    rs::algorithms::TpsInterpolator overCap;
    CHECK_FALSE( overCap.fit( tooMany, targets ) );
}
