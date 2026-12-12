// tests/test_processing_dialog.cpp — Test processing dialog parameter collection
#include <catch2/catch_test_macros.hpp>

#include <QApplication>
#include <QTemporaryDir>
#include <QFileInfo>
#include <QFile>
#include <QTextStream>

#include <memory>
#include <cmath>
#include <vector>

#include <qgsapplication.h>
#include <qgsproject.h>
#include <qgsrasterlayer.h>
#include <qgsrasterblock.h>
#include <qgscoordinatereferencesystem.h>
#include <processing/qgsprocessingregistry.h>
#include <processing/qgsprocessingalgorithm.h>
#include <processing/qgsprocessingfeedback.h>
#include <processing/qgsprocessingcontext.h>

#include "processing/providers/qgis_algorithms/provider.h"
#include "processing/providers/gdal_tools/provider.h"
#include "processing/providers/otb_tools/provider.h"

// Ensure QgsApplication is initialized before tests
struct QgisFixture {
    QgisFixture() {
        if (!QgsApplication::instance()) {
            static int argc = 1;
            static char arg0[] = "test";
            static char *argv[] = {arg0, nullptr};
            new QgsApplication(argc, argv, false);
        }
        QgsApplication::initQgis();
    }
    ~QgisFixture() {
        QgsProject::instance()->clear();
    }
};

namespace
{

// ESRI ASCII grids are plain text — the fixture needs no GDAL linkage of its
// own, while GDAL's AAIGrid driver reads them (plus the .prj sidecar) as real
// file-backed rasters. 4x3 defeats transposition blindness; the per-pixel
// formulas make red/nir swaps and index shifts visible in the output.
constexpr int kCols = 4;
constexpr int kRows = 3;

double redValue( int x, int y ) { return 100.0 + 10.0 * x + y; }
double nirValue( int x, int y ) { return 200.0 + 5.0 * x + 2.0 * y; }

void writeAsciiRaster( const QString &path, double ( *valueFn )( int, int ) )
{
    QFile file( path );
    REQUIRE( file.open( QIODevice::WriteOnly | QIODevice::Truncate ) );
    QTextStream out( &file );
    out << "ncols " << kCols << "\n"
        << "nrows " << kRows << "\n"
        << "xllcorner 500000\n"
        << "yllcorner 3390000\n"
        << "cellsize 10\n"
        << "nodata_value -9999\n";
    // AAIGrid rows are north-to-south: write y = 0 first and keep the same
    // row order when reading back so the oracle indexes identically.
    for ( int y = 0; y < kRows; ++y )
    {
        for ( int x = 0; x < kCols; ++x )
        {
            if ( x )
                out << ' ';
            out << QString::number( valueFn( x, y ), 'f', 1 );
        }
        out << "\n";
    }
    out.flush();
    REQUIRE( file.error() == QFile::NoError );

    // The .prj sidecar gives both inputs the same projected CRS. GDAL looks
    // up both foo.prj (extension replaced) and foo.asc.prj depending on
    // driver vintage, so write the same WKT to both.
    const QByteArray wkt = QgsCoordinateReferenceSystem( QStringLiteral( "EPSG:32648" ) )
                               .toWkt( Qgis::CrsWktVariant::Wkt1Esri )
                               .toUtf8();
    const QString replacedExt = path.left( path.lastIndexOf( QLatin1Char( '.' ) ) ) + QStringLiteral( ".prj" );
    for ( const QString &prjPath : { path + QStringLiteral( ".prj" ), replacedExt } )
    {
        QFile prj( prjPath );
        REQUIRE( prj.open( QIODevice::WriteOnly | QIODevice::Truncate ) );
        prj.write( wkt );
    }
}

void registerQgisProvider()
{
    auto *registry = QgsApplication::processingRegistry();
    if ( !registry->providerById( "qgis_algorithms" ) )
        registry->addProvider( new QgisAlgorithmsProvider() );
}

} // namespace

