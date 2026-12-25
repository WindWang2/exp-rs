// Source-contract regression checks for issue-sweep cluster W6b-01.
//
// These tests intentionally inspect the JSON data artifacts as data.  The
// sweep brief forbids production-code changes in this cluster, so each case
// pins the owned artifact contract that was repaired (or the cross-file part
// that this cluster could repair) without requiring the application runtime.

#include <catch2/catch_test_macros.hpp>

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QPair>
#include <QRegularExpression>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QJsonValue>

#ifndef CMAKE_SOURCE_DIR
#define CMAKE_SOURCE_DIR "."
#endif

namespace {

QString repoPath( const char *relative )
{
  return QString::fromUtf8( CMAKE_SOURCE_DIR ) + QLatin1Char( '/' ) + QString::fromUtf8( relative );
}

QJsonDocument readJson( const char *relative )
{
  QFile file( repoPath( relative ) );
  if ( !file.open( QIODevice::ReadOnly ) )
    return QJsonDocument();
  QJsonParseError error;
  const QJsonDocument doc = QJsonDocument::fromJson( file.readAll(), &error );
  return error.error == QJsonParseError::NoError ? doc : QJsonDocument();
}

QString readText( const char *relative )
{
  QFile file( repoPath( relative ) );
  if ( !file.open( QIODevice::ReadOnly ) )
    return QString();
  return QString::fromUtf8( file.readAll() );
}

QSet<QString> quotedUppercaseTokens( const QString &text )
{
  QSet<QString> out;
  const QRegularExpression re( QStringLiteral( "\"([A-Z0-9_]+)\"" ) );
  QRegularExpressionMatchIterator it = re.globalMatch( text );
  while ( it.hasNext() )
    out.insert( it.next().captured( 1 ) );
  return out;
}

QJsonObject objectAt( const QJsonDocument &doc )
{
  return doc.isObject() ? doc.object() : QJsonObject();
}

QJsonArray arrayValue( const QJsonObject &object, const QString &key )
{
  return object.value( key ).toArray();
}

QStringList stringList( const QJsonArray &array )
{
  QStringList out;
  for ( const QJsonValue &value : array )
    out << value.toString();
  return out;
}

QJsonObject objectById( const QJsonArray &array, const QString &id )
{
  for ( const QJsonValue &value : array )
  {
    const QJsonObject object = value.toObject();
    if ( object.value( QStringLiteral( "id" ) ).toString() == id )
      return object;
  }
  return QJsonObject();
}

QJsonObject taskById( const QJsonObject &bench, const QString &id )
{
  return objectById( bench.value( QStringLiteral( "tasks" ) ).toArray(), id );
}

QJsonObject slotByRole( const QJsonObject &tmpl, const QString &role )
{
  const QJsonArray slotArray = tmpl.value( QStringLiteral( "slots" ) ).toArray();
  for ( const QJsonValue &value : slotArray )
  {
    const QJsonObject slot = value.toObject();
    if ( slot.value( QStringLiteral( "role" ) ).toString() == role )
      return slot;
  }
  return QJsonObject();
}

bool arrayHasString( const QJsonObject &object, const QString &key, const QString &needle )
{
  return stringList( object.value( key ).toArray() ).contains( needle );
}

} // namespace

TEST_CASE( "w6b01 bench wording and suite arithmetic are honest", "[w6b01][bench]" )
{
  const QJsonObject transientCase = objectAt( readJson( "data/agent/bench/cases/classification-transient.json" ) );
  REQUIRE( !transientCase.isEmpty() );
  CHECK( transientCase.value( QStringLiteral( "goal" ) ).toString().contains( QStringLiteral( "classification call" ) ) );
  CHECK( !transientCase.value( QStringLiteral( "goal" ) ).toString().contains( QStringLiteral( "fusion call" ) ) );

  const QJsonObject batch = objectAt( readJson( "data/agent/bench/cases/model-batch-explain.json" ) );
  REQUIRE( !batch.isEmpty() );
  CHECK( batch.value( QStringLiteral( "goal" ) ).toString().contains( QStringLiteral( "batch 32" ) ) );

  const QJsonObject batchScript = objectAt( readJson( "data/agent/bench/scripts/model-batch-explain.json" ) );
  REQUIRE( !batchScript.isEmpty() );
  const QJsonArray batchSteps = arrayValue( batchScript, QStringLiteral( "steps" ) );
  REQUIRE( !batchSteps.isEmpty() );
  CHECK( batchSteps.at( 0 ).toObject().value( QStringLiteral( "input" ) ).toObject()
           .value( QStringLiteral( "batch_size" ) ).toInt() == 32 );

  const QJsonObject suite = objectAt( readJson( "data/agent/bench/suite.json" ) );
  REQUIRE( !suite.isEmpty() );
  CHECK( suite.value( QStringLiteral( "version" ) ).toString() == QStringLiteral( "1.1.1" ) );
  const QString description = suite.value( QStringLiteral( "description" ) ).toString();
  CHECK( description.contains( QStringLiteral( "20 goal-level" ) ) );
  CHECK( description.contains( QStringLiteral( "24 suite entries" ) ) );
  CHECK( description.contains( QStringLiteral( "4 recorded-trajectory replays" ) ) );
  CHECK( arrayValue( suite, QStringLiteral( "cases" ) ).size() == 24 );

  QStringList caseFiles;
  const QJsonArray entries = arrayValue( suite, QStringLiteral( "cases" ) );
  for ( const QJsonValue &entry : entries )
    caseFiles << entry.toObject().value( QStringLiteral( "case" ) ).toString();
  CHECK( caseFiles.contains( QStringLiteral( "cases/optical-inefficient-recorded.json" ) ) );
  CHECK( !caseFiles.contains( QStringLiteral( "cases/classification-inefficient-recorded.json" ) ) );
  CHECK( caseFiles.contains( QStringLiteral( "cases/classification-transient.json" ) ) );
  CHECK( !caseFiles.contains( QStringLiteral( "cases/classification-ensemble-transient.json" ) ) );
}

TEST_CASE( "w6b01 capability metadata no longer contradicts artifact kinds", "[w6b01][capabilities]" )
{
  const QJsonArray spectral = readJson( "data/agent/capabilities/spectral.json" ).array();
  const QJsonObject spectralIndex = objectById( spectral, QStringLiteral( "rs:spectral_index" ) );
  REQUIRE( !spectralIndex.isEmpty() );
  bool foundNdwiVariant = false;
  for ( const QJsonValue &variantValue : arrayValue( spectralIndex, QStringLiteral( "variants" ) ) )
  {
    const QJsonObject when = variantValue.toObject().value( QStringLiteral( "when" ) ).toObject();
    const QStringList values = stringList( when.value( QStringLiteral( "values" ) ).toArray() );
    if ( !values.contains( QStringLiteral( "NDWI" ) ) )
      continue;
    foundNdwiVariant = true;
    CHECK( when.value( QStringLiteral( "param" ) ).toString() == QStringLiteral( "index" ) );
    CHECK( !values.contains( QStringLiteral( "NDWI_MCFEETERS" ) ) );
  }
  REQUIRE( foundNdwiVariant );

  const QJsonArray transforms = readJson( "data/agent/capabilities/spectral_transform.json" ).array();
  for ( const QString id : { QStringLiteral( "rs:endmember_extraction" ), QStringLiteral( "rs:endmember_analysis" ) } )
  {
    const QJsonObject entry = objectById( transforms, id );
    REQUIRE( !entry.isEmpty() );
    CHECK( entry.value( QStringLiteral( "artifacts" ) ).toObject().value( QStringLiteral( "output" ) ).toObject()
             .value( QStringLiteral( "kind" ) ).toString() == QStringLiteral( "table" ) );
    CHECK( !entry.value( QStringLiteral( "verification" ) ).toObject()
             .contains( QStringLiteral( "expected_kind" ) ) );
  }

  const QJsonObject zonalMeta = readJson( "data/processing/algorithm_meta/capability/rs-zonal-stats.json" ).object();
  REQUIRE( zonalMeta.value( QStringLiteral( "output" ) ).toString() == QStringLiteral( "table" ) );
  const QJsonArray filters = readJson( "data/agent/capabilities/filter.json" ).array();
  const QJsonObject zonal = objectById( filters, QStringLiteral( "rs:zonal_stats" ) );
  REQUIRE( !zonal.isEmpty() );
  CHECK( zonal.value( QStringLiteral( "artifacts" ) ).toObject().value( QStringLiteral( "output" ) ).toObject()
           .value( QStringLiteral( "kind" ) ).toString() == QStringLiteral( "table" ) );
  CHECK( !zonal.value( QStringLiteral( "verification" ) ).toObject()
           .contains( QStringLiteral( "expected_kind" ) ) );

  const QDir capabilityDir( repoPath( "data/agent/capabilities" ) );
  const QFileInfoList capabilityFiles = capabilityDir.entryInfoList( { QStringLiteral( "*.json" ) }, QDir::Files, QDir::Name );
  REQUIRE( !capabilityFiles.isEmpty() );
  for ( const QFileInfo &file : capabilityFiles )
  {
    QFile input( file.absoluteFilePath() );
    REQUIRE( input.open( QIODevice::ReadOnly ) );
    CHECK( !QString::fromUtf8( input.readAll() ).contains( QStringLiteral( "expected_kind" ) ) );
  }
}

