// test_task_center_12.cpp — Track 12 TaskCenter runtime: fairness, bounded
// queue backpressure, cancel watchdog, weight admission, observability.
//
// Coverage matrix (goal-loop Oracles):
//   - aging promotion: a low-priority task queued behind a sustained
//     high-priority stream eventually outranks fresh high work (no
//     starvation) while priority stays observable (high first);
//   - bounded pending: enqueueTask refuses with -1 (shutdown sentinel)
//     once the live-task bound is hit; submitPipeline refuses atomically;
//   - cancel watchdog: a task whose dispatched job never reports a
//     terminal record is finalized Canceled with bounded latency instead
//     of stranding in Cancelling forever;
//   - weight admission: descriptor-declared disk/network weights gate
//     non-interactive candidates against the interactive reserve while
//     Interactive-class candidates admit against the full cap;
//   - observability: queue_wait / dispatched / execution_start /
//     execution_end / cancelled events plus exact counters.
//
// All cases use registered-prefix executors on the real JobEngine — no GDAL
// rasters, no network, deterministic sleeps only where required to let real
// wall-clock aging accrue.
#include <catch2/catch_test_macros.hpp>

#include "processing/framework/task_center.h"
#include "processing/framework/execution_plane.h"
#include "processing/framework/atomic_algorithm_adapter.h"
#include "processing/framework/atomic_algorithm_registry.h"
#include "processing/framework/algorithm_descriptor.h"
#include "jobs/job_engine.h"
#include "support/bounded_wait.h"
#include "jobs/job_types.h"
#include "operators/framework/rs_operator_context.h"
#include "runtime/observability/execution_telemetry.h"
#include "runtime/observability/fault_registry.h"

#include <QCoreApplication>
#include <memory>
#include <QMutex>
#include <QThread>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <vector>

// Headless Windows: route Debug-CRT assertions/errors to stderr instead of
// a modal dialog that blocks an unattended run forever.
#if defined( _MSC_VER )
#include <crtdbg.h>
namespace
{
const bool tc12CrtInit = [] {
    _CrtSetReportMode( _CRT_WARN, _CRTDBG_MODE_FILE | _CRTDBG_MODE_DEBUG );
    _CrtSetReportFile( _CRT_WARN, _CRTDBG_FILE_STDERR );
    _CrtSetReportMode( _CRT_ERROR, _CRTDBG_MODE_FILE | _CRTDBG_MODE_DEBUG );
    _CrtSetReportFile( _CRT_ERROR, _CRTDBG_FILE_STDERR );
    _CrtSetReportMode( _CRT_ASSERT, _CRTDBG_MODE_FILE | _CRTDBG_MODE_DEBUG );
    _CrtSetReportFile( _CRT_ASSERT, _CRTDBG_FILE_STDERR );
    return true;
}();
}
#endif

using sicnu::TaskCenter;
using sicnu::TaskPriority;
using sicnu::TaskStatus;
using sicnu::jobs::JobEngine;
using sicnu::jobs::JobRequest;
using sicnu::runtime::observability::Counter;
using sicnu::runtime::observability::EventKind;
using sicnu::runtime::observability::ExecutionTelemetry;

namespace
{

void ensureApp()
{
    if ( QCoreApplication::instance() )
        return;
    static int argc = 1;
    static char appName[] = "test_task_center_12";
    static char *argv[] = { appName, nullptr };
    new QCoreApplication( argc, argv );
}

JobRequest tc12Request( const char *algorithmId, const char *source = "test" )
{
    JobRequest r;
    r.algorithmId = algorithmId;
    r.source = source;
    return r;
}

bool waitForStatus( long taskId, std::initializer_list<TaskStatus> wanted, int timeoutMs )
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds( timeoutMs );
    while ( std::chrono::steady_clock::now() < deadline )
    {
        const TaskStatus s = TaskCenter::instance().getTaskInfo( taskId ).status;
        for ( TaskStatus w : wanted )
            if ( s == w )
                return true;
        QThread::msleep( 5 );
    }
    return false;
}

/// Completion-order tracker: each task's exactly-once callback appends its id.
struct OrderLog
{
    std::shared_ptr<QMutex> mutex = std::make_shared<QMutex>();
    std::shared_ptr<QList<long>> order = std::make_shared<QList<long>>();
    void watch( long taskId )
    {
        std::shared_ptr<QMutex> mutexGuard = mutex;
        std::shared_ptr<QList<long>> orderGuard = order;
        TaskCenter::instance().addTaskCompletionCallback(
            taskId, [mutexGuard, orderGuard]( const sicnu::AlgorithmTaskInfo &info ) {
                QMutexLocker lock( mutexGuard.get() );
                orderGuard->append( info.taskId );
            } );
    }
    int position( long taskId )
    {
        QMutexLocker lock( mutex.get() );
        return static_cast<int>( order->indexOf( taskId ) );
    }
    /// Completion callbacks fire on the listener thread AFTER the status
    /// flips — a terminal status does not imply the log entry exists yet.
    /// Spin until every watched id is recorded before asserting positions.
    bool waitForAll( int expected, int timeoutMs )
    {
        const auto deadline = std::chrono::steady_clock::now()
                              + std::chrono::milliseconds( timeoutMs );
        while ( std::chrono::steady_clock::now() < deadline )
        {
            {
                QMutexLocker lock( mutex.get() );
                if ( order->size() >= expected )
                    return true;
            }
            QThread::msleep( 5 );
        }
        return false;
    }
};

/// Stub adapter with a fully controllable descriptor (weight admission).
class Tc12DimsAdapter : public sicnu::processing::AtomicAlgorithmAdapter
{
  public:
    explicit Tc12DimsAdapter( std::string id, sicnu::processing::AlgorithmDescriptor desc )
      : mId( std::move( id ) )
      , mDesc( std::move( desc ) )
    {
        mDesc.id = mId;
    }
    std::string algorithmId() const override { return mId; }
    sicnu::processing::AlgorithmDescriptor descriptor() const override { return mDesc; }
    Json::Value execute( const Json::Value &params,
                         sicnu::processing::ProgressCallback progressCb = nullptr,
                         std::function<bool()> isCancelledFn = nullptr ) override
    {
        Q_UNUSED( progressCb )
        Q_UNUSED( isCancelledFn )
        return params;
    }
  private:
    std::string mId;
    sicnu::processing::AlgorithmDescriptor mDesc;
};

