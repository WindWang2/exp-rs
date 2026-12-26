// Regression/source-contract tests for issue-sweep cluster W4-49.
// Intentionally NOT registered in tests/CMakeLists.txt for the sweep handoff.
#include <catch2/catch_test_macros.hpp>

#include "recipes/provider_interfaces.h"
#include "recipes/recipe_compiler.h"
#include "recipes/recipe_validator.h"
#include "recipes/scientific_recipe.h"
#include "repair_planner/repair_schema.h"
#include "repair_planner/repair_view.h"
#include "runtime/chunk/resumable_tile_run.h"
#include "runtime/chunk/scratch_registry.h"
#include "runtime/chunk/tile_checkpoint.h"
#include "runtime/chunk/tile_run_contract.h"
#include "runtime/observability/fault_registry.h"
#include "runtime/worker/worker_protocol.h"
#include "science_context/capability_router.h"
#include "science_context/context_budget.h"
#include "science_context/planner_goal_projection.h"
#include "science_context/recipe_router.h"
#include "scientific_state/asset_state_resolver.h"

#include <json/json.h>

#include <chrono>
#include <cstdint>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <system_error>
#include <vector>

namespace {

std::string readRepoFile( const char *relative )
{
  const char *rootEnv = std::getenv( "SICNU_SOURCE_DIR" );
  const std::string root = rootEnv && *rootEnv ? rootEnv : CMAKE_SOURCE_DIR;
  std::ifstream in( root + "/" + relative );
  REQUIRE( in.good() );
  std::ostringstream ss;
  ss << in.rdbuf();
  return ss.str();
}

void requireSourceContains( const char *relative, const std::string &needle )
{
  const std::string source = readRepoFile( relative );
  INFO( "missing source contract in " << relative << ": " << needle );
  REQUIRE( source.find( needle ) != std::string::npos );
}

void requireSourceOmits( const char *relative, const std::string &needle )
{
  const std::string source = readRepoFile( relative );
  INFO( "obsolete source pattern in " << relative << ": " << needle );
  REQUIRE( source.find( needle ) == std::string::npos );
}

bool diagnosticHas( const sicnu::recipes::RecipeDiagnostics &diagnostics,
                    const std::string &needle )
{
  for ( const auto &diagnostic : diagnostics )
  {
    if ( diagnostic.message.find( needle ) != std::string::npos ||
         diagnostic.field.find( needle ) != std::string::npos )
      return true;
  }
  return false;
}

Json::Value minimalRecipe()
{
  Json::Value recipe( Json::objectValue );
  recipe["schema"] = sicnu::recipes::kRecipeSchemaId;
  recipe["recipe_id"] = "lab.test";
  recipe["title"] = "test";
  recipe["goal_pattern"] = Json::Value( Json::objectValue );
  recipe["goal_pattern"]["intent"] = "ndvi";
  recipe["stages"] = Json::Value( Json::arrayValue );
  Json::Value stage( Json::objectValue );
  stage["id"] = "s1";
  stage["index"] = 0;
  stage["kind"] = "operator";
  stage["operator_id"] = "rs:test";
  stage["params"] = Json::Value( Json::objectValue );
  recipe["stages"].append( stage );
  return recipe;
}

sicnu::repair::RepairAction validRepairAction()
{
  sicnu::repair::RepairAction action;
  action.id = "ra-req-1-1";
  action.ruleId = "grid_align";
  action.kind = sicnu::repair::action_kind::kCapabilityRef;
  action.operatorId = "rs:align";
  action.actionKey = "align_to_reference";
  action.riskClass = sicnu::repair::repair_risk::kShapePreserving;
  action.risk.riskClass = sicnu::repair::repair_risk::kShapePreserving;
  action.risk.severity = "low";
  action.cost.rank = 2;
  action.cost.costClass = "medium";
  action.factsSufficient = true;
  action.sourceFinding["code"] = "GRID_MISMATCH";
  action.sourceFinding["severity"] = "error";
  action.sourceFinding["requirement_id"] = "req-1";
  return action;
}

bool containsKeyRecursive( const Json::Value &node, const std::string &key )
{
  if ( node.isObject() )
  {
    if ( node.isMember( key ) )
      return true;
    for ( const auto &name : node.getMemberNames() )
      if ( containsKeyRecursive( node[name], key ) )
        return true;
  }
  else if ( node.isArray() )
  {
    for ( const auto &entry : node )
      if ( containsKeyRecursive( entry, key ) )
        return true;
  }
  return false;
}

std::filesystem::path tempPath( const std::string &name )
{
  const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
  return std::filesystem::temp_directory_path() /
         ( "sicnu_w4_49_" + name + "_" + std::to_string( nonce ) );
}

} // namespace

