// test_app_swarm_w1_12.cpp — cluster W1-12 regression cases (issue #2164 /
// #1934, module app).
//
//   F-S-app-widgets-01-01  HistogramWidget drops the previous layer's BandData
//                          when a new layer is bound (no stale chart under a
//                          new title, failed scans never masquerade as data).
//   F-S-app-widgets-02-01  LabSpec v3 documents validate the v2 fields too.
//   F-S-app-widgets-02-02  non-string operator_id/action fail typed, no throw.
//   F-S-app-widgets-02-03  RoiStatisticsWidget reprojects a cross-CRS ROI.
//   F-S-app-widgets-02-04  the ROI path honours the kMaxSamplePixels budget.
//   F-S-app-workbench-02-03 DatasetExperimentPanel surfaces store scan errors.
//   F-S-app-workbench-02-01 missionSummaryJson bounds the selection id lists.
//   F-S-app-workbench-03-02 the XML authority wins over a stale last-good.
//   F-S-app-workbench-03-03 MissionTimeline::fromJson refuses Running w/o run.
//   F-S-app-workbench-04-02 a batch layer removal broadcasts changed once.
//   F-S-app-workbench-05-01 an open-ended timeline window is clamped (no UB).
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "app/widgets/histogram_widget.h"
#include "app/widgets/lab_spec_loader.h"
#include "app/widgets/roi_statistics_widget.h"
#include "app/widgets/rs_scan_pool.h"
#include "app/workbench/dataset_experiment_panel.h"
#include "app/workbench/mission_context.h"
#include "app/workbench/mission_runtime_store.h"
#include "app/workbench/mission_stage.h"
#include "app/workbench/mission_timeline_bridge.h"
#include "app/workbench/selection_context.h"
#include "app/workbench/temporal_workbench_panel.h"

#include <QApplication>
#include <QComboBox>
#include <QCoreApplication>
#include <QDir>
#include <QDomDocument>
#include <QFile>
#include <QImage>
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QTemporaryDir>

#include <qgsapplication.h>
#include <qgscoordinatereferencesystem.h>
#include <qgsfeature.h>
#include <qgsgeometry.h>
#include <qgsproject.h>
#include <qgsrasterlayer.h>
#include <qgsvectorlayer.h>

#include <gdal.h>
#include <sqlite3.h>

#include <functional>
#include <limits>
#include <vector>

