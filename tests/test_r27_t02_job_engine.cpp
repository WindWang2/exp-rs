// test_r27_t02_job_engine.cpp — R27-T2 / #1767 (RIO-8) + #1803 (RIO-9/10):
//
//   * shutdown() is deadline-bounded: a worker executing an operator that
//     NEVER polls its cancel flag cannot hang shutdown; the stuck worker is
//     abandoned (detached, immortal engine) and shutdown returns the stuck
//     count. Cleanly exited workers are joined through TLS destruction.
//     shutdownForTests() then recovers the engine for reuse.
//   * optional per-job wall-clock budget (JobRequest::timeoutMs): the
//     watchdog fires the cancellation path at the deadline; a cooperative
//     operator unwinds to Cancelled.
//   * RIO-10: an executor that RETURNS A RESULT after the cancel flag was
//     armed finishes Succeeded (late cancel recorded), never Cancelled.
#include <catch2/catch_test_macros.hpp>

#include "jobs/job_engine.h"
#include "jobs/job_types.h"
#include "operators/framework/rs_operator_context.h"
#include "operators/framework/rs_operator_error.h"

#include <atomic>
#include <chrono>
#include <cmath>
#include <future>
#include <functional>
#include <memory>
#include <string>
#include <thread>

using namespace sicnu::jobs;

namespace
{
/// Polls until @p pred() is true or @p timeoutMs elapses (convenience for
/// engine-internal transitions the test cannot block on directly).
bool pollUntil( const std::function<bool()> &pred, int timeoutMs )
{
    const auto deadline = std::chrono::steady_clock::now()
                          + std::chrono::milliseconds( timeoutMs );
    while ( std::chrono::steady_clock::now() < deadline )
    {
        if ( pred() )
            return true;
        std::this_thread::sleep_for( std::chrono::milliseconds( 5 ) );
    }
    return pred();
}

sicnu::operators::RSOperatorError cancelledError( const std::string &msg )
{
    return sicnu::operators::RSOperatorError(
        sicnu::operators::ErrorCode::Cancelled, msg );
}

struct TlsExitGate
{
    std::atomic<bool> entered{ false };
    std::promise<void> release;
    std::shared_future<void> released = release.get_future().share();
};

/// The probe owns its reference, so the gate outlives the wait its destructor
/// blocks on, whatever else the thread's teardown does.
struct TlsExitProbe
{
    std::shared_ptr<TlsExitGate> gate;
    ~TlsExitProbe()
    {
        if ( gate )
        {
            gate->entered.store( true );
            gate->released.wait();
        }
    }
};

thread_local TlsExitProbe tTlsExitProbe;

/// Opens the gate on every exit path. A worker parked in its TLS destructor
/// can never be joined, so an early return that forgot to release would hang
/// the next shutdown() for good.
struct TlsExitGateReleaser
{
    std::shared_ptr<TlsExitGate> gate;
    bool opened = false;
    void open()
    {
        if ( !opened )
        {
            opened = true;
            gate->release.set_value();
        }
    }
    ~TlsExitGateReleaser() { open(); }
};
} // namespace

