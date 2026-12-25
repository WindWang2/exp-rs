// test_experiment_benchmark_r4.cpp — Track 11 (R4) regressions for the
// benchmark runner input contract (#1333 item 2): duplicate truth/prediction
// rows used to re-weight every derived metric silently; the runner now
// refuses them by typed code. The truth source for the control case is a
// hand-computed confusion matrix (exact known-answer, no floats beyond the
// 1e-12 guard used across the experiment suites).
#include <QJsonObject>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "experiment/benchmark_definition.h"
#include "experiment/benchmark_runner.h"

#include <QStringList>

using namespace sicnu::experiment;
using namespace sicnu::dataset;

namespace
{

BenchmarkDefinition makeDefinition()
{
    BenchmarkDefinition def;
    def.setBenchmarkId( QStringLiteral( "bench-r4-dup" ) );
    def.setBenchmarkVersion( 1 );
    def.setName( QStringLiteral( "R4 duplicate-row contract" ) );
    def.setTaskFamily( BenchmarkTaskFamily::Classification );
    def.setDatasetVersionId( QStringLiteral( "11111111-1111-4111-8111-111111111111" ) );
    def.setSplitManifestId( QStringLiteral( "22222222-2222-4222-8222-222222222222" ) );
    def.setLabelSchemaId( QStringLiteral( "lc" ) );
    def.setLabelSchemaVersion( 1 );
    def.metricNames() = QStringList{ QStringLiteral( "overall_accuracy" ) };
    def.protocol().setDatasetVersionId( def.datasetVersionId() );
    def.protocol().setSplitManifestId( def.splitManifestId() );
    def.protocol().setSubset( QStringLiteral( "test" ) );
    def.setRefusePseudoLabelsInTest( false );
    def.setSeedPolicy( 42 );
    return def;
}

BenchmarkTruth truthRow( const QString &id, const QString &label )
{
    BenchmarkTruth truth;
    truth.sampleId = id;
    truth.truthClass = label;
    truth.labelSource = AnnotationSourceType::Human;
    return truth;
}

BenchmarkPrediction predictionRow( const QString &id, const QString &label )
{
    BenchmarkPrediction prediction;
    prediction.sampleId = id;
    prediction.predictedClass = label;
    return prediction;
}

} // namespace

TEST_CASE( "duplicate truth rows are refused by typed code (r4)",
           "[experiment][benchmark][r4]" )
{
    BenchmarkRunRequest request;
    request.definition = makeDefinition();
    request.modelId = QStringLiteral( "model-a" );
    request.truths.append( truthRow( QStringLiteral( "s1" ), QStringLiteral( "water" ) ) );
    request.truths.append( truthRow( QStringLiteral( "s2" ), QStringLiteral( "land" ) ) );
    // The poisoned row: s1 appears twice with a DIFFERENT label — pre-fix,
    // the last row silently won and the metric was computed against it.
    request.truths.append( truthRow( QStringLiteral( "s1" ), QStringLiteral( "land" ) ) );
    request.predictions.append( predictionRow( QStringLiteral( "s1" ), QStringLiteral( "water" ) ) );
    request.predictions.append( predictionRow( QStringLiteral( "s2" ), QStringLiteral( "land" ) ) );

    const auto result = BenchmarkRunner::run( request );
    REQUIRE( result.has_value() );
    CHECK( result->status() == BenchmarkRunStatus::Failed );
    CHECK( result->failureCode() ==
           QStringLiteral( "experiment.benchmark_duplicate_sample" ) );
    CHECK( result->failureMessage().contains( QStringLiteral( "s1" ) ) );
}

