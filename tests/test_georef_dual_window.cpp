#include <catch2/catch_test_macros.hpp>
#include <catch2/reporters/catch_reporter_event_listener.hpp>
#include <catch2/reporters/catch_reporter_registrars.hpp>

#include "qgsgeoreferencermainwindow.h"
#include "qgsgeoref_image_to_map_window.h"
#include "qgsgcplistwidget.h"
#include "qgsmapcanvas.h"
#include "qgspointxy.h"
#include "rs_georef_params_panel.h"
#include "rs_georef_task_list.h"

#include <QAction>
#include <QApplication>
#include <QLabel>
#include <QFile>
#include <QTextStream>
#include <QTemporaryDir>
#include <QSplitter>

#include "support/qt_lifecycle.h"

CATCH_REGISTER_LISTENER( sicnu::test::qtlifecycle::TeardownListener )

static int argc = 1;
static char arg0[] = "test_georef_dual_window";
static char *argv[] = { arg0, nullptr };
static QApplication *app = []() {
  return sicnu::test::qtlifecycle::heapQApplication( argc, argv );
}();

TEST_CASE( "I2I window has horizontal twin canvases and dual session maps",
           "[georef][dual][wave_e]" )
{
  QgsGeoreferencerMainWindow w( nullptr, nullptr );
  w.setWindowTitle( QStringLiteral( "Image Registration · Image 2 Image" ) );
  // Existing objectNames on the I2I shell
  auto *src = w.findChild<QgsMapCanvas *>( QStringLiteral( "rsSrcCanvas" ) );
  auto *ref = w.findChild<QgsMapCanvas *>( QStringLiteral( "rsRefCanvas" ) );
  REQUIRE( src != nullptr );
  REQUIRE( ref != nullptr );
  REQUIRE( w.srcSessionMap() != nullptr );
  REQUIRE( w.dstSessionMap() != nullptr );
  REQUIRE( w.srcSessionMap() != w.dstSessionMap() );
  auto *splitter = w.findChild<QSplitter *>( QStringLiteral( "rsGeorefSplitter" ) );
  REQUIRE( splitter != nullptr );
  REQUIRE( splitter->orientation() == Qt::Horizontal );

  REQUIRE( w.findChild<QWidget *>( QStringLiteral( "rsGeorefModeToggle" ) ) == nullptr );

  auto *panel = w.findChild<RsGeorefParamsPanel *>();
  REQUIRE( panel != nullptr );
  REQUIRE( panel->profile() == RsGeorefParamsPanel::Profile::ImageToImage );

  auto *tasks = w.findChild<RsGeorefTaskList *>( QStringLiteral( "rsGeorefTaskList" ) );
  REQUIRE( tasks != nullptr );
  REQUIRE( tasks->entryCount() == 0 );

  // Warp / Base captions above each canvas
  auto *srcLabel = w.findChild<QLabel *>( QStringLiteral( "rsSrcLayerLabel" ) );
  auto *refLabel = w.findChild<QLabel *>( QStringLiteral( "rsRefLayerLabel" ) );
  REQUIRE( srcLabel != nullptr );
  REQUIRE( refLabel != nullptr );
  REQUIRE( srcLabel->text().contains( QStringLiteral( "Warp" ) ) );
  REQUIRE( refLabel->text().contains( QStringLiteral( "Base" ) ) );
}

TEST_CASE( "I2M window has SRC canvas only (map coords via dialog / main canvas)",
           "[georef][dual][wave_e]" )
{
  QgsGeorefImageToMapWindow w( nullptr, nullptr );
  auto *src = w.findChild<QgsMapCanvas *>( QStringLiteral( "rsGeorefI2MSrcCanvas" ) );
  REQUIRE( src != nullptr );
  // QGIS-style I2M: no embedded base/map panel; destination from dialog or main map.
  REQUIRE( w.dstCanvas() == nullptr );
  REQUIRE( w.usesMapCoordsDialogForGcp() == true );
  REQUIRE( w.srcSessionMap() != nullptr );
  REQUIRE( w.dstSessionMap() == nullptr );

  auto *srcLabel = w.findChild<QLabel *>( QStringLiteral( "rsGeorefI2MSrcLayerLabel" ) );
  REQUIRE( srcLabel != nullptr );
  REQUIRE( srcLabel->text().contains( QStringLiteral( "Warp" ) ) );
}

