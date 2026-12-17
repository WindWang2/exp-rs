// test_data_platform_surface.cpp — Platform 7.0 dataset/experiment MCP
// surface tests:
//   - split manifest persistence (immutability, idempotency, conflict)
//   - leakage report persistence (append-only, latest, split_not_found)
//   - the dataset:/experiment:/reproducibility: tool handlers over real
//     stores: bounded pages, truthful errors, honest readiness levels
#include <catch2/catch_test_macros.hpp>

#include "agent/data_platform_tools.h"
#include "dataset/dataset_manifest.h"
#include "dataset/dataset_store.h"
#include "dataset/dataset_types.h"
#include "dataset/leakage_audit.h"
#include "dataset/sample.h"
#include "dataset/split.h"
#include "experiment/experiment_store.h"
#include "experiment/experiment_types.h"
#include "recipes/recipe_registry.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QVariantMap>

#include <sqlite3.h>

#include <stdexcept>
#include <string>

using namespace sicnu::dataset;

namespace
{

struct Fixture
{
    QTemporaryDir dir;
    QString datasetDb;
    QString experimentDb;

    Fixture()
    {
        datasetDb = dir.filePath( QStringLiteral( "dataset.db" ) );
        experimentDb = dir.filePath( QStringLiteral( "experiment.db" ) );
    }
};

// Builds a store with one committed version carrying @p count point samples
// split into two groups, plus a stored k-fold split manifest with leakage
// audit evidence.
struct SeededStore
{
    Fixture fixture;
    DatasetStore store;
    QString versionId;
    QString manifestId;

    explicit SeededStore( int sampleCount = 20, bool plantDuplicateDigests = true,
                          bool sharedGroups = true, bool sharedScenes = true,
                          bool closePoints = true )
    {
        REQUIRE( store.open( fixture.datasetDb ) );
        const auto datasetId = DatasetId::generate();
        REQUIRE( store.createDataset( datasetId, QStringLiteral( "seeded" ) ).has_value() );
        const auto newVersionId = DatasetVersionId::generate();
        DatasetManifest manifest;
        manifest.setDatasetId( datasetId.toString() );
        manifest.setVersionId( newVersionId.toString() );
        manifest.setName( QStringLiteral( "seeded" ) );
        manifest.setCreatedAtUtc( QDateTime::fromString(
            QStringLiteral( "2026-09-09T00:00:00.000Z" ), Qt::ISODateWithMs ) );
        const auto version = store.createDraftVersion( manifest );
        REQUIRE( version.has_value() );
        versionId = version.value().versionId();

        QVector<SampleRecord> samples;
        for ( int i = 0; i < sampleCount; ++i )
        {
            SampleRecord sample;
            sample.setSampleId(
                SampleId::generate().toString() );
            sample.setDatasetVersionId( versionId );
            sample.setKind( SampleKind::Point );
            sample.setGroupId( sharedGroups
                                   ? ( i % 2 == 0 ? QStringLiteral( "group-a" )
                                                  : QStringLiteral( "group-b" ) )
                                   : QStringLiteral( "group-%1" ).arg( i ) );
            PointSample point;
            point.x = closePoints ? i : i * 10000.0;
            point.y = closePoints ? i * 2 : i * 20000.0;
            sample.payload() = point;
            sample.provenance()[QStringLiteral( "scene_id" )] =
                sharedScenes ? ( i % 4 == 0 ? QStringLiteral( "scene-1" )
                                            : QStringLiteral( "scene-2" ) )
                             : QStringLiteral( "scene-%1" ).arg( i );
            // Planted duplicates feed the leakage findings in small fixtures;
            // large scan fixtures need unique digests or the pairwise finding
            // cap refuses the audit before the scan cap is even reachable.
            sample.provenance()[QStringLiteral( "content_digest" )] =
                plantDuplicateDigests ? QStringLiteral( "digest-%1" ).arg( i % 5 )
                                      : QStringLiteral( "digest-unique-%1" ).arg( i );
            samples.append( sample );
        }
        REQUIRE( store.addSamples( samples ).has_value() );

        SplitConfig config;
        config.method = SplitMethod::KFold;
        config.seed = 42;
        config.foldCount = 4;
        QVector<SplitInput> inputs;
        for ( const auto &sample : samples )
        {
            SplitInput input;
            input.sampleId = sample.sampleId();
            input.groupId = sample.groupId();
            inputs.append( input );
        }
        const auto generated = SplitEngine::generate( config, versionId, inputs );
        REQUIRE( generated.has_value() );
        manifestId = generated.value().manifestId();
        REQUIRE( store.saveSplitManifest( generated.value() ).has_value() );
        const auto commitId = DatasetVersionId::fromString( version.value().versionId() ).value();
        REQUIRE( store.stageVersion( commitId ).has_value() );
        REQUIRE( store.commitVersion( commitId ).has_value() );
    }
};

QVariantMap baseArgs( const QString &datasetDb )
{
    QVariantMap args;
    args.insert( QStringLiteral( "dataset_db" ), datasetDb );
    return args;
}

QVariantMap variantArgs( const QString &experimentDb )
{
    QVariantMap args;
    args.insert( QStringLiteral( "experiment_db" ), experimentDb );
    return args;
}

} // namespace