/// Register a stub descriptor with the given execution weights; the adapter
/// must stay registered for the duration of the test (unregister at scope end).
void registerDimsAdapter( sicnu::processing::AtomicAlgorithmRegistry &registry,
                          const std::string &id, unsigned diskReadW, unsigned diskWriteW,
                          unsigned networkW, unsigned cpuThreads = 0,
                          unsigned ramMb = 0, unsigned tempDiskMb = 0 )
{
    sicnu::processing::AlgorithmDescriptor desc;
    desc.id = id;
    desc.displayName = id;
    desc.agentMetadata.execution = Json::Value( Json::objectValue );
    if ( diskReadW > 0 )
        desc.agentMetadata.execution["diskReadWeight"] = diskReadW;
    if ( diskWriteW > 0 )
        desc.agentMetadata.execution["diskWriteWeight"] = diskWriteW;
    if ( networkW > 0 )
        desc.agentMetadata.execution["networkWeight"] = networkW;
    if ( cpuThreads > 0 )
        desc.agentMetadata.execution["cpuThreads"] = cpuThreads;
    if ( ramMb > 0 )
        desc.agentMetadata.execution["estimatedRamBytes"] =
          Json::Value( static_cast<Json::UInt64>( static_cast<Json::UInt64>( ramMb ) * 1024ull * 1024ull ) );
    if ( tempDiskMb > 0 )
        desc.agentMetadata.execution["temporaryDiskBytes"] =
          Json::Value( static_cast<Json::UInt64>( static_cast<Json::UInt64>( tempDiskMb ) * 1024ull * 1024ull ) );
    registry.registerAdapter( std::make_shared<Tc12DimsAdapter>( id, desc ) );
}

} // namespace

TEST_CASE( "Aging promotes a starved low-priority task over fresh high work",
           "[tc12][fairness]" )
{
    ensureApp();
    auto &engine = JobEngine::instance();
    engine.shutdownForTests();
    auto &center = TaskCenter::instance();
    center.shutdownForTests();
    center.setGlobalConcurrencyLimit( 1 );
    // 50 ms per promotion level: the low task needs ~100 ms of queue wait to
    // reach priority 0 — comfortably inside the 4×80 ms high-task runway, yet
    // far above the submission-window noise that made a 5 ms interval flaky
    // (independent review P1).
    center.setAgingIntervalMs( 50 );

    sicnu_test::TestGate release;
    engine.clearExecutors();
    engine.registerExecutor( "tc12:", [&release]( const JobRequest &req,
                                                  sicnu::operators::RSOperatorContext & ) {
        if ( req.algorithmId == "tc12:blocker" )
        {
            release.wait();
            return Json::Value();
        }
        // High fillers consume real wall-clock time so the queued low task
        // accrues wait credit while they run.
        if ( req.algorithmId == "tc12:high" )
            QThread::msleep( 80 );
        return Json::Value();
    } );

    OrderLog log;
    const long blocker = center.submitJob( tc12Request( "tc12:blocker" ), nullptr, {}, true,
                                           TaskPriority::High, {} );
    REQUIRE( blocker > 0 );
    log.watch( blocker );
    REQUIRE( waitForStatus( blocker, { TaskStatus::Running, TaskStatus::Dispatching }, 5000 ) );

    const long low = center.submitJob( tc12Request( "tc12:low" ), nullptr, {}, true,
                                       TaskPriority::Low, {} );
    REQUIRE( low > 0 );
    log.watch( low );
    std::vector<long> highs;
    for ( int i = 0; i < 4; ++i )
    {
        const long h = center.submitJob( tc12Request( "tc12:high" ), nullptr, {}, true,
                                         TaskPriority::High, {} );
        REQUIRE( h > 0 );
        log.watch( h );
        highs.push_back( h );
    }

    release.open();
    CHECK(!release.timedOut());
    REQUIRE( waitForStatus( low, { TaskStatus::Completed, TaskStatus::Failed }, 15000 ) );
    for ( long h : highs )
        REQUIRE( waitForStatus( h, { TaskStatus::Completed, TaskStatus::Failed }, 15000 ) );
    // Completion callbacks append asynchronously — drain the log before
    // comparing positions (a still-empty tail would read as position -1).
    REQUIRE( log.waitForAll( static_cast<int>( highs.size() ) + 2, 10000 ) );

    // Priority is observable: the first high task still beats the low task.
    REQUIRE( log.position( highs.front() ) < log.position( low ) );
    // No starvation: the aged low task outranks at least one fresh high task.
    REQUIRE( log.position( low ) < log.position( highs.back() ) );

    engine.clearExecutors();
    center.resetResourceProfileLimits();
    center.setAgingIntervalMs( 5000 );
    engine.shutdownForTests();
}

TEST_CASE( "Bounded pending queue refuses overflow submissions", "[tc12][backpressure]" )
{
    ensureApp();
    auto &engine = JobEngine::instance();
    engine.shutdownForTests();
    auto &center = TaskCenter::instance();
    center.shutdownForTests();
    center.setMaxPendingTasks( 2 );

    auto &telemetry = ExecutionTelemetry::instance();
    const auto countersBefore = telemetry.counters();
    const uint64_t refusedBefore = [&countersBefore] {
        const auto it = countersBefore.find( "tasks_refused" );
        return it == countersBefore.end() ? 0 : it->second;
    }();

    // Non-autoDispatch tasks stay Queued forever — pure live-count pressure,
    // no engine involvement.
    REQUIRE( center.enqueueTask( QStringLiteral( "tc12:manual_a" ), QVariantMap() ) > 0 );
    REQUIRE( center.enqueueTask( QStringLiteral( "tc12:manual_b" ), QVariantMap() ) > 0 );
    REQUIRE( center.pendingTaskCount() == 2 );
    REQUIRE( center.enqueueTask( QStringLiteral( "tc12:manual_c" ), QVariantMap() ) == -1 );
    REQUIRE( center.enqueueTask( QStringLiteral( "tc12:manual_d" ), QVariantMap() ) == -1 );

    const auto counters = telemetry.counters();
    const auto refused = counters.find( "tasks_refused" );
    REQUIRE( refused != counters.end() );
    REQUIRE( refused->second - refusedBefore >= 2 );

    // Cancel frees the bound — a fresh submission is accepted again.
    const auto tasks = center.allTasks();
    for ( const auto &t : tasks )
        center.cancelTask( t.taskId );
    REQUIRE( waitForStatus( tasks.first().taskId, { TaskStatus::Canceled }, 5000 ) );
    REQUIRE( center.pendingTaskCount() == 0 );
    REQUIRE( center.enqueueTask( QStringLiteral( "tc12:manual_e" ), QVariantMap() ) > 0 );

    center.resetResourceProfileLimits();
    center.shutdownForTests();
    engine.shutdownForTests();
}

