// test_experiment_w2_r8.cpp — OCR deep-audit P2/P3 wave-2, round 8
// (swarm-p2p3-wave2-202612) regression lane: benchmark comparability and
// delta contracts, seed round-trip integrity, capsule size bound, plus
// source-contract pins for the fixes whose defect triggers (crash windows,
// unwired hooks, torn report rewrites) are not injectable in a fast lane.
#include <catch2/catch_test_macros.hpp>

#include "experiment/benchmark_compare.h"
#include "experiment/benchmark_runner.h"
#include "experiment/capsule/capsule_io.h"
#include "experiment/comparison_ext.h"
#include "experiment/evaluation.h"
#include "dataset/dataset_ids.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonObject>
#include <QTemporaryDir>

#include <cmath>
#include <optional>

using namespace sicnu::experiment;

namespace
{

BenchmarkResult makeCompletedResult( const QString &resultId, const QString &definitionDigest )
{
    BenchmarkResult result;
    result.setResultId( resultId );
    result.setBenchmarkId( QStringLiteral( "bench-1" ) );
    result.setBenchmarkVersion( 1 );
    result.setDefinitionDigest( definitionDigest );
    result.setStatus( BenchmarkRunStatus::Completed );
    result.setDatasetVersionId( QStringLiteral( "dataset-1" ) );
    result.setSplitManifestId( QStringLiteral( "split-1" ) );
    // The embedded protocol must parse on the fromJson round-trip: a valid
    // subset vocabulary entry plus the pins.
    EvaluationProtocol protocol;
    protocol.setDatasetVersionId( QStringLiteral( "dataset-1" ) );
    protocol.setSplitManifestId( QStringLiteral( "split-1" ) );
    protocol.setSubset( QStringLiteral( "test" ) );
    result.setProtocol( protocol );
    MetricResult metric;
    metric.name = QStringLiteral( "overall_accuracy" );
    metric.value = 0.9;
    metric.scope = QStringLiteral( "overall" );
    result.metrics().append( metric );
    return result;
}

} // namespace

// ---------------------------------------------------------------------------
// EN-26-F05: identical pins do not make runs comparable — a different
// benchmark definition digest means the numbers answer different questions.
// ---------------------------------------------------------------------------

TEST_CASE( "EN-26-F05: definition digest mismatch blocks comparability",
           "[experiment][w2][r8][EN-26-F05]" )
{
    const BenchmarkResult a = makeCompletedResult( QStringLiteral( "A" ), QStringLiteral( "digest-1" ) );
    const BenchmarkResult b = makeCompletedResult( QStringLiteral( "B" ), QStringLiteral( "digest-1" ) );
    const auto same = compareBenchmarkResults( a, b );
    REQUIRE( same.comparable );

    const BenchmarkResult c = makeCompletedResult( QStringLiteral( "C" ), QStringLiteral( "digest-2" ) );
    const auto different = compareBenchmarkResults( a, c );
    REQUIRE_FALSE( different.comparable );
    bool namedDigest = false;
    for ( const QString &reason : different.reasons )
    {
        if ( reason.contains( QStringLiteral( "definition digest" ) ) )
            namedDigest = true;
    }
    REQUIRE( namedDigest );
}

// ---------------------------------------------------------------------------
// EN-26-F15: the relative-delta contract is exact — relative is undefined
// iff a == 0. A tiny-but-nonzero baseline carries a real relative delta.
// ---------------------------------------------------------------------------

TEST_CASE( "EN-26-F15: tiny nonzero baselines keep their relative delta",
           "[experiment][w2][r8][EN-26-F15]" )
{
    BenchmarkResult a = makeCompletedResult( QStringLiteral( "A" ), QStringLiteral( "d" ) );
    a.metrics().first().value = 1e-300;
    BenchmarkResult b = makeCompletedResult( QStringLiteral( "B" ), QStringLiteral( "d" ) );
    b.metrics().first().value = 2e-300;

    const auto comparison = compareBenchmarkResults( a, b );
    REQUIRE( comparison.comparable );
    REQUIRE( comparison.deltas.size() == 1 );
    REQUIRE_FALSE( comparison.deltas.first().relativeUndefined );
    REQUIRE( std::isfinite( comparison.deltas.first().relative ) );

    // Exact zero still flags relative-undefined.
    a.metrics().first().value = 0.0;
    const auto zero = compareBenchmarkResults( a, b );
    REQUIRE( zero.deltas.first().relativeUndefined );
}

