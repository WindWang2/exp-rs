/***************************************************************************
  tests/test_buildci_swarm_w2b_02.cpp — Cluster W2b-02 regression cases.

  Pins the cartography/help/lab data repairs from this cluster:
    chart bar variants write defaults.chart.kind, DEM styles declare a
    stretch, templates do not recommend unplaced charts, the dark print
    variant carries a full light palette, help key parameters match the
    operator schemas, lab12 carries its guided steps, lab10 matches the
    256x256 fixture, SAR grading uses the UTM grid, lab11 expects the
    documented export name, and the OBIA pipeline uses the real training
    samples file.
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
QString readFile( const QString &relativePath )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( relativePath ) );
  if ( !file.open( QIODevice::ReadOnly ) )
    return QString();
  return QString::fromUtf8( file.readAll() );
}

QJsonObject loadJson( const QString &relativePath )
{
  return QJsonDocument::fromJson( readFile( relativePath ).toUtf8() ).object();
}

} // namespace

TEST_CASE( "chart bar variants set the chart default kind", "[buildci][w2b_02][cartography]" )
{
  const QJsonObject bar = loadJson( QStringLiteral( "data/cartography/components/chart--bar.json" ) );
  REQUIRE_FALSE( bar.isEmpty() );
  bool found = false;
  for ( const QJsonValue &value : bar.value( QStringLiteral( "variants" ) ).toArray() )
  {
    const QJsonObject variant = value.toObject();
    if ( variant.value( QStringLiteral( "id" ) ).toString() == QStringLiteral( "stacked" ) )
    {
      found = variant.value( QStringLiteral( "defaults" ) ).toObject().value( QStringLiteral( "chart" ) ).toObject()
                .value( QStringLiteral( "kind" ) ).toString() == QStringLiteral( "stacked_bar" );
    }
  }
  CHECK( found );

  const QJsonObject dem = loadJson( QStringLiteral( "data/cartography/styles/style.dem-hillshade.json" ) );
  CHECK( dem.value( QStringLiteral( "raster" ) ).toObject().value( QStringLiteral( "stretch" ) ).toObject()
           .value( QStringLiteral( "percentile" ) ).toInt() == 2 );
}

TEST_CASE( "templates place their charts and inverts the dark print variant", "[buildci][w2b_02][cartography]" )
{
  const QJsonObject poster = loadJson( QStringLiteral( "data/cartography/templates/poster-a0-foundation.json" ) );
  REQUIRE_FALSE( poster.isEmpty() );
  CHECK_FALSE( poster.value( QStringLiteral( "recommended_components" ) ).toArray().contains( QJsonValue( QStringLiteral( "chart/summary-table" ) ) ) );

  const QJsonObject vegetation = loadJson( QStringLiteral( "data/cartography/templates/vegetation-index-a3l.json" ) );
  bool hasProfile = false;
  for ( const QJsonValue &value : vegetation.value( QStringLiteral( "slots" ) ).toArray() )
  {
    const QJsonObject slot = value.toObject();
    if ( slot.value( QStringLiteral( "role" ) ).toString() == QStringLiteral( "chart.profile" ) )
    {
      const QJsonArray rect = slot.value( QStringLiteral( "rect_mm" ) ).toArray();
      hasProfile = rect.size() == 4 && rect.at( 0 ).toDouble() + rect.at( 2 ).toDouble() <= 420.0
                   && rect.at( 1 ).toDouble() + rect.at( 3 ).toDouble() <= 297.0;
    }
  }
  CHECK( hasProfile );

  const QJsonObject dark = loadJson( QStringLiteral( "data/cartography/tokens/scientific-dark.json" ) );
  const QJsonObject printVariant = dark.value( QStringLiteral( "variants" ) ).toObject().value( QStringLiteral( "print" ) ).toObject();
  CHECK( printVariant.value( QStringLiteral( "colors" ) ).toObject().value( QStringLiteral( "panel" ) ).toString() == QStringLiteral( "#f2f2f2" ) );
  CHECK( printVariant.value( QStringLiteral( "palettes" ) ).toObject().contains( QStringLiteral( "qualitative" ) ) );
}

TEST_CASE( "help key parameters match operator schemas", "[buildci][w2b_02][help]" )
{
  const QString optical = readFile( QStringLiteral( "data/help/operators/optical.json" ) );
  REQUIRE_FALSE( optical.isEmpty() );
  CHECK( optical.contains( QStringLiteral( "\"numComponents\"" ) ) );
  CHECK_FALSE( optical.contains( QStringLiteral( "\"componentCount\"" ) ) );

  const QString terrain = readFile( QStringLiteral( "data/help/operators/terrain.json" ) );
  CHECK( terrain.contains( QStringLiteral( "c_correction" ) ) );
  CHECK_FALSE( terrain.contains( QStringLiteral( "scs+c" ) ) );
}

TEST_CASE( "labs follow the stepless contract and match their fixtures", "[buildci][w2b_02][labs]" )
{
  const QJsonObject lab12 = loadJson( QStringLiteral( "data/labs/lab12_sar_processing.lab.json" ) );
  CHECK( lab12.value( QStringLiteral( "spec_version" ) ).toInt() == 2 );
  CHECK_FALSE( lab12.contains( QStringLiteral( "steps" ) ) );

  const QJsonObject lab10 = loadJson( QStringLiteral( "data/labs/data-specs/lab10_hyperspectral_analysis.json" ) );
  const QJsonObject grid = lab10.value( QStringLiteral( "grid" ) ).toObject();
  CHECK( grid.value( QStringLiteral( "width" ) ).toInt() == 256 );
  CHECK( grid.value( QStringLiteral( "height" ) ).toInt() == 256 );
  const QString lab10Text = readFile( QStringLiteral( "data/labs/data-specs/lab10_hyperspectral_analysis.json" ) );
  CHECK( lab10Text.contains( QStringLiteral( "[0,86)" ) ) );
  CHECK( lab10Text.contains( QStringLiteral( "x=90" ) ) );
  CHECK( lab10Text.contains( QStringLiteral( "max(x, 1/255)" ) ) );

  const QString hsiGenerator = readFile( QStringLiteral( "scripts/gen_lab_fixtures.py" ) );
  CHECK( hsiGenerator.contains( QStringLiteral( "HSI_WIDTH, HSI_HEIGHT = 256, 256" ) ) );
  CHECK( hsiGenerator.contains( QStringLiteral( "if x < 86:" ) ) );
  CHECK( hsiGenerator.contains( QStringLiteral( "a = (x - 86) / 8.0" ) ) );
  CHECK( hsiGenerator.contains( QStringLiteral( "if x < 171:" ) ) );
  CHECK( hsiGenerator.contains( QStringLiteral( "a = (x - 171) / 8.0" ) ) );
  CHECK( hsiGenerator.contains( QStringLiteral( "quantize8_positive(v + rng.normal() * 0.004)" ) ) );
  CHECK_FALSE( hsiGenerator.contains( QStringLiteral( "-PIXEL * 2" ) ) );

  const QString hsiPack = readFile( QStringLiteral( "data/labs/packs/hyperspectral_analysis.pack.json" ) );
  CHECK( hsiPack.contains( QStringLiteral( "256x256" ) ) );
  CHECK( hsiPack.contains( QStringLiteral( "[1/255,1]" ) ) );
  CHECK_FALSE( hsiPack.contains( QStringLiteral( "128x128" ) ) );

  const QJsonObject sarRules = loadJson( QStringLiteral( "data/labs/grading/sar_processing.rules.json" ) );
  bool sarGrid = false;
  for ( const QJsonValue &value : sarRules.value( QStringLiteral( "assertions" ) ).toArray() )
  {
    const QJsonObject rule = value.toObject();
    if ( rule.value( QStringLiteral( "id" ) ).toString() == QStringLiteral( "grid.mask" ) )
    {
      const QJsonObject params = rule.value( QStringLiteral( "params" ) ).toObject();
      sarGrid = params.value( QStringLiteral( "epsg" ) ).toInt() == 32648 && params.value( QStringLiteral( "pixel_size_x" ) ).toDouble() == 10.0;
    }
  }
  CHECK( sarGrid );

  CHECK( readFile( QStringLiteral( "data/labs/grading/cartographic_mapping.rules.json" ) ).contains( QStringLiteral( "lab11_thematic_map.png" ) ) );
}

TEST_CASE( "obia pipeline uses the shipped training samples", "[buildci][w2b_02][pipeline]" )
{
  const QJsonObject pipeline = loadJson( QStringLiteral( "data/pipelines/obia_full_chain.json" ) );
  QString training;
  QString classField;
  for ( const QJsonValue &value : pipeline.value( QStringLiteral( "steps" ) ).toArray() )
  {
    const QJsonObject step = value.toObject();
    if ( step.value( QStringLiteral( "operator" ) ).toString() == QStringLiteral( "rs:obia_classify" ) )
    {
      const QJsonObject params = step.value( QStringLiteral( "params" ) ).toObject();
      training = params.value( QStringLiteral( "training" ) ).toString();
      classField = params.value( QStringLiteral( "classField" ) ).toString();
    }
  }
  CHECK( training == QStringLiteral( "data/samples/training_samples.shp" ) );
  CHECK( classField == QStringLiteral( "class_id" ) );
}
