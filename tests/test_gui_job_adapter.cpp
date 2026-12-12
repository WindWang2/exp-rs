// tests/test_gui_job_adapter.cpp
#include <catch2/catch_test_macros.hpp>

#include <QCoreApplication>

#include <atomic>
#include <chrono>
#include <memory>
#include <thread>
#include "shell/gui_job_adapter.h"
#include "jobs/job_engine.h"
#include "support/bounded_wait.h"
#include "operators/framework/rs_operator_context.h"
#include "processing/framework/task_center.h"

using namespace sicnu;
using namespace sicnu::app;

namespace
{
struct BusyWorkerState
{
    std::atomic_bool started{ false };
    std::atomic_bool release{ false };
};

class ScopedJobEngineReset
{
  public:
    explicit ScopedJobEngineReset( jobs::JobEngine &engine )
        : m_engine( engine ), m_maxWorkers( engine.maxWorkers() )
    {
        m_engine.shutdownForTests();
        m_engine.clearExecutors();
        m_engine.setMaxWorkers( 2 );
    }
    ~ScopedJobEngineReset()
    {
        m_engine.shutdownForTests();
        m_engine.clearExecutors();
        m_engine.setMaxWorkers( m_maxWorkers );
    }
    ScopedJobEngineReset( const ScopedJobEngineReset & ) = delete;
    ScopedJobEngineReset &operator=( const ScopedJobEngineReset & ) = delete;

  private:
    jobs::JobEngine &m_engine;
    int m_maxWorkers;
};

int coreArgc = 1;
char coreArg0[] = "test_gui_job_adapter";
char *coreArgv[] = { coreArg0, nullptr };

void ensureCoreApplication()
{
    if (!QCoreApplication::instance()) {
        new QCoreApplication(coreArgc, coreArgv);
    }
}
} // namespace

TEST_CASE("GuiJobHandle - Lifecycle, Busy-Gating, and Callbacks", "[app][shell][gui_job_adapter]") {
    ensureCoreApplication();

    GuiJobHandle handle;
    CHECK_FALSE(handle.isRunning());
    CHECK(handle.taskId() == -1);

    SECTION("Busy-gating: cannot submit second job while one is running") {
        jobs::JobRequest req;
        req.algorithmId = "test:busy_gate";
        req.title = "Test Job";

        const auto workerState = std::make_shared<BusyWorkerState>();

        long id1 = handle.submitJob(
            req,
            [workerState](const jobs::JobRequest &, sicnu::operators::RSOperatorContext &ctx) {
                workerState->started.store(true);
                // Deadline-bounded (#1392): a failed assertion before
                // release.store(true) must not strand this worker. The shared
                // state also keeps the engine-owned lambda safe if the test
                // frame unwinds before the worker reaches its terminal record.
                sicnu_test::waitUntil(
                    [workerState, &ctx] { return workerState->release.load() || ctx.isCancelled(); }, 30000,
                    [] { return "busy-gate worker never released nor cancelled"; } );
                ctx.throwIfCancelled();
                return Json::Value(Json::objectValue);
            },
            nullptr, true, nullptr, nullptr);
        REQUIRE(id1 > 0);
        CHECK(handle.isRunning());
        CHECK(handle.taskId() == id1);

        long id2 = handle.submitJob(req, nullptr, nullptr);
        CHECK(id2 == -1); // Busy-gated

        workerState->release.store(true);
        handle.cancel();
        // #696: cancel keeps the handle busy until the terminal record.
        CHECK(sicnu_test::waitUntil(
            [&handle]() {
                QCoreApplication::processEvents();
                return !handle.isRunning();
            },
            3000, [] { return "handle leaves Running after cancel"; } ) );
        CHECK_FALSE(handle.isRunning());
    }

    SECTION("Successful task completion callback and signal emission") {
        // Inject a synchronous executor: the test process never registers the
        // app's fallback executor, so a bare "gdal:contrast_stretch" request
        // fails asynchronously in the engine and races any manual state
        // transitions — the source of this test's historical flakiness.
        jobs::JobRequest req;
        req.algorithmId = "test:fast_success";
        req.params["OUTPUT"] = "/tmp/test_out.tif";

        bool successCalled = false;
        QString receivedPath;

        long taskId = handle.submitJob(
            req,
            [](const jobs::JobRequest &, sicnu::operators::RSOperatorContext &) {
                Json::Value result(Json::objectValue);
                result["output"] = "/tmp/test_out.tif";
                return result;
            },
            nullptr, true,
            [&](const QString &outPath, const Json::Value &) {
                successCalled = true;
                receivedPath = outPath;
            },
            nullptr);

        // #453: the id of a submission that already reached a terminal state
        // during catch-up must still be reported.
        REQUIRE(taskId > 0);

        // The engine worker resolves the job asynchronously; pump queued
        // signals until the completion callback lands.
        for ( int i = 0; i < 2000 && !successCalled; ++i )
        {
          QCoreApplication::processEvents();
          std::this_thread::sleep_for( std::chrono::milliseconds( 10 ) );
        }

        CHECK(successCalled);
        CHECK(receivedPath == "/tmp/test_out.tif");
        CHECK_FALSE(handle.isRunning());
    }

    SECTION("Task failure callback and cancellation") {
        jobs::JobRequest req;
        req.algorithmId = "test:fast_fail";

        bool failureCalled = false;
        bool reportedCanceled = false;
        QString errorReceived;

        long taskId = handle.submitJob(
            req,
            [](const jobs::JobRequest &, sicnu::operators::RSOperatorContext &ctx) -> Json::Value {
                // Block until cancellation lands, mirroring a long job.
                for ( int i = 0; i < 2000 && !ctx.isCancelled(); ++i )
                    std::this_thread::sleep_for( std::chrono::milliseconds( 10 ) );
                ctx.throwIfCancelled();
                return Json::Value();
            },
            nullptr, true,
            nullptr,
            [&](const QString &err, bool wasCanceled) {
                failureCalled = true;
                errorReceived = err;
                reportedCanceled = wasCanceled;
            });

        REQUIRE(taskId > 0);
        REQUIRE(handle.isRunning());

        handle.cancel();
        for ( int i = 0; i < 2000 && !failureCalled; ++i )
        {
          QCoreApplication::processEvents();
          std::this_thread::sleep_for( std::chrono::milliseconds( 10 ) );
        }

        CHECK(failureCalled);
        CHECK(reportedCanceled);
        CHECK_FALSE(handle.isRunning());
    }
}

