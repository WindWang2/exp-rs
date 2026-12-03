// test_agent_swarm_p2_data_platform.cpp — regression cases for the agent
// module's dataset platform P2 findings (issue #2163, goal-01 R2):
//   F-S-agent-02-01 — loadCatalogRows treats a failed page as end-of-scan,
//                     so dataset:qa presents a partial catalog as complete
//                     evidence with scan_capped=false.
//   F-S-agent-02-02 — comma-separated filter values in dataset:sample_query
//                     never split: QVariant::canConvert<QStringList>() is
//                     true for a plain QString, so the split(',') branch is
//                     dead code and "sensor=S2A,S2B" matches nothing.
//   F-S-agent-02-03 — split_role filter and output are always empty:
//                     loadCatalogRows never fills SampleCatalogRow::splitRole
//                     even when a split manifest is supplied.
//
// Each TEST_CASE pins the oracle that the fix must satisfy; the red phase
// documents the master behavior it contradicts.
#include <catch2/catch_test_macros.hpp>

#include "agent/data_platform_tools.h"
#include "dataset/dataset_manifest.h"
#include "dataset/dataset_store.h"
#include "dataset/dataset_types.h"
#include "dataset/sample.h"
#include "dataset/sample_catalog.h"
#include "dataset/split.h"

#include <sqlite3.h>
#include <QDateTime>
#include <QTemporaryDir>
#include <QVariantMap>

using namespace sicnu::dataset;

namespace
{

struct CatalogFixture
{
    QTemporaryDir dir;
    DatasetStore store;
    QString datasetId;
    QString versionId;
    QString splitId;

    CatalogFixture()
    {
        REQUIRE( dir.isValid() );
        REQUIRE( store.open( dir.filePath( QStringLiteral( "dataset.sqlite" ) ) ) );
        datasetId = DatasetId::generate().toString();
        versionId = DatasetVersionId::generate().toString();
        REQUIRE( store
                     .createDataset( DatasetId::fromString( datasetId ).value(),
                                     QStringLiteral( "swarm p2 data platform fixture" ) )
                     .has_value() );

        DatasetManifest manifest;
        manifest.setDatasetId( datasetId );
        manifest.setVersionId( versionId );
        manifest.setName( QStringLiteral( "swarm p2 data platform fixture" ) );
        manifest.setRole( DatasetRole::Training );
        manifest.setCreatedAtUtc( QDateTime::fromString(
            QStringLiteral( "2026-12-01T00:00:00.000Z" ), Qt::ISODateWithMs ) );
        manifest.schema().crs = QStringLiteral( "EPSG:4326" );
        SourceAssetRef source;
        source.assetId = QStringLiteral( "0a0a0a0a-1111-4222-8333-444444444444" );
        source.revision = 1;
        source.role = QStringLiteral( "image" );
        manifest.sourceAssets().append( source );
        DatasetEntry entry;
        entry.kind = QStringLiteral( "asset" );
        entry.refId = source.assetId;
        entry.role = QStringLiteral( "image" );
        manifest.entries().append( entry );
        REQUIRE( store.createDraftVersion( manifest ).has_value() );

        // Three point samples across two sensors; groupId doubles as the
        // group key so the split engine can assign deterministic roles.
        QVector<SampleRecord> samples;
        QVector<SplitInput> splitInputs;
        for ( int i = 0; i < 3; ++i )
        {
            SampleRecord sample;
            const QString sid = SampleId::generate().toString();
            sample.setSampleId( sid );
            sample.setDatasetVersionId( versionId );
            sample.setKind( SampleKind::Point );
            sample.setGroupId( i < 2 ? QStringLiteral( "grp-a" ) : QStringLiteral( "grp-b" ) );
            PointSample point;
            point.x = i;
            point.y = i;
            sample.payload() = point;
            sample.provenance().insert( QStringLiteral( "sensor" ),
                                        i < 2 ? QStringLiteral( "S2A" ) : QStringLiteral( "S2B" ) );
            sample.provenance().insert( QStringLiteral( "region" ), QStringLiteral( "R" ) );
            sample.provenance().insert( QStringLiteral( "year" ), 2025 );
            sample.provenance().insert( QStringLiteral( "modality" ), QStringLiteral( "optical" ) );
            samples.append( sample );

            SplitInput input;
            input.sampleId = sid;
            input.groupId = sample.groupId();
            splitInputs.append( input );
        }
        REQUIRE( store.addSamples( samples ).has_value() );

        // Group-fair split: grp-a has 2 samples, grp-b has 1 — roles land on
        // whole groups so the manifest assignments are stable.
        SplitConfig config;
        config.method = SplitMethod::Grouped;
        config.trainRatio = 2.0 / 3.0;
        config.validationRatio = 1.0 / 3.0;
        config.testRatio = 0.0;
        config.seed = 7;
        const auto generated = SplitEngine::generate( config, versionId, splitInputs );
        REQUIRE( generated.has_value() );
        REQUIRE( store.saveSplitManifest( generated.value() ).has_value() );
        splitId = generated.value().manifestId();
    }

    QVariantMap queryArgs() const
    {
        QVariantMap args;
        args.insert( QStringLiteral( "dataset_db" ), dir.filePath( QStringLiteral( "dataset.sqlite" ) ) );
        args.insert( QStringLiteral( "version" ), versionId );
        return args;
    }
};

} // namespace

