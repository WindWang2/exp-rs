// study_spec.cpp — ParameterStudySpec serialization + typed validation.
#include "study/study_spec.h"

#include <QJsonArray>
#include <QSet>

#include <algorithm>
#include <cmath>
#include <limits>

namespace sicnu::study
{
namespace
{

Diagnostic specError( const QString &code, const QString &message )
{
    Diagnostic d;
    d.code = code;
    d.message = message;
    d.severity = sicnu::data::DiagnosticSeverity::Error;
    return d;
}

Result<qint64> strictIntegerMember( const QJsonObject &object, const QString &member,
                                    qint64 defaultValue, double minimum, double maximum )
{
    const QJsonValue value = object.value( member );
    if ( value.isUndefined() )
        return Result<qint64>::success( defaultValue );
    if ( !value.isDouble() )
        return Result<qint64>::failure( specError(
            QStringLiteral( "study.spec_invalid_type" ),
            QStringLiteral( "%1 must be an integer" ).arg( member ) ) );
    const double raw = value.toDouble();
    if ( !std::isfinite( raw ) || std::floor( raw ) != raw || raw < minimum || raw > maximum )
        return Result<qint64>::failure( specError(
            QStringLiteral( "study.spec_invalid_type" ),
            QStringLiteral( "%1 must be an integer in range" ).arg( member ) ) );
    return Result<qint64>::success( static_cast<qint64>( raw ) );
}

Result<bool> strictBoolMember( const QJsonObject &object, const QString &member,
                               bool defaultValue )
{
    const QJsonValue value = object.value( member );
    if ( value.isUndefined() )
        return Result<bool>::success( defaultValue );
    if ( !value.isBool() )
        return Result<bool>::failure( specError(
            QStringLiteral( "study.spec_invalid_type" ),
            QStringLiteral( "%1 must be a boolean" ).arg( member ) ) );
    return Result<bool>::success( value.toBool() );
}

Result<double> strictDoubleMember( const QJsonObject &object, const QString &member,
                                   double defaultValue )
{
    const QJsonValue value = object.value( member );
    if ( value.isUndefined() )
        return Result<double>::success( defaultValue );
    if ( !value.isDouble() || !std::isfinite( value.toDouble() ) )
        return Result<double>::failure( specError(
            QStringLiteral( "study.spec_invalid_type" ),
            QStringLiteral( "%1 must be a finite number" ).arg( member ) ) );
    return Result<double>::success( value.toDouble() );
}

} // namespace

Diagnostic studyError( const QString &code, const QString &message )
{
    return specError( code, message );
}

QString samplingStrategyToString( SamplingStrategy strategy )
{
    switch ( strategy )
    {
        case SamplingStrategy::Grid:
            return QStringLiteral( "grid" );
        case SamplingStrategy::OneAtATime:
            return QStringLiteral( "oat" );
        case SamplingStrategy::LatinHypercube:
            return QStringLiteral( "lhs" );
    }
    return QStringLiteral( "grid" );
}

std::optional<SamplingStrategy> samplingStrategyFromString( const QString &text )
{
    if ( text == QStringLiteral( "grid" ) )
        return SamplingStrategy::Grid;
    if ( text == QStringLiteral( "oat" ) )
        return SamplingStrategy::OneAtATime;
    if ( text == QStringLiteral( "lhs" ) )
        return SamplingStrategy::LatinHypercube;
    return std::nullopt;
}

Result<void> ParameterStudySpec::validate() const
{
    if ( studyId.isEmpty() )
        return Result<void>::failure(
            specError( QStringLiteral( "study.spec_invalid_study_id" ),
                       QStringLiteral( "study requires a study id" ) ) );
    if ( experimentId.isEmpty() )
        return Result<void>::failure(
            specError( QStringLiteral( "study.spec_invalid_experiment_id" ),
                       QStringLiteral( "study requires the target experiment id" ) ) );
    if ( algorithmId.isEmpty() )
        return Result<void>::failure(
            specError( QStringLiteral( "study.spec_invalid_algorithm_id" ),
                       QStringLiteral( "study requires the submitted algorithm id" ) ) );
    if ( baseParameters.contains( QStringLiteral( "output" ) ) )
        return Result<void>::failure(
            specError( QStringLiteral( "study.spec_output_reserved" ),
                       QStringLiteral( "base_parameters must not set \"output\" — the runner "
                                        "assigns one stable output per point" ) ) );
    if ( dimensions.isEmpty() )
        return Result<void>::failure(
            specError( QStringLiteral( "study.spec_no_dimensions" ),
                       QStringLiteral( "a sensitivity study requires at least one parameter dimension" ) ) );

    QSet<QString> paths;
    for ( const ParameterDimension &dim : dimensions )
    {
        if ( dim.parameterPath.isEmpty() )
            return Result<void>::failure(
                specError( QStringLiteral( "study.spec_invalid_dimension_path" ),
                           QStringLiteral( "every dimension requires a parameter path" ) ) );
        // The span itself must be finite: min=-DBL_MAX/max=DBL_MAX passes the
        // endpoint check but overflows to an infinite ladder.
        if ( !std::isfinite( dim.minValue ) || !std::isfinite( dim.maxValue )
             || !( dim.minValue < dim.maxValue )
             || !std::isfinite( dim.maxValue - dim.minValue ) )
            return Result<void>::failure(
                specError( QStringLiteral( "study.spec_invalid_dimension_range" ),
                           QStringLiteral( "dimension %1 requires min < max (finite,"
                                           " non-overflowing span)" )
                               .arg( dim.parameterPath ) ) );
        if ( dim.stepCount < 2 || dim.stepCount > experiment::kMaxMatrixCells )
            return Result<void>::failure(
                specError( QStringLiteral( "study.spec_invalid_dimension_steps" ),
                           QStringLiteral( "dimension %1 requires a ladder of 2..%2 values" )
                               .arg( dim.parameterPath )
                               .arg( experiment::kMaxMatrixCells ) ) );
        if ( dim.parameterPath == QStringLiteral( "seed" ) )
            return Result<void>::failure(
                specError( QStringLiteral( "study.spec_reserved_dimension" ),
                           QStringLiteral( "\"seed\" is a reserved dimension path — replicate "
                                            "seeds are part of the budget, not a swept "
                                            "parameter" ) ) );
        if ( paths.contains( dim.parameterPath ) )
            return Result<void>::failure(
                specError( QStringLiteral( "study.spec_duplicate_dimension" ),
                           QStringLiteral( "duplicate dimension %1" ).arg( dim.parameterPath ) ) );
        paths.insert( dim.parameterPath );
    }

    if ( metricNames.isEmpty() )
        return Result<void>::failure(
            specError( QStringLiteral( "study.spec_no_metrics" ),
                       QStringLiteral( "a study requires at least one metric to aggregate" ) ) );
    QSet<QString> metrics;
    for ( const QString &metric : metricNames )
    {
        if ( metric.isEmpty() )
            return Result<void>::failure(
                specError( QStringLiteral( "study.spec_no_metrics" ),
                           QStringLiteral( "metric names must be non-empty" ) ) );
        if ( metrics.contains( metric ) )
            return Result<void>::failure(
                specError( QStringLiteral( "study.spec_duplicate_metric" ),
                           QStringLiteral( "duplicate metric %1" ).arg( metric ) ) );
        metrics.insert( metric );
    }
    for ( const StudyMetricSpec &objective : objectiveMetrics )
    {
        if ( !metrics.contains( objective.name ) )
            return Result<void>::failure(
                specError( QStringLiteral( "study.spec_unknown_metric" ),
                           QStringLiteral( "objective metric %1 is not an aggregated metric" )
                               .arg( objective.name ) ) );
    }
    if ( !objectiveMetric.isEmpty() && !metrics.contains( objectiveMetric ) )
        return Result<void>::failure(
            specError( QStringLiteral( "study.spec_unknown_metric" ),
                       QStringLiteral( "declared task metric %1 is not an aggregated metric" )
                           .arg( objectiveMetric ) ) );

    if ( !objectiveMetric.isEmpty() )
    {
        const bool declared =
            std::any_of( objectiveMetrics.cbegin(), objectiveMetrics.cend(),
                         [&]( const StudyMetricSpec &objective ) {
                             return objective.name == objectiveMetric;
                         } );
        if ( !declared )
            return Result<void>::failure(
                specError( QStringLiteral( "study.spec_missing_direction" ),
                           QStringLiteral( "declared task metric %1 requires an "
                                            "objective_metrics entry with its direction" )
                               .arg( objectiveMetric ) ) );
    }

    if ( spatialEpsilon < 0.0 || !std::isfinite( spatialEpsilon ) )
        return Result<void>::failure(
            specError( QStringLiteral( "study.spec_invalid_epsilon" ),
                       QStringLiteral( "spatial epsilon must be a finite value >= 0" ) ) );

    const StudyBudget &b = budget;
    // The seed rides the JSON document as a number; beyond 2^53-1 it would
    // silently change on a save/load roundtrip and fork the sampler stream.
    if ( b.maxRuns < 1 || b.maxInFlight < 1 || b.maxInFlight > kStudyMaxInFlightBound
         || b.seedReplicates < 1 || b.perRunTimeoutMs < 1 || b.seed > ( Q_UINT64_C( 1 ) << 53 ) - 1 )
        return Result<void>::failure(
            specError( QStringLiteral( "study.spec_invalid_budget" ),
                       QStringLiteral( "budget requires maxRuns >= 1, 1 <= maxInFlight <= %1, "
                                        "seedReplicates >= 1, perRunTimeoutMs >= 1 and "
                                        "seed <= 2^53-1 (JSON number fidelity)" )
                           .arg( kStudyMaxInFlightBound ) ) );
    if ( b.maxRuns > experiment::kMaxMatrixCells )
        return Result<void>::failure(
            specError( QStringLiteral( "study.spec_budget_over_cap" ),
                       QStringLiteral( "maxRuns %1 exceeds the sweep cap %2 — narrow the study, "
                                        "it will not be truncated" )
                           .arg( b.maxRuns )
                           .arg( experiment::kMaxMatrixCells ) ) );
    return Result<void>::success();
}

QJsonObject ParameterStudySpec::toJson() const
{
    QJsonObject json;
    json.insert( QStringLiteral( "schema_version" ), kStudySpecSchemaVersion );
    json.insert( QStringLiteral( "study_id" ), studyId );
    json.insert( QStringLiteral( "experiment_id" ), experimentId );
    json.insert( QStringLiteral( "algorithm_id" ), algorithmId );
    json.insert( QStringLiteral( "base_parameters" ), baseParameters );

    QJsonObject sampling;
    sampling.insert( QStringLiteral( "strategy" ), samplingStrategyToString( strategy ) );
    json.insert( QStringLiteral( "sampling" ), sampling );

    QJsonArray dims;
    for ( const ParameterDimension &dim : dimensions )
    {
        QJsonObject d;
        d.insert( QStringLiteral( "parameter_path" ), dim.parameterPath );
        d.insert( QStringLiteral( "min_value" ), dim.minValue );
        d.insert( QStringLiteral( "max_value" ), dim.maxValue );
        d.insert( QStringLiteral( "step_count" ), static_cast<double>( dim.stepCount ) );
        dims.append( d );
    }
    json.insert( QStringLiteral( "dimensions" ), dims );

    QJsonObject budgetJson;
    budgetJson.insert( QStringLiteral( "max_runs" ), static_cast<double>( budget.maxRuns ) );
    budgetJson.insert( QStringLiteral( "max_in_flight" ), static_cast<double>( budget.maxInFlight ) );
    budgetJson.insert( QStringLiteral( "per_run_timeout_ms" ),
                       static_cast<double>( budget.perRunTimeoutMs ) );
    budgetJson.insert( QStringLiteral( "seed_replicates" ),
                       static_cast<double>( budget.seedReplicates ) );
    budgetJson.insert( QStringLiteral( "seed" ), static_cast<double>( budget.seed ) );
    json.insert( QStringLiteral( "budget" ), budgetJson );

    QJsonArray metricsJson;
    for ( const QString &metric : metricNames )
        metricsJson.append( metric );
    json.insert( QStringLiteral( "metrics" ), metricsJson );

    QJsonArray objectiveJson;
    for ( const StudyMetricSpec &objective : objectiveMetrics )
    {
        QJsonObject o;
        o.insert( QStringLiteral( "name" ), objective.name );
        o.insert( QStringLiteral( "maximize" ), objective.maximize );
        objectiveJson.append( o );
    }
    json.insert( QStringLiteral( "objective_metrics" ), objectiveJson );
    json.insert( QStringLiteral( "objective_metric" ), objectiveMetric );
    json.insert( QStringLiteral( "spatial_comparison" ), spatialComparison );
    json.insert( QStringLiteral( "spatial_epsilon" ), spatialEpsilon );
    return json;
}

Result<ParameterStudySpec> ParameterStudySpec::fromJson( const QJsonObject &json )
{
    if ( !json.contains( QStringLiteral( "schema_version" ) )
         || json.value( QStringLiteral( "schema_version" ) ).toInt() != kStudySpecSchemaVersion )
        return Result<ParameterStudySpec>::failure(
            specError( QStringLiteral( "study.spec_unsupported_version" ),
                       QStringLiteral( "study spec requires schema_version %1" )
                           .arg( kStudySpecSchemaVersion ) ) );

    // A specification is load-bearing: a key the reader does not know could
    // silently change the study's meaning, so it is refused instead of skipped.
    static const QSet<QString> kAllowedKeys = {
        QStringLiteral( "schema_version" ), QStringLiteral( "study_id" ),
        QStringLiteral( "experiment_id" ),  QStringLiteral( "algorithm_id" ),
        QStringLiteral( "base_parameters" ), QStringLiteral( "sampling" ),
        QStringLiteral( "dimensions" ),     QStringLiteral( "budget" ),
        QStringLiteral( "metrics" ),        QStringLiteral( "objective_metrics" ),
        QStringLiteral( "objective_metric" ), QStringLiteral( "spatial_comparison" ),
        QStringLiteral( "spatial_epsilon" ),
    };
    for ( auto it = json.constBegin(); it != json.constEnd(); ++it )
    {
        if ( !kAllowedKeys.contains( it.key() ) )
            return Result<ParameterStudySpec>::failure(
                specError( QStringLiteral( "study.spec_unknown_field" ),
                           QStringLiteral( "unknown study spec field %1" ).arg( it.key() ) ) );
    }
    // Nested objects get the same treatment — a typo'd key inside "budget"
    // would otherwise silently mean "default".
    const auto refuseUnknownIn = []( const QJsonObject &object,
                                     const QSet<QString> &allowed,
                                     const QString &context ) -> Result<ParameterStudySpec> {
        for ( auto nested = object.constBegin(); nested != object.constEnd(); ++nested )
        {
            if ( !allowed.contains( nested.key() ) )
                return Result<ParameterStudySpec>::failure(
                    specError( QStringLiteral( "study.spec_unknown_field" ),
                               QStringLiteral( "unknown field %1 in %2" )
                                   .arg( nested.key(), context ) ) );
        }
        return Result<ParameterStudySpec>::success( ParameterStudySpec{} );
    };
    if ( auto result = refuseUnknownIn(
             json.value( QStringLiteral( "sampling" ) ).toObject(),
             { QStringLiteral( "strategy" ) }, QStringLiteral( "sampling" ) );
         !result )
        return result;
    if ( auto result = refuseUnknownIn(
             json.value( QStringLiteral( "budget" ) ).toObject(),
             { QStringLiteral( "max_runs" ), QStringLiteral( "max_in_flight" ),
               QStringLiteral( "per_run_timeout_ms" ), QStringLiteral( "seed_replicates" ),
               QStringLiteral( "seed" ) },
             QStringLiteral( "budget" ) );
         !result )
        return result;
    const QJsonArray checkingDimensions = json.value( QStringLiteral( "dimensions" ) ).toArray();
    for ( const auto &entry : checkingDimensions )
    {
        if ( auto result = refuseUnknownIn(
                 entry.toObject(),
                 { QStringLiteral( "parameter_path" ), QStringLiteral( "min_value" ),
                   QStringLiteral( "max_value" ), QStringLiteral( "step_count" ) },
                 QStringLiteral( "dimensions" ) );
             !result )
            return result;
    }
    const QJsonArray checkingObjectives =
        json.value( QStringLiteral( "objective_metrics" ) ).toArray();
    for ( const auto &entry : checkingObjectives )
    {
        if ( auto result = refuseUnknownIn( entry.toObject(),
                                            { QStringLiteral( "name" ),
                                              QStringLiteral( "maximize" ) },
                                            QStringLiteral( "objective_metrics" ) );
             !result )
            return result;
    }

    ParameterStudySpec spec;
    spec.studyId = json.value( QStringLiteral( "study_id" ) ).toString();
    spec.experimentId = json.value( QStringLiteral( "experiment_id" ) ).toString();
    spec.algorithmId = json.value( QStringLiteral( "algorithm_id" ) ).toString();
    spec.baseParameters = json.value( QStringLiteral( "base_parameters" ) ).toObject();

    const QString strategyText =
        json.value( QStringLiteral( "sampling" ) ).toObject().value( QStringLiteral( "strategy" ) ).toString();
    const auto strategy = samplingStrategyFromString( strategyText );
    if ( !strategy )
        return Result<ParameterStudySpec>::failure(
            specError( QStringLiteral( "study.spec_invalid_strategy" ),
                       QStringLiteral( "unknown sampling strategy %1" ).arg( strategyText ) ) );
    spec.strategy = *strategy;

    const QJsonArray dims = json.value( QStringLiteral( "dimensions" ) ).toArray();
    for ( const auto &value : dims )
    {
        const QJsonObject d = value.toObject();
        if ( d.isEmpty() )
            return Result<ParameterStudySpec>::failure(
                specError( QStringLiteral( "study.spec_invalid_dimension" ),
                           QStringLiteral( "every dimension must be an object" ) ) );
        ParameterDimension dim;
        dim.parameterPath = d.value( QStringLiteral( "parameter_path" ) ).toString();
        if ( auto value = strictDoubleMember( d, QStringLiteral( "min_value" ), 0.0 ); !value )
            return Result<ParameterStudySpec>::failure( value.diagnostics() );
        else
            dim.minValue = value.value();
        if ( auto value = strictDoubleMember( d, QStringLiteral( "max_value" ), 0.0 ); !value )
            return Result<ParameterStudySpec>::failure( value.diagnostics() );
        else
            dim.maxValue = value.value();
        if ( auto value = strictIntegerMember( d, QStringLiteral( "step_count" ), 0, 2.0,
                                               static_cast<double>( experiment::kMaxMatrixCells ) );
             !value )
            return Result<ParameterStudySpec>::failure( value.diagnostics() );
        else
            dim.stepCount = static_cast<int>( value.value() );
        spec.dimensions.append( dim );
    }

    const QJsonObject budgetJson = json.value( QStringLiteral( "budget" ) ).toObject();
    if ( !budgetJson.isEmpty() )
    {
        const double intMax = static_cast<double>( std::numeric_limits<int>::max() );
        if ( auto value = strictIntegerMember( budgetJson, QStringLiteral( "max_runs" ),
                                               spec.budget.maxRuns, 1.0, intMax );
             !value )
            return Result<ParameterStudySpec>::failure( value.diagnostics() );
        else
            spec.budget.maxRuns = static_cast<int>( value.value() );
        if ( auto value = strictIntegerMember( budgetJson, QStringLiteral( "max_in_flight" ),
                                               spec.budget.maxInFlight, 1.0, intMax );
             !value )
            return Result<ParameterStudySpec>::failure( value.diagnostics() );
        else
            spec.budget.maxInFlight = static_cast<int>( value.value() );
        if ( auto value = strictIntegerMember( budgetJson, QStringLiteral( "per_run_timeout_ms" ),
                                               spec.budget.perRunTimeoutMs, 0.0, intMax );
             !value )
            return Result<ParameterStudySpec>::failure( value.diagnostics() );
        else
            spec.budget.perRunTimeoutMs = static_cast<int>( value.value() );
        if ( auto value = strictIntegerMember( budgetJson, QStringLiteral( "seed_replicates" ),
                                               spec.budget.seedReplicates, 1.0, intMax );
             !value )
            return Result<ParameterStudySpec>::failure( value.diagnostics() );
        else
            spec.budget.seedReplicates = static_cast<int>( value.value() );
        // A JSON integer is exact only through 2^53-1; larger seeds cannot
        // survive the document roundtrip unchanged.
        if ( auto value = strictIntegerMember( budgetJson, QStringLiteral( "seed" ),
                                               static_cast<qint64>( spec.budget.seed ), 0.0,
                                               9007199254740991.0 );
             !value )
            return Result<ParameterStudySpec>::failure( value.diagnostics() );
        else
            spec.budget.seed = static_cast<quint64>( value.value() );
    }

    const QJsonArray metrics = json.value( QStringLiteral( "metrics" ) ).toArray();
    for ( const auto &metric : metrics )
        spec.metricNames.append( metric.toString() );

    const QJsonArray objectiveMetrics = json.value( QStringLiteral( "objective_metrics" ) ).toArray();
    for ( const auto &entry : objectiveMetrics )
    {
        const QJsonObject o = entry.toObject();
        StudyMetricSpec metricSpec;
        metricSpec.name = o.value( QStringLiteral( "name" ) ).toString();
        if ( auto value = strictBoolMember( o, QStringLiteral( "maximize" ), true ); !value )
            return Result<ParameterStudySpec>::failure( value.diagnostics() );
        else
            metricSpec.maximize = value.value();
        spec.objectiveMetrics.append( metricSpec );
    }
    spec.objectiveMetric = json.value( QStringLiteral( "objective_metric" ) ).toString();
    if ( auto value = strictBoolMember( json, QStringLiteral( "spatial_comparison" ), false ); !value )
        return Result<ParameterStudySpec>::failure( value.diagnostics() );
    else
        spec.spatialComparison = value.value();
    if ( auto value = strictDoubleMember( json, QStringLiteral( "spatial_epsilon" ), 0.0 ); !value )
        return Result<ParameterStudySpec>::failure( value.diagnostics() );
    else
        spec.spatialEpsilon = value.value();

    const auto validation = spec.validate();
    if ( !validation )
        return Result<ParameterStudySpec>::failure( validation.diagnostics() );
    return Result<ParameterStudySpec>::success( spec );
}

} // namespace sicnu::study