TEST_CASE("GuiJobHandle returns the submitted id even when the job is terminal on catch-up (#453)", "[jobs][guijob][453]") {
    ensureCoreApplication();

    GuiJobHandle handle;
    jobs::JobRequest req;
    // Unknown algorithm: the engine fails the job immediately — the exact
    // terminal-state catch-up window that used to swallow the returned id.
    req.algorithmId = "no:such_algorithm";
    req.title = "Fast fail";

    bool failureCalled = false;
    const long taskId = handle.submitJob(
        req, nullptr,
        [&](const QString &, bool) { failureCalled = true; });

    // #453: the submission itself succeeded, so the id must be reported even
    // though the engine fails the unknown algorithm asynchronously (and the
    // catch-up window may already have resolved the task).
    REQUIRE(taskId > 0);
    CHECK(sicnu_test::waitUntil(
        [&failureCalled]() {
            QCoreApplication::processEvents();
            return failureCalled;
        },
        6000, [] { return "unknown-algorithm failure callback fires"; } ) );
    CHECK(failureCalled);
    CHECK_FALSE(handle.isRunning());
}


TEST_CASE("GuiJobHandle - cancel stays busy until the worker truly stops (#696)",
          "[app][shell][gui_job_adapter][696]") {
    ensureCoreApplication();

    ScopedJobEngineReset engineReset( jobs::JobEngine::instance() );

    GuiJobHandle handle;
    const auto workerState = std::make_shared<BusyWorkerState>();
    bool failureCalled = false;
    bool reportedCanceled = false;

    jobs::JobRequest req;
    req.algorithmId = "callable:slow_writer";
    const long id = handle.submitJob(
        req,
        [workerState](const jobs::JobRequest &, sicnu::operators::RSOperatorContext &ctx) {
            workerState->started.store(true);
            // Mirror a long GDAL write that only observes cancel cooperatively.
            // Deadline-bounded (#1392): same failure-masking guard as above.
            // Shared state keeps the engine-owned lambda safe on test unwind.
            sicnu_test::waitUntil(
                [workerState, &ctx] { return workerState->release.load() || ctx.isCancelled(); }, 30000,
                [] { return "slow_writer gate never released nor cancelled"; } );
            ctx.throwIfCancelled();
            return Json::Value(Json::objectValue);
        },
        nullptr, false, nullptr,
        [&](const QString &, bool wasCanceled) {
            failureCalled = true;
            reportedCanceled = wasCanceled;
        });
    REQUIRE(id > 0);
    REQUIRE(sicnu_test::waitUntil(
        [workerState]() {
            QCoreApplication::processEvents();
            return workerState->started.load();
        },
        2000, [] { return "worker task started"; } ) );
    REQUIRE(workerState->started.load());

    handle.cancel();
    // The worker is still writing: the handle must stay busy so the dialog
    // cannot re-enable Run against the same output path.
    REQUIRE(handle.isRunning());

    workerState->release.store(true);
    CHECK(sicnu_test::waitUntil(
        [&failureCalled]() {
            QCoreApplication::processEvents();
            return failureCalled;
        },
        6000, [] { return "failure callback fires after worker release"; } ) );
    CHECK(failureCalled);
    CHECK(reportedCanceled);
    CHECK_FALSE(handle.isRunning());
}
