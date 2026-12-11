// test_agent_swarm_w1_05.cpp — regression cases for the agent harness
// P2 findings (cluster W1-05, issue #1931 / #2163).
#include <catch2/catch_test_macros.hpp>
#include <json/json.h>

#include <memory>
#include <string>
#include <vector>

#include <QByteArray>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QString>
#include <QTemporaryDir>

#include <gdal_priv.h>

#include "agent/harness/band_facts.h"
#include "agent/harness/capability_catalog.h"
#include "agent/harness/capability_graph.h"
#include "agent/harness/capability_knowledge.h"
#include "agent/harness/capability_relations.h"
#include "agent/harness/curriculum_catalog.h"
#include "agent/harness/entity_resolver.h"
#include "agent/harness/lab_copilot.h"
#include "agent/harness/plan_tools.h"
#include "agent/harness/recipe_catalog.h"
#include "agent/harness/scientific_preflight.h"
#include "agent/harness/tool_taxonomy.h"
#include "agent/harness/workflow_analysis.h"
#include "agent/harness/workflow_explain.h"
#include "agent/harness/workflow_facts.h"
#include "agent/harness/workflow_planner.h"
#include "agent/layout_tools/layout_tools.h"
#include "agent/spatial_tools/spatial_tool.h"
#include "agent/workspace_state.h"
#include "data/data_manager.h"
#include "data/data_result.h"
#include "data/internal/source_provider.h"
#include "data/internal/source_provider_registry.h"
#include "data/source_descriptor.h"

using namespace sicnu::agent::harness;

namespace
{

/// Minimal provider so a DataManager can register in-memory raster sources.
class W1_05MemoryProvider final : public sicnu::data::internal::SourceProvider
{
  public:
    bool supports( const sicnu::data::SourceDescriptor &source ) const override
    {
        return source.providerKey.startsWith( QStringLiteral( "memory-" ) );
    }
    sicnu::data::Result<sicnu::data::internal::ResolvedSource>
    resolve( const sicnu::data::SourceDescriptor & ) const override
    {
        sicnu::data::internal::ResolvedSource resolved;
        resolved.kind = sicnu::data::AssetKind::Raster;
        resolved.state = sicnu::data::AssetState::Ready;
        resolved.capabilities = sicnu::data::AssetCapability::Renderable;
        resolved.storageKind = sicnu::data::StorageKind::Memory;
        resolved.displayName = QStringLiteral( "Shared name" );
        return sicnu::data::Result<sicnu::data::internal::ResolvedSource>::success(
            resolved );
    }
};

} // namespace

namespace
{

/// Points the capability knowledge layers at the source tree (same convention
/// as test_workflow_analysis.cpp).
void loadHarnessKnowledge()
{
#ifdef CMAKE_SOURCE_DIR
    const std::string source = CMAKE_SOURCE_DIR;
#else
    // Target without the source-dir define: the test binaries live in a build
    // directory at the repo root, so data/ is one level above the executable.
    const std::string source =
        QDir( QCoreApplication::applicationDirPath() ).absoluteFilePath( ".." ).toStdString();
#endif
    CapabilityKnowledge::instance().setDirectory( source + "/data/agent/capabilities" );
    CapabilityKnowledge::instance().reload();
    CapabilityCatalog::instance().setDirectory(
        source + "/data/processing/algorithm_meta/capability" );
    CapabilityCatalog::instance().reload();
    CapabilityRelations::instance().setFilePath(
        source + "/data/processing/algorithm_meta/capability/capability_relations.json" );
    CapabilityRelations::instance().reload();
}

} // namespace

