// test_external_memory_10.cpp — LSEE 10.0 external-memory contracts:
// scratch lease accounting (budget/RAII/finalize/verify), disk tile store
// round-trip + fail-closed corruption, bounded write gate backpressure,
// tile checkpoint identity/version/digest gates, and stale scratch sweep.
#include <catch2/catch_test_macros.hpp>

#include "runtime/chunk/disk_tile_store.h"
#include "runtime/chunk/scratch_registry.h"
#include "runtime/chunk/tile_checkpoint.h"

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

using namespace sicnu::runtime::chunk;

namespace
{
std::string tempRoot( const std::string &name )
{
    std::error_code ec;
    auto root = std::filesystem::temp_directory_path( ec ) / ( "lsee10-" + name );
    std::filesystem::remove_all( root, ec );
    std::filesystem::create_directories( root, ec );
    return root.string();
}

TilePayload makePayload( int index, float fill )
{
    TileSpec spec;
    spec.index = index;
    spec.totalTiles = 4;
    spec.xOffset = index * 8;
    spec.width = 8;
    spec.height = 8;
    spec.halo = 1;
    spec.bufferWidth = 10;
    spec.bufferHeight = 10;
    spec.rasterWidth = 32;
    spec.rasterHeight = 8;
    spec.bands = 2;
    spec.bandOffset = 3;
    spec.timeIndex = 5;
    auto buffer = std::make_shared<std::vector<float>>( spec.bufferElementCount(), fill );
    return TilePayload{ spec, std::move( buffer ) };
}

// Rewrite the version-1 packed header into a coherent oversized tile and
// re-seal the header digest. Production keeps its header type private; these
// offsets are the wire contract this test intentionally pins (96-byte header,
// int32 geometry fields at 16..68, uint64 fields at 72/80/88). Without a
// coherent TileSpec the decode-time geometry check would still throw after
// the read ceiling; without resealing, the digest gate would fire first. In
// either case the test would stop isolating the oversized-payload branch.
void rewriteOversizedTileHeaderAndReseal( const std::string &path, std::uint64_t payloadBytes,
                                          std::uint64_t payloadDigest )
{
    constexpr std::size_t kHeaderSize = 96;
    constexpr std::size_t kPayloadBytesOffset = 72;
    constexpr std::size_t kPayloadDigestOffset = 80;
    constexpr std::size_t kHeaderDigestOffset = 88;

    std::fstream file( path, std::ios::binary | std::ios::in | std::ios::out );
    if ( !file )
        throw std::runtime_error( "failed to open tile header fixture" );
    std::vector<char> header( kHeaderSize );
    file.read( header.data(), static_cast<std::streamsize>( header.size() ) );
    if ( static_cast<std::size_t>( file.gcount() ) != header.size() )
        throw std::runtime_error( "short tile header fixture" );

    const auto putInt32 = [&header]( std::size_t offset, std::int32_t value ) {
        std::memcpy( header.data() + offset, &value, sizeof( value ) );
    };
    // 1570 × 3226 × 53 float elements is exactly 1 GiB + 16 bytes. Use one
    // halo-free tile covering its whole raster so validateTileSpec accepts
    // the decoded geometry if the read-ceiling regression ever reaches it.
    putInt32( 16, 0 );    // index
    putInt32( 20, 1 );    // totalTiles
    putInt32( 24, 0 );    // xOffset
    putInt32( 28, 0 );    // yOffset
    putInt32( 32, 1570 ); // width
    putInt32( 36, 3226 ); // height
    putInt32( 40, 0 );    // halo
    putInt32( 44, 1570 ); // bufferWidth
    putInt32( 48, 3226 ); // bufferHeight
    putInt32( 52, 1570 ); // rasterWidth
    putInt32( 56, 3226 ); // rasterHeight
    putInt32( 60, 53 );   // bands
    putInt32( 64, 0 );    // bandOffset
    putInt32( 68, 0 );    // timeIndex

    std::memcpy( header.data() + kPayloadBytesOffset, &payloadBytes, sizeof( payloadBytes ) );
    std::memcpy( header.data() + kPayloadDigestOffset, &payloadDigest, sizeof( payloadDigest ) );
    std::memset( header.data() + kHeaderDigestOffset, 0, sizeof( std::uint64_t ) );
    std::uint64_t digest = 1469598103934665603ull;
    for ( std::size_t i = 0; i < kHeaderDigestOffset; ++i )
    {
        digest ^= static_cast<std::uint8_t>( header[i] );
        digest *= 1099511628211ull;
    }
    std::memcpy( header.data() + kHeaderDigestOffset, &digest, sizeof( digest ) );
    file.seekp( 0, std::ios::beg );
    file.write( header.data(), static_cast<std::streamsize>( header.size() ) );
    file.flush();
    if ( !file.good() )
        throw std::runtime_error( "failed to reseal tile header fixture" );
}
} // namespace

