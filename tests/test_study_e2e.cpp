// test_study_e2e.cpp — full-stack teaching scenario (RS14-07).
//
// The exemplar story, end to end on the REAL platform:
//   a student's NDVI raster → `rs:threshold_raster` threshold sweep (OAT)
//   → ExecutionPlane → TaskCenter → JobEngine → committed rasters
//   → ExperimentStore truth → spatial difference summaries
//   → `sicnu.studyreport.v1` document (student narrative + agent evidence).
//
// The exemplar spec is loaded from examples/studies/ and validated through
// the production reader — the shipped file cannot silently rot.
#include <catch2/catch_test_macros.hpp>

#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QJsonValue>

#include <atomic>

#include <cpl_conv.h>
#include <gdal.h>
#include <gdal_priv.h>

#include "data/data_manager.h"
#include "dataset/dataset_store.h"
#include "experiment/capsule/capsule_builder.h"
#include "experiment/capsule/capsule_io.h"
#include "experiment/debugger/evidence_source.h"
#include "experiment/debugger/run_snapshot.h"
#include "experiment/debugger/snapshot_builder.h"
#include "experiment/experiment_matrix.h"
#include "experiment/experiment_store.h"
#include "experiment/experiment_types.h"
#include "experiment/bridge/lab_report.h"
#include "jobs/job_engine.h"
#include "processing/framework/atomic_algorithm_registry.h"
#include "processing/framework/execution_plane.h"
#include "qgsapplication.h"
#include "study/bridge/study_execution_plane.h"
#include "study/study_export.h"
#include "study/study_runner.h"
#include "study/study_sampling.h"
#include "study/study_spatial.h"

using namespace sicnu::study;

namespace
{

// One QGIS application for the whole binary (house pattern: real operators
// touch QgsSettings/QGIS paths, which a bare QCoreApplication does not
// provide — see test_asset_preview_service). Never exec'd; #568 forbids
// per-TEST_CASE app instances.
QCoreApplication *ensureCoreApp()
{
    if ( QCoreApplication::instance() )
        return QCoreApplication::instance();
    static int argc = 1;
    static char arg0[] = "test_study_e2e";
    char *argv[] = { arg0, nullptr };
    auto *app = new QgsApplication( argc, argv, true );
    QgsApplication::initQgis();
    return app;
}

// Bridge the AtomicAlgorithmRegistry into JobEngine exactly like production
// (main.cpp ADR 0062 wiring) so plane submissions actually execute.
void wireRegistryFallback()
{
    sicnu::jobs::JobEngine::instance().setFallbackExecutor(
        []( const sicnu::jobs::JobRequest &req, sicnu::operators::RSOperatorContext &ctx )
            -> Json::Value {
            const auto adapter =
                sicnu::processing::AtomicAlgorithmRegistry::instance().findAdapter(
                    req.algorithmId );
            if ( !adapter )
                throw std::runtime_error( "Unknown algorithm: " + req.algorithmId );
            sicnu::processing::ProgressCallback progressBridge =
                [&ctx]( int percent, const std::string &message ) {
                    ctx.reportProgress( percent / 100.0, message );
                };
            return adapter->execute( req.params, progressBridge,
                                     [&ctx]() { return ctx.isCancelled(); } );
        } );
}

/// Synthetic "NDVI" raster: a deterministic [0,1] gradient over a 16x16 grid.
void writeSyntheticNdvi( const QString &path )
{
    GDALAllRegister();
    GDALDriverH driver = GDALGetDriverByName( "GTiff" );
    REQUIRE( driver != nullptr );
    GDALDatasetH ds = GDALCreate( driver, path.toUtf8().constData(), 16, 16, 1, GDT_Float32,
                                  nullptr );
    REQUIRE( ds != nullptr );
    float pixels[256];
    for ( int y = 0; y < 16; ++y )
        for ( int x = 0; x < 16; ++x )
            pixels[y * 16 + x] = static_cast<float>( x + y ) / 30.0f; // 0 .. 1
    REQUIRE( GDALRasterIO( GDALGetRasterBand( ds, 1 ), GF_Write, 0, 0, 16, 16, pixels, 16,
                           16, GDT_Float32, 0, 0 ) == CE_None );
    GDALClose( ds );
}

} // namespace