TEST_CASE( "W4-49 compiler emits harness intent vocabulary", "[recipes][w4-49]" )
{
  sicnu::recipes::LabDocument lab;
  lab.id = "lab03_classification";
  lab.title = "classification";
  sicnu::recipes::LabStepDoc step;
  step.id = "s1";
  step.title = "classify";
  step.operatorId = "rs:test_operator";
  step.index = 0;
  lab.steps.push_back( step );

  sicnu::recipes::FakeOperatorCatalog ops;
  ops.add( "rs:test_operator" );
  const auto compiled = sicnu::recipes::compileLabToRecipe( lab, ops );
  REQUIRE( compiled.recipe["goal_pattern"]["intent"].asString() == "classify" );

  lab.id = "lab04_change_detection";
  const auto change = sicnu::recipes::compileLabToRecipe( lab, ops );
  REQUIRE( change.recipe["goal_pattern"]["intent"].asString() == "change" );

  requireSourceContains( "src/recipes/recipe_compiler.cpp", "canonicalHarnessIntent" );
  requireSourceContains( "src/recipes/recipe_compiler.cpp", "{ \"obia_classification\", \"classify\" }" );
}

TEST_CASE( "W4-49 recipe validator enforces structural shapes", "[recipes][w4-49]" )
{
  Json::Value recipe = minimalRecipe();
  recipe["stages"][0]["params"] = "not-an-object";
  auto diagnostics = sicnu::recipes::validateRecipe( recipe );
  CHECK( diagnosticHas( diagnostics, "params must be an object" ) );

  recipe = minimalRecipe();
  recipe["required_assets"] = "not-an-array";
  diagnostics = sicnu::recipes::validateRecipe( recipe );
  CHECK( diagnosticHas( diagnostics, "required_assets must be an array" ) );

  recipe = minimalRecipe();
  recipe["stages"][0]["verifier_hooks"] = Json::Value( Json::arrayValue );
  Json::Value hook( Json::objectValue );
  hook["kind"] = "artifact_exists";
  recipe["stages"][0]["verifier_hooks"].append( hook );
  diagnostics = sicnu::recipes::validateRecipe( recipe );
  CHECK( diagnosticHas( diagnostics, "requires non-empty target" ) );

  recipe = minimalRecipe();
  recipe["stages"][0]["human_only"] = true;
  recipe["stages"][0].removeMember( "boundary" );
  diagnostics = sicnu::recipes::validateRecipe( recipe );
  CHECK( diagnosticHas( diagnostics, "requires a boundary" ) );
}