// ---------------------------------------------------------------------------
// EN-26-F14: a persisted negative seed must refuse the round-trip instead
// of wrapping into 2^64-1.
// ---------------------------------------------------------------------------

TEST_CASE( "EN-26-F14: negative persisted seeds are refused",
           "[experiment][w2][r8][EN-26-F14]" )
{
    const BenchmarkResult a = makeCompletedResult( QStringLiteral( "A" ), QStringLiteral( "d" ) );
    // The gist's document: a bare negative "seed" with no seed_hex twin.
    QJsonObject json = a.toJson();
    json.remove( QStringLiteral( "seed_hex" ) );
    json.insert( QStringLiteral( "seed" ), -1 );
    const auto refused = BenchmarkResult::fromJson( json );
    REQUIRE_FALSE( refused.has_value() );

    json.insert( QStringLiteral( "seed" ), 42 );
    const auto ok = BenchmarkResult::fromJson( json );
    if ( !ok.has_value() )
    {
        // Round-trip guard: toJson must satisfy fromJson's structural gate
        // (schema_version, status, metrics shape) for the seed pin to be
        // the only variable under test.
        for ( const auto &diagnostic : ok.diagnostics() )
            WARN( diagnostic.code.toStdString() << ": "
                                                << diagnostic.message.toStdString() );
    }
    REQUIRE( ok.has_value() );
    REQUIRE( ok.value().seed() == 42 );

    // Review correction: a top-bit seed is negative as a QJson number, so it
    // only round-trips through seed_hex — toJson's own output must always
    // read back, while the bare negative number (no hex twin) stays refused.
    BenchmarkResult high = a;
    high.setSeed( Q_UINT64_C( 0xFFFFFFFFFFFFFFFF ) );
    const QJsonObject highJson = high.toJson();
    REQUIRE( highJson.value( QStringLiteral( "seed" ) ).toInteger() == -1 );
    REQUIRE( highJson.value( QStringLiteral( "seed_hex" ) ).toString() == QStringLiteral( "ffffffffffffffff" ) );
    const auto highBack = BenchmarkResult::fromJson( highJson );
    REQUIRE( highBack.has_value() );
    REQUIRE( highBack.value().seed() == Q_UINT64_C( 0xFFFFFFFFFFFFFFFF ) );
    QJsonObject noHex = highJson;
    noHex.remove( QStringLiteral( "seed_hex" ) );
    REQUIRE_FALSE( BenchmarkResult::fromJson( noHex ).has_value() );
    QJsonObject badHex = highJson;
    badHex.insert( QStringLiteral( "seed_hex" ), QStringLiteral( "zz" ) );
    const auto refusedHex = BenchmarkResult::fromJson( badHex );
    REQUIRE_FALSE( refusedHex.has_value() );
    REQUIRE( refusedHex.diagnostics().first().message.contains( QStringLiteral( "seed_hex" ) ) );
}

// ---------------------------------------------------------------------------
// EN-26-F12: capsule loading refuses dataset-sized inputs before readAll()
// slurps them into memory.
// ---------------------------------------------------------------------------

TEST_CASE( "EN-26-F12: oversized capsule files are refused before allocation",
           "[experiment][w2][r8][EN-26-F12]" )
{
    QTemporaryDir dir;
    const QString path = dir.filePath( QStringLiteral( "huge.capsule" ) );
    {
        QFile file( path );
        REQUIRE( file.open( QIODevice::WriteOnly ) );
        // Sparse resize: instant, no 257 MB of writes.
        REQUIRE( file.resize( 257LL * 1024 * 1024 ) );
    }
    const auto refused = sicnu::experiment::capsule::CapsuleIO::loadCapsule( path );
    REQUIRE_FALSE( refused.has_value() );
    REQUIRE( refused.diagnostics().first().code == QStringLiteral( "capsule.too_large" ) );
}