TEST_CASE( "split manifest persistence is immutable and idempotent", "[dataset][store][splits]" )
{
    SeededStore seeded;
    const auto manifest = seeded.store.splitManifestById( seeded.manifestId );
    REQUIRE( manifest.has_value() );
    REQUIRE( manifest->manifestId() == seeded.manifestId );
    REQUIRE( manifest->fingerprint() ==
             splitManifestFingerprint( manifest.value() ) );

    // Idempotent re-save of identical content.
    REQUIRE( seeded.store.saveSplitManifest( manifest.value() ).has_value() );

    // A different note is NOT different content (#1056): the content
    // fingerprint excludes presentation fields, so re-saving an annotated
    // copy is the same idempotent no-op, not a conflict.
    auto annotated = manifest.value();
    annotated.setNote( QStringLiteral( "annotated" ) );
    CHECK( splitManifestFingerprint( annotated ) ==
           splitManifestFingerprint( manifest.value() ) );
    REQUIRE( seeded.store.saveSplitManifest( annotated ).has_value() );

    // Re-saving the same id with different content is a conflict.
    auto mutated = manifest.value();
    mutated.assignments()[0].sampleId = QStringLiteral( "re-pointed" );
    const auto conflict = seeded.store.saveSplitManifest( mutated );
    REQUIRE( !conflict.has_value() );
    REQUIRE( conflict.diagnostics().first().code == QStringLiteral( "dataset.conflict" ) );

    // Loading a missing manifest reads as absent.
    REQUIRE( !seeded.store.splitManifestById( QStringLiteral( "nope" ) ).has_value() );

    // Listed under its version.
    const auto listed = seeded.store.splitManifestsForVersion(
        DatasetVersionId::fromString( manifest->datasetVersionId() ).value() );
    REQUIRE( listed.size() == 1 );
    REQUIRE( listed.first().manifestId() == seeded.manifestId );
}

TEST_CASE( "a newer-schema store opens read-only WITHOUT running DDL against it (#1390)",
           "[dataset][store][schema]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const QString dbPath = dir.filePath( QStringLiteral( "newer.db" ) );

    // Minimal store written by a NEWER binary: ds_meta carries a higher
    // schema_version and nothing else exists yet.
    {
        sqlite3 *raw = nullptr;
        REQUIRE( sqlite3_open( dbPath.toUtf8().constData(), &raw ) == SQLITE_OK );
        char *error = nullptr;
        REQUIRE( sqlite3_exec( raw,
                               "CREATE TABLE ds_meta(key TEXT PRIMARY KEY, value TEXT NOT NULL);"
                               "INSERT INTO ds_meta(key,value) VALUES('schema_version','9999');",
                               nullptr, nullptr, &error ) == SQLITE_OK );
        sqlite3_close( raw );
    }

    DatasetStore store;
    QString error;
    REQUIRE( store.open( dbPath, &error ) );
    INFO( error.toStdString() );
    REQUIRE( store.isReadOnly() );

    // The gate must run BEFORE the DDL: opening must not add THIS binary's
    // objects to the newer store (pre-fix, the full CREATE TABLE IF NOT
    // EXISTS batch executed first and mutated the read-only-by-contract
    // file).
    {
        sqlite3 *raw = nullptr;
        REQUIRE( sqlite3_open_v2( dbPath.toUtf8().constData(), &raw, SQLITE_OPEN_READONLY,
                                  nullptr ) == SQLITE_OK );
        sqlite3_stmt *stmt = nullptr;
        REQUIRE( sqlite3_prepare_v2( raw, "SELECT COUNT(*) FROM sqlite_master"
                                          " WHERE type='table' AND name='datasets'",
                                     -1, &stmt, nullptr ) == SQLITE_OK );
        REQUIRE( sqlite3_step( stmt ) == SQLITE_ROW );
        CHECK( sqlite3_column_int( stmt, 0 ) == 0 );
        sqlite3_finalize( stmt );
        sqlite3_close( raw );
    }
}

TEST_CASE( "leakage reports are append-only and keyed by manifest", "[dataset][store][leakage]" )
{
    SeededStore seeded;

    LeakageAuditConfig config;
    config.checks = QStringList{ QStringLiteral( "exact_duplicate" ) };
    const auto manifest = seeded.store.splitManifestById( seeded.manifestId );
    REQUIRE( manifest.has_value() );

    // Assemble minimal audit samples (identity + role/fold from the manifest).
    QVector<AuditSample> samples;
    QHash<QString, QPair<SplitRole, int>> placement;
    for ( const auto &assignment : manifest->assignments() )
        placement[assignment.sampleId] = qMakePair( assignment.role, assignment.fold );
    const auto page = seeded.store.samplesPage(
        DatasetVersionId::fromString( manifest->datasetVersionId() ).value(), 0, 500 );
    REQUIRE( page.has_value() );
    for ( const auto &sample : page.value().second )
    {
        AuditSample item;
        item.input.sampleId = sample.sampleId();
        item.input.groupId = sample.groupId();
        const auto it = placement.constFind( sample.sampleId() );
        if ( it != placement.constEnd() )
        {
            item.role = it->first;
            item.fold = it->second;
        }
        item.contentDigest = sample.provenance().value( QStringLiteral( "content_digest" ) ).toString();
        samples.append( item );
    }
    const auto report = LeakageAuditor::audit( manifest->datasetVersionId(),
                                               seeded.manifestId, samples, config );
    REQUIRE( report.has_value() );
    CHECK( !report->isClean() ); // digest-%1 mod 5 duplicates planted
    CHECK( report->auditedChecks().contains( QStringLiteral( "exact_duplicate" ) ) );

    REQUIRE( seeded.store.saveLeakageReport( report.value() ).has_value() );
    // Identical content re-save is idempotent (append-only by digest).
    REQUIRE( seeded.store.saveLeakageReport( report.value() ).has_value() );

    const auto latest = seeded.store.latestLeakageReport( seeded.manifestId );
    REQUIRE( latest.has_value() );
    CHECK( latest->summary() == report->summary() );
    CHECK( latest->sampleCount() == report->sampleCount() ); // round-trip gap
    CHECK( latest->digestUnknownCount() == report->digestUnknownCount() );

    // Reports of a version list under the manifest.
    const auto reports = seeded.store.leakageReportsForSplit( seeded.manifestId );
    CHECK( reports.size() == 1 );

    // Different audit content is a NEW row, not a replacement: run a broader
    // real audit over the same evidence, save it, and keep both reports in
    // insertion order with latest-wins pointing at the second one.
    LeakageAuditConfig broaderConfig = config;
    broaderConfig.checks = QStringList{ QStringLiteral( "exact_duplicate" ),
                                        QStringLiteral( "same_temporal_group_crossing" ) };
    const auto broaderReport = LeakageAuditor::audit( manifest->datasetVersionId(),
                                                      seeded.manifestId, samples, broaderConfig );
    REQUIRE( broaderReport.has_value() );
    REQUIRE( broaderReport->auditedChecks().contains(
        QStringLiteral( "same_temporal_group_crossing" ) ) );
    REQUIRE( broaderReport->auditedChecks() != report->auditedChecks() );
    REQUIRE( seeded.store.saveLeakageReport( broaderReport.value() ).has_value() );

    const auto history = seeded.store.leakageReportsForSplit( seeded.manifestId );
    REQUIRE( history.size() == 2 );
    CHECK( history.at( 0 ).summary() == report->summary() );
    CHECK( history.at( 1 ).summary() == broaderReport->summary() );
    const auto latestBroader = seeded.store.latestLeakageReport( seeded.manifestId );
    REQUIRE( latestBroader.has_value() );
    CHECK( latestBroader->summary() == broaderReport->summary() );

    // A report cannot attach to a manifest that is not stored.
    LeakageReport orphan;
    orphan.setSplitManifestId( QStringLiteral( "missing-manifest" ) );
    const auto rejected = seeded.store.saveLeakageReport( orphan );
    REQUIRE( !rejected.has_value() );
    REQUIRE( rejected.diagnostics().first().code == QStringLiteral( "dataset.split_not_found" ) );
}

