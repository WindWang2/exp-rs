// test_operators_swarm_p2_schema.cpp — regression case for the sam operator
// schema P2 finding (issue #2159, goal-01 R4):
//   F-S-operators-rs-07-01 — rs:sam_classify declares `bands` as an integer
//                     while parseBands() reads an array; a schema-validating
//                     agent's band selection was silently ignored.
#include <catch2/catch_test_macros.hpp>

#include "operators/framework/rs_operator_registry.h"
#include "operators/framework/rs_schema.h"

#include <json/json.h>

#include <memory>

TEST_CASE( "F-S-operators-rs-07-01: sam bands parameter declares the array shape parseBands reads",
           "[operators][swarm_p2][schema]" )
{
    auto op = sicnu::operators::RSOperatorRegistry::instance().create( "rs:sam_classify" );
    REQUIRE( op != nullptr );
    const Json::Value schema = op->schema();
    const Json::Value &bands = schema["properties"]["bands"];
    INFO( "bands schema = " << bands.toStyledString() );

    // Master behavior (red): type is "integer" — parseBands() only consumes an
    // array, so a contract-conforming caller could never select bands.
    // Fixed: the declaration matches the reader.
    CHECK( bands.isObject() );
    CHECK( bands["type"].asString() == "array" );
    CHECK( bands["items"]["type"].asString() == "integer" );
}

TEST_CASE( "F-S-operators-rs-06-01: quality_mosaic declares the shapes run() reads",
           "[operators][swarm_p2][schema]" )
{
    auto op = sicnu::operators::RSOperatorRegistry::instance().create( "rs:quality_mosaic" );
    REQUIRE( op != nullptr );
    const Json::Value schema = op->schema();
    const Json::Value &props = schema["properties"];
    // Master behavior (red): balancing/seamline/blending/qualityWeights are
    // declared "string" while run() reads objects; provenance is "string"
    // while run() reads a bool; overviews is "string" while run() reads an
    // integer array. A schema-validating caller could never enable them.
    CHECK( props["balancing"]["type"].asString() == "object" );
    CHECK( props["seamline"]["type"].asString() == "object" );
    CHECK( props["blending"]["type"].asString() == "object" );
    CHECK( props["qualityWeights"]["type"].asString() == "object" );
    CHECK( props["provenance"]["type"].asString() == "boolean" );
    CHECK( props["provenance"]["default"].isBool() );
    CHECK( props["provenance"]["default"].asBool() == true );
    CHECK( props["overviews"]["type"].asString() == "array" );
    CHECK( props["overviews"]["items"]["type"].asString() == "integer" );
    REQUIRE( props["overviews"]["default"].isArray() );
    REQUIRE( props["overviews"]["default"].size() == 3 );
    CHECK( props["overviews"]["default"][0].asInt() == 2 );
    CHECK( props["overviews"]["default"][1].asInt() == 4 );
    CHECK( props["overviews"]["default"][2].asInt() == 8 );
}

TEST_CASE( "F-S-agent-cartography-01-01: every registered operator stamps a canonical determinism grade",
           "[operators][swarm_p2][schema]" )
{
    // Master behavior (red): cartography:produce returns "bit_exact" while
    // the stamp vocabulary is bit-exact|tolerance — stampDeterminismGrade
    // throws and the operator has no MCP schema at all. Fixed: every
    // registered operator carries a grade the stamp accepts.
    auto &registry = sicnu::operators::RSOperatorRegistry::instance();
    const auto names = registry.operatorNames();
    REQUIRE( !names.empty() );
    for ( const std::string &name : names )
    {
        auto op = registry.create( name );
        REQUIRE( op != nullptr );
        Json::Value root( Json::objectValue );
        INFO( "operator " << name << " grade=" << op->determinismGrade() );
        CHECK_NOTHROW( sicnu::operators::schema::stampDeterminismGrade(
            root, op->determinismGrade() ) );
    }
}

TEST_CASE( "F-S-operators-io-01-02: fabric operators declare the nested query intent they read",
           "[operators][swarm_p2][schema]" )
{
    // fabricIntentFromJson reads a nested "query" object (bbox, collections,
    // ids, sensors, …); none of the four fabric schemas declared it, so a
    // schema-validating caller's filters vanished silently.
    auto &registry = sicnu::operators::RSOperatorRegistry::instance();
    int checked = 0;
    for ( const std::string &name : registry.operatorNames() )
    {
        if ( name.rfind( "io:", 0 ) != 0 )
            continue;
        auto op = registry.create( name );
        REQUIRE( op != nullptr );
        const Json::Value schema = op->schema();
        const Json::Value &props = schema["properties"];
        if ( !props.isMember( "catalog" ) )
            continue; // not a fabric intent operator
        ++checked;
        INFO( "operator " << name );
        REQUIRE( props.isMember( "query" ) );
        CHECK( props["query"]["type"].asString() == "object" );
    }
    CHECK( checked >= 4 );
}
