// tests/test_mixed_swarm_w1_16.cpp
//
// Regression corpus for code-review cluster W1-16 (experiment/explain).
// One TEST_CASE per tractable fixed finding; fixture-heavy findings
// (bundle import/export, capsule, first-divergence VM) are covered through
// their existing suites.

#include <catch2/catch_test_macros.hpp>

#include "experiment/benchmark_compare.h"
#include "experiment/benchmark_runner.h"
#include "experiment/evaluation.h"
#include "experiment/experiment_types.h"
#include "experiment/lineage.h"
#include "experiment_studio/studio_export.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QString>

using namespace sicnu::experiment;

namespace
{

BenchmarkResult completedResult( const QString &benchmarkId, quint64 version,
                                 const QString &datasetVersionId, double value )
{
    BenchmarkResult result;
    result.setResultId( QStringLiteral( "res-%1" ).arg( value ) );
    result.setBenchmarkId( benchmarkId );
    result.setBenchmarkVersion( version );
    result.setDatasetVersionId( datasetVersionId );
    result.setSplitManifestId( QStringLiteral( "split-1" ) );
    result.setStatus( BenchmarkRunStatus::Completed );
    MetricResult metric;
    metric.name = QStringLiteral( "overall_accuracy" );
    metric.scope = QStringLiteral( "overall" );
    metric.value = value;
    result.metrics().append( metric );
    return result;
}

} // namespace

TEST_CASE( "summarizeAcrossSeeds groups by benchmark version and data pins "
           "[F-S-experiment-01-02]",
           "[experiment][benchmark][w1-16]" )
{
    // Same benchmark/version and pins: one population of two seeds.
    const QVector<BenchmarkResult> samePins{
        completedResult( QStringLiteral( "bench" ), 1, QStringLiteral( "dataset-a" ), 0.4 ),
        completedResult( QStringLiteral( "bench" ), 1, QStringLiteral( "dataset-a" ), 0.6 ),
    };
    const auto merged = summarizeAcrossSeeds( samePins, {} );
    REQUIRE( merged.size() == 1 );
    CHECK( merged.first().count == 2 );

    // Different dataset pin: averaging these was the defect.
    const QVector<BenchmarkResult> differentPins{
        completedResult( QStringLiteral( "bench" ), 1, QStringLiteral( "dataset-a" ), 0.4 ),
        completedResult( QStringLiteral( "bench" ), 1, QStringLiteral( "dataset-b" ), 0.9 ),
    };
    const auto split = summarizeAcrossSeeds( differentPins, {} );
    REQUIRE( split.size() == 2 );
    CHECK( split[0].datasetVersionId != split[1].datasetVersionId );
    for ( const BenchmarkSeedSummary &summary : split )
        CHECK( summary.count == 1 );

    // Different benchmark version is a different population too.
    const QVector<BenchmarkResult> differentVersions{
        completedResult( QStringLiteral( "bench" ), 1, QStringLiteral( "dataset-a" ), 0.4 ),
        completedResult( QStringLiteral( "bench" ), 2, QStringLiteral( "dataset-a" ), 0.9 ),
    };
    CHECK( summarizeAcrossSeeds( differentVersions, {} ).size() == 2 );
}

TEST_CASE( "EvaluationProtocol: present-but-wrong-type fields are refused "
           "[F-S-experiment-01-01]",
           "[experiment][evaluation][w1-16]" )
{
    QJsonObject valid;
    valid.insert( QLatin1String( "dataset_version_id" ), QStringLiteral( "dv" ) );
    valid.insert( QLatin1String( "split_manifest_id" ), QStringLiteral( "sp" ) );
    valid.insert( QLatin1String( "subset" ), QStringLiteral( "test" ) );
    valid.insert( QLatin1String( "ignore_labels" ), QJsonArray{ QStringLiteral( "water" ) } );
    valid.insert( QLatin1String( "iou_threshold" ), 0.5 );
    valid.insert( QLatin1String( "confidence_threshold" ), 0.1 );
    valid.insert( QLatin1String( "aggregation" ), QStringLiteral( "macro" ) );
    REQUIRE( EvaluationProtocol::fromJson( valid ).has_value() );

    auto expectRefused = []( QJsonObject json, const char *field ) {
        const auto parsed = EvaluationProtocol::fromJson( json );
        INFO( "field: " << field );
        REQUIRE_FALSE( parsed.has_value() );
        REQUIRE_FALSE( parsed.diagnostics().isEmpty() );
        CHECK( parsed.diagnostics().first().code
               == QStringLiteral( "evaluation.protocol_invalid" ) );
        CHECK( parsed.diagnostics().first().message.contains( QLatin1String( field ) ) );
    };

    QJsonObject wrongSubset = valid;
    wrongSubset.insert( QLatin1String( "subset" ), 7 );
    expectRefused( wrongSubset, "subset" );

    QJsonObject wrongLabels = valid;
    wrongLabels.insert( QLatin1String( "ignore_labels" ), QStringLiteral( "water" ) );
    expectRefused( wrongLabels, "ignore_labels" );

    QJsonObject wrongIou = valid;
    wrongIou.insert( QLatin1String( "iou_threshold" ), QStringLiteral( "0.5" ) );
    expectRefused( wrongIou, "iou_threshold" );

    QJsonObject wrongAggregation = valid;
    wrongAggregation.insert( QLatin1String( "aggregation" ), QJsonArray{ QStringLiteral( "macro" ) } );
    expectRefused( wrongAggregation, "aggregation" );
}