TEST_CASE( "ScratchRegistry enforces the byte budget with typed refusal", "[scratch][lsee10]" )
{
    ScratchRegistry registry( { tempRoot( "budget" ), /*budgetBytes=*/1000 } );
    auto leaseA = registry.acquire( "run-1", "tile", 400 );
    REQUIRE( registry.outstandingBytes() == 400 );
    REQUIRE( registry.outstandingBytes( "run-1" ) == 400 );
    auto leaseB = registry.acquire( "run-1", "tile", 599 );
    REQUIRE( registry.outstandingBytes() == 999 );
    REQUIRE_THROWS_AS( registry.acquire( "run-1", "tile", 2 ), ScratchBudgetExceeded );
    try
    {
        registry.acquire( "run-1", "tile", 2 );
    }
    catch ( const ScratchBudgetExceeded &error )
    {
        REQUIRE( error.need == 2 );
        REQUIRE( error.outstanding == 999 );
        REQUIRE( error.budget == 1000 );
    }
}

TEST_CASE( "ScratchRegistry rejects path-injecting run ids and stems at the boundary (#1056)",
           "[scratch][lsee10][injection]" )
{
    // runId/stem become path components: separators, dot-dot elements and
    // absolute paths must never reach the filesystem, even though today's
    // production callers are trusted — the registry is the last line of
    // defense (std::invalid_argument, before any directory is created).
    const std::string injectionRoot = tempRoot( "injection" );
    ScratchRegistry registry( { injectionRoot, 0 } );

    REQUIRE_THROWS_AS( registry.acquire( "../escape", "tile", 8 ), std::invalid_argument );
    REQUIRE_THROWS_AS( registry.acquire( "run-1", "../../etc/passwd", 8 ),
                       std::invalid_argument );
    REQUIRE_THROWS_AS( registry.acquire( "run/evil", "tile", 8 ), std::invalid_argument );
    REQUIRE_THROWS_AS( registry.acquire( "run-1", "tile\\evil", 8 ), std::invalid_argument );
    REQUIRE_THROWS_AS( registry.acquire( "..", "tile", 8 ), std::invalid_argument );
    REQUIRE_THROWS_AS( registry.acquire( ".", "tile", 8 ), std::invalid_argument );
    REQUIRE_THROWS_AS( registry.acquire( "", "tile", 8 ), std::invalid_argument );
    REQUIRE_THROWS_AS( registry.acquire( "run-1", "", 8 ), std::invalid_argument );
    // Absolute-path escape attempts carry separators → refused by the same
    // allowlist.
    REQUIRE_THROWS_AS( registry.acquire( "/etc", "passwd", 8 ), std::invalid_argument );

    const std::string oversize( 201, 'a' );
    REQUIRE_THROWS_AS( registry.acquire( oversize, "tile", 8 ), std::invalid_argument );

    // Nothing escaped the root: the rejected acquisitions must not have
    // created directories outside (or inside) it.
    std::error_code ec;
    const auto entries = static_cast<std::size_t>(
        std::distance( std::filesystem::directory_iterator( injectionRoot, ec ),
                       std::filesystem::directory_iterator() ) );
    REQUIRE( entries == 0 );

    // The legal charset still acquires normally (identifiers with dots,
    // dashes, underscores, alphanumerics).
    auto lease = registry.acquire( "run.2026-09_18", "tile.01", 16 );
    REQUIRE( lease.isValid() );
    REQUIRE( lease.path().find( "run.2026-09_18" ) != std::string::npos );
}

TEST_CASE( "ScratchLease RAII releases bytes and unlinks provisional files", "[scratch][lsee10]" )
{
    ScratchRegistry registry( { tempRoot( "raii" ), 0 } );
    std::string path;
    {
        auto lease = registry.acquire( "run-raii", "t", 128 );
        path = lease.path();
        REQUIRE( std::filesystem::exists( path ) );
        REQUIRE( registry.outstandingBytes() == 128 );
    }
    // Last copy gone: bytes unaccounted, provisional file unlinked.
    REQUIRE( registry.outstandingBytes() == 0 );
    REQUIRE_FALSE( std::filesystem::exists( path ) );
}

