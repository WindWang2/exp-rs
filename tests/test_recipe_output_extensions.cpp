#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#include "agent/harness/entity_resolver.h"
#include "agent/harness/recipe_catalog.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include <json/json.h>

#include <set>
#include <utility>

namespace sicnu::agent::harness
{

std::optional<ResolvedDataset> resolveDatasetRef( const QString &rawRef, HarnessError *error )
{
  if ( rawRef.trimmed().isEmpty() )
  {
    if ( error )
      *error = HarnessError::make( error_codes::kInvalidParameter, "empty dataset reference" );
    return std::nullopt;
  }
  ResolvedDataset resolved;
  resolved.path = rawRef;
  resolved.canonicalPath = rawRef;
  resolved.resolution = QStringLiteral( "path" );
  return resolved;
}

Json::Value datasetCandidates( const QString & )
{
  return Json::Value( Json::arrayValue );
}

} // namespace sicnu::agent::harness

using sicnu::agent::harness::HarnessError;
using sicnu::agent::harness::RecipeCatalog;

TEST_CASE( "declared CSV recipe outputs use CSV default paths", "[agent][recipes][outputs]" )
{
  RecipeCatalog &catalog = RecipeCatalog::instance();
  catalog.setDirectory( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) )
                          .filePath( QStringLiteral( "data/agent/recipes" ) ).toStdString() );
  REQUIRE( catalog.reload() > 0 );

  QTemporaryDir outputDir;
  REQUIRE( outputDir.isValid() );

  Json::Value bindings( Json::objectValue );
  bindings["slots"]["collection"] = "/tmp/temporal-collection.json";
  bindings["output_dir"] = outputDir.path().toStdString();

  HarnessError error;
  const Json::Value plan = catalog.instantiateRecipe( "harness.temporal_extract_profiles", bindings, error );
  INFO( error.summary );
  REQUIRE_FALSE( plan.empty() );
  const Json::Value steps = plan["steps"];
  REQUIRE( steps.isArray() );
  REQUIRE( steps.size() == 1 );
  const std::string output = steps[0]["params"]["output"].asString();
  INFO( output );
  CHECK( output.size() > 4 );
  CHECK( output.compare( output.size() - 4, 4, ".csv" ) == 0 );
}

TEST_CASE( "detection recipe outputs default to GeoPackage vector paths", "[agent][recipes][outputs]" )
{
  RecipeCatalog &catalog = RecipeCatalog::instance();
  catalog.setDirectory( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) )
                          .filePath( QStringLiteral( "data/agent/recipes" ) ).toStdString() );
  REQUIRE( catalog.reload() > 0 );

  QTemporaryDir outputDir;
  REQUIRE( outputDir.isValid() );

  Json::Value bindings( Json::objectValue );
  bindings["slots"]["primary"] = "/tmp/scene.tif";
  bindings["params"]["model_id"] = "building";
  bindings["output_dir"] = outputDir.path().toStdString();

  HarnessError error;
  const Json::Value plan = catalog.instantiateRecipe( "harness.classify_detect", bindings, error );
  INFO( error.summary );
  REQUIRE_FALSE( plan.empty() );
  const Json::Value steps = plan["steps"];
  REQUIRE( steps.isArray() );
  REQUIRE( steps.size() == 1 );
  const std::string output = steps[0]["params"]["output"].asString();
  INFO( output );
  CHECK( output.size() > 5 );
  CHECK( output.compare( output.size() - 5, 5, ".gpkg" ) == 0 );
}

TEST_CASE( "supervised alias presets apply to gated fallback templates", "[agent][recipes][presets]" )
{
  RecipeCatalog &catalog = RecipeCatalog::instance();
  catalog.setDirectory( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) )
                          .filePath( QStringLiteral( "data/agent/recipes" ) ).toStdString() );
  REQUIRE( catalog.reload() > 0 );

  Json::Value bindings( Json::objectValue );
  bindings["slots"]["primary"] = "/tmp/features.tif";
  bindings["slots"]["training"] = "/tmp/training.gpkg";

  for ( const auto &[ alias, method ] : {
         std::pair<const char *, const char *>( "harness.classify_supervised_mlp", "mlp" ),
         std::pair<const char *, const char *>( "harness.classify_supervised_random-forest", "rf" ),
         std::pair<const char *, const char *>( "harness.classify_supervised_svm", "svm" ),
       } )
  {
    HarnessError error;
    const Json::Value plan = catalog.instantiateRecipe( alias, bindings, error );
    INFO( alias );
    INFO( error.summary );
    REQUIRE_FALSE( plan.empty() );
    const Json::Value steps = plan["steps"];
    REQUIRE( steps.isArray() );
    REQUIRE( steps.size() >= 1 );
    INFO( steps[0]["params"].toStyledString() );
    CHECK( steps[0]["params"]["method"].asString() == method );
  }
}

