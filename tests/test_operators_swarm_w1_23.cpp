/***************************************************************************
  tests/test_operators_swarm_w1_23.cpp — Cluster W1-23 regression cases.

  Covers SAR/registration operator honesty:
    * rs:recode refuses fractional class labels and out-of-range target ids;
    * rs:register_images requires a georeferenced reference grid;
    * rs:rx_anomaly needs at least two background pixels;
    * rs:sar_coregister validates minPeakRatio against the kernel's
      best/second >= ratio comparison;
    * rs:sar_polsar_decompose honors assumeReciprocity on explicit channels;
    * rs:sar_speckle validates the geocode band state for EVERY filtered
      band when band=0;
    * rs:sar_terrain_flatten refuses non-finite heading/look azimuth;
    * rs:sar_terrain_masks does not stamp default geometry as measured and
      refuses non-finite look azimuths;
    * rs:sar_unwrap validates the provider timeout;
    * rs:spectral_derivative validates explicit wavelength entries.
 ***************************************************************************/

#include "support/r4_operator_fixtures.h"

#include <catch2/catch_test_macros.hpp>

#include <operators/framework/rs_operator_error.h>
#include <operators/framework/rs_operator_registry.h>

#include <gdal.h>

#include <QTemporaryDir>

#include <cmath>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

using namespace r4fixtures;
using sicnu::operators::ErrorCode;

namespace
{

QString writeFloatStack( const QString &path, int w, int h,
                         const std::vector<std::vector<float>> &bands,
                         const std::vector<std::pair<const char *, const char *>> &metadata = {} )
{
  GDALAllRegister();
  GDALDriverH driver = GDALGetDriverByName( "GTiff" );
  REQUIRE( driver != nullptr );
  GDALDatasetH ds = GDALCreate( driver, path.toUtf8().constData(), w, h,
                                static_cast<int>( bands.size() ), GDT_Float32, nullptr );
  REQUIRE( ds != nullptr );
  setGrid( ds, h );
  for ( const auto &entry : metadata )
    GDALSetMetadataItem( ds, entry.first, entry.second, nullptr );
  for ( std::size_t b = 0; b < bands.size(); ++b )
    REQUIRE( GDALRasterIO( GDALGetRasterBand( ds, static_cast<int>( b ) + 1 ), GF_Write, 0, 0,
                           w, h, const_cast<float *>( bands[b].data() ), w, h, GDT_Float32,
                           0, 0 ) == CE_None );
  GDALClose( ds );
  return path;
}

/// Float32 GeoTIFF WITHOUT georeferencing.
QString writeUnreferencedFloat( const QString &path, int w, int h,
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

bool hasDatasetMetadata( const QString &path, const char *key )
{
  GDALDatasetH ds = GDALOpen( path.toUtf8().constData(), GA_ReadOnly );
  REQUIRE( ds != nullptr );
  const char *value = GDALGetMetadataItem( ds, key, nullptr );
  const bool present = value != nullptr && *value != '\0';
  GDALClose( ds );
  return present;
}

} // namespace

TEST_CASE( "recode refuses fractional class labels [F-S-operators-rs-07-06]",
           "[mixed][w1_23]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const QString input =
    writeFloatRaster( dir.filePath( "labels.tif" ), 2, 2,
                      { { 1.0f, 1.5f, 2.0f, 2.0f } }, false, 0.0 );
  Json::Value params;
  params["input"] = input.toStdString();
  params["output"] = dir.filePath( "out.tif" ).toStdString();
  params["recode_map"] = Json::Value( Json::objectValue );
  params["recode_map"]["1"] = 2;
  CHECK( runCode( "rs:recode", params, dir.path().toStdString() ) ==
         ErrorCode::InvalidInputData );
}

TEST_CASE( "recode refuses an out-of-range target class id [R1-operators-P2-17]",
           "[mixed][w1_23]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const QString input =
    writeFloatRaster( dir.filePath( "labels.tif" ), 2, 2,
                      { { 1.0f, 1.0f, 2.0f, 2.0f } }, false, 0.0 );
  Json::Value params;
  params["input"] = input.toStdString();
  params["output"] = dir.filePath( "out.tif" ).toStdString();
  params["recode_map"] = Json::Value( Json::objectValue );
  params["recode_map"]["1"] = 70000; // would resize the palette by 70001
  CHECK( runCode( "rs:recode", params, dir.path().toStdString() ) ==
         ErrorCode::InvalidParameter );
}

TEST_CASE( "register_images requires a georeferenced reference [F-S-operators-rs-07-04]",
           "[mixed][w1_23]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  std::vector<float> values( 16 * 16 );
  for ( std::size_t i = 0; i < values.size(); ++i )
    values[i] = static_cast<float>( i % 17 );
  const QString source = writeUnreferencedFloat( dir.filePath( "src.tif" ), 16, 16, values );
  const QString reference = writeUnreferencedFloat( dir.filePath( "ref.tif" ), 16, 16, values );

  Json::Value params;
  params["source"] = source.toStdString();
  params["reference"] = reference.toStdString();
  params["output"] = dir.filePath( "registered.tif" ).toStdString();
  CHECK( runCode( "rs:register_images", params, dir.path().toStdString() ) ==
         ErrorCode::InvalidInputData );
}

TEST_CASE( "rx_anomaly needs at least two background pixels [F-S-operators-rs-07-07]",
           "[mixed][w1_23]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const QString input = writeFloatStack( dir.filePath( "one.tif" ), 1, 1,
                                         { { 1.0f }, { 2.0f } } );
  Json::Value params;
  params["input"] = input.toStdString();
  params["output"] = dir.filePath( "rx.tif" ).toStdString();
  CHECK( runCode( "rs:rx_anomaly", params, dir.path().toStdString() ) ==
         ErrorCode::InvalidInputData );
}

