// test_experiment_swarm_w4_29.cpp — regression coverage for the W4-29
// experiment issue-sweep cluster. Each case names the finding whose contract
// it pins; behavior-only cleanups are covered by their production call sites.
#include <catch2/catch_test_macros.hpp>

#include "dataset/dataset_ids.h"
#include "dataset/dataset_store.h"
#include "experiment/benchmark_definition.h"
#include "experiment/benchmark_runner.h"
#include "experiment/benchmark_service.h"
#include "experiment/comparison_ext.h"
#include "experiment/evidence.h"
#include "experiment/experiment_ids.h"
#include "experiment/experiment_store.h"
#include "experiment/experiment_types.h"
#include "experiment/promotion.h"
#include "experiment/repeat_execution.h"
#include "experiment/replay_deviation.h"
#include "experiment/reproduction_bundle.h"
#include "experiment/run_bridge.h"
#include "experiment/run_recorder.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QHash>
#include <QTemporaryDir>

#include <sqlite3.h>

#include <cmath>
#include <limits>
#include <optional>
#include <QJsonValue>

using namespace sicnu::dataset;
using namespace sicnu::experiment;

namespace
{

EvaluationProtocol validProtocol()
{
    EvaluationProtocol protocol;
    protocol.setDatasetVersionId( DatasetVersionId::generate().toString() );
    protocol.setSplitManifestId( QStringLiteral( "split-manifest" ) );
    protocol.setSubset( QStringLiteral( "test" ) );
    return protocol;
}

BenchmarkDefinition validDefinition( const QString &id = QStringLiteral( "bench" ) )
{
    BenchmarkDefinition definition;
    definition.setBenchmarkId( id );
    definition.setBenchmarkVersion( 1 );
    definition.setDatasetVersionId( DatasetVersionId::generate().toString() );
    definition.setSplitManifestId( QStringLiteral( "split-manifest" ) );
    definition.metricNames().append( QStringLiteral( "overall_accuracy" ) );
    definition.protocol().setSubset( QStringLiteral( "test" ) );
    return definition;
}

BenchmarkResult validBenchmarkResult( const QString &resultId, const QString &benchmarkId )
{
    BenchmarkResult result;
    result.setResultId( resultId );
    result.setBenchmarkId( benchmarkId );
    result.setBenchmarkVersion( 1 );
    result.setDefinitionDigest( QStringLiteral( "digest" ) );
    result.setStatus( BenchmarkRunStatus::Completed );
    result.setDatasetVersionId( DatasetVersionId::generate().toString() );
    result.setSplitManifestId( QStringLiteral( "split-manifest" ) );
    result.setProtocol( validProtocol() );
    return result;
}

struct ExperimentFixture
{
    QTemporaryDir dir;
    ExperimentStore store;
    ExperimentRunRecorder recorder;

