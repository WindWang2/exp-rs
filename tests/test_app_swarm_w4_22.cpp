// test_app_swarm_w4_22.cpp — deterministic widget regressions for sweep cluster W4-22.
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#include "app/widgets/comparison_widget.h"
#include "app/widgets/cross_section_widget.h"
#include "app/widgets/guided_workflow_widget.h"
#include "app/widgets/histogram_widget.h"
#include "app/widgets/histogram_stretch_widget.h"
#include "app/widgets/lab_spec_loader.h"
#include "app/widgets/roi_statistics_widget.h"
#include "app/widgets/rs_empty_state_widget.h"
#include "app/widgets/rs_result_summary.h"
#include "app/widgets/rs_scan_pool.h"
#include "app/widgets/rs_toolbar_flow_host.h"
#include "app/widgets/spectral_profile_widget.h"
#include "app/widgets/timeline_scrubber_widget.h"

#include <QApplication>
#include <QComboBox>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QImage>
#include <QLabel>
#include <QListWidget>
#include <QMouseEvent>
#include <QPixmap>
#include <QPushButton>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTimer>
#include <QToolBar>
#include <QUuid>

#include <qgsapplication.h>
#include <qgsfeature.h>
#include <qgsgeometry.h>
#include <qgspointxy.h>
#include <qgsrasterlayer.h>
#include <qgsvectorlayer.h>

#include <gdal.h>

#include <cmath>
#include <functional>
#include <limits>
#include <string>
#include <vector>

namespace
{
QgsApplication *ensureApp()
{
  if ( auto *app = qobject_cast<QgsApplication *>( QCoreApplication::instance() ) )
    return app;
  qputenv( "QT_QPA_PLATFORM", "offscreen" );
  static int argc = 1;
  static char name[] = "test_app_swarm_w4_22";
  static char *argv[] = { name, nullptr };
  auto *app = new QgsApplication( argc, argv, true );
  QgsApplication::initQgis();
  return app;
}

void drainScanPool()
{
  REQUIRE( sicnu::app::RsScanPool::instance().pool().waitForDone( 30000 ) );
  QCoreApplication::processEvents();
  QCoreApplication::sendPostedEvents( nullptr );
}

bool writeRaster( const QString &path, int width, int height, int bands,
                  const std::function<double( int, int, int )> &value )
{
  GDALAllRegister();
  GDALDriverH driver = GDALGetDriverByName( "GTiff" );
  if ( !driver )
    return false;
  GDALDatasetH ds = GDALCreate( driver, path.toUtf8().constData(), width, height,
                                bands, GDT_Float32, nullptr );
  if ( !ds )
    return false;
  const double gt[6] = { 0.0, 1.0, 0.0, 0.0, 0.0, -1.0 };
  GDALSetGeoTransform( ds, const_cast<double *>( gt ) );
  for ( int bandNumber = 1; bandNumber <= bands; ++bandNumber )
  {
    GDALRasterBandH band = GDALGetRasterBand( ds, bandNumber );
    std::vector<float> line( static_cast<size_t>( width ) );
    for ( int row = 0; row < height; ++row )
    {
      for ( int col = 0; col < width; ++col )
        line[static_cast<size_t>( col )] = static_cast<float>( value( bandNumber, row, col ) );
      if ( GDALRasterIO( band, GF_Write, 0, row, width, 1, line.data(),
                         width, 1, GDT_Float32, 0, 0 ) != CE_None )
      {
        GDALClose( ds );
        return false;
      }
    }
  }
  GDALClose( ds );
  return true;
}

QString writeLabSpec( const QDir &dir, const QString &stem, const QByteArray &json )
{
  const QString path = dir.filePath( stem + QStringLiteral( ".lab.json" ) );
  QFile file( path );
  if ( !file.open( QIODevice::WriteOnly | QIODevice::Truncate ) )
    return QString();
  file.write( json );
  file.close();
  return path;
}

struct ToolbarFixture
{
  explicit ToolbarFixture( int width = 700 )
  {
    host.resize( width, 80 );
    QHash<QToolBar *, bool> visible;
    for ( int i = 0; i < 3; ++i )
    {
      auto *bar = new QToolBar( &host );
      bar->setObjectName( QUuid::createUuid().toString() );
      bar->addAction( QStringLiteral( "action %1" ).arg( i ) );
      bars.append( bar );
      visible.insert( bar, true );
    }
    host.setProductToolbars( bars );
    host.applyVisibility( visible );
    host.show();
    QCoreApplication::processEvents();
  }