TEST_CASE( "coregister validates minPeakRatio as best/second >= 1 [F-S-operators-rs-08-01]",
           "[mixed][w1_23]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  Json::Value params;
  params["master"] = ( dir.filePath( "m.tif" ) ).toStdString();
  params["slave"] = ( dir.filePath( "s.tif" ) ).toStdString();
  params["minPeakRatio"] = 0.9; // the old (0,1] range could never refuse
  CHECK( runCode( "rs:sar_coregister", params, dir.path().toStdString() ) ==
         ErrorCode::InvalidParameter );
}

TEST_CASE( "polsar_decompose honors assumeReciprocity on explicit channels "
           "[F-S-operators-rs-09-02]",
           "[mixed][w1_23]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const QString input = writeFloatStack( dir.filePath( "stack.tif" ), 2, 2,
                                         { { 1.0f, 1.0f, 1.0f, 1.0f },
                                           { 1.0f, 1.0f, 1.0f, 1.0f },
                                           { 1.0f, 1.0f, 1.0f, 1.0f } } );
  Json::Value params;
  params["input"] = input.toStdString();
  params["output"] = dir.filePath( "pol.tif" ).toStdString();
  params["hhBand"] = 1;
  params["vvBand"] = 2;
  params["hvBand"] = 3;
  params["vhBand"] = 4;
  params["assumeReciprocity"] = 0;
  CHECK( runCode( "rs:sar_polsar_decompose", params, dir.path().toStdString() ) ==
         ErrorCode::InvalidParameter );
}

TEST_CASE( "speckle band=0 validates every band's geocode state [F-S-operators-rs-09-01]",
           "[mixed][w1_23]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const QString input = writeFloatStack(
    dir.filePath( "geocode.tif" ), 4, 4,
    { std::vector<float>( 16, 1.0f ), std::vector<float>( 16, 30.0f ) },
    { { "SICNU_SAR_GEOCODE_BAND_STATES", "sigma0,mask_class" },
      { "SICNU_RADIOMETRIC_STATE", "sigma0" } } );
  Json::Value params;
  params["input"] = input.toStdString();
  params["output"] = dir.filePath( "filtered.tif" ).toStdString();
  params["band"] = 0;
  CHECK( runCode( "rs:sar_speckle", params, dir.path().toStdString() ) ==
         ErrorCode::InvalidParameter );
}

