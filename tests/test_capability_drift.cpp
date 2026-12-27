// tests/test_capability_drift.cpp
//
// Harness 7.0 capability-knowledge drift guard (mission Area A).
//
// The knowledge entries in data/agent/capabilities/*.json are a *derivation
// target*, not a second schema source. These tests pin the layer to the live
// code so the two cannot silently diverge:
//   1. the directory loads clean (no skipped/invalid entries),
//   2. every entry id resolves in the live operator registry,
//   3. every declared intent is in the closed plan vocabulary,
//   4. declared modality agrees with operator-declared x-rs-contract facts,
//   5. every intent in the closed vocabulary is served by >= 1 entry
//      (coverage floor — a new intent without knowledge is a drift),
//   6. variant resolution is deterministic and pinned for the flagship
//      spectral_index operator.

#include <catch2/catch_approx.hpp>
#include "operators/framework/rs_operator.h"  // complete type: this TU creates/destroys RSOperator instances (arch-debt-layer2 fwd-decl in plugin_interface.h)
#include <catch2/catch_test_macros.hpp>

#include "agent/data_platform_tools.h"
#include "agent/harness/agent_plan.h"
#include "agent/harness/capability_graph.h"
#include "agent/harness/capability_knowledge.h"
#include "agent/harness/harness_error.h"
#include "agent/harness/harness_verification.h"
#include "agent/harness/intent_vocabulary.h"
#include "agent/harness/plan_tools.h"
#include "agent/spatial_tools/spatial_tool.h"
#include "agent/harness/recipe_catalog.h"
#include "agent/harness/scientific_preflight.h"
#include "agent/contracts/spatial_contracts.h"

#include "workflow/workflow_run.h"

#include <operators/framework/rs_operator.h>
#include <operators/framework/rs_operator_registry.h>

#include <fstream>

#include <gdal_priv.h>
#include <ogr_spatialref.h>

#include <QDir>
#include <QTemporaryDir>

#include <set>
#include <string>
#include <vector>

using sicnu::agent::harness::CapabilityKnowledge;
using sicnu::operators::RSOperatorRegistry;

namespace {

/// Pinned mirror of the closed intent vocabulary (intent_vocabulary.h). The
/// coverage loops below iterate the LIVE vocabulary — a newly added intent
/// without capability knowledge fails this suite immediately — while the
/// mirror equality pin guards the opposite drift direction (an intent
/// silently dropped or re-spelled in the production list).
const std::vector<std::string> kAllIntents = {
  "ndvi", "change", "sar_change", "classify", "phenology",
  "evi", "savi", "ndre", "ndwi", "mndwi", "ndsi", "nbr", "dnbr", "ndbi", "bsi",
  "water", "flood", "sar_water", "sar_flood", "sar", "ship",
  "temporal", "terrain", "accuracy", "qa", "preprocess", "inference",
  "zonal",
};

/// The live closed intent vocabulary as a vector of strings.
std::vector<std::string> liveIntentVocabulary()
{
  std::vector<std::string> out;
  for ( const char *intent : sicnu::agent::harness::kIntentVocabulary )
    out.emplace_back( intent );
  return out;
}

} // namespace

TEST_CASE( "capability knowledge loads clean", "[harness][capability][drift]" )
{
  CapabilityKnowledge &knowledge = CapabilityKnowledge::instance();
  knowledge.setDirectory( std::string( CMAKE_SOURCE_DIR ) + "/data/agent/capabilities" );
  const int loaded = knowledge.reload();
  INFO( "problems: " << [&] {
    std::string joined;
    for ( const std::string &problem : knowledge.loadProblems() )
      joined += problem + "; ";
    return joined;
  }() );
  REQUIRE( knowledge.loadProblems().empty() );
  REQUIRE( loaded > 0 );
}

TEST_CASE( "capability entry ids resolve in the operator registry",
           "[harness][capability][drift]" )
{
  CapabilityKnowledge &knowledge = CapabilityKnowledge::instance();
  knowledge.setDirectory( std::string( CMAKE_SOURCE_DIR ) + "/data/agent/capabilities" );
  knowledge.reload();

  std::vector<std::string> unresolved;
  // Harness 8.0: only operator-surface entries answer in RSOperatorRegistry;
  // tool-surface entries have their own authoritative registries (below).
  for ( const std::string &id : knowledge.entryIdsForSurface( "operator" ) )
  {
    if ( !RSOperatorRegistry::instance().create( id ) )
      unresolved.push_back( id );
  }
  INFO( "unresolved ids: " << [&] {
    std::string joined;
    for ( const std::string &id : unresolved )
      joined += id + "; ";
    return joined;
  }() );
  REQUIRE( unresolved.empty() );
}

// ---------------------------------------------------------------------------
// Harness 8.0: platform tool-surface knowledge resolves against the live
// tool registries (Area A completion).
// ---------------------------------------------------------------------------

namespace {

/// Closed tool-surface floor: the goal families whose tool ids must carry
/// capability knowledge. Viewport/UI interaction tools (view:, canvas:,
/// layer:, roi:, data:, raster:) are out of scope by contract — they are not
/// scientific capabilities.
const std::vector<std::string> kSpatialToolPrefixes = {
  "cartography:", "workflow:", "style:", "template:", "solution:",
};
const std::vector<std::string> kDataPlatformPrefixes = {
  "dataset:", "experiment:", "reproducibility:", "benchmark:",
};
const std::set<std::string> kModelToolIds = { "spatial:list_models", "spatial:select_model" };

bool hasAnyPrefix( const std::string &id, const std::vector<std::string> &prefixes )
{
  for ( const std::string &prefix : prefixes )
    if ( id.rfind( prefix, 0 ) == 0 )
      return true;
  return false;
}

std::set<std::string> knowledgeIdSet( CapabilityKnowledge &knowledge )
{
  std::set<std::string> ids;
  for ( const std::string &id : knowledge.entryIds() )
    ids.insert( id );
  return ids;
}

} // namespace