TEST_CASE( "Pipeline submission is refused atomically at the pending bound",
           "[tc12][backpressure][pipeline]" )
{
    ensureApp();
    auto &engine = JobEngine::instance();
    engine.shutdownForTests();
    auto &center = TaskCenter::instance();
    center.shutdownForTests();
    center.setMaxPendingTasks( 2 );

    REQUIRE( center.enqueueTask( QStringLiteral( "tc12:manual_hold" ), QVariantMap() ) > 0 );
    REQUIRE( center.enqueueTask( QStringLiteral( "tc12:manual_hold2" ), QVariantMap() ) > 0 );

    // Two dispatchable steps but zero headroom → the whole pipeline refuses.
    const std::string json = R"({
        "id": "tc12-pipe",
        "steps": [
            {"id": "a", "kind": "operator", "operatorId": "tc12:x", "params": {}},
            {"id": "b", "kind": "operator", "operatorId": "tc12:y", "params": {}}
        ]
    })";
    REQUIRE( center.submitPipelineJson( json ) == -1 );
    // No partial pipeline record and no step tasks were created.
    REQUIRE( center.pendingTaskCount() == 2 );
    REQUIRE( center.allTasks().size() == 2 );

    center.resetResourceProfileLimits();
    center.shutdownForTests();
    engine.shutdownForTests();
}

TEST_CASE( "Cancel watchdog finalizes a task whose worker never reports",
           "[tc12][cancel]" )
{
    ensureApp();
    auto &engine = JobEngine::instance();
    engine.shutdownForTests();
    auto &center = TaskCenter::instance();
    center.shutdownForTests();
    center.setCancelWatchdogMs( 150 );

    sicnu_test::TestGate hangRelease;
    engine.clearExecutors();
    engine.registerExecutor( "tc12:", [&hangRelease]( const JobRequest &req,
                                                      sicnu::operators::RSOperatorContext & ) {
        if ( req.algorithmId == "tc12:hang" )
        {
            // Simulates a hung worker: never observes the cancel flag, never
            // returns until the test releases it (after the watchdog fired).
            // The gate's deadline keeps a failed assertion upstream from
            // hanging the whole binary until the harness timeout.
            hangRelease.wait();
        }
        return Json::Value();
    } );

    const long taskId = center.submitJob( tc12Request( "tc12:hang" ) );
    REQUIRE( taskId > 0 );
    REQUIRE( waitForStatus( taskId, { TaskStatus::Running }, 5000 ) );

    REQUIRE( center.cancelTask( taskId ) );
    // The engine accepted the cancel (job exists) but the worker never
    // reports — without the watchdog this strands in Cancelling forever.
    const auto info = center.waitForTask( taskId, std::chrono::milliseconds( 8000 ),
                                          std::chrono::milliseconds( 10 ) );
    REQUIRE( info.status == TaskStatus::Canceled );
    REQUIRE( info.errorMessage.contains( QStringLiteral( "watchdog" ),
                                         Qt::CaseInsensitive ) );

    hangRelease.open();
    CHECK(!hangRelease.timedOut());
    engine.clearExecutors();
    center.resetResourceProfileLimits();
    center.shutdownForTests();
    engine.shutdownForTests();
}

TEST_CASE( "Weight admission holds non-interactive candidates at the reserve",
           "[tc12][weights]" )
{
    ensureApp();
    auto &engine = JobEngine::instance();
    engine.shutdownForTests();
    auto &center = TaskCenter::instance();
    center.shutdownForTests();
    center.setGlobalConcurrencyLimit( 3 );
    center.setIoWeightLimits( 100, 0, 0 ); // disk-read cap only
    center.setInteractiveReservePercent( 25 );
    auto &registry = sicnu::processing::AtomicAlgorithmRegistry::instance();

    sicnu_test::TestGate release;
    engine.clearExecutors();
    engine.registerExecutor( "w12:", [&release]( const JobRequest &,
                                                 sicnu::operators::RSOperatorContext & ) {
        release.wait();
        return Json::Value();
    } );

    registerDimsAdapter( registry, "w12:heavy", 70, 0, 0 );   // occupies the reserve band
    registerDimsAdapter( registry, "w12:extra", 30, 0, 0 );   // non-interactive overflow
    registerDimsAdapter( registry, "w12:live", 30, 0, 0 );    // interactive (source=gui)

    const long heavy = center.submitJob( tc12Request( "w12:heavy" ), nullptr, {}, true,
                                         TaskPriority::Normal, {} );
    REQUIRE( heavy > 0 );
    REQUIRE( waitForStatus( heavy, { TaskStatus::Running, TaskStatus::Dispatching }, 5000 ) );

    // Non-interactive candidate: 70 + 30 > 100·(1-0.25) = 75 → held.
    const long extra = center.submitJob( tc12Request( "w12:extra" ), nullptr, {}, true,
                                         TaskPriority::Normal, {} );
    REQUIRE( extra > 0 );
    // Interactive candidate (source=gui): admits against the full cap —
    // 70 + 30 <= 100 → dispatches despite the held sibling.
    const long live = center.submitJob( tc12Request( "w12:live", "gui" ), nullptr, {}, true,
                                        TaskPriority::Normal, {} );
    REQUIRE( live > 0 );

    REQUIRE( waitForStatus( live, { TaskStatus::Running, TaskStatus::Dispatching,
                                    TaskStatus::Completed }, 5000 ) );
    // The non-interactive candidate must still be held.
    const auto held = center.getTaskInfo( extra );
    REQUIRE( ( held.status == TaskStatus::Queued || held.status == TaskStatus::WaitingResource ) );

    release.open();
    CHECK(!release.timedOut());
    REQUIRE( waitForStatus( heavy, { TaskStatus::Completed, TaskStatus::Failed }, 15000 ) );
    REQUIRE( waitForStatus( live, { TaskStatus::Completed, TaskStatus::Failed }, 15000 ) );
    // Never-starve: once the heavy task drains, the held candidate launches.
    REQUIRE( waitForStatus( extra, { TaskStatus::Completed, TaskStatus::Failed }, 15000 ) );

    registry.unregisterAdapter( "w12:heavy" );
    registry.unregisterAdapter( "w12:extra" );
    registry.unregisterAdapter( "w12:live" );
    engine.clearExecutors();
    center.resetResourceProfileLimits();
    center.setIoWeightLimits( 100, 100, 100 );
    engine.shutdownForTests();
}

