// study_export.cpp — report assembly, versioned JSON, atomic write.
#include "study_export.h"

#include "experiment/experiment_store.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include "platform/durable_sidecar.h"

#include <cmath>
#include <limits>

namespace sicnu::study
{
namespace
{

Diagnostic exportError( const QString &code, const QString &message )
{
    Diagnostic d;
    d.code = code;
    d.message = message;
    d.severity = sicnu::data::DiagnosticSeverity::Error;
    return d;
}

QJsonObject curvePointToJson( const CurvePoint &point )
{
    QJsonObject json;
    json.insert( QStringLiteral( "dimension_value" ), point.dimensionValue );
    json.insert( QStringLiteral( "run_count" ), static_cast<double>( point.runCount ) );
    json.insert( QStringLiteral( "mean" ), point.mean );
    json.insert( QStringLiteral( "population_std_dev" ), point.populationStdDev );
    json.insert( QStringLiteral( "min" ), point.min );
    json.insert( QStringLiteral( "max" ), point.max );
    return json;
}

QJsonObject envelopeBandToJson( const UncertaintyBand &band )
{
    QJsonObject json;
    QJsonObject assignments;
    for ( auto it = band.parameterAssignments.constBegin();
          it != band.parameterAssignments.constEnd(); ++it )
        assignments.insert( it.key(), it.value() );
    json.insert( QStringLiteral( "parameter_assignments" ), assignments );
    json.insert( QStringLiteral( "run_count" ), static_cast<double>( band.runCount ) );
    json.insert( QStringLiteral( "mean" ), band.mean );
    json.insert( QStringLiteral( "population_std_dev" ), band.populationStdDev );
    json.insert( QStringLiteral( "min" ), band.min );
    json.insert( QStringLiteral( "max" ), band.max );
    return json;
}

QString formatValue( double value )
{
    return std::floor( value ) == value ? QString::number( value, 'f', 0 )
                                        : QString::number( value, 'g', 6 );
}

/// Strict double extraction (R35-T04 WP18): QJsonValue::toDouble() returns
/// 0.0 for missing/null/string/bool — a missing curve field would silently
/// become a TRUSTED zero point downstream (sensitivity_projection passes the
/// numbers through, the UI cannot tell a real 0 from a fabricated one). Only
/// a real JSON number is legal; a genuine 0.0 passes through unchanged.
bool strictDouble( const QJsonObject &object, const char *key, double &out )
{
    const QJsonValue value = object.value( QLatin1String( key ) );
    if ( !value.isDouble() )
        return false;
    out = value.toDouble();
    return true;
}

/// Integer counts narrow through the JSON double wire: the value must be a
/// real number, whole, non-negative and within the exactly-representable
/// range (2^53) — anything else is a malformed count, never a trusted 0.
bool strictCount( const QJsonObject &object, const char *key, qint64 &out )
{
    double raw = 0.0;
    if ( !strictDouble( object, key, raw ) || raw < 0.0 || std::floor( raw ) != raw
         || raw > 9007199254740992.0 )
        return false;
    out = static_cast<qint64>( raw );
    return true;
}

bool strictIntCount( const QJsonObject &object, const char *key, int &out )
{
    qint64 wide = 0;
    if ( !strictCount( object, key, wide ) || wide > std::numeric_limits<int>::max() )
        return false;
    out = static_cast<int>( wide );
    return true;
}

Diagnostic malformedPointError( const char *what, const QString &where )
{
    return exportError( QStringLiteral( "study.report_invalid_point" ),
                        QStringLiteral( "report %1 field must be a JSON number in %2" )
                            .arg( QString( QLatin1String( what ) ), where ) );
}

} // namespace

QJsonObject StudyRunRow::toJson() const
{
    QJsonObject json;
    json.insert( QStringLiteral( "point_id" ), pointId );
    json.insert( QStringLiteral( "replicate_index" ), static_cast<double>( replicateIndex ) );
    json.insert( QStringLiteral( "run_id" ), runId );
    json.insert( QStringLiteral( "status" ), status );
    QJsonObject assignmentsJson;
    for ( auto it = parameterAssignments.constBegin();
          it != parameterAssignments.constEnd(); ++it )
        assignmentsJson.insert( it.key(), it.value() );
    json.insert( QStringLiteral( "parameter_assignments" ), assignmentsJson );
    json.insert( QStringLiteral( "seed" ), static_cast<double>( seed ) );
    // Exact seed: a JSON double silently corrupts quint64 widths above 2^53
    // (and flips sign above 2^63). The decimal string is authoritative; the
    // legacy "seed" member stays lossless-compatible for small seeds.
    json.insert( QStringLiteral( "seed_u64" ), QString::number( seed ) );
    json.insert( QStringLiteral( "metrics" ), metrics );
    json.insert( QStringLiteral( "error_summary" ), errorSummary );
    json.insert( QStringLiteral( "output_asset_path" ), outputAssetPath );
    return json;
}

Result<StudyRunRow> StudyRunRow::fromJson( const QJsonObject &json )
{
    StudyRunRow row;
    row.pointId = json.value( QStringLiteral( "point_id" ) ).toString();
    row.replicateIndex = json.value( QStringLiteral( "replicate_index" ) ).toInt();
    row.runId = json.value( QStringLiteral( "run_id" ) ).toString();
    row.status = json.value( QStringLiteral( "status" ) ).toString();
    const QJsonObject assignments = json.value( QStringLiteral( "parameter_assignments" ) ).toObject();
    for ( auto it = assignments.constBegin(); it != assignments.constEnd(); ++it )
        row.parameterAssignments.insert( it.key(), it.value().toString() );
    if ( json.contains( QStringLiteral( "seed_u64" ) ) )
    {
        bool seedOk = false;
        row.seed = json.value( QStringLiteral( "seed_u64" ) )
                       .toString()
                       .toULongLong( &seedOk );
        if ( !seedOk )
            return Result<StudyRunRow>::failure( exportError(
                QStringLiteral( "study.report_invalid_row" ),
                QStringLiteral( "report row seed_u64 must be an unsigned 64-bit"
                                " decimal string" ) ) );
    }
    else
    {
        // Legacy documents: the double form (lossless below 2^53). A negative
        // double cannot name an unsigned seed; casting it would wrap near
        // 2^64 and silently replay a different experiment.
        const double legacySeed = json.value( QStringLiteral( "seed" ) ).toDouble();
        if ( legacySeed < 0.0 )
            return Result<StudyRunRow>::failure( exportError(
                QStringLiteral( "study.report_invalid_row" ),
                QStringLiteral( "report row legacy seed must not be negative" ) ) );
        row.seed = static_cast<quint64>( legacySeed );
    }
    row.metrics = json.value( QStringLiteral( "metrics" ) ).toObject();
    row.errorSummary = json.value( QStringLiteral( "error_summary" ) ).toString();
    row.outputAssetPath = json.value( QStringLiteral( "output_asset_path" ) ).toString();
    if ( row.pointId.isEmpty() )
        return Result<StudyRunRow>::failure( exportError(
            QStringLiteral( "study.report_invalid_row" ),
            QStringLiteral( "report row requires a point id" ) ) );
    return Result<StudyRunRow>::success( row );
}

QJsonObject TrendTriple::toJson() const
{
    QJsonObject json;
    json.insert( QStringLiteral( "parameter" ), parameterPath );
    json.insert( QStringLiteral( "metric" ), metricName );
    json.insert( QStringLiteral( "trend" ), trend );
    json.insert( QStringLiteral( "observation" ), observation );
    return json;
}

QJsonObject StudyReport::toJson() const
{
    QJsonObject json;
    json.insert( QStringLiteral( "document_type" ), QStringLiteral( "sicnu.studyreport.v1" ) );
    json.insert( QStringLiteral( "schema_version" ), kStudyReportSchemaVersion );
    json.insert( QStringLiteral( "study_id" ), studyId );
    json.insert( QStringLiteral( "experiment_id" ), experimentId );
    json.insert( QStringLiteral( "algorithm_id" ), algorithmId );
    json.insert( QStringLiteral( "strategy" ), strategy );
    json.insert( QStringLiteral( "spec" ), specJson );
    json.insert( QStringLiteral( "stopped_reason" ), stoppedReason );
    json.insert( QStringLiteral( "elapsed_ms" ), static_cast<double>( elapsedMs ) );
    json.insert( QStringLiteral( "generated_at_utc" ),
                 generatedAtUtc.toString( Qt::ISODateWithMs ) );

    QJsonArray rows;
    for ( const StudyRunRow &row : runTable )
        rows.append( row.toJson() );
    json.insert( QStringLiteral( "run_table" ), rows );

    QJsonArray curvesJson;
    for ( const SensitivityCurve &curve : curves )
    {
        QJsonObject curveJson;
        curveJson.insert( QStringLiteral( "parameter" ), curve.parameterPath );
        curveJson.insert( QStringLiteral( "metric" ), curve.metricName );
        curveJson.insert( QStringLiteral( "trend" ), curve.trend );
        QJsonArray points;
        for ( const CurvePoint &point : curve.points )
            points.append( curvePointToJson( point ) );
        curveJson.insert( QStringLiteral( "points" ), points );
        curvesJson.append( curveJson );
    }
    json.insert( QStringLiteral( "curves" ), curvesJson );

    QJsonArray envelopesJson;
    for ( const UncertaintyEnvelope &envelope : envelopes )
    {
        QJsonObject envelopeJson;
        envelopeJson.insert( QStringLiteral( "metric" ), envelope.metricName );
        QJsonArray bands;
        for ( const UncertaintyBand &band : envelope.bands )
            bands.append( envelopeBandToJson( band ) );
        envelopeJson.insert( QStringLiteral( "bands" ), bands );
        envelopesJson.append( envelopeJson );
    }
    json.insert( QStringLiteral( "uncertainty_envelopes" ), envelopesJson );

    QJsonArray pareto;
    for ( const QString &pointId : paretoPointIds )
        pareto.append( pointId );
    json.insert( QStringLiteral( "pareto_point_ids" ), pareto );
    json.insert( QStringLiteral( "declared_best" ), declaredBest );

    QJsonArray spatial;
    for ( const SpatialDifferenceSummary &summary : spatialSummaries )
        spatial.append( summary.toJson() );
    json.insert( QStringLiteral( "spatial_summaries" ), spatial );

    QJsonArray narrativeJson;
    for ( const TrendTriple &triple : narrative )
        narrativeJson.append( triple.toJson() );
    json.insert( QStringLiteral( "narrative" ), narrativeJson );

    QJsonObject accounting;
    accounting.insert( QStringLiteral( "recorded" ), recordedCount );
    accounting.insert( QStringLiteral( "failed" ), failedCount );
    accounting.insert( QStringLiteral( "cancelled" ), cancelledCount );
    accounting.insert( QStringLiteral( "missing" ), missingCount );
    accounting.insert( QStringLiteral( "total_points" ), runTable.size() );
    json.insert( QStringLiteral( "status_accounting" ), accounting );

    if ( !issues.isEmpty() )
    {
        QJsonArray issuesJson;
        for ( const QString &issue : issues )
            issuesJson.append( issue );
        json.insert( QStringLiteral( "issues" ), issuesJson );
    }

    // How an agent should read this document — machine-readable honesty.
    json.insert(
        QStringLiteral( "usage_notes" ),
        QStringLiteral( "Observational evidence only. 'declared_best' exists ONLY when the "
                         "study spec declared an objective metric with direction; 'pareto_point_ids' "
                         "lists non-dominated points under the declared directions. Nothing in this "
                         "document is a recommendation; failed and cancelled runs are part of the "
                         "evidence and were never retried or dropped." ) );
    return json;
}

Result<StudyReport> StudyReport::fromJson( const QJsonObject &json )
{
    if ( json.value( QStringLiteral( "document_type" ) ).toString()
             != QStringLiteral( "sicnu.studyreport.v1" )
         || json.value( QStringLiteral( "schema_version" ) ).toInt()
             != kStudyReportSchemaVersion )
        return Result<StudyReport>::failure( exportError(
            QStringLiteral( "study.report_unsupported_version" ),
            QStringLiteral( "report requires document_type sicnu.studyreport.v1 with "
                             "schema_version %1" )
                .arg( kStudyReportSchemaVersion ) ) );

    StudyReport report;
    report.studyId = json.value( QStringLiteral( "study_id" ) ).toString();
    report.experimentId = json.value( QStringLiteral( "experiment_id" ) ).toString();
    report.algorithmId = json.value( QStringLiteral( "algorithm_id" ) ).toString();
    report.strategy = json.value( QStringLiteral( "strategy" ) ).toString();
    report.specJson = json.value( QStringLiteral( "spec" ) ).toObject();
    report.stoppedReason = json.value( QStringLiteral( "stopped_reason" ) ).toString();
    if ( !strictCount( json, "elapsed_ms", report.elapsedMs ) )
        return Result<StudyReport>::failure(
            malformedPointError( "elapsed_ms", QStringLiteral( "report header" ) ) );
    report.generatedAtUtc =
        QDateTime::fromString( json.value( QStringLiteral( "generated_at_utc" ) ).toString(),
                               Qt::ISODateWithMs );

    const QJsonArray rows = json.value( QStringLiteral( "run_table" ) ).toArray();
    for ( const auto &entry : rows )
    {
        const auto row = StudyRunRow::fromJson( entry.toObject() );
        if ( !row )
            return Result<StudyReport>::failure( row.diagnostics() );
        report.runTable.append( row.value() );
    }

    const QJsonArray curves = json.value( QStringLiteral( "curves" ) ).toArray();
    for ( const auto &entry : curves )
    {
        const QJsonObject curveJson = entry.toObject();
        SensitivityCurve curve;
        curve.parameterPath = curveJson.value( QStringLiteral( "parameter" ) ).toString();
        curve.metricName = curveJson.value( QStringLiteral( "metric" ) ).toString();
        curve.trend = curveJson.value( QStringLiteral( "trend" ) ).toString();
        const QJsonArray points = curveJson.value( QStringLiteral( "points" ) ).toArray();
        const QString curveWhere =
            QStringLiteral( "curve '%1' (metric '%2')" ).arg( curve.parameterPath, curve.metricName );
        for ( const auto &pointEntry : points )
        {
            const QJsonObject p = pointEntry.toObject();
            CurvePoint point;
            // WP18: every numeric point field is REQUIRED to be a real JSON
            // number — the writer always emits all six, so a missing/null/
            // string-typed field is corruption, never a trusted zero.
            if ( !strictDouble( p, "dimension_value", point.dimensionValue ) )
                return Result<StudyReport>::failure(
                    malformedPointError( "dimension_value", curveWhere ) );
            if ( !strictCount( p, "run_count", point.runCount ) )
                return Result<StudyReport>::failure(
                    malformedPointError( "run_count", curveWhere ) );
            if ( !strictDouble( p, "mean", point.mean ) )
                return Result<StudyReport>::failure(
                    malformedPointError( "mean", curveWhere ) );
            if ( !strictDouble( p, "population_std_dev", point.populationStdDev ) )
                return Result<StudyReport>::failure(
                    malformedPointError( "population_std_dev", curveWhere ) );
            if ( !strictDouble( p, "min", point.min ) )
                return Result<StudyReport>::failure( malformedPointError( "min", curveWhere ) );
            if ( !strictDouble( p, "max", point.max ) )
                return Result<StudyReport>::failure( malformedPointError( "max", curveWhere ) );
            curve.points.append( point );
        }
        report.curves.append( curve );
    }

    const QJsonArray envelopes = json.value( QStringLiteral( "uncertainty_envelopes" ) ).toArray();
    for ( const auto &entry : envelopes )
    {
        const QJsonObject envelopeJson = entry.toObject();
        UncertaintyEnvelope envelope;
        envelope.metricName = envelopeJson.value( QStringLiteral( "metric" ) ).toString();
        const QJsonArray bands = envelopeJson.value( QStringLiteral( "bands" ) ).toArray();
        for ( const auto &bandEntry : bands )
        {
            const QJsonObject bandJson = bandEntry.toObject();
            UncertaintyBand band;
            const QJsonObject assignments =
                bandJson.value( QStringLiteral( "parameter_assignments" ) ).toObject();
            for ( auto it = assignments.constBegin(); it != assignments.constEnd(); ++it )
                band.parameterAssignments.insert( it.key(), it.value().toString() );
            // WP18: same strict numeric admission as curve points — a band
            // count/mean fabricated from a missing field would invent
            // uncertainty evidence.
            const QString bandWhere = QStringLiteral( "uncertainty band (metric '%1')" )
                                          .arg( envelope.metricName );
            if ( !strictCount( bandJson, "run_count", band.runCount ) )
                return Result<StudyReport>::failure(
                    malformedPointError( "run_count", bandWhere ) );
            if ( !strictDouble( bandJson, "mean", band.mean ) )
                return Result<StudyReport>::failure(
                    malformedPointError( "mean", bandWhere ) );
            if ( !strictDouble( bandJson, "population_std_dev", band.populationStdDev ) )
                return Result<StudyReport>::failure(
                    malformedPointError( "population_std_dev", bandWhere ) );
            if ( !strictDouble( bandJson, "min", band.min ) )
                return Result<StudyReport>::failure( malformedPointError( "min", bandWhere ) );
            if ( !strictDouble( bandJson, "max", band.max ) )
                return Result<StudyReport>::failure( malformedPointError( "max", bandWhere ) );
            envelope.bands.append( band );
        }
        report.envelopes.append( envelope );
    }

    const QJsonArray pareto = json.value( QStringLiteral( "pareto_point_ids" ) ).toArray();
    for ( const auto &entry : pareto )
        report.paretoPointIds.append( entry.toString() );
    report.declaredBest = json.value( QStringLiteral( "declared_best" ) ).toObject();

    const QJsonArray spatial = json.value( QStringLiteral( "spatial_summaries" ) ).toArray();
    for ( const auto &entry : spatial )
    {
        const auto summary = SpatialDifferenceSummary::fromJson( entry.toObject() );
        if ( !summary )
            return Result<StudyReport>::failure( summary.diagnostics() );
        report.spatialSummaries.append( summary.value() );
    }

    const QJsonArray narrative = json.value( QStringLiteral( "narrative" ) ).toArray();
    for ( const auto &entry : narrative )
    {
        const QJsonObject tripleJson = entry.toObject();
        TrendTriple triple;
        triple.parameterPath = tripleJson.value( QStringLiteral( "parameter" ) ).toString();
        triple.metricName = tripleJson.value( QStringLiteral( "metric" ) ).toString();
        triple.trend = tripleJson.value( QStringLiteral( "trend" ) ).toString();
        triple.observation = tripleJson.value( QStringLiteral( "observation" ) ).toString();
        report.narrative.append( triple );
    }

    const QJsonObject accounting = json.value( QStringLiteral( "status_accounting" ) ).toObject();
    if ( !strictIntCount( accounting, "recorded", report.recordedCount ) )
        return Result<StudyReport>::failure(
            malformedPointError( "status_accounting.recorded", QStringLiteral( "report header" ) ) );
    if ( !strictIntCount( accounting, "failed", report.failedCount ) )
        return Result<StudyReport>::failure(
            malformedPointError( "status_accounting.failed", QStringLiteral( "report header" ) ) );
    if ( !strictIntCount( accounting, "cancelled", report.cancelledCount ) )
        return Result<StudyReport>::failure(
            malformedPointError( "status_accounting.cancelled", QStringLiteral( "report header" ) ) );
    if ( !strictIntCount( accounting, "missing", report.missingCount ) )
        return Result<StudyReport>::failure(
            malformedPointError( "status_accounting.missing", QStringLiteral( "report header" ) ) );

    const QJsonArray issuesJson = json.value( QStringLiteral( "issues" ) ).toArray();
    for ( const auto &entry : issuesJson )
    {
        if ( !entry.isString() )
            return Result<StudyReport>::failure(
                malformedPointError( "issues", QStringLiteral( "report header" ) ) );
        report.issues.append( entry.toString() );
    }

    return Result<StudyReport>::success( report );
}

StudyReport buildStudyReport( experiment::ExperimentStore &store,
                              experiment::MatrixLedger &ledger, const ParameterStudySpec &spec,
                              const QVector<StudyPoint> &points,
                              const QVector<SpatialDifferenceSummary> &spatialSummaries,
                              const StudyRunSummary *runnerSummary,
                              QDateTime generatedAtUtc )
{
    const auto analysisPage = analyzeStudy( store, ledger, spec, points );
    if ( !analysisPage )
    {
        // The ledger refused (typed, #1333 item 4): the report is STOPPED
        // with the refusal — empty table, zero accounting — never a silently
        // truncated analysis dressed up as truth. (Signature stays
        // StudyReport: this function's seam is a display projection; the
        // typed refusal belongs to analyzeStudy/aggregate.)
        const Diagnostic &refusal = analysisPage.diagnostics().constFirst();
        StudyReport stopped;
        stopped.studyId = spec.studyId;
        stopped.experimentId = spec.experimentId;
        stopped.algorithmId = spec.algorithmId;
        stopped.strategy = samplingStrategyToString( spec.strategy );
        stopped.specJson = spec.toJson();
        stopped.generatedAtUtc = generatedAtUtc;
        stopped.stoppedReason =
            QStringLiteral( "analysis refused: %1 (%2)" ).arg( refusal.code, refusal.message );
        return stopped;
    }
    const StudyAnalysis &analysis = analysisPage.value();

    StudyReport report;
    report.studyId = spec.studyId;
    report.experimentId = spec.experimentId;
    report.algorithmId = spec.algorithmId;
    report.strategy = samplingStrategyToString( spec.strategy );
    report.specJson = spec.toJson();
    report.generatedAtUtc = generatedAtUtc;
    report.curves = analysis.curves;
    report.envelopes = analysis.envelopes;
    report.paretoPointIds = analysis.paretoPointIds;
    report.spatialSummaries = spatialSummaries;

    // Error evidence per point: failed/cancelled runs self-describe through
    // the recorder's metrics["error"] / cancel_reason.
    QHash<QString, QString> errorEvidence; // runId → human-readable summary
    for ( const PointAggregate &aggregate : analysis.points )
    {
        for ( const QString &runId : aggregate.runIds )
        {
            const auto run = store.runById( runId );
            if ( !run )
                continue;
            QString summary;
            const QJsonObject metrics = run.value().metrics();
            const QJsonObject error = metrics.value( QStringLiteral( "error" ) ).toObject();
            if ( !error.isEmpty() )
                summary = QStringLiteral( "%1: %2" )
                              .arg( error.value( QStringLiteral( "error_code" ) ).toString(),
                                    error.value( QStringLiteral( "message" ) ).toString() );
            const QString cancel =
                metrics.value( QStringLiteral( "cancel_reason" ) ).toString();
            if ( summary.isEmpty() && !cancel.isEmpty() )
                summary = QStringLiteral( "cancelled: %1" ).arg( cancel );
            errorEvidence.insert( runId, summary );
        }
    }

    // pointId → sampled point (replicate index, output path). Indexed once:
    // the per-aggregate std::find_if this replaces rescanned the FULL point
    // list for every run-table row — quadratic in the sweep-cap bound, with
    // the whole cost paid inside the Studio's live worker thread.
    QHash<QString, const StudyPoint *> pointsById;
    pointsById.reserve( points.size() );
    for ( const StudyPoint &point : points )
    {
        if ( !pointsById.contains( point.pointId ) ) // first match wins, as find_if did
            pointsById.insert( point.pointId, &point );
    }

    // Run table: one row per sampled point, sample order, no drops.
    for ( const PointAggregate &aggregate : analysis.points )
    {
        StudyRunRow row;
        row.pointId = aggregate.pointId;
        row.status = aggregate.status;
        row.parameterAssignments = aggregate.assignments;
        row.parameterAssignments.remove( QStringLiteral( "seed" ) );
        if ( !aggregate.runIds.isEmpty() )
            row.runId = aggregate.runIds.first();
        const auto pointIt = pointsById.constFind( aggregate.pointId );
        const StudyPoint *point =
            pointIt != pointsById.constEnd() ? pointIt.value() : nullptr;
        if ( point )
        {
            row.replicateIndex = point->replicateIndex;
            row.seed = point->seed;
        }
        row.metrics = [ & ] {
            QJsonObject metrics;
            for ( auto it = aggregate.metrics.constBegin();
                  it != aggregate.metrics.constEnd(); ++it )
            {
                if ( it->runCount == 0 )
                    continue; // never impute an unreported metric
                QJsonObject stat;
                stat.insert( QStringLiteral( "mean" ), it->mean );
                stat.insert( QStringLiteral( "population_std_dev" ),
                             it->populationStdDev );
                stat.insert( QStringLiteral( "min" ), it->min );
                stat.insert( QStringLiteral( "max" ), it->max );
                stat.insert( QStringLiteral( "run_count" ),
                             static_cast<double>( it->runCount ) );
                metrics.insert( it.key(), stat );
            }
            return metrics;
        }();
        if ( !row.runId.isEmpty() )
            row.errorSummary = errorEvidence.value( row.runId );
        // Output path from the recorded run artifact (role=output). The
        // sampler's point parameters do not carry the runner-injected output
        // key back, so reading them here made the column permanently empty.
        if ( !row.runId.isEmpty() )
        {
            const auto run = store.runById( row.runId );
            if ( run )
            {
                for ( const experiment::ExperimentRun::Artifact &artifact :
                      run.value().artifacts() )
                {
                    if ( artifact.role == QStringLiteral( "output" ) )
                    {
                        row.outputAssetPath = artifact.path;
                        break;
                    }
                }
            }
        }
        report.runTable.append( row );
    }

    // Status accounting from the rows themselves (self-consistent evidence).
    for ( const StudyRunRow &row : report.runTable )
    {
        if ( row.status == QStringLiteral( "recorded" )
             || row.status == QStringLiteral( "partial" ) )
            ++report.recordedCount;
        else if ( row.status == QStringLiteral( "failed" ) )
            ++report.failedCount;
        else if ( row.status == QStringLiteral( "cancelled" ) )
            ++report.cancelledCount;
        else
            ++report.missingCount; // missing / in_progress with no evidence
    }

    // Declared best (already gated by the spec contract in analysis).
    if ( !analysis.declaredBestPointId.isEmpty() )
    {
        QJsonObject best;
        best.insert( QStringLiteral( "point_id" ), analysis.declaredBestPointId );
        best.insert( QStringLiteral( "value" ), analysis.declaredBestValue );
        best.insert( QStringLiteral( "basis" ), analysis.declaredBestBasis );
        report.declaredBest = best;
    }

    // Mechanical teaching triples from the curves.
    for ( const SensitivityCurve &curve : analysis.curves )
    {
        if ( curve.points.size() < 2 )
            continue;
        TrendTriple triple;
        triple.parameterPath = curve.parameterPath;
        triple.metricName = curve.metricName;
        triple.trend = curve.trend;
        const CurvePoint &first = curve.points.first();
        const CurvePoint &last = curve.points.last();
        if ( curve.trend == QStringLiteral( "increasing" )
             || curve.trend == QStringLiteral( "decreasing" ) )
            triple.observation =
                QStringLiteral( "%1 %2s from %3 (at %4 = %5) to %6 (at %4 = %7) on the "
                                "reference slice" )
                    .arg( curve.metricName,
                          curve.trend == QStringLiteral( "increasing" )
                              ? QStringLiteral( "rise" )
                              : QStringLiteral( "fall" ),
                          formatValue( first.mean ), curve.parameterPath,
                          formatValue( first.dimensionValue ), formatValue( last.mean ),
                          formatValue( last.dimensionValue ) );
        else
        {
            bool constant = true;
            for ( const CurvePoint &point : curve.points )
            {
                if ( point.mean != first.mean )
                {
                    constant = false;
                    break;
                }
            }
            triple.observation =
                constant
                    ? QStringLiteral( "%1 remains constant at %2 across %3 = %4 … %5 on the "
                                      "reference slice" )
                          .arg( curve.metricName, formatValue( first.mean ),
                                curve.parameterPath, formatValue( first.dimensionValue ),
                                formatValue( last.dimensionValue ) )
                    : QStringLiteral( "%1 varies non-monotonically between %2 and %3 across %4 = "
                                      "%5 … %6 on the reference slice" )
                          .arg( curve.metricName,
                                formatValue( std::min( first.mean, last.mean ) ),
                                formatValue( std::max( first.mean, last.mean ) ),
                                curve.parameterPath, formatValue( first.dimensionValue ),
                                formatValue( last.dimensionValue ) );
        }
        report.narrative.append( triple );
    }

    if ( runnerSummary )
    {
        report.stoppedReason = runnerSummary->stoppedReason;
        report.elapsedMs = runnerSummary->elapsedMs;
    }
    return report;
}

Result<void> writeStudyReport( const StudyReport &report, const QString &path )
{
    const QJsonDocument document( report.toJson() );
    const QByteArray bytes = document.toJson( QJsonDocument::Indented );
    // R6: the single sidecar write authority — temp + fsync + atomic publish.
    const sicnu::platform::sidecar::WriteResult result = sicnu::platform::sidecar::write(
      { path.toUtf8().constData(),
        std::string( bytes.constData(), static_cast<std::size_t>( bytes.size() ) ), "" } );
    if ( !result )
        return Result<void>::failure( exportError(
            QStringLiteral( "study.report_write_failed" ),
            QStringLiteral( "cannot publish %1: %2" )
                .arg( path, QString::fromUtf8( result.error.c_str() ) ) ) );
    return Result<void>::success();
}
Result<QVector<SpatialDifferenceSummary>> summarizeStudyOutputs(
    experiment::ExperimentStore &store, experiment::MatrixLedger &ledger,
    const ParameterStudySpec &spec, const QVector<StudyPoint> &points,
    const QString &studyOutputDir, const ISpatialDifferenceSummarizer &summarizer )
{
    // The spec field is the DECLARATION; composition is this explicit call so
    // the report builder stays a pure projection of what it is handed.
    if ( !spec.spatialComparison )
        return Result<QVector<SpatialDifferenceSummary>>::success( {} );

    const QDir outputDir( studyOutputDir );
    const auto outputOf = [&outputDir]( const StudyPoint &point ) {
        return outputDir.filePath( point.pointId + QStringLiteral( "/output.tif" ) );
    };
    const auto hasRecordedOutput = [&]( const StudyPoint &point ) {
        const auto runsPage = ledger.runsForCell( point.pointId );
        if ( !runsPage )
            return Result<bool>::failure( runsPage.diagnostics() );
        for ( const QString &runId : runsPage.value() )
        {
            const auto run = store.runById( runId );
            if ( run && run.value().status() == dataset::RunStatus::Completed
                 && QFile::exists( outputOf( point ) ) )
                return Result<bool>::success( true );
        }
        return Result<bool>::success( false );
    };

    // Baseline: the reference point (every dimension at its reference ladder
    // value — the same median rule as the OAT sampler); for LHS, the first
    // recorded output in sample order.
    QString baselineOutput;
    if ( spec.strategy != SamplingStrategy::LatinHypercube )
    {
        for ( const StudyPoint &point : points )
        {
            bool atReference = true;
            for ( const ParameterDimension &dimension : spec.dimensions )
            {
                const auto ladder = dimensionLadder( dimension );
                const QString referenceText =
                    canonicalValueText( ladder.at( ( dimension.stepCount - 1 ) / 2 ) );
                if ( point.assignments.value( dimension.parameterPath ) != referenceText )
                {
                    atReference = false;
                    break;
                }
            }
            if ( atReference )
            {
                const auto recorded = hasRecordedOutput( point );
                if ( !recorded )
                    return Result<QVector<SpatialDifferenceSummary>>::failure(
                        recorded.diagnostics() );
                if ( recorded.value() )
                {
                    baselineOutput = outputOf( point );
                    break;
                }
            }
        }
    }
    if ( baselineOutput.isEmpty() && spec.strategy == SamplingStrategy::LatinHypercube )
    {
        // Only LHS has no guaranteed reference cell; grid/OAT either find the
        // median reference output above or fail closed below.
        for ( const StudyPoint &point : points )
        {
            const auto recorded = hasRecordedOutput( point );
            if ( !recorded )
                return Result<QVector<SpatialDifferenceSummary>>::failure(
                    recorded.diagnostics() );
            if ( recorded.value() )
            {
                baselineOutput = outputOf( point );
                break;
            }
        }
    }
    if ( baselineOutput.isEmpty() )
        return Result<QVector<SpatialDifferenceSummary>>::failure( exportError(
            QStringLiteral( "study.spatial_no_baseline" ),
            QStringLiteral( "spatial comparison declared but no recorded output exists "
                             "to serve as the baseline" ) ) );

    QVector<SpatialDifferenceSummary> summaries;
    for ( const StudyPoint &point : points )
    {
        const QString output = outputOf( point );
        if ( QFileInfo( output ).absoluteFilePath()
             == QFileInfo( baselineOutput ).absoluteFilePath() )
            continue;
        const auto recorded = hasRecordedOutput( point );
        if ( !recorded )
            // Same rule as the baseline walks above: a failed ledger/store
            // lookup must surface, not fold into "no record" — the skip below
            // is only for points that verifiably recorded nothing (#1448).
            return Result<QVector<SpatialDifferenceSummary>>::failure(
                recorded.diagnostics() );
        if ( !recorded.value() )
            continue; // no evidence to compare — never fabricated
        const auto summary = summarizer.summarize( baselineOutput, output );
        if ( !summary )
            return Result<QVector<SpatialDifferenceSummary>>::failure( summary.diagnostics() );
        summaries.append( summary.value() );
    }
    return Result<QVector<SpatialDifferenceSummary>>::success( summaries );
}

} // namespace sicnu::study
