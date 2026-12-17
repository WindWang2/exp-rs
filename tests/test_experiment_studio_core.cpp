// test_experiment_studio_core.cpp — Experiment Exploration Studio projection
// contracts (Catch2 + Sicnu::experiment_studio / Sicnu::study). No QGIS/GUI.
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#include "experiment_studio/fault_teaching_projection.h"
#include "experiment_studio/first_divergence_projection.h"
#include "experiment_studio/run_matrix_projection.h"
#include "experiment_studio/sensitivity_projection.h"
#include "experiment_studio/spatial_compare_projection.h"
#include "experiment_studio/studio_export.h"
#include "experiment_studio/studio_session.h"
#include "experiment_studio/study_designer.h"
#include "study/study_export.h"
#include "study/study_sampling.h"
#include "study/study_spatial.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStringList>
#include <QTemporaryDir>

#include <chrono>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <regex>
#include <string>

using namespace sicnu::experiment_studio;
using namespace sicnu::study;

namespace
{

ParameterStudySpec validThresholdSpec( int steps = 5, qint64 maxRuns = 20 )
{
    ParameterStudySpec spec;
    spec.studyId = QStringLiteral( "ndvi-threshold-sweep" );
    spec.experimentId = QStringLiteral( "exp-ndvi-sweep" );
    spec.algorithmId = QStringLiteral( "rs:threshold_raster" );
    spec.baseParameters = QJsonObject{ { QStringLiteral( "input" ), QStringLiteral( "/data/ndvi.tif" ) } };
    spec.strategy = SamplingStrategy::OneAtATime;
    ParameterDimension dim;
    dim.parameterPath = QStringLiteral( "threshold" );
    dim.minValue = 0.1;
    dim.maxValue = 0.9;
    dim.stepCount = steps;
    spec.dimensions.append( dim );
    spec.budget.maxRuns = maxRuns;
    spec.budget.maxInFlight = 2;
    spec.budget.perRunTimeoutMs = 600000;
    spec.budget.seedReplicates = 1;
    spec.budget.seed = 42;
    spec.metricNames.append( QStringLiteral( "maskedPercent" ) );
    return spec;
}

QJsonObject thresholdSchema()
{
    QJsonObject threshold;
    threshold.insert( QStringLiteral( "type" ), QStringLiteral( "number" ) );
    threshold.insert( QStringLiteral( "minimum" ), 0.0 );
    threshold.insert( QStringLiteral( "maximum" ), 1.0 );
    QJsonObject input;
    input.insert( QStringLiteral( "type" ), QStringLiteral( "string" ) );
    QJsonObject props;
    props.insert( QStringLiteral( "threshold" ), threshold );
    props.insert( QStringLiteral( "input" ), input );
    return QJsonObject{ { QStringLiteral( "properties" ), props } };
}

class FakeSpatialSummarizer final : public ISpatialDifferenceSummarizer
{
  public:
    bool forceMismatch = false;
    Result<SpatialDifferenceSummary> summarize( const QString &baselinePath,
                                                const QString &runPath ) const override
    {
        if ( forceMismatch || baselinePath.contains( QStringLiteral( "mismatch" ) )
             || runPath.contains( QStringLiteral( "mismatch" ) ) )
        {
            return Result<SpatialDifferenceSummary>::failure(
                studyError( QStringLiteral( "study.spatial_mismatch" ),
                            QStringLiteral( "dimensions differ" ) ) );
        }
        // nodata / NaN handling via buffer helper
        const float a[4] = { 0.f, 1.f, std::numeric_limits<float>::quiet_NaN(), 3.f };
        const float b[4] = { 0.f, 1.5f, 2.f, 3.f };
        return Result<SpatialDifferenceSummary>::success(
            summarizeBufferDifference( baselinePath, runPath, a, b, 4, 0.0 ) );
    }
};

StudyReport syntheticReport( int points, int seedReplicates = 1 )
{
    StudyReport report;
    report.studyId = QStringLiteral( "s1" );
    report.experimentId = QStringLiteral( "e1" );
    report.algorithmId = QStringLiteral( "rs:threshold_raster" );
    report.strategy = QStringLiteral( "one_at_a_time" );
    report.specJson.insert( QStringLiteral( "budget" ),
                            QJsonObject{ { QStringLiteral( "seed_replicates" ), seedReplicates } } );
    SensitivityCurve curve;
    curve.parameterPath = QStringLiteral( "threshold" );
    curve.metricName = QStringLiteral( "maskedPercent" );
    curve.trend = QStringLiteral( "increasing" );
    for ( int i = 0; i < points; ++i )
    {
        StudyRunRow row;
        row.pointId = QStringLiteral( "p%1" ).arg( i );
        row.replicateIndex = 0;
        row.runId = QStringLiteral( "run-%1" ).arg( i );
        row.status = ( i == points - 1 && points > 1 ) ? QStringLiteral( "failed" )
                                                       : QStringLiteral( "recorded" );
        if ( row.status == QStringLiteral( "failed" ) )
        {
            row.errorSummary = QStringLiteral( "study.run_failed: boom" );
            report.failedCount++;
        }
        else
            report.recordedCount++;
        row.parameterAssignments.insert( QStringLiteral( "threshold" ), QString::number( 0.1 + i * 0.1 ) );
        row.metrics.insert( QStringLiteral( "maskedPercent" ), 10.0 + i );
        row.outputAssetPath = QStringLiteral( "/tmp/out%1.tif" ).arg( i );
        report.runTable.append( row );
        CurvePoint cp;
        cp.dimensionValue = 0.1 + i * 0.1;
        cp.runCount = 1;
        cp.mean = 10.0 + i;
        cp.min = cp.mean;
        cp.max = cp.mean;
        curve.points.append( cp );
    }
    report.curves.append( curve );
    return report;
}

} // namespace