TEST_CASE( "w6b01 eval cases assert the behavior their names advertise", "[w6b01][evals]" )
{
  const QJsonObject context = objectAt( readJson( "data/agent/evals/cases/context_continuation.json" ) );
  REQUIRE( !context.isEmpty() );
  const QString serialized = QString::fromUtf8( QJsonDocument( context ).toJson( QJsonDocument::Compact ) );
  CHECK( serialized.contains( QStringLiteral( "context/understand-feeds-context-then-caches" ) ) );
  CHECK( !serialized.contains( QStringLiteral( "then-stales" ) ) );
  CHECK( !serialized.contains( QStringLiteral( "marks the context stale" ) ) );

  const QJsonObject plans = objectAt( readJson( "data/agent/evals/cases/long_plan.json" ) );
  REQUIRE( !plans.isEmpty() );
  const QString plansText = QString::fromUtf8( QJsonDocument( plans ).toJson( QJsonDocument::Compact ) );
  CHECK( plansText.contains( QStringLiteral( "plan.steps[7].id" ) ) );
  CHECK( plansText.contains( QStringLiteral( "four-step BSI recipe" ) ) );
  CHECK( plansText.contains( QStringLiteral( "plan.steps[0].id" ) ) );
  CHECK( plansText.contains( QStringLiteral( "plan.steps[1].id" ) ) );
  CHECK( plansText.contains( QStringLiteral( "plan.steps[2].id" ) ) );
  CHECK( plansText.contains( QStringLiteral( "plan.steps[3].id" ) ) );
}

TEST_CASE( "w6b01 recipe metadata matches executable wiring", "[w6b01][recipes]" )
{
  const QJsonObject cube = objectAt( readJson( "data/agent/recipes/classify_feature_cube.json" ) );
  REQUIRE( !cube.isEmpty() );
  const QJsonArray cubeSteps = arrayValue( cube, QStringLiteral( "steps" ) );
  REQUIRE( cubeSteps.size() == 2 );
  const QJsonObject pca = cubeSteps.at( 1 ).toObject();
  CHECK( pca.value( QStringLiteral( "when_param" ) ).toString() == QStringLiteral( "pca" ) );
  CHECK( !pca.contains( QStringLiteral( "params_when_skipped" ) ) );

  const QJsonObject sarBackscatter = objectAt( readJson( "data/agent/recipes/sar_backscatter_visualize.json" ) );
  REQUIRE( !sarBackscatter.isEmpty() );
  CHECK( !sarBackscatter.value( QStringLiteral( "description" ) ).toString().contains( QStringLiteral( "? No:" ) ) );

  const QJsonObject sarWater = objectAt( readJson( "data/agent/recipes/sar_water.json" ) );
  REQUIRE( !sarWater.isEmpty() );
  CHECK( !sarWater.contains( QStringLiteral( "aliases" ) ) );
  CHECK( sarWater.contains( QStringLiteral( "presets" ) ) );
}

TEST_CASE( "w6b01 temporal recipes expose all declared products", "[w6b01][temporal-recipes]" )
{
  const QJsonObject gapFill = objectAt( readJson( "data/agent/recipes/temporal_gap_fill_smooth.json" ) );
  REQUIRE( !gapFill.isEmpty() );
  QStringList outputNames;
  for ( const QJsonValue &value : arrayValue( gapFill, QStringLiteral( "outputs" ) ) )
    outputNames << value.toObject().value( QStringLiteral( "name" ) ).toString();
  CHECK( outputNames.contains( QStringLiteral( "filled" ) ) );
  CHECK( outputNames.contains( QStringLiteral( "smoothed" ) ) );
  QStringList artifactNames;
  for ( const QJsonValue &value : arrayValue( gapFill, QStringLiteral( "expected_artifacts" ) ) )
    artifactNames << value.toObject().value( QStringLiteral( "name" ) ).toString();
  CHECK( artifactNames.contains( QStringLiteral( "filled" ) ) );
  CHECK( artifactNames.contains( QStringLiteral( "smoothed" ) ) );
  CHECK( gapFill.value( QStringLiteral( "description" ) ).toString().contains( QStringLiteral( "independent" ) ) );

  const QJsonObject urban = objectAt( readJson( "data/agent/recipes/temporal_urban_growth.json" ) );
  REQUIRE( !urban.isEmpty() );
  CHECK( !urban.value( QStringLiteral( "description" ) ).toString().contains( QStringLiteral( "breakpoint" ) ) );
}

TEST_CASE( "w6b01 scientific-recipe existence hooks are filesystem targets", "[w6b01][scientific-recipes]" )
{
  for ( const char *path : { "data/agent/scientific_recipes/lab.lab13_hyperspectral_analysis.json",
                             "data/agent/scientific_recipes/lab.lab14_cartographic_mapping.json" } )
  {
    const QJsonObject lab = objectAt( readJson( path ) );
    REQUIRE( !lab.isEmpty() );
    const bool hyperspectral = QString::fromLatin1( path ).contains( QStringLiteral( "lab13" ) );
    bool sawHarvestedJsonHook = false;
    const QString harvestedJson = hyperspectral
      ? QStringLiteral( "data/labs/_tmp/out/lab10/ppi_result.json" )
      : QStringLiteral( "data/labs/_tmp/out/lab11/threshold_stats.json" );

    for ( const QJsonValue &hookValue : arrayValue( lab, QStringLiteral( "verifier_hooks" ) ) )
    {
      const QJsonObject hook = hookValue.toObject();
      const QString kind = hook.value( QStringLiteral( "kind" ) ).toString();
      if ( kind == QStringLiteral( "artifact_exists" ) )
      {
        const QString target = hook.value( QStringLiteral( "target" ) ).toString();
        INFO( std::string( path ) + " target: " + target.toStdString() );
        CHECK( target.startsWith( QStringLiteral( "data/" ) ) );
        sawHarvestedJsonHook = sawHarvestedJsonHook || target == harvestedJson;
      }
      else if ( kind == QStringLiteral( "expected_claim" ) )
      {
        const QString artifact = hook.value( QStringLiteral( "artifact" ) ).toString();
        INFO( std::string( path ) + " claim artifact: " + artifact.toStdString() );
        CHECK( artifact.startsWith( QStringLiteral( "data/" ) ) );
      }
    }
    for ( const QJsonValue &artifactValue : arrayValue( lab.value( QStringLiteral( "evidence" ) ).toObject(), QStringLiteral( "artifacts" ) ) )
    {
      const QString artifactPath = artifactValue.toObject().value( QStringLiteral( "path" ) ).toString();
      INFO( std::string( path ) + " evidence path: " + artifactPath.toStdString() );
      CHECK( artifactPath.startsWith( QStringLiteral( "data/" ) ) );
    }
    CHECK( sawHarvestedJsonHook );
  }
}


