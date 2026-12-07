/***************************************************************************
  tests/test_operators_swarm_w1_24.cpp — Cluster W1-24 regression cases.

  Covers spectral/temporal operator honesty:
    * covariance detectors (matched_filter/ace) refuse an under-sampled
      background instead of ridge-inverting a zero covariance;
    * the spectral-resample wavelength axes are bounded before materializing
      bands/buffers;
    * spectral unmixing reports unknown QA statistics as null when no valid
      pixel exists;
    * stack_register refuses a malformed JSON-string scenes/observations
      parameter instead of treating it as empty;
    * temporal anomaly refuses min_observations < 2 and an oversized tile
      working set instead of silently rewriting/clamping;
    * temporal SAR fusion applies the source band's scale/offset.
 ***************************************************************************/

#include "support/r4_operator_fixtures.h"

#include <catch2/catch_test_macros.hpp>

#include <operators/framework/rs_operator_error.h>
#include <operators/framework/rs_operator_registry.h>

#include <gdal.h>

#include <QTemporaryDir>

#include <cmath>
#include <limits>
#include <string>
#include <vector>

using namespace r4fixtures;
using sicnu::operators::ErrorCode;

namespace
{

QString writeFloatStack( const QString &path, int w, int h,
                         const std::vector<std::vector<float>> &bands )
{
  GDALAllRegister();
  GDALDriverH driver = GDALGetDriverByName( "GTiff" );
  REQUIRE( driver != nullptr );
  GDALDatasetH ds = GDALCreate( driver, path.toUtf8().constData(), w, h,
                                static_cast<int>( bands.size() ), GDT_Float32, nullptr );
  REQUIRE( ds != nullptr );
  setGrid( ds, h );
  for ( std::size_t b = 0; b < bands.size(); ++b )
    REQUIRE( GDALRasterIO( GDALGetRasterBand( ds, static_cast<int>( b ) + 1 ), GF_Write, 0, 0,
                           w, h, const_cast<float *>( bands[b].data() ), w, h, GDT_Float32,
                           0, 0 ) == CE_None );
  GDALClose( ds );
  return path;
}

void stampWavelengths( const QString &path, const std::vector<double> &centers )
{
  GDALDatasetH ds = GDALOpen( path.toUtf8().constData(), GA_Update );
  REQUIRE( ds != nullptr );
  for ( std::size_t b = 0; b < centers.size(); ++b )
    GDALSetMetadataItem( GDALGetRasterBand( ds, static_cast<int>( b ) + 1 ), "WAVELENGTH",
                         std::to_string( centers[b] ).c_str(), nullptr );
  GDALClose( ds );
}

ErrorCode runCode( const std::string &id, const Json::Value &params,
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
  return ErrorCode::ComputationError;
}

} // namespace

TEST_CASE( "matched_filter refuses an under-sampled background [F-S-operators-rs-11-01]",
           "[mixed][w1_24]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const QString input = writeFloatStack( dir.filePath( "one.tif" ), 1, 1,
                                         { { 1.0f }, { 2.0f } } );
  Json::Value target( Json::arrayValue );
  target.append( 1.0 );
  target.append( 1.0 );
  Json::Value params;
  params["input"] = input.toStdString();
  params["output"] = dir.filePath( "score.tif" ).toStdString();
  params["target"] = target;
  params["loading"] = 0.001; // the ridge that made the single sample "invertible"
  CHECK( runCode( "rs:matched_filter", params, dir.path().toStdString() ) ==
         ErrorCode::InvalidInputData );
}

TEST_CASE( "spectral_resample bounds the target wavelength axis [R1-operators-P2-21]",
           "[mixed][w1_24]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const QString input = writeFloatStack( dir.filePath( "cube.tif" ), 1, 1,
                                         { { 1.0f }, { 2.0f } } );
  stampWavelengths( input, { 500.0, 600.0 } );
  Json::Value wavelengths( Json::arrayValue );
  for ( int i = 0; i < 65537; ++i )
    wavelengths.append( 400.0 + i );
  Json::Value params;
  params["input"] = input.toStdString();
  params["output"] = dir.filePath( "resampled.tif" ).toStdString();
  params["wavelengths"] = wavelengths;
  CHECK( runCode( "rs:spectral_resample", params, dir.path().toStdString() ) ==
         ErrorCode::InvalidParameter );
}