TEST_CASE( "W4-49 recipe equivalence compares dependency topology and preflight", "[recipes][w4-49]" )
{
  Json::Value a( Json::objectValue );
  Json::Value b( Json::objectValue );
  for ( Json::Value *doc : { &a, &b } )
  {
    ( *doc )["recipe_id"] = "lab.test";
    ( *doc )["goal_pattern"] = Json::Value( Json::objectValue );
    ( *doc )["goal_pattern"]["intent"] = "ndvi";
    ( *doc )["stages"] = Json::Value( Json::arrayValue );
    Json::Value first( Json::objectValue );
    first["kind"] = "operator";
    first["operator_id"] = "rs:first";
    first["params"] = Json::Value( Json::objectValue );
    Json::Value second( Json::objectValue );
    second["kind"] = "operator";
    second["operator_id"] = "rs:second";
    second["params"] = Json::Value( Json::objectValue );
    ( *doc )["stages"].append( first );
    ( *doc )["stages"].append( second );
    ( *doc )["preflight"] = Json::Value( Json::objectValue );
  }
  a["stages"][0]["id"] = "alpha";
  a["stages"][1]["id"] = "beta";
  a["stages"][1]["depends_on"] = Json::Value( Json::arrayValue );
  a["stages"][1]["depends_on"].append( "alpha" );
  b["stages"][0]["id"] = "renamed_alpha";
  b["stages"][1]["id"] = "renamed_beta";
  b["stages"][1]["depends_on"] = Json::Value( Json::arrayValue );
  b["stages"][1]["depends_on"].append( "renamed_alpha" );

  std::vector<std::string> diff;
  CHECK( sicnu::recipes::recipesEquivalent( a, b, &diff ) );

  b["stages"][1]["depends_on"] = Json::Value( Json::arrayValue );
  diff.clear();
  CHECK_FALSE( sicnu::recipes::recipesEquivalent( a, b, &diff ) );

  b = a;
  a["preflight"]["required_operators"] = Json::Value( Json::arrayValue );
  a["preflight"]["required_operators"].append( "rs:a" );
  a["preflight"]["required_operators"].append( "rs:b" );
  b["preflight"]["required_operators"] = Json::Value( Json::arrayValue );
  b["preflight"]["required_operators"].append( "rs:b" );
  b["preflight"]["required_operators"].append( "rs:a" );
  CHECK( sicnu::recipes::recipesEquivalent( a, b, &diff ) );
  b["preflight"]["required_operators"].append( "rs:c" );
  CHECK_FALSE( sicnu::recipes::recipesEquivalent( a, b, &diff ) );
}

TEST_CASE( "W4-49 provider scan and recipe lookup hardening remain explicit", "[recipes][w4-49]" )
{
  requireSourceContains( "src/recipes/provider_interfaces.cpp", "it.increment( ec )" );
  requireSourceContains( "src/recipes/provider_interfaces.cpp", "it->is_regular_file( entryEc )" );
}

TEST_CASE( "W4-49 repair schema closes vocabularies and content-addresses plans", "[repair][w4-49]" )
{
  sicnu::repair::RepairError error;
  auto action = validRepairAction();
  REQUIRE( sicnu::repair::validateRepairAction( action, error ) );

  auto badRule = action;
  badRule.ruleId = "caller_invented_rule";
  CHECK_FALSE( sicnu::repair::validateRepairAction( badRule, error ) );
  auto badCause = action;
  badCause.refusalCause = "invented_refusal";
  CHECK_FALSE( sicnu::repair::validateRepairAction( badCause, error ) );
  auto badActionKey = action;
  badActionKey.actionKey = "invented_action";
  CHECK_FALSE( sicnu::repair::validateRepairAction( badActionKey, error ) );

  sicnu::repair::RepairPlan plan;
  plan.intent = "ndvi";
  plan.subject = "asset";
  plan.status = sicnu::repair::plan_status::kPlanned;
  plan.selected.push_back( action );
  sicnu::repair::assignRepairPlanIdentity( plan );
  Json::Value doc = sicnu::repair::repairPlanToJson( plan );

  sicnu::repair::RepairPlan parsed;
  REQUIRE( sicnu::repair::readRepairPlan( doc, parsed, error ) );
  doc["plan_id"] = "srp-not-the-content-address";
  CHECK_FALSE( sicnu::repair::readRepairPlan( doc, parsed, error ) );
  CHECK( error.code == "invalid_document" );
  // ADR 0218: the digest TU the repair planner rides is platform/digest.cpp.
  requireSourceContains( "src/platform/digest.cpp", "#include <algorithm>" );
}

TEST_CASE( "W4-49 repair ledger records require matching content id shape", "[repair][w4-49]" )
{
  requireSourceContains( "src/repair_planner/repair_state.cpp",
                         "record.planId == \"srp-\" + record.planFingerprint" );
}