TEST_CASE( "canonical supervised classification fallback uses the operator default method", "[agent][recipes][presets]" )
{
  RecipeCatalog &catalog = RecipeCatalog::instance();
  catalog.setDirectory( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) )
                          .filePath( QStringLiteral( "data/agent/recipes" ) ).toStdString() );
  REQUIRE( catalog.reload() > 0 );

  Json::Value bindings( Json::objectValue );
  bindings["slots"]["primary"] = "/tmp/features.tif";
  bindings["slots"]["training"] = "/tmp/training.gpkg";

  HarnessError error;
  const Json::Value plan = catalog.instantiateRecipe( "harness.classify_supervised", bindings, error );
  INFO( error.summary );
  REQUIRE_FALSE( plan.empty() );
  const Json::Value steps = plan["steps"];
  REQUIRE( steps.isArray() );
  REQUIRE( steps.size() >= 1 );
  INFO( steps[0]["params"].toStyledString() );
  CHECK( steps[0]["params"]["method"].asString() == "svm" );

  Json::Value splitBindings = bindings;
  splitBindings["params"]["test_split"] = 0.2;
  HarnessError splitError;
  const Json::Value splitPlan = catalog.instantiateRecipe( "harness.classify_supervised", splitBindings, splitError );
  INFO( splitError.summary );
  REQUIRE_FALSE( splitPlan.empty() );
  const Json::Value splitSteps = splitPlan["steps"];
  REQUIRE( splitSteps.isArray() );
  REQUIRE( splitSteps.size() >= 1 );
  INFO( splitSteps[0]["params"].toStyledString() );
  CHECK( splitSteps[0]["params"]["method"].asString() == "svm" );
  CHECK( splitSteps[0]["params"]["testSplit"].asDouble() == 0.2 );
}

TEST_CASE( "terrain alias presets keep dynamically rerouted outputs", "[agent][recipes][presets]" )
{
  RecipeCatalog &catalog = RecipeCatalog::instance();
  catalog.setDirectory( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) )
                          .filePath( QStringLiteral( "data/agent/recipes" ) ).toStdString() );
  REQUIRE( catalog.reload() > 0 );

  Json::Value bindings( Json::objectValue );
  bindings["slots"]["primary"] = "/tmp/dem.tif";

  for ( const char *product : { "aspect", "hillshade", "roughness", "tpi", "tri" } )
  {
    const std::string alias = std::string( "harness.terrain_" ) + product;
    HarnessError error;
    const Json::Value plan = catalog.instantiateRecipe( alias, bindings, error );
    INFO( alias );
    INFO( error.summary );
    REQUIRE_FALSE( plan.empty() );
    const Json::Value outputs = plan["outputs"];
    REQUIRE( outputs.isArray() );
    REQUIRE( outputs.size() == 1 );
    INFO( outputs.toStyledString() );
    CHECK( outputs[0]["name"].asString() == product );
    CHECK( outputs[0]["from_step"].asString() == "terrain" );
    CHECK( outputs[0]["kind"].asString() == "raster" );
  }
}

