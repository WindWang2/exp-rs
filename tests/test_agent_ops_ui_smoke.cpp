// tests/test_agent_ops_ui_smoke.cpp — offscreen Control Center smoke
#include <catch2/catch_test_macros.hpp>
#include <QtTest/QTest>
#include "sicnu_test_time_budget.h" // #1699 scaled wall-clock ceilings
#include <algorithm>               // std::min for the clamped reap window
#include <atomic>
#include <chrono>
#include <thread>

#include "app/agent_ops/agent_ops_control_center_panel.h"
#include "agent_ops/ops_projection.h"

#include <QApplication>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>

TEST_CASE("agent_ops UI smoke: panel accepts projection", "[agent_ops][ui]")
{
    int argc = 0;
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, nullptr);

    sicnu::app::agent_ops::AgentOpsControlCenterPanel panel;
    sicnu::agent_ops::OpsProjection proj;
    proj.sessionId = "sess-ui";
    proj.currentStage = "verify";
    Json::Value row(Json::objectValue);
    row["seq"] = 1;
    row["stage"] = "verify";
    row["event"] = "stage_enter";
    row["summary"] = "enter";
    proj.timeline.append(row);
    proj.controls["export"] = true;
    proj.controls["bypasses_loop"] = false;
    panel.setProjection(proj);
    REQUIRE(panel.isVisible() == false); // not shown; constructed ok

    const auto *header = panel.findChild<QLabel *>(QStringLiteral("agentOpsHeader"));
    REQUIRE(header != nullptr);
    CHECK(header->text().contains(QStringLiteral("sess-ui")));
    CHECK(header->text().contains(QStringLiteral("verify")));
    CHECK(header->text().contains(QStringLiteral("running")));

    const auto *timeline = panel.findChild<QTableWidget *>();
    REQUIRE(timeline != nullptr);
    REQUIRE(timeline->rowCount() == 1);
    CHECK(timeline->item(0, 0)->text() == QStringLiteral("1"));
    CHECK(timeline->item(0, 1)->text() == QStringLiteral("verify"));
    CHECK(timeline->item(0, 2)->text() == QStringLiteral("stage_enter"));
    CHECK(timeline->item(0, 3)->text() == QStringLiteral("enter"));

    const auto buttons = panel.findChildren<QPushButton *>();
    auto buttonByText = [&buttons](const QString &text) -> QPushButton * {
        for (auto *button : buttons)
            if (button->text() == text)
                return button;
        return nullptr;
    };
    REQUIRE(buttonByText(QStringLiteral("Pause")) != nullptr);
    REQUIRE(buttonByText(QStringLiteral("Cancel")) != nullptr);
    REQUIRE(buttonByText(QStringLiteral("Resume")) != nullptr);
    REQUIRE(buttonByText(QStringLiteral("Approve repair")) != nullptr);
    REQUIRE(buttonByText(QStringLiteral("Export")) != nullptr);
    CHECK_FALSE(buttonByText(QStringLiteral("Pause"))->isEnabled());
    CHECK_FALSE(buttonByText(QStringLiteral("Cancel"))->isEnabled());
    CHECK_FALSE(buttonByText(QStringLiteral("Resume"))->isEnabled());
    CHECK_FALSE(buttonByText(QStringLiteral("Approve repair"))->isEnabled());
    CHECK(buttonByText(QStringLiteral("Export"))->isEnabled());
}

#include "app/agent_ops/agent_ops_control_center_dock.h"

TEST_CASE("agent_ops UI dock: startWorker does not block on prior worker", "[agent_ops][dock][join_lag][issue1493]")
{
    if (!qApp)
    {
        int argc = 0;
        qputenv("QT_QPA_PLATFORM", "offscreen");
        new QApplication(argc, nullptr);
    }

    sicnu::app::agent_ops::AgentOpsControlCenterDock dock;
    std::atomic<int> runs{0};

    // Start a first worker with a deterministic, generous runtime: 25 x 20ms
    // cancel-checked quanta = up to 500ms. #1699: the old shape (5 x 10ms
    // sleeps, 40ms ceiling) put the ceiling INSIDE the blocking range, so a
    // loaded runner or ASan flaked it. The split below is structural:
    // a startWorker that reaps asynchronously returns in ~thread-spawn time,
    // while one that joins the prior worker without cancelling it first
    // cannot return before the full 500ms runtime — 200ms separates both
    // regimes with >=2.5x margin on each side, independent of machine load.
    dock.startWorker([&](const std::atomic<bool> &cancel) {
        ++runs;
        for (int i = 0; i < 25 && !cancel.load(); ++i)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
    });

    // Start a second worker immediately: must reap prior worker without blocking GUI thread
    auto t0 = std::chrono::steady_clock::now();
    dock.startWorker([&](const std::atomic<bool> &) {
        ++runs;
    });
    auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();

    // Async reap is ~0ms; a blocking join of the uncanceled worker is
    // >=500ms. 200ms rejects the second regime with margin (see above).
    // #1699: the window scales for sanitizer/loaded lanes but is clamped
    // below the 500ms blocking regime so it can never classify a blocking
    // join as async at any scale; Release enforces the 200ms base.
    const auto reapWindowMs = std::min<long long>(
        sicnu::testsupport::wallClockBudgetMs(200), 400);
    CHECK(elapsed < reapWindowMs);
    dock.joinWorker();
    CHECK(runs.load() >= 1);
}

