// tests/test_magic_wand_map_tool.cpp — UI3-03-F04 productization: the
// RsMagicWandTool map tool lands the grown region in the classification
// studio widget through a Task Center-tracked background job, with cancel on
// deactivate, no write-back into dead objects, and the pre-refactor magic
// wand output reproduced through the thin widget wrapper (parity fixture).
#include <catch2/catch_test_macros.hpp>

#include <qgsapplication.h>
#include <qgsmapcanvas.h>
#include <qgsmapmouseevent.h>
#include <qgsproject.h>
#include <qgsrasterlayer.h>
#include <qgsrectangle.h>

#include <QAction>
#include <QElapsedTimer>
#include <QMouseEvent>
#include <QPainterPath>
#include <QPolygonF>
#include <QSignalSpy>
#include <QTemporaryDir>

#include <qgsmaptopixel.h>

#include <gdal_priv.h>

#include <atomic>
#include <functional>
#include <memory>
#include <vector>

#include "analysis/classification/rs_magic_wand.h"
#include "app/map_tools/rs_magic_wand_tool.h"
#include "app/workbench/classification_studio_widget.h"
#include "processing/framework/task_center.h"
#include "synthetic_raster_builder.h"
#include "workbench/command_registry.h"

using rs::app::ClassificationStudioWidget;

namespace
{
  void ensureQgisApplication()
  {
    if ( QApplication::instance() )
      return;
    static int argc = 1;
    static char appName[] = "test_magic_wand_map_tool";
    static char *argv[] = { appName, nullptr };
    static auto *application = new QgsApplication( argc, argv, true );
    ( void ) application;
    QgsApplication::initQgis();
  }

  std::unique_ptr<QgsRasterLayer> makeDiskLayer( const QTemporaryDir &dir, const QString &name )
  {
    const QString path = dir.filePath( name );
    if ( sicnu::testing::RsSyntheticRasterBuilder( 100, 100, 1, GDT_Float32 )
           .withCircle( 1, 50, 50, 20, 100.0f, 0.0f )
           .writeToDisk( path )
           .isEmpty() )
      return nullptr;
    auto layer = std::make_unique<QgsRasterLayer>( path, QStringLiteral( "disk" ) );
    if ( !layer->isValid() )
      return nullptr;
    return layer;
  }

  /// Large uniform raster: the growth visits up to the 4M-pixel budget, so a
  /// deactivate issued right after the click lands while the job still runs.
  std::unique_ptr<QgsRasterLayer> makeBigLayer( const QTemporaryDir &dir )
  {
    const QString path = dir.filePath( QStringLiteral( "big.tif" ) );
    if ( sicnu::testing::RsSyntheticRasterBuilder( 3000, 3000, 1, GDT_Float32 )
           .withConstantValue( 1, 42.0f )
           .writeToDisk( path )
           .isEmpty() )
      return nullptr;
    auto layer = std::make_unique<QgsRasterLayer>( path, QStringLiteral( "big" ) );
    if ( !layer->isValid() )
      return nullptr;
    return layer;
  }

/// Test probe: canvasReleaseEvent is protected (QgsMapTool contract); the
/// layer-guard test family exposes it through a derived subclass the same way.
class WandToolProbe final : public RsMagicWandTool
{
  public:
    using RsMagicWandTool::RsMagicWandTool;
    void release( QgsMapMouseEvent *e ) { canvasReleaseEvent( e ); }
};

  QgsMapMouseEvent clickAt( QgsMapCanvas &canvas, double mapX, double mapY )
  {
    // Map coords → canvas widget coords through the canvas settings.
    const QgsPointXY device = canvas.mapSettings().mapToPixel().transform( mapX, mapY );
    QMouseEvent me( QEvent::MouseButtonRelease, QPointF( device.x(), device.y() ),
                    Qt::LeftButton, Qt::LeftButton, Qt::NoModifier );
    return QgsMapMouseEvent( &canvas, &me );
  }

  void pumpUntil( const std::function<bool()> &condition, int timeoutMs )
  {
    QElapsedTimer timer;
    timer.start();
    while ( !condition() )
    {
      REQUIRE( timer.elapsed() < timeoutMs );
      QCoreApplication::processEvents( QEventLoop::AllEvents, 20 );
    }
  }
} // namespace