TEST_CASE( "experiment_studio valid StudySpec via designer", "[experiment_studio]" )
{
    const auto spec = validThresholdSpec();
    REQUIRE( spec.validate() );
    const auto vm = buildStudyDesignerViewModel(
        spec.algorithmId, thresholdSchema(), spec.baseParameters, spec.strategy, spec.dimensions,
        spec.budget, spec.metricNames, spec.studyId, spec.experimentId, defaultResourcePolicy(),
        QStringLiteral( "bit_exact" ) );
    REQUIRE( vm );
    CHECK( vm->draftValid );
    CHECK( vm->estimatedPoints == sampleStudyPoints( spec ).value().size() );
}

TEST_CASE( "experiment_studio invalid StudySpec ranges", "[experiment_studio]" )
{
    auto spec = validThresholdSpec();
    spec.dimensions[0].minValue = 0.9;
    spec.dimensions[0].maxValue = 0.1;
    REQUIRE_FALSE( spec.validate() );
    const auto vm = buildStudyDesignerViewModel(
        spec.algorithmId, thresholdSchema(), spec.baseParameters, spec.strategy, spec.dimensions,
        spec.budget, spec.metricNames, spec.studyId, spec.experimentId );
    REQUIRE( vm );
    CHECK_FALSE( vm->draftValid );
    REQUIRE_FALSE( vm->draftIssues.isEmpty() );
}

TEST_CASE( "experiment_studio designer rejects string parameters even with numeric-looking bounds",
           "[experiment_studio][bounds]" )
{
    const QJsonObject schema{
        { QStringLiteral( "properties" ), QJsonObject{ { QStringLiteral( "mode" ), QJsonObject{
            { QStringLiteral( "type" ), QStringLiteral( "string" ) },
            { QStringLiteral( "minimum" ), 0.0 },
            { QStringLiteral( "maximum" ), 1.0 },
        } } } }
    };
    const auto projected = projectOperatorParameters( schema );
    REQUIRE( projected );
    REQUIRE( projected->size() == 1 );
    CHECK_FALSE( projected->first().sweepable );
    CHECK( projected->first().refuseReason.contains( QStringLiteral( "param_not_numeric" ) ) );
}