TEST_CASE( "terrain slope-class recipe has truthful canonical and legacy ids", "[agent][recipes][terrain]" )
{
  RecipeCatalog &catalog = RecipeCatalog::instance();
  catalog.setDirectory( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) )
                          .filePath( QStringLiteral( "data/agent/recipes" ) ).toStdString() );
  REQUIRE( catalog.reload() > 0 );

  Json::Value bindings( Json::objectValue );
  bindings["slots"]["primary"] = "/tmp/dem.tif";

  for ( const char *recipeId : { "harness.terrain_slope_classes", "harness.terrain_elevation_zones" } )
  {
    HarnessError error;
    const Json::Value plan = catalog.instantiateRecipe( recipeId, bindings, error );
    INFO( recipeId );
    INFO( error.summary );
    REQUIRE_FALSE( plan.empty() );
    CHECK( plan["map_output"]["from_step"].asString() == "zones" );

    std::set<std::string> outputNames;
    for ( const Json::Value &output : plan["outputs"] )
      outputNames.insert( output["name"].asString() );
    CHECK( outputNames.count( "slope" ) == 1 );
    CHECK( outputNames.count( "slope_classes" ) == 1 );
  }
}

TEST_CASE( "fused flood recipe unions water masks through band math", "[agent][recipes][flood]" )
{
  RecipeCatalog &catalog = RecipeCatalog::instance();
  catalog.setDirectory( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) )
                          .filePath( QStringLiteral( "data/agent/recipes" ) ).toStdString() );
  REQUIRE( catalog.reload() > 0 );

  Json::Value bindings( Json::objectValue );
  bindings["slots"]["sar_scene"] = "/tmp/sar.tif";
  bindings["slots"]["optical_scene"] = "/tmp/optical.tif";

  HarnessError error;
  const Json::Value plan = catalog.instantiateRecipe( "harness.sar_optical_fused_flood", bindings, error );
  INFO( error.summary );
  REQUIRE_FALSE( plan.empty() );

  Json::Value stack;
  Json::Value fuse;
  for ( const Json::Value &step : plan["steps"] )
  {
    if ( step["id"].asString() == "stack" )
      stack = step;
    if ( step["id"].asString() == "fuse" )
      fuse = step;
  }
  INFO( plan["steps"].toStyledString() );
  REQUIRE_FALSE( stack.empty() );
  REQUIRE_FALSE( fuse.empty() );
  CHECK( stack["operator_id"].asString() == "rs:feature_stack" );
  CHECK( fuse["operator_id"].asString() == "rs:band_math" );
  CHECK( fuse["params"]["expression"].asString() == "std::max(b1, b2)" );
  CHECK( fuse["params"]["input"].asString().find( "$outputs." ) == std::string::npos );

  const Json::Value features = stack["params"]["features"];
  REQUIRE( features.isArray() );
  REQUIRE( features.size() == 2 );
  CHECK( features[0]["input"].asString().find( "$outputs." ) == std::string::npos );
  CHECK( features[1]["input"].asString().find( "$outputs." ) == std::string::npos );
}

