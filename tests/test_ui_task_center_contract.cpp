// Regression coverage for #35: no UI path bypasses Task Center; panel is a projection.
#include <catch2/catch_test_macros.hpp>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QString>
#include <QStringList>

#include "jobs/job_engine.h"
#include "jobs/job_types.h"
#include "operators/framework/rs_operator_context.h"
#include "processing/framework/task_center.h"
#include "app/dialogs/async_algorithm_runner.h"
#include "support/bounded_wait.h"
#include "qgstaskmanager.h"
#include <processing/qgsprocessingcontext.h>

#include <chrono>
#include <map>
#include <memory>
#include <thread>

#include <QDirIterator>
#include <QRegularExpression>

namespace {

int fake_argc = 1;
char fake_argv0[] = "test_ui_task_center_contract";
char *fake_argv[] = { fake_argv0, nullptr };

QCoreApplication *ensureApp()
{
  static QCoreApplication *app = nullptr;
  if ( !app && !QCoreApplication::instance() )
    app = new QCoreApplication( fake_argc, fake_argv );
  return QCoreApplication::instance();
}

QString readSource( const QString &relativePath )
{
  // Prefer CMAKE_SOURCE_DIR when available via environment of ctest cwd.
  const QStringList candidates = {
    QStringLiteral( "%1/%2" ).arg( QStringLiteral( CMAKE_SOURCE_DIR ), relativePath ),
    QStringLiteral( "../%1" ).arg( relativePath ),
    QStringLiteral( "../../%1" ).arg( relativePath ),
    relativePath,
  };
  for ( const QString &path : candidates )
  {
    QFile f( path );
    if ( f.open( QIODevice::ReadOnly | QIODevice::Text ) )
      return QString::fromUtf8( f.readAll() );
  }
  return {};
}

void requireNoDirectJobEngineSubmit( const QString &relativePath )
{
  const QString text = readSource( relativePath );
  REQUIRE_FALSE( text.isEmpty() );
  REQUIRE_FALSE( text.contains( QStringLiteral( "JobEngine::instance().submit" ) ) );
  REQUIRE_FALSE( text.contains( QStringLiteral( "JobEngine::instance().cancel" ) ) );
}

void requireUsesTaskCenterSubmit( const QString &relativePath )
{
  const QString text = readSource( relativePath );
  REQUIRE_FALSE( text.isEmpty() );
  const bool usesTaskCenter = text.contains( QStringLiteral( "TaskCenter::instance().submitJob" ) )
                           || text.contains( QStringLiteral( "TaskCenter::instance().submitPipeline" ) )
                           || text.contains( QStringLiteral( "JobHandle.submitJob" ) )
                           || text.contains( QStringLiteral( "jobHandle.submitJob" ) );
  REQUIRE( usesTaskCenter );
}

} // namespace

TEST_CASE( "UI contract inventory: no direct JobEngine submit in migrated callers",
           "[task_center][contract][inventory]" )
{
  ensureApp();

  const QStringList submitCallers = {
    QStringLiteral( "src/app/dialogs/sicnu_algorithm_dialog.cpp" ),
    QStringLiteral( "src/app/dialogs/raster_processing_dialog_base.cpp" ),
    QStringLiteral( "src/app/obia/rs_obia_main_window.cpp" ),
    QStringLiteral( "src/app/classification/qgsclassificationmainwindow.cpp" ),
    QStringLiteral( "src/app/georeferencer/rs_georeferencing_session.cpp" ),
    QStringLiteral( "src/app/georeferencer/qgsgeoreferencermainwindow.cpp" ),
    QStringLiteral( "src/app/shell/workflow_session_controller.cpp" ),
  };

  for ( const QString &path : submitCallers )
  {
    INFO( path.toStdString() );
    requireNoDirectJobEngineSubmit( path );
    requireUsesTaskCenterSubmit( path );
  }
}

TEST_CASE( "UI contract inventory: RsJobPanel projects Task Center lifecycle",
           "[task_center][contract][inventory]" )
{
  ensureApp();

  const QString panel = readSource( QStringLiteral( "src/app/shell/rs_job_panel.cpp" ) );
  REQUIRE_FALSE( panel.isEmpty() );

  // Must not own JobEngine list/cancel/snapshot lifecycle.
  REQUIRE_FALSE( panel.contains( QStringLiteral( "JobEngine::instance().submit" ) ) );
  REQUIRE_FALSE( panel.contains( QStringLiteral( "JobEngine::instance().cancel" ) ) );
  REQUIRE_FALSE( panel.contains( QStringLiteral( "JobEngine::instance().list" ) ) );
  REQUIRE_FALSE( panel.contains( QStringLiteral( "JobEngine::instance().snapshot" ) ) );

  // Projection sources.
  REQUIRE( panel.contains( QStringLiteral( "TaskCenter::instance()" ) ) );
  REQUIRE( panel.contains( QStringLiteral( "cancelTask" ) ) );
  REQUIRE( panel.contains( QStringLiteral( "allTasks" ) ) );
  REQUIRE( panel.contains( QStringLiteral( "clearCompletedTasks" ) ) );
}

