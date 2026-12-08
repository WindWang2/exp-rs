/***************************************************************************
  tests/test_gui_swarm_w2_19.cpp — Cluster W2-19 regression cases.

  Pins the locally observable repairs from this cluster:
    * negative Bézier handle indices are refused instead of being truncated
      to anchor 0 by integer division (R1-gui-P2-28);
    * a destroyed optional map-tool button clears QgsMapTool::button()
      (R1-gui-P2-27);
    * layout item GUI metadata ids keep increasing after a removal instead
      of reusing count() and overwriting an existing entry (R1-gui-P2-24).
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include "qgsapplication.h"
#include "qgsbezierdata.h"
#include "qgslayoutitemguiregistry.h"
#include "qgsmapcanvas.h"
#include "qgsmaptoolpan.h"

#include <QToolButton>

namespace
{
void ensureQgisApplication()
{
  static int argc = 1;
  static char name[] = "test_gui_swarm_w2_19";
  static char *argv[] = { name, nullptr };
  static auto *application = new QgsApplication( argc, argv, false );
  (void)application;
}
} // namespace

TEST_CASE( "bezier data refuses negative handle indices", "[gui][w2_19][bezier]" )
{
  QgsBezierData data;
  data.addAnchor( QgsPoint( 1, 2 ) );

  // index / 2 truncates -1 to 0, so a negative index used to edit anchor 0.
  data.moveHandle( -1, QgsPoint( 9, 9 ) );
  CHECK( data.handle( 0 ) == data.anchor( 0 ) );

  data.moveHandle( 0, QgsPoint( 7, 7 ) );
  CHECK( data.handle( 0 ) == QgsPoint( 7, 7 ) );

  data.retractHandle( -1 );
  CHECK( data.handle( 0 ) == QgsPoint( 7, 7 ) );

  CHECK( data.handle( -1 ) != QgsPoint( 7, 7 ) );
}

TEST_CASE( "map tool button pointer clears when the button dies", "[gui][w2_19][maptool]" )
{
  ensureQgisApplication();
  QgsMapCanvas canvas;
  QgsMapToolPan tool( &canvas );

  auto *button = new QToolButton();
  tool.setButton( button );
  REQUIRE( tool.button() == button );

  delete button;
  CHECK( tool.button() == nullptr );
}

TEST_CASE( "layout item gui metadata ids survive removals", "[gui][w2_19][layout]" )
{
  ensureQgisApplication();
  QgsLayoutItemGuiRegistry registry;

  auto *first = new QgsLayoutItemAbstractGuiMetadata( 100, QStringLiteral( "first" ) );
  auto *second = new QgsLayoutItemAbstractGuiMetadata( 200, QStringLiteral( "second" ) );
  REQUIRE( registry.addLayoutItemGuiMetadata( first ) );   // id 0
  REQUIRE( registry.addLayoutItemGuiMetadata( second ) );  // id 1

  REQUIRE( registry.removeLayoutItemGuiMetadata( 100 ) );  // frees id 0 slot

  auto *third = new QgsLayoutItemAbstractGuiMetadata( 300, QStringLiteral( "third" ) );
  REQUIRE( registry.addLayoutItemGuiMetadata( third ) );

  // count() would reuse id 1 and overwrite second.
  CHECK( registry.itemMetadata( 1 ) == second );
  CHECK( registry.itemMetadata( 2 ) == third );

  // The registry erases without deleting; release the removed metadata here.
  delete first;
}
