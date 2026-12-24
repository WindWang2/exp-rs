// SICNU GEO RS — RPC DEM visibility: method-driven on I2M profile (dual-window redesign).
//
// Verifies that:
//   - Image 2 Image shell pins I2I profile: DEM hidden, mode toggle hidden.
//   - Params panel ImageToMap profile can show DEM when RPC method is selected.
//   - I2M window is QGIS-style: source canvas only (map coords dialog / main map).

#include <catch2/catch_test_macros.hpp>
#include <catch2/reporters/catch_reporter_event_listener.hpp>
#include <catch2/reporters/catch_reporter_registrars.hpp>

#include <QApplication>
#include <QStandardPaths>
#include <QSettings>
#include <QSplitter>

#include "qgsgcptransformer.h"
#include "qgsgeoreferencermainwindow.h"
#include "qgsgeoref_image_to_map_window.h"
#include "qgsmapcanvas.h"
#include "rs_georef_mode_toggle.h"
#include "rs_georef_params_panel.h"

#include "support/qt_lifecycle.h"

CATCH_REGISTER_LISTENER( sicnu::test::qtlifecycle::TeardownListener )

namespace
{
  int fake_argc = 1;
  char fake_argv0[] = "test";
  char *fake_argv[] = { fake_argv0, nullptr };

  QApplication *ensureApp()
  {
    if ( !QCoreApplication::instance() )
    {
      // X-TE-01-F05: the panel persists lastDestCrs through the DEFAULT
      // QSettings — without isolation the test writes the developer's (or
      // shared CI account's) real profile. Test-mode standard paths plus a
      // pid-unique organization keep every write inside a scratch domain.
      QCoreApplication::setOrganizationName(
        QStringLiteral( "SICNU-Test-GeorefRpc-%1" ).arg( QCoreApplication::applicationPid() ) );
      QCoreApplication::setApplicationName( QStringLiteral( "SICNU GEO RS" ) );
      QStandardPaths::setTestModeEnabled( true );
      return sicnu::test::qtlifecycle::heapQApplication( fake_argc, fake_argv );
    }
    return static_cast<QApplication *>( QCoreApplication::instance() );
  }
}

TEST_CASE( "I2I shell: DEM hidden and no mode toggle widget",
           "[georef][window][rpc]" )
{
  ensureApp();
  QgsGeoreferencerMainWindow w( nullptr );

  auto *panel = w.findChild<RsGeorefParamsPanel *>();
  REQUIRE( panel != nullptr );
  REQUIRE( panel->profile() == RsGeorefParamsPanel::Profile::ImageToImage );
  REQUIRE_FALSE( panel->isDemSectionVisible() );
  REQUIRE( w.findChild<RsGeorefModeToggle *>() == nullptr );
}

TEST_CASE( "params panel I2M can show dem for RPC", "[georef][panel]" )
{
  ensureApp();
  RsGeorefParamsPanel p;
  p.setProfile( RsGeorefParamsPanel::Profile::ImageToMap );
  p.setTransformMethod( QgsGcpTransformerInterface::TransformMethod::RpcPhysical );
  p.setRpcMode( true );
  REQUIRE( p.isDemSectionVisible() );

  p.setProfile( RsGeorefParamsPanel::Profile::ImageToImage );
  p.setRpcMode( false );
  REQUIRE_FALSE( p.isDemSectionVisible() );
}

TEST_CASE( "I2M window is QGIS-style source-only with map-coords GCP", "[georef][dual]" )
{
  ensureApp();
  QgsGeorefImageToMapWindow w( nullptr, nullptr );
  auto *src = w.findChild<QgsMapCanvas *>( QStringLiteral( "rsGeorefI2MSrcCanvas" ) );
  REQUIRE( src != nullptr );
  // No embedded base/map panel (destination is main map or typed coords).
  auto *map = w.findChild<QgsMapCanvas *>( QStringLiteral( "rsGeorefI2MMapCanvas" ) );
  REQUIRE( map == nullptr );
  REQUIRE( w.dstCanvas() == nullptr );
  REQUIRE( w.usesMapCoordsDialogForGcp() );

  auto *panel = w.findChild<RsGeorefParamsPanel *>();
  REQUIRE( panel != nullptr );
  REQUIRE( panel->profile() == RsGeorefParamsPanel::Profile::ImageToMap );
}

TEST_CASE( "leaving RPC mode restores the user's destination CRS [UI-09-F03]",
           "[georef][panel][rpc]" )
{
  ensureApp();
  RsGeorefParamsPanel p;
  p.setProfile( RsGeorefParamsPanel::Profile::ImageToMap );
  const QgsCoordinateReferenceSystem utm( QStringLiteral( "EPSG:32650" ) );
  p.setDestCrs( utm );
  REQUIRE( p.destCrs().authid() == utm.authid() );

  // Entering RPC mode still forces WGS84 (the #363 compatibility rule).
  p.setRpcMode( true );
  REQUIRE( p.destCrs().authid() == QStringLiteral( "EPSG:4326" ) );

  // Exiting restores the user's CRS instead of stranding the persisted
  // lastDestCrs setting at EPSG:4326.
  p.setRpcMode( false );
  CHECK( p.destCrs().authid() == utm.authid() );

  // Keep the persisted setting clean for sibling tests.
  QSettings().setValue( QStringLiteral( "Georeferencer/lastDestCrs" ), QString() );
}