TEST_CASE( "Magic wand click lands the ROI in the studio widget", "[ui3][magic_wand_tool]" )
{
  ensureQgisApplication();
  QTemporaryDir dir;
  auto layer = makeDiskLayer( dir, QStringLiteral( "wand.tif" ) );
  REQUIRE( layer != nullptr );

  ClassificationStudioWidget studio;
  studio.bindInputLayer( layer.get() );
  studio.setClassPalette( { 7 }, { QStringLiteral( "water" ) }, { 0xFF1133AAu } );

  QgsMapCanvas canvas;
  canvas.resize( 500, 500 );
  const QgsRectangle extent = layer->extent();
  canvas.setExtent( extent );
  canvas.show();
  QCoreApplication::processEvents();

  WandToolProbe tool( &canvas, layer.get(), &studio );
  canvas.setMapTool( &tool );
  QSignalSpy roiSpy( &studio, &ClassificationStudioWidget::roiExtracted );
  QSignalSpy roiPathSpy( &studio, &ClassificationStudioWidget::roiPathExtracted );

  QgsMapMouseEvent click = clickAt( canvas, 50.5, extent.yMaximum() - 50.5 );
  tool.release( &click );
  REQUIRE( tool.busy() );
  pumpUntil( [&] { return roiSpy.count() > 0; }, 20000 );

  REQUIRE( roiSpy.count() == 1 );
  REQUIRE( roiSpy.at( 0 ).at( 0 ).toInt() == 7 );
  REQUIRE( roiSpy.at( 0 ).at( 1 ).value<QPolygonF>().size() >= 4 );
  REQUIRE( roiPathSpy.count() == 1 );
  REQUIRE( !roiPathSpy.at( 0 ).at( 1 ).value<QPainterPath>().isEmpty() );
  // The Task Center entry reaches a terminal state (removed from the active
  // set) once the landing happened.
  REQUIRE( tool.lastTaskId() > 0 );
  pumpUntil( [&] {
    const auto info = sicnu::TaskCenter::instance().getTaskInfo( tool.lastTaskId() );
    return info.status == sicnu::TaskStatus::Completed || info.status == sicnu::TaskStatus::Failed
           || info.status == sicnu::TaskStatus::Canceled;
  }, 20000 );
}

TEST_CASE( "Deactivating the wand cancels the in-flight growth and lands nothing",
           "[ui3][magic_wand_tool]" )
{
  ensureQgisApplication();
  QTemporaryDir dir;
  auto layer = makeBigLayer( dir );
  REQUIRE( layer != nullptr );

  ClassificationStudioWidget studio;
  studio.bindInputLayer( layer.get() );
  studio.setClassPalette( { 3 }, { QStringLiteral( "veg" ) }, { 0xFF22CC44u } );

  QgsMapCanvas canvas;
  canvas.resize( 400, 400 );
  canvas.setExtent( layer->extent() );
  canvas.show();
  QCoreApplication::processEvents();

  WandToolProbe tool( &canvas, layer.get(), &studio );
  canvas.setMapTool( &tool );
  QSignalSpy roiSpy( &studio, &ClassificationStudioWidget::roiExtracted );

  QgsMapMouseEvent click = clickAt( canvas, 10.5, layer->extent().yMaximum() - 10.5 );
  tool.release( &click );
  REQUIRE( tool.busy() );

  // Public canvas API — unsetting the active tool triggers deactivate().
  canvas.unsetMapTool( &tool );
  {
    const auto status = sicnu::TaskCenter::instance().getTaskInfo( tool.lastTaskId() ).status;
    REQUIRE( status != sicnu::TaskStatus::Completed );
    REQUIRE( status != sicnu::TaskStatus::Failed );
  }
  // Give the worker time to observe the cancel; nothing may land.
  QElapsedTimer timer;
  timer.start();
  while ( timer.elapsed() < 3000 )
  {
    QCoreApplication::processEvents( QEventLoop::AllEvents, 20 );
    REQUIRE( roiSpy.count() == 0 );
  }
  pumpUntil( [&] {
    const auto status = sicnu::TaskCenter::instance().getTaskInfo( tool.lastTaskId() ).status;
    return status == sicnu::TaskStatus::Canceled || status == sicnu::TaskStatus::Completed
           || status == sicnu::TaskStatus::Failed;
  }, 20000 );
  REQUIRE( sicnu::TaskCenter::instance().getTaskInfo( tool.lastTaskId() ).status
           == sicnu::TaskStatus::Canceled );
  REQUIRE( roiSpy.count() == 0 );
  REQUIRE( !tool.busy() );
}