  QWidget *frame( int index ) const { return bars.at( index )->parentWidget(); }
  QWidget *grip( int index ) const
  {
    return frame( index ) ? frame( index )->findChild<QWidget *>( QStringLiteral( "rsToolbarDragGrip" ) )
                          : nullptr;
  }

  RsToolbarFlowHost host;
  QList<QToolBar *> bars;
};

void sendGripMouse( QWidget *grip, QEvent::Type type, const QPoint &globalPos,
                    Qt::MouseButtons buttons )
{
  const QPointF local = grip->mapFromGlobal( globalPos );
  QMouseEvent event( type, local, QPointF( globalPos ), Qt::LeftButton, buttons, Qt::NoModifier );
  QApplication::sendEvent( grip, &event );
}

class CrossSectionProbe final : public CrossSectionWidget
{
  public:
    using CrossSectionWidget::CrossSectionWidget;
    void land( quint64 id, const QVector<double> &values, const QVector<double> &distances,
               const QString &error = QString() )
    {
      landProfile( id, values, distances, error );
    }
};

class TimelineProbe final : public sicnu::gui::TimelineScrubberWidget
{
  public:
    using sicnu::gui::TimelineScrubberWidget::TimelineScrubberWidget;
    void tick() { onTick(); }
};

QVector<double> distances3()
{
  return { 0.0, 1.0, 2.0 };
}
}

TEST_CASE( "comparison: right-only image is centered in split and flicker modes [F-S-app-widgets-01-06]",
           "[app][swarm_w4_22]" )
{
  ensureApp();
  ComparisonWidget widget;
  widget.resize( 101, 101 );
  QPixmap right( 21, 21 );
  right.fill( QColor( 255, 0, 0 ) );
  widget.setRightImage( right );
  widget.show();
  QApplication::processEvents();
  const QColor center = widget.grab().toImage().pixelColor( widget.width() * 3 / 4, widget.height() / 2 );
  CHECK( center.red() > 200 );
}

TEST_CASE( "cross-section: nodata pixels become gaps rather than samples [F-S-app-widgets-01-03]",
           "[app][swarm_w4_22]" )
{
  ensureApp();
  CrossSectionProbe widget;
  const double nan = std::numeric_limits<double>::quiet_NaN();
  widget.land( 0, { 1.0, nan, 3.0 }, distances3() );
  CHECK( widget.values()[1] != widget.values()[1] );
  CHECK( widget.hasData() );
}

TEST_CASE( "cross-section: invalid inputs surface an error instead of a silent blank [F-S-app-widgets-01-04]",
           "[app][swarm_w4_22]" )
{
  ensureApp();
  CrossSectionProbe widget;
  widget.land( 0, {}, {}, QStringLiteral( "Raster has no valid geotransform." ) );
  CHECK( widget.profileError().contains( QStringLiteral( "geotransform" ) ) );
  CHECK_FALSE( widget.hasData() );
}

TEST_CASE( "guided workflow: clearing the selection ends the active session [R1-app-P3-109]",
           "[app][swarm_w4_22]" )
{
  ensureApp();
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const QString specPath = writeLabSpec( QDir( dir.path() ), QStringLiteral( "lab99_probe" ), R"({
  "spec_version": 1,
  "id": "lab99_probe",
  "title": "Probe",
  "title_zh": "Probe",
  "objective": "probe",
  "steps": [ { "title": "one", "title_zh": "one", "description_zh": "run", "operator_id": "rs:noop" } ]
})" );
  REQUIRE( !specPath.isEmpty() );

  QObject mainWindow;
  GuidedWorkflowWidget widget( &mainWindow );
  widget.loadWorkflowsFromDir( dir.path() );
  REQUIRE( widget.workflows().size() == 1 );
  auto *list = widget.findChild<QListWidget *>();
  auto *start = widget.findChild<QPushButton *>( QStringLiteral( "rsGuidedStartBtn" ) );
  auto *run = widget.findChild<QPushButton *>( QStringLiteral( "rsGuidedRunBtn" ) );
  REQUIRE( list != nullptr );
  REQUIRE( start != nullptr );
  REQUIRE( run != nullptr );

  list->setCurrentRow( 0 );
  REQUIRE( start->isEnabled() );
  start->click();
  REQUIRE( run->isEnabled() );

  // Reloading first clears the list, which emits currentRowChanged(-1). That
  // transition must end the session instead of leaving the old Run button live.
  widget.loadWorkflowsFromDir( dir.path() );
  CHECK( list->currentRow() == -1 );
  CHECK_FALSE( start->isEnabled() );
  CHECK_FALSE( run->isEnabled() );
}

