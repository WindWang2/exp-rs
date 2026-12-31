// test_experiment_w2_r9.cpp — OCR deep-audit P2/P3 wave-2, round 9
// (swarm-p2p3-wave2-202612) regression lane: legacy seed typing on the
// run-bridge pins plus source-contract pins for the export/import/replay
// fixes whose defect triggers (mid-export mutation, twin pagination,
// stripped fingerprints, cross-thread unbind, size-unverifiable artifacts,
// failed starts, storage-error mislabelling) are not injectable in a fast
// lane.
#include <catch2/catch_test_macros.hpp>

#include "experiment/run_bridge.h"

#include <QFile>
#include <QJsonObject>
#include <cmath>

using namespace sicnu::experiment;

// ---------------------------------------------------------------------------
// EN-27-F11: the legacy numeric seed must be an exact non-negative integer —
// "seed": 1.5 used to truncate silently into seed 1.
// ---------------------------------------------------------------------------

TEST_CASE( "EN-27-F11: legacy fractional seeds are refused",
           "[experiment][w2][r9][EN-27-F11]" )
{
    QJsonObject pins;
    pins.insert( QStringLiteral( "seed" ), 1.5 );
    const auto refused = RunPins::fromJson( pins );
    REQUIRE_FALSE( refused.has_value() );

    pins.insert( QStringLiteral( "seed" ), -2 );
    REQUIRE_FALSE( RunPins::fromJson( pins ).has_value() );

    // Controls: integral seeds (and the lossless seed_hex lane) parse.
    pins.insert( QStringLiteral( "seed" ), 7 );
    const auto ok = RunPins::fromJson( pins );
    REQUIRE( ok.has_value() );
    REQUIRE( ok.value().seed == 7 );
    REQUIRE( ok.value().hasSeed );

    QJsonObject hexPins;
    hexPins.insert( QStringLiteral( "seed_hex" ), QStringLiteral( "ff" ) );
    const auto hex = RunPins::fromJson( hexPins );
    REQUIRE( hex.has_value() );
    REQUIRE( hex.value().seed == 255 );
}

// ---------------------------------------------------------------------------
// R9 source-contract pins — each pin fails if the guard is removed.
// ---------------------------------------------------------------------------

TEST_CASE( "wave-2 R9 source contracts: experiment guards stay in place",
           "[experiment][w2][r9][contract]" )
{
    auto readSource = []( const char *relative ) {
        QFile file( QString( CMAKE_SOURCE_DIR ) + QString::fromUtf8( relative ) );
        REQUIRE( file.open( QIODevice::ReadOnly ) );
        return QString::fromUtf8( file.readAll() );
    };

    // EN-27-F06: portable export re-hashes the COPY so the bundle pins the
    // bytes it actually contains.
    const QString exporter = readSource( "/src/experiment/reproduction_bundle.cpp" );
    REQUIRE( exporter.contains( QStringLiteral( "copiedDigest" ) ) );
    REQUIRE( exporter.contains( QStringLiteral( "changed during export" ) ) );
    // Review correction: the per-payload metadata pins the COPY's digest too
    // (it used to re-state the pre-copy source hash).
    REQUIRE( exporter.contains( QStringLiteral( "copiedDigestByRelPath.value( relPath, digest )" ) ) );

    // EN-27-F07: the duplicate-ingest twin scan is no longer capped at 10.
    const QString importer = readSource( "/src/experiment/reproduction_bundle_import.cpp" );
    REQUIRE( importer.contains( QStringLiteral( "runIdsByExecutionFingerprint( computedFingerprint, 1000 )" ) ) );

    // EN-27-F08: a stripped result_fingerprint falls back to the metrics
    // comparison — never a blind twins.first() idempotence.
    REQUIRE( !importer.contains( QStringLiteral( "alreadyPresentRunId = twins.first()" ) ) );
    REQUIRE( importer.contains( QStringLiteral( "falls back to the metrics comparison" ) ) );

    // EN-27-F10: the bridge target gate reads m_experimentId under the mutex.
    const QString bridge = readSource( "/src/experiment/run_bridge.cpp" );
    {
        const qsizetype lockLine = bridge.indexOf( QStringLiteral( "QMutexLocker lock( &m_mutex );" ) );
        const qsizetype gateLine = bridge.indexOf( QStringLiteral( "m_experimentId.isEmpty()" ) );
        REQUIRE( lockLine >= 0 );
        REQUIRE( gateLine > lockLine );
    }

    // EN-27-F12: an unwired artifact hook reports Unknown, never a plain Ok.
    const QString readiness = readSource( "/src/experiment/replay_readiness.cpp" );
    REQUIRE( readiness.contains( QStringLiteral( "no artifactAvailable hook" ) ) );

    // EN-27-F13: a failed start tombstones the Created row as Failed.
    const QString recorder = readSource( "/src/experiment/run_recorder.cpp" );
    REQUIRE( recorder.contains( QStringLiteral( "experiment.run_start_unpersisted" ) ) );

    // EN-27-F15: only a UNIQUE constraint is a promotion conflict.
    const QString store = readSource( "/src/experiment/experiment_store.cpp" );
    REQUIRE( store.contains( QStringLiteral( "EN-27-F15" ) ) );
    REQUIRE( store.contains( QStringLiteral( "sqlite3_extended_errcode" ) ) );

    // EN-39-F09: the capsule-diff header's identity-section list no longer
    // names software.revision (the implementation deliberately reports the
    // whole software section; the header annotation explains the change).
    const QString capsuleDiff = readSource( "/src/experiment/capsule/capsule_diff.h" );
    REQUIRE( !capsuleDiff.contains( QStringLiteral( "identity sections (goal, software.revision" ) ) );
    REQUIRE( capsuleDiff.contains( QStringLiteral( "EN-39-F09" ) ) );
}