TEST_CASE( "I2I GCP tools disabled until both source and reference open", "[georef][dual][tools]" )
{
  QgsGeoreferencerMainWindow w( nullptr, nullptr );
  auto *add = w.findChild<QAction *>( QStringLiteral( "rsGeorefAddPointAction" ) );
  auto *move = w.findChild<QAction *>( QStringLiteral( "rsGeorefMovePointAction" ) );
  auto *del = w.findChild<QAction *>( QStringLiteral( "rsGeorefDeletePointAction" ) );
  REQUIRE( add != nullptr );
  REQUIRE( move != nullptr );
  REQUIRE( del != nullptr );
  REQUIRE_FALSE( add->isEnabled() );
  REQUIRE_FALSE( move->isEnabled() );
  REQUIRE_FALSE( del->isEnabled() );
}

TEST_CASE( "I2M GCP tools disabled until source open", "[georef][dual][tools]" )
{
  QgsGeorefImageToMapWindow w( nullptr, nullptr );
  auto *add = w.findChild<QAction *>( QStringLiteral( "rsGeorefI2MAddPointAction" ) );
  REQUIRE( add != nullptr );
  REQUIRE_FALSE( add->isEnabled() );
}

namespace
{
// 300x300 CRS-less ASCII grid anchored at (0,0) with 1-unit cells: covers the
// picked map coordinates below without any CRS transform in between.
QString writeAsciiGrid( const QString &path )
{
  QFile file( path );
  REQUIRE( file.open( QIODevice::WriteOnly | QIODevice::Text ) );
  QTextStream out( &file );
  constexpr int kSize = 300;
  out << "ncols " << kSize << "\nnrows " << kSize
      << "\nxllcorner 0\nyllcorner 0\ncellsize 1\nNODATA_value -9999\n";
  for ( int row = 0; row < kSize; ++row )
  {
    for ( int col = 0; col < kSize; ++col )
      out << ( ( row + col ) % 7 ) << ( col + 1 < kSize ? " " : "\n" );
  }
  return path;
}
} // namespace

TEST_CASE( "I2I accepts a legitimate source pick at the raster origin", "[georef][dual][gcp]" )
{
  QgsGeoreferencerMainWindow w( nullptr, nullptr );
  QTemporaryDir rasters;
  REQUIRE( rasters.isValid() );
  const QString warpPath = writeAsciiGrid( rasters.filePath( QStringLiteral( "warp.asc" ) ) );
  const QString basePath = writeAsciiGrid( rasters.filePath( QStringLiteral( "base.asc" ) ) );
  REQUIRE( w.loadSourceRaster( warpPath ) );
  REQUIRE( w.loadReferenceRaster( basePath ) );

  // (0,0) is a valid source coordinate on CRS-less rasters anchored at the
  // origin. The pending-pick state, not the coordinate value, is what tells a
  // real source click apart from an uninitialized/default point.
  w.pickSourceForTest( QgsPointXY( 0, 0 ) );
  REQUIRE( w.hasPendingSourceForTest() );
  w.pickDestForTest( QgsPointXY( 100, 200 ) );

  REQUIRE( w.gcpCountForTest() == 1 );
  auto *table = w.findChild<QgsGCPListWidget *>( QStringLiteral( "rsGcpTable" ) );
  REQUIRE( table != nullptr );
  REQUIRE( table->model() != nullptr );
  CHECK( table->model()->data( table->model()->index( 0, 2 ), Qt::EditRole ).toDouble() == 0.0 );
  CHECK( table->model()->data( table->model()->index( 0, 3 ), Qt::EditRole ).toDouble() == 0.0 );
  CHECK( table->model()->data( table->model()->index( 0, 6 ), Qt::EditRole ).toDouble() == 100.0 );
  CHECK( table->model()->data( table->model()->index( 0, 7 ), Qt::EditRole ).toDouble() == 200.0 );
}