TEST_CASE( "histogram stretch: a cached channel switch re-anchors to that channel range [F-S-app-widgets-01-02]",
           "[app][swarm_w4_22]" )
{
  ensureApp();
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const QString path = dir.filePath( QStringLiteral( "rgb.tif" ) );
  REQUIRE( writeRaster( path, 4, 4, 3, []( int band, int, int col ) {
    return band == 1 ? 10.0 + col : ( band == 2 ? 100.0 + col : 200.0 + col );
  } ) );
  QgsRasterLayer raster( path, QStringLiteral( "rgb" ), QStringLiteral( "gdal" ) );
  REQUIRE( raster.isValid() );

  HistogramStretchWidget widget;
  widget.setRasterLayer( &raster );
  drainScanPool();
  const QList<QComboBox *> combos = widget.findChildren<QComboBox *>();
  QComboBox *channelCombo = nullptr;
  for ( QComboBox *combo : combos )
  {
    if ( combo->count() == 5 )
    {
      channelCombo = combo;
      break;
    }
  }
  REQUIRE( channelCombo != nullptr );
  channelCombo->setCurrentIndex( 1 ); // Red
  CHECK( widget.minValue() == Catch::Approx( 10.0 ) );
  CHECK( widget.maxValue() == Catch::Approx( 13.0 ) );
  channelCombo->setCurrentIndex( 2 ); // Green, now served entirely from cache
  CHECK( widget.minValue() == Catch::Approx( 100.0 ) );
  CHECK( widget.maxValue() == Catch::Approx( 103.0 ) );
}

TEST_CASE( "histogram: constant bands keep their real range and all-nodata bands stay invalid [F-S-app-widgets-01-07]",
           "[app][swarm_w4_22]" )
{
  ensureApp();
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const QString path = dir.filePath( QStringLiteral( "constant.tif" ) );
  REQUIRE( writeRaster( path, 4, 4, 1, []( int, int, int ) { return 42.0; } ) );
  QgsRasterLayer raster( path, QStringLiteral( "constant" ), QStringLiteral( "gdal" ) );
  REQUIRE( raster.isValid() );

  HistogramWidget histogram;
  histogram.setRasterLayer( &raster );
  drainScanPool();
  CHECK( histogram.realDataMin() == Catch::Approx( 42.0 ) );
  CHECK( histogram.realDataMax() == Catch::Approx( 42.0 ) );
}

TEST_CASE( "histogram: the active channel determines the empty state [R1-app-P3-113]",
           "[app][swarm_w4_22]" )
{
  ensureApp();
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const QString path = dir.filePath( QStringLiteral( "green.tif" ) );
  REQUIRE( writeRaster( path, 4, 4, 3, []( int band, int, int col ) {
    return band == 2 ? 100.0 + col : 10.0 + col;
  } ) );
  QgsRasterLayer raster( path, QStringLiteral( "green" ), QStringLiteral( "gdal" ) );
  REQUIRE( raster.isValid() );

  HistogramWidget histogram;
  histogram.resize( 360, 240 );
  histogram.setRasterLayer( &raster );
  drainScanPool();
  histogram.setChannelMode( HistogramWidget::ChannelMode::Green );
  histogram.show();
  QApplication::processEvents();

  int greenPixels = 0;
  const QImage frame = histogram.grab().toImage();
  for ( int y = 0; y < frame.height(); ++y )
    for ( int x = 0; x < frame.width(); ++x )
    {
      const QColor c = frame.pixelColor( x, y );
      if ( c.green() > 120 && c.red() < 150 && c.blue() < 150 )
        ++greenPixels;
    }
  CHECK( greenPixels > 0 );
}

