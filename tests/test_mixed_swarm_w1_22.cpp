/***************************************************************************
  tests/test_mixed_swarm_w1_22.cpp — Cluster W1-22 regression cases.

  Covers operator honesty:
    * rs:apply_mask promotes the output dtype when a declared NoData value is
      not representable in the input's narrow integer dtype (a clamped mask
      pixel that never matches NoData is a silent mask failure);
    * rs:change_detection refuses an automatic threshold on a variance-free
      magnitude (the old threshold=min + >= marked 100% changed);
    * rs:obia_classify refuses a sparse UInt32 label id before the dense
      per-segment allocation (heap-out-of-bounds class) and refuses foreign
      typed segmentClasses values with a typed parameter error;
    * rs:obia_label rejects a label raster from a different grid;
    * rs:post_classification_change reports an unknown cell-area basis (no
      more fabricated 900 m2 for unreferenced input);
    * rs:proximity maps the mask's NoData marker to NoData instead of a
      finite distance.
 ***************************************************************************/

#include "support/r4_operator_fixtures.h"

#include <catch2/catch_test_macros.hpp>

#include <operators/framework/rs_operator_error.h>
#include <operators/framework/rs_operator_registry.h>

#include <gdal.h>

#include <QFile>
#include <QTemporaryDir>

#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

using namespace r4fixtures;

namespace
{

QString writeU32Raster( const QString &path, int w, int h,
                        const std::vector<uint32_t> &values )
{
    GDALAllRegister();
    GDALDriverH driver = GDALGetDriverByName( "GTiff" );
    REQUIRE( driver != nullptr );
    GDALDatasetH ds =
        GDALCreate( driver, path.toUtf8().constData(), w, h, 1, GDT_UInt32, nullptr );
    REQUIRE( ds != nullptr );
    setGrid( ds, h );
    REQUIRE( GDALRasterIO( GDALGetRasterBand( ds, 1 ), GF_Write, 0, 0, w, h,
                           const_cast<uint32_t *>( values.data() ), w, h, GDT_UInt32, 0, 0 ) ==
             CE_None );
    GDALClose( ds );
    return path;
}

/// Float32 GeoTIFF WITHOUT georeferencing (unreferenced grid case).
QString writeUnreferencedFloatRaster( const QString &path, int w, int h,
                                      const std::vector<float> &values )
{
    GDALAllRegister();
    GDALDriverH driver = GDALGetDriverByName( "GTiff" );
    REQUIRE( driver != nullptr );
    GDALDatasetH ds =
        GDALCreate( driver, path.toUtf8().constData(), w, h, 1, GDT_Float32, nullptr );
    REQUIRE( ds != nullptr );
    REQUIRE( GDALRasterIO( GDALGetRasterBand( ds, 1 ), GF_Write, 0, 0, w, h,
                           const_cast<float *>( values.data() ), w, h, GDT_Float32, 0, 0 ) ==
             CE_None );
    GDALClose( ds );
    return path;
}

QString trainingFixture( const QTemporaryDir &dir )
{
    const QString path = dir.filePath( "training.geojson" );
    QFile f( path );
    REQUIRE( f.open( QIODevice::WriteOnly | QIODevice::Text ) );
    f.write( "{}" );
    f.close();
    return path;
}

GDALDataType rasterDtype( const QString &path )
{
    GDALDatasetH ds = GDALOpen( path.toUtf8().constData(), GA_ReadOnly );
    REQUIRE( ds != nullptr );
    const GDALDataType dtype = GDALGetRasterDataType( GDALGetRasterBand( ds, 1 ) );
    GDALClose( ds );
    return dtype;
}

sicnu::operators::ErrorCode runCode( const std::string &id, const Json::Value &params,
                                           const std::string &workDir )
{
    try
    {
        static_cast<void>( runOperator( id, params, workDir ) );
    }
    catch ( const sicnu::operators::RSOperatorError &error )
    {
        return error.code();
    }
    FAIL( "operator was expected to refuse" );
    return sicnu::operators::ErrorCode::ComputationError;
}

} // namespace

