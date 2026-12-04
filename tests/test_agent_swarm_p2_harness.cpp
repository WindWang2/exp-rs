// test_agent_swarm_p2_harness.cpp — regression cases for the agent harness
// P2 findings (issue #2163, goal-01 R2):
//   F-S-agent-harness-01-01 — evaluateFeasibility falls back to band_count
//                     when scene_count is absent, so a single-scene 13-band
//                     image satisfies min_scenes=12 and the planner misjudges
//                     temporal feasibility.
//   F-S-agent-harness-04-01 — harness:tool_manifest slices the tool list by
//                     offset, then hands the already-sliced page to
//                     contracts::paginate which slices by the same offset
//                     again: every offset>0 page comes back empty.
//   F-S-agent-harness-06-03 — the risk table misses cartography:produce /
//                     cartography:export, so file-writing deliverable tools
//                     present as read_only / side_effects=false.
#include <catch2/catch_test_macros.hpp>
#include <json/json.h>

#include "agent/harness/capability_graph.h"
#include "agent/harness/harness_tools.h"
#include "agent/harness/tool_manifest.h"
#include "agent/spatial_tools/spatial_tool.h"
#include "agent/tool_catalog/agent_tool_catalog.h"

using namespace sicnu::agent::harness;

namespace
{

/// A capability entry whose only demand is a temporal scene minimum.
Json::Value temporalCapability( int minScenes )
{
    Json::Value entry( Json::objectValue );
    entry["capability_id"] = "temporal.timeseries";
    Json::Value temporal( Json::objectValue );
    temporal["min_scenes"] = minScenes;
    entry["temporal"] = temporal;
    return entry;
}

Json::Value understandingWith( int bandCount, bool withSceneCount, int sceneCount = 0 )
{
    Json::Value understanding( Json::objectValue );
    understanding["band_count"] = bandCount;
    if ( withSceneCount )
        understanding["scene_count"] = sceneCount;
    return understanding;
}

bool blocked( const Json::Value &feasibility )
{
    for ( const Json::Value &whyNot : feasibility["why_not"] )
    {
        if ( !whyNot["code"].empty() && whyNot["code"].isConvertibleTo( Json::stringValue ) )
        {
            const std::string code = whyNot["code"].asString();
            if ( !code.empty() && code != "ok" )
                return true;
        }
    }
    return false;
}

} // namespace

TEST_CASE( "F-S-agent-harness-01-01: band_count never doubles as scene_count",
           "[agent][swarm_p2][harness]" )
{
    // Master behavior (red): with scene_count absent, band_count (13) is read
    // as the scene count, so one multi-band scene satisfies min_scenes=12 and
    // feasibility passes. Fixed behavior: no scenes known -> the temporal
    // demand blocks (scene_count 0 or 1 < 12), band_count is irrelevant.
    const Json::Value feasibility =
        evaluateFeasibility( temporalCapability( 12 ),
                             understandingWith( 13, /*withSceneCount=*/false ) );
    INFO( "feasibility = " << feasibility.toStyledString() );
    CHECK( blocked( feasibility ) );

    // The honest supply-side signal still passes when scenes really exist.
    const Json::Value supplied = evaluateFeasibility(
        temporalCapability( 12 ), understandingWith( 13, true, 14 ) );
    CHECK( !blocked( supplied ) );

    // A genuine single-scene dataset stays blocked.
    const Json::Value single = evaluateFeasibility(
        temporalCapability( 12 ), understandingWith( 1, true, 1 ) );
    CHECK( blocked( single ) );
}

TEST_CASE( "F-S-agent-harness-04-01: tool_manifest paging advances by exactly one offset",
           "[agent][swarm_p2][harness]" )
{
    registerHarnessTools(); // idempotent
    auto manifestTool = sicnu::agent::spatial_tools::SpatialToolRegistry::instance().find(
        "harness:tool_manifest" );
    REQUIRE( manifestTool.has_value() );

    auto &catalog = sicnu::agent::tool_catalog::AgentToolCatalog::instance();
    const int total = static_cast<int>( catalog.listTools().size() );
    REQUIRE( total >= 2 ); // the catalog bootstraps its builtin providers

    Json::Value page0( Json::objectValue );
    page0["limit"] = 2;
    page0["offset"] = 0;
    const Json::Value result0 = ( *manifestTool )->execute( page0 ).output;
    REQUIRE( result0.isObject() );
    REQUIRE( result0["items"].isArray() );
    CHECK( static_cast<int>( result0["items"].size() ) == 2 );
    CHECK( result0["total"].asInt() == total );

    // Master behavior (red): the offset is applied twice — page 1 of size 2
    // over a >=2-tool catalog comes back EMPTY. Fixed behavior: exactly the
    // next two entries, ordered, with next_offset pointing at 4.
    Json::Value page1( Json::objectValue );
    page1["limit"] = 2;
    page1["offset"] = 2;
    const Json::Value result1 = ( *manifestTool )->execute( page1 ).output;
    CHECK( result1["items"].isArray() );
    INFO( "page1 = " << result1.toStyledString() );
    CHECK( static_cast<int>( result1["items"].size() ) == 2 );
    CHECK( result1["total"].asInt() == total );
    CHECK( result1["next_offset"].asInt() == ( total > 4 ? 4 : -1 ) );

    // Page order is stable: page 1 must not repeat page 0's entries.
    if ( result1["items"].size() == 2 )
    {
        const std::string firstOfPage1 = result1["items"][0]["tool_id"].asString();
        for ( int i = 0; i < static_cast<int>( result0["items"].size() ); ++i )
            CHECK( result0["items"][i]["tool_id"].asString() != firstOfPage1 );
    }
}

TEST_CASE( "F-S-agent-harness-06-03: cartography deliverable tools are not read_only",
           "[agent][swarm_p2][harness]" )
{
    // Master behavior (red): produce/export are absent from the risk table,
    // so riskClassForToolId degrades to read-only and the manifest reports
    // side_effects=false / idempotent=true for tools that write deliverable
    // files. Fixed behavior: classified as artifact-creating mutations.
    CHECK( riskClassForToolId( "cartography:produce" ) !=
           risk_classes::kReadOnly );
    CHECK( riskClassForToolId( "cartography:export" ) != risk_classes::kReadOnly );
    CHECK( riskClassForToolId( "cartography:produce" ) ==
           risk_classes::kCreatesArtifact );
    CHECK( riskClassForToolId( "cartography:export" ) ==
           risk_classes::kCreatesArtifact );
}