TEST_CASE( "ScratchLease finalize publishes durably and verifyDigest re-proves content", "[scratch][lsee10]" )
{
    ScratchRegistry registry( { tempRoot( "finalize" ), 0 } );
    auto lease = registry.acquire( "run-fin", "t", 64 );
    {
        std::ofstream out( lease.path(), std::ios::binary );
        out << "tile-bytes-0123456789";
    }
    lease.sealDigest();
    const std::string finalPath = lease.finalize();
    REQUIRE( finalPath == lease.finalPath() );
    REQUIRE( lease.isFinalized() );
    REQUIRE( std::filesystem::exists( finalPath ) );
    REQUIRE_FALSE( std::filesystem::exists( lease.path() ) );
    REQUIRE( lease.verifyDigest() );

    // Corruption flips the verdict (fail-closed reuse gate).
    {
        std::ofstream out( finalPath, std::ios::binary | std::ios::app );
        out << "x";
    }
    REQUIRE_FALSE( lease.verifyDigest() );
}

TEST_CASE( "ScratchLease digest streams in chunks without changing the hash (#1459)",
           "[scratch][lsee10]" )
{
    ScratchRegistry registry( { tempRoot( "digest-stream" ), 0 } );
    auto lease = registry.acquire( "run-dig", "t", 64 );
    // > 2 MiB so the 1 MiB streaming boundary is crossed at least twice —
    // the old implementation read this whole file into one allocation.
    std::string payload( 2 * 1024 * 1024 + 12345, '\0' );
    for ( std::size_t i = 0; i < payload.size(); ++i )
        payload[i] = static_cast< char >( ( i * 31 + 7 ) & 0xff );
    {
        std::ofstream out( lease.path(), std::ios::binary );
        out.write( payload.data(), payload.size() );
    }
    lease.sealDigest();

    // Reference FNV-1a 64 over the WHOLE buffer (the pre-streaming
    // definition, computed in one pass here): the streamed digest must be
    // byte-identical — streaming may change the allocation profile, never
    // the hash.
    std::uint64_t expected = 14695981039346656037ull; // standard FNV-1a 64-bit offset basis (matches production EN-08-F16/EN-20-F10)
    for ( const char c : payload )
    {
        expected ^= static_cast< unsigned char >( c );
        expected *= 1099511628211ull;
    }
    // Scoped: the ifstream handle must be CLOSED before finalize() renames
    // the sidecar — Windows refuses to rename a file with an open handle
    // (no FILE_SHARE_DELETE on the MSVC filebuf).
    {
        std::ifstream side( lease.path() + ".digest" );
        std::string hex;
        std::uint64_t sizeLine = 0;
        side >> hex >> sizeLine;
        REQUIRE( sizeLine == payload.size() );
        REQUIRE( std::stoull( hex, nullptr, 16 ) == expected );
    }

    const std::string finalPath = lease.finalize();
    REQUIRE( lease.verifyDigest() );
}

