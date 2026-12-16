// tests/test_sar_operators.cpp — Platform 3.0 SAR operator end-to-end tests
// (goal §6): synthetic SAR fixtures flow through the registry → operator →
// streaming kernel → output path, with numeric values asserted against the
// analytic expectations from the kernel references.
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#include <QCoreApplication>
#include <QFileInfo>
#include <QTemporaryDir>

#include <json/json.h>

#include <gdal_priv.h>
#include <ogr_spatialref.h>

#include <cmath>
#include <string>

#include <vector>

#include "operators/framework/rs_operator.h"
#include "operators/framework/rs_operator_context.h"
#include "operators/framework/rs_operator_registry.h"
#include "processing/algorithms/sar/sar_metadata.h"
#include "processing/algorithms/sar/sar_orbit.h"
#include "processing/gdal/gdal_dataset_wrapper.h"

using Catch::Approx;
using namespace sicnu::operators;

namespace
{
int &appArgc()
{
    static int argc = 1;
    return argc;
}
char appArgv0[] = "test_sar_operators";
char *appArgv[] = { appArgv0, nullptr };

struct AppInit
{
    AppInit()
    {
        if ( !QCoreApplication::instance() )
            new QCoreApplication( appArgc(), appArgv );
    }
};

/// Writes a single-band Float32 raster. Default grid is EPSG:32648 /
/// GT {500000, 10, 0, 4500000, 0, -10}. @a geoTransform overrides the origin
/// and pixel size; @a sarDomain stamps SICNU_SAR_DOMAIN when non-null;
/// @a sarCalibration stamps SICNU_SAR_CALIBRATION when non-null.
bool writeRaster( const QString &path, const std::vector<float> &values, int width, int height,
                  const double *geoTransform = nullptr, const char *sarDomain = nullptr,
                  const char *sarCalibration = nullptr )
{
    ensureGdalInit();
    GDALDriverH driver = GDALGetDriverByName( "GTiff" );
    if ( !driver )
        return false;
    GDALDatasetH ds = GDALCreate( driver, path.toUtf8().constData(), width, height, 1,
                                  GDT_Float32, nullptr );
    if ( !ds )
        return false;
    const double defaultGt[6] = { 500000, 10, 0, 4500000, 0, -10 };
    const double *gt = geoTransform ? geoTransform : defaultGt;
    GDALSetGeoTransform( ds, const_cast<double *>( gt ) );
    OGRSpatialReference srs;
    if ( srs.importFromEPSG( 32648 ) == OGRERR_NONE )
    {
        char *wkt = nullptr;
        srs.exportToWkt( &wkt );
        GDALSetProjection( ds, wkt );
        CPLFree( wkt );
    }
    if ( sarDomain && sarDomain[0] != '\0' )
        GDALSetMetadataItem( ds, sicnu::sar::kDomainKey, sarDomain, nullptr );
    if ( sarCalibration && sarCalibration[0] != '\0' )
        GDALSetMetadataItem( ds, sicnu::sar::kCalibrationKey, sarCalibration, nullptr );
    GDALRasterBandH band = GDALGetRasterBand( ds, 1 );
    if ( GDALRasterIO( band, GF_Write, 0, 0, width, height,
                       const_cast<float *>( values.data() ), width, height, GDT_Float32,
                       0, 0 ) != CE_None )
    {
        GDALClose( ds );
        return false;
    }
    GDALClose( ds );
    return true;
}

std::vector<float> readBand( const QString &path, int band = 1 )
{
    GdalDatasetWrapper ds;
    if ( !ds.open( path ) )
        return {};
    std::vector<float> out( static_cast<size_t>( ds.width() ) * ds.height() );
    if ( !ds.readBandData( band, out.data(), ds.width(), ds.height() ) )
        return {};
    return out;
}

} // namespace

TEST_CASE( "rs:sar_calibrate converts DN to sigma0 with recorded metadata",
           "[sar][operator]" )
{
    const AppInit app;
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    const QString input = tmp.filePath( "dn.tif" );
    const QString output = tmp.filePath( "sigma0.tif" );

    // DN = 4 everywhere; A = 2 → sigma0 = 16/4 = 4.0 linear, 6.0206 dB.
    REQUIRE( writeRaster( input, std::vector<float>( 16, 4.0f ), 4, 4 ) );

    auto op = RSOperatorRegistry::instance().create( "rs:sar_calibrate" );
    REQUIRE( op != nullptr );

    Json::Value params( Json::objectValue );
    params["input"] = input.toStdString();
    params["output"] = output.toStdString();
    params["calibrationA"] = 2.0;
    params["polarizations"] = "VV";
    params["sensor"] = "IW";
    params["incidenceDeg"] = 35.0;

    RSOperatorContext ctx;
    Json::Value result = op->run( params, ctx );
    REQUIRE( result["calibration"].asString() == "sigma0" );
    REQUIRE( result["domain"].asString() == "linear_power" );

    const auto values = readBand( output );
    REQUIRE( values.size() == 16 );
    for ( float v : values )
        REQUIRE( v == Approx( 4.0f ).margin( 1e-6 ) );

    // The output carries the Platform-3.0 SAR contract for re-ingestion.
    {
        GdalDatasetWrapper ds;
        REQUIRE( ds.open( output ) );
        GDALDatasetH h = static_cast<GDALDatasetH>( ds.dataset() );
        const char *calibration = GDALGetMetadataItem( h, "SICNU_SAR_CALIBRATION", nullptr );
        const char *domain = GDALGetMetadataItem( h, "SICNU_SAR_DOMAIN", nullptr );
        const char *modality = GDALGetMetadataItem( h, "SICNU_MODALITY", nullptr );
        const char *polarizations = GDALGetMetadataItem( h, "SICNU_POLARIZATIONS", nullptr );
        const char *sensor = GDALGetMetadataItem( h, "SICNU_SENSOR", nullptr );
        REQUIRE( calibration != nullptr );
        REQUIRE( std::string( calibration ) == "sigma0" );
        REQUIRE( domain != nullptr );
        REQUIRE( std::string( domain ) == "linear_power" );
        REQUIRE( modality != nullptr );
        REQUIRE( std::string( modality ) == "sar" );
        REQUIRE( polarizations != nullptr );
        REQUIRE( std::string( polarizations ) == "VV" );
        REQUIRE( sensor != nullptr );
        REQUIRE( std::string( sensor ) == "IW" );
    }
}

TEST_CASE( "rs:sar_calibrate dB output converts nonpositive power to NoData",
           "[sar][operator]" )
{
    const AppInit app;
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    const QString input = tmp.filePath( "dn.tif" );
    const QString output = tmp.filePath( "sigma0_db.tif" );

    // DN values 0, 2, 4, 8 → sigma0 (A=1): 0, 4, 16, 64 → dB: NoData, 6.02, 12.04, 18.06.
    REQUIRE( writeRaster( input, { 0.f, 2.f, 4.f, 8.f }, 2, 2 ) );

    auto op = RSOperatorRegistry::instance().create( "rs:sar_calibrate" );
    REQUIRE( op != nullptr );
    Json::Value params( Json::objectValue );
    params["input"] = input.toStdString();
    params["output"] = output.toStdString();
    params["calibrationA"] = 1.0;
    params["outputDomain"] = "db";

    RSOperatorContext ctx;
    Json::Value result = op->run( params, ctx );
    REQUIRE( result["domain"].asString() == "db" );

    const auto values = readBand( output );
    REQUIRE( values.size() == 4 );
    REQUIRE( std::isnan( values[0] ) );                       // 0 power → NoData
    REQUIRE( values[1] == Approx( 6.0206f ).margin( 1e-3 ) );
    REQUIRE( values[2] == Approx( 12.0412f ).margin( 1e-3 ) );
    REQUIRE( values[3] == Approx( 18.0618f ).margin( 1e-3 ) );
}

TEST_CASE( "rs:sar_backscatter converts sigma0 to gamma0 with constant incidence",
           "[sar][operator]" )
{
    const AppInit app;
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    const QString input = tmp.filePath( "sigma0.tif" );
    const QString output = tmp.filePath( "gamma0.tif" );

    // sigma0 = 0.25 at θ0 = 60° → gamma0 = 0.5.
    REQUIRE( writeRaster( input, std::vector<float>( 4, 0.25f ), 2, 2 ) );

    auto op = RSOperatorRegistry::instance().create( "rs:sar_backscatter" );
    REQUIRE( op != nullptr );
    Json::Value params( Json::objectValue );
    params["input"] = input.toStdString();
    params["output"] = output.toStdString();
    params["fromCalibration"] = "sigma0";
    params["toCalibration"] = "gamma0";
    params["incidenceDeg"] = 60.0;

    RSOperatorContext ctx;
    Json::Value result = op->run( params, ctx );
    REQUIRE( result["calibration"].asString() == "gamma0" );

    const auto values = readBand( output );
    REQUIRE( values.size() == 4 );
    for ( float v : values )
        REQUIRE( v == Approx( 0.5f ).margin( 1e-6 ) );
}