namespace
{

QgsApplication *ensureApp()
{
  if ( QCoreApplication::instance() )
    return qobject_cast<QgsApplication *>( QCoreApplication::instance() );

  qputenv( "QT_QPA_PLATFORM", "offscreen" );
  QCoreApplication::setOrganizationName( QStringLiteral( "sicnu-selftest" ) );
  QCoreApplication::setApplicationName( QStringLiteral( "app-swarm-w1-12" ) );

  static int argc = 1;
  static char arg0[] = "test_app_swarm_w1_12";
  static char *argv[] = { arg0, nullptr };
  auto *app = new QgsApplication( argc, argv, true );
  QgsApplication::initQgis();
  QgsProject::instance()->clear();
  return app;
}

/// Drain the bounded scan pool, then deliver its queued GUI-thread landings.
void drainScanPool()
{
  REQUIRE( sicnu::app::RsScanPool::instance().pool().waitForDone( 30000 ) );
  QApplication::processEvents();
  QCoreApplication::sendPostedEvents( nullptr );
}

/// Write a small GeoTIFF; @p value gets (band, row, col).
bool writeRaster( const QString &path, int width, int height, int bands,
                  GDALDataType type, double *gt,
                  const std::function<double( int, int, int )> &value )
{
  GDALAllRegister();
  GDALDriverH driver = GDALGetDriverByName( "GTiff" );
  if ( !driver )
    return false;
  GDALDatasetH ds = GDALCreate( driver, path.toUtf8().constData(), width, height,
                                bands, type, nullptr );
  if ( !ds )
    return false;
  GDALSetGeoTransform( ds, gt );
  for ( int b = 1; b <= bands; ++b )
  {
    GDALRasterBandH band = GDALGetRasterBand( ds, b );
    std::vector<float> line( static_cast<size_t>( width ) );
    for ( int row = 0; row < height; ++row )
    {
      for ( int col = 0; col < width; ++col )
        line[static_cast<size_t>( col )] =
          static_cast<float>( value( b, row, col ) );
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

/// A one-feature polygon memory layer in @p crs.
QgsVectorLayer *makeRoiLayer( const QString &crs, const QString &wkt )
{
  auto *roi = new QgsVectorLayer(
    QStringLiteral( "Polygon?crs=%1" ).arg( crs ), QStringLiteral( "roi" ),
    QStringLiteral( "memory" ) );
  if ( !roi->isValid() )
  {
    delete roi;
    return nullptr;
  }
  QgsFeature feature;
  feature.setGeometry( QgsGeometry::fromWkt( wkt ) );
  // QgsVectorLayer::addFeature() needs an edit buffer; the memory provider's
  // addFeatures() is the pattern the sibling ROI suites use.
  QgsFeatureList features{ feature };
  if ( !roi->dataProvider()
       || !roi->dataProvider()->addFeatures( features ) )
  {
    delete roi;
    return nullptr;
  }
  return roi;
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

/// A project DOM with the root element the mission XML block hangs under.
QDomDocument makeProjectDoc()
{
  QDomDocument doc;
  doc.appendChild( doc.createElement( QStringLiteral( "qgis" ) ) );
  return doc;
}

} // namespace

// ── F-S-app-widgets-01-01 ──────────────────────────────────────────────────
TEST_CASE( "HistogramWidget: binding a new layer clears the previous layer BandData [F-S-app-widgets-01-01]",
           "[app][histogram][swarm]" )
{
  ensureApp();
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const QString path = dir.filePath( QStringLiteral( "range.tif" ) );
  double gt[6] = { 0.0, 1.0, 0.0, 0.0, 0.0, -1.0 };
  REQUIRE( writeRaster( path, 16, 16, 1, GDT_Float32, gt,
                        []( int, int row, int col ) {
                          return 10.0 + ( row * 16 + col ) % 81; // 10..90
                        } ) );

  QgsRasterLayer layer( path, QStringLiteral( "range" ) );
  REQUIRE( layer.isValid() );
  HistogramWidget widget;
  widget.setRasterLayer( &layer );
  drainScanPool();
  CHECK( widget.realDataMin() == Catch::Approx( 10.0 ) );
  CHECK( widget.realDataMax() == Catch::Approx( 90.0 ) );

  // Switching to a layer that cannot be read must not keep presenting the
  // old 10..90 range as the current layer's data.
  QgsRasterLayer broken( QStringLiteral( "/nonexistent/rs-w1-12/missing.tif" ),
                         QStringLiteral( "broken" ), QStringLiteral( "gdal" ) );
  widget.setRasterLayer( &broken );
  CHECK( widget.realDataMin() == 0.0 );
  CHECK( widget.realDataMax() == 255.0 );
  drainScanPool();
  CHECK_FALSE( widget.lastError().isEmpty() );
}

// ── F-S-app-widgets-02-01 ──────────────────────────────────────────────────
TEST_CASE( "LabSpec loader: v3 documents validate the v2 structured fields [F-S-app-widgets-02-01]",
           "[app][labspec][swarm]" )
{
  ensureApp();
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const QString path = writeLabSpec( QDir( dir.path() ), QStringLiteral( "lab99_v3fields" ), R"({
  "spec_version": 3,
  "id": "lab99_v3fields",
  "title": "V3 fields",
  "title_zh": "V3",
  "objective": "probe",
  "runtime": {},
  "glossary": "not-an-array"
})" );
  REQUIRE( !path.isEmpty() );

  lab::LabSpecError error;
  lab::loadLabSpecFile( path, &error );
  INFO( error.reason.toStdString() );
  CHECK( error.reason.contains( QStringLiteral( "glossary must be an array" ) ) );
}

// ── F-S-app-widgets-02-02 ──────────────────────────────────────────────────
TEST_CASE( "LabSpec loader: non-string operator_id/action fail typed instead of throwing [F-S-app-widgets-02-02]",
           "[app][labspec][swarm]" )
{
  ensureApp();
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );

  const QString opPath = writeLabSpec( QDir( dir.path() ), QStringLiteral( "lab99_opguard" ), R"({
  "spec_version": 1,
  "id": "lab99_opguard",
  "title": "Op guard",
  "title_zh": "Op",
  "objective": "probe",
  "steps": [
    { "title": "t", "title_zh": "t", "description_zh": "d",
      "operator_id": ["rs:spectral_index"] }
  ]
})" );
  REQUIRE( !opPath.isEmpty() );
  lab::LabSpecError opError;
  lab::loadLabSpecFile( opPath, &opError );
  INFO( opError.reason.toStdString() );
  CHECK( opError.reason.contains( QStringLiteral( "operator_id must be a string" ) ) );

  const QString actionPath = writeLabSpec( QDir( dir.path() ), QStringLiteral( "lab99_actionguard" ), R"({
  "spec_version": 1,
  "id": "lab99_actionguard",
  "title": "Action guard",
  "title_zh": "Act",
  "objective": "probe",
  "steps": [
    { "title": "t", "title_zh": "t", "description_zh": "d",
      "action": ["addRasterLayer"] }
  ]
})" );
  REQUIRE( !actionPath.isEmpty() );
  lab::LabSpecError actionError;
  lab::loadLabSpecFile( actionPath, &actionError );
  INFO( actionError.reason.toStdString() );
  CHECK( actionError.reason.contains( QStringLiteral( "action must be a string" ) ) );
}