TEST_CASE( "dataset: tools expose bounded, truthful projections",
           "[agent][mcp][data_platform]" )
{
    using sicnu::agent::handleDataPlatformTool;
    using sicnu::agent::isDataPlatformTool;
    SeededStore seeded;
    const QString versionId = seeded.versionId;

    CHECK( isDataPlatformTool( QStringLiteral( "dataset:list" ) ) );
    CHECK( isDataPlatformTool( QStringLiteral( "reproducibility:export" ) ) );
    CHECK( !isDataPlatformTool( QStringLiteral( "data:list_layers" ) ) );

    // dataset:list — bounded page with total + next_cursor.
    QVariantMap listArgs = baseArgs( seeded.fixture.datasetDb );
    listArgs.insert( QStringLiteral( "limit" ), 2 );
    auto listed = handleDataPlatformTool( QStringLiteral( "dataset:list" ), listArgs );
    CHECK( listed.value( QStringLiteral( "total" ) ).toLongLong() == 1 );
    CHECK( listed.value( QStringLiteral( "next_cursor" ) ).toLongLong() == -1 );

    // Over-large limit clamps; cursor past the end is an empty page.
    listArgs.insert( QStringLiteral( "limit" ), 99999 );
    listArgs.insert( QStringLiteral( "cursor" ), 5 );
    listed = handleDataPlatformTool( QStringLiteral( "dataset:list" ), listArgs );
    CHECK( listed.value( QStringLiteral( "datasets" ) ).toList().isEmpty() );

    // dataset:inspect on a version carries manifest + counts + splits.
    QVariantMap inspectArgs = baseArgs( seeded.fixture.datasetDb );
    inspectArgs.insert( QStringLiteral( "version" ), versionId );
    auto inspected = handleDataPlatformTool( QStringLiteral( "dataset:inspect" ), inspectArgs );
    CHECK( inspected.value( QStringLiteral( "sample_count" ) ).toLongLong() == 20 );
    CHECK( inspected.value( QStringLiteral( "split_manifests" ) ).toList().size() == 1 );

    // Unknown version is a typed error, not a crash.
    inspectArgs[QStringLiteral( "version" )] = QStringLiteral( "not-a-uuid" );
    REQUIRE_THROWS_AS( handleDataPlatformTool( QStringLiteral( "dataset:inspect" ), inspectArgs ),
                       std::runtime_error );

    // dataset:stats — kind/group buckets, bounded output.
    QVariantMap statsArgs = baseArgs( seeded.fixture.datasetDb );
    statsArgs.insert( QStringLiteral( "version" ), versionId );
    auto stats = handleDataPlatformTool( QStringLiteral( "dataset:stats" ), statsArgs );
    CHECK( stats.value( QStringLiteral( "sample_count" ) ).toLongLong() == 20 );
    CHECK( stats.value( QStringLiteral( "by_group" ) ).toMap().size() == 2 );

    // dataset:validate is read-only: the committed version's stored manifest
    // parses, so valid=true (and no state change is needed to answer).
    auto validated = handleDataPlatformTool( QStringLiteral( "dataset:validate" ), statsArgs );
    CHECK( validated.value( QStringLiteral( "valid" ) ).toBool() );
    CHECK( validated.value( QStringLiteral( "status" ) ).toString()
           == QStringLiteral( "committed" ) );

    // dataset:split_inspect summary carries role/fold distribution.
    QVariantMap splitArgs = baseArgs( seeded.fixture.datasetDb );
    splitArgs.insert( QStringLiteral( "split_manifest_id" ), seeded.manifestId );
    splitArgs.insert( QStringLiteral( "limit" ), 5 );
    auto split = handleDataPlatformTool( QStringLiteral( "dataset:split_inspect" ), splitArgs );
    CHECK( split.value( QStringLiteral( "fold_counts" ) ).toMap().size() == 4 );
    CHECK( split.value( QStringLiteral( "assignments" ) ).toList().size() == 5 );
    CHECK( split.value( QStringLiteral( "assignment_total" ) ).toLongLong() == 20 );
    CHECK( split.value( QStringLiteral( "next_cursor" ) ).toLongLong() == 5 );

    // dataset:leakage_audit run mode persists a report; stored mode reads it.
    QVariantMap auditArgs = baseArgs( seeded.fixture.datasetDb );
    auditArgs.insert( QStringLiteral( "split_manifest_id" ), seeded.manifestId );
    auditArgs.insert( QStringLiteral( "mode" ), QStringLiteral( "run" ) );
    auto audit = handleDataPlatformTool( QStringLiteral( "dataset:leakage_audit" ), auditArgs );
    CHECK( audit.value( QStringLiteral( "persisted" ) ).toBool() );
    const auto reportJson = audit.value( QStringLiteral( "report" ) ).toMap();
    CHECK( !reportJson.value( QStringLiteral( "findings" ) ).toList().isEmpty() );

    // Small scans are never marked capped (honesty floor for the large case).
    CHECK( !audit.value( QStringLiteral( "scan_capped" ) ).toBool() );
    CHECK( audit.value( QStringLiteral( "scanned_samples" ) ).toLongLong() == 20 );

    // Negative thresholds are vacuous audits, not strict ones — refused typed.
    QVariantMap negativeArgs = baseArgs( seeded.fixture.datasetDb );
    negativeArgs.insert( QStringLiteral( "split_manifest_id" ), seeded.manifestId );
    negativeArgs.insert( QStringLiteral( "mode" ), QStringLiteral( "run" ) );
    negativeArgs.insert( QStringLiteral( "distance_threshold" ), -1.0 );
    REQUIRE_THROWS_AS( handleDataPlatformTool( QStringLiteral( "dataset:leakage_audit" ), negativeArgs ),
                       std::runtime_error );

    auditArgs.insert( QStringLiteral( "mode" ), QStringLiteral( "stored" ) );
    auto stored = handleDataPlatformTool( QStringLiteral( "dataset:leakage_audit" ), auditArgs );
    CHECK( stored.contains( QStringLiteral( "report" ) ) );

    // dataset:diff across the single version errors truthfully (same dataset
    // required, both versions must exist).
    QVariantMap diffArgs = baseArgs( seeded.fixture.datasetDb );
    diffArgs.insert( QStringLiteral( "from" ), versionId );
    diffArgs.insert( QStringLiteral( "to" ), QStringLiteral( "00000000-0000-4000-8000-000000000000" ) );
    REQUIRE_THROWS_AS( handleDataPlatformTool( QStringLiteral( "dataset:diff" ), diffArgs ),
                       std::runtime_error );

    // Cross-dataset versions are rejected before any entry-level comparison.
    // The production surface currently flattens the typed diagnostic into its
    // human message, so pin the observable mismatch text here.
    const auto otherDatasetId = DatasetId::generate();
    REQUIRE( seeded.store.createDataset( otherDatasetId, QStringLiteral( "other" ) ).has_value() );
    DatasetManifest otherManifest;
    const auto otherVersionId = DatasetVersionId::generate();
    otherManifest.setDatasetId( otherDatasetId.toString() );
    otherManifest.setVersionId( otherVersionId.toString() );
    otherManifest.setName( QStringLiteral( "other" ) );
    otherManifest.setCreatedAtUtc( QDateTime::fromString(
        QStringLiteral( "2026-09-09T00:00:00.000Z" ), Qt::ISODateWithMs ) );
    const auto otherDraft = seeded.store.createDraftVersion( otherManifest );
    REQUIRE( otherDraft.has_value() );
    REQUIRE( seeded.store.stageVersion( otherVersionId ).has_value() );
    REQUIRE( seeded.store.commitVersion( otherVersionId ).has_value() );

    diffArgs.insert( QStringLiteral( "to" ), otherVersionId.toString() );
    try
    {
        (void)handleDataPlatformTool( QStringLiteral( "dataset:diff" ), diffArgs );
        FAIL( "cross-dataset dataset:diff unexpectedly succeeded" );
    }
    catch ( const std::runtime_error &error )
    {
        CHECK( std::string( error.what() ).find( "cannot diff manifests" ) != std::string::npos );
    }
}