TEST_CASE( "NDVI threshold exemplar study, end to end on the real spine",
           "[study][e2e][teaching]" )
{
    ensureCoreApp();
    wireRegistryFallback();

    QTemporaryDir workDir;
    REQUIRE( workDir.isValid() );

    // 1. The shipped exemplar spec loads through the production reader.
    QFile exemplarFile( QStringLiteral( CMAKE_SOURCE_DIR
                                         "/examples/studies/ndvi-threshold.sicnu-study.json" ) );
    REQUIRE( exemplarFile.open( QIODevice::ReadOnly ) );
    QJsonObject exemplarJson =
        QJsonDocument::fromJson( exemplarFile.readAll() ).object();
    REQUIRE( !exemplarJson.isEmpty() );

    // 2. The student's raster replaces the placeholder input.
    const QString rasterPath = workDir.filePath( QStringLiteral( "ndvi.tif" ) );
    writeSyntheticNdvi( rasterPath );
    const QString outputDir = workDir.filePath( QStringLiteral( "study-outputs" ) );
    const QString experimentDb = workDir.filePath( QStringLiteral( "experiments.db" ) );

    QJsonObject baseParameters = exemplarJson.value( QStringLiteral( "base_parameters" ) ).toObject();
    baseParameters.insert( QStringLiteral( "input" ), rasterPath );
    exemplarJson.insert( QStringLiteral( "base_parameters" ), baseParameters );
    exemplarJson.insert( QStringLiteral( "experiment_id" ),
                         QStringLiteral( "study-e2e-ndvi" ) );

    const auto spec = ParameterStudySpec::fromJson( exemplarJson );
    REQUIRE( spec.has_value() );
    REQUIRE( spec.value().strategy == SamplingStrategy::OneAtATime );
    const QVector<StudyPoint> points = sampleStudyPoints( spec.value() ).value();
    REQUIRE( points.size() == 9 ); // baseline + 8 single-dimension variations

    // 3. Run the study through the REAL execution spine.
    sicnu::experiment::ExperimentStore store;
    REQUIRE( store.open( experimentDb ) );
    sicnu::experiment::MatrixLedger ledger( store );
    ExecutionPlaneStudyBackend backend;
    StudyRunner runner( store, ledger, backend );
    std::atomic<bool> cancel{ false };

    const auto result = runner.run( spec.value(), cancel, outputDir );
    REQUIRE( result.has_value() );
    const auto &summary = result.value();
    REQUIRE( summary.totalPoints == 9 );
    if ( summary.recordedCount != 9 )
    {
        for ( const QString &runId : summary.runIds )
        {
            const auto run = store.runById( runId );
            if ( run && run.value().status() != sicnu::experiment::RunStatus::Completed )
                WARN( QStringLiteral( "run %1 status %2 error: %3" )
                          .arg( runId )
                          .arg( sicnu::dataset::runStatusToString( run.value().status() ),
                                run.value()
                                    .metrics()
                                    .value( QStringLiteral( "error" ) )
                                    .toObject()
                                    .value( QStringLiteral( "message" ) )
                                    .toString() )
                          .toStdString() );
        }
    }
    REQUIRE( summary.recordedCount == 9 );
    REQUIRE( summary.failedCount == 0 );
    REQUIRE( summary.cancelledCount == 0 );

    // 4. Every point has a committed raster and a recorded metric.
    for ( const StudyPoint &point : points )
    {
        const QString output =
            outputDir + QStringLiteral( "/" ) + point.pointId
            + QStringLiteral( "/output.tif" );
        REQUIRE( QFile::exists( output ) );
        const auto runs = ledger.runsForCell( point.pointId );
        REQUIRE( runs.has_value() );
        REQUIRE( runs.value().size() == 1 );
        const auto run = store.runById( runs.value().first() );
        REQUIRE( run.has_value() );
        REQUIRE( run.value().status() == sicnu::experiment::RunStatus::Completed );
        REQUIRE( run.value()
                     .metrics()
                     .value( QStringLiteral( "maskedPercent" ) )
                     .isDouble() );
    }

    // Spatial differences vs the baseline run (threshold = 0.5 reference) —
    // composed through the production helper the spec field declares.
    GdalRasterDifferenceSummarizer summarizer( spec.value().spatialEpsilon );
    const auto spatial = summarizeStudyOutputs( store, ledger, spec.value(), points,
                                                outputDir, summarizer );
    REQUIRE( spatial.has_value() );
    REQUIRE( spatial.value().size() == 8 );
    for ( const SpatialDifferenceSummary &diff : spatial.value() )
    {
        REQUIRE( diff.validPixels == 256 );
        REQUIRE( diff.changedPixels > 0 ); // different thresholds ⇒ different masks
    }

    // 5. The report serves both audiences.
    const StudyReport report =
        buildStudyReport( store, ledger, spec.value(), points, spatial.value(), &summary );
    const QString reportPath = workDir.filePath( QStringLiteral( "study.sicnu-studyreport.json" ) );
    REQUIRE( writeStudyReport( report, reportPath ).has_value() );

    // Teaching: the curves exist and the mechanical trend is factual —
    // higher threshold ⇒ fewer masked pixels on the gradient raster. The
    // exemplar aggregates TWO metrics, so there is one curve per metric.
    REQUIRE( report.curves.size() == 2 );
    const SensitivityCurve *maskedCurve = nullptr;
    for ( const SensitivityCurve &curve : report.curves )
        if ( curve.metricName == QStringLiteral( "maskedPercent" ) )
            maskedCurve = &curve;
    REQUIRE( maskedCurve != nullptr );
    REQUIRE( maskedCurve->points.size() == 9 );
    REQUIRE( maskedCurve->trend == QStringLiteral( "decreasing" ) );
    REQUIRE( report.narrative.first().observation.contains( QStringLiteral( "fall" ) ) );
    // No objective metric in the exemplar → no "best" verdict anywhere.
    REQUIRE( report.declaredBest.isEmpty() );
    REQUIRE( report.paretoPointIds.isEmpty() );

    // Agent: the standalone document carries versioned, explicit evidence.
    QFile reportFile( reportPath );
    REQUIRE( reportFile.open( QIODevice::ReadOnly ) );
    const QJsonObject document = QJsonDocument::fromJson( reportFile.readAll() ).object();
    REQUIRE( document.value( QStringLiteral( "document_type" ) ).toString()
             == QStringLiteral( "sicnu.studyreport.v1" ) );
    REQUIRE( document.value( QStringLiteral( "status_accounting" ) )
                 .toObject()
                 .value( QStringLiteral( "recorded" ) )
                 .toInt() == 9 );
    REQUIRE( document.value( QStringLiteral( "spatial_summaries" ) ).toArray().size() == 8 );
    REQUIRE( document.contains( QStringLiteral( "usage_notes" ) ) );

    // 6. Cross-module identity: the SAME store feeds the capsule, the
    // debugger and the lab report, and none of them contradict each other —
    // one recorded run, one identity, wherever it is consumed.
    const auto probeRuns = ledger.runsForCell( points.first().pointId );
    REQUIRE( probeRuns.has_value() );
    const QString probeRunId = probeRuns.value().first();

    // (a) Debugger: the snapshot builds from recorded evidence, its pins are
    // the run's own pins, and rebuilding cannot move the identity digest.
    sicnu::experiment::debugger::DirectoryEvidenceSource evidenceSource( &store, outputDir );
    sicnu::experiment::debugger::RunSnapshotBuilder snapshotBuilder( evidenceSource );
    const auto snapshot = snapshotBuilder.build( probeRunId );
    REQUIRE( snapshot.has_value() );
    REQUIRE( snapshot.value().runId() == probeRunId );
    const auto recordedRun = store.runById( probeRunId );
    REQUIRE( recordedRun.has_value() );
    REQUIRE( snapshot.value().pins().algorithmId
             == recordedRun->algorithmId() );
    const auto rebuilt = snapshotBuilder.build( probeRunId );
    REQUIRE( rebuilt.has_value() );
    REQUIRE( rebuilt.value().snapshotDigest() == snapshot.value().snapshotDigest() );

    // (b) Capsule: exporting the same run produces an artifact that reloads
    // through the real load gates with a valid digest.
    sicnu::dataset::DatasetStore datasets;
    REQUIRE( datasets.open( workDir.filePath( QStringLiteral( "datasets.db" ) ) ) );
    sicnu::experiment::capsule::CapsuleBuilder capsuleBuilder( store, datasets );
    sicnu::experiment::capsule::CapsuleOptions capsuleOptions;
    capsuleOptions.workspaceRoot = workDir.path();
    const auto capsule = capsuleBuilder.build( probeRunId, capsuleOptions );
    REQUIRE( capsule.has_value() );
    const auto exportedCapsule = sicnu::experiment::capsule::CapsuleIO::exportCapsule(
        capsule.value(), workDir.filePath( QStringLiteral( "probe.sicnu-capsule.json" ) ) );
    REQUIRE( exportedCapsule.has_value() );
    const auto reloaded =
        sicnu::experiment::capsule::CapsuleIO::loadCapsule( exportedCapsule->path );
    REQUIRE( reloaded.has_value() );
    REQUIRE( reloaded.value().digestValid() );

    // (c) Lab report: the report's run rows are the store's runs — the
    // recorded execution fingerprint must equal what the store still derives,
    // and with no evaluation protocol committed for study points the
    // statistics section is honestly empty rather than synthesized.
    sicnu::experiment::LabReportRequest labRequest;
    labRequest.labId = spec.value().experimentId;
    sicnu::experiment::LabReportBuilder labBuilder( store, nullptr );
    const auto labReport = labBuilder.build( labRequest );
    REQUIRE( labReport.has_value() );
    const QJsonArray reportRuns =
        labReport->value( QStringLiteral( "runs" ) ).toArray();
    REQUIRE( reportRuns.size() == 9 );
    for ( const QJsonValue &value : reportRuns )
    {
        const QJsonObject entry = value.toObject();
        const auto run = store.runById(
            entry.value( QStringLiteral( "runId" ) ).toString() );
        REQUIRE( run.has_value() );
        REQUIRE( entry.value( QStringLiteral( "executionFingerprint" ) ).toString()
                 == sicnu::experiment::runExecutionFingerprint(
                     run.value().executionIdentity() ) );
    }
    REQUIRE( labReport->value( QStringLiteral( "statistics" ) ).toArray().isEmpty() );

    // (d) Lineage: every recorded run hangs off the matrix cell identity the
    // ledger wrote — the same identity the matrix authority derives.
    for ( const StudyPoint &point : points )
    {
        const auto cellRuns = ledger.runsForCell( point.pointId );
        REQUIRE( cellRuns.has_value() );
        REQUIRE( cellRuns.value().size() == 1 );
        sicnu::experiment::LineageGraph graph( datasets, store );
        const auto ancestors = graph.ancestors(
            sicnu::experiment::LineageNodeId{ QStringLiteral( "run" ),
                                              cellRuns.value().first() },
            4, 64 );
        REQUIRE( !ancestors.budgetExhausted );
        bool sawCell = false;
        for ( const sicnu::experiment::LineageNode &node : ancestors.nodes )
            sawCell = sawCell
                      || ( node.id.kind == QStringLiteral( "matrix" )
                           && node.id.id == point.pointId );
        REQUIRE( sawCell );
    }
}