TEST_CASE( "duplicate prediction rows are refused by typed code (r4)",
           "[experiment][benchmark][r4]" )
{
    BenchmarkRunRequest request;
    request.definition = makeDefinition();
    request.modelId = QStringLiteral( "model-a" );
    request.truths.append( truthRow( QStringLiteral( "s1" ), QStringLiteral( "water" ) ) );
    request.truths.append( truthRow( QStringLiteral( "s2" ), QStringLiteral( "land" ) ) );
    request.predictions.append( predictionRow( QStringLiteral( "s1" ), QStringLiteral( "water" ) ) );
    // The poisoned row: predicting s1 twice would count its cell twice in
    // the confusion matrix — a silent weight of 2 on one sample.
    request.predictions.append( predictionRow( QStringLiteral( "s1" ), QStringLiteral( "water" ) ) );

    const auto result = BenchmarkRunner::run( request );
    REQUIRE( result.has_value() );
    CHECK( result->status() == BenchmarkRunStatus::Failed );
    CHECK( result->failureCode() ==
           QStringLiteral( "experiment.benchmark_duplicate_sample" ) );
}

TEST_CASE( "distinct rows still evaluate to the exact known answer (r4 control)",
           "[experiment][benchmark][r4]" )
{
    BenchmarkRunRequest request;
    request.definition = makeDefinition();
    request.modelId = QStringLiteral( "model-a" );
    for ( const char *id : { "s1", "s2", "s3", "s4" } )
        request.truths.append(
            truthRow( QString::fromUtf8( id ),
                      QString::fromUtf8( id ) == QLatin1String( "s4" ) ? QStringLiteral( "land" )
                                                                       : QStringLiteral( "water" ) ) );
    for ( const char *id : { "s1", "s2", "s3" } )
        request.predictions.append( predictionRow( QString::fromUtf8( id ),
                                                   QStringLiteral( "water" ) ) );
    request.predictions.append( predictionRow( QStringLiteral( "s4" ), QStringLiteral( "water" ) ) );

    const auto result = BenchmarkRunner::run( request );
    REQUIRE( result.has_value() );
    CHECK( result->status() == BenchmarkRunStatus::Completed );
    bool sawOa = false;
    for ( const MetricResult &metric : result->metrics() )
    {
        if ( metric.name == QLatin1String( "overall_accuracy" ) )
        {
            sawOa = true;
            CHECK( metric.value == Catch::Approx( 0.75 ).epsilon( 1e-12 ) );
        }
    }
    CHECK( sawOa );
}

TEST_CASE( "missing predictions extend the accuracy denominator (#2785)",
           "[experiment][benchmark][r4]" )
{
    // 100 truths but only ONE prediction row, and it is correct: before the
    // fix the headline accuracy read 1.0 because the denominator counted
    // only scored rows — a model missing 99% of the truth could top the
    // ranking. The evaluatable-but-unpredicted rows now extend the
    // denominator like abstentions do.
    BenchmarkRunRequest request;
    request.definition = makeDefinition();
    request.definition.metricNames() = QStringList{ QStringLiteral( "overall_accuracy" ),
                                                    QStringLiteral( "accuracy_scored_only" ) };
    request.modelId = QStringLiteral( "model-a" );
    for ( int i = 0; i < 100; ++i )
        request.truths.append( truthRow( QStringLiteral( "s%1" ).arg( i ),
                                         QStringLiteral( "water" ) ) );
    request.predictions.append( predictionRow( QStringLiteral( "s0" ),
                                               QStringLiteral( "water" ) ) );

    const auto result = BenchmarkRunner::run( request );
    REQUIRE( result.has_value() );
    CHECK( result->status() == BenchmarkRunStatus::Completed );
    bool sawOa = false;
    bool sawScoredOnly = false;
    for ( const MetricResult &metric : result->metrics() )
    {
        if ( metric.name == QLatin1String( "overall_accuracy" ) )
        {
            sawOa = true;
            CHECK( metric.value == Catch::Approx( 0.01 ).epsilon( 1e-12 ) );
        }
        if ( metric.name == QLatin1String( "accuracy_scored_only" ) )
        {
            sawScoredOnly = true;
            // The scored-only control still reports the 1/1 perfect slice —
            // the two views of the run are both honest and now distinct.
            CHECK( metric.value == Catch::Approx( 1.0 ).epsilon( 1e-12 ) );
        }
    }
    CHECK( sawOa );
    CHECK( sawScoredOnly );
}