    ExperimentFixture()
        : recorder( store )
    {
        REQUIRE( store.open( dir.filePath( QStringLiteral( "experiments.db" ) ) ) );
        Experiment experiment;
        experiment.setExperimentId( QStringLiteral( "exp-w4-29" ) );
        experiment.setName( QStringLiteral( "W4-29" ) );
        REQUIRE( store.upsertExperiment( experiment ).has_value() );
    }
};

ExperimentRun::Artifact artifact( const QString &digest )
{
    ExperimentRun::Artifact artifact;
    artifact.path = QStringLiteral( "out-%1.tif" ).arg( digest );
    artifact.role = QStringLiteral( "primary" );
    artifact.digest = digest;
    artifact.sizeBytes = 16;
    return artifact;
}

ExperimentRun storedRun( const QString &runId, const QJsonObject &environmentFields = {},
                         const QHash<QString, QString> &environmentVariables = {},
                         const QDateTime &created = QDateTime() )
{
    ExperimentRun run;
    run.setRunId( runId );
    run.setExperimentId( QStringLiteral( "exp-w4-29" ) );
    run.setStatus( RunStatus::Completed );
    run.setAlgorithmId( QStringLiteral( "algorithm" ) );
    run.setAlgorithmVersion( QStringLiteral( "1" ) );
    run.setParameters( QJsonObject{ { QStringLiteral( "p" ), 1 } } );
    static const QString pinnedDatasetVersion = DatasetVersionId::generate().toString();
    run.setDatasetVersionId( pinnedDatasetVersion );
    run.setDatasetFingerprint( QStringLiteral( "dataset-fp" ) );
    run.setSplitManifestId( QStringLiteral( "split-manifest" ) );
    run.setSplitFingerprint( QStringLiteral( "split-fp" ) );
    run.setModelDigest( QStringLiteral( "model-digest" ) );
    run.setSeed( 42 );
    run.setEnvironment( RunEnvironment::fromFields( environmentFields, environmentVariables ) );
    run.setCreatedAtUtc( created.isValid() ? created : QDateTime::currentDateTimeUtc() );
    run.setStartedAtUtc( run.createdAtUtc() );
    run.setFinishedAtUtc( run.createdAtUtc().addMSecs( 10 ) );
    run.artifacts().append( artifact( QStringLiteral( "artifact-%1" ).arg( runId ) ) );
    run.setMetrics( QJsonObject{ { QStringLiteral( "accuracy" ), 0.5 } } );
    return run;
}

QJsonObject readJsonFile( const QString &path )
{
    QFile file( path );
    REQUIRE( file.open( QIODevice::ReadOnly ) );
    return QJsonDocument::fromJson( file.readAll() ).object();
}

bool dimensionPresent( const QJsonObject &summary, const QString &name )
{
    const QJsonArray dimensions = summary.value( QStringLiteral( "completeness" ) )
                                      .toObject()
                                      .value( QStringLiteral( "dimensions" ) )
                                      .toArray();
    for ( const QJsonValue &value : dimensions )
    {
        const QJsonObject dimension = value.toObject();
        if ( dimension.value( QStringLiteral( "name" ) ).toString() == name )
            return dimension.value( QStringLiteral( "present" ) ).toBool();
    }
    return false;
}

void corruptRunJson( const QString &databasePath, const QString &runId )
{
    sqlite3 *raw = nullptr;
    REQUIRE( sqlite3_open_v2( databasePath.toUtf8().constData(), &raw,
                              SQLITE_OPEN_READWRITE, nullptr ) == SQLITE_OK );
    sqlite3_busy_timeout( raw, 5000 );
    sqlite3_stmt *stmt = nullptr;
    REQUIRE( sqlite3_prepare_v2( raw, "UPDATE experiment_runs SET json='corrupt' WHERE run_id=?",
                                 -1, &stmt, nullptr ) == SQLITE_OK );
    const QByteArray id = runId.toUtf8();
    sqlite3_bind_text( stmt, 1, id.constData(), id.size(), SQLITE_TRANSIENT );
    REQUIRE( sqlite3_step( stmt ) == SQLITE_DONE );
    REQUIRE( sqlite3_changes( raw ) == 1 );
    sqlite3_finalize( stmt );
    sqlite3_close( raw );
}

} // namespace

TEST_CASE( "benchmark definition digest uses normalized protocol pins [F-S-experiment-01-03]",
           "[experiment][swarm_w4_29]" )
{
    BenchmarkDefinition definition = validDefinition();
    REQUIRE( definition.validate().has_value() );
    const QJsonObject first = definition.toJson();
    const QString firstDigest = definition.contentDigest();
    const auto roundTrip = BenchmarkDefinition::fromJson( first );
    REQUIRE( roundTrip.has_value() );
    CHECK( roundTrip->toJson() == first );
    CHECK( roundTrip->contentDigest() == firstDigest );
    CHECK( first.value( QStringLiteral( "protocol" ) )
               .toObject()
               .value( QStringLiteral( "dataset_version_id" ) )
               .toString() == definition.datasetVersionId() );
}

