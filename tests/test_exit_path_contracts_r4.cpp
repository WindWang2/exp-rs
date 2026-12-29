// test_exit_path_contracts_r4.cpp — WP-E: exit-path determinism contracts.
//
// Pins the teardown contracts that src/app/main.cpp's exit paths rely on:
//   1. Both non-GUI-interactive exit paths (GUI tail, MCP tail) call the
//      SAME shutdown pair — sicnu::TaskCenter::instance().shutdown() and
//      sicnu::jobs::JobEngine::instance().shutdown() (main.cpp:323-324 and
//      :622-623). Enforced as a source-text drift check, the established
//      pattern of test_build_wiring_drift (no production hooks added).
//   2. shutdownForTests() (the public reusable join seam, job_engine.h:200)
//      is idempotent — call twice, engine remains quiesced and reusable.
//   3. shutdown() (the terminal production call) followed by
//      shutdownForTests() is safe — the exit path must tolerate any
//      late-arriving cleanup.
//   4. QgsApplication::exitQgis() is safe to call repeatedly and with no
//      QgsApplication instance at all (all sub-steps guard "don't create
//      just to delete") — the ordered-teardown listener depends on this.
#include <catch2/catch_test_macros.hpp>
#include <catch2/reporters/catch_reporter_event_listener.hpp>
#include <catch2/reporters/catch_reporter_registrars.hpp>

#include <qgsapplication.h>

#include <processing/framework/task_center.h>
#include <jobs/job_engine.h>

#include <QProcess>

#include <cstdio>
#include <string>

#include "support/qt_lifecycle.h"

CATCH_REGISTER_LISTENER( sicnu::test::qtlifecycle::TeardownListener )

#ifndef SICNU_SOURCE_DIR
#define SICNU_SOURCE_DIR "."
#endif

namespace
{
  int fake_argc = 1;
  char fake_argv0[] = "test_exit_path_contracts_r4";
  char *fake_argv[] = { fake_argv0, nullptr };

  // Heap-owned app (orderly teardown via the registered listener). The
  // exit-path cases assert the application SURVIVES the shutdown calls, so
  // one must exist before they run.
  QCoreApplication *ensureApp()
  {
    return sicnu::test::qtlifecycle::heapQgsApplication( fake_argc, fake_argv, false );
  }
}

TEST_CASE( "Exit path: GUI and MCP tails share the shutdown pair", "[teardown][r4]" )
{
  FILE *f = std::fopen( SICNU_SOURCE_DIR "/src/app/main.cpp", "rb" );
  REQUIRE( f != nullptr );
  std::string text;
  char buf[4096];
  size_t n = 0;
  while ( ( n = std::fread( buf, 1, sizeof( buf ), f ) ) > 0 )
    text.append( buf, n );
  std::fclose( f );

  const std::string tc = "sicnu::TaskCenter::instance().shutdown();";
  // X-UI-07-F03 (PR #3011): shutdown() now returns the count of workers
  // stuck past its join deadline, and both interactive tails must gate the
  // teardown on it — the JobEngine call only appears in the fail-closed
  // `if ( … > 0 )` shape (a bare fire-and-forget call would silently tear
  // down Qt/plugin state underneath a live worker: the #177 UAF shape).
  const std::string je = "sicnu::jobs::JobEngine::instance().shutdown() > 0";
  const auto countOf = [ & ]( const std::string &needle ) {
    size_t pos = 0;
    int count = 0;
    while ( ( pos = text.find( needle, pos ) ) != std::string::npos )
    {
      ++count;
      pos += needle.size();
    }
    return count;
  };
  // Both interactive exit tails (GUI and MCP) must run the same pair; the
  // drift gate trips if a future mode tail drops either call.
  REQUIRE( countOf( tc ) >= 2 );
  REQUIRE( countOf( je ) >= 2 );
}

TEST_CASE( "Exit path: shutdownForTests is idempotent and leaves reusable engine", "[teardown][r4]" )
{
  REQUIRE( ensureApp() != nullptr );
  sicnu::TaskCenter::instance().shutdownForTests();
  sicnu::jobs::JobEngine::instance().shutdownForTests();
  // Second pass must be a safe no-op join, not a double-join crash; the app
  // object must still be alive afterwards (teardown must not fire early).
  sicnu::TaskCenter::instance().shutdownForTests();
  auto &engine = sicnu::jobs::JobEngine::instance();
  engine.shutdownForTests();
  REQUIRE( QCoreApplication::instance() != nullptr );

  // Reuse is behavioral, not merely "the application object survived": a
  // fresh one-shot job must be accepted after the reset and reach a terminal
  // success state. This fails if shutdownForTests() leaves the engine in the
  // sticky production-terminated state.
  sicnu::jobs::JobRequest request;
  request.algorithmId = "exitpath:reuse";
  request.source = "test";
  const std::string jobId = engine.submit(
      request,
      []( const sicnu::jobs::JobRequest &, sicnu::operators::RSOperatorContext & ) {
        return Json::Value( 1 );
      } );
  REQUIRE( !jobId.empty() );
  REQUIRE( engine.waitForJob( jobId, 10000 ) );
  const auto snapshot = engine.snapshot( jobId );
  REQUIRE( snapshot.has_value() );
  REQUIRE( snapshot->state == sicnu::jobs::JobState::Succeeded );
}

TEST_CASE( "Exit path: terminal shutdown tolerates late cleanup call", "[teardown][r4]" )
{
  REQUIRE( ensureApp() != nullptr );
  sicnu::jobs::JobEngine::instance().shutdown();
  sicnu::jobs::JobEngine::instance().shutdownForTests();
  REQUIRE( QCoreApplication::instance() != nullptr );
}

TEST_CASE( "Exit path child: exitQgis without QGIS application", "[.exitqgis-child]" )
{
  // This hidden case runs in a fresh child process selected by exact name.
  // No ensureApp() call here: the contract under test is the true zero-app
  // state, which is impossible to recreate in the parent once any other
  // case has constructed QgsApplication.
  REQUIRE( QCoreApplication::instance() == nullptr );
  QgsApplication::exitQgis();
  QgsApplication::exitQgis();
  REQUIRE( QCoreApplication::instance() == nullptr );
}

TEST_CASE( "Exit path: exitQgis idempotent with and without QGIS application", "[teardown][r4]" )
{
  REQUIRE( ensureApp() != nullptr );
  // In-process coverage: repeated exitQgis() calls are safe when a
  // QgsApplication exists.
  QgsApplication::exitQgis();
  QgsApplication::exitQgis();
  REQUIRE( QCoreApplication::instance() != nullptr );

  // Zero-application coverage needs a process that has never constructed
  // the singleton. Run only the hidden child case above; a failure or crash
  // there is surfaced through the child exit status/code.
  QProcess child;
  child.setProcessChannelMode( QProcess::MergedChannels );
  child.start( QCoreApplication::applicationFilePath(),
               { QStringLiteral( "Exit path child: exitQgis without QGIS application" ) } );
  REQUIRE( child.waitForStarted( 10000 ) );
  REQUIRE( child.waitForFinished( 30000 ) );
  INFO( child.readAll().toStdString() );
  REQUIRE( child.exitStatus() == QProcess::NormalExit );
  REQUIRE( child.exitCode() == 0 );
}