TEST_CASE( "benchmark coverage record exposes a low match rate instead of"
           " silently completing (#1582)",
           "[experiment][benchmark][r4]" )
{
    // #1582 - the classification path used to drop unmatched rows with bare
    // `continue`s and the stored record carried neither the input scale nor
    // any skip count, so a run that matched 5 of 10000 samples looked exactly
    // like a full evaluation once persisted. The coverage block in
    // raw_metrics now names the gap.
    BenchmarkRunRequest request;
    request.definition = makeDefinition();
    request.modelId = QStringLiteral( "model-a" );
    constexpr int kSamples = 10000;
    for ( int i = 0; i < kSamples; ++i )
    {
        request.truths.append(
            truthRow( QStringLiteral( "s%1" ).arg( i ),
                      i % 2 == 0 ? QStringLiteral( "water" ) : QStringLiteral( "land" ) ) );
    }
    // Only the first five predictions share a sample id with the truth set.
    for ( int i = 0; i < kSamples; ++i )
    {
        const QString id =
            i < 5 ? QStringLiteral( "s%1" ).arg( i ) : QStringLiteral( "p%1" ).arg( i );
        request.predictions.append( predictionRow( id, QStringLiteral( "water" ) ) );
    }

    const auto result = BenchmarkRunner::run( request );
    REQUIRE( result.has_value() );
    CHECK( result->status() == BenchmarkRunStatus::Completed );

    const QJsonObject coverage =
        result->rawMetrics().value( QStringLiteral( "coverage" ) ).toObject();
    REQUIRE_FALSE( coverage.isEmpty() );
    CHECK( coverage.value( QStringLiteral( "truth_rows" ) ).toInteger() == kSamples );
    CHECK( coverage.value( QStringLiteral( "prediction_rows" ) ).toInteger() == kSamples );
    CHECK( coverage.value( QStringLiteral( "matched_samples" ) ).toInteger() == 5 );
    CHECK( coverage.value( QStringLiteral( "unmatched_prediction_rows" ) ).toInteger() ==
           kSamples - 5 );
    CHECK( coverage.value( QStringLiteral( "unmatched_truth_rows" ) ).toInteger() ==
           kSamples - 5 );
    CHECK( coverage.value( QStringLiteral( "predictions_without_truth_row" ) ).toInteger() ==
           kSamples - 5 );
}