TEST_CASE( "rs:sar_backscatter refuses a grid-incompatible incidence raster",
           "[sar][operator][grid]" )
{
    const AppInit app;
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    const QString input = tmp.filePath( "sigma0.tif" );
    const QString output = tmp.filePath( "gamma0.tif" );
    REQUIRE( writeRaster( input, std::vector<float>( 4, 0.25f ), 2, 2 ) );

    // Incidence raster: same dimensions but NO CRS (the input carries
    // EPSG:32648) — a one-sided georeference is a blocking grid issue, not
    // something to silently attach angles from.
    const QString incidence = tmp.filePath( "incidence_nocrs.tif" );
    {
        ensureGdalInit();
        GDALDriverH driver = GDALGetDriverByName( "GTiff" );
        REQUIRE( driver != nullptr );
        GDALDatasetH ds = GDALCreate( driver, incidence.toUtf8().constData(), 2, 2, 1,
                                      GDT_Float32, nullptr );
        REQUIRE( ds != nullptr );
        const double gt[6] = { 500000, 10, 0, 4500000, 0, -10 };
        GDALSetGeoTransform( ds, const_cast<double *>( gt ) );
        std::vector<float> angles( 4, 60.0f );
        REQUIRE( GDALRasterIO( GDALGetRasterBand( ds, 1 ), GF_Write, 0, 0, 2, 2,
                               angles.data(), 2, 2, GDT_Float32, 0, 0 ) == CE_None );
        GDALClose( ds );
    }

    auto op = RSOperatorRegistry::instance().create( "rs:sar_backscatter" );
    REQUIRE( op != nullptr );
    Json::Value params( Json::objectValue );
    params["input"] = input.toStdString();
    params["output"] = output.toStdString();
    params["fromCalibration"] = "sigma0";
    params["toCalibration"] = "gamma0";
    params["incidenceRaster"] = incidence.toStdString();

    RSOperatorContext ctx;
    REQUIRE_THROWS_AS( op->run( params, ctx ), RSOperatorError );
    REQUIRE_FALSE( QFileInfo::exists( output ) );
}

TEST_CASE( "rs:sar_backscatter refuses geometry-free state conversions",
           "[sar][operator]" )
{
    const AppInit app;
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    const QString input = tmp.filePath( "sigma0.tif" );
    REQUIRE( writeRaster( input, std::vector<float>( 4, 0.25f ), 2, 2 ) );

    auto op = RSOperatorRegistry::instance().create( "rs:sar_backscatter" );
    REQUIRE( op != nullptr );
    Json::Value params( Json::objectValue );
    params["input"] = input.toStdString();
    params["output"] = tmp.filePath( "gamma0.tif" ).toStdString();
    params["fromCalibration"] = "sigma0";
    params["toCalibration"] = "gamma0";
    // No incidenceDeg, no incidenceRaster.

    RSOperatorContext ctx;
    REQUIRE_THROWS_AS( op->run( params, ctx ), RSOperatorError );
}

TEST_CASE( "rs:sar_speckle keeps a homogeneous scene at its level",
           "[sar][operator]" )
{
    const AppInit app;
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    const QString input = tmp.filePath( "flat.tif" );
    const QString output = tmp.filePath( "flat_lee.tif" );

    REQUIRE( writeRaster( input, std::vector<float>( 64, 2.5f ), 8, 8 ) );

    auto op = RSOperatorRegistry::instance().create( "rs:sar_speckle" );
    REQUIRE( op != nullptr );
    Json::Value params( Json::objectValue );
    params["input"] = input.toStdString();
    params["output"] = output.toStdString();
    params["method"] = "lee";
    params["kernelSize"] = 3;
    params["noiseVariance"] = 0.25;

    RSOperatorContext ctx;
    Json::Value result = op->run( params, ctx );
    REQUIRE( result["bands"].asInt() == 1 );

    const auto values = readBand( output );
    REQUIRE( values.size() == 64 );
    // Lee of a homogeneous window = the window mean ( speckle filter identity ).
    for ( float v : values )
        REQUIRE( v == Approx( 2.5f ).margin( 1e-4 ) );
}

TEST_CASE( "rs:sar_speckle rejects negative band indices instead of treating them as all-bands",
           "[sar][operator]" )
{
    const AppInit app;
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    const QString input = tmp.filePath( "negative_band.tif" );
    const QString output = tmp.filePath( "negative_band_out.tif" );
    REQUIRE( writeRaster( input, std::vector<float>( 16, 1.5f ), 4, 4 ) );

    auto op = RSOperatorRegistry::instance().create( "rs:sar_speckle" );
    REQUIRE( op != nullptr );
    Json::Value params( Json::objectValue );
    params["input"] = input.toStdString();
    params["output"] = output.toStdString();
    params["band"] = -1;

    RSOperatorContext ctx;
    REQUIRE_THROWS_AS( op->run( params, ctx ), RSOperatorError );
    REQUIRE_FALSE( QFileInfo::exists( output ) );
}

TEST_CASE( "rs:sar_speckle filters every band with band=0", "[sar][operator]" )
{
    const AppInit app;
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    const QString input = tmp.filePath( "two_band.tif" );
    const QString output = tmp.filePath( "two_band_lee.tif" );

    // Two-band raster: band 1 is homogeneous (the Frost identity case), while
    // band 2 is a checkerboard whose interior weighted means are known.
    {
        ensureGdalInit();
        GDALDriverH driver = GDALGetDriverByName( "GTiff" );
        REQUIRE( driver != nullptr );
        GDALDatasetH h = GDALCreate( driver, input.toUtf8().constData(), 6, 6, 2, GDT_Float32, nullptr );
        REQUIRE( h != nullptr );
        std::vector<float> b1( 36, 4.0f );
        std::vector<float> b2( 36 );
        for ( int y = 0; y < 6; ++y )
            for ( int x = 0; x < 6; ++x )
                b2[static_cast<size_t>( y ) * 6 + x] = ( ( x + y ) % 2 == 0 ) ? 9.0f : 1.0f;
        REQUIRE( GDALRasterIO( GDALGetRasterBand( h, 1 ), GF_Write, 0, 0, 6, 6, b1.data(), 6, 6,
                               GDT_Float32, 0, 0 ) == CE_None );
        REQUIRE( GDALRasterIO( GDALGetRasterBand( h, 2 ), GF_Write, 0, 0, 6, 6, b2.data(), 6, 6,
                               GDT_Float32, 0, 0 ) == CE_None );
        GDALClose( h );
    }

    auto op = RSOperatorRegistry::instance().create( "rs:sar_speckle" );
    REQUIRE( op != nullptr );
    Json::Value params( Json::objectValue );
    params["input"] = input.toStdString();
    params["output"] = output.toStdString();
    params["method"] = "frost";
    params["band"] = 0;
    params["dampingFactor"] = 2.0; // pinned so the analytic oracle below is exact

    RSOperatorContext ctx;
    Json::Value result = op->run( params, ctx );
    REQUIRE( result["bands"].asInt() == 2 );

    const auto band1 = readBand( output, 1 );
    const auto band2 = readBand( output, 2 );
    REQUIRE( band1.size() == 36 );
    REQUIRE( band2.size() == 36 );
    for ( float v : band1 )
        REQUIRE( v == Approx( 4.0f ).margin( 1e-4 ) );
    // Interior checkerboard cells have population variance 15.802469 in a
    // 3x3 Frost window. Their means (and hence CV²) depend on centre parity:
    // high-centre windows have mean 49/9 and low-centre windows 41/9. With
    // damping 2.0, applying exp(-damping·distance·CV²) over the high/low
    // neighbour positions gives these independent weighted means.
    REQUIRE( band2[3 * 6 + 3] == Approx( 5.62315521f ).margin( 2e-4 ) );
    REQUIRE( band2[3 * 6 + 2] == Approx( 3.98669995f ).margin( 2e-4 ) );
    REQUIRE( band2[3 * 6 + 3] != Approx( 9.0f ).margin( 1e-6 ) );
    REQUIRE( band2[3 * 6 + 2] != Approx( 1.0f ).margin( 1e-6 ) );
}

