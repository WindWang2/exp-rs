// tests/test_run_record.cpp — GOAL 04 WP A: sicnu.run-record/1 model
// semantics: JSON round trip with millisecond-precision timestamps written
// as double and read back to qint64 (governance-DB precedent #51), malformed
// input rejection, surface vocabulary + source-tag mapping, parameter
// sanitization (path → basename, credential redaction, bounded text), log
// tail bounding and committed-output counting.
#include <catch2/catch_test_macros.hpp>

#include "processing/framework/run_record.h"

#include <json/json.h>

#include <algorithm>
#include <string>
#include <vector>

using sicnu::run_history::RunParamValue;
using sicnu::run_history::RunRecord;
using sicnu::run_history::RunSurface;

namespace
{

RunRecord sampleRecord()
{
    RunRecord record;
    record.executionId = "task-42";
    record.algorithmId = "rs:ndvi";
    record.paramSummary = {
        { "input", "string", "scene.tif" },
        { "threshold", "number", "0.35" },
    };
    record.status = "completed";
    record.startedAtMs = 1766220000123LL;
    record.finishedAtMs = 1766220019787LL;
    record.outputCount = 2;
    record.parentExecutionIds = { "task-41" };
    record.surface = RunSurface::Pi;
    record.pinnedAtMs = 1766220100000LL;
    record.logTail = "line-1\nline-2";
    record.metrics = Json::Value( Json::objectValue );
    record.metrics["elapsedMs"] = 19.6;
    return record;
}

} // namespace

TEST_CASE( "RunRecord JSON round trip preserves every field exactly",
           "[run_history][record]" )
{
    const RunRecord record = sampleRecord();
    const Json::Value json = record.toJson();

    REQUIRE( json["schema"].asString() == "sicnu.run-record/1" );
    REQUIRE( RunRecord::schemaName() == "sicnu.run-record/1" );

    const std::optional<RunRecord> decoded = RunRecord::fromJson( json );
    REQUIRE( decoded.has_value() );
    REQUIRE( decoded->executionId == "task-42" );
    REQUIRE( decoded->algorithmId == "rs:ndvi" );
    REQUIRE( decoded->paramSummary.size() == 2 );
    REQUIRE( decoded->paramSummary[0].name == "input" );
    REQUIRE( decoded->paramSummary[0].type == "string" );
    REQUIRE( decoded->paramSummary[0].value == "scene.tif" );
    REQUIRE( decoded->paramSummary[1].type == "number" );
    REQUIRE( decoded->status == "completed" );
    // Millisecond precision round trip — the #51 regression guard.
    REQUIRE( decoded->startedAtMs == 1766220000123LL );
    REQUIRE( decoded->finishedAtMs == 1766220019787LL );
    REQUIRE( decoded->outputCount == 2 );
    REQUIRE( decoded->parentExecutionIds == std::vector<std::string>{ "task-41" } );
    REQUIRE( decoded->surface == RunSurface::Pi );
    REQUIRE( decoded->pinnedAtMs == 1766220100000LL );
    REQUIRE( decoded->logTail == "line-1\nline-2" );
    REQUIRE( decoded->metrics["elapsedMs"].asDouble() == 19.6 );
}

TEST_CASE( "Epoch-ms timestamps are written as JSON doubles and read back to qint64",
           "[run_history][record][ms]" )
{
    const long long ms = 1766220000123LL; // beyond 2^31 — the #51 zeroing range
    const Json::Value encoded = sicnu::run_history::epochMsToJson( ms );
    REQUIRE( encoded.isDouble() );
    REQUIRE( encoded.asDouble() == static_cast<double>( ms ) );
    REQUIRE( sicnu::run_history::jsonToEpochMs( encoded ) == ms );

    // The record codec keeps the same convention.
    RunRecord record = sampleRecord();
    const Json::Value json = record.toJson();
    REQUIRE( json["startedAtMs"].isDouble() );
    REQUIRE( json["startedAtMs"].asInt64() == ms );

    // Non-numeric / null payloads degrade to 0 instead of throwing.
    REQUIRE( sicnu::run_history::jsonToEpochMs( Json::Value() ) == 0 );
    REQUIRE( sicnu::run_history::jsonToEpochMs( Json::Value( "x" ) ) == 0 );
}

