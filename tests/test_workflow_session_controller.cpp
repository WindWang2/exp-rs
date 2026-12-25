// tests/test_workflow_session_controller.cpp — Catch2 unit tests for WorkflowSessionController state queries (ADR 0037)
#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>

#include <QElapsedTimer>
#include <QCoreApplication>
#include <QEventLoop>
#include <chrono>
#include <thread>

#include <QApplication>

#include <memory>

#include "app/shell/schema_form_builder.h"
#include "app/shell/workflow_session_controller.h"
#include "app/shell/task_panel_host.h"
#include "processing/framework/task_center.h"

namespace
{
// TaskPanelHost is a QWidget: every case that binds a panel needs a
// QApplication first (a later case may be the first to construct one).
void ensureApp()
{
    if ( !qApp )
    {
        static int argc = 1;
        static char a0[] = "test_workflow_session_controller";
        char *argv[] = { a0, nullptr };
        new QApplication( argc, argv );
    }
}

// The submit/cancel paths drive the TaskCenter singleton. Without a clean
// shutdown on both sides of a case, in-flight worker records outlive the
// test binary's teardown and the process segfaults at exit — the pattern
// test_agent_ops_task_center_executor.cpp already uses.
struct TaskCenterGuard
{
    TaskCenterGuard() { sicnu::TaskCenter::instance().shutdownForTests(); }
    ~TaskCenterGuard()
    {
        sicnu::TaskCenter::instance().shutdownForTests();
        sicnu::TaskCenter::instance().resetResourceProfileLimits();
    }

    void holdDispatch()
    {
        sicnu::TaskCenter::instance().setRssSampler( [] { return 2u; } );
        sicnu::TaskCenter::instance().setMemoryLimitMb( 1 );
    }
};
} // namespace

TEST_CASE( "WorkflowSessionController default state queries return clean initial values", "[workflow][shell][controller]" )
{
  WorkflowSessionController controller;

  CHECK_FALSE( controller.isRunInFlight() );
  CHECK( controller.activeSessionId().isEmpty() );
  CHECK( controller.activeStepId().isEmpty() );
  CHECK( controller.activePipelineId() == -1 );
  CHECK( controller.pendingTaskId() == -1 );
}

TEST_CASE( "WorkflowSessionController cancelActiveRun resets state cleanly when idle", "[workflow][shell][controller]" )
{
  WorkflowSessionController controller;

  controller.cancelActiveRun();

  CHECK_FALSE( controller.isRunInFlight() );
  CHECK( controller.activePipelineId() == -1 );
  CHECK( controller.pendingTaskId() == -1 );

  // Idempotent second cancel (idle: hadTrackedWork == false clears immediately)
  controller.cancelActiveRun();
  CHECK_FALSE( controller.isRunInFlight() );
  CHECK( controller.activePipelineId() == -1 );
  CHECK( controller.pendingTaskId() == -1 );
}

