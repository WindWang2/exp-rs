// test_output_retention.cpp — Outputs management track (GOAL 05 / WP-E):
// retention evaluation semantics (committed protection, reference
// protection, quota order, orphan marking) plus the retention audit record
// round trip with its epoch-ms double convention.
#include <catch2/catch_test_macros.hpp>

#include "processing/framework/output_retention.h"
#include "data/governance/retention_records.h"
#include "app/notification_store.h"  // GOAL 02: setRetentionDryRunSink declaration

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QTemporaryDir>

#include <vector>

namespace
{

sicnu::outputs::OutputRecord makeRecord( const std::string &assetId,
                                         sicnu::outputs::OutputState state,
                                         long long completedAtMs,
                                         long long sizeBytes = 100,
                                         bool referenced = false )
{
    sicnu::outputs::OutputRecord record;
    record.executionId = "task-1";
    record.assetId = assetId;
    record.path = "/tmp/" + assetId;
    record.state = state;
    record.sizeBytes = sizeBytes;
    record.completedAtMs = completedAtMs;
    record.lineageReferenced = referenced;
    return record;
}

constexpr long long kDay = 24LL * 60 * 60 * 1000;
constexpr long long kNow = 100LL * kDay;

} // namespace

TEST_CASE( "committed outputs are never auto-deleted", "[outputs][retention]" )
{
    std::vector<sicnu::outputs::OutputRecord> records;
    records.push_back( makeRecord( "committed-old", sicnu::outputs::OutputState::Committed,
                                   kNow - 30 * kDay ) );
    sicnu::outputs::RetentionRule rule; // 7 days default
    const sicnu::outputs::RetentionPlan plan = sicnu::outputs::evaluateRetention( records, rule, kNow );
    REQUIRE( plan.candidates.size() == 1 );
    REQUIRE( plan.candidates[0].action == sicnu::outputs::RetentionAction::Keep );
    REQUIRE( plan.candidates[0].reason == "committed-protected" );
    REQUIRE( plan.toPurge == 0 );
}

TEST_CASE( "lineage-referenced records are never purged even past the window",
           "[outputs][retention]" )
{
    std::vector<sicnu::outputs::OutputRecord> records;
    records.push_back( makeRecord( "temp-referenced", sicnu::outputs::OutputState::Temp,
                                   kNow - 30 * kDay, 100, /*referenced=*/true ) );
    records.push_back( makeRecord( "archived-referenced", sicnu::outputs::OutputState::Archived,
                                   kNow - 30 * kDay, 100, /*referenced=*/true ) );
    const sicnu::outputs::RetentionPlan plan =
        sicnu::outputs::evaluateRetention( records, {}, kNow );
    REQUIRE( plan.toPurge == 0 );
    for ( const auto &candidate : plan.candidates )
    {
        REQUIRE( candidate.action == sicnu::outputs::RetentionAction::Keep );
        REQUIRE( candidate.reason == "lineage-referenced" );
    }
}

TEST_CASE( "temp and archived outputs past the window are purge candidates",
           "[outputs][retention]" )
{
    std::vector<sicnu::outputs::OutputRecord> records;
    records.push_back( makeRecord( "temp-fresh", sicnu::outputs::OutputState::Temp, kNow - 1 * kDay ) );
    records.push_back( makeRecord( "temp-old", sicnu::outputs::OutputState::Temp, kNow - 8 * kDay ) );
    records.push_back( makeRecord( "archived-old", sicnu::outputs::OutputState::Archived, kNow - 10 * kDay ) );
    sicnu::outputs::RetentionRule rule;
    rule.retentionDays = 7;
    const sicnu::outputs::RetentionPlan plan = sicnu::outputs::evaluateRetention( records, rule, kNow );
    REQUIRE( plan.toPurge == 2 );
    REQUIRE( plan.kept == 1 );
    for ( const auto &candidate : plan.candidates )
    {
        if ( candidate.action == sicnu::outputs::RetentionAction::Purge )
        {
            REQUIRE( ( candidate.record.assetId == "temp-old" ||
                       candidate.record.assetId == "archived-old" ) );
            REQUIRE( candidate.reason == "age" );
        }
    }
    // retentionDays = 0 disables age purging entirely.
    sicnu::outputs::RetentionRule off;
    off.retentionDays = 0;
    const sicnu::outputs::RetentionPlan offPlan =
        sicnu::outputs::evaluateRetention( records, off, kNow );
    REQUIRE( offPlan.toPurge == 0 );
}

