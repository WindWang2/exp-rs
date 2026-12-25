// tests/test_processing_ocr_p1_surface.cpp — regression for the ADR 0213
// follow-up carried by GOAL 05 WP C: the submission surface provenance of
// pipeline steps. The run-history track recorded CLI-initiated pipeline
// steps as surface "gui" (D-08 known deviation, empty source tag); the
// surface now rides the WorkflowDefinition into TaskCenter's terminal
// write. Pure provenance — scheduling/priority/approval are untouched.
//
// The two cases run as separate ctest processes (catch_discover_tests):
// TaskCenter::shutdownForTests resets the task-id counter, so a shared
// process would alias both runs' "task-1" execution ids in the process-wide
// memory store.
#include <catch2/catch_test_macros.hpp>

#include "processing/framework/task_center.h"
#include "processing/framework/run_record_store.h"
#include "processing/framework/atomic_algorithm_registry.h"
#include "jobs/job_engine.h"
#include "operators/framework/rs_operator_registry.h"
#include "operators/rs/rs_operators_init.h"
#include "workflow/workflow_definition.h"

#include <QCoreApplication>
#include <QFile>
#include <QTemporaryDir>

#include <gdal.h>
#include <gdal_priv.h>

#include <chrono>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace
{

QString writeInputRaster( const QString &path, int width, int height )
{
  GDALAllRegister();
  GDALDriver *drv = GetGDALDriverManager()->GetDriverByName( "GTiff" );
  if ( !drv )
    return {};
  GDALDataset *ds = drv->Create( path.toUtf8().constData(), width, height, 4, GDT_Float32, nullptr );
  if ( !ds )
    return {};
  double gt[6] = { 0.0, 1.0, 0.0, 0.0, 0.0, -1.0 };
  ds->SetGeoTransform( gt );
  const size_t pixels = static_cast<size_t>( width ) * height;
  std::vector<float> buf( pixels, 100.0f );
  for ( int b = 1; b <= 4; ++b )
    GDALRasterIO( ds->GetRasterBand( b ), GF_Write, 0, 0, width, height,
                  buf.data(), width, height, GDT_Float32, 0, 0 );
  GDALClose( ds );
  return path;
}

sicnu::workflow::StepDef ndviStep( const std::string &id, const std::string &input,
                                   const std::string &output )
{
  sicnu::workflow::StepDef step;
  step.id = id;
  step.kind = sicnu::workflow::StepKind::Operator;
  step.operatorId = "rs:spectral_index";
  step.params["input"] = input;
  step.params["output"] = output;
  step.params["index"] = "NDVI";
  step.params["nir"] = 1;
  step.params["red"] = 2;
  return step;
}

/// Runs one single-step pipeline to completion and returns the recorded
/// run-history surface for its step task. The terminal record is written
/// inside the terminal transition, asynchronous to waitForPipeline's status
/// polling — the lookup polls with a bound (the test_run_record_store
/// integration pattern).
std::string runPipelineAndRecordSurface( const QString &input, const QString &output,
                                         const std::string &surface )
{
  sicnu::workflow::WorkflowDefinition def;
  def.id = "surface_probe";
  def.surface = surface;
  def.steps = { ndviStep( "step", input.toStdString(), output.toStdString() ) };

  auto &center = sicnu::TaskCenter::instance();
  const long pipelineId = center.submitPipeline( def, /*autoLoad=*/false );
  REQUIRE( pipelineId > 0 );
  const auto pipeline = center.waitForPipeline( pipelineId, std::chrono::minutes( 5 ) );
  REQUIRE_FALSE( pipeline.isFailed );
  REQUIRE( pipeline.isCompleted );

  const auto taskIds = pipeline.stepToTaskId;
  REQUIRE( taskIds.size() == 1 );
  const long taskId = *taskIds.begin();
  const std::string executionId = "task-" + std::to_string( taskId );

  std::optional<sicnu::run_history::RunRecord> record;
  for ( int i = 0; i < 500 && !record.has_value(); ++i )
  {
    record = sicnu::run_history::RunRecordStore::instance().find( executionId );
    if ( !record.has_value() )
      std::this_thread::sleep_for( std::chrono::milliseconds( 10 ) );
  }
  REQUIRE( record.has_value() );
  return runSurfaceName( record->surface );
}

void initTaskStack()
{
  // Same static argc/argv contract as test_fused_chain (#1356): QCoreApplication
  // keeps the pointers, it never copies them.
  static int argc = 1;
  static char arg0[] = "test_processing_ocr_p1_surface";
  static char *argv[] = { arg0, nullptr };
  if ( !QCoreApplication::instance() )
    new QCoreApplication( argc, argv );

  auto &engine = sicnu::jobs::JobEngine::instance();
  engine.shutdownForTests();
  engine.clearExecutors();
  engine.setMaxWorkers( 2 );
  sicnu::TaskCenter::instance().shutdownForTests();
  sicnu::operators::RSOperatorRegistry::instance();
  sicnu::operators::rs::installRsOperatorProvider();
  sicnu::processing::AtomicAlgorithmRegistry::instance().initialize();
}

void shutdownTaskStack()
{
  sicnu::TaskCenter::instance().shutdownForTests();
  sicnu::jobs::JobEngine::instance().shutdownForTests();
}

} // namespace

TEST_CASE( "CLI-initiated pipeline steps record surface cli (ADR 0213 follow-up)",
           "[run_history][ocr_p1_surface]" )
{
  initTaskStack();
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const QString input = writeInputRaster( dir.filePath( "in.tif" ), 64, 64 );
  REQUIRE_FALSE( input.isEmpty() );

  const std::string recorded =
    runPipelineAndRecordSurface( input, dir.filePath( "out_cli.tif" ), "cli" );
  REQUIRE( recorded == "cli" );
  shutdownTaskStack();
}

TEST_CASE( "empty pipeline surface keeps the machinery fallback gui (D-08)",
           "[run_history][ocr_p1_surface]" )
{
  initTaskStack();
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const QString input = writeInputRaster( dir.filePath( "in.tif" ), 64, 64 );
  REQUIRE_FALSE( input.isEmpty() );

  const std::string recorded =
    runPipelineAndRecordSurface( input, dir.filePath( "out_gui.tif" ), {} );
  REQUIRE( recorded == "gui" );
  shutdownTaskStack();
}