TEST_CASE( "w6b01 lab artifact references use harvested filesystem targets", "[w6b01][scientific-recipes]" )
{
  const struct {
    const char *path;
    const char *pseudo;
    const char *harvested;
  } rows[] = {
    { "data/labs/lab10_hyperspectral_analysis.labspec.json",
      "rs:endmember_extraction JSON 结果",
      "data/labs/_tmp/out/lab10/ppi_result.json" },
    { "data/labs/lab13_hyperspectral_analysis.lab.json",
      "rs:endmember_extraction JSON 结果",
      "data/labs/_tmp/out/lab10/ppi_result.json" },
    { "data/labs/grading/lab10_hyperspectral_analysis.intent.json",
      "rs:endmember_extraction 步骤 JSON 结果",
      "data/labs/_tmp/out/lab10/ppi_result.json" },
    { "data/labs/lab11_cartographic_mapping.labspec.json",
      "rs:threshold_raster 步骤统计",
      "data/labs/_tmp/out/lab11/threshold_stats.json" },
    { "data/labs/lab14_cartographic_mapping.lab.json",
      "rs:threshold_raster 步骤统计",
      "data/labs/_tmp/out/lab11/threshold_stats.json" },
    { "data/labs/grading/lab11_cartographic_mapping.intent.json",
      "rs:threshold_raster 步骤统计",
      "data/labs/_tmp/out/lab11/threshold_stats.json" },
  };
  for ( const auto &row : rows )
  {
    const QString text = readText( row.path );
    INFO( std::string( "artifact reference surface: " ) + row.path );
    CHECK( !text.contains( QString::fromUtf8( row.pseudo ) ) );
    CHECK( text.contains( QString::fromUtf8( row.harvested ) ) );
  }
}

TEST_CASE( "w6b01 scientific-recipe preflight operators match executable stages", "[w6b01][scientific-recipes]" )
{
  const QDir dir( repoPath( "data/agent/scientific_recipes" ) );
  const QFileInfoList files = dir.entryInfoList( QStringList{ QStringLiteral( "*.json" ) }, QDir::Files, QDir::Name );
  REQUIRE( !files.isEmpty() );
  for ( const QFileInfo &fileInfo : files )
  {
    QFile file( fileInfo.absoluteFilePath() );
    REQUIRE( file.open( QIODevice::ReadOnly ) );
    const QJsonObject recipe = QJsonDocument::fromJson( file.readAll() ).object();
    REQUIRE( !recipe.isEmpty() );

    QStringList required = stringList( recipe.value( QStringLiteral( "preflight" ) ).toObject()
                                        .value( QStringLiteral( "required_operators" ) ).toArray() );
    QStringList executable;
    for ( const QJsonValue &stageValue : arrayValue( recipe, QStringLiteral( "stages" ) ) )
    {
      const QJsonObject stage = stageValue.toObject();
      if ( stage.value( QStringLiteral( "kind" ) ).toString() == QStringLiteral( "operator" ) )
        executable << stage.value( QStringLiteral( "operator_id" ) ).toString();
    }
    required.sort();
    executable.sort();
    // required_operators is a capability checklist (unique operator ids), while
    // a lab may legitimately execute the same operator in multiple stages.
    required.removeDuplicates();
    executable.removeDuplicates();
    INFO( "scientific recipe: " << fileInfo.fileName().toStdString()
          << " required=" << required.join( ',' ).toStdString()
          << " executable=" << executable.join( ',' ).toStdString() );
    CHECK( required == executable );
  }
}

TEST_CASE( "w6b01 capability enrichment uses the production failure vocabulary", "[w6b01][capabilities]" )
{
  const QString cpp = readText( "src/agent/harness/capability_catalog.cpp" );
  const int cppStart = cpp.indexOf( QStringLiteral( "kFailureModeCodes[]" ) );
  REQUIRE( cppStart >= 0 );
  const int cppEnd = cpp.indexOf( QStringLiteral( "};" ), cppStart );
  REQUIRE( cppEnd > cppStart );
  const QSet<QString> productionCodes = quotedUppercaseTokens( cpp.mid( cppStart, cppEnd - cppStart ) );

  const QString py = readText( "scripts/capability_enrichment.py" );
  const int pyStart = py.indexOf( QStringLiteral( "CLOSED_CODES = {" ) );
  REQUIRE( pyStart >= 0 );
  const int pyEnd = py.indexOf( QStringLiteral( "\n}" ), pyStart );
  REQUIRE( pyEnd > pyStart );
  const QSet<QString> authoredCodes = quotedUppercaseTokens( py.mid( pyStart, pyEnd - pyStart ) );

  CHECK( authoredCodes == productionCodes );
}

TEST_CASE( "w6b01 solution contracts avoid wrong semantics and mirror recipe slots", "[w6b01][solutions]" )
{
  const QJsonObject cloud = objectAt( readJson( "data/agent/solutions/solution.qa.cloud-report.json" ) );
  REQUIRE( !cloud.isEmpty() );
  CHECK( !cloud.contains( QStringLiteral( "style_spec" ) ) );

  const QJsonObject soil = objectAt( readJson( "data/agent/solutions/solution.soil.baresoil-map.json" ) );
  REQUIRE( !soil.isEmpty() );
  CHECK( soil.value( QStringLiteral( "map_template" ) ).toString() == QStringLiteral( "remote-sensing-result-a4l" ) );
  const QJsonArray inputs = arrayValue( soil, QStringLiteral( "input_contracts" ) );
  bool sawPrimary = false;
  bool sawOptionalQa = false;
  for ( const QJsonValue &value : inputs )
  {
    const QJsonObject input = value.toObject();
    sawPrimary = sawPrimary || input.value( QStringLiteral( "name" ) ).toString() == QStringLiteral( "primary" );
    sawOptionalQa = sawOptionalQa || ( input.value( QStringLiteral( "name" ) ).toString() == QStringLiteral( "qa" ) &&
                                      input.value( QStringLiteral( "required" ) ).toBool() == false );
  }
  CHECK( sawPrimary );
  CHECK( sawOptionalQa );

  const QJsonObject uncertainty = objectAt( readJson( "data/agent/solutions/solution.uncertainty.confidence-map.json" ) );
  REQUIRE( !uncertainty.isEmpty() );
  const QString uncertaintyTitle = uncertainty.value( QStringLiteral( "title" ) ).toString();
  const QString uncertaintyDescription = uncertainty.value( QStringLiteral( "description" ) ).toString();
  CHECK_FALSE( uncertaintyTitle.contains( QStringLiteral( "Model uncertainty" ), Qt::CaseInsensitive ) );
  CHECK( uncertaintyDescription.contains( QStringLiteral( "model-free uncertainty proxy" ), Qt::CaseInsensitive ) );
  CHECK( uncertaintyDescription.contains( QStringLiteral( "not inference confidence" ), Qt::CaseInsensitive ) );
  bool sawAnomalyScore = false;
  for ( const QJsonValue &artifact : arrayValue( uncertainty, QStringLiteral( "expected_artifacts" ) ) )
    sawAnomalyScore = sawAnomalyScore || artifact.toObject().value( QStringLiteral( "name" ) ).toString() == QStringLiteral( "anomaly_score" );
  CHECK( sawAnomalyScore );

  const QJsonObject uncertaintyStyle = objectAt( readJson( "data/cartography/styles/style.uncertainty-confidence.json" ) );
  REQUIRE( !uncertaintyStyle.isEmpty() );
  CHECK( uncertaintyStyle.value( QStringLiteral( "description" ) ).toString().contains( QStringLiteral( "normalized anomaly" ), Qt::CaseInsensitive ) );
  const QStringList uncertaintySemantics = stringList( uncertaintyStyle.value( QStringLiteral( "semantics" ) ).toArray() );
  CHECK( uncertaintySemantics.contains( QStringLiteral( "anomaly" ) ) );
  CHECK_FALSE( uncertaintySemantics.contains( QStringLiteral( "confidence" ) ) );

  const QJsonObject uncertaintyTemplate = objectAt( readJson( "data/cartography/templates/model-uncertainty-a4l.json" ) );
  REQUIRE( !uncertaintyTemplate.isEmpty() );
  CHECK_FALSE( uncertaintyTemplate.value( QStringLiteral( "description" ) ).toString().contains( QStringLiteral( "Model uncertainty" ), Qt::CaseInsensitive ) );
  for ( const QJsonValue &slot : arrayValue( uncertaintyTemplate, QStringLiteral( "slots" ) ) )
    CHECK( slot.toObject().value( QStringLiteral( "role" ) ).toString() != QStringLiteral( "chart.metrics" ) );
}