TEST_CASE( "RunRecord::fromJson rejects malformed input", "[run_history][record]" )
{
    const Json::Value good = sampleRecord().toJson();

    Json::Value missingExecution = good;
    missingExecution["executionId"] = "";
    REQUIRE_FALSE( RunRecord::fromJson( missingExecution ).has_value() );

    Json::Value missingAlgorithm = good;
    missingAlgorithm.removeMember( "algorithmId" );
    REQUIRE_FALSE( RunRecord::fromJson( missingAlgorithm ).has_value() );

    Json::Value missingStatus = good;
    missingStatus.removeMember( "status" );
    REQUIRE_FALSE( RunRecord::fromJson( missingStatus ).has_value() );

    Json::Value badSurface = good;
    badSurface["surface"] = "web";
    REQUIRE_FALSE( RunRecord::fromJson( badSurface ).has_value() );

    Json::Value badParam = good;
    badParam["paramSummary"][0]["value"] = 7;
    REQUIRE_FALSE( RunRecord::fromJson( badParam ).has_value() );

    Json::Value badParent = good;
    badParent["parentExecutionIds"][0] = 41;
    REQUIRE_FALSE( RunRecord::fromJson( badParent ).has_value() );

    REQUIRE_FALSE( RunRecord::fromJson( Json::Value( Json::arrayValue ) ).has_value() );

    // Optional fields default sanely when absent.
    Json::Value minimal = good;
    minimal.removeMember( "startedAtMs" );
    minimal.removeMember( "finishedAtMs" );
    minimal.removeMember( "pinnedAtMs" );
    minimal.removeMember( "logTail" );
    minimal.removeMember( "metrics" );
    const std::optional<RunRecord> decoded = RunRecord::fromJson( minimal );
    REQUIRE( decoded.has_value() );
    REQUIRE( decoded->startedAtMs == 0 );
    REQUIRE( decoded->finishedAtMs == 0 );
    REQUIRE( decoded->pinnedAtMs == 0 );
    REQUIRE( decoded->logTail.empty() );
    REQUIRE( decoded->metrics.isObject() );
}

TEST_CASE( "Surface vocabulary and source-tag mapping (DECISIONS D-08)",
           "[run_history][surface]" )
{
    REQUIRE( sicnu::run_history::runSurfaceName( RunSurface::Gui ) == "gui" );
    REQUIRE( sicnu::run_history::runSurfaceName( RunSurface::Cli ) == "cli" );
    REQUIRE( sicnu::run_history::runSurfaceName( RunSurface::Mcp ) == "mcp" );
    REQUIRE( sicnu::run_history::runSurfaceName( RunSurface::Pi ) == "pi" );

    REQUIRE( sicnu::run_history::runSurfaceFromName( "gui" ) == RunSurface::Gui );
    REQUIRE( sicnu::run_history::runSurfaceFromName( "cli" ) == RunSurface::Cli );
    REQUIRE( sicnu::run_history::runSurfaceFromName( "mcp" ) == RunSurface::Mcp );
    REQUIRE( sicnu::run_history::runSurfaceFromName( "pi" ) == RunSurface::Pi );
    REQUIRE_FALSE( sicnu::run_history::runSurfaceFromName( "agent" ).has_value() );
    REQUIRE_FALSE( sicnu::run_history::runSurfaceFromName( "" ).has_value() );

    // Interactive tags → Gui.
    for ( const char *tag : { "gui", "ui", "dialog", "toolbox", "task_panel",
                              "module", "guided_lab", "app", "workflow",
                              "plane", "dispatcher", "" } )
        REQUIRE( sicnu::run_history::runSurfaceFromSourceTag( tag ) == RunSurface::Gui );
    // CLI surface.
    REQUIRE( sicnu::run_history::runSurfaceFromSourceTag( "cli" ) == RunSurface::Cli );
    // MCP surface.
    REQUIRE( sicnu::run_history::runSurfaceFromSourceTag( "mcp" ) == RunSurface::Mcp );
    // Copilot-mediated (AgentToolHost "agent", embedded runtime "pi") → Pi.
    REQUIRE( sicnu::run_history::runSurfaceFromSourceTag( "agent" ) == RunSurface::Pi );
    REQUIRE( sicnu::run_history::runSurfaceFromSourceTag( "pi" ) == RunSurface::Pi );
    REQUIRE( sicnu::run_history::runSurfaceFromSourceTag( "MCP" ) == RunSurface::Mcp );
}