TEST_CASE( "#1767 abandoned worker cannot release a reused generation's running slot",
           "[job][r27t02][shutdown]" )
{
    struct ReleaseGate
    {
        std::atomic<bool> open{ false };
        void wait()
        {
            while ( !open.load() )
                std::this_thread::sleep_for( std::chrono::milliseconds( 1 ) );
        }
        void release() { open.store( true ); }
        ~ReleaseGate() { release(); }
    };

    JobEngine &eng = JobEngine::instance();
    eng.shutdownForTests();

    ReleaseGate abandonedGate;
    std::atomic<bool> abandonedEntered{ false };
    std::atomic<bool> abandonedReturned{ false };
    JobRequest abandonedReq;
    abandonedReq.algorithmId = "r27t02:abandoned-generation";
    const std::string abandonedId = eng.submit(
        abandonedReq,
        [&]( const JobRequest &, sicnu::operators::RSOperatorContext & ) -> Json::Value
        {
            abandonedEntered.store( true );
            abandonedGate.wait();
            abandonedReturned.store( true );
            return Json::Value();
        } );
    REQUIRE_FALSE( abandonedId.empty() );
    REQUIRE( pollUntil( [&] { return abandonedEntered.load(); }, 5000 ) );

    // Abandons the old worker after the short test deadline, increments the
    // generation, and resets the counters for reuse without waiting 30 seconds.
    eng.shutdownForTests( 50 );

    ReleaseGate currentGate;
    std::atomic<bool> currentEntered{ false };
    JobRequest currentReq;
    currentReq.algorithmId = "r27t02:current-generation";
    const std::string currentId = eng.submit(
        currentReq,
        [&]( const JobRequest &, sicnu::operators::RSOperatorContext & ) -> Json::Value
        {
            currentEntered.store( true );
            currentGate.wait();
            return Json::Value( 1 );
        } );
    REQUIRE_FALSE( currentId.empty() );
    REQUIRE( pollUntil( [&] { return currentEntered.load(); }, 5000 ) );

    // Let the old worker finish while the new generation still owns the sole
    // running slot. Its unwind must not decrement the new generation's count.
    abandonedGate.release();
    REQUIRE( pollUntil( [&] { return abandonedReturned.load(); }, 5000 ) );

    std::promise<void> idleStarted;
    auto idle = std::async( std::launch::async, [&eng, &idleStarted] {
        idleStarted.set_value();
        eng.waitUntilIdleForTests( 5000 );
    } );
    idleStarted.get_future().wait();
    const bool returnedWhileCurrentRunning =
        idle.wait_for( std::chrono::milliseconds( 500 ) ) == std::future_status::ready;

    // Clean up both workers before asserting so a regression cannot leak a
    // blocked executor into later cases.
    currentGate.release();
    REQUIRE( idle.wait_for( std::chrono::seconds( 5 ) ) == std::future_status::ready );
    idle.get();
    eng.waitUntilIdleForTests();
    REQUIRE_FALSE( returnedWhileCurrentRunning );
    REQUIRE( pollUntil( [&]
                        {
                            const auto snap = eng.snapshot( currentId );
                            return snap && snap->state == JobState::Succeeded;
                        },
                        5000 ) );

    eng.shutdownForTests();
}

TEST_CASE( "#1767 wall-clock budget fires the cancel path and a cooperative operator unwinds",
           "[job][r27t02]" )
{
    JobEngine &eng = JobEngine::instance();
    eng.shutdownForTests(); // clean slate for this binary's engine

    JobRequest req;
    req.algorithmId = "r27t02:budget";
    req.title = "budget";
    req.timeoutMs = 150; // watchdog deadline

    std::atomic<bool> sawFlag{ false };
    const std::string id = eng.submit(
        req,
        [&]( const JobRequest &, sicnu::operators::RSOperatorContext &ctx ) -> Json::Value
        {
            // Cooperative operator: poll the cancel flag, then unwind with
            // the Cancelled code (the protocol the budget relies on).
            while ( !ctx.cancelFlag() || !ctx.cancelFlag()->load() )
                std::this_thread::sleep_for( std::chrono::milliseconds( 5 ) );
            sawFlag.store( true );
            throw cancelledError( "budget elapsed" );
        } );
    REQUIRE( !id.empty() );

    REQUIRE( pollUntil( [&]
                        { return sawFlag.load(); }, 5000 ) );
    REQUIRE( pollUntil( [&]
                        {
                            const auto snap = eng.snapshot( id );
                            return snap && snap->state == JobState::Cancelled;
                        },
                        5000 ) );

    eng.shutdownForTests();
}

TEST_CASE( "#1803 RIO-10 late cancel after a returned result stays Succeeded",
           "[job][r27t02]" )
{
    JobEngine &eng = JobEngine::instance();
    eng.shutdownForTests();

    JobRequest req;
    req.algorithmId = "r27t02:late-cancel";
    req.title = "late";

    std::atomic<bool> flagSeen{ false };
    const std::string id = eng.submit(
        req,
        [&]( const JobRequest &, sicnu::operators::RSOperatorContext &ctx ) -> Json::Value
        {
            // Wait for a user cancel, then COMPLETE anyway with a result —
            // the finished-work-late-cancel shape RIO-10 fixes.
            while ( !ctx.cancelFlag() || !ctx.cancelFlag()->load() )
                std::this_thread::sleep_for( std::chrono::milliseconds( 5 ) );
            flagSeen.store( true );
            Json::Value result;
            result["value"] = 42;
            return result;
        } );
    REQUIRE( !id.empty() );

    REQUIRE( pollUntil( [&]
                        { return eng.snapshot( id )->state == JobState::Running; },
                        5000 ) );
    REQUIRE( eng.cancel( id ) );
    REQUIRE( pollUntil( [&]
                        { return flagSeen.load(); }, 5000 ) );
    REQUIRE( pollUntil( [&]
                        {
                            const auto snap = eng.snapshot( id );
                            return snap && snap->state == JobState::Succeeded;
                        },
                        5000 ) );

    const auto snap = eng.snapshot( id );
    REQUIRE( snap->state == JobState::Succeeded );
    REQUIRE( snap->result.isObject() );
    REQUIRE( snap->result["value"].asInt() == 42 );
    // The late cancel is recorded, not silent.
    bool lateNoted = false;
    for ( const auto &line : snap->logLines )
        if ( line.text.find( "cancel arrived after completion" ) != std::string::npos )
            lateNoted = true;
    REQUIRE( lateNoted );

    eng.shutdownForTests();
}

