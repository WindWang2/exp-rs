// test_workspace_catalog.cpp — Phase I persistent workspace catalog: schema,
// upsert/alias/tag bookkeeping, paged queries, transactional bulk import, and
// the 100k-record performance contract (indexed lookups and paged listing stay
// O(log n); the full-scan copy cost of the in-memory catalog is what Phase I
// removes).
#include <catch2/catch_test_macros.hpp>

#include "data/workspace_catalog.h"

#include <QTemporaryDir>

#include <sqlite3.h>

#include <algorithm>
#include <chrono>
#include <vector>

using namespace sicnu::data;

namespace
{
CatalogAsset makeAsset( int i )
{
    CatalogAsset a;
    a.assetId = QStringLiteral( "asset-%1" ).arg( i, 6, 10, QLatin1Char( '0' ) );
    a.sourceKey = a.assetId;
    a.canonicalSource = QStringLiteral( "/data/scene_%1.tif" ).arg( i, 6, 10, QLatin1Char( '0' ) );
    a.kind = QStringLiteral( "raster" );
    a.state = QStringLiteral( "Ready" );
    a.persistence = QStringLiteral( "project" );
    a.displayName = QStringLiteral( "Scene %1" ).arg( i );
    a.acquisitionMs = 1700000000000LL + i;
    a.revision = 1;
    a.aliases = QStringList{ QStringLiteral( "/vsicurl/http://x/scene_%1.tif" ).arg( i, 6, 10, QLatin1Char( '0' ) ) };
    a.tags = QStringList{ QStringLiteral( "sentinel-2" ) };
    return a;
}

/// Plants a RAISE(ABORT) guard on the catalog DB (direct DB surgery while the
/// catalog handle is idle) — the only deterministic way to make a step inside
/// an open transaction fail.
void plantTrigger( const QString &dbPath, const QString &sql )
{
    sqlite3 *raw = nullptr;
    REQUIRE( sqlite3_open_v2( dbPath.toUtf8().constData(), &raw, SQLITE_OPEN_READWRITE,
                              nullptr ) == SQLITE_OK );
    char *err = nullptr;
    const int rc = sqlite3_exec( raw, sql.toUtf8().constData(), nullptr, nullptr, &err );
    if ( rc != SQLITE_OK )
        INFO( QString::fromUtf8( err ).toStdString() );
    sqlite3_free( err );
    sqlite3_close( raw );
    REQUIRE( rc == SQLITE_OK );
}

/// Median of a copied sample — the robust estimator for shared-host timing
/// (#1361/#1354 review): one jittered pass must not fail the contract, and a
/// real regression must still fail it.
double medianOf( std::vector<double> samples )
{
    REQUIRE_FALSE( samples.empty() );
    std::sort( samples.begin(), samples.end() );
    return samples[samples.size() / 2];
}
} // namespace

TEST_CASE( "WorkspaceCatalog round-trips assets with aliases and tags",
           "[workspace_catalog]" )
{
    QTemporaryDir dir;
    WorkspaceCatalog catalog;
    QString err;
    REQUIRE( catalog.open( dir.filePath( "catalog.sqlite" ), &err ) );
    REQUIRE( catalog.schemaVersion() == QStringLiteral( "1" ) );

    CatalogAsset asset = makeAsset( 42 );
    REQUIRE( catalog.upsertAsset( asset ) );

    const auto byId = catalog.byId( asset.assetId );
    REQUIRE( byId );
    REQUIRE( byId->displayName == QStringLiteral( "Scene 42" ) );
    // Hydrated aliases include the canonical source plus each alias spelling.
    REQUIRE( byId->aliases.size() == 2 );

    // Indexed alias lookup — both spellings resolve.
    REQUIRE( catalog.byPath( asset.canonicalSource ) );
    REQUIRE( catalog.byPath( asset.aliases.first() ) );
    REQUIRE_FALSE( catalog.byPath( QStringLiteral( "/nope.tif" ) ) );

    // Upsert updates in place; alias replacement drops stale spellings.
    const QString staleAlias = asset.aliases.first();
    asset.state = QStringLiteral( "Missing" );
    asset.aliases.clear();
    REQUIRE( catalog.upsertAsset( asset ) );
    REQUIRE( catalog.byId( asset.assetId )->state == QStringLiteral( "Missing" ) );
    REQUIRE_FALSE( catalog.byPath( staleAlias ) );
    REQUIRE( catalog.byPath( asset.canonicalSource ) );
    REQUIRE( catalog.count() == 1 );

    REQUIRE( catalog.removeAsset( asset.assetId ) );
    REQUIRE( catalog.count() == 0 );
    REQUIRE_FALSE( catalog.removeAsset( asset.assetId ) );
}

