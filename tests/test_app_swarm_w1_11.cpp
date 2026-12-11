// test_app_swarm_w1_11.cpp — cluster W1-11 regression cases (issue #2164 /
// #1934, module app).
//
//   R1-app-P2-27            RsJobPanel::onClearFinishedClicked walks the whole
//                           task tree (a terminal pipeline child nested under a
//                           running parent used to survive as a ghost row).
//   F-S-app-shell-02-01     SchemaFormBuilder::setValues re-runs validation and
//                           re-emits validationChanged after a silent prefill.
//   F-S-app-visualanalytics-01-01  VaCursorProbe matches the NoData sentinel in
//                           the STORED domain before applying scale/offset.
//   F-S-app-visualanalytics-01-02  VaWorkbenchPanel's profile marks an
//                           all-NoData band as a gap instead of a fabricated 0.
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "app/shell/schema_form_builder.h"
#include "app/visualanalytics/va_chart_widget.h"
#include "app/visualanalytics/va_cursor_probe.h"
#include "app/visualanalytics/va_workbench_panel.h"
#include "geospatial/raster/raster_reader.h"
#include "geospatial/raster/raster_writer.h"
#include "jobs/job_types.h"
#include "operators/framework/rs_operator_context.h"
#include "processing/framework/task_center.h"
#include "shell/rs_job_panel.h"

#include <QAbstractButton>
#include <QApplication>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QMessageBox>
#include <QTimer>
#include <QTreeWidget>
#include <QTemporaryDir>

#include <qgsapplication.h>
#include <qgspointxy.h>
#include <qgsproject.h>
#include <qgsrasterlayer.h>

#include <atomic>
#include <chrono>
#include <cmath>
#include <functional>
#include <thread>
#include <vector>

using Catch::Approx;

namespace
{

QgsApplication *ensureApp()
{
  if ( QCoreApplication::instance() )
    return qobject_cast<QgsApplication *>( QCoreApplication::instance() );

  qputenv( "QT_QPA_PLATFORM", "offscreen" );
  QCoreApplication::setOrganizationName( QStringLiteral( "sicnu-selftest" ) );
  QCoreApplication::setApplicationName( QStringLiteral( "app-swarm-w1-11" ) );

  static int argc = 1;
  static char arg0[] = "test_app_swarm_w1_11";
  static char *argv[] = { arg0, nullptr };
  auto *app = new QgsApplication( argc, argv, true );
  QgsApplication::initQgis();
  QgsProject::instance()->clear();
  return app;
}

/// Bounded event-loop wait (no wall-clock sleep: each slice just runs the
/// queued completions the async seams post to this thread).
bool waitFor( const std::function<bool()> &done, int timeoutMs = 15000 )
{
  QElapsedTimer timer;
  timer.start();
  while ( !done() )
  {
    if ( timer.elapsed() > timeoutMs )
      return false;
    QEventLoop loop;
    QTimer::singleShot( 5, &loop, &QEventLoop::quit );
    loop.exec();
  }
  return true;
}

/// Answers the next modal QMessageBox with @p button (the panel's clear
/// confirmation) by clicking the matching standard button.
void armModalAnswer( QMessageBox::StandardButton button, int budget = 500 )
{
  if ( budget <= 0 )
    return;
  QTimer::singleShot( 10, qApp, [button, budget]() {
    if ( QWidget *modal = QApplication::activeModalWidget() )
    {
      if ( auto *box = qobject_cast<QMessageBox *>( modal ) )
      {
        if ( QAbstractButton *answer = box->button( button ) )
        {
          answer->click();
          return;
        }
      }
    }
    armModalAnswer( button, budget - 1 );
  } );
}

} // namespace