TEST_CASE( "benchmark definition rejects non-string metric and note lists [F-S-experiment-01-08]",
           "[experiment][swarm_w4_29]" )
{
    const BenchmarkDefinition definition = validDefinition();
    const QStringList keys{
        QStringLiteral( "metric_names" ), QStringLiteral( "allowed_preprocessing" ),
        QStringLiteral( "forbidden_leakage" ), QStringLiteral( "required_environment_pins" ),
    };
    for ( const QString &key : keys )
    {
        QJsonObject json = definition.toJson();
        QJsonArray values;
        values.append( QStringLiteral( "valid" ) );
        values.append( 3.0 );
        json.insert( key, values );
        const auto parsed = BenchmarkDefinition::fromJson( json );
        REQUIRE_FALSE( parsed.has_value() );
        CHECK( parsed.diagnostics().first().code == QStringLiteral( "experiment.benchmark_invalid" ) );
    }
}

TEST_CASE( "benchmark runner reports unknown required environment pins [F-S-experiment-01-05]",
           "[experiment][swarm_w4_29]" )
{
    BenchmarkDefinition definition = validDefinition();
    definition.requiredEnvironmentPins().append( QStringLiteral( "accelerator_firmware" ) );
    BenchmarkRunRequest request;
    request.definition = definition;
    BenchmarkTruth truth;
    truth.sampleId = QStringLiteral( "sample" );
    truth.truthClass = QStringLiteral( "class-a" );
    BenchmarkPrediction prediction;
    prediction.sampleId = QStringLiteral( "sample" );
    prediction.predictedClass = QStringLiteral( "class-a" );
    request.truths.append( truth );
    request.predictions.append( prediction );
    const auto result = BenchmarkRunner::run( request );
    REQUIRE( result.has_value() );
    REQUIRE( result->status() == BenchmarkRunStatus::Completed );
    CHECK( result->reproducibilityGaps().contains( QStringLiteral( "accelerator_firmware" ) ) );
    CHECK_FALSE( result->reproducibilityComplete() );
}

TEST_CASE( "benchmark service hydration budget counts only new cache admissions [R1-experiment-P3-03]",
           "[experiment][swarm_w4_29]" )
{
    QTemporaryDir dir;
    ExperimentStore store;
    REQUIRE( store.open( dir.filePath( QStringLiteral( "experiments.db" ) ) ) );
    BenchmarkService writer( &store );
    for ( const QString &id : { QStringLiteral( "bench-a" ), QStringLiteral( "bench-b" ) } )
    {
        const BenchmarkDefinition definition = validDefinition( id );
        REQUIRE( writer.publishDefinition( definition ).has_value() );
        BenchmarkResult result = validBenchmarkResult( QStringLiteral( "result-%1" ).arg( id ), id );
        result.setBenchmarkVersion( definition.benchmarkVersion() );
        result.setDefinitionDigest( definition.contentDigest() );
        REQUIRE( writer.recordResult( result ).has_value() );
    }

    BenchmarkService service( &store );
    REQUIRE( service.hydrateFromStore( 10, 1 ).has_value() );
    REQUIRE( service.hydrateFromStore( 10, 1 ).has_value() );
    store.close(); // resultById must now answer from the hydrated cache, not the store fallback.
    // If the second hydrate charged the already cached bench-a row again,
    // the one-row budget would be exhausted before bench-b was admitted.
    CHECK( service.resultById( QStringLiteral( "result-bench-b" ) ).has_value() );
}

TEST_CASE( "benchmark service cache updates after successful store writes [R1-experiment-P3-04]",
           "[experiment][swarm_w4_29]" )
{
    QTemporaryDir dir;
    ExperimentStore store;
    REQUIRE( store.open( dir.filePath( QStringLiteral( "experiments.db" ) ) ) );
    BenchmarkService service( &store );
    BenchmarkResult result = validBenchmarkResult( QStringLiteral( "result-cache" ),
                                                   QStringLiteral( "bench-cache" ) );
    REQUIRE( service.recordResult( result ).has_value() );

    BenchmarkResult conflicting = result;
    conflicting.setDefinitionDigest( QStringLiteral( "different-content" ) );
    CHECK_FALSE( service.recordResult( conflicting ).has_value() );
    const auto cached = service.resultById( result.resultId() );
    REQUIRE( cached.has_value() );
    CHECK( cached->definitionDigest() == QStringLiteral( "digest" ) );
}

