// tests/test_agent_ops_task_center_executor.cpp
#include <catch2/catch_test_macros.hpp>

#include "agent_loop/scientific_agent_session.h"
#include "agent_loop/fake_seams.h"
#include "agent_ops/task_center_executor.h"

#ifdef slots
#undef slots
#endif

#include "processing/framework/task_center.h"
#include "jobs/job_engine.h"
#include "runtime/observability/execution_telemetry.h"

#include <QCoreApplication>
#include <QThread>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using sicnu::TaskCenter;
using sicnu::TaskPriority;
using sicnu::TaskStatus;
using sicnu::LatencyClass;
using sicnu::agent_ops::TaskCenterExecutor;
using sicnu::agent_ops::ExecutionState::kRunning;
using sicnu::agent_ops::ExecutionState::kCompleted;
using sicnu::agent_ops::ExecutionState::kFailed;
using sicnu::agent_ops::ExecutionState::kCancelled;
using sicnu::agent_loop::PlanDraft;
using sicnu::agent_loop::ExecutionStart;
using sicnu::agent_loop::ExecutionOutcome;
using sicnu::runtime::observability::ExecutionTelemetry;
using sicnu::runtime::observability::Counter;

namespace {

void ensureApp()
{
    if ( QCoreApplication::instance() )
        return;
    static int argc = 1;
    static char appName[] = "test_agent_ops_task_center_executor";
    static char *argv[] = { appName, nullptr };
    new QCoreApplication( argc, argv );
}

struct TestCleaner {
    TestCleaner() {
        ensureApp();
        TaskCenter::instance().shutdownForTests();
        TaskCenter::instance().resetResourceProfileLimits();
        sicnu::jobs::JobEngine::instance().shutdownForTests();
        sicnu::jobs::JobEngine::instance().clearExecutors();
        ExecutionTelemetry::instance().clearEvents();
        // The mock operator follows the engine's cancellation protocol
        // (job_engine.h cancel() contract / RIO-10): a cooperative executor
        // that OBSERVES the cancel flag must unwind with the Cancelled
        // error — returning a value normally is "completed work", which the
        // engine correctly keeps Succeeded (a late cancel never rewrites
        // success). The old mock looped `while (!isCancelled())` and then
        // RETURNED, so every TC_CNC_* cancel case raced into a Succeeded
        // outcome (the #1812 "TaskCenter/ExecutionPlane cancellation
        // cluster" — root cause: fixture protocol violation, not a
        // state-machine bug). throwIfCancelled() makes the unwind immediate
        // and deterministic at the next 10 ms tick.
        sicnu::jobs::JobEngine::instance().registerExecutor( "mock:", []( const sicnu::jobs::JobRequest &, sicnu::operators::RSOperatorContext &ctx ) {
            for ( int i = 0; i < 200; ++i )
            {
                ctx.throwIfCancelled();
                std::this_thread::sleep_for( std::chrono::milliseconds( 10 ) );
            }
            return Json::Value();
        } );
    }
    ~TestCleaner() {
        TaskCenter::instance().shutdownForTests();
        TaskCenter::instance().resetResourceProfileLimits();
        sicnu::jobs::JobEngine::instance().shutdownForTests();
        sicnu::jobs::JobEngine::instance().clearExecutors();
        ExecutionTelemetry::instance().clearEvents();
    }
};

PlanDraft makeTestPlan( const std::string &planId = "p-001",
                        const std::string &operatorId = "mock:op" )
{
    PlanDraft plan;
    plan.planId = planId;
    plan.intent = "spectral_index";
    plan.valid = true;
    Json::Value step( Json::objectValue );
    step[ "id" ] = "step-1";
    step[ "operator_id" ] = operatorId;
    step[ "arguments" ] = Json::Value( Json::objectValue );
    step[ "arguments" ][ "index" ] = "NDVI";
    plan.steps.append( step );
    return plan;
}

struct HolderGate
{
    void waitForRelease( int index )
    {
        std::unique_lock<std::mutex> lock( m_mutex );
        m_cv.wait( lock, [&] { return m_releaseAll || m_releasedIndex == index; } );
    }