TEST_CASE( "tool-surface knowledge entries resolve in the live tool registries",
           "[harness][capability][drift]" )
{
  using sicnu::agent::spatial_tools::SpatialToolRegistry;
  CapabilityKnowledge &knowledge = CapabilityKnowledge::instance();
  knowledge.setDirectory( std::string( CMAKE_SOURCE_DIR ) + "/data/agent/capabilities" );
  knowledge.reload();
  SpatialToolRegistry::instance().registerBuiltinTools();

  std::vector<std::string> unresolved;
  for ( const std::string &id : knowledge.entryIdsForSurface( "spatial_tool" ) )
    if ( !SpatialToolRegistry::instance().find( id ).has_value() )
      unresolved.push_back( id );
  for ( const std::string &id : knowledge.entryIdsForSurface( "data_platform_tool" ) )
  {
    bool found = false;
    for ( const auto &def : sicnu::agent::dataPlatformToolDefs() )
      found = found || id == def.name;
    if ( !found )
      unresolved.push_back( id );
  }
  INFO( "unresolved tool ids: " << [&] {
    std::string joined;
    for ( const std::string &id : unresolved )
      joined += id + "; ";
    return joined;
  }() );
  REQUIRE( unresolved.empty() );
}

TEST_CASE( "every registered spatial tool in the platform families carries knowledge",
           "[harness][capability][drift]" )
{
  using sicnu::agent::spatial_tools::SpatialToolRegistry;
  CapabilityKnowledge &knowledge = CapabilityKnowledge::instance();
  knowledge.setDirectory( std::string( CMAKE_SOURCE_DIR ) + "/data/agent/capabilities" );
  knowledge.reload();
  SpatialToolRegistry::instance().registerBuiltinTools();

  const std::set<std::string> known = knowledgeIdSet( knowledge );

  std::vector<std::string> uncovered;
  for ( const auto &tool : SpatialToolRegistry::instance().tools() )
  {
    const std::string toolId = tool->name();
    if ( hasAnyPrefix( toolId, kSpatialToolPrefixes ) && !known.count( toolId ) )
      uncovered.push_back( toolId );
  }
  for ( const auto &def : sicnu::agent::dataPlatformToolDefs() )
  {
    const std::string name = def.name;
    if ( hasAnyPrefix( name, kDataPlatformPrefixes ) && !known.count( name ) )
      uncovered.push_back( name );
  }
  for ( const std::string &modelTool : kModelToolIds )
    if ( !known.count( modelTool ) )
      uncovered.push_back( modelTool );

  INFO( "uncovered tools: " << [&] {
    std::string joined;
    for ( const std::string &id : uncovered )
      joined += id + "; ";
    return joined;
  }() );
  REQUIRE( uncovered.empty() );
}

TEST_CASE( "every registered operator carries capability knowledge "
           "(Harness 8.0 full-registry coverage floor)",
           "[harness][capability][drift]" )
{
  CapabilityKnowledge &knowledge = CapabilityKnowledge::instance();
  knowledge.setDirectory( std::string( CMAKE_SOURCE_DIR ) + "/data/agent/capabilities" );
  knowledge.reload();

  const std::set<std::string> known = knowledgeIdSet( knowledge );
  std::vector<std::string> uncovered;
  for ( const std::string &operatorId : RSOperatorRegistry::instance().operatorNames() )
    if ( !known.count( operatorId ) )
      uncovered.push_back( operatorId );

  INFO( "uncovered operators: " << [&] {
    std::string joined;
    for ( const std::string &id : uncovered )
      joined += id + "; ";
    return joined;
  }() );
  REQUIRE( uncovered.empty() );
}

TEST_CASE( "capability intents are in the closed plan vocabulary",
           "[harness][capability][drift]" )
{
  CapabilityKnowledge &knowledge = CapabilityKnowledge::instance();
  knowledge.setDirectory( std::string( CMAKE_SOURCE_DIR ) + "/data/agent/capabilities" );
  knowledge.reload();

  for ( const std::string &id : knowledge.entryIds() )
  {
    const Json::Value entry = knowledge.entryForOperator( id );
    for ( const Json::Value &intent : entry.get( "intents", Json::Value( Json::arrayValue ) ) )
    {
      INFO( "entry " << id << " declares intent " << intent.asString() );
      REQUIRE( sicnu::agent::harness::isKnownIntent( intent.asString() ) );
    }
  }
}

TEST_CASE( "capability modality agrees with operator x-rs-contract facts",
           "[harness][capability][drift]" )
{
  CapabilityKnowledge &knowledge = CapabilityKnowledge::instance();
  knowledge.setDirectory( std::string( CMAKE_SOURCE_DIR ) + "/data/agent/capabilities" );
  knowledge.reload();

  // Operators that declare metadata()["x-rs-contract"]["modality"] are the
  // authoritative source for that fact (they own their physics); the
  // knowledge layer must not contradict them.
  static const std::set<std::string> kKnowledgeModalities = {
    "optical", "sar", "thermal", "dem", "vector", "tabular", "multimodal",
  };
  for ( const std::string &id : knowledge.entryIds() )
  {
    const std::unique_ptr<sicnu::operators::RSOperator> op =
      RSOperatorRegistry::instance().create( id );
    if ( !op )
      continue;
    const Json::Value contract = op->metadata().get( "x-rs-contract", Json::Value() );
    if ( !contract.isObject() || !contract.isMember( "modality" ) )
      continue;
    const std::string declared = contract["modality"].asString();
    const Json::Value entry = knowledge.entryForOperator( id );
    bool agrees = false;
    for ( const Json::Value &modality : entry.get( "modality", Json::Value( Json::arrayValue ) ) )
    {
      if ( modality.isString() && modality.asString() == declared )
        agrees = true;
    }
    // Harness 8.0: operators may declare a GENERIC contract modality that is
    // outside the knowledge vocabulary (rs:align / rs:resample say "raster").
    // That is a generalization, not a contradiction — for those, require the
    // entry to declare a concrete modality set instead of exact agreement.
    if ( !kKnowledgeModalities.count( declared ) )
    {
      INFO( "entry " << id << " must declare concrete modalities for generic contract '"
                     << declared << "'" );
      const Json::Value &modalityList = entry.get( "modality", Json::Value() );
      REQUIRE( modalityList.isArray() );
      REQUIRE( modalityList.size() > 0 );
      continue;
    }
    INFO( "entry " << id << " modality list disagrees with operator contract modality "
                   << declared );
    REQUIRE( agrees );
  }
}