TEST_CASE( "paired comparison rejects invalid per-class support [F-S-experiment-01-06]",
           "[experiment][swarm_w4_29]" )
{
    MetricRecord a;
    MetricRecord b;
    a.protocol = validProtocol();
    b.protocol = a.protocol;
    const auto metrics = []( double value, double support ) {
        return QJsonObject{
            { QStringLiteral( "per_class" ),
              QJsonObject{ { QStringLiteral( "water" ),
                             QJsonObject{ { QStringLiteral( "f1" ), value },
                                          { QStringLiteral( "support" ), support } } } } },
        };
    };
    a.metrics = metrics( 0.4, -1.5 );
    b.metrics = metrics( 0.6, 1e300 );
    const PairedRunSummary summary = pairedRunComparison( a, b, nullptr, 1 );
    REQUIRE( summary.deltas.size() == 1 );
    CHECK( summary.deltas.first().supportA == -1 );
    CHECK( summary.deltas.first().supportB == -1 );
    CHECK_FALSE( summary.deltas.first().insufficientSupport );
    CHECK( summary.notes.join( QLatin1Char( '\n' ) ).contains( QStringLiteral( "invalid_support:" ) ) );
}

TEST_CASE( "metric record rejects wrong-typed schema version and metrics members [F-S-experiment-01-04]",
           "[experiment][swarm_w4_29]" )
{
    MetricRecord record;
    record.runId = QStringLiteral( "run" );
    record.protocol = validProtocol();
    record.metrics = QJsonObject{ { QStringLiteral( "accuracy" ), 0.9 } };
    QJsonObject json = record.toJson();
    REQUIRE( MetricRecord::fromJson( json ).has_value() );

    json.insert( QStringLiteral( "metrics" ), QJsonArray{} );
    CHECK_FALSE( MetricRecord::fromJson( json ).has_value() );

    json = record.toJson();
    json.insert( QStringLiteral( "metrics_hash" ), 4.0 );
    CHECK_FALSE( MetricRecord::fromJson( json ).has_value() );

    for ( const QJsonValue &badVersion : { QJsonValue( QStringLiteral( "1" ) ), QJsonValue( 1.5 ) } )
    {
        json = record.toJson();
        json.insert( QStringLiteral( "metrics_schema_version" ), badVersion );
        CHECK_FALSE( MetricRecord::fromJson( json ).has_value() );
    }
}

TEST_CASE( "evaluation protocol validates subset vocabulary [F-S-experiment-01-07]",
           "[experiment][swarm_w4_29]" )
{
    for ( const QString &subset : { QStringLiteral( "train" ), QStringLiteral( "validation" ),
                                    QStringLiteral( "test" ), QStringLiteral( "fold:0" ),
                                    QStringLiteral( "fold:12" ) } )
    {
        EvaluationProtocol protocol = validProtocol();
        protocol.setSubset( subset );
        INFO( subset.toStdString() );
        CHECK( protocol.validate().has_value() );
    }
    for ( const QString &subset : { QStringLiteral( "Test" ), QStringLiteral( "fold:" ),
                                    QStringLiteral( "fold:-1" ), QStringLiteral( "fold:1.5" ),
                                    QStringLiteral( "testing" ) } )
    {
        EvaluationProtocol protocol = validProtocol();
        protocol.setSubset( subset );
        INFO( subset.toStdString() );
        CHECK_FALSE( protocol.validate().has_value() );
    }
}

TEST_CASE( "boundary F-score rejects NaN and oversized tolerance [R1-experiment-P3-07]",
           "[experiment][swarm_w4_29]" )
{
    const QVector<qint64> boundary{ 0, 1 };
    CHECK( boundaryFScore( boundary, boundary, 10, 1.0 ).has_value() );
    CHECK_FALSE( boundaryFScore( boundary, boundary, 10,
                                 std::numeric_limits<double>::quiet_NaN() ).has_value() );
    CHECK_FALSE( boundaryFScore( boundary, boundary, 10,
                                 double( std::numeric_limits<int>::max() ) + 1.0 ).has_value() );
}