    void releaseOne( int index )
    {
        {
            std::lock_guard<std::mutex> lock( m_mutex );
            m_releasedIndex = index;
        }
        m_cv.notify_all();
    }

    void releaseAll()
    {
        {
            std::lock_guard<std::mutex> lock( m_mutex );
            m_releaseAll = true;
        }
        m_cv.notify_all();
    }

  private:
    std::mutex m_mutex;
    std::condition_variable m_cv;
    int m_releasedIndex = -1;
    bool m_releaseAll = false;
};

struct HolderGateAutoRelease
{
    explicit HolderGateAutoRelease( std::shared_ptr<HolderGate> gate )
        : gate( std::move( gate ) )
    {
    }
    ~HolderGateAutoRelease() { gate->releaseAll(); }

    std::shared_ptr<HolderGate> gate;
};

bool waitForTaskStatus( long taskId, TaskStatus status, std::chrono::milliseconds timeout )
{
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while ( std::chrono::steady_clock::now() < deadline )
    {
        const auto info = TaskCenter::instance().getTaskInfo( taskId );
        if ( info.status == status )
            return true;
        if ( sicnu::isTerminalStatus( info.status ) )
            return false;
        std::this_thread::sleep_for( std::chrono::milliseconds( 5 ) );
    }
    return false;
}

bool waitForTasksTerminal( const std::vector<long> &taskIds, std::chrono::milliseconds timeout )
{
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while ( std::chrono::steady_clock::now() < deadline )
    {
        bool allTerminal = true;
        for ( const long taskId : taskIds )
            allTerminal &= sicnu::isTerminalStatus( TaskCenter::instance().getTaskInfo( taskId ).status );
        if ( allTerminal )
            return true;
        std::this_thread::sleep_for( std::chrono::milliseconds( 5 ) );
    }
    return false;
}

/// Saturates the real TaskCenter with two cooperative holder jobs, queues the
/// first-submitted candidate before the expected winner, then opens exactly
/// one slot. The second holder keeps every other slot occupied, so the first
/// executor start order is the scheduler's real ready-heap decision.
void exerciseRealSchedulingOrder( const std::string &firstSource, TaskPriority firstPriority,
                                  LatencyClass firstLane, const std::string &winnerSource,
                                  TaskPriority winnerPriority, LatencyClass winnerLane )
{
    auto &center = TaskCenter::instance();
    center.setGlobalConcurrencyLimit( 2 );

    auto gate = std::make_shared<HolderGate>();
    HolderGateAutoRelease releaseOnExit( gate );
    std::vector<long> holderIds;
    for ( int i = 0; i < 2; ++i )
    {
        sicnu::jobs::JobRequest request;
        request.algorithmId = "mock:scheduling_holder";
        request.title = "scheduling holder";
        request.source = "batch";
        request.params["holder"] = i;
        const long taskId = center.submitJob(
            request,
            [ gate, i ]( const sicnu::jobs::JobRequest &, sicnu::operators::RSOperatorContext & ) {
                gate->waitForRelease( i );
                return Json::Value( Json::objectValue );
            },
            {}, false, TaskPriority::Low );
        REQUIRE( taskId > 0 );
        holderIds.push_back( taskId );
    }
    for ( const long taskId : holderIds )
        REQUIRE( waitForTaskStatus( taskId, TaskStatus::Running, std::chrono::milliseconds( 5000 ) ) );

    const auto startSequence = std::make_shared<std::atomic<int>>( 0 );
    const auto firstStartOrder = std::make_shared<std::atomic<int>>( 0 );
    const auto winnerStartOrder = std::make_shared<std::atomic<int>>( 0 );

    sicnu::jobs::JobRequest firstRequest;
    firstRequest.algorithmId = "mock:scheduling_first";
    firstRequest.title = "first queued candidate";
    firstRequest.source = firstSource;
    const long firstId = center.submitJob(
        firstRequest,
        [ startSequence, firstStartOrder ]( const sicnu::jobs::JobRequest &, sicnu::operators::RSOperatorContext & ) {
            firstStartOrder->store( startSequence->fetch_add( 1 ) + 1 );
            return Json::Value( Json::objectValue );
        },
        {}, false, firstPriority );
    REQUIRE( firstId > 0 );

    sicnu::jobs::JobRequest winnerRequest;
    winnerRequest.algorithmId = "mock:scheduling_winner";
    winnerRequest.title = "expected winner candidate";
    winnerRequest.source = winnerSource;
    const long winnerId = center.submitJob(
        winnerRequest,
        [ startSequence, winnerStartOrder ]( const sicnu::jobs::JobRequest &, sicnu::operators::RSOperatorContext & ) {
            winnerStartOrder->store( startSequence->fetch_add( 1 ) + 1 );
            return Json::Value( Json::objectValue );
        },
        {}, false, winnerPriority );
    REQUIRE( winnerId > 0 );

    CHECK( center.getTaskInfo( firstId ).latencyClass == firstLane );
    CHECK( center.getTaskInfo( winnerId ).latencyClass == winnerLane );
    REQUIRE( center.getTaskInfo( firstId ).status != TaskStatus::Running );
    REQUIRE( center.getTaskInfo( firstId ).status != TaskStatus::Dispatching );
    REQUIRE( center.getTaskInfo( winnerId ).status != TaskStatus::Running );
    REQUIRE( center.getTaskInfo( winnerId ).status != TaskStatus::Dispatching );

    gate->releaseOne( 0 );

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds( 5000 );
    while ( std::chrono::steady_clock::now() < deadline
            && firstStartOrder->load() == 0 && winnerStartOrder->load() == 0 )
    {
        std::this_thread::sleep_for( std::chrono::milliseconds( 5 ) );
    }

    const int firstOrder = firstStartOrder->load();
    const int winnerOrder = winnerStartOrder->load();
    INFO( "first queued start order: " << firstOrder << "; expected winner start order: " << winnerOrder );
    CHECK( winnerOrder > 0 );
    CHECK( ( firstOrder == 0 || winnerOrder < firstOrder ) );

    gate->releaseAll();
    std::vector<long> allIds = holderIds;
    allIds.push_back( firstId );
    allIds.push_back( winnerId );
    CHECK( waitForTasksTerminal( allIds, std::chrono::milliseconds( 5000 ) ) );
}

} // namespace

