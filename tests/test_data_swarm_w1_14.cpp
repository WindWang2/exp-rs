// tests/test_data_swarm_w1_14.cpp
//
// Regression corpus for code-review cluster W1-14 (module: data).
// One TEST_CASE per fixed finding; each case fails on the pre-fix code.
// Fixture-heavy findings (RelinkService, VirtualRasterPreflight) are pinned
// in their existing suites (test_workspace_services.cpp,
// test_virtual_raster_preflight.cpp) because those already own the
// DataManager/WorkspaceService fixtures this cluster would otherwise copy.

#include <catch2/catch_test_macros.hpp>

#include "data/artifact_object_pool.h"
#include "data/execution_fingerprint.h"
#include "data/governance/governance_store.h"
#include "data/governance/governance_types.h"
#include "data/governance/workspace_validator.h"

#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>

using namespace sicnu::data;
using namespace sicnu::workspace;

TEST_CASE( "ArtifactObjectPool: re-claim keeps the live shared object when trash is reaped "
           "[F-S-data-01-01]",
           "[data][cache][w1-14]" )
{
    QTemporaryDir root;
    QTemporaryDir sources;
    REQUIRE( root.isValid() );
    REQUIRE( sources.isValid() );

    ArtifactObjectPool pool;
    REQUIRE( pool.enable( root.path() ) );

    const QString source = sources.filePath( QStringLiteral( "artifact.bin" ) );
    {
        QFile file( source );
        REQUIRE( file.open( QIODevice::WriteOnly ) );
        file.write( "byte-identical-payload" );
    }

    // Two claims of the SAME fingerprint over the same original path (a
    // recomputation that produced identical bytes). Both map to one
    // content-addressed object.
    const auto firstObject = pool.put( source, /*declared=*/true );
    const auto secondObject = pool.put( source, /*declared=*/true );
    REQUIRE( firstObject.has_value() );
    REQUIRE( secondObject.has_value() );
    REQUIRE( firstObject->poolPath == secondObject->poolPath );

    PoolExecution firstClaim;
    firstClaim.declaredOriginal = source;
    firstClaim.objects = { *firstObject };
    firstClaim.payloadJson = QByteArrayLiteral( "{}" );

    PoolExecution secondClaim;
    secondClaim.declaredOriginal = source;
    secondClaim.objects = { *secondObject };
    secondClaim.payloadJson = QByteArrayLiteral( "{}" );

    REQUIRE( pool.recordExecution( QStringLiteral( "fp-shared" ), firstClaim ) );
    // Re-claiming the same fingerprint trashes the first claim and registers
    // a new logical artifact. Pre-fix both claims shared one artifact_id, so
    // eviction deleted the object the live claim still needed.
    REQUIRE( pool.recordExecution( QStringLiteral( "fp-shared" ), secondClaim ) );

    pool.setEvictionGraceMs( -1000 ); // make the trash claim immediately reaped
    (void) pool.evictToBytes( 0 );

    CHECK( QFileInfo( firstObject->poolPath ).isFile() );
    const auto served = pool.lookupExecution( QStringLiteral( "fp-shared" ) );
    REQUIRE( served.has_value() );
    REQUIRE( served->objects.size() == 1 );
    CHECK( served->objects.first().poolPath == firstObject->poolPath );
}

TEST_CASE( "Execution cache: invalidate/clear purge the persistent tier [F-S-data-03-01]",
           "[data][cache][w1-14]" )
{
    // This binary must enable the pool BEFORE the singleton's first tier
    // access: ensurePersistentTierLocked() latches the environment once.
    QTemporaryDir poolDir;
    REQUIRE( poolDir.isValid() );
    // TE-05-F08: restore both env vars on every exit so later cases in this
    // binary never see a deleted QTemporaryDir path or a forced cache flag.
    struct EnvRestoreGuard
    {
        QByteArray prevFlag = qgetenv( "SICNU_ARTIFACT_CACHE" );
        QByteArray prevDir = qgetenv( "SICNU_ARTIFACT_CACHE_DIR" );
        const bool hadFlag = !prevFlag.isNull();
        const bool hadDir = !prevDir.isNull();
        ~EnvRestoreGuard()
        {
            if ( hadFlag ) qputenv( "SICNU_ARTIFACT_CACHE", prevFlag ); else qunsetenv( "SICNU_ARTIFACT_CACHE" );
            if ( hadDir ) qputenv( "SICNU_ARTIFACT_CACHE_DIR", prevDir ); else qunsetenv( "SICNU_ARTIFACT_CACHE_DIR" );
        }
    } envGuard;
    qputenv( "SICNU_ARTIFACT_CACHE", "1" );
    qputenv( "SICNU_ARTIFACT_CACHE_DIR", poolDir.path().toUtf8() );

    auto &cache = ExecutionResultCache::instance();
    cache.clear(); // in-memory + (now) persistent tier
    cache.setEnabled( true );

    QTemporaryDir outDir;
    REQUIRE( outDir.isValid() );
    const QString out = outDir.filePath( QStringLiteral( "artifact.bin" ) );
    {
        QFile file( out );
        REQUIRE( file.open( QIODevice::WriteOnly ) );
        file.write( "persistent-cache-payload" );
    }

    ExecutionResultCache::CachedExecution execution;
    execution.declaredOutputPath = out;
    execution.producedArtifacts = { out };
    execution.artifactSizes.insert( out, QFileInfo( out ).size() );
    execution.artifactMsecs.insert( out, QFileInfo( out ).lastModified().toMSecsSinceEpoch() );
    execution.resultPayload = QJsonDocument( QJsonObject{ { QLatin1String( "output" ), out } } );

    const ExecutionFingerprint fp{ QByteArray( 32, '\x2a' ) };
    cache.storeExecution( fp, execution );
    REQUIRE( cache.lookupExecution( fp ).has_value() );

    // Pre-fix this only dropped the in-memory entry; the next lookup
    // resurrected the execution from the content-addressed pool.
    cache.invalidate( fp );
    CHECK_FALSE( cache.lookupExecution( fp ).has_value() );

    cache.storeExecution( fp, execution );
    REQUIRE( cache.lookupExecution( fp ).has_value() );
    cache.clear();
    CHECK_FALSE( cache.lookupExecution( fp ).has_value() );
}