TEST_CASE( "experiment: tools inspect and compare runs", "[agent][mcp][data_platform]" )
{
    using sicnu::agent::handleDataPlatformTool;
    SeededStore seeded;

    sicnu::experiment::ExperimentStore experimentStore;
    REQUIRE( experimentStore.open( seeded.fixture.experimentDb ) );

    sicnu::experiment::Experiment experiment;
    experiment.setExperimentId( QStringLiteral( "11111111-2222-4333-8444-555555555555" ) );
    experiment.setName( QStringLiteral( "fold study" ) );
    experiment.setCreatedAtUtc( QDateTime::fromString(
        QStringLiteral( "2026-09-09T00:00:00.000Z" ), Qt::ISODateWithMs ) );
    REQUIRE( experimentStore.upsertExperiment( experiment ).has_value() );

    sicnu::experiment::ExperimentRun run;
    run.setRunId( QStringLiteral( "aaaaaaaa-bbbb-4333-8444-555555555555" ) );
    run.setExperimentId( experiment.experimentId() );
    run.setStatus( RunStatus::Created );
    run.setAlgorithmId( QStringLiteral( "rs:spectral_index" ) );
    run.setAlgorithmVersion( QStringLiteral( "1.0" ) );
    run.setDatasetVersionId( seeded.versionId );
    run.setSplitManifestId( seeded.manifestId );
    run.setSeed( 7 );
    run.setCreatedAtUtc( QDateTime::currentDateTimeUtc() );
    REQUIRE( experimentStore.upsertRun( run ).has_value() );
    CHECK( experimentStore.runById( run.runId() ).has_value() ); // writer sees it

    QVariantMap listArgs = variantArgs( seeded.fixture.experimentDb );
    auto listed = handleDataPlatformTool( QStringLiteral( "experiment:list" ), listArgs );
    CHECK( listed.value( QStringLiteral( "experiments" ) ).toList().size() == 1 );

    QVariantMap inspectArgs = variantArgs( seeded.fixture.experimentDb );
    inspectArgs.insert( QStringLiteral( "run" ), run.runId() );
    auto inspected = handleDataPlatformTool( QStringLiteral( "experiment:inspect" ), inspectArgs );
    CHECK( inspected.value( QStringLiteral( "run_id" ) ).toString() == run.runId() );
    CHECK( inspected.contains( QStringLiteral( "execution_fingerprint" ) ) );

    // experiment:compare of a run with itself is Comparable with empty diffs.
    QVariantMap compareArgs = variantArgs( seeded.fixture.experimentDb );
    compareArgs.insert( QStringLiteral( "a" ), run.runId() );
    compareArgs.insert( QStringLiteral( "b" ), run.runId() );
    auto compared = handleDataPlatformTool( QStringLiteral( "experiment:compare" ), compareArgs );
    CHECK( compared.value( QStringLiteral( "verdict" ) ).toString() ==
           QStringLiteral( "comparable" ) );
    // Goal 8.0 §F: experiment identity + tags ride the comparison so
    // baseline/treatment grouping is visible.
    const QVariantMap experimentContext =
        compared.value( QStringLiteral( "experiment_context" ) ).toMap();
    CHECK( experimentContext.value( QStringLiteral( "a" ) ).toMap()
               .value( QStringLiteral( "experiment_id" ) )
               .toString() == run.experimentId() );
    CHECK( experimentContext.contains( QStringLiteral( "b" ) ) );
}

