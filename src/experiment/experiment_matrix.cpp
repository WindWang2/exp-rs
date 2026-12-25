// experiment_matrix.cpp — Experiment Matrix (goal M5).
//
// Descriptor/ledger/aggregator over the existing ExperimentStore. The
// execution chain stays untouched: nothing here submits a run.
#include "experiment_matrix.h"

#include "../data/data_result.h"
#include "../data/execution_fingerprint.h" // canonicalizeJsonRfc8785
#include "metric_path.h"

#include <QCryptographicHash>
#include <QJsonArray>
#include <QSet>

#include <algorithm>
#include <cmath>

namespace sicnu::experiment
{

using sicnu::data::Diagnostic;
using sicnu::data::DiagnosticSeverity;
using sicnu::data::Result;

namespace
{

Diagnostic matrixError( const QString &code, const QString &message )
{
    return Diagnostic{ code, message, DiagnosticSeverity::Error };
}

bool isCorruptRunRead( const QVector<Diagnostic> &diagnostics )
{
    return !diagnostics.isEmpty() &&
           diagnostics.constFirst().code == QLatin1String( "experiment.run_corrupt" );
}

QString roleKeyFor( AxisRole role )
{
    switch ( role )
    {
        case AxisRole::DatasetVersion:
            return QStringLiteral( "dataset_version" );
        case AxisRole::SplitManifest:
            return QStringLiteral( "split_manifest" );
        case AxisRole::Model:
            return QStringLiteral( "model" );
        case AxisRole::Seed:
            return QStringLiteral( "seed" );
        case AxisRole::Tag:
            return QStringLiteral( "tag" );
    }
    return QStringLiteral( "tag" );
}

/// Canonical serialization of one cell's assignments — the cellId basis.
QJsonObject cellIdentityJson( const QHash<QString, QString> &assignments )
{
    QJsonObject json;
    for ( auto it = assignments.constBegin(); it != assignments.constEnd(); ++it )
        json.insert( it.key(), it.value() );
    return json;
}

} // namespace

QString matrixCellId( const QString &matrixId, const QHash<QString, QString> &assignments )
{
    QJsonObject identity;
    identity.insert( QStringLiteral( "matrix_id" ), matrixId );
    identity.insert( QStringLiteral( "assignments" ), cellIdentityJson( assignments ) );
    return QString::fromUtf8(
        QCryptographicHash::hash( sicnu::data::canonicalizeJsonRfc8785( identity ),
                                  QCryptographicHash::Sha256 )
            .toHex() );
}

QString axisRoleToString( AxisRole role )
{
    return roleKeyFor( role );
}

std::optional<AxisRole> axisRoleFromString( const QString &text )
{
    if ( text == QStringLiteral( "dataset_version" ) )
        return AxisRole::DatasetVersion;
    if ( text == QStringLiteral( "split_manifest" ) )
        return AxisRole::SplitManifest;
    if ( text == QStringLiteral( "model" ) )
        return AxisRole::Model;
    if ( text == QStringLiteral( "seed" ) )
        return AxisRole::Seed;
    if ( text == QStringLiteral( "tag" ) )
        return AxisRole::Tag;
    return std::nullopt;
}

QJsonObject MatrixCell::toJson() const
{
    QJsonObject json;
    json.insert( QStringLiteral( "cell_id" ), cellId );
    json.insert( QStringLiteral( "assignments" ), cellIdentityJson( assignments ) );
    json.insert( QStringLiteral( "pins" ), pins.toJson() );
    return json;
}

Result<MatrixCell> MatrixCell::fromJson( const QJsonObject &json )
{
    MatrixCell cell;
    cell.cellId = json.value( QStringLiteral( "cell_id" ) ).toString();
    const QJsonObject assignments = json.value( QStringLiteral( "assignments" ) ).toObject();
    for ( auto it = assignments.constBegin(); it != assignments.constEnd(); ++it )
        cell.assignments.insert( it.key(), it.value().toString() );
    const auto pins = RunPins::fromJson( json.value( QStringLiteral( "pins" ) ).toObject() );
    if ( !pins )
        return Result<MatrixCell>::failure( pins.diagnostics() );
    cell.pins = pins.value();
    if ( cell.cellId.isEmpty() )
        return Result<MatrixCell>::failure( matrixError(
            QStringLiteral( "experiment.matrix_invalid" ),
            QStringLiteral( "cell requires a cell id" ) ) );
    return Result<MatrixCell>::success( cell );
}

Result<void> MatrixDescriptor::validate() const
{
    if ( matrixId.isEmpty() )
        return Result<void>::failure( matrixError( QStringLiteral( "experiment.matrix_invalid" ),
                                                   QStringLiteral( "matrix requires an id" ) ) );
    if ( experimentId.isEmpty() )
        return Result<void>::failure( matrixError(
            QStringLiteral( "experiment.matrix_invalid" ),
            QStringLiteral( "matrix requires the target experiment id" ) ) );
    if ( workflowId.isEmpty() )
        return Result<void>::failure( matrixError(
            QStringLiteral( "experiment.matrix_invalid" ),
            QStringLiteral( "matrix requires the submitted workflow id" ) ) );
    if ( axes.isEmpty() )
        return Result<void>::failure( matrixError( QStringLiteral( "experiment.matrix_invalid" ),
                                                   QStringLiteral( "matrix requires at least one axis" ) ) );
    QSet<QString> axisNames;
    // #1785 (WE-31): pin roles must be unique — a second axis with the same
    // pin role silently overwrites the earlier axis's pin while cells keep
    // distinct ids, so two "different" cells submit identical runs. Tag
    // axes carry no pin and may repeat.
    QSet<int> pinRoles;
    // #1786 (WE-32): seeds dedupe on their NUMERIC value and align with the
    // bundle-import bound — a JSON double round-trips exactly only below
    // 2^53, and spellings like "01"/"+1" must not inflate the cell count
    // as distinct-but-equal seeds.
    static constexpr quint64 kMaxLosslessSeed = 9007199254740992ULL; // 2^53
    qint64 product = 1;
    for ( const MatrixAxis &axis : axes )
    {
        if ( axis.name.isEmpty() )
            return Result<void>::failure( matrixError(
                QStringLiteral( "experiment.matrix_invalid" ),
                QStringLiteral( "every axis requires a name" ) ) );
        if ( axisNames.contains( axis.name ) )
            return Result<void>::failure( matrixError(
                QStringLiteral( "experiment.matrix_invalid" ),
                QStringLiteral( "duplicate axis name %1" ).arg( axis.name ) ) );
        axisNames.insert( axis.name );
        if ( axis.role != AxisRole::Tag )
        {
            if ( pinRoles.contains( int( axis.role ) ) )
                return Result<void>::failure( matrixError(
                    QStringLiteral( "experiment.matrix_invalid" ),
                    QStringLiteral( "duplicate axis role %1: a pin role may appear on"
                                    " at most one axis (later axes would silently"
                                    " overwrite the earlier pin)" )
                        .arg( axisRoleToString( axis.role ) ) ) );
            pinRoles.insert( int( axis.role ) );
        }
        if ( axis.values.isEmpty() )
            return Result<void>::failure( matrixError(
                QStringLiteral( "experiment.matrix_invalid" ),
                QStringLiteral( "axis %1 requires at least one value" ).arg( axis.name ) ) );
        QSet<QString> distinct;
        QSet<quint64> distinctSeeds;
        for ( const QString &value : axis.values )
        {
            if ( value.isEmpty() )
                return Result<void>::failure( matrixError(
                    QStringLiteral( "experiment.matrix_invalid" ),
                    QStringLiteral( "axis %1 has an empty value" ).arg( axis.name ) ) );
            if ( distinct.contains( value ) )
                return Result<void>::failure( matrixError(
                    QStringLiteral( "experiment.matrix_invalid" ),
                    QStringLiteral( "axis %1 has duplicate value %2" )
                        .arg( axis.name, value ) ) );
            distinct.insert( value );
            if ( axis.role == AxisRole::Seed )
            {
                // Canonical decimal only: digits, no sign, no leading zero
                // ("0" itself allowed). Anything else is a spelling that
                // normalizes to another seed's value — refuse it instead of
                // counting the same experiment twice.
                bool canonical = value.size() > 0
                                 && ( value.size() == 1 || value.at( 0 ) != QLatin1Char( '0' ) );
                for ( const QChar ch : value )
                    canonical = canonical && ch.isDigit();
                bool numericOk = false;
                const quint64 seedValue = value.toULongLong( &numericOk );
                if ( !canonical || !numericOk )
                    return Result<void>::failure( matrixError(
                        QStringLiteral( "experiment.matrix_invalid" ),
                        QStringLiteral( "seed axis %1 value '%2' is not a canonical"
                                        " decimal integer" )
                            .arg( axis.name, value ) ) );
                if ( seedValue >= kMaxLosslessSeed )
                    return Result<void>::failure( matrixError(
                        QStringLiteral( "experiment.matrix_invalid" ),
                        QStringLiteral( "seed axis %1 value %2 must stay below 2^53"
                                        " (bundle import refuses larger seeds)" )
                            .arg( axis.name, value ) ) );
                if ( distinctSeeds.contains( seedValue ) )
                    return Result<void>::failure( matrixError(
                        QStringLiteral( "experiment.matrix_invalid" ),
                        QStringLiteral( "seed axis %1 has duplicate seed value %2" )
                            .arg( axis.name, value ) ) );
                distinctSeeds.insert( seedValue );
            }
        }
        product *= axis.values.size();
        if ( product > kMaxMatrixCells )
            return Result<void>::failure( matrixError(
                QStringLiteral( "experiment.matrix_too_large" ),
                QStringLiteral( "matrix product %1 exceeds the %2-cell bound" )
                    .arg( product )
                    .arg( kMaxMatrixCells ) ) );
    }
    return Result<void>::success();
}

Result<QVector<MatrixCell>> MatrixDescriptor::enumerateCells() const
{
    const auto validated = validate();
    if ( !validated )
        return Result<QVector<MatrixCell>>::failure( validated.diagnostics() );

    QVector<MatrixCell> cells;
    cells.append( MatrixCell{} ); // seed cell grows axis by axis
    for ( const MatrixAxis &axis : axes )
    {
        QVector<MatrixCell> expanded;
        expanded.reserve( cells.size() * axis.values.size() );
        for ( const MatrixCell &partial : cells )
        {
            for ( const QString &value : axis.values )
            {
                MatrixCell cell = partial;
                cell.assignments.insert( axis.name, value );
                switch ( axis.role )
                {
                    case AxisRole::DatasetVersion:
                        cell.pins.datasetVersionId = value;
                        break;
                    case AxisRole::SplitManifest:
                        cell.pins.splitManifestId = value;
                        break;
                    case AxisRole::Model:
                        cell.pins.modelId = value;
                        break;
                    case AxisRole::Seed:
                    {
                        bool ok = false;
                        const quint64 seed = value.toULongLong( &ok, 10 );
                        if ( !ok )
                            return Result<QVector<MatrixCell>>::failure( matrixError(
                                QStringLiteral( "experiment.matrix_invalid" ),
                                QStringLiteral( "seed axis %1 has non-integer value %2" )
                                    .arg( axis.name, value ) ) );
                        cell.pins.seed = seed;
                        cell.pins.hasSeed = true;
                        break;
                    }
                    case AxisRole::Tag:
                        break;
                }
                expanded.append( cell );
            }
        }
        cells = expanded;
    }

    // Cell identity last, once every assignment is in place: SHA-256 over
    // the canonical RFC-8785 form of {matrix_id, assignments} (see
    // matrixCellId). The matrix id is part of the identity (review round 1):
    // two matrices with identical assignment sets are DIFFERENT experiments,
    // so their ledgers and aggregates must never co-mingle.
    for ( MatrixCell &cell : cells )
        cell.cellId = matrixCellId( matrixId, cell.assignments );
    return Result<QVector<MatrixCell>>::success( cells );
}

QJsonObject MatrixDescriptor::toJson() const
{
    QJsonObject json;
    json.insert( QStringLiteral( "matrix_id" ), matrixId );
    json.insert( QStringLiteral( "experiment_id" ), experimentId );
    json.insert( QStringLiteral( "workflow_id" ), workflowId );
    json.insert( QStringLiteral( "name" ), name );
    json.insert( QStringLiteral( "objective" ), objective );
    QJsonArray axisArray;
    for ( const MatrixAxis &axis : axes )
    {
        QJsonObject item;
        item.insert( QStringLiteral( "name" ), axis.name );
        item.insert( QStringLiteral( "role" ), axisRoleToString( axis.role ) );
        item.insert( QStringLiteral( "values" ),
                     QJsonArray::fromStringList(
                         QStringList( axis.values.cbegin(), axis.values.cend() ) ) );
        axisArray.append( item );
    }
    json.insert( QStringLiteral( "axes" ), axisArray );
    return json;
}

Result<MatrixDescriptor> MatrixDescriptor::fromJson( const QJsonObject &json )
{
    MatrixDescriptor descriptor;
    descriptor.matrixId = json.value( QStringLiteral( "matrix_id" ) ).toString();
    descriptor.experimentId = json.value( QStringLiteral( "experiment_id" ) ).toString();
    descriptor.workflowId = json.value( QStringLiteral( "workflow_id" ) ).toString();
    descriptor.name = json.value( QStringLiteral( "name" ) ).toString();
    descriptor.objective = json.value( QStringLiteral( "objective" ) ).toString();
    for ( const QJsonValue &value : json.value( QStringLiteral( "axes" ) ).toArray() )
    {
        const QJsonObject item = value.toObject();
        MatrixAxis axis;
        axis.name = item.value( QStringLiteral( "name" ) ).toString();
        const auto role = axisRoleFromString( item.value( QStringLiteral( "role" ) ).toString() );
        if ( !role )
            return Result<MatrixDescriptor>::failure( matrixError(
                QStringLiteral( "experiment.matrix_invalid" ),
                QStringLiteral( "axis %1 has an unknown role" ).arg( axis.name ) ) );
        axis.role = *role;
        for ( const QJsonValue &entry : item.value( QStringLiteral( "values" ) ).toArray() )
            axis.values.append( entry.toString() );
        descriptor.axes.append( axis );
    }
    return Result<MatrixDescriptor>::success( descriptor );
}

MatrixLedger::MatrixLedger( ExperimentStore &store )
    : m_store( store )
{
}

sicnu::data::Result<void> MatrixLedger::link( const QString &cellId, const QString &runId )
{
    if ( cellId.isEmpty() || runId.isEmpty() )
        return sicnu::data::Result<void>::failure( matrixError(
            QStringLiteral( "experiment.matrix_invalid" ),
            QStringLiteral( "ledger link requires cell id and run id" ) ) );
    return m_store.addLineageEdge( QStringLiteral( "matrix" ), cellId,
                                   QStringLiteral( "recorded" ),
                                   QStringLiteral( "run" ), runId );
}

Result<QStringList> MatrixLedger::runsForCell( const QString &cellId, qint64 limit ) const
{
    // The edge-kind/to-kind filters bind inside the query, BEFORE the page
    // limit (#1333 ⑤): the limit bounds recorded runs, never other edges
    // sharing the cell node. The page is probed one row past the limit so
    // overflowing the budget is a typed refusal, never a silent truncation
    // (#1333 ④) — the same honesty contract as the kMaxMatrixCells cap.
    if ( cellId.isEmpty() )
        return Result<QStringList>::failure( matrixError(
            QStringLiteral( "experiment.matrix_invalid" ),
            QStringLiteral( "ledger lookup requires a cell id" ) ) );
    if ( limit < 1 || limit >= 10000 )
        return Result<QStringList>::failure( matrixError(
            QStringLiteral( "experiment.matrix_invalid" ),
            QStringLiteral( "ledger page limit must be positive and below the"
                            " store's 10000-row page clamp, so overflow stays"
                            " detectable" ) ) );
    QString scanError;
    const auto edges =
        m_store.outgoingEdges( QStringLiteral( "matrix" ), cellId, limit + 1,
                               QStringLiteral( "recorded" ), QStringLiteral( "run" ), &scanError );
    // R15-B (B07 tail): an unreadable ledger is a typed failure, never an
    // empty/short run list that statistics would silently be computed over.
    if ( !scanError.isEmpty() )
        return Result<QStringList>::failure( matrixError(
            QStringLiteral( "experiment.store_scan_failed" ),
            QStringLiteral( "ledger of cell %1 could not be read: %2" ).arg( cellId, scanError ) ) );
    if ( edges.size() > limit )
    {
        return Result<QStringList>::failure( matrixError(
            QStringLiteral( "experiment.matrix_cell_runs_overflow" ),
            QStringLiteral( "cell %1 has more than %2 recorded runs (%3 visible);"
                            " statistics over a truncated list would be fabricated —"
                            " raise the limit explicitly to proceed" )
                .arg( cellId, QString::number( limit ), QString::number( edges.size() ) ) ) );
    }
    QStringList runIds;
    runIds.reserve( edges.size() );
    for ( const auto &edge : edges )
        runIds.append( edge.toId );
    return Result<QStringList>::success( runIds );
}

Result<QHash<QString, QStringList>> MatrixLedger::ledgerForMatrix(
    const QVector<MatrixCell> &cells ) const
{
    QHash<QString, QStringList> ledger;
    for ( const MatrixCell &cell : cells )
    {
        const auto runs = runsForCell( cell.cellId );
        if ( !runs )
            return Result<QHash<QString, QStringList>>::failure( runs.diagnostics() );
        ledger.insert( cell.cellId, runs.value() );
    }
    return Result<QHash<QString, QStringList>>::success( ledger );
}

QJsonObject MetricAggregate::toJson() const
{
    QJsonObject json;
    json.insert( QStringLiteral( "run_count" ), runCount );
    json.insert( QStringLiteral( "mean" ), mean );
    json.insert( QStringLiteral( "population_std_dev" ), populationStdDev );
    json.insert( QStringLiteral( "min" ), min );
    json.insert( QStringLiteral( "max" ), max );
    return json;
}

MatrixAggregator::MatrixAggregator( ExperimentStore &store, MatrixLedger &ledger )
    : m_store( &store )
    , m_ledger( &ledger )
{
}

Result<MatrixAggregate> MatrixAggregator::aggregate(
    const MatrixDescriptor &descriptor, const QVector<QString> &metricNames ) const
{
    const auto cells = descriptor.enumerateCells();
    if ( !cells )
        return Result<MatrixAggregate>::failure( cells.diagnostics() );

    MatrixAggregate aggregate;
    aggregate.matrixId = descriptor.matrixId;
    aggregate.totalCells = cells.value().size();

    for ( const MatrixCell &cell : cells.value() )
    {
        CellAggregate cellAggregate;
        cellAggregate.cellId = cell.cellId;
        cellAggregate.assignments = cell.assignments;
        const auto cellRuns = m_ledger->runsForCell( cell.cellId );
        if ( !cellRuns )
            return Result<MatrixAggregate>::failure( cellRuns.diagnostics() );
        cellAggregate.runIds = cellRuns.value();

        bool anyRecorded = false;
        bool anyFailed = false;
        // metric name → collected values
        QHash<QString, QVector<double>> samples;
        // Read each ledger edge once: the first pass needs terminal evidence
        // and metrics, the status pass below needs the lifecycle state. Keeping
        // one authoritative read avoids both double I/O and drift between passes.
        QHash<QString, RunStatus> runStatuses;

        for ( const QString &runId : cellAggregate.runIds )
        {
            const auto run = m_store->runRecordById( runId );
            if ( !run )
            {
                // A corrupt row is evidence the ledger vouches for — refusing
                // beats aggregating over a silently missing run (#1333 item 11).
                if ( isCorruptRunRead( run.diagnostics() ) )
                    return Result<MatrixAggregate>::failure( run.diagnostics() );
                continue; // dangling ledger edge: counted as neither recorded nor failed
            }
            runStatuses.insert( runId, run->status() );
            if ( run->status() == RunStatus::Completed )
            {
                anyRecorded = true;
                const auto record = m_store->metricRecordForRun( runId );
                if ( record.has_value() )
                {
                    for ( const QString &metric : metricNames )
                    {
                        if ( const auto value = metricValueAtPath( record->metrics, metric ) )
                            samples[metric].append( *value );
                    }
                }
            }
            else if ( run->status() == RunStatus::Failed ||
                      run->status() == RunStatus::Cancelled )
            {
                anyFailed = true;
            }
        }

        for ( auto it = samples.constBegin(); it != samples.constEnd(); ++it )
        {
            MetricAggregate stats;
            stats.runCount = it.value().size();
            stats.min = it.value().first();
            stats.max = it.value().first();
            // EN-26-F10: Welford accumulation — the naive sum-then-divide
            // overflowed to an inf mean for extreme-but-finite samples
            // (two 1e308 metrics), and the naive squared-deviation pass then
            // produced a NaN stddev, which inverted Pareto ordering against
            // finite cells. Welford's online form never materializes the
            // overflowing intermediate sums.
            double mean = 0.0;
            double m2 = 0.0;
            long long count = 0;
            for ( const double value : it.value() )
            {
                stats.min = std::min( stats.min, value );
                stats.max = std::max( stats.max, value );
                if ( !std::isfinite( value ) )
                    continue;
                ++count;
                const double delta = value - mean;
                mean += delta / static_cast<double>( count );
                m2 += delta * ( value - mean );
            }
            stats.mean = count > 0 ? mean : 0.0;
            stats.populationStdDev = count > 0 ? std::sqrt( m2 / static_cast<double>( count ) ) : 0.0;
            cellAggregate.metrics.insert( it.key(), stats );
        }

        bool anyInFlight = false;
        for ( const QString &runId : cellAggregate.runIds )
        {
            const auto statusIt = runStatuses.constFind( runId );
            if ( statusIt == runStatuses.constEnd() )
                continue; // absent/dangling edge; corrupt rows were refused above
            if ( statusIt.value() == RunStatus::Created ||
                 statusIt.value() == RunStatus::Running ||
                 statusIt.value() == RunStatus::Interrupted ||
                 statusIt.value() == RunStatus::Cancelling )
                anyInFlight = true;
        }
        cellAggregate.status =
            anyRecorded
                ? ( anyFailed ? QStringLiteral( "partial" )
                              : QStringLiteral( "recorded" ) )
                : ( anyFailed ? QStringLiteral( "failed" )
                              : ( anyInFlight ? QStringLiteral( "in_progress" )
                                              : QStringLiteral( "missing" ) ) );
        if ( cellAggregate.status == QStringLiteral( "recorded" ) ||
             cellAggregate.status == QStringLiteral( "partial" ) )
            ++aggregate.recordedCells;
        if ( cellAggregate.status == QStringLiteral( "missing" ) )
            ++aggregate.missingCells;
        if ( cellAggregate.status == QStringLiteral( "failed" ) )
            ++aggregate.failedCells;
        aggregate.cells.append( cellAggregate );
    }
    return Result<MatrixAggregate>::success( aggregate );
}

QJsonObject MatrixAggregate::toJson() const
{
    QJsonObject json;
    json.insert( QStringLiteral( "matrix_id" ), matrixId );
    json.insert( QStringLiteral( "total_cells" ), totalCells );
    json.insert( QStringLiteral( "recorded_cells" ), recordedCells );
    json.insert( QStringLiteral( "missing_cells" ), missingCells );
    json.insert( QStringLiteral( "failed_cells" ), failedCells );
    QJsonArray cellArray;
    for ( const CellAggregate &cell : cells )
    {
        QJsonObject item;
        item.insert( QStringLiteral( "cell_id" ), cell.cellId );
        item.insert( QStringLiteral( "status" ), cell.status );
        QJsonArray runs;
        for ( const QString &runId : cell.runIds )
            runs.append( runId );
        item.insert( QStringLiteral( "run_ids" ), runs );
        QJsonObject cellMetrics;
        for ( auto it = cell.metrics.constBegin(); it != cell.metrics.constEnd(); ++it )
            cellMetrics.insert( it.key(), it.value().toJson() );
        item.insert( QStringLiteral( "metrics" ), cellMetrics );
        cellArray.append( item );
    }
    json.insert( QStringLiteral( "cells" ), cellArray );
    return json;
}

QStringList MatrixAggregator::paretoCellIds( const MatrixAggregate &aggregate,
                                             const QVector<QString> &maximizeMetrics )
{
    // Candidates: cells that recorded EVERY objective metric. A cell missing
    // one metric cannot be compared — and must never win by absence.
    struct Candidate
    {
        QString cellId;
        QVector<double> values;
    };
    QVector<Candidate> candidates;
    for ( const CellAggregate &cell : aggregate.cells )
    {
        Candidate candidate;
        candidate.cellId = cell.cellId;
        bool complete = true;
        for ( const QString &metric : maximizeMetrics )
        {
            const auto it = cell.metrics.constFind( metric );
            if ( it == cell.metrics.constEnd() || it->runCount == 0 )
            {
                complete = false;
                break;
            }
            candidate.values.append( it->mean );
        }
        if ( complete && !maximizeMetrics.isEmpty() )
            candidates.append( candidate );
    }

    QStringList pareto;
    for ( const Candidate &a : candidates )
    {
        bool dominated = false;
        for ( const Candidate &b : candidates )
        {
            if ( a.cellId == b.cellId )
                continue;
            bool bAtLeastAsGood = true;
            bool bStrictlyBetter = false;
            for ( int i = 0; i < a.values.size(); ++i )
            {
                if ( b.values.at( i ) < a.values.at( i ) )
                    bAtLeastAsGood = false;
                if ( b.values.at( i ) > a.values.at( i ) )
                    bStrictlyBetter = true;
            }
            if ( bAtLeastAsGood && bStrictlyBetter )
            {
                dominated = true;
                break;
            }
        }
        if ( !dominated )
            pareto.append( a.cellId );
    }
    std::sort( pareto.begin(), pareto.end() );
    return pareto;
}

} // namespace sicnu::experiment
