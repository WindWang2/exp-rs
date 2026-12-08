// tests/test_processing_swarm_w4_45.cpp — regression anchors for the W4-45
// processing-cluster sweep findings. Keep feature_cube.h first: one anchored
// defect was that the header depended on a transitive <limits> include, so
// this translation unit also checks that the public header is self-contained.
#include "processing/features/feature_cube.h"

#include "processing/contracts/scientific_contracts.h"
#include "processing/gdal/gdal_dataset_wrapper.h"

#include <catch2/catch_test_macros.hpp>

#include <gdal_priv.h>

#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include <cmath>
#include <limits>
#include <string>
#include <vector>

using sicnu::features::FeatureBand;
using sicnu::features::FeatureCubeContract;
using sicnu::processing::contracts::NumericScaleRegime;
using sicnu::processing::contracts::domainFromDeclaredScale;

namespace
{

void writeOneBandRaster( const QString &path )
{
    ensureGdalInit();
    GDALDriverH driver = GDALGetDriverByName( "GTiff" );
    REQUIRE( driver != nullptr );
    GDALDatasetH ds = GDALCreate( driver, path.toUtf8().constData(), 4, 4, 1,
                                  GDT_Float32, nullptr );
    REQUIRE( ds != nullptr );
    GDALClose( ds );
}

FeatureCubeContract makeContract( int rasterBand = 1 )
{
    FeatureCubeContract contract;
    contract.featureId = QStringLiteral( "w4_45_features" );
    contract.generator = QStringLiteral( "rs:feature_cube" );

    FeatureBand band;
    band.id = QStringLiteral( "ndvi" );
    band.semanticRole = QStringLiteral( "ndvi" );
    band.unit = QStringLiteral( "index" );
    band.band = rasterBand;
    contract.bands.push_back( band );
    return contract;
}

void writeJsonFile( const QString &path, const Json::Value &json )
{
    const std::string text = Json::writeString( Json::StreamWriterBuilder(), json );
    const QByteArray payload( text.data(), static_cast<int>( text.size() ) );
    QFile file( path );
    REQUIRE( file.open( QIODevice::WriteOnly | QIODevice::Truncate ) );
    REQUIRE( file.write( payload ) == static_cast<qint64>( payload.size() ) );
    file.close();
    REQUIRE( file.error() == QFileDevice::NoError );
}

} // namespace

TEST_CASE( "W4-45 refused declared scale carries refusal provenance",
           "[processing][contracts][w4-45]" )
{
    for ( const double refused : { std::numeric_limits<double>::infinity(),
                                   std::numeric_limits<double>::quiet_NaN(),
                                   -10000.0, 0.0 } )
    {
        const auto domain = domainFromDeclaredScale( refused );
        REQUIRE( domain.divisor == 1.0 );
        REQUIRE( domain.regime == NumericScaleRegime::UnitReflectance );
        REQUIRE( domain.resolvedBy == QStringLiteral( "refused-declaration" ) );
    }

    const auto declared = domainFromDeclaredScale( 10000.0 );
    REQUIRE( declared.divisor == 10000.0 );
    REQUIRE( declared.resolvedBy == QStringLiteral( "declared-metadata" ) );
}

TEST_CASE( "W4-45 feature cube metadata falls back to conventional sidecar",
           "[processing][features][w4-45]" )
{
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    const QString rasterPath = tmp.filePath( QStringLiteral( "cube.tif" ) );
    writeOneBandRaster( rasterPath );

    // No dataset-level SICNU_FEATURE_CUBE item is written. The contract is
    // available only through the conventional `<raster>.features.json` spill
    // file that writers can produce when dataset metadata is unavailable.
    writeJsonFile( rasterPath + QStringLiteral( ".features.json" ), makeContract().toJson() );

    FeatureCubeContract read;
    QString error;
    REQUIRE( readFeatureCubeMetadata( rasterPath, &read, &error ) );
    REQUIRE( read.featureId == QStringLiteral( "w4_45_features" ) );
    REQUIRE( read.bands.size() == 1 );
    REQUIRE( read.bands[0].id == QStringLiteral( "ndvi" ) );
    REQUIRE( read.bands[0].band == 1 );
}

TEST_CASE( "W4-45 feature cube fromJson is transactional and validates normalization",
           "[processing][features][w4-45]" )
{
    FeatureCubeContract reused = makeContract();
    reused.generator = QStringLiteral( "old-generator" );
    reused.normalization["method"] = "zscore";

    Json::Value invalid( Json::objectValue );
    invalid["version"] = 1;
    invalid["feature_id"] = "partially-parsed";
    invalid["generator"] = "new-generator";
    invalid["normalization"]["method"] = "minmax";
    // Deliberately no 'bands': parsing must fail after metadata fields have
    // been seen, and the output must not retain either old or partial state.

    QString error;
    REQUIRE_FALSE( FeatureCubeContract::fromJson( invalid, &reused, &error ) );
    REQUIRE( reused.featureId.isEmpty() );
    REQUIRE( reused.generator.isEmpty() );
    REQUIRE( reused.bands.isEmpty() );
    REQUIRE( reused.normalization.isNull() );

    // A present normalization member is contract data, not an optional hint:
    // a scalar/array value is malformed and must fail closed through `error`.
    Json::Value wrongType = makeContract().toJson();
    wrongType["normalization"] = "zscore";
    FeatureCubeContract output;
    QString typeError;
    REQUIRE_FALSE( FeatureCubeContract::fromJson( wrongType, &output, &typeError ) );
    REQUIRE( typeError.contains( QStringLiteral( "normalization" ) ) );
}

