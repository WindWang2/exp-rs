// tests/test_spatial_scientist_benchmark.cpp
//
// Phase Q — Spatial Scientist Benchmark harness (101 structured tasks).
// Deterministic: graders verify tool selection, ranking, workflow preflight,
// map validity, repair convergence, and bounded context against the live
// registries — never against model behavior or heavy raster execution.
//
// Task dataset: data/benchmarks/spatial_scientist_tasks.json (path injected
// via the SICNU_BENCHMARK_TASKS_JSON compile definition, overridable with
// the SICNU_BENCHMARK_TASKS env var).
//
#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>

#include <json/json.h>
#include <json/reader.h>

#include "agent/cartography/cartography_tools.h"
#include "agent/contracts/spatial_contracts.h"
#include "agent/spatial_tools/spatial_tool.h"
#include "agent/tool_catalog/agent_tool.h"
#include "agent/tool_catalog/agent_tool_catalog.h"
#include "operators/framework/model_catalog.h"

#include <qgsapplication.h>

#include <QTemporaryDir>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>

#ifndef SICNU_CARTOGRAPHY_DATA_DIR
#define SICNU_CARTOGRAPHY_DATA_DIR "data/cartography"
#endif

int main( int argc, char *argv[] )
{
  qputenv( "SICNU_CARTOGRAPHY_DIR", SICNU_CARTOGRAPHY_DATA_DIR );
  QgsApplication application( argc, argv, true );
  QgsApplication::initQgis();
  const int result = Catch::Session().run( argc, argv );
  QgsApplication::exitQgis();
  return result;
}