// ── F-S-app-widgets-02-03 ──────────────────────────────────────────────────
TEST_CASE( "RoiStatisticsWidget: cross-CRS ROI is reprojected to the raster CRS [F-S-app-widgets-02-03]",
           "[app][roi][swarm]" )
{
  ensureApp();
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const QString path = dir.filePath( QStringLiteral( "roi_crs.tif" ) );
  // 20x20 pixels of 1000 m; value = column index.
  double gt[6] = { 0.0, 1000.0, 0.0, 0.0, 0.0, -1000.0 };
  REQUIRE( writeRaster( path, 20, 20, 1, GDT_Float32, gt,
                        []( int, int, int col ) { return static_cast<double>( col ); } ) );

  QgsRasterLayer raster( path, QStringLiteral( "r" ) );
  REQUIRE( raster.isValid() );
  raster.setCrs( QgsCoordinateReferenceSystem( QStringLiteral( "EPSG:3857" ) ) );

  // ~0.09 degrees square around the origin: the same ground area, expressed
  // in the ROI layer's EPSG:4326 CRS.
  QgsVectorLayer *roi = makeRoiLayer(
    QStringLiteral( "EPSG:4326" ),
    QStringLiteral( "POLYGON((0 0, 0.09 0, 0.09 -0.09, 0 -0.09, 0 0))" ) );
  REQUIRE( roi );

  RoiStatisticsWidget widget;
  widget.setRasterLayer( &raster );
  widget.setRoiLayer( roi );
  widget.computeStatistics();
  drainScanPool();

  const auto stats = widget.statistics();
  REQUIRE( stats.size() == 1 );
  // 10 columns x 10 rows of 1000 m pixels fall inside the transformed ROI.
  CHECK( stats[0].pixelCount == 100 );
  CHECK( stats[0].mean == Catch::Approx( 4.5 ) );
  delete roi;
}

// ── F-S-app-widgets-02-04 ──────────────────────────────────────────────────
TEST_CASE( "RoiStatisticsWidget: the ROI path honours the sample budget [F-S-app-widgets-02-04]",
           "[app][roi][swarm]" )
{
  ensureApp();
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const QString path = dir.filePath( QStringLiteral( "big.tif" ) );
  double gt[6] = { 0.0, 1.0, 0.0, 0.0, 0.0, -1.0 };
  REQUIRE( writeRaster( path, 2048, 2048, 1, GDT_Byte, gt,
                        []( int, int, int ) { return 1.0; } ) );

  QgsRasterLayer raster( path, QStringLiteral( "big" ) );
  REQUIRE( raster.isValid() );
  raster.setCrs( QgsCoordinateReferenceSystem( QStringLiteral( "EPSG:3857" ) ) );

  // A scene-wide ROI: before the budget applied to the ROI path this read the
  // full 2048x2048 window (4,194,304 samples) instead of the capped grid.
  QgsVectorLayer *roi = makeRoiLayer(
    QStringLiteral( "EPSG:3857" ),
    QStringLiteral( "POLYGON((0 0, 2048 0, 2048 -2048, 0 -2048, 0 0))" ) );
  REQUIRE( roi );

  RoiStatisticsWidget widget;
  widget.setRasterLayer( &raster );
  widget.setRoiLayer( roi );
  widget.computeStatistics();
  drainScanPool();

  const auto stats = widget.statistics();
  REQUIRE( stats.size() == 1 );
  CHECK( stats[0].pixelCount == 4000000 ); // kMaxSamplePixels = 4.0e6
  CHECK( stats[0].mean == Catch::Approx( 1.0 ) );
  delete roi;
}