TEST_CASE( "RunEnvironment: secret-named object/array values are masked "
           "[F-S-experiment-06-01]",
           "[experiment][environment][w1-16]" )
{
    QJsonObject nested;
    nested.insert( QLatin1String( "token" ), QStringLiteral( "ghp_live_value" ) );
    QJsonObject input;
    input.insert( QLatin1String( "api_key" ), nested );
    input.insert( QLatin1String( "password_list" ), QJsonArray{ QStringLiteral( "p1" ) } );
    input.insert( QLatin1String( "safe" ), QStringLiteral( "visible" ) );

    const QJsonObject redacted = RunEnvironment::redactSecretKeys( input );
    CHECK( redacted.value( QLatin1String( "api_key" ) ).toString() == QStringLiteral( "***" ) );
    CHECK( redacted.value( QLatin1String( "password_list" ) ).toString() == QStringLiteral( "***" ) );
    CHECK( redacted.value( QLatin1String( "safe" ) ).toString() == QStringLiteral( "visible" ) );
}

TEST_CASE( "Lineage reports declare an unverified existence check [F-S-experiment-07-05]",
           "[experiment][lineage][w1-16]" )
{
    LineageQueryResult unchecked;
    unchecked.existenceChecked = false;
    const QJsonObject json = unchecked.toJson();
    CHECK( json.value( QLatin1String( "existence_checked" ) ).isBool() );
    CHECK_FALSE( json.value( QLatin1String( "existence_checked" ) ).toBool() );
    CHECK( json.value( QLatin1String( "existence_note" ) ).toString()
               .contains( QLatin1String( "not checked" ) ) );

    LineageQueryResult checked;
    checked.existenceChecked = true;
    CHECK_FALSE( checked.toJson().contains( QLatin1String( "existence_checked" ) ) );
}

TEST_CASE( "Studio CSV export neutralises formulas and structural control characters "
           "[F-S-experiment-studio-01-01]",
           "[experiment][studio][csv][w1-16]" )
{
    QJsonObject report;
    QJsonArray table;
    QJsonObject row;
    row.insert( QLatin1String( "point_id" ), QStringLiteral( "p1" ) );
    row.insert( QLatin1String( "error_summary" ), QStringLiteral( "-1+cmd|' /C calc'!A0" ) );
    row.insert( QLatin1String( "output_asset_path" ), QStringLiteral( "line1\rline2" ) );
    table.append( row );
    report.insert( QLatin1String( "run_table" ), table );

    const QString csv = sicnu::experiment_studio::studyRunTableToCsv( report );
    // A real negative number keeps its sign; formula-shaped text is prefixed.
    CHECK( csv.contains( QStringLiteral( "'-1+cmd" ) ) );
    // CR breaks the row structure, so the cell must be quoted.
    CHECK( csv.contains( QStringLiteral( "\"line1\rline2\"" ) ) );

    QJsonObject numeric;
    numeric.insert( QLatin1String( "point_id" ), QStringLiteral( "p2" ) );
    numeric.insert( QLatin1String( "error_summary" ), QStringLiteral( "-12.5e3" ) );
    QJsonArray numericTable;
    numericTable.append( numeric );
    QJsonObject numericReport;
    numericReport.insert( QLatin1String( "run_table" ), numericTable );
    const QString numericCsv = sicnu::experiment_studio::studyRunTableToCsv( numericReport );
    CHECK( numericCsv.contains( QStringLiteral( "-12.5e3" ) ) );
    CHECK_FALSE( numericCsv.contains( QStringLiteral( "'-12.5e3" ) ) );
}