TEST_CASE("Processing algorithm runs with a collected parameter map and delivers correct pixels", "[processing][dialog]") {
    QgisFixture fixture;
    registerQgisProvider();

    auto *alg = QgsApplication::processingRegistry()->algorithmById("qgis_algorithms:raster_ndvi");
    REQUIRE(alg != nullptr);

    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    const QString redPath = tmp.filePath( QStringLiteral( "red.asc" ) );
    const QString nirPath = tmp.filePath( QStringLiteral( "nir.asc" ) );
    writeAsciiRaster( redPath, redValue );
    writeAsciiRaster( nirPath, nirValue );

    // The dialog-collection contract: a parameter map keyed by definition
    // names, values as they arrive from the input widgets (layer sources as
    // strings, the destination as a path string).
    const QString outPath = tmp.filePath( QStringLiteral( "ndvi.tif" ) );
    QVariantMap params;
    params[QStringLiteral( "RED_BAND" )] = redPath;
    params[QStringLiteral( "NIR_BAND" )] = nirPath;
    params[QStringLiteral( "OUTPUT" )] = outPath;

    QgsProcessingContext context;
    QgsProcessingFeedback feedback;
    bool ok = false;
    const QVariantMap outputs = alg->run( params, context, &feedback, &ok );
    REQUIRE( ok );
    REQUIRE( outputs.contains( QStringLiteral( "OUTPUT" ) ) );
    REQUIRE( QFileInfo::exists( outPath ) );

    // Pixel oracle: NDVI = (nir - red) / (nir + red) per cell. A red/nir
    // swap flips the sign, a transposed read moves the gradient, and a
    // constant-filled output fails everywhere but the accidental cells.
    QgsRasterLayer outLayer( outPath, QStringLiteral( "ndviOut" ), QStringLiteral( "gdal" ) );
    REQUIRE( outLayer.isValid() );
    REQUIRE( outLayer.width() == kCols );
    REQUIRE( outLayer.height() == kRows );
    std::unique_ptr<QgsRasterBlock> block( outLayer.dataProvider()->block( 1, outLayer.extent(), kCols, kRows ) );
    REQUIRE( block != nullptr );
    REQUIRE( block->isValid() );

    double varyingPairs = 0.0;
    for ( int y = 0; y < kRows; ++y )
    {
        for ( int x = 0; x < kCols; ++x )
        {
            const double red = redValue( x, y );
            const double nir = nirValue( x, y );
            const double expected = ( nir - red ) / ( nir + red );
            const qgssize idx = static_cast<qgssize>( y ) * kCols + x;
            INFO( "pixel (" << x << "," << y << ") expected " << expected );
            CHECK( std::fabs( block->value( idx ) - expected ) < 1e-4 );
            if ( x || y )
                varyingPairs += std::fabs( expected - ( nirValue( 0, 0 ) - redValue( 0, 0 ) ) /
                                                       ( nirValue( 0, 0 ) + redValue( 0, 0 ) ) );
        }
    }
    // Sanity on the oracle itself: the fixture is not spatially uniform, so
    // the pixel sweep above cannot pass on a constant output.
    CHECK( varyingPairs > 0.1 );
}

TEST_CASE("Collected parameter maps are validated against the definitions", "[processing][dialog]") {
    QgisFixture fixture;
    registerQgisProvider();

    auto *alg = QgsApplication::processingRegistry()->algorithmById("qgis_algorithms:raster_ndvi");
    REQUIRE(alg != nullptr);

    const auto params = alg->parameterDefinitions();
    REQUIRE(params.size() >= 3); // RED_BAND, NIR_BAND, OUTPUT
    for (const auto *param : params) {
        CHECK_FALSE(param->name().isEmpty());
        CHECK_FALSE(param->description().isEmpty());
    }

    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    const QString redPath = tmp.filePath( QStringLiteral( "red.asc" ) );
    const QString nirPath = tmp.filePath( QStringLiteral( "nir.asc" ) );
    writeAsciiRaster( redPath, redValue );
    writeAsciiRaster( nirPath, nirValue );

    // Collect strictly through the definition list — the same key discipline
    // the dialog's parameter panel applies when assembling its output map.
    QgsProcessingContext context;
    QVariantMap collected;
    for ( const QgsProcessingParameterDefinition *def : params )
    {
        if ( def->name() == QLatin1String( "RED_BAND" ) )
            collected[def->name()] = redPath;
        else if ( def->name() == QLatin1String( "NIR_BAND" ) )
            collected[def->name()] = nirPath;
        else if ( def->name() == QLatin1String( "OUTPUT" ) )
            collected[def->name()] = tmp.filePath( QStringLiteral( "ndvi.tif" ) );
    }
    REQUIRE( collected.size() == 3 );

    QString message;
    CHECK( alg->checkParameterValues( collected, context, &message ) );

    // A dropped mandatory input — the classic collection failure — must be
    // rejected rather than silently defaulted.
    QVariantMap incomplete = collected;
    incomplete.remove( QStringLiteral( "NIR_BAND" ) );
    CHECK_FALSE( alg->checkParameterValues( incomplete, context, &message ) );
}