TEST_CASE( "Parameter sanitization: paths to basename, credentials redacted, text bounded",
           "[run_history][sanitize]" )
{
    using sicnu::run_history::isCredentialLikeKey;
    using sicnu::run_history::sanitizeParamText;

    // Path-like values keep only the filename (GOAL autonomy default 1).
    REQUIRE( sanitizeParamText( "/home/kevin/data/scene.tif" ) == "scene.tif" );
    REQUIRE( sanitizeParamText( "C:\\Users\\kevin\\out\\result.png" ) == "result.png" );
    REQUIRE( sanitizeParamText( "relative/dir/model.onnx" ) == "model.onnx" );
    // Non-path text is unchanged (and long text bounded).
    REQUIRE( sanitizeParamText( "0.35" ) == "0.35" );
    REQUIRE( sanitizeParamText( "Landsat-8 band combination" )
             == "Landsat-8 band combination" );

    // Credential-like keys.
    REQUIRE( isCredentialLikeKey( "api_key" ) );
    REQUIRE( isCredentialLikeKey( "APIKey" ) );
    REQUIRE( isCredentialLikeKey( "accessToken" ) );
    REQUIRE( isCredentialLikeKey( "user_password" ) );
    REQUIRE_FALSE( isCredentialLikeKey( "author" ) );
    REQUIRE_FALSE( isCredentialLikeKey( "threshold" ) );

    const Json::Value params = [&]
    {
        Json::Value p( Json::objectValue );
        p["input"] = "/home/kevin/data/scene.tif";
        p["api_key"] = "sk-live-abcdef123456";
        p["threshold"] = 0.35;
        p["enabled"] = true;
        p["notes"] = Json::Value( Json::nullValue );
        p["bands"] = Json::Value( Json::arrayValue );
        p["bands"][0] = "red";
        p["bands"][1] = "nir";
        p["roi"] = Json::Value( Json::objectValue );
        p["roi"]["x"] = 1;
        return p;
    }();

    const std::vector<RunParamValue> summary = sicnu::run_history::sanitizeParamSummary( params );
    REQUIRE( summary.size() == 7 );
    // jsoncpp's getMemberNames() yields members in sorted order.
    REQUIRE( summary[0].name == "api_key" );
    REQUIRE( summary[0].value == "[redacted]" );
    REQUIRE( summary[1].name == "bands" );
    REQUIRE( summary[1].type == "array" );
    REQUIRE( summary[1].value == "[array:2]" );
    REQUIRE( summary[2].name == "enabled" );
    REQUIRE( summary[2].type == "boolean" );
    REQUIRE( summary[2].value == "true" );
    REQUIRE( summary[3].name == "input" );
    REQUIRE( summary[3].type == "string" );
    REQUIRE( summary[3].value == "scene.tif" );
    REQUIRE( summary[4].name == "notes" );
    REQUIRE( summary[4].type == "null" );
    REQUIRE( summary[4].value == "(null)" );
    REQUIRE( summary[5].name == "roi" );
    REQUIRE( summary[5].type == "object" );
    REQUIRE( summary[5].value == "[object]" );
    REQUIRE( summary[6].name == "threshold" );
    REQUIRE( summary[6].type == "number" );
    REQUIRE( summary[6].value == "0.35" );

    // Bounded text: a very long value is cut to kMaxParamTextLength with an
    // ellipsis marker; no credential value ever survives in any form.
    std::string longValue( 1000, 'x' );
    REQUIRE( sanitizeParamText( longValue ).size()
             == sicnu::run_history::kMaxParamTextLength );
    REQUIRE( sanitizeParamText( longValue ).ends_with( "..." ) );
}

TEST_CASE( "Log tail keeps the last 200 lines", "[run_history][logtail]" )
{
    using sicnu::run_history::joinLogTail;
    using sicnu::run_history::kLogTailMaxLines;

    std::vector<std::string> lines;
    for ( int i = 1; i <= 250; ++i )
        lines.push_back( "line-" + std::to_string( i ) );

    const std::string tail = joinLogTail( lines );
    const size_t linesInTail =
        static_cast<size_t>( std::count( tail.begin(), tail.end(), '\n' ) ) + 1;
    REQUIRE( linesInTail == kLogTailMaxLines );
    REQUIRE( tail.starts_with( "line-51\n" ) );   // 250 - 200 + 1
    REQUIRE( tail.ends_with( "\nline-250" ) );

    // Fewer lines than the cap → unchanged, joined with '\n'.
    REQUIRE( joinLogTail( { "a", "b" } ) == "a\nb" );
    REQUIRE( joinLogTail( {} ).empty() );
}

TEST_CASE( "Committed-output counting from terminal payloads",
           "[run_history][outputs]" )
{
    using sicnu::run_history::countCommittedOutputs;

    REQUIRE( countCommittedOutputs( Json::Value() ) == 0 );
    REQUIRE( countCommittedOutputs( Json::Value( Json::objectValue ) ) == 0 );

    Json::Value committed( Json::objectValue );
    committed["assetId"] = "asset-9";
    REQUIRE( countCommittedOutputs( committed ) == 1 );

    Json::Value arrayOutput( Json::objectValue );
    arrayOutput["output"][0] = "a";
    arrayOutput["output"][1] = "b";
    arrayOutput["output"][2] = "c";
    REQUIRE( countCommittedOutputs( arrayOutput ) == 3 );

    Json::Value idsOutput( Json::objectValue );
    idsOutput["output"]["assetIds"][0] = "a";
    idsOutput["output"]["assetIds"][1] = "b";
    REQUIRE( countCommittedOutputs( idsOutput ) == 2 );

    Json::Value emptyAsset( Json::objectValue );
    emptyAsset["assetId"] = "";
    REQUIRE( countCommittedOutputs( emptyAsset ) == 0 );
}
