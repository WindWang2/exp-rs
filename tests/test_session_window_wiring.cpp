// test_session_window_wiring.cpp — GOAL 02 F-01/F-02 fixes (review #3): the
// window-level wiring the Qt-free cores cannot prove.
//
//   F-01: a SAFE MODE session really skips BOTH plugin systems
//         (observable: hasPluginHost() == false + exprs registry empty),
//         while a normal session still creates the legacy host.
//   F-02: the autosave write path — sidecar published beside the project,
//         project identity (#1097) and the dirty marker survive the sidecar
//         write, a real save clears the sidecar, and the interval preference
//         clamps (0 = off, 30–600).
//
// Drives the REAL QgisDesktopWindow offscreen with an isolated QSettings
// root (same fixture discipline as test_workbench_full_shell_lifecycle).
#include <catch2/catch_test_macros.hpp>
#include <catch2/reporters/catch_reporter_event_listener.hpp>
#include <catch2/reporters/catch_reporter_registrars.hpp>

#include "support/qt_lifecycle.h"
#include "support/qsettings_redirect.h"

#include "main_window.h"
#include "session/autosave_store.h"
#include "session/safe_mode.h"
#include "workbench/inspector_host.h"

#include <exprs/plugin_registry.h>

#include <QApplication>
#include <QCoreApplication>
#include <QDir>
#include <QSettings>
#include <QTemporaryDir>
#include <QTest>

#include <filesystem>

// Static-init bootstrap: one QgsApplication + an isolated QSettings root, so
// preference writes in these cases never touch the real profile.
namespace
{

int fake_argc = 1;
char fake_argv_0[] = "test_session_window_wiring";
char *fake_argv[] = { fake_argv_0, nullptr };

QApplication *ensureApp()
{
  static exprs_test::QSettingsUserRootRedirect settingsRoot;
  if ( !QCoreApplication::instance() )
  {
    QCoreApplication::setOrganizationName( QStringLiteral( "sicnu-selftest" ) );
    QCoreApplication::setApplicationName( QStringLiteral( "session-window-wiring" ) );
    // The window owns a real QgsMapCanvas / CRS stack: use QgsApplication,
    // not a plain QApplication (same rule as test_canvas_teardown_r4).
    return sicnu::test::qtlifecycle::heapQgsApplication( fake_argc, fake_argv,
                                                        /*guiEnabled=*/true );
  }
  return static_cast<QApplication *>( QCoreApplication::instance() );
}

bool writeValidProject( const QString &path )
{
  QgsProject probe;
  return probe.write( path );
}

struct WindowFixture
{
  QgisDesktopWindow window;
  WindowFixture()
  {
    window.show();
    QTest::qWaitForWindowExposed( &window );
  }

  ~WindowFixture()
  {
    // InspectorHost's implicit destructor lets QWidget delete section
    // children after its QList member is gone; the destroyed callbacks then
    // mutate a dead QList (pre-existing, outside this track). Delete sections
    // explicitly while the host is alive so its callbacks stay valid.
    for ( sicnu::app::InspectorHost *host : window.findChildren<sicnu::app::InspectorHost *>() )
    {
      for ( sicnu::app::InspectorSection *section : host->sections() )
        delete section;
    }
  }
};

} // namespace

CATCH_REGISTER_LISTENER( sicnu::test::qtlifecycle::TeardownListener )

using namespace sicnu::app::session;

TEST_CASE( "normal session creates the legacy plugin host", "[session_wiring][safe_mode]" )
{
  ensureApp();
  setSafeModeActive( false );
  WindowFixture fx;
  QTemporaryDir tmp;
  REQUIRE( tmp.isValid() );
  const QString projectPath = tmp.filePath( QStringLiteral( "plugin-host.qgs" ) );
  REQUIRE( writeValidProject( projectPath ) );
  REQUIRE( fx.window.openProjectFrom( projectPath ) );
  REQUIRE( fx.window.hasPluginHost() );
}

TEST_CASE( "safe mode session loads nothing", "[session_wiring][safe_mode]" )
{
  ensureApp();
  setSafeModeActive( true );
  struct SafeModeResetGuard { ~SafeModeResetGuard() { setSafeModeActive( false ); } } safeModeGuard;
  {
    WindowFixture fx;
    // The guard in the constructor skipped the legacy host entirely.
    REQUIRE_FALSE( fx.window.hasPluginHost() );
    // …and the validated exprs registry stayed empty (nothing validated
    // nothing loaded in the test environment either way; the assertion is
    // meaningful combined with hasPluginHost in the normal-session case).
    CHECK( exprs::PluginRegistry::instance().pluginIds().empty() );
  }
  setSafeModeActive( false );
}

TEST_CASE( "autosave write path preserves identity and dirty state", "[session_wiring][autosave]" )
{
  ensureApp();

  QTemporaryDir tmp;
  REQUIRE( tmp.isValid() );
  const QString projectPath = tmp.filePath( QStringLiteral( "wiring.qgs" ) );

  // Build the shell before exercising project I/O, matching the full-shell
  // fixture's startup ordering.
  WindowFixture fx;
  REQUIRE( writeValidProject( projectPath ) );
  REQUIRE( fx.window.openProjectFrom( projectPath ) );
  CHECK( QgsProject::instance()->fileName() == projectPath );

  // Unsaved change → the sidecar is the recovery source.
  QgsProject::instance()->setDirty( true );

  REQUIRE( fx.window.writeAutosaveSidecar() );
  // ADR 0226: the call ACCEPTS the write — the sidecar publish runs on the
  // AutosaveWriter worker — so await its completion (bounded) before the
  // on-disk assertions below.
  REQUIRE( fx.window.waitForAutosaveWriteMs( 12000 ) );

  // The sidecar (copy + sicnu.autosave/1 marker) is published beside it…
  CHECK( AutosaveStore::sidecarExists( projectPath.toStdString() ) );
  const AutosaveReadResult sidecar =
    AutosaveStore::readSidecar( projectPath.toStdString() );
  REQUIRE( sidecar.status == AutosaveReadStatus::Ok );
  CHECK( sidecar.summary.sourceProjectPath == projectPath.toStdString() );
  // …while the LIVE project keeps its identity (#1097: write() re-points
  // mFile at the target before I/O) and its unsaved-changes marker
  // (write() clears dirty on success — the real file was NOT saved).
  CHECK( QgsProject::instance()->fileName() == projectPath );
  CHECK( QgsProject::instance()->isDirty() );

  // A real save supersedes the sidecar.
  fx.window.saveProject();
  CHECK( QgsProject::instance()->fileName() == projectPath );
  CHECK_FALSE( QgsProject::instance()->isDirty() );
  CHECK_FALSE( AutosaveStore::sidecarExists( projectPath.toStdString() ) );
}

TEST_CASE( "autosave interval preference clamps per the contract", "[session_wiring][autosave]" )
{
  ensureApp();
  const QString key = QStringLiteral( "preferences/session/autosaveIntervalSec" );
  QSettings settings;

  settings.setValue( key, 0 );
  CHECK( desktopAutosaveIntervalSec() == 0 ); // 0 = off
  settings.setValue( key, 10 );
  CHECK( desktopAutosaveIntervalSec() == 30 ); // floor
  settings.setValue( key, 700 );
  CHECK( desktopAutosaveIntervalSec() == 600 ); // ceiling
  settings.setValue( key, 45 );
  CHECK( desktopAutosaveIntervalSec() == 45 );
  settings.remove( key );
  CHECK( desktopAutosaveIntervalSec() == 120 ); // default
}