TEST_CASE( "reproducibility:inspect degrades honestly", "[agent][mcp][data_platform][repro]" )
{
    using sicnu::agent::handleDataPlatformTool;
    SeededStore seeded;

    sicnu::experiment::ExperimentStore experimentStore;
    REQUIRE( experimentStore.open( seeded.fixture.experimentDb ) );
    sicnu::experiment::Experiment experiment;
    experiment.setExperimentId( QStringLiteral( "11111111-2222-4333-8444-555555555555" ) );
    experiment.setName( QStringLiteral( "repro" ) );
    experiment.setCreatedAtUtc( QDateTime::currentDateTimeUtc() );
    REQUIRE( experimentStore.upsertExperiment( experiment ).has_value() );
    const QString reproExperimentId = experiment.experimentId();

    sicnu::experiment::ExperimentRun run;
    run.setRunId( QStringLiteral( "cccccccc-dddd-4333-8444-555555555555" ) );
    run.setExperimentId( reproExperimentId );
    run.setAlgorithmId( QStringLiteral( "rs:spectral_index" ) );
    run.setDatasetVersionId( seeded.versionId );
    run.setSplitManifestId( seeded.manifestId );
    run.setCreatedAtUtc( QDateTime::currentDateTimeUtc() );

    // Everything pinned and present, model/algorithm unknown → best_effort.
    REQUIRE( experimentStore.upsertRun( run ).has_value() );
    QVariantMap args = baseArgs( seeded.fixture.datasetDb );
    args.insert( QStringLiteral( "experiment_db" ), seeded.fixture.experimentDb );
    args.insert( QStringLiteral( "run" ), run.runId() );
    auto ready = handleDataPlatformTool( QStringLiteral( "reproducibility:inspect" ), args );
    CHECK( ready.value( QStringLiteral( "level" ) ).toString() == QStringLiteral( "best_effort" ) );

    // Unpinned dataset/split → impossible with missing diagnostics.
    sicnu::experiment::ExperimentRun bare;
    bare.setRunId( QStringLiteral( "dddddddd-eeee-4333-8444-555555555555" ) );
    bare.setExperimentId( reproExperimentId );
    bare.setCreatedAtUtc( QDateTime::currentDateTimeUtc() );
    REQUIRE( experimentStore.upsertRun( bare ).has_value() );
    args[QStringLiteral( "run" )] = bare.runId();
    auto notReady = handleDataPlatformTool( QStringLiteral( "reproducibility:inspect" ), args );
    CHECK( notReady.value( QStringLiteral( "level" ) ).toString() == QStringLiteral( "impossible" ) );

    // A pinned-but-absent version is missing, never faked as ok.
    sicnu::experiment::ExperimentRun ghost;
    ghost.setRunId( QStringLiteral( "eeeeeeee-ffff-4333-8444-555555555555" ) );
    ghost.setExperimentId( reproExperimentId );
    ghost.setDatasetVersionId( QStringLiteral( "99999999-8888-4777-8666-555555555555" ) );
    ghost.setCreatedAtUtc( QDateTime::currentDateTimeUtc() );
    REQUIRE( experimentStore.upsertRun( ghost ).has_value() );
    args[QStringLiteral( "run" )] = ghost.runId();
    auto missing = handleDataPlatformTool( QStringLiteral( "reproducibility:inspect" ), args );
    CHECK( missing.value( QStringLiteral( "level" ) ).toString() == QStringLiteral( "impossible" ) );
    bool sawMissing = false;
    for ( const auto &check : missing.value( QStringLiteral( "checks" ) ).toList() )
        if ( check.toMap().value( QStringLiteral( "status" ) ).toString() == QStringLiteral( "missing" ) )
            sawMissing = true;
    CHECK( sawMissing );
}

// --- workspace containment (hardening agent-mcp-tool-surface) ----------------

namespace
{

/// Saves/restores SICNU_MCP_WORKSPACE and the CWD around a containment test:
/// the process-wide settings must survive REQUIRE failures for the other
/// cases in this binary.
struct ContainmentGuard
{
    QByteArray oldWorkspace = qgetenv( QStringLiteral( "SICNU_MCP_WORKSPACE" ).toUtf8() );
    QString oldCwd = QDir::currentPath();

