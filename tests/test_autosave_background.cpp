// test_autosave_background.cpp — GOAL 03 (autosave-background-write-202701,
// ADR 0226): the UI thread must not wait for the autosave sidecar's disk I/O.
//
// WP-A measurement harness (runs against BOTH the pre-change synchronous
// path and the post-change staging path — the same case produces the A/B
// numbers recorded in BASELINE.md §4):
//   - trigger-to-return wall time of writeAutosaveSidecar() on a few-layer
//     and a many-layer synthetic project, median of 5 runs each.
// The post-change gates (responsiveness under an injected background delay,
// publish equivalence, in-flight merge, failure + close flush) join this
// file with WP-B/WP-C.
//
// Drives the REAL QgisDesktopWindow offscreen with an isolated QSettings
// root (same fixture discipline as test_session_window_wiring).
#include <catch2/catch_test_macros.hpp>
#include <catch2/reporters/catch_reporter_event_listener.hpp>
#include <catch2/reporters/catch_reporter_registrars.hpp>

#include "support/qt_lifecycle.h"
#include "support/qsettings_redirect.h"

#include "main_window.h"
#include "session/autosave_store.h"
#include "workbench/inspector_host.h"

#include <exprs/plugin_registry.h>

#include <QApplication>
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QSettings>
#include <QTemporaryDir>
#include <QTest>

#include <qgsproject.h>
#include <qgsvectorlayer.h>

#include <algorithm>
#include <vector>

// Static-init bootstrap: one QgsApplication + an isolated QSettings root, so
// preference writes in these cases never touch the real profile.
namespace
{

int fake_argc = 1;
char fake_argv_0[] = "test_autosave_background";
char *fake_argv[] = { fake_argv_0, nullptr };

QApplication *ensureApp()
{
  static exprs_test::QSettingsUserRootRedirect settingsRoot;
  if ( !QCoreApplication::instance() )
  {
    QCoreApplication::setOrganizationName( QStringLiteral( "sicnu-selftest" ) );
    QCoreApplication::setApplicationName( QStringLiteral( "autosave-background" ) );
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
    for ( sicnu::app::InspectorHost *host : window.findChildren<sicnu::app::InspectorHost *>() )
    {
      for ( sicnu::app::InspectorSection *section : host->sections() )
        delete section;
    }
  }
};

QgsVectorLayer *makeMemoryLayer( const QString &name )
{
  auto *layer = new QgsVectorLayer(
    QStringLiteral( "Point?crs=EPSG:4326&field=id:integer" ), name, QStringLiteral( "memory" ) );
  return layer;
}

void addMemoryLayers( int count )
{
  for ( int i = 0; i < count; ++i )
    QgsProject::instance()->addMapLayer(
      makeMemoryLayer( QStringLiteral( "layer-%1" ).arg( i ) ), true, false );
}

long long medianOf( std::vector<long long> samples )
{
  std::sort( samples.begin(), samples.end() );
  return samples.empty() ? -1 : samples[samples.size() / 2];
}

} // namespace

CATCH_REGISTER_LISTENER( sicnu::test::qtlifecycle::TeardownListener )

using namespace sicnu::app::session;

// The measurement numbers are DATA, not pass/fail assertions: the harness
// prints trigger-to-return medians for the A/B comparison in BASELINE.md §4.
TEST_CASE( "measurement: autosave trigger-to-return medians (few / many layers)",
           "[autosave_background][measurement]" )
{
  ensureApp();

  QTemporaryDir tmp;
  REQUIRE( tmp.isValid() );
  const QString projectPath = tmp.filePath( QStringLiteral( "measure.qgs" ) );

  WindowFixture fx;
  REQUIRE( writeValidProject( projectPath ) );
  REQUIRE( fx.window.openProjectFrom( projectPath ) );

  for ( const int layerCount : { 3, 40 } )
  {
    addMemoryLayers( layerCount );
    QgsProject::instance()->setDirty( true );

    std::vector<long long> samples;
    for ( int run = 0; run < 5; ++run )
    {
      // A post-change run must not sample a busy-merge return: drain the
      // previous publish first (a no-op on the synchronous pre-change path).
      while ( fx.window.autosaveWriteBusy() )
        QTest::qWait( 20 );
      QgsProject::instance()->setDirty( true );
      QElapsedTimer timer;
      timer.start();
      const bool accepted = fx.window.writeAutosaveSidecar();
      const long long elapsedMs = timer.elapsed();
      REQUIRE( accepted );
      samples.push_back( elapsedMs );
      // Drain any event-loop work between runs so each sample starts clean.
      QTest::qWait( 10 );
    }
    // Leave nothing in flight before the next tier (no-op pre-change).
    while ( fx.window.autosaveWriteBusy() )
      QTest::qWait( 20 );

    UNSCOPED_INFO( "MEASUREMENT layers=" << layerCount
                                         << " medianTriggerToReturnMs=" << medianOf( samples ) );
    // …and the write must actually have produced a sidecar on the last run.
    CHECK( AutosaveStore::sidecarExists( projectPath.toStdString() ) );
  }
}