TEST_CASE( "evidence completeness includes protocol dimension [F-S-experiment-05-01]",
           "[experiment][swarm_w4_29]" )
{
    ExperimentRun run = storedRun( QStringLiteral( "run-evidence" ) );
    MetricRecord metrics;
    metrics.runId = run.runId();
    metrics.protocol = validProtocol();
    metrics.metricsHash = QStringLiteral( "hash" );

    const auto valid = EvidenceProjector::summarize( { run, metrics } );
    REQUIRE( valid.has_value() );
    CHECK( dimensionPresent( *valid, QStringLiteral( "protocol" ) ) );

    metrics.protocol = EvaluationProtocol{};
    const auto invalid = EvidenceProjector::summarize( { run, metrics } );
    REQUIRE( invalid.has_value() );
    CHECK_FALSE( dimensionPresent( *invalid, QStringLiteral( "protocol" ) ) );
}

TEST_CASE( "run id rejects windows-hostile filenames [F-S-experiment-05-02]",
           "[experiment][swarm_w4_29]" )
{
    CHECK( RunId::fromString( QStringLiteral( "abc" ) ).has_value() );
    CHECK_FALSE( RunId::fromString( QStringLiteral( "abc." ) ).has_value() );
    CHECK_FALSE( RunId::fromString( QStringLiteral( "CON" ) ).has_value() );
    CHECK_FALSE( RunId::fromString( QStringLiteral( "con.txt" ) ).has_value() );
}

TEST_CASE( "result fingerprint is invariant to artifact recording order [F-S-experiment-06-02]",
           "[experiment][swarm_w4_29]" )
{
    const QJsonObject metrics{ { QStringLiteral( "accuracy" ), 0.9 } };
    CHECK( runResultFingerprint( { QStringLiteral( "b" ), QStringLiteral( "a" ) }, metrics ) ==
           runResultFingerprint( { QStringLiteral( "a" ), QStringLiteral( "b" ) }, metrics ) );
}

TEST_CASE( "promotion record criteria round-trips empty object and store refuses torn criteriaJson [F-S-experiment-06-06]",
           "[experiment][swarm_w4_29]" )
{
    PromotionRecord record;
    record.promotionId = QStringLiteral( "promotion" );
    record.runId = QStringLiteral( "run" );
    record.verdict = QStringLiteral( "ineligible" );
    record.decision = QStringLiteral( "pending" );
    record.criteriaJson = QStringLiteral( "{}" );
    const auto roundTrip = PromotionRecord::fromJson( record.toJson() );
    REQUIRE( roundTrip.has_value() );
    CHECK( roundTrip->criteriaJson == QStringLiteral( "{}" ) );
    CHECK( roundTrip.value() == record );

    ExperimentFixture fixture;
    record.criteriaJson = QStringLiteral( "[]" );
    const auto refused = fixture.store.savePromotionRecord( record );
    REQUIRE_FALSE( refused.has_value() );
    CHECK( refused.diagnostics().first().code == QStringLiteral( "experiment.promotion_invalid" ) );
}

TEST_CASE( "promotion evaluation treats empty criteria as an explicit gap [F-S-experiment-07-10]",
           "[experiment][swarm_w4_29]" )
{
    ExperimentFixture fixture;
    ExperimentRun run = storedRun( QStringLiteral( "run-promotion" ) );
    REQUIRE( fixture.store.upsertRun( run ).has_value() );
    MetricRecord metrics;
    metrics.runId = run.runId();
    metrics.protocol = validProtocol();
    metrics.metrics = QJsonObject{ { QStringLiteral( "accuracy" ), 1.0 } };
    REQUIRE( fixture.store.saveMetricRecord( metrics ).has_value() );

    PromotionRequest request;
    request.runId = run.runId();
    const auto evaluation = PromotionEvaluator( fixture.store ).evaluate( request );
    REQUIRE( evaluation.has_value() );
    CHECK( evaluation->missingEvidence.contains( QStringLiteral( "no_criteria" ) ) );
    CHECK_FALSE( evaluation->eligible );
}

