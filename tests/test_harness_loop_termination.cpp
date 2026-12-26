// tests/test_harness_loop_termination.cpp — #2320 acceptance: the harness
// loop's three termination mechanisms, pinned end-to-end where they were
// previously zero-hit in tests/:
//
//   1. diagnose budget        — after kMaxDiagnoseAttempts actionable
//                               diagnoses the document says stop=true with
//                               "diagnose_budget_exhausted";
//   2. repeated-proposal stop — re-diagnosing an unchanged world yields
//                               stop=true with "repeated_error" instead of
//                               the same repair twice;
//   3. auto-resume bound      — a transient-class failure auto-resumes at
//                               most kMaxRepairAttempts times; the ledger
//                               refuses further attempts.
//
// Fixtures crib the coordinator vocabulary of test_workflow_run_coordinator
// (JobEngine pluggable executors + tracked pipelines driven to a terminal
// state). The budget test varies proposal signatures across diagnoses by
// rewriting the persisted verification sidecar of the succeeded step —
// verification failures feed proposals, so alternating the failing check
// code alternates the signature, exactly the production shape of "repair
// attempted, world changed, failed differently".
#include <filesystem>
#include <random>
#include <catch2/catch_test_macros.hpp>

#include <json/json.h>

#include <QCoreApplication>
#include <QDir>
#include <QTemporaryDir>

#include <atomic>
#include <memory>
#include <stdexcept>
#include <string>

#include "agent/harness/evidence.h"
#include "agent/harness/harness_verification.h"
#include "agent/spatial_tools/spatial_tool.h"
#include "jobs/job_engine.h"
#include "support/bounded_wait.h"
#include "workflow/workflow_run.h"
#include "workflow/workflow_run_coordinator.h"

using namespace sicnu::workflow;
using sicnu::agent::spatial_tools::SpatialToolRegistry;
using sicnu::agent::spatial_tools::SpatialToolResult;

namespace {

struct TerminationFixture
{
    QTemporaryDir checkpointDir;
    WorkflowRunCoordinator &coordinator = WorkflowRunCoordinator::instance();

    TerminationFixture()
    {
        int argc = 1;
        static char arg0[] = "test_harness_loop_termination";
        char *argv[] = { arg0, nullptr };
        if ( !QCoreApplication::instance() )
            new QCoreApplication( argc, argv );
        auto &engine = sicnu::jobs::JobEngine::instance();
        engine.shutdownForTests();
        engine.clearExecutors();
        engine.setMaxWorkers( 2 );
        coordinator.setCheckpointDirectory( checkpointDir.path() );
        if ( !SpatialToolRegistry::instance().find( "harness:diagnose_run" ) )
            SpatialToolRegistry::instance().registerBuiltinTools();
    }

    ~TerminationFixture()
    {
        auto &engine = sicnu::jobs::JobEngine::instance();
        engine.shutdownForTests();
        coordinator.shutdownForTests();
    }
};

/// Registers an executor for @a operatorId that always throws with
/// @a errorMessage — the pipeline step fails terminally with that text.
void registerFailingExecutor( const std::string &operatorId, const std::string &errorMessage )
{
    sicnu::jobs::JobEngine::instance().registerExecutor(
        operatorId,
        [errorMessage]( const sicnu::jobs::JobRequest &, sicnu::operators::RSOperatorContext & )
            -> Json::Value { throw std::runtime_error( errorMessage ); } );
}

/// Single-step pipeline whose only step runs @a operatorId.
std::string termScratchPrefix()
{
    struct ScratchRoot
    {
        std::string prefix;
        ScratchRoot()
        {
            const auto dir = std::filesystem::temp_directory_path() /
                ( "sicnu_harness_term_" + std::to_string( std::random_device{}() ) );
            std::error_code ec;
            std::filesystem::create_directories( dir, ec );
            prefix = dir.string() + "/";
        }
        ~ScratchRoot()
        {
            std::error_code ec;
            std::filesystem::remove_all( std::filesystem::path( prefix ).parent_path(), ec );
        }
    };
    static const ScratchRoot root; // TE-07-F10
    return root.prefix;
}

WorkflowDefinition singleStepDefinition( const std::string &prefix, const std::string &operatorId )
{
    WorkflowDefinition def;
    def.id = prefix + "_def";
    def.title = "Termination test pipeline";
    StepDef step;
    step.id = "only";
    step.title = "Only step";
    step.kind = StepKind::Operator;
    step.operatorId = operatorId;
    step.params["output"] = termScratchPrefix() + prefix + "_out.tif";
    def.steps.push_back( step );
    return def;
}

std::shared_ptr<WorkflowRun> waitTerminal( WorkflowRunCoordinator &coordinator, long pipelineId )
{
    std::shared_ptr<WorkflowRun> snapshot;
    REQUIRE( sicnu_test::waitUntil(
        [&] {
            snapshot = coordinator.runForPipeline( pipelineId );
            if ( !snapshot )
                return false;
            const auto state = snapshot->state();
            return state == WorkflowRunState::Completed || state == WorkflowRunState::Failed
                   || state == WorkflowRunState::Canceled;
        },
        30000, [] { return "pipeline reaches a terminal state"; } ) );
    return snapshot;
}

/// Drives a fresh failing pipeline to terminal Failed and returns its run id.
std::string makeFailedRun( TerminationFixture &fx, const std::string &prefix,
                           const std::string &errorMessage )
{
    registerFailingExecutor( prefix + ":fail", errorMessage );
    const long pipelineId =
        fx.coordinator.startTrackedPipeline( singleStepDefinition( prefix, prefix + ":fail" ),
                                             /*autoLoad=*/false );
    REQUIRE( pipelineId > 0 );
    const auto snapshot = waitTerminal( fx.coordinator, pipelineId );
    REQUIRE( snapshot != nullptr );
    REQUIRE( snapshot->state() == WorkflowRunState::Failed );
    return snapshot->runId();
}

SpatialToolResult diagnose( const std::string &runId )
{
    auto tool = SpatialToolRegistry::instance().find( "harness:diagnose_run" );
    REQUIRE( tool.has_value() );
    Json::Value input;
    input["run_id"] = runId;
    return ( *tool )->execute( input );
}

} // namespace