TEST_CASE( "quota purges oldest temp/archived first until under budget",
           "[outputs][retention]" )
{
    std::vector<sicnu::outputs::OutputRecord> records;
    // 4 MiB of non-committed bytes, oldest first.
    records.push_back( makeRecord( "temp-oldest", sicnu::outputs::OutputState::Temp, kNow - 10 * kDay, 1LL * 1024 * 1024 ) );
    records.push_back( makeRecord( "archived-mid", sicnu::outputs::OutputState::Archived, kNow - 5 * kDay, 1LL * 1024 * 1024 ) );
    records.push_back( makeRecord( "temp-newer", sicnu::outputs::OutputState::Temp, kNow - 2 * kDay, 1LL * 1024 * 1024 ) );
    records.push_back( makeRecord( "temp-newest", sicnu::outputs::OutputState::Temp, kNow - 1 * kDay, 1LL * 1024 * 1024 ) );
    // A committed blob that MUST survive the quota sweep.
    records.push_back( makeRecord( "committed-big", sicnu::outputs::OutputState::Committed, kNow - 9 * kDay, 100LL * 1024 * 1024 ) );

    sicnu::outputs::RetentionRule rule;
    rule.retentionDays = 0; // age purging off — quota only
    rule.quotaMB = 2;       // budget: 2 MiB of non-committed bytes
    const sicnu::outputs::RetentionPlan plan =
        sicnu::outputs::evaluateRetention( records, rule, kNow );

    // Oldest-first quota sweep: temp-oldest and archived-mid go; the two
    // newer temps fit the budget; the committed blob is untouched (kept).
    REQUIRE( plan.toPurge == 2 );
    REQUIRE( plan.kept == 3 );
    const auto candidateFor = [&]( const std::string &assetId )
    {
        for ( const auto &candidate : plan.candidates )
            if ( candidate.record.assetId == assetId )
                return candidate;
        return sicnu::outputs::RetentionCandidate{};
    };
    const auto oldest = candidateFor( "temp-oldest" );
    REQUIRE( oldest.action == sicnu::outputs::RetentionAction::Purge );
    REQUIRE( oldest.reason == "quota" );
    REQUIRE( candidateFor( "archived-mid" ).action == sicnu::outputs::RetentionAction::Purge );
    REQUIRE( candidateFor( "temp-newer" ).action == sicnu::outputs::RetentionAction::Keep );
    REQUIRE( candidateFor( "temp-newest" ).action == sicnu::outputs::RetentionAction::Keep );
    const auto committed = candidateFor( "committed-big" );
    REQUIRE( committed.action == sicnu::outputs::RetentionAction::Keep );
    REQUIRE( committed.reason == "committed-protected" );
}

TEST_CASE( "missing files mark records orphaned without deleting them",
           "[outputs][retention]" )
{
    std::vector<sicnu::outputs::OutputRecord> records;
    records.push_back( makeRecord( "ghost", sicnu::outputs::OutputState::Orphaned, kNow - 30 * kDay ) );
    const sicnu::outputs::RetentionPlan plan =
        sicnu::outputs::evaluateRetention( records, {}, kNow );
    REQUIRE( plan.markedOrphaned == 1 );
    REQUIRE( plan.toPurge == 0 );
    REQUIRE( plan.candidates[0].action == sicnu::outputs::RetentionAction::MarkOrphaned );
    REQUIRE( plan.candidates[0].reason == "file-missing" );
}

