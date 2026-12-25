// tests/test_exprs_workflow_schema.cpp — public workflow schema v1 + builder
#include <catch2/catch_test_macros.hpp>
#include <stdexcept>

#include "exprs/workflow_builder.h"
#include "exprs/workflow_schema.h"

using namespace exprs;

namespace {
Json::Value parse( const std::string &json )
{
    Json::Value root;
    Json::Reader reader;
    reader.parse( json, root, false );
    return root;
}
} // namespace

TEST_CASE( "legacy documents without schema_version are accepted as v1", "[workflow][schema]" )
{
    const auto document = parse( R"({
        "id": "legacy", "title": "Legacy",
        "steps": [ { "id": "s1", "operator": "rs:ndvi", "params": {} } ]
    })" );
    PluginDiagnosticLog log;
    REQUIRE( workflowSchemaVersion( document, log ) == 1 );
    REQUIRE( validateWorkflowDocument( document, log ) );
}

TEST_CASE( "future schema versions are rejected with a diagnostic", "[workflow][schema]" )
{
    const auto document = parse( R"({
        "schema_version": 99, "id": "future", "title": "F",
        "steps": [ { "id": "s1", "operator": "rs:ndvi" } ]
    })" );
    PluginDiagnosticLog log;
    REQUIRE_FALSE( validateWorkflowDocument( document, log ) );
    REQUIRE( log.hasErrors() );
}

TEST_CASE( "structural problems are diagnosed", "[workflow][schema]" )
{
    PluginDiagnosticLog log;

    SECTION( "empty steps" )
    {
        const auto document = parse( R"({"schema_version":1,"id":"x","steps":[]})" );
        REQUIRE_FALSE( validateWorkflowDocument( document, log ) );
    }
    SECTION( "duplicate step ids" )
    {
        const auto document = parse( R"({
            "schema_version":1,"id":"x",
            "steps":[{"id":"s","operator":"rs:ndvi"},{"id":"s","operator":"rs:ndvi"}]
        })" );
        REQUIRE_FALSE( validateWorkflowDocument( document, log ) );
    }
    SECTION( "operator step without operator id" )
    {
        const auto document = parse( R"({
            "schema_version":1,"id":"x","steps":[{"id":"s"}]
        })" );
        REQUIRE_FALSE( validateWorkflowDocument( document, log ) );
    }
    SECTION( "params must be an object" )
    {
        const auto document = parse( R"({
            "schema_version":1,"id":"x","steps":[{"id":"s","operator":"rs:ndvi","params":[1]}]
        })" );
        REQUIRE_FALSE( validateWorkflowDocument( document, log ) );
    }
    SECTION( "wrong-typed step id fails typed instead of throwing (issue #1038)" )
    {
        const auto document = parse( R"({
            "schema_version":1,"id":"x","steps":[{"id":{},"operator":"rs:ndvi"}]
        })" );
        bool valid = true;
        REQUIRE_NOTHROW( valid = validateWorkflowDocument( document, log ) );
        REQUIRE_FALSE( valid );
        REQUIRE( log.hasErrors() );
    }
}

TEST_CASE( "builder produces valid public documents", "[workflow][builder]" )
{
    WorkflowBuilder builder( "lab.demo", "Demo workflow" );
    builder.addStep( "cal", "rs:radiometric_calibration" )
        .withParam( "input", "in.tif" )
        .withParam( "output", "cal.tif" )
        .withResourceEstimateMb( 1024 );
    builder.addStep( "ndvi", "rs:ndvi" )
        .withInput( "input", "$cal.output" )
        .withParam( "output", "ndvi.tif" );

    PluginDiagnosticLog log;
    const Json::Value document = builder.toValidatedJson( log );
    REQUIRE_FALSE( document.isNull() );
    REQUIRE( document["schema_version"].asInt() == kWorkflowSchemaVersion );
    REQUIRE( document["steps"].size() == 2 );
    REQUIRE( document["steps"][1]["inputs"][0]["source"].asString() == "$cal.output" );
}

TEST_CASE( "migration stamps the target version", "[workflow][schema]" )
{
    const auto document = parse( R"({
        "id": "legacy", "steps": [ { "id": "s1", "operator": "rs:ndvi" } ]
    })" );
    PluginDiagnosticLog log;
    const auto migrated = migrateWorkflowDocument( document, kWorkflowSchemaVersion, log );
    REQUIRE( migrated["schema_version"].asInt() == kWorkflowSchemaVersion );

    PluginDiagnosticLog downLog;
    REQUIRE( migrateWorkflowDocument( document, -1, downLog ).isNull() );
    REQUIRE( downLog.hasErrors() );
}

TEST_CASE( "a kept step builder survives later appends (_ocr_p1_2799)",
           "[workflow][builder][ocr_p1_2799]" )
{
    // #2799: the step builder used to store the jsoncpp array ELEMENT
    // pointer; the second addStep() reallocates the array and the kept
    // builder's pointer dangles — the next with*() call was a use-after-free
    // (crash, heap corruption, or a silently corrupted workflow document).
    // The builder now binds owner + index and re-resolves on every access.
    WorkflowBuilder builder( "lab.keep", "Kept builder" );
    auto first = builder.addStep( "a", "rs:ndvi" );
    builder.addStep( "b", "rs:ndvi" );
    first.withParam( "input", "in.tif" );
    first.withParam( "output", "out.tif" );
    first.withTitle( "NDVI step" );

    PluginDiagnosticLog log;
    const Json::Value document = builder.toValidatedJson( log );
    REQUIRE_FALSE( document.isNull() );
    REQUIRE( document["steps"].size() == 2 );
    // The late writes landed on step "a" through the re-resolved binding.
    REQUIRE( document["steps"][0]["id"].asString() == "a" );
    REQUIRE( document["steps"][0]["operator"].asString() == "rs:ndvi" );
    REQUIRE( document["steps"][0]["params"]["input"].asString() == "in.tif" );
    REQUIRE( document["steps"][0]["title"].asString() == "NDVI step" );
    // Step "b" was not touched by the kept builder.
    REQUIRE( document["steps"][1]["id"].asString() == "b" );
    REQUIRE_FALSE( document["steps"][1].isMember( "params" ) );
    REQUIRE_FALSE( document["steps"][1].isMember( "title" ) );
}

TEST_CASE( "a stale step builder never grows a reassigned steps array (_ocr_p1_2799)",
           "[workflow][builder][ocr_p1_2799]" )
{
    // R2-15: stepAt() indexing a smaller steps array with jsoncpp would
    // silently append null entries to reach mIndex, fabricating bogus steps
    // in the new owner's document.
    WorkflowBuilder builder( "lab.bounds", "Bounds" );
    auto first = builder.addStep( "a", "rs:ndvi" );
    first.withTitle( "first" );

    builder = WorkflowBuilder( "other", "Reassigned" );
    REQUIRE_THROWS_AS( first.withTitle( "stale" ), std::out_of_range );
    CHECK( builder.toJson()["steps"].size() == 0 );
}
