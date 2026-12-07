// tests/test_processing_swarm_w1_34.cpp
//
// Regression corpus for code-review cluster W1-34 (processing framework/GDAL).
// The worker-frame latch, fused-chain fingerprint and setter-failure paths are
// concurrency/fault-injection surfaces; the pure unit conversion is pinned
// here and the rest is covered by the existing operator suites.

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "processing/gdal/gdal_cell_geometry.h"
#include "processing/gdal/gdal_dataset_wrapper.h"

#include <QTemporaryDir>

#include <gdal.h>

using Catch::Approx;

TEST_CASE( "cellSizesMetres converts projected linear units to metres "
           "[F-S-processing-gdal-01-02]",
           "[processing][gdal][w1_34]" )
{
    GDALAllRegister();
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const QString path = dir.filePath( QStringLiteral( "feet.tif" ) );
    GDALDriverH driver = GDALGetDriverByName( "GTiff" );
    REQUIRE( driver != nullptr );
    GDALDatasetH ds = GDALCreate( driver, path.toUtf8().constData(), 4, 4, 1,
                                  GDT_Float32, nullptr );
    REQUIRE( ds != nullptr );
    double gt[6] = { 0.0, 10.0, 0.0, 40.0, 0.0, -10.0 }; // 10 US feet pixels
    REQUIRE( GDALSetGeoTransform( ds, gt ) == CE_None );
    REQUIRE( GDALSetProjection(
                 ds,
                 R"(PROJCS["test_feet",GEOGCS["WGS 84",DATUM["WGS_1984",
                    SPHEROID["WGS 84",6378137,298.257223563]],PRIMEM["Greenwich",0],
                    UNIT["degree",0.0174532925199433]],PROJECTION["Transverse_Mercator"],
                    PARAMETER["latitude_of_origin",0],PARAMETER["central_meridian",0],
                    PARAMETER["scale_factor",1],PARAMETER["false_easting",0],
                    PARAMETER["false_northing",0],UNIT["foot",0.3048],
                    AXIS["Easting",EAST],AXIS["Northing",NORTH]])" )
             == CE_None );
    GDALClose( ds );

    GdalDatasetWrapper wrapper;
    REQUIRE( wrapper.open( path ) );
    double csx = 0.0;
    double csy = 0.0;
    sicnu::processing::gdal_util::cellSizesMetres( wrapper, &csx, &csy );
    // 10 feet × 0.3048 m/ft — the raw 10 was the bug.
    CHECK( csx == Approx( 3.048 ).epsilon( 1e-6 ) );
    CHECK( csy == Approx( 3.048 ).epsilon( 1e-6 ) );
}