TEST_CASE( "I2I dual-canvas GCP pick arms both tools and appends pair", "[georef][dual][gcp]" )
{
  QgsGeoreferencerMainWindow w( nullptr, nullptr );
  auto *add = w.findChild<QAction *>( QStringLiteral( "rsGeorefAddPointAction" ) );
  REQUIRE( add != nullptr );
  // Real Warp + Base layers: since #1005 a pick with no loaded layer fails
  // closed (never becomes a GCP), so the pick/commit path needs both open.
  // CRS-less grids keep canvas picks == layer coordinates.
  QTemporaryDir rasters;
  REQUIRE( rasters.isValid() );
  const QString warpPath = writeAsciiGrid( rasters.filePath( QStringLiteral( "warp.asc" ) ) );
  const QString basePath = writeAsciiGrid( rasters.filePath( QStringLiteral( "base.asc" ) ) );
  REQUIRE( w.loadSourceRaster( warpPath ) );
  REQUIRE( w.loadReferenceRaster( basePath ) );
  REQUIRE( add->isEnabled() ); // the gate opened on its own
  add->setChecked( true );
  REQUIRE( w.srcCanvas() != nullptr );
  REQUIRE( w.dstCanvas() != nullptr );
  REQUIRE( w.srcCanvas()->mapTool() != nullptr );
  REQUIRE( w.dstCanvas()->mapTool() != nullptr );
  REQUIRE( w.srcCanvas()->mapTool() != w.dstCanvas()->mapTool() );

  REQUIRE( w.gcpCountForTest() == 0 );
  REQUIRE_FALSE( w.hasPendingSourceForTest() );

  // Dest first → no GCP (must pick SRC first).
  w.pickDestForTest( QgsPointXY( 100, 200 ) );
  REQUIRE( w.gcpCountForTest() == 0 );

  w.pickSourceForTest( QgsPointXY( 10, 20 ) );
  REQUIRE( w.hasPendingSourceForTest() );
  REQUIRE( w.gcpCountForTest() == 0 );

  w.pickDestForTest( QgsPointXY( 100, 200 ) );
  REQUIRE_FALSE( w.hasPendingSourceForTest() );
  REQUIRE( w.gcpCountForTest() == 1 );

  // Source must not collapse to (0,0) — regression for empty SRC column.
  {
    auto *table = w.findChild<QgsGCPListWidget *>( QStringLiteral( "rsGcpTable" ) );
    REQUIRE( table != nullptr );
    REQUIRE( table->model() != nullptr );
    // Columns: Enabled, ID, SrcMapX, SrcMapY, SrcCol, SrcRow, DstMapX, DstMapY, ...
    const double sx = table->model()->data( table->model()->index( 0, 2 ), Qt::EditRole ).toDouble();
    const double sy = table->model()->data( table->model()->index( 0, 3 ), Qt::EditRole ).toDouble();
    const double dx = table->model()->data( table->model()->index( 0, 6 ), Qt::EditRole ).toDouble();
    const double dy = table->model()->data( table->model()->index( 0, 7 ), Qt::EditRole ).toDouble();
    REQUIRE( sx == 10.0 );
    REQUIRE( sy == 20.0 );
    REQUIRE( dx == 100.0 );
    REQUIRE( dy == 200.0 );
  }

  // Second pair
  w.pickSourceForTest( QgsPointXY( 30, 40 ) );
  w.pickDestForTest( QgsPointXY( 130, 240 ) );
  REQUIRE( w.gcpCountForTest() == 2 );

  // Canvas badge items should exist on both SRC and REF scenes.
  auto *src = w.srcCanvas();
  auto *ref = w.dstCanvas();
  REQUIRE( src != nullptr );
  REQUIRE( ref != nullptr );
  REQUIRE( src->scene() != nullptr );
  REQUIRE( ref->scene() != nullptr );
  // At least 2 graphics items per canvas (one badge per GCP); scenes may
  // also hold other items, so only require non-empty item lists.
  REQUIRE( src->scene()->items().size() >= 2 );
  REQUIRE( ref->scene()->items().size() >= 2 );
}