TEST_CASE( "rs:sar_ratio computes the analytic log-ratio", "[sar][operator]" )
{
    const AppInit app;
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    const QString a = tmp.filePath( "a.tif" );
    const QString b = tmp.filePath( "b.tif" );
    const QString output = tmp.filePath( "ratio.tif" );

    // Powers 0.5 and 2.0 → log-ratio = 10·log10(0.25) ≈ −6.02 dB.
    REQUIRE( writeRaster( a, std::vector<float>( 4, 0.5f ), 2, 2 ) );
    REQUIRE( writeRaster( b, std::vector<float>( 4, 2.0f ), 2, 2 ) );

    auto op = RSOperatorRegistry::instance().create( "rs:sar_ratio" );
    REQUIRE( op != nullptr );
    Json::Value params( Json::objectValue );
    params["inputA"] = a.toStdString();
    params["inputB"] = b.toStdString();
    params["output"] = output.toStdString();
    params["outputType"] = "log_ratio";

    RSOperatorContext ctx;
    Json::Value result = op->run( params, ctx );
    REQUIRE( result["outputType"].asString() == "log_ratio" );

    const auto values = readBand( output );
    for ( float v : values )
        REQUIRE( v == Approx( -6.0206f ).margin( 1e-3 ) );
}

TEST_CASE( "rs:sar_ratio refuses mismatched grids", "[sar][operator]" )
{
    const AppInit app;
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    const QString a = tmp.filePath( "a.tif" );
    const QString b = tmp.filePath( "b.tif" );
    REQUIRE( writeRaster( a, std::vector<float>( 4, 1.0f ), 2, 2 ) );
    REQUIRE( writeRaster( b, std::vector<float>( 9, 1.0f ), 3, 3 ) );

    auto op = RSOperatorRegistry::instance().create( "rs:sar_ratio" );
    REQUIRE( op != nullptr );
    Json::Value params( Json::objectValue );
    params["inputA"] = a.toStdString();
    params["inputB"] = b.toStdString();
    params["output"] = tmp.filePath( "ratio.tif" ).toStdString();

    RSOperatorContext ctx;
    REQUIRE_THROWS_AS( op->run( params, ctx ), RSOperatorError );
}

TEST_CASE( "rs:sar_ratio and rs:sar_change refuse same-size shifted grids",
           "[sar][operator][grid]" )
{
    const AppInit app;
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    const QString a = tmp.filePath( "a.tif" );
    const QString b = tmp.filePath( "b.tif" );
    const double shiftedGt[6] = { 500010, 10, 0, 4500000, 0, -10 };
    REQUIRE( writeRaster( a, std::vector<float>( 4, 1.0f ), 2, 2 ) );
    REQUIRE( writeRaster( b, std::vector<float>( 4, 1.0f ), 2, 2, shiftedGt ) );

    Json::Value params( Json::objectValue );
    params["inputA"] = a.toStdString();
    params["inputB"] = b.toStdString();

    {
        auto op = RSOperatorRegistry::instance().create( "rs:sar_ratio" );
        REQUIRE( op != nullptr );
        params["output"] = tmp.filePath( "ratio.tif" ).toStdString();
        RSOperatorContext ctx;
        REQUIRE_THROWS_AS( op->run( params, ctx ), RSOperatorError );
    }
    {
        auto op = RSOperatorRegistry::instance().create( "rs:sar_change" );
        REQUIRE( op != nullptr );
        params["output"] = tmp.filePath( "change.tif" ).toStdString();
        RSOperatorContext ctx;
        REQUIRE_THROWS_AS( op->run( params, ctx ), RSOperatorError );
    }
}

TEST_CASE( "rs:sar_ratio and rs:sar_change refuse declared dB with default inputDomain",
           "[sar][operator][domain]" )
{
    const AppInit app;
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    const QString a = tmp.filePath( "a.tif" );
    const QString b = tmp.filePath( "b.tif" );
    REQUIRE( writeRaster( a, std::vector<float>( 4, 1.0f ), 2, 2, nullptr, "db" ) );
    REQUIRE( writeRaster( b, std::vector<float>( 4, 1.0f ), 2, 2, nullptr, "db" ) );

    auto refuseDefaultDomain = [&]( const char *operatorId, const char *outName,
                                    bool setLinearPower ) {
        auto op = RSOperatorRegistry::instance().create( operatorId );
        REQUIRE( op != nullptr );
        Json::Value params( Json::objectValue );
        params["inputA"] = a.toStdString();
        params["inputB"] = b.toStdString();
        params["output"] = tmp.filePath( outName ).toStdString();
        if ( setLinearPower )
            params["inputDomain"] = "linear_power";
        RSOperatorContext ctx;
        REQUIRE_THROWS_AS( op->run( params, ctx ), RSOperatorError );
    };

    refuseDefaultDomain( "rs:sar_ratio", "ratio_omit.tif", false );
    refuseDefaultDomain( "rs:sar_ratio", "ratio_linear.tif", true );
    refuseDefaultDomain( "rs:sar_change", "change_omit.tif", false );
    refuseDefaultDomain( "rs:sar_change", "change_linear.tif", true );

    // Either input declaring dB is enough to refuse.
    const QString linearOnly = tmp.filePath( "linear.tif" );
    REQUIRE( writeRaster( linearOnly, std::vector<float>( 4, 1.0f ), 2, 2 ) );
    auto op = RSOperatorRegistry::instance().create( "rs:sar_ratio" );
    REQUIRE( op != nullptr );
    Json::Value params( Json::objectValue );
    params["inputA"] = a.toStdString();
    params["inputB"] = linearOnly.toStdString();
    params["output"] = tmp.filePath( "ratio_either.tif" ).toStdString();
    RSOperatorContext ctx;
    REQUIRE_THROWS_AS( op->run( params, ctx ), RSOperatorError );
}

TEST_CASE( "rs:sar_ratio and rs:sar_change accept explicit inputDomain=db",
           "[sar][operator][domain]" )
{
    const AppInit app;
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );

    // 10·log10(0.5) and 10·log10(2) → log-ratio = 10·log10(0.25) ≈ −6.02 dB.
    const QString a = tmp.filePath( "a_db.tif" );
    const QString b = tmp.filePath( "b_db.tif" );
    REQUIRE( writeRaster( a, std::vector<float>( 4, -3.0103f ), 2, 2, nullptr, "db" ) );
    REQUIRE( writeRaster( b, std::vector<float>( 4, 3.0103f ), 2, 2, nullptr, "db" ) );

    {
        auto op = RSOperatorRegistry::instance().create( "rs:sar_ratio" );
        REQUIRE( op != nullptr );
        Json::Value params( Json::objectValue );
        params["inputA"] = a.toStdString();
        params["inputB"] = b.toStdString();
        params["output"] = tmp.filePath( "ratio.tif" ).toStdString();
        params["inputDomain"] = "db";
        params["outputType"] = "log_ratio";
        RSOperatorContext ctx;
        Json::Value result = op->run( params, ctx );
        REQUIRE( result["outputType"].asString() == "log_ratio" );
        const auto values = readBand( tmp.filePath( "ratio.tif" ) );
        REQUIRE( values.size() == 4 );
        for ( float v : values )
            REQUIRE( v == Approx( -6.0206f ).margin( 1e-3 ) );
    }

    {
        auto op = RSOperatorRegistry::instance().create( "rs:sar_change" );
        REQUIRE( op != nullptr );
        Json::Value params( Json::objectValue );
        params["inputA"] = a.toStdString();
        params["inputB"] = b.toStdString();
        params["output"] = tmp.filePath( "change.tif" ).toStdString();
        params["inputDomain"] = "db";
        params["thresholdMethod"] = "manual";
        params["threshold"] = 3.0;
        RSOperatorContext ctx;
        Json::Value result = op->run( params, ctx );
        REQUIRE( result["evaluatedPixels"].asInt() == 4 );
        REQUIRE( result["changedPixels"].asInt() == 4 );
    }
}