TEST_CASE( "WorkspaceCatalog pages filtered queries", "[workspace_catalog]" )
{
    QTemporaryDir dir;
    WorkspaceCatalog catalog;
    QString err;
    REQUIRE( catalog.open( dir.filePath( "catalog.sqlite" ), &err ) );

    QVector<CatalogAsset> batch;
    for ( int i = 0; i < 250; ++i )
        batch.append( makeAsset( i ) );
    REQUIRE( catalog.upsertAssets( batch ) ); // one transaction

    CatalogQuery query;
    query.kind = QStringLiteral( "raster" );

    const auto first = catalog.page( query, 0, 100 );
    REQUIRE( first.total == 250 );
    REQUIRE( first.items.size() == 100 );
    const auto second = catalog.page( query, 100, 100 );
    REQUIRE( second.items.size() == 100 );
    // Paging is stable (deterministic order) and disjoint.
    REQUIRE( first.items.first().assetId != second.items.first().assetId );
    const auto tail = catalog.page( query, 200, 100 );
    REQUIRE( tail.items.size() == 50 );

    // State filter.
    query.state = QStringLiteral( "Missing" );
    REQUIRE( catalog.page( query, 0, 100 ).total == 0 );

    // Prefix filter.
    CatalogQuery prefix;
    prefix.textPrefix = QStringLiteral( "Scene 24" );
    REQUIRE( catalog.page( prefix, 0, 10 ).total == 11 ); // 24, 240..249
}

TEST_CASE( "WorkspaceCatalog batch upsert is atomic when a step fails",
           "[workspace_catalog][transaction]" )
{
    QTemporaryDir dir;
    const QString dbPath = dir.filePath( QStringLiteral( "catalog.sqlite" ) );
    WorkspaceCatalog catalog;
    QString err;
    REQUIRE( catalog.open( dbPath, &err ) );
    const CatalogAsset first = makeAsset( 0 );
    REQUIRE( catalog.upsertAsset( first ) );

    // Abort only the SECOND asset's alias insert: the first asset's writes
    // already went through when the batch fails.
    plantTrigger( dbPath,
                  QStringLiteral( "CREATE TRIGGER fail_alias BEFORE INSERT ON aliases"
                                 " WHEN NEW.path='/data/scene_000001.tif'"
                                 " BEGIN SELECT RAISE(ABORT,'planted'); END" ) );

    CatalogAsset mutated = first;
    mutated.state = QStringLiteral( "Missing" );
    CatalogAsset second = makeAsset( 1 );
    const QVector<CatalogAsset> batch{ mutated, second };
    CHECK_FALSE( catalog.upsertAssets( batch ) );

    // Neither half is durable: the stored asset keeps its old row (no stale
    // aliases, no half-applied mutation) and the new asset never lands.
    REQUIRE( catalog.count() == 1 );
    const auto reloaded = catalog.byId( first.assetId );
    REQUIRE( reloaded );
    CHECK( reloaded->state == QStringLiteral( "Ready" ) );
    CHECK_FALSE( catalog.byPath( second.canonicalSource ).has_value() );

    // No transaction leaked: once the obstacle is gone the batch commits whole.
    plantTrigger( dbPath, QStringLiteral( "DROP TRIGGER fail_alias" ) );
    REQUIRE( catalog.upsertAssets( batch ) );
    REQUIRE( catalog.count() == 2 );
    CHECK( catalog.byId( first.assetId )->state == QStringLiteral( "Missing" ) );
}

TEST_CASE( "WorkspaceCatalog removeAsset keeps the asset when a step fails",
           "[workspace_catalog][transaction]" )
{
    QTemporaryDir dir;
    const QString dbPath = dir.filePath( QStringLiteral( "catalog.sqlite" ) );
    WorkspaceCatalog catalog;
    QString err;
    REQUIRE( catalog.open( dbPath, &err ) );
    const CatalogAsset asset = makeAsset( 7 );
    REQUIRE( catalog.upsertAsset( asset ) );

    plantTrigger( dbPath,
                  QStringLiteral( "CREATE TRIGGER fail_alias_del BEFORE DELETE ON aliases"
                                 " BEGIN SELECT RAISE(ABORT,'planted'); END" ) );
    CHECK_FALSE( catalog.removeAsset( asset.assetId ) );
    // The asset row and its aliases survive the aborted delete.
    REQUIRE( catalog.count() == 1 );
    REQUIRE( catalog.byId( asset.assetId ) );
    REQUIRE( catalog.byPath( asset.canonicalSource ) );

    plantTrigger( dbPath, QStringLiteral( "DROP TRIGGER fail_alias_del" ) );
    REQUIRE( catalog.removeAsset( asset.assetId ) );
    REQUIRE( catalog.count() == 0 );
    CHECK_FALSE( catalog.removeAsset( asset.assetId ) );
}