// ===========================================================================
// Tier 1.1: Post-R7 Typed Admission Refusals
// ===========================================================================

TEST_CASE( "TC_ADM_01_QueueCapacityRefusal", "[agent_ops][admission][refusal]" )
{
    TestCleaner cleaner;
    TaskCenter::instance().setMaxPendingTasks( 1 );

    const long dummyId = TaskCenter::instance().enqueueTask( QStringLiteral( "mock:held" ), QVariantMap() );
    REQUIRE( dummyId > 0 );
    REQUIRE( TaskCenter::instance().pendingTaskCount() == 1 );

    TaskCenterExecutor executor;
    const PlanDraft plan = makeTestPlan();
    const ExecutionStart start = executor.begin( plan );

    CHECK_FALSE( start.started );
    CHECK( start.runId.empty() );
    CHECK( start.error == "ADMISSION_REFUSED: QUEUE_SATURATED" );
}

TEST_CASE( "TC_ADM_02_ShutdownStateRefusal", "[agent_ops][admission][refusal]" )
{
    TestCleaner cleaner;
    TaskCenter::instance().shutdown();

    TaskCenterExecutor executor;
    const PlanDraft plan = makeTestPlan();
    const ExecutionStart start = executor.begin( plan );

    CHECK_FALSE( start.started );
    CHECK( start.runId.empty() );
    CHECK( start.error == "ADMISSION_REFUSED: SHUTTING_DOWN" );
}