    ~ContainmentGuard()
    {
        if ( oldWorkspace.isEmpty() )
            qunsetenv( QStringLiteral( "SICNU_MCP_WORKSPACE" ).toUtf8() );
        else
            qputenv( QStringLiteral( "SICNU_MCP_WORKSPACE" ).toUtf8(), oldWorkspace );
        QDir::setCurrent( oldCwd );
    }
};

} // namespace

TEST_CASE(
    "dataset: tools anchor relative store paths to SICNU_MCP_WORKSPACE",
    "[agent][mcp][data_platform][containment]" )
{
    // Regression (relative-path containment mismatch): the MCP gate validated
    // <workspace>/<relative> while the store opener opened the RAW argument —
    // CWD-relative. With CWD != workspace the SQLite file was created OUTSIDE
    // the sandbox despite the gate approving it (fail-open). After the fix the
    // opened path IS the validated path.
    using sicnu::agent::handleDataPlatformTool;

    QTemporaryDir workspace;
    QTemporaryDir outside;
    REQUIRE( workspace.isValid() );
    REQUIRE( outside.isValid() );
    REQUIRE( QDir( workspace.path() ).mkpath( QStringLiteral( "anchored" ) ) );

    ContainmentGuard guard;
    REQUIRE( QDir::setCurrent( outside.path() ) );
    qputenv( QStringLiteral( "SICNU_MCP_WORKSPACE" ).toUtf8(),
             workspace.path().toUtf8() );

    // Relative dataset_db: opens (and creates) inside the workspace.
    QVariantMap args;
    args.insert( QStringLiteral( "dataset_db" ), QStringLiteral( "anchored/dataset.db" ) );
    handleDataPlatformTool( QStringLiteral( "dataset:list" ), args );
    REQUIRE( QDir( workspace.path() ).exists( QStringLiteral( "anchored/dataset.db" ) ) );
    REQUIRE( !QFile::exists( outside.filePath( QStringLiteral( "anchored/dataset.db" ) ) ) );

    // Control: with the sandbox UNSET the relative path is CWD-relative again
    // (documented identity behavior — anchoring is not applied).
    qunsetenv( QStringLiteral( "SICNU_MCP_WORKSPACE" ).toUtf8() );
    QVariantMap control;
    control.insert( QStringLiteral( "dataset_db" ), QStringLiteral( "control.db" ) );
    handleDataPlatformTool( QStringLiteral( "dataset:list" ), control );
    REQUIRE( QFile::exists( outside.filePath( QStringLiteral( "control.db" ) ) ) );
    REQUIRE( !QDir( workspace.path() ).exists( QStringLiteral( "control.db" ) ) );
}

TEST_CASE(
    "reproducibility:inspect reports out-of-workspace artifacts unavailable without probing them",
    "[agent][mcp][data_platform][containment][repro]" )
{
    // Regression (artifact-oracle containment): the artifactAvailable hook
    // stat()-ed paths recorded in DB rows — never part of the argument tree,
    // so the argument-level gate never saw them. A recorded host path outside
    // the sandbox leaked existence and size into the readiness report. The
    // hook now answers "unavailable" for out-of-sandbox paths WITHOUT probing
    // them, and answers truthfully for in-sandbox paths.
    using sicnu::agent::handleDataPlatformTool;

    QTemporaryDir workspace;
    QTemporaryDir host;
    REQUIRE( workspace.isValid() );
    REQUIRE( host.isValid() );

    // A real file OUTSIDE the sandbox and a real file INSIDE it.
    const QString outsideArtifact = host.filePath( QStringLiteral( "outside_artifact.tif" ) );
    const QString insideArtifact = workspace.filePath( QStringLiteral( "inside_artifact.tif" ) );
    REQUIRE( QFile( outsideArtifact ).open( QIODevice::WriteOnly ) );
    REQUIRE( QFile( insideArtifact ).open( QIODevice::WriteOnly ) );

    SeededStore seeded;
    sicnu::experiment::ExperimentStore experimentStore;
    REQUIRE( experimentStore.open( seeded.fixture.experimentDb ) );
    sicnu::experiment::Experiment experiment;
    experiment.setExperimentId( QStringLiteral( "11111111-2222-4333-8444-555555555555" ) );
    experiment.setName( QStringLiteral( "repro-containment" ) );
    experiment.setCreatedAtUtc( QDateTime::currentDateTimeUtc() );
    REQUIRE( experimentStore.upsertExperiment( experiment ).has_value() );

    sicnu::experiment::ExperimentRun run;
    run.setRunId( QStringLiteral( "cccccccc-dddd-4333-8444-555555555555" ) );
    run.setExperimentId( experiment.experimentId() );
    run.setAlgorithmId( QStringLiteral( "rs:spectral_index" ) );
    run.setDatasetVersionId( seeded.versionId );
    run.setSplitManifestId( seeded.manifestId );
    run.setCreatedAtUtc( QDateTime::currentDateTimeUtc() );
    sicnu::experiment::ExperimentRun::Artifact outside;
    outside.path = outsideArtifact;
    outside.role = QStringLiteral( "primary" );
    outside.sizeBytes = QFileInfo( outsideArtifact ).size();
    sicnu::experiment::ExperimentRun::Artifact inside;
    inside.path = insideArtifact;
    inside.role = QStringLiteral( "sidecar" );
    inside.sizeBytes = QFileInfo( insideArtifact ).size();
    run.artifacts().append( outside );
    run.artifacts().append( inside );
    REQUIRE( experimentStore.upsertRun( run ).has_value() );

    const auto artifactStatus = []( const QVariantMap &report, const QString &path ) -> QString {
        for ( const auto &check : report.value( QStringLiteral( "checks" ) ).toList() )
        {
            const QVariantMap entry = check.toMap();
            if ( entry.value( QStringLiteral( "dependency" ) ).toString() ==
                 QStringLiteral( "artifact:%1" ).arg( path ) )
                return entry.value( QStringLiteral( "status" ) ).toString();
        }
        return QStringLiteral( "<absent>" );
    };

    ContainmentGuard guard;
    REQUIRE( QDir::setCurrent( host.path() ) );
    qputenv( QStringLiteral( "SICNU_MCP_WORKSPACE" ).toUtf8(), workspace.path().toUtf8() );

    QVariantMap args = baseArgs( seeded.fixture.datasetDb );
    args.insert( QStringLiteral( "experiment_db" ), seeded.fixture.experimentDb );
    args.insert( QStringLiteral( "run" ), run.runId() );
    const auto report = handleDataPlatformTool( QStringLiteral( "reproducibility:inspect" ), args );
    // Out-of-sandbox artifact: unavailable (never probed, presence not leaked).
    CHECK( artifactStatus( report, outsideArtifact ) == QStringLiteral( "missing" ) );
    // In-sandbox artifact: truthfully available.
    CHECK( artifactStatus( report, insideArtifact ) == QStringLiteral( "ok" ) );

    // Control: no sandbox configured — the existing truth-telling behavior
    // (probe everything recorded) is unchanged.
    qunsetenv( QStringLiteral( "SICNU_MCP_WORKSPACE" ).toUtf8() );
    const auto unconfined = handleDataPlatformTool( QStringLiteral( "reproducibility:inspect" ), args );
    CHECK( artifactStatus( unconfined, outsideArtifact ) == QStringLiteral( "ok" ) );
    CHECK( artifactStatus( unconfined, insideArtifact ) == QStringLiteral( "ok" ) );
}