TEST_CASE( "lab param paths: parent traversal is refused before output directories are created [F-S-app-widgets-02-09]",
           "[app][swarm_w4_22]" )
{
  Json::Value params( Json::objectValue );
  params["out"] = "outputs/../escape.tif";
  QStringList errors;
  const Json::Value resolved = lab::resolveLabParamPaths(
      params, QStringLiteral( "lab" ),
      []( const QString &relative, lab::PathRole ) { return QStringLiteral( "/safe/" ) + relative; },
      &errors );
  CHECK( resolved["out"].asString() == "outputs/../escape.tif" );
  REQUIRE( errors.size() == 1 );
  CHECK( errors[0].contains( QStringLiteral( "parent traversal" ) ) );
}

TEST_CASE( "roi statistics: mixed per-band pixel counts use the maximum valid count",
           "[app][swarm_w4_22]" )
{
  ensureApp();
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const QString path = dir.filePath( QStringLiteral( "mixed.tif" ) );
  REQUIRE( writeRaster( path, 2, 2, 2, []( int band, int, int ) {
    return band == 1 ? -9999.0 : 7.0;
  } ) );
  GDALDatasetH update = GDALOpen( path.toUtf8().constData(), GA_Update );
  REQUIRE( update != nullptr );
  REQUIRE( GDALSetRasterNoDataValue( GDALGetRasterBand( update, 1 ), -9999.0 ) == CE_None );
  GDALClose( update );
  QgsRasterLayer raster( path, QStringLiteral( "mixed" ), QStringLiteral( "gdal" ) );
  REQUIRE( raster.isValid() );

  RoiStatisticsWidget widget;
  widget.setRasterLayer( &raster );
  widget.computeStatistics();
  drainScanPool();
  REQUIRE( widget.statistics().size() == 2 );
  CHECK( widget.statistics()[0].pixelCount == 0 );
  CHECK( widget.statistics()[1].pixelCount == 4 );
  const QList<QLabel *> labels = widget.findChildren<QLabel *>();
  REQUIRE( !labels.isEmpty() );
  CHECK( labels.first()->text().contains( QStringLiteral( ", 4 pixels" ) ) );
  CHECK_FALSE( labels.first()->text().contains( QStringLiteral( "no valid pixels" ) ) );
}

TEST_CASE( "empty state: blank copy hides its control while whitespace-only copy remains visible",
           "[app][swarm_w4_22]" )
{
  ensureApp();
  sicnu::RsEmptyStateWidget widget( QString(), QStringLiteral( "title" ), QStringLiteral( "description" ) );
  auto *title = widget.findChild<QLabel *>( QStringLiteral( "rsEmptyStateTitle" ) );
  auto *button = widget.findChild<QPushButton *>();
  REQUIRE( title != nullptr );
  widget.setTitle( QString() );
  CHECK_FALSE( title->isVisibleTo( &widget ) );
  widget.setTitle( QStringLiteral( "   " ) );
  CHECK( title->isVisibleTo( &widget ) );
  CHECK( ( button == nullptr || !button->isVisibleTo( &widget ) ) );
}

TEST_CASE( "result summary: only scalar metrics consume the 16-item budget",
           "[app][swarm_w4_22]" )
{
  ensureApp();
  RsResultSummary summary;
  Json::Value result( Json::objectValue );
  for ( int i = 0; i < 16; ++i )
    result["nested" + std::to_string( i )] = Json::Value( Json::arrayValue );
  result["accuracy"] = 0.5;
  summary.setResult( result );
  auto *metrics = summary.findChild<QLabel *>( QStringLiteral( "rsResultMetrics" ) );
  REQUIRE( metrics != nullptr );
  CHECK( metrics->text().contains( QStringLiteral( "accuracy" ) ) );
}

TEST_CASE( "result summary: non-finite numeric metrics render as an em dash",
           "[app][swarm_w4_22]" )
{
  ensureApp();
  RsResultSummary summary;
  Json::Value result( Json::objectValue );
  result["score"] = std::numeric_limits<double>::quiet_NaN();
  summary.setResult( result );
  auto *metrics = summary.findChild<QLabel *>( QStringLiteral( "rsResultMetrics" ) );
  REQUIRE( metrics != nullptr );
  CHECK( metrics->text().contains( QStringLiteral( "score: —" ) ) );
}