TEST_CASE( "TC_ADM_03_ZeroGhostIdJournalInvariant", "[agent_ops][admission][refusal]" )
{
    TestCleaner cleaner;
    TaskCenter::instance().setMaxPendingTasks( 1 );

    const long dummyId = TaskCenter::instance().enqueueTask( QStringLiteral( "mock:held" ), QVariantMap() );
    REQUIRE( dummyId > 0 );

    TaskCenterExecutor executor;
    const PlanDraft plan = makeTestPlan();
    const ExecutionStart start = executor.begin( plan );

    CHECK_FALSE( start.started );
    CHECK( start.runId.empty() );
    CHECK( start.error == "ADMISSION_REFUSED: QUEUE_SATURATED" );

    sicnu::agent_loop::FakeScenario scenario;
    scenario.intent = "ndvi";
    sicnu::agent_loop::FakeSeams seams( scenario );

    sicnu::agent_loop::ScientificAgentSession::Dependencies deps{
        &seams.dataProvider(),
        &seams.planner(),
        &seams.preflight(),
        &executor,
        &seams.verifier(),
        &seams.diagnoser()
    };

    sicnu::agent_loop::SessionPolicy policy = sicnu::agent_loop::SessionPolicy::defaults();
    sicnu::agent_loop::ScientificAgentSession session( policy, deps, {}, "sess-adm-03" );
    sicnu::agent_loop::SessionRunRequest req;
    req.goal = "calculate ndvi";
    req.intent = "ndvi";
    const auto result = session.run( req );

    bool sawExecuteAdmissionRefusal = false;
    for ( const auto &entry : result.journal.entries() )
    {
        if ( entry.stage != sicnu::agent_loop::stages::kExecute || !entry.decision.has_value() )
            continue;
        const Json::Value &inputs = entry.decision->inputs;
        if ( inputs.isObject() && inputs.isMember( "error" ) )
        {
            sawExecuteAdmissionRefusal = true;
            CHECK( inputs["error"].asString() == "ADMISSION_REFUSED: QUEUE_SATURATED" );
            CHECK_FALSE( inputs.isMember( "run_id" ) );
        }
    }
    CHECK( sawExecuteAdmissionRefusal );
}

TEST_CASE( "TC_ADM_04_ResourceBudgetRefusal", "[agent_ops][admission][refusal]" )
{
    TestCleaner cleaner;

    // Resource budgets are enforced by the scientific session before the
    // executor seam is invoked (the executor itself has no budget-refusal
    // vocabulary). The fake planner declares 256 MB; a 1 MB session budget
    // must therefore abort with RESOURCE_OVER_BUDGET and submit no task.
    sicnu::agent_loop::FakeScenario scenario;
    scenario.intent = "ndvi";
    sicnu::agent_loop::FakeSeams seams( scenario );
    TaskCenterExecutor executor;
    sicnu::agent_loop::ScientificAgentSession::Dependencies deps{
        &seams.dataProvider(),
        &seams.planner(),
        &seams.preflight(),
        &executor,
        &seams.verifier(),
        &seams.diagnoser()
    };
    sicnu::agent_loop::SessionPolicy policy = sicnu::agent_loop::SessionPolicy::defaults();
    policy.resourceBudgetMb = 1;
    sicnu::agent_loop::ScientificAgentSession session( policy, deps, {}, "sess-adm-04" );
    sicnu::agent_loop::SessionRunRequest req;
    req.goal = "calculate ndvi";
    req.intent = "ndvi";

    const auto result = session.run( req );
    CHECK_FALSE( result.ok );
    CHECK( result.stopReason == "RESOURCE_OVER_BUDGET" );
    CHECK( result.summary.outcome == "aborted" );
    bool sawBudgetDecision = false;
    for ( const auto &decision : result.summary.decisions )
    {
        if ( decision.inputs.isMember( "plan_estimate_mb" ) )
        {
            sawBudgetDecision = true;
            CHECK( decision.inputs["plan_estimate_mb"].asInt64() == 256 );
            CHECK( decision.inputs["resource_budget_mb"].asInt64() == 1 );
        }
    }
    CHECK( sawBudgetDecision );
    CHECK( TaskCenter::instance().pendingTaskCount() == 0 );
}