TEST_CASE( "F-S-agent-02-01: dataset:qa refuses a catalog whose scan hit a page failure",
           "[agent][swarm_p2][data_platform]" )
{
    CatalogFixture fx;

    // Corrupt the catalog behind the tool's back: the samples table is gone
    // while the version/dataset tables still answer, so the tool's own
    // connection opens cleanly and the failure only surfaces mid-scan.
    {
        sqlite3 *raw = nullptr;
        REQUIRE( sqlite3_open( fx.dir.filePath( QStringLiteral( "dataset.sqlite" ) )
                                   .toUtf8().constData(),
                               &raw ) == SQLITE_OK );
        char *error = nullptr;
        // Leave a samples TABLE with the wrong shape: the store's open-time
        // migration only creates MISSING tables, so the paging query fails
        // (no such column) while open() itself succeeds — the failure lands
        // exactly mid-scan, which is the branch under test.
        REQUIRE( sqlite3_exec( raw,
                               "DROP TABLE samples;"
                               "CREATE TABLE samples( x INTEGER );",
                               nullptr, nullptr, &error ) == SQLITE_OK );
        sqlite3_free( error );
        sqlite3_close( raw );
    }

    // Master behavior (red): the failed page reads as end-of-scan — the tool
    // returns success with scanned=0, sample_count=0 and scan_capped=false,
    // dressing a broken scan up as a complete, healthy (empty) catalog.
    // Fixed behavior (green): the failure is a typed error, never a silent
    // empty-evidence success.
    QVariantMap args = fx.queryArgs();
    bool threw = false;
    QVariantMap result;
    try
    {
        result = sicnu::agent::handleDataPlatformTool(
            QStringLiteral( "dataset:qa" ), args );
    }
    catch ( const std::runtime_error & )
    {
        threw = true;
    }
    WARN( "result scanned=" << result.value( QStringLiteral( "scanned" ) ).toLongLong()
          << " sample_count=" << result.value( QStringLiteral( "sample_count" ) ).toLongLong()
          << " scan_capped=" << result.value( QStringLiteral( "scan_capped" ) ).toBool()
          << " threw=" << threw );
    REQUIRE( threw );
}

TEST_CASE( "F-S-agent-02-02: comma-separated sensor filter matches every listed sensor",
           "[agent][swarm_p2][data_platform]" )
{
    CatalogFixture fx;

    QVariantMap args = fx.queryArgs();
    args.insert( QStringLiteral( "sensor" ), QStringLiteral( "S2A,S2B" ) );
    const QVariantMap result = sicnu::agent::handleDataPlatformTool(
        QStringLiteral( "dataset:sample_query" ), args );

    // Master behavior (red): the whole "S2A,S2B" string becomes ONE filter
    // value, which no row matches — matched=0 for a query that names every
    // sensor in the catalog. Fixed behavior: both sensors match.
    const qint64 matched = result.value( QStringLiteral( "matched" ) ).toLongLong();
    WARN( "matched=" << matched );
    CHECK( matched == 3 );

    QVariantMap both = fx.queryArgs();
    both.insert( QStringLiteral( "sensor" ), QStringLiteral( "S2A" ) );
    const QVariantMap single = sicnu::agent::handleDataPlatformTool(
        QStringLiteral( "dataset:sample_query" ), both );
    CHECK( single.value( QStringLiteral( "matched" ) ).toLongLong() == 2 );
}

TEST_CASE( "F-S-agent-02-03: split_role filter and output reflect the split manifest",
           "[agent][swarm_p2][data_platform]" )
{
    CatalogFixture fx;

    QVariantMap args = fx.queryArgs();
    args.insert( QStringLiteral( "split_manifest_id" ), fx.splitId );
    args.insert( QStringLiteral( "split_role" ), QStringLiteral( "train" ) );
    const QVariantMap result = sicnu::agent::handleDataPlatformTool(
        QStringLiteral( "dataset:sample_query" ), args );

    // Master behavior (red): loadCatalogRows never fills splitRole, so a
    // filter the schema advertises matches nothing and the per-item split_role
    // field is always empty. Fixed behavior: rows carry their manifest role;
    // the train filter returns exactly the train-assigned samples, and an
    // unfiltered query exposes the role on each item.
    const qint64 matched = result.value( QStringLiteral( "matched" ) ).toLongLong();
    WARN( "train matched=" << matched );
    CHECK( matched > 0 );
    CHECK( matched < 3 );

    QVariantMap unfiltered = fx.queryArgs();
    unfiltered.insert( QStringLiteral( "split_manifest_id" ), fx.splitId );
    const QVariantMap all = sicnu::agent::handleDataPlatformTool(
        QStringLiteral( "dataset:sample_query" ), unfiltered );
    const QVariantList items = all.value( QStringLiteral( "items" ) ).toList();
    REQUIRE( items.size() == 3 );
    int withRole = 0;
    for ( const QVariant &entry : items )
    {
        const QString role = entry.toMap().value( QStringLiteral( "split_role" ) ).toString();
        if ( !role.isEmpty() )
            ++withRole;
    }
    CHECK( withRole == 3 );
}
