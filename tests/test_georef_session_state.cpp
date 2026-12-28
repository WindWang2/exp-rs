#include <catch2/catch_test_macros.hpp>
#include "support/qsettings_redirect.h"
#include <QApplication>
#include <QCoreApplication>
#include <QSettings>
#include <QSize>
#include <QPoint>
#include <QWidget>

#include "rs_georeferencing_session.h"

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
    // Binary-unique app name: test_crs_picker_persists used to share
    // "SicnuRsTest/GeorefTest", so parallel one-case-per-process runs of the
    // two binaries cleared each other's conf file mid-assertion (#1392 WP-J).
    QCoreApplication::setOrganizationName( QStringLiteral( "SicnuRsTest" ) );
    QCoreApplication::setApplicationName( QStringLiteral( "GeorefSessionStateTest" ) );
  }

  void removeImageToImageSettings()
  {
    QSettings settings;
    const QString prefix = QStringLiteral( "Georeferencer/ImageToImage/" );
    for ( const char *key : { "mode", "transformMethod", "resamplingMethod",
                              "lastSourcePath", "lastRefPath", "lastOutputPath",
                              "lastDemPath", "lastPointsPath", "lastDestCrs",
                              "demZOffset", "syncZoom", "geometry" } )
      settings.remove( prefix + QLatin1String( key ) );
  }

  struct ImageToImageSettingsCleanup
  {
    ImageToImageSettingsCleanup() { removeImageToImageSettings(); }
    ~ImageToImageSettingsCleanup() { removeImageToImageSettings(); }
  };
}

TEST_CASE( "RsGeoreferencingSession: dirty mark and clear", "[georef][session]" )
{
  ensureCore();
  RsGeoreferencingSession s;
  REQUIRE_FALSE( s.isDirty() );
  s.markDirty();
  REQUIRE( s.isDirty() );
  s.clearDirty();
  REQUIRE_FALSE( s.isDirty() );
}

TEST_CASE( "RsGeoreferencingSession: workflow snapshot round-trip", "[georef][session]" )
{
  ensureCore();
  // Do not clear the whole application settings scope: sibling tests store
  // unrelated keys under the same org/app. The scoped guard removes only this
  // workflow's keys both before and after the case, including failure exits.
  const ImageToImageSettingsCleanup settingsCleanup;

  RsGeoreferencingSession::WorkflowSnapshot in;
  in.mode = 1;
  in.transformMethod = 2;
  in.resamplingMethod = 1;
  in.lastSourcePath = QStringLiteral( "/tmp/src.tif" );
  in.lastRefPath = QStringLiteral( "/tmp/ref.tif" );
  in.lastOutputPath = QStringLiteral( "/tmp/out.tif" );
  in.lastDemPath = QStringLiteral( "/tmp/dem.tif" );
  in.lastPointsPath = QStringLiteral( "/tmp/a.points" );
  in.lastDestCrsAuthId = QStringLiteral( "EPSG:32650" );
  in.demZOffset = 12.5;
  in.syncZoom = false;

  RsGeoreferencingSession s;
  s.saveWorkflow( in );
  s.setLastPointsPath( in.lastPointsPath, QStringLiteral( "i2i" ) );

  const auto out = s.restoreWorkflow( 1 );
  REQUIRE( out.mode == 1 );
  REQUIRE( out.transformMethod == 2 );
  REQUIRE( out.resamplingMethod == 1 );
  REQUIRE( out.lastSourcePath == QStringLiteral( "/tmp/src.tif" ) );
  REQUIRE( out.lastRefPath == QStringLiteral( "/tmp/ref.tif" ) );
  REQUIRE( out.lastOutputPath == QStringLiteral( "/tmp/out.tif" ) );
  REQUIRE( out.lastDemPath == QStringLiteral( "/tmp/dem.tif" ) );
  REQUIRE( out.lastPointsPath == QStringLiteral( "/tmp/a.points" ) );
  REQUIRE( out.lastDestCrsAuthId == QStringLiteral( "EPSG:32650" ) );
  REQUIRE( out.demZOffset == 12.5 );
  REQUIRE( out.syncZoom == false );
  REQUIRE( s.lastPointsPath() == QStringLiteral( "/tmp/a.points" ) );
}

TEST_CASE( "RsGeoreferencingSession: window geometry save/restore", "[georef][session]" )
{
  ensureCore();
  const ImageToImageSettingsCleanup settingsCleanup;
  const QString key = QStringLiteral( "Georeferencer/ImageToImage/geometry" );

  QWidget w;
  w.resize( 640, 480 );
  w.move( 12, 34 );
  RsGeoreferencingSession s;
  s.saveWindow( &w, QStringLiteral( "i2i" ) );

  QSettings st;
  REQUIRE( st.contains( key ) );
  REQUIRE_FALSE( st.value( key ).toByteArray().isEmpty() );

  QWidget w2;
  w2.resize( 320, 200 );
  w2.move( 200, 160 );
  s.restoreWindow( &w2, QStringLiteral( "i2i" ) );
  // Key existence alone would pass even if restoreWindow were an empty
  // implementation. The saved geometry must be behaviorally applied.
  CHECK( w2.size() == QSize( 640, 480 ) );
  CHECK( w2.pos() == QPoint( 12, 34 ) );
}

// UI3-01-F15: builds before the per-workflow prefix split (a1029d69d9) wrote
// flat Georeferencer/<key> settings. An upgrade must keep honoring them —
// read-through fallback, scoped keys still win when present.
TEST_CASE( "RsGeoreferencingSession: legacy flat-prefix settings survive the workflow split",
           "[georef][session]" )
{
  ensureCore();
  struct LegacyCleanup
  {
    ~LegacyCleanup()
    {
      QSettings s;
      for ( const char *key : { "mode", "lastPointsPath", "lastDestCrs",
                                "demZOffset", "syncZoom" } )
        s.remove( QStringLiteral( "Georeferencer/%1" ).arg( QLatin1String( key ) ) );
    }
  } cleanup;

  QSettings settings;
  settings.setValue( QStringLiteral( "Georeferencer/lastPointsPath" ),
                     QStringLiteral( "/legacy/a.points" ) );
  settings.setValue( QStringLiteral( "Georeferencer/lastDestCrs" ),
                     QStringLiteral( "EPSG:4326" ) );
  settings.setValue( QStringLiteral( "Georeferencer/demZOffset" ), 3.25 );
  settings.setValue( QStringLiteral( "Georeferencer/syncZoom" ), true );

  // Restore the ImageToMap scope (no scoped keys written): the legacy flat
  // values must come through with their original types.
  RsGeoreferencingSession s;
  const auto out = s.restoreWorkflow( 0 );
  REQUIRE( out.lastPointsPath == QStringLiteral( "/legacy/a.points" ) );
  REQUIRE( out.lastDestCrsAuthId == QStringLiteral( "EPSG:4326" ) );
  REQUIRE( out.demZOffset == 3.25 );
  REQUIRE( out.syncZoom == true );
  REQUIRE( s.lastPointsPath() == QStringLiteral( "/legacy/a.points" ) );
}