TEST_CASE( "DiskTileStore round-trips a payload and refuses corruption", "[scratch][lsee10][tilestore]" )
{
    const std::string tileRoot = tempRoot( "tilestore" );
    // TE-06-F03: ScratchLease does not unlink finalized files on release; the
    // 1 GiB + 112 byte sparse hostile file would survive every run. Remove
    // the whole scratch root after the registry (declared after guard) dies.
    struct ScratchRootCleanup
    {
        std::string root;
        ~ScratchRootCleanup() { std::error_code ec; std::filesystem::remove_all( root, ec ); }
    } scratchCleanup{ tileRoot };
    ScratchRegistry registry( { tileRoot, 0 } );
    const TilePayload original = makePayload( 2, 7.5f );
    {
        auto lease = registry.acquire( "run-ts", "tile", 4096 );
        DiskTileStore::write( lease, original );
        const TilePayload restored = DiskTileStore::read( lease );
        REQUIRE( restored.spec.bufferElementCount() == original.spec.bufferElementCount() );
        REQUIRE( restored.spec.index == 2 );
        REQUIRE( restored.spec.bandOffset == 3 );
        REQUIRE( restored.spec.timeIndex == 5 );
        REQUIRE( *restored.pixels == *original.pixels );
    }

    // Corrupt a finalized tile in the PAYLOAD region (past the 96-byte
    // header, F-B-6) → typed refusal via the payload digest gate.
    auto badLease = registry.acquire( "run-ts", "tile", 4096 );
    DiskTileStore::write( badLease, makePayload( 3, 1.0f ) );
    {
        std::fstream out( badLease.finalPath(), std::ios::binary | std::ios::in | std::ios::out );
        REQUIRE( out.is_open() );
        out.seekp( 100, std::ios::beg ); // offset 4 inside the payload region
        const char junk = 'z';
        out.write( &junk, 1 );
        out.flush();
        REQUIRE( out.good() );
    }
    REQUIRE_THROWS_AS( DiskTileStore::read( badLease ), ChunkCorruptTile );

    // Corrupt the HEADER region (inside geometry fields) → the headerDigest
    // gate must also refuse: a flipped halo/offset can never masquerade.
    auto badHeaderLease = registry.acquire( "run-ts", "tile", 4096 );
    DiskTileStore::write( badHeaderLease, makePayload( 1, 2.0f ) );
    {
        std::fstream out( badHeaderLease.finalPath(),
                          std::ios::binary | std::ios::in | std::ios::out );
        REQUIRE( out.is_open() );
        out.seekp( 40, std::ios::beg ); // the halo field inside the header
        const char junk = 9;
        out.write( &junk, 1 );
        out.flush();
        REQUIRE( out.good() );
    }
    REQUIRE_THROWS_AS( DiskTileStore::read( badHeaderLease ), ChunkCorruptTile );

    // A well-formed hostile header claiming an impossible payload size must
    // be refused by the 1 GiB read ceiling, never an allocation attempt
    // (F-A-5/F-B-1). The header digest is resealed precisely so the ceiling —
    // not the digest gate — is the branch under test. The file is then sparsely
    // extended to the exact framed length and its payload digest is the FNV
    // fixed point for that many zero bytes: if the ceiling branch were deleted,
    // the read would allocate and decode successfully instead of throwing here.
    auto hugeLease = registry.acquire( "run-ts", "tile", 4096 );
    DiskTileStore::write( hugeLease, makePayload( 0, 0.0f ) );
    constexpr std::uint64_t oversizedPayloadBytes = ( 1ull << 30 ) + 16;
    // For zero input bytes the per-byte XOR is a no-op, so the digest is
    // offsetBasis * prime^N (mod 2^64). This value is for N = 2^30 + 16,
    // matching the coherent 1570 x 3226 x 53-float geometry written above.
    constexpr std::uint64_t zeroPayloadDigest = 0x4f8ca82315f12c43ull;
    rewriteOversizedTileHeaderAndReseal( hugeLease.finalPath(), oversizedPayloadBytes,
                                         zeroPayloadDigest );
    constexpr std::uint64_t framedBytes = 96 + oversizedPayloadBytes;
    std::error_code resizeError;
    std::filesystem::resize_file( hugeLease.finalPath(), framedBytes, resizeError );
    REQUIRE( !resizeError );
    REQUIRE( std::filesystem::file_size( hugeLease.finalPath() ) == framedBytes );
    REQUIRE_THROWS_AS( DiskTileStore::read( hugeLease ), ChunkCorruptTile );
}

TEST_CASE( "BoundedWriteGate throttles concurrent writers", "[scratch][lsee10][gate]" )
{
    BoundedWriteGate gate( 1000 );
    std::atomic<int> peakObserved{ 0 };
    std::atomic<int> inside{ 0 };
    std::vector<std::thread> writers;
    for ( int i = 0; i < 8; ++i )
    {
        writers.emplace_back( [&] {
            for ( int round = 0; round < 25; ++round )
            {
                BoundedWriteGate::Reservation reservation( gate, 300 );
                const int now = ++inside;
                int expected = peakObserved.load();
                while ( now > expected && !peakObserved.compare_exchange_weak( expected, now ) )
                {
                }
                std::this_thread::yield();
                --inside;
            }
        } );
    }
    for ( auto &writer : writers )
        writer.join();
    // 300-byte reservations under a 1000-byte cap: at most 3 concurrently.
    REQUIRE( peakObserved <= 3 );
    REQUIRE( gate.outstandingBytes() == 0 );
}

TEST_CASE( "BoundedWriteGate admits one oversized write when idle", "[scratch][lsee10][gate]" )
{
    BoundedWriteGate gate( 100 );
    bool entered = false;
    std::thread writer( [&] {
        BoundedWriteGate::Reservation reservation( gate, 500 ); // > cap
        entered = true;
    } );
    writer.join();
    REQUIRE( entered );
}