TEST_CASE( "rs:sar_texture derives one band per requested measure",
           "[sar][operator]" )
{
    const AppInit app;
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    const QString input = tmp.filePath( "tex.tif" );
    const QString output = tmp.filePath( "tex_out.tif" );

    // Spatially NON-STATIONARY fixture: the left half (x < 4) is a
    // checkerboard, the right half (x >= 4) is uniform. A periodic full-frame
    // checkerboard is invariant under window size and window position — every
    // interior window sees identical statistics, so a windowing regression
    // (wrong offsets, wrong extent) cannot fail. Here the three probe
    // positions below have distinct exact oracles (9 / 6 / 0), so both the
    // window placement and the window extent are observable.
    std::vector<float> values( 48 );
    for ( int y = 0; y < 6; ++y )
        for ( int x = 0; x < 8; ++x )
            values[y * 8 + x] = x < 4
                                    ? ( ( ( x + y ) % 2 == 0 ) ? 1.0f : 3.0f )
                                    : 1.0f;
    REQUIRE( writeRaster( input, values, 8, 6 ) );

    auto op = RSOperatorRegistry::instance().create( "rs:sar_texture" );
    REQUIRE( op != nullptr );
    Json::Value params( Json::objectValue );
    params["input"] = input.toStdString();
    params["output"] = output.toStdString();
    params["windowSize"] = 3;
    params["quantLevels"] = 4;
    Json::Value measures( Json::arrayValue );
    measures.append( "contrast" );
    measures.append( "homogeneity" );
    params["measures"] = measures;

    RSOperatorContext ctx;
    Json::Value result = op->run( params, ctx );
    REQUIRE( result["bands"].asInt() == 2 );
    REQUIRE( result["measures"].size() == 2 );

    // Exact GLCM oracles at three window positions (default direction is
    // horizontal, displacement 1; quantization is per-window over [1,3] →
    // levels {0,3}, a full checkerboard pair population puts symmetric mass
    // 1/4 on each of the four populated entries):
    //
    // (1,2): window fully inside the checkerboard — every horizontal pair
    //        connects 0↔3 (distance 3) → contrast = Σ d²·p = 9·(4·0.25) = 9.
    // (3,2): boundary window spanning x ∈ [2,4], rows
    //        [3,1,1] / [1,3,1] / [3,1,1] — 4 of the 6 ordered horizontal
    //        pairs are mixed (symmetric mass ratio 8/12) → contrast
    //        = 9·(8/12) = 6 exactly. A wrong-size or wrongly-centered window
    //        moves this value.
    // (5,2): window fully inside the uniform half — degenerate window
    //        contract: contrast is exactly 0.
    const auto contrast = readBand( output, 1 );
    REQUIRE( contrast[2 * 8 + 1] == Approx( 9.0f ).epsilon( 0.05f ) );
    REQUIRE( contrast[2 * 8 + 3] == Approx( 6.0f ).epsilon( 0.05f ) );
    REQUIRE( contrast[2 * 8 + 5] == Approx( 0.0f ).margin( 1e-6 ) );
    // Position dependence made explicit: the three probes must pairwise
    // differ — the statistics are a function of where the window sits.
    REQUIRE( contrast[2 * 8 + 1] != Approx( contrast[2 * 8 + 5] ).margin( 1e-3 ) );
    REQUIRE( contrast[2 * 8 + 3] != Approx( contrast[2 * 8 + 1] ).margin( 1e-3 ) );
}

TEST_CASE( "rs:sar_terrain_flatten is the identity on flat DEMs",
           "[sar][operator]" )
{
    const AppInit app;
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    const QString input = tmp.filePath( "sigma0.tif" );
    const QString dem = tmp.filePath( "dem.tif" );
    const QString output = tmp.filePath( "gamma0.tif" );

    REQUIRE( writeRaster( input, std::vector<float>( 16, 0.4f ), 4, 4 ) );
    REQUIRE( writeRaster( dem, std::vector<float>( 16, 100.0f ), 4, 4 ) );

    auto op = RSOperatorRegistry::instance().create( "rs:sar_terrain_flatten" );
    REQUIRE( op != nullptr );
    Json::Value params( Json::objectValue );
    params["input"] = input.toStdString();
    params["output"] = output.toStdString();
    params["dem"] = dem.toStdString();
    params["incidenceDeg"] = 35.0;
    params["demUnit"] = "meters";

    RSOperatorContext ctx;
    Json::Value result = op->run( params, ctx );
    REQUIRE( result["calibration"].asString() == "gamma0" );
    REQUIRE( result["bands"].asInt() == 2 );
    REQUIRE( result["maskBand"].asInt() == 2 );

    GdalDatasetWrapper out;
    REQUIRE( out.open( output ) );
    REQUIRE( out.bandCount() == 2 );

    const Json::Value schema = op->schema();
    REQUIRE( schema["outputs"]["bands"]["default"].asInt() == 2 );
    REQUIRE( schema["outputs"]["maskBand"]["default"].asInt() == 2 );
    const std::string layout = schema["outputs"]["layout"]["default"].asString();
    REQUIRE( layout.find( "gamma0" ) != std::string::npos );
    REQUIRE( layout.find( "validity mask" ) != std::string::npos );
    REQUIRE( schema["outputs"]["output"]["description"].asString().find( "validity mask" )
             != std::string::npos );

    const Json::Value meta = op->metadata();
    const std::string purpose = meta["purpose"].asString();
    REQUIRE( purpose.find( "single-band" ) == std::string::npos );
    REQUIRE( purpose.find( "gamma0" ) != std::string::npos );
    REQUIRE( purpose.find( "validity mask" ) != std::string::npos );
    bool sawThreeBandHint = false;
    for ( const Json::Value &hint : meta["workflowHints"] )
    {
        const std::string s = hint.asString();
        if ( s.find( "rs:sar_terrain_correction" ) != std::string::npos
             && s.find( "3-band" ) != std::string::npos )
            sawThreeBandHint = true;
    }
    REQUIRE( sawThreeBandHint );
    bool sawTwoBandLimit = false;
    for ( const Json::Value &lim : meta["limitations"] )
    {
        const std::string s = lim.asString();
        if ( s.find( "two bands" ) != std::string::npos
             && s.find( "validity mask" ) != std::string::npos )
            sawTwoBandLimit = true;
    }
    REQUIRE( sawTwoBandLimit );

    // Flat facets keep thetaI == theta0 → the flattening ratio is exactly 1.
    const auto values = readBand( output );
    for ( float v : values )
        REQUIRE( v == Approx( 0.4f ).margin( 1e-5 ) );
    const auto mask = readBand( output, 2 );
    REQUIRE( mask.size() == 16 );
    for ( float v : mask )
        REQUIRE( v == Approx( 1.0f ).margin( 1e-5 ) );
}

TEST_CASE( "rs:sar_terrain_flatten geometry consumes the look azimuth, not the flight heading",
           "[sar][rtc][regression]" )
{
    // A west-looking (heading 0 + right → look azimuth 90°, antenna west of
    // the scene) flattening over an east–west ramp. The closed form for the
    // facet is cosθi = cosα·cosθ0 + sinα·sinθ0·cos(β − φ_from) with
    // φ_from = lookAzimuth + 180 = 270°, so the flank sloping down TOWARD
    // the antenna (β = 270°) gives θi = θ0 − α and the opposite flank
    // (β = 90°) θi = θ0 + α. The pre-fix kernel fed the flight heading
    // (0°) — cos(β − 0°) = 0 for both flanks, rotating RTC by 90°.
    const AppInit app;
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );

    constexpr int kW = 12;
    constexpr int kH = 10;
    constexpr float kSigma0 = 0.5f;
    constexpr double kIncidence = 30.0;

    auto runFlatten = [&]( const QString &demPath, const QString &output ) {
        auto op = RSOperatorRegistry::instance().create( "rs:sar_terrain_flatten" );
        REQUIRE( op != nullptr );
        Json::Value params( Json::objectValue );
        params["input"] = tmp.filePath( "sigma0.tif" ).toStdString();
        params["output"] = output.toStdString();
        params["dem"] = demPath.toStdString();
        params["incidenceDeg"] = kIncidence;
        params["headingDeg"] = 0.0;
        params["lookDirection"] = "right";
        params["demUnit"] = "meters";
        RSOperatorContext ctx;
        REQUIRE_NOTHROW( op->run( params, ctx ) );
    };

    std::vector<float> sigma0( static_cast<size_t>( kW ) * kH, kSigma0 );
    REQUIRE( writeRaster( tmp.filePath( "sigma0.tif" ), sigma0, kW, kH ) );

    // DEM z = 0.3·x: rises eastward, downslope aspect β = 270° (west,
    // toward the antenna) → θi = θ0 − α, gain < 1.
    std::vector<float> demToward( static_cast<size_t>( kW ) * kH );
    for ( int y = 0; y < kH; ++y )
        for ( int x = 0; x < kW; ++x )
            demToward[static_cast<size_t>( y ) * kW + x] = static_cast<float>( 0.3 * x );
    REQUIRE( writeRaster( tmp.filePath( "dem_toward.tif" ), demToward, kW, kH ) );

    // DEM z = −0.3·x: downslope aspect β = 90° (east, away) → θi = θ0 + α.
    std::vector<float> demAway( static_cast<size_t>( kW ) * kH );
    for ( int y = 0; y < kH; ++y )
        for ( int x = 0; x < kW; ++x )
            demAway[static_cast<size_t>( y ) * kW + x] = static_cast<float>( -0.3 * x );
    REQUIRE( writeRaster( tmp.filePath( "dem_away.tif" ), demAway, kW, kH ) );

    runFlatten( tmp.filePath( "dem_toward.tif" ), tmp.filePath( "gamma_toward.tif" ) );
    runFlatten( tmp.filePath( "dem_away.tif" ), tmp.filePath( "gamma_away.tif" ) );

    // writeRaster stamps 10 m cells, so the ramp gradient is 0.3 per pixel
    // = 0.03 per metre (the Horn denominator is metres).
    const double alpha = std::atan( 0.3 / 10.0 );
    const double theta0 = kIncidence * M_PI / 180.0;
    // #1146: the terrain-flattening factor is the projected-area RTC ratio
    // sinθi/sinθ0 (Ulander 1996 / Small 2011 eq. 5) — the same factor
    // rs:sar_geocode stamps — NOT the optical cosθ0/cosθi illumination
    // correction this oracle previously pinned.
    const double expectedToward = kSigma0 * std::sin( theta0 - alpha ) / std::sin( theta0 );
    const double expectedAway = kSigma0 * std::sin( theta0 + alpha ) / std::sin( theta0 );
    // The two flanks are physically distinct; a look/heading mixup collapses
    // both to cos(β) = 0 (gain ≈ 1.0), between these two answers.
    REQUIRE( expectedToward == Approx( 0.4738 ).margin( 1e-3 ) );
    REQUIRE( expectedAway == Approx( 0.5257 ).margin( 1e-3 ) );

    // Interior columns carry the exact Horn gradient; replicate-halo border
    // columns halve it, so only x ∈ [1, kW−2] is pinned.
    const auto gammaToward = readBand( tmp.filePath( "gamma_toward.tif" ) );
    REQUIRE( gammaToward.size() == sigma0.size() );
    for ( int y = 0; y < kH; ++y )
        for ( int x = 1; x < kW - 1; ++x )
            REQUIRE( gammaToward[static_cast<size_t>( y ) * kW + x] ==
                     Approx( expectedToward ).margin( 1e-4 ) );

    const auto gammaAway = readBand( tmp.filePath( "gamma_away.tif" ) );
    REQUIRE( gammaAway.size() == sigma0.size() );
    for ( int y = 0; y < kH; ++y )
        for ( int x = 1; x < kW - 1; ++x )
            REQUIRE( gammaAway[static_cast<size_t>( y ) * kW + x] ==
                     Approx( expectedAway ).margin( 1e-4 ) );
}