namespace
{

/// Writes a small GeoTIFF whose bands carry the given SICNU_BAND_ROLE values.
bool writeRoleRaster( const QString &path, const std::vector<const char *> &roles )
{
    GDALDriver *driver = GetGDALDriverManager()->GetDriverByName( "GTiff" );
    if ( !driver )
        return false;
    const QByteArray nativePath = path.toUtf8();
    GDALDataset *ds = driver->Create( nativePath.constData(), 16, 16,
                                      static_cast<int>( roles.size() ), GDT_Float32,
                                      nullptr );
    if ( !ds )
        return false;
    for ( int band = 0; band < static_cast<int>( roles.size() ); ++band )
    {
        GDALRasterBand *rasterBand = ds->GetRasterBand( band + 1 );
        rasterBand->SetMetadataItem( "SICNU_BAND_ROLE", roles[static_cast<size_t>( band )],
                                     nullptr );
        std::vector<float> row( 16, 0.4f );
        for ( int y = 0; y < 16; ++y )
            rasterBand->RasterIO( GF_Write, 0, y, 16, 1, row.data(), 16, 1, GDT_Float32, 0, 0 );
    }
    GDALClose( ds );
    return true;
}

} // namespace

TEST_CASE( "band_facts: mistyped understanding fields read as absent, never throw "
           "[R1-agent-P2-07]",
           "[agent][swarm_w1_05][harness]" )
{
    // Master behavior (red): each unguarded asString()/asInt() below raises
    // Json::LogicError out of bandFacts, so a caller-supplied understanding
    // document with an object where a scalar belongs kills the tool.
    Json::Value understanding( Json::objectValue );
    understanding["band_count"] = Json::Value( Json::objectValue );
    understanding["modality"] = Json::Value( Json::arrayValue );
    understanding["radiometric_state"] = Json::Value( Json::objectValue );
    Json::Value crs( Json::objectValue );
    crs["authid"] = Json::Value( Json::arrayValue );
    understanding["crs"] = crs;

    Json::Value band( Json::objectValue );
    band["role"] = Json::Value( Json::objectValue );
    band["wavelength"] = 660.0;
    band["wavelengthUnits"] = Json::Value( Json::arrayValue );
    Json::Value bands( Json::arrayValue );
    bands.append( band );
    bands.append( 42 ); // a non-object band entry must not be dereferenced
    understanding["bands"] = bands;

    CHECK_NOTHROW( facts::bandFacts( understanding ) );
    const facts::BandFacts parsed = facts::bandFacts( understanding );
    CHECK( parsed.bandCount == 2 );
    CHECK( parsed.roles.empty() );
    CHECK( parsed.hasRed ); // the numeric wavelength still counts
    CHECK( facts::modalityOf( understanding ).empty() );
    CHECK( facts::radiometricState( understanding ).empty() );
    CHECK( facts::crsOf( understanding ).empty() );

    // band_roles entries of non-string type are skipped, not converted.
    Json::Value rolesDoc( Json::objectValue );
    Json::Value roleList( Json::arrayValue );
    roleList.append( Json::Value( Json::objectValue ) );
    roleList.append( "nir" );
    rolesDoc["band_roles"] = roleList;
    const facts::BandFacts roleFacts = facts::bandFacts( rolesDoc );
    REQUIRE( roleFacts.roles.size() == 1 );
    CHECK( roleFacts.roles.front() == "nir" );
    CHECK( roleFacts.hasNir );

    // A mistyped summary band_count alone is absent, not an exception.
    Json::Value countDoc( Json::objectValue );
    countDoc["band_count"] = Json::Value( Json::objectValue );
    CHECK_NOTHROW( facts::bandFacts( countDoc ) );
    CHECK( facts::bandFacts( countDoc ).bandCount == 0 );
}

TEST_CASE( "capability_graph: mistyped temporal demand fields never throw "
           "[R1-agent-P2-07]",
           "[agent][swarm_w1_05][harness]" )
{
    // Master behavior (red): min_scenes/requires_acquisition_time of
    // non-scalar type make evaluateFeasibility throw Json::LogicError.
    Json::Value capability( Json::objectValue );
    capability["capability_id"] = "temporal.timeseries";
    Json::Value temporal( Json::objectValue );
    temporal["min_scenes"] = Json::Value( Json::arrayValue );
    temporal["requires_acquisition_time"] = Json::Value( Json::objectValue );
    capability["temporal"] = temporal;

    Json::Value understanding( Json::objectValue );
    understanding["scene_count"] = Json::Value( Json::objectValue );

    CHECK_NOTHROW( evaluateFeasibility( capability, understanding ) );
}