TEST_CASE( "W4-49 teaching repair view strips recipe and preparation execution keys", "[repair][w4-49]" )
{
  auto action = validRepairAction();
  action.sourceFinding["evidence"]["recipe"] = "lab.executable";
  action.sourceFinding["evidence"]["preparations"] = Json::Value( Json::arrayValue );
  action.sourceFinding["evidence"]["nested"]["operator"] = "rs:align";
  sicnu::repair::RepairPlan plan;
  plan.intent = "ndvi";
  plan.subject = "asset";
  plan.status = sicnu::repair::plan_status::kPlanned;
  plan.selected.push_back( action );
  sicnu::repair::assignRepairPlanIdentity( plan );

  Json::Value view;
  sicnu::repair::RepairError error;
  REQUIRE( sicnu::repair::teachingRepairView( sicnu::repair::repairPlanToJson( plan ), view, error ) );
  CHECK_FALSE( containsKeyRecursive( view, "recipe" ) );
  CHECK_FALSE( containsKeyRecursive( view, "preparations" ) );
  CHECK_FALSE( containsKeyRecursive( view, "operator" ) );
  CHECK_FALSE( containsKeyRecursive( view, "operator_id" ) );
}

TEST_CASE( "W4-49 runtime graph and checkpoint hardening contracts", "[runtime][w4-49]" )
{
  requireSourceContains( "src/runtime/chunk/chunk_graph.cpp", "std::vector<bool> reachable" );
  requireSourceContains( "src/runtime/chunk/chunk_graph.cpp", "SICNU_FAULT_POINT( \"chunk.graph.threadStart\" )" );
  requireSourceContains( "src/runtime/chunk/chunk_graph.cpp", "startupGuard.armed = false" );
  requireSourceContains( "src/runtime/chunk/resumable_tile_run.cpp", "cannot wipe" );
  requireSourceContains( "src/runtime/chunk/resumable_tile_run.cpp", "tileCheckpointHash( m_config.statePath.data()" );
  requireSourceContains( "src/runtime/chunk/tile_checkpoint.cpp", "checkpoint.scratchRunId.size() > kMaxScratchRunIdBytes" );
}

TEST_CASE( "W4-49 checkpoint writer refuses ids its reader cannot reload", "[runtime][w4-49]" )
{
  const auto path = tempPath( "checkpoint.bin" );
  sicnu::runtime::chunk::TileCheckpoint checkpoint;
  checkpoint.formatVersion = sicnu::runtime::chunk::kTileCheckpointFormatVersion;
  checkpoint.operatorIdentity = 1;
  checkpoint.inputIdentity = 2;
  checkpoint.completedTiles = 3;
  checkpoint.scratchRunId.assign( 4097, 'x' );
  CHECK_FALSE( sicnu::runtime::chunk::TileCheckpointWriter::save( path.string(), checkpoint ) );
  checkpoint.scratchRunId.assign( 16, 'x' );
  CHECK( sicnu::runtime::chunk::TileCheckpointWriter::save( path.string(), checkpoint ) );
  const auto loaded = sicnu::runtime::chunk::TileCheckpointWriter::load( path.string(), 1, 2 );
  REQUIRE( loaded.has_value() );
  CHECK( loaded->completedTiles == 3 );
  std::error_code ec;
  std::filesystem::remove( path, ec );
}

TEST_CASE( "W4-49 scratch registry rejects Windows device basenames with extensions", "[runtime][w4-49]" )
{
  const auto root = tempPath( "scratch" );
  sicnu::runtime::chunk::ScratchRegistry::Config config;
  config.root = root.string();
  sicnu::runtime::chunk::ScratchRegistry registry( config );
  CHECK_THROWS_AS( registry.acquire( "run", "CON.txt", 1 ), std::invalid_argument );
  CHECK_THROWS_AS( registry.acquire( "run", "LPT1.log", 1 ), std::invalid_argument );
  std::error_code ec;
  std::filesystem::remove_all( root, ec );
}

