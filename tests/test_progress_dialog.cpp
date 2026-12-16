// Progress Dialog tests — verify progress tracking and cancel functionality
#include <catch2/catch_test_macros.hpp>
#include "sicnu_test_time_budget.h" // #1699 scaled wall-clock ceilings
#include "support/bounded_wait.h"

#include <QApplication>
#include <QTimer>
#include <QEventLoop>
#include <QThread>
#include <QElapsedTimer>
#include <app/widgets/progress_dialog.h>

// Helper to ensure single QApplication instance
static QApplication *ensureApp()
{
    if (!qApp) {
        static int argc = 1;
        static char appName[] = "test_runner";
        static char *argv[] = { appName, nullptr };
        new QApplication(argc, argv);
    }
    return static_cast<QApplication*>(qApp);
}


TEST_CASE("ProgressDialog creation", "[gui][progress]") {
    ensureApp();

    SECTION("Creates with default parameters") {
        ProgressDialog dialog;
        CHECK(dialog.windowTitle() == "Processing...");
        CHECK(dialog.minimum() == 0);
        CHECK(dialog.maximum() == 100);
        CHECK(dialog.value() == 0);
        CHECK(dialog.isCancelled() == false);
    }

    SECTION("Creates with custom title") {
        ProgressDialog dialog("Running GDAL...");
        CHECK(dialog.windowTitle() == "Running GDAL...");
    }
}

TEST_CASE("ProgressDialog setValue", "[gui][progress]") {
    ensureApp();

    ProgressDialog dialog;

    SECTION("Updates progress value") {
        dialog.setValue(50);
        CHECK(dialog.value() == 50);
    }

    SECTION("Clamps to minimum") {
        dialog.setValue(-10);
        CHECK(dialog.value() == 0);
    }

    SECTION("Clamps to maximum") {
        dialog.setValue(150);
        CHECK(dialog.value() == 100);
    }
}

TEST_CASE("ProgressDialog setRange", "[gui][progress]") {
    ensureApp();

    ProgressDialog dialog;

    SECTION("Updates range") {
        dialog.setRange(0, 500);
        CHECK(dialog.minimum() == 0);
        CHECK(dialog.maximum() == 500);
    }
}

TEST_CASE("ProgressDialog cancel", "[gui][progress]") {
    ensureApp();

    ProgressDialog dialog;

    SECTION("Initially not cancelled") {
        CHECK(dialog.isCancelled() == false);
    }

    SECTION("Cancel sets flag") {
        dialog.cancel();
        CHECK(dialog.isCancelled() == true);
    }

    SECTION("Reset allows reuse") {
        dialog.cancel();
        dialog.reset();
        CHECK(dialog.isCancelled() == false);
        CHECK(dialog.value() == 0);
    }
}

TEST_CASE("ProgressDialog setLabelText", "[gui][progress]") {
    ensureApp();

    ProgressDialog dialog;

    SECTION("Updates label text") {
        dialog.setLabelText("Processing band 3 of 7...");
        CHECK(dialog.labelText() == "Processing band 3 of 7...");
    }
}

TEST_CASE("ProgressDialog elapsed time", "[gui][progress]") {
    ensureApp();

    ProgressDialog dialog;

    SECTION("Elapsed time starts at zero") {
        CHECK(dialog.elapsedMs() >= 0);
        // #1699: fresh-dialog elapsed must be ~0; scaled for sanitizer/loaded
        // lanes — Release enforces the 100ms base.
        CHECK(dialog.elapsedMs() < sicnu::testsupport::wallClockBudgetMs( 100 ));
    }
}

TEST_CASE("ProgressDialog auto-close on 100%", "[gui][progress]") {
    ensureApp();

    SECTION("Auto-close enabled by default") {
        ProgressDialog dialog;
        CHECK(dialog.autoClose() == true);
    }

    SECTION("Can disable auto-close") {
        ProgressDialog dialog;
        dialog.setAutoClose(false);
        CHECK(dialog.autoClose() == false);
    }

    SECTION("Reaching maximum accepts the dialog once the close delay elapses") {
        ProgressDialog dialog;
        dialog.setRange(0, 100);
        int finishedCount = 0;
        int finishedResult = -1;
        QObject::connect(&dialog, &QDialog::finished, [&](int result) {
            ++finishedCount;
            finishedResult = result;
        });

        dialog.setValue(100);
        // The accept is armed through a 500 ms single-shot: it must not have
        // fired synchronously inside setValue (or observers could never
        // render the completed state), but it must land once pumped.
        QCoreApplication::processEvents();
        CHECK(finishedCount == 0);

        const int waitMs = static_cast<int>(sicnu::testsupport::wallClockBudgetMs(500) + 1000);
        CHECK(sicnu_test::waitUntil(
            [&] { return finishedCount > 0; },
            waitMs,
            [] { return "ProgressDialog auto-close finished signal"; },
            [] { QCoreApplication::processEvents(QEventLoop::AllEvents, 50); }));
        CHECK(finishedCount == 1);
        CHECK(finishedResult == static_cast<int>(QDialog::Accepted));
        CHECK(dialog.result() == QDialog::Accepted);
    }

    SECTION("autoClose(false) never finishes at maximum") {
        ProgressDialog dialog;
        dialog.setRange(0, 100);
        dialog.setAutoClose(false);
        int finishedCount = 0;
        QObject::connect(&dialog, &QDialog::finished, [&](int) { ++finishedCount; });

        dialog.setValue(100);
        // Pump well past the armed delay: nothing may fire.
        const qint64 waitMs = sicnu::testsupport::wallClockBudgetMs(500) + 1000;
        QElapsedTimer timer;
        timer.start();
        while (timer.elapsed() < waitMs) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
            QThread::msleep(5);
        }
        CHECK(finishedCount == 0);
        CHECK(dialog.result() == 0);
    }

    SECTION("reaching maximum below the cap stays open") {
        // Control: a completion ratio below maximum must not arm anything.
        ProgressDialog dialog;
        dialog.setRange(0, 100);
        int finishedCount = 0;
        QObject::connect(&dialog, &QDialog::finished, [&](int) { ++finishedCount; });

        dialog.setValue(99);
        const qint64 waitMs = sicnu::testsupport::wallClockBudgetMs(500) + 500;
        QElapsedTimer timer;
        timer.start();
        while (timer.elapsed() < waitMs) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
            QThread::msleep(5);
        }
        CHECK(finishedCount == 0);
    }
}

TEST_CASE("ProgressDialog cancel signal", "[gui][progress]") {
    ensureApp();

    ProgressDialog dialog;
    bool signalReceived = false;
    QObject::connect(&dialog, &ProgressDialog::cancelled, [&]() {
        signalReceived = true;
    });

    SECTION("Emits cancelled signal on cancel") {
        dialog.cancel();
        CHECK(signalReceived == true);
    }
}