TEST_CASE( "UI contract: callable submit creates one Task Center-owned task",
           "[task_center][contract]" )
{
  ensureApp();
  auto &engine = sicnu::jobs::JobEngine::instance();
  engine.shutdownForTests();

  const auto before = sicnu::TaskCenter::instance().allTasks().size();

  sicnu::jobs::JobRequest req;
  req.algorithmId = "callable:contract-35";
  req.title = "Contract tracer";
  req.source = "dialog";

  const long taskId = sicnu::TaskCenter::instance().submitJob(
    req,
    []( const sicnu::jobs::JobRequest &, sicnu::operators::RSOperatorContext & ) {
      Json::Value out( Json::objectValue );
      out["output"] = "/tmp/contract-35-output.tif";
      return out;
    } );

  REQUIRE( taskId > 0 );
  REQUIRE( sicnu::TaskCenter::instance().allTasks().size() == before + 1 );

  engine.waitUntilIdleForTests();
  for ( int attempt = 0; attempt < 40
        && sicnu::TaskCenter::instance().getTaskInfo( taskId ).status == sicnu::TaskStatus::Running;
        ++attempt )
  {
    std::this_thread::sleep_for( std::chrono::milliseconds( 5 ) );
  }

  const auto info = sicnu::TaskCenter::instance().getTaskInfo( taskId );
  REQUIRE( info.status == sicnu::TaskStatus::Completed );
  REQUIRE( info.resultPayload["output"].asString() == "/tmp/contract-35-output.tif" );
  REQUIRE_FALSE( info.jobId.empty() );

  // JobEngine remains internal adapter; UI should observe via Task Center only.
  const auto job = engine.snapshot( info.jobId );
  REQUIRE( job.has_value() );
  REQUIRE( job->state == sicnu::jobs::JobState::Succeeded );
}

TEST_CASE( "UI contract: cancel routes through Task Center to JobEngine",
           "[task_center][contract][cancellation]" )
{
  ensureApp();
  auto &engine = sicnu::jobs::JobEngine::instance();
  engine.shutdownForTests();

  sicnu::jobs::JobRequest req;
  req.algorithmId = "callable:contract-cancel-35";
  req.source = "panel";

  const long taskId = sicnu::TaskCenter::instance().submitJob(
    req,
    []( const sicnu::jobs::JobRequest &, sicnu::operators::RSOperatorContext &ctx ) {
      for ( int i = 0; i < 200; ++i )
      {
        ctx.throwIfCancelled();
        std::this_thread::sleep_for( std::chrono::milliseconds( 2 ) );
      }
      return Json::Value( Json::objectValue );
    } );

  REQUIRE( taskId > 0 );
  REQUIRE( sicnu::TaskCenter::instance().cancelTask( taskId ) );
  engine.waitUntilIdleForTests();

  sicnu::AlgorithmTaskInfo info;
  REQUIRE( sicnu_test::waitUntil(
      [&]() {
          info = sicnu::TaskCenter::instance().getTaskInfo( taskId );
          return info.status == sicnu::TaskStatus::Canceled;
      },
      1000, [] { return "canceled task reaches Canceled"; } ) );
  REQUIRE( info.status == sicnu::TaskStatus::Canceled );
  REQUIRE_FALSE( info.jobId.empty() );
  const auto job = engine.snapshot( info.jobId );
  REQUIRE( job.has_value() );
  REQUIRE( job->state == sicnu::jobs::JobState::Cancelled );
}

