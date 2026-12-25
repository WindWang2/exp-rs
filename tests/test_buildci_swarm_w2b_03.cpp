/***************************************************************************
  tests/test_buildci_swarm_w2b_03.cpp — Cluster W2b-03 regression cases.

  Pins the capability/sensor data repairs from this cluster: multi-raster
  operators declare the shared grid they enforce, detect publishes vectors,
  image enhancement is streaming, proximity/threshold/zonal/resample
  descriptions match their implementations, and the CBERS/GF profiles no
  longer invent band numbers or FWHM values.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>
#include <QJsonValue>

namespace
{
QJsonObject loadJson( const QString &relativePath )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( relativePath ) );
  if ( !file.open( QIODevice::ReadOnly ) )
    return QJsonObject();
  return QJsonDocument::fromJson( file.readAll() ).object();
}

QJsonObject loadCapability( const QString &name )
{
  return loadJson( QStringLiteral( "data/processing/algorithm_meta/capability/" ) + name + QStringLiteral( ".json" ) );
}

} // namespace

TEST_CASE( "multi-raster capabilities require a shared grid", "[buildci][w2b_03][capability]" )
{
  for ( const QString &name : { QStringLiteral( "rs-change" ), QStringLiteral( "rs-feature-stack" ),
                                QStringLiteral( "rs-sar-interferogram" ), QStringLiteral( "rs-segment-stats" ),
                                QStringLiteral( "rs-topographic-correction" ) } )
  {
    const QJsonObject capability = loadCapability( name );
    REQUIRE_FALSE( capability.isEmpty() );
    CHECK( capability.value( QStringLiteral( "capability" ) ).toObject().value( QStringLiteral( "crs" ) ).toObject()
             .value( QStringLiteral( "requires_shared_grid" ) ).toBool() );
  }
}

TEST_CASE( "temporal collection capabilities require a shared grid", "[buildci][w2b_03][capability]" )
{
  // Every operator through rs_temporal_collection_input.cpp's prepareTemporalRun
  // uses TemporalPreflight's default requireSameGrid=true. rs:temporal_sar_fusion
  // declares the same contract directly on its two raster ports.
  for ( const QString &name : { QStringLiteral( "rs-temporal-anomaly" ), QStringLiteral( "rs-temporal-breakpoints" ),
                                QStringLiteral( "rs-temporal-composite" ), QStringLiteral( "rs-temporal-decompose" ),
                                QStringLiteral( "rs-temporal-extract-regions" ), QStringLiteral( "rs-temporal-extract-series" ),
                                QStringLiteral( "rs-temporal-gap-fill" ), QStringLiteral( "rs-temporal-harmonic-breaks" ),
                                QStringLiteral( "rs-temporal-harmonic-fit" ), QStringLiteral( "rs-temporal-index-series" ),
                                QStringLiteral( "rs-temporal-model-select" ), QStringLiteral( "rs-temporal-monitor" ),
                                QStringLiteral( "rs-temporal-phenology" ), QStringLiteral( "rs-temporal-phenology-multi" ),
                                QStringLiteral( "rs-temporal-region-features" ), QStringLiteral( "rs-temporal-regularize" ),
                                QStringLiteral( "rs-temporal-sar-fusion" ), QStringLiteral( "rs-temporal-seasonal-breaks" ),
                                QStringLiteral( "rs-temporal-sen-trend" ), QStringLiteral( "rs-temporal-smooth" ),
                                QStringLiteral( "rs-temporal-summary" ), QStringLiteral( "rs-temporal-trend" ) } )
  {
    const QJsonObject capability = loadCapability( name );
    REQUIRE_FALSE( capability.isEmpty() );
    INFO( name.toStdString() );
    CHECK( capability.value( QStringLiteral( "capability" ) ).toObject().value( QStringLiteral( "crs" ) ).toObject()
             .value( QStringLiteral( "requires_shared_grid" ) ).toBool() );
  }
}

TEST_CASE( "capability contracts match their implementations", "[buildci][w2b_03][capability]" )
{
  const QJsonObject detect = loadCapability( QStringLiteral( "rs-detect" ) );
  CHECK( detect.value( QStringLiteral( "output" ) ).toString() == QStringLiteral( "vector" ) );

  bool vectorOutput = false;
  for ( const QJsonValue &value : detect.value( QStringLiteral( "capability" ) ).toObject().value( QStringLiteral( "io" ) ).toObject().value( QStringLiteral( "outputs" ) ).toArray() )
  {
    const QJsonObject output = value.toObject();
    if ( output.value( QStringLiteral( "name" ) ).toString() == QStringLiteral( "output" ) )
      vectorOutput = output.value( QStringLiteral( "data_kind" ) ).toString() == QStringLiteral( "vector" );
  }
  CHECK( vectorOutput );

  const QJsonObject enhancement = loadCapability( QStringLiteral( "rs-image-enhancement" ) );
  const QJsonObject determinism = enhancement.value( QStringLiteral( "capability" ) ).toObject().value( QStringLiteral( "determinism" ) ).toObject();
  CHECK( determinism.value( QStringLiteral( "large_raster_safe" ) ).toBool() );
  CHECK( determinism.value( QStringLiteral( "memory_policy" ) ).toString() == QStringLiteral( "multipass_streaming" ) );

  const QJsonObject contrast = loadCapability( QStringLiteral( "rs-contrast-stretch" ) );
  bool nestedNumericPiecewise = false;
  for ( const QJsonValue &value : contrast.value( QStringLiteral( "capability" ) ).toObject().value( QStringLiteral( "io" ) ).toObject()
                                    .value( QStringLiteral( "parameters" ) ).toArray() )
  {
    const QJsonObject param = value.toObject();
    if ( param.value( QStringLiteral( "name" ) ).toString() != QStringLiteral( "piecewisePoints" ) )
      continue;
    const QJsonObject itemSchema = param.value( QStringLiteral( "item_schema" ) ).toObject();
    nestedNumericPiecewise = param.value( QStringLiteral( "array" ) ).toBool()
                             && itemSchema.value( QStringLiteral( "type" ) ).toString() == QStringLiteral( "array" )
                             && itemSchema.value( QStringLiteral( "items" ) ).toObject()
                                  .value( QStringLiteral( "type" ) ).toString() == QStringLiteral( "number" )
                             && itemSchema.value( QStringLiteral( "minItems" ) ).toInt() == 2
                             && itemSchema.value( QStringLiteral( "maxItems" ) ).toInt() == 2
                             && param.value( QStringLiteral( "item_type" ) ).toString() != QStringLiteral( "string" );
  }
  CHECK( nestedNumericPiecewise );
}

TEST_CASE( "capability descriptions match the operators", "[buildci][w2b_03][capability]" )
{
  const QJsonObject proximity = loadCapability( QStringLiteral( "rs-proximity" ) );
  const QJsonArray proximityFailures = proximity.value( QStringLiteral( "capability" ) ).toObject().value( QStringLiteral( "failure_modes" ) ).toArray();
  REQUIRE( !proximityFailures.isEmpty() );
  CHECK( proximityFailures.at( 0 ).toObject().value( QStringLiteral( "when" ) ).toString().contains( QStringLiteral( "0/1" ) ) );
  CHECK( proximity.value( QStringLiteral( "capability" ) ).toObject().value( QStringLiteral( "summary" ) ).toString().contains( QStringLiteral( "像素" ) ) );

  const QJsonObject resample = loadCapability( QStringLiteral( "rs-resample" ) );
  CHECK( resample.value( QStringLiteral( "capability" ) ).toObject().value( QStringLiteral( "failure_modes" ) ).toArray().at( 0 ).toObject()
           .value( QStringLiteral( "remedy" ) ).toString().contains( QStringLiteral( "resampling" ) ) );

  const QJsonObject threshold = loadCapability( QStringLiteral( "rs-threshold-raster" ) );
  CHECK( threshold.value( QStringLiteral( "capability" ) ).toObject().value( QStringLiteral( "summary" ) ).toString().contains( QStringLiteral( "二值" ) ) );
  CHECK( threshold.value( QStringLiteral( "capability" ) ).toObject().value( QStringLiteral( "failure_modes" ) ).toArray().at( 0 ).toObject()
           .value( QStringLiteral( "when" ) ).toString().contains( QStringLiteral( "thresholdMethod" ) ) );

  const QJsonObject zonal = loadCapability( QStringLiteral( "rs-zonal-stats" ) );
  bool zonalMentionsMedian = false;
  bool zonalMentionsQuantile = false;
  for ( const QJsonValue &failureValue : zonal.value( QStringLiteral( "capability" ) ).toObject().value( QStringLiteral( "failure_modes" ) ).toArray() )
  {
    const QString remedy = failureValue.toObject().value( QStringLiteral( "remedy" ) ).toString();
    zonalMentionsMedian = zonalMentionsMedian || remedy.contains( QStringLiteral( "median" ) );
    zonalMentionsQuantile = zonalMentionsQuantile || remedy.contains( QStringLiteral( "quantile" ) );
  }
  CHECK( zonalMentionsMedian );
  CHECK_FALSE( zonalMentionsQuantile );
}

TEST_CASE( "sensor profiles use published identifiers and real FWHM data", "[buildci][w2b_03][sensors]" )
{
  const QJsonObject cbers = loadJson( QStringLiteral( "data/products/sensor_profiles/cbers.json" ) );
  const QJsonObject mux = cbers.value( QStringLiteral( "sensors" ) ).toObject().value( QStringLiteral( "cbers4_mux" ) ).toObject();
  CHECK( mux.value( QStringLiteral( "bands" ) ).toArray().at( 0 ).toObject().value( QStringLiteral( "band" ) ).toString() == QStringLiteral( "B5" ) );
  const QJsonObject wfi = cbers.value( QStringLiteral( "sensors" ) ).toObject().value( QStringLiteral( "cbers4_wfi" ) ).toObject();
  CHECK( wfi.value( QStringLiteral( "gsd_m" ) ).toDouble() == 73.0 );
  CHECK( wfi.value( QStringLiteral( "bands" ) ).toArray().at( 0 ).toObject().value( QStringLiteral( "band" ) ).toString() == QStringLiteral( "B13" ) );

  const QJsonObject gaofen = loadJson( QStringLiteral( "data/products/sensor_profiles/gaofen.json" ) );
  for ( const QString &sensor : { QStringLiteral( "gf1_pms" ), QStringLiteral( "gf2_pms" ) } )
  {
    for ( const QJsonValue &band : gaofen.value( QStringLiteral( "sensors" ) ).toObject().value( sensor ).toObject()
                                    .value( QStringLiteral( "bands" ) ).toArray() )
    {
      CHECK_FALSE( band.toObject().contains( QStringLiteral( "fwhm_nm" ) ) );
    }
  }
}