TEST_CASE( "rs:sar_terrain_flatten returns a homogeneous sloped target to its flat value",
           "[sar][rtc][regression]" )
{
    // #1146 slope-invariance oracle. A homogeneous distributed target over
    // sloped terrain is DELIVERED over-bright/under-bright on the map grid:
    // σ⁰_del = σ⁰_true·sinθ0/sinθi (same power packed into the facet's
    // ellipsoid footprint; fore-slope θi<θ0 over-bright). Feeding exactly
    // that, the RTC factor sinθi/sinθ0 must return σ⁰_true on every flank.
    // The optical cosθ0/cosθi form previously applied returns
    // σ⁰_true·(sinθ0/sinθi)·(cosθ0/cosθi) — 0.752·σ⁰_true on the 20°
    // fore-slope at θ0=35° and 0.434·σ⁰_true on the 25° back flank (the
    // forms coincide only at θi=θ0 and θi=90°−θ0, hence the asymmetric
    // slopes: a 20° back flank would sit exactly on the 55° coincidence).
    const AppInit app;
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );

    constexpr int kW = 12;
    constexpr int kH = 10;
    constexpr double kSigmaTrue = 0.4;
    constexpr double kIncidence = 35.0;
    constexpr double kSlopeTowardDeg = 20.0;
    constexpr double kSlopeAwayDeg = 25.0;

    const double theta0 = kIncidence * M_PI / 180.0;
    const double thetaIn = ( kIncidence - kSlopeTowardDeg ) * M_PI / 180.0;
    const double thetaOut = ( kIncidence + kSlopeAwayDeg ) * M_PI / 180.0;
    const double sigmaToward = kSigmaTrue * std::sin( theta0 ) / std::sin( thetaIn );
    const double sigmaAway = kSigmaTrue * std::sin( theta0 ) / std::sin( thetaOut );

    auto runFlatten = [&]( const QString &demPath, double risePerPix, double sigma0,
                           const QString &output ) {
        std::vector<float> dem( static_cast<size_t>( kW ) * kH );
        for ( int y = 0; y < kH; ++y )
            for ( int x = 0; x < kW; ++x )
                dem[static_cast<size_t>( y ) * kW + x] = static_cast<float>( risePerPix * x );
        REQUIRE( writeRaster( demPath, dem, kW, kH ) );
        REQUIRE( writeRaster( tmp.filePath( "sigma0.tif" ),
                              std::vector<float>( static_cast<size_t>( kW ) * kH,
                                                  static_cast<float>( sigma0 ) ),
                              kW, kH ) );
        auto op = RSOperatorRegistry::instance().create( "rs:sar_terrain_flatten" );
        REQUIRE( op != nullptr );
        Json::Value params( Json::objectValue );
        params["input"] = tmp.filePath( "sigma0.tif" ).toStdString();
        params["output"] = output.toStdString();
        params["dem"] = demPath.toStdString();
        params["incidenceDeg"] = kIncidence;
        params["headingDeg"] = 0.0;
        params["lookDirection"] = "right";
        params["demUnit"] = "meters";
        RSOperatorContext ctx;
        REQUIRE_NOTHROW( op->run( params, ctx ) );
    };

    // East–west ramps, look azimuth 90° (antenna west; see the look-azimuth
    // test above for the facet geometry derivation). 10 m cells: per-pixel
    // rise realizes the ramp under Horn.
    const double riseToward = std::tan( kSlopeTowardDeg * M_PI / 180.0 ) * 10.0;
    const double riseAway = -std::tan( kSlopeAwayDeg * M_PI / 180.0 ) * 10.0;
    runFlatten( tmp.filePath( "dem_toward20.tif" ), riseToward, sigmaToward,
                tmp.filePath( "gamma_toward20.tif" ) );
    runFlatten( tmp.filePath( "dem_away25.tif" ), riseAway, sigmaAway,
                tmp.filePath( "gamma_away25.tif" ) );

    // Both flanks must land on the SAME flat-area value σ⁰_true (the
    // flat-DEM case is the identity, already pinned by the flat tests).
    // Interior columns only (replicate-halo borders halve the gradient).
    const auto gammaToward = readBand( tmp.filePath( "gamma_toward20.tif" ) );
    const auto gammaAway = readBand( tmp.filePath( "gamma_away25.tif" ) );
    REQUIRE( gammaToward.size() == static_cast<size_t>( kW ) * kH );
    REQUIRE( gammaAway.size() == static_cast<size_t>( kW ) * kH );
    for ( int y = 0; y < kH; ++y )
        for ( int x = 1; x < kW - 1; ++x )
        {
            INFO( "toward flank (" << x << "," << y << ") = "
                  << gammaToward[static_cast<size_t>( y ) * kW + x] );
            REQUIRE( gammaToward[static_cast<size_t>( y ) * kW + x] ==
                     Approx( kSigmaTrue ).epsilon( 1e-4 ) );
            INFO( "away flank (" << x << "," << y << ") = "
                  << gammaAway[static_cast<size_t>( y ) * kW + x] );
            REQUIRE( gammaAway[static_cast<size_t>( y ) * kW + x] ==
                     Approx( kSigmaTrue ).epsilon( 1e-4 ) );
        }
}

TEST_CASE( "rs:sar_terrain_flatten refuses mismatched DEM grids", "[sar][operator]" )
{
    const AppInit app;
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    const QString input = tmp.filePath( "sigma0.tif" );
    const QString dem = tmp.filePath( "dem.tif" );
    REQUIRE( writeRaster( input, std::vector<float>( 4, 0.4f ), 2, 2 ) );
    REQUIRE( writeRaster( dem, std::vector<float>( 9, 100.0f ), 3, 3 ) );

    auto op = RSOperatorRegistry::instance().create( "rs:sar_terrain_flatten" );
    REQUIRE( op != nullptr );
    Json::Value params( Json::objectValue );
    params["input"] = input.toStdString();
    params["output"] = tmp.filePath( "gamma0.tif" ).toStdString();
    params["dem"] = dem.toStdString();

    RSOperatorContext ctx;
    REQUIRE_THROWS_AS( op->run( params, ctx ), RSOperatorError );
}