TEST_CASE( "UI contract: AsyncAlgorithmRunner destructor marks TaskCenter task canceled",
           "[task_center][contract][async_runner]" )
{
  ensureApp();
  QVariantMap params;
  params[QStringLiteral( "INPUT" )] = QStringLiteral( "test_input.tif" );

  const long taskId = sicnu::TaskCenter::instance().enqueueTask( QStringLiteral( "test:async_teardown" ), params, true );
  REQUIRE( taskId > 0 );
  sicnu::TaskCenter::instance().markTaskRunning( taskId );

  // Lightweight task: the runner only cancels/disconnects it, so a plain
  // QgsTask subclass is sufficient — constructing a QgsProcessingAlgRunnerTask
  // with a nullptr algorithm would crash in its initializer list.
  class MinimalTask : public QgsTask
  {
  public:
    MinimalTask()
      : QgsTask( QStringLiteral( "test:async_teardown_task" ) )
    {}
  protected:
    bool run() override { return true; }
  };
  // Ownership: production hands m_task to QgsApplication::taskManager(), but
  // here the manager would delete the near-instantly-finished task under the
  // runner's raw pointer. The runner itself never deletes (it assumes task
  // manager ownership), so the test owns the task through a unique_ptr whose
  // scope outlives the runner — no leak, no use-after-free.
  const std::unique_ptr<QgsTask> taskOwner( new MinimalTask() );
  QgsTask *task = taskOwner.get();

  class TestRunner : public AsyncAlgorithmRunner
  {
  public:
    TestRunner( QgsTask *t, long centerId )
      : AsyncAlgorithmRunner( nullptr )
    {
      setTaskForTesting( t, centerId );
    }
  };

  {
    TestRunner runner( task, taskId );
    REQUIRE( runner.isRunning() );
    // Destruction of runner while running should mark TaskCenter task canceled
  }

  // TaskCenter task is canceled when runner goes out of scope while running
  const auto info = sicnu::TaskCenter::instance().getTaskInfo( taskId );
  REQUIRE( info.taskId == taskId );
  REQUIRE( info.status == sicnu::TaskStatus::Canceled );
}

// ---------------------------------------------------------------------------
// Desktop Workbench UX 4.0 (thin-client guardrail)
// ---------------------------------------------------------------------------
// The dialogs' inline-kernel escape hatch (runGdalTask / callable:gdal_task)
// had twelve-plus callers, all migrated onto registered operators (Milestone
// C). This scan keeps them closed: any new runGdalTask( or direct GDAL
// read/write loop in a dialog is a new bypass of
// UI → TaskCenter → JobEngine → RSOperator → kernel and must fail review.