TEST_CASE( "the temp→archived transition only moves temp records", "[outputs][retention]" )
{
    const sicnu::outputs::OutputRecord temp =
        makeRecord( "t", sicnu::outputs::OutputState::Temp, kNow );
    const sicnu::outputs::OutputRecord archived =
        sicnu::outputs::applyRetentionTransition( temp );
    REQUIRE( archived.state == sicnu::outputs::OutputState::Archived );
    // Non-temp records pass through unchanged.
    const sicnu::outputs::OutputRecord committed =
        makeRecord( "c", sicnu::outputs::OutputState::Committed, kNow );
    REQUIRE( sicnu::outputs::applyRetentionTransition( committed ).state ==
             sicnu::outputs::OutputState::Committed );
}

TEST_CASE( "retention records round-trip with millisecond precision",
           "[outputs][retention][audit]" )
{
    sicnu::workspace::RetentionRecord record;
    // A prime ms value: survives the double round trip exactly, and would
    // expose any toInt()-style truncation.
    record.evaluatedAtMs = 1764723456789LL;
    record.dryRun = false;
    record.actor = QStringLiteral( "preferences" );
    record.kept = 3;
    record.purged = 2;
    record.markedOrphaned = 1;
    record.totalBytes = 5LL * 1024 * 1024;
    record.failed << QStringLiteral( "asset-x: file delete failed: EACCES" );

    const QJsonObject json = record.toJson();
    REQUIRE( json.value( "schema" ).toString() == QStringLiteral( "sicnu.retention-record/1" ) );
    REQUIRE( json.value( "evaluatedAt" ).type() == QJsonValue::Double );

    const auto parsed = sicnu::workspace::RetentionRecord::fromJson( json );
    REQUIRE( parsed.has_value() );
    REQUIRE( parsed->evaluatedAtMs == 1764723456789LL );
    REQUIRE( parsed->dryRun == false );
    REQUIRE( parsed->kept == 3 );
    REQUIRE( parsed->purged == 2 );
    REQUIRE( parsed->markedOrphaned == 1 );
    REQUIRE( parsed->totalBytes == 5LL * 1024 * 1024 );
    REQUIRE( parsed->failed.size() == 1 );

    // Foreign schema / missing evaluatedAt refuse closed.
    QJsonObject foreign = json;
    foreign.insert( "schema", QStringLiteral( "someone.else/9" ) );
    REQUIRE( !sicnu::workspace::RetentionRecord::fromJson( foreign ).has_value() );
    QJsonObject missingTime = json;
    missingTime.remove( "evaluatedAt" );
    REQUIRE( !sicnu::workspace::RetentionRecord::fromJson( missingTime ).has_value() );
}

TEST_CASE( "dry-run evaluations invoke the notification sink, applied runs do not",
           "[outputs][retention][notifications]" )
{
    // GOAL 02: the retention dry-run source lands in the notification center
    // through the injectable sink (declared in app/notification_store.h,
    // defined in output_retention.cpp — D-012). Nothing registered → no call.
    namespace outputs = sicnu::outputs;

    std::vector<outputs::OutputRecord> records;
    records.push_back( makeRecord( "stale-temp", outputs::OutputState::Temp,
                                   kNow - 30 * kDay ) );

    outputs::RetentionPlan captured;
    outputs::setRetentionDryRunSink( [&]( const outputs::RetentionPlan &plan )
                                     { captured = plan; } );
    const outputs::RetentionPlan plan =
        outputs::evaluateRetention( records, outputs::RetentionRule(), kNow,
                                    /*dryRun=*/true );
    REQUIRE( plan.dryRun );
    REQUIRE( plan.toPurge == 1 );
    REQUIRE( captured.dryRun );
    REQUIRE( captured.toPurge == 1 );

    // Unregistered → dry-run produces no sink call; applied runs never do.
    outputs::setRetentionDryRunSink( {} );
    captured = outputs::RetentionPlan{};
    ( void ) outputs::evaluateRetention( records, outputs::RetentionRule(), kNow,
                                         /*dryRun=*/true );
    REQUIRE( captured.candidates.empty() );
    ( void ) outputs::evaluateRetention( records, outputs::RetentionRule(), kNow,
                                         /*dryRun=*/false );
    REQUIRE( captured.candidates.empty() );
}