// ---------------------------------------------------------------------------
// R8 source-contract pins — fixed items whose defect triggers are not
// injectable in a fast lane. Each pin fails if the guard is removed.
// ---------------------------------------------------------------------------

TEST_CASE( "wave-2 R8 source contracts: experiment guards stay in place",
           "[experiment][w2][r8][contract]" )
{
    auto readSource = []( const char *relative ) {
        QFile file( QString( CMAKE_SOURCE_DIR ) + QString::fromUtf8( relative ) );
        REQUIRE( file.open( QIODevice::ReadOnly ) );
        return QString::fromUtf8( file.readAll() );
    };

    // EN-26-F06: ABSENT support under an ACTIVE support gate is insufficient
    // EVIDENCE (the -1 lookup no longer passes silently), while
    // present-but-malformed support keeps the F-S-experiment-01-06
    // disclosure contract. Behaviour in the EN-26-F06 case below.
    const QString comparisonExt = readSource( "/src/experiment/comparison_ext.cpp" );
    REQUIRE( comparisonExt.contains( "familySupportA < 0 && !invalidReportedA" ) );
    REQUIRE( comparisonExt.contains( "invalidSupportA.contains( supportLeaf )" ) );
    REQUIRE( !comparisonExt.contains( "familySupportA < 0 || familySupportA < minTestClassSupport" ) );

    // EN-26-F07: the timeline entry names the primary divergence first.
    const QString timeline = readSource( "/src/experiment/debugger/timeline_model.cpp" );
    const qsizetype divergent = timeline.indexOf( QStringLiteral( "matched_divergent" ) );
    const qsizetype incomparable = timeline.indexOf( QStringLiteral( "matched_incomparable" ) );
    REQUIRE( divergent >= 0 );
    REQUIRE( incomparable > divergent );

    // EN-26-F08: the lab-report triple stages + renames (rewrite-safety).
    // Review correction: the staged leaf is process-unique and phase 2
    // REPLACES the target in place — a remove-then-rename left no report at
    // all when the rename failed. Text mode keeps the platform line endings.
    const QString writers = readSource( "/src/experiment/bridge/lab_report_writers.cpp" );
    // X-DATA-01-F05: the same region (lab_report_writers.cpp:655-703) — the
    // sibling set is staged in full before any target is touched.
    REQUIRE( writers.contains( QStringLiteral( "Phase 1 stages every payload beside its target" ) ) );
    REQUIRE( writers.contains( QStringLiteral( "atomic_fs::reservedStagedPathFor" ) ) );
    REQUIRE( writers.contains( QStringLiteral( "atomic_fs::renameReplaceQuiet" ) ) );
    REQUIRE( writers.contains( QStringLiteral( "QIODevice::Truncate | QIODevice::Text" ) ) );
    REQUIRE( !writers.contains( QStringLiteral( "QFile::rename" ) ) );
    REQUIRE( !writers.contains( QStringLiteral( "QFile::remove( targets.at( i ) )\n" ) ) );

    // EN-26-F09: uint64 parameters above 2^53 hash from exact decimal text.
    const QString evidenceSource = readSource( "/src/experiment/debugger/evidence_source.cpp" );
    REQUIRE( evidenceSource.contains( QStringLiteral( "9007199254740992ULL" ) ) );

    // EN-26-F13: a failed enable unbinds the monitor (no half-bound state).
    const QString adapter = readSource( "/src/experiment/bridge/workflow_experiment_adapter.cpp" );
    REQUIRE( adapter.contains( QStringLiteral( "m_experimentDbPath.clear()" ) ) );

    // EN-27-F03: bundle-vs-run compare checks the identity pins first.
    const QString bundle = readSource( "/src/experiment/reproduction_bundle.cpp" );
    REQUIRE( bundle.contains( QStringLiteral( "identity pins differ between the bundle" ) ) );

    // EN-27-F04: an unwired algorithm-availability hook blocks Exact.
    REQUIRE( bundle.contains( QStringLiteral( "bool algorithmChecked" ) ) );
    REQUIRE( bundle.contains( QStringLiteral( "&& algorithmChecked && provenancePinned" ) ) );

    // EN-27-F05: dropped run artifacts are named during portable export.
    REQUIRE( bundle.contains( QStringLiteral( "does not exist" ) ) );
    REQUIRE( bundle.contains( QStringLiteral( "cannot hash %1 (%2)" ) ) );
}