TEST_CASE( "Telemetry reports queue wait, run time, cancel latency and counters",
           "[tc12][telemetry]" )
{
    ensureApp();
    auto &engine = JobEngine::instance();
    engine.shutdownForTests();
    auto &center = TaskCenter::instance();
    center.shutdownForTests();
    auto &telemetry = ExecutionTelemetry::instance();
    telemetry.setEnabled( true );
    telemetry.clearEvents();

    const auto countersBefore = telemetry.counters();
    auto count = [&countersBefore]( const char *name ) -> uint64_t {
        const auto it = countersBefore.find( name );
        return it == countersBefore.end() ? 0 : it->second;
    };

    engine.clearExecutors();
    engine.registerExecutor( "tc12:", []( const JobRequest &req,
                                          sicnu::operators::RSOperatorContext &context ) {
        if ( req.algorithmId == "tc12:cancelme" )
        {
            for ( int i = 0; i < 400; ++i )
            {
                context.throwIfCancelled();
                QThread::msleep( 5 );
            }
            return Json::Value();
        }
        QThread::msleep( 10 );
        return Json::Value();
    } );

    const long okTask = center.submitJob( tc12Request( "tc12:quick" ) );
    REQUIRE( okTask > 0 );
    REQUIRE( waitForStatus( okTask, { TaskStatus::Completed }, 15000 ) );

    const long cancelTask = center.submitJob( tc12Request( "tc12:cancelme" ) );
    REQUIRE( cancelTask > 0 );
    REQUIRE( waitForStatus( cancelTask, { TaskStatus::Running }, 15000 ) );
    REQUIRE( center.cancelTask( cancelTask ) );
    REQUIRE( waitForStatus( cancelTask, { TaskStatus::Canceled }, 15000 ) );

    const auto after = telemetry.counters();
    auto delta = [&after, &count]( const char *name ) -> uint64_t {
        const auto it = after.find( name );
        const uint64_t now = it == after.end() ? 0 : it->second;
        return now - count( name );
    };
    REQUIRE( delta( "tasks_submitted" ) == 2 );
    REQUIRE( delta( "tasks_completed" ) == 1 );
    REQUIRE( delta( "tasks_failed" ) == 0 );
    REQUIRE( delta( "tasks_canceled" ) == 1 );

    const auto events = telemetry.events();
    auto hasEvent = [&events, okTask]( EventKind kind ) {
        return std::any_of( events.begin(), events.end(), [&]( const auto &e ) {
            return e.kind == kind && e.taskId == okTask;
        } );
    };
    REQUIRE( hasEvent( EventKind::QueueWait ) );
    REQUIRE( hasEvent( EventKind::Dispatched ) );
    REQUIRE( hasEvent( EventKind::ExecutionStart ) );
    REQUIRE( hasEvent( EventKind::ExecutionEnd ) );

    // 12.0 D7: pass-level RSS sample — emitted once per admission pass that
    // examines candidates (taskId -1: it is a scheduler observation, not a
    // task-scoped record).
    REQUIRE( std::any_of( events.begin(), events.end(), []( const auto &e ) {
        return e.kind == EventKind::RssSample;
    } ) );

    // Queue wait recorded a non-negative duration for this task.
    const auto qw = std::find_if( events.begin(), events.end(), [&]( const auto &e ) {
        return e.kind == EventKind::QueueWait && e.taskId == okTask;
    } );
    REQUIRE( qw != events.end() );
    REQUIRE( qw->valueNanos >= 0 );

    const auto end = std::find_if( events.begin(), events.end(), [&]( const auto &e ) {
        return e.kind == EventKind::ExecutionEnd && e.taskId == okTask;
    } );
    REQUIRE( end != events.end() );
    REQUIRE( end->valueNanos > 0 );

    const auto cancelled = std::find_if( events.begin(), events.end(), [&]( const auto &e ) {
        return e.kind == EventKind::Cancelled && e.taskId == cancelTask;
    } );
    REQUIRE( cancelled != events.end() );
    REQUIRE( cancelled->valueNanos > 0 );
    REQUIRE( cancelled->valueNanos < 10000000000LL ); // inside the bounded 10 s test window
    REQUIRE( cancelled->subject == "user" );

    telemetry.setEnabled( false );
    engine.clearExecutors();
    center.shutdownForTests();
    engine.shutdownForTests();
}

TEST_CASE( "Fault points drive the real dispatch-failure and lost-record paths",
           "[tc12][fault]" )
{
    ensureApp();
    auto &engine = JobEngine::instance();
    engine.shutdownForTests();
    auto &center = TaskCenter::instance();
    center.shutdownForTests();
    center.setCancelWatchdogMs( 150 );
    namespace fault = sicnu::runtime::observability::fault;

    engine.clearExecutors();
    engine.registerExecutor( "tc12:", []( const sicnu::jobs::JobRequest &req,
                                          sicnu::operators::RSOperatorContext & ) {
        // tc12:slow stays Running long enough for the cancel to land while
        // the job is genuinely alive (bounded — no hang at teardown).
        if ( req.algorithmId == "tc12:slow" )
            QThread::msleep( 2500 );
        return Json::Value();
    } );

    // taskcenter.dispatch: the staged launch never reaches the engine; the
    // task takes the real refused-submit rollback and fails typed (never
    // strands in Dispatching).
    {
        fault::ArmedFault armed( { "taskcenter.dispatch", fault::Mode::NextN, 1, {} } );
        const long failed = center.submitJob( tc12Request( "tc12:quick" ) );
        REQUIRE( failed > 0 );
        REQUIRE( waitForStatus( failed, { TaskStatus::Failed }, 10000 ) );
        const auto info = center.getTaskInfo( failed );
        REQUIRE( info.errorMessage.contains( QStringLiteral( "could not submit" ),
                                           Qt::CaseInsensitive ) );
    }

    // taskcenter.jobrecord: every engine record is swallowed, so the job runs
    // to completion invisibly; a subsequent cancel strands in Cancelling and
    // the watchdog deadline is the only thing that can finalize it. Any
    // record arriving after finalization maps to no task (foreign no-op).
    {
        fault::ArmedFault armed( { "taskcenter.jobrecord", fault::Mode::Always, 0, {} } );
        const long stranded = center.submitJob( tc12Request( "tc12:slow" ) );
        REQUIRE( stranded > 0 );
        // Wait for the engine to pick the job up (bounded, #1392): the
        // executor keeps it alive well past the watchdog deadline so cancel
        // lands on a live job → Cancelling → watchdog. Picked-up is visible
        // as the task leaving Queued; with the record fault swallowing
        // Running it settles in Dispatching.
        REQUIRE( sicnu_test::waitUntil(
            [&] { return center.getTaskInfo( stranded ).status != TaskStatus::Queued; },
            5000,
            [&] {
                return "tc12:slow status enum=" + std::to_string(
                    static_cast<int>( center.getTaskInfo( stranded ).status ) );
            } ) );
        const auto mid = center.getTaskInfo( stranded );
        REQUIRE( !sicnu::isTerminalStatus( mid.status ) );
        REQUIRE( center.cancelTask( stranded ) );
        const auto info = center.waitForTask( stranded, std::chrono::milliseconds( 8000 ),
                                              std::chrono::milliseconds( 10 ) );
        REQUIRE( info.status == TaskStatus::Canceled );
        REQUIRE( info.errorMessage.contains( QStringLiteral( "watchdog" ),
                                           Qt::CaseInsensitive ) );
    }
    fault::disarmAllFaults();

    engine.clearExecutors();
    center.resetResourceProfileLimits();
    center.shutdownForTests();
    engine.shutdownForTests();
}