TEST_CASE( "experiment_studio only enforces declared numeric schema bounds",
           "[experiment_studio][bounds]" )
{
    auto spec = validThresholdSpec( 2 );
    spec.algorithmId = QStringLiteral( "rs:cem_detection" );
    spec.dimensions[0].parameterPath = QStringLiteral( "loading" );
    spec.metricNames = { QStringLiteral( "loading" ) };
    QJsonObject property{ { QStringLiteral( "type" ), QStringLiteral( "number" ) } };
    bool hasMinimum = false;
    bool hasMaximum = false;
    QVector<QPair<double, double>> acceptedRanges;
    QVector<QPair<double, double>> rejectedRanges;

    SECTION( "minimum only, as declared by the CEM loading parameter" )
    {
        property.insert( QStringLiteral( "minimum" ), 0.0 );
        hasMinimum = true;
        acceptedRanges = { { 2.0, 3.0 }, { 0.0, 3.0 } };
        rejectedRanges = { { -1.0, 0.0 } };
    }
    SECTION( "maximum only preserves negative values and the inclusive limit" )
    {
        property.insert( QStringLiteral( "maximum" ), 1.0 );
        hasMaximum = true;
        acceptedRanges = { { -3.0, -2.0 }, { -3.0, 1.0 } };
        rejectedRanges = { { 0.0, 1.01 } };
    }
    SECTION( "both bounds remain inclusive and reject either overrun" )
    {
        property.insert( QStringLiteral( "minimum" ), 0.0 );
        property.insert( QStringLiteral( "maximum" ), 1.0 );
        hasMinimum = true;
        hasMaximum = true;
        acceptedRanges = { { 0.0, 1.0 } };
        rejectedRanges = { { -0.01, 1.0 }, { 0.0, 1.01 } };
    }
    SECTION( "unbounded parameters do not acquire limits" )
    {
        acceptedRanges = { { -1e12, 1e12 } };
    }

    const QJsonObject schema{
        { QStringLiteral( "properties" ), QJsonObject{ { QStringLiteral( "loading" ), property } } }
    };
    const auto projected = projectOperatorParameters( schema );
    REQUIRE( projected );
    REQUIRE( projected->size() == 1 );
    const auto &parameter = projected->first();
    CHECK( parameter.hasMinimum == hasMinimum );
    CHECK( parameter.hasMaximum == hasMaximum );
    CHECK( parameter.hasRange == ( hasMinimum || hasMaximum ) );
    const auto parameterJson = parameter.toJson();
    CHECK( parameterJson.value( QStringLiteral( "has_minimum" ) ).toBool() == hasMinimum );
    CHECK( parameterJson.value( QStringLiteral( "has_maximum" ) ).toBool() == hasMaximum );
    if ( hasMinimum )
        CHECK( parameterJson.value( QStringLiteral( "schema_min" ) ).toDouble() == 0.0 );
    else
        CHECK( parameterJson.value( QStringLiteral( "schema_min" ) ).isNull() );
    if ( hasMaximum )
        CHECK( parameterJson.value( QStringLiteral( "schema_max" ) ).toDouble() == 1.0 );
    else
        CHECK( parameterJson.value( QStringLiteral( "schema_max" ) ).isNull() );

    auto validateRange = [&]( const QPair<double, double> &range ) {
        spec.dimensions[0].minValue = range.first;
        spec.dimensions[0].maxValue = range.second;
        return buildStudyDesignerViewModel(
            spec.algorithmId, schema, spec.baseParameters, spec.strategy, spec.dimensions,
            spec.budget, spec.metricNames, spec.studyId, spec.experimentId );
    };
    for ( const auto &range : acceptedRanges )
    {
        INFO( "accepted range [" << range.first << ", " << range.second << "]" );
        const auto vm = validateRange( range );
        REQUIRE( vm );
        CHECK( vm->draftValid );
        CHECK( vm->draftIssues.isEmpty() );
        CHECK( vm->estimatedPoints == 2 );
    }
    for ( const auto &range : rejectedRanges )
    {
        INFO( "rejected range [" << range.first << ", " << range.second << "]" );
        const auto vm = validateRange( range );
        REQUIRE( vm );
        CHECK_FALSE( vm->draftValid );
        REQUIRE( vm->draftIssues.size() == 1 );
        CHECK( vm->draftIssues.first().startsWith( QStringLiteral( "experiment_studio.illegal_range:loading" ) ) );
    }
}