TEST_CASE( "rs:sar_change derives a change mask from a planted dB shift",
           "[sar][operator]" )
{
    const AppInit app;
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    const QString a = tmp.filePath( "before.tif" );
    const QString b = tmp.filePath( "after.tif" );
    const QString output = tmp.filePath( "change.tif" );

    // Half the pixels change by +6 dB (factor 4 in power), half stay.
    std::vector<float> before( 16, 1.0f );
    std::vector<float> after( 16, 1.0f );
    for ( int i = 0; i < 8; ++i )
        after[i] = 4.0f;
    REQUIRE( writeRaster( a, before, 4, 4 ) );
    REQUIRE( writeRaster( b, after, 4, 4 ) );

    auto op = RSOperatorRegistry::instance().create( "rs:sar_change" );
    REQUIRE( op != nullptr );
    Json::Value params( Json::objectValue );
    params["inputA"] = a.toStdString();
    params["inputB"] = b.toStdString();
    params["output"] = output.toStdString();
    params["thresholdMethod"] = "manual";
    params["threshold"] = 3.0; // dB; changed pixels sit at |ΔdB| ≈ 6.02

    RSOperatorContext ctx;
    Json::Value result = op->run( params, ctx );
    const int changed = result["changedPixels"].asInt();
    const int evaluated = result["evaluatedPixels"].asInt();
    REQUIRE( evaluated == 16 );
    REQUIRE( changed == 8 );
}

// ---------------------------------------------------------------------------
// rs:sar_terrain_masks product=local_incidence_orbit (Scientific Algorithms
// 7.0): per-pixel incidence from the declared orbit contract.
// ---------------------------------------------------------------------------

TEST_CASE( "rs:sar_terrain_masks local_incidence_orbit: analytic incidence from a circular orbit",
           "[sar][orbit][operator][e2e]" )
{
    const AppInit app;
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );

    // Synthetic circular equatorial orbit (same anchor orbit as
    // test_sar_orbit.cpp): P(t) = R(cos wt, sin wt, 0).
    constexpr double kR = 7000000.0;
    constexpr double kOmega = 2.0 * M_PI / 5880.0;
    constexpr double kA = 6378137.0;
    constexpr double kNadirRange = kR - kA;

    // 8 columns x 4 rows; 30 m slant-range samples; PRF 100 Hz; scene start
    // at t = 30 s. Range gate starts 90 m (3 samples) BEFORE the nadir
    // distance, so column 3 is the nadir column.
    constexpr int kW = 8;
    constexpr int kH = 4;
    // Realistic range sample clock: 30 m of slant range per sample.
    constexpr double kRangeRate = 299792458.0 / ( 2.0 * 30.0 ); // samples per second
    constexpr double kHalfLightSpeed = 299792458.0 / 2.0;
    constexpr double kPrf = 100.0;
    constexpr double kAzStart = 30.0;
    const double rangeStart = kNadirRange - 90.0;

    sicnu::sar::OrbitSegment orbit;
    {
        QStringList records;
        for ( int i = 0; i <= 6; ++i )
        {
            const double t = 10.0 * i;
            const double phase = kOmega * t;
            records << QString::number( t, 'g', 17 ) + ";" + QString::number( kR * std::cos( phase ), 'g', 17 )
                           + ";" + QString::number( kR * std::sin( phase ), 'g', 17 ) + ";0;"
                           + QString::number( -kR * kOmega * std::sin( phase ), 'g', 17 ) + ";"
                           + QString::number( kR * kOmega * std::cos( phase ), 'g', 17 ) + ";0";
        }
        REQUIRE( sicnu::sar::parseOrbitStates( records.join( QLatin1Char( '|' ) ), &orbit ) );
    }

    const QString dem = tmp.filePath( "dem.tif" );
    {
        ensureGdalInit();
        GDALDriverH driver = GDALGetDriverByName( "GTiff" );
        REQUIRE( driver != nullptr );
        GDALDatasetH ds = GDALCreate( driver, dem.toUtf8().constData(), kW, kH, 1,
                                      GDT_Float32, nullptr );
        REQUIRE( ds != nullptr );
        std::vector<float> flat( static_cast<size_t>( kW ) * kH, 0.0f ); // h = 0 shell
        GDALRasterBandH band = GDALGetRasterBand( ds, 1 );
        REQUIRE( GDALRasterIO( band, GF_Write, 0, 0, kW, kH, flat.data(), kW, kH,
                               GDT_Float32, 0, 0 ) == CE_None );
        auto setState = [&]( const char *key, const QString &value ) {
            GDALSetMetadataItem( ds, key, value.toUtf8().constData(), nullptr );
        };
        QStringList records;
        for ( int i = 0; i <= 6; ++i )
        {
            const double t = 10.0 * i;
            const double phase = kOmega * t;
            records << QString::number( t, 'g', 17 ) + ";" + QString::number( kR * std::cos( phase ), 'g', 17 )
                           + ";" + QString::number( kR * std::sin( phase ), 'g', 17 ) + ";0;"
                           + QString::number( -kR * kOmega * std::sin( phase ), 'g', 17 ) + ";"
                           + QString::number( kR * kOmega * std::cos( phase ), 'g', 17 ) + ";0";
        }
        setState( "SICNU_SAR_ORBIT_STATES", records.join( QLatin1Char( '|' ) ) );
        setState( "SICNU_SAR_AZIMUTH_START_UTC", QString::number( kAzStart, 'g', 17 ) );
        setState( "SICNU_SAR_PRF", QString::number( kPrf, 'g', 17 ) );
        setState( "SICNU_SAR_RANGE_RATE", QString::number( kRangeRate, 'g', 17 ) );
        setState( "SICNU_SAR_RANGE_WINDOW",
                  QString::number( rangeStart / kHalfLightSpeed, 'g', 17 ) + ";"
                      + QString::number( ( rangeStart + ( kW - 1 ) * 30.0 ) / kHalfLightSpeed, 'g', 17 ) );
        GDALClose( ds );
    }

    auto op = RSOperatorRegistry::instance().create( "rs:sar_terrain_masks" );
    REQUIRE( op != nullptr );
    Json::Value params( Json::objectValue );
    params["dem"] = dem.toStdString();
    params["output"] = tmp.filePath( "inc_orbit.tif" ).toStdString();
    params["product"] = "local_incidence_orbit";
    RSOperatorContext ctx;
    Json::Value result;
    REQUIRE_NOTHROW( result = op->run( params, ctx ) );
    REQUIRE( result["geolocatedPixels"].asUInt64() == 20ULL ); // 5 columns x 4 rows

    const auto values = readBand( tmp.filePath( "inc_orbit.tif" ) );
    REQUIRE( values.size() == static_cast<size_t>( kW ) * kH );
    for ( int r = 0; r < kH; ++r )
    {
        for ( int c = 0; c < kW; ++c )
        {
            const float v = values[static_cast<size_t>( r ) * kW + c];
            if ( c < 3 )
            {
                // Ranges shorter than the nadir distance never reach the
                // height shell: typed NoData, never a fabricated angle.
                REQUIRE( std::isnan( v ) );
                continue;
            }
            // Near-equatorial ground points: the analytic equatorial
            // triangle cos(theta_i) = (R^2 - a^2 - rho^2) / (2 a rho).
            // The ground point is not exactly on the equator (in-plane
            // off-nadir is a latitude offset), so the spherical-approx
            // anchor carries an O(1e-4 deg) ellipsoidal residual — the
            // exact analytic incidence pins live in test_sar_orbit.cpp.
            const double rho = rangeStart + 30.0 * c;
            const double cosTheta = ( kR * kR - kA * kA - rho * rho ) / ( 2.0 * kA * rho );
            const double expectedDeg = std::acos( cosTheta ) * 180.0 / M_PI;
            REQUIRE( v == Approx( expectedDeg ).margin( 1e-3 ) );
        }
    }
    // Nadir column is exactly zero incidence.
    REQUIRE( values[3] == Approx( 0.0 ).margin( 1e-6 ) );
    // Incidence grows monotonically with range (physical invariant).
    for ( int c = 4; c < kW; ++c )
        REQUIRE( values[c] > values[c - 1] );
}

TEST_CASE( "rs:sar_terrain_masks local_incidence_orbit refuses scenes without the orbit contract",
           "[sar][orbit][operator]" )
{
    const AppInit app;
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    const QString dem = tmp.filePath( "dem.tif" );
    REQUIRE( writeRaster( dem, std::vector<float>( 16, 0.0f ), 4, 4 ) );

    auto op = RSOperatorRegistry::instance().create( "rs:sar_terrain_masks" );
    REQUIRE( op != nullptr );
    Json::Value params( Json::objectValue );
    params["dem"] = dem.toStdString();
    params["output"] = tmp.filePath( "inc.tif" ).toStdString();
    params["product"] = "local_incidence_orbit";
    RSOperatorContext ctx;
    REQUIRE_THROWS_AS( op->run( params, ctx ), RSOperatorError );
}