TEST_CASE( "TileCheckpoint round-trips and gates on identity, version and digest", "[checkpoint][lsee10]" )
{
    const std::string root = tempRoot( "checkpoint" );
    const std::string path = ( std::filesystem::path( root ) / "task.checkpoint" ).string();

    TileCheckpoint checkpoint;
    checkpoint.formatVersion = kTileCheckpointFormatVersion;
    checkpoint.operatorIdentity = 0xABCDEF;
    checkpoint.inputIdentity = 0x1234;
    checkpoint.completedTiles = 4242;
    checkpoint.scratchRunId = "run-2026";

    REQUIRE( TileCheckpointWriter::save( path, checkpoint ) );
    const auto loaded = TileCheckpointWriter::load( path, 0xABCDEF, 0x1234 );
    REQUIRE( loaded.has_value() );
    REQUIRE( *loaded == checkpoint );

    // Operator identity drift → refuse (re-execute).
    REQUIRE_FALSE( TileCheckpointWriter::load( path, 0xDEADBEEF, 0x1234 ).has_value() );
    // Input/parameter drift → refuse.
    REQUIRE_FALSE( TileCheckpointWriter::load( path, 0xABCDEF, 0x9999 ).has_value() );

    // Corruption → refuse (digest gate).
    TileCheckpoint tampered = checkpoint;
    tampered.completedTiles = 1; // recompute a VALID digest for the tampered payload
    REQUIRE( TileCheckpointWriter::save( path, tampered ) );
    {
        // Flip a byte inside the file so the stored digest no longer matches.
        std::fstream out( path, std::ios::binary | std::ios::in | std::ios::out );
        REQUIRE( out.is_open() );
        out.seekp( 16, std::ios::beg );
        const char junk = 0x5A;
        out.write( &junk, 1 );
        out.flush();
        REQUIRE( out.good() );
    }
    REQUIRE_FALSE( TileCheckpointWriter::load( path, 0xABCDEF, 0x1234 ).has_value() );

    // Truncation → refuse.
    REQUIRE( TileCheckpointWriter::save( path, checkpoint ) );
    {
        std::error_code ec;
        const auto size = std::filesystem::file_size( path, ec );
        std::filesystem::resize_file( path, size / 2, ec );
    }
    REQUIRE_FALSE( TileCheckpointWriter::load( path, 0xABCDEF, 0x1234 ).has_value() );

    // User cancellation path: remove then load → nothing to resume.
    TileCheckpointWriter::remove( path );
    REQUIRE_FALSE( TileCheckpointWriter::load( path, 0xABCDEF, 0x1234 ).has_value() );
    REQUIRE_FALSE( TileCheckpointWriter::load( path, 0, 0 ).has_value() );
}

TEST_CASE( "ScratchRegistry sweepStale removes only aged run directories", "[scratch][lsee10][sweep]" )
{
    const std::string root = tempRoot( "sweep" );
    ScratchRegistry registry( { root, 0 } );
    auto keepLease = registry.acquire( "run-keep", "tile", 10 );
    (void)keepLease;

    // Age one run directory artificially (C++20 last_write_time setter).
    const auto staleDir = std::filesystem::path( root ) / "run-stale";
    std::filesystem::create_directories( staleDir );
    const auto past = std::filesystem::file_time_type::clock::now()
                      - std::chrono::hours( 24 * 7 );
    std::filesystem::last_write_time( staleDir, past );

    const std::size_t removed = ScratchRegistry::sweepStale( root, std::chrono::hours( 24 ) );
    REQUIRE( removed == 1 );
    REQUIRE_FALSE( std::filesystem::exists( staleDir ) );
    REQUIRE( std::filesystem::exists( std::filesystem::path( root ) / "run-keep" ) );
}

TEST_CASE( "ScratchLease release safely handles ScratchRegistry destruction without UAF (#1449)",
           "[scratch][lsee10][concurrency]" )
{
    const std::string root = tempRoot( "uaf_guard" );
    auto *registry = new ScratchRegistry( { root, 0 } );
    ScratchLease lease = registry->acquire( "run-safe", "tile", 1024 );
    REQUIRE( lease.isValid() );
    REQUIRE( registry->outstandingBytes() == 1024 );

    // Concurrently destroy registry while releasing lease.
    // Pre-fix: check-then-lock allowed lease deleter to dereference a destroyed ScratchRegistry*.
    // Post-fix: LifecycleToken serializes or gracefully bails without UAF.
    std::thread t1( [registry]() {
        delete registry;
    } );
    std::thread t2( [&lease]() {
        lease = ScratchLease();
    } );

    t1.join();
    t2.join();
    REQUIRE_FALSE( lease.isValid() );
}