TEST_CASE( "admissionSnapshot reports the pending bound and all gate families",
           "[tc12][snapshot]" )
{
    ensureApp();
    auto &engine = JobEngine::instance();
    engine.shutdownForTests();
    auto &center = TaskCenter::instance();
    center.shutdownForTests();
    center.setMaxPendingTasks( 1 );

    // Queue-full is a refusal, not a hold: distinct observable state.
    REQUIRE( center.enqueueTask( QStringLiteral( "tc12:manual_s" ), QVariantMap() ) > 0 );
    const auto fullSnap = center.admissionSnapshot( QStringLiteral( "tc12:anything" ) );
    REQUIRE( fullSnap.queueFull );
    REQUIRE( !fullSnap.wouldAdmit );
    REQUIRE( fullSnap.pendingCap == 1 );
    REQUIRE( fullSnap.pendingCount == 1 );
    REQUIRE( !fullSnap.reason.isEmpty() );

    center.shutdownForTests();
    // With the bound reset to the default, a plain candidate admits.
    const auto snap = center.admissionSnapshot( QStringLiteral( "tc12:anything" ) );
    REQUIRE( !snap.queueFull );
    REQUIRE( snap.wouldAdmit );

    center.resetResourceProfileLimits();
    engine.shutdownForTests();

    auto runWeightSnapshotCase = [&]( const std::string &prefix, unsigned activeCpu,
                                      unsigned candidateCpu, unsigned activeRamMb,
                                      unsigned candidateRamMb, unsigned activeTempMb,
                                      unsigned candidateTempMb, unsigned budgetMb,
                                      const QString &reasonNeedle ) {
        center.shutdownForTests();
        center.resetResourceProfileLimits();
        center.setMaxPendingTasks( 0 );
        center.setCpuThreadLimit( 4 );
        center.setTempDiskBudgetMb( 600 );
        if ( budgetMb > 0 )
            center.setResourceBudgetMb( budgetMb );
        auto &registry = sicnu::processing::AtomicAlgorithmRegistry::instance();
        registerDimsAdapter( registry, prefix + ":active", 0, 0, 0, activeCpu, activeRamMb, activeTempMb );
        registerDimsAdapter( registry, prefix + ":candidate", 0, 0, 0, candidateCpu,
                             candidateRamMb, candidateTempMb );
        sicnu_test::TestGate gate( 5000 );
        engine.clearExecutors();
        engine.registerExecutor( prefix + ":", [&gate]( const JobRequest &,
                                                        sicnu::operators::RSOperatorContext & ) {
            gate.wait();
            return Json::Value();
        } );
        const long active = center.submitJob( tc12Request( ( prefix + ":active" ).c_str() ) );
        REQUIRE( active > 0 );
        REQUIRE( waitForStatus( active, { TaskStatus::Running }, 5000 ) );
        const auto snap = center.admissionSnapshot(
          QString::fromStdString( prefix + ":candidate" ), candidateRamMb );
        CHECK_FALSE( snap.wouldAdmit );
        CHECK( snap.reason.contains( reasonNeedle ) );
        gate.open();
        CHECK( !gate.timedOut() );
        REQUIRE( waitForStatus( active, { TaskStatus::Completed, TaskStatus::Failed }, 5000 ) );
        registry.unregisterAdapter( prefix + ":active" );
        registry.unregisterAdapter( prefix + ":candidate" );
    };

    SECTION( "cpu thread gate" )
    {
        runWeightSnapshotCase( "snapcpu", 3, 2, 0, 0, 0, 0, 0,
                               QStringLiteral( "Weight admission" ) );
    }
    SECTION( "RAM budget gate" )
    {
        runWeightSnapshotCase( "snapram", 0, 0, 500, 200, 0, 0, 600,
                               QStringLiteral( "RAM budget" ) );
    }
    SECTION( "temporary disk gate" )
    {
        runWeightSnapshotCase( "snapdisk", 0, 0, 0, 0, 500, 200, 0,
                               QStringLiteral( "Weight admission" ) );
    }
}
TEST_CASE( "Explicit latency-class override wins over the source lane map",
           "[tc12][latency]" )
{
    ensureApp();
    auto &engine = JobEngine::instance();
    engine.shutdownForTests();
    auto &center = TaskCenter::instance();
    center.shutdownForTests();
    center.setGlobalConcurrencyLimit( 3 );
    center.setIoWeightLimits( 100, 0, 0 ); // disk-read cap only
    center.setInteractiveReservePercent( 25 );
    auto &registry = sicnu::processing::AtomicAlgorithmRegistry::instance();
    auto &plane = sicnu::processing::ExecutionPlane::instance();

    sicnu_test::TestGate release;
    engine.clearExecutors();
    engine.registerExecutor( "l12:", [&release]( const JobRequest &,
                                                 sicnu::operators::RSOperatorContext & ) {
        release.wait();
        return Json::Value();
    } );

    registerDimsAdapter( registry, "l12:heavy", 70, 0, 0 );
    registerDimsAdapter( registry, "l12:plain", 30, 0, 0 );
    registerDimsAdapter( registry, "l12:forced", 30, 0, 0 );

    const long heavy = center.submitJob( tc12Request( "l12:heavy" ), nullptr, {}, true,
                                         TaskPriority::Normal, {} );
    REQUIRE( heavy > 0 );
    REQUIRE( waitForStatus( heavy, { TaskStatus::Running, TaskStatus::Dispatching }, 5000 ) );

    // Same "batch" source tag on both candidates — only the explicit lane
    // differs. Unset → Batch mapping: 70 + 30 > 100·(1-0.25) = 75 → held.
    sicnu::processing::ExecutionRequest plainReq;
    plainReq.algorithmId = QStringLiteral( "l12:plain" );
    plainReq.source = QStringLiteral( "batch" );
    const auto plainHandle = plane.submit( plainReq );
    REQUIRE( plainHandle.valid() );
    REQUIRE( plainHandle.taskId() > 0 );
    REQUIRE( center.getTaskInfo( plainHandle.taskId() ).latencyClass ==
             sicnu::LatencyClass::Batch );

    // Explicit Interactive override: admits against the full cap —
    // 70 + 30 <= 100 → dispatches even though its source says "batch".
    sicnu::processing::ExecutionRequest forcedReq;
    forcedReq.algorithmId = QStringLiteral( "l12:forced" );
    forcedReq.source = QStringLiteral( "batch" );
    forcedReq.latencyClass = sicnu::LatencyClass::Interactive;
    const auto forcedHandle = plane.submit( forcedReq );
    REQUIRE( forcedHandle.valid() );
    REQUIRE( forcedHandle.taskId() > 0 );
    REQUIRE( center.getTaskInfo( forcedHandle.taskId() ).latencyClass ==
             sicnu::LatencyClass::Interactive );

    REQUIRE( waitForStatus( forcedHandle.taskId(),
                            { TaskStatus::Running, TaskStatus::Dispatching,
                              TaskStatus::Completed }, 5000 ) );
    // The source-mapped sibling must still be held at the reserve.
    const auto held = center.getTaskInfo( plainHandle.taskId() );
    REQUIRE( ( held.status == TaskStatus::Queued || held.status == TaskStatus::WaitingResource ) );

    release.open();
    CHECK(!release.timedOut());
    REQUIRE( waitForStatus( heavy, { TaskStatus::Completed, TaskStatus::Failed }, 15000 ) );
    REQUIRE( waitForStatus( forcedHandle.taskId(), { TaskStatus::Completed, TaskStatus::Failed },
                            15000 ) );
    REQUIRE( waitForStatus( plainHandle.taskId(), { TaskStatus::Completed, TaskStatus::Failed },
                            15000 ) );

    registry.unregisterAdapter( "l12:heavy" );
    registry.unregisterAdapter( "l12:plain" );
    registry.unregisterAdapter( "l12:forced" );
    engine.clearExecutors();
    center.resetResourceProfileLimits();
    center.setIoWeightLimits( 100, 100, 100 );
    center.shutdownForTests();
    engine.shutdownForTests();
}