TEST_CASE( "WorkspaceCatalog stays fast at 100k records", "[workspace_catalog][perf]" )
{
    QTemporaryDir dir;
    WorkspaceCatalog catalog;
    QString err;
    REQUIRE( catalog.open( dir.filePath( "catalog.sqlite" ), &err ) );

    // Bulk import in 10 transactions of 10k (the batched-mutation contract).
    const auto importStart = std::chrono::steady_clock::now();
    for ( int batchStart = 0; batchStart < 100000; batchStart += 10000 )
    {
        QVector<CatalogAsset> batch;
        batch.reserve( 10000 );
        for ( int i = batchStart; i < batchStart + 10000; ++i )
            batch.append( makeAsset( i ) );
        REQUIRE( catalog.upsertAssets( batch ) );
    }
    const auto importMs = std::chrono::duration<double, std::milli>(
                              std::chrono::steady_clock::now() - importStart ).count();
    REQUIRE( catalog.count() == 100000 );
    INFO( "bulk import ms: " << importMs );

    // Indexed point lookup: single-digit microseconds is normal; the contract
    // here is "well under a millisecond" (vs the O(N)-stat scan it replaces).
#if defined(__SANITIZE_ADDRESS__) || (defined(__has_feature) && __has_feature(address_sanitizer))
    // Sanitizer instrumentation roughly doubles the per-row SQLite cost; the
    // contracts stay proportional (the O(N)-scan alternative is orders of
    // magnitude away either way).
    constexpr double kLookupLimitMs = 400.0; // 2 ms each would still be 100x too slow
#else
    constexpr double kLookupLimitMs = 200.0; // 1 ms each would already be 100x too slow
#endif
    std::vector<double> lookupPassMs;
    for ( int pass = 0; pass < 3; ++pass )
    {
        const auto lookupStart = std::chrono::steady_clock::now();
        for ( int probe = 0; probe < 200; ++probe )
        {
            const QString path = QStringLiteral( "/data/scene_%1.tif" ).arg( probe * 437, 6, 10, QLatin1Char( '0' ) );
            REQUIRE( catalog.byPath( path ).has_value() );
        }
        const double ms = std::chrono::duration<double, std::milli>(
                              std::chrono::steady_clock::now() - lookupStart ).count();
        lookupPassMs.push_back( ms );
        INFO( "200 path lookups ms (pass " << pass << "): " << ms );
    }
    const double lookupMs = medianOf( lookupPassMs );
    INFO( "200 path lookups ms (median of 3): " << lookupMs );
    REQUIRE( lookupMs < kLookupLimitMs );

    // Paged listing never materializes the whole set. Budget structure
    // (#1361/#1354 review, r5 measurement campaign):
    //  - the PRODUCT gate stays 500 ms on optimized builds — calibrated on
    //    CI-class runners, where the median lands under it;
    //  - measured r5 attribution: on a loaded workstation the median is
    //    STABLE at ~0.58-0.61 s in BOTH Debug (578-594 ms) and Release
    //    (595-605 ms) — the offset vs the gate is the HOST BASELINE, not
    //    Debug instrumentation (Debug ≈ Release) and not a regression
    //    (store unchanged since #1255, CI Tier 1 green). Sanitizer builds
    //    do roughly double the per-row cost, hence their wider gate.
    //  - the Debug/sanitizer gates are therefore NON-PRODUCT lane
    //    tolerances so the local default lane does not red-spam on slower
    //    hosts; the printed per-pass and median values are the attribution
    //    data for any gate discussion. Do not raise the product gate for
    //    local hardware — record medians and compare against the CI
    //    baseline instead (TEST_INFRA.md "Budget governance").
    CatalogQuery all;
#if defined(__SANITIZE_ADDRESS__) || (defined(__has_feature) && __has_feature(address_sanitizer))
    constexpr double kPageLimitMs = 1500.0;
#elif defined( SICNU_PERF_TEST_DEBUG_PROFILE )
    constexpr double kPageLimitMs = 1000.0;
#else
    constexpr double kPageLimitMs = 500.0;
#endif
    std::vector<double> pagePassMs;
    for ( int pass = 0; pass < 3; ++pass )
    {
        const auto pageStart = std::chrono::steady_clock::now();
        for ( int page = 0; page < 20; ++page )
        {
            const auto result = catalog.page( all, page * 100, 100 );
            REQUIRE( result.items.size() == 100 );
            REQUIRE( result.total == 100000 );
        }
        const double ms = std::chrono::duration<double, std::milli>(
                              std::chrono::steady_clock::now() - pageStart ).count();
        pagePassMs.push_back( ms );
        INFO( "20 pages ms (pass " << pass << "): " << ms );
    }
    const double pageMs = medianOf( pagePassMs );
    INFO( "20 pages ms (median of 3): " << pageMs );
    REQUIRE( pageMs < kPageLimitMs );
}