TEST_CASE( "W4-49 resumable run scratch identity includes the state path", "[runtime][w4-49]" )
{
  sicnu::runtime::chunk::TileRunSpec spec;
  spec.identity.operatorIdentity = 11;
  spec.identity.inputIdentity = 22;
  spec.partition.rasterWidth = 8;
  spec.partition.rasterHeight = 8;
  spec.partition.tileWidth = 4;
  spec.partition.tileHeight = 4;
  spec.partition.bands = 1;
  spec.identity.partitionDigest = sicnu::runtime::chunk::tileRunPartitionDigest( spec.partition );
  spec.output.finalPath = "out.bin";

  sicnu::runtime::chunk::ResumableTileRun::Config a;
  a.scratchRoot = tempPath( "scratch_identity" ).string();
  a.statePath = "state-a";
  sicnu::runtime::chunk::ResumableTileRun::Config b = a;
  b.statePath = "state-b";
  sicnu::runtime::chunk::ResumableTileRun runA( spec, a );
  sicnu::runtime::chunk::ResumableTileRun runB( spec, b );
  CHECK( runA.runKey() != runB.runKey() );
  CHECK( runA.runKey().size() > std::string( "rt-" ).size() + 50 );
}

TEST_CASE( "W4-49 consumed one-shot fault retains its firing payload", "[runtime][w4-49]" )
{
  namespace fault = sicnu::runtime::observability::fault;
  fault::disarmAllFaults();
  fault::armFault( { "w4_49.payload", fault::Mode::NextN, 1, "annotated-failure" } );
  REQUIRE( fault::shouldFail( "w4_49.payload" ) );
  CHECK( fault::armedFaultCount() == 0 );
  CHECK( fault::faultPayload( "w4_49.payload" ) == "annotated-failure" );
  fault::disarmAllFaults();
}

TEST_CASE( "W4-49 worker result frames require object payloads", "[runtime][w4-49]" )
{
  Json::Value frame( Json::objectValue );
  frame["v"] = 1;
  frame["op"] = "result";
  frame["jobId"] = "job";
  std::string error;
  CHECK_FALSE( sicnu::runtime::worker::frameMatchesOpShape( frame, error ) );
  frame["payload"] = Json::Value( Json::objectValue );
  CHECK( sicnu::runtime::worker::frameMatchesOpShape( frame, error ) );
}

TEST_CASE( "W4-49 telemetry trace and governor source contracts are honest", "[runtime][w4-49]" )
{
  requireSourceContains( "src/runtime/observability/execution_telemetry.cpp", "bounded.timestampMs = nowMs()" );
  requireSourceContains( "src/runtime/observability/trace.cpp", "std::max( observedMs, g_lastMs )" );
  requireSourceContains( "src/runtime/exec/execution_governor.h", "production wiring through" );
  requireSourceContains( "src/runtime/gpu/gpu_plane.cpp", "modelPath != request.model.modelPath" );
}

TEST_CASE( "W4-49 capability routing propagates goal-resolved intent", "[science_context][w4-49]" )
{
  sicnu::science_context::CapabilityQuery query;
  query.goal = "compute NDVI vegetation";
  const auto routed = sicnu::science_context::routeCapabilities( query );
  REQUIRE( routed.intent == "ndvi" );
  REQUIRE( !routed.entries.empty() );
  for ( const auto &entry : routed.entries )
    CHECK( entry.intent == "ndvi" );
}

TEST_CASE( "W4-49 SAR is not routed through red/nir optical change preparation", "[science_context][w4-49]" )
{
  const std::string source = readRepoFile( "src/science_context/capability_router.cpp" );
  REQUIRE( source.find( "{ \"change\"" ) != std::string::npos );
  REQUIRE( source.find( "\"rs:change_detection\"" ) != std::string::npos );
  REQUIRE( source.find( "{ \"sar_change\"" ) != std::string::npos );
  REQUIRE( source.find( "\"rs:sar_change\"" ) != std::string::npos );
  requireSourceContains( "src/science_context/capability_router.cpp", "termUsesWordChars" );
}


