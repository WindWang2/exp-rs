// test_remote_source_cache.cpp — Phase F remote COG caching layer tests:
// GDAL cache config defaults, the bounded remote dataset pool (coalescing,
// bounds, failure), and the validator-seam staleness bookkeeping.
#include <catch2/catch_test_macros.hpp>

#include "data/artifact_store.h"
#include "processing/gdal/gdal_dataset_wrapper.h"
#include "data/providers/remote_source_cache.h"
#include "support/mini_cog_server.h"
#include "support/offline_probe.h"

#include <QDir>
#include <QTemporaryDir>

#include <gdal_priv.h>

#include <atomic>
#include <chrono>
#include <utility>
#include <vector>
#include <cstdlib>
#include <thread>

using namespace sicnu::data;
using sicnu_test::MiniCogServer;

namespace
{
void writeTiledTiff( const QString &path )
{
    ensureGdalInit();
    const char *options[] = { "TILED=YES", "BLOCKXSIZE=64", "BLOCKYSIZE=64", nullptr };
    GDALDriver *driver = GetGDALDriverManager()->GetDriverByName( "GTiff" );
    GDALDataset *ds = driver->Create( path.toUtf8().constData(), 128, 128, 1,
                                      GDT_Float32, const_cast<char **>( options ) );
    REQUIRE( ds != nullptr );
    std::vector<float> buf( 128ull * 128, 1.0f );
    REQUIRE( ds->GetRasterBand( 1 )->RasterIO( GF_Write, 0, 0, 128, 128, buf.data(),
                                               128, 128, GDT_Float32, 0, 0, nullptr )
             == CE_None );
    GDALClose( ds );
}
} // namespace

// ADR 0146: never die by timeout when the loopback transport is missing —
// report `sicnu-skip: <reason>` + exit 77 instead.
SICNU_OFFLINE_GUARD()

TEST_CASE( "idle MiniCogServer stops and can restart without a client", "[remote_cache][server_shutdown]" )
{
    MiniCogServer server{ QString() };
    for ( int i = 0; i < 20; ++i )
    {
        REQUIRE( server.start() );
        server.stop();
        server.stop(); // idempotent, including the destructor's final stop
    }
    CHECK( server.requests() == 0 );
}


TEST_CASE( "remote caching defaults are applied and bounded", "[remote_cache][config]" )
{
    configureRemoteCachingDefaults();
    REQUIRE( QString::fromUtf8( CPLGetConfigOption( "CPL_VSIL_CURL_CACHE_SIZE", nullptr ) )
             == QStringLiteral( "134217728" ) );
    REQUIRE( QString::fromUtf8( CPLGetConfigOption( "VSI_CACHE", nullptr ) )
             == QStringLiteral( "TRUE" ) );
    REQUIRE( QString::fromUtf8( CPLGetConfigOption( "VSI_CACHE_SIZE", nullptr ) )
             == QStringLiteral( "10485760" ) );
    REQUIRE( QString::fromUtf8( CPLGetConfigOption( "GDAL_HTTP_MAX_RETRY", nullptr ) )
             == QStringLiteral( "3" ) );
    REQUIRE( QString::fromUtf8( CPLGetConfigOption( "GDAL_HTTP_RETRY_DELAY", nullptr ) )
             == QStringLiteral( "1" ) );
    REQUIRE( QString::fromUtf8( CPLGetConfigOption( "GDAL_HTTP_CONNECT_TIMEOUT", nullptr ) )
             == QStringLiteral( "10" ) );
    REQUIRE( QString::fromUtf8( CPLGetConfigOption( "GDAL_HTTP_TIMEOUT", nullptr ) )
             == QStringLiteral( "30" ) );
}