namespace {

using sicnu::agent::spatial_tools::SpatialToolRegistry;

Json::Value loadTasks()
{
  std::vector<std::string> candidates;
  if ( qEnvironmentVariableIsSet( "SICNU_BENCHMARK_TASKS" ) )
    candidates.push_back( qEnvironmentVariable( "SICNU_BENCHMARK_TASKS" ).toStdString() );
#ifdef SICNU_BENCHMARK_TASKS_JSON
  candidates.push_back( SICNU_BENCHMARK_TASKS_JSON );
#endif
  for ( const auto &path : candidates )
  {
    std::ifstream stream( path );
    if ( !stream )
      continue;
    Json::Value doc;
    Json::CharReaderBuilder builder;
    std::string errors;
    if ( Json::parseFromStream( builder, stream, &doc, &errors ) )
      return doc;
  }
  return Json::Value();
}

std::filesystem::path benchmarkRepoRoot()
{
#ifdef SICNU_BENCHMARK_TASKS_JSON
  return std::filesystem::path( SICNU_BENCHMARK_TASKS_JSON )
    .parent_path()
    .parent_path()
    .parent_path();
#else
  return std::filesystem::current_path();
#endif
}

void resolveWorkflowInputPaths( Json::Value &workflow )
{
  if ( !workflow.isObject() || !workflow["steps"].isArray() )
    return;
  const std::filesystem::path root = benchmarkRepoRoot();
  for ( auto &step : workflow["steps"] )
  {
    if ( !step.isObject() || !step["params"].isObject() || !step["params"]["input"].isString() )
      continue;
    const std::filesystem::path declared( step["params"]["input"].asString() );
    if ( declared.is_absolute() )
      continue;
    std::error_code ec;
    const std::filesystem::path resolved = ( root / declared ).lexically_normal();
    if ( std::filesystem::exists( resolved, ec ) )
      step["params"]["input"] = resolved.string();
  }
}


void writeTextFile( const std::filesystem::path &path, const std::string &text )
{
  std::ofstream out( path, std::ios::binary );
  out << text;
}

bool registerBenchmarkModel( const std::filesystem::path &dir,
                             const std::string &name,
                             const std::string &task,
                             const std::vector<std::string> &bandRoles,
                             const std::vector<std::string> &sensors,
                             double minResolution,
                             double maxResolution,
                             bool gpu,
                             int vramMb,
                             bool cpuFallback,
                             double accuracy,
                             std::string *error )
{
  Json::Value bands( Json::arrayValue );
  for ( const auto &role : bandRoles )
    bands.append( role );
  Json::Value sensorArray( Json::arrayValue );
  for ( const auto &sensor : sensors )
    sensorArray.append( sensor );
  Json::Value resolution( Json::arrayValue );
  resolution.append( minResolution );
  resolution.append( maxResolution );

  Json::Value manifest( Json::objectValue );
  manifest["name"] = name;
  manifest["license"] = "benchmark-fixture";
  manifest["task"] = task;
  manifest["framework"] = "onnx";
  manifest["accuracy"] = accuracy;
  manifest["description"] = "Deterministic spatial-scientist benchmark fixture";
  manifest["artifact"]["path"] = ( dir / ( name + ".onnx" ) ).string();
  manifest["input"]["dtype"] = "float32";
  manifest["input"]["layout"] = "NCHW";
  manifest["input"]["band_roles"] = bands;
  manifest["domain"]["sensors"] = sensorArray;
  manifest["domain"]["resolution_range"] = resolution;
  manifest["gpu"] = gpu;
  manifest["runtime"]["gpu"] = gpu;
  manifest["runtime"]["cpu_fallback"] = cpuFallback;
  manifest["runtime"]["estimated_vram_mb"] = vramMb;
  manifest["runtime"]["estimated_ram_mb"] = 512;
  manifest["tiling"]["supported"] = true;
  manifest["output"]["classes"].append( "target" );
  if ( task == "detection" || task == "building extraction" )
  {
    manifest["input"]["width"] = 640;
    manifest["input"]["height"] = 640;
    manifest["preprocess"]["resize"] = "to_input";
    manifest["output"]["type"] = "vector";
    manifest["output"]["detection"]["layout"] = "xywh_objectness";
    manifest["output"]["detection"]["classes"].append( "target" );
  }
  else
  {
    manifest["output"]["type"] = "raster";
  }

  writeTextFile( dir / ( name + ".onnx" ), "fixture weights for " + name );
  Json::StreamWriterBuilder writer;
  writer["indentation"] = "";
  return sicnu::operators::ModelCatalog::instance().registerManifestJson(
    Json::writeString( writer, manifest ), ( dir / ( name + ".json" ) ).string(), error );
}

// Controlled registry for the model-selection rows: production model manifests
// intentionally ship without weights, so their entries are incompatible and
// cannot provide a stable exact-selection oracle.
bool installBenchmarkModelRegistry( const std::filesystem::path &dir, std::string *error )
{
  struct Fixture
  {
    std::string name;
    std::string task;
    std::vector<std::string> roles;
    std::vector<std::string> sensors;
    double minResolution;
    double maxResolution;
    bool gpu;
    int vramMb;
    bool cpuFallback;
    double accuracy;
  };
  const std::vector<Fixture> fixtures = {
    { "bench-seg-general-cpu", "segmentation", { "red", "green", "blue", "nir" }, {}, 0.0, 0.0, false, 0, true, 0.84 },
    { "bench-seg-s2-rednir", "segmentation", { "red", "nir" }, { "Sentinel-2" }, 3.0, 10.0, false, 0, true, 0.92 },
    { "bench-seg-rgb-shorthand", "segmentation", { "rgb" }, {}, 0.3, 1.0, false, 0, true, 0.90 },
    { "bench-seg-cpu-light", "segmentation", { "red", "green", "nir" }, {}, 0.0, 0.0, false, 0, true, 0.93 },
    { "bench-seg-gpu-heavy", "segmentation", { "red", "green", "blue" }, {}, 0.3, 1.0, true, 2048, false, 0.96 },
    { "bench-detect-generic-cpu", "detection", { "red", "green", "blue" }, {}, 0.0, 0.0, false, 0, true, 0.91 },
    { "bench-detect-building-hr", "detection", { "red", "green", "blue" }, {}, 0.3, 1.0, false, 0, true, 0.90 },
    { "bench-detect-landsat-cpu", "detection", { "red", "green", "blue", "nir" }, { "Landsat-8" }, 15.0, 30.0, false, 0, true, 0.84 },
    { "bench-class-general-cpu", "classification", { "red", "green", "blue", "nir" }, {}, 10.0, 30.0, false, 0, true, 0.92 },
    { "bench-class-crop-s2", "classification", { "red", "nir" }, { "Sentinel-2" }, 10.0, 10.0, false, 0, true, 0.86 },
    { "bench-class-gpu-only", "classification", { "red", "green", "blue", "nir" }, {}, 10.0, 30.0, true, 2048, false, 0.97 },
    { "bench-building-extractor", "building extraction", { "red", "green", "blue" }, {}, 0.3, 1.0, true, 1024, false, 0.94 },
  };
  for ( const auto &fixture : fixtures )
  {
    if ( !registerBenchmarkModel( dir, fixture.name, fixture.task, fixture.roles, fixture.sensors,
                                  fixture.minResolution, fixture.maxResolution, fixture.gpu,
                                  fixture.vramMb, fixture.cpuFallback, fixture.accuracy, error ) )
      return false;
  }
  return true;
}

bool isSpatialTool( const std::string &name )
{
  for ( const char *prefix : { "spatial:", "temporal:", "cartography:", "symbology:", "workflow:",
                               "workspace:", "layout:" } )
  {
    if ( name.rfind( prefix, 0 ) == 0 )
      return true;
  }
  return false;
}

bool toolHasSchemaKeys( const Json::Value &schema, const std::vector<std::string> &keys )
{
  if ( keys.empty() )
    return true;
  if ( !schema.isObject() || !schema.isMember( "properties" ) )
    return false;
  for ( const auto &key : keys )
    if ( !schema["properties"].isMember( key ) )
      return false;
  return true;
}

struct GraderResult
{
  bool ok = false;
  std::string reason;
};

GraderResult runTask( const Json::Value &task, Json::Value &evidence )
{
  const Json::Value &expect = task["expect"];
  const std::string kind = expect.get( "kind", "" ).asString();

  // --- tool registered + schema keys --------------------------------------
  if ( kind == "tool_registered" )
  {
    const std::string tool = expect["tool"].asString();
    std::vector<std::string> keys;
    for ( const auto &key : expect.get( "schema_keys", Json::Value( Json::arrayValue ) ) )
      keys.push_back( key.asString() );

    if ( isSpatialTool( tool ) )
    {
      const auto registered = SpatialToolRegistry::instance().find( tool );
      if ( !registered )
        return { false, "spatial tool not registered: " + tool };
      if ( !toolHasSchemaKeys( ( *registered )->inputSchema(), keys ) )
        return { false, "missing schema keys on " + tool };
      return { true, "" };
    }
    const auto catalogTool = sicnu::agent::tool_catalog::AgentToolCatalog::instance().findTool( tool );
    if ( !catalogTool )
      return { false, "catalog tool not found: " + tool };
    if ( !toolHasSchemaKeys( catalogTool->inputSchema, keys ) )
      return { false, "missing schema keys on " + tool };
    return { true, "" };
  }

  // --- capability ranking ---------------------------------------------------
  if ( kind == "capability_ranked" )
  {
    auto tool = SpatialToolRegistry::instance().find( "spatial:search_capabilities" );
    REQUIRE( tool.has_value() );
    Json::Value input( Json::objectValue );
    input["query"] = expect["query"].asString();
    input["limit"] = 15;
    const auto result = ( *tool )->execute( input );
    if ( !result.success )
      return { false, "search_capabilities failed: " + result.error };
    const Json::Value &candidates = result.output["candidates"];
    evidence["candidates"] = candidates;
    const std::string wanted = expect["rank_first_or_any"].asString();
    for ( const auto &candidate : candidates )
    {
      if ( candidate["candidate"].asString() == wanted )
        return { true, "" };
    }
    return { false, "expected capability not ranked in candidates: " + wanted };
  }

  // --- model selection --------------------------------------------------------
  if ( kind == "model_select" )
  {
    auto tool = SpatialToolRegistry::instance().find( "spatial:select_model" );
    REQUIRE( tool.has_value() );
    Json::Value input = task["payload"]["task_criteria"];
    const auto result = ( *tool )->execute( input );
    if ( !result.success )
      return { false, "select_model failed: " + result.error };
    evidence["candidate_count"] = result.output["total"];
    const Json::Value &candidates = result.output["candidates"];
    if ( !candidates.isArray() || candidates.empty() || result.output["total"].asInt() <= 0
         || result.output["total"].asInt() != static_cast<int>( candidates.size() ) )
      return { false, "select_model returned no consistent candidate list" };
    const Json::Value &top = candidates[0];
    if ( top["candidate"].asString().empty() || !top.get( "compatible", false ).asBool()
         || top["task"].asString().empty() || top["readiness"].asString().empty() )
      return { false, "select_model top candidate is empty or incompatible" };
    const std::string requestedTask = input.get( "task", "" ).asString();
    if ( requestedTask != "building extraction" && top["task"].asString() != requestedTask )
      return { false, "select_model top candidate task mismatch: " + top["task"].asString() };
    evidence["top_model"] = top["candidate"];
    if ( expect.isMember( "expected_model_id" )
         && top["candidate"].asString() != expect["expected_model_id"].asString() )
      return { false, "expected top model '" + expect["expected_model_id"].asString() +
                        "', got '" + top["candidate"].asString() + "'" };
    return { true, "" };
  }

  // --- workflow preflight -------------------------------------------------------
  if ( kind == "workflow_preflight" )
  {
    auto tool = SpatialToolRegistry::instance().find( "workflow:preflight" );
    REQUIRE( tool.has_value() );
    Json::Value input( Json::objectValue );
    Json::Value workflow = task["payload"]["workflow"];
    resolveWorkflowInputPaths( workflow );
    input["workflow"] = workflow;
    const auto result = ( *tool )->execute( input );
    if ( !result.success )
      return { false, "workflow:preflight failed: " + result.error };
    const std::string verdict = result.output["verdict"].asString();
    evidence["verdict"] = verdict;
    bool verdictOk = false;
    for ( const auto &allowed : expect["allowed_verdicts"] )
      verdictOk = verdictOk || allowed.asString() == verdict;
    if ( !verdictOk )
      return { false, "unexpected verdict: " + verdict };
    for ( const auto &code : expect.get( "expected_codes", Json::Value( Json::arrayValue ) ) )
    {
      bool found = false;
      for ( const auto &issue : result.output["issues"] )
        found = found || issue["code"].asString() == code.asString();
      if ( !found )
        return { false, "missing expected issue code: " + code.asString() };
    }
    return { true, "" };
  }

  // --- map preflight --------------------------------------------------------------
  if ( kind == "map_preflight" )
  {
    auto tool = SpatialToolRegistry::instance().find( "cartography:preflight" );
    REQUIRE( tool.has_value() );
    Json::Value input( Json::objectValue );
    input["mapspec"] = task["payload"]["mapspec"];
    const auto result = ( *tool )->execute( input );
    if ( !result.success )
      return { false, "cartography:preflight failed: " + result.error };
    const bool passed = result.output["passed"].asBool();
    evidence["quality_score"] = result.output["quality_score"];
    if ( expect.isMember( "passed" ) && passed != expect["passed"].asBool() )
      return { false, "passed mismatch" };
    if ( expect.isMember( "min_score" ) && result.output["quality_score"].asInt() < expect["min_score"].asInt() )
      return { false, "quality score below threshold" };
    for ( const auto &code : expect.get( "expected_codes", Json::Value( Json::arrayValue ) ) )
    {
      bool found = false;
      for ( const auto &issue : result.output["issues"] )
        found = found || issue["code"].asString() == code.asString();
      if ( !found )
        return { false, "missing expected issue code: " + code.asString() };
    }
    return { true, "" };
  }

  // --- template instantiation ---------------------------------------------------------
  if ( kind == "template_instantiate" )
  {
    auto tool = SpatialToolRegistry::instance().find( "cartography:instantiate_template" );
    REQUIRE( tool.has_value() );
    Json::Value input( Json::objectValue );
    input["template"] = expect["template"].asString();
    input["params"] = task["payload"]["params"];
    const auto result = ( *tool )->execute( input );
    if ( !result.success )
      return { false, "instantiate failed: " + result.error };
    // Draft must pass structural validation (warnings allowed).
    auto preflight = SpatialToolRegistry::instance().find( "cartography:preflight" );
    REQUIRE( preflight.has_value() );
    Json::Value preflightInput( Json::objectValue );
    preflightInput["mapspec"] = result.output;
    const auto quality = ( *preflight )->execute( preflightInput );
    if ( !quality.success )
      return { false, "preflight failed on draft" };
    if ( !quality.output["passed"].asBool() )
    {
      std::string issueCodes;
      for ( const auto &issue : quality.output["issues"] )
        issueCodes += issue["code"].asString() + "/" +
                      issue.get( "item_id", "-" ).asString() + "/" +
                      issue.get( "message", "" ).asString() + " ";
      issueCodes += "| errors=" + std::to_string( quality.output["error_count"].asInt() ) +
                    " warnings=" + std::to_string( quality.output["warning_count"].asInt() ) +
                    " passed=" + ( quality.output["passed"].asBool() ? "true" : "false" );
      return { false, "template draft not passing: " + issueCodes };
    }
    if ( quality.output["quality_score"].asInt() < 60 )
      return { false, "template draft quality below 60" };
    return { true, "" };
  }

  // --- repair convergence ---------------------------------------------------------------
  if ( kind == "map_repair" )
  {
    auto tool = SpatialToolRegistry::instance().find( "cartography:repair" );
    REQUIRE( tool.has_value() );
    Json::Value input( Json::objectValue );
    input["mapspec"] = task["payload"]["mapspec"];
    input["max_iterations"] = 4;
    const auto result = ( *tool )->execute( input );
    if ( !result.success )
      return { false, "cartography:repair failed: " + result.error };
    std::string issueCodes;
    for ( const auto &issue : result.output["quality"]["issues"] )
      issueCodes += issue["code"].asString() + " ";
    const int repairs = result.output["repairs_applied"].asInt();
    evidence["repairs_applied"] = repairs;
    const int minRepairs = expect.isMember( "min_repairs" ) ? expect["min_repairs"].asInt() : 1;
    if ( repairs < minRepairs )
      return { false, "expected at least " + std::to_string( minRepairs ) + " repairs, got " +
                        std::to_string( repairs ) + "; issues: " + issueCodes };
    if ( !result.output["quality"]["passed"].asBool() )
      return { false, "repaired map still has blocking issues" };
    return { true, "" };
  }

  // --- bounded context -----------------------------------------------------------------------
  if ( kind == "bounded_search" )
  {
    auto &catalog = sicnu::agent::tool_catalog::AgentToolCatalog::instance();
    const auto tools = catalog.searchTools( expect["query"].asString() );
    const Json::Value exported = catalog.exportMcpTools( tools );
    const size_t size = sicnu::agent::contracts::serializedSize( exported );
    evidence["bytes"] = static_cast<Json::UInt64>( size );
    const size_t cap = static_cast<size_t>( expect["max_bytes"].asLargestUInt() );
    if ( size > cap )
      return { false, "search response " + std::to_string( size ) + " bytes exceeds cap" };
    if ( tools.empty() )
      return { false, "expected non-empty search results" };
    return { true, "" };
  }

  return { false, "unknown grader kind: " + kind };
}

} // namespace

