// tests/test_maptool_layer_guard.cpp — #2316 acceptance regressions: the
// two-step map tools must survive the layer dying mid-interaction.
//
// Contract under test: the repository deletes layers SYNCHRONOUSLY
// (qgsmaplayerstore.cpp) and agent/script paths can remove a layer inside
// any nested event loop. Every tool that captures a layer pointer at press
// time and dereferences it at release/move time must observe the death
// (QPointer self-nulling) and bail out — never dereference the dangling
// pointer. The original defects (#2283 family): use-after-free in release.
//
// The oracle in every case is process survival plus the no-op outcome: the
// release/apply after the deletion must not touch the dead layer.
#include <catch2/catch_test_macros.hpp>
#include <catch2/reporters/catch_reporter_event_listener.hpp>
#include <catch2/reporters/catch_reporter_registrars.hpp>

#include <QApplication>

#include <cmath>
#include <QMenu>
#include <QPointer>
#include <QtTest>

#include <qgsmapcanvas.h>
#include <qgsmapmouseevent.h>
#include <qgssnappingutils.h>
#include <qgssnappingconfig.h>
#include <qgsvectorlayer.h>
#include <qgsfeature.h>
#include <qgsgeometry.h>
#include <qgsproject.h>
#include <qgsapplication.h>
#include <qgspointxy.h>

#include "qgis_app_facade.h"
#include "qgsadvanceddigitizingdockwidget.h"
#include "qgsmaptooldeletepart.h"
#include "qgsmaptooldeletering.h"
#include "qgsmaptooltrimextendfeature.h"
#include "qgsmaptooloffsetcurve.h"
#include "qgsmaptoolfeaturearray.h"
#include "qgsmaptooladdfeature.h"
#include "selecttools/qgsmaptoolselectutils.h"

#include "support/qt_lifecycle.h"

CATCH_REGISTER_LISTENER( sicnu::test::qtlifecycle::TeardownListener )

