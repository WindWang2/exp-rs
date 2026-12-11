/***************************************************************************
  tests/test_processing_swarm_w1_30.cpp — Cluster W1-30 regression cases.

  Covers processing-algorithm honesty:
    * the registration residual field/mean report SIGNED post-fit residuals
      (H·src − dst), not the displacement-minus-median-shift trend;
    * without band descriptions, calibration refuses a metadata band number
      outside the raster's own range instead of guessing coefficients;
    * declared-but-unrecognized SAR states are not treated as undeclared
      backscatter power;
    * a reflectance state stamp is withheld from a stack containing a
      thermal/SR-mixed band selection;
    * MODIS sinusoidal georeferencing refuses in-place output and publishes
      through staging;
    * an oversized ROI window is refused before allocation, and
      self-intersecting polygons count each covered pixel once;
    * the external unwrap provider honours its never-throws contract even
      when the request-sized allocation fails.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "processing/algorithms/radiometric_calibration.h"
#include "processing/algorithms/registration/registration_quality.h"
#include "processing/algorithms/sar/sar_baseline.h"
#include "processing/algorithms/sar/sar_metadata.h"
#include "processing/algorithms/sar/sar_unwrap_provider.h"
#include "processing/algorithms/satellite_products.h"
#include "processing/algorithms/spectral_roi.h"
#include "processing/gdal/gdal_dataset_wrapper.h"

#include <gdal.h>
#include <gdal_priv.h>

#include <QFile>
#include <QPolygonF>
#include <QTemporaryDir>
#include <QTextStream>

#include <algorithm>
#include <cmath>
#include <limits>
#include <string>
#include <vector>

namespace
{

QString wgs84()
{
    return QStringLiteral(
        "GEOGCS[\"WGS 84\",DATUM[\"WGS_1984\",SPHEROID[\"WGS 84\",6378137,298.257223563]],"
        "PRIMEM[\"Greenwich\",0],UNIT[\"degree\",0.0174532925199433]]" );
}

QString writeFloatRaster( const QString &path, int w, int h, int bands, float value,
                          bool withGrid = true )
{
    GDALAllRegister();
    GDALDriverH driver = GDALGetDriverByName( "GTiff" );
    REQUIRE( driver != nullptr );
    GDALDatasetH ds = GDALCreate( driver, path.toUtf8().constData(), w, h, bands, GDT_Float32,
                                  nullptr );
    REQUIRE( ds != nullptr );
    if ( withGrid )
    {
        double gt[6] = { 0.0, 1.0, 0.0, static_cast<double>( h ), 0.0, -1.0 };
        REQUIRE( GDALSetGeoTransform( ds, gt ) == CE_None );
        REQUIRE( GDALSetProjection( ds, wgs84().toUtf8().constData() ) == CE_None );
    }
    std::vector<float> values( static_cast<std::size_t>( w ) * h, value );
    for ( int b = 1; b <= bands; ++b )
    {
        REQUIRE( GDALRasterIO( GDALGetRasterBand( ds, b ), GF_Write, 0, 0, w, h, values.data(), w,
                               h, GDT_Float32, 0, 0 )
                 == CE_None );
    }
    GDALClose( ds );
    return path;
}

QString writeMtl( const QTemporaryDir &dir, const QString &name )
{
    const QString path = dir.filePath( name );
    QFile file( path );
    REQUIRE( file.open( QIODevice::WriteOnly | QIODevice::Text ) );
    QTextStream out( &file );
    out << "GROUP = METADATA_FILE_INFO\n"
        << "  SPACECRAFT_ID = \"LANDSAT_8\"\n"
        << "END_GROUP = METADATA_FILE_INFO\n"
        << "RADIANCE_MULT_BAND_1 = 0.01\n"
        << "RADIANCE_ADD_BAND_1 = 0.0\n"
        << "RADIANCE_MULT_BAND_4 = 0.02\n"
        << "RADIANCE_ADD_BAND_4 = 0.0\n"
        << "END\n";
    file.close();
    return path;
}

/// VRT with huge declared dimensions over a tiny source: opening is cheap,
/// only the ROI cap check stands between this and a 48M-pixel read.
QString writeHugeVrt( const QTemporaryDir &dir, const QString &source )
{
    const QString path = dir.filePath( QStringLiteral( "huge.vrt" ) );
    QFile file( path );
    REQUIRE( file.open( QIODevice::WriteOnly | QIODevice::Text ) );
    QTextStream out( &file );
    out << "<VRTDataset rasterXSize=\"8000\" rasterYSize=\"6000\">\n"
        << "<SRS>EPSG:4326</SRS>\n"
        << "<GeoTransform>0,1,0,6000,0,-1</GeoTransform>\n"
        << "<VRTRasterBand dataType=\"Float32\" band=\"1\">\n"
        << "  <SimpleSource><SourceFilename relativeToVRT=\"1\">" << source
        << "</SourceFilename><SourceBand>1</SourceBand>"
        << "<SrcRect xOff=\"0\" yOff=\"0\" xSize=\"1\" ySize=\"1\"/>"
        << "<DstRect xOff=\"0\" yOff=\"0\" xSize=\"8000\" ySize=\"6000\"/></SimpleSource>\n"
        << "</VRTRasterBand>\n</VRTDataset>\n";
    file.close();
    return path;
}

QString datasetMetadata( const QString &path, const char *key )
{
    GDALDatasetH ds = GDALOpen( path.toUtf8().constData(), GA_ReadOnly );
    REQUIRE( ds != nullptr );
    const char *value = GDALGetMetadataItem( ds, key, nullptr );
    const QString result = value ? QString::fromUtf8( value ) : QString();
    GDALClose( ds );
    return result;
}

} // namespace

// ---------------------------------------------------------------------------
// Registration quality: signed post-fit residuals
// ---------------------------------------------------------------------------

TEST_CASE( "registration quality reports post-fit residuals, not displacement trends",
           "[mixed][w1_30][registration]" )
{
    // A rotation + translation pair: the displacement (dst-src) varies across
    // the image, and the old median-shift proxy reported that trend as a
    // regional bias. Every point lies exactly on H, so the true residual
    // field is zero.
    const double angle = 10.0 * M_PI / 180.0;
    const double cosA = std::cos( angle );
    const double sinA = std::sin( angle );
    std::vector<sicnu::registration::RegistrationPoint> points;
    for ( int y = 0; y < 3; ++y )
    {
        for ( int x = 0; x < 3; ++x )
        {
            sicnu::registration::RegistrationPoint p;
            p.srcX = 100.0 + 40.0 * x;
            p.srcY = 100.0 + 40.0 * y;
            p.dstX = cosA * p.srcX - sinA * p.srcY + 25.0;
            p.dstY = sinA * p.srcX + cosA * p.srcY - 15.0;
            p.score = 0.9;
            p.residual = 0.0;
            p.inlier = true;
            points.push_back( p );
        }
    }
    const auto report = sicnu::registration::RegistrationQuality::evaluate(
        points, 400.0, 400.0, 1.0 );
    REQUIRE( report.inlierCount == 9 );
    CHECK( std::abs( report.meanResidualX ) < 1e-6 );
    CHECK( std::abs( report.meanResidualY ) < 1e-6 );

    const auto field = sicnu::registration::RegistrationQuality::residualField(
        points, 400.0, 400.0, 4 );
    REQUIRE( field.cells.size() == 16 );
    for ( const auto &cell : field.cells )
    {
        CHECK( std::abs( cell.meanDx ) < 1e-6 );
        CHECK( std::abs( cell.meanDy ) < 1e-6 );
    }
}

// ---------------------------------------------------------------------------
// Radiometric calibration: no synthetic band names
// ---------------------------------------------------------------------------

TEST_CASE( "calibration refuses an un-mappable metadata band without descriptions",
           "[mixed][w1_30][calibration]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const QString raster = writeFloatRaster( dir.filePath( QStringLiteral( "single.tif" ) ),
                                             4, 4, 1, 100.0f );
    const QString mtl = writeMtl( dir, QStringLiteral( "LC08_MTL.txt" ) );
    const QString output = dir.filePath( QStringLiteral( "calibrated.tif" ) );

    QString error;
    const bool ok = RadiometricCalibration::processFile(
        raster, output, mtl, 0, { 1 }, &error );
    CHECK_FALSE( ok );
    CHECK( error.contains( QStringLiteral( "Cannot map calibration coefficients" ) ) );
    CHECK_FALSE( QFile::exists( output ) ); // staged output discarded
}

// ---------------------------------------------------------------------------
// SAR metadata: undeclared vs declared-but-unrecognized
// ---------------------------------------------------------------------------

TEST_CASE( "a declared but unrecognized SAR state is not backscatter power",
           "[mixed][w1_30][sar]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const auto stateFor = [ & ]( const char *calibration, const char *radiometric ) {
        const QString path = dir.filePath(
            QStringLiteral( "s_%1_%2.tif" )
                .arg( QString::fromUtf8( calibration ? calibration : "none" ),
                      QString::fromUtf8( radiometric ? radiometric : "none" ) ) );
        GDALAllRegister();
        GDALDriverH driver = GDALGetDriverByName( "GTiff" );
        REQUIRE( driver != nullptr );
        GDALDatasetH ds =
            GDALCreate( driver, path.toUtf8().constData(), 2, 2, 1, GDT_Float32, nullptr );
        REQUIRE( ds != nullptr );
        if ( calibration )
            GDALSetMetadataItem( ds, sicnu::sar::kCalibrationKey, calibration, nullptr );
        if ( radiometric )
            GDALSetMetadataItem( ds, sicnu::sar::kRadiometricStateKey, radiometric, nullptr );
        GDALClose( ds );
        GdalDatasetWrapper wrapper;
        REQUIRE( wrapper.open( path ) );
        return sicnu::sar::bandIsBackscatterState( wrapper, 1 );
    };

    CHECK( stateFor( nullptr, nullptr ) );   // genuinely undeclared: caller decides
    CHECK( stateFor( "sigma0", nullptr ) );  // recognized power
    CHECK_FALSE( stateFor( "sar_pair_metric", nullptr ) ); // declared derived product
    CHECK_FALSE( stateFor( "not_a_state", nullptr ) );     // declared, unrecognized
    CHECK_FALSE( stateFor( "sigma0", "gamma0" ) );         // conflicting declarations
}

// ---------------------------------------------------------------------------
// Satellite products: dataset-level state only when the selection agrees
// ---------------------------------------------------------------------------

TEST_CASE( "a mixed thermal stack does not claim surface reflectance",
           "[mixed][w1_30][products]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const QString srPath =
        writeFloatRaster( dir.filePath( QStringLiteral( "SR_B4.tif" ) ), 4, 4, 1, 0.2f );
    const QString stPath =
        writeFloatRaster( dir.filePath( QStringLiteral( "ST_B10.tif" ) ), 4, 4, 1, 300.0f );

    SatelliteProducts::ProductInfo product;
    product.type = SatelliteProducts::ProductType::Landsat;
    product.processingLevel = QStringLiteral( "L2SP" );
    product.spacecraft = QStringLiteral( "LANDSAT_8" );
    SatelliteProducts::BandFile sr;
    sr.path = srPath;
    sr.name = QStringLiteral( "B4" );
    sr.role = sicnu::data::BandRole::Red;
    SatelliteProducts::BandFile st;
    st.path = stPath;
    st.name = QStringLiteral( "B10" );
    st.role = sicnu::data::BandRole::Thermal;
    product.bands = { sr, st };

    QString error;
    const QString mixed = dir.filePath( QStringLiteral( "mixed.tif" ) );
    REQUIRE( SatelliteProducts::stackToGeoTiff(
        product, { QStringLiteral( "B4" ), QStringLiteral( "B10" ) }, mixed, &error ) );
    CHECK( datasetMetadata( mixed, "SICNU_RADIOMETRIC_STATE" ).isEmpty() );

    const QString reflectanceOnly = dir.filePath( QStringLiteral( "sr.tif" ) );
    REQUIRE( SatelliteProducts::stackToGeoTiff(
        product, { QStringLiteral( "B4" ) }, reflectanceOnly, &error ) );
    CHECK( datasetMetadata( reflectanceOnly, "SICNU_RADIOMETRIC_STATE" )
           == QStringLiteral( "surface_reflectance" ) );
}

// ---------------------------------------------------------------------------
// MODIS sinusoidal georeferencing: staged publication
// ---------------------------------------------------------------------------

TEST_CASE( "MODIS georeferencing refuses in-place output and publishes atomically",
           "[mixed][w1_30][modis]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const QString input = writeFloatRaster( dir.filePath( QStringLiteral( "tile.tif" ) ), 4, 4,
                                            1, 1.0f, false );

    QString error;
    CHECK_FALSE( SatelliteProducts::assignModisSinusoidalGeoref( input, input, 0, 0, &error ) );
    CHECK( error.contains( QStringLiteral( "must differ" ) ) );

    const QString output = dir.filePath( QStringLiteral( "georef.tif" ) );
    REQUIRE( SatelliteProducts::assignModisSinusoidalGeoref( input, output, 0, 0, &error ) );
    REQUIRE( QFile::exists( output ) );
    GDALDatasetH ds = GDALOpen( output.toUtf8().constData(), GA_ReadOnly );
    REQUIRE( ds != nullptr );
    double gt[6] = {};
    REQUIRE( GDALGetGeoTransform( ds, gt ) == CE_None );
    CHECK( gt[1] > 0.0 );
    GDALClose( ds );
}

// ---------------------------------------------------------------------------
// Spectral ROI: bounded window and union pixel count
// ---------------------------------------------------------------------------

TEST_CASE( "an oversized ROI window is refused before allocation",
           "[mixed][w1_30][roi]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const QString source = writeFloatRaster( dir.filePath( QStringLiteral( "one.tif" ) ), 1, 1,
                                             1, 1.0f );
    const QString vrt = writeHugeVrt( dir, source );

    QPolygonF polygon;
    polygon << QPointF( 0.0, 0.0 ) << QPointF( 8000.0, 0.0 ) << QPointF( 8000.0, 6000.0 )
            << QPointF( 0.0, 6000.0 );
    SpectralRoiProfile::RoiProfileResult result;
    QString error;
    CHECK_FALSE( SpectralRoiProfile::meanSpectrum( vrt, polygon, &result, &error ) );
    CHECK( error.contains( QStringLiteral( "ceiling" ) ) );
}

TEST_CASE( "a self-intersecting ROI counts every covered pixel once",
           "[mixed][w1_30][roi]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const QString raster =
        writeFloatRaster( dir.filePath( QStringLiteral( "grid.tif" ) ), 4, 4, 1, 1.0f );

    // Bow-tie polygon in map space (the geotransform is y-decreasing).
    QPolygonF polygon;
    polygon << QPointF( 0.0, 0.0 ) << QPointF( 4.0, 4.0 ) << QPointF( 4.0, 0.0 )
            << QPointF( 0.0, 4.0 );
    int expected = 0;
    for ( int row = 0; row < 4; ++row )
        for ( int col = 0; col < 4; ++col )
        {
            // Raster row r spans map y in [4-r-1, 4-r]; the pixel center sits
            // at map (col+0.5, 4-row-0.5).
            if ( polygon.containsPoint( QPointF( col + 0.5, 4.0 - row - 0.5 ),
                                        Qt::OddEvenFill ) )
                ++expected;
        }
    REQUIRE( expected > 0 );

    SpectralRoiProfile::RoiProfileResult result;
    QString error;
    REQUIRE( SpectralRoiProfile::meanSpectrum( raster, polygon, &result, &error ) );
    CHECK( result.pixelCount == static_cast<std::size_t>( expected ) );
    CHECK( result.pixelCount <= 16u );
}

// ---------------------------------------------------------------------------
// External unwrap provider: never throws
// ---------------------------------------------------------------------------

TEST_CASE( "the external unwrap provider maps allocation failure to a status",
           "[mixed][w1_30][unwrap]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    double dummy = 0.0;
    sicnu::sar::UnwrapProviderRequest request;
    request.wrapped = &dummy;
    request.w = std::numeric_limits<int>::max();
    request.h = std::numeric_limits<int>::max(); // request-sized allocation must fail
    request.providerName = QStringLiteral( "w130_provider" );
    request.binPath = QStringLiteral( "/bin/true" );
    request.workDir = dir.path();
    request.argsTemplate = { QStringLiteral( "{input}" ), QStringLiteral( "{output}" ) };

    sicnu::sar::UnwrapProviderResult result;
    QString error;
    sicnu::sar::UnwrapProviderStatus status = sicnu::sar::UnwrapProviderStatus::Failed;
    CHECK_NOTHROW( status = sicnu::sar::runExternalUnwrapProvider( request, &result, &error ) );
    CHECK( status == sicnu::sar::UnwrapProviderStatus::Failed );
    CHECK( error.contains( QStringLiteral( "UNWRAP_PROVIDER_FAILED" ) ) );
}

// ---------------------------------------------------------------------------
// InSAR pair truth: repeat-pass absolute anchors
// ---------------------------------------------------------------------------

TEST_CASE( "repeat-pass absolute orbit windows pass; a self-inconsistent anchor refuses",
           "[mixed][w1_30][insar]" )
{
    sicnu::sar::OrbitSegment orbit;
    for ( int i = 0; i <= 3; ++i )
    {
        sicnu::sar::OrbitStateVector state;
        state.t = 10.0 * i;
        state.x = 7000000.0;
        state.y = 0.0;
        state.z = 0.0;
        state.vx = 0.0;
        state.vy = 7500.0;
        state.vz = 0.0;
        orbit.states.push_back( state );
    }
    sicnu::sar::InSarSceneTruth master;
    master.acquisitionUtcSec = 1.0e9;
    master.wavelengthUm = 55500.0;
    master.orbit = orbit;
    master.azimuthStartUtcSec = master.acquisitionUtcSec - 15.0;
    sicnu::sar::InSarSceneTruth slave = master;
    slave.acquisitionUtcSec = master.acquisitionUtcSec + 12.0 * 3600.0;
    slave.azimuthStartUtcSec = slave.acquisitionUtcSec - 15.0;

    sicnu::sar::InSarPairTruth pair;
    QString error;
    CHECK( sicnu::sar::buildPairTruth( master, slave, &pair, &error ) );
    CHECK( pair.orbitsShareAbsoluteBase );

    slave.azimuthStartUtcSec = master.azimuthStartUtcSec; // window no longer contains its acq
    CHECK_FALSE( sicnu::sar::buildPairTruth( master, slave, &pair, &error ) );
    CHECK( error.contains( QStringLiteral( "ORBIT_EPOCH_MISMATCH" ) ) );
}