TEST_CASE( "benchmark coverage record names every skip reason and sums to"
           " unmatched_prediction_rows (#1582)",
           "[experiment][benchmark][r4]" )
{
    // #1582 - each former bare `continue` now has its own counter, and the
    // per-reason counts, including explicit abstentions, must partition
    // the unmatched prediction rows exactly: a future edit that renames a key, drops a counter, or double-counts a
    // row fails here instead of silently shrinking the record.
    BenchmarkRunRequest request;
    request.definition = makeDefinition();
    request.definition.protocol().ignoreLabels().append( QStringLiteral( "water" ) );
    request.modelId = QStringLiteral( "model-a" );
    request.truths.append( truthRow( QStringLiteral( "m1" ), QStringLiteral( "land" ) ) );
    request.truths.append( truthRow( QStringLiteral( "m2" ), QStringLiteral( "land" ) ) );
    // Truth row with no class: never enters the label index.
    request.truths.append( truthRow( QStringLiteral( "u1" ), QString() ) );
    // Truth class on the protocol ignore list.
    request.truths.append( truthRow( QStringLiteral( "ig1" ), QStringLiteral( "water" ) ) );
    // A scored-eligible truth row whose prediction names a class outside the
    // truth vocabulary exercises the unknown-predicted-label branch.
    request.truths.append( truthRow( QStringLiteral( "x1" ), QStringLiteral( "land" ) ) );
    request.predictions.append(
        predictionRow( QStringLiteral( "m1" ), QStringLiteral( "land" ) ) );
    // Prediction with no truth row at all.
    request.predictions.append(
        predictionRow( QStringLiteral( "zz" ), QStringLiteral( "land" ) ) );
    // Prediction whose truth row carries no class → unknown truth label.
    request.predictions.append(
        predictionRow( QStringLiteral( "u1" ), QStringLiteral( "land" ) ) );
    // Prediction with no class of its own is an explicit abstention (#1787).
    request.predictions.append( predictionRow( QStringLiteral( "m2" ), QString() ) );
    // Truth class on the protocol ignore list → skipped by ignore labels.
    request.predictions.append(
        predictionRow( QStringLiteral( "ig1" ), QStringLiteral( "land" ) ) );
    // Predicted class absent from every truth label → unknown predicted label.
    request.predictions.append(
        predictionRow( QStringLiteral( "x1" ), QStringLiteral( "forest" ) ) );

    const auto result = BenchmarkRunner::run( request );
    REQUIRE( result.has_value() );
    CHECK( result->status() == BenchmarkRunStatus::Completed );

    const QJsonObject coverage =
        result->rawMetrics().value( QStringLiteral( "coverage" ) ).toObject();
    REQUIRE_FALSE( coverage.isEmpty() );
    CHECK( coverage.value( QStringLiteral( "truth_rows" ) ).toInteger() == 5 );
    CHECK( coverage.value( QStringLiteral( "prediction_rows" ) ).toInteger() == 6 );
    CHECK( coverage.value( QStringLiteral( "matched_samples" ) ).toInteger() == 1 );
    CHECK( coverage.value( QStringLiteral( "predictions_without_truth_row" ) ).toInteger() ==
           1 );
    CHECK( coverage.value( QStringLiteral( "predictions_with_unknown_truth_label" ) )
               .toInteger() == 1 );
    CHECK( coverage.value( QStringLiteral( "predictions_with_unknown_predicted_label" ) )
               .toInteger() == 1 );
    CHECK( coverage.value( QStringLiteral( "predictions_abstained" ) ).toInteger() == 1 );
    CHECK( coverage.value( QStringLiteral( "predictions_skipped_by_ignore_labels" ) )
               .toInteger() == 1 );
    CHECK( coverage.value( QStringLiteral( "unmatched_truth_rows" ) ).toInteger() == 4 );

    // One correct prediction and one abstention: the ignored/missing-label
    // rows stay excluded, while abstention still costs headline accuracy.
    REQUIRE( result->metrics().size() == 1 );
    CHECK( result->metrics().front().name == QLatin1String( "overall_accuracy" ) );
    CHECK( result->metrics().front().value == Catch::Approx( 0.5 ) );

    // Invariant: all five named reasons partition the unmatched predictions.
    const qint64 namedSkips =
        coverage.value( QStringLiteral( "predictions_without_truth_row" ) ).toInteger() +
        coverage.value( QStringLiteral( "predictions_with_unknown_truth_label" ) )
            .toInteger() +
        coverage.value( QStringLiteral( "predictions_with_unknown_predicted_label" ) )
            .toInteger() +
        coverage.value( QStringLiteral( "predictions_skipped_by_ignore_labels" ) )
            .toInteger() +
        coverage.value( QStringLiteral( "predictions_abstained" ) ).toInteger();
    CHECK( namedSkips ==
           coverage.value( QStringLiteral( "unmatched_prediction_rows" ) ).toInteger() );
}

TEST_CASE( "missing predictions count in the headline denominator (_ocr_p1_2785)",
           "[experiment][benchmark][ocr_p1_2785]" )
{
    // #2785: with 100 truth rows and one correct prediction the run used to
    // complete with accuracy 1.0 — the 99 evaluable-but-unanswered truth
    // rows were excluded from the headline denominator and survived only as
    // a coverage count. Missing predictions are wrong answers: the model
    // that answers a sliver of the truth set scores that sliver.
    BenchmarkRunRequest request;
    request.definition = makeDefinition();
    request.modelId = QStringLiteral( "model-a" );
    constexpr int kSamples = 100;
    for ( int i = 0; i < kSamples; ++i )
        request.truths.append( truthRow( QStringLiteral( "s%1" ).arg( i ),
                                         QStringLiteral( "water" ) ) );
    request.predictions.append(
        predictionRow( QStringLiteral( "s0" ), QStringLiteral( "water" ) ) );

    const auto result = BenchmarkRunner::run( request );
    REQUIRE( result.has_value() );
    CHECK( result->status() == BenchmarkRunStatus::Completed );
    bool sawOa = false;
    for ( const MetricResult &metric : result->metrics() )
    {
        if ( metric.name == QLatin1String( "overall_accuracy" ) )
        {
            sawOa = true;
            CHECK( metric.value == Catch::Approx( 0.01 ).epsilon( 1e-12 ) );
            CHECK( metric.support == kSamples );
        }
    }
    CHECK( sawOa );
}