TEST_CASE( "SAR terrain flattening drops without a DEM instead of running without its required input", "[agent][recipes][sar]" )
{
  RecipeCatalog &catalog = RecipeCatalog::instance();
  catalog.setDirectory( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) )
                          .filePath( QStringLiteral( "data/agent/recipes" ) ).toStdString() );
  REQUIRE( catalog.reload() > 0 );

  const struct
  {
    const char *recipe;
    const char *firstSlot;
    const char *secondSlot;
    const char *flattenFirst;
    const char *flattenSecond;
    const char *speckleFirst;
    const char *speckleSecond;
    const char *calibrateFirst;
    const char *calibrateSecond;
  } cases[] = {
    { "harness.sar_flood", "primary", "reference", "flatten_primary", "flatten_reference",
      "speckle_primary", "speckle_reference", "calibrate_primary", "calibrate_reference" },
    { "harness.sar_flood_vh", "primary", "reference", "flatten_primary", "flatten_reference",
      "speckle_primary", "speckle_reference", "calibrate_primary", "calibrate_reference" },
    { "harness.sar_coherent_change", "before", "after", "flatten_before", "flatten_after",
      "speckle_before", "speckle_after", "calibrate_before", "calibrate_after" },
  };

  for ( const auto &testCase : cases )
  {
    Json::Value bindings( Json::objectValue );
    bindings["slots"][testCase.firstSlot] = "/tmp/first.tif";
    bindings["slots"][testCase.secondSlot] = "/tmp/second.tif";

    HarnessError error;
    const Json::Value plan = catalog.instantiateRecipe( testCase.recipe, bindings, error );
    INFO( testCase.recipe );
    INFO( error.summary );
    REQUIRE_FALSE( plan.empty() );

    Json::Value stepsById( Json::objectValue );
    for ( const Json::Value &step : plan["steps"] )
      stepsById[step["id"].asString()] = step;
    INFO( plan["steps"].toStyledString() );
    CHECK( !stepsById.isMember( testCase.flattenFirst ) );
    CHECK( !stepsById.isMember( testCase.flattenSecond ) );
    REQUIRE( stepsById.isMember( testCase.speckleFirst ) );
    REQUIRE( stepsById.isMember( testCase.speckleSecond ) );
    REQUIRE( stepsById.isMember( testCase.calibrateFirst ) );
    REQUIRE( stepsById.isMember( testCase.calibrateSecond ) );
    CHECK( stepsById[testCase.speckleFirst]["params"]["input"].asString() ==
           stepsById[testCase.calibrateFirst]["params"]["output"].asString() );
    CHECK( stepsById[testCase.speckleSecond]["params"]["input"].asString() ==
           stepsById[testCase.calibrateSecond]["params"]["output"].asString() );

    bindings["slots"]["dem"] = "/tmp/dem.tif";
    HarnessError demError;
    const Json::Value demPlan = catalog.instantiateRecipe( testCase.recipe, bindings, demError );
    INFO( testCase.recipe );
    INFO( demError.summary );
    REQUIRE_FALSE( demPlan.empty() );
    Json::Value demStepsById( Json::objectValue );
    for ( const Json::Value &step : demPlan["steps"] )
      demStepsById[step["id"].asString()] = step;
    REQUIRE( demStepsById.isMember( testCase.flattenFirst ) );
    REQUIRE( demStepsById.isMember( testCase.flattenSecond ) );
    CHECK( demStepsById[testCase.speckleFirst]["params"]["input"].asString() ==
           demStepsById[testCase.flattenFirst]["params"]["output"].asString() );
    CHECK( demStepsById[testCase.speckleSecond]["params"]["input"].asString() ==
           demStepsById[testCase.flattenSecond]["params"]["output"].asString() );
  }
}

TEST_CASE( "SAR flood polarization presets survive the no-DEM fallback", "[agent][recipes][sar]" )
{
  RecipeCatalog &catalog = RecipeCatalog::instance();
  catalog.setDirectory( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) )
                          .filePath( QStringLiteral( "data/agent/recipes" ) ).toStdString() );
  REQUIRE( catalog.reload() > 0 );

  Json::Value bindings( Json::objectValue );
  bindings["slots"]["primary"] = "/tmp/flood.tif";
  bindings["slots"]["reference"] = "/tmp/reference.tif";

  for ( const auto &[ preset, polarization ] : {
         std::pair<const char *, const char *>( nullptr, "VH" ),
         std::pair<const char *, const char *>( "vv", "VV" ),
       } )
  {
    Json::Value caseBindings = bindings;
    if ( preset )
      caseBindings["preset"] = preset;
    HarnessError error;
    const Json::Value plan = catalog.instantiateRecipe( "harness.sar_flood_vh", caseBindings, error );
    const char *caseName = preset ? preset : "canonical-vh";
    INFO( caseName );
    INFO( error.summary );
    REQUIRE_FALSE( plan.empty() );
    int speckleCount = 0;
    for ( const Json::Value &step : plan["steps"] )
    {
      if ( step["operator_id"].asString() != "rs:sar_speckle" )
        continue;
      ++speckleCount;
      INFO( step.toStyledString() );
      CHECK( step["params"]["polarizations"].asString() == polarization );
    }
    CHECK( speckleCount == 2 );
  }

  QFile recipeFile( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) )
                      .filePath( QStringLiteral( "data/agent/recipes/sar_flood_vh.json" ) ) );
  REQUIRE( recipeFile.open( QIODevice::ReadOnly ) );
  const QString recipeText = QString::fromUtf8( recipeFile.readAll() );
  const int primarySlot = recipeText.indexOf( QStringLiteral( "\"name\": \"primary\"" ) );
  REQUIRE( primarySlot >= 0 );
  const int primaryDescription = recipeText.indexOf( QStringLiteral( "\"description\"" ), primarySlot );
  REQUIRE( primaryDescription >= 0 );
  CHECK( !recipeText.mid( primaryDescription, 160 ).contains( QStringLiteral( "VV preferred" ), Qt::CaseInsensitive ) );
}