TEST_CASE( "every plan intent is served by at least one capability entry",
           "[harness][capability][drift]" )
{
  CapabilityKnowledge &knowledge = CapabilityKnowledge::instance();
  knowledge.setDirectory( std::string( CMAKE_SOURCE_DIR ) + "/data/agent/capabilities" );
  knowledge.reload();

  // The coverage floor iterates the LIVE vocabulary: adding an intent to
  // intent_vocabulary.h without serving capability knowledge turns this
  // suite red the same day, with no hand-copied list update needed.
  const std::vector<std::string> liveVocabulary = liveIntentVocabulary();

  // Drift guard in the opposite direction: the pinned mirror must neither
  // lose nor gain entries against the production vocabulary (set equality —
  // order is pinned separately by the mirrors that reference it).
  {
    const std::set<std::string> pinned( kAllIntents.begin(), kAllIntents.end() );
    const std::set<std::string> live( liveVocabulary.begin(), liveVocabulary.end() );
    INFO( "pinned-minus-live: " << [&] {
      std::string joined;
      for ( const std::string &intent : pinned )
        if ( !live.count( intent ) )
          joined += intent + "; ";
      return joined;
    }() );
    INFO( "live-minus-pinned: " << [&] {
      std::string joined;
      for ( const std::string &intent : live )
        if ( !pinned.count( intent ) )
          joined += intent + "; ";
      return joined;
    }() );
    REQUIRE( pinned == live );
  }

  std::vector<std::string> unserved;
  for ( const std::string &intent : liveVocabulary )
  {
    if ( knowledge.operatorsForIntent( intent ).empty() )
      unserved.push_back( intent );
  }
  INFO( "unserved intents: " << [&] {
    std::string joined;
    for ( const std::string &intent : unserved )
      joined += intent + "; ";
    return joined;
  }() );
  REQUIRE( unserved.empty() );
}

TEST_CASE( "spectral_index variant resolution is deterministic and pinned",
           "[harness][capability][drift]" )
{
  CapabilityKnowledge &knowledge = CapabilityKnowledge::instance();
  knowledge.setDirectory( std::string( CMAKE_SOURCE_DIR ) + "/data/agent/capabilities" );
  knowledge.reload();

  // Pinned NDVI facts (the flagship index).
  Json::Value params;
  params["index"] = "NDVI";
  const Json::Value ndvi = knowledge.entryForOperator( "rs:spectral_index", params );
  REQUIRE( ndvi.get( "band_roles", Json::Value() ).get( "red", 0 ).asInt() == 1 );
  REQUIRE( ndvi.get( "band_roles", Json::Value() ).get( "nir", 0 ).asInt() == 1 );
  bool servesNdvi = false;
  for ( const Json::Value &intent : ndvi.get( "intents", Json::Value( Json::arrayValue ) ) )
    servesNdvi |= intent.asString() == "ndvi";
  REQUIRE( servesNdvi );

  // MNDWI swaps NIR for SWIR — the variant must not leak NDVI roles.
  params["index"] = "MNDWI";
  const Json::Value mndwi = knowledge.entryForOperator( "rs:spectral_index", params );
  REQUIRE( mndwi.get( "band_roles", Json::Value() ).get( "green", 0 ).asInt() == 1 );
  REQUIRE( mndwi.get( "band_roles", Json::Value() ).get( "swir", 0 ).asInt() == 1 );
  REQUIRE( mndwi.get( "band_roles", Json::Value() ).get( "nir", 0 ).asInt() == 0 );

  // Family defaults flow through extends: the merged NDVI entry inherits the
  // spectral_index family verification contract.
  const Json::Value checks = ndvi.get( "verification", Json::Value() ).get(
    "checks", Json::Value( Json::arrayValue ) );
  REQUIRE( checks.size() >= 4 );
  REQUIRE( !ndvi.get( "verification", Json::Value() ).isMember( "expected_kind" ) );

  // Atomic pinned entries agree with their variants (rs:ndvi vs the
  // spectral_index NDVI variant).
  const Json::Value atomicNdvi = knowledge.entryForOperator( "rs:ndvi" );
  REQUIRE( atomicNdvi.get( "band_roles", Json::Value() ).get( "red", 0 ).asInt() == 1 );
  REQUIRE( atomicNdvi.get( "band_roles", Json::Value() ).get( "nir", 0 ).asInt() == 1 );

  // Unknown operator ids answer null — never a guessed entry.
  REQUIRE( knowledge.entryForOperator( "rs:definitely_not_registered" ).isNull() );

  // SAR family requirements surface through the SAR entries.
  const Json::Value sarChange = knowledge.entryForOperator( "rs:sar_change" );
  REQUIRE( sarChange.get( "temporal", Json::Value() ).get( "min_scenes", 0 ).asInt() == 2 );
  const Json::Value sar = knowledge.familyDefault( "sar" );
  REQUIRE( sar.get( "modality", Json::Value( Json::arrayValue ) )[0].asString() == "sar" );
}

TEST_CASE( "validateEntry rejects malformed entries", "[harness][capability][drift]" )
{
  Json::Value entry;
  entry["id"] = "rs:nonexistent";
  entry["family"] = "spectral_index";
  entry["bogus_key"] = true;
  entry["band_roles"]["ultraviolet"] = 1;
  entry["intents"].append( "not_an_intent" );
  const std::vector<std::string> problems = CapabilityKnowledge::validateEntry( entry );
  REQUIRE( problems.size() >= 3 );

  Json::Value valid;
  valid["id"] = "rs:ndvi";
  valid["family"] = "spectral_index";
  valid["intents"].append( "ndvi" );
  valid["band_roles"]["red"] = 1;
  valid["band_roles"]["nir"] = 1;
  REQUIRE( CapabilityKnowledge::validateEntry( valid ).empty() );

  Json::Value retired = valid;
  retired["verification"]["expected_kind"] = "raster";
  const std::vector<std::string> retiredProblems = CapabilityKnowledge::validateEntry( retired );
  REQUIRE( std::any_of( retiredProblems.begin(), retiredProblems.end(),
                        []( const std::string &problem ) {
                          return problem.find( "verification.expected_kind" ) != std::string::npos;
                        } ) );
}

