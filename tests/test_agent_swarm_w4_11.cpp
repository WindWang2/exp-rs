// test_agent_swarm_w4_11.cpp — regression cases for agent harness / layout
// W4-11 self-developed production P3 findings. Ledger:
// .planning/issues-sweep-20261206/ledgers/W4-11.jsonl — the bracketed tag in
// each TEST_CASE name is the ledger row's test_case identity.
#include <catch2/catch_test_macros.hpp>
#include <json/json.h>

#include "agent/harness/harness_error.h"
#include "agent/harness/workflow_analysis.h"
#include "agent/harness/workflow_explain.h"
#include "agent/harness/workflow_facts.h"
#include "agent/harness/workflow_ir.h"
#include "data/execution_fingerprint.h"

#include <QByteArray>
#include <QString>

using namespace sicnu::agent::harness;

namespace
{

Json::Value minimalIrDocument()
{
    Json::Value doc( Json::objectValue );
    doc["kind"] = "workflow_ir";
    doc["schema_version"] = "1.0";
    doc["intent"] = "ndvi";
    Json::Value node( Json::objectValue );
    node["id"] = "n1";
    node["operator"] = "rs:ndvi";
    Json::Value nodes( Json::arrayValue );
    nodes.append( node );
    doc["nodes"] = nodes;
    return doc;
}

} // namespace

TEST_CASE( "workflow ir: readWorkflowIr never throws on type-confused documents [F-S-agent-harness-08-02]",
           "[agent][harness][w4-11]" )
{
    // jsoncpp asString() raises Json::LogicError on array/object values; the
    // reader contract is typed INVALID_PLAN errors, never exceptions.
    for ( const char *key : { "kind", "schema_version", "ir_id", "goal", "intent" } )
    {
        Json::Value doc = minimalIrDocument();
        Json::Value confused( Json::arrayValue );
        confused.append( 1 );
        doc[key] = confused;
        WorkflowIr ir;
        HarnessError error;
        REQUIRE_NOTHROW( readWorkflowIr( doc, ir, error ) );
    }

    // Node id / edge endpoints as objects must not throw either.
    {
        Json::Value doc = minimalIrDocument();
        Json::Value objectId( Json::objectValue );
        objectId["x"] = 1;
        doc["nodes"][0]["id"] = objectId;
        WorkflowIr ir;
        HarnessError error;
        REQUIRE_NOTHROW( readWorkflowIr( doc, ir, error ) );
    }

    // Mistyped expectations are typed read errors, not downstream throws.
    {
        Json::Value doc = minimalIrDocument();
        doc["expectations"]["max_ram_mb"] = "4096"; // string, not number
        WorkflowIr ir;
        HarnessError error;
        bool ok = false;
        REQUIRE_NOTHROW( ok = readWorkflowIr( doc, ir, error ) );
        REQUIRE( !ok );
    }
    {
        Json::Value doc = minimalIrDocument();
        doc["expectations"]["max_ram_mb"] = 4096; // correct type still reads
        WorkflowIr ir;
        HarnessError error;
        bool ok = false;
        REQUIRE_NOTHROW( ok = readWorkflowIr( doc, ir, error ) );
        REQUIRE( ok );
    }
}

TEST_CASE( "quality mask facts: no quality_masks key reports present as unknown, not observed [F-S-agent-harness-07-06]",
           "[agent][harness][w4-11]" )
{
    // A document with no quality_masks key at all: the probe must not claim
    // an observed absence of masks.
    Json::Value understanding( Json::objectValue );
    understanding["band_count"] = 4;
    const wfacts::QualityMaskFacts absent = wfacts::qualityMaskFacts( understanding );
    REQUIRE( !absent.present );
    REQUIRE( absent.toJson()["fact_status"]["present"].asString() == "unknown" );

    // A document declaring a valid mask: observed.
    Json::Value withMask( Json::objectValue );
    withMask["band_count"] = 4;
    Json::Value mask( Json::objectValue );
    mask["role"] = "cloud";
    mask["band"] = 4;
    withMask["quality_masks"].append( mask );
    const wfacts::QualityMaskFacts present = wfacts::qualityMaskFacts( withMask );
    REQUIRE( present.present );
    REQUIRE( present.toJson()["fact_status"]["present"].asString() == "observed" );
}