TEST_CASE( "Spatial Scientist Benchmark suite", "[benchmark][spatial_scientist]" )
{
  auto &catalog = sicnu::agent::tool_catalog::AgentToolCatalog::instance();
  catalog.initializeDefaults();
  SpatialToolRegistry::instance().registerBuiltinTools();

  // Isolate ranking from whichever production weights a developer machine
  // happens to have downloaded; the controlled fixture above is the oracle.
  QTemporaryDir fixtureDir;
  REQUIRE( fixtureDir.isValid() );
  const std::filesystem::path fixtureRoot = fixtureDir.path().toStdString();
  const std::filesystem::path emptyScanDir = fixtureRoot / "empty-models";
  std::filesystem::create_directory( emptyScanDir );
  auto &modelCatalog = sicnu::operators::ModelCatalog::instance();
  modelCatalog.setDirectory( emptyScanDir.string() );
  modelCatalog.reload();
  std::string registryError;
  INFO( "benchmark model registry error: " << registryError );
  REQUIRE( installBenchmarkModelRegistry( fixtureRoot, &registryError ) );

  const Json::Value doc = loadTasks();
  REQUIRE( doc.isObject() );
  REQUIRE( doc["tasks"].isArray() );
  const Json::Value &tasks = doc["tasks"];
  REQUIRE( tasks.size() >= 100 );

  std::map<std::string, std::pair<int, int>> perCategory; // category -> {passed, total}
  std::vector<std::string> failures;

  for ( const auto &task : tasks )
  {
    const std::string category = task["category"].asString();
    const std::string id = task["id"].asString();
    Json::Value evidence;
    const GraderResult result = runTask( task, evidence );
    auto &score = perCategory[category];
    score.second += 1;
    if ( result.ok )
    {
      score.first += 1;
    }
    else
    {
      failures.push_back( id + " [" + category + "]: " + result.reason );
      WARN( "benchmark failure " << id << " [" << category << "]: " << result.reason );
    }
  }

  // Every task must pass for the suite to be green; the per-category summary
  // keeps failures attributable.
  for ( const auto &[ category, score ] : perCategory )
  {
    INFO( "category " << category << ": " << score.first << "/" << score.second );
    CHECK( score.first == score.second );
  }
  INFO( "total tasks: " << tasks.size() << ", failures: " << failures.size() );
  CHECK( failures.empty() );
}