TEST_CASE( "rs:sar_calibrate refuses to re-calibrate an already-calibrated product",
           "[sar][operator]" )
{
    const AppInit app;
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );

    auto op = RSOperatorRegistry::instance().create( "rs:sar_calibrate" );
    REQUIRE( op != nullptr );

    // Applying the DN formula sigma0 = DN^2/A^2 to a product that already
    // declares sigma0/gamma0/beta0 would double-scale it: the seam must
    // fail closed instead of producing a plausible-looking raster.
    for ( const char *declared : { "sigma0", "gamma0", "beta0" } )
    {
        const QString tag = QString::fromLatin1( declared );
        const QString input = tmp.filePath( "cal_" + tag + ".tif" );
        const QString output = tmp.filePath( "out_" + tag + ".tif" );
        REQUIRE( writeRaster( input, std::vector<float>( 16, 4.0f ), 4, 4,
                              nullptr, "linear_power", declared ) );

        Json::Value params( Json::objectValue );
        params["input"] = input.toStdString();
        params["output"] = output.toStdString();
        params["calibrationA"] = 2.0;

        RSOperatorContext ctx;
        REQUIRE_THROWS_AS( op->run( params, ctx ), RSOperatorError );
        // No output may be left behind on the refused path.
        REQUIRE( !QFileInfo::exists( output ) );
    }
}

TEST_CASE( "rs:sar_calibrate accepts products that declare DN calibration",
           "[sar][operator]" )
{
    const AppInit app;
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    const QString input = tmp.filePath( "dn_declared.tif" );
    const QString output = tmp.filePath( "sigma0_from_dn.tif" );

    // DN = 4 everywhere; A = 2 → sigma0 = 16/4 = 4.0 linear.
    REQUIRE( writeRaster( input, std::vector<float>( 16, 4.0f ), 4, 4,
                          nullptr, nullptr, "dn" ) );

    auto op = RSOperatorRegistry::instance().create( "rs:sar_calibrate" );
    REQUIRE( op != nullptr );
    Json::Value params( Json::objectValue );
    params["input"] = input.toStdString();
    params["output"] = output.toStdString();
    params["calibrationA"] = 2.0;

    RSOperatorContext ctx;
    Json::Value result;
    REQUIRE_NOTHROW( result = op->run( params, ctx ) );
    REQUIRE( result["calibration"].asString() == "sigma0" );
    for ( float v : readBand( output ) )
        REQUIRE( v == Approx( 4.0f ).margin( 1e-6 ) );
}

TEST_CASE( "rs:sar_calibrate refuses unrecognized declared calibration tokens",
           "[sar][operator]" )
{
    const AppInit app;
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    const QString input = tmp.filePath( "typo.tif" );
    const QString output = tmp.filePath( "typo_out.tif" );

    // A declared token the platform cannot interpret must not be silently
    // treated as DN — the declared contract is unreadable, so refuse.
    REQUIRE( writeRaster( input, std::vector<float>( 16, 4.0f ), 4, 4,
                          nullptr, nullptr, "sigm0" ) );

    auto op = RSOperatorRegistry::instance().create( "rs:sar_calibrate" );
    REQUIRE( op != nullptr );
    Json::Value params( Json::objectValue );
    params["input"] = input.toStdString();
    params["output"] = output.toStdString();
    params["calibrationA"] = 2.0;

    RSOperatorContext ctx;
    REQUIRE_THROWS_AS( op->run( params, ctx ), RSOperatorError );
    REQUIRE( !QFileInfo::exists( output ) );
}

TEST_CASE( "rs:sar_backscatter refuses fromCalibration that contradicts the declared state",
           "[sar][operator]" )
{
    const AppInit app;
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );

    auto op = RSOperatorRegistry::instance().create( "rs:sar_backscatter" );
    REQUIRE( op != nullptr );

    // The product declares sigma0; claiming gamma0 would apply the wrong
    // geometry factor and silently corrupt the radiometry.
    const QString input = tmp.filePath( "declared_sigma0.tif" );
    const QString output = tmp.filePath( "mismatch.tif" );
    REQUIRE( writeRaster( input, std::vector<float>( 4, 0.25f ), 2, 2,
                          nullptr, "linear_power", "sigma0" ) );

    Json::Value mismatch( Json::objectValue );
    mismatch["input"] = input.toStdString();
    mismatch["output"] = output.toStdString();
    mismatch["fromCalibration"] = "gamma0";
    mismatch["toCalibration"] = "beta0";
    mismatch["incidenceDeg"] = 45.0;
    RSOperatorContext ctx;
    REQUIRE_THROWS_AS( op->run( mismatch, ctx ), RSOperatorError );
    REQUIRE( !QFileInfo::exists( output ) );

    // DN-declared input is likewise refused: the geometry conversion needs a
    // calibrated state, and the honest answer is to point at rs:sar_calibrate.
    const QString dnInput = tmp.filePath( "declared_dn.tif" );
    REQUIRE( writeRaster( dnInput, std::vector<float>( 4, 0.25f ), 2, 2,
                          nullptr, nullptr, "dn" ) );
    Json::Value fromDn( Json::objectValue );
    fromDn["input"] = dnInput.toStdString();
    fromDn["output"] = output.toStdString();
    fromDn["fromCalibration"] = "sigma0";
    fromDn["toCalibration"] = "gamma0";
    fromDn["incidenceDeg"] = 60.0;
    RSOperatorContext ctx2;
    REQUIRE_THROWS_AS( op->run( fromDn, ctx2 ), RSOperatorError );
    REQUIRE( !QFileInfo::exists( output ) );

    // Matching declaration still converts: sigma0 = 0.25 at 60° → gamma0 = 0.5.
    const QString okOutput = tmp.filePath( "matched.tif" );
    Json::Value matched( Json::objectValue );
    matched["input"] = input.toStdString();
    matched["output"] = okOutput.toStdString();
    matched["fromCalibration"] = "sigma0";
    matched["toCalibration"] = "gamma0";
    matched["incidenceDeg"] = 60.0;
    RSOperatorContext ctx3;
    Json::Value result;
    REQUIRE_NOTHROW( result = op->run( matched, ctx3 ) );
    REQUIRE( result["calibration"].asString() == "gamma0" );
    for ( float v : readBand( okOutput ) )
        REQUIRE( v == Approx( 0.5f ).margin( 1e-6 ) );
}

TEST_CASE( "rs:sar_speckle preserves the declared calibration state on its output",
           "[sar][operator]" )
{
    const AppInit app;
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    const QString input = tmp.filePath( "sigma0_in.tif" );
    const QString output = tmp.filePath( "despeckled.tif" );

    // Filtering preserves the radiometric quantity: a sigma0 product stays a
    // sigma0 product, so the output must carry the declared state for
    // downstream re-ingestion (and re-calibration guards).
    REQUIRE( writeRaster( input, std::vector<float>( 16, 4.0f ), 4, 4,
                          nullptr, "linear_power", "sigma0" ) );

    auto op = RSOperatorRegistry::instance().create( "rs:sar_speckle" );
    REQUIRE( op != nullptr );
    Json::Value params( Json::objectValue );
    params["input"] = input.toStdString();
    params["output"] = output.toStdString();
    params["method"] = "lee";
    params["kernelSize"] = 3;

    RSOperatorContext ctx;
    Json::Value result;
    REQUIRE_NOTHROW( result = op->run( params, ctx ) );

    GdalDatasetWrapper ds;
    REQUIRE( ds.open( output ) );
    GDALDatasetH h = static_cast<GDALDatasetH>( ds.dataset() );
    const char *calibration = GDALGetMetadataItem( h, "SICNU_SAR_CALIBRATION", nullptr );
    const char *state = GDALGetMetadataItem( h, "SICNU_RADIOMETRIC_STATE", nullptr );
    REQUIRE( calibration != nullptr );
    REQUIRE( std::string( calibration ) == "sigma0" );
    REQUIRE( state != nullptr );
    REQUIRE( std::string( state ) == "sigma0" );
}