TEST_CASE( "optical index recipes apply optional QA masks without breaking the fallback", "[agent][recipes][qa]" )
{
  RecipeCatalog &catalog = RecipeCatalog::instance();
  catalog.setDirectory( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) )
                          .filePath( QStringLiteral( "data/agent/recipes" ) ).toStdString() );
  REQUIRE( catalog.reload() > 0 );

  QTemporaryDir outputDir;
  REQUIRE( outputDir.isValid() );

  Json::Value bindings( Json::objectValue );
  bindings["slots"]["primary"] = "/tmp/primary.tif";
  bindings["output_dir"] = outputDir.path().toStdString();

  HarnessError fallbackError;
  const Json::Value fallback = catalog.instantiateRecipe( "harness.optical_ndvi", bindings, fallbackError );
  INFO( fallbackError.summary );
  REQUIRE_FALSE( fallback.empty() );
  Json::Value fallbackIndex;
  bool fallbackHasApply = false;
  for ( const Json::Value &step : fallback["steps"] )
  {
    fallbackHasApply = fallbackHasApply || step["operator_id"].asString() == "rs:apply_mask";
    if ( step["id"].asString() == "index" )
      fallbackIndex = step;
  }
  REQUIRE_FALSE( fallbackIndex.empty() );
  CHECK_FALSE( fallbackHasApply );
  CHECK( fallbackIndex["params"]["input"].asString() == "/tmp/primary.tif" );

  bindings["slots"]["qa"] = "/tmp/qa.tif";
  HarnessError maskedError;
  const Json::Value masked = catalog.instantiateRecipe( "harness.optical_ndvi", bindings, maskedError );
  INFO( maskedError.summary );
  REQUIRE_FALSE( masked.empty() );
  Json::Value mask;
  Json::Value apply;
  Json::Value maskedIndex;
  for ( const Json::Value &step : masked["steps"] )
  {
    if ( step["id"].asString() == "mask" )
      mask = step;
    if ( step["id"].asString() == "apply" )
      apply = step;
    if ( step["id"].asString() == "index" )
      maskedIndex = step;
  }
  INFO( masked["steps"].toStyledString() );
  REQUIRE_FALSE( mask.empty() );
  REQUIRE_FALSE( apply.empty() );
  REQUIRE_FALSE( maskedIndex.empty() );
  CHECK( mask["operator_id"].asString() == "rs:qa_mask" );
  CHECK( apply["operator_id"].asString() == "rs:apply_mask" );
  CHECK( apply["params"]["no_data"].asDouble() == Catch::Approx( -1.0 ) );
  CHECK( apply["params"]["input"].asString() == "/tmp/primary.tif" );
  CHECK( apply["params"]["mask"].asString() == mask["params"]["output"].asString() );
  CHECK( maskedIndex["params"]["input"].asString() == apply["params"]["output"].asString() );

  Json::Value presetBindings( Json::objectValue );
  presetBindings["slots"]["primary"] = "/tmp/primary.tif";
  presetBindings["output_dir"] = outputDir.path().toStdString();
  presetBindings["preset"] = "landsat";
  HarnessError presetError;
  const Json::Value presetFallback = catalog.instantiateRecipe( "harness.optical_ndvi", presetBindings, presetError );
  INFO( presetError.summary );
  REQUIRE_FALSE( presetFallback.empty() );
  for ( const Json::Value &step : presetFallback["steps"] )
    if ( step["id"].asString() == "index" )
      CHECK( step["params"]["scale"].asDouble() == Catch::Approx( 0.0001 ) );
}