TEST_CASE( "experiment_studio too-many-combinations refused", "[experiment_studio]" )
{
    ParameterStudySpec spec = validThresholdSpec( 50, 10 );
    spec.strategy = SamplingStrategy::Grid;
    ParameterDimension d2;
    d2.parameterPath = QStringLiteral( "gain" );
    d2.minValue = 0.0;
    d2.maxValue = 1.0;
    d2.stepCount = 50;
    spec.dimensions.append( d2 );
    // 50*50 = 2500 > maxRuns 10 and > policy
    const auto vm = buildStudyDesignerViewModel(
        spec.algorithmId, thresholdSchema(), spec.baseParameters, spec.strategy, spec.dimensions,
        spec.budget, spec.metricNames, spec.studyId, spec.experimentId );
    REQUIRE( vm );
    CHECK_FALSE( vm->draftValid );
    bool explosion = false;
    for ( const QString &issue : vm->draftIssues )
    {
        if ( issue.contains( QStringLiteral( "combo_explosion" ) )
             || issue.contains( QStringLiteral( "budget" ) ) )
            explosion = true;
    }
    CHECK( explosion );
}

TEST_CASE( "experiment_studio deterministic point identity", "[experiment_studio]" )
{
    const auto spec = validThresholdSpec( 5, 20 );
    const auto a = sampleStudyPoints( spec );
    const auto b = sampleStudyPoints( spec );
    REQUIRE( a );
    REQUIRE( b );
    REQUIRE( a->size() == b->size() );
    for ( int i = 0; i < a->size(); ++i )
        CHECK( ( *a )[i].pointId == ( *b )[i].pointId );
}

TEST_CASE( "experiment_studio run matrix one failed point + filter", "[experiment_studio]" )
{
    const StudyReport report = syntheticReport( 5 );
    RunMatrixFilter filter;
    filter.onlyFailed = true;
    const auto vm = projectRunMatrix( report, filter );
    CHECK( vm.failedCount == 1 );
    REQUIRE( vm.rows.size() == 1 );
    CHECK( vm.rows[0].status == QStringLiteral( "failed" ) );
    CHECK( pointIdentityKey( vm.rows[0] ).contains( QLatin1Char( '#' ) ) );
}

TEST_CASE( "experiment_studio report reload export roundtrip", "[experiment_studio]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    StudioExportBundle bundle;
    bundle.studyId = QStringLiteral( "s1" );
    bundle.studyReport = syntheticReport( 3 ).toJson();
    bundle.runIds = { QStringLiteral( "run-0" ), QStringLiteral( "run-1" ) };
    bundle.csvRunTable = studyRunTableToCsv( bundle.studyReport );
    const QString path = dir.filePath( QStringLiteral( "export.json" ) );
    REQUIRE( writeStudioExportJson( bundle, path ) );
    const auto loaded = readStudioExportJson( path );
    REQUIRE( loaded );
    CHECK( loaded->studyId == bundle.studyId );
    CHECK( loaded->runIds.size() == 2 );
    const auto report = StudyReport::fromJson( loaded->studyReport );
    REQUIRE( report );
    CHECK( report->runTable.size() == 3 );
}

TEST_CASE( "experiment_studio spatial grid mismatch typed refusal", "[experiment_studio]" )
{
    FakeSpatialSummarizer summarizer;
    summarizer.forceMismatch = true;
    const auto vm = compareSpatialOutputs( QStringLiteral( "a" ), QStringLiteral( "b" ),
                                           QStringLiteral( "/a.tif" ), QStringLiteral( "/b.tif" ),
                                           summarizer );
    REQUIRE( vm );
    CHECK_FALSE( vm->ok );
    CHECK( vm->gridMismatch );
    CHECK( vm->refuseCode.contains( QStringLiteral( "spatial_mismatch" ) ) );
    CHECK_FALSE( vm->alignmentWorkflowHints.isEmpty() );
}

TEST_CASE( "experiment_studio spatial nodata handled in buffer summary", "[experiment_studio]" )
{
    FakeSpatialSummarizer summarizer;
    const auto vm = compareSpatialOutputs( QStringLiteral( "a" ), QStringLiteral( "b" ),
                                           QStringLiteral( "/a.tif" ), QStringLiteral( "/b.tif" ),
                                           summarizer );
    REQUIRE( vm );
    CHECK( vm->ok );
    // one NaN pair → validPixels < totalPixels
    CHECK( vm->summary.validPixels < vm->summary.totalPixels );
}

TEST_CASE( "experiment_studio uncertainty missing replicate flagged", "[experiment_studio]" )
{
    const auto vm = projectSensitivity( syntheticReport( 4, 1 ) );
    CHECK( vm.uncertaintyMissingReplicate );
    REQUIRE_FALSE( vm.issues.isEmpty() );
}

