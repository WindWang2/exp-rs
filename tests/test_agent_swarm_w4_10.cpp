// test_agent_swarm_w4_10.cpp — regression cases for agent harness W4-10
// self-developed production P3 findings.
#include <catch2/catch_test_macros.hpp>
#include <json/json.h>

#include "agent/harness/agent_plan.h"
#include "agent/harness/capability_catalog.h"
#include "agent/harness/capability_graph.h"
#include "agent/harness/capability_knowledge.h"
#include "agent/harness/capability_relations.h"
#include "agent/harness/context_checkpoint.h"

#include <QFile>
#include <QTemporaryDir>

using namespace sicnu::agent::harness;

namespace
{

bool hasIssueContaining( const std::vector<AgentPlanIssue> &issues, const std::string &needle )
{
    for ( const AgentPlanIssue &issue : issues )
    {
        if ( issue.error.summary.find( needle ) != std::string::npos )
            return true;
    }
    return false;
}

Json::Value validPlanStep()
{
    Json::Value step( Json::objectValue );
    step["id"] = "s1";
    step["operator_id"] = "rs:ndvi";
    return step;
}

void writeTextFile( const QString &path, const std::string &text )
{
    QFile file( path );
    REQUIRE( file.open( QIODevice::WriteOnly | QIODevice::Truncate ) );
    file.write( text.data(), static_cast<qint64>( text.size() ) );
}

struct CapabilityCatalogDirRestore
{
    const std::string original = CapabilityCatalog::instance().directory();
    ~CapabilityCatalogDirRestore()
    {
        CapabilityCatalog::instance().setDirectory( original );
        CapabilityCatalog::instance().reload();
    }
};

struct CapabilityKnowledgeDirRestore
{
    ~CapabilityKnowledgeDirRestore()
    {
        CapabilityKnowledge::instance().setDirectory( "" );
    }
};

struct CapabilityRelationsPathRestore
{
    ~CapabilityRelationsPathRestore()
    {
        CapabilityRelations::instance().setFilePath( "" );
    }
};

std::string deepJson( int depth )
{
    std::string deep( depth, '[' );
    deep += '0';
    deep.append( depth, ']' );
    return deep;
}

} // namespace

TEST_CASE( "agent plan: non-object step params are validation errors [F-S-agent-harness-01-05]",
           "[agent][swarm_w4_10]" )
{
    AgentPlan plan;
    Json::Value step = validPlanStep();
    step["params"] = "not-an-object";
    plan.steps.append( step );

    const std::vector<AgentPlanIssue> issues = validateAgentPlan( plan );
    INFO( "params type confusion must be a typed repairable issue, not silent defaults" );
    CHECK( hasIssueContaining( issues, "'params' must be an object" ) );

    HarnessError error;
    CHECK( compilePlanToWorkflowJson( plan, error ).empty() );
}

TEST_CASE( "agent plan: non-array inputs and outputs are typed read errors [R1-agent-P3-14]",
           "[agent][swarm_w4_10]" )
{
    Json::Value doc( Json::objectValue );
    doc["steps"].append( validPlanStep() );

    AgentPlan plan;
    HarnessError error;
    doc["inputs"] = "asset-slot-not-an-array";
    REQUIRE_FALSE( readAgentPlan( doc, plan, error ) );
    CHECK( error.summary.find( "'inputs' must be an array" ) != std::string::npos );

    doc.removeMember( "inputs" );
    doc["outputs"] = Json::Value( Json::objectValue );
    REQUIRE_FALSE( readAgentPlan( doc, plan, error ) );
    CHECK( error.summary.find( "'outputs' must be an array" ) != std::string::npos );
}

TEST_CASE( "capability catalog: deep JSON is a per-file load problem [F-S-agent-harness-01-02]",
           "[agent][swarm_w4_10]" )
{
    CapabilityCatalogDirRestore restore;
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );

    constexpr int depth = 1200;
    std::string deep( depth, '[' );
    deep += '0';
    deep.append( depth, ']' );
    writeTextFile( dir.filePath( "deep.json" ), deep );

    CapabilityCatalog &catalog = CapabilityCatalog::instance();
    catalog.setDirectory( dir.path().toStdString() );
    int loaded = -1;
    REQUIRE_NOTHROW( loaded = catalog.reload() );
    CHECK( loaded == 0 );

    bool sawParseProblem = false;
    for ( const std::string &problem : catalog.loadProblems() )
        sawParseProblem = sawParseProblem ||
                          problem.find( "JSON parse" ) != std::string::npos;
    CHECK( sawParseProblem );
}