TEST_CASE( "capability_graph: a dnbr mention scores once per intent [R1-agent-P2-06]",
           "[agent][swarm_w1_05][harness]" )
{
    // Master behavior (red): the dnbr trigger list repeats kIntentDnbr, so
    // "dnbr" counts twice and "dnbr ndvi" resolves dnbr 2:1 instead of
    // reporting the genuine tie.
    const IntentResolution resolution =
        resolveGoalIntent( "dnbr ndvi" );
    INFO( "candidates = " << resolution.candidates.toStyledString() );
    CHECK( resolution.status == "ambiguous" );

    // A dnbr-only phrase still resolves to dnbr.
    CHECK( resolveGoalIntent( "差分燃烧" ).intent == "dnbr" );
}

TEST_CASE( "curriculum_catalog: a non-string prerequisite is a typed issue, never a throw "
           "[R1-agent-P2-11]",
           "[agent][swarm_w1_05][harness]" )
{
    // Master behavior (red): the validator builds its message with
    // prereq.asString() even when prereq is an array/object, so a bad manifest
    // raises Json::LogicError instead of producing the typed issue the
    // validator exists for.
    Json::Value manifest( Json::objectValue );
    manifest["schema"] = "sicnu.curriculum/1";
    Json::Value module( Json::objectValue );
    module["id"] = "m01_fixture";
    module["index"] = 1;
    module["title"] = "Fixture";
    module["title_zh"] = "夹具";
    module["summary_zh"] = "夹具";
    Json::Value outcomes( Json::arrayValue );
    outcomes.append( "outcome" );
    module["learning_outcomes"] = outcomes;
    Json::Value prereqs( Json::arrayValue );
    prereqs.append( Json::Value( Json::objectValue ) );
    module["prerequisite_modules"] = prereqs;
    Json::Value modules( Json::arrayValue );
    modules.append( module );
    manifest["modules"] = modules;

    std::vector<CurriculumIssue> issues;
    CurriculumPaths paths;
    CHECK_NOTHROW( validateCurriculumManifest( manifest, paths, issues ) );
    bool typed = false;
    for ( const CurriculumIssue &issue : issues )
        if ( issue.code == "unknown_module_reference"
             && issue.path.find( "prerequisite_modules[0]" ) != std::string::npos )
            typed = true;
    CHECK( typed );
}

TEST_CASE( "entity_resolver: two assets sharing a display name are ENTITY_AMBIGUOUS "
           "[F-S-agent-harness-03-01]",
           "[agent][swarm_w1_05][harness]" )
{
    sicnu::data::internal::SourceProviderRegistry registry;
    registry.add( std::make_unique<W1_05MemoryProvider>() );
    std::unique_ptr<sicnu::data::DataManager> manager = registry.createDataManager();
    for ( const QString &path : { QStringLiteral( "scene-a" ), QStringLiteral( "scene-b" ) } )
    {
        sicnu::data::RegisterRequest request;
        request.source.providerKey = QStringLiteral( "memory-raster" );
        request.source.canonicalSource = path;
        REQUIRE_FALSE( manager->registerSource( request ).assetId.isNull() );
    }

    struct ManagerGuard
    {
        ~ManagerGuard() { sicnu::agent::AgentServices::instance().setDataManager( nullptr ); }
    } guard;
    sicnu::agent::AgentServices::instance().setDataManager( manager.get() );

    // Master behavior (red): the exact-name branch stops at the first hit, so
    // one of the two assets is returned as if the name were unique.
    HarnessError error;
    const std::optional<ResolvedDataset> resolved =
        resolveDatasetRef( QStringLiteral( "Shared name" ), &error );
    CHECK_FALSE( resolved.has_value() );
    CHECK( error.code == error_codes::kEntityAmbiguous );
    CHECK( error.details["candidates"].isArray() );
    CHECK( error.details["candidates"].size() == 2 );
}