TEST_CASE( "CPU-thread admission cap holds a saturating candidate", "[tc12][cpu]" )
{
    ensureApp();
    auto &engine = JobEngine::instance();
    engine.shutdownForTests();
    auto &center = TaskCenter::instance();
    center.shutdownForTests();
    center.setGlobalConcurrencyLimit( 3 );
    center.setCpuThreadLimit( 4 );
    auto &registry = sicnu::processing::AtomicAlgorithmRegistry::instance();

    sicnu_test::TestGate release;
    engine.clearExecutors();
    engine.registerExecutor( "c12:", [&release]( const JobRequest &,
                                                 sicnu::operators::RSOperatorContext & ) {
        release.wait();
        return Json::Value();
    } );

    // cpuThreads is an absolute dimension — no interactive reserve applies.
    registerDimsAdapter( registry, "c12:wide", 0, 0, 0, 3 );

    const long first = center.submitJob( tc12Request( "c12:wide" ), nullptr, {}, true,
                                         TaskPriority::Normal, {} );
    REQUIRE( first > 0 );
    REQUIRE( waitForStatus( first, { TaskStatus::Running, TaskStatus::Dispatching }, 5000 ) );

    // 3 + 3 = 6 > 4 → the second candidate must be held.
    const long second = center.submitJob( tc12Request( "c12:wide" ), nullptr, {}, true,
                                          TaskPriority::Normal, {} );
    REQUIRE( second > 0 );
    // Bounded observation window (#1392): give admission a real chance to
    // evaluate the candidate (it must NOT be dispatched), failing fast — and
    // naming the status — if it ever launches.
    CHECK_FALSE( sicnu_test::waitUntil(
        [&] {
            const auto st = center.getTaskInfo( second ).status;
            return st == TaskStatus::Running || st == TaskStatus::Dispatching
                   || st == TaskStatus::Completed || st == TaskStatus::Failed;
        },
        100,
        [] { return "c12:wide candidate was dispatched despite exceeding the CPU budget"; } ) );
    const auto held = center.getTaskInfo( second );
    REQUIRE( ( held.status == TaskStatus::Queued || held.status == TaskStatus::WaitingResource ) );

    release.open();
    CHECK(!release.timedOut());
    REQUIRE( waitForStatus( first, { TaskStatus::Completed, TaskStatus::Failed }, 15000 ) );
    // Never-starve: once the first drains, the held candidate launches.
    REQUIRE( waitForStatus( second, { TaskStatus::Completed, TaskStatus::Failed }, 15000 ) );

    registry.unregisterAdapter( "c12:wide" );
    engine.clearExecutors();
    center.resetResourceProfileLimits();
    center.shutdownForTests();
    engine.shutdownForTests();
}

TEST_CASE( "admissionSnapshot mirrors the idle never-starve rule", "[tc12][snapshot]" )
{
    ensureApp();
    auto &engine = JobEngine::instance();
    engine.shutdownForTests();
    auto &center = TaskCenter::instance();
    center.shutdownForTests();
    center.setIoWeightLimits( 100, 0, 0 );
    center.setInteractiveReservePercent( 25 );
    auto &registry = sicnu::processing::AtomicAlgorithmRegistry::instance();

    sicnu_test::TestGate release;
    engine.clearExecutors();
    engine.registerExecutor( "s12:", [&release]( const JobRequest &,
                                                 sicnu::operators::RSOperatorContext & ) {
        release.wait();
        return Json::Value();
    } );

    // Declared weight clamps to the 0..100 scale's max (parseAdmissionDims
    // clamps >100 → 100) — at the cap, any positive running usage pushes it
    // past the non-interactive limit, so it is admittable only via the idle
    // never-starve rule (m_active.total == 0 skips the weight gate).
    registerDimsAdapter( registry, "s12:huge", 200, 0, 0 );
    registerDimsAdapter( registry, "s12:holder", 10, 0, 0 );

    // Idle system: the live pass would admit the only candidate, so the
    // snapshot must agree (O7/D6 fidelity — regression: the snapshot used to
    // apply the cap unconditionally and report wouldAdmit=false here).
    const auto idleSnap = center.admissionSnapshot( QStringLiteral( "s12:huge" ) );
    REQUIRE( idleSnap.wouldAdmit );

    const long holder = center.submitJob( tc12Request( "s12:holder" ), nullptr, {}, true,
                                          TaskPriority::Normal, {} );
    REQUIRE( holder > 0 );
    REQUIRE( waitForStatus( holder, { TaskStatus::Running, TaskStatus::Dispatching }, 5000 ) );

    // With the holder occupying 10 of the non-interactive cap (75), the
    // 200-weight candidate genuinely cannot launch → snapshot must refuse.
    const auto busySnap = center.admissionSnapshot( QStringLiteral( "s12:huge" ) );
    REQUIRE( !busySnap.wouldAdmit );
    REQUIRE( !busySnap.reason.isEmpty() );

    release.open();
    CHECK(!release.timedOut());
    REQUIRE( waitForStatus( holder, { TaskStatus::Completed, TaskStatus::Failed }, 15000 ) );

    registry.unregisterAdapter( "s12:huge" );
    registry.unregisterAdapter( "s12:holder" );
    engine.clearExecutors();
    center.resetResourceProfileLimits();
    center.setIoWeightLimits( 100, 100, 100 );
    center.shutdownForTests();
    engine.shutdownForTests();
}