TEST_CASE( "RsJobPanel: clear finished drops a terminal child under an active parent [R1-app-P2-27]",
           "[app][task_center][r1-app-p2-27]" )
{
  ensureApp();
  auto &center = sicnu::TaskCenter::instance();
  center.shutdownForTests();

  std::atomic<bool> releaseParent { false };

  sicnu::jobs::JobRequest parentRequest;
  parentRequest.algorithmId = "callable:w1-11-parent";
  parentRequest.title = "W1-11 parent";
  parentRequest.source = "test";
  const long parentId = center.submitJob(
    parentRequest,
    [&releaseParent]( const sicnu::jobs::JobRequest &, sicnu::operators::RSOperatorContext &ctx ) {
      while ( !releaseParent.load() )
      {
        ctx.throwIfCancelled();
        std::this_thread::sleep_for( std::chrono::milliseconds( 5 ) );
      }
      return Json::Value( Json::objectValue );
    } );
  REQUIRE( parentId > 0 );
  REQUIRE( waitFor( [&] { return center.getTaskInfo( parentId ).status == sicnu::TaskStatus::Running; } ) );

  // The child is DAG-blocked on the running parent; cancelling it makes it
  // terminal while its parent row stays active — the ghost-row scenario.
  sicnu::jobs::JobRequest childRequest;
  childRequest.algorithmId = "callable:w1-11-child";
  childRequest.title = "W1-11 child";
  childRequest.source = "test";
  const long childId = center.submitJob(
    childRequest,
    []( const sicnu::jobs::JobRequest &, sicnu::operators::RSOperatorContext & ) {
      return Json::Value( Json::objectValue );
    },
    {}, /*autoLoad=*/true, sicnu::TaskPriority::Normal, QList<long> { parentId } );
  REQUIRE( childId > 0 );
  REQUIRE( center.getTaskInfo( childId ).parentTaskIds.contains( parentId ) );
  REQUIRE( center.cancelTask( childId ) );
  REQUIRE( waitFor( [&] { return center.getTaskInfo( childId ).status == sicnu::TaskStatus::Canceled; } ) );
  REQUIRE( center.getTaskInfo( parentId ).status == sicnu::TaskStatus::Running );

  RsJobPanel panel;
  auto *tree = panel.findChild<QTreeWidget *>( QStringLiteral( "rsJobTree" ) );
  REQUIRE( tree );
  REQUIRE( tree->topLevelItemCount() == 1 );
  REQUIRE( tree->topLevelItem( 0 )->childCount() == 1 );

  armModalAnswer( QMessageBox::Yes );
  REQUIRE( QMetaObject::invokeMethod( &panel, "onClearFinishedClicked", Qt::DirectConnection ) );

  // The Task Center is the projection source: the cleared terminal child row
  // is gone, the still-running parent row stays.
  CHECK( tree->topLevelItemCount() == 1 );
  CHECK( tree->topLevelItem( 0 )->childCount() == 0 );
  CHECK( center.getTaskInfo( childId ).taskId != childId );

  releaseParent.store( true );
  center.cancelTask( parentId );
  waitFor( [&] {
    const auto status = center.getTaskInfo( parentId ).status;
    return status == sicnu::TaskStatus::Canceled || status == sicnu::TaskStatus::Completed
           || status == sicnu::TaskStatus::Failed;
  }, 5000 );
  center.shutdownForTests();
}

TEST_CASE( "SchemaFormBuilder: setValues re-validates after a silent prefill [F-S-app-shell-02-01]",
           "[app][schema_form][f-s-app-shell-02-01]" )
{
  ensureApp();
  SchemaFormBuilder form;

  Json::Value schema( Json::objectValue );
  schema["type"] = "object";
  Json::Value properties( Json::objectValue );
  Json::Value mode( Json::objectValue );
  mode["type"] = "string";
  mode["default"] = "a";
  properties["mode"] = mode;
  Json::Value extra( Json::objectValue );
  extra["type"] = "string";
  Json::Value visibleWhen( Json::objectValue );
  visibleWhen["mode"] = "b";
  extra["x-ui-visible-when"] = visibleWhen;
  properties["extra"] = extra;
  schema["properties"] = properties;
  Json::Value required( Json::arrayValue );
  required.append( "extra" );
  schema["required"] = required;

  form.rebuild( schema );

  int validationSignals = 0;
  bool lastBlocking = false;
  QObject::connect( &form, &SchemaFormBuilder::validationChanged, &form,
                    [&]( bool blocking ) {
                      ++validationSignals;
                      lastBlocking = blocking;
                    } );

  // mode == "a" hides the required field: nothing to validate yet.
  REQUIRE_FALSE( form.hasErrors() );
  REQUIRE( validationSignals == 0 );

  Json::Value values( Json::objectValue );
  values["mode"] = "b";
  form.setValues( values );

  // setValues blocks widget signals, so the builder itself must re-run the
  // validation pass: "extra" is now visible, required and empty.
  CHECK( validationSignals == 1 );
  CHECK( lastBlocking );
  CHECK( form.hasErrors() );
}

