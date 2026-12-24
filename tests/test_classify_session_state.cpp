#include <catch2/catch_approx.hpp>
#include "support/qsettings_redirect.h"
#include <catch2/catch_test_macros.hpp>
#include <QApplication>
#include <QCoreApplication>
#include <QSettings>
#include <QWidget>

#include "rs_classify_session_state.h"

using Catch::Approx;

// X-BUILD-01-F04: parallel ctest runs of this binary used to share the
// default QSettings root with every sibling process — redirect before any
// case touches settings.
static exprs_test::QSettingsUserRootRedirect s_settingsRedirect;

namespace {
  int argc = 1;
  char arg0[] = "test";
  char *argv[] = { arg0, nullptr };
  // QWidget requires QApplication (not QCoreApplication alone).
  void ensureCore()
  {
    if ( !QCoreApplication::instance() )
      static QApplication app( argc, argv );
    QCoreApplication::setOrganizationName( QStringLiteral( "SicnuRsTest" ) );
    QCoreApplication::setApplicationName( QStringLiteral( "ClassifyTest" ) );
  }
}

TEST_CASE( "SessionState: dirty mark and clear", "[classify][session]" )
{
  ensureCore();
  RsClassifySessionState s;
  REQUIRE_FALSE( s.isDirty() );
  s.markDirty();
  REQUIRE( s.isDirty() );
  s.clearDirty();
  REQUIRE_FALSE( s.isDirty() );
}

TEST_CASE( "SessionState: workflow snapshot round-trip", "[classify][session]" )
{
  ensureCore();
  QSettings().clear();

  RsClassifySessionState::WorkflowSnapshot in;
  in.lastSourcePath = QStringLiteral( "/tmp/src.tif" );
  in.lastOutputPath = QStringLiteral( "/tmp/out.tif" );
  in.lastRoisPath = QStringLiteral( "/tmp/rois.shp" );
  in.lastModelPath = QStringLiteral( "/tmp/model.yml" );
  in.classifierKind = 1;
  in.trainRatio = 0.8;
  in.wandTolerance = 15.5;

  RsClassifySessionState s;
  s.saveWorkflow( in );
  s.setLastRoisPath( in.lastRoisPath );

  const auto out = s.restoreWorkflow();
  REQUIRE( out.lastSourcePath == QStringLiteral( "/tmp/src.tif" ) );
  REQUIRE( out.lastOutputPath == QStringLiteral( "/tmp/out.tif" ) );
  REQUIRE( out.lastRoisPath == QStringLiteral( "/tmp/rois.shp" ) );
  REQUIRE( out.lastModelPath == QStringLiteral( "/tmp/model.yml" ) );
  REQUIRE( out.classifierKind == 1 );
  REQUIRE( out.trainRatio == Approx( 0.8 ) );
  REQUIRE( out.wandTolerance == Approx( 15.5 ) );
  REQUIRE( s.lastRoisPath() == QStringLiteral( "/tmp/rois.shp" ) );
}

TEST_CASE( "SessionState: window geometry save/restore", "[classify][session]" )
{
  ensureCore();
  QSettings().remove( QStringLiteral( "Classification/geometry" ) );

  QWidget w;
  w.resize( 640, 480 );
  w.move( 12, 34 );
  RsClassifySessionState s;
  s.saveWindow( &w );

  QWidget w2;
  w2.resize( 320, 200 ); // deliberately different: a no-op restore must fail below
  s.restoreWindow( &w2 );
  QSettings st;
  REQUIRE( st.contains( QStringLiteral( "Classification/geometry" ) ) );
  // The restore itself is under test, not just the key's existence: the
  // saved size must round-trip (offscreen/headless window managers do not
  // resize top-level windows, but restoreGeometry applies the size
  // regardless when the bytes are really consumed).
  REQUIRE( w2.size() == QSize( 640, 480 ) );
}