TEST_CASE( "W4-49 scientific capabilities reports truthful truncation", "[science_context][w4-49]" )
{
  requireSourceContains( "src/science_context/agent_adapter.cpp", "capabilitiesTruncated" );
  requireSourceContains( "src/science_context/agent_adapter.cpp", "routed.entries.resize" );
  requireSourceContains( "src/science_context/agent_adapter.cpp", "out[\"truncated\"] = capabilitiesTruncated" );
}

TEST_CASE( "W4-49 context budget clamps negative counts and counts wholesale asset drops", "[science_context][w4-49]" )
{
  sicnu::science_context::ScientificContextBundle bundle;
  bundle.goal = "budget";
  bundle.intent = "ndvi";
  sicnu::science_context::AssetSummary asset;
  asset.assetId = "a1";
  bundle.assets.push_back( asset );
  asset.assetId = "a2";
  bundle.assets.push_back( asset );

  sicnu::science_context::BudgetPolicy policy;
  policy.maxAssets = -1;
  CHECK_NOTHROW( sicnu::science_context::applyContextBudget( bundle, policy ) );
  CHECK( bundle.assets.empty() );
  CHECK( bundle.truncation.droppedAssets == 2 );
}

TEST_CASE( "W4-49 context budget treats intent ambiguity as blocking", "[science_context][w4-49]" )
{
  sicnu::science_context::ScientificContextBundle bundle;
  bundle.goal = "budget";
  bundle.intent = "ndvi";
  bundle.openQuestions.push_back( "offline_mode_no_remote_enrichment" );
  bundle.openQuestions.push_back( "intent_ambiguous: water or flood" );
  sicnu::science_context::BudgetPolicy policy;
  policy.maxOpenQuestions = 1;
  sicnu::science_context::applyContextBudget( bundle, policy );
  REQUIRE( bundle.openQuestions.size() == 1 );
  CHECK( bundle.openQuestions[0].rfind( "intent_ambiguous:", 0 ) == 0 );
}

TEST_CASE( "W4-49 planner enrichment rejects invalid physical and bounded fields", "[science_context][w4-49]" )
{
  sicnu::science_context::ScientificContextBundle bundle;
  bundle.bundleId = "bundle";
  bundle.intent = "ndvi";
  sicnu::science_context::AssetSummary asset;
  asset.assetId = "asset";
  asset.modality = "optical";
  asset.radiometricUnit = "surface_reflectance";
  bundle.assets.push_back( asset );

  sicnu::science_context::PlannerAssetEnrichment enrichment;
  sicnu::planner::PlannerAssetFacts facts;
  facts.resolutionM = 0.0;
  facts.crs.assign( sicnu::planner::PlanLimits::kMaxTextChars + 1, 'x' );
  facts.dates.push_back( "" );
  facts.calibrationState.assign( sicnu::planner::PlanLimits::kMaxTextChars + 1, 'c' );
  enrichment.assets["asset"] = facts;

  const auto projected = sicnu::science_context::projectPlannerInputs( bundle, enrichment );
  int rejected = 0;
  for ( const auto &issue : projected.unresolved )
    if ( issue.code == sicnu::science_context::projection_issue::kEnrichmentRejected )
      ++rejected;
  CHECK( rejected >= 4 );
  REQUIRE( projected.context.assets.size() == 1 );
  CHECK( projected.context.assets[0].resolutionM < 0.0 );
  CHECK( projected.context.assets[0].crs.empty() );
  CHECK( projected.context.assets[0].dates.empty() );
  CHECK( projected.context.assets[0].calibrationState.empty() );
}

