/***************************************************************************
  tests/test_gui_swarm_w2_16.cpp — Cluster W2-16 regression cases.

  Pins the locally observable repairs from this cluster:
    * QgsDial connects its base valueChanged signal once, not on every
      update() call (R1-gui-P2-77);
    * QgsEncodingFileDialog survives an empty filter list instead of
      indexing nameFilters().at(0) (R1-gui-P2-76);
    * QgsDockableWidgetHelper::readXml reads d_y for the y coordinate
      (R1-gui-P2-70);
    * QgsAttributeEditorContext::setDistanceArea applies the provided
      distance area instead of silently ignoring it (R1-gui-P2-61).
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include "qgsapplication.h"
#include "qgsattributeeditorcontext.h"
#include "qgsdistancearea.h"
#include "qgsdockablewidgethelper.h"
#include "qgsencodingfiledialog.h"
#include "qgsdial.h"

#include <QDomDocument>
#include <QMainWindow>
#include <QWidget>

namespace
{
void ensureQgisApplication()
{
  static int argc = 1;
  static char name[] = "test_gui_swarm_w2_16";
  static char *argv[] = { name, nullptr };
  static auto *application = new QgsApplication( argc, argv, false );
  (void)application;
}
} // namespace

TEST_CASE( "QgsDial emits one variant change per base change", "[gui][w2_16][dial]" )
{
  ensureQgisApplication();
  QgsDial dial;
  int changes = 0;
  QVariant lastValue;
  QObject::connect( &dial, &QgsDial::valueChanged, &dial, [&changes, &lastValue]( const QVariant &value ) {
    ++changes;
    lastValue = value;
  } );

  dial.setMinimum( 0 );
  dial.setMaximum( 10 );
  dial.setSingleStep( 1 );
  // Further setters used to add another connection in update() every time.
  dial.setMaximum( 20 );
  dial.setSingleStep( 2 );

  static_cast<QDial *>( &dial )->setValue( 4 );
  CHECK( changes == 1 );
  CHECK( lastValue.toInt() == 4 );
}

TEST_CASE( "encoding dialog tolerates an empty filter list", "[gui][w2_16][dialog]" )
{
  ensureQgisApplication();
  QgsEncodingFileDialog dialog( nullptr, QStringLiteral( "title" ), QString(), QString(), QStringLiteral( "UTF-8" ) );
  CHECK( dialog.encoding() == QStringLiteral( "UTF-8" ) );
}

TEST_CASE( "dockable widget helper restores the stored y coordinate", "[gui][w2_16][dock]" )
{
  ensureQgisApplication();
  QMainWindow window;
  auto *content = new QWidget();
  QgsDockableWidgetHelper helper( QStringLiteral( "title" ), content, &window, QStringLiteral( "w2_16_dock" ),
                                  QStringList(), QgsDockableWidgetHelper::OpeningMode::ForceDocked, true );

  QDomDocument doc;
  QDomElement input = doc.createElement( QStringLiteral( "view" ) );
  input.setAttribute( QStringLiteral( "uuid" ), QStringLiteral( "x" ) );
  input.setAttribute( QStringLiteral( "d_x" ), 10 );
  input.setAttribute( QStringLiteral( "d_y" ), 20 );
  input.setAttribute( QStringLiteral( "d_width" ), 300 );
  input.setAttribute( QStringLiteral( "d_height" ), 200 );
  helper.readXml( input );

  QDomElement output = doc.createElement( QStringLiteral( "view" ) );
  helper.writeXml( output );
  CHECK( output.attribute( QStringLiteral( "d_x" ) ).toInt() == 10 );
  CHECK( output.attribute( QStringLiteral( "d_y" ) ).toInt() == 20 );
}

TEST_CASE( "attribute editor context applies a distance area without a layer", "[gui][w2_16][context]" )
{
  QgsAttributeEditorContext context;
  QgsDistanceArea area;
  REQUIRE( area.setEllipsoid( QStringLiteral( "WGS84" ) ) );
  context.setDistanceArea( area );
  CHECK( context.distanceArea().ellipsoid() == QStringLiteral( "WGS84" ) );
}