TEST_CASE( "W4-45 feature cube write reports GDAL metadata failure",
           "[processing][features][w4-45]" )
{
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    const QString rasterPath = tmp.filePath( QStringLiteral( "streamed.tif" ) );

    // A streamable GTiff enters a terminal layout state once image data has
    // been written; after crystallization GDALSetMetadataItem deterministically
    // returns CE_Failure. That failure must be propagated instead of the
    // feature-cube writer reporting success because it ignored the CPLErr.
    ensureGdalInit();
    GDALDriverH driver = GDALGetDriverByName( "GTiff" );
    REQUIRE( driver != nullptr );
    char streamableYes[] = "STREAMABLE_OUTPUT=YES";
    char *creationOptions[] = { streamableYes, nullptr };
    GDALDatasetH streamed = GDALCreate( driver, rasterPath.toUtf8().constData(), 4, 4, 1,
                                        GDT_Float32, creationOptions );
    REQUIRE( streamed != nullptr );
    std::vector<float> pixels( 16, 1.0F );
    REQUIRE( GDALRasterIO( GDALGetRasterBand( streamed, 1 ), GF_Write, 0, 0, 4, 4,
                           pixels.data(), 4, 4, GDT_Float32, 0, 0 ) == CE_None );
    GDALFlushCache( streamed );
    REQUIRE_FALSE( writeFeatureCubeMetadata( streamed, makeContract() ) );
    GDALClose( streamed );
}

TEST_CASE( "W4-45 feature cube unreadable stub falls back to conventional sidecar",
           "[processing][features][w4-45]" )
{
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    const QString rasterPath = tmp.filePath( QStringLiteral( "fallback_cube.tif" ) );
    writeOneBandRaster( rasterPath );
    writeJsonFile( rasterPath + QStringLiteral( ".features.json" ), makeContract().toJson() );

    Json::Value stub( Json::objectValue );
    stub["version"] = 1;
    stub["sidecar"] = "/definitely/missing/fallback_cube.tif.features.json";
    const std::string stubText = Json::writeString( Json::StreamWriterBuilder(), stub );
    GDALDatasetH update = GDALOpen( rasterPath.toUtf8().constData(), GA_Update );
    REQUIRE( update != nullptr );
    REQUIRE( GDALSetMetadataItem( update, "SICNU_FEATURE_CUBE", stubText.c_str(), nullptr ) == CE_None );
    GDALClose( update );

    FeatureCubeContract read;
    QString error;
    REQUIRE( readFeatureCubeMetadata( rasterPath, &read, &error ) );
    REQUIRE( read.bands.size() == 1 );
    REQUIRE( read.bands[0].id == QStringLiteral( "ndvi" ) );
}

TEST_CASE( "W4-45 feature cube sidecar stub survives relocation",
           "[processing][features][w4-45]" )
{
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    const QString originalDirPath = tmp.filePath( QStringLiteral( "original" ) );
    const QString movedDirPath = tmp.filePath( QStringLiteral( "moved" ) );
    REQUIRE( QDir().mkpath( originalDirPath ) );
    REQUIRE( QDir().mkpath( movedDirPath ) );

    const QString originalRaster = QDir( originalDirPath ).filePath( QStringLiteral( "cube.tif" ) );
    const QString movedRaster = QDir( movedDirPath ).filePath( QStringLiteral( "cube.tif" ) );
    writeOneBandRaster( originalRaster );

    // Force the oversized-contract sidecar path. The writer must store only
    // the conventional filename in the stub; storing the writer-machine
    // absolute path makes the contract disappear when raster and sidecar are
    // relocated together.
    FeatureCubeContract big = makeContract();
    big.bands[0].sourcePath = QString( 70000, QLatin1Char( 'x' ) );
    const QString originalSidecar = originalRaster + QStringLiteral( ".features.json" );
    GDALDatasetH update = GDALOpen( originalRaster.toUtf8().constData(), GA_Update );
    REQUIRE( update != nullptr );
    REQUIRE( writeFeatureCubeMetadata( update, big, originalSidecar ) );
    GDALClose( update );

    const QString movedSidecar = movedRaster + QStringLiteral( ".features.json" );
    REQUIRE( QFile::rename( originalRaster, movedRaster ) );
    REQUIRE( QFile::rename( originalSidecar, movedSidecar ) );

    FeatureCubeContract read;
    QString error;
    REQUIRE( readFeatureCubeMetadata( movedRaster, &read, &error ) );
    REQUIRE( read.bands.size() == 1 );
    REQUIRE( read.bands[0].id == QStringLiteral( "ndvi" ) );
}