TEST_CASE( "repeat classifier computes environment drift once against the first matched run [F-S-experiment-07-06]",
           "[experiment][swarm_w4_29]" )
{
    ExperimentFixture fixture;
    const QDateTime base = QDateTime::fromString( QStringLiteral( "2026-01-01T00:00:00.000Z" ),
                                                  Qt::ISODateWithMs );
    const QJsonObject fields{ { QStringLiteral( "platform" ), QStringLiteral( "same" ) } };
    ExperimentRun first = storedRun( QStringLiteral( "aaaa-first" ), fields, {}, base );
    ExperimentRun second = storedRun( QStringLiteral( "zzzz-second" ),
                                      QJsonObject{ { QStringLiteral( "platform" ), QStringLiteral( "drifted" ) } },
                                      {}, base.addMSecs( 1 ) );
    first.artifacts().clear();
    first.artifacts().append( artifact( QStringLiteral( "same-output" ) ) );
    second.artifacts().clear();
    second.artifacts().append( artifact( QStringLiteral( "same-output" ) ) );
    REQUIRE( fixture.store.upsertRun( first ).has_value() );
    REQUIRE( fixture.store.upsertRun( second ).has_value() );

    RepeatExecutionClassifier classifier( fixture.store );
    const auto verdict = classifier.classify( first.executionIdentity(), QString(), QString(),
                                              RunEnvironment::fromFields( fields ) );
    REQUIRE( verdict.has_value() );
    CHECK( verdict->environmentDriftRunId == first.runId() );
    CHECK( verdict->environmentDrift.isEmpty() );
    CHECK( verdict->toJson().value( QStringLiteral( "environment_drift_run_id" ) ).toString() ==
           first.runId() );
}

TEST_CASE( "replay deviation reports field-level environment drift once [F-S-experiment-07-07/R1-experiment-P3-19]",
           "[experiment][swarm_w4_29]" )
{
    ExperimentFixture fixture;
    QHash<QString, QString> originalVariables;
    originalVariables.insert( QStringLiteral( "LANG" ), QStringLiteral( "C" ) );
    QHash<QString, QString> replayVariables;
    replayVariables.insert( QStringLiteral( "LANG" ), QStringLiteral( "C.UTF-8" ) );
    ExperimentRun original = storedRun(
        QStringLiteral( "run-original" ),
        QJsonObject{ { QStringLiteral( "platform" ), QStringLiteral( "linux" ) } },
        originalVariables );
    ExperimentRun replay = storedRun(
        QStringLiteral( "run-replay" ),
        QJsonObject{ { QStringLiteral( "platform" ), QStringLiteral( "windows" ) } },
        replayVariables );
    original.artifacts().clear();
    original.artifacts().append( artifact( QStringLiteral( "same-output" ) ) );
    replay.artifacts().clear();
    replay.artifacts().append( artifact( QStringLiteral( "same-output" ) ) );
    REQUIRE( fixture.store.upsertRun( original ).has_value() );
    REQUIRE( fixture.store.upsertRun( replay ).has_value() );

    const auto report = ReplayDeviationAnalyzer( fixture.store ).analyze( original.runId(), replay.runId() );
    REQUIRE( report.has_value() );
    CHECK( report->environmentDrift.contains( QStringLiteral( "field:platform" ) ) );
    CHECK( report->environmentDrift.contains( QStringLiteral( "env:LANG" ) ) );
    CHECK_FALSE( report->environmentDrift.contains( QStringLiteral( "fields" ) ) );
    int environmentDeviations = 0;
    for ( const ReplayDeviationEntry &entry : report->deviationDetails )
        if ( entry.dimension == QStringLiteral( "environment" ) )
            ++environmentDeviations;
    CHECK( environmentDeviations == 1 );
}

