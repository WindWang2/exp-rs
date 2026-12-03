// test_agent_swarm_p2_mapspec.cpp — regression case for the mapspec P2
// finding (issue #2163, goal-01 R7):
//   F-S-agent-mapspec-01-01 — hiding the body page via page_if ran the page-0
//                     cleanup over DOCUMENT-level collections too: layers,
//                     symbols, constraints and source_notes carry no `page`
//                     field by design and were deleted with the page-0 items.
#include <catch2/catch_test_macros.hpp>
#include <json/json.h>

#include "agent/mapspec/mapspec.h"

TEST_CASE( "F-S-agent-mapspec-01-01: hiding the body page keeps document-level collections",
           "[agent][swarm_p2][mapspec]" )
{
    Json::Value spec( Json::objectValue );
    spec["version"] = "1.0";
    spec["page"]["page_if"] = "has(mode) and mode == 'dark'"; // context has no mode -> false

    // Document-level collections: entries carry no `page` member.
    Json::Value layer( Json::objectValue );
    layer["id"] = "l1";
    layer["type"] = "raster";
    spec["layers"].append( layer );
    Json::Value symbol( Json::objectValue );
    symbol["id"] = "s1";
    spec["symbols"].append( symbol );
    Json::Value constraint( Json::objectValue );
    constraint["id"] = "c1";
    spec["constraints"].append( constraint );

    // A genuinely page-0 item (titles are page-scoped).
    Json::Value title( Json::objectValue );
    title["id"] = "t1";
    title["text"] = "body";
    title["page"] = 0;
    spec["titles"].append( title );

    Json::Value context( Json::objectValue );
    std::vector<std::string> errors;
    const Json::Value ledger =
        sicnu::agent::mapspec::resolveMapSpecConditions( spec, context, &errors );

    INFO( "ledger = " << ledger.toStyledString() );
    // Master behavior (red): layers/symbols/constraints are emptied together
    // with the page-0 titles. Fixed: document-level collections survive.
    CHECK( spec["layers"].size() == 1 );
    CHECK( spec["symbols"].size() == 1 );
    CHECK( spec["constraints"].size() == 1 );
    CHECK( spec["titles"].size() == 0 );
}