// ---------------------------------------------------------------------------
// Intent → capability graph (Harness 7.0 Area B)
// ---------------------------------------------------------------------------

TEST_CASE( "goal intent classification is deterministic and typed",
           "[harness][capability][graph]" )
{
  using sicnu::agent::harness::IntentResolution;
  using sicnu::agent::harness::resolveGoalIntent;

  // Clear evidence resolves.
  const IntentResolution ndvi = resolveGoalIntent( "Compute the NDVI of the active scene" );
  REQUIRE( ndvi.status == "resolved" );
  REQUIRE( ndvi.intent == "ndvi" );

  // SAR + flood compounds into sar_flood rather than tying with flood.
  const IntentResolution sarFlood = resolveGoalIntent( "SAR 洪水范围制图" );
  REQUIRE( sarFlood.status == "resolved" );
  REQUIRE( sarFlood.intent == "sar_flood" );

  // Equal evidence for two intents is typed ambiguity with candidates —
  // never a guess.
  const IntentResolution tied = resolveGoalIntent( "water change" );
  REQUIRE( tied.status == "ambiguous" );
  REQUIRE( tied.intent.empty() );
  REQUIRE( tied.candidates.size() >= 2 );
  REQUIRE( !tied.ambiguityError()["details"].isNull() );

  // No evidence at all is typed unresolved.
  const IntentResolution nothing = resolveGoalIntent( "hello world" );
  REQUIRE( nothing.status == "unresolved" );
  REQUIRE( nothing.intent.empty() );

  // Determinism: identical input, identical output.
  const IntentResolution again = resolveGoalIntent( "water change" );
  REQUIRE( again.status == tied.status );
  REQUIRE( again.candidates.size() == tied.candidates.size() );
}

TEST_CASE( "feasibility uses dataset facts, not guesses",
           "[harness][capability][graph]" )
{
  using sicnu::agent::harness::CapabilityKnowledge;
  using sicnu::agent::harness::capabilityCandidates;
  using sicnu::agent::harness::evaluateFeasibility;

  CapabilityKnowledge &knowledge = CapabilityKnowledge::instance();
  knowledge.setDirectory( std::string( CMAKE_SOURCE_DIR ) + "/data/agent/capabilities" );
  knowledge.reload();

  Json::Value optical;  // 4-band optical scene with roles
  optical["modality"] = "optical";
  optical["band_count"] = 4;
  optical["bands"][0]["role"] = "blue";
  optical["bands"][1]["role"] = "green";
  optical["bands"][2]["role"] = "red";
  optical["bands"][3]["role"] = "nir";
  optical["radiometric_state"] = "surface_reflectance";

  const Json::Value ndviEntry = knowledge.entryForOperator( "rs:ndvi" );
  const Json::Value feasible = evaluateFeasibility( ndviEntry, optical );
  REQUIRE( feasible["feasible"].asBool() );

  // SWIR demand against the same 4-band scene blocks with a typed code.
  const Json::Value ndwiEntry = knowledge.entryForOperator( "rs:mndwi" );
  const Json::Value blocked = evaluateFeasibility( ndwiEntry, optical );
  REQUIRE( !blocked["feasible"].asBool() );
  REQUIRE( blocked["why_not"][0]["code"].asString() == "BAND_ROLE_UNRESOLVED" );

  // A SAR dataset is modality-infeasible for an optical-only capability.
  Json::Value sar;
  sar["modality"] = "sar";
  sar["band_count"] = 1;
  sar["bands"][0]["role"] = "vv";
  sar["radiometric_state"] = "gamma0";
  const Json::Value modalityBlocked = evaluateFeasibility( ndviEntry, sar );
  REQUIRE( !modalityBlocked["feasible"].asBool() );
  REQUIRE( modalityBlocked["why_not"][0]["code"].asString() == "MODALITY_MISMATCH" );

  // No facts at all degrades to a warning, not a fake pass.
  const Json::Value blind = evaluateFeasibility( ndviEntry, Json::Value() );
  REQUIRE( blind["feasible"].asBool() );
  REQUIRE( blind["score"].asDouble() < 1.0 );

  // AG-04-F09: modality present-but-"unknown" is unverifiable compatibility —
  // it must warn (and score below 1.0), not silently pass ABOVE the
  // absent-understanding case.
  Json::Value unknownModality;
  unknownModality["modality"] = "unknown";
  unknownModality["band_count"] = 4;
  unknownModality["bands"][0]["role"] = "blue";
  unknownModality["bands"][1]["role"] = "green";
  unknownModality["bands"][2]["role"] = "red";
  unknownModality["bands"][3]["role"] = "nir";
  unknownModality["radiometric_state"] = "surface_reflectance";
  const Json::Value unverifiable = evaluateFeasibility( ndviEntry, unknownModality );
  REQUIRE( unverifiable["feasible"].asBool() );
  REQUIRE( unverifiable["score"].asDouble() < 1.0 );
  bool modalityWarning = false;
  for ( const Json::Value &entry : unverifiable["why_not"] )
  {
    if ( entry["code"].asString() == "MODALITY_MISMATCH" )
      modalityWarning = true;
  }
  REQUIRE( modalityWarning );

  // Ranked candidates: NDVI intent over the optical scene lists capabilities
  // and puts feasible ones first.
  const Json::Value candidates = capabilityCandidates( "ndvi", optical );
  REQUIRE( candidates["total"].asInt() >= 1 );
  REQUIRE( candidates["candidates"][0]["feasible"].asBool() );

  // Unknown intents are rejected with a typed error, not an empty guess.
  const Json::Value unknown = capabilityCandidates( "teleportation", optical );
  REQUIRE( unknown["error"]["code"].asString() == "INVALID_PARAMETER" );
}