TEST_CASE( "all optional-QA optical index recipes consume their masks", "[agent][recipes][qa]" )
{
  RecipeCatalog &catalog = RecipeCatalog::instance();
  catalog.setDirectory( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) )
                          .filePath( QStringLiteral( "data/agent/recipes" ) ).toStdString() );
  REQUIRE( catalog.reload() > 0 );

  QTemporaryDir outputDir;
  REQUIRE( outputDir.isValid() );

  for ( const char *recipeId : {
         "harness.optical_ndvi",
         "harness.optical_ndre",
         "harness.optical_evi",
         "harness.optical_nbr",
         "harness.optical_mndwi",
         "harness.optical_ndbi",
         "harness.optical_ndwi",
         "harness.optical_vegetation",
         "harness.optical_ndsi",
         "harness.optical_savi",
         "harness.optical_flood_ndwi",
         "harness.optical_bsi",
       } )
  {
    Json::Value bindings( Json::objectValue );
    bindings["slots"]["primary"] = "/tmp/primary.tif";
    bindings["slots"]["qa"] = "/tmp/qa.tif";
    bindings["output_dir"] = outputDir.path().toStdString();
    HarnessError error;
    const Json::Value plan = catalog.instantiateRecipe( recipeId, bindings, error );
    INFO( recipeId );
    INFO( error.summary );
    REQUIRE_FALSE( plan.empty() );

    Json::Value apply;
    Json::Value index;
    for ( const Json::Value &step : plan["steps"] )
    {
      if ( step["id"].asString() == "apply" )
        apply = step;
      if ( step["operator_id"].asString() == "rs:spectral_index" )
        index = step;
    }
    INFO( plan["steps"].toStyledString() );
    REQUIRE_FALSE( apply.empty() );
    REQUIRE_FALSE( index.empty() );
    CHECK( apply["operator_id"].asString() == "rs:apply_mask" );
    CHECK( apply["params"]["no_data"].asDouble() == Catch::Approx( -1.0 ) );
    CHECK( index["params"]["input"].asString() == apply["params"]["output"].asString() );

    bindings["slots"].removeMember( "qa" );
    HarnessError fallbackError;
    const Json::Value fallback = catalog.instantiateRecipe( recipeId, bindings, fallbackError );
    INFO( fallbackError.summary );
    REQUIRE_FALSE( fallback.empty() );
    bool sawApply = false;
    Json::Value fallbackIndex;
    for ( const Json::Value &step : fallback["steps"] )
    {
      sawApply = sawApply || step["id"].asString() == "apply";
      if ( step["operator_id"].asString() == "rs:spectral_index" )
        fallbackIndex = step;
    }
    REQUIRE_FALSE( fallbackIndex.empty() );
    CHECK_FALSE( sawApply );
    CHECK( fallbackIndex["params"]["input"].asString() == "/tmp/primary.tif" );
  }
}

TEST_CASE( "RX uncertainty recipe maps a normalized anomaly proxy", "[agent][recipes][uncertainty]" )
{
  RecipeCatalog &catalog = RecipeCatalog::instance();
  catalog.setDirectory( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) )
                          .filePath( QStringLiteral( "data/agent/recipes" ) ).toStdString() );
  REQUIRE( catalog.reload() > 0 );

  Json::Value bindings( Json::objectValue );
  bindings["slots"]["primary"] = "/tmp/scene.tif";

  HarnessError error;
  const Json::Value plan = catalog.instantiateRecipe( "harness.uncertainty_rx_anomaly", bindings, error );
  INFO( error.summary );
  REQUIRE_FALSE( plan.empty() );

  Json::Value stepsById( Json::objectValue );
  for ( const Json::Value &step : plan["steps"] )
    stepsById[step["id"].asString()] = step;
  INFO( plan["steps"].toStyledString() );
  REQUIRE( stepsById.isMember( "rx" ) );
  REQUIRE( stepsById.isMember( "normalize" ) );
  REQUIRE( stepsById.isMember( "screen" ) );
  CHECK( stepsById["normalize"]["operator_id"].asString() == "rs:feature_normalize" );
  CHECK( stepsById["normalize"]["params"]["method"].asString() == "minmax" );
  CHECK( stepsById["normalize"]["params"]["input"].asString() ==
         stepsById["rx"]["params"]["output"].asString() );
  CHECK( stepsById["screen"]["params"]["input"].asString() ==
         stepsById["normalize"]["params"]["output"].asString() );
  CHECK( plan["map_output"]["from_step"].asString() == "normalize" );

  std::set<std::string> outputNames;
  for ( const Json::Value &output : plan["outputs"] )
    outputNames.insert( output["name"].asString() );
  CHECK( outputNames.count( "anomaly" ) == 1 );
  CHECK( outputNames.count( "anomaly_score" ) == 1 );
  CHECK( outputNames.count( "anomaly_mask" ) == 1 );
}