TEST_CASE( "#1159: the cancel-deadline scan stays bounded to armed candidates",
           "[tc12][cancel][perf]" )
{
    ensureApp();
    auto &engine = JobEngine::instance();
    engine.shutdownForTests();
    auto &center = TaskCenter::instance();
    center.shutdownForTests();
    center.setCancelWatchdogMs( 150 );

    // Volume: a long tail of TERMINAL tasks — the map the pre-#1159 scan
    // walked in full on every 25 ms tick and every record delivery.
    constexpr int kTerminalTail = 2000;
    engine.clearExecutors();
    engine.registerExecutor( "tc12:", []( const JobRequest &, sicnu::operators::RSOperatorContext & ) {
        return Json::Value();
    } );
    for ( int i = 0; i < kTerminalTail; ++i )
    {
        const long id = center.submitJob( tc12Request( "tc12:bulk" ) );
        REQUIRE( id > 0 );
        REQUIRE( waitForStatus( id, { TaskStatus::Completed, TaskStatus::Failed }, 5000 ) );
    }

    // One hung task whose cancel deadline must still fire promptly through
    // the armed index while the terminal tail sits in the same map.
    sicnu_test::TestGate hangRelease;
    engine.registerExecutor( "tc12:", [&hangRelease]( const JobRequest &req,
                                                      sicnu::operators::RSOperatorContext & ) {
        if ( req.algorithmId == "tc12:hang2" )
        {
            hangRelease.wait();
        }
        return Json::Value();
    } );
    const long hangId = center.submitJob( tc12Request( "tc12:hang2" ) );
    REQUIRE( hangId > 0 );
    REQUIRE( waitForStatus( hangId, { TaskStatus::Running }, 5000 ) );
    REQUIRE( center.cancelTask( hangId ) );

    const auto t0 = std::chrono::steady_clock::now();
    const auto info = center.waitForTask( hangId, std::chrono::milliseconds( 8000 ),
                                          std::chrono::milliseconds( 10 ) );
    const auto elapsed = std::chrono::steady_clock::now() - t0;
    REQUIRE( info.status == TaskStatus::Canceled );
    REQUIRE( info.errorMessage.contains( QStringLiteral( "watchdog" ), Qt::CaseInsensitive ) );
    // The deadline (150 ms) must fire within a bounded multiple of itself:
    // with the armed index the scan is O(1) here regardless of the 2000-task
    // tail; a full-map walk per tick would still pass eventually, so the
    // bound is a generous regression tripwire, not the proof itself.
    REQUIRE( elapsed < std::chrono::milliseconds( 3000 ) );

    // The terminal tail is untouched by the fired deadline.
    int stillTerminal = 0;
    for ( const sicnu::AlgorithmTaskInfo &task : center.allTasks() )
        if ( task.taskId != hangId && sicnu::isTerminalStatus( task.status ) )
            ++stillTerminal;
    REQUIRE( stillTerminal >= kTerminalTail );

    hangRelease.open();
    CHECK(!hangRelease.timedOut());
    engine.clearExecutors();
    center.resetResourceProfileLimits();
    center.shutdownForTests();
    engine.shutdownForTests();
}

TEST_CASE( "Saturated fast-path admission keeps the popped candidate on the ready heap",
           "[tc12][admission][transient]" )
{
    // Regression oracle: the global-slot fast-path `break` (the !bypass-capacity
    // branch) used to discard the popped heap head WITHOUT requeueing it. The
    // stale serial stayed in m_readySerial, but the heap no longer held an
    // entry, so nothing ever re-examined the candidate: once the transient
    // budget (kMaxTransientChildren = 8) was exhausted and global slots were
    // saturated, a High-priority candidate dropped out of scheduling forever —
    // slots freed, heap empty for it, aging sweep unable to help (no promotion
    // possible at top priority). Reachable whenever 8+ worker-originated
    // children are active — the #862 agent/workflow scenario the bypass was
    // built for.
    ensureApp();
    auto &engine = JobEngine::instance();
    engine.shutdownForTests();
    engine.setMaxWorkers( 2 );
    auto &center = TaskCenter::instance();
    center.shutdownForTests();
    center.setGlobalConcurrencyLimit( 2 );
    center.setAgingIntervalMs( 0 ); // no promotion: only the heap can schedule

    sicnu_test::TestGate ownersRunning;
    sicnu_test::TestGate releaseChildren;
    sicnu_test::TestGate releaseOwners;
    std::atomic<bool> lateSubmitted{ false };
    std::atomic<bool> lateRan{ false };
    // No Catch2 assertions off the test thread: failures ride this flag and
    // the main thread turns them into REQUIREs.
    std::atomic<int> setupStage{ 0 }; // 0 ok; >0 = stage that failed
    QMutex setupMutex;
    long lateTaskId = -1;

    engine.clearExecutors();
    engine.registerExecutor( "tc12:", [&]( const JobRequest &req,
                                           sicnu::operators::RSOperatorContext & ) {
        if ( req.algorithmId == "tc12:ownerA" )
        {
            // Both global slots must be occupied before children can test the bypass.
            ownersRunning.wait();
            // Worker thread: submit 8 blocking children. Each bypasses the
            // saturated global gate while the transient budget lasts (#862).
            for ( int i = 0; i < 8; ++i )
            {
                const long child = center.submitJob( tc12Request( "tc12:child" ), nullptr, {},
                                                     true, TaskPriority::High, {} );
                if ( child <= 0 )
                {
                    setupStage.store( 1 );
                    return Json::Value();
                }
                if ( !waitForStatus( child, { TaskStatus::Dispatching, TaskStatus::Running },
                                     10000 ) )
                {
                    setupStage.store( 2 );
                    return Json::Value();
                }
            }
            // 9th child: transient budget now full → its admission pass hits
            // the saturated fast-path with no bypass capacity left.
            const long late = center.submitJob( tc12Request( "tc12:late" ), nullptr, {},
                                                true, TaskPriority::High, {} );
            {
                QMutexLocker lock( &setupMutex );
                lateTaskId = late;
            }
            if ( late <= 0 )
            {
                setupStage.store( 3 );
                return Json::Value();
            }
            lateSubmitted.store( true );
            // With the fix the late child launches as soon as the budget
            // frees; without it, it was dropped from the heap and never runs.
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds( 5000 );
            while ( !lateRan.load( std::memory_order_relaxed )
                    && std::chrono::steady_clock::now() < deadline )
                QThread::msleep( 10 );
            return Json::Value();
        }
        if ( req.algorithmId == "tc12:ownerB" )
        {
            releaseOwners.wait();
            return Json::Value();
        }
        if ( req.algorithmId == "tc12:child" )
        {
            releaseChildren.wait();
            return Json::Value();
        }
        if ( req.algorithmId == "tc12:late" )
        {
            lateRan.store( true );
            return Json::Value();
        }
        return Json::Value();
    } );

    const long ownerA = center.submitJob( tc12Request( "tc12:ownerA" ) );
    REQUIRE( ownerA > 0 );
    const long ownerB = center.submitJob( tc12Request( "tc12:ownerB" ) );
    REQUIRE( ownerB > 0 );
    REQUIRE( waitForStatus( ownerA, { TaskStatus::Running }, 10000 ) );
    REQUIRE( waitForStatus( ownerB, { TaskStatus::Running }, 10000 ) );
    ownersRunning.open();

    // OwnerA staged the late child (and its admission pass already ran).
    const auto submitted = [&] {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds( 20000 );
        while ( !lateSubmitted.load( std::memory_order_relaxed )
                && std::chrono::steady_clock::now() < deadline )
            std::this_thread::yield();
        return lateSubmitted.load();
    }();
    REQUIRE( setupStage.load() == 0 );
    REQUIRE( submitted );
    long lateTaskIdLocal = -1;
    {
        QMutexLocker lock( &setupMutex );
        lateTaskIdLocal = lateTaskId;
    }
    REQUIRE( lateTaskIdLocal > 0 );

    // Free the transient budget: with a healthy heap the late child launches
    // on the very next admission pass; with the drop it can never run.
    releaseChildren.open();

    // ownerA returns after its bounded lateRan wait; both owners then finish.
    REQUIRE( waitForStatus( ownerA, { TaskStatus::Completed, TaskStatus::Failed }, 15000 ) );
    releaseOwners.open();
    CHECK_FALSE( ownersRunning.timedOut() );
    CHECK(!releaseChildren.timedOut());
    CHECK(!releaseOwners.timedOut());
    REQUIRE( waitForStatus( ownerB, { TaskStatus::Completed, TaskStatus::Failed }, 15000 ) );

    // The proof: the late child must have RUN. A join-cancel of a
    // never-dispatched child (the drop's downstream effect) fails here.
    REQUIRE( lateRan.load() );

    engine.clearExecutors();
    center.resetResourceProfileLimits();
    center.setAgingIntervalMs( 5000 );
    center.shutdownForTests();
    engine.shutdownForTests();
}