TEST_CASE( "intent resolution: ASCII terms require token boundaries [F-S-agent-harness-01-04]",
           "[agent][swarm_w4_10]" )
{
    const IntentResolution embedded = resolveGoalIntent( "demosaic lensar trending cube" );
    CHECK( embedded.status == "unresolved" );

    const IntentResolution terrain = resolveGoalIntent( "dem slope" );
    CHECK( terrain.status == "resolved" );
    CHECK( terrain.intent == "terrain" );
}

TEST_CASE( "capability feasibility: band-role minimums count distinct bands [R1-agent-P3-21]",
           "[agent][swarm_w4_10]" )
{
    Json::Value capability( Json::objectValue );
    capability["id"] = "test.two_nir";
    capability["band_roles"]["nir"] = 2;

    Json::Value understanding( Json::objectValue );
    understanding["bands"][0]["role"] = "nir";
    const Json::Value oneBand = evaluateFeasibility( capability, understanding );
    CHECK( oneBand["feasible"].asBool() == false );

    understanding["bands"][1]["role"] = "nir";
    const Json::Value twoBands = evaluateFeasibility( capability, understanding );
    CHECK( twoBands["feasible"].asBool() == true );
}

TEST_CASE( "capability loaders: deep JSON stays inside record-and-skip [F-S-agent-harness-02-04]",
           "[agent][swarm_w4_10]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    writeTextFile( dir.filePath( "deep.json" ), deepJson( 1200 ) );

    CapabilityKnowledgeDirRestore knowledgeRestore;
    CapabilityKnowledge &knowledge = CapabilityKnowledge::instance();
    knowledge.setDirectory( dir.path().toStdString() );
    REQUIRE_NOTHROW( knowledge.reload() );
    bool knowledgeProblem = false;
    for ( const std::string &problem : knowledge.loadProblems() )
        knowledgeProblem = knowledgeProblem ||
                           problem.find( "JSON parse" ) != std::string::npos;
    CHECK( knowledgeProblem );

    CapabilityRelationsPathRestore relationsRestore;
    CapabilityRelations &relations = CapabilityRelations::instance();
    relations.setFilePath( dir.filePath( "deep.json" ).toStdString() );
    REQUIRE_NOTHROW( relations.reload() );
    bool relationsProblem = false;
    for ( const std::string &problem : relations.loadProblems() )
        relationsProblem = relationsProblem ||
                           problem.find( "JSON parse" ) != std::string::npos;
    CHECK( relationsProblem );
}

TEST_CASE( "capability knowledge: variant payloads validate temporal shape [R1-agent-P3-15]",
           "[agent][swarm_w4_10]" )
{
    Json::Value entry( Json::objectValue );
    entry["id"] = "rs:test";
    entry["family"] = "spectral";
    entry["variants"][0]["when"]["param"] = "index";
    entry["variants"][0]["when"]["values"].append( "NDVI" );
    entry["variants"][0]["temporal"] = "not-an-object";

    bool temporalProblem = false;
    for ( const std::string &problem : CapabilityKnowledge::validateEntry( entry ) )
        temporalProblem = temporalProblem ||
                          problem.find( "temporal' must be an object" ) != std::string::npos;
    CHECK( temporalProblem );
}

TEST_CASE( "capability knowledge: content digest is bounded hex [R1-agent-P3-16]",
           "[agent][swarm_w4_10]" )
{
    CapabilityKnowledgeDirRestore restore;
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    writeTextFile( dir.filePath( "entry.json" ), "{\"id\":\"rs:test\",\"family\":\"spectral\"}" );

    CapabilityKnowledge &knowledge = CapabilityKnowledge::instance();
    knowledge.setDirectory( dir.path().toStdString() );
    REQUIRE( knowledge.reload() == 1 );
    CHECK( knowledge.contentDigest().size() == 16 );
    CHECK( knowledge.contentDigest().find_first_not_of( "0123456789abcdef" ) == std::string::npos );
}

TEST_CASE( "session checkpoint: corrupt container types are rejected [F-S-agent-harness-03-01]",
           "[agent][swarm_w4_10]" )
{
    Json::Value doc( Json::objectValue );
    doc["kind"] = "harness_session";
    doc["schema_version"] = kHarnessSessionSchemaVersion;
    doc["session_id"] = "s";
    doc["stage_cursor"] = session_stages::kIntent;
    doc["decisions"] = "corrupt";
    std::string error;
    CHECK( !HarnessSessionState::fromJson( doc, &error ).has_value() );
    CHECK( error.find( "arrays must be arrays" ) != std::string::npos );
}