TEST_CASE( "WorkspaceCatalog alias ownership keeps the existing owner on collision",
           "[workspace_catalog][alias]" )
{
    QTemporaryDir dir;
    WorkspaceCatalog catalog;
    REQUIRE( catalog.open( dir.filePath( QStringLiteral( "catalog.db" ) ) ) );

    CatalogAsset a;
    a.assetId = QStringLiteral( "asset-a" );
    a.canonicalSource = QStringLiteral( "/data/claim.tif" );
    a.kind = QStringLiteral( "raster" );
    a.state = QStringLiteral( "Ready" );
    a.persistence = QStringLiteral( "project" );
    a.displayName = QStringLiteral( "First claim" );
    a.revision = 1;
    REQUIRE( catalog.upsertAsset( a ).operator bool() );

    // A second asset claiming the same canonical path must not silently
    // steal the alias (byPath would resolve to the hijacker and the first
    // asset would become unreachable by path — GovernanceStore #758-2 fixed
    // the same asymmetry).
    CatalogAsset b = a;
    b.assetId = QStringLiteral( "asset-b" );
    b.displayName = QStringLiteral( "Second claim" );
    const auto result = catalog.upsertAsset( b );
    REQUIRE( result.operator bool() );
    REQUIRE( result.diagnostics().size() == 1 );
    CHECK( result.diagnostics().first().code == QStringLiteral( "catalog.alias_collision" ) );

    REQUIRE( catalog.byPath( QStringLiteral( "/data/claim.tif" ) ).has_value() );
    CHECK( catalog.byPath( QStringLiteral( "/data/claim.tif" ) )->assetId ==
           QLatin1String( "asset-a" ) );
    // The challenger keeps its own row (only the contested alias is skipped).
    REQUIRE( catalog.byId( QStringLiteral( "asset-b" ) ).has_value() );
}

TEST_CASE( "WorkspaceCatalog same-batch path move resolves by final state",
           "[workspace_catalog][alias]" )
{
    QTemporaryDir dir;
    WorkspaceCatalog catalog;
    REQUIRE( catalog.open( dir.filePath( QStringLiteral( "catalog.db" ) ) ) );

    CatalogAsset a;
    a.assetId = QStringLiteral( "asset-a" );
    a.canonicalSource = QStringLiteral( "/data/move.tif" );
    a.kind = QStringLiteral( "raster" );
    a.state = QStringLiteral( "Ready" );
    a.persistence = QStringLiteral( "project" );
    a.revision = 1;
    REQUIRE( catalog.upsertAsset( a ).operator bool() );

    // One batch hands /data/move.tif from A to B while A moves to /q:
    // the batch's FINAL state must win, not row order (a per-row probe
    // would skip B as "colliding" and then A's release drops the path).
    CatalogAsset b = a;
    b.assetId = QStringLiteral( "asset-b" );
    b.canonicalSource = QStringLiteral( "/data/move.tif" );
    CatalogAsset aMoved = a;
    aMoved.canonicalSource = QStringLiteral( "/data/q.tif" );
    const auto result = catalog.upsertAssets( { b, aMoved } );
    REQUIRE( result.operator bool() );
    CHECK( result.diagnostics().isEmpty() );

    REQUIRE( catalog.byPath( QStringLiteral( "/data/move.tif" ) ).has_value() );
    CHECK( catalog.byPath( QStringLiteral( "/data/move.tif" ) )->assetId ==
           QLatin1String( "asset-b" ) );
    REQUIRE( catalog.byPath( QStringLiteral( "/data/q.tif" ) ).has_value() );
    CHECK( catalog.byPath( QStringLiteral( "/data/q.tif" ) )->assetId ==
           QLatin1String( "asset-a" ) );
}