TEST_CASE( "shutdown joins workers through TLS destruction",
           "[job][r27t02][shutdown]" )
{
    JobEngine &eng = JobEngine::instance();
    eng.shutdownForTests();
    eng.setShutdownJoinTimeoutMs( 5000 );

    auto gate = std::make_shared<TlsExitGate>();
    TlsExitGateReleaser releaser{ gate, false };
    JobRequest req;
    req.algorithmId = "r27t02:tls-exit-gate";

    const std::string id = eng.submit(
        req,
        [gate]( const JobRequest &, sicnu::operators::RSOperatorContext & ) -> Json::Value
        {
            tTlsExitProbe.gate = gate;
            return Json::Value( 1 );
        } );

    REQUIRE_FALSE( id.empty() );
    eng.waitUntilIdleForTests();
    const auto snap = eng.snapshot( id );
    REQUIRE( snap );
    REQUIRE( snap->state == JobState::Succeeded );

    auto shutdown = std::async( std::launch::async, [&eng] { return eng.shutdown(); } );

    const bool tlsEntered = pollUntil( [&] { return gate->entered.load(); }, 5000 );
    const bool returnedBeforeTlsRelease =
        tlsEntered
        && shutdown.wait_for( std::chrono::milliseconds( 100 ) )
               == std::future_status::ready;

    // Open before asserting so a failure cannot strand the worker.
    releaser.open();

    const bool finished = shutdown.wait_for( std::chrono::seconds( 5 ) )
                          == std::future_status::ready;
    REQUIRE( finished );
    const std::size_t stuck = shutdown.get();

    REQUIRE( tlsEntered );
    REQUIRE_FALSE( returnedBeforeTlsRelease );
    REQUIRE( stuck == 0 );

    eng.shutdownForTests();
    eng.setShutdownJoinTimeoutMs( 5000 );
}

TEST_CASE( "#1767 shutdown is bounded when a worker ignores cancellation; engine recovers",
           "[job][r27t02][shutdown]" )
{
    JobEngine &eng = JobEngine::instance();
    eng.shutdownForTests();
    eng.setShutdownJoinTimeoutMs( 250 );

    // Stuck operator: blocks forever, never polls its cancel flag — the
    // exact RIO-8 shape that used to hang shutdown() for good.
    std::promise<void> neverReleased;
    const std::shared_future<void> gate = neverReleased.get_future().share();
    std::atomic<bool> executorEntered{ false };
    JobRequest req;
    req.algorithmId = "r27t02:stuck";
    req.title = "stuck";
    const std::string id = eng.submit(
        req,
        [&]( const JobRequest &, sicnu::operators::RSOperatorContext & ) -> Json::Value
        {
            executorEntered.store( true );
            gate.wait(); // forever, until the test releases
            return Json::Value();
        } );
    REQUIRE( !id.empty() );
    REQUIRE( pollUntil( [&]
                        { return executorEntered.load(); }, 5000 ) );

    const auto startedAt = std::chrono::steady_clock::now();
    const std::size_t stuck = eng.shutdown();
    const auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                                std::chrono::steady_clock::now() - startedAt )
                                .count();

    // Bounded: the 250 ms deadline (plus arming slack) — never an unbounded
    // join. At least the stuck worker is reported.
    REQUIRE( stuck >= 1 );
    REQUIRE( elapsedMs < 5000 );
    REQUIRE( eng.isTerminated() );

    // Release the abandoned worker so it can unwind against the immortal
    // engine, then recover the engine for reuse (test contract).
    neverReleased.set_value();
    eng.shutdownForTests();
    eng.setShutdownJoinTimeoutMs( 5000 ); // hygiene: later cases keep the default
    REQUIRE_FALSE( eng.isTerminated() );

    // Reuse proof: a fresh job runs to completion after the recovery.
    JobRequest quick;
    quick.algorithmId = "r27t02:after-recovery";
    quick.title = "quick";
    const std::string id2 = eng.submit(
        quick, []( const JobRequest &, sicnu::operators::RSOperatorContext & ) -> Json::Value
        { return Json::Value( 1 ); } );
    REQUIRE( !id2.empty() );
    REQUIRE( pollUntil( [&]
                        {
                            const auto snap = eng.snapshot( id2 );
                            return snap && snap->state == JobState::Succeeded;
                        },
                        5000 ) );

    eng.shutdownForTests();
}