TEST_CASE( "w6b01 benchmark cartography and interaction tasks are discriminating", "[w6b01][benchmarks]" )
{
  const QJsonObject bench = objectAt( readJson( "data/benchmarks/spatial_scientist_tasks.json" ) );
  REQUIRE( !bench.isEmpty() );
  const QJsonObject mp001 = taskById( bench, QStringLiteral( "mp-001" ) );
  const QJsonObject mp009 = taskById( bench, QStringLiteral( "mp-009" ) );
  REQUIRE( !mp001.isEmpty() );
  REQUIRE( !mp009.isEmpty() );

  const QJsonObject frame001 = mp001.value( QStringLiteral( "payload" ) ).toObject()
    .value( QStringLiteral( "mapspec" ) ).toObject()
    .value( QStringLiteral( "map_frames" ) ).toArray().at( 0 ).toObject();
  CHECK( frame001.value( QStringLiteral( "layers" ) ).toArray().size() == 1 );
  const QJsonObject frame009 = mp009.value( QStringLiteral( "payload" ) ).toObject()
    .value( QStringLiteral( "mapspec" ) ).toObject()
    .value( QStringLiteral( "map_frames" ) ).toArray().at( 0 ).toObject();
  CHECK( !frame009.contains( QStringLiteral( "extent" ) ) );
  CHECK( !frame009.contains( QStringLiteral( "layers" ) ) );
  CHECK( arrayHasString( mp009.value( QStringLiteral( "expect" ) ).toObject(), QStringLiteral( "expected_codes" ),
                         QStringLiteral( "MAP_EMPTY_MAP" ) ) );

  const QJsonObject du001 = taskById( bench, QStringLiteral( "du-001" ) );
  const QJsonObject du004 = taskById( bench, QStringLiteral( "du-004" ) );
  CHECK( arrayHasString( du001.value( QStringLiteral( "expect" ) ).toObject(), QStringLiteral( "schema_keys" ),
                         QStringLiteral( "path" ) ) );
  CHECK( arrayHasString( du004.value( QStringLiteral( "expect" ) ).toObject(), QStringLiteral( "schema_keys" ),
                         QStringLiteral( "target" ) ) );

  const QJsonObject wf001 = taskById( bench, QStringLiteral( "wf-001" ) );
  const QJsonObject wf002 = taskById( bench, QStringLiteral( "wf-002" ) );
  REQUIRE( !wf001.isEmpty() );
  REQUIRE( !wf002.isEmpty() );
  for ( const QJsonObject &task : { wf001, wf002 } )
  {
    const QJsonObject expect = task.value( QStringLiteral( "expect" ) ).toObject();
    const QJsonArray verdicts = arrayValue( expect, QStringLiteral( "allowed_verdicts" ) );
    REQUIRE( verdicts.size() == 1 );
    CHECK( verdicts.at( 0 ).toString() == QStringLiteral( "ok" ) );
    const QJsonArray steps = task.value( QStringLiteral( "payload" ) ).toObject()
      .value( QStringLiteral( "workflow" ) ).toObject()
      .value( QStringLiteral( "steps" ) ).toArray();
    REQUIRE( !steps.isEmpty() );
    CHECK( steps.at( 0 ).toObject().value( QStringLiteral( "params" ) ).toObject()
             .value( QStringLiteral( "input" ) ).toString() == QStringLiteral( "tests/fixtures/lab/ndvi_bandpair_reference.tif" ) );
  }

  for ( const char *duplicateId : { "wf-009", "wf-010", "wf-011", "wf-012" } )
    CHECK( taskById( bench, QString::fromLatin1( duplicateId ) ).isEmpty() );

  QSet<QString> allSignatures;
  QSet<QString> workflowSignatures;
  int workflowTaskCount = 0;
  for ( const QJsonValue &value : arrayValue( bench, QStringLiteral( "tasks" ) ) )
  {
    const QJsonObject task = value.toObject();
    const QString signature = QString::fromUtf8( QJsonDocument( task.value( QStringLiteral( "expect" ) ).toObject() ).toJson( QJsonDocument::Compact ) ) +
                              QStringLiteral( "|" ) +
                              QString::fromUtf8( QJsonDocument( task.value( QStringLiteral( "payload" ) ).toObject() ).toJson( QJsonDocument::Compact ) );
    INFO( task.value( QStringLiteral( "id" ) ).toString().toStdString() );
    CHECK( !allSignatures.contains( signature ) );
    allSignatures.insert( signature );
    if ( task.value( QStringLiteral( "category" ) ).toString() != QStringLiteral( "workflow" ) )
      continue;
    ++workflowTaskCount;
    CHECK( !workflowSignatures.contains( signature ) );
    workflowSignatures.insert( signature );
  }
  CHECK( workflowTaskCount == 8 );

  int modelSelectCount = 0;
  for ( const QJsonValue &value : arrayValue( bench, QStringLiteral( "tasks" ) ) )
  {
    const QJsonObject task = value.toObject();
    if ( task.value( QStringLiteral( "expect" ) ).toObject()
           .value( QStringLiteral( "kind" ) ).toString() != QStringLiteral( "model_select" ) )
      continue;
    ++modelSelectCount;
    INFO( task.value( QStringLiteral( "id" ) ).toString().toStdString() );
    const QString expectedModel = task.value( QStringLiteral( "expect" ) ).toObject()
      .value( QStringLiteral( "expected_model_id" ) ).toString();
    CHECK( expectedModel.startsWith( QStringLiteral( "bench-" ) ) );
  }
  CHECK( modelSelectCount == 12 );
}