TEST_CASE( "experiment_studio fault sandbox unchanged + diagnosis mismatch", "[experiment_studio]" )
{
    QJsonObject scenario;
    scenario.insert( QStringLiteral( "scenario_id" ), QStringLiteral( "fault.demo" ) );
    scenario.insert( QStringLiteral( "expected_diagnosis_signature" ),
                     QStringLiteral( "all_nodata" ) );
    auto prior = projectFaultScenarioPredict( scenario );
    const auto ok = projectFaultDiagnosis( prior, QStringLiteral( "all_nodata" ),
                                           QStringLiteral( "all_nodata" ), {},
                                           QStringLiteral( "/sandbox" ), QStringLiteral( "fp1" ),
                                           QStringLiteral( "fp1" ) );
    CHECK( ok.sandboxUnchangedOriginal );
    CHECK( ok.diagnosisMatch );

    const auto bad = projectFaultDiagnosis( prior, QStringLiteral( "crs_mismatch" ),
                                            QStringLiteral( "all_nodata" ), {},
                                            QStringLiteral( "/sandbox" ), QStringLiteral( "fp1" ),
                                            QStringLiteral( "fp1" ) );
    CHECK( bad.diagnosisMismatch );

    const auto mutated = projectFaultDiagnosis( prior, QStringLiteral( "all_nodata" ),
                                                QStringLiteral( "all_nodata" ), {},
                                                QStringLiteral( "/sandbox" ), QStringLiteral( "fp1" ),
                                                QStringLiteral( "fp2" ) );
    CHECK_FALSE( mutated.sandboxUnchangedOriginal );
}

TEST_CASE( "experiment_studio debugger exact first divergence + confidence downgrade",
           "[experiment_studio]" )
{
    QJsonObject first;
    first.insert( QStringLiteral( "kind" ), QStringLiteral( "ParameterDivergence" ) );
    first.insert( QStringLiteral( "confidence" ), QStringLiteral( "high" ) );
    first.insert( QStringLiteral( "reference_step_id" ), QStringLiteral( "s1" ) );
    first.insert( QStringLiteral( "student_step_id" ), QStringLiteral( "s1" ) );
    first.insert( QStringLiteral( "evidence" ), QJsonArray{ QStringLiteral( "param" ) } );
    first.insert( QStringLiteral( "missing_evidence" ), QJsonArray{ QStringLiteral( "digest" ) } );
    QJsonObject report;
    report.insert( QStringLiteral( "reference_run_id" ), QStringLiteral( "ref" ) );
    report.insert( QStringLiteral( "student_run_id" ), QStringLiteral( "stu" ) );
    report.insert( QStringLiteral( "verdict" ), QStringLiteral( "incomplete" ) );
    report.insert( QStringLiteral( "has_first_divergence" ), true );
    report.insert( QStringLiteral( "first_divergence" ), first );
    report.insert( QStringLiteral( "evidence_gaps" ), QJsonArray{ QStringLiteral( "digest" ) } );
    const auto vm = projectFirstDivergence( report );
    CHECK( vm.hasFirstDivergence );
    CHECK( vm.divergenceKind == QStringLiteral( "ParameterDivergence" ) );
    CHECK( vm.referenceStepId == QStringLiteral( "s1" ) );
    CHECK( vm.confidenceDowngraded );
    CHECK( vm.causalConfidence == QStringLiteral( "low" ) );
}

TEST_CASE( "experiment_studio cancellation status surfaces in matrix", "[experiment_studio]" )
{
    StudyReport report = syntheticReport( 2 );
    report.runTable[0].status = QStringLiteral( "cancelled" );
    report.runTable[0].errorSummary = QStringLiteral( "cancelled: user" );
    report.cancelledCount = 1;
    report.recordedCount = 0;
    report.failedCount = 1;
    RunMatrixFilter f;
    f.statusEquals = QStringLiteral( "cancelled" );
    const auto vm = projectRunMatrix( report, f );
    REQUIRE( vm.rows.size() == 1 );
    CHECK( vm.rows[0].status == QStringLiteral( "cancelled" ) );
}