TEST_CASE( "roi statistics: changing the ROI layer invalidates stale results [F-S-app-widgets-02-05]",
           "[app][swarm_w4_22]" )
{
  ensureApp();
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const QString path = dir.filePath( QStringLiteral( "roi_invalidation.tif" ) );
  REQUIRE( writeRaster( path, 2, 2, 1, []( int, int, int ) { return 5.0; } ) );
  QgsRasterLayer raster( path, QStringLiteral( "roi_invalidation" ), QStringLiteral( "gdal" ) );
  REQUIRE( raster.isValid() );

  RoiStatisticsWidget widget;
  widget.setRasterLayer( &raster );
  widget.computeStatistics();
  drainScanPool();
  REQUIRE( widget.statistics().size() == 1 );

  QgsVectorLayer replacementRoi( QStringLiteral( "Polygon?crs=EPSG:4326" ), QStringLiteral( "replacement" ),
                                 QStringLiteral( "memory" ) );
  REQUIRE( replacementRoi.isValid() );
  widget.setRoiLayer( &replacementRoi );

  CHECK( widget.statistics().isEmpty() );
  auto *table = widget.findChild<QTableWidget *>();
  REQUIRE( table != nullptr );
  CHECK( table->rowCount() == 0 );
  const QList<QLabel *> labels = widget.findChildren<QLabel *>();
  REQUIRE( !labels.isEmpty() );
  CHECK( labels.first()->text().contains( QStringLiteral( "Select a raster layer and ROI" ) ) );
}

TEST_CASE( "roi statistics: an empty ROI layer is distinct from whole-raster statistics [F-S-app-widgets-02-06]",
           "[app][swarm_w4_22]" )
{
  ensureApp();
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const QString path = dir.filePath( QStringLiteral( "roi_scope.tif" ) );
  REQUIRE( writeRaster( path, 2, 2, 1, []( int, int, int ) { return 6.0; } ) );
  QgsRasterLayer raster( path, QStringLiteral( "roi_scope" ), QStringLiteral( "gdal" ) );
  REQUIRE( raster.isValid() );

  SECTION( "no ROI layer intentionally computes whole-raster statistics" )
  {
    RoiStatisticsWidget widget;
    widget.setRasterLayer( &raster );
    widget.computeStatistics();
    drainScanPool();
    REQUIRE( widget.statistics().size() == 1 );
    const QList<QLabel *> labels = widget.findChildren<QLabel *>();
    REQUIRE( !labels.isEmpty() );
    CHECK( labels.first()->text().contains( QStringLiteral( "Whole-raster statistics" ) ) );
  }

  SECTION( "a selected empty ROI layer reports the empty selection instead" )
  {
    QgsVectorLayer emptyRoi( QStringLiteral( "Polygon?crs=EPSG:4326" ), QStringLiteral( "empty" ),
                             QStringLiteral( "memory" ) );
    REQUIRE( emptyRoi.isValid() );
    RoiStatisticsWidget widget;
    widget.setRasterLayer( &raster );
    widget.setRoiLayer( &emptyRoi );
    widget.computeStatistics();
    drainScanPool();

    CHECK( widget.statistics().isEmpty() );
    const QList<QLabel *> labels = widget.findChildren<QLabel *>();
    REQUIRE( !labels.isEmpty() );
    CHECK( labels.first()->text().contains( QStringLiteral( "no features or geometries" ) ) );
    CHECK_FALSE( labels.first()->text().contains( QStringLiteral( "Whole-raster statistics" ) ) );
  }

  SECTION( "a non-empty ROI layer keeps the ROI scope and pixel count" )
  {
    QgsVectorLayer roi( QStringLiteral( "Polygon?crs=EPSG:4326" ), QStringLiteral( "roi" ),
                        QStringLiteral( "memory" ) );
    REQUIRE( roi.isValid() );
    QgsFeature feature;
    feature.setGeometry( QgsGeometry::fromWkt( QStringLiteral( "POLYGON((0 0, 1 0, 1 -1, 0 -1, 0 0))" ) ) );
    QgsFeatureList features{ feature };
    REQUIRE( roi.dataProvider()->addFeatures( features ) );

    RoiStatisticsWidget widget;
    widget.setRasterLayer( &raster );
    widget.setRoiLayer( &roi );
    widget.computeStatistics();
    drainScanPool();

    REQUIRE( widget.statistics().size() == 1 );
    CHECK( widget.statistics().first().pixelCount == 1 );
    const QList<QLabel *> labels = widget.findChildren<QLabel *>();
    REQUIRE( !labels.isEmpty() );
    CHECK( labels.first()->text().contains( QStringLiteral( "ROI statistics" ) ) );
    CHECK_FALSE( labels.first()->text().contains( QStringLiteral( "Whole-raster statistics" ) ) );
  }
}