TEST_CASE( "terrain_flatten refuses a non-finite heading [F-S-operators-rs-10-03]",
           "[mixed][w1_23]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const QString input = writeFloatStack( dir.filePath( "input.tif" ), 4, 4,
                                         { std::vector<float>( 16, 1.0f ) } );
  Json::Value params;
  params["input"] = input.toStdString();
  params["dem"] = input.toStdString(); // never opened: geometry validation fires first
  params["output"] = dir.filePath( "flat.tif" ).toStdString();
  params["headingDeg"] = std::numeric_limits<double>::quiet_NaN();
  CHECK( runCode( "rs:sar_terrain_flatten", params, dir.path().toStdString() ) ==
         ErrorCode::InvalidParameter );
}

TEST_CASE( "terrain_masks does not stamp default geometry as measured "
           "[F-S-operators-rs-10-01]",
           "[mixed][w1_23]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const QString dem = writeFloatStack( dir.filePath( "dem.tif" ), 6, 6,
                                       { std::vector<float>( 36, 100.0f ) } );
  const QString output = dir.filePath( "mask.tif" );
  Json::Value params;
  params["dem"] = dem.toStdString();
  params["output"] = output.toStdString();
  params["product"] = "layover_shadow_mask";
  static_cast<void>( runOperator( "rs:sar_terrain_masks", params, dir.path().toStdString() ) );

  // The 35°/0° defaults (and the 90° look azimuth they derive) are guesses:
  // they must not be published as scene metadata.
  CHECK_FALSE( hasDatasetMetadata( output, "SICNU_SAR_INCIDENCE_DEG" ) );
  CHECK_FALSE( hasDatasetMetadata( output, "SICNU_SAR_HEADING_DEG" ) );
  CHECK_FALSE( hasDatasetMetadata( output, "SICNU_SAR_LOOK_AZIMUTH_DEG" ) );
}

TEST_CASE( "terrain_masks refuses a non-finite look azimuth [F-S-operators-rs-10-02]",
           "[mixed][w1_23]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const QString dem = writeFloatStack( dir.filePath( "dem.tif" ), 4, 4,
                                       { std::vector<float>( 16, 100.0f ) } );
  Json::Value params;
  params["dem"] = dem.toStdString();
  params["output"] = dir.filePath( "mask.tif" ).toStdString();
  params["product"] = "layover_shadow_mask";
  params["incidence"] = 35.0;
  params["heading"] = 0.0;
  params["lookAzimuthDeg"] = std::numeric_limits<double>::quiet_NaN();
  CHECK( runCode( "rs:sar_terrain_masks", params, dir.path().toStdString() ) ==
         ErrorCode::InvalidParameter );
}

TEST_CASE( "sar_unwrap validates the provider timeout [R1-operators-P2-20]",
           "[mixed][w1_23]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  Json::Value params;
  params["input"] = ( dir.filePath( "in.tif" ) ).toStdString();
  params["output"] = ( dir.filePath( "out.tif" ) ).toStdString();
  params["provider"] = "generic";
  params["providerArgs"] = Json::Value( Json::arrayValue );
  params["providerArgs"].append( "{input}" );
  params["providerTimeoutSec"] = std::numeric_limits<double>::quiet_NaN();
  CHECK( runCode( "rs:sar_unwrap", params, dir.path().toStdString() ) ==
         ErrorCode::InvalidParameter );
}

TEST_CASE( "spectral_derivative refuses non-numeric wavelength entries "
           "[R1-operators-P2-19]",
           "[mixed][w1_23]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const QString input = writeFloatStack( dir.filePath( "cube.tif" ), 2, 2,
                                         { { 1.0f, 2.0f, 3.0f, 4.0f },
                                           { 2.0f, 3.0f, 4.0f, 5.0f } } );
  Json::Value wavelengths( Json::arrayValue );
  wavelengths.append( "not-a-wavelength" );
  wavelengths.append( 2.0 );
  Json::Value params;
  params["input"] = input.toStdString();
  params["output"] = dir.filePath( "deriv.tif" ).toStdString();
  params["wavelengths"] = wavelengths;
  CHECK( runCode( "rs:spectral_derivative", params, dir.path().toStdString() ) ==
         ErrorCode::InvalidInputData );
}