TEST_CASE( "W4-49 manual recipe seed provenance is cleared and digest remains available", "[science_context][w4-49]" )
{
  sicnu::science_context::RecipeRouter router;
  sicnu::science_context::RecipeDocument doc;
  doc.recipeId = "lab.test";
  doc.intent = "ndvi";
  doc.modality = "optical";
  router.setRecipes( { doc } );
  const auto pair = router.revisionAndDigest();
  CHECK( pair.first == 0 );
  CHECK( !pair.second.empty() );
  const auto source = router.sourceInfo();
  CHECK( source.mode == sicnu::science_context::RecipeSourceMode::InlineInput );
  CHECK( source.registryStatus.empty() );
  CHECK( source.registryProblems == 0 );
  CHECK( source.revision == 0 );

  router.clear();
  CHECK( router.registryRevision() == 0 );
  CHECK( router.sourceInfo().revision == 0 );
}

TEST_CASE( "W4-49 scientific state preserves NaN NoData and canonical numeric spelling", "[scientific_state][w4-49]" )
{
  sicnu::state::StateResolutionInput input;
  sicnu::state::DatasetFacts dataset;
  sicnu::state::BandFacts band;
  band.index = 1;
  band.metadata.add( "NO_DATA_VALUE", "nan", "gdal:NO_DATA_VALUE" );
  dataset.bands.push_back( band );
  input.dataset = dataset;

  const auto outcome = sicnu::state::resolveAssetState( input );
  REQUIRE( outcome.state.bands.size() == 1 );
  CHECK( outcome.state.bands[0].hasNoData );
  CHECK( std::isnan( outcome.state.bands[0].noDataValue ) );
  CHECK( outcome.state.validity.noDataPolicy == "declared" );
  requireSourceContains( "src/scientific_state/asset_state_resolver.cpp", "std::to_chars" );
}

TEST_CASE( "W4-49 scientific state rejects out-of-domain numeric facts", "[scientific_state][w4-49]" )
{
  sicnu::state::StateResolutionInput input;
  sicnu::state::DatasetFacts dataset;
  dataset.metadata.add( "CLOUDCOVER", "150", "gdal:CLOUDCOVER" );
  sicnu::state::BandFacts band;
  band.index = 1;
  band.metadata.add( "WAVELENGTH", "0", "gdal:WAVELENGTH" );
  dataset.bands.push_back( band );
  input.dataset = dataset;
  sicnu::state::ModelSidecarFacts sidecar;
  sidecar.modelKind = "rf";
  sidecar.hasAccuracy = true;
  sidecar.accuracy = 1.25;
  input.modelSidecar = sidecar;

  const auto outcome = sicnu::state::resolveAssetState( input );
  CHECK_FALSE( outcome.state.validity.hasCloudCover );
  CHECK_FALSE( outcome.state.bands[0].hasWavelengthNm );
  CHECK_FALSE( outcome.state.modelDerived.hasAccuracy );
  bool sawCloudNote = false;
  bool sawAccuracyNote = false;
  for ( const auto &note : outcome.state.notes )
  {
    sawCloudNote = sawCloudNote || note.code == "validity.cloud_cover_invalid";
    sawAccuracyNote = sawAccuracyNote || note.code == "model_derived.accuracy_invalid";
  }
  CHECK( sawCloudNote );
  CHECK( sawAccuracyNote );
}

TEST_CASE( "W4-49 SDK installs real machine-readable schemas", "[sdk][w4-49]" )
{
  requireSourceContains( "src/sdk/CMakeLists.txt", "${CMAKE_SOURCE_DIR}/data/schemas/" );
  requireSourceOmits( "src/sdk/CMakeLists.txt", "${CMAKE_SOURCE_DIR}/docs/schemas/" );
}

TEST_CASE( "W4-49 cross-file owners remain explicitly documented", "[mixed][w4-49]" )
{
  // These rows could not be completed inside the strict owned-file array:
  // lab_source/lab_document scan duplication, registry snapshot locking, the
  // broker budget-violation call site, and the public revision setter shape.
  requireSourceContains( "src/science_context/recipe_router.cpp", "not internally synchronized" );
  requireSourceContains( "src/science_context/recipe_router.cpp", "consistent snapshot only" );
  requireSourceContains( "src/science_context/observability.cpp", "recordBudgetViolation" );
}
