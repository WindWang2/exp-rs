// tests/test_mixed_swarm_w4_34.cpp — W4-34 mixed-domain regression lanes.
//
// Most cluster seams cross Qt shell code, persistence stores, Windows-only
// native code, and build-system policy. The sweep harness is intentionally
// source-contract based: each assertion names the exact production mechanism
// whose removal would reintroduce the defect, without depending on unregistered
// Qt/Windows linkage.
#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <sstream>
#include <string>

namespace
{

std::string readRepoText( const std::string &relativePath )
{
    std::ifstream in( ( std::filesystem::path( CMAKE_SOURCE_DIR ) / relativePath ).string(),
                      std::ios::binary );
    REQUIRE( in.good() );
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

void requireAll( const std::string &text, std::initializer_list<const char *> needles )
{
    for ( const char *needle : needles )
    {
        CAPTURE( needle );
        REQUIRE( text.find( needle ) != std::string::npos );
    }
}

} // namespace

TEST_CASE( "grader adapters refuse hostile member types and fold edges through an index [w4-34]",
           "[mixed][w4_34][grader]" )
{
    const std::string cpp = readRepoText( "src/grader/grader_adapters.cpp" );
    requireAll( cpp, {
        "optionalStringMemberStrict",
        "must be a string when present",
        "provenance node attributes must be an object when present",
        "artifactItemByNodeId",
        "unknown provenance edge kind",
        "copyNonEmptyStringStrict",
    } );
}

TEST_CASE( "grader rubric validation preserves mode semantics identity uniqueness and scale-aware weights [w4-34]",
           "[mixed][w4_34][grader]" )
{
    const std::string cpp = readRepoText( "src/grader/grader_types.cpp" );
    requireAll( cpp, {
        "metric.tolerance is not applicable to range mode",
        "metric.linearWindow is only applicable to at_least/at_most modes",
        "duplicate stage criterion evidenceKey",
        "duplicate requiredStages stageKey",
        "sumMatchesWithinScale",
        "forbidden hard constraints do not accept a fact gate",
        "positive finite points, and non-empty keyword groups",
    } );
}

TEST_CASE( "grader sequencing distinguishes proven inversion and student feedback is whitelisted [w4-34]",
           "[mixed][w4_34][grader]" )
{
    const std::string matcher = readRepoText( "src/grader/grader_matcher.cpp" );
    requireAll( matcher, {
        "sawValidInversion",
        "grader:stage-order-violated-elsewhere",
        "another timestamped record contradicts that order",
    } );

    const std::string render = readRepoText( "src/grader/grader_render.cpp" );
    requireAll( render, {
        "studentSafeExplanation",
        "teacher diagnostics and may name golden states",
        "cannot be judged from the submitted evidence yet",
    } );
}

TEST_CASE( "expression line edits validate for real and the builder parserError reports for real [w4-34]",
           "[mixed][w4_34][gui]" )
{
    const std::string cpp = readRepoText( "src/gui/antigravity_codeeditor_stubs.cpp" );
    requireAll( cpp, {
        "QgsExpression expression( expressionStr );",
        "expression.prepare( &context );",
        "return !expression.hasParserError();",
        // #2826: the frozen constant-false stub disabled the Field Calculator
        // for every input; the guard now pins the REAL-validation contract.
        "QgsExpression::checkExpression( text, &mExpressionContext, errorMessage )",
        // #2908 replaced the constant-true parserError stub with the real
        // QgsExpression::hasParserError() probe; pin the implementation — the
        // live data source, the definition and the verdict — so a regression
        // back to "always parser error" turns red.
        "property( \"_qgs_expression\" ).toString().trimmed()",
        "bool QgsExpressionBuilderWidget::parserError() const",
        "return exp.hasParserError();",
    } );
}

TEST_CASE( "help registries reject trailing garbage alias chains collisions and rescan schemas once [w4-34]",
           "[mixed][w4_34][help]" )
{
    const std::string store = readRepoText( "src/help/help_content_store.cpp" );
    requireAll( store, { "failIfExtra", "rejectDupKeys" } );

    const std::string bridge = readRepoText( "src/help/error_diagnostics_bridge.cpp" );
    requireAll( bridge, { "memo.revision != registry.revision()", "memo.revision = registry.revision()" } );

    const std::string registry = readRepoText( "src/help/help_registry.cpp" );
    requireAll( registry, {
        "alias target must be a descriptor, not another alias",
        "alias id is already the target of another alias",
        "is itself an alias",
    } );

    const std::string terminology = readRepoText( "src/help/terminology_provider.cpp" );
    requireAll( terminology, {
        "failIfExtra",
        "rejectDupKeys",
        "must be an array of strings",
        "terminology lookup key",
        "!m_index.contains",
    } );

    const std::string provider = readRepoText( "src/help/operator_help_provider.cpp" );
    requireAll( provider, {
        "parameterKnowledge",
        "value.isString() ? value.asString() : fallback",
        "if ( !prop.isObject() )",
        "prop[\"enum\"].isArray()",
        "prop[\"items\"].isObject()",
    } );
}

TEST_CASE( "job engine preserves terminal records submission ownership and transient child scheduling [w4-34]",
           "[mixed][w4_34][jobs]" )
{
    const std::string cpp = readRepoText( "src/jobs/job_engine.cpp" );
    requireAll( cpp, {
        "while ( m_jobs.count( id ) > 0 )",
        "Roll the submission back atomically",
        "!isTerminalState( it->second.state )",
        "no log update",
        "exclusiveDrainHold",
        "m_transientBacked.count( id ) == 0",
    } );
}

TEST_CASE( "lab session envelopes are strict roots surface scan errors and sequence claims are atomic [w4-34]",
           "[mixed][w4_34][lab]" )
{
    const std::string state = readRepoText( "src/lab/session_state.cpp" );
    requireAll( state, {
        "evidence must be an array",
        "params_subset must be an object",
    } );

    const std::string store = readRepoText( "src/lab/session_store.cpp" );
    requireAll( store, {
        "claimExclusiveUtf8",
        ".claim",
        "cannot inspect store root",
        "cannot scan store root",
        "cannot allocate a unique session sequence after retries",
    } );

    const std::string spec = readRepoText( "src/lab/spec_runtime.cpp" );
    requireAll( spec, {
        "^[a-z][a-z0-9_]*:[a-z0-9_]+$",
        "std::to_chars",
        "!std::isfinite( value )",
    } );
}

TEST_CASE( "lab pack discovery uses leaf names bounded reads and typed enumeration failures [w4-34]",
           "[mixed][w4_34][labpack]" )
{
    const std::string cpp = readRepoText( "src/lab_pack/lab_pack.cpp" );
    requireAll( cpp, {
        "u8( entry.filename() )",
        "kMaxPackBytes",
        "lab.pack_too_large",
        "cannot enumerate",
    } );
}

TEST_CASE( "windows volume broadcast handling has no impossible null path [w4-34]",
           "[mixed][w4_34][native]" )
{
    const std::string cpp = readRepoText( "src/native/win/qgswinnative.cpp" );
    REQUIRE( cpp.find( "if ( !pWindowsMessage->lParam )" ) != std::string::npos );
    REQUIRE( cpp.find( "if ( !broadcastVolume )" ) == std::string::npos );
}