TEST_CASE(
    "scientific: tools answer from live wired authorities",
    "[agent][mcp][data_platform][science_context]" )
{
    // End-to-end wiring probe: capability facts from the harness knowledge
    // pack (with its live revision), recipes from the scientific recipe
    // registry, passports from scientific_state+GDAL — all through the same
    // tool dispatch MCP uses.
    using sicnu::agent::handleDataPlatformTool;

    // Same guard pattern as test_science_context_live_authorities: the test
    // binary has no SICNU_SOURCE_DIR define, so point the registry's
    // documented env override at the in-repo pack before anything loads.
#ifdef _WIN32
    (void)_putenv_s( "SICNU_SCIENTIFIC_RECIPES_DIR",
                     ( std::string( CMAKE_SOURCE_DIR ) +
                       "/data/agent/scientific_recipes" ).c_str() );
#else
    ::setenv( "SICNU_SCIENTIFIC_RECIPES_DIR",
              ( std::string( CMAKE_SOURCE_DIR ) +
                "/data/agent/scientific_recipes" ).c_str(), 1 );
#endif

    sicnu::recipes::ScientificRecipeRegistry probe;
    REQUIRE( probe.reload() > 0 ); // environment guard: in-repo pack present

    // recipe:search serves the registry-backed projection, never auto-executes.
    QVariantMap search;
    search.insert( QStringLiteral( "text" ), QStringLiteral( "change detection" ) );
    const QJsonDocument searchDoc = QJsonDocument::fromVariant(
        handleDataPlatformTool( QStringLiteral( "recipe:search" ), search ) );
    REQUIRE( searchDoc.isObject() );
    CHECK( searchDoc.object().value( "total" ).toInt() >= 1 );
    CHECK( searchDoc.object()
               .value( "hits" )
               .toArray()
               .first()
               .toObject()
               .value( "recipe_id" )
               .toString()
               .startsWith( QStringLiteral( "lab." ) ) );
    CHECK( searchDoc.object().value( "auto_execute" ).toBool() == false );

    // scientific:context: capabilities and recipes carry live_authority
    // provenance, and the capability section exposes the authority revision.
    QVariantMap ctx;
    ctx.insert( QStringLiteral( "goal" ), QStringLiteral( "compute an ndvi" ) );
    ctx.insert( QStringLiteral( "intent" ), QStringLiteral( "ndvi" ) );
    const QJsonDocument ctxDoc = QJsonDocument::fromVariant(
        handleDataPlatformTool( QStringLiteral( "scientific:context" ), ctx ) );
    REQUIRE( ctxDoc.isObject() );
    CHECK( ctxDoc.object().value( "schema" ).toString() ==
           QStringLiteral( "exp.science_context.v1" ) );
    const QJsonObject sources = ctxDoc.object().value( "sources" ).toObject();
    CHECK( sources.value( QStringLiteral( "capabilities" ) )
               .toObject()
               .value( QStringLiteral( "source" ) )
               .toString() == QStringLiteral( "live_authority" ) );
    CHECK( sources.value( QStringLiteral( "capabilities" ) )
               .toObject()
               .value( QStringLiteral( "revision" ) )
               .toVariant()
               .toULongLong() >= 1 );
    CHECK( sources.value( QStringLiteral( "recipes" ) )
               .toObject()
               .value( QStringLiteral( "source" ) )
               .toString() == QStringLiteral( "live_authority" ) );

    // A dataset path that GDAL cannot open keeps its typed reason in the
    // bundle problem channel — distinct from asset_not_found.
    QVariantMap missing;
    missing.insert( QStringLiteral( "goal" ), QStringLiteral( "inspect" ) );
    missing.insert( QStringLiteral( "asset_id" ),
                    QStringLiteral( "/definitely/not/here.tif" ) );
    const QJsonDocument missingDoc = QJsonDocument::fromVariant(
        handleDataPlatformTool( QStringLiteral( "scientific:context" ), missing ) );
    REQUIRE( missingDoc.isObject() );
    bool gdalTyped = false;
    for ( const auto &question :
          missingDoc.object().value( "open_questions" ).toArray() )
        gdalTyped = gdalTyped ||
                    question.toString().startsWith(
                        QStringLiteral( "asset_resolve_failed:gdal_open_failed" ) );
    CHECK( gdalTyped );
}