TEST_CASE( "intent requirements agree with the capability knowledge layer",
           "[harness][capability][drift]" )
{
  using sicnu::agent::harness::intentRequirements;
  using sicnu::agent::harness::isKnownIntent;

  CapabilityKnowledge &knowledge = CapabilityKnowledge::instance();
  knowledge.setDirectory( std::string( CMAKE_SOURCE_DIR ) + "/data/agent/capabilities" );
  knowledge.reload();

  // The machine-readable preflight table must exist for every intent and its
  // band demands must be satisfiable by the knowledge entries serving that
  // intent. Index intents (ndvi..bsi) pin the requirements exactly — their
  // physics is the formula; science intents only demand coverage.
  static const std::set<std::string> kIndexIntents = {
    "ndvi", "evi", "savi", "ndre", "ndwi", "mndwi", "ndsi", "nbr", "dnbr", "ndbi", "bsi",
  };

  for ( const std::string &intent : liveIntentVocabulary() )
  {
    INFO( "intent: " << intent );
    REQUIRE( isKnownIntent( intent ) );
    const Json::Value requirements = intentRequirements( intent );
    REQUIRE( requirements.isObject() );
    REQUIRE( requirements["intent"].asString() == intent );

    const Json::Value &requiredBands = requirements["band_roles"];
    const std::vector<std::string> serving =
      knowledge.operatorsForIntent( intent );
    REQUIRE_FALSE( serving.empty() );

    bool bandsCovered = requiredBands.empty();
    bool bandsExact = requiredBands.empty();
    bool scenesCovered = !requirements.isMember( "min_scenes" );
    for ( const std::string &operatorId : serving )
    {
      // Band-role candidate sets: the merged entry plus every variant's
      // roles (parameter-conditional capabilities serve intents via their
      // variants, e.g. spectral_index + index=BSI).
      std::vector<Json::Value> roleSets;
      const Json::Value merged = knowledge.entryForOperator( operatorId );
      if ( merged.get( "band_roles", Json::Value() ).isObject() )
        roleSets.push_back( merged["band_roles"] );
      for ( const Json::Value &variant :
            knowledge.rawEntry( operatorId ).get( "variants", Json::Value( Json::arrayValue ) ) )
        if ( variant.get( "band_roles", Json::Value() ).isObject() )
          roleSets.push_back( variant["band_roles"] );

      for ( const Json::Value &entryBands : roleSets )
      {
        bool superset = true;
        for ( const std::string &role : requiredBands.getMemberNames() )
          if ( !entryBands.isMember( role ) || entryBands[role].asInt() <
                                                  requiredBands[role].asInt() )
            superset = false;
        if ( superset )
          bandsCovered = true;
        bool same = superset;
        if ( same )
        {
          for ( const std::string &role : entryBands.getMemberNames() )
            if ( !requiredBands.isMember( role ) ||
                 requiredBands[role].asInt() > entryBands[role].asInt() )
              same = false;
        }
        if ( same )
          bandsExact = true;
      }
      const int entryMinScenes =
        merged.get( "temporal", Json::Value() ).get( "min_scenes", 0 ).asInt();
      if ( requirements.isMember( "min_scenes" ) &&
           entryMinScenes == requirements["min_scenes"].asInt() )
        scenesCovered = true;
    }

    if ( kIndexIntents.count( intent ) )
    {
      INFO( "index intent " << intent << " needs an entry whose band_roles match exactly" );
      REQUIRE( bandsExact );
    }
    else
    {
      INFO( "science intent " << intent << " needs an entry covering the preflight bands" );
      REQUIRE( bandsCovered );
    }
    if ( requirements.isMember( "min_scenes" ) )
    {
      INFO( "intent " << intent << " needs an entry declaring the same min_scenes" );
      REQUIRE( scenesCovered );
    }
    // The pair helper and the table must agree (single-source pin).
    REQUIRE( sicnu::agent::harness::intentRequiresPair( intent ) ==
             requirements["requires_pair"].asBool() );
  }

  // Unknown intents have no requirements document at all.
  REQUIRE( intentRequirements( "warp_speed" ).isNull() );
}

// ---------------------------------------------------------------------------
// Adversarial-review regression pins
// ---------------------------------------------------------------------------