TEST_CASE( "w6b01 component defaults use consumed fields and honest descriptions", "[w6b01][components]" )
{
  const QJsonObject accuracy = objectAt( readJson( "data/cartography/components/accuracy--report.json" ) );
  REQUIRE( !accuracy.isEmpty() );
  CHECK( accuracy.value( QStringLiteral( "defaults" ) ).toObject().contains( QStringLiteral( "text" ) ) );
  CHECK( !accuracy.value( QStringLiteral( "defaults" ) ).toObject().contains( QStringLiteral( "title" ) ) );

  const QJsonObject statistics = objectAt( readJson( "data/cartography/components/statistics--panel.json" ) );
  REQUIRE( !statistics.isEmpty() );
  CHECK( statistics.value( QStringLiteral( "defaults" ) ).toObject().contains( QStringLiteral( "text" ) ) );
  CHECK( !statistics.value( QStringLiteral( "defaults" ) ).toObject().contains( QStringLiteral( "title" ) ) );

  const QJsonObject grid = objectAt( readJson( "data/cartography/components/grid--graticule.json" ) );
  REQUIRE( !grid.isEmpty() );
  CHECK( grid.value( QStringLiteral( "parameters" ) ).toObject().contains( QStringLiteral( "interval" ) ) );
  CHECK( !grid.value( QStringLiteral( "parameters" ) ).toObject().contains( QStringLiteral( "interval_deg" ) ) );
  for ( const QJsonValue &variant : arrayValue( grid, QStringLiteral( "variants" ) ) )
  {
    const QJsonObject parameters = variant.toObject().value( QStringLiteral( "parameters" ) ).toObject();
    CHECK( parameters.contains( QStringLiteral( "interval" ) ) );
    CHECK( !parameters.contains( QStringLiteral( "interval_deg" ) ) );
  }

  const QJsonObject panel = objectAt( readJson( "data/cartography/components/publication--panel-image.json" ) );
  CHECK( panel.value( QStringLiteral( "description" ) ).toString().contains( QStringLiteral( "must materialize a picture item" ) ) );

  const QJsonObject disclaimer = objectAt( readJson( "data/cartography/components/text--disclaimer.json" ) );
  const QJsonObject font = disclaimer.value( QStringLiteral( "defaults" ) ).toObject()
    .value( QStringLiteral( "font" ) ).toObject();
  CHECK( font.value( QStringLiteral( "color" ) ).toString() == QStringLiteral( "#595959" ) );
}

TEST_CASE( "w6b01 owned styles declare applicability and transparent dry water pixels", "[w6b01][styles]" )
{
  const QDir styleDir( repoPath( "data/cartography/styles" ) );
  const QFileInfoList styleFiles = styleDir.entryInfoList( { QStringLiteral( "*.json" ) }, QDir::Files, QDir::Name );
  REQUIRE( styleFiles.size() == 17 );
  for ( const QFileInfo &file : styleFiles )
  {
    const QString relative = QStringLiteral( "data/cartography/styles/" ) + file.fileName();
    const QByteArray relativeUtf8 = relative.toUtf8();
    const QJsonObject style = objectAt( readJson( relativeUtf8.constData() ) );
    REQUIRE( !style.isEmpty() );
    INFO( file.fileName().toStdString() );
    const QJsonObject applicability = style.value( QStringLiteral( "applicability" ) ).toObject();
    CHECK( !applicability.isEmpty() );
    const bool hasApplicabilityContract =
      applicability.contains( QStringLiteral( "modalities" ) ) ||
      applicability.contains( QStringLiteral( "value_domain" ) ) ||
      applicability.contains( QStringLiteral( "semantics" ) );
    CHECK( hasApplicabilityContract );
  }

  const QHash<QString, QStringList> expectedModalities = {
    { QStringLiteral( "style.bare-soil.json" ), { QStringLiteral( "optical" ) } },
    { QStringLiteral( "style.burn-severity.json" ), { QStringLiteral( "optical" ) } },
    { QStringLiteral( "style.change-gain-loss.json" ), { QStringLiteral( "optical" ), QStringLiteral( "sar" ), QStringLiteral( "multimodal" ) } },
    { QStringLiteral( "style.dem-hillshade.json" ), { QStringLiteral( "terrain" ) } },
    { QStringLiteral( "style.flood-extent.json" ), { QStringLiteral( "optical" ), QStringLiteral( "sar" ), QStringLiteral( "multimodal" ) } },
    { QStringLiteral( "style.flood-probability.json" ), { QStringLiteral( "optical" ), QStringLiteral( "sar" ), QStringLiteral( "multimodal" ) } },
    { QStringLiteral( "style.landcover-classes.json" ), { QStringLiteral( "optical" ), QStringLiteral( "sar" ), QStringLiteral( "multimodal" ) } },
    { QStringLiteral( "style.ndvi.json" ), { QStringLiteral( "optical" ) } },
    { QStringLiteral( "style.ndwi.json" ), { QStringLiteral( "optical" ) } },
    { QStringLiteral( "style.sar-backscatter.json" ), { QStringLiteral( "sar" ) } },
    { QStringLiteral( "style.sar-change.json" ), { QStringLiteral( "sar" ) } },
    { QStringLiteral( "style.slope-classes.json" ), { QStringLiteral( "terrain" ) } },
    { QStringLiteral( "style.snow-cover.json" ), { QStringLiteral( "optical" ) } },
    { QStringLiteral( "style.water-extent.json" ), { QStringLiteral( "optical" ), QStringLiteral( "sar" ), QStringLiteral( "multimodal" ) } },
  };
  for ( auto it = expectedModalities.constBegin(); it != expectedModalities.constEnd(); ++it )
  {
    const QString relative = QStringLiteral( "data/cartography/styles/" ) + it.key();
    const QByteArray relativeUtf8 = relative.toUtf8();
    const QJsonObject style = objectAt( readJson( relativeUtf8.constData() ) );
    const QStringList actual = stringList( style.value( QStringLiteral( "applicability" ) ).toObject()
      .value( QStringLiteral( "modalities" ) ).toArray() );
    for ( const QString &modality : it.value() )
    {
      INFO( it.key().toStdString() + " modality " + modality.toStdString() );
      CHECK( actual.contains( modality ) );
    }
  }

  const QHash<QString, QPair<double, double>> expectedDomains = {
    { QStringLiteral( "style.bare-soil.json" ), { -0.5, 0.6 } },
    { QStringLiteral( "style.burn-severity.json" ), { -2.0, 2.0 } },
    { QStringLiteral( "style.change-gain-loss.json" ), { -1.0, 1.0 } },
    { QStringLiteral( "style.flood-extent.json" ), { 0.0, 3.0 } },
    { QStringLiteral( "style.flood-probability.json" ), { 0.0, 1.0 } },
    { QStringLiteral( "style.landcover-classes.json" ), { 1.0, 7.0 } },
    { QStringLiteral( "style.ndvi.json" ), { -1.0, 1.0 } },
    { QStringLiteral( "style.ndwi.json" ), { -1.0, 1.0 } },
    { QStringLiteral( "style.sar-backscatter.json" ), { -25.0, 0.0 } },
    { QStringLiteral( "style.sar-change.json" ), { -3.0, 3.0 } },
    { QStringLiteral( "style.slope-classes.json" ), { 0.0, 90.0 } },
    { QStringLiteral( "style.snow-cover.json" ), { 0.0, 3.0 } },
    { QStringLiteral( "style.uncertainty-confidence.json" ), { 0.0, 1.0 } },
    { QStringLiteral( "style.urban-builtup.json" ), { 0.0, 1.0 } },
    { QStringLiteral( "style.water-extent.json" ), { 0.0, 1.0 } },
  };
  for ( auto it = expectedDomains.constBegin(); it != expectedDomains.constEnd(); ++it )
  {
    const QString relative = QStringLiteral( "data/cartography/styles/" ) + it.key();
    const QByteArray relativeUtf8 = relative.toUtf8();
    const QJsonObject domain = objectAt( readJson( relativeUtf8.constData() ) )
      .value( QStringLiteral( "applicability" ) ).toObject()
      .value( QStringLiteral( "value_domain" ) ).toObject();
    INFO( it.key().toStdString() );
    CHECK( domain.value( QStringLiteral( "min" ) ).toDouble() == it.value().first );
    CHECK( domain.value( QStringLiteral( "max" ) ).toDouble() == it.value().second );
  }

  const QJsonObject ndvi = objectAt( readJson( "data/cartography/styles/style.ndvi.json" ) );
  REQUIRE( !ndvi.isEmpty() );
  const QJsonObject ndviApplicability = ndvi.value( QStringLiteral( "applicability" ) ).toObject();
  CHECK( stringList( ndviApplicability.value( QStringLiteral( "modalities" ) ).toArray() ).contains( QStringLiteral( "optical" ) ) );
  CHECK( ndviApplicability.value( QStringLiteral( "value_domain" ) ).toObject().value( QStringLiteral( "min" ) ).toDouble() == -1.0 );
  CHECK( ndviApplicability.value( QStringLiteral( "value_domain" ) ).toObject().value( QStringLiteral( "max" ) ).toDouble() == 1.0 );

  const QJsonObject water = objectAt( readJson( "data/cartography/styles/style.water-extent.json" ) );
  REQUIRE( !water.isEmpty() );
  const QJsonObject applicability = water.value( QStringLiteral( "applicability" ) ).toObject();
  CHECK( stringList( applicability.value( QStringLiteral( "modalities" ) ).toArray() ).contains( QStringLiteral( "sar" ) ) );
  const QJsonArray classes = water.value( QStringLiteral( "raster" ) ).toObject()
    .value( QStringLiteral( "classification" ) ).toObject()
    .value( QStringLiteral( "classes" ) ).toArray();
  REQUIRE( !classes.isEmpty() );
  CHECK( classes.at( 0 ).toObject().value( QStringLiteral( "color" ) ).toString() == QStringLiteral( "#00ffffff" ) );
}