TEST_CASE( "TC_ADM_05_AdmissionRecoveryAfterRefusal", "[agent_ops][admission][refusal]" )
{
    TestCleaner cleaner;
    TaskCenter::instance().setMaxPendingTasks( 1 );

    const long dummyId = TaskCenter::instance().enqueueTask( QStringLiteral( "mock:held" ), QVariantMap() );
    REQUIRE( dummyId > 0 );

    TaskCenterExecutor executor;
    const PlanDraft plan = makeTestPlan();
    ExecutionStart start = executor.begin( plan );
    CHECK_FALSE( start.started );
    CHECK( start.error == "ADMISSION_REFUSED: QUEUE_SATURATED" );

    TaskCenter::instance().cancelTask( dummyId );
    TaskCenter::instance().clearCompletedTasks();

    start = executor.begin( plan );
    CHECK( start.started );
    CHECK( start.runId.rfind( "task-", 0 ) == 0 );
    const long taskId = TaskCenterExecutor::parseTaskId( start.runId );
    CHECK( taskId > 0 );
}

// ===========================================================================
// Tier 1.2: LatencyRank & Priority Preservation
// ===========================================================================

TEST_CASE( "TC_LAT_01_AgentSourceInteractiveMapping", "[agent_ops][priority][latency]" )
{
    TestCleaner cleaner;
    TaskCenterExecutor executor;
    const PlanDraft plan = makeTestPlan();
    const ExecutionStart start = executor.begin( plan );
    REQUIRE( start.started );

    const long taskId = TaskCenterExecutor::parseTaskId( start.runId );
    REQUIRE( taskId > 0 );
    const auto info = TaskCenter::instance().getTaskInfo( taskId );
    CHECK( info.source == "agent" );
    CHECK( info.latencyClass == LatencyClass::Interactive );
}

TEST_CASE( "TC_LAT_02_InteractiveBeatsBatchSamePriority", "[agent_ops][priority][latency]" )
{
    TestCleaner cleaner;
    exerciseRealSchedulingOrder( "batch", TaskPriority::Normal, LatencyClass::Batch,
                                 "agent", TaskPriority::Normal, LatencyClass::Interactive );
}

TEST_CASE( "TC_LAT_03_InteractiveBeatsBackgroundSamePriority", "[agent_ops][priority][latency]" )
{
    TestCleaner cleaner;
    exerciseRealSchedulingOrder( "cli", TaskPriority::Normal, LatencyClass::Background,
                                 "agent", TaskPriority::Normal, LatencyClass::Interactive );
}

TEST_CASE( "TC_LAT_04_ExplicitPriorityDominatesLatency", "[agent_ops][priority][latency]" )
{
    TestCleaner cleaner;
    exerciseRealSchedulingOrder( "agent", TaskPriority::Normal, LatencyClass::Interactive,
                                 "batch", TaskPriority::High, LatencyClass::Batch );
}

TEST_CASE( "TC_LAT_05_TelemetryInteractiveCounters", "[agent_ops][priority][latency]" )
{
    TestCleaner cleaner;
    TaskCenterExecutor executor;
    const uint64_t submittedBefore =
        ExecutionTelemetry::instance().counters()["tasks_submitted"];
    const PlanDraft plan = makeTestPlan();
    const ExecutionStart start = executor.begin( plan );
    REQUIRE( start.started );

    const long taskId = TaskCenterExecutor::parseTaskId( start.runId );
    const auto info = TaskCenter::instance().getTaskInfo( taskId );
    CHECK( info.latencyClass == LatencyClass::Interactive );
    CHECK( info.source == "agent" );
    const uint64_t submittedAfter =
        ExecutionTelemetry::instance().counters()["tasks_submitted"];
    CHECK( submittedAfter == submittedBefore + 1 );
}

// ===========================================================================
// Tier 1.3: TOCTOU-Safe Cancellation Relay
// ===========================================================================