TEST_CASE( "knowledge-driven uncertainty expectation stays warning-class",
           "[harness][capability][regression]" )
{
  CapabilityKnowledge &knowledge = CapabilityKnowledge::instance();
  knowledge.setDirectory( std::string( CMAKE_SOURCE_DIR ) + "/data/agent/capabilities" );
  knowledge.reload(); // loaded BEFORE derivation — order must not matter

  // The plan feeds harness:run_status's document builder below, whose
  // file-local deriveExpectations performs the knowledge -> expectations
  // derivation this regression pin exists to cover.
  Json::Value plan;
  plan["intent"] = "change";
  // Harness 8.0: plans must carry steps to be readable (the 7.0 form of this
  // regression pin built an intent-only document, which readAgentPlan has
  // always rejected — the pin was red on master).
  Json::Value changeSteps( Json::arrayValue );
  Json::Value changeStep( Json::objectValue );
  changeStep["id"] = "diff";
  changeStep["operator_id"] = "rs:change_difference";
  changeSteps.append( changeStep );
  plan["steps"] = changeSteps;
  sicnu::agent::harness::AgentPlan parsed;
  sicnu::agent::harness::HarnessError error;
  REQUIRE( sicnu::agent::harness::readAgentPlan( plan, parsed, error ) );

  // Premise check (not the wiring under test): the knowledge layer must
  // actually declare the uncertainty check for change-serving operators,
  // so a red below means "the derivation wiring broke", not "the knowledge
  // entry lost its declaration".
  bool wantsUncertainty = false;
  for ( const std::string &operatorId :
        CapabilityKnowledge::instance().operatorsForIntent( "change" ) )
  {
    for ( const Json::Value &check :
          knowledge.entryForOperator( operatorId ).get( "verification", Json::Value() ).get(
            "checks", Json::Value( Json::arrayValue ) ) )
      if ( check.isString() && check.asString() == "uncertainty" )
        wantsUncertainty = true;
  }
  REQUIRE( wantsUncertainty ); // the family contract declares it

  // A sidecar-less raster must NOT fail the run: uncertainty presence is a
  // warning-class advisory — it degrades the verdict to PASS_WITH_WARNINGS,
  // never FAIL and never a silent pass. Harness 8.0: the fixture is now a
  // REAL raster (the 7.0 pin wrote a text file, so "opens" failed with an
  // error before the advisory checks were even reached — the pin was red on
  // master and tested nothing about sidecar severity).
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const std::string out = ( QDir( dir.path() ).filePath( QStringLiteral( "change_out.tif" ) ) ).toStdString();
  {
    GDALAllRegister();
    GDALDriver *driver = GetGDALDriverManager()->GetDriverByName( "GTiff" );
    REQUIRE( driver != nullptr );
    GDALDataset *ds = driver->Create( out.c_str(), 4, 4, 1, GDT_Float32, nullptr );
    REQUIRE( ds != nullptr );
    double geoTransform[6] = { 500000.0, 30.0, 0.0, 5000000.0, 0.0, -30.0 };
    ds->SetGeoTransform( geoTransform );
    OGRSpatialReference srs;
    srs.importFromEPSG( 32650 );
    char *wkt = nullptr;
    srs.exportToWkt( &wkt );
    ds->SetProjection( wkt );
    CPLFree( wkt );
    float row[4] = { 0.1f, 0.2f, 0.3f, 0.4f };
    for ( int y = 0; y < 4; ++y )
      ds->GetRasterBand( 1 )->RasterIO( GF_Write, 0, y, 4, 1, row, 4, 1, GDT_Float32, 0, 0 );
    GDALClose( ds );
  }
  // Exercise the REAL run-path wiring instead of a hand-built expectation:
  // harness:run_status's document builder derives expectations through
  // plan_tools::deriveExpectations — knowledge checks -> requireUncertainty ->
  // verifyArtifact — so a regression in that derivation turns this test red
  // even though the test itself never touches VerificationExpectations.
  auto run = std::make_shared<sicnu::workflow::WorkflowRun>();
  REQUIRE( run->setRunId( "run-cap-drift-uncertainty" ) );
  sicnu::workflow::StepPlan step;
  step.stepId = "diff";
  step.operatorId = "rs:change_difference";
  step.status = "Completed";
  step.outputLayerPath = out;
  run->setStepPlans( { step } );
  run->forceSetState( sicnu::workflow::WorkflowRunState::Completed );

  // persistEvidence=false: strictly read-only observation; no sidecars are
  // written, so the uncertainty check faces a genuinely sidecar-less raster.
  const Json::Value doc =
    sicnu::agent::harness::runResultDocument( run, &parsed, false );
  INFO( "run document: " << doc.toStyledString() );

  // Link 1 (knowledge -> expectations): the derivation must have translated
  // the family contract's "uncertainty" check into a hard expectation, and
  // the run document echoes the derived expectations verbatim.
  REQUIRE( doc["verification"]["expectations"]["require_uncertainty"].asBool() );

  // Link 2 (expectations -> verdict): the missing sidecar degrades the run
  // to PASS_WITH_WARNINGS — never FAIL and never a silent pass.
  REQUIRE( doc["verification"]["verdict"].asString() == "PASS_WITH_WARNINGS" );
  REQUIRE( doc["status"].asString() == "completed" );

  // Non-vacuous: the warning-class uncertainty check itself must be present
  // on the artifact, failed, and never error-class.
  bool foundUncertaintyCheck = false;
  for ( const Json::Value &artifact : doc["verification"]["artifacts"] )
    for ( const Json::Value &check : artifact["checks"] )
      if ( check["check"].asString() == "uncertainty_present" )
      {
        foundUncertaintyCheck = true;
        REQUIRE_FALSE( check["passed"].asBool() );
        REQUIRE( check["severity"].asString() == "warning" ); // advisory, never error-class
      }
  REQUIRE( foundUncertaintyCheck );
}

namespace {
/// Minimal tool emitting a huge array — drives the registry meter (review F14).
class HugeOutputTool final : public sicnu::agent::spatial_tools::SpatialTool
{
  public:
    std::string name() const override { return "spatial:__meter_probe"; }
    std::string displayName() const override { return "Meter probe"; }
    std::string description() const override { return "test-only"; }
    std::vector<std::string> tags() const override { return { "test" }; }
    Json::Value inputSchema() const override { return Json::Value( Json::objectValue ); }
    Json::Value outputSchema() const override { return Json::Value( Json::objectValue ); }
    sicnu::agent::spatial_tools::SpatialToolResult execute( const Json::Value & ) override
    {
      Json::Value out;
      out["verdict"] = "PASS";
      for ( int i = 0; i < 40000; ++i )
      {
        Json::Value entry( Json::objectValue );
        entry["i"] = i;
        entry["payload"] = std::string( 64, 'x' );
        out["rows"].append( entry );
      }
      return sicnu::agent::spatial_tools::SpatialToolResult::ok( std::move( out ) );
    }
};
} // namespace

TEST_CASE( "runtime meter trims oversized arrays and keeps the envelope",
           "[harness][capability][regression]" )
{
  using namespace sicnu::agent::spatial_tools;
  SpatialToolRegistry::instance().registerBuiltinTools();
  REQUIRE( SpatialToolRegistry::instance().registerTool(
    std::make_shared<HugeOutputTool>() ) );
  const auto tool = SpatialToolRegistry::instance().find( "spatial:__meter_probe" );
  REQUIRE( tool.has_value() );
  const auto result = ( *tool )->execute( Json::Value() );
  REQUIRE( result.success );
  REQUIRE( result.output.isObject() );
  CHECK( result.output.get( "truncated", false ).asBool() );
  CHECK( result.output.get( "truncated_field", "" ).asString() == "rows" );
  // The envelope survives: original size is reported and rows were trimmed.
  CHECK( result.output["original_bytes"].asUInt64() > sicnu::agent::contracts::kMaxToolOutputBytes );
  CHECK( result.output["rows"].size() >= 1 );
  CHECK( sicnu::agent::contracts::serializedSize( result.output ) <=
         sicnu::agent::contracts::kMaxToolOutputBytes );
}