TEST_CASE( "lab_copilot: non-string role and message read as absent [R1-agent-P2-12]",
           "[agent][swarm_w1_05][harness]" )
{
    // Master behavior (red): input.get("role").asString() and the same for
    // "message" raise Json::LogicError when the model composes an array/object
    // for either field, escaping labAsk/labReference.
    Json::Value input( Json::objectValue );
    input["role"] = Json::Value( Json::objectValue );
    input["message"] = Json::Value( Json::arrayValue );

    CHECK_NOTHROW( labAsk( input ) );
    const Json::Value answer = labAsk( input );
    const bool studentRole =
        answer["result"]["role"].asString() == "student" ||
        answer["refusal"]["role"].asString() == "student";
    CHECK( studentRole );

    // lab_reference: the mistyped role fails closed to a student refusal.
    Json::Value reference( Json::objectValue );
    reference["role"] = Json::Value( Json::arrayValue );
    CHECK_NOTHROW( labReference( reference ) );
    const Json::Value refusal = labReference( reference );
    CHECK_FALSE( refusal["success"].asBool() );
    CHECK( refusal["refusal"]["role"].asString() == "student" );
}

TEST_CASE( "plan_tools: mistyped run_id and intent fail typed instead of throwing "
           "[R1-agent-P2-13]",
           "[agent][swarm_w1_05][harness]" )
{
    registerPlanTools(); // idempotent
    auto explain = sicnu::agent::spatial_tools::SpatialToolRegistry::instance().find(
        "harness:explain" );
    auto preflight = sicnu::agent::spatial_tools::SpatialToolRegistry::instance().find(
        "harness:preflight" );
    auto runStatus = sicnu::agent::spatial_tools::SpatialToolRegistry::instance().find(
        "harness:run_status" );
    REQUIRE( explain.has_value() );
    REQUIRE( preflight.has_value() );
    REQUIRE( runStatus.has_value() );

    // Master behavior (red): each asString() below raises Json::LogicError.
    Json::Value badRunId( Json::objectValue );
    badRunId["run_id"] = Json::Value( Json::arrayValue );
    const auto explainResult = ( *explain )->execute( badRunId );
    CHECK_FALSE( explainResult.success );
    CHECK( explainResult.errorCode == "INVALID_PARAMETER" );

    const auto statusResult = ( *runStatus )->execute( badRunId );
    CHECK_FALSE( statusResult.success );
    CHECK( statusResult.errorCode == "INVALID_PARAMETER" );

    Json::Value badIntent( Json::objectValue );
    badIntent["intent"] = Json::Value( Json::objectValue );
    badIntent["inputs"] = Json::Value( Json::arrayValue );
    const auto preflightResult = ( *preflight )->execute( badIntent );
    CHECK_FALSE( preflightResult.success );
    CHECK( preflightResult.errorCode == "INVALID_PARAMETER" );
}

TEST_CASE( "recipe_catalog: a forward-referencing consumer does not become the producer "
           "[F-S-agent-harness-05-03]",
           "[agent][swarm_w1_05][harness]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const QString inputPath = dir.filePath( QStringLiteral( "scene.tif" ) );
    {
        QFile input( inputPath );
        REQUIRE( input.open( QIODevice::WriteOnly ) );
        input.write( "probe" );
    }
    {
        QFile recipe( dir.filePath( QStringLiteral( "cycle_probe.json" ) ) );
        REQUIRE( recipe.open( QIODevice::WriteOnly ) );
        recipe.write( R"({
          "schema_version": "1.0",
          "kind": "harness_recipe",
          "recipe_id": "harness.w1_05_cycle_probe",
          "title": "Cycle probe",
          "intent": "ndvi",
          "slots": [{"name": "primary", "kind": "raster", "required": true}],
          "steps": [
            {"id": "consume", "operator_id": "rs:spectral_index",
             "inputs": [{"step": "produce"}],
             "params": {"input": "$outputs.mid", "output": "$outputs.final"}},
            {"id": "produce", "operator_id": "rs:spectral_index",
             "params": {"input": "$primary.path", "output": "$outputs.mid"}}
          ]
        })" );
    }

    RecipeCatalog &catalog = RecipeCatalog::instance();
    catalog.setDirectory( dir.path().toStdString() );
    REQUIRE( catalog.reload() == 1 );

    Json::Value bindings( Json::objectValue );
    bindings["slots"]["primary"] = inputPath.toStdString();
    HarnessError error;
    const Json::Value plan = catalog.instantiateRecipe(
        "harness.w1_05_cycle_probe", bindings, error );
    INFO( "error = " << error.code << " " << error.summary );
    REQUIRE( plan.isObject() );

    // Master behavior (red): the wiring pass treats the FIRST $outputs.mid
    // mention (consume's input) as the producer, so "produce" gains a
    // dependency on "consume" while "consume" already depends on "produce".
    bool produceDependsOnConsume = false;
    for ( const Json::Value &step : plan["steps"] )
    {
        if ( step["id"].asString() != "produce" )
            continue;
        for ( const Json::Value &conn : step["inputs"] )
            if ( conn["step"].asString() == "consume" )
                produceDependsOnConsume = true;
    }
    CHECK_FALSE( produceDependsOnConsume );
}