TEST_CASE( "w6b01 owned templates do not recommend duplicate semantic north arrows", "[w6b01][templates][north]" )
{
  for ( const char *path : { "data/cartography/templates/accuracy-assessment-a4l.json",
                             "data/cartography/templates/poster-a0-foundation.json",
                             "data/cartography/templates/report-multipage-a4l.json" } )
  {
    const QJsonObject tmpl = objectAt( readJson( path ) );
    REQUIRE( !tmpl.isEmpty() );
    CHECK( !stringList( tmpl.value( QStringLiteral( "recommended_components" ) ).toArray() )
              .contains( QStringLiteral( "north-arrow/scientific" ) ) );
  }
}

TEST_CASE( "w6b01 templates do not auto-add duplicate specialized north arrows", "[w6b01][templates][north][duplicates]" )
{
  const QDir dir( repoPath( "data/cartography/templates" ) );
  const QFileInfoList files = dir.entryInfoList( { QStringLiteral( "*.json" ) }, QDir::Files, QDir::Name );
  REQUIRE( !files.isEmpty() );
  for ( const QFileInfo &file : files )
  {
    const QString relative = QStringLiteral( "data/cartography/templates/" ) + file.fileName();
    const QByteArray relativeUtf8 = relative.toUtf8();
    const QJsonObject tmpl = objectAt( readJson( relativeUtf8.constData() ) );
    REQUIRE( !tmpl.isEmpty() );
    if ( slotByRole( tmpl, QStringLiteral( "north_arrow.primary" ) ).isEmpty() )
      continue;
    const QStringList recommended = stringList( tmpl.value( QStringLiteral( "recommended_components" ) ).toArray() );
    INFO( file.fileName().toStdString() );
    CHECK( !recommended.contains( QStringLiteral( "north-arrow/scientific" ) ) );
    CHECK( !recommended.contains( QStringLiteral( "north-arrow/navigation" ) ) );
  }
}

TEST_CASE( "w6b01 legend slot content is not double nested", "[w6b01][templates][legend]" )
{
  for ( const char *path : { "data/cartography/templates/poster-a0-foundation.json",
                             "data/cartography/templates/report-multipage-a4l.json" } )
  {
    const QJsonObject tmpl = objectAt( readJson( path ) );
    const QJsonObject legend = slotByRole( tmpl, QStringLiteral( "legend.primary" ) );
    REQUIRE( !legend.isEmpty() );
    const QJsonObject content = legend.value( QStringLiteral( "content" ) ).toObject();
    CHECK( content.contains( QStringLiteral( "title" ) ) );
    CHECK( !content.contains( QStringLiteral( "content" ) ) );
  }
}

TEST_CASE( "w6b01 report templates use governed roles and non-overlapping appendix geometry", "[w6b01][templates][geometry]" )
{
  const QJsonObject appendix = objectAt( readJson( "data/cartography/templates/report-atlas-appendix-a4l.json" ) );
  REQUIRE( !appendix.isEmpty() );
  CHECK( !slotByRole( appendix, QStringLiteral( "north_arrow.primary" ) ).isEmpty() );
  const QJsonObject provenance = slotByRole( appendix, QStringLiteral( "source.provenance" ) );
  REQUIRE( !provenance.isEmpty() );
  const QJsonArray provenanceRect = provenance.value( QStringLiteral( "rect_mm" ) ).toArray();
  REQUIRE( provenanceRect.size() == 4 );
  CHECK( provenanceRect.at( 2 ).toDouble() <= 170.0 );
  const QJsonArray contextRect = slotByRole( appendix, QStringLiteral( "map.context" ) )
    .value( QStringLiteral( "rect_mm" ) ).toArray();
  REQUIRE( contextRect.size() == 4 );
  CHECK( provenanceRect.at( 0 ).toDouble() + provenanceRect.at( 2 ).toDouble() <= contextRect.at( 0 ).toDouble() );

  const QJsonObject multipage = objectAt( readJson( "data/cartography/templates/report-multipage-a4l.json" ) );
  REQUIRE( !multipage.isEmpty() );
  CHECK( !slotByRole( multipage, QStringLiteral( "north_arrow.primary" ) ).isEmpty() );
  CHECK( !slotByRole( multipage, QStringLiteral( "source.uncertainty" ) ).isEmpty() );
  CHECK( !slotByRole( multipage, QStringLiteral( "source.provenance" ) ).isEmpty() );
  CHECK( slotByRole( multipage, QStringLiteral( "north.primary" ) ).isEmpty() );
  CHECK( slotByRole( multipage, QStringLiteral( "provenance.block" ) ).isEmpty() );
}

TEST_CASE( "w6b01 A3 SAR template relayouts inherited chart and descriptions match slots", "[w6b01][templates][sar]" )
{
  const QJsonObject sar = objectAt( readJson( "data/cartography/templates/sar-backscatter-a3l.json" ) );
  REQUIRE( !sar.isEmpty() );
  const QJsonObject chart = slotByRole( sar, QStringLiteral( "chart.distribution" ) );
  REQUIRE( !chart.isEmpty() );
  const QJsonArray chartRect = chart.value( QStringLiteral( "rect_mm" ) ).toArray();
  const QJsonArray mapRect = slotByRole( sar, QStringLiteral( "map.main" ) ).value( QStringLiteral( "rect_mm" ) ).toArray();
  REQUIRE( chartRect.size() == 4 );
  REQUIRE( mapRect.size() == 4 );
  CHECK( chartRect.at( 0 ).toDouble() >= mapRect.at( 0 ).toDouble() + mapRect.at( 2 ).toDouble() );
  const QJsonObject legend = slotByRole( sar, QStringLiteral( "legend.primary" ) );
  const QJsonArray legendRect = legend.value( QStringLiteral( "rect_mm" ) ).toArray();
  REQUIRE( legendRect.size() == 4 );
  CHECK( legendRect.at( 1 ).toDouble() + legendRect.at( 3 ).toDouble() <= chartRect.at( 1 ).toDouble() );
  const QJsonObject colorbar = slotByRole( sar, QStringLiteral( "colorbar.db" ) );
  REQUIRE( !colorbar.isEmpty() );
  const QJsonArray colorbarRect = colorbar.value( QStringLiteral( "rect_mm" ) ).toArray();
  REQUIRE( colorbarRect.size() == 4 );
  CHECK( colorbarRect.at( 0 ).toDouble() >= mapRect.at( 0 ).toDouble() + mapRect.at( 2 ).toDouble() );
  CHECK( legendRect.at( 1 ).toDouble() + legendRect.at( 3 ).toDouble() <= colorbarRect.at( 1 ).toDouble() );
  CHECK( colorbarRect.at( 1 ).toDouble() + colorbarRect.at( 3 ).toDouble() <= chartRect.at( 1 ).toDouble() );
  CHECK( sar.value( QStringLiteral( "description" ) ).toString().contains( QStringLiteral( "legend and histogram" ) ) );

  const QJsonObject vegetation = objectAt( readJson( "data/cartography/templates/vegetation-index-a4l.json" ) );
  REQUIRE( !vegetation.isEmpty() );
  CHECK( vegetation.value( QStringLiteral( "description" ) ).toString().contains( QStringLiteral( "legend and profile chart" ) ) );
  CHECK( slotByRole( vegetation, QStringLiteral( "colorbar.profile" ) ).isEmpty() );
}