// ---------------------------------------------------------------------------
// Recipe catalog de-duplication (Harness 7.0 Area G)
// ---------------------------------------------------------------------------

TEST_CASE( "deleted near-clone recipe ids resolve through aliases",
           "[harness][recipes][dedup]" )
{
  using sicnu::agent::harness::RecipeCatalog;
  RecipeCatalog &catalog = RecipeCatalog::instance();
  catalog.setDirectory( std::string( CMAKE_SOURCE_DIR ) + "/data/agent/recipes" );
  REQUIRE( catalog.reload() > 0 );
  INFO( "problems: " << [&] {
    std::string joined;
    for ( const std::string &problem : catalog.loadProblems() )
      joined += problem + "; ";
    return joined;
  }() );
  REQUIRE( catalog.loadProblems().empty() );

  // A deleted Landsat twin resolves to its canonical document.
  const Json::Value viaAlias = catalog.recipe( "harness.optical_ndvi_landsat" );
  REQUIRE_FALSE( viaAlias.isNull() );
  REQUIRE( viaAlias["recipe_id"].asString() == "harness.optical_ndvi" );
  REQUIRE_FALSE( catalog.recipe( "harness.classify_kmeans_coastal" ).isNull() );
  REQUIRE_FALSE( catalog.recipe( "harness.terrain_hillshade" ).isNull() );

  // Aliases never surface as separate catalog entries.
  for ( const Json::Value &summary : catalog.listRecipes() )
    REQUIRE( summary["recipe_id"].asString() != "harness.optical_ndvi_landsat" );
}

TEST_CASE( "recipe presets reproduce the collapsed variants",
           "[harness][recipes][dedup]" )
{
  using sicnu::agent::harness::RecipeCatalog;
  RecipeCatalog &catalog = RecipeCatalog::instance();
  catalog.setDirectory( std::string( CMAKE_SOURCE_DIR ) + "/data/agent/recipes" );
  REQUIRE( catalog.reload() > 0 );

  // A resolvable (existing, though empty) dataset reference: instantiation
  // resolves paths, it never opens the raster.
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const std::string fixture =
    ( QDir( dir.path() ).filePath( QStringLiteral( "preset_fixture.tif" ) ) ).toStdString();
  {
    std::ofstream stream( fixture, std::ios::binary );
    stream << "synthetic";
  }

  auto instantiate = [ & ]( const std::string &preset ) {
    Json::Value bindings( Json::objectValue );
    bindings["slots"]["primary"] = fixture;
    if ( !preset.empty() )
      bindings["preset"] = preset;
    sicnu::agent::harness::HarnessError error;
    return catalog.instantiateRecipe( "harness.optical_ndvi", bindings, error );
  };

  // Base instantiation: no scale override (operator default 1.0 applies).
  const Json::Value basePlan = instantiate( "" );
  REQUIRE_FALSE( basePlan.isNull() );
  double baseScale = 1.0;
  for ( const Json::Value &step : basePlan["steps"] )
    if ( step["id"].asString() == "index" )
      baseScale = step["params"].get( "scale", 1.0 ).asDouble();
  REQUIRE( baseScale == Catch::Approx( 1.0 ) );

  // Landsat preset: the collapsed twin's scale override.
  const Json::Value landsatPlan = instantiate( "landsat" );
  REQUIRE_FALSE( landsatPlan.isNull() );
  double landsatScale = 1.0;
  for ( const Json::Value &step : landsatPlan["steps"] )
    if ( step["id"].asString() == "index" )
      landsatScale = step["params"].get( "scale", 1.0 ).asDouble();
  REQUIRE( landsatScale == Catch::Approx( 0.0001 ) );

  // Unknown presets fail typed and recoverably.
  sicnu::agent::harness::HarnessError error;
  Json::Value bindings( Json::objectValue );
  bindings["slots"]["primary"] = fixture;
  bindings["preset"] = "no_such_preset";
  const Json::Value plan =
    catalog.instantiateRecipe( "harness.optical_ndvi", bindings, error );
  CHECK( plan.isNull() );
  CHECK( error.code == sicnu::agent::harness::error_codes::kInvalidParameter );
}

TEST_CASE( "alias ids without bindings.preset apply the matching Landsat preset (#933)",
           "[harness][recipes][dedup]" )
{
  using sicnu::agent::harness::RecipeCatalog;
  RecipeCatalog &catalog = RecipeCatalog::instance();
  catalog.setDirectory( std::string( CMAKE_SOURCE_DIR ) + "/data/agent/recipes" );
  REQUIRE( catalog.reload() > 0 );

  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const std::string fixture =
    ( QDir( dir.path() ).filePath( QStringLiteral( "alias_preset_fixture.tif" ) ) ).toStdString();
  {
    std::ofstream stream( fixture, std::ios::binary );
    stream << "synthetic";
  }

  Json::Value bindings( Json::objectValue );
  bindings["slots"]["primary"] = fixture;
  sicnu::agent::harness::HarnessError error;
  const Json::Value plan =
    catalog.instantiateRecipe( "harness.optical_evi_landsat", bindings, error );
  REQUIRE_FALSE( plan.isNull() );
  REQUIRE( error.code.empty() );

  bool sawIndex = false;
  double scale = 1.0;
  for ( const Json::Value &step : plan["steps"] )
  {
    if ( step["id"].asString() != "index" )
      continue;
    sawIndex = true;
    REQUIRE( step["params"].isMember( "scale" ) );
    scale = step["params"]["scale"].asDouble();
  }
  REQUIRE( sawIndex );
  REQUIRE( scale == Catch::Approx( 0.0001 ) );

  // Explicit bindings.preset still wins over alias-suffix inference.
  Json::Value explicitBindings = bindings;
  explicitBindings["preset"] = "landsat";
  sicnu::agent::harness::HarnessError explicitError;
  const Json::Value explicitPlan =
    catalog.instantiateRecipe( "harness.optical_evi_landsat", explicitBindings, explicitError );
  REQUIRE_FALSE( explicitPlan.isNull() );
  double explicitScale = 1.0;
  for ( const Json::Value &step : explicitPlan["steps"] )
    if ( step["id"].asString() == "index" )
      explicitScale = step["params"].get( "scale", 1.0 ).asDouble();
  REQUIRE( explicitScale == Catch::Approx( 0.0001 ) );
}