TEST_CASE( "rs:sar_speckle multitemporal propagates the reference scene's declared state",
           "[sar][operator]" )
{
    const AppInit app;
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    const QString input = tmp.filePath( "sigma0_ref.tif" );
    const QString companion = tmp.filePath( "gamma0_companion.tif" );
    const QString output = tmp.filePath( "despeckled_mt.tif" );

    // The reference declares sigma0; the companion declares a DIFFERENT
    // state (gamma0) to pin that the propagated declaration comes from the
    // reference scene, never from a companion scene.
    REQUIRE( writeRaster( input, std::vector<float>( 16, 4.0f ), 4, 4,
                          nullptr, "linear_power", "sigma0" ) );
    REQUIRE( writeRaster( companion, std::vector<float>( 16, 6.0f ), 4, 4,
                          nullptr, "linear_power", "gamma0" ) );

    auto op = RSOperatorRegistry::instance().create( "rs:sar_speckle" );
    REQUIRE( op != nullptr );
    Json::Value params( Json::objectValue );
    params["input"] = input.toStdString();
    params["output"] = output.toStdString();
    params["method"] = "multitemporal";
    params["kernelSize"] = 3;
    Json::Value companions( Json::arrayValue );
    companions.append( companion.toStdString() );
    params["companionScenes"] = companions;

    RSOperatorContext ctx;
    Json::Value result;
    REQUIRE_NOTHROW( result = op->run( params, ctx ) );

    GdalDatasetWrapper ds;
    REQUIRE( ds.open( output ) );
    GDALDatasetH h = static_cast<GDALDatasetH>( ds.dataset() );
    const char *calibration = GDALGetMetadataItem( h, "SICNU_SAR_CALIBRATION", nullptr );
    const char *state = GDALGetMetadataItem( h, "SICNU_RADIOMETRIC_STATE", nullptr );
    REQUIRE( calibration != nullptr );
    REQUIRE( std::string( calibration ) == "sigma0" );
    REQUIRE( state != nullptr );
    REQUIRE( std::string( state ) == "sigma0" );
    const char *method = GDALGetMetadataItem( h, "SICNU_SAR_SPECKLE", nullptr );
    REQUIRE( method != nullptr );
    REQUIRE( std::string( method ) == "multitemporal" );
}

TEST_CASE( "rs:sar_backscatter pure domain conversion ignores the declared state",
           "[sar][operator]" )
{
    const AppInit app;
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    const QString input = tmp.filePath( "gamma0_domain.tif" );
    const QString output = tmp.filePath( "gamma0_db.tif" );

    // from == to applies no geometry (10*log10 only), so a declared state
    // that differs from the (inert) fromCalibration must not block the run.
    REQUIRE( writeRaster( input, std::vector<float>( 4, 0.25f ), 2, 2,
                          nullptr, "linear_power", "gamma0" ) );

    auto op = RSOperatorRegistry::instance().create( "rs:sar_backscatter" );
    REQUIRE( op != nullptr );
    Json::Value params( Json::objectValue );
    params["input"] = input.toStdString();
    params["output"] = output.toStdString();
    params["fromCalibration"] = "sigma0";
    params["toCalibration"] = "sigma0";
    params["inputDomain"] = "linear_power";
    params["outputDomain"] = "db";

    RSOperatorContext ctx;
    Json::Value result;
    REQUIRE_NOTHROW( result = op->run( params, ctx ) );
    // 0.25 linear power → -6.0206 dB.
    for ( float v : readBand( output ) )
        REQUIRE( v == Approx( -6.0206f ).margin( 1e-3 ) );
}

TEST_CASE( "rs:sar_calibrate multi-band resolves per-band NoData sentinel independently (#1467)",
           "[sar][operator][nodata]" )
{
    const AppInit app;
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    ensureGdalInit();
    GDALDriverH driver = GDALGetDriverByName( "HFA" );
    REQUIRE( driver != nullptr );
    const QString input = tmp.filePath( "multiband_dn.img" );
    const QString output = tmp.filePath( "multiband_sigma0.tif" );
    GDALDatasetH ds = GDALCreate( driver, input.toUtf8().constData(), 2, 2, 2, GDT_Float32, nullptr );
    REQUIRE( ds != nullptr );

    // Band 1: nodata = -9999.0f. Pixels: {4.0f, -9999.0f, 4.0f, 4.0f}
    GDALRasterBandH b1 = GDALGetRasterBand( ds, 1 );
    GDALSetRasterNoDataValue( b1, -9999.0 );
    float v1[4] = { 4.0f, -9999.0f, 4.0f, 4.0f };
    REQUIRE( GDALRasterIO( b1, GF_Write, 0, 0, 2, 2, v1, 2, 2, GDT_Float32, 0, 0 ) == CE_None );

    // Band 2: nodata = -32768.0f. Pixels: {-32768.0f, 4.0f, -9999.0f, 4.0f}
    GDALRasterBandH b2 = GDALGetRasterBand( ds, 2 );
    GDALSetRasterNoDataValue( b2, -32768.0 );
    float v2[4] = { -32768.0f, 4.0f, -9999.0f, 4.0f };
    REQUIRE( GDALRasterIO( b2, GF_Write, 0, 0, 2, 2, v2, 2, 2, GDT_Float32, 0, 0 ) == CE_None );
    GDALClose( ds );

    auto op = RSOperatorRegistry::instance().create( "rs:sar_calibrate" );
    REQUIRE( op != nullptr );

    Json::Value params( Json::objectValue );
    params["input"] = input.toStdString();
    params["output"] = output.toStdString();
    params["calibrationA"] = 2.0;
    params["band"] = 0; // 0 = process all bands of multi-band raster

    RSOperatorContext ctx;
    Json::Value result = op->run( params, ctx );
    REQUIRE( result["calibration"].asString() == "sigma0" );

    // Band 1: pixel 1 should be NaN (was -9999.0f)
    const auto out1 = readBand( output, 1 );
    REQUIRE( out1.size() == 4 );
    CHECK( out1[0] == Approx( 4.0f ) );
    CHECK( std::isnan( out1[1] ) );
    CHECK( out1[2] == Approx( 4.0f ) );

    // Band 2: pixel 0 should be NaN (was -32768.0f)
    // and pixel 2 should NOT be NaN (was -9999.0f, calibrated normally)!
    const auto out2 = readBand( output, 2 );
    REQUIRE( out2.size() == 4 );
    CHECK( std::isnan( out2[0] ) );
    CHECK( out2[1] == Approx( 4.0f ) );
    CHECK( !std::isnan( out2[2] ) );
}

TEST_CASE( "rs:sar_backscatter type-refuses constant incidence outside (0,90)",
           "[sar][operator][incidence-domain]" )
{
    // The kernel enforces the physical open interval per pixel, but the
    // operator seam must fail fast: without this check a theta0 of 90+
    // streamed a whole "successful" all-NaN product and still stamped the
    // bogus angle into the output metadata (R1/R2 review).
    const AppInit app;
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    const QString input = tmp.filePath( "sigma0.tif" );
    REQUIRE( writeRaster( input, std::vector<float>( 4, 0.25f ), 2, 2 ) );

    auto op = RSOperatorRegistry::instance().create( "rs:sar_backscatter" );
    REQUIRE( op != nullptr );

    for ( const double badTheta : { 90.0, 95.0, 700.0 } )
    {
        Json::Value params( Json::objectValue );
        params["input"] = input.toStdString();
        params["output"] = tmp.filePath( "out.tif" ).toStdString();
        params["fromCalibration"] = "sigma0";
        params["toCalibration"] = "gamma0";
        params["incidenceDeg"] = badTheta;
        RSOperatorContext ctx;
        INFO( "theta0=" << badTheta );
        REQUIRE_THROWS_AS( op->run( params, ctx ), RSOperatorError );
    }

    // Same-state conversions carry no geometry: the default incidenceDeg=0
    // must keep flowing (the domain check only bites at >= 90).
    {
        const QString outSame = tmp.filePath( "same.tif" );
        Json::Value params( Json::objectValue );
        params["input"] = input.toStdString();
        params["output"] = outSame.toStdString();
        params["fromCalibration"] = "sigma0";
        params["toCalibration"] = "sigma0";
        params["inputDomain"] = "linear_power";
        params["outputDomain"] = "db";
        RSOperatorContext ctx;
        Json::Value result;
        REQUIRE_NOTHROW( result = op->run( params, ctx ) );
        REQUIRE( result["calibration"].asString() == "sigma0" );
    }

    // sameState with an explicit non-physical angle is still refused: the
    // angle would be stamped into the output metadata verbatim.
    {
        Json::Value params( Json::objectValue );
        params["input"] = input.toStdString();
        params["output"] = tmp.filePath( "out.tif" ).toStdString();
        params["fromCalibration"] = "sigma0";
        params["toCalibration"] = "sigma0";
        params["incidenceDeg"] = 120.0;
        RSOperatorContext ctx;
        REQUIRE_THROWS_AS( op->run( params, ctx ), RSOperatorError );
    }
}
