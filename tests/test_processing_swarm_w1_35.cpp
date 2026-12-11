/***************************************************************************
  tests/test_processing_swarm_w1_35.cpp — Cluster W1-35 regression cases.

  Covers provider-wrapper argument honesty:
    * gdaldem exposes and emits -s / -z (geographic DEMs are not treated as
      metre-grids by default);
    * gdal_rasterize stamps the template's CRS with -a_srs;
    * a CRS-suffixed EXTENT that cannot be transformed refuses instead of
      running on a garbage clip;
    * Haralick emits the required -texture argument;
    * OTB segmentation refuses the simultaneous vector+raster request that
      could never produce the raster.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "processing/providers/gdal_tools/algorithms/gdal_dem.h"
#include "processing/providers/gdal_tools/algorithms/gdal_rasterize.h"
#include "processing/providers/otb_tools/algorithms/otb_haralick_texture.h"
#include "processing/providers/otb_tools/algorithms/otb_segmentation.h"

#include <gdal.h>
#include <gdal_priv.h>
#include <ogr_spatialref.h>
#include <qgsexception.h>

#include <QStringList>
#include <QTemporaryDir>
#include <QVariantMap>

#include <string>

namespace
{

template <typename Algorithm>
class ArgsExposer : public Algorithm
{
  public:
    using Algorithm::buildArgs;
};

QString writeTemplate( const QTemporaryDir &dir )
{
    GDALAllRegister();
    const QString path = dir.filePath( QStringLiteral( "template.tif" ) );
    GDALDriverH driver = GDALGetDriverByName( "GTiff" );
    REQUIRE( driver != nullptr );
    GDALDatasetH ds =
      GDALCreate( driver, path.toUtf8().constData(), 8, 6, 1, GDT_Float32, nullptr );
    REQUIRE( ds != nullptr );
    double gt[6] = { 500000.0, 10.0, 0.0, 4500000.0, 0.0, -10.0 };
    REQUIRE( GDALSetGeoTransform( ds, gt ) == CE_None );
    OGRSpatialReference srs;
    srs.importFromEPSG( 32648 );
    srs.SetAxisMappingStrategy( OAMS_TRADITIONAL_GIS_ORDER );
    char *wkt = nullptr;
    REQUIRE( srs.exportToWkt( &wkt ) == OGRERR_NONE );
    REQUIRE( GDALSetProjection( ds, wkt ) == CE_None );
    CPLFree( wkt );
    GDALClose( ds );
    return path;
}

int indexOf( const QStringList &args, const QString &token )
{
    return args.indexOf( token );
}

} // namespace

// ---------------------------------------------------------------------------
// gdaldem: scale / z-factor
// ---------------------------------------------------------------------------

TEST_CASE( "gdaldem emits the horizontal scale and z-factor",
           "[mixed][w1_35][gdal]" )
{
    ArgsExposer<GdalDemAlgorithm> algorithm;
    QVariantMap parameters;
    parameters["MODE"] = 1; // slope
    parameters["INPUT"] = QStringLiteral( "/tmp/dem.tif" );
    parameters["OUTPUT"] = QStringLiteral( "/tmp/slope.tif" );
    parameters["SCALE"] = 111320.0; // degrees -> metres at the equator
    parameters["ZFACTOR"] = 2.0;
    QgsProcessingContext context;
    const QStringList args = algorithm.buildArgs( parameters, context, nullptr );

    const int scale = indexOf( args, QStringLiteral( "-s" ) );
    REQUIRE( scale >= 0 );
    REQUIRE( args.at( scale + 1 ).toDouble() == 111320.0 );
    const int z = indexOf( args, QStringLiteral( "-z" ) );
    REQUIRE( z >= 0 );
    REQUIRE( args.at( z + 1 ).toDouble() == 2.0 );
}

// ---------------------------------------------------------------------------
// gdal_rasterize: template CRS and extent CRS handling
// ---------------------------------------------------------------------------

TEST_CASE( "gdal_rasterize stamps the template CRS with -a_srs",
           "[mixed][w1_35][gdal]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const QString templatePath = writeTemplate( dir );

    ArgsExposer<GdalRasterizeAlgorithm> algorithm;
    QVariantMap parameters;
    parameters["INPUT"] = QStringLiteral( "/tmp/overlay.shp" );
    parameters["RASTER_TEMPLATE"] = templatePath;
    parameters["OUTPUT"] = QStringLiteral( "/tmp/burned.tif" );
    QgsProcessingContext context;
    const QStringList args = algorithm.buildArgs( parameters, context, nullptr );
    CHECK( indexOf( args, QStringLiteral( "-a_srs" ) ) >= 0 );
}

TEST_CASE( "an untransformable CRS-carrying EXTENT refuses",
           "[mixed][w1_35][gdal]" )
{
    ArgsExposer<GdalRasterizeAlgorithm> algorithm;
    QVariantMap parameters;
    parameters["INPUT"] = QStringLiteral( "/tmp/overlay.shp" ); // not a layer: no CRS
    parameters["OUTPUT"] = QStringLiteral( "/tmp/burned.tif" );
    parameters["EXTENT"] = QStringLiteral( "0,10,0,10 [EPSG:4326]" );
    QgsProcessingContext context;
    // QgsException is NOT std::exception-derived: Catch cannot translate it,
    // so assert on the typed exception explicitly.
    bool refused = false;
    try
    {
        algorithm.buildArgs( parameters, context, nullptr );
    }
    catch ( const QgsProcessingException &e )
    {
        refused = e.what().contains( QStringLiteral( "EXTENT could not be transformed" ) );
    }
    CHECK( refused );

    // A bare numeric extent keeps the legacy positional mapping.
    parameters["EXTENT"] = QStringLiteral( "0,10,0,10" );
    const QStringList args = algorithm.buildArgs( parameters, context, nullptr );
    const int te = indexOf( args, QStringLiteral( "-te" ) );
    REQUIRE( te >= 0 );
    CHECK( args.at( te + 1 ) == QStringLiteral( "0" ) );  // xmin
    CHECK( args.at( te + 2 ) == QStringLiteral( "0" ) );  // ymin
    CHECK( args.at( te + 3 ) == QStringLiteral( "10" ) ); // xmax
    CHECK( args.at( te + 4 ) == QStringLiteral( "10" ) ); // ymax
}

// ---------------------------------------------------------------------------
// OTB wrappers
// ---------------------------------------------------------------------------

TEST_CASE( "Haralick emits the required texture selector",
           "[mixed][w1_35][otb]" )
{
    ArgsExposer<OtbHaralickTextureAlgorithm> algorithm;
    QVariantMap parameters;
    parameters["INPUT"] = QStringLiteral( "/tmp/in.tif" );
    parameters["OUTPUT"] = QStringLiteral( "/tmp/out.tif" );
    parameters["TEXTURE"] = 1; // advanced
    QgsProcessingContext context;
    const QStringList args = algorithm.buildArgs( parameters, context, nullptr );
    const int texture = indexOf( args, QStringLiteral( "-texture" ) );
    REQUIRE( texture >= 0 );
    CHECK( args.at( texture + 1 ) == QStringLiteral( "advanced" ) );
}

TEST_CASE( "OTB segmentation refuses simultaneous vector and raster outputs",
           "[mixed][w1_35][otb]" )
{
    ArgsExposer<OtbSegmentationAlgorithm> algorithm;
    QVariantMap parameters;
    parameters["INPUT"] = QStringLiteral( "/tmp/in.tif" );
    parameters["OUTPUT"] = QStringLiteral( "/tmp/seg.shp" );
    parameters["OUTPUT_RASTER"] = QStringLiteral( "/tmp/labels.tif" );
    QgsProcessingContext context;
    bool refused = false;
    try
    {
        algorithm.buildArgs( parameters, context, nullptr );
    }
    catch ( const QgsProcessingException &e )
    {
        refused = e.what().contains( QStringLiteral( "vector AND raster" ) );
    }
    CHECK( refused );
}