TEST_CASE( "WorkflowSessionController cancelActiveRun cancels in-flight pipeline run", "[workflow][shell][controller]" )
{
    ensureApp();
    TaskCenterGuard taskGuard;
    taskGuard.holdDispatch();
  WorkflowSessionController controller;
  // Heap-owned, but never manually deleted: a stack QWidget outliving Catch2's
  // teardown of the lazily constructed QApplication segfaults at exit, while a
  // raw delete is skipped when a REQUIRE throws. unique_ptr preserves the
  // lifetime shape and still releases the widget during exception unwinding.
  auto panel = std::make_unique<TaskPanelHost>();
  controller.bindPanel( panel.get() );

  // R10-B: the old "wf:vegetation_indices" id does not exist anywhere in
  // the source, so this case used to vacuate. This is a definition
  // registerBuiltins() really registers (builtin_definitions.cpp).
  const QString sessionId = controller.openTool( QStringLiteral( "lab.preprocess.optical" ) );
  REQUIRE( !sessionId.isEmpty() );

  QStringList runMsgs;
  QObject::connect( &controller, &WorkflowSessionController::statusMessage,
                    [&]( const QString &m ) { runMsgs.append( m ); } );
  controller.runFullWorkflow();
  INFO( "pipeline=" << controller.activePipelineId() << " task=" << controller.pendingTaskId()
        << " lastMsg=" << ( runMsgs.isEmpty() ? std::string() : runMsgs.last().toStdString() ) );
  REQUIRE( controller.isRunInFlight() );
  const long pipelineBefore = controller.activePipelineId();
  const long taskBefore = controller.pendingTaskId();
  CHECK( ( pipelineBefore >= 0 || taskBefore >= 0 ) );
  controller.cancelActiveRun();
  // #2295: cancelling only requests cancel; m_runInFlight stays armed until
  // the terminal callback clears it (preventing mid-cancel re-submission).
  CHECK( controller.isRunInFlight() );
  // tracked ids stay armed so the terminal callback (Canceled, or Completed
  // when the work finished before the cancel landed) still matches
  // onTaskUpdated and can commit the result / register the artifact. Clearing
  // them here dropped raced Completed results on the floor (orphan temp
  // files); the terminal callback owns the reset.
  CHECK( controller.activePipelineId() == pipelineBefore );
  CHECK( controller.pendingTaskId() == taskBefore );

  // The cancellation request must reach TaskCenter, not just flip the
  // controller's local flag. Dispatch is memory-held, so the queued pipeline
  // tasks have no job ids and cancelTask moves them synchronously to Canceled.
  if ( pipelineBefore >= 0 )
  {
      const sicnu::PipelineExecutionInfo cancelled =
          sicnu::TaskCenter::instance().getPipelineInfo( pipelineBefore );
      REQUIRE( cancelled.pipelineId == pipelineBefore );
      REQUIRE_FALSE( cancelled.stepStatuses.isEmpty() );
      bool sawCancellation = false;
      for ( const sicnu::TaskStatus status : cancelled.stepStatuses )
          sawCancellation |= status == sicnu::TaskStatus::Canceled
                             || status == sicnu::TaskStatus::Cancelling;
      REQUIRE( sawCancellation );
  }

  // Safe idempotent cancel
  controller.cancelActiveRun();
  CHECK( controller.isRunInFlight() ); // #2295 idempotent cancel while terminal pending
  {
    QElapsedTimer cancelClock;
    cancelClock.start();
    while ( controller.isRunInFlight() && cancelClock.elapsed() < 3000 )
    {
      QCoreApplication::processEvents( QEventLoop::AllEvents, 20 );
      std::this_thread::sleep_for( std::chrono::milliseconds( 5 ) );
    }
  }
  INFO( "after pump: pipeline=" << controller.activePipelineId() << " task=" << controller.pendingTaskId() );
  CHECK_FALSE( controller.isRunInFlight() ); // terminal callback clears flag
}

// Restored regression home (#595): SchemaFormBuilder must round-trip ARRAY
// parameters as JSON arrays (a line-edit degeneration turned them into
// comma strings) - formerly tests/test_w10_ui_misc_regression.cpp.
TEST_CASE("SchemaFormBuilder round-trips array parameters as arrays (#595)", "[shell][schema_form][w10]")
{
    // QApplication may already exist from earlier cases in this binary.
    if (!qApp)
    {
        static int argc = 1;
        static char a0[] = "test_workflow_session_controller";
        char *argv[] = {a0, nullptr};
        new QApplication(argc, argv);
    }

    SchemaFormBuilder builder;
    Json::Value schema(Json::objectValue);
    schema["type"] = "object";
    Json::Value props(Json::objectValue);
    Json::Value bandList(Json::objectValue);
    bandList["type"] = "array";
    Json::Value items(Json::objectValue);
    items["type"] = "number";
    bandList["items"] = items;
    props["bands"] = bandList;
    schema["properties"] = props;
    builder.rebuild(schema);

    Json::Value params(Json::objectValue);
    Json::Value arr(Json::arrayValue);
    arr.append(1);
    arr.append(2);
    arr.append(3);
    params["bands"] = arr;
    builder.setValues(params);

    const Json::Value out = builder.values();
    REQUIRE(out.isObject());
    REQUIRE(out.isMember("bands"));
    REQUIRE(out["bands"].isArray());
    REQUIRE(out["bands"].size() == 3);
    REQUIRE(out["bands"][0].asInt() == 1);
    REQUIRE(out["bands"][2].asInt() == 3);
}