TEST_CASE( "Transient auto-retry cancels the dead engine job (no zombie double run)",
           "[tc12][retry][transient]" )
{
    // Regression oracle for the #702 asymmetry: the NON-retry failure path
    // hands the task's engine job to jobCancelTargets ("an externally-driven
    // failure must kill the still-running engine job, or it keeps writing
    // output while the task shows Failed"), but the auto-retry resurrection
    // only cleared the mapping. markTaskFailed is a public API (GUI async
    // runner): reporting a transient-class failure while the job still runs
    // resurrected the task beside the LIVE job — two attempts producing into
    // the same outputs, and the zombie's terminal record racing the retry.
    ensureApp();
    auto &engine = JobEngine::instance();
    engine.shutdownForTests();
    auto &center = TaskCenter::instance();
    center.shutdownForTests();
    center.setMaxAutoRetries( 1 );

    std::atomic<bool> finishAttempt{ false };
    engine.clearExecutors();
    engine.registerExecutor( "tc12:", [&]( const JobRequest &req,
                                           sicnu::operators::RSOperatorContext &ctx ) {
        if ( req.algorithmId == "tc12:zombie" )
        {
            // Deadline-bounded (#1392): wait until the test releases both
            // attempts, then let the dead attempt observe its cancellation.
            // A normally returned result remains successful (#1803 RIO-10),
            // so the executor must cooperate to report cancellation.
            sicnu_test::waitUntil(
                [&] { return finishAttempt.load( std::memory_order_relaxed ); }, 60000,
                [] { return "tc12:zombie never saw a finish attempt"; } );
            ctx.throwIfCancelled();
        }
        return Json::Value();
    } );

    const long task = center.submitJob( tc12Request( "tc12:zombie" ) );
    REQUIRE( task > 0 );
    REQUIRE( waitForStatus( task, { TaskStatus::Running }, 10000 ) );
    const std::string deadJobId = center.getTaskInfo( task ).jobId;
    REQUIRE( !deadJobId.empty() );

    // External failure report with a transient-class message: the task must
    // resurrect AND the dead job must be cancelled engine-side.
    center.markTaskFailed( task, QStringLiteral( "worker crashed: injected" ) );

    // The retry attempt is dispatched with a fresh job id.
    REQUIRE( waitForStatus( task, { TaskStatus::Running, TaskStatus::Dispatching }, 10000 ) );
    const std::string retryJobId = center.getTaskInfo( task ).jobId;
    REQUIRE( !retryJobId.empty() );
    REQUIRE( retryJobId != deadJobId );

    finishAttempt.store( true );

    // The retry attempt completes the task normally.
    REQUIRE( waitForStatus( task, { TaskStatus::Completed }, 15000 ) );
    REQUIRE( center.getTaskInfo( task ).autoRetryAttempts == 1 );

    // Resurrection must arm the dead job's cancel flag. The executor checks
    // that flag after release and reports cancellation; the fresh retry's
    // independent context still permits a normal successful result.
    const auto deadState = [&]( int timeoutMs ) -> std::string {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds( timeoutMs );
        for ( ;; )
        {
            const auto rec = engine.snapshot( deadJobId );
            if ( rec && ( rec->state == sicnu::jobs::JobState::Succeeded
                          || rec->state == sicnu::jobs::JobState::Failed
                          || rec->state == sicnu::jobs::JobState::Cancelled ) )
                return rec->state == sicnu::jobs::JobState::Succeeded ? "succeeded"
                       : rec->state == sicnu::jobs::JobState::Failed  ? "failed"
                                                                      : "cancelled";
            if ( std::chrono::steady_clock::now() >= deadline )
                return "running";
            std::this_thread::yield();
        }
    }( 15000 );
    REQUIRE( deadState == "cancelled" );

    engine.clearExecutors();
    center.resetResourceProfileLimits();
    center.shutdownForTests();
    engine.shutdownForTests();
}