// ── F-S-app-workbench-02-03 ────────────────────────────────────────────────
TEST_CASE( "DatasetExperimentPanel: a failed version scan is not reported as no versions [F-S-app-workbench-02-03]",
           "[app][dataset][swarm]" )
{
  ensureApp();
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const QString dbPath = dir.filePath( QStringLiteral( "datasets.sqlite" ) );
  {
    sicnu::dataset::DatasetStore store;
    REQUIRE( store.open( dbPath ) );
    REQUIRE( store.createDataset( sicnu::dataset::DatasetId::generate(),
                                  QStringLiteral( "one" ) ).isOk() );
    REQUIRE( store.createDataset( sicnu::dataset::DatasetId::generate(),
                                  QStringLiteral( "two" ) ).isOk() );
  }

  sicnu::app::DatasetExperimentPanel panel;
  REQUIRE( panel.openDatasetStoreAtPath( dbPath ) );
  auto *combo = panel.findChild<QComboBox *>( QStringLiteral( "rsDatasetCombo" ) );
  REQUIRE( combo );
  REQUIRE( combo->count() == 2 );

  // Make the versions scan fail behind the panel's back: the open store now
  // answers "no such table", which must not read as "no versions yet".
  sqlite3 *raw = nullptr;
  REQUIRE( sqlite3_open( dbPath.toUtf8().constData(), &raw ) == SQLITE_OK );
  REQUIRE( sqlite3_exec( raw, "DROP TABLE dataset_versions", nullptr, nullptr, nullptr )
           == SQLITE_OK );
  sqlite3_close( raw );

  combo->setCurrentIndex( 1 );
  bool sawReadFailure = false;
  for ( QLabel *label : panel.findChildren<QLabel *>() )
    if ( label->text().contains( QStringLiteral( "Read failed" ) ) )
      sawReadFailure = true;
  CHECK( sawReadFailure );
}

// ── F-S-app-workbench-02-01 ────────────────────────────────────────────────
TEST_CASE( "Mission summary: selection id lists are bounded like the other summary lists [F-S-app-workbench-02-01]",
           "[app][mission][swarm]" )
{
  ensureApp();
  sicnu::app::MissionContext ctx;
  ctx.missionId = QStringLiteral( "m-1" );
  for ( int i = 0; i < 40; ++i )
    ctx.selection.resultIds << QStringLiteral( "result-%1" ).arg( i );

  const QJsonObject summary = sicnu::app::missionSummaryJson( ctx, 32 );
  const QJsonObject selection = summary.value( QStringLiteral( "selection" ) ).toObject();
  CHECK( selection.value( QStringLiteral( "result_ids" ) ).toArray().size() == 32 );
  CHECK( selection.value( QStringLiteral( "truncated" ) ).toBool() );
}

// ── F-S-app-workbench-03-02 ────────────────────────────────────────────────
TEST_CASE( "Mission runtime: XML authority wins over a stale last-good when the sidecar is absent [F-S-app-workbench-03-02]",
           "[app][mission][swarm]" )
{
  ensureApp();
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const QString project = dir.filePath( QStringLiteral( "precedence.qgs" ) );

  // Generation A: a successful save leaves sidecar + last-good.
  sicnu::app::MissionRuntimeState stateA;
  stateA.context.projectRef = project;
  sicnu::app::MissionTask taskA;
  taskA.id = QStringLiteral( "task-a" );
  REQUIRE( stateA.timeline.addTask( taskA ).applied );
  QDomDocument saveDoc = makeProjectDoc();
  QString saveErr;
  REQUIRE( sicnu::app::saveMissionRuntime( project, saveDoc, stateA, &saveErr ) );
  REQUIRE( QFile::remove( sicnu::app::missionSidecarPathForProject( project ) ) );

  // Generation B: the newer authority lives in the project XML only.
  sicnu::app::MissionContext contextB;
  contextB.projectRef = project;
  sicnu::app::MissionTimeline timelineB;
  sicnu::app::MissionTask taskB;
  taskB.id = QStringLiteral( "task-b" );
  REQUIRE( timelineB.addTask( taskB ).applied );
  sicnu::app::embedMissionTimeline( contextB, timelineB );
  QDomDocument xmlDoc = makeProjectDoc();
  QString xmlErr;
  REQUIRE( sicnu::app::writeMissionContextToProjectXml( xmlDoc, contextB, &xmlErr ) );

  sicnu::app::MissionRuntimeState loaded;
  QString loadErr;
  REQUIRE( sicnu::app::loadMissionRuntime( project, xmlDoc, loaded, &loadErr ) );
  CHECK( loaded.authorityLoaded );
  CHECK_FALSE( loaded.recoveredFromLastGood );
  REQUIRE( loaded.timeline.tasks().size() == 1 );
  CHECK( loaded.timeline.tasks().first().id == QStringLiteral( "task-b" ) );
}