TEST_CASE( "apply_mask promotes the dtype for an unrepresentable NoData [F-S-operators-rs-01-02]",
           "[mixed][w1_22]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const QString input = writeByteMask( dir.filePath( "input.tif" ), 4, 4,
                                       std::vector<uint8_t>( 16, 10 ) );
  std::vector<uint8_t> maskValues( 16, 0 );
  maskValues[0] = 1;
  const QString mask = writeByteMask( dir.filePath( "mask.tif" ), 4, 4, maskValues );
  const QString output = dir.filePath( "masked.tif" );

  Json::Value params;
  params["input"] = input.toStdString();
  params["mask"] = mask.toStdString();
  params["output"] = output.toStdString();
  params["no_data"] = -9999.0;
  const Json::Value result = runOperator( "rs:apply_mask", params, dir.path().toStdString() );
  CHECK( result["output"].asString() == output.toStdString() );

  // Byte cannot represent -9999: the output must widen, and the masked pixel
  // must actually carry the declared NoData (pre-fix GDAL clamped it to 0).
  CHECK( rasterDtype( output ) == GDT_Float64 );
  bool hasNoData = false;
  double noData = 0.0;
  const std::vector<float> values = readBand( output, 1, &hasNoData, &noData );
  CHECK( hasNoData );
  CHECK( noData == -9999.0 );
  REQUIRE( values.size() == 16 );
  CHECK( values[0] == -9999.0f );
  CHECK( values[1] == 10.0f );
}

TEST_CASE( "change detection refuses an automatic threshold on a variance-free magnitude "
           "[F-S-processing-algorithms-02-04]",
           "[mixed][w1_22]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const std::vector<float> constant( 16, 5.0f );
  const QString before =
      writeFloatRaster( dir.filePath( "before.tif" ), 4, 4, { constant }, false, 0.0 );
  const QString after =
      writeFloatRaster( dir.filePath( "after.tif" ), 4, 4, { constant }, false, 0.0 );

  Json::Value params;
  params["before"] = before.toStdString();
  params["after"] = after.toStdString();
  params["output"] = dir.filePath( "delta.tif" ).toStdString();
  params["method"] = "difference";
  params["makeMask"] = true;
  params["thresholdMethod"] = "otsu";
  CHECK( runCode( "rs:change_detection", params, dir.path().toStdString() ) ==
         sicnu::operators::ErrorCode::InvalidParameter );
}

#ifdef SICNU_HAS_OPENCV
TEST_CASE( "obia_classify refuses a sparse UInt32 label id before the dense allocation "
           "[F-S-operators-rs-05-01]",
           "[mixed][w1_22]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const QString input = writeFloatRaster( dir.filePath( "input.tif" ), 4, 4,
                                          { std::vector<float>( 16, 5.0f ) }, false, 0.0 );
  std::vector<uint32_t> labels( 16, 1 );
  labels[0] = 0xFFFFFFFFu; // sparse external id: used to index sum[sid] OOB
  const QString labelPath = writeU32Raster( dir.filePath( "labels.tif" ), 4, 4, labels );
  const QString training = trainingFixture( dir );

  Json::Value params;
  params["input"] = input.toStdString();
  params["labels"] = labelPath.toStdString();
  params["training"] = training.toStdString();
  params["output"] = dir.filePath( "classes.csv" ).toStdString();
  CHECK( runCode( "rs:obia_classify", params, dir.path().toStdString() ) ==
         sicnu::operators::ErrorCode::InvalidInputData );
}