TEST_CASE( "scientific_preflight: a qa mask input is skipped by band-ratio checks "
           "[F-S-agent-harness-06-01]",
           "[agent][swarm_w1_05][harness]" )
{
    GDALAllRegister();
    sicnu::agent::spatial_tools::SpatialToolRegistry::instance().registerBuiltinTools();

    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const QString opticalPath = dir.filePath( QStringLiteral( "optical.tif" ) );
    const QString qaPath = dir.filePath( QStringLiteral( "qa.tif" ) );
    REQUIRE( writeRoleRaster( opticalPath, { "BLUE", "GREEN", "RED", "NIR" } ) );
    REQUIRE( writeRoleRaster( qaPath, { "QA" } ) );

    Json::Value refs( Json::arrayValue );
    Json::Value primary( Json::objectValue );
    primary["name"] = "primary";
    primary["ref"] = opticalPath.toStdString();
    refs.append( primary );
    Json::Value qa( Json::objectValue );
    qa["name"] = "qa";
    qa["ref"] = qaPath.toStdString();
    refs.append( qa );

    // Master behavior (red): the single-band QA mask has no red/nir band, so
    // the band-ratio pack adds BAND_ROLE_UNRESOLVED blockers for it and the
    // whole NDVI plan is reported blocked.
    const PreflightOutcome outcome = preflightIntent( "ndvi", refs );
    INFO( outcome.toJson( "ndvi" ).toStyledString() );
    CHECK( outcome.verdict != "blocked" );

    bool qaBlocked = false;
    for ( const Json::Value &issue : outcome.issues )
        if ( issue["severity"].asString() == "error"
             && issue["message"].asString().find( "'qa'" ) != std::string::npos )
            qaBlocked = true;
    CHECK_FALSE( qaBlocked );
}

TEST_CASE( "tool_taxonomy: the classifier's read action is in the closed action set "
           "[R1-agent-P2-16]",
           "[agent][swarm_w1_05][harness]" )
{
    // Master behavior (red): overrides and prefix rules emit "read" for
    // spatial:workspace_summary / workspace:history / view:get_state, but
    // kActions has no "read", so the drift check rejects the classifier's
    // own output.
    CHECK( taxonomyForTool( "spatial:workspace_summary" ).toString() == "context.read" );
    CHECK( isKnownTaxonomyAction( "context", "read" ) );
    CHECK( isKnownTaxonomyAction( "context", "inspect" ) );
    CHECK_FALSE( isKnownTaxonomyAction( "context", "teleport" ) );
}