TEST_CASE( "spectral_unmixing reports unknown QA as null [F-S-operators-rs-12-01]",
           "[mixed][w1_24]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const float nan = std::numeric_limits<float>::quiet_NaN();
  const QString input = writeFloatStack( dir.filePath( "empty.tif" ), 2, 1,
                                         { { nan, nan }, { nan, nan }, { nan, nan } } );
  Json::Value ends( Json::arrayValue );
  Json::Value em1( Json::arrayValue );
  em1.append( 0.6 );
  em1.append( 0.2 );
  em1.append( 0.2 );
  Json::Value em2( Json::arrayValue );
  em2.append( 0.1 );
  em2.append( 0.4 );
  em2.append( 0.5 );
  ends.append( em1 );
  ends.append( em2 );
  Json::Value params;
  params["input"] = input.toStdString();
  params["output"] = dir.filePath( "abundance.tif" ).toStdString();
  params["endmembers"] = ends;
  const Json::Value result = runOperator( "rs:spectral_unmixing", params, dir.path().toStdString() );
  CHECK( result["meanError"].isNull() );
  CHECK( result["abundanceSumDeviation"].isNull() );
}

TEST_CASE( "stack_register refuses malformed JSON-string parameters [R1-operators-P2-24]",
           "[mixed][w1_24]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  Json::Value params;
  params["scenes"] = "{ this is not json";
  params["observations"] = "[]";
  CHECK( runCode( "rs:stack_register", params, dir.path().toStdString() ) ==
         ErrorCode::InvalidParameter );
}

TEST_CASE( "temporal anomaly refuses min_observations < 2 [R1-operators-P2-22]",
           "[mixed][w1_24]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  Json::Value params;
  params["output"] = dir.filePath( "anomaly.tif" ).toStdString();
  params["min_observations"] = 1; // used to be silently rewritten to 2
  CHECK( runCode( "rs:temporal_anomaly", params, dir.path().toStdString() ) ==
         ErrorCode::InvalidParameter );
}

TEST_CASE( "temporal anomaly refuses an oversized tile working set [R1-operators-P2-23]",
           "[mixed][w1_24]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  Json::Value params;
  params["output"] = dir.filePath( "anomaly.tif" ).toStdString();
  params["tile_size"] = 4096; // 16.7M pixels x (Welford + 3 floats) > 256 MiB
  CHECK( runCode( "rs:temporal_anomaly", params, dir.path().toStdString() ) ==
         ErrorCode::InvalidParameter );
}

TEST_CASE( "temporal SAR fusion applies the source scale/offset [R1-operators-P2-30]",
           "[mixed][w1_24]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const QString optical = writeFloatStack( dir.filePath( "optical.tif" ), 2, 1,
                                           { { 3.0f, 4.0f } } );
  {
    GDALDatasetH ds = GDALOpen( optical.toUtf8().constData(), GA_Update );
    REQUIRE( ds != nullptr );
    GDALRasterBandH band = GDALGetRasterBand( ds, 1 );
    GDALSetRasterScale( band, 2.0 );
    GDALSetRasterOffset( band, 1.0 );
    GDALSetDescription( band, "dn" );
    GDALClose( ds );
  }
  const QString sar = writeFloatStack( dir.filePath( "sar.tif" ), 2, 1, { { 5.0f, 6.0f } } );
  const QString output = dir.filePath( "fused.tif" );
  Json::Value params;
  params["optical"] = optical.toStdString();
  params["sar"] = sar.toStdString();
  params["output"] = output.toStdString();
  static_cast<void>( runOperator( "rs:temporal_sar_fusion", params, dir.path().toStdString() ) );

  // optical = 2*DN + 1: 3 -> 7, 4 -> 9. The raw read used to copy 3/4.
  const std::vector<float> values = readBand( output, 1 );
  REQUIRE( values.size() == 2 );
  CHECK( values[0] == 7.0f );
  CHECK( values[1] == 9.0f );
}
