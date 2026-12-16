#include <catch2/catch_test_macros.hpp>

#include "agent/harness/entity_resolver.h"
#include "agent/harness/recipe_catalog.h"

#include <QDir>
#include <QTemporaryDir>

#include <json/json.h>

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
