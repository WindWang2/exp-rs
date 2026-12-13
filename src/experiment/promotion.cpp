// promotion.cpp — Model Evaluation / Promotion Seam (goal M8).
//
// Evaluates recorded evidence, never intentions: a criterion without a
// recorded metric number does not pass, and a run outside the benchmark
// set is a typed gap — not a waived requirement.
#include "promotion.h"

#include "experiment_ids.h"
#include "metric_path.h"

#include <QJsonArray>
#include <QJsonDocument>

#include <set>

namespace sicnu::experiment
{

using sicnu::data::Diagnostic;
using sicnu::data::DiagnosticSeverity;
using sicnu::data::Result;

namespace
{

Diagnostic promotionError( const QString &message )
{
    return Diagnostic{ QStringLiteral( "experiment.promotion_invalid" ), message,
                       DiagnosticSeverity::Error };
}

} // namespace

QJsonObject PromotionCriterion::toJson() const
{
    QJsonObject json;
    json.insert( QStringLiteral( "metric" ), metric );
    json.insert( QStringLiteral( "min_value" ), minValue );
    return json;
}

Result<PromotionCriterion> PromotionCriterion::fromJson( const QJsonObject &json )
{
    PromotionCriterion criterion;
    criterion.metric = json.value( QStringLiteral( "metric" ) ).toString();
    // The threshold IS the decision rule; a missing or non-numeric one would
    // silently become "any value >= 0 passes" at the promotion boundary, so
    // the criterion is rejected instead of defaulted.
    const auto threshold = json.value( QStringLiteral( "min_value" ) );
    if ( !threshold.isDouble() )
        return Result<PromotionCriterion>::failure( promotionError(
            QStringLiteral( "criterion requires a numeric min_value" ) ) );
    criterion.minValue = threshold.toDouble();
    if ( criterion.metric.isEmpty() )
        return Result<PromotionCriterion>::failure(
            promotionError( QStringLiteral( "criterion requires a metric" ) ) );
    return Result<PromotionCriterion>::success( criterion );
}

QJsonObject PromotionRequest::toJson() const
{
    QJsonObject json;
    json.insert( QStringLiteral( "run_id" ), runId );
    json.insert( QStringLiteral( "model_id" ), modelId );
    json.insert( QStringLiteral( "model_digest" ), modelDigest );
    QJsonArray criteriaArray;
    for ( const PromotionCriterion &criterion : criteria )
        criteriaArray.append( criterion.toJson() );
    json.insert( QStringLiteral( "criteria" ), criteriaArray );
    json.insert( QStringLiteral( "benchmark_dataset_versions" ),
                 QJsonArray::fromStringList(
                     QStringList( benchmarkDatasetVersions.cbegin(),
                                  benchmarkDatasetVersions.cend() ) ) );
    return json;
}

Result<PromotionRequest> PromotionRequest::fromJson( const QJsonObject &json )
{
    PromotionRequest request;
    request.runId = json.value( QStringLiteral( "run_id" ) ).toString();
    request.modelId = json.value( QStringLiteral( "model_id" ) ).toString();
    request.modelDigest = json.value( QStringLiteral( "model_digest" ) ).toString();
    // R35-T04 WP16: a WRONG-TYPED field is not an omission. QJsonValue::
    // toArray() returns an empty array for a string/object/number, which
    // used to erase the entire criteria rule set — an all_of over nothing
    // is vacuously true, so eligibility was decided by NO rule at all.
    // Omission (undefined) keeps the documented empty default; anything
    // else that is not an array is a typed refusal.
    const QJsonValue criteriaValue = json.value( QStringLiteral( "criteria" ) );
    if ( !criteriaValue.isArray() && !criteriaValue.isUndefined() )
        return Result<PromotionRequest>::failure( promotionError(
            QStringLiteral( "promotion request 'criteria' must be an array when present" ) ) );
    for ( const QJsonValueRef &value : criteriaValue.toArray() )
    {
        const auto criterion = PromotionCriterion::fromJson( value.toObject() );
        if ( !criterion )
            return Result<PromotionRequest>::failure( criterion.diagnostics() );
        request.criteria.append( criterion.value() );
    }
    const QJsonValue benchmarksValue =
        json.value( QStringLiteral( "benchmark_dataset_versions" ) );
    if ( !benchmarksValue.isArray() && !benchmarksValue.isUndefined() )
        return Result<PromotionRequest>::failure( promotionError(
            QStringLiteral( "promotion request 'benchmark_dataset_versions' must be an array "
                            "when present" ) ) );
    for ( const QJsonValueRef &value : benchmarksValue.toArray() )
    {
        // Same discipline per element: toString() on a non-string would
        // fabricate an empty version id (never matched, silently widening
        // the benchmark gate).
        if ( !value.isString() )
            return Result<PromotionRequest>::failure( promotionError(
                QStringLiteral( "promotion request 'benchmark_dataset_versions' entries must "
                                "be strings" ) ) );
        request.benchmarkDatasetVersions.append( value.toString() );
    }
    if ( request.runId.isEmpty() )
        return Result<PromotionRequest>::failure(
            promotionError( QStringLiteral( "promotion request requires run_id" ) ) );
    return Result<PromotionRequest>::success( request );
}

QJsonObject PromotionEvaluation::CriterionResult::toJson() const
{
    QJsonObject json;
    json.insert( QStringLiteral( "metric" ), metric );
    json.insert( QStringLiteral( "value" ), value );
    json.insert( QStringLiteral( "passed" ), passed );
    if ( !detail.isEmpty() )
        json.insert( QStringLiteral( "detail" ), detail );
    return json;
}

QJsonObject PromotionEvaluation::toJson() const
{
    QJsonObject json;
    json.insert( QStringLiteral( "eligible" ), eligible );
    QJsonArray array;
    for ( const CriterionResult &result : results )
        array.append( result.toJson() );
    json.insert( QStringLiteral( "results" ), array );
    json.insert( QStringLiteral( "missing_evidence" ),
                 QJsonArray::fromStringList( missingEvidence ) );
    return json;
}

PromotionEvaluator::PromotionEvaluator( ExperimentStore &store )
    : m_store( &store )
{
}

Result<PromotionEvaluation> PromotionEvaluator::evaluate(
    const PromotionRequest &request ) const
{
    if ( request.runId.isEmpty() )
        return Result<PromotionEvaluation>::failure(
            promotionError( QStringLiteral( "promotion request requires run_id" ) ) );

    PromotionEvaluation evaluation;

    const auto runRecord = m_store->runRecordById( request.runId );
    if ( !runRecord )
    {
        // Corruption must never read as absence (#1333 item 11): an
        // unreadable evidence row is tamper-or-torn-write evidence and the
        // gate refuses on it, exactly like the batch reader does.
        const auto &diagnostics = runRecord.diagnostics();
        const bool corrupt = !diagnostics.isEmpty() &&
                             diagnostics.constFirst().code ==
                                 QLatin1String( "experiment.run_corrupt" );
        if ( corrupt )
            return Result<PromotionEvaluation>::failure( diagnostics );
        evaluation.missingEvidence.append( QStringLiteral( "run" ) );
        return Result<PromotionEvaluation>::success( evaluation );
    }
    const ExperimentRun &run = runRecord.value();
    if ( run.status() != RunStatus::Completed )
    {
        // Only a completed run is promotion evidence — a failed/interrupted
        // candidate cannot be "grandfathered" in.
        evaluation.missingEvidence.append( QStringLiteral( "completed_status" ) );
    }
    if ( !request.modelDigest.isEmpty() && run.modelDigest().isEmpty() )
    {
        // The request names a digest the evidence run never pinned: the
        // evidence cannot vouch for THAT artifact.
        evaluation.missingEvidence.append( QStringLiteral( "model_digest_pin" ) );
    }
    else if ( !request.modelDigest.isEmpty() && run.modelDigest() != request.modelDigest )
    {
        evaluation.missingEvidence.append( QStringLiteral( "model_digest_mismatch" ) );
    }

    const auto record = m_store->metricRecordForRun( request.runId );
    if ( !record.has_value() )
        evaluation.missingEvidence.append( QStringLiteral( "metrics" ) );

    // A request carrying NO criteria evaluates zero rules — and all_of over
    // an empty range is vacuously true, so a flawless run could be approved
    // on the strength of no evidence rule at all (the same vacuous-truth
    // hazard R35-T04 closed for wrong-typed criteria). "No rule" is not a
    // passing rule: name it as the explicit gap it is.
    if ( request.criteria.isEmpty() )
        evaluation.missingEvidence.append( QStringLiteral( "no_criteria" ) );

    for ( const PromotionCriterion &criterion : request.criteria )
    {
        PromotionEvaluation::CriterionResult result;
        result.metric = criterion.metric;
        if ( record.has_value() )
        {
            const auto value = metricValueAtPath( record->metrics, criterion.metric );
            if ( value.has_value() )
            {
                result.value = *value;
                result.passed = *value >= criterion.minValue;
                if ( !result.passed )
                    result.detail = QStringLiteral( "%1 < %2" )
                                        .arg( *value )
                                        .arg( criterion.minValue );
            }
            else
            {
                result.passed = false;
                result.detail = QStringLiteral( "metric not recorded" );
                evaluation.missingEvidence.append(
                    QStringLiteral( "metric:%1" ).arg( criterion.metric ) );
            }
        }
        else
        {
            result.passed = false;
            result.detail = QStringLiteral( "no metric record" );
        }
        evaluation.results.append( result );
    }

    if ( !request.benchmarkDatasetVersions.isEmpty() )
    {
        const std::set<QString> benchmarks( request.benchmarkDatasetVersions.cbegin(),
                                            request.benchmarkDatasetVersions.cend() );
        if ( !benchmarks.contains( run.datasetVersionId() ) )
        {
            evaluation.missingEvidence.append( QStringLiteral( "benchmark_set" ) );
        }
    }

    evaluation.eligible =
        evaluation.missingEvidence.isEmpty() &&
        std::all_of( evaluation.results.cbegin(), evaluation.results.cend(),
                     []( const PromotionEvaluation::CriterionResult &result ) {
                         return result.passed;
                     } );
    return Result<PromotionEvaluation>::success( evaluation );
}

Result<QString> PromotionEvaluator::record( const PromotionRequest &request,
                                            const QString &decision,
                                            const QString &decidedBy ) const
{
    if ( decision != QStringLiteral( "pending" ) &&
         decision != QStringLiteral( "approved" ) && decision != QStringLiteral( "rejected" ) )
        return Result<QString>::failure( promotionError(
            QStringLiteral( "decision must be pending, approved or rejected" ) ) );

    // The stored verdict is re-derived from the store right here: a caller
    // cannot persist an eligibility claim the recorded evidence contradicts.
    const auto evaluation = evaluate( request );
    if ( !evaluation )
        return Result<QString>::failure( evaluation.diagnostics() );

    // #1390: approving requires eligibility. decision and verdict are
    // persisted as independent fields, so without this guard a record with
    // verdict="ineligible", decision="approved" could enter the store —
    // a promotion the recorded evidence itself contradicts.
    if ( decision == QStringLiteral( "approved" ) && !evaluation.value().eligible )
        return Result<QString>::failure( promotionError(
            QStringLiteral( "cannot approve a promotion the recorded evidence marks "
                            "ineligible (missing evidence or failed criteria)" ) ) );

    PromotionRecord record;
    record.promotionId = ExperimentId::generate().toString();
    record.runId = request.runId;
    record.modelId = request.modelId;
    record.modelDigest = request.modelDigest;
    const auto runRecord = m_store->runRecordById( request.runId );
    record.datasetVersionId =
        runRecord ? runRecord->datasetVersionId() : QString();
    record.verdict = evaluation.value().eligible ? QStringLiteral( "eligible" )
                                                 : QStringLiteral( "ineligible" );
    record.decision = decision;
    record.decidedBy = decidedBy;
    record.criteriaJson = QString::fromUtf8(
        QJsonDocument( evaluation.value().toJson() ).toJson( QJsonDocument::Compact ) );
    record.createdAtUtc = QDateTime::currentDateTimeUtc();
    if ( decision != QStringLiteral( "pending" ) )
        record.decidedAtUtc = QDateTime::currentDateTimeUtc();

    const auto saved = m_store->savePromotionRecord( record );
    if ( !saved )
        return Result<QString>::failure( saved.diagnostics() );
    return Result<QString>::success( record.promotionId );
}

} // namespace sicnu::experiment