TEST_CASE( "diagnose of an unchanged world stops with repeated_error (#2320)",
           "[harness][termination][repeated]" )
{
    TerminationFixture fx;
    const std::string runId =
        makeFailedRun( fx, "termrepeat", "input dataset not found: missing.tif" );

    const SpatialToolResult first = diagnose( runId );
    REQUIRE( first.success );
    const Json::Value firstDiagnosis = first.output["diagnosis"];
    REQUIRE( firstDiagnosis["repair_proposals"].size() > 0 );
    CHECK( firstDiagnosis["stop"]["stop"].asBool() == false );

    const SpatialToolResult second = diagnose( runId );
    REQUIRE( second.success );
    const Json::Value stop = second.output["diagnosis"]["stop"];
    CHECK( stop["stop"].asBool() == true );
    CHECK( stop["reason"].asString() == "repeated_error" );
    // The refusal is typed and actionable — it names the loop-guard semantics.
    CHECK( stop["detail"].asString().find( "identical proposals" ) != std::string::npos );
}

TEST_CASE( "diagnose budget exhausts after five actionable rounds (#2320)",
           "[harness][termination][budget]" )
{
    TerminationFixture fx;
    // Two-step pipeline: the first step succeeds so its output path is
    // recorded on the run (the diagnose surface reads verification evidence
    // for recorded output paths); the second step fails terminally.
    const std::string prefix = "termbudget";
    sicnu::jobs::JobEngine::instance().registerExecutor(
        prefix + ":ok",
        [prefix]( const sicnu::jobs::JobRequest &, sicnu::operators::RSOperatorContext & ) {
            Json::Value r( Json::objectValue );
            r["output"] = termScratchPrefix() + prefix + "_first.tif";
            return r;
        } );
    registerFailingExecutor( prefix + ":fail", "input dataset not found: missing.tif" );
    WorkflowDefinition def;
    def.id = prefix + "_def";
    def.title = "Budget test pipeline";
    StepDef first;
    first.id = "first";
    first.title = "First";
    first.kind = StepKind::Operator;
    first.operatorId = prefix + ":ok";
    first.params["output"] = termScratchPrefix() + prefix + "_first.tif";
    StepDef second;
    second.id = "second";
    second.title = "Second";
    second.kind = StepKind::Operator;
    second.operatorId = prefix + ":fail";
    second.params["input"] = "$first.output";
    second.params["output"] = termScratchPrefix() + prefix + "_second.tif";
    StepConnection conn;
    conn.fromStepId = "first";
    conn.fromPort = "output";
    conn.toPort = "input";
    second.inputs.push_back( conn );
    def.steps.push_back( first );
    def.steps.push_back( second );
    const long pipelineId = fx.coordinator.startTrackedPipeline( def, /*autoLoad=*/false );
    REQUIRE( pipelineId > 0 );
    const auto snapshot = waitTerminal( fx.coordinator, pipelineId );
    REQUIRE( snapshot != nullptr );
    REQUIRE( snapshot->state() == WorkflowRunState::Failed );
    const std::string runId = snapshot->runId();

    // The world "changes" between rounds by rewriting the verification
    // sidecar of the first step's output: alternating the failing check code
    // alternates the proposal signature, so the repeated-error guard stays
    // silent and every round consumes one unit of budget — exactly the
    // production shape of repair-attempted-but-failed-differently.
    const std::string outputPath = termScratchPrefix() + prefix + "_first.tif";
    const char *codes[] = { sicnu::agent::harness::error_codes::kCrsMismatch,
                            sicnu::agent::harness::error_codes::kOutputInvalid };
    bool sawExhausted = false;
    for ( int round = 0; round < 7 && !sawExhausted; ++round )
    {
        sicnu::agent::harness::ArtifactVerification verification;
        verification.path = outputPath;
        verification.verdict = sicnu::agent::harness::Verdict::Fail;
        sicnu::agent::harness::VerificationCheck check;
        check.check = "round_check";
        check.passed = false;
        check.severity = "error";
        check.code = codes[round % 2];
        verification.checks.push_back( check );
        Json::Value runIdentity( Json::objectValue );
        runIdentity["run_id"] = runId;
        sicnu::agent::harness::VerificationExpectations expectations;
        sicnu::agent::harness::evidence::UncertaintyHarvest uncertainty;
        const auto written = sicnu::agent::harness::evidence::writeVerificationEvidence(
            outputPath, verification, expectations, runIdentity, uncertainty );
        REQUIRE( written.written );

        const SpatialToolResult result = diagnose( runId );
        REQUIRE( result.success );
        const Json::Value stop = result.output["diagnosis"]["stop"];
        INFO( "round " + std::to_string( round ) + " reason: " + stop["reason"].asString() );
        if ( stop["reason"].asString() == "diagnose_budget_exhausted" )
        {
            CHECK( stop["stop"].asBool() == true );
            sawExhausted = true;
        }
        else
        {
            // Budget still live: never a repetition stop — the signatures
            // alternated — and proposals remain actionable.
            CHECK( stop["reason"].asString() != "repeated_error" );
        }
    }
    CHECK( sawExhausted );
}