TEST_CASE("agent_ops UI dock: rapid restart cancels prior worker and preserves running flag", "[agent_ops][dock][cancellation_stress]")
{
    if (!qApp)
    {
        int argc = 0;
        qputenv("QT_QPA_PLATFORM", "offscreen");
        new QApplication(argc, nullptr);
    }

    auto dock = std::make_unique<sicnu::app::agent_ops::AgentOpsControlCenterDock>();
    std::atomic<bool> worker1Cancelled{false};
    std::atomic<bool> worker1Finished{false};
    std::atomic<int> worker1Ticks{0};

    // Worker 1 loops for up to 500ms unless cancelled
    dock->startWorker([&](const std::atomic<bool> &cancel) {
        for (int i = 0; i < 50; ++i)
        {
            if (cancel.load())
            {
                worker1Cancelled.store(true);
                break;
            }
            worker1Ticks.fetch_add(1);
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        worker1Finished.store(true);
    });

    // Give worker 1 just enough time to enter the loop
    REQUIRE( QTest::qWaitFor( [&]() { return dock->isWorkerRunning(); }, 5000 ) );

    // Worker 2 starts while worker 1 is running
    std::atomic<bool> worker2Running{true};
    dock->startWorker([&](const std::atomic<bool> &cancel) {
        while (worker2Running.load() && !cancel.load())
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
    });

    // Worker 1 MUST have been cancelled
    // Wait up to 100ms for worker 1 to observe cancel and finish
    for (int i = 0; i < 15 && !worker1Finished.load(); ++i)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    CHECK(worker1Cancelled.load() == true);
    CHECK(worker1Ticks.load() < 10);

    // Worker 2 is still running: isWorkerRunning() must still be true!
    CHECK(dock->isWorkerRunning() == true);

    worker2Running.store(false);
    dock->joinWorker();
    CHECK(dock->isWorkerRunning() == false);
}

TEST_CASE("agent_ops UI dock: worker running flag corruption when prior worker completes", "[agent_ops][dock][running_flag_corruption]")
{
    if (!qApp)
    {
        int argc = 0;
        qputenv("QT_QPA_PLATFORM", "offscreen");
        new QApplication(argc, nullptr);
    }

    auto dock = std::make_unique<sicnu::app::agent_ops::AgentOpsControlCenterDock>();
    std::atomic<bool> worker1Finished{false};

    // Worker 1 runs for 50ms
    dock->startWorker([&](const std::atomic<bool> &) {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        worker1Finished.store(true);
    });

    // Wait 10ms so worker 1 has started
    REQUIRE( QTest::qWaitFor( [&]() { return dock->isWorkerRunning(); }, 5000 ) );

    // Worker 2 starts: it runs for 200ms
    std::atomic<bool> worker2Running{true};
    dock->startWorker([&](const std::atomic<bool> &) {
        while (worker2Running.load())
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
    });

    // Wait for worker 1 to finish (sleep 100ms)
    REQUIRE( QTest::qWaitFor( [&]() { return worker1Finished.load(); }, 5000 ) );

    // Worker 2 is STILL RUNNING!
    // Buggy behavior: Worker 1 executed `mWorkerRunning.store(false)` upon its exit!
    CHECK(dock->isWorkerRunning() == true);

    worker2Running.store(false);
    dock->joinWorker();
}

TEST_CASE("agent_ops UI dock: rapid destruction during active worker and reaper retirement", "[agent_ops][dock][reaper_lifetime][issue1493]")
{
    if (!qApp)
    {
        int argc = 0;
        qputenv("QT_QPA_PLATFORM", "offscreen");
        new QApplication(argc, nullptr);
    }

    for (int iter = 0; iter < 10; ++iter)
    {
        auto dock = std::make_unique<sicnu::app::agent_ops::AgentOpsControlCenterDock>();
        std::atomic<int> started{0};
        std::atomic<bool> firstCancelObserved{false};
        std::atomic<bool> firstFinished{false};

        // Make the first worker deterministically active before queueing the
        // rapid replacements. On the serialized executor the later tasks are
        // pending replacements; destruction drops pending work and must cancel
        // + join the active first task before returning.
        dock->startWorker([&](const std::atomic<bool> &cancel) {
            started.fetch_add(1);
            while (!cancel.load())
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
            firstCancelObserved.store(true);
            firstFinished.store(true);
        });
        REQUIRE( QTest::qWaitFor( [&]() { return started.load() == 1 && dock->isWorkerRunning(); }, 5000 ) );

        dock->startWorker([&](const std::atomic<bool> &) {
            started.fetch_add(1);
        });
        dock->startWorker([&](const std::atomic<bool> &) {
            started.fetch_add(1);
        });

        dock.reset();
        CHECK(firstCancelObserved.load());
        CHECK(firstFinished.load());
        CHECK(started.load() == 1);
    }
}