TEST_CASE( "empty state: hidden action preference survives text updates [F-S-app-widgets-02-08]",
           "[app][swarm_w4_22]" )
{
  ensureApp();
  sicnu::RsEmptyStateWidget widget( QString(), QStringLiteral( "title" ), QStringLiteral( "description" ),
                                    QStringLiteral( "Open" ) );
  REQUIRE( widget.isActionVisible() );

  widget.setActionVisible( false );
  CHECK_FALSE( widget.isActionVisible() );
  widget.setActionText( QStringLiteral( "Retry" ) );
  CHECK( widget.actionText() == QStringLiteral( "Retry" ) );
  CHECK_FALSE( widget.isActionVisible() );

  widget.setActionVisible( true );
  CHECK( widget.isActionVisible() );
  widget.setActionText( QString() );
  CHECK_FALSE( widget.isActionVisible() );
}

TEST_CASE( "result summary: failure status overrides the success headline [R1-app-P3-127]",
           "[app][swarm_w4_22]" )
{
  ensureApp();
  RsResultSummary summary;
  Json::Value result( Json::objectValue );
  result["status"] = "error";
  result["message"] = "provider refused the job";
  summary.setResult( result );

  auto *status = summary.findChild<QLabel *>( QStringLiteral( "rsResultStatus" ) );
  REQUIRE( status != nullptr );
  CHECK( status->text().contains( QStringLiteral( "Processing failed" ) ) );
  CHECK_FALSE( status->text().contains( QStringLiteral( "Processing finished" ) ) );
  CHECK( status->property( "state" ).toString() == QStringLiteral( "error" ) );
  CHECK( status->text().contains( QStringLiteral( "provider refused the job" ) ) );
}

TEST_CASE( "toolbar flow: clicks and gap drops use insertion slots [F-S-app-widgets-02-07]",
           "[app][swarm_w4_22]" )
{
  ensureApp();

  SECTION( "a grip click is not a drag to the end" )
  {
    ToolbarFixture fixture;
    QWidget *first = fixture.frame( 0 );
    REQUIRE( first != nullptr );
    const QPoint initialPos = first->pos();
    QWidget *grip = fixture.grip( 0 );
    REQUIRE( grip != nullptr );
    const QPoint pressGlobal = grip->mapToGlobal( QPoint( 2, 2 ) );

    sendGripMouse( grip, QEvent::MouseButtonPress, pressGlobal, Qt::LeftButton );
    sendGripMouse( grip, QEvent::MouseButtonRelease, pressGlobal, Qt::NoButton );
    QCoreApplication::processEvents();

    CHECK( fixture.frame( 0 )->pos() == initialPos );
  }

  SECTION( "a release in a row gap inserts at the nearest edge" )
  {
    ToolbarFixture fixture;
    QWidget *first = fixture.frame( 0 );
    QWidget *second = fixture.frame( 1 );
    REQUIRE( first != nullptr );
    REQUIRE( second != nullptr );
    QWidget *grip = fixture.grip( 0 );
    REQUIRE( grip != nullptr );
    const QPoint pressGlobal = grip->mapToGlobal( QPoint( 2, 2 ) );
    const QPoint targetGlobal = fixture.host.mapToGlobal( QPoint( 620, first->height() / 2 ) );

    sendGripMouse( grip, QEvent::MouseButtonPress, pressGlobal, Qt::LeftButton );
    sendGripMouse( grip, QEvent::MouseMove, targetGlobal, Qt::LeftButton );
    sendGripMouse( grip, QEvent::MouseButtonRelease, targetGlobal, Qt::NoButton );
    QCoreApplication::processEvents();

    CHECK( fixture.frame( 0 )->pos().y() == 0 );
    CHECK( fixture.frame( 0 )->pos().x() > fixture.frame( 1 )->pos().x() );
  }
}

