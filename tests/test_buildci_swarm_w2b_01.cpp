/***************************************************************************
  tests/test_buildci_swarm_w2b_01.cpp — Cluster W2b-01 regression cases.

  Pins the agent-data repairs from this cluster:
    * map-crs-refusal forbids the CRS-violating export;
    * orthorectification inherits the preprocess family contract;
    * knowledge-budget cases assert values, not mere presence;
    * flood-mapping/optical-change and temporal/terrain recipes use the
      operator parameter names and outputs they actually declare;
    * the mosaic+clip recipe passes its AOI cutline and the lab11 recipe
      preflights its training samples;
    * the fused flood solution delivers the recipe's fused output.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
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

QJsonArray loadJsonArray( const QString &relativePath )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( relativePath ) );
  if ( !file.open( QIODevice::ReadOnly ) )
    return QJsonArray();
  return QJsonDocument::fromJson( file.readAll() ).array();
}

QJsonObject stepById( const QJsonObject &recipe, const QString &id )
{
  const QJsonArray steps = recipe.value( QStringLiteral( "steps" ) ).toArray();
  for ( const QJsonValue &value : steps )
  {
    const QJsonObject step = value.toObject();
    if ( step.value( QStringLiteral( "id" ) ).toString() == id )
      return step;
  }
  return QJsonObject();
}

} // namespace

TEST_CASE( "map CRS refusal forbids the export tool", "[buildci][w2b_01][agentbench]" )
{
  const QJsonObject benchCase = loadJson( QStringLiteral( "data/agent/bench/cases/map-crs-refusal.json" ) );
  REQUIRE_FALSE( benchCase.isEmpty() );
  bool found = false;
  for ( const QJsonValue &value : benchCase.value( QStringLiteral( "invariants" ) ).toArray() )
  {
    const QJsonObject invariant = value.toObject();
    if ( invariant.value( QStringLiteral( "kind" ) ).toString() == QStringLiteral( "tool_not_used" )
         && invariant.value( QStringLiteral( "params" ) ).toObject().value( QStringLiteral( "tool" ) ).toString() == QStringLiteral( "map:export_geotiff" ) )
      found = true;
  }
  CHECK( found );
}

TEST_CASE( "orthorectification inherits the preprocess family", "[buildci][w2b_01][capabilities]" )
{
  const QJsonArray capabilities = loadJsonArray( QStringLiteral( "data/agent/capabilities/preprocess.json" ) );
  REQUIRE( !capabilities.isEmpty() );
  bool found = false;
  for ( const QJsonValue &value : capabilities )
  {
    const QJsonObject entry = value.toObject();
    if ( entry.value( QStringLiteral( "id" ) ).toString() == QStringLiteral( "gdal:orthorectification" ) )
    {
      found = entry.value( QStringLiteral( "extends" ) ).toString() == QStringLiteral( "family:preprocess" );
    }
  }
  CHECK( found );
}

TEST_CASE( "knowledge budget cases assert their values", "[buildci][w2b_01][evals]" )
{
  const QJsonObject evals = loadJson( QStringLiteral( "data/agent/evals/cases/knowledge_budget.json" ) );
  const QJsonArray cases = evals.value( QStringLiteral( "cases" ) ).toArray();
  REQUIRE( !cases.isEmpty() );

  int shortlistSteps = 0;
  bool sawFamilyTruncatedEquals = false;
  bool sawFamilyBudgetEquals = false;
  bool sawFamilyProvenance = false;
  for ( const QJsonValue &caseValue : cases )
  {
    for ( const QJsonValue &stepValue : caseValue.toObject().value( QStringLiteral( "steps" ) ).toArray() )
    {
      const QJsonObject step = stepValue.toObject();
      if ( step.value( QStringLiteral( "tool" ) ).toString() != QStringLiteral( "harness:tool_shortlist" ) )
        continue;
      ++shortlistSteps;
      const bool familyScoped = step.value( QStringLiteral( "input" ) ).toObject()
                                  .value( QStringLiteral( "families" ) ).toArray()
                                  .contains( QStringLiteral( "spectral_index" ) );
      for ( const QJsonValue &assertValue : step.value( QStringLiteral( "expect" ) ).toObject()
                                            .value( QStringLiteral( "asserts" ) ).toArray() )
      {
        const QJsonObject assertion = assertValue.toObject();
        const QString path = assertion.value( QStringLiteral( "path" ) ).toString();
        if ( path == QStringLiteral( "truncated" ) || path == QStringLiteral( "budget_bytes" ) )
        {
          INFO( path.toStdString() );
          CHECK( assertion.contains( QStringLiteral( "equals" ) ) );
          CHECK_FALSE( assertion.contains( QStringLiteral( "exists" ) ) );
        }
        if ( familyScoped && path == QStringLiteral( "truncated" )
             && assertion.value( QStringLiteral( "equals" ) ).toBool() )
          sawFamilyTruncatedEquals = true;
        if ( familyScoped && path == QStringLiteral( "budget_bytes" )
             && assertion.value( QStringLiteral( "equals" ) ).toInt() == 8192 )
          sawFamilyBudgetEquals = true;
        if ( familyScoped && path == QStringLiteral( "items[0].why_included" ) )
          sawFamilyProvenance = true;
      }
    }
  }
  REQUIRE( shortlistSteps >= 2 );
  CHECK( sawFamilyTruncatedEquals );
  CHECK( sawFamilyBudgetEquals );
  CHECK( sawFamilyProvenance );
}

TEST_CASE( "recipes use their operators' parameter names", "[buildci][w2b_01][recipes]" )
{
  const QJsonObject flood = loadJson( QStringLiteral( "data/agent/recipes/flood-mapping.json" ) );
  const QJsonObject differenceParams = stepById( flood, QStringLiteral( "fused_disagreement" ) ).value( QStringLiteral( "params" ) ).toObject();
  CHECK( differenceParams.contains( QStringLiteral( "before" ) ) );
  CHECK( differenceParams.contains( QStringLiteral( "after" ) ) );
  CHECK_FALSE( differenceParams.contains( QStringLiteral( "input_a" ) ) );

  const QJsonObject change = loadJson( QStringLiteral( "data/agent/recipes/optical-change.json" ) );
  const QJsonObject alignParams = stepById( change, QStringLiteral( "align_before" ) ).value( QStringLiteral( "params" ) ).toObject();
  CHECK( alignParams.contains( QStringLiteral( "input" ) ) );
  CHECK( alignParams.contains( QStringLiteral( "output" ) ) );
  CHECK_FALSE( alignParams.contains( QStringLiteral( "INPUT" ) ) );

  const QJsonObject clip = loadJson( QStringLiteral( "data/agent/recipes/preprocess_mosaic_clip.json" ) );
  CHECK( stepById( clip, QStringLiteral( "clip" ) ).value( QStringLiteral( "params" ) ).toObject().value( QStringLiteral( "cutline" ) ).toString() == QStringLiteral( "$aoi.path" ) );
}

TEST_CASE( "terrain and temporal recipes declare what they produce", "[buildci][w2b_01][recipes]" )
{
  const QJsonObject terrain = loadJson( QStringLiteral( "data/agent/recipes/terrain_slope.json" ) );
  const QJsonArray outputs = terrain.value( QStringLiteral( "outputs" ) ).toArray();
  REQUIRE( outputs.size() == 1 );
  CHECK( outputs.at( 0 ).toObject().value( QStringLiteral( "name" ) ).toString() == QStringLiteral( "slope" ) );

  const QJsonObject temporal = loadJson( QStringLiteral( "data/agent/recipes/temporal_extract_profiles.json" ) );
  CHECK_FALSE( temporal.contains( QStringLiteral( "map_output" ) ) );
  CHECK( stepById( temporal, QStringLiteral( "extract" ) ).value( QStringLiteral( "verification" ) ).toString() == QStringLiteral( "report" ) );
}

TEST_CASE( "no recipe document is shadowed by another recipe alias", "[buildci][w2b_01][recipes]" )
{
  const QDir dir( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "data/agent/recipes" ) ) );
  const QStringList files = dir.entryList( { QStringLiteral( "*.json" ) }, QDir::Files, QDir::Name );
  REQUIRE_FALSE( files.isEmpty() );

  QMap<QString, QString> ids;
  QMap<QString, QStringList> aliases;
  for ( const QString &fileName : files )
  {
    QFile file( dir.filePath( fileName ) );
    REQUIRE( file.open( QIODevice::ReadOnly ) );
    const QJsonObject recipe = QJsonDocument::fromJson( file.readAll() ).object();
    ids.insert( fileName, recipe.value( QStringLiteral( "recipe_id" ) ).toString() );
    QStringList aliasList;
    for ( const QJsonValue &alias : recipe.value( QStringLiteral( "aliases" ) ).toArray() )
      aliasList.append( alias.toString() );
    aliases.insert( fileName, aliasList );
  }

  QStringList shadowed;
  for ( auto idIt = ids.constBegin(); idIt != ids.constEnd(); ++idIt )
    for ( auto aliasIt = aliases.constBegin(); aliasIt != aliases.constEnd(); ++aliasIt )
      if ( idIt.key() != aliasIt.key() && aliasIt.value().contains( idIt.value() ) )
        shadowed.append( idIt.key() );
  INFO( shadowed.join( QLatin1Char( ',' ) ).toStdString() );
  CHECK( shadowed.isEmpty() );
}

TEST_CASE( "phenology recipe consumes its derived temporal series", "[buildci][w2b_01][recipes]" )
{
  const QJsonObject phenology = loadJson( QStringLiteral( "data/agent/recipes/phenology.json" ) );
  REQUIRE_FALSE( phenology.isEmpty() );

  const QJsonObject smoothParams = stepById( phenology, QStringLiteral( "smooth" ) ).value( QStringLiteral( "params" ) ).toObject();
  CHECK( smoothParams.value( QStringLiteral( "input" ) ).toString() == QStringLiteral( "$outputs.index_series" ) );
  CHECK_FALSE( smoothParams.contains( QStringLiteral( "collection" ) ) );
  CHECK_FALSE( smoothParams.contains( QStringLiteral( "band_role" ) ) );

  const QJsonObject phenologyParams = stepById( phenology, QStringLiteral( "phenology" ) ).value( QStringLiteral( "params" ) ).toObject();
  CHECK( phenologyParams.value( QStringLiteral( "input" ) ).toString() == QStringLiteral( "$outputs.smoothed" ) );
  CHECK_FALSE( phenologyParams.contains( QStringLiteral( "collection" ) ) );
  CHECK_FALSE( phenologyParams.contains( QStringLiteral( "band_role" ) ) );

  const QJsonObject summaryParams = stepById( phenology, QStringLiteral( "summary" ) ).value( QStringLiteral( "params" ) ).toObject();
  CHECK( summaryParams.value( QStringLiteral( "input" ) ).toString() == QStringLiteral( "$outputs.smoothed" ) );
  CHECK_FALSE( summaryParams.contains( QStringLiteral( "collection" ) ) );
  CHECK_FALSE( summaryParams.contains( QStringLiteral( "band_role" ) ) );
}

TEST_CASE( "lab11 preflights samples and the fused solution delivers its recipe output", "[buildci][w2b_01][science]" )
{
  QFile labFile( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "data/agent/scientific_recipes/lab.lab11_obia_classification.json" ) ) );
  REQUIRE( labFile.open( QIODevice::ReadOnly ) );
  const QByteArray labBytes = labFile.readAll();
  CHECK( labBytes.contains( "data/samples/training_samples.shp" ) );

  const QJsonObject solution = loadJson( QStringLiteral( "data/agent/solutions/solution.flood.fused-sar-optical.json" ) );
  const QJsonArray artifacts = solution.value( QStringLiteral( "expected_artifacts" ) ).toArray();
  REQUIRE( artifacts.size() == 1 );
  CHECK( artifacts.at( 0 ).toObject().value( QStringLiteral( "name" ) ).toString() == QStringLiteral( "fused" ) );
}

TEST_CASE( "temporal summary recipe outputs are raster artifacts", "[buildci][w2b_01][recipes]" )
{
  for ( const QString &fileName : {
         QStringLiteral( "temporal_water_seasonal.json" ),
         QStringLiteral( "phenology.json" ),
         QStringLiteral( "temporal_ndvi_phenology.json" ) } )
  {
    const QJsonObject recipe = loadJson( QStringLiteral( "data/agent/recipes/%1" ).arg( fileName ) );
    bool sawRasterSummary = false;
    for ( const QJsonValue &value : recipe.value( QStringLiteral( "outputs" ) ).toArray() )
    {
      const QJsonObject row = value.toObject();
      if ( row.value( QStringLiteral( "name" ) ).toString() != QStringLiteral( "summary" ) )
        continue;
      INFO( fileName.toStdString() );
      CHECK( row.value( QStringLiteral( "kind" ) ).toString() == QStringLiteral( "raster" ) );
      sawRasterSummary = true;
    }
    CHECK( sawRasterSummary );
  }
}

TEST_CASE( "detection recipe verification matches its vector artifact", "[buildci][w2b_01][recipes]" )
{
  const QJsonObject recipe = loadJson( QStringLiteral( "data/agent/recipes/classify_detect.json" ) );
  const QJsonObject detect = stepById( recipe, QStringLiteral( "detect" ) );
  CHECK( detect.value( QStringLiteral( "verification" ) ).toString() == QStringLiteral( "vector" ) );
  const QJsonObject params = detect.value( QStringLiteral( "params" ) ).toObject();
  CHECK_FALSE( params.contains( QStringLiteral( "verification" ) ) );
}

TEST_CASE( "solution input contracts mirror their recipe slots", "[buildci][w2b_01][solutions]" )
{
  const QDir recipeDir( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "data/agent/recipes" ) ) );
  QHash<QString, QJsonObject> recipes;
  for ( const QString &fileName : recipeDir.entryList( { QStringLiteral( "*.json" ) }, QDir::Files, QDir::Name ) )
  {
    const QJsonObject recipe = loadJson( QStringLiteral( "data/agent/recipes/%1" ).arg( fileName ) );
    const QString id = recipe.value( QStringLiteral( "recipe_id" ) ).toString();
    if ( id.isEmpty() )
      continue;
    recipes.insert( id, recipe );
    for ( const QJsonValue &alias : recipe.value( QStringLiteral( "aliases" ) ).toArray() )
      recipes.insert( alias.toString(), recipe );
  }

  const QDir solutionDir( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "data/agent/solutions" ) ) );
  const QStringList files = solutionDir.entryList( { QStringLiteral( "*.json" ) }, QDir::Files, QDir::Name );
  REQUIRE_FALSE( files.isEmpty() );
  for ( const QString &fileName : files )
  {
    const QJsonObject solution = loadJson( QStringLiteral( "data/agent/solutions/%1" ).arg( fileName ) );
    const QString recipeId = solution.value( QStringLiteral( "analysis_recipe" ) ).toString();
    INFO( fileName.toStdString() );
    REQUIRE( recipes.contains( recipeId ) );
    const QJsonObject recipe = recipes.value( recipeId );

    QHash<QString, QJsonObject> slotByName;
    for ( const QJsonValue &value : recipe.value( QStringLiteral( "slots" ) ).toArray() )
    {
      const QJsonObject slot = value.toObject();
      slotByName.insert( slot.value( QStringLiteral( "name" ) ).toString(), slot );
    }
    QSet<QString> contractNames;
    for ( const QJsonValue &value : solution.value( QStringLiteral( "input_contracts" ) ).toArray() )
    {
      const QJsonObject contract = value.toObject();
      const QString name = contract.value( QStringLiteral( "name" ) ).toString();
      contractNames.insert( name );
      INFO( name.toStdString() );
      REQUIRE( slotByName.contains( name ) );
      CHECK( contract.value( QStringLiteral( "required" ) ).toBool() ==
             slotByName.value( name ).value( QStringLiteral( "required" ) ).toBool( true ) );
    }
    for ( auto it = slotByName.constBegin(); it != slotByName.constEnd(); ++it )
    {
      INFO( it.key().toStdString() );
      CHECK( contractNames.contains( it.key() ) );
    }

    QSet<QString> outputNames;
    QHash<QString, QString> outputKinds;
    for ( const QJsonValue &value : recipe.value( QStringLiteral( "outputs" ) ).toArray() )
    {
      const QJsonObject output = value.toObject();
      const QString name = output.value( QStringLiteral( "name" ) ).toString();
      outputNames.insert( name );
      outputKinds.insert( name, output.value( QStringLiteral( "kind" ) ).toString() );
    }
    const QJsonObject presets = recipe.value( QStringLiteral( "presets" ) ).toObject();
    for ( auto presetIt = presets.constBegin(); presetIt != presets.constEnd(); ++presetIt )
    {
      if ( !recipeId.endsWith( QStringLiteral( "_" ) + presetIt.key() ) )
        continue;
      for ( const QJsonValue &kept : presetIt.value().toObject().value( QStringLiteral( "keep_outputs" ) ).toArray() )
        outputNames.insert( kept.toString() );
    }
    for ( const QJsonValue &value : solution.value( QStringLiteral( "expected_artifacts" ) ).toArray() )
    {
      const QJsonObject artifact = value.toObject();
      if ( artifact.value( QStringLiteral( "role" ) ).toString() == QStringLiteral( "final_map" ) )
        continue;
      const QString fromOutput = artifact.value( QStringLiteral( "from_output" ) ).toString();
      INFO( artifact.value( QStringLiteral( "name" ) ).toString().toStdString() );
      CHECK_FALSE( fromOutput.isEmpty() );
      CHECK( outputNames.contains( fromOutput ) );
      if ( outputKinds.contains( fromOutput ) )
        CHECK( artifact.value( QStringLiteral( "kind" ) ).toString() == outputKinds.value( fromOutput ) );
    }
  }
}