TEST_CASE( "GovernanceStore: result/run/dataset tags are queryable and removable [F-S-data-04-01]",
           "[data][governance][tags][w1-14]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    GovernanceStore store;
    REQUIRE( store.open( dir.filePath( QStringLiteral( "gov.db" ) ) ) );

    ResultRecord result;
    result.id = ResultId::generate();
    result.header.name = QStringLiteral( "tagged-result" );
    result.header.tags = QStringList{ QStringLiteral( "alpha" ) };
    REQUIRE( store.upsertResult( result ).operator bool() );

    RunRecord run;
    run.id = QStringLiteral( "tagged-run" );
    run.header.name = QStringLiteral( "tagged-run" );
    run.header.tags = QStringList{ QStringLiteral( "beta" ) };
    REQUIRE( store.upsertRun( run ).operator bool() );

    DatasetRecord dataset;
    dataset.id = DatasetId::generate();
    dataset.header.name = QStringLiteral( "tagged-dataset" );
    dataset.header.tags = QStringList{ QStringLiteral( "gamma" ) };
    REQUIRE( store.upsertDataset( dataset ).operator bool() );

    WorkspaceQuery query;
    query.set = EntitySet::Results;
    query.tag = QStringLiteral( "alpha" );
    CHECK( store.query( query ).total == 1 );

    query.set = EntitySet::Runs;
    query.tag = QStringLiteral( "beta" );
    CHECK( store.query( query ).total == 1 );

    query.set = EntitySet::Datasets;
    query.tag = QStringLiteral( "gamma" );
    CHECK( store.query( query ).total == 1 );

    // A removed entity must not leave queryable tag rows behind.
    REQUIRE( store.removeResult( result.id.toString() ).operator bool() );
    query.set = EntitySet::Results;
    query.tag = QStringLiteral( "alpha" );
    CHECK( store.query( query ).total == 0 );
}

TEST_CASE( "GovernanceStore: run-less results are orphans unless a producer anchors them [F-S-data-04-02]",
           "[data][governance][orphans][w1-14]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    GovernanceStore store;
    REQUIRE( store.open( dir.filePath( QStringLiteral( "gov.db" ) ) ) );

    ResultRecord dangling;
    dangling.id = ResultId::generate();
    dangling.header.name = QStringLiteral( "dangling-provenance" );
    REQUIRE( store.upsertResult( dangling ).operator bool() );

    ResultRecord anchored;
    anchored.id = ResultId::generate();
    anchored.header.name = QStringLiteral( "operator-anchored" );
    anchored.producer = QJsonObject{
        { QLatin1String( "operatorId" ), QLatin1String( "rs:temporal_smooth" ) }
    };
    REQUIRE( store.upsertResult( anchored ).operator bool() );

    const QVector<ResultRecord> orphans = store.orphanResults();
    REQUIRE( orphans.size() == 1 );
    CHECK( orphans.first().id == dangling.id );
    CHECK( store.entityCounts().orphanResults == 1 );
}

TEST_CASE( "WorkspaceValidator: a truncated report is not ok and says so [F-S-data-05-07]",
           "[data][governance][validator][w1-14]" )
{
    ValidationReport report;
    CHECK( report.ok() );
    report.truncated = true;
    CHECK_FALSE( report.ok() );

    const QJsonObject json = report.toJson();
    CHECK( json.value( QLatin1String( "truncated" ) ).toBool() );
}
