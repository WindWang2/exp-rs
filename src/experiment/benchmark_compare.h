// benchmark_compare.h — structured benchmark result comparisons (D19 GOAL §23).
#pragma once

#include "benchmark_runner.h"

#include <QJsonObject>
#include <QVector>

namespace sicnu::experiment
{

struct BenchmarkMetricDelta
{
    QString name;
    QString scope;
    QString classCode;
    double a = 0.0;
    double b = 0.0;
    double absolute = 0.0;
    double relative = 0.0; ///< (b-a)/|a| when a != 0; else 0 with warning
    bool relativeUndefined = false;

    QJsonObject toJson() const;
};

struct BenchmarkComparison
{
    QString resultIdA;
    QString resultIdB;
    bool comparable = false;
    QStringList reasons; ///< why not comparable, when applicable
    QVector<BenchmarkMetricDelta> deltas;

    QJsonObject toJson() const;
};

/// Compare two completed results. Requires matching benchmark id/version and
/// dataset/split pins; otherwise returns comparable=false with reasons.
BenchmarkComparison compareBenchmarkResults( const BenchmarkResult &a, const BenchmarkResult &b );

struct BenchmarkSeedSummary
{
    // The identity of the population being averaged: replicates only share a
    // summary when the benchmark definition AND its data pins match
    // (F-S-experiment-01-02). Without these fields two runs of different
    // benchmark versions/datasets were silently averaged into one "seed"
    // summary.
    QString benchmarkId;
    quint64 benchmarkVersion = 0;
    QString definitionDigest;
    QString datasetVersionId;
    QString splitManifestId;

    QString metricName;
    QString scope;
    // swarm-review EXP-3: the bucket key is name+scope+classCode, so the
    // class code is part of the row identity — carry it (the sort below
    // orders on it) or per-class rows compare equivalent and the layout
    // drifts with the process-seeded QHash order.
    QString classCode;
    double mean = 0.0;
    double stddev = 0.0;
    qint64 count = 0;
    QVector<double> values;

    QJsonObject toJson() const;
};

/// Mean/std across completed replicates that share benchmark id/version, the
/// definition digest and the dataset/split pins, and the metric name/scope/
/// class. Does not claim statistical significance.
QVector<BenchmarkSeedSummary> summarizeAcrossSeeds( const QVector<BenchmarkResult> &results,
                                                    const QStringList &metricNames );

} // namespace sicnu::experiment
