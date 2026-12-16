/***************************************************************************
  tests/test_buildci_swarm_w6b_02.cpp — Cluster W6b-02 regression cases.

  Static data-contract pins for the build-ci/data findings owned by this
  cluster.  These tests intentionally parse the shipped JSON artifacts rather
  than matching prose substrings wherever a structural assertion is possible.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QSet>
#include <QString>
#include <QStringList>

namespace
{

QString sourcePath( const QString &relativePath )
{
  return QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( relativePath );
}

QJsonDocument loadJsonDocument( const QString &relativePath )
{
  QFile file( sourcePath( relativePath ) );
  if ( !file.open( QIODevice::ReadOnly ) )
    return QJsonDocument();
  return QJsonDocument::fromJson( file.readAll() );
}

QJsonObject loadJsonObject( const QString &relativePath )
{
  return loadJsonDocument( relativePath ).object();
}

QJsonArray loadJsonArray( const QString &relativePath )
{
  return loadJsonDocument( relativePath ).array();
}

QJsonObject capability( const QString &fileName )
{
  return loadJsonObject( QStringLiteral( "data/processing/algorithm_meta/capability/%1.json" ).arg( fileName ) )
    .value( QStringLiteral( "capability" ) ).toObject();
}

QJsonArray arrayMember( const QJsonObject &object, const QString &key )
{
  return object.value( key ).toArray();
}

bool failureHas( const QJsonObject &cap, const QString &code, const QString &needle )
{
  const QJsonArray modes = arrayMember( cap, QStringLiteral( "failure_modes" ) );
  for ( const QJsonValue &value : modes )
  {
    const QJsonObject mode = value.toObject();
    const QString text = mode.value( QStringLiteral( "when" ) ).toString() + QLatin1Char( ' ' )
                         + mode.value( QStringLiteral( "remedy" ) ).toString();
    if ( mode.value( QStringLiteral( "code" ) ).toString() == code && text.contains( needle ) )
      return true;
  }
  return false;
}

QJsonObject inputPort( const QJsonObject &cap, const QString &name )
{
  const QJsonArray inputs = cap.value( QStringLiteral( "io" ) ).toObject()
                              .value( QStringLiteral( "inputs" ) ).toArray();
  for ( const QJsonValue &value : inputs )
  {
    const QJsonObject input = value.toObject();
    if ( input.value( QStringLiteral( "name" ) ).toString() == name )
      return input;
  }
  return QJsonObject();
}

QJsonObject outputPort( const QJsonObject &cap, const QString &name )
{
  const QJsonArray outputs = cap.value( QStringLiteral( "io" ) ).toObject()
                               .value( QStringLiteral( "outputs" ) ).toArray();
  for ( const QJsonValue &value : outputs )
  {
    const QJsonObject output = value.toObject();
    if ( output.value( QStringLiteral( "name" ) ).toString() == name )
      return output;
  }
  return QJsonObject();
}

QJsonObject parameter( const QJsonObject &cap, const QString &name )
{
  const QJsonArray parameters = cap.value( QStringLiteral( "io" ) ).toObject()
                                  .value( QStringLiteral( "parameters" ) ).toArray();
  for ( const QJsonValue &value : parameters )
  {
    const QJsonObject parameterObject = value.toObject();
    if ( parameterObject.value( QStringLiteral( "name" ) ).toString() == name )
      return parameterObject;
  }
  return QJsonObject();
}

QStringList stringList( const QJsonArray &array )
{
  QStringList out;
  for ( const QJsonValue &value : array )
    out << value.toString();
  return out;
}

} // namespace

TEST_CASE( "cartography token sets declare screen variants and exact ramps [F-O-data-cartography-tokens-01-02/F-O-data-cartography-tokens-01-03]",
           "[buildci][w6b_02][data]" )
{
  const QJsonObject dark = loadJsonObject( QStringLiteral( "data/cartography/tokens/scientific-dark.json" ) );
  const QJsonObject screen = dark.value( QStringLiteral( "variants" ) ).toObject()
                               .value( QStringLiteral( "screen" ) ).toObject();
  REQUIRE_FALSE( screen.isEmpty() );
  const QJsonObject styles = screen.value( QStringLiteral( "typography" ) ).toObject()
                               .value( QStringLiteral( "styles" ) ).toObject();
  CHECK( styles.value( QStringLiteral( "title" ) ).toObject().value( QStringLiteral( "size_pt" ) ).toInt() == 22 );
  CHECK( styles.value( QStringLiteral( "source_note" ) ).toObject().value( QStringLiteral( "size_pt" ) ).toInt() == 9 );
  CHECK( styles.value( QStringLiteral( "chart" ) ).toObject().value( QStringLiteral( "size_pt" ) ).toInt() == 11 );
  CHECK( screen.value( QStringLiteral( "lines" ) ).toObject().value( QStringLiteral( "frame_mm" ) ).toDouble() == 0.8 );
  const QJsonObject chart = screen.value( QStringLiteral( "chart" ) ).toObject();
  CHECK( chart.value( QStringLiteral( "font_pt" ) ).toInt() == 11 );
  CHECK( chart.value( QStringLiteral( "width_px" ) ).toInt() == 640 );
  CHECK( chart.value( QStringLiteral( "height_px" ) ).toInt() == 400 );
  CHECK( dark.value( QStringLiteral( "variants" ) ).toObject().contains( QStringLiteral( "print" ) ) );

  const QJsonObject light = loadJsonObject( QStringLiteral( "data/cartography/tokens/scientific-light.json" ) );
  const QJsonArray diverging = light.value( QStringLiteral( "palettes" ) ).toObject()
                                 .value( QStringLiteral( "diverging" ) ).toArray();
  REQUIRE( diverging.size() == 9 );
  CHECK( diverging.at( 0 ).toString() == QStringLiteral( "#b2182b" ) );
  CHECK( diverging.at( 8 ).toString() == QStringLiteral( "#2166ac" ) );
}

TEST_CASE( "fault verifier requires rules and assertions together [F-O-data-misc-01-06]",
           "[buildci][w6b_02][data]" )
{
  const QJsonObject schema = loadJsonObject( QStringLiteral( "data/faultlab/faults.schema.json" ) );
  const QJsonObject verifier = schema.value( QStringLiteral( "properties" ) ).toObject()
                                 .value( QStringLiteral( "expected" ) ).toObject()
                                 .value( QStringLiteral( "properties" ) ).toObject()
                                 .value( QStringLiteral( "verifier" ) ).toObject();
  REQUIRE_FALSE( verifier.isEmpty() );
  CHECK_FALSE( verifier.contains( QStringLiteral( "anyOf" ) ) );
  const QJsonArray allOf = verifier.value( QStringLiteral( "allOf" ) ).toArray();
  REQUIRE( allOf.size() == 2 );

  const QString first = QString::fromUtf8( QJsonDocument( allOf.at( 0 ).toObject().value( QStringLiteral( "anyOf" ) ).toArray().at( 0 ).toObject() ).toJson( QJsonDocument::Compact ) );
  const QString second = QString::fromUtf8( QJsonDocument( allOf.at( 1 ).toObject().value( QStringLiteral( "anyOf" ) ).toArray().at( 0 ).toObject() ).toJson( QJsonDocument::Compact ) );
  CHECK( first.contains( QStringLiteral( "rules_ref" ) ) );
  CHECK( second.contains( QStringLiteral( "must_fail_assertions" ) ) );
}

TEST_CASE( "diagnostic categories are complete and family derived [F-O-data-help-01-02]",
           "[buildci][w6b_02][data]" )
{
  const QJsonArray entries = loadJsonArray( QStringLiteral( "data/help/diagnostics.json" ) );
  REQUIRE( entries.size() == 163 );
  const QHash<QString, QString> expected{
    { QStringLiteral( "harness" ), QStringLiteral( "脚手架" ) },
    { QStringLiteral( "operator" ), QStringLiteral( "算子" ) },
    { QStringLiteral( "geospatial" ), QStringLiteral( "地理空间" ) },
    { QStringLiteral( "dataset" ), QStringLiteral( "数据集" ) },
    { QStringLiteral( "preflight" ), QStringLiteral( "预检" ) },
    { QStringLiteral( "rs" ), QStringLiteral( "SAR" ) },
    { QStringLiteral( "env" ), QStringLiteral( "环境" ) },
  };
  QSet<QString> families;
  for ( const QJsonValue &value : entries )
  {
    const QJsonObject entry = value.toObject();
    const QString family = entry.value( QStringLiteral( "family" ) ).toString();
    families.insert( family );
    REQUIRE( expected.contains( family ) );
    CHECK( entry.value( QStringLiteral( "category" ) ).toString() == expected.value( family ) );
  }
  CHECK( families.size() == expected.size() );
}

TEST_CASE( "operator help uses implemented parameter semantics [F-O-data-help-operators-01-04/F-O-data-help-operators-01-03]",
           "[buildci][w6b_02][data]" )
{
  const QJsonArray changeEntries = loadJsonArray( QStringLiteral( "data/help/operators/change.json" ) );
  REQUIRE_FALSE( changeEntries.isEmpty() );
  const QJsonArray parameters = changeEntries.at( 0 ).toObject().value( QStringLiteral( "parameters" ) ).toArray();
  QHash<QString, QString> meanings;
  for ( const QJsonValue &value : parameters )
  {
    const QJsonObject parameterObject = value.toObject();
    meanings.insert( parameterObject.value( QStringLiteral( "name" ) ).toString(),
                     parameterObject.value( QStringLiteral( "meaning" ) ).toString() );
  }
  CHECK( meanings.value( QStringLiteral( "thresholdMethod" ) ).contains( QStringLiteral( "manual（手动固定阈值）" ) ) );
  CHECK( meanings.value( QStringLiteral( "threshold" ) ).contains( QStringLiteral( "thresholdMethod=manual" ) ) );
  CHECK_FALSE( meanings.value( QStringLiteral( "threshold" ) ).contains( QStringLiteral( "fixed 模式" ) ) );

  const QJsonArray sarEntries = loadJsonArray( QStringLiteral( "data/help/operators/sar.json" ) );
  REQUIRE_FALSE( sarEntries.isEmpty() );
  const QString summary = sarEntries.at( 0 ).toObject().value( QStringLiteral( "summary" ) ).toString();
  CHECK( summary.contains( QStringLiteral( "sigma0" ) ) );
  CHECK( summary.contains( QStringLiteral( "linear power 或 dB" ) ) );
  CHECK_FALSE( summary.contains( QStringLiteral( "beta0" ) ) );
  CHECK_FALSE( summary.contains( QStringLiteral( "gamma0" ) ) );
}

TEST_CASE( "lab10 documents quantization zeros and lab12 uses canonical prerequisites [F-O-data-labs-02-04/F-O-data-labs-02-02]",
           "[buildci][w6b_02][data]" )
{
  const QJsonObject lab10 = loadJsonObject( QStringLiteral( "data/labs/lab10_hyperspectral_analysis.labspec.json" ) );
  const QString dataDescription = lab10.value( QStringLiteral( "data" ) ).toObject()
                                    .value( QStringLiteral( "description" ) ).toString();
  CHECK( dataDescription.contains( QStringLiteral( "round(x·255)/255" ) ) );
  CHECK( dataDescription.contains( QStringLiteral( "舍入为 0" ) ) );
  const QJsonArray notes = lab10.value( QStringLiteral( "notes" ) ).toArray();
  bool positiveFloorNote = false;
  for ( const QJsonValue &value : notes )
  {
    const QString note = value.toString();
    positiveFloorNote = positiveFloorNote || ( note.contains( QStringLiteral( "严格正谱" ) )
                                               && note.contains( QStringLiteral( "max(x, 1/255)" ) ) );
    CHECK_FALSE( note.contains( QStringLiteral( "量化后仍 > 0" ) ) );
  }
  CHECK( positiveFloorNote );

  const QJsonObject lab12 = loadJsonObject( QStringLiteral( "data/labs/lab12_sar_processing.lab.json" ) );
  const QStringList prerequisites = stringList( lab12.value( QStringLiteral( "prerequisite_knowledge" ) ).toArray() );
  CHECK( prerequisites.contains( QStringLiteral( "lab01_image_enhancement（空间滤波概念）" ) ) );
  CHECK( prerequisites.contains( QStringLiteral( "lab04_change_detection（光学变化检测，作对照）" ) ) );
  CHECK_FALSE( prerequisites.contains( QStringLiteral( "lab1_image_enhancement（空间滤波概念）" ) ) );
  CHECK_FALSE( prerequisites.contains( QStringLiteral( "lab4_change_detection（光学变化检测，作对照）" ) ) );
}

TEST_CASE( "SAR fixture generator writes change truth on the imagery grid [F-O-data-labs-01-03]",
           "[buildci][w6b_02][labs]" )
{
  QFile file( sourcePath( QStringLiteral( "scripts/gen_lab_fixtures.py" ) ) );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  const QString script = QString::fromUtf8( file.readAll() );
  REQUIRE_FALSE( script.isEmpty() );

  CHECK( script.contains( QStringLiteral( "grid=None" ) ) );
  const int truthCall = script.indexOf( QStringLiteral( "write_gtiff(p, [change_gt]" ) );
  REQUIRE( truthCall >= 0 );
  CHECK( script.mid( truthCall, 160 ).contains( QStringLiteral( "grid=sar_grid" ) ) );
}

TEST_CASE( "pipeline examples and toolbox coverage data use truthful contracts [F-O-data-misc-01-03/F-O-data-processing-01-01]",
           "[buildci][w6b_02][data]" )
{
  const QJsonObject pipeline = loadJsonObject( QStringLiteral( "data/pipelines/ndvi_smooth.json" ) );
  const QJsonArray steps = pipeline.value( QStringLiteral( "steps" ) ).toArray();
  REQUIRE( steps.size() == 2 );
  const QJsonObject blurParams = steps.at( 1 ).toObject().value( QStringLiteral( "params" ) ).toObject();
  CHECK( blurParams.value( QStringLiteral( "kernelSize" ) ).toInt() == 5 );
  CHECK( blurParams.value( QStringLiteral( "sigma" ) ).toDouble() == 1.0 );
  CHECK_FALSE( blurParams.contains( QStringLiteral( "ksize" ) ) );
  CHECK_FALSE( blurParams.contains( QStringLiteral( "sigmaX" ) ) );

  const QJsonObject manifest = loadJsonObject( QStringLiteral( "data/processing/toolbox_manifest.json" ) );
  const QJsonObject categories = manifest.value( QStringLiteral( "categories" ) ).toObject();
  REQUIRE_FALSE( categories.isEmpty() );
  for ( auto it = categories.begin(); it != categories.end(); ++it )
  {
    CHECK_FALSE( it.value().toObject().contains( QStringLiteral( "target_pct" ) ) );
    CHECK( it.value().toObject().value( QStringLiteral( "required" ) ).isArray() );
  }
}

TEST_CASE( "image fusion and deterministic kmeans capabilities match implementation [F-O-data-processing-algorithm-meta-02-03/F-O-data-processing-algorithm-meta-02-04]",
           "[buildci][w6b_02][data]" )
{
  const QJsonObject fusion = capability( QStringLiteral( "rs-image-fusion" ) );
  const QStringList prerequisites = stringList( arrayMember( fusion, QStringLiteral( "prerequisites" ) ) );
  bool heterogeneousGridPrerequisite = false;
  for ( const QString &prerequisite : prerequisites )
  {
    heterogeneousGridPrerequisite = heterogeneousGridPrerequisite
                                    || ( prerequisite.contains( QStringLiteral( "像元尺寸可不同" ) )
                                         && prerequisite.contains( QStringLiteral( "MS 会按 pan 网格重采样" ) ) );
    CHECK_FALSE( prerequisite.contains( QStringLiteral( "位于同一网格" ) ) );
  }
  CHECK( heterogeneousGridPrerequisite );
  CHECK( failureHas( fusion, QStringLiteral( "GRID_MISMATCH" ), QStringLiteral( "像元尺寸本身可不同" ) ) );
  CHECK( failureHas( fusion, QStringLiteral( "GRID_MISMATCH" ), QStringLiteral( "不要用 rs:align 把全色降到多光谱分辨率" ) ) );

  const QJsonObject kmeans = capability( QStringLiteral( "rs-kmeans-classification" ) );
  const QJsonArray modes = arrayMember( kmeans, QStringLiteral( "failure_modes" ) );
  for ( const QJsonValue &value : modes )
  {
    const QString text = QString::fromUtf8( QJsonDocument( value.toObject() ).toJson( QJsonDocument::Compact ) );
    CHECK_FALSE( text.contains( QStringLiteral( "seed" ) ) );
    CHECK_FALSE( text.contains( QStringLiteral( "随机种子" ) ) );
  }
  CHECK( kmeans.value( QStringLiteral( "determinism" ) ).toObject().value( QStringLiteral( "grade" ) ).toString()
         == QStringLiteral( "bit_exact" ) );
}

TEST_CASE( "sar capability sidecars keep truthful calibration contracts [F-O-data-processing-algorithm-meta-03-04/F-O-data-processing-algorithm-meta-04-05/F-O-data-help-operators-01-03]",
           "[buildci][w6b_02][data]" )
{
  const QJsonObject calibrate = capability( QStringLiteral( "rs-sar-calibrate" ) );
  const QStringList prerequisites = stringList( arrayMember( calibrate, QStringLiteral( "prerequisites" ) ) );
  CHECK( prerequisites.size() == 1 );
  CHECK( prerequisites.at( 0 ).contains( QStringLiteral( "per-row calibration LUT sidecar" ) ) );
  const QString calibrateSummary = calibrate.value( QStringLiteral( "summary" ) ).toString();
  CHECK( calibrateSummary.contains( QStringLiteral( "sigma0" ) ) );
  CHECK_FALSE( calibrateSummary.contains( QStringLiteral( "sigma0/gamma0/beta0" ) ) );
  CHECK_FALSE( calibrateSummary.contains( QStringLiteral( "gamma0/beta0" ) ) );

  const QJsonObject geocode = capability( QStringLiteral( "rs-sar-geocode" ) );
  const QStringList geocodePrerequisites = stringList( arrayMember( geocode, QStringLiteral( "prerequisites" ) ) );
  int calibrationMentions = 0;
  bool hasDetailedCalibrationContract = false;
  for ( const QString &prerequisite : geocodePrerequisites )
  {
    if ( prerequisite.contains( QStringLiteral( "Calibrate first: rs:sar_calibrate -> rs:sar_geocode" ) ) )
      ++calibrationMentions;
    if ( prerequisite.contains( QStringLiteral( "SICNU_SAR_CALIBRATION=sigma0" ) ) )
      hasDetailedCalibrationContract = true;
  }
  CHECK( calibrationMentions == 1 );
  CHECK( hasDetailedCalibrationContract );
  CHECK_FALSE( geocodePrerequisites.contains( QStringLiteral( "Calibrate first: rs:sar_calibrate -> rs:sar_geocode." ) ) );

  QFile sarPage( sourcePath( QStringLiteral( "pi/knowledge/capability-sar.md" ) ) );
  REQUIRE( sarPage.open( QIODevice::ReadOnly ) );
  const QString sarPageText = QString::fromUtf8( sarPage.readAll() );
  const int calibratePage = sarPageText.indexOf( QStringLiteral( "## rs:sar_calibrate" ) );
  REQUIRE( calibratePage >= 0 );
  const int calibratePageEnd = sarPageText.indexOf( QStringLiteral( "\n## " ), calibratePage + 1 );
  const QString calibrateSection = calibratePageEnd > calibratePage
                                   ? sarPageText.mid( calibratePage, calibratePageEnd - calibratePage )
                                   : sarPageText.mid( calibratePage );
  CHECK( calibrateSection.contains( QStringLiteral( "转换为 sigma0" ) ) );
  CHECK_FALSE( calibrateSection.contains( QStringLiteral( "sigma0/gamma0/beta0" ) ) );

  const int geocodePage = sarPageText.indexOf( QStringLiteral( "## rs:sar_geocode" ) );
  REQUIRE( geocodePage >= 0 );
  const int geocodePageEnd = sarPageText.indexOf( QStringLiteral( "\n## " ), geocodePage + 1 );
  const QString geocodeSection = geocodePageEnd > geocodePage
                                 ? sarPageText.mid( geocodePage, geocodePageEnd - geocodePage )
                                 : sarPageText.mid( geocodePage );
  CHECK_FALSE( geocodeSection.contains( QStringLiteral( "Calibrate first: rs:sar_calibrate -> rs:sar_geocode.；" ) ) );

  const QJsonObject unwrap = capability( QStringLiteral( "rs-sar-unwrap" ) );
  const QJsonObject quality = inputPort( unwrap, QStringLiteral( "qualityInput" ) );
  REQUIRE_FALSE( quality.isEmpty() );
  CHECK_FALSE( quality.value( QStringLiteral( "required" ) ).toBool() );
}

TEST_CASE( "temporal capability sidecars expose grid SAR and real monitor failures [F-O-data-processing-algorithm-meta-04-02/F-O-data-processing-algorithm-meta-04-04/F-O-data-processing-algorithm-meta-04-03]",
           "[buildci][w6b_02][data]" )
{
  const QJsonObject composite = capability( QStringLiteral( "rs-temporal-composite" ) );
  CHECK( composite.value( QStringLiteral( "crs" ) ).toObject()
           .value( QStringLiteral( "requires_shared_grid" ) ).toBool() );
  CHECK( failureHas( composite, QStringLiteral( "GRID_MISMATCH" ), QStringLiteral( "网格不一致" ) ) );

  const QJsonObject indexSeries = capability( QStringLiteral( "rs-temporal-index-series" ) );
  CHECK( indexSeries.value( QStringLiteral( "crs" ) ).toObject()
           .value( QStringLiteral( "requires_shared_grid" ) ).toBool() );
  CHECK( failureHas( indexSeries, QStringLiteral( "GRID_MISMATCH" ), QStringLiteral( "网格不一致" ) ) );

  const QJsonObject relations = loadJsonObject( QStringLiteral( "data/processing/algorithm_meta/capability/capability_relations.json" ) );
  const QStringList sharedGrid = stringList( arrayMember( relations, QStringLiteral( "requires_shared_grid" ) ) );
  CHECK( sharedGrid.contains( QStringLiteral( "rs:temporal_index_series" ) ) );

  const QJsonObject gapFill = capability( QStringLiteral( "rs-temporal-gap-fill" ) );
  const QStringList modalities = stringList( arrayMember( gapFill, QStringLiteral( "modality" ) ) );
  CHECK( modalities.contains( QStringLiteral( "optical" ) ) );
  CHECK( modalities.contains( QStringLiteral( "sar" ) ) );
  const QStringList roles = stringList( parameter( gapFill, QStringLiteral( "band_role" ) )
                                          .value( QStringLiteral( "enum" ) ).toArray() );
  CHECK( roles.contains( QStringLiteral( "vv" ) ) );
  CHECK( roles.contains( QStringLiteral( "vh" ) ) );

  const QJsonObject monitor = capability( QStringLiteral( "rs-temporal-monitor" ) );
  const QStringList monitorModalities = stringList( arrayMember( monitor, QStringLiteral( "modality" ) ) );
  CHECK( monitorModalities.contains( QStringLiteral( "optical" ) ) );
  CHECK( monitorModalities.contains( QStringLiteral( "sar" ) ) );
  const QJsonArray temporalKnowledge = loadJsonArray( QStringLiteral( "data/agent/capabilities/temporal.json" ) );
  QStringList mirrorModalities;
  for ( const QJsonValue &value : temporalKnowledge )
  {
    const QJsonObject entry = value.toObject();
    if ( entry.value( QStringLiteral( "id" ) ).toString() == QStringLiteral( "rs:temporal_monitor" ) )
      mirrorModalities = stringList( arrayMember( entry, QStringLiteral( "modality" ) ) );
  }
  CHECK( mirrorModalities.contains( QStringLiteral( "optical" ) ) );
  CHECK( mirrorModalities.contains( QStringLiteral( "sar" ) ) );
  const QString summary = monitor.value( QStringLiteral( "summary" ) ).toString();
  CHECK( summary.contains( QStringLiteral( "CUSUM" ) ) );
  CHECK( summary.contains( QStringLiteral( "EWMA" ) ) );
  CHECK( summary.contains( QStringLiteral( "Mann-Kendall" ) ) );
  CHECK( !summary.contains( QStringLiteral( "滑动窗口" ) ) );
  CHECK( !summary.contains( QStringLiteral( "警戒" ) ) );
  const QStringList concepts = stringList( monitor.value( QStringLiteral( "teaching_use" ) ).toObject()
                                             .value( QStringLiteral( "concepts" ) ).toArray() );
  CHECK( concepts.contains( QStringLiteral( "CUSUM" ) ) );
  CHECK( concepts.contains( QStringLiteral( "EWMA" ) ) );
  CHECK( concepts.contains( QStringLiteral( "季节性 Mann-Kendall" ) ) );
  CHECK( !concepts.contains( QStringLiteral( "滑动窗口" ) ) );
  CHECK( !concepts.contains( QStringLiteral( "阈值告警" ) ) );
  CHECK( monitor.value( QStringLiteral( "teaching_use" ) ).toObject()
           .value( QStringLiteral( "exercise" ) ).toString().contains( QStringLiteral( "cusum" ) ) );

  const QJsonArray modes = arrayMember( monitor, QStringLiteral( "failure_modes" ) );
  REQUIRE( modes.size() == 3 );
  for ( const QJsonValue &value : modes )
  {
    const QString text = QString::fromUtf8( QJsonDocument( value.toObject() ).toJson( QJsonDocument::Compact ) );
    CHECK_FALSE( text.contains( QStringLiteral( "window/threshold" ) ) );
  }
  CHECK( failureHas( monitor, QStringLiteral( "INVALID_PARAMETER" ), QStringLiteral( "lambda" ) ) );
  CHECK( failureHas( monitor, QStringLiteral( "INVALID_PARAMETER" ), QStringLiteral( "max_pairwork" ) ) );
  CHECK( failureHas( monitor, QStringLiteral( "NOT_SUPPORTED" ), QStringLiteral( "min_observations" ) ) );

  QFile knowledgePage( sourcePath( QStringLiteral( "pi/knowledge/capability-temporal.md" ) ) );
  REQUIRE( knowledgePage.open( QIODevice::ReadOnly ) );
  const QString pageText = QString::fromUtf8( knowledgePage.readAll() );
  const int monitorPage = pageText.indexOf( QStringLiteral( "## rs:temporal_monitor" ) );
  REQUIRE( monitorPage >= 0 );
  const QString monitorSection = pageText.mid( monitorPage, 1200 );
  CHECK( monitorSection.contains( QStringLiteral( "- 模态：optical、sar" ) ) );
  CHECK( pageText.contains( QStringLiteral( "计算 CUSUM、EWMA 或季节性 Mann-Kendall" ) ) );
  CHECK( pageText.contains( QStringLiteral( "`INVALID_PARAMETER` — seasonal_mk 的 scenes²×tilePixels 超过 max_pairwork" ) ) );
  CHECK( !pageText.contains( QStringLiteral( "季度滑动监测" ) ) );
  CHECK( !pageText.contains( QStringLiteral( "阈值告警" ) ) );
}

TEST_CASE( "terrain and zonal capabilities describe automatic CRS handling [F-O-data-processing-algorithm-meta-05-05/F-O-data-processing-algorithm-meta-05-04]",
           "[buildci][w6b_02][data]" )
{
  const QJsonObject terrain = capability( QStringLiteral( "rs-terrain-analysis" ) );
  const QJsonArray terrainModes = arrayMember( terrain, QStringLiteral( "failure_modes" ) );
  for ( const QJsonValue &value : terrainModes )
    CHECK( value.toObject().value( QStringLiteral( "code" ) ).toString() != QStringLiteral( "CRS_MISMATCH" ) );
  const QStringList limitations = stringList( arrayMember( terrain, QStringLiteral( "limitations" ) ) );
  bool geographicConversionNote = false;
  for ( const QString &limitation : limitations )
    geographicConversionNote = geographicConversionNote
                               || ( limitation.contains( QStringLiteral( "地理坐标系 DEM 会自动" ) )
                                    && limitation.contains( QStringLiteral( "米制投影 DEM 校核" ) ) );
  CHECK( geographicConversionNote );

  const QJsonObject zonal = capability( QStringLiteral( "rs-zonal-stats" ) );
  const QStringList prerequisites = stringList( arrayMember( zonal, QStringLiteral( "prerequisites" ) ) );
  bool automaticReprojection = false;
  for ( const QString &prerequisite : prerequisites )
  {
    automaticReprojection = automaticReprojection
                            || ( prerequisite.contains( QStringLiteral( "自动重投影" ) )
                                 && prerequisite.contains( QStringLiteral( "无需先用 rs:align" ) ) );
    CHECK_FALSE( prerequisite.contains( QStringLiteral( "必要时先 rs:align" ) ) );
  }
  CHECK( automaticReprojection );
  CHECK( failureHas( zonal, QStringLiteral( "CRS_MISMATCH" ), QStringLiteral( "缺少 CRS" ) ) );

  bool invalidParameterHonest = false;
  for ( const QJsonValue &value : arrayMember( zonal, QStringLiteral( "failure_modes" ) ) )
  {
    const QJsonObject failure = value.toObject();
    if ( failure.value( QStringLiteral( "code" ) ).toString() != QStringLiteral( "INVALID_PARAMETER" ) )
      continue;
    const QString when = failure.value( QStringLiteral( "when" ) ).toString();
    const QString remedy = failure.value( QStringLiteral( "remedy" ) ).toString();
    invalidParameterHonest = when.contains( QStringLiteral( "bands" ) )
                             && remedy.contains( QStringLiteral( "count/min/max/mean/stddev" ) )
                             && remedy.contains( QStringLiteral( "median" ) )
                             && !remedy.contains( QStringLiteral( "sum" ) )
                             && !when.contains( QStringLiteral( "统计量名称" ) );
  }
  CHECK( invalidParameterHonest );
}

TEST_CASE( "segment stats capability reports only implemented statistics", "[buildci][w6b_02][data]" )
{
  const QJsonObject segmentStats = capability( QStringLiteral( "rs-segment-stats" ) );
  const QString summary = segmentStats.value( QStringLiteral( "summary" ) ).toString();
  CHECK( summary.contains( QStringLiteral( "面积" ) ) );
  CHECK( summary.contains( QStringLiteral( "均值" ) ) );
  CHECK_FALSE( summary.contains( QStringLiteral( "方差" ) ) );
  CHECK_FALSE( summary.contains( QStringLiteral( "占比" ) ) );

  const QString limitations = stringList( arrayMember( segmentStats, QStringLiteral( "limitations" ) ) ).join( QLatin1Char( ' ' ) );
  CHECK( limitations.contains( QStringLiteral( "area_pixels" ) ) );
  CHECK( limitations.contains( QStringLiteral( "mean_b" ) ) );
  CHECK_FALSE( limitations.contains( QStringLiteral( "方差" ) ) );
  CHECK_FALSE( limitations.contains( QStringLiteral( "占比" ) ) );

  const QJsonObject teaching = segmentStats.value( QStringLiteral( "teaching_use" ) ).toObject();
  CHECK_FALSE( teaching.value( QStringLiteral( "exercise" ) ).toString().contains( QStringLiteral( "方差" ) ) );
  const QString scenes = stringList( segmentStats.value( QStringLiteral( "applicability" ) ).toObject()
                                       .value( QStringLiteral( "scenes" ) ).toArray() ).join( QLatin1Char( ' ' ) );
  CHECK_FALSE( scenes.contains( QStringLiteral( "异质性诊断" ) ) );
}

TEST_CASE( "table and json outputs are published in algorithm catalogs [F-O-data-processing-algorithm-meta-05-06/F-O-data-processing-algorithm-meta-06-01]",
           "[buildci][w6b_02][data]" )
{
  const QJsonObject zonalCapabilityFile = loadJsonObject( QStringLiteral( "data/processing/algorithm_meta/capability/rs-zonal-stats.json" ) );
  CHECK( zonalCapabilityFile.value( QStringLiteral( "output" ) ).toString() == QStringLiteral( "table" ) );
  const QJsonArray zonalOutputs = zonalCapabilityFile.value( QStringLiteral( "capability" ) ).toObject()
                                    .value( QStringLiteral( "io" ) ).toObject()
                                    .value( QStringLiteral( "outputs" ) ).toArray();
  REQUIRE( zonalOutputs.size() == 1 );
  CHECK( zonalOutputs.at( 0 ).toObject().value( QStringLiteral( "data_kind" ) ).toString() == QStringLiteral( "table" ) );
  CHECK( zonalOutputs.at( 0 ).toObject().value( QStringLiteral( "file_format" ) ).toString() == QStringLiteral( "csv" ) );

  const QJsonObject classify = loadJsonObject( QStringLiteral( "data/processing/algorithm_meta/rs-classify.json" ) );
  CHECK( classify.value( QStringLiteral( "output" ) ).toString() == QStringLiteral( "json" ) );
  const QJsonObject classifyCapabilityFile = loadJsonObject( QStringLiteral( "data/processing/algorithm_meta/capability/rs-classify.json" ) );
  const QJsonArray classifyOutputs = classifyCapabilityFile.value( QStringLiteral( "capability" ) ).toObject()
                                       .value( QStringLiteral( "io" ) ).toObject()
                                       .value( QStringLiteral( "outputs" ) ).toArray();
  QJsonObject classifyOutput;
  for ( const QJsonValue &value : classifyOutputs )
  {
    const QJsonObject row = value.toObject();
    if ( row.value( QStringLiteral( "name" ) ).toString() == QStringLiteral( "output" ) )
      classifyOutput = row;
  }
  REQUIRE_FALSE( classifyOutput.isEmpty() );
  CHECK( classifyOutput.value( QStringLiteral( "data_kind" ) ).toString() == QStringLiteral( "json" ) );
  CHECK( classifyOutput.value( QStringLiteral( "file_format" ) ).toString() == QStringLiteral( "json" ) );
}

TEST_CASE( "detection output is published as vector data [F-O-data-processing-algorithm-meta-01-02]",
           "[buildci][w6b_02][data]" )
{
  const QJsonObject detect = loadJsonObject( QStringLiteral( "data/processing/algorithm_meta/rs-detect.json" ) );
  CHECK( detect.value( QStringLiteral( "output" ) ).toString() == QStringLiteral( "vector" ) );

  const QJsonObject cap = capability( QStringLiteral( "rs-detect" ) );
  const QJsonObject output = outputPort( cap, QStringLiteral( "output" ) );
  REQUIRE_FALSE( output.isEmpty() );
  CHECK( output.value( QStringLiteral( "data_kind" ) ).toString() == QStringLiteral( "vector" ) );
  CHECK( output.value( QStringLiteral( "file_format" ) ).toString() == QStringLiteral( "vector" ) );
  const QJsonObject outputParameter = parameter( cap, QStringLiteral( "output" ) );
  REQUIRE_FALSE( outputParameter.isEmpty() );
  CHECK( outputParameter.value( QStringLiteral( "type" ) ).toString() == QStringLiteral( "vector" ) );

  QFile pageFile( sourcePath( QStringLiteral( "pi/knowledge/capability-classification.md" ) ) );
  REQUIRE( pageFile.open( QIODevice::ReadOnly ) );
  const QString page = QString::fromUtf8( pageFile.readAll() );
  const int detectSection = page.indexOf( QStringLiteral( "## rs:detect" ) );
  REQUIRE( detectSection >= 0 );
  const int nextSection = page.indexOf( QStringLiteral( "\n## rs:" ), detectSection + 1 );
  REQUIRE( nextSection > detectSection );
  const QString detectText = page.mid( detectSection, nextSection - detectSection );
  CHECK( detectText.contains( QStringLiteral( "output（vector）" ) ) );
  CHECK_FALSE( detectText.contains( QStringLiteral( "output（raster）" ) ) );
}

TEST_CASE( "image enhancement declares streaming memory behavior [F-O-data-processing-algorithm-meta-02-02]",
           "[buildci][w6b_02][data]" )
{
  const QJsonObject enhancement = capability( QStringLiteral( "rs-image-enhancement" ) );
  const QJsonObject determinism = enhancement.value( QStringLiteral( "determinism" ) ).toObject();
  CHECK( determinism.value( QStringLiteral( "memory_policy" ) ).toString() == QStringLiteral( "multipass_streaming" ) );
  CHECK( determinism.value( QStringLiteral( "large_raster_safe" ) ).toBool() );
}

TEST_CASE( "HJ-1 CCD uses published spectral ranges [F-O-data-products-01-03]",
           "[buildci][w6b_02][data]" )
{
  const QJsonObject hj = loadJsonObject( QStringLiteral( "data/products/sensor_profiles/hj.json" ) );
  const QJsonArray bands = hj.value( QStringLiteral( "sensors" ) ).toObject()
                             .value( QStringLiteral( "hj_ccd" ) ).toObject()
                             .value( QStringLiteral( "bands" ) ).toArray();
  REQUIRE( bands.size() == 4 );
  CHECK( bands.at( 0 ).toObject().value( QStringLiteral( "spectral_range_um" ) ).toString() == QStringLiteral( "0.43-0.52" ) );
  CHECK( bands.at( 0 ).toObject().value( QStringLiteral( "wavelength_nm" ) ).toDouble() == 475.0 );
  CHECK( bands.at( 3 ).toObject().value( QStringLiteral( "spectral_range_um" ) ).toString() == QStringLiteral( "0.76-0.90" ) );
  CHECK( bands.at( 3 ).toObject().value( QStringLiteral( "wavelength_nm" ) ).toDouble() == 830.0 );
}

TEST_CASE( "pipeline schema scopes aliases and rejects operator-less steps [F-O-data-misc-01-04]",
           "[buildci][w6b_02][data]" )
{
  const QJsonObject schema = loadJsonObject( QStringLiteral( "data/schemas/pipeline_schema.json" ) );
  const QJsonObject step = schema.value( QStringLiteral( "properties" ) ).toObject()
                             .value( QStringLiteral( "steps" ) ).toObject()
                             .value( QStringLiteral( "items" ) ).toObject();
  const QJsonObject properties = step.value( QStringLiteral( "properties" ) ).toObject();
  CHECK( properties.value( QStringLiteral( "operatorId" ) ).toObject()
           .value( QStringLiteral( "description" ) ).toString().contains( QStringLiteral( "legacy --pipeline runner does not read" ) ) );
  CHECK( properties.value( QStringLiteral( "name" ) ).toObject()
           .value( QStringLiteral( "description" ) ).toString().contains( QStringLiteral( "legacy --pipeline runner does not read" ) ) );
  CHECK( properties.value( QStringLiteral( "arguments" ) ).toObject()
           .value( QStringLiteral( "description" ) ).toString().contains( QStringLiteral( "use params there" ) ) );
  const QJsonArray alternatives = step.value( QStringLiteral( "anyOf" ) ).toArray();
  REQUIRE( alternatives.size() == 3 );
  QSet<QString> requiredKeys;
  for ( const QJsonValue &alternative : alternatives )
  {
    const QJsonArray required = alternative.toObject().value( QStringLiteral( "required" ) ).toArray();
    REQUIRE( required.size() == 1 );
    requiredKeys.insert( required.at( 0 ).toString() );
  }
  CHECK( requiredKeys.contains( QStringLiteral( "operator" ) ) );
  CHECK( requiredKeys.contains( QStringLiteral( "operatorId" ) ) );
  CHECK( requiredKeys.contains( QStringLiteral( "name" ) ) );
}

TEST_CASE( "spectral library artifact conforms to its root schema keys [F-O-data-misc-01-05]",
           "[buildci][w6b_02][data]" )
{
  const QJsonObject library = loadJsonObject( QStringLiteral( "data/spectral/library.json" ) );
  const QJsonObject schema = loadJsonObject( QStringLiteral( "data/spectral/library.schema.json" ) );
  REQUIRE_FALSE( library.isEmpty() );
  REQUIRE_FALSE( schema.isEmpty() );
  const QJsonObject properties = schema.value( QStringLiteral( "properties" ) ).toObject();
  for ( auto it = library.begin(); it != library.end(); ++it )
  {
    INFO( "unexpected spectral-library root key: " << it.key().toStdString() );
    CHECK( properties.contains( it.key() ) );
  }
  CHECK_FALSE( library.contains( QStringLiteral( "$schema" ) ) );
  CHECK( schema.value( QStringLiteral( "additionalProperties" ) ).toBool() == false );
}

TEST_CASE( "radiometric glossary distinguishes spectral and broadband units [F-O-data-terms-01-02]",
           "[buildci][w6b_02][data]" )
{
  const QJsonArray terms = loadJsonArray( QStringLiteral( "data/terms/rs_glossary.json" ) );
  QHash<QString, QString> definitions;
  for ( const QJsonValue &value : terms )
  {
    const QJsonObject term = value.toObject();
    definitions.insert( term.value( QStringLiteral( "en" ) ).toString(),
                        term.value( QStringLiteral( "definition_zh" ) ).toString() );
  }
  CHECK( definitions.value( QStringLiteral( "radiance" ) ).contains( QStringLiteral( "光谱辐射亮度" ) ) );
  CHECK( definitions.value( QStringLiteral( "radiance" ) ).contains( QStringLiteral( "W·m⁻²·sr⁻¹·μm⁻¹" ) ) );
  CHECK( definitions.value( QStringLiteral( "irradiance" ) ).contains( QStringLiteral( "宽带辐照度" ) ) );
  CHECK( definitions.value( QStringLiteral( "irradiance" ) ).contains( QStringLiteral( "W·m⁻²" ) ) );
}

TEST_CASE( "glossary schema invariants are enforced on shipped terms [F-O-data-terms-01-01]",
           "[buildci][w6b_02][data]" )
{
  const QJsonObject schema = loadJsonObject( QStringLiteral( "data/terms/rs_glossary.schema.json" ) );
  const QJsonObject termSchema = schema.value( QStringLiteral( "$defs" ) ).toObject()
                                   .value( QStringLiteral( "term" ) ).toObject();
  REQUIRE( termSchema.value( QStringLiteral( "additionalProperties" ) ).toBool() == false );
  REQUIRE( termSchema.value( QStringLiteral( "properties" ) ).toObject()
             .value( QStringLiteral( "alias" ) ).toObject()
             .value( QStringLiteral( "uniqueItems" ) ).toBool() );

  QSet<QString> allowedKeys;
  const QJsonObject properties = termSchema.value( QStringLiteral( "properties" ) ).toObject();
  for ( auto it = properties.begin(); it != properties.end(); ++it )
    allowedKeys.insert( it.key() );
  QSet<QString> categories;
  const QJsonArray categoryEnum = properties.value( QStringLiteral( "category" ) ).toObject()
                                    .value( QStringLiteral( "enum" ) ).toArray();
  for ( const QJsonValue &value : categoryEnum )
    categories.insert( value.toString() );

  const QJsonArray terms = loadJsonArray( QStringLiteral( "data/terms/rs_glossary.json" ) );
  REQUIRE_FALSE( terms.isEmpty() );
  QSet<QString> englishTerms;
  for ( const QJsonValue &value : terms )
  {
    const QJsonObject term = value.toObject();
    for ( auto it = term.begin(); it != term.end(); ++it )
    {
      INFO( "unknown glossary key: " << it.key().toStdString() );
      CHECK( allowedKeys.contains( it.key() ) );
    }
    for ( const QString &required : { QStringLiteral( "en" ), QStringLiteral( "zh" ), QStringLiteral( "definition_zh" ), QStringLiteral( "category" ) } )
    {
      INFO( "missing required glossary key: " << required.toStdString() );
      CHECK( term.contains( required ) );
    }
    const QString english = term.value( QStringLiteral( "en" ) ).toString();
    CHECK_FALSE( english.isEmpty() );
    CHECK_FALSE( englishTerms.contains( english ) );
    englishTerms.insert( english );
    CHECK( categories.contains( term.value( QStringLiteral( "category" ) ).toString() ) );

    QSet<QString> aliases;
    const QJsonArray aliasArray = term.value( QStringLiteral( "alias" ) ).toArray();
    for ( const QJsonValue &alias : aliasArray )
    {
      CHECK_FALSE( aliases.contains( alias.toString() ) );
      aliases.insert( alias.toString() );
    }
  }

  for ( const QJsonValue &value : terms )
  {
    const QJsonObject term = value.toObject();
    const QJsonArray related = term.value( QStringLiteral( "related" ) ).toArray();
    for ( const QJsonValue &reference : related )
    {
      INFO( "unresolved glossary related term: " << reference.toString().toStdString() );
      CHECK( englishTerms.contains( reference.toString() ) );
    }
  }
}

TEST_CASE( "SAR-capable temporal operators advertise the SAR modality", "[buildci][w6b_02][data]" )
{
  const QDir dir( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "data/processing/algorithm_meta/capability" ) ) );
  const QStringList files = dir.entryList( { QStringLiteral( "rs-temporal-*.json" ) }, QDir::Files, QDir::Name );
  REQUIRE_FALSE( files.isEmpty() );
  QStringList missing;
  for ( const QString &fileName : files )
  {
    const QJsonObject cap = capability( fileName.mid( 0, fileName.size() - 5 ) );
    bool sarRole = false;
    const QJsonArray parameters = cap.value( QStringLiteral( "io" ) ).toObject()
                                    .value( QStringLiteral( "parameters" ) ).toArray();
    for ( const QJsonValue &parameterValue : parameters )
    {
      const QJsonObject parameter = parameterValue.toObject();
      if ( parameter.value( QStringLiteral( "name" ) ).toString() != QStringLiteral( "band_role" ) )
        continue;
      for ( const QJsonValue &choice : parameter.value( QStringLiteral( "enum" ) ).toArray() )
        sarRole = sarRole || choice.toString() == QStringLiteral( "vv" ) || choice.toString() == QStringLiteral( "vh" );
    }
    if ( !sarRole )
      continue;
    const QStringList modalities = stringList( arrayMember( cap, QStringLiteral( "modality" ) ) );
    if ( !modalities.contains( QStringLiteral( "sar" ) ) )
      missing.append( fileName );
  }
  INFO( missing.join( QLatin1Char( ',' ) ).toStdString() );
  CHECK( missing.isEmpty() );
}