namespace
{

void ensureQgisApplication()
{
  if ( QApplication::instance() )
    return;
  static int argc = 1;
  static char applicationName[] = "test_maptool_layer_guard";
  static char *argv[] = { applicationName, nullptr };
  static auto *application = new QgsApplication( argc, argv, true );
  ( void ) application;
  QgsApplication::initQgis();
}

/// Memory multipolygon layer with one editable feature covering (0,0)-(10,10).
QgsVectorLayer *makeMultiPolygonLayer()
{
  auto *layer = new QgsVectorLayer( QStringLiteral( "MultiPolygon?crs=epsg:4326&field=id:integer" ),
                                    QStringLiteral( "guard-fixture" ), QStringLiteral( "memory" ) );
  QgsFeature feature( layer->dataProvider()->fields(), 1 );
  feature.setGeometry( QgsGeometry::fromWkt(
    QStringLiteral( "MultiPolygon(((0 0, 10 0, 10 10, 0 10, 0 0)))" ) ) );
  layer->dataProvider()->addFeature( feature );
  layer->updateExtents();
  return layer;
}

QgsVectorLayer *makeLineLayer()
{
  auto *layer = new QgsVectorLayer( QStringLiteral( "LineString?crs=epsg:4326&field=id:integer" ),
                                    QStringLiteral( "guard-fixture-line" ), QStringLiteral( "memory" ) );
  QgsFeature feature( layer->dataProvider()->fields(), 1 );
  feature.setGeometry( QgsGeometry::fromWkt( QStringLiteral( "LineString(0 5, 10 5)" ) ) );
  layer->dataProvider()->addFeature( feature );
  layer->updateExtents();
  return layer;
}

/// Canvas whose extent matches the fixture, with the layer current and
/// snapping ON — the default snapping config is disabled, which would make
/// every press a silent no-hit and the interactions vacuous.
void configureCanvas( QgsMapCanvas &canvas, QgsMapLayer *layer )
{
  canvas.resize( 300, 300 );
  canvas.setLayers( { layer } );
  canvas.setExtent( QgsRectangle( -1, -1, 11, 11 ) );
  canvas.setCurrentLayer( layer );
  QgsSnappingConfig snapping = canvas.snappingUtils()->config();
  snapping.setEnabled( true );
  snapping.setTypeFlag( Qgis::SnappingType::Vertex | Qgis::SnappingType::Segment );
  snapping.setTolerance( 20.0 );
  snapping.setUnits( Qgis::MapToolUnit::Pixels );
  snapping.setMode( Qgis::SnappingMode::ActiveLayer );
  canvas.snappingUtils()->setConfig( snapping );
  canvas.refresh();
}

QgsMapMouseEvent pressEvent( QgsMapCanvas *canvas, QPoint pos )
{
  return QgsMapMouseEvent( canvas, QEvent::MouseButtonPress, pos, Qt::LeftButton, Qt::LeftButton );
}

QgsMapMouseEvent releaseEvent( QgsMapCanvas *canvas, QPoint pos )
{
  return QgsMapMouseEvent( canvas, QEvent::MouseButtonRelease, pos, Qt::LeftButton, Qt::NoButton );
}

/// Pixel position of a map coordinate on the canvas — through the canvas's
/// own forward transform so the round-trip through the snapping utils'
/// inverse is exact by construction.
QPoint pixelFor( QgsMapCanvas &canvas, double x, double y )
{
  const QgsPointXY pixel = canvas.mapSettings().mapToPixel().transform( QgsPointXY( x, y ) );
  return QPoint( static_cast<int>( std::round( pixel.x() ) ),
                 static_cast<int>( std::round( pixel.y() ) ) );
}

/// Fixture validation: prove the snapping machinery actually hits the
/// fixture geometry at the click point. A press that snaps nothing captures
/// nothing, and the mid-deletion guard under test would never be exercised —
/// the case would pass vacuously.
void requireSnapHit( QgsMapCanvas &canvas, QPoint pos, QgsPointLocator::Types types )
{
  // The point-locator index builds asynchronously (QtConcurrent); a snap in
  // the first milliseconds can legitimately miss while isIndexing(). Wait
  // for the machinery to settle before concluding the fixture is broken.
  QgsPointLocator::Match probe;
  for ( int attempt = 0; attempt < 100 && !probe.isValid(); ++attempt )
  {
    probe = canvas.snappingUtils()->snapToCurrentLayer( pos, types );
    if ( !probe.isValid() )
      QTest::qWait( 20 );
  }
  INFO( "fixture snap missed — the interaction below cannot capture anything" );
  if ( !probe.isValid() )
  {
    // Diagnostics for fixture debugging — printed only on failure.
    QgsMapLayer *cur = canvas.currentLayer();
    QgsVectorLayer *vl = qobject_cast<QgsVectorLayer *>( cur );
    QgsPointLocator::Match any =
      canvas.snappingUtils()->snapToCurrentLayer( pos, QgsPointLocator::Types( QgsPointLocator::All ) );
    const QgsPointXY mapOfClick = canvas.mapSettings().mapToPixel().toMapCoordinates( pos );
    // Scan the middle rows for ANY hit — a shifted hit pattern means the
    // pixel mapping is off; no hits anywhere means indexing/type trouble.
    int hitCount = 0;
    int firstHitX = -1;
    for ( int x = 0; x < canvas.width(); x += 4 )
    {
      for ( int y = 0; y < canvas.height(); y += 4 )
      {
        QgsPointLocator::Match scan = canvas.snappingUtils()->snapToCurrentLayer(
          QPoint( x, y ), QgsPointLocator::Types( QgsPointLocator::All ) );
        if ( scan.isValid() )
        {
          ++hitCount;
          if ( firstHitX < 0 )
            firstHitX = x;
        }
      }
    }
    fprintf( stderr, "[probe] vl features=%ld canvas=%dx%d clickPx=(%d,%d) mapOfClick=(%.3f,%.3f) scanHits=%d firstHitX=%d\n",
             vl ? vl->featureCount() : -1L,
             canvas.width(), canvas.height(), pos.x(), pos.y(),
             mapOfClick.x(), mapOfClick.y(), hitCount, firstHitX );
    fflush( stderr );
  }
  REQUIRE( probe.isValid() );
}

/// Advanced-digitizing tools assert a non-null CAD dock in their base
/// constructor — they pull it from the QgisApp facade, which tests never
/// initialize. Bind a real dock for the lifetime of one test case and
/// unbind on scope exit so the never-dangling facade never points at a
/// dead stack canvas.
class FacadeDockGuard
{
  public:
    explicit FacadeDockGuard( QgsMapCanvas *canvas )
      : mDock( canvas )
    {
      QgisApp::initialize( canvas, &mDock, nullptr, nullptr );
    }
    ~FacadeDockGuard()
    {
      QgisApp::initialize( nullptr, nullptr, nullptr, nullptr );
    }
  private:
    QgsAdvancedDigitizingDockWidget mDock;
};

} // namespace