TEST_CASE( "replay deviation propagates corrupt runs distinctly [R1-experiment-P3-20]",
           "[experiment][swarm_w4_29]" )
{
    ExperimentFixture fixture;
    ExperimentRun original = storedRun( QStringLiteral( "run-corrupt" ) );
    ExperimentRun replay = storedRun( QStringLiteral( "run-readable" ) );
    REQUIRE( fixture.store.upsertRun( original ).has_value() );
    REQUIRE( fixture.store.upsertRun( replay ).has_value() );
    corruptRunJson( fixture.dir.filePath( QStringLiteral( "experiments.db" ) ), original.runId() );

    const auto report = ReplayDeviationAnalyzer( fixture.store ).analyze( original.runId(), replay.runId() );
    REQUIRE_FALSE( report.has_value() );
    CHECK( report.diagnostics().first().code == QStringLiteral( "experiment.run_corrupt" ) );
}

TEST_CASE( "bundle manifest file count includes manifest and checksums [F-S-experiment-07-08]",
           "[experiment][swarm_w4_29]" )
{
    ExperimentFixture fixture;
    DatasetStore datasets;
    REQUIRE( datasets.open( fixture.dir.filePath( QStringLiteral( "datasets.db" ) ) ) );
    ExperimentRun run = storedRun( QStringLiteral( "run-bundle" ) );
    run.setDatasetVersionId( QString() );
    REQUIRE( fixture.store.upsertRun( run ).has_value() );

    ReproductionBundleOptions options;
    options.outputDir = fixture.dir.filePath( QStringLiteral( "bundle" ) );
    const auto report = ReproductionBundleExporter( fixture.store, datasets ).exportRun( run.runId(), options );
    REQUIRE( report.ok );
    const int diskCount = int( QDir( report.bundlePath ).entryList( QDir::Files ).size() );
    const QJsonObject manifest = readJsonFile( QDir( report.bundlePath ).filePath( QStringLiteral( "manifest.json" ) ) );
    CHECK( report.fileCount == diskCount );
    CHECK( manifest.value( QStringLiteral( "file_count" ) ).toInt() == diskCount );

    const QJsonObject provenance = readJsonFile( QDir( report.bundlePath ).filePath( QStringLiteral( "provenance.json" ) ) );
    CHECK( provenance.contains( QStringLiteral( "experiment_source_truncated" ) ) );
    CHECK( provenance.contains( QStringLiteral( "dataset_source_incomplete" ) ) );
}

TEST_CASE( "bundle export separates degradation warnings from hard errors [R1-experiment-P3-22/F-S-experiment-07-09]",
           "[experiment][swarm_w4_29]" )
{
    ExperimentFixture fixture;
    DatasetStore datasets;
    REQUIRE( datasets.open( fixture.dir.filePath( QStringLiteral( "datasets.db" ) ) ) );
    ExperimentRun run = storedRun( QStringLiteral( "run-degraded-bundle" ) );
    run.setDatasetVersionId( QString() );
    REQUIRE( fixture.store.upsertRun( run ).has_value() );
    datasets.close();

    ReproductionBundleOptions options;
    options.outputDir = fixture.dir.filePath( QStringLiteral( "degraded-bundle" ) );
    const auto report = ReproductionBundleExporter( fixture.store, datasets ).exportRun( run.runId(), options );
    REQUIRE( report.ok );
    CHECK( report.errors.isEmpty() );
    CHECK( report.warnings.join( QLatin1Char( '\n' ) ).contains( QStringLiteral( "dataset lineage feed" ) ) );
    const QJsonObject provenance = readJsonFile( QDir( report.bundlePath ).filePath( QStringLiteral( "provenance.json" ) ) );
    CHECK( provenance.value( QStringLiteral( "dataset_source_incomplete" ) ).toBool() );

    // Portable mode is implemented now (capped payload copy into data/), so
    // the historical typed refusal is gone: exporting this payload-less run in
    // portable mode succeeds without hard errors.
    ReproductionBundleOptions portable;
    portable.outputDir = fixture.dir.filePath( QStringLiteral( "portable-bundle" ) );
    portable.mode = ReproductionBundleOptions::Mode::Portable;
    const auto portableReport = ReproductionBundleExporter( fixture.store, datasets ).exportRun( run.runId(), portable );
    CHECK( portableReport.errors.isEmpty() );
    CHECK( portableReport.ok );

    // The hard-error channel itself is pinned through a missing run: a typed
    // failure must land in errors AND in the warnings superset, nothing else.
    const auto missing = ReproductionBundleExporter( fixture.store, datasets ).exportRun( QStringLiteral( "run-does-not-exist" ), portable );
    REQUIRE_FALSE( missing.ok );
    CHECK_FALSE( missing.errors.isEmpty() );
    CHECK( missing.warnings.size() == missing.errors.size() );
}

