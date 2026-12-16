// tests/test_map_tools_measure_crs.cpp
//
// X-UI-05-F01 (#2311): the measure tool must reproject committed points when
// the canvas destination CRS changes. Measuring old-CRS coordinates under the
// new CRS reports distances off by orders of magnitude (degrees read as
// meters or vice versa) while the stale rubber band corroborates the wrong
// number. Oracle: a 1-degree equator segment measured across a 4326→3857
// switch must stay a 1-degree geodesic (~111 km), not collapse to ~1 m.
#include <catch2/catch_test_macros.hpp>

#include <QAbstractButton>
#include <QApplication>
#include <QMessageBox>
#include <QSignalSpy>
#include <QTimer>
#include <QtTest>
#include <QWidget>

#include <qgscoordinatereferencesystem.h>
#include <qgsmapcanvas.h>
#include <qgsmapmouseevent.h>
#include <qgsproject.h>
#include <qgsrectangle.h>

#include "map_tools/measure_tool.h"

#include <cmath>

namespace
{

void ensureApp()
{
  if ( QApplication::instance() )
    return;
  static int argc = 1;
  static char applicationName[] = "test_map_tools_measure_crs";
  static char *argv[] = { applicationName, nullptr };
  static auto *application = new QApplication( argc, argv );
  ( void ) application;
}

QgsMapMouseEvent pressEvent( QgsMapCanvas *canvas, QPoint pos )
{
  return QgsMapMouseEvent( canvas, QEvent::MouseButtonPress, pos, Qt::LeftButton, Qt::LeftButton );
}

QPoint pixelFor( QgsMapCanvas &canvas, double x, double y )
{
  const QgsPointXY pixel = canvas.mapSettings().mapToPixel().transform( QgsPointXY( x, y ) );
  return QPoint( static_cast<int>( std::round( pixel.x() ) ),
                 static_cast<int>( std::round( pixel.y() ) ) );
}

/// Dismiss the result dialog that finishMeasurement() blocks on.
void armModalOk()
{
  QTimer::singleShot( 0, QApplication::instance(), [] {
    if ( QWidget *modal = QApplication::activeModalWidget() )
    {
      if ( QMessageBox *box = qobject_cast<QMessageBox *>( modal ) )
      {
        if ( QAbstractButton *target = box->button( QMessageBox::Ok ) )
          target->click();
        else
          box->close();
      }
    }
  } );
}

} // namespace

TEST_CASE( "measure: destination CRS change reprojects committed points (X-UI-05-F01)",
           "[measure][crs]" )
{
  ensureApp();
  QgsMapCanvas canvas;
  canvas.resize( 300, 300 );
  canvas.setDestinationCrs( QgsCoordinateReferenceSystem( "EPSG:4326" ) );
  canvas.setExtent( QgsRectangle( -1.0, -1.0, 2.0, 2.0 ) );
  canvas.refresh();
  QTest::qWait( 20 );

  MeasureTool tool( &canvas, MeasureTool::Distance );
  canvas.setMapTool( &tool );

  // One degree apart along the equator, captured in EPSG:4326 degrees.
  auto firstPress = pressEvent( &canvas, pixelFor( canvas, 0.0, 0.0 ) );
  tool.canvasPressEvent( &firstPress );
  auto secondPress = pressEvent( &canvas, pixelFor( canvas, 1.0, 0.0 ) );
  tool.canvasPressEvent( &secondPress );
  REQUIRE( tool.points().size() == 2 );
  // The press round-trips through the 300 px canvas (extent -1..2 → 0.01°/px),
  // so the captured x quantizes within half a pixel of 1.0.
  REQUIRE( std::abs( tool.points()[1].x() - 1.0 ) < 5e-3 ); // captured as degrees

  // Switch the canvas to EPSG:3857 mid-measurement.
  canvas.setDestinationCrs( QgsCoordinateReferenceSystem( "EPSG:3857" ) );

  // The committed points must now be 3857 meters: the same geodesic, still
  // ~1 degree of arc (~111 km), NOT the raw degree values (x ≈ 1.0).
  REQUIRE( tool.points().size() == 2 );
  CHECK( tool.points()[1].x() > 100000.0 );

  // And the measurement itself must stay a 1-degree geodesic distance.
  // finishMeasurement() is private; the tool's own right-click gesture runs it.
  armModalOk();
  QSignalSpy spy( &tool, &MeasureTool::measurementComplete );
  const QPoint donePixel = pixelFor( canvas, 1.0, 0.0 );
  QgsMapMouseEvent finishPress( &canvas, QEvent::MouseButtonPress, donePixel,
                                Qt::RightButton, Qt::RightButton );
  tool.canvasPressEvent( &finishPress );
  REQUIRE( spy.count() == 1 );
  const double value = spy.first().first().toDouble();
  CHECK( value > 100000.0 ); // meters across ~1° of equator
  CHECK( value < 120000.0 );
}