// ---------------------------------------------------------------------------
// #2233: vocabulary tables are immortal — a detached worker thread must be
// able to read them after static destruction begins.
//
// The defect: runStatusVocabulary() and its 15 siblings were function-local
// `static const Vocabulary` objects, destroyed at process exit in reverse
// construction order. ASan caught a heap-use-after-free when the
// ExperimentStudioDock live-study thread read runStatusFromString() after that
// teardown had started (issue #2233, with a 40-line minimal reproduction whose
// ASan signature matches the CI report). The window is nanoseconds, so it only
// reproduces under CI's parallelism — which is why it survived a full
// line-by-line review of this exact code.
//
// The vocabulary accessors live in an anonymous namespace, so this test cannot
// take their address. What it CAN pin, and what would actually catch the
// regression, is the observable contract the fix rests on:
//   * the round-trip is exact for every declared value (an immortal table that
//     was emptied, duplicated, or half-initialised would fail here);
//   * an undeclared token still yields nullopt rather than a fabricated value
//     (the immortal pointer must not alias some other table).
// Tier 2 runs this whole suite under ASan+UBSan, and the reproduction in the
// issue shows exactly what a regression looks like there.
// ---------------------------------------------------------------------------

TEST_CASE( "dataset vocabulary round-trips are exact and closed",
           "[dataset][vocabulary][2233]" )
{
    using sicnu::dataset::RunStatus;

    // Every declared status round-trips. Written out explicitly rather than
    // looped so a new enum value without a table entry fails to compile-ish
    // (it would fail this list) instead of silently passing.
    const struct { RunStatus status; const char *text; } kStatuses[] = {
        { RunStatus::Created, "created" },
        { RunStatus::Running, "running" },
        { RunStatus::Interrupted, "interrupted" },
        { RunStatus::Cancelling, "cancelling" },
        { RunStatus::Cancelled, "cancelled" },
        { RunStatus::Failed, "failed" },
        { RunStatus::Completed, "completed" },
    };
    for ( const auto &entry : kStatuses )
    {
        CHECK( sicnu::dataset::runStatusToString( entry.status )
               == QString::fromUtf8( entry.text ) );
        const auto parsed = sicnu::dataset::runStatusFromString(
            QString::fromUtf8( entry.text ) );
        REQUIRE( parsed.has_value() );
        CHECK( *parsed == entry.status );
    }

    // Closed: an undeclared token yields nullopt, never a fabricated status
    // and never a throw (fromString is on the worker-thread path).
    CHECK_FALSE( sicnu::dataset::runStatusFromString( QStringLiteral( "not-a-status" ) )
                     .has_value() );
    CHECK_FALSE( sicnu::dataset::runStatusFromString( QString() ).has_value() );

    // The version-status table is a separate immortal table; pin it too so a
    // copy-paste of the fix that aliased two tables would be caught.
    CHECK( sicnu::dataset::datasetVersionStatusToString(
               sicnu::dataset::DatasetVersionStatus::Draft )
           == QStringLiteral( "draft" ) );
    const auto parsedVersion = sicnu::dataset::datasetVersionStatusFromString(
        QStringLiteral( "deprecated" ) );
    REQUIRE( parsedVersion.has_value() );
    CHECK( *parsedVersion == sicnu::dataset::DatasetVersionStatus::Deprecated );
    CHECK_FALSE( sicnu::dataset::datasetVersionStatusFromString(
                     QStringLiteral( "draft-v2" ) )
                     .has_value() );
}

TEST_CASE( "dataset:stats counts across the keyset page boundary",
           "[agent][mcp][data_platform]" )
{
    // R1-agent-P2-08 (#1931): the stats scan moved from OFFSET paging (O(n²)
    // on a large version) to the keyset cursor. A version larger than one page
    // must still count every sample and every group exactly once.
    using sicnu::agent::handleDataPlatformTool;
    const int sampleCount = DatasetStore::kMaxPageSize + 3;
    SeededStore seeded( sampleCount );
    QVariantMap args = baseArgs( seeded.fixture.datasetDb );
    args.insert( QStringLiteral( "version" ), seeded.versionId );
    const auto stats = handleDataPlatformTool( QStringLiteral( "dataset:stats" ), args );
    CHECK( stats.value( QStringLiteral( "sample_count" ) ).toLongLong() == sampleCount );
    CHECK( stats.value( QStringLiteral( "by_group" ) ).toMap().size() == 2 );
    const QVariantMap groups = stats.value( QStringLiteral( "by_group" ) ).toMap();
    // Two alternating groups: the odd count makes group-a one larger.
    CHECK( groups.value( QStringLiteral( "group-a" ) ).toLongLong()
           == ( sampleCount + 1 ) / 2 );
    CHECK( groups.value( QStringLiteral( "group-b" ) ).toLongLong() == sampleCount / 2 );
}

TEST_CASE( "leakage audit scan caps at the row ceiling and says so (AG-02-F03)",
           "[dataset][platform][leakage]" )
{
    using sicnu::agent::handleDataPlatformTool;
    SeededStore seeded( 10001, false, false, false, false );
    QVariantMap auditArgs = baseArgs( seeded.fixture.datasetDb );
    auditArgs.insert( QStringLiteral( "split_manifest_id" ), seeded.manifestId );
    auditArgs.insert( QStringLiteral( "mode" ), QStringLiteral( "run" ) );
    const auto audit = handleDataPlatformTool( QStringLiteral( "dataset:leakage_audit" ), auditArgs );
    // 10001 samples exceed the 10000-row ceiling: the audit must grade the
    // truncation and SAY it, never pass silently as a whole-version scan.
    CHECK( audit.value( QStringLiteral( "scan_capped" ) ).toBool() );
    CHECK( audit.value( QStringLiteral( "scanned_samples" ) ).toLongLong() == 10000 );
}
