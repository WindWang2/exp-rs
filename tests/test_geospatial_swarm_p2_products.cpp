// test_geospatial_swarm_p2_products.cpp — regression cases for the geospatial
// product P2 findings (issue #2162, goal-01 R9):
//   F-S-geospatial-08-05 — Landsat 4-7 (TM/ETM+) band ROLES honoured the
//                     sensor id but WAVELENGTHS always came from the OLI
//                     table: a thermal B6 reported 1610 nm.
//   F-S-geospatial-05-05 — rotated geotransforms (gt[2]/gt[4] != 0) were
//                     treated as north-up in the virtual-cube grid math.
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#include "geospatial/fabric/virtual_cube.h"
#include "geospatial/metadata/canonical_metadata.h"
#include "geospatial/products/product_adapters.h"

#include <array>
#include <string>

using Catch::Approx;

TEST_CASE( "F-S-geospatial-08-05: TM/ETM+ wavelengths come from the legacy table",
           "[geospatial][swarm_p2][products]" )
{
    using namespace sicnu::geo;
    double wavelength = 0.0;
    // Master behavior (red): B6 always resolved through the OLI table -> 1610.
    REQUIRE( productBandWavelengthNm( ProductKind::LandsatMtl, "B6", "TM", wavelength ) );
    CHECK( wavelength == Approx( 11450.0 ) );
    REQUIRE( productBandWavelengthNm( ProductKind::LandsatMtl, "B6", "ETM", wavelength ) );
    CHECK( wavelength == Approx( 11450.0 ) );
    // OLI keeps its SWIR1 1610 nm.
    REQUIRE( productBandWavelengthNm( ProductKind::LandsatMtl, "B6", "OLI_TIRS", wavelength ) );
    CHECK( wavelength == Approx( 1610.0 ) );
    // The legacy table knows B5 SWIR1 at 1650 nm vs OLI 865 NIR semantics.
    REQUIRE( productBandWavelengthNm( ProductKind::LandsatMtl, "B5", "TM", wavelength ) );
    CHECK( wavelength == Approx( 1650.0 ) );
}

TEST_CASE( "F-S-geospatial-05-05: rotated geotransforms do not masquerade as north-up grids",
           "[geospatial][swarm_p2][products]" )
{
    using namespace sicnu::geo;
    RasterMetadata metadata;
    metadata.width = 100;
    metadata.height = 50;
    metadata.hasGeotransform = true;
    metadata.geotransform = { 0.0, 10.0, 0.0, 0.0, 0.0, -10.0 };

    const VirtualCubeSourceWindow upright =
        virtualCubeSourceWindow( metadata, 0.0, -500.0, 1000.0, 0.0 );
    // Sanity: the axis-aligned case still yields a window.
    CHECK( upright.ok );
    CHECK( upright.window.width > 0 );

    metadata.geotransform[2] = 3.5; // rotation/shear term
    metadata.geotransform[4] = -1.5;
    const VirtualCubeSourceWindow rotated =
        virtualCubeSourceWindow( metadata, 0.0, -500.0, 1000.0, 0.0 );
    // Master behavior (red): the rotated grid produced an axis-aligned source
    // window with wrong offsets. Fixed: no window (typed absence upstream).
    CHECK_FALSE( rotated.ok );
    CHECK( rotated.window.width == 0 );
}