TEST_CASE( "workflow_analysis: band-role demands are satisfied across a node's input ports "
           "[F-S-agent-harness-07-01]",
           "[agent][swarm_w1_05][harness]" )
{
    loadHarnessKnowledge();

    // Pan-sharpening: ms (blue/green/red) + pan (single panchromatic band).
    Json::Reader reader;
    Json::Value doc;
    REQUIRE( reader.parse( R"({
        "kind": "workflow_ir", "schema_version": "1.0",
        "intent": "ndvi",
        "inputs": [ { "name": "ms", "ref": "asset-1" },
                    { "name": "pan", "ref": "asset-2" } ],
        "nodes": [
          { "id": "fuse", "operator": "rs:fusion_gram_schmidt",
            "params": { "output": "fused.tif" },
            "inputs": [ { "input": "ms", "as": "ms" },
                        { "input": "pan", "as": "pan" } ],
            "outputs": [ { "name": "output", "artifact": { "kind": "raster" } } ] }
        ],
        "expectations": { "output_dir": "/tmp/out" }
    })", doc ) );
    WorkflowIr ir;
    HarnessError error;
    REQUIRE( readWorkflowIr( doc, ir, error ) );

    Json::Value ms( Json::objectValue );
    ms["crs"] = Json::Value( Json::objectValue );
    ms["crs"]["authid"] = "EPSG:32650";
    ms["size"] = Json::Value( Json::arrayValue );
    ms["size"].append( 100 );
    ms["size"].append( 100 );
    ms["pixel_size"] = Json::Value( Json::arrayValue );
    ms["pixel_size"].append( 10 );
    ms["pixel_size"].append( 10 );
    ms["band_roles"] = Json::Value( Json::arrayValue );
    for ( const char *role : { "blue", "green", "red" } )
        ms["band_roles"].append( role );
    ms["band_count"] = 3;
    ms["radiometric_state"] = "surface_reflectance";
    ms["modality"] = "optical";

    Json::Value pan = ms;
    pan["band_roles"] = Json::Value( Json::arrayValue );
    pan["band_roles"].append( "pan" );
    pan["band_count"] = 1;

    IrAnalysisInput facts;
    facts.inputFacts["ms"] = ms;
    facts.inputFacts["pan"] = pan;

    // Master behavior (red): every input edge is judged against the whole
    // {red,green,blue} union, so the pan edge is BAND_ROLE_UNRESOLVED and the
    // fusion plan is blocked with a non-repairable error.
    const IrAnalysis analysis = analyzeWorkflowIr( ir, facts );
    INFO( "verdict = " << analysis.verdict );
    bool bandRoleFailure = false;
    for ( const IrIssue &issue : analysis.issues )
        if ( issue.code == "BAND_ROLE_UNRESOLVED" && issue.node == "fuse" )
            bandRoleFailure = true;
    CHECK_FALSE( bandRoleFailure );
    CHECK( analysis.verdict != "blocked" );
}

TEST_CASE( "workflow_explain: dropping exactly one cause past the cap reports truncation "
           "[R1-agent-P2-14]",
           "[agent][swarm_w1_05][harness]" )
{
    IrAnalysis analysis;
    analysis.verdict = "blocked";
    for ( int i = 0; i < 9; ++i ) // kMaxCauses + 1
    {
        IrIssue issue;
        issue.code = error_codes::kCrsMismatch;
        issue.severity = "error";
        issue.node = "n" + std::to_string( i );
        issue.message = "probe";
        analysis.issues.push_back( issue );
    }
    explain::ExplainRequest request;
    request.analysis = &analysis;
    const Json::Value doc = explain::explainDecisionChain( request );

    // Master behavior (red): `kept` counts the 9th cause before breaking, so
    // totalCauses (9) > kept (9) is false and truncated stays false although
    // only 8 causes were emitted.
    CHECK( doc["causes_total"].asInt() == 9 );
    CHECK( doc["causes"].size() == 8 );
    CHECK( doc["truncated"].asBool() );
}

TEST_CASE( "workflow_facts: parallel times align by scene position [R1-agent-P2-15]",
           "[agent][swarm_w1_05][harness]" )
{
    Json::Reader reader;
    Json::Value descriptor;
    REQUIRE( reader.parse( R"({
        "scenes": [
          { "path": "s0.tif" },
          { "path": "s1.tif", "time": "2020-02-01" }
        ],
        "times": [ "2020-01-01", "2020-02-01" ]
    })", descriptor ) );

    // Master behavior (red): the times array is applied by the compact
    // declared-dates index, so scene0's time overwrites scene1's declared
    // "2020-02-01" and the result is a single wrong date.
    const Json::Value dates =
        wfacts::temporalDatesFromCollectionDescriptor( descriptor );
    REQUIRE( dates.isArray() );
    REQUIRE( dates.size() == 2 );
    CHECK( dates[0].asString() == "2020-01-01" );
    CHECK( dates[1].asString() == "2020-02-01" );
}