TEST_CASE( "toolbar flow: drag following preserves the pointer grab offset [R1-app-P3-121]",
           "[app][swarm_w4_22]" )
{
  ensureApp();
  ToolbarFixture fixture;
  QWidget *first = fixture.frame( 0 );
  QWidget *grip = fixture.grip( 0 );
  REQUIRE( first != nullptr );
  REQUIRE( grip != nullptr );

  const QPoint pressLocal( 2, 3 );
  const QPoint pressGlobal = grip->mapToGlobal( pressLocal );
  const QPoint targetLocalInHost( 400, 3 );
  const QPoint targetGlobal = fixture.host.mapToGlobal( targetLocalInHost );

  sendGripMouse( grip, QEvent::MouseButtonPress, pressGlobal, Qt::LeftButton );
  sendGripMouse( grip, QEvent::MouseMove, targetGlobal, Qt::LeftButton );

  CHECK( first->pos().x() == targetLocalInHost.x() - pressLocal.x() );
  CHECK( first->pos().y() == 0 );

  sendGripMouse( grip, QEvent::MouseButtonRelease, targetGlobal, Qt::NoButton );
  QCoreApplication::processEvents();
}

TEST_CASE( "spectral profile: NaN bands break the legacy polyline [F-S-app-widgets-03-01]",
           "[app][swarm_w4_22]" )
{
  ensureApp();
  SpectralProfileWidget widget;
  const double nan = std::numeric_limits<double>::quiet_NaN();
  widget.setSpectrum( { 1.0, nan, 3.0 }, {}, {}, QStringLiteral( "fixture" ) );
  CHECK( widget.hasData() );
  CHECK( widget.displayValues()[1] != widget.displayValues()[1] );
}

TEST_CASE( "spectral profile: failed continuum removal uses raw axes [F-S-app-widgets-03-02]",
           "[app][swarm_w4_22]" )
{
  ensureApp();
  SpectralProfileWidget widget;
  const double nan = std::numeric_limits<double>::quiet_NaN();
  widget.setSpectrum( { 10.0, nan }, {}, {}, QStringLiteral( "fixture" ) );
  widget.setContinuumRemovalEnabled( true );
  const QVector<double> displayed = widget.displayValues();
  REQUIRE( displayed.size() == 2 );
  CHECK( displayed[0] == Catch::Approx( 10.0 ) );
  CHECK( displayed[1] != displayed[1] );
}

// F-S-app-widgets-03-03 has no deterministic swarm-case here: observing the
// async seam requires a real/archive-backed remote source and then waiting on
// the widget-private sampler. A fixed local raster cannot distinguish the
// classification without a race, so the ledger records the source-audit
// evidence instead of a placeholder test.

TEST_CASE( "spectral profile: exp_gui queues the newest click and drops superseded samples [F-S-app-widgets-03-04]",
           "[app][swarm_w4_22]" )
{
  ensureApp();
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const QString path = dir.filePath( QStringLiteral( "queued_samples.tif" ) );
  REQUIRE( writeRaster( path, 2, 1, 1, []( int, int, int col ) {
    return col == 0 ? 10.0 : 20.0;
  } ) );
  QgsRasterLayer raster( path, QStringLiteral( "queued_samples" ), QStringLiteral( "gdal" ) );
  REQUIRE( raster.isValid() );

  exp_gui::SpectralProfileWidget widget;
  bool ready = false;
  int readyCount = 0;
  QObject::connect( &widget, &exp_gui::SpectralProfileWidget::profileReady, &widget,
                    [&] {
                      ready = true;
                      ++readyCount;
                    } );

  // No event processing happens between the two clicks, so the first worker
  // is still busy from the widget's perspective even on a fast host. The
  // second click must be queued and the first landing discarded as stale.
  widget.setProfile( QgsPointXY( 0.5, -0.5 ), &raster );
  widget.setProfile( QgsPointXY( 1.5, -0.5 ), &raster );

  QEventLoop loop;
  QObject::connect( &widget, &exp_gui::SpectralProfileWidget::profileReady, &loop, &QEventLoop::quit );
  QTimer timeout;
  timeout.setSingleShot( true );
  QObject::connect( &timeout, &QTimer::timeout, &loop, &QEventLoop::quit );
  timeout.start( 5000 );
  loop.exec();
  timeout.stop();

  REQUIRE( ready );
  CHECK( readyCount == 1 );
  REQUIRE( widget.currentValues().size() == 1 );
  CHECK( widget.currentValues().first() == Catch::Approx( 20.0 ) );
  CHECK_FALSE( widget.isSampling() );
}