// Pool reuse and contention use an actual local GDAL dataset. Loopback HTTP is
// deliberately rejected by the product egress gate before any handle can open.
TEST_CASE( "RemoteDatasetPool coalesces sequential acquires onto one open",
           "[remote_cache][pool]" )
{
    qputenv( "SICNU_REMOTE_POOL_HANDLES", "1" );
    QTemporaryDir dir;
    const QString tiff = dir.filePath( "cog.tif" );
    writeTiledTiff( tiff );

    auto &pool = RemoteDatasetPool::instance();
    pool.clear(); // reset counters and handles for a deterministic test
    const qint64 opensBefore = pool.openCount();

    {
        const auto lease1 = pool.acquire( tiff, GA_ReadOnly );
        REQUIRE( lease1 );
        REQUIRE( GDALGetRasterCount( lease1.get() ) == 1 );
    }
    {
        // Sequential re-acquire reuses the pooled handle: still one open.
        const auto lease2 = pool.acquire( tiff, GA_ReadOnly );
        REQUIRE( lease2 );
        float sample = 0;
        REQUIRE( GDALRasterIO( GDALGetRasterBand( lease2.get(), 1 ), GF_Read,
                               0, 0, 1, 1, &sample, 1, 1, GDT_Float32, 0, 0 ) == CE_None );
        CHECK( sample == 1.0f );
    }
    REQUIRE( pool.openCount() - opensBefore == 1 );

    pool.clear();
    qunsetenv( "SICNU_REMOTE_POOL_HANDLES" );
}

TEST_CASE( "RemoteDatasetPool bounds concurrent handles per URL",
           "[remote_cache][pool]" )
{
    qputenv( "SICNU_REMOTE_POOL_HANDLES", "1" );
    QTemporaryDir dir;
    const QString tiff = dir.filePath( "cog.tif" );
    writeTiledTiff( tiff );

    auto &pool = RemoteDatasetPool::instance();
    pool.clear();
    const qint64 opensBefore = pool.openCount();

    auto held = pool.acquire( tiff, GA_ReadOnly );
    REQUIRE( held );

    // A concurrent acquire must block (bound 1) until the lease is returned,
    // NOT open a second handle.
    std::atomic<bool> secondAcquired{ false };
    std::thread second( [&] {
        const auto lease = pool.acquire( tiff, GA_ReadOnly );
        secondAcquired = lease.get() != nullptr;
    } );
    std::this_thread::sleep_for( std::chrono::milliseconds( 120 ) );
    REQUIRE( secondAcquired.load() == false ); // still blocked, no new handle
    { RemoteDatasetLease releaser = std::move( held ); } // release → waiter proceeds
    second.join();
    REQUIRE( secondAcquired.load() );
    REQUIRE( pool.openCount() - opensBefore == 1 );
    pool.clear();
    qunsetenv( "SICNU_REMOTE_POOL_HANDLES" );
}

TEST_CASE( "RemoteDatasetPool concurrent first acquire shares one pool state",
           "[remote_cache][pool]" )
{
    // GDAL checkout is what worker threads do: several threads may hit the
    // pool's first acquire at once. Whichever thread builds the state, all of
    // them must land in the SAME one — a per-thread Impl would keep its own
    // handle map and silently overshoot the per-URL bound.
    qputenv( "SICNU_REMOTE_POOL_HANDLES", "1" );
    QTemporaryDir dir;
    const QString tiff = dir.filePath( "cog.tif" );
    writeTiledTiff( tiff );

    auto &pool = RemoteDatasetPool::instance();
    pool.clear();
    const qint64 opensBefore = pool.openCount();

    constexpr int kThreads = 4;
    std::atomic<int> acquired{ 0 };
    std::vector<std::thread> threads;
    threads.reserve( kThreads );
    for ( int i = 0; i < kThreads; ++i )
    {
        threads.emplace_back( [ &tiff, &pool, &acquired ] {
            const auto lease = pool.acquire( tiff, GA_ReadOnly );
            if ( lease )
                acquired.fetch_add( 1, std::memory_order_relaxed );
            std::this_thread::sleep_for( std::chrono::milliseconds( 60 ) );
        } );
    }
    for ( std::thread &thread : threads )
        thread.join();

    CHECK( acquired.load() == kThreads );
    CHECK( pool.openCount() - opensBefore == 1 ); // bound 1 respected
    pool.clear();
    qunsetenv( "SICNU_REMOTE_POOL_HANDLES" );
}

TEST_CASE( "RemoteDatasetPool surfaces open failures as empty leases",
           "[remote_cache][pool]" )
{
    auto &pool = RemoteDatasetPool::instance();
    pool.clear();
    QTemporaryDir dir;
    const QString missing = dir.filePath( "missing.tif" );
    REQUIRE_FALSE( pool.acquire( missing, GA_ReadOnly ) );
    // Even a working loopback origin serving a valid raster must be refused before I/O.
    const QString tiff = dir.filePath( "cog.tif" );
    writeTiledTiff( tiff );
    MiniCogServer server( tiff );
    REQUIRE( server.start() );
    const QString url = QString( "http://127.0.0.1:%1/cog.tif" ).arg( server.port() );
    REQUIRE_FALSE( pool.acquire( url, GA_ReadOnly ) );
    CHECK( server.requests() == 0 );
    pool.clear();
}