TEST_CASE( "Thin-client guardrail: no inline raster kernels in dialogs",
           "[task_center][contract][thin-client]" )
{
  ensureApp();

  const QStringList dialogSources = {
    QStringLiteral( "src/app/dialogs/apply_mask_dialog.cpp" ),
    QStringLiteral( "src/app/dialogs/data_doctor_dialog.cpp" ),
    // runtime_observability_dialog and notification_center_dialog (GOAL 02)
    // are intentionally absent: they are read-only projection/history panels
    // (metrics/session/fault views; the notification center only writes
    // alert rows to its own store) that perform no computation and submit no
    // task, so the submit-through-the-seam rule does not apply to them.
    QStringLiteral( "src/app/dialogs/atmospheric_dialog.cpp" ),
    QStringLiteral( "src/app/dialogs/band_math_dialog.cpp" ),
    QStringLiteral( "src/app/dialogs/band_ratio_dialog.cpp" ),
    QStringLiteral( "src/app/dialogs/batch_processing_dialog.cpp" ),
    QStringLiteral( "src/app/dialogs/change_detection_dialog.cpp" ),
    QStringLiteral( "src/app/dialogs/contrast_stretch_dialog.cpp" ),
    QStringLiteral( "src/app/dialogs/extract_band_dialog.cpp" ),
    QStringLiteral( "src/app/dialogs/fusion_dialog.cpp" ),
    QStringLiteral( "src/app/dialogs/image_enhancement_panel.cpp" ),
    QStringLiteral( "src/app/dialogs/mosaic_dialog.cpp" ),
    QStringLiteral( "src/app/dialogs/orthorectification_dialog.cpp" ),
    QStringLiteral( "src/app/dialogs/pca_dialog.cpp" ),
    QStringLiteral( "src/app/dialogs/post_classification_dialog.cpp" ),
    QStringLiteral( "src/app/dialogs/qa_mask_dialog.cpp" ),
    QStringLiteral( "src/app/dialogs/radiometric_calibration_dialog.cpp" ),
    QStringLiteral( "src/app/dialogs/spatial_filter_dialog.cpp" ),
    QStringLiteral( "src/app/dialogs/speckle_filter_dialog.cpp" ),
    QStringLiteral( "src/app/dialogs/spectral_index_dialog.cpp" ),
    QStringLiteral( "src/app/dialogs/temporal_analysis_dialog.cpp" ),
    QStringLiteral( "src/app/dialogs/terrain_dialog.cpp" ),
  };

  // X-UI-03-P3-1: the forbidden-pattern half of this guard scans the whole
  // dialogs directory — a NEW dialog file is covered the moment it lands,
  // no manual list edit required. runtime_observability_dialog stays exempt
  // (read-only projection panel, no computation, no submission).
  const QDir dialogsDir( QStringLiteral( CMAKE_SOURCE_DIR )
                         + QStringLiteral( "/src/app/dialogs" ) );
  REQUIRE( dialogsDir.exists() );
  const QStringList allDialogFiles =
      dialogsDir.entryList( { QStringLiteral( "*.cpp" ) }, QDir::Files );
  REQUIRE( allDialogFiles.size() >= dialogSources.size() );
  for ( const QString &fileName : allDialogFiles )
  {
    if ( fileName == QStringLiteral( "runtime_observability_dialog.cpp" )
         || fileName == QStringLiteral( "raster_processing_dialog_base.cpp" ) )
      // raster_processing_dialog_base DEFINES the deprecated helper (the ADR
      // keeps it for legacy/test use); the guard targets call sites.
      continue;
    const QString relative = QStringLiteral( "src/app/dialogs/" ) + fileName;
    const QString text = readSource( relative );
    INFO( relative.toStdString() );
    REQUIRE_FALSE( text.isEmpty() );
    // No inline-kernel escape hatch and no pixel I/O in dialogs:
    // computation belongs to operators behind the Task Center. (GDALOpen
    // stays allowed for read-only metadata probes such as the
    // orthorectification dialog's RPC/GCP capability check.)
    REQUIRE_FALSE( text.contains( QStringLiteral( "runGdalTask(" ) ) );
    REQUIRE_FALSE( text.contains( QStringLiteral( "GDALRasterIO(" ) ) );
    REQUIRE_FALSE( text.contains( QStringLiteral( "readBandData(" ) ) );
  }

  // The positive half — operator ids must reach the Task Center through the
  // shared adapters — keeps its audited computation-dialog list: a dialog
  // that submits no job at all has nothing to route, so universal enforcement
  // would be noise.
  for ( const QString &relative : dialogSources )
  {
    const QString text = readSource( relative );
    INFO( relative.toStdString() );
    REQUIRE_FALSE( text.isEmpty() );
    const bool submitsThroughSeam =
        text.contains( QStringLiteral( "runOperatorTask(" ) )
        || text.contains( QStringLiteral( "TaskCenter::instance().submitJob" ) )
        || text.contains( QStringLiteral( "submitJob(" ) );
    REQUIRE( submitsThroughSeam );
  }

  // The batch dialog must not re-route rs: ids around the authoritative
  // operator registry (it used to execute through the atomic-registry adapter).
  const QString batch = readSource( QStringLiteral( "src/app/dialogs/batch_processing_dialog.cpp" ) );
  REQUIRE_FALSE( batch.isEmpty() );
  REQUIRE( batch.contains( QStringLiteral( "RSOperatorRegistry::instance().create" ) ) );
  REQUIRE_FALSE( batch.contains( QStringLiteral( "adapter->execute" ) ) );
}