TEST_CASE( "experiment_studio 1000-point table projection baseline", "[experiment_studio][perf]" )
{
    const StudyReport report = syntheticReport( 1000 );
    const auto start = std::chrono::steady_clock::now();
    const auto vm = projectRunMatrix( report, {} );
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::steady_clock::now() - start )
                        .count();
    CHECK( vm.rows.size() == 1000 );
    // Generous offline baseline; projection must stay snappy for UI binding.
    CHECK( ms < 2000 );
}

TEST_CASE( "experiment_studio session roundtrip", "[experiment_studio]" )
{
    StudioSessionState s;
    s.studyId = QStringLiteral( "s" );
    s.activeTab = QStringLiteral( "matrix" );
    s.selectedPointIds = { QStringLiteral( "p0" ), QStringLiteral( "p1" ) };
    const auto back = StudioSessionState::fromJson( s.toJson() );
    CHECK( back.studyId == s.studyId );
    CHECK( back.selectedPointIds.size() == 2 );
}

TEST_CASE( "experiment_studio csv export neutralizes formula cells",
           "[experiment_studio][csv]" )
{
    // Operator-supplied strings (error summaries, asset paths) can start
    // with '=', '+', '-' or '@'; spreadsheet applications execute such
    // cells as formulas. The exported teaching table must neutralize them.
    QJsonObject report = syntheticReport( 3 ).toJson();
    QJsonArray table = report.value( QStringLiteral( "run_table" ) ).toArray();
    REQUIRE( !table.isEmpty() );
    QJsonObject row = table.at( 0 ).toObject();
    row.insert( QStringLiteral( "error_summary" ),
                QStringLiteral( "=cmd|'/c calc'!A0" ) );
    row.insert( QStringLiteral( "output_asset_path" ),
                QStringLiteral( "@SUM(1+1)" ) );
    table[0] = row;
    QJsonObject paddedRow = table.at( 1 ).toObject();
    paddedRow.insert( QStringLiteral( "error_summary" ),
                      QStringLiteral( "  +SUM(1+1)" ) );
    table[1] = paddedRow;
    report.insert( QStringLiteral( "run_table" ), table );

    const QString csv = studyRunTableToCsv( report );
    CHECK( !csv.contains( QStringLiteral( "\n=" ) ) );
    CHECK( !csv.contains( QStringLiteral( ",=" ) ) );
    CHECK( !csv.contains( QStringLiteral( ",@" ) ) );
    CHECK( csv.contains( QStringLiteral( "'=cmd" ) ) );
    CHECK( csv.contains( QStringLiteral( "'@SUM" ) ) );

    // Cell-exact assertions: merely quoting the cell (or missing the
    // leading-whitespace trim) is not neutralization. These inputs contain
    // no commas, so a simple split is faithful to the emitted row shape.
    const QStringList lines = csv.split( QLatin1Char( '\n' ), Qt::SkipEmptyParts );
    REQUIRE( lines.size() >= 3 );
    const QStringList firstCells = lines.at( 1 ).split( QLatin1Char( ',' ) );
    REQUIRE( firstCells.size() == 7 );
    CHECK( firstCells.at( 5 ) == QStringLiteral( "'=cmd|'/c calc'!A0" ) );
    CHECK( firstCells.at( 6 ) == QStringLiteral( "'@SUM(1+1)" ) );
    const QStringList paddedCells = lines.at( 2 ).split( QLatin1Char( ',' ) );
    REQUIRE( paddedCells.size() == 7 );
    CHECK( paddedCells.at( 5 ) == QStringLiteral( "'  +SUM(1+1)" ) );
}