namespace
{
class FakeValidator final : public RemoteSourceValidator
{
  public:
    explicit FakeValidator( QString token ) : m_token( std::move( token ) ) {}
    QString currentValidatorToken( const QString & ) override { return m_token; }
    void setToken( const QString &token ) { m_token = token; }

  private:
    QString m_token;
};
} // namespace

TEST_CASE( "RemoteSourceCache bookkeeping is conservative", "[remote_cache][stale]" )
{
    QTemporaryDir dir;
    ArtifactStore store;
    QString err;
    REQUIRE( store.open( dir.filePath( "store.sqlite3" ), &err ) );

    RemoteSourceCache cache( store );
    // Without a validator: never stale.
    REQUIRE_FALSE( cache.isStale( QStringLiteral( "http://x/y.tif" ) ) );

    FakeValidator validator( QStringLiteral( "etag-1" ) );
    cache.setValidator( &validator );
    // Never validated: benefit of the doubt.
    REQUIRE_FALSE( cache.isStale( QStringLiteral( "http://x/y.tif" ) ) );

    cache.recordKnownGood( QStringLiteral( "http://x/y.tif" ), QStringLiteral( "etag-1" ) );
    REQUIRE( cache.recordedToken( QStringLiteral( "http://x/y.tif" ) )
             == QStringLiteral( "etag-1" ) );
    // Same token: fresh.
    REQUIRE_FALSE( cache.isStale( QStringLiteral( "http://x/y.tif" ) ) );

    // Remote changed: stale.
    validator.setToken( QStringLiteral( "etag-2" ) );
    REQUIRE( cache.isStale( QStringLiteral( "http://x/y.tif" ) ) );

    // Offline (empty token): offline fallback — assume unchanged.
    validator.setToken( QString() );
    REQUIRE_FALSE( cache.isStale( QStringLiteral( "http://x/y.tif" ) ) );

    // The token CHANGE bumps once (etag-1 → etag-2); repeating the SAME
    // token must not churn further versions.
    validator.setToken( QStringLiteral( "etag-2" ) );
    cache.recordKnownGood( QStringLiteral( "http://x/y.tif" ), QStringLiteral( "etag-2" ) );
    cache.recordKnownGood( QStringLiteral( "http://x/y.tif" ), QStringLiteral( "etag-2" ) );
    const auto record = store.latestByLogicalKey(
        QStringLiteral( "remote-source/http://x/y.tif" ) );
    REQUIRE( record );
    REQUIRE( record->version == 2 );

    cache.forget( QStringLiteral( "http://x/y.tif" ) );
    REQUIRE( cache.recordedToken( QStringLiteral( "http://x/y.tif" ) ).isEmpty() );
}

// X-EN-06-F12: percent-encoded credential keys must not evade stripping, in
// either the URL keying or a URL-shaped validator token.
TEST_CASE( "RemoteSourceCache strips percent-encoded credential material", "[remote_cache][credential]" )
{
    QTemporaryDir dir;
    ArtifactStore store;
    QString err;
    REQUIRE( store.open( dir.filePath( "store.sqlite3" ), &err ) );
    RemoteSourceCache cache( store );

    // "%74oken" decodes to "token"; "X-Amz%2DSignature" to "X-Amz-Signature".
    const QString signedUrl = QStringLiteral(
        "http://x/y.tif?%74oken=SECRET1&X-Amz%2DSignature=SECRET2&plain=1" );
    cache.recordKnownGood( signedUrl, QStringLiteral( "etag-9" ) );

    // The persisted logical key must carry no credential material — a lookup
    // by the unsigned spelling of the same object finds the record.
    const auto record = store.latestByLogicalKey(
        QStringLiteral( "remote-source/http://x/y.tif?plain=1" ) );
    REQUIRE( record );

    // A URL-shaped token is stored credential-stripped.
    cache.recordKnownGood( QStringLiteral( "http://x/z.tif" ),
                           QStringLiteral( "http://x/z.tif?X-Amz%2DSignature=SECRET3" ) );
    const QString stored = cache.recordedToken( QStringLiteral( "http://x/z.tif" ) );
    REQUIRE( !stored.contains( QStringLiteral( "SECRET3" ) ) );
}
