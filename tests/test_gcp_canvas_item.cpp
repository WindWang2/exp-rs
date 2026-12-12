#include <catch2/catch_test_macros.hpp>
#include <catch2/reporters/catch_reporter_event_listener.hpp>
#include <catch2/reporters/catch_reporter_registrars.hpp>

#include <QApplication>
#include <QGraphicsScene>
#include <QImage>
#include <QPainter>
#include <QPointF>

#include <algorithm>

#include "qgsgcpcanvasitem.h"
#include "qgsmapcanvas.h"
#include "qgspointxy.h"
#include "qgsrectangle.h"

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
      return sicnu::test::qtlifecycle::heapQApplication( fake_argc, fake_argv );
    }
    return static_cast<QApplication *>( QCoreApplication::instance() );
  }
}

TEST_CASE( "GCPCanvasItem: paints SRC crosshair (blue) at given position", "[georef][canvas]" )
{
  ensureApp();
  QgsMapCanvas canvas;
  canvas.resize( 400, 400 );
  canvas.mapSettings().setOutputSize( QSize( 400, 400 ) );
  canvas.setExtent( QgsRectangle( 0, 0, 100, 100 ) );

  // Construct directly via (canvas, id, world position, isSource=true)
  QgsGCPCanvasItem *item = new QgsGCPCanvasItem( &canvas, /*id=*/3, QgsPointXY( 50, 50 ), /*isSource=*/true );
  item->setEnabled( true );
  item->setSelected( false );
  // Item is owned by the canvas' scene (QGraphicsItem parent on QgsMapCanvasItem ctor).

  // Render the QGraphicsScene (which owns the canvas item) directly.
  // The QgsMapCanvas viewport renderer is async / requires the widget to be
  // shown; scene->render() bypasses that and synchronously paints all items.
  QImage img( 400, 400, QImage::Format_ARGB32 );
  img.fill( Qt::white );
  QPainter painter( &img );
  REQUIRE( canvas.scene() );
  // Set sceneRect explicitly to cover the viewport area in pixel coords.
  canvas.scene()->setSceneRect( 0, 0, 400, 400 );
  canvas.scene()->render( &painter, QRectF( 0, 0, 400, 400 ), QRectF( 0, 0, 400, 400 ) );
  painter.end();

  // Crosshair is thin: expect some non-white pixels near center with blue channel
  // dominance (SRC color #1f6feb) or dark halo.
  int inkHits = 0;
  for ( int y = 180; y < 220; ++y )
  {
    for ( int x = 180; x < 220; ++x )
    {
      QRgb p = img.pixel( x, y );
      if ( qRed( p ) < 250 || qGreen( p ) < 250 || qBlue( p ) < 250 )
        ++inkHits;
    }
  }
  REQUIRE( inkHits >= 5 );
}

TEST_CASE( "GCPCanvasItem: disabled marker is visibly attenuated", "[georef][canvas]" )
{
  ensureApp();
  QgsMapCanvas canvas;
  canvas.resize( 400, 400 );
  canvas.mapSettings().setOutputSize( QSize( 400, 400 ) );
  canvas.setExtent( QgsRectangle( 0, 0, 100, 100 ) );

  QgsGCPCanvasItem *item = new QgsGCPCanvasItem( &canvas, -1, QgsPointXY( 50, 50 ), true );
  REQUIRE( canvas.scene() );
  canvas.scene()->setSceneRect( 0, 0, 400, 400 );

  // Disabled GCPs remain visible as ghosts but are excluded from the fit.
  // Measure blue-channel dominance around the crosshair in enabled and
  // disabled renders. This catches both extremes: silently dropping the
  // marker and painting it at full strength.
  const auto renderBlueInkScore = [ & ] {
    QImage img( 400, 400, QImage::Format_ARGB32 );
    img.fill( Qt::white );
    QPainter painter( &img );
    canvas.scene()->render( &painter, QRectF( 0, 0, 400, 400 ), QRectF( 0, 0, 400, 400 ) );
    painter.end();
    double score = 0.0;
    for ( int y = 176; y <= 224; ++y )
    {
      for ( int x = 176; x <= 224; ++x )
      {
        const QRgb p = img.pixel( x, y );
        score += std::max( 0, qBlue( p ) - std::max( qRed( p ), qGreen( p ) ) );
      }
    }
    return score;
  };

  item->setEnabled( true );
  const double enabledScore = renderBlueInkScore();
  item->setEnabled( false );
  const double disabledScore = renderBlueInkScore();

  INFO( "enabled blue ink score: " << enabledScore );
  INFO( "disabled blue ink score: " << disabledScore );
  REQUIRE( enabledScore > 1000.0 );
  CHECK( disabledScore > enabledScore * 0.15 );
  CHECK( disabledScore < enabledScore * 0.75 );
}