TEST_CASE( "w6b01 all templates use governed semantic roles and flat slot content", "[w6b01][templates][roles]" )
{
  const QDir dir( repoPath( "data/cartography/templates" ) );
  const QFileInfoList files = dir.entryInfoList( { QStringLiteral( "*.json" ) }, QDir::Files, QDir::Name );
  REQUIRE( !files.isEmpty() );
  int templateCount = 0;
  for ( const QFileInfo &file : files )
  {
    const QString relative = QStringLiteral( "data/cartography/templates/" ) + file.fileName();
    const QByteArray relativeUtf8 = relative.toUtf8();
    const QJsonObject tmpl = objectAt( readJson( relativeUtf8.constData() ) );
    REQUIRE( !tmpl.isEmpty() );
    ++templateCount;
    for ( const QJsonValue &value : arrayValue( tmpl, QStringLiteral( "slots" ) ) )
    {
      const QJsonObject slot = value.toObject();
      const QString role = slot.value( QStringLiteral( "role" ) ).toString();
      INFO( file.fileName().toStdString() + " role " + role.toStdString() );
      CHECK( !role.startsWith( QStringLiteral( "north." ) ) );
      CHECK( role != QStringLiteral( "provenance.block" ) );
      CHECK( role != QStringLiteral( "note.uncertainty" ) );
      const QJsonObject content = slot.value( QStringLiteral( "content" ) ).toObject();
      CHECK( !content.contains( QStringLiteral( "content" ) ) );
    }
  }
  CHECK( templateCount >= 50 );

  const QJsonObject scientificA3 = objectAt( readJson( "data/cartography/templates/report-scientific-a3l.json" ) );
  CHECK( !slotByRole( scientificA3, QStringLiteral( "north_arrow.primary" ) ).isEmpty() );
  const QJsonObject portrait = objectAt( readJson( "data/cartography/templates/report-multipage-a4p.json" ) );
  CHECK( !slotByRole( portrait, QStringLiteral( "source.provenance" ) ).isEmpty() );
  for ( const char *path : { "data/cartography/templates/sar-change-a4l.json",
                             "data/cartography/templates/change-before-after-a4l.json",
                             "data/cartography/templates/change-before-after-a4p.json" } )
  {
    const QJsonObject tmpl = objectAt( readJson( path ) );
    CHECK( !slotByRole( tmpl, QStringLiteral( "source.uncertainty" ) ).isEmpty() );
  }
}

TEST_CASE( "w6b01 template descriptions do not promise absent furniture", "[w6b01][templates][descriptions]" )
{
  const QDir dir( repoPath( "data/cartography/templates" ) );
  const QFileInfoList files = dir.entryInfoList( { QStringLiteral( "*.json" ) }, QDir::Files, QDir::Name );
  REQUIRE( !files.isEmpty() );
  for ( const QFileInfo &file : files )
  {
    const QString relative = QStringLiteral( "data/cartography/templates/" ) + file.fileName();
    const QByteArray relativeUtf8 = relative.toUtf8();
    const QJsonObject tmpl = objectAt( readJson( relativeUtf8.constData() ) );
    REQUIRE( !tmpl.isEmpty() );
    const QString description = tmpl.value( QStringLiteral( "description" ) ).toString().toLower();
    QStringList roles;
    bool hasColorbar = false;
    bool hasMetricCards = false;
    for ( const QJsonValue &value : arrayValue( tmpl, QStringLiteral( "slots" ) ) )
    {
      const QJsonObject slot = value.toObject();
      const QString role = slot.value( QStringLiteral( "role" ) ).toString();
      const QString accepts = slot.value( QStringLiteral( "accepts" ) ).toString();
      roles << role;
      hasColorbar = hasColorbar
                    || ( role.startsWith( QStringLiteral( "colorbar." ) )
                         && accepts == QStringLiteral( "colorbars" ) );
      hasMetricCards = hasMetricCards
                       || ( accepts == QStringLiteral( "charts" )
                            && ( role.contains( QStringLiteral( "metric" ) )
                                 || slot.value( QStringLiteral( "component" ) ).toString()
                                      == QStringLiteral( "chart/metric-card" ) ) );
    }
    const bool hasUncertainty = std::any_of( roles.cbegin(), roles.cend(), []( const QString &role ) {
      return role.contains( QStringLiteral( "uncertainty" ) );
    } );
    const bool hasClassAreaChart = std::any_of( roles.cbegin(), roles.cend(), []( const QString &role ) {
      return role.contains( QStringLiteral( "class" ) ) && role.startsWith( QStringLiteral( "chart." ) );
    } );
    INFO( file.fileName().toStdString() );
    if ( description.contains( QStringLiteral( "uncertainty note" ) ) )
      CHECK( hasUncertainty );
    if ( description.contains( QStringLiteral( "class-area chart" ) ) )
      CHECK( hasClassAreaChart );
    if ( description.contains( QStringLiteral( "class chart" ) ) )
      CHECK( hasClassAreaChart );
    if ( description.contains( QStringLiteral( "colorbar" ) ) )
      CHECK( hasColorbar );
    if ( description.contains( QStringLiteral( "metric cards" ) ) )
      CHECK( hasMetricCards );
    if ( description.contains( QStringLiteral( "portrait" ) ) )
    {
      const QJsonObject page = tmpl.value( QStringLiteral( "page" ) ).toObject();
      CHECK( page.value( QStringLiteral( "width_mm" ) ).toDouble() < page.value( QStringLiteral( "height_mm" ) ).toDouble() );
    }
  }

  const QJsonObject report = objectAt( readJson( "data/cartography/templates/report-page-a4l.json" ) );
  CHECK( report.value( QStringLiteral( "description" ) ).toString().contains( QStringLiteral( "landscape" ) ) );
}

TEST_CASE( "w6b01 recommended components do not duplicate explicit slot components", "[w6b01][templates][recommendations]" )
{
  const QDir dir( repoPath( "data/cartography/templates" ) );
  const QFileInfoList files = dir.entryInfoList( { QStringLiteral( "*.json" ) }, QDir::Files, QDir::Name );
  REQUIRE( !files.isEmpty() );
  for ( const QFileInfo &file : files )
  {
    const QString relative = QStringLiteral( "data/cartography/templates/" ) + file.fileName();
    const QByteArray relativeUtf8 = relative.toUtf8();
    const QJsonObject tmpl = objectAt( readJson( relativeUtf8.constData() ) );
    REQUIRE( !tmpl.isEmpty() );
    QSet<QString> slotComponents;
    for ( const QJsonValue &value : arrayValue( tmpl, QStringLiteral( "slots" ) ) )
    {
      const QString component = value.toObject().value( QStringLiteral( "component" ) ).toString();
      if ( !component.isEmpty() )
        slotComponents.insert( component );
    }
    for ( const QJsonValue &value : arrayValue( tmpl, QStringLiteral( "recommended_components" ) ) )
    {
      const QString id = value.isString()
                           ? value.toString()
                           : value.toObject().value( QStringLiteral( "id" ) ).toString();
      INFO( file.fileName().toStdString() + " recommends " + id.toStdString() );
      CHECK( !slotComponents.contains( id ) );
    }
  }
}

