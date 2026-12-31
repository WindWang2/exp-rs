// benchmark_compare.cpp
#include "benchmark_compare.h"

#include <QHash>
#include <QJsonArray>
#include <QtMath>

#include <algorithm>

namespace sicnu::experiment
{

QJsonObject BenchmarkMetricDelta::toJson() const
{
    QJsonObject json;
    json.insert( QStringLiteral( "name" ), name );
    if ( !scope.isEmpty() )
        json.insert( QStringLiteral( "scope" ), scope );
    if ( !classCode.isEmpty() )
        json.insert( QStringLiteral( "class" ), classCode );
    json.insert( QStringLiteral( "a" ), a );
    json.insert( QStringLiteral( "b" ), b );
    json.insert( QStringLiteral( "absolute" ), absolute );
    json.insert( QStringLiteral( "relative" ), relative );
    if ( relativeUndefined )
        json.insert( QStringLiteral( "relative_undefined" ), true );
    return json;
}

QJsonObject BenchmarkComparison::toJson() const
{
    QJsonObject json;
    json.insert( QStringLiteral( "result_id_a" ), resultIdA );
    json.insert( QStringLiteral( "result_id_b" ), resultIdB );
    json.insert( QStringLiteral( "comparable" ), comparable );
    if ( !reasons.isEmpty() )
        json.insert( QStringLiteral( "reasons" ), QJsonArray::fromStringList( reasons ) );
    QJsonArray arr;
    for ( const BenchmarkMetricDelta &delta : deltas )
        arr.append( delta.toJson() );
    json.insert( QStringLiteral( "deltas" ), arr );
    return json;
}

QJsonObject BenchmarkSeedSummary::toJson() const
{
    QJsonObject json;
    json.insert( QStringLiteral( "benchmark_id" ), benchmarkId );
    json.insert( QStringLiteral( "benchmark_version" ), qint64( benchmarkVersion ) );
    if ( !definitionDigest.isEmpty() )
        json.insert( QStringLiteral( "definition_digest" ), definitionDigest );
    json.insert( QStringLiteral( "dataset_version_id" ), datasetVersionId );
    json.insert( QStringLiteral( "split_manifest_id" ), splitManifestId );
    json.insert( QStringLiteral( "metric" ), metricName );
    json.insert( QStringLiteral( "scope" ), scope );
    json.insert( QStringLiteral( "mean" ), mean );
    json.insert( QStringLiteral( "stddev" ), stddev );
    json.insert( QStringLiteral( "count" ), count );
    QJsonArray vals;
    for ( double value : values )
        vals.append( value );
    json.insert( QStringLiteral( "values" ), vals );
    return json;
}

BenchmarkComparison compareBenchmarkResults( const BenchmarkResult &a, const BenchmarkResult &b )
{
    BenchmarkComparison comparison;
    comparison.resultIdA = a.resultId();
    comparison.resultIdB = b.resultId();

    if ( a.status() != BenchmarkRunStatus::Completed ||
         b.status() != BenchmarkRunStatus::Completed )
    {
        comparison.reasons.append( QStringLiteral( "both results must be completed" ) );
        return comparison;
    }
    if ( a.benchmarkId() != b.benchmarkId() || a.benchmarkVersion() != b.benchmarkVersion() )
    {
        comparison.reasons.append( QStringLiteral( "benchmark id/version mismatch" ) );
        return comparison;
    }
    if ( a.datasetVersionId() != b.datasetVersionId() ||
         a.splitManifestId() != b.splitManifestId() )
    {
        comparison.reasons.append( QStringLiteral( "dataset/split pin mismatch" ) );
        return comparison;
    }
    // EN-26-F05: identical pins do not make the runs comparable — a
    // different benchmark definition digest means the numbers answer
    // different questions. Same id/version/data pins with diverging
    // definitions used to compare silently.
    if ( a.definitionDigest() != b.definitionDigest() )
    {
        comparison.reasons.append( QStringLiteral( "benchmark definition digest mismatch" ) );
        return comparison;
    }

    comparison.comparable = true;
    QHash<QString, const MetricResult *> indexB;
    for ( const MetricResult &metric : b.metrics() )
    {
        const QString key =
            metric.name + QLatin1Char( '\x1f' ) + metric.scope + QLatin1Char( '\x1f' ) +
            metric.classCode;
        indexB.insert( key, &metric );
    }
    for ( const MetricResult &metricA : a.metrics() )
    {
        const QString key =
            metricA.name + QLatin1Char( '\x1f' ) + metricA.scope + QLatin1Char( '\x1f' ) +
            metricA.classCode;
        const auto it = indexB.constFind( key );
        if ( it == indexB.constEnd() )
            continue;
        BenchmarkMetricDelta delta;
        delta.name = metricA.name;
        delta.scope = metricA.scope;
        delta.classCode = metricA.classCode;
        delta.a = metricA.value;
        delta.b = ( *it )->value;
        delta.absolute = delta.b - delta.a;
        // EN-26-F15: the header contract is exact — relative is undefined
        // iff a == 0. qFuzzyIsNull also flagged tiny-but-nonzero baselines
        // as relative-undefined, hiding real relative deltas.
        if ( delta.a == 0.0 )
        {
            delta.relative = 0.0;
            delta.relativeUndefined = true;
        }
        else
        {
            delta.relative = delta.absolute / qAbs( delta.a );
        }
        comparison.deltas.append( delta );
    }
    return comparison;
}

QVector<BenchmarkSeedSummary> summarizeAcrossSeeds( const QVector<BenchmarkResult> &results,
                                                    const QStringList &metricNames )
{
    QHash<QString, BenchmarkSeedSummary> buckets;
    for ( const BenchmarkResult &result : results )
    {
        if ( result.status() != BenchmarkRunStatus::Completed )
            continue;
        for ( const MetricResult &metric : result.metrics() )
        {
            if ( !metricNames.isEmpty() && !metricNames.contains( metric.name ) )
                continue;
            // Bucket by the full population identity: averaging two runs of
            // different benchmark versions or different dataset/split pins
            // produced a meaningless "seed summary"
            // (F-S-experiment-01-02 / header contract).
            const QString key =
                result.benchmarkId() + QLatin1Char( '\x1f' )
                + QString::number( result.benchmarkVersion() ) + QLatin1Char( '\x1f' )
                + result.definitionDigest() + QLatin1Char( '\x1f' )
                + result.datasetVersionId() + QLatin1Char( '\x1f' )
                + result.splitManifestId() + QLatin1Char( '\x1f' ) + metric.name
                + QLatin1Char( '\x1f' ) + metric.scope + QLatin1Char( '\x1f' )
                + metric.classCode;
            BenchmarkSeedSummary &summary = buckets[key];
            summary.benchmarkId = result.benchmarkId();
            summary.benchmarkVersion = result.benchmarkVersion();
            summary.definitionDigest = result.definitionDigest();
            summary.datasetVersionId = result.datasetVersionId();
            summary.splitManifestId = result.splitManifestId();
            summary.metricName = metric.name;
            summary.scope = metric.scope;
            summary.classCode = metric.classCode;
            summary.values.append( metric.value );
        }
    }

    QVector<BenchmarkSeedSummary> out;
    out.reserve( buckets.size() );
    for ( auto it = buckets.begin(); it != buckets.end(); ++it )
    {
        BenchmarkSeedSummary summary = it.value();
        summary.count = summary.values.size();
        if ( summary.count == 0 )
            continue;
        double sum = 0.0;
        for ( double value : summary.values )
            sum += value;
        summary.mean = sum / double( summary.count );
        if ( summary.count >= 2 )
        {
            double accum = 0.0;
            for ( double value : summary.values )
            {
                const double d = value - summary.mean;
                accum += d * d;
            }
            summary.stddev = qSqrt( accum / double( summary.count - 1 ) );
        }
        out.append( summary );
    }
    // Sorted order so the summary layout is deterministic across processes
    // (QHash iteration order is seeded) — the same doctrine the families in
    // comparison_ext follow.
    // swarm-review EXP-3: the comparator must order on the FULL bucket key
    // (name + scope + classCode, the same triple the buckets above are keyed
    // by). With only name+scope, per-class rows that share both compare
    // "equivalent" and std::sort (not stable) may emit them in any order, so
    // the layout drifted with the process-seeded QHash order — breaking the
    // determinism promise this sort exists to make.
    std::sort( out.begin(), out.end(),
               []( const BenchmarkSeedSummary &a, const BenchmarkSeedSummary &b ) {
                   if ( a.benchmarkId != b.benchmarkId )
                       return a.benchmarkId < b.benchmarkId;
                   if ( a.benchmarkVersion != b.benchmarkVersion )
                       return a.benchmarkVersion < b.benchmarkVersion;
                   if ( a.definitionDigest != b.definitionDigest )
                       return a.definitionDigest < b.definitionDigest;
                   if ( a.datasetVersionId != b.datasetVersionId )
                       return a.datasetVersionId < b.datasetVersionId;
                   if ( a.splitManifestId != b.splitManifestId )
                       return a.splitManifestId < b.splitManifestId;
                   if ( a.metricName != b.metricName )
                       return a.metricName < b.metricName;
                   if ( a.scope != b.scope )
                       return a.scope < b.scope;
                   return a.classCode < b.classCode;
               } );
    return out;
}

} // namespace sicnu::experiment