TEST_CASE( "Removing the raster layer mid-growth does not crash and lands nothing",
           "[ui3][magic_wand_tool]" )
{
  ensureQgisApplication();
  QTemporaryDir dir;
  auto layer = makeBigLayer( dir );
  REQUIRE( layer != nullptr );
  QgsProject::instance()->addMapLayer( layer.get(), false, false );

  ClassificationStudioWidget studio;
  studio.bindInputLayer( layer.get() );
  studio.setClassPalette( { 1 }, { QStringLiteral( "c" ) }, { 0xFFDD6622u } );

  QgsMapCanvas canvas;
  canvas.resize( 400, 400 );
  canvas.setExtent( layer->extent() );
  canvas.show();
  QCoreApplication::processEvents();

  WandToolProbe tool( &canvas, layer.get(), &studio );
  canvas.setMapTool( &tool );
  QSignalSpy roiSpy( &studio, &ClassificationStudioWidget::roiExtracted );

  QgsMapMouseEvent click = clickAt( canvas, 10.5, layer->extent().yMaximum() - 10.5 );
  tool.release( &click );
  REQUIRE( tool.busy() );

  // The layer dies while the worker still reads its own dataset copy; the
  // QPointer guards drop the landing instead of writing into dead state.
  layer.reset();
  pumpUntil( [&] { return !tool.busy(); }, 30000 );
  QCoreApplication::processEvents();
  REQUIRE( roiSpy.count() == 0 );
}

TEST_CASE( "classification.magic_wand is a registered command with a working handler",
           "[ui3][magic_wand_tool]" )
{
  ensureQgisApplication();
  sicnu::app::CommandRegistry registry;
  int triggered = 0;
  sicnu::app::registerMagicWandCommand( &registry,
                                        [&triggered] { ++triggered; },
                                        [&triggered] { return triggered > 0; } );
  const auto *definition = registry.definition( QStringLiteral( "classification.magic_wand" ) );
  REQUIRE( definition != nullptr );
  REQUIRE( definition->category == QObject::tr( "Classification" ) );
  REQUIRE( registry.trigger( QStringLiteral( "classification.magic_wand" ) ) );
  REQUIRE( triggered == 1 );
  // Checkable state follows the injected active-probe.
  QAction *action = registry.action( QStringLiteral( "classification.magic_wand" ) );
  REQUIRE( action != nullptr );
  REQUIRE( action->isCheckable() );
  REQUIRE( action->isChecked() );
}

TEST_CASE( "Thin widget wrapper reproduces the pre-refactor magic wand output",
           "[ui3][magic_wand_tool][parity]" )
{
  ensureQgisApplication();
  QTemporaryDir dir;
  auto layer = makeDiskLayer( dir, QStringLiteral( "parity.tif" ) );
  REQUIRE( layer != nullptr );

  // Core through the worker-side file source vs the widget's provider path:
  // identical planes must produce identical masks.
  sicnu::analysis::RasterFileMagicWandSource fileSource( layer->source().toStdString() );
  REQUIRE( fileSource.ok() );
  sicnu::analysis::MagicWandParams params;
  params.seedX = 50;
  params.seedY = 50;
  params.spectralTolerance = 5.0;
  params.maxPixels = 50000;
  params.connectivity = 8;
  const sicnu::analysis::MagicWandRegion coreRegion =
    sicnu::analysis::growMagicWandRegion( fileSource, params );

  ClassificationStudioWidget studio;
  studio.bindInputLayer( layer.get() );
  studio.setClassPalette( { 9 }, { QStringLiteral( "w" ) }, { 0xFF1133AAu } );

  // The widget wrapper drives the same growth through its provider adapter
  // and lands both signals with the exact geometry.
  QSignalSpy roiSpy( &studio, &ClassificationStudioWidget::roiExtracted );
  QSignalSpy roiPathSpy( &studio, &ClassificationStudioWidget::roiPathExtracted );
  studio.runMagicWandAt( QPoint( 50, 50 ), 5.0 );
  REQUIRE( roiSpy.count() == 1 );
  REQUIRE( roiPathSpy.count() == 1 );

  const QPainterPath path = roiPathSpy.at( 0 ).at( 1 ).value<QPainterPath>();
  const QPolygonF outer = roiSpy.at( 0 ).at( 1 ).value<QPolygonF>();
  // The exact path covers exactly the core mask's pixel centers (odd-even
  // fill; holes stay holes), and the legacy projection is its outer loop.
  REQUIRE( path.boundingRect().width() >= 40.0 );
  REQUIRE( outer.size() >= 4 );
  int covered = 0;
  for ( int y = 0; y < coreRegion.height; ++y )
    for ( int x = 0; x < coreRegion.width; ++x )
    {
      const bool inMask = coreRegion.mask[static_cast<size_t>( y ) * coreRegion.width + x] != 0;
      const bool inPath = path.contains( QPointF( x + 0.5, y + 0.5 ) );
      QCOMPARE( inPath, inMask );
      covered += inMask ? 1 : 0;
    }
  REQUIRE( covered > 1000 );
  REQUIRE( coreRegion.status == sicnu::analysis::MagicWandStatus::Complete );
}