TEST_CASE( "studio dock: only the synthetic demo builder may stamp synthetic documents",
           "[studio][honesty]" )
{
    // Structure oracle for the #1293/#1294 merge residue: the live
    // first-divergence path composes REAL analyzer output over recorded runs,
    // yet carried r2's stranded demo marker ("synthetic": true + "not derived
    // from recorded runs") into the exported bundle. Exactly one stamp site
    // may exist in the dock — the synthetic demo report builder; any second
    // site turns this red with the count.
    const std::filesystem::path dockPath =
        std::filesystem::path( SICNU_TEST_SOURCE_DIR ) / "src" / "app" /
        "experiment_studio" / "experiment_studio_dock.cpp";
    REQUIRE( std::filesystem::exists( dockPath ) );
    std::ifstream file( dockPath );
    REQUIRE( file.is_open() );
    const std::string source( ( std::istreambuf_iterator<char>( file ) ),
                              std::istreambuf_iterator<char>() );
    // The note stamp is pinned for the same reason: "not derived from
    // recorded runs" on real analyzer output is the dishonesty this gate
    // exists for, with or without the boolean beside it. Scan write syntax,
    // not one exact physical spelling: reformatting the insert or moving it
    // into a single helper must still be counted, while mere reads of the
    // marker (for example the spatial comparator's mode check) must not.
    const std::regex stampPattern(
        R"((?:\binsert\s*\(\s*QStringLiteral\s*\(\s*"synthetic"\s*\)\s*,\s*true\s*\)|\[\s*QStringLiteral\s*\(\s*"synthetic"\s*\)\s*\]\s*=\s*true\b|\[\s*"synthetic"\s*\]\s*=\s*true\b))" );
    const std::regex noteStampPattern(
        R"((?:\binsert\s*\(\s*QStringLiteral\s*\(\s*"synthetic_note"\s*\)|\[\s*QStringLiteral\s*\(\s*"synthetic_note"\s*\)\s*\]\s*=|\[\s*"synthetic_note"\s*\]\s*=))" );
    const auto countMatches = []( const std::string &text, const std::regex &pattern ) {
        int count = 0;
        const std::sregex_iterator end;
        for ( std::sregex_iterator it( text.begin(), text.end(), pattern ); it != end; ++it )
            ++count;
        return count;
    };
    // Counting alone is still too weak: a single write moved from the demo
    // scaffold into the live export path would keep the count at one. Pin
    // ownership structurally — the write may occur inside the demo builder's
    // function body and nowhere else in the dock translation unit.
    const std::string demoSignature =
        "void ExperimentStudioDock::applySyntheticRunMatrix()";
    const std::size_t demoBegin = source.find( demoSignature );
    REQUIRE( demoBegin != std::string::npos );
    const std::string nextSignature =
        "void ExperimentStudioDock::refreshMatrixPageControls()";
    const std::size_t demoEnd = source.find( nextSignature, demoBegin + demoSignature.size() );
    REQUIRE( demoEnd != std::string::npos );
    const std::string demoBody = source.substr( demoBegin, demoEnd - demoBegin );
    const std::string outsideDemo = source.substr( 0, demoBegin ) + source.substr( demoEnd );

    const int demoSites = countMatches( demoBody, stampPattern );
    const int outsideSites = countMatches( outsideDemo, stampPattern );
    const int demoNoteSites = countMatches( demoBody, noteStampPattern );
    const int outsideNoteSites = countMatches( outsideDemo, noteStampPattern );
    INFO( "synthetic stamp sites inside/outside demo builder: " << demoSites << "/" << outsideSites );
    INFO( "synthetic_note stamp sites inside/outside demo builder: " << demoNoteSites << "/" << outsideNoteSites );
    REQUIRE( demoSites == 1 );
    REQUIRE( outsideSites == 0 );
    REQUIRE( demoNoteSites == 1 );
    REQUIRE( outsideNoteSites == 0 );
}

TEST_CASE( "synthetic provenance survives export round-trip; live VMs never carry the marker",
           "[experiment_studio][provenance]" )
{
    // Demo scaffold: the report is derived from NO recorded run. Its synthetic
    // marker must survive the export write→read cycle, so an offline reload
    // can never mistake the scaffold for recorded analysis.
    StudioExportBundle bundle;
    bundle.studyId = QStringLiteral( "s1" );
    QJsonObject report = syntheticReport( 3 ).toJson();
    report.insert( QStringLiteral( "synthetic" ), true );
    report.insert( QStringLiteral( "synthetic_note" ),
                   QStringLiteral( "studio demonstration document, not derived from"
                                   " recorded runs" ) );
    bundle.studyReport = report;

    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const QString path = dir.filePath( QStringLiteral( "studio-export.json" ) );
    REQUIRE( writeStudioExportJson( bundle, path ).has_value() );
    const auto reloaded = readStudioExportJson( path );
    REQUIRE( reloaded.has_value() );
    CHECK( reloaded.value().studyReport.value( QStringLiteral( "synthetic" ) ).toBool() );
    CHECK( reloaded.value().studyReport.value( QStringLiteral( "synthetic_note" ) )
               .toString()
               .contains( QStringLiteral( "not derived from recorded runs" ) ) );

    // Live analyzer output over recorded runs carries the analyzer's own
    // verdict and evidence — the projection must never stamp it synthetic
    // (that mislabeling is exactly how a live export loses its provenance).
    QJsonObject analyzerReport;
    analyzerReport.insert( QStringLiteral( "reference_run_id" ), QStringLiteral( "run-a" ) );
    analyzerReport.insert( QStringLiteral( "student_run_id" ), QStringLiteral( "run-b" ) );
    analyzerReport.insert( QStringLiteral( "verdict" ), QStringLiteral( "incomplete" ) );
    analyzerReport.insert( QStringLiteral( "evidence_gaps" ),
                           QJsonArray{ QStringLiteral( "checkpoint" ) } );
    const QJsonObject vmJson = projectFirstDivergence( analyzerReport ).toJson();
    CHECK( !vmJson.contains( QStringLiteral( "synthetic" ) ) );
    CHECK( !vmJson.contains( QStringLiteral( "synthetic_note" ) ) );
    CHECK( vmJson.value( QStringLiteral( "verdict" ) ).toString()
           == QStringLiteral( "incomplete" ) );
}