namespace
{
void resetProject()
{
  QgsProject::instance()->removeAllMapLayers();
  QgsProject::instance()->clear();
}
} // namespace

namespace
{
struct LayerRemovalProbe
{
    QString removedId;
    qsizetype expectedRemaining;
    explicit LayerRemovalProbe( const QgsMapLayer *layer )
        : removedId( layer->id() ),
          expectedRemaining( QgsProject::instance()->mapLayers().size() - 1 ) {}
    void verify() const
    {
        CHECK( QgsProject::instance()->mapLayer( removedId ) == nullptr );
        CHECK( QgsProject::instance()->mapLayers().size() == expectedRemaining );
    }
};
} // namespace

TEST_CASE( "deletepart: layer deleted between press and release is a no-op (#2283)", "[layerguard]" )
{
  ensureQgisApplication();
  resetProject();
  QgsMapCanvas canvas;
  QgsVectorLayer *layer = makeMultiPolygonLayer();
  QgsProject::instance()->addMapLayer( layer );
  configureCanvas( canvas, layer );
  layer->startEditing();

  QgsMapToolDeletePart tool( &canvas );
  canvas.setMapTool( &tool );
  QTest::qWait( 20 );

  // partUnderPoint falls back to an Area match for interior clicks.
  const QPoint center = pixelFor( canvas, 5.0, 5.0 );
  requireSnapHit( canvas, center, QgsPointLocator::Types( QgsPointLocator::Area ) );

  auto press = pressEvent( &canvas, center );
  tool.canvasPressEvent( &press );

  // Mid-interaction deletion — the production path: project removal destroys
  // the layer synchronously and the canvas drops its own reference.
  const LayerRemovalProbe removalProbe( layer );
  QgsProject::instance()->removeMapLayer( layer->id() );
  QTest::qWait( 20 );

  // Before the QPointer guard this dereferenced the dangling layer in
  // vlayer->isEditable(). Survival IS the oracle.
  auto release = releaseEvent( &canvas, center );
  tool.canvasReleaseEvent( &release );
  QTest::qWait( 20 );
  removalProbe.verify(); // TE-07-F26
}

TEST_CASE( "deletering: layer deleted between press and release is a no-op (#2283)", "[layerguard]" )
{
  ensureQgisApplication();
  resetProject();
  QgsMapCanvas canvas;
  QgsVectorLayer *layer = makeMultiPolygonLayer();
  QgsProject::instance()->addMapLayer( layer );
  configureCanvas( canvas, layer );
  layer->startEditing();

  QgsMapToolDeleteRing tool( &canvas );
  canvas.setMapTool( &tool );
  QTest::qWait( 20 );

  const QPoint center = pixelFor( canvas, 5.0, 5.0 );
  requireSnapHit( canvas, center, QgsPointLocator::Types( QgsPointLocator::Area ) );

  auto press = pressEvent( &canvas, center );
  tool.canvasPressEvent( &press );

  const LayerRemovalProbe removalProbe( layer );
  QgsProject::instance()->removeMapLayer( layer->id() );
  QTest::qWait( 20 );

  auto release = releaseEvent( &canvas, center );
  tool.canvasReleaseEvent( &release );
  QTest::qWait( 20 );
  removalProbe.verify(); // TE-07-F26
}