TEST_CASE( "TC_CNC_01_RunningTaskCancellation", "[agent_ops][cancel][toctou]" )
{
    TestCleaner cleaner;
    TaskCenterExecutor executor;
    const PlanDraft plan = makeTestPlan();
    const ExecutionStart start = executor.begin( plan );
    REQUIRE( start.started );

    executor.cancel( start );

    const auto outcome = executor.poll( start, 1000 );
    CHECK( outcome.finished );
    CHECK_FALSE( outcome.succeeded );
    CHECK( outcome.state == "cancelled" );
    CHECK( outcome.errorCode == "CANCELLED" );
}

TEST_CASE( "TC_CNC_02_QueuedTaskCancellation", "[agent_ops][cancel][toctou]" )
{
    TestCleaner cleaner;
    TaskCenterExecutor executor;
    const PlanDraft plan = makeTestPlan();
    const ExecutionStart start = executor.begin( plan );
    REQUIRE( start.started );

    const long taskId = TaskCenterExecutor::parseTaskId( start.runId );
    REQUIRE( taskId > 0 );

    executor.cancel( start.runId );
    const auto info = TaskCenter::instance().getTaskInfo( taskId );
    CHECK( ( info.status == TaskStatus::Canceled || info.status == TaskStatus::Cancelling ) );
}

TEST_CASE( "TC_CNC_03_PointAlphaTOCTOURace", "[agent_ops][cancel][toctou]" )
{
    TestCleaner cleaner;
    TaskCenterExecutor executor;
    const PlanDraft plan = makeTestPlan();
    const ExecutionStart start = executor.begin( plan );
    REQUIRE( start.started );

    executor.cancel( start );
    executor.cancel( start );
    const auto outcome = executor.poll( start, 500 );
    CHECK( outcome.finished );
    CHECK( outcome.state == "cancelled" );
}

TEST_CASE( "TC_CNC_04_TerminalCancellationIdempotency", "[agent_ops][cancel][toctou]" )
{
    TestCleaner cleaner;
    TaskCenterExecutor executor;
    const PlanDraft plan = makeTestPlan();
    const ExecutionStart start = executor.begin( plan );
    REQUIRE( start.started );

    const long taskId = TaskCenterExecutor::parseTaskId( start.runId );
    TaskCenter::instance().markTaskCompleted( taskId );

    executor.cancel( start );

    const auto outcome = executor.poll( start, 500 );
    CHECK( outcome.finished );
    CHECK( outcome.succeeded );
    CHECK( outcome.state == "succeeded" );
}

TEST_CASE( "TC_CNC_05_ResourceReclaimOnCancel", "[agent_ops][cancel][toctou]" )
{
    TestCleaner cleaner;
    TaskCenter::instance().setGlobalConcurrencyLimit( 1 );
    TaskCenterExecutor executor;

    const PlanDraft firstPlan = makeTestPlan( "p-cancel-reclaim-1" );
    const ExecutionStart firstStart = executor.begin( firstPlan );
    REQUIRE( firstStart.started );
    const long firstTaskId = TaskCenterExecutor::parseTaskId( firstStart.runId );
    REQUIRE( firstTaskId > 0 );
    REQUIRE( waitForTaskStatus( firstTaskId, TaskStatus::Running, std::chrono::milliseconds( 5000 ) ) );

    executor.cancel( firstStart );
    const auto outcome = executor.poll( firstStart, 5000 );
    REQUIRE( outcome.finished );
    REQUIRE( outcome.state == "cancelled" );
    REQUIRE( TaskCenter::instance().getTaskInfo( firstTaskId ).status == TaskStatus::Canceled );

    // The single execution slot must have been reclaimed: a second task can
    // enter Running rather than staying queued behind the canceled first run.
    const PlanDraft secondPlan = makeTestPlan( "p-cancel-reclaim-2" );
    const ExecutionStart secondStart = executor.begin( secondPlan );
    REQUIRE( secondStart.started );
    const long secondTaskId = TaskCenterExecutor::parseTaskId( secondStart.runId );
    REQUIRE( secondTaskId > 0 );
    CHECK( waitForTaskStatus( secondTaskId, TaskStatus::Running, std::chrono::milliseconds( 5000 ) ) );
    executor.cancel( secondStart );
}