TEST_CASE( "obia_classify refuses foreign-typed segmentClasses values "
           "[R1-operators-P2-13]",
           "[mixed][w1_22]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const QString input = writeFloatRaster( dir.filePath( "input.tif" ), 4, 4,
                                          { std::vector<float>( 16, 5.0f ) }, false, 0.0 );
  const QString labelPath =
      writeU32Raster( dir.filePath( "labels.tif" ), 4, 4, std::vector<uint32_t>( 16, 1 ) );
  const QString training = trainingFixture( dir );

  Json::Value params;
  params["input"] = input.toStdString();
  params["labels"] = labelPath.toStdString();
  params["training"] = training.toStdString();
  params["output"] = dir.filePath( "classes.csv" ).toStdString();
  params["segmentClasses"] = Json::Value( Json::objectValue );
  params["segmentClasses"]["1"] = "red";   // should be an integer class id
  CHECK( runCode( "rs:obia_classify", params, dir.path().toStdString() ) ==
         sicnu::operators::ErrorCode::InvalidParameter );
}

TEST_CASE( "obia_label rejects a label raster from another grid [F-S-operators-rs-05-02]",
           "[mixed][w1_22]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const QString input = writeFloatRaster( dir.filePath( "input.tif" ), 8, 8,
                                          { std::vector<float>( 64, 5.0f ) }, false, 0.0 );
  const QString labelPath =
      writeU32Raster( dir.filePath( "labels.tif" ), 4, 4, std::vector<uint32_t>( 16, 1 ) );
  const QString training = trainingFixture( dir );

  Json::Value params;
  params["input"] = input.toStdString();
  params["labels"] = labelPath.toStdString();
  params["training"] = training.toStdString();
  params["output"] = dir.filePath( "labels.csv" ).toStdString();
  CHECK( runCode( "rs:obia_label", params, dir.path().toStdString() ) ==
         sicnu::operators::ErrorCode::InvalidInputData );
}
#endif // SICNU_HAS_OPENCV

TEST_CASE( "post-classification change reports an unknown cell-area basis "
           "[F-S-operators-rs-06-03]",
           "[mixed][w1_22]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  std::vector<float> beforeValues( 16, 0.0f );
  std::vector<float> afterValues( 16, 0.0f );
  beforeValues[0] = 1.0f;
  afterValues[0] = 1.0f;
  afterValues[1] = 1.0f;
  const QString before =
      writeUnreferencedFloatRaster( dir.filePath( "before.tif" ), 4, 4, beforeValues );
  const QString after =
      writeUnreferencedFloatRaster( dir.filePath( "after.tif" ), 4, 4, afterValues );

  Json::Value params;
  params["before"] = before.toStdString();
  params["after"] = after.toStdString();
  params["output"] = dir.filePath( "change.tif" ).toStdString();
  const Json::Value result =
      runOperator( "rs:post_classification_change", params, dir.path().toStdString() );
  CHECK( result["cellAreaBasis"].asString() == "unknown" );
  CHECK( result["cellAreaM2"].asDouble() == 0.0 );
  CHECK( result["changedAreaKm2"].asDouble() == 0.0 );
}

TEST_CASE( "proximity preserves the mask's NoData cells [F-S-operators-rs-07-03]",
           "[mixed][w1_22]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const float nan = std::numeric_limits<float>::quiet_NaN();
  const QString input = writeFloatRaster(
      dir.filePath( "mask.tif" ), 5, 1, { { 1.0f, 0.0f, nan, 0.0f, 1.0f } }, false, 0.0 );
  const QString output = dir.filePath( "proximity.tif" );

  Json::Value params;
  params["input"] = input.toStdString();
  params["output"] = output.toStdString();
  params["band"] = 1;
  const Json::Value result = runOperator( "rs:proximity", params, dir.path().toStdString() );
  CHECK( result["output"].asString() == output.toStdString() );

  const std::vector<float> values = readBand( output, 1 );
  REQUIRE( values.size() == 5 );
  CHECK( std::isnan( values[2] ) );   // NoData marker stays NoData
  CHECK( values[0] == 0.0f );         // foreground
  CHECK( std::isfinite( values[1] ) ); // reachable background keeps its distance
}