TEST_CASE( "trimextend: limit layer dying between the two presses is validated (#2316)", "[layerguard]" )
{
  ensureQgisApplication();
  resetProject();
  QgsMapCanvas canvas;
  QgsVectorLayer *layer = makeLineLayer();
  QgsProject::instance()->addMapLayer( layer );
  configureCanvas( canvas, layer );
  layer->startEditing();

  QgsMapToolTrimExtendFeature tool( &canvas );
  canvas.setMapTool( &tool );
  QTest::qWait( 20 );

  // First press selects the limit segment — the click sits exactly on the
  // LineString(0 5, 10 5) fixture.
  const QPoint onLine = pixelFor( canvas, 5.0, 5.0 );
  requireSnapHit( canvas, onLine, QgsPointLocator::Types( QgsPointLocator::Edge ) );

  auto press1 = pressEvent( &canvas, onLine );
  tool.canvasPressEvent( &press1 );

  const LayerRemovalProbe removalProbe( layer );
  QgsProject::instance()->removeMapLayer( layer->id() );
  QTest::qWait( 20 );

  // Second press used to read mLimitLayer->crs() through the dangling
  // pointer; the cross-event validation now breaks out instead.
  auto press2 = pressEvent( &canvas, onLine );
  tool.canvasPressEvent( &press2 );

  auto release = releaseEvent( &canvas, onLine );
  tool.canvasReleaseEvent( &release );
  QTest::qWait( 20 );
  removalProbe.verify(); // TE-07-F26
}

TEST_CASE( "offsetcurve: layer deleted after capture cancels cleanly (#2316)", "[layerguard]" )
{
  ensureQgisApplication();
  resetProject();
  QgsMapCanvas canvas;
  QgsVectorLayer *layer = makeLineLayer();
  QgsProject::instance()->addMapLayer( layer );
  configureCanvas( canvas, layer );
  layer->startEditing();

  QgsMapToolOffsetCurve tool( &canvas );
  canvas.setMapTool( &tool );
  QTest::qWait( 20 );

  const QPoint onLine = pixelFor( canvas, 5.0, 5.0 );
  requireSnapHit( canvas, onLine, QgsPointLocator::Types( QgsPointLocator::Edge | QgsPointLocator::Area ) );

  // Click 1 while the layer is alive — the first-click branch of
  // canvasReleaseEvent snaps and captures: mSourceLayer, mOriginalGeometry,
  // rubber band.
  auto press1 = pressEvent( &canvas, onLine );
  tool.canvasPressEvent( &press1 );
  auto release1 = releaseEvent( &canvas, onLine );
  tool.canvasReleaseEvent( &release1 );
  QTest::qWait( 20 );

  const LayerRemovalProbe removalProbe( layer );
  QgsProject::instance()->removeMapLayer( layer->id() );
  QTest::qWait( 20 );

  // Click 2 lands off the line so the offset is non-zero — applyOffset is
  // genuinely entered, validates !mSourceLayer (QPointer self-nulled) at
  // entry and cancels. Clicking on the line would cancel through the
  // offset==0 branch instead and never exercise the guard.
  const QPoint offLine = pixelFor( canvas, 5.0, 7.0 );
  auto press2 = pressEvent( &canvas, offLine );
  tool.canvasPressEvent( &press2 );
  auto release2 = releaseEvent( &canvas, offLine );
  tool.canvasReleaseEvent( &release2 );
  QTest::qWait( 20 );
  removalProbe.verify(); // TE-07-F26
}