// EN-26-F06: an ABSENT support value under an ACTIVE support gate is
// insufficient evidence (the -1 lookup used to pass silently); a
// present-but-malformed value keeps the F-S-experiment-01-06 contract
// (disclosed as an invalid_support note, gate untouched); with the gate
// off nothing is flagged.
TEST_CASE( "EN-26-F06: absent support cannot pass an active support gate",
           "[experiment][comparison][w2-r8]" )
{
    EvaluationProtocol protocol;
    protocol.setDatasetVersionId( sicnu::dataset::DatasetVersionId::generate().toString() );
    protocol.setSplitManifestId( QStringLiteral( "split-manifest" ) );
    protocol.setSubset( QStringLiteral( "test" ) );

    MetricRecord a;
    MetricRecord b;
    a.protocol = protocol;
    b.protocol = protocol;

    // "support" absent → -1 with no disclosure; "support" malformed → -1
    // WITH an invalid_support note (the wave-1 contract).
    const auto metrics = []( double value, const std::optional<double> &support ) {
        QJsonObject cls{ { QStringLiteral( "f1" ), value } };
        if ( support )
            cls.insert( QStringLiteral( "support" ), *support );
        return QJsonObject{
            { QStringLiteral( "per_class" ),
              QJsonObject{ { QStringLiteral( "water" ), cls } } }
        };
    };
    const auto notesOf = []( const PairedRunSummary &s ) {
        return s.notes.join( QLatin1Char( '\n' ) );
    };

    // 1. Absent on both sides, gate active → insufficient, no note.
    a.metrics = metrics( 0.4, std::nullopt );
    b.metrics = metrics( 0.6, std::nullopt );
    PairedRunSummary s = pairedRunComparison( a, b, nullptr, 30 );
    REQUIRE( s.deltas.size() == 1 );
    CHECK( s.deltas.first().supportA == -1 );
    CHECK( s.deltas.first().supportB == -1 );
    CHECK( s.deltas.first().insufficientSupport );
    CHECK_FALSE( notesOf( s ).contains( QStringLiteral( "invalid_support" ) ) );

    // 2. Gate off (threshold 0) → the flag is never raised.
    s = pairedRunComparison( a, b, nullptr, 0 );
    REQUIRE( s.deltas.size() == 1 );
    CHECK_FALSE( s.deltas.first().insufficientSupport );

    // 3. Absent on ONE side only → that side cannot prove the threshold.
    a.metrics = metrics( 0.4, 100.0 );
    b.metrics = metrics( 0.6, std::nullopt );
    s = pairedRunComparison( a, b, nullptr, 30 );
    REQUIRE( s.deltas.size() == 1 );
    CHECK( s.deltas.first().supportA == 100 );
    CHECK( s.deltas.first().supportB == -1 );
    CHECK( s.deltas.first().insufficientSupport );

    // 4. Present but malformed (negative / non-integer): disclosed by note,
    //    NOT raised as insufficient support (F-S-experiment-01-06).
    a.metrics = metrics( 0.4, -1.5 );
    b.metrics = metrics( 0.6, 1e300 );
    s = pairedRunComparison( a, b, nullptr, 30 );
    REQUIRE( s.deltas.size() == 1 );
    CHECK( s.deltas.first().supportA == -1 );
    CHECK( s.deltas.first().supportB == -1 );
    CHECK_FALSE( s.deltas.first().insufficientSupport );
    CHECK( notesOf( s ).contains( QStringLiteral( "invalid_support:" ) ) );

    // 5. Present and below the threshold → insufficient (unchanged rule).
    a.metrics = metrics( 0.4, 5.0 );
    b.metrics = metrics( 0.6, 40.0 );
    s = pairedRunComparison( a, b, nullptr, 30 );
    REQUIRE( s.deltas.size() == 1 );
    CHECK( s.deltas.first().insufficientSupport );
}