TEST_CASE( "workflow_planner: the recipe path live-grounds bound slots [F-S-agent-harness-08-01]",
           "[agent][swarm_w1_05][harness]" )
{
    loadHarnessKnowledge();
    GDALAllRegister();
    sicnu::agent::spatial_tools::SpatialToolRegistry::instance().registerBuiltinTools();
    registerWorkflowPlannerTools();

    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const QString rasterPath = dir.filePath( QStringLiteral( "scene.tif" ) );
    REQUIRE( writeRoleRaster( rasterPath, { "RED", "NIR" } ) );
    {
        QFile recipe( dir.filePath( QStringLiteral( "grounding_probe.json" ) ) );
        REQUIRE( recipe.open( QIODevice::WriteOnly ) );
        recipe.write( R"({
          "schema_version": "1.0",
          "kind": "harness_recipe",
          "recipe_id": "harness.w1_05_grounding_probe",
          "title": "Grounding probe",
          "intent": "ndvi",
          "slots": [{"name": "primary", "kind": "raster", "required": true}],
          "steps": [
            {"id": "index", "operator_id": "rs:spectral_index",
             "params": {"input": "$primary.path", "index": "NDVI",
                        "output": "$outputs.ndvi"}}
          ],
          "outputs": [{"name": "ndvi", "from_step": "index", "port": "output",
                       "kind": "raster"}]
        })" );
    }
    RecipeCatalog::instance().setDirectory( dir.path().toStdString() );
    REQUIRE( RecipeCatalog::instance().reload() == 1 );

    auto tool = sicnu::agent::spatial_tools::SpatialToolRegistry::instance().find(
        "harness:compile_workflow" );
    REQUIRE( tool.has_value() );
    Json::Value input( Json::objectValue );
    input["recipe_id"] = "harness.w1_05_grounding_probe";
    input["recipe_bindings"]["slots"]["primary"] = rasterPath.toStdString();
    const auto result = ( *tool )->execute( input );
    INFO( "error: " << result.error << " output: " << result.output.toStyledString() );
    REQUIRE( result.success );

    // Master behavior (red): the recipe slots doc carried names only, so the
    // grounding loop skipped every slot and the ground stage reported
    // "skipped" with primary missing.
    std::string groundStatus;
    bool groundHasPrimaryFacts = false;
    for ( const Json::Value &stage : result.output["stages"] )
        if ( stage["stage"].asString() == "ground" )
            groundStatus = stage["status"].asString();
    if ( result.output["analysis"]["facts"].isMember( "primary" ) &&
         !result.output["analysis"]["facts"]["primary"].empty() )
        groundHasPrimaryFacts = true;
    CHECK( groundStatus == "ok" );
    CHECK( groundHasPrimaryFacts );
}

TEST_CASE( "layout_tools: non-string items fail typed before any layout lookup [R1-agent-P2-18]",
           "[agent][swarm_w1_05][harness]" )
{
    sicnu::agent::layout_tools::registerBuiltinLayoutTools(); // idempotent
    auto align = sicnu::agent::spatial_tools::SpatialToolRegistry::instance().find(
        "layout:align_items" );
    REQUIRE( align.has_value() );

    Json::Value input( Json::objectValue );
    input["layout"] = "probe_layout";
    input["alignment"] = "left";
    input["items"] = Json::Value( Json::arrayValue );
    input["items"].append( Json::Value( Json::objectValue ) );

    // Master behavior (red): execute() dereferences the object element with
    // asString() (Json::LogicError) — and even before reaching it, a missing
    // layout short-circuits to NOT_FOUND. Fixed behavior: element types are
    // validated up front and reported as INVALID_PARAMETER.
    const auto result = ( *align )->execute( input );
    CHECK_FALSE( result.success );
    CHECK( result.errorCode == "INVALID_PARAMETER" );
}