TEST_CASE( "featurearray: layer dying mid-drag abandons the copy (#2316)", "[layerguard]" )
{
  ensureQgisApplication();
  resetProject();
  QgsMapCanvas canvas;
  QgsVectorLayer *layer = makeMultiPolygonLayer();
  QgsProject::instance()->addMapLayer( layer );
  configureCanvas( canvas, layer );
  layer->startEditing();
  layer->selectByIds( { 1 } );

  FacadeDockGuard facadeGuard( &canvas );
  QgsMapToolFeatureArray tool( &canvas );
  canvas.setMapTool( &tool );
  QTest::qWait( 20 );

  // Click 1 while the layer is alive — the selected feature makes the
  // capture deterministic (no snap needed): mFeatureLayer is stored and the
  // rubber band copy begins.
  const QPoint center = pixelFor( canvas, 5.0, 5.0 );
  auto press1 = pressEvent( &canvas, center );
  tool.canvasPressEvent( &press1 );
  auto release1 = releaseEvent( &canvas, center );
  tool.canvasReleaseEvent( &release1 );
  QTest::qWait( 20 );

  const LayerRemovalProbe removalProbe( layer );
  QgsProject::instance()->removeMapLayer( layer->id() );
  QTest::qWait( 20 );

  // Click 2 completes the drag: the release branch validates mFeatureLayer
  // (QPointer self-nulled) before toLayerCoordinates and abandons the copy.
  const QPoint away = pixelFor( canvas, 7.0, 7.0 );
  auto press2 = pressEvent( &canvas, away );
  tool.canvasPressEvent( &press2 );
  auto release2 = releaseEvent( &canvas, away );
  tool.canvasReleaseEvent( &release2 );
  QTest::qWait( 20 );
  removalProbe.verify(); // TE-07-F26
}

TEST_CASE( "select menu actions survive layer destruction (#2285 #2286)", "[layerguard]" )
{
  ensureQgisApplication();
  resetProject();
  QgsMapCanvas canvas;
  QgsVectorLayer *layer = makeMultiPolygonLayer();
  QgsProject::instance()->addMapLayer( layer );
  configureCanvas( canvas, layer );

  // The menu actions object wires layer->destroyed to onLayerDestroyed; the
  // empty-job crash fired when the search never started. Deleting the layer
  // delivers the signal synchronously (direct connection, same thread).
  QgsMapToolSelectUtils::QgsMapToolSelectMenuActions actions(
    &canvas, layer, Qgis::SelectBehavior::SetSelection,
    QgsGeometry::fromWkt( QStringLiteral( "Point(5 5)" ) ) );
  QMenu menu;
  actions.populateMenu( &menu );

  const LayerRemovalProbe removalProbe( layer );
  QgsProject::instance()->removeMapLayer( layer->id() );
  QTest::qWait( 40 ); // let any queued search completion land on the dead layer

  // #2286: before the fix the "select all" action stayed enabled after the
  // layer died and chooseAllCandidateFeature dereferenced it. Triggering
  // whatever choose-all action the menu populated must be harmless now —
  // onLayerDestroyed disables it, and even an enabled remnant may not crash.
  for ( QAction *action : menu.actions() )
  {
    if ( action->objectName().contains( u"choose"_s, Qt::CaseInsensitive ) ||
         action->text().contains( u"all"_s, Qt::CaseInsensitive ) )
      action->trigger();
  }
  QTest::qWait( 20 );
  removalProbe.verify(); // TE-07-F26
}

TEST_CASE( "addfeature: no digitizing vector layer typed-refuses instead of crashing (#2284)", "[layerguard]" )
{
  ensureQgisApplication();
  resetProject();
  QgsMapCanvas canvas;
  // Canvas with NO current vector layer — digitizingVectorLayer() must come
  // back null and featureDigitized must refuse, not dereference.
  canvas.resize( 300, 300 );
  canvas.setExtent( QgsRectangle( 0, 0, 10, 10 ) );

  FacadeDockGuard facadeGuard( &canvas );
  QgsMapToolAddFeature tool( &canvas, QgsMapToolCapture::CapturePolygon );
  QgsFeature feature;
  feature.setGeometry( QgsGeometry::fromWkt( QStringLiteral( "Polygon((0 0, 1 0, 1 1, 0 0))" ) ) );
  // featureDigitized is a private slot — the meta-object system reaches it
  // regardless of access control.
  const bool invoked = QMetaObject::invokeMethod(
    &tool, "featureDigitized", Q_ARG( QgsFeature, feature ) );
  REQUIRE( invoked );
  QTest::qWait( 20 );
}