TEST_CASE( "resolution facts: an invalid extent is not an observed fact [R1-agent-P3-51]",
           "[agent][harness][w4-11]" )
{
    // An inverted extent (minX >= maxX) is contradictory data: it cannot
    // ground checks as an observed fact, though the payload still carries
    // extent.valid = false for diagnosis.
    Json::Value understanding( Json::objectValue );
    understanding["extent"]["minX"] = 10.0;
    understanding["extent"]["maxX"] = 5.0;
    understanding["extent"]["minY"] = 0.0;
    understanding["extent"]["maxY"] = 1.0;
    const wfacts::ResolutionFacts invalid = wfacts::spatialResolutionFacts( understanding );
    REQUIRE( invalid.extentPresent );
    REQUIRE( !invalid.extentValid );
    REQUIRE( invalid.toJson()["fact_status"]["extent"].asString() == "unknown" );

    Json::Value validDoc( Json::objectValue );
    validDoc["extent"]["minX"] = 5.0;
    validDoc["extent"]["maxX"] = 10.0;
    validDoc["extent"]["minY"] = 0.0;
    validDoc["extent"]["maxY"] = 1.0;
    const wfacts::ResolutionFacts valid = wfacts::spatialResolutionFacts( validDoc );
    REQUIRE( valid.extentValid );
    REQUIRE( valid.toJson()["fact_status"]["extent"].asString() == "observed" );
}

namespace
{

explain::ExplainRequest minimalExplainRequest( IrAnalysis &analysis )
{
    analysis.verdict = "ok";
    analysis.checks = Json::Value( Json::arrayValue );
    analysis.facts = Json::Value( Json::objectValue );
    analysis.factStatus = Json::Value( Json::objectValue );
    explain::ExplainRequest request;
    request.analysis = &analysis;
    return request;
}

} // namespace

TEST_CASE( "explain: a run error code without zh template does not produce an empty summary [F-S-agent-harness-07-03]",
           "[agent][harness][w4-11]" )
{
    IrAnalysis analysis;
    explain::ExplainRequest request = minimalExplainRequest( analysis );
    request.runErrorCode = "totally_unknown_run_error_code";
    const Json::Value doc = explain::explainDecisionChain( request );
    const std::string summary = doc["summary_zh"].asString();
    // The fallback embeds the raw code; the pre-fix shape glued an empty
    // template into the sentence ("运行失败：。" with nothing between).
    REQUIRE( summary.find( "totally_unknown_run_error_code" ) != std::string::npos );
}

TEST_CASE( "explain: clampZh truncates zh text on character boundaries [F-S-agent-harness-07-04]",
           "[agent][harness][w4-11]" )
{
    // kMaxTextChars is a CHARACTER budget. A long zh-only unknown error code
    // forces the fallback summary past the clamp; byte-counting used to cut
    // inside a multi-byte UTF-8 sequence (invalid output) around character
    // ~85 of pure zh text.
    IrAnalysis analysis;
    explain::ExplainRequest request = minimalExplainRequest( analysis );
    // 300 zh characters (900 UTF-8 bytes) as the code.
    std::string longCode;
    for ( int i = 0; i < 300; ++i )
        longCode += "失败";
    request.runErrorCode = longCode;
    const Json::Value doc = explain::explainDecisionChain( request );
    const QString summary = QString::fromStdString( doc["summary_zh"].asString() );
    // Valid UTF-8 round-trips without replacement characters; a mid-sequence
    // byte cut decodes to U+FFFD.
    REQUIRE( !summary.contains( QChar( 0xFFFD ) ) );
    // Clamped to the character budget, not left unclamped.
    REQUIRE( summary.size() <= explain::ExplainLimits::kMaxTextChars + 8 );
}

TEST_CASE( "explain: serialized_bytes equals the canonical size of the final document [R1-agent-P3-48]",
           "[agent][harness][w4-11]" )
{
    IrAnalysis analysis;
    explain::ExplainRequest request = minimalExplainRequest( analysis );
    request.runErrorCode = "some_run_error";
    const Json::Value doc = explain::explainDecisionChain( request );
    REQUIRE( doc.isMember( "serialized_bytes" ) );
    // The accounting fields are part of the measured document: measuring
    // before writing serialized_bytes under-reported every document.
    const QByteArray canonical = sicnu::data::canonicalizeJsonRfc8785( doc );
    REQUIRE( doc["serialized_bytes"].asInt() == static_cast<int>( canonical.size() ) );
}

TEST_CASE( "explain: analysis warnings never become causes [R1-agent-P3-49]",
           "[agent][harness][w4-11]" )
{
    IrAnalysis analysis;
    IrIssue warning;
    warning.code = "some_warning";
    warning.severity = "warning";
    warning.node = "n1";
    warning.message = "advisory only";
    analysis.issues.push_back( warning );
    explain::ExplainRequest request = minimalExplainRequest( analysis );
    const Json::Value doc = explain::explainDecisionChain( request );
    // Warnings are advisory and never explain outcomes.
    REQUIRE( doc.isMember( "causes" ) ); // TE-02-F05: no silent skip when causes absent
    REQUIRE( doc["causes"].isArray() );
    for ( const Json::Value &cause : doc["causes"] )
        CHECK( cause["code"].asString() != "some_warning" );
}