TEST_CASE( "w6b01 operational A3 variant lays out inherited status label", "[w6b01][templates][geometry]" )
{
  const QJsonObject operational = objectAt( readJson( "data/cartography/templates/operational-sheet-a3l.json" ) );
  REQUIRE( !operational.isEmpty() );
  const QJsonObject status = slotByRole( operational, QStringLiteral( "label.status" ) );
  REQUIRE( !status.isEmpty() );
  const QJsonObject legend = slotByRole( operational, QStringLiteral( "legend.primary" ) );
  REQUIRE( !legend.isEmpty() );
  const QJsonObject map = slotByRole( operational, QStringLiteral( "map.main" ) );
  REQUIRE( !map.isEmpty() );

  const QJsonArray statusRect = status.value( QStringLiteral( "rect_mm" ) ).toArray();
  const QJsonArray legendRect = legend.value( QStringLiteral( "rect_mm" ) ).toArray();
  const QJsonArray mapRect = map.value( QStringLiteral( "rect_mm" ) ).toArray();
  REQUIRE( statusRect.size() == 4 );
  REQUIRE( legendRect.size() == 4 );
  REQUIRE( mapRect.size() == 4 );
  const auto overlaps = []( const QJsonArray &a, const QJsonArray &b ) {
    return a.at( 0 ).toDouble() < b.at( 0 ).toDouble() + b.at( 2 ).toDouble()
           && b.at( 0 ).toDouble() < a.at( 0 ).toDouble() + a.at( 2 ).toDouble()
           && a.at( 1 ).toDouble() < b.at( 1 ).toDouble() + b.at( 3 ).toDouble()
           && b.at( 1 ).toDouble() < a.at( 1 ).toDouble() + a.at( 3 ).toDouble();
  };
  CHECK( !overlaps( statusRect, mapRect ) );
  CHECK( !overlaps( statusRect, legendRect ) );
  CHECK( statusRect.at( 1 ).toDouble() + statusRect.at( 3 ).toDouble() <= 265.0 );
}

TEST_CASE( "w6b01 generated catalog index mirrors owned metadata edits", "[w6b01][index]" )
{
  const QJsonObject index = objectAt( readJson( "data/cartography/index.json" ) );
  REQUIRE( !index.isEmpty() );

  const QJsonObject soil = objectById( index.value( QStringLiteral( "solutions" ) ).toArray(), QStringLiteral( "solution.soil.baresoil-map" ) );
  REQUIRE( !soil.isEmpty() );
  CHECK( soil.value( QStringLiteral( "map_template" ) ).toString() == QStringLiteral( "remote-sensing-result-a4l" ) );
  bool sawQa = false;
  for ( const QJsonValue &value : arrayValue( soil, QStringLiteral( "inputs" ) ) )
    sawQa = sawQa || value.toObject().value( QStringLiteral( "name" ) ).toString() == QStringLiteral( "qa" );
  CHECK( sawQa );
  const QJsonObject uncertainty = objectById( index.value( QStringLiteral( "solutions" ) ).toArray(), QStringLiteral( "solution.uncertainty.confidence-map" ) );
  REQUIRE( !uncertainty.isEmpty() );
  CHECK( uncertainty.value( QStringLiteral( "title" ) ).toString() == QStringLiteral( "RX anomaly detection map" ) );
  const QJsonArray templates = index.value( QStringLiteral( "templates" ) ).toArray();
  const QJsonObject uncertaintyTemplate = objectById( templates, QStringLiteral( "model-uncertainty-a4l" ) );
  REQUIRE( !uncertaintyTemplate.isEmpty() );
  CHECK_FALSE( uncertaintyTemplate.value( QStringLiteral( "description" ) ).toString().contains( QStringLiteral( "Model uncertainty" ), Qt::CaseInsensitive ) );
  CHECK_FALSE( stringList( arrayValue( uncertaintyTemplate, QStringLiteral( "slot_roles" ) ) ).contains( QStringLiteral( "chart.metrics" ) ) );
  const QJsonObject accuracy = objectById( templates, QStringLiteral( "accuracy-assessment-a4l" ) );
  CHECK( !accuracy.value( QStringLiteral( "description" ) ).toString().contains( QStringLiteral( "metric cards" ) ) );
  const QJsonObject appendix = objectById( templates, QStringLiteral( "report-atlas-appendix-a4l" ) );
  CHECK( stringList( arrayValue( appendix, QStringLiteral( "slot_roles" ) ) ).contains( QStringLiteral( "north_arrow.primary" ) ) );
  CHECK( stringList( arrayValue( appendix, QStringLiteral( "slot_roles" ) ) ).contains( QStringLiteral( "source.provenance" ) ) );
  const QJsonObject multipage = objectById( templates, QStringLiteral( "report-multipage-a4l" ) );
  CHECK( stringList( arrayValue( multipage, QStringLiteral( "slot_roles" ) ) ).contains( QStringLiteral( "source.uncertainty" ) ) );
  CHECK( stringList( arrayValue( multipage, QStringLiteral( "slot_roles" ) ) ).contains( QStringLiteral( "source.provenance" ) ) );
  const QJsonObject scientificA3 = objectById( templates, QStringLiteral( "report-scientific-a3l" ) );
  CHECK( stringList( arrayValue( scientificA3, QStringLiteral( "slot_roles" ) ) ).contains( QStringLiteral( "north_arrow.primary" ) ) );
  const QJsonObject portrait = objectById( templates, QStringLiteral( "report-multipage-a4p" ) );
  CHECK( stringList( arrayValue( portrait, QStringLiteral( "slot_roles" ) ) ).contains( QStringLiteral( "source.provenance" ) ) );
  const QJsonObject sarChange = objectById( templates, QStringLiteral( "sar-change-a4l" ) );
  CHECK( stringList( arrayValue( sarChange, QStringLiteral( "slot_roles" ) ) ).contains( QStringLiteral( "source.uncertainty" ) ) );
  const QJsonObject reportPortrait = objectById( templates, QStringLiteral( "report-page-a4p" ) );
  CHECK( reportPortrait.value( QStringLiteral( "description" ) ).toString().contains( QStringLiteral( "portrait" ) ) );
  const QJsonObject reportLandscape = objectById( templates, QStringLiteral( "report-page-a4l" ) );
  CHECK( reportLandscape.value( QStringLiteral( "description" ) ).toString().contains( QStringLiteral( "landscape" ) ) );
  const QJsonObject sar = objectById( templates, QStringLiteral( "sar-backscatter-a3l" ) );
  CHECK( sar.value( QStringLiteral( "description" ) ).toString().contains( QStringLiteral( "legend and histogram" ) ) );
  const QStringList sarRoles = stringList( arrayValue( sar, QStringLiteral( "slot_roles" ) ) );
  REQUIRE( !sarRoles.isEmpty() );
  CHECK( sarRoles.at( sarRoles.size() - 1 ) == QStringLiteral( "chart.distribution" ) );
  const QJsonObject vegetation = objectById( templates, QStringLiteral( "vegetation-index-a4l" ) );
  CHECK( vegetation.value( QStringLiteral( "description" ) ).toString().contains( QStringLiteral( "legend and profile chart" ) ) );

  const QJsonObject panel = objectById( index.value( QStringLiteral( "components" ) ).toArray(), QStringLiteral( "publication/panel-image" ) );
  CHECK( panel.value( QStringLiteral( "description" ) ).toString().contains( QStringLiteral( "must materialize a picture item" ) ) );
}
