// benchmark_runner.cpp — headless benchmark execution.
#include "benchmark_runner.h"

#include "../dataset/dataset_store.h"
#include "../dataset/split.h"

#include <QHash>
#include <QJsonArray>
#include <QSet>
#include <QUuid>

namespace sicnu::experiment
{

QString benchmarkRunStatusToString( BenchmarkRunStatus status )
{
    switch ( status )
    {
        case BenchmarkRunStatus::Completed:
            return QStringLiteral( "completed" );
        case BenchmarkRunStatus::Failed:
            return QStringLiteral( "failed" );
        case BenchmarkRunStatus::Aborted:
            return QStringLiteral( "aborted" );
    }
    return QStringLiteral( "failed" );
}

QJsonObject BenchmarkResult::toJson() const
{
    QJsonObject json;
    json.insert( QStringLiteral( "schema_version" ), kBenchmarkResultSerializationVersion );
    json.insert( QStringLiteral( "result_id" ), m_resultId );
    json.insert( QStringLiteral( "benchmark_id" ), m_benchmarkId );
    json.insert( QStringLiteral( "benchmark_version" ), qint64( m_benchmarkVersion ) );
    json.insert( QStringLiteral( "definition_digest" ), m_definitionDigest );
    json.insert( QStringLiteral( "status" ), benchmarkRunStatusToString( m_status ) );
    if ( !m_failureCode.isEmpty() )
        json.insert( QStringLiteral( "failure_code" ), m_failureCode );
    if ( !m_failureMessage.isEmpty() )
        json.insert( QStringLiteral( "failure_message" ), m_failureMessage );
    json.insert( QStringLiteral( "dataset_version_id" ), m_datasetVersionId );
    json.insert( QStringLiteral( "split_manifest_id" ), m_splitManifestId );
    if ( !m_modelId.isEmpty() )
        json.insert( QStringLiteral( "model_id" ), m_modelId );
    if ( !m_modelDigest.isEmpty() )
        json.insert( QStringLiteral( "model_digest" ), m_modelDigest );
    // EN-26-F14: QJson numbers are signed 64-bit, so a seed with the top bit
    // set would persist as a negative "seed" that fromJson (rightly) refuses.
    // seed_hex is the lossless carrier (split.cpp's convention); "seed" stays
    // as the two's-complement projection for readers that predate it.
    json.insert( QStringLiteral( "seed" ), qint64( m_seed ) );
    json.insert( QStringLiteral( "seed_hex" ), QString::number( m_seed, 16 ) );
    if ( !m_softwareRevision.isEmpty() )
        json.insert( QStringLiteral( "software_revision" ), m_softwareRevision );
    if ( !m_experimentRunId.isEmpty() )
        json.insert( QStringLiteral( "experiment_run_id" ), m_experimentRunId );
    json.insert( QStringLiteral( "reproducibility_complete" ), m_reproducibilityComplete );
    if ( !m_reproducibilityGaps.isEmpty() )
        json.insert( QStringLiteral( "reproducibility_gaps" ),
                     QJsonArray::fromStringList( m_reproducibilityGaps ) );
    QJsonArray metrics;
    for ( const MetricResult &metric : m_metrics )
        metrics.append( metric.toJson() );
    json.insert( QStringLiteral( "metrics" ), metrics );
    if ( !m_rawMetrics.isEmpty() )
        json.insert( QStringLiteral( "raw_metrics" ), m_rawMetrics );
    json.insert( QStringLiteral( "protocol" ), m_protocol.toJson() );
    return json;
}

namespace
{
BenchmarkRunStatus statusFromString( const QString &text )
{
    if ( text == QLatin1String( "completed" ) )
        return BenchmarkRunStatus::Completed;
    if ( text == QLatin1String( "aborted" ) )
        return BenchmarkRunStatus::Aborted;
    return BenchmarkRunStatus::Failed;
}
} // namespace

Result<BenchmarkResult> BenchmarkResult::fromJson( const QJsonObject &json )
{
    using ResultT = Result<BenchmarkResult>;
    if ( json.value( QStringLiteral( "schema_version" ) ).toInt() !=
         kBenchmarkResultSerializationVersion )
    {
        return ResultT::failure( Diagnostic{
            QStringLiteral( "experiment.benchmark_result_version" ),
            QStringLiteral( "unsupported benchmark result schema_version" ),
            DiagnosticSeverity::Error,
        } );
    }
    BenchmarkResult result;
    result.setResultId( json.value( QStringLiteral( "result_id" ) ).toString() );
    result.setBenchmarkId( json.value( QStringLiteral( "benchmark_id" ) ).toString() );
    // A negative stored version wraps through quint64 and defeats id/version
    // comparability — clamp like benchmark_definition.cpp does.
    result.setBenchmarkVersion( quint64( qMax<qint64>(
        0, json.value( QStringLiteral( "benchmark_version" ) ).toInteger( 0 ) ) ) );
    result.setDefinitionDigest( json.value( QStringLiteral( "definition_digest" ) ).toString() );
    result.setStatus( statusFromString( json.value( QStringLiteral( "status" ) ).toString() ) );
    result.setFailureCode( json.value( QStringLiteral( "failure_code" ) ).toString() );
    result.setFailureMessage( json.value( QStringLiteral( "failure_message" ) ).toString() );
    result.setDatasetVersionId( json.value( QStringLiteral( "dataset_version_id" ) ).toString() );
    result.setSplitManifestId( json.value( QStringLiteral( "split_manifest_id" ) ).toString() );
    result.setModelId( json.value( QStringLiteral( "model_id" ) ).toString() );
    result.setModelDigest( json.value( QStringLiteral( "model_digest" ) ).toString() );
    // EN-26-F14: a persisted negative seed ("seed": -1) wraps into 2^64-1
    // on the quint64 encode — refuse the round-trip instead of fabricating
    // an absurd seed. toJson() carries the lossless seed_hex alongside; a
    // seed with the top bit set (whose "seed" projection is negative) only
    // reads back through it, so a bare negative number stays what it is:
    // not a seed this writer ever produced without its hex twin.
    if ( json.contains( QStringLiteral( "seed_hex" ) ) )
    {
        const QJsonValue seedHexValue = json.value( QStringLiteral( "seed_hex" ) );
        bool hexOk = false;
        const quint64 seed = seedHexValue.isString()
                                 ? seedHexValue.toString().toULongLong( &hexOk, 16 )
                                 : quint64( 0 );
        if ( !hexOk )
        {
            return ResultT::failure( Diagnostic{
                QStringLiteral( "experiment.benchmark_result_invalid" ),
                QStringLiteral( "seed_hex must be a hexadecimal seed" ),
                DiagnosticSeverity::Error,
            } );
        }
        result.setSeed( seed );
    }
    else
    {
        const qint64 seedRaw = json.value( QStringLiteral( "seed" ) ).toInteger( 0 );
        if ( seedRaw < 0 )
        {
            return ResultT::failure( Diagnostic{
                QStringLiteral( "experiment.benchmark_result_invalid" ),
                QStringLiteral( "seed must be a non-negative integer" ),
                DiagnosticSeverity::Error,
            } );
        }
        result.setSeed( quint64( seedRaw ) );
    }
    result.setSoftwareRevision( json.value( QStringLiteral( "software_revision" ) ).toString() );
    result.setExperimentRunId( json.value( QStringLiteral( "experiment_run_id" ) ).toString() );
    result.setReproducibilityComplete(
        json.value( QStringLiteral( "reproducibility_complete" ) ).toBool() );
    for ( const auto &gap : json.value( QStringLiteral( "reproducibility_gaps" ) ).toArray() )
        result.reproducibilityGaps().append( gap.toString() );
    // #R33-T04/WP16: metric admission failure propagates like the protocol
    // block below — a torn metric (missing/wrong-typed value) must never
    // re-enter comparisons as a silent value=0.0.
    for ( const auto &metric : json.value( QStringLiteral( "metrics" ) ).toArray() )
    {
        const auto parsed = MetricResult::fromJson( metric.toObject() );
        if ( !parsed )
            return ResultT::failure( parsed.diagnostics() );
        result.metrics().append( parsed.value() );
    }
    result.setRawMetrics( json.value( QStringLiteral( "raw_metrics" ) ).toObject() );
    // Protocol parse failure propagates like its siblings (MetricRecord,
    // BenchmarkDefinition): a torn or hostile protocol block must not come
    // back as a default-constructed protocol — that would slip fabricated
    // evaluation semantics (IoU 0.5 / subset "test" / macro) past the
    // store's fail-closed read gates into comparisons.
    const auto protocol =
        EvaluationProtocol::fromJson( json.value( QStringLiteral( "protocol" ) ).toObject() );
    if ( !protocol )
        return ResultT::failure( protocol.diagnostics() );
    result.setProtocol( protocol.value() );
    if ( result.resultId().isEmpty() || result.benchmarkId().isEmpty() )
    {
        return ResultT::failure( Diagnostic{
            QStringLiteral( "experiment.benchmark_result_invalid" ),
            QStringLiteral( "result_id and benchmark_id are required" ),
            DiagnosticSeverity::Error,
        } );
    }
    return ResultT::success( result );
}

QVector<MetricResult> metricResultsFromConfusion( const ConfusionMatrix &matrix,
                                                  const QStringList &metricNames,
                                                  const QString &scope,
                                                  qint64 abstentions,
                                                  qint64 missingPredictions )
{
    QVector<MetricResult> out;
    const QString defVer = QStringLiteral( "exp-rs.evaluation/1" );
    auto add = [&]( const QString &name, double value, qint64 support = -1,
                    const QString &classCode = QString() ) {
        if ( !metricNames.contains( name ) )
            return;
        MetricResult metric;
        metric.name = name;
        metric.definitionVersion = defVer;
        metric.value = value;
        metric.scope = classCode.isEmpty() ? scope : QStringLiteral( "class:%1" ).arg( classCode );
        metric.classCode = classCode;
        metric.support = support;
        out.append( metric );
    };

    // #1787 (WE-33): headline accuracy counts abstentions as wrong. The
    // diagonal stays matrix-pure (per-class metrics are untouched); the
    // DENOMINATOR grows by the abstained predictions, so a model that
    // answers nothing scores ~0 instead of the scored-only fraction.
    // #2785: unmatched EVALUABLE truth rows (passed as abstentions +
    // non-abstention missingPredictions) count as wrong too — without them
    // a model answering 1 of 100 truth rows correctly scored 1.0.
    const qint64 scored = matrix.total();
    const qint64 denominator = scored + abstentions + missingPredictions;
    const double headlineAccuracy =
        denominator > 0 ? matrix.overallAccuracy() * double( scored ) / double( denominator )
                        : 0.0;
    add( QStringLiteral( "overall_accuracy" ), headlineAccuracy, denominator );
    add( QStringLiteral( "oa" ), headlineAccuracy, denominator );
    add( QStringLiteral( "accuracy_scored_only" ), matrix.overallAccuracy(), scored );
    add( QStringLiteral( "kappa" ), matrix.kappa(), matrix.total() );
    add( QStringLiteral( "macro_f1" ), matrix.macroF1() );
    add( QStringLiteral( "macro_precision" ), matrix.macroPrecision() );
    add( QStringLiteral( "macro_recall" ), matrix.macroRecall() );
    add( QStringLiteral( "macro_iou" ), matrix.macroIoU() );
    add( QStringLiteral( "weighted_f1" ), matrix.weightedF1() );
    add( QStringLiteral( "mcc" ), matrix.mcc() );

    if ( metricNames.contains( QStringLiteral( "per_class_f1" ) ) ||
         metricNames.contains( QStringLiteral( "per_class_iou" ) ) )
    {
        for ( qint64 i = 0; i < matrix.size(); ++i )
        {
            const auto pc = matrix.perClass( i );
            if ( metricNames.contains( QStringLiteral( "per_class_f1" ) ) )
                add( QStringLiteral( "per_class_f1" ), pc.f1, pc.support, pc.label );
            if ( metricNames.contains( QStringLiteral( "per_class_iou" ) ) )
                add( QStringLiteral( "per_class_iou" ), pc.iou, pc.support, pc.label );
        }
    }
    return out;
}

namespace
{

bool isPseudoLike( sicnu::dataset::AnnotationSourceType source )
{
    using sicnu::dataset::AnnotationSourceType;
    return source == AnnotationSourceType::Pseudo || source == AnnotationSourceType::Weak ||
           source == AnnotationSourceType::ModelAssisted;
}

BenchmarkResult failResult( const BenchmarkDefinition &def, const QString &code,
                            const QString &message )
{
    BenchmarkResult result;
    result.setResultId( QUuid::createUuid().toString( QUuid::WithoutBraces ) );
    result.setBenchmarkId( def.benchmarkId() );
    result.setBenchmarkVersion( def.benchmarkVersion() );
    result.setDefinitionDigest( def.contentDigest() );
    result.setStatus( BenchmarkRunStatus::Failed );
    result.setFailureCode( code );
    result.setFailureMessage( message );
    result.setDatasetVersionId( def.datasetVersionId() );
    result.setSplitManifestId( def.splitManifestId() );
    // The read gate refuses results whose protocol fails validation — a
    // Failed row carrying a default-constructed (pin-less) protocol would
    // poison its benchmark's entire stored history. A refusal run already
    // carries the completed, validated definition protocol it declined to
    // evaluate under; record it truthfully.
    result.setProtocol( def.protocol() );
    return result;
}

} // namespace

Result<BenchmarkResult> BenchmarkRunner::run( const BenchmarkRunRequest &request )
{
    BenchmarkDefinition def = request.definition;
    if ( def.protocol().datasetVersionId().isEmpty() )
        def.protocol().setDatasetVersionId( def.datasetVersionId() );
    if ( def.protocol().splitManifestId().isEmpty() )
        def.protocol().setSplitManifestId( def.splitManifestId() );

    const auto validated = def.validate();
    if ( !validated )
    {
        return Result<BenchmarkResult>::failure( validated.diagnostics() );
    }

    // Optional store pin checks.
    if ( request.store )
    {
        if ( !request.store->isOpen() )
        {
            return Result<BenchmarkResult>::failure( Diagnostic{
                QStringLiteral( "experiment.benchmark_store_closed" ),
                QStringLiteral( "dataset store is not open" ),
                DiagnosticSeverity::Error,
            } );
        }
        const auto versionId =
            sicnu::dataset::DatasetVersionId::fromString( def.datasetVersionId() );
        if ( !versionId )
        {
            return Result<BenchmarkResult>::success( failResult(
                def, QStringLiteral( "experiment.benchmark_bad_version" ),
                QStringLiteral( "dataset_version_id is not a valid id" ) ) );
        }
        const auto version = request.store->versionById( *versionId );
        if ( !version )
        {
            return Result<BenchmarkResult>::success( failResult(
                def, QStringLiteral( "experiment.benchmark_version_missing" ),
                QStringLiteral( "dataset version not found in store" ) ) );
        }
        if ( version->isMutable() )
        {
            return Result<BenchmarkResult>::success( failResult(
                def, QStringLiteral( "experiment.benchmark_version_not_frozen" ),
                QStringLiteral( "benchmark refuses mutable (draft) dataset versions" ) ) );
        }
        const auto split = request.store->splitManifestById( def.splitManifestId() );
        if ( !split )
        {
            return Result<BenchmarkResult>::success( failResult(
                def, QStringLiteral( "experiment.benchmark_split_missing" ),
                QStringLiteral( "split manifest not found in store" ) ) );
        }
        if ( split->datasetVersionId() != def.datasetVersionId() )
        {
            return Result<BenchmarkResult>::success( failResult(
                def, QStringLiteral( "experiment.benchmark_split_mismatch" ),
                QStringLiteral( "split manifest belongs to a different dataset version" ) ) );
        }
    }

    // Pseudo-label gate for protected test subsets.
    if ( def.refusePseudoLabelsInTest() &&
         ( def.protocol().subset() == QLatin1String( "test" ) ||
           def.protocol().subset().startsWith( QLatin1String( "fold:" ) ) ) )
    {
        for ( const BenchmarkTruth &truth : request.truths )
        {
            if ( isPseudoLike( truth.labelSource ) )
            {
                return Result<BenchmarkResult>::success( failResult(
                    def, QStringLiteral( "experiment.benchmark_pseudo_in_test" ),
                    QStringLiteral(
                        "pseudo/weak/model-assisted label in protected test subset (sample %1)" )
                        .arg( truth.sampleId ) ) );
            }
        }
    }

    if ( request.truths.isEmpty() || request.predictions.isEmpty() )
    {
        return Result<BenchmarkResult>::success( failResult(
            def, QStringLiteral( "experiment.benchmark_empty_inputs" ),
            QStringLiteral( "truths and predictions are required" ) ) );
    }

    // One truth row and one prediction row per sample id, ENFORCED: a
    // duplicated truth silently overwrote its predecessor (last-wins map
    // insert) and a duplicated prediction counted once more in the confusion
    // matrix — every derived metric re-weighted with no marker anywhere
    // (#1333 item 2). Duplicates are refused rather than deduplicated:
    // dropping either row would equally fabricate the evidence.
    QSet<QString> seenTruthIds;
    for ( const BenchmarkTruth &truth : request.truths )
    {
        if ( seenTruthIds.contains( truth.sampleId ) )
        {
            return Result<BenchmarkResult>::success( failResult(
                def, QStringLiteral( "experiment.benchmark_duplicate_sample" ),
                QStringLiteral( "duplicate truth row for sample id '%1'; exactly"
                                " one truth row per sample id is required" )
                    .arg( truth.sampleId ) ) );
        }
        seenTruthIds.insert( truth.sampleId );
    }
    QSet<QString> seenPredictionIds;
    for ( const BenchmarkPrediction &pred : request.predictions )
    {
        if ( seenPredictionIds.contains( pred.sampleId ) )
        {
            return Result<BenchmarkResult>::success( failResult(
                def, QStringLiteral( "experiment.benchmark_duplicate_sample" ),
                QStringLiteral( "duplicate prediction row for sample id '%1';"
                                " repeated rows would re-weight the confusion"
                                " matrix" )
                    .arg( pred.sampleId ) ) );
        }
        seenPredictionIds.insert( pred.sampleId );
    }

    // Classification path: build confusion matrix from matched sample ids.
    QHash<QString, QString> truthById;
    QHash<QString, sicnu::dataset::AnnotationSourceType> sourceById;
    for ( const BenchmarkTruth &truth : request.truths )
    {
        truthById.insert( truth.sampleId, truth.truthClass );
        sourceById.insert( truth.sampleId, truth.labelSource );
    }

    QStringList labels;
    QSet<QString> labelSet;
    for ( const BenchmarkTruth &truth : request.truths )
    {
        if ( !truth.truthClass.isEmpty() && !labelSet.contains( truth.truthClass ) )
        {
            labelSet.insert( truth.truthClass );
            labels.append( truth.truthClass );
        }
    }
    // Semantic arbitration (see .planning/foundation-fast-suite-green-202612c/
    // DECISIONS.md D-010): the vocabulary is the TRUTH side only. Prediction
    // classes outside it must not widen the matrix — they are counted as
    // `predictions_with_unknown_predicted_label` skips below, exactly what
    // the #1582 coverage record names. Folding them into the label set made
    // that skip reason unreachable dead code and silently graded
    // hallucinated classes as false positives of the matched truth class.
    labels.sort();

    ConfusionMatrix matrix( labels, labels.size() );
    QHash<QString, int> labelIndex;
    for ( int i = 0; i < labels.size(); ++i )
        labelIndex.insert( labels.at( i ), i );

    // Coverage accounting (#1582): unmatched rows used to vanish silently, so
    // a run that matched 5 of 10000 samples looked identical to a full
    // evaluation once stored. Count every skip reason by name — the same
    // "name the gap" honesty as the duplicate-row refusal above.
    qint64 matched = 0;
    qint64 predictionsWithoutTruth = 0;
    qint64 predictionsWithUnknownTruthLabel = 0;
    qint64 predictionsWithUnknownPredictedLabel = 0;
    qint64 predictionsIgnoredByLabel = 0;
    qint64 predictionsAbstained = 0;
    QSet<QString> matchedIds;
    for ( const BenchmarkPrediction &pred : request.predictions )
    {
        const auto it = truthById.constFind( pred.sampleId );
        if ( it == truthById.constEnd() )
        {
            ++predictionsWithoutTruth;
            continue;
        }
        const int t = labelIndex.value( *it, -1 );
        if ( t < 0 )
        {
            ++predictionsWithUnknownTruthLabel;
            continue;
        }
        // Honor ignore labels from protocol: the contract (evaluation.h) is
        // "excluded from ALL metric denominators", so a row is skipped when
        // EITHER side carries an ignore label — a prediction naming an
        // ignored class used to land in the matrix as a false positive for
        // the kept truth class, inflating its error rate. This runs BEFORE
        // the abstention check: an empty prediction of an ignored truth row
        // must not enter the abstention denominator.
        if ( def.protocol().ignoreLabels().contains( *it ) ||
             def.protocol().ignoreLabels().contains( pred.predictedClass ) )
        {
            ++predictionsIgnoredByLabel;
            continue;
        }
        // #1787 (WE-33): an empty predicted class is an abstention. It used
        // to fall into the unknown-label skip (p < 0) and never cost the
        // headline accuracy a single point. Count it explicitly; the metric
        // layer divides by (scored + abstained) so abstentions read as
        // wrong while per-class metrics stay untouched.
        if ( pred.predictedClass.isEmpty() )
        {
            ++predictionsAbstained;
            continue;
        }
        const int p = labelIndex.value( pred.predictedClass, -1 );
        if ( p < 0 )
        {
            ++predictionsWithUnknownPredictedLabel;
            continue;
        }
        matrix.increment( t, p );
        matchedIds.insert( pred.sampleId );
        ++matched;
    }

    // Truth rows that contributed no matrix cell (no prediction row for the
    // sample, or its prediction was skipped above) feed coverage.unmatched_truth_rows.
    qint64 truthRowsWithoutMatrixCell = 0;
    for ( const BenchmarkTruth &truth : request.truths )
    {
        if ( matchedIds.contains( truth.sampleId ) )
            continue;
        ++truthRowsWithoutMatrixCell;
    }

    // #2785: evaluable truth rows with NO prediction row at all count as
    // headline errors. Abstained/ignored/unknown-label rows are excluded
    // here — abstentions already ride their own denominator term and
    // protocol-ignored labels are excluded from all denominators — so the
    // strict subset is: known, non-ignored truth label, and no prediction
    // row for the sample.
    QSet<QString> predictionIds;
    predictionIds.reserve( request.predictions.size() );
    for ( const BenchmarkPrediction &pred : request.predictions )
        predictionIds.insert( pred.sampleId );
    qint64 missingEvaluable = 0;
    for ( const BenchmarkTruth &truth : request.truths )
    {
        if ( matchedIds.contains( truth.sampleId ) || predictionIds.contains( truth.sampleId ) )
            continue;
        if ( labelIndex.value( truth.truthClass, -1 ) < 0 )
            continue;
        if ( def.protocol().ignoreLabels().contains( truth.truthClass ) )
            continue;
        ++missingEvaluable;
    }

    // The no_overlap gate is about SAMPLE-ID overlap (as its code/message
    // state), not confusion-matrix cell count: sample rows may overlap while
    // every prediction is skipped by the coverage/protocol rules (unknown
    // predicted label, ignore labels, abstention). With truth-only vocabulary
    // (#1582), failing such runs as Failed made Completed-run comparison and
    // seed summaries drop them (D19); they complete with honest skip coverage
    // and zero-denominator-safe metrics instead.
    qint64 overlappingSampleIds = 0;
    for ( const BenchmarkTruth &truth : request.truths )
        if ( predictionIds.contains( truth.sampleId ) )
            ++overlappingSampleIds;
    if ( overlappingSampleIds == 0 )
    {
        return Result<BenchmarkResult>::success( failResult(
            def, QStringLiteral( "experiment.benchmark_no_overlap" ),
            QStringLiteral( "no overlapping truth/prediction sample ids" ) ) );
    }

    BenchmarkResult result;
    result.setResultId( QUuid::createUuid().toString( QUuid::WithoutBraces ) );
    result.setBenchmarkId( def.benchmarkId() );
    result.setBenchmarkVersion( def.benchmarkVersion() );
    result.setDefinitionDigest( def.contentDigest() );
    result.setStatus( BenchmarkRunStatus::Completed );
    result.setDatasetVersionId( def.datasetVersionId() );
    result.setSplitManifestId( def.splitManifestId() );
    result.setModelId( request.modelId );
    result.setModelDigest( request.modelDigest );
    result.setSeed( request.seed );
    result.setSoftwareRevision( request.softwareRevision );
    result.setExperimentRunId( request.experimentRunId );
    result.setProtocol( def.protocol() );
    // The coverage record rides along with the confusion matrix in
    // raw_metrics: input scale plus per-reason skip counts, so a stored
    // Completed result always shows how much of its input it actually
    // evaluated (#1582). fromJson preserves raw_metrics verbatim, so the
    // counts survive the store round-trip.
    QJsonObject rawMetrics = matrix.toJson();
    QJsonObject coverage;
    coverage.insert( QStringLiteral( "truth_rows" ), qint64( request.truths.size() ) );
    coverage.insert( QStringLiteral( "prediction_rows" ),
                     qint64( request.predictions.size() ) );
    coverage.insert( QStringLiteral( "matched_samples" ), matched );
    coverage.insert( QStringLiteral( "unmatched_prediction_rows" ),
                     qint64( request.predictions.size() ) - matched );
    coverage.insert( QStringLiteral( "unmatched_truth_rows" ), truthRowsWithoutMatrixCell );
    coverage.insert( QStringLiteral( "predictions_without_truth_row" ),
                     predictionsWithoutTruth );
    coverage.insert( QStringLiteral( "predictions_with_unknown_truth_label" ),
                     predictionsWithUnknownTruthLabel );
    coverage.insert( QStringLiteral( "predictions_with_unknown_predicted_label" ),
                     predictionsWithUnknownPredictedLabel );
    coverage.insert( QStringLiteral( "predictions_skipped_by_ignore_labels" ),
                     predictionsIgnoredByLabel );
    coverage.insert( QStringLiteral( "predictions_abstained" ), predictionsAbstained );
    coverage.insert( QStringLiteral( "missing_evaluable_predictions" ), missingEvaluable );
    rawMetrics.insert( QStringLiteral( "coverage" ), coverage );
    result.setRawMetrics( rawMetrics );
    result.metrics() =
        metricResultsFromConfusion(
            matrix, def.metricNames(),
            QStringLiteral( "subset:%1" ).arg( def.protocol().subset() ),
            predictionsAbstained,
            // #2785 missing predictions: evaluable truth rows with NO
            // prediction row at all (missingEvaluable above). Rows whose
            // prediction existed but was SKIPPED by protocol ignore labels
            // (either side — EXP-4, evaluation.h:216) or by unknown
            // predicted label / unknown truth label are excluded from ALL
            // metric denominators, never folded into missingPredictions;
            // abstentions carry their own denominator term above.
            missingEvaluable );

    // Honest reproducibility gaps — never fabricate a score.
    QStringList gaps;
    if ( request.modelDigest.isEmpty() )
        gaps.append( QStringLiteral( "model_digest" ) );
    if ( request.softwareRevision.isEmpty() )
        gaps.append( QStringLiteral( "software_revision" ) );
    for ( const QString &pin : def.requiredEnvironmentPins() )
    {
        if ( pin == QLatin1String( "provider" ) && request.provider.isEmpty() )
            gaps.append( pin );
        else if ( pin == QLatin1String( "device" ) && request.device.isEmpty() )
            gaps.append( pin );
        else if ( pin == QLatin1String( "software_revision" ) &&
                  request.softwareRevision.isEmpty() &&
                  !gaps.contains( QStringLiteral( "software_revision" ) ) )
            gaps.append( pin );
        else if ( pin != QLatin1String( "provider" ) && pin != QLatin1String( "device" ) &&
                  pin != QLatin1String( "software_revision" ) && !gaps.contains( pin ) )
        {
            // A declared pin this runner has no probe for can never be
            // verified. Name it as a reproducibility gap instead of letting
            // the unknown requirement evaporate into reproducibilityComplete.
            gaps.append( pin );
        }
    }
    result.reproducibilityGaps() = gaps;
    result.setReproducibilityComplete( gaps.isEmpty() );

    return Result<BenchmarkResult>::success( result );
}

} // namespace sicnu::experiment