TEST_CASE( "auto-resume of a transient failure is bounded by the repair ledger (#2320)",
           "[harness][termination][autoresume]" )
{
    TerminationFixture fx;
    auto statusTool = SpatialToolRegistry::instance().find( "harness:run_status" );
    if ( !statusTool )
    {
        SpatialToolRegistry::instance().registerBuiltinTools();
        statusTool = SpatialToolRegistry::instance().find( "harness:run_status" );
    }
    REQUIRE( statusTool.has_value() );

    // Transient-class failure text ("transient" substring) — the auto-resume
    // policy fires on the failed run.
    const std::string runId =
        makeFailedRun( fx, "termresume", "transient IO hiccup while writing output" );

    // Each status call on the still-failed original run evaluates the
    // auto-resume policy: while the ledger has budget the attempt ordinal is
    // consumed and a resume fires (the resumed pipelines re-fail fast — the
    // executor always throws — but the ledger accounting is synchronous).
    // Once kMaxRepairAttempts (3) are consumed the policy goes silent: no
    // auto_resume key, and the attempt counter is pinned at the limit.
    // A fired resume is observable either way the document lands: when the
    // resumed run's snapshot is already registered the returned document is
    // the RESUMED run's, marked auto_resumed (the auto_resume key is
    // overwritten by the replacement); otherwise the original document keeps
    // its auto_resume retry object. Both mean "this call consumed one unit".
    int fires = 0;
    for ( int call = 0; call < 4; ++call )
    {
        Json::Value input;
        input["run_id"] = runId;
        const SpatialToolResult result = ( *statusTool )->execute( input );
        REQUIRE( result.success );
        const Json::Value &doc = result.output;
        const bool fired = doc.get( "auto_resumed", false ).asBool()
                           || ( doc.isMember( "auto_resume" ) && doc["auto_resume"].isObject() );
        if ( call < 3 )
        {
            CHECK( fired );
        }
        else
        {
            // Ledger exhausted at kMaxRepairAttempts (3): the policy goes
            // silent — no resume, no retry object — while the document still
            // honestly reports the drained budget.
            CHECK( !fired );
            CHECK( doc.get( "repair_attempts", 0 ).asInt() >= 3 );
        }
        // The resumed pipeline re-runs on a worker: let it fail before the
        // next poll. Until it does, the run id resolves to a Running pipeline
        // and the policy (correctly) stays silent — on a loaded host that
        // race dropped the third fire.
        if ( fired )
            waitTerminal( fx.coordinator, fx.coordinator.pipelineIdForRun( runId ) );
        fires += fired ? 1 : 0;
    }
    CHECK( fires == 3 );
}