namespace
{
class MissingOutputAdapter final : public sicnu::processing::AtomicAlgorithmAdapter
{
  public:
    explicit MissingOutputAdapter( std::string id ) : mId( std::move( id ) ) {}

    std::string algorithmId() const override { return mId; }

    sicnu::processing::AlgorithmDescriptor descriptor() const override
    {
        sicnu::processing::AlgorithmDescriptor descriptor;
        descriptor.id = mId;
        descriptor.displayName = mId;
        sicnu::processing::PortDescriptor output;
        output.name = "output";
        output.type = sicnu::processing::DataType::Raster;
        output.producesFile = true;
        output.fileRole = "output";
        output.fileFormat = "tif";
        descriptor.outputs.push_back( output );
        return descriptor;
    }

    Json::Value execute( const Json::Value &, sicnu::processing::ProgressCallback,
                         std::function<bool()> ) override
    {
        // Reports success but deliberately never materializes its declared
        // output: the commit plane must not turn that into study success.
        return Json::Value( Json::objectValue );
    }

  private:
    std::string mId;
};
} // namespace

TEST_CASE( "study execution refuses a same-path success whose output was never written",
           "[study][execution][commit]" )
{
    ensureCoreApp();
    wireRegistryFallback();

    const std::string algorithmId = "test:study_missing_output";
    auto adapter = std::make_shared<MissingOutputAdapter>( algorithmId );
    sicnu::processing::AtomicAlgorithmRegistry::instance().registerAdapter( adapter );

    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const QString target = dir.filePath( QStringLiteral( "output.tif" ) );
    QJsonObject parameters;
    parameters.insert( QStringLiteral( "output" ), target );

    ExecutionPlaneStudyBackend backend;
    auto submission = backend.submit( QString::fromStdString( algorithmId ), parameters,
                                      QStringLiteral( "study-missing-output-test" ),
                                      std::chrono::milliseconds( 5000 ) );
    REQUIRE( submission.has_value() );
    const StudyExecutionOutcome outcome = submission.value()->wait( std::chrono::milliseconds( 10000 ) );
    sicnu::processing::AtomicAlgorithmRegistry::instance().unregisterAdapter( algorithmId );

    CHECK( outcome.status == StudyExecutionOutcome::Status::Failed );
    CHECK_FALSE( QFile::exists( target ) );
}