TEST_CASE( "csv run table keeps exact 64-bit seeds", "[experiment_studio][csv][seed]" )
{
    QJsonObject report = syntheticReport( 2 ).toJson();
    QJsonArray table = report.value( QStringLiteral( "run_table" ) ).toArray();
    REQUIRE( table.size() == 2 );
    QJsonObject row = table.at( 0 ).toObject();
    // What toJson() writes for a full-width seed: the lossy legacy double plus
    // the exact decimal string the reader prefers.
    row.insert( QStringLiteral( "seed" ), 1.8446744073709552e19 ); // 2^64 rounded
    row.insert( QStringLiteral( "seed_u64" ), QStringLiteral( "18446744073709551615" ) );
    table[0] = row;
    report.insert( QStringLiteral( "run_table" ), table );

    const QString csv = studyRunTableToCsv( report );
    CHECK( csv.contains( QStringLiteral( "18446744073709551615" ) ) );
    // The double→qint64 cast of the rounded value is -1 (sign flip) — the
    // old form corrupted exactly this cell.
    CHECK( !csv.contains( QStringLiteral( "\n-1," ) ) );
    CHECK( !csv.contains( QStringLiteral( ",-1," ) ) );

    // Legacy documents without seed_u64 keep the lossless small-seed form.
    QJsonObject legacy = syntheticReport( 1 ).toJson();
    QJsonArray legacyTable = legacy.value( QStringLiteral( "run_table" ) ).toArray();
    QJsonObject legacyRow = legacyTable.at( 0 ).toObject();
    legacyRow.insert( QStringLiteral( "seed" ), 42.0 );
    // A genuinely legacy document carries ONLY the double form.
    legacyRow.remove( QStringLiteral( "seed_u64" ) );
    legacyTable[0] = legacyRow;
    legacy.insert( QStringLiteral( "run_table" ), legacyTable );
    const QString legacyCsv = studyRunTableToCsv( legacy );
    CHECK( legacyCsv.contains( QStringLiteral( ",42," ) ) );
}

// R10-B B8 (#S3 audit): a STOPPED study's partial curves must not read as a
// complete outcome in the sensitivity view — run_matrix_projection already
// carries StudyReport::stoppedReason into issues; projectSensitivity dropped
// it, painting partial data as a finished curve.
TEST_CASE( "experiment_studio stopped study surfaces in sensitivity view", "[experiment_studio]" )
{
    StudyReport report = syntheticReport( 4 );
    report.stoppedReason = QStringLiteral( "cancelled" );
    const auto vm = projectSensitivity( report );
    bool surfaced = false;
    for ( const QString &issue : vm.issues )
    {
        if ( issue == QLatin1String( "cancelled" ) )
            surfaced = true;
    }
    CHECK( surfaced );

    report.stoppedReason = QStringLiteral( "aborted:quota" );
    const auto vm2 = projectSensitivity( report );
    bool surfaced2 = false;
    for ( const QString &issue : vm2.issues )
    {
        if ( issue == QLatin1String( "aborted:quota" ) )
            surfaced2 = true;
    }
    CHECK( surfaced2 );
}