// ── F-S-app-workbench-03-03 ────────────────────────────────────────────────
TEST_CASE( "MissionTimeline::fromJson: Running without a run reference is refused [F-S-app-workbench-03-03]",
           "[app][mission][swarm]" )
{
  ensureApp();
  sicnu::app::MissionTimeline timeline;
  sicnu::app::MissionTask task;
  task.id = QStringLiteral( "t1" );
  REQUIRE( timeline.addTask( task ).applied );

  QJsonObject doc = timeline.toJson();
  QJsonArray tasks = doc.value( QStringLiteral( "tasks" ) ).toArray();
  QJsonObject tampered = tasks.at( 0 ).toObject();
  tampered.insert( QStringLiteral( "status" ), QStringLiteral( "running" ) );
  QJsonObject noRun;
  noRun.insert( QStringLiteral( "kind" ), QString() );
  noRun.insert( QStringLiteral( "id" ), QString() );
  tampered.insert( QStringLiteral( "run" ), noRun );
  tasks.replace( 0, tampered );
  doc.insert( QStringLiteral( "tasks" ), tasks );

  sicnu::app::MissionTimeline decoded;
  QString error;
  CHECK_FALSE( decoded.fromJson( doc, &error ) );
  CHECK( error == QStringLiteral( "stale_run_reference" ) );
}

// ── F-S-app-workbench-04-02 ────────────────────────────────────────────────
TEST_CASE( "SelectionContext: a batch layer removal broadcasts once [F-S-app-workbench-04-02]",
           "[app][selection][swarm]" )
{
  ensureApp();
  QgsProject *project = QgsProject::instance();
  REQUIRE( project );
  project->removeAllMapLayers();

  QList<QgsMapLayer *> layers;
  for ( const QString &name : { QStringLiteral( "a" ), QStringLiteral( "b" ),
                                QStringLiteral( "c" ) } )
  {
    auto *layer = new QgsVectorLayer( QStringLiteral( "Point?crs=EPSG:4326" ), name,
                                      QStringLiteral( "memory" ) );
    REQUIRE( layer->isValid() );
    REQUIRE( project->addMapLayer( layer ) );
    layers.append( layer );
  }

  sicnu::app::SelectionContext context;
  int changedCount = 0;
  QObject::connect( &context, &sicnu::app::SelectionContext::changed, &context,
                    [&changedCount]( const sicnu::app::SelectionContextSnapshot & ) {
                      ++changedCount;
                    } );
  project->removeMapLayers( layers );
  CHECK( changedCount == 1 );
}

// ── F-S-app-workbench-05-01 ────────────────────────────────────────────────
TEST_CASE( "TemporalTimelineBar: an open-ended filter window is clamped to the axis [F-S-app-workbench-05-01]",
           "[app][temporal][swarm]" )
{
  ensureApp();
  sicnu::app::TemporalTimelineBar bar;
  bar.resize( 400, 60 );
  const qint64 start = 1700000000000LL;
  bar.setScenes( { start, start + 100000, start + 200000 }, { true, true, true } );
  // Only a start date is set: the open end arrives as INT64_MAX.
  bar.setWindow( start, std::numeric_limits<qint64>::max() );

  QImage image( bar.size(), QImage::Format_ARGB32 );
  image.fill( Qt::white );
  bar.render( &image );

  const int bandRow = bar.height() / 2 - 6; // inside the 20 px band, off the axis
  const QRgb background = image.pixel( 2, bandRow );
  int tinted = 0;
  for ( int x = 8; x < bar.width() - 8; ++x )
    if ( image.pixel( x, bandRow ) != background )
      ++tinted;
  // The band must reach the right axis end, not collapse to a single pixel.
  CHECK( tinted > bar.width() / 2 );
}