// ---------------------------------------------------------------------------
// GUI-thread GDAL-open freeze (#2318)
// ---------------------------------------------------------------------------
// The thin-client guard above pins escape hatches in 21 enumerated dialogs,
// but nothing stopped NEW dialogs/widgets from opening datasets directly on
// the GUI thread. Textual scanning cannot tell a GUI-thread open from a
// sanctioned RsScanPool-worker open (histogram/cross-section/spectral-profile
// open their own handles inside pool lambdas — that shape is fine), so this
// gate freezes the exact per-file hit counts of the audited 2026-12-08 swarm
// baseline instead: ANY added open anywhere in src/app — GUI thread or not —
// fails review until a human re-audits thread affinity and re-pins the count.
// Reduction is equally loud: a shrunk count means the baseline entry is stale
// and must be re-pinned (debt reduction is landed by updating the map, never
// silently). The 14 known P2 sites of the swarm issue are embedded in these
// counts (e.g. temporal_analysis_dialog=3, stac_browser_dialog=1,
// band_role_combo=1); sites whose shape is not textual GDAL-open (nested
// processEvents, fsync write paths, OGR GetExtent force scans) are outside
// this scan's resolution and stay tracked by the issue itself.
TEST_CASE( "GUI-thread GDAL-open freeze: per-file counts pinned to the audited baseline",
           "[task_center][contract][thin-client]" )
{
  static const std::map<QString, int> baseline = {
    { QStringLiteral( "src/app/classification/qgsclassificationmainwindow.cpp" ), 2 },
    { QStringLiteral( "src/app/classification/rs_post_process_task.cpp" ), 1 },
    { QStringLiteral( "src/app/classification/rs_roi_tool_magicwand.cpp" ), 1 },
    { QStringLiteral( "src/app/classification/rs_roi_tool_sam_prompt.cpp" ), 1 },
    { QStringLiteral( "src/app/dialogs/atmospheric_dialog.cpp" ), 1 },
    { QStringLiteral( "src/app/dialogs/dialog_utils.cpp" ), 2 },
    { QStringLiteral( "src/app/dialogs/orthorectification_dialog.cpp" ), 1 },
    { QStringLiteral( "src/app/dialogs/spectral_index_dialog.cpp" ), 1 },
    { QStringLiteral( "src/app/dialogs/stac_browser_dialog.cpp" ), 1 },
    { QStringLiteral( "src/app/dialogs/temporal_analysis_dialog.cpp" ), 3 },
    { QStringLiteral( "src/app/editing/rs_roi_semantics.cpp" ), 1 },
    { QStringLiteral( "src/app/georeferencer/qgsimagewarper.cpp" ), 3 },
    { QStringLiteral( "src/app/georeferencer/qgsrasterchangecoords.cpp" ), 1 },
    { QStringLiteral( "src/app/georeferencer/rs_sift_matcher.cpp" ), 1 },
    { QStringLiteral( "src/app/georeferencer/rs_template_matcher.cpp" ), 2 },
    { QStringLiteral( "src/app/map_tools/rs_roi_spectrum_tool.cpp" ), 1 },
    { QStringLiteral( "src/app/obia/rs_obia_main_window.cpp" ), 1 },
    { QStringLiteral( "src/app/widgets/band_role_combo.cpp" ), 1 },
    { QStringLiteral( "src/app/widgets/cross_section_widget.cpp" ), 1 },
    { QStringLiteral( "src/app/widgets/histogram_widget.cpp" ), 1 },
    { QStringLiteral( "src/app/widgets/roi_statistics_widget.cpp" ), 1 },
    { QStringLiteral( "src/app/widgets/spectral_profile_widget.cpp" ), 3 },
    { QStringLiteral( "src/app/workbench/classification_studio_widget.cpp" ), 1 },
  };

  static const QRegularExpression pattern(
      QStringLiteral( "GDALOpen(?:Shared|Ex)?\\s*\\(|GdalDatasetWrapper|\\w*[Pp]rovider\\w*\\s*->\\s*block\\s*\\(" ) );

  const QString appRoot = QStringLiteral( "%1/src/app" ).arg( QStringLiteral( CMAKE_SOURCE_DIR ) );
  std::map<QString, int> current;
  QDirIterator it( appRoot, QStringList{ QStringLiteral( "*.cpp" ), QStringLiteral( "*.h" ), QStringLiteral( "*.hpp" ) },
                   QDir::Files, QDirIterator::Subdirectories );
  while ( it.hasNext() )
  {
    const QString path = it.next();
    QFile f( path );
    if ( !f.open( QIODevice::ReadOnly | QIODevice::Text ) )
      continue;
    const QString text = QString::fromUtf8( f.readAll() );
    int count = 0;
    auto matchIt = pattern.globalMatch( text );
    while ( matchIt.hasNext() )
    {
      matchIt.next();
      ++count;
    }
    if ( count > 0 )
    {
      const QString rel = QStringLiteral( "src/app/" ) + QDir( appRoot ).relativeFilePath( path );
      current[rel] = count;
    }
  }

  for ( const auto &[path, count] : current )
  {
    const auto baseIt = baseline.find( path );
    if ( baseIt == baseline.end() )
    {
      UNSCOPED_INFO( "NEW direct GDAL-open site outside the baseline: " << path.toStdString()
                     << " (" << count << " hits) — audit GUI-thread affinity, then pin or remove" );
      FAIL( "GUI-thread GDAL-open freeze violated: new site " << path.toStdString() );
    }
    if ( baseIt->second != count )
    {
      UNSCOPED_INFO( "Hit count drifted in " << path.toStdString() << ": baseline " << baseIt->second
                     << " vs current " << count );
      FAIL( "GUI-thread GDAL-open count drifted in " << path.toStdString()
            << " — re-audit thread affinity and re-pin the baseline count" );
    }
  }
  for ( const auto &[path, count] : baseline )
  {
    if ( !current.count( path ) )
    {
      UNSCOPED_INFO( "Baseline entry fully cleaned: " << path.toStdString()
                     << " — remove the entry to close the debt" );
      FAIL( "stale GUI-thread GDAL-open baseline entry: " << path.toStdString() );
    }
  }
}