// ── Outputs phase-5 (GOAL 05 五期 / WP-D — adjudicated add-on, the track's
// DECISIONS D-8): the structured evaluation output. The temp breakdown is
// what the Data Doctor's "可回收的临时产物" hint reports; the delta + the
// sicnu.retention-eval-state/1 sidecar answer "新增 since the last
// evaluation". Pure functions — nothing here deletes anything.

TEST_CASE( "temp stats and the since-last-evaluation delta report the recoverable numbers",
           "[outputs][retention]" )
{
    using sicnu::outputs::OutputRecord;
    using sicnu::outputs::OutputState;
    using sicnu::outputs::RetentionEvalState;
    using sicnu::outputs::RetentionRule;

    std::vector<OutputRecord> records;
    // Old temp (beyond the 7-day default) → Purge = recoverable.
    records.push_back( makeRecord( "temp-old", OutputState::Temp, kNow - 8 * kDay, 2 * 1000 * 1000 ) );
    // Fresh temp (inside the window) → kept, but NEW since the last eval.
    records.push_back( makeRecord( "temp-new", OutputState::Temp, kNow - 1 * kDay, 500 * 1000 ) );
    // Committed sibling — never counted in temp stats.
    records.push_back(
        makeRecord( "committed", OutputState::Committed, kNow - 1 * kDay, 10 * 1000 * 1000 ) );

    const auto plan = sicnu::outputs::evaluateRetention( records, RetentionRule{}, kNow, /*dryRun=*/true );
    const auto stats = sicnu::outputs::retentionTempStats( plan );
    REQUIRE( stats.tempCount == 2 );
    REQUIRE( stats.tempBytes == 2 * 1000 * 1000 + 500 * 1000 );
    REQUIRE( stats.recoverableCount == 1 );
    REQUIRE( stats.recoverableBytes == 2 * 1000 * 1000 );

    // Missing state file = first evaluation: every temp record counts as new.
    RetentionEvalState first;
    REQUIRE( sicnu::outputs::loadRetentionEvalState( "/nonexistent/retention-eval-state.json", first ) );
    REQUIRE( first.lastEvaluatedAtMs == 0 );
    const auto deltaFirst = sicnu::outputs::retentionEvalDelta( records, first );
    REQUIRE( deltaFirst.sinceMs == 0 );
    REQUIRE( deltaFirst.newTempCount == 2 );

    // After a stamped evaluation: only the newer temp record is new.
    RetentionEvalState stamped;
    stamped.lastEvaluatedAtMs = kNow - 2 * kDay;
    const auto delta = sicnu::outputs::retentionEvalDelta( records, stamped );
    REQUIRE( delta.sinceMs == kNow - 2 * kDay );
    REQUIRE( delta.newTempCount == 1 );
    REQUIRE( delta.newTempBytes == 500 * 1000 );
}

TEST_CASE( "retention eval state round trips and fails closed on a foreign schema",
           "[outputs][retention]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const QString statePath = dir.filePath( QStringLiteral( "retention-eval-state.json" ) );

    sicnu::outputs::RetentionEvalState state;
    state.lastEvaluatedAtMs = 1721990400000LL;
    REQUIRE( sicnu::outputs::saveRetentionEvalState( statePath.toStdString(), state ) );

    sicnu::outputs::RetentionEvalState loaded;
    REQUIRE( sicnu::outputs::loadRetentionEvalState( statePath.toStdString(), loaded ) );
    REQUIRE( loaded.lastEvaluatedAtMs == 1721990400000LL );
    REQUIRE( loaded.schema == "sicnu.retention-eval-state/1" );

    {
        QFile foreign( statePath );
        REQUIRE( foreign.open( QIODevice::WriteOnly | QIODevice::Truncate ) );
        foreign.write( "{\"schema\":\"someone-else/9\",\"lastEvaluatedAtMs\":5}" );
    }
    sicnu::outputs::RetentionEvalState rejected;
    REQUIRE_FALSE( sicnu::outputs::loadRetentionEvalState( statePath.toStdString(), rejected ) );
    REQUIRE( rejected.lastEvaluatedAtMs == 0 );
}