TEST_CASE( "benchmark abstentions count once and ignore labels stay out of denominator (_ocr_p1_2785)",
           "[experiment][benchmark][ocr_p1_2785]" )
{
    // R2-06/R3-04: an abstained prediction on an evaluable truth row used to
    // land BOTH in `abstentions` and in `truthRowsWithoutMatrixCell`, so the
    // denominator counted it twice (50 correct + 50 abstained scored 0.333
    // with support 150 instead of 0.5 with support 100).
    BenchmarkRunRequest abstainReq;
    abstainReq.definition = makeDefinition();
    abstainReq.modelId = QStringLiteral( "model-a" );
    for ( int i = 0; i < 100; ++i )
    {
        abstainReq.truths.append(
            truthRow( QStringLiteral( "s%1" ).arg( i ), QStringLiteral( "water" ) ) );
        abstainReq.predictions.append( predictionRow(
            QStringLiteral( "s%1" ).arg( i ),
            i < 50 ? QStringLiteral( "water" ) : QString() ) );
    }
    const auto abstainRes = BenchmarkRunner::run( abstainReq );
    REQUIRE( abstainRes.has_value() );
    REQUIRE( abstainRes->status() == BenchmarkRunStatus::Completed );
    bool sawAbstainOa = false;
    for ( const MetricResult &metric : abstainRes->metrics() )
    {
        if ( metric.name == QLatin1String( "overall_accuracy" ) )
        {
            sawAbstainOa = true;
            CHECK( metric.value == Catch::Approx( 0.5 ).epsilon( 1e-12 ) );
            CHECK( metric.support == 100 );
        }
    }
    CHECK( sawAbstainOa );

    // Truth rows on the ignore list stay out of every metric denominator
    // (evaluation.h:216), even when they have no prediction row at all.
    BenchmarkRunRequest ignoreReq;
    ignoreReq.definition = makeDefinition();
    ignoreReq.definition.protocol().ignoreLabels().append( QStringLiteral( "water" ) );
    ignoreReq.modelId = QStringLiteral( "model-a" );
    for ( int i = 0; i < 10; ++i )
        ignoreReq.truths.append(
            truthRow( QStringLiteral( "w%1" ).arg( i ), QStringLiteral( "water" ) ) );
    for ( int i = 0; i < 20; ++i )
    {
        ignoreReq.truths.append(
            truthRow( QStringLiteral( "l%1" ).arg( i ), QStringLiteral( "land" ) ) );
        if ( i < 10 )
            ignoreReq.predictions.append( predictionRow(
                QStringLiteral( "l%1" ).arg( i ), QStringLiteral( "land" ) ) );
    }
    const auto ignoreRes = BenchmarkRunner::run( ignoreReq );
    REQUIRE( ignoreRes.has_value() );
    REQUIRE( ignoreRes->status() == BenchmarkRunStatus::Completed );
    bool sawIgnoreOa = false;
    for ( const MetricResult &metric : ignoreRes->metrics() )
    {
        if ( metric.name == QLatin1String( "overall_accuracy" ) )
        {
            sawIgnoreOa = true;
            CHECK( metric.value == Catch::Approx( 0.5 ).epsilon( 1e-12 ) );
            CHECK( metric.support == 20 );
        }
    }
    CHECK( sawIgnoreOa );
}
