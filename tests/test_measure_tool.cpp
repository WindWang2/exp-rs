// tests/test_measure_tool.cpp
#include <catch2/catch_test_macros.hpp>

#include <QApplication>

#include "app/map_tools/measure_tool.h"

#include <qgsapplication.h>
#include <qgscoordinatereferencesystem.h>
#include <qgsmapcanvas.h>
#include <qgsmapmouseevent.h>
#include <qgsproject.h>
#include <memory>

struct TestAppFixture {
  TestAppFixture() {
    if ( !QCoreApplication::instance() ) {
      static int argc = 1;
      static char appName[] = "test_measure_tool";
      static char *argv[] = { appName, nullptr };
      s_app = new QApplication( argc, argv );
      QgsApplication::initQgis();
    }
  }

  static QApplication *s_app;
};
QApplication *TestAppFixture::s_app = nullptr;

TEST_CASE( "MeasureTool dynamically synchronizes CRS and ellipsoid (#318)", "[app][map_tools][measure]" )
{
  TestAppFixture fixture;

  QgsProject *project = QgsProject::instance();
  project->setCrs( QgsCoordinateReferenceSystem( "EPSG:4326" ) );
  project->setEllipsoid( "WGS84" );

  auto canvas = std::make_unique<QgsMapCanvas>();
  canvas->setDestinationCrs( QgsCoordinateReferenceSystem( "EPSG:4326" ) );

  MeasureTool tool( canvas.get(), MeasureTool::Distance );

  SECTION( "initial distance area reflects startup CRS" )
  {
    REQUIRE( tool.distanceArea().sourceCrs().authid() == "EPSG:4326" );
    REQUIRE( tool.distanceArea().ellipsoid() == "WGS84" );
  }

  SECTION( "canvas destination CRS change updates distance area" )
  {
    canvas->setDestinationCrs( QgsCoordinateReferenceSystem( "EPSG:32650" ) );
    REQUIRE( tool.distanceArea().sourceCrs().authid() == "EPSG:32650" );
  }

  SECTION( "project CRS change updates distance area when canvas has no destination CRS" )
  {
    auto projectCanvas = std::make_unique<QgsMapCanvas>();
    MeasureTool projectTool( projectCanvas.get(), MeasureTool::Distance );
    REQUIRE( projectTool.distanceArea().sourceCrs().authid() == "EPSG:4326" );

    project->setCrs( QgsCoordinateReferenceSystem( "EPSG:3857" ) );

    REQUIRE( projectTool.distanceArea().sourceCrs().authid() == "EPSG:3857" );
  }

  SECTION( "project ellipsoid change updates distance area" )
  {
    project->setEllipsoid( "GRS80" );

    REQUIRE( tool.distanceArea().ellipsoid() == "GRS80" );
  }

  SECTION( "activate() refreshes distance area" )
  {
    canvas->setDestinationCrs( QgsCoordinateReferenceSystem( "EPSG:32649" ) );
    tool.activate();
    REQUIRE( tool.distanceArea().sourceCrs().authid() == "EPSG:32649" );
  }
}

TEST_CASE( "MeasureTool abandons in-progress measurement when the canvas CRS changes (X-UI-05-F01)", "[app][map_tools][measure]" )
{
  TestAppFixture fixture;

  QgsProject *project = QgsProject::instance();
  project->setCrs( QgsCoordinateReferenceSystem( "EPSG:4326" ) );
  project->setEllipsoid( "WGS84" );

  auto canvas = std::make_unique<QgsMapCanvas>();
  canvas->setDestinationCrs( QgsCoordinateReferenceSystem( "EPSG:4326" ) );
  canvas->resize( 640, 480 );

  MeasureTool tool( canvas.get(), MeasureTool::Distance );

  // Commit two vertices while the canvas is in EPSG:4326.
  for ( const QPoint pos : { QPoint( 100, 100 ), QPoint( 200, 200 ) } )
  {
    QgsMapMouseEvent press( canvas.get(), QEvent::MouseButtonPress, pos,
                            Qt::LeftButton, Qt::NoButton, Qt::NoModifier );
    tool.canvasPressEvent( &press );
  }
  REQUIRE( tool.points().size() == 2 );

  // The same coordinates are meaningless under a different CRS: the tool must
  // not reinterpret them. (Before the fix they were kept and measured as-is.)
  canvas->setDestinationCrs( QgsCoordinateReferenceSystem( "EPSG:32650" ) );
  CHECK( tool.points().isEmpty() );

  // A fresh measurement in the NEW crs still works.
  for ( const QPoint pos : { QPoint( 100, 100 ), QPoint( 200, 200 ) } )
  {
    QgsMapMouseEvent press( canvas.get(), QEvent::MouseButtonPress, pos,
                            Qt::LeftButton, Qt::NoButton, Qt::NoModifier );
    tool.canvasPressEvent( &press );
  }
  CHECK( tool.points().size() == 2 );

  // Re-applying the SAME crs must not wipe an in-progress measurement.
  canvas->setDestinationCrs( QgsCoordinateReferenceSystem( "EPSG:32650" ) );
  CHECK( tool.points().size() == 2 );
}