// ===========================================================================
// Tier 2.1: Boundary & Corner Cases (Empty & Malformed Plans)
// ===========================================================================

TEST_CASE( "TC_BND_PLN_01_EmptyPlanDraft", "[agent_ops][boundary]" )
{
    TaskCenterExecutor executor;
    PlanDraft plan;
    const auto start = executor.begin( plan );
    CHECK_FALSE( start.started );
    CHECK( start.runId.empty() );
    CHECK( start.error == "EMPTY_PLAN_REFUSED" );
}

TEST_CASE( "TC_BND_PLN_02_EmptyOperatorId", "[agent_ops][boundary]" )
{
    TaskCenterExecutor executor;
    PlanDraft plan;
    Json::Value step( Json::objectValue );
    step[ "operator_id" ] = "";
    plan.steps.append( step );
    const auto start = executor.begin( plan );
    CHECK_FALSE( start.started );
    CHECK( start.error == "INVALID_OPERATOR_ID" );
}

TEST_CASE( "TC_BND_PLN_03_PlanExceedingStepLimit", "[agent_ops][boundary]" )
{
    TaskCenterExecutor executor;
    PlanDraft plan;
    for ( int i = 0; i < 1001; ++i ) {
        Json::Value step( Json::objectValue );
        step[ "operator_id" ] = "op:test";
        plan.steps.append( step );
    }
    const auto start = executor.begin( plan );
    CHECK_FALSE( start.started );
    CHECK( start.error == "PLAN_STEP_LIMIT_EXCEEDED" );
}

TEST_CASE( "TC_BND_PLN_04_CyclicStepDependencies", "[agent_ops][boundary]" )
{
    TaskCenterExecutor executor;
    PlanDraft plan;
    Json::Value s1( Json::objectValue ), s2( Json::objectValue ), s3( Json::objectValue );
    s1[ "id" ] = "A"; s1[ "operator_id" ] = "op:1"; s1[ "depends_on" ] = "B";
    s2[ "id" ] = "B"; s2[ "operator_id" ] = "op:2"; s2[ "depends_on" ] = "C";
    s3[ "id" ] = "C"; s3[ "operator_id" ] = "op:3"; s3[ "depends_on" ] = "A";
    plan.steps.append( s1 );
    plan.steps.append( s2 );
    plan.steps.append( s3 );

    const auto start = executor.begin( plan );
    CHECK_FALSE( start.started );
    CHECK( start.error == "CYCLIC_DEPENDENCY_DETECTED" );
}

TEST_CASE( "TC_BND_PLN_05_UnknownStepFlagDoesNotRefuse", "[agent_ops][boundary]" )
{
    TestCleaner cleaner;
    TaskCenter::instance().setMaxPendingTasks( 0 );
    TaskCenterExecutor executor;
    PlanDraft plan;
    Json::Value step( Json::objectValue );
    step[ "operator_id" ] = "mock:op";
    // "arguments_invalid" was a fabricated validation flag no planner
    // produces (planners refuse invalid plans through PlanDraft.valid /
    // .error); with that dead guard removed, an unknown step key must not
    // refuse an otherwise valid single-step plan.
    step[ "arguments_invalid" ] = true;
    plan.steps.append( step );

    const auto start = executor.begin( plan );
    CHECK( start.started );
    CHECK( start.runId.rfind( "task-", 0 ) == 0 );
}

// ===========================================================================
// Tier 2.2: Boundary & Corner Cases (Negative & Sentinel Task IDs)
// ===========================================================================

TEST_CASE( "TC_BND_ID_01_NegativeIdNeverProducesRunId", "[agent_ops][boundary]" )
{
    TestCleaner cleaner;
    TaskCenter::instance().shutdown();

    TaskCenterExecutor executor;
    const PlanDraft plan = makeTestPlan();
    const ExecutionStart start = executor.begin( plan );

    CHECK_FALSE( start.started );
    CHECK( start.runId == "" );
    CHECK( start.runId != "task--1" );
    CHECK( start.runId != "task-0" );
}