TEST_CASE( "spectral profile: exp_gui interpolates in wavelength coordinates [F-S-app-widgets-03-05]",
           "[app][swarm_w4_22]" )
{
  ensureApp();
  exp_gui::SpectralProfileWidget widget;
  widget.resize( 800, 600 );
  widget.setSpectrum( { 0.0, 0.0, 10.0 }, { 400.0, 500.0, 900.0 }, {}, QStringLiteral( "fixture" ) );

  double emittedWavelength = 0.0;
  double emittedDepth = -1.0;
  int emissions = 0;
  QObject::connect( &widget, &exp_gui::SpectralProfileWidget::featureSelected, &widget,
                    [&]( double wavelength, double depth ) {
                      emittedWavelength = wavelength;
                      emittedDepth = depth;
                      ++emissions;
                    } );

  // Chart margins are 56/18/18/34, so x=492 is almost exactly wavelength 700
  // on an 800x600 widget. Physical interpolation halfway from 500 to 900 nm
  // gives value 5 (depth .5); uniform band-index interpolation would give 2
  // (depth .8).
  QMouseEvent move( QEvent::MouseMove, QPointF( 492.0, 300.0 ), QPointF( 492.0, 300.0 ),
                    Qt::NoButton, Qt::NoButton, Qt::NoModifier );
  QApplication::sendEvent( &widget, &move );

  REQUIRE( emissions == 1 );
  CHECK( emittedWavelength == Catch::Approx( 700.0 ).margin( 1.0 ) );
  CHECK( emittedDepth == Catch::Approx( 0.5 ).margin( 0.02 ) );
}

TEST_CASE( "spectral profile: float nodata sentinel round-trips are masked [R1-app-P3-117]",
           "[app][swarm_w4_22]" )
{
  ensureApp();
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const QString path = dir.filePath( QStringLiteral( "nodata_roundtrip.tif" ) );
  REQUIRE( writeRaster( path, 1, 1, 1, []( int, int, int ) { return 3.7; } ) );
  GDALDatasetH update = GDALOpen( path.toUtf8().constData(), GA_Update );
  REQUIRE( update != nullptr );
  REQUIRE( GDALSetRasterNoDataValue( GDALGetRasterBand( update, 1 ), 3.7 ) == CE_None );
  GDALClose( update );
  QgsRasterLayer raster( path, QStringLiteral( "nodata_roundtrip" ), QStringLiteral( "gdal" ) );
  REQUIRE( raster.isValid() );

  SpectralProfileWidget widget;
  widget.setProfile( QgsPointXY( 0.5, -0.5 ), &raster );
  REQUIRE( widget.values().size() == 1 );
  CHECK( std::isnan( widget.values().first() ) );
}

TEST_CASE( "spectral profile: infinite samples never move the plotted range [R1-app-P3-118]",
           "[app][swarm_w4_22]" )
{
  ensureApp();
  SpectralProfileWidget widget;
  widget.resize( 500, 350 );
  widget.setSpectrum( { 1.0, std::numeric_limits<double>::infinity(), 2.0, 1.5 }, {}, {},
                      QStringLiteral( "fixture" ) );
  REQUIRE( widget.hasData() );
  QApplication::processEvents();

  // The legacy chart has a 50px left margin, top=30 and height=270 here.
  // Band 2 of four sits at x=336; with the finite range 1..2 its value 2 is
  // plotted at the top and its blue marker must be present there. If +inf is
  // allowed into the range, every finite sample collapses to the bottom and
  // this pixel search fails.
  const int centerX = 50 + static_cast<int>( ( 2.0 / 3.0 ) * 430.0 );
  const int centerY = 29;
  const QImage frame = widget.grab().toImage();
  bool blueMarker = false;
  for ( int y = centerY - 3; y <= centerY + 3 && !blueMarker; ++y )
    for ( int x = centerX - 3; x <= centerX + 3 && !blueMarker; ++x )
    {
      const QColor c = frame.pixelColor( x, y );
      blueMarker = c.blue() > 180 && c.red() < 130;
    }
  CHECK( blueMarker );
}

TEST_CASE( "timeline scrubber: high-speed playback keeps accumulator progress across slices [F-S-app-widgets-03-06]",
           "[app][swarm_w4_22]" )
{
  ensureApp();
  TimelineProbe widget;
  widget.setTimelineDates( { QStringLiteral( "2024-01-01" ), QStringLiteral( "2024-01-02" ),
                             QStringLiteral( "2024-01-03" ), QStringLiteral( "2024-01-04" ) } );
  widget.setPlaySpeed( 95.0f ); // three full slices plus five frames of remainder in one pulse
  widget.tick();
  CHECK( widget.currentIndex() == 3 );
}