TEST_CASE( "recipe expected_artifacts mirror declared outputs",
           "[harness][recipes][dedup]" )
{
  using sicnu::agent::harness::RecipeCatalog;
  RecipeCatalog &catalog = RecipeCatalog::instance();
  catalog.setDirectory( std::string( CMAKE_SOURCE_DIR ) + "/data/agent/recipes" );
  REQUIRE( catalog.reload() > 0 );

  for ( const Json::Value &summary : catalog.listRecipes() )
  {
    const Json::Value doc = catalog.recipe( summary["recipe_id"].asString() );
    const Json::Value &artifacts = doc.get( "expected_artifacts", Json::Value() );
    if ( !artifacts.isArray() )
      continue;
    std::set<std::string> outputNames;
    for ( const Json::Value &output : doc.get( "outputs", Json::Value( Json::arrayValue ) ) )
      outputNames.insert( output.get( "name", "" ).asString() );
    for ( const Json::Value &artifact : artifacts )
    {
      INFO( "recipe " << summary["recipe_id"] );
      REQUIRE( outputNames.count( artifact["name"].asString() ) == 1 );
    }
  }
}

// ---------------------------------------------------------------------------
// Harness 8.0: recipe capability chains stay pinned to the knowledge layer.
// ---------------------------------------------------------------------------

TEST_CASE( "recipe capabilities resolve in the registry and the knowledge layer",
           "[harness][recipes][drift]" )
{
  using sicnu::agent::harness::RecipeCatalog;
  using sicnu::agent::harness::CapabilityKnowledge;

  RecipeCatalog &catalog = RecipeCatalog::instance();
  catalog.setDirectory( std::string( CMAKE_SOURCE_DIR ) + "/data/agent/recipes" );
  REQUIRE( catalog.reload() > 0 );
  CapabilityKnowledge &knowledge = CapabilityKnowledge::instance();
  knowledge.setDirectory( std::string( CMAKE_SOURCE_DIR ) + "/data/agent/capabilities" );
  knowledge.reload();

  std::vector<std::string> problems;
  for ( const Json::Value &summary : catalog.listRecipes() )
  {
    const std::string recipeId = summary["recipe_id"].asString();
    const Json::Value doc = catalog.recipe( recipeId );
    for ( const Json::Value &capability : doc.get( "capabilities", Json::Value( Json::arrayValue ) ) )
    {
      if ( !capability.isString() )
        continue;
      const std::string id = capability.asString();
      // Thematic tags ("flood-mapping") are free-form; operator-shaped ids
      // (contain ':') must resolve in the live registry AND carry knowledge.
      if ( id.find( ':' ) == std::string::npos )
        continue;
      if ( !RSOperatorRegistry::instance().create( id ) )
        problems.push_back( recipeId + ": capability '" + id + "' is not a registered operator" );
      if ( knowledge.entryForOperator( id ).isNull() )
        problems.push_back( recipeId + ": capability '" + id + "' has no knowledge entry" );
    }
    // Declared intents must be in the closed vocabulary and served.
    const std::string intent = doc.get( "intent", "" ).asString();
    if ( !intent.empty() )
    {
      if ( !sicnu::agent::harness::isKnownIntent( intent ) )
        problems.push_back( recipeId + ": intent '" + intent + "' is not in the closed vocabulary" );
      else if ( knowledge.operatorsForIntent( intent ).empty() )
        problems.push_back( recipeId + ": intent '" + intent + "' is served by no capability" );
    }
  }
  INFO( "problems: " << [&] {
    std::string joined;
    for ( const std::string &problem : problems )
      joined += problem + "; ";
    return joined;
  }() );
  REQUIRE( problems.empty() );
}

TEST_CASE( "preparation table emits explicit no-safe-preparation rows",
           "[harness][capability][review]" )
{
  using sicnu::agent::harness::preparationForWhyNot;

  Json::Value whyNot( Json::arrayValue );
  Json::Value modality( Json::objectValue );
  modality["code"] = "MODALITY_MISMATCH";
  whyNot.append( modality );
  Json::Value bands( Json::objectValue );
  bands["code"] = "BAND_ROLE_UNRESOLVED";
  whyNot.append( bands );

  const Json::Value doc = preparationForWhyNot( whyNot );
  REQUIRE( doc["preparations"].size() == 2 );

  bool unsafeMarked = false;
  bool safePrepared = false;
  for ( const Json::Value &row : doc["preparations"] )
  {
    if ( row["code"].asString() == "MODALITY_MISMATCH" )
      unsafeMarked = row["no_safe_preparation"].asBool();
    if ( row["code"].asString() == "BAND_ROLE_UNRESOLVED" )
      safePrepared = row["preparations"][0]["tool"].asString() == "rs:extract_bands";
  }
  REQUIRE( unsafeMarked );
  REQUIRE( safePrepared );

  // Unknown codes also get the explicit marker — never guessed advice.
  Json::Value unknownRow( Json::objectValue );
  unknownRow["code"] = "SOMETHING_NEW";
  Json::Value unknownArray( Json::arrayValue );
  unknownArray.append( unknownRow );
  const Json::Value doc2 = preparationForWhyNot( unknownArray );
  REQUIRE( doc2["preparations"][0]["no_safe_preparation"].asBool() );
}