TEST_CASE( "VaCursorProbe: NoData sentinel is matched in the stored domain on scaled bands [F-S-app-visualanalytics-01-01]",
           "[app][visual_analytics][f-s-app-visualanalytics-01-01]" )
{
  ensureApp();
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const QString path = dir.filePath( QStringLiteral( "scaled_nodata.tif" ) );

  sicnu::geo::RasterBandSpec spec;
  spec.dtype = "UInt16";
  spec.hasNoData = true;
  spec.noDataValue = 0.0;
  spec.hasScale = true;
  spec.scale = 2.0;
  spec.hasOffset = true;
  spec.offset = 10.0;
  sicnu::geo::RasterWriter writer =
    sicnu::geo::RasterWriter::create( path.toStdString(), 2, 2, { spec }, {} );
  writer.setGeotransform( { 0.0, 1.0, 0.0, 2.0, 0.0, -1.0 } );
  writer.setCrs( sicnu::geo::Crs::fromAuthid( "EPSG:4326" ) );
  sicnu::geo::RasterWindow full;
  full.width = 2;
  full.height = 2;
  const std::vector<double> values = { 5.0, 0.0, 7.0, 8.0 };
  writer.writeWindow( 1, full, values.data() );
  writer.finalize();

  QgsRasterLayer layer( path, QStringLiteral( "scaled_nodata" ) );
  REQUIRE( layer.isValid() );

  sicnu::app::va::VaCursorProbe probe( [&layer]() { return &layer; } );

  struct Sample
  {
    bool ok = false;
    double value = 0;
    int band = 0;
    bool noData = false;
    QString message;
  };
  QList<Sample> samples;
  QObject::connect( &probe, &sicnu::app::va::VaCursorProbe::sampled, &probe,
                    [&samples]( bool ok, double value, int band, bool noData, const QString &message ) {
                      samples.append( Sample { ok, value, band, noData, message } );
                    } );

  // Valid pixel: stored 5 -> physical 5 * 2 + 10 = 20.
  probe.request( QgsPointXY( 0.5, 1.5 ), layer.crs().toWkt(), 1 );
  REQUIRE( waitFor( [&] { return samples.size() >= 1; } ) );
  CHECK( samples.at( 0 ).ok );
  CHECK_FALSE( samples.at( 0 ).noData );
  CHECK( samples.at( 0 ).value == Approx( 20.0 ) );

  // Stored 0 is the declared NoData sentinel; applying scale/offset first
  // turned it into "10.0" and the probe reported it as a measurement.
  probe.request( QgsPointXY( 1.5, 1.5 ), layer.crs().toWkt(), 1 );
  REQUIRE( waitFor( [&] { return samples.size() >= 2; } ) );
  CHECK_FALSE( samples.at( 1 ).ok );
  CHECK( samples.at( 1 ).noData );
  CHECK( samples.at( 1 ).message == QStringLiteral( "NoData" ) );
}

TEST_CASE( "VaWorkbenchPanel: an all-NoData band is a gap in the profile, not a fabricated 0 [F-S-app-visualanalytics-01-02]",
           "[app][visual_analytics][f-s-app-visualanalytics-01-02]" )
{
  ensureApp();
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const QString path = dir.filePath( QStringLiteral( "two_bands.tif" ) );

  sicnu::geo::RasterBandSpec band1;
  band1.dtype = "Float32";
  sicnu::geo::RasterBandSpec band2;
  band2.dtype = "Float32";
  band2.hasNoData = true;
  band2.noDataValue = -9999.0;
  sicnu::geo::RasterWriter writer =
    sicnu::geo::RasterWriter::create( path.toStdString(), 2, 2, { band1, band2 }, {} );
  sicnu::geo::RasterWindow full;
  full.width = 2;
  full.height = 2;
  const std::vector<double> band1Values = { 1.0, 2.0, 3.0, 4.0 };
  const std::vector<double> band2Values = { -9999.0, -9999.0, -9999.0, -9999.0 };
  writer.writeWindow( 1, full, band1Values.data() );
  writer.writeWindow( 2, full, band2Values.data() );
  writer.finalize();

  sicnu::app::va::VaWorkbenchPanel panel( [&path]() { return path; } );
  auto *profile = panel.findChild<sicnu::app::va::VaChartWidget *>( QStringLiteral( "rsVaProfile" ) );
  REQUIRE( profile );

  panel.refreshCharts();
  REQUIRE( waitFor( [&] {
    return profile->data().kind == sicnu::app::va::VaChartKind::Series;
  }, 20000 ) );

  const sicnu::app::va::VaSeries &series = profile->data().series;
  // Band 1 has a real mean; band 2 is all NoData and must carry a gap (NaN),
  // not a fabricated 0.0 that read as a real measurement.
  REQUIRE( series.xs.size() == 2 );
  CHECK( series.xs.at( 0 ) == Approx( 1.0 ) );
  CHECK( series.ys.at( 0 ) == Approx( 2.5 ) );
  CHECK( series.xs.at( 1 ) == Approx( 2.0 ) );
  CHECK( std::isnan( series.ys.at( 1 ) ) );
  CHECK( series.name.contains( QStringLiteral( "without valid pixels" ) ) );
}