TEST_CASE( "stale reconciliation reports unknown checkpoint states without writing [F-S-experiment-08-01]",
           "[experiment][swarm_w4_29]" )
{
    ExperimentFixture fixture;
    ExperimentRunBridge bridge( fixture.store );
    REQUIRE( bridge.ensureExperiment( QStringLiteral( "exp-w4-29" ), QStringLiteral( "W4-29" ) ).has_value() );
    ExecutionEvent start;
    start.executionRef = QStringLiteral( "execution-unknown" );
    start.workflowId = QStringLiteral( "workflow" );
    start.state = QStringLiteral( "Running" );
    REQUIRE( bridge.handleExecutionEvent( start ).has_value() );
    const QString runId = bridge.runIdForExecution( start.executionRef );
    REQUIRE( fixture.store.runById( runId )->status() == RunStatus::Running );

    auto lookup = [&]( const QString &ref ) -> std::optional<ExecutionEvidence> {
        return ExecutionEvidence{ ref, QStringLiteral( "FutureState" ), true, false };
    };
    const auto decisions = bridge.reconcileStale( {}, lookup );
    REQUIRE( decisions.size() == 1 );
    CHECK( decisions.first().action == QStringLiteral( "report" ) );
    CHECK( decisions.first().detail.contains( QStringLiteral( "unknown checkpoint state" ) ) );
    CHECK( fixture.store.runById( runId )->status() == RunStatus::Running );
}

TEST_CASE( "stale reconciliation reports recognized non-terminal checkpoints as interrupted [F-S-experiment-08-01]",
           "[experiment][swarm_w4_29]" )
{
    ExperimentFixture fixture;
    ExperimentRunBridge bridge( fixture.store );
    REQUIRE( bridge.ensureExperiment( QStringLiteral( "exp-w4-29" ), QStringLiteral( "W4-29" ) ).has_value() );
    ExecutionEvent start;
    start.executionRef = QStringLiteral( "execution-running" );
    start.workflowId = QStringLiteral( "workflow" );
    start.state = QStringLiteral( "Running" );
    REQUIRE( bridge.handleExecutionEvent( start ).has_value() );
    const QString runId = bridge.runIdForExecution( start.executionRef );

    auto lookup = [&]( const QString &ref ) -> std::optional<ExecutionEvidence> {
        return ExecutionEvidence{ ref, QStringLiteral( "Ready" ), true, false };
    };
    const auto decisions = bridge.reconcileStale( {}, lookup );
    REQUIRE( decisions.size() == 1 );
    CHECK( decisions.first().action == QStringLiteral( "interrupted" ) );
    CHECK( fixture.store.runById( runId )->status() == RunStatus::Interrupted );
}

TEST_CASE( "stale scan failure is disclosed instead of silently truncated [R1-experiment-P3-11]",
           "[experiment][swarm_w4_29]" )
{
    ExperimentFixture fixture;
    fixture.store.close();
    const auto scan = fixture.recorder.reconcileStaleRunsDetailed( {} );
    REQUIRE_FALSE( scan.has_value() );
    CHECK( scan.diagnostics().first().code == QStringLiteral( "experiment.store_closed" ) );

    ExperimentRunBridge bridge( fixture.store );
    const auto decisions = bridge.reconcileStale( {}, {} );
    REQUIRE( decisions.size() == 1 );
    CHECK( decisions.first().scanFailed );
    CHECK( decisions.first().action == QStringLiteral( "report" ) );
}