// R10-B P1-1: runFullWorkflow/runUpToNode had no in-flight guard — a second
// click submitted a SECOND tracked pipeline, overwrote activePipelineId and
// orphaned the first run (Stop could only cancel the latest). Both entries
// now refuse while m_runInFlight, mirroring onRunClicked.
TEST_CASE( "runFullWorkflow and runUpToNode refuse duplicate submission while in flight",
           "[workflow][shell][controller][r10b]" )
{
    ensureApp();
    TaskCenterGuard taskGuard;
  WorkflowSessionController controller;
  // Heap-owned, but never manually deleted: a stack QWidget outliving Catch2's
  // teardown of the lazily constructed QApplication segfaults at exit, while a
  // raw delete is skipped when a REQUIRE throws. unique_ptr preserves the
  // lifetime shape and still releases the widget during exception unwinding.
  auto panel = std::make_unique<TaskPanelHost>();
  controller.bindPanel( panel.get() );
  controller.registerBuiltins();

    // Real definition registered by registerBuiltins() (builtin_definitions.cpp)
    // — the old "wf:vegetation_indices" id exists nowhere in the source, so
    // the previous setup vacated this whole test case.
    const QString sessionId = controller.openTool( QStringLiteral( "lab.preprocess.optical" ) );
    REQUIRE( !sessionId.isEmpty() );

    QStringList messages;
    QObject::connect( &controller, &WorkflowSessionController::statusMessage,
                      [&messages]( const QString &m ) { messages << m; });

    controller.runFullWorkflow();
    // REQUIRE, not CHECK-in-if: a submission that never armed the guard
    // would silently vacuate every assertion below.
    REQUIRE( controller.isRunInFlight() );
    {
        const int pipelineBefore = controller.activePipelineId();

        // Second full submission: refused, id not overwritten, typed message.
        controller.runFullWorkflow();
        CHECK( controller.isRunInFlight() );
        CHECK( controller.activePipelineId() == pipelineBefore );
        bool sawRefusal = false;
        for ( const QString &m : messages )
        {
            if ( m.contains( QLatin1String( "already in flight" ) ) )
                sawRefusal = true;
        }
        REQUIRE( sawRefusal );

        // Partial-DAG entry shares the guard.
        messages.clear();
        controller.runUpToNode( QStringLiteral( "step_that_does_not_matter" ) );
        CHECK( controller.isRunInFlight() );
        CHECK( controller.activePipelineId() == pipelineBefore );
        sawRefusal = false;
        for ( const QString &m : messages )
        {
            if ( m.contains( QLatin1String( "already in flight" ) ) )
                sawRefusal = true;
        }
        REQUIRE( sawRefusal );

        // The guard is recoverable, not a dead end: cancel re-arms submission.
        controller.cancelActiveRun();
        // #2295: still armed immediately after cancel request...
        REQUIRE( controller.isRunInFlight() );
  {
    QElapsedTimer cancelClock;
    cancelClock.start();
    while ( controller.isRunInFlight() && cancelClock.elapsed() < 3000 )
    {
      QCoreApplication::processEvents( QEventLoop::AllEvents, 20 );
      std::this_thread::sleep_for( std::chrono::milliseconds( 5 ) );
    }
  }
        // ...then released by the terminal callback, re-arming submission.
        REQUIRE_FALSE( controller.isRunInFlight() );
        controller.runFullWorkflow();
        REQUIRE( controller.isRunInFlight() );
        controller.cancelActiveRun();
  {
    QElapsedTimer cancelClock;
    cancelClock.start();
    while ( controller.isRunInFlight() && cancelClock.elapsed() < 3000 )
    {
      QCoreApplication::processEvents( QEventLoop::AllEvents, 20 );
      std::this_thread::sleep_for( std::chrono::milliseconds( 5 ) );
    }
  }
        REQUIRE_FALSE( controller.isRunInFlight() );
    }
}