TEST_CASE( "TC_BND_ID_02_PollEmptyRunId", "[agent_ops][boundary]" )
{
    TaskCenterExecutor executor;
    const auto outcome = executor.poll( ExecutionStart{ .runId = "", .started = false }, 1000 );
    CHECK( outcome.finished );
    CHECK_FALSE( outcome.succeeded );
    CHECK( outcome.errorCode == "INVALID_RUN_ID" );
}

TEST_CASE( "TC_BND_ID_03_PollNonExistentTaskId", "[agent_ops][boundary]" )
{
    TestCleaner cleaner;
    TaskCenterExecutor executor;
    const auto outcome = executor.poll( ExecutionStart{ .runId = "task-999999", .started = true }, 1000 );
    CHECK( outcome.finished );
    CHECK_FALSE( outcome.succeeded );
    CHECK( outcome.errorCode == "TASK_NOT_FOUND" );
}

TEST_CASE( "TC_BND_ID_04_CancelEmptyRunId", "[agent_ops][boundary]" )
{
    TaskCenterExecutor executor;
    CHECK_NOTHROW( executor.cancel( ExecutionStart{ .runId = "", .started = false } ) );
    CHECK_NOTHROW( executor.cancel( "" ) );
    CHECK_NOTHROW( executor.cancel( "invalid-format" ) );
}

TEST_CASE( "TC_BND_ID_05_LargeTaskIdBoundary", "[agent_ops][boundary]" )
{
    const std::string largeRunId = "task-2147483640";
    const long id = TaskCenterExecutor::parseTaskId( largeRunId );
    CHECK( id == 2147483640L );
}

TEST_CASE( "TC_BND_PLN_06_MultiStepPlanFailClosedRefusal", "[agent_ops][boundary]" )
{
    TaskCenterExecutor executor;
    // This executor submits exactly one TaskCenter job per plan; a
    // multi-step plan must be refused with a typed code instead of
    // silently running only the first step and reporting the single
    // job's terminal state as the whole plan's outcome. (#1451)
    PlanDraft plan = makeTestPlan();
    Json::Value second( Json::objectValue );
    second[ "id" ] = "step-2";
    second[ "operator_id" ] = "mock:op";
    plan.steps.append( second );

    const auto start = executor.begin( plan );
    CHECK_FALSE( start.started );
    CHECK( start.runId.empty() );
    CHECK( start.error == "MULTI_STEP_PLAN_UNSUPPORTED" );
}

TEST_CASE( "TC_BND_PLN_07_SingleStepPlanStillStarts", "[agent_ops][boundary]" )
{
    TestCleaner cleaner;
    TaskCenter::instance().setMaxPendingTasks( 0 );
    TaskCenterExecutor executor;
    const PlanDraft plan = makeTestPlan();
    const auto start = executor.begin( plan );
    CHECK( start.started );
    CHECK( start.runId.rfind( "task-", 0 ) == 0 );
}

TEST_CASE( "TC_BND_PAY_01_NonObjectResultPayloadDoesNotThrow", "[agent_ops][boundary][payload]" )
{
    TestCleaner cleaner;
    TaskCenterExecutor executor;
    const PlanDraft plan = makeTestPlan();
    const ExecutionStart start = executor.begin( plan );
    REQUIRE( start.started );

    const long taskId = TaskCenterExecutor::parseTaskId( start.runId );
    REQUIRE( taskId > 0 );
    // An adapter that completes a task with a non-object Json::Value (a bare
    // string here) must not crash the executor: every other resultPayload
    // reader guards with isObject() before isMember — an unguarded isMember
    // throws Json::LogicError on scalar payloads.
    TaskCenter::instance().markTaskCompleted(
        taskId, QVariantMap(), Json::Value( "just-a-string" ) );

    ExecutionOutcome outcome;
    REQUIRE_NOTHROW( outcome = executor.poll( start, 1000 ) );
    CHECK( outcome.finished );
    CHECK( outcome.succeeded );
    CHECK( outcome.state == "succeeded" );
    CHECK( outcome.artifacts.empty() );
}
