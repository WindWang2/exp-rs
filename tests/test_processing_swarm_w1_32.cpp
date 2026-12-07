// tests/test_processing_swarm_w1_32.cpp
//
// Regression corpus for code-review cluster W1-32 (processing/feature cube).

#include <catch2/catch_test_macros.hpp>

#include "processing/features/feature_cube.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include <gdal.h>

using namespace sicnu::features;

namespace
{

QString makeCubeRaster( const QTemporaryDir &dir, int bands = 2 )
{
    GDALAllRegister();
    const QString path = dir.filePath( QStringLiteral( "cube.tif" ) );
    GDALDriverH driver = GDALGetDriverByName( "GTiff" );
    REQUIRE( driver != nullptr );
    GDALDatasetH ds = GDALCreate( driver, path.toUtf8().constData(), 2, 2, bands,
                                  GDT_Float32, nullptr );
    REQUIRE( ds != nullptr );
    GDALClose( ds );
    return path;
}

void setCubeMetadata( const QString &rasterPath, const std::string &json )
{
    GDALDatasetH ds = GDALOpen( rasterPath.toUtf8().constData(), GA_Update );
    REQUIRE( ds != nullptr );
    REQUIRE( GDALSetMetadataItem( ds, "SICNU_FEATURE_CUBE", json.c_str(), nullptr ) == CE_None );
    GDALClose( ds );
}

} // namespace

TEST_CASE( "feature cube validates the sidecar locator and size "
           "[F-S-processing-features-01-01]",
           "[processing][features][w1_32]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const QString raster = makeCubeRaster( dir );

    // A crafted raster may point the sidecar at /etc/passwd (or a device).
    setCubeMetadata( raster, R"({"version":1,"sidecar":"/etc/passwd"})" );
    FeatureCubeContract contract;
    QString error;
    CHECK_FALSE( readFeatureCubeMetadata( raster, &contract, &error ) );
    CHECK( error.contains( QLatin1String( "conventional" ) ) );
    // (the message names the offending locator; /etc/passwd is not adjacent)

    // The conventional sidecar is accepted; an oversized one is refused.
    const QString conventional = raster + QStringLiteral( ".features.json" );
    {
        QFile sidecar( conventional );
        REQUIRE( sidecar.open( QIODevice::WriteOnly | QIODevice::Truncate ) );
        sidecar.write( R"({"version":1,"feature_id":"probe","generator":"test",)"
                       R"("bands":[{"id":"ndvi","band":1}]})" );
    }
    setCubeMetadata( raster, R"({"version":1,"sidecar":"cube.tif.features.json"})" );
    error.clear();
    const bool readOk = readFeatureCubeMetadata( raster, &contract, &error );
    INFO( error.toStdString() );
    CHECK( readOk );

    {
        QFile sidecar( conventional );
        REQUIRE( sidecar.open( QIODevice::WriteOnly | QIODevice::Truncate ) );
        sidecar.write( QByteArray( 4 * 1024 * 1024 + 1, ' ' ) );
    }
    CHECK_FALSE( readFeatureCubeMetadata( raster, &contract, &error ) );
    CHECK( error.contains( QLatin1String( "size bound" ) ) );
}

TEST_CASE( "feature cube band metadata is bounded by the raster band count "
           "[R1-processing-P2-23]",
           "[processing][features][w1_32]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const QString raster = makeCubeRaster( dir, /*bands=*/4 );

    // One feature on band 4: contract.bands.size()==1 must not reject it.
    FeatureCubeContract contract;
    contract.featureId = QStringLiteral( "probe" );
    contract.generator = QStringLiteral( "test" );
    FeatureBand band;
    band.id = QStringLiteral( "ndvi" );
    band.band = 4;
    contract.bands.push_back( band );

    GDALDatasetH ds = GDALOpen( raster.toUtf8().constData(), GA_Update );
    REQUIRE( ds != nullptr );
    REQUIRE( writeFeatureCubeMetadata( ds, contract ) );
    GDALRasterBandH band4 = GDALGetRasterBand( ds, 4 );
    REQUIRE( band4 != nullptr );
    const char *id = GDALGetMetadataItem( band4, "SICNU_FEATURE_ID", nullptr );
    REQUIRE( id != nullptr );
    CHECK( std::string( id ) == "ndvi" );
    GDALClose( ds );
}
