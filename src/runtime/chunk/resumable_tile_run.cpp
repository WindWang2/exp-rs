// resumable_tile_run.cpp — see resumable_tile_run.h for the resume laws R1-R6.
#include "resumable_tile_run.h"
#include "fsync_compat.h"

#include "platform/durable_sidecar.h" // R6: the single sidecar write authority
#include "platform/portable.h" // UTF-8 <-> fs::path boundary (ACP-safe on Windows)

#include "runtime/observability/execution_telemetry.h"
#include "runtime/observability/fault_point.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <system_error>

namespace sicnu::runtime::chunk
{

namespace
{

constexpr char kJournalHeaderVersion = '1';

// R35-T04 WP07: typed scan bounds for journal replay. A legal commit line is
// at most "C 4294967295 tile-4294967295.tl" (31 chars); 256 B is 8× that.
// A torn tail can only ever be a PREFIX of one such line — anything past the
// cap is corruption, never truncation.
constexpr std::size_t kMaxJournalLineBytes = 256;

std::string hex16( std::uint64_t value )
{
    static const char *kHex = "0123456789abcdef";
    std::string out( 16, '0' );
    for ( int i = 15; i >= 0; --i )
    {
        out[static_cast<std::size_t>( i )] = kHex[value & 0xf];
        value >>= 4;
    }
    return out;
}

/// Legitimate journal bytes: (totalTiles + 1) lines × ~33 chars, ×64 slack
/// (path quirks, duplicate folds) with a 1 MiB floor so tiny partitions stay
/// readable. The physical file size is checked against this BEFORE the first
/// getline, so replay work and the getline allocation are bounded up front.
std::uint64_t journalScanCapBytes( std::uint64_t totalTiles )
{
    const std::uint64_t byTiles = ( totalTiles + 2 ) * 64;
    constexpr std::uint64_t kFloor = 1ull << 20;
    return byTiles > kFloor ? byTiles : kFloor;
}

/// Parses "C <index> tile-<index>.tl" strictly: no extra tokens.
bool parseCommitLine( const std::string &line, std::uint64_t totalTiles,
                      std::uint64_t &indexOut )
{
    std::istringstream ls( line );
    std::string tag, name, extra;
    std::uint64_t index = 0;
    if ( !( ls >> tag >> index >> name ) )
        return false;
    ls >> extra; // must extract nothing
    if ( !extra.empty() )
        return false;
    if ( tag != "C" || index >= totalTiles )
        return false;
    if ( name != "tile-" + std::to_string( index ) + ".tl" )
        return false;
    indexOut = index;
    return true;
}

} // namespace

ResumableTileRun::ResumableTileRun( TileRunSpec spec, Config config )
    : m_spec( std::move( spec ) ), m_config( std::move( config ) )
{
    if ( m_config.scratchRoot.empty() || m_config.statePath.empty() )
        throw std::logic_error( "resumable tile run: scratchRoot and statePath are required" );
    m_totalTiles = m_spec.partition.totalTiles();
    if ( m_totalTiles == 0 )
        throw std::logic_error( "resumable tile run: partition has zero tiles" );
    // WP08: the committed-set bitmap scales with totalTiles/8 bytes — an
    // INT_MAX-tile plan is REPRESENTABLE but allocates a 256 MiB bitmap (plus
    // journal replay) before any work runs. Refuse typed at construction,
    // where the caller still chooses the partition; 0 disables the gate only
    // when a caller explicitly opts into unbounded state.
    if ( m_config.maxResumableTiles > 0 && m_totalTiles > m_config.maxResumableTiles )
        throw std::runtime_error(
            "resumable tile run: partition has " + std::to_string( m_totalTiles )
            + " tiles; the resume bitmap alone would cost "
            + std::to_string( ( m_totalTiles + 7 ) / 8 / ( 1 << 20 ) )
            + " MiB — beyond maxResumableTiles=" + std::to_string( m_config.maxResumableTiles )
            + " (chunk the raster or raise the cap deliberately)" );

    m_identityKey = tileRunIdentityKey( m_spec.identity );
    // Two independent invocations may share operator/input/partition identity
    // while publishing different artifacts through different state paths. The
    // scratch run directory must be at least as specific as the state lock:
    // otherwise both owners write the same deterministic tile-N.tl/.part
    // names underneath one rt-* directory and truncate or preempt each other.
    m_runKey = "rt-" + m_identityKey + "-" +
               hex16( tileCheckpointHash( m_config.statePath.data(), m_config.statePath.size() ) );
    m_runDir = sicnu::portable::pathToUtf8( sicnu::portable::pathFromUtf8( m_config.scratchRoot )
                                            / m_runKey );
    m_journalPath = m_config.statePath + ".journal";
    m_checkpointPath = m_config.statePath + ".ckpt";
    m_markerPath = m_config.statePath + ".published";
}

std::filesystem::path ResumableTileRun::tilePath( std::uint64_t index ) const
{
    return sicnu::portable::pathFromUtf8( m_runDir )
           / ( "tile-" + std::to_string( index ) + ".tl" );
}

ResumableTileRun::JournalState ResumableTileRun::loadJournal() const
{
    JournalState state;
    state.committed.assign( static_cast<size_t>( m_totalTiles ), false );

    std::error_code ec;
    if ( !std::filesystem::exists( sicnu::portable::pathFromUtf8( m_journalPath ), ec ) || ec )
        return state; // fresh

    // WP07: the physical file bounds the replay BEFORE the first getline —
    // the allocation under getline and the scan itself are capped up front,
    // and an oversized journal is typed corruption, never a slow death.
    {
        std::error_code sizeEc;
        const auto journalBytes = std::filesystem::file_size(
            sicnu::portable::pathFromUtf8( m_journalPath ), sizeEc );
        if ( sizeEc )
            return state; // vanished between exists() and here — fresh
        if ( journalBytes > journalScanCapBytes( m_totalTiles ) )
            throw ChunkCorruptTile( m_journalPath );
    }

    std::ifstream in( sicnu::portable::pathFromUtf8( m_journalPath ), std::ios::binary );
    if ( !in )
        throw ChunkCorruptTile( m_journalPath );

    std::string line;
    std::uint64_t lineStart = 0;
    bool headerSeen = false;
    while ( std::getline( in, line ) )
    {
        if ( line.size() > kMaxJournalLineBytes )
            throw ChunkCorruptTile( m_journalPath ); // over-long line: corruption
        // getline's stream state discriminates the R3 cases (WP07): eofbit on
        // a SUCCESSFUL extraction means the line was UNTERMINATED (crash
        // mid-append). A torn write can end at ANY byte of the record —
        // including exactly between the content and its '\n' (R2 review):
        // the newline is PART of the appended record, so an unterminated
        // final line is truncated EVEN when its content parses. Accepting it
        // would fuse the next append onto it ("...tile-1.tlC 2 tile-2.tl")
        // and permanently corrupt the resume state; truncation costs one
        // idempotent recompute.
        const bool unterminatedTail = in.eof();
        if ( unterminatedTail )
        {
            const auto truncateTo = static_cast<std::uintmax_t>( headerSeen ? lineStart : 0 );
            std::error_code truncEc;
            std::filesystem::resize_file( sicnu::portable::pathFromUtf8( m_journalPath ),
                                          truncateTo, truncEc );
            if ( truncEc )
                throw std::runtime_error( "resumable tile run: journal torn-tail truncation "
                                          "failed (" + truncEc.message() + ")" );
            if ( !headerSeen )
                return state; // torn creation write: fresh start
            break; // resume from the last COMPLETE record below
        }
        if ( !headerSeen )
        {
            // Expected: "V 1 <identityKey>".
            if ( line.rfind( "V ", 0 ) == 0 && line.size() > 4 && line[3] == ' '
                 && line[2] == kJournalHeaderVersion )
            {
                const std::string key = line.substr( 4 );
                if ( key != m_identityKey )
                {
                    // R1: a well-formed journal for ANOTHER identity is
                    // stale state from a drifted run — wipe and start clean,
                    // never mix identities, never trust foreign tiles.
                    wipeState( /*includeMarker=*/true );
                    return state;
                }
                headerSeen = true;
                lineStart += line.size() + 1;
                continue;
            }
            // Malformed COMPLETE header line: corruption (the unterminated
            // torn-creation shape was handled above).
            throw ChunkCorruptTile( m_journalPath );
        }
        std::uint64_t index = 0;
        if ( parseCommitLine( line, m_totalTiles, index ) )
        {
            // Fold into the bitmap while scanning — O(1) memory beyond the
            // bitmap itself, duplicates collapse naturally.
            if ( !state.committed[static_cast<size_t>( index )] )
            {
                state.committed[static_cast<size_t>( index )] = true;
                ++state.committedCount;
            }
            lineStart += line.size() + 1;
            continue;
        }
        // Malformed COMPLETE commit line: mid-file corruption — fail closed
        // (R3/WP07; the unterminated torn-tail shape was handled above).
        throw ChunkCorruptTile( m_journalPath );
    }

    state.fresh = false;
    return state;
}

void ResumableTileRun::appendCommit( std::uint64_t index )
{
    if ( SICNU_FAULT_POINT( "exec11.journalAppend" ) )
        throw std::runtime_error( "resumable tile run: injected journal append failure" );

    // Header when the journal is missing OR EMPTY: a crash between file
    // creation and the first flush (and the torn-header recovery resize to
    // zero) both leave a 0-byte file that must NOT be continued headerless —
    // a headerless journal would be indistinguishable from corruption
    // (review P1 fix).
    std::error_code ec;
    bool needsHeader = true;
    if ( std::filesystem::exists( sicnu::portable::pathFromUtf8( m_journalPath ), ec ) && !ec )
    {
        const std::uintmax_t size = std::filesystem::file_size(
            sicnu::portable::pathFromUtf8( m_journalPath ), ec );
        needsHeader = ec || size == 0;
    }
    std::ofstream out( sicnu::portable::pathFromUtf8( m_journalPath ),
                       std::ios::binary | std::ios::app | std::ios::ate );
    if ( !out )
        throw std::runtime_error( "resumable tile run: cannot open journal " + m_journalPath );
    if ( needsHeader )
        out << "V " << kJournalHeaderVersion << ' ' << m_identityKey << '\n';
    out << "C " << index << ' ' << ( "tile-" + std::to_string( index ) + ".tl" ) << '\n';
    out.flush();
    if ( !out )
        throw std::runtime_error( "resumable tile run: journal append failed on "
                                  + m_journalPath );
    // Durability for the commit record itself (#1228): the journal must not
    // claim a tile durable while its bytes sit only in the page cache.
    out.close();
    fsyncPathCompat( m_journalPath, /*directory=*/false );
}

void ResumableTileRun::saveCheckpoint( std::uint64_t committedCount ) const
{
    TileCheckpoint cp;
    cp.formatVersion = kTileCheckpointFormatVersion;
    cp.operatorIdentity = m_spec.identity.operatorIdentity;
    cp.inputIdentity = m_spec.identity.inputIdentity;
    cp.completedTiles = committedCount;
    cp.scratchRunId = m_runKey;
    if ( !TileCheckpointWriter::save( m_checkpointPath, cp ) )
        throw std::runtime_error( "resumable tile run: checkpoint save failed on "
                                  + m_checkpointPath );
}

bool ResumableTileRun::markerMatches() const
{
    std::error_code ec;
    if ( !std::filesystem::exists( sicnu::portable::pathFromUtf8( m_markerPath ), ec ) || ec )
        return false;
    std::ifstream in( sicnu::portable::pathFromUtf8( m_markerPath ), std::ios::binary );
    if ( !in )
        return false;
    std::string version, key;
    in >> version >> key;
    return version == std::string( 1, kJournalHeaderVersion ) && key == m_identityKey;
}

void ResumableTileRun::writeMarker() const
{
    if ( SICNU_FAULT_POINT( "exec11.marker" ) )
        throw std::runtime_error( "resumable tile run: injected marker failure" );
    // R6: the single sidecar write authority (unique tmp + fsync + atomic
    // publish) owns the temp naming and durability ordering hand-rolled here.
    // No last-good rotation (""): markerMatches() must never resurrect a
    // marker that wipeState() deliberately deleted — a lost marker only costs
    // an idempotent re-publish, never a wrong resume.
    const std::string payload = std::string( 1, kJournalHeaderVersion ) + ' '
                                + m_identityKey + "\n";
    const sicnu::platform::sidecar::WriteResult result =
        sicnu::platform::sidecar::write( { m_markerPath, payload, "" } );
    if ( !result )
        throw std::runtime_error( "resumable tile run: marker write failed ("
                                  + std::string( sicnu::platform::sidecar::writeStatusName(
                                      result.status ) )
                                  + ": " + result.error + ")" );
}

void ResumableTileRun::wipeState( bool includeMarker ) const
{
    // Identity-drift wipe is a safety boundary, not a best-effort cleanup: if
    // any old byte survives, continuing would mix two identities. Every remove
    // uses its own error_code and verifies absence afterwards; failure aborts
    // the caller instead of letting a fresh journal append to stale state.
    const auto removeGone = []( const std::filesystem::path &path, bool recursive,
                                const char *what ) {
        std::error_code ec;
        if ( recursive )
            std::filesystem::remove_all( path, ec );
        else
            std::filesystem::remove( path, ec );
        if ( ec )
            throw std::runtime_error( std::string( "resumable tile run: cannot wipe " ) + what +
                                      " (" + sicnu::portable::pathToUtf8( path ) + ": " +
                                      ec.message() + ")" );
        std::error_code existsEc;
        if ( std::filesystem::exists( path, existsEc ) )
            throw std::runtime_error( std::string( "resumable tile run: wipe left " ) + what +
                                      " in place (" + sicnu::portable::pathToUtf8( path ) + ")" );
        if ( existsEc )
            throw std::runtime_error( std::string( "resumable tile run: cannot verify wiped " ) +
                                      what + " (" + existsEc.message() + ")" );
    };
    removeGone( sicnu::portable::pathFromUtf8( m_runDir ), true, "tile run directory" );
    removeGone( sicnu::portable::pathFromUtf8( m_journalPath ), false, "journal" );
    removeGone( sicnu::portable::pathFromUtf8( m_checkpointPath ), false, "checkpoint" );
    if ( includeMarker )
        removeGone( sicnu::portable::pathFromUtf8( m_markerPath ), false, "published marker" );
}

ExclusivePathLock ResumableTileRun::acquireStateLock() const
{
    // The lock file sits beside the state sidecars; its parent directory
    // must exist BEFORE the lock (execute() creates the run/state dirs only
    // after this point). A parent that cannot be created fails closed.
    const std::filesystem::path lockPath =
        sicnu::portable::pathFromUtf8( m_config.statePath + ".lock" );
    if ( !lockPath.parent_path().empty() )
    {
        std::error_code dirEc;
        std::filesystem::create_directories( lockPath.parent_path(), dirEc );
        if ( dirEc && !std::filesystem::is_directory( lockPath.parent_path() ) )
            throw std::runtime_error(
                "resumable tile run: cannot create state lock directory ("
                + sicnu::portable::pathToUtf8( lockPath.parent_path() ) + ": "
                + dirEc.message() + ")" );
    }
    ExclusivePathLock lock;
    std::string error;
    const auto refusal = lock.tryAcquire( m_config.statePath + ".lock", error );
    switch ( refusal )
    {
    case ExclusivePathLock::Refusal::None:
        return lock;
    case ExclusivePathLock::Refusal::HeldElsewhere:
        throw ChunkRunLockHeld( m_config.statePath );
    case ExclusivePathLock::Refusal::OpenFailed:
    case ExclusivePathLock::Refusal::LockFailed:
        // Fail-closed: an unusable lock must never degrade into an unlocked
        // mutation of shared state (R7).
        throw std::runtime_error( "resumable tile run: state lock unusable ("
                                  + std::string( ExclusivePathLock::refusalName( refusal ) )
                                  + ": " + error + ")" );
    }
    throw std::runtime_error( "resumable tile run: unknown lock refusal" );
}

ResumableTileRun::Result ResumableTileRun::execute( const TileRunCancelSource &cancel,
                                                    Callbacks cb )
{
    if ( !cb.compute || !cb.consume || !cb.publish )
        throw std::logic_error( "resumable tile run: compute/consume/publish callbacks required" );

    // R7: the whole mutation owns the state exclusively; the lock releases
    // on every exit path (return, cancel throw, error throw) via RAII.
    ExclusivePathLock stateLock = acquireStateLock();

    Result result;
    result.totalTiles = m_totalTiles;

    // R5: published marker proves this exact run identity completed.
    // R8: the claim is only as good as the artifact it stands for — when the
    // caller can verify the declared output, a marker whose output cannot be
    // proven current (deleted/replaced/unopenable) is demoted to a rebuild
    // instead of a zero-work success: drop ONLY the marker (journal and
    // committed tiles stay reusable per R2) and fall through to the normal
    // resume path, which rebuilds and re-publishes the artifact.
    if ( markerMatches() )
    {
        std::string invalidReason;
        const bool verifiable =
            !cb.publishedOutputValid || cb.publishedOutputValid( invalidReason );
        if ( verifiable )
        {
            result.alreadyPublished = true;
            return result;
        }
        std::error_code removeEc;
        std::filesystem::remove( sicnu::portable::pathFromUtf8( m_markerPath ),
                                 removeEc );
        if ( removeEc )
        {
            // A marker that cannot be removed must NOT fall through to the
            // resume path: the next marker check would still hit, and the
            // identity-mismatch wipe below would then destroy the reusable
            // journal/tiles this demotion promised to preserve (R8 / R1
            // review P3). Fail closed instead.
            throw std::runtime_error(
                "resumable tile run: cannot demote published marker ("
                + sicnu::portable::pathToUtf8(
                      sicnu::portable::pathFromUtf8( m_markerPath ) )
                + ": " + removeEc.message() + ")" );
        }
        observability::ExecutionTelemetry::instance().recordSimple(
            observability::EventKind::CacheMiss, -1, 0,
            "resumable_tile_run: published claim demoted to rebuild (" + invalidReason
                + ")" );
    }
    // A marker for a DIFFERENT identity means the state paths belong to a
    // stale run: wipe and start clean (never mix identities).
    {
        std::error_code ec;
        if ( std::filesystem::exists( sicnu::portable::pathFromUtf8( m_markerPath ), ec ) && !ec )
            wipeState( true );
    }

    JournalState journal = loadJournal();

    // R1 (journal side): a journal for another identity is stale state.
    // loadJournal either matched the header or reset/failed; a mismatched
    // header surfaces as ChunkCorruptTile above. Checkpoint gates:
    auto ckpt = TileCheckpointWriter::load( m_checkpointPath,
                                             m_spec.identity.operatorIdentity,
                                             m_spec.identity.inputIdentity );
    if ( ckpt && ckpt->scratchRunId != m_runKey )
    {
        // Checkpoint belongs to a different run layout: stale, wipe (R1).
        wipeState( false );
        journal = loadJournal();
        ckpt = std::nullopt;
    }
    // NOTE: the checkpoint is ADVISORY position bookkeeping here (visible to
    // workflow/tooling); the journal is the sole resume source of truth.

    std::error_code dirEc;
    std::filesystem::create_directories( sicnu::portable::pathFromUtf8( m_runDir ), dirEc );
    if ( dirEc )
        throw std::runtime_error( "resumable tile run: cannot create run dir " + m_runDir
                                  + " (" + dirEc.message() + ")" );
    // The state sidecars may live anywhere the caller chose; create their
    // parent directory too (a journal that cannot be opened would fail at
    // the first commit — after tiles were already computed).
    std::error_code stateEc;
    const auto stateParent = sicnu::portable::pathFromUtf8( m_config.statePath ).parent_path();
    if ( !stateParent.empty() )
        std::filesystem::create_directories( stateParent, stateEc );
    if ( stateEc )
        throw std::runtime_error( "resumable tile run: cannot create state dir "
                                  + sicnu::portable::pathToUtf8( stateParent ) + " ("
                                  + stateEc.message() + ")" );

    // Resume visibility (WP-F): one RunResumed event when a restart attached
    // prior committed state; per-tile attach/compute hits the cache-hit /
    // cache-miss counters (exact, atomic — no per-tile events).
    auto &telemetry = observability::ExecutionTelemetry::instance();
    if ( !journal.fresh && journal.committedCount > 0 )
        telemetry.recordSimple( observability::EventKind::RunResumed, -1,
                                static_cast<std::int64_t>( journal.committedCount ),
                                "resumable_tile_run" );

    std::uint64_t sinceCheckpoint = 0;
    for ( std::uint64_t index = 0; index < m_totalTiles; ++index )
    {
        if ( cancel.cancelled() )
            throw ChunkCancelled();

        bool reused = false;
        if ( journal.committed[static_cast<size_t>( index )] )
        {
            const std::string path = sicnu::portable::pathToUtf8( tilePath( index ) );
            TilePayload verified;
            bool verifiedOk = false;
            try
            {
                verified = DiskTileStore::readFile( path );
                // The stored spec must match the identity-derived geometry —
                // a divergence is file corruption, not identity drift (the
                // journal header already gated that).
                const TileSpec expected = tileSpecAt( m_spec.partition, index );
                if ( verified.spec.index != expected.index
                     || verified.spec.totalTiles != expected.totalTiles
                     || verified.spec.xOffset != expected.xOffset
                     || verified.spec.yOffset != expected.yOffset
                     || verified.spec.width != expected.width
                     || verified.spec.height != expected.height
                     || verified.spec.halo != expected.halo
                     || verified.spec.bands != expected.bands )
                {
                    throw ChunkCorruptTile( path ); // recompute below (R4)
                }
                verifiedOk = true;
            }
            catch ( const ChunkCorruptTile & )
            {
                // R4: corrupt/missing committed tile self-heals via compute.
                // (consume runs OUTSIDE this catch: a user consume throwing
                // ChunkCorruptTile must not be misread as tile corruption.)
            }
            if ( verifiedOk )
            {
                cb.consume( verified );
                reused = true;
                ++result.tilesReused;
                telemetry.increment( observability::Counter::CacheHits );
            }
        }
        if ( !reused )
        {
            const TileSpec expected = tileSpecAt( m_spec.partition, index );
            TilePayload payload = cb.compute( expected );
            // EN-20-F09: the sizing gate must use the checked product — an
            // adversarial partition (huge halo, huge bands) wraps the bare
            // multiply to a small number and an EMPTY compute buffer passes
            // straight into the disk header. The checked variant throws
            // std::overflow_error instead.
            if ( !payload.pixels
                 || payload.pixels->size() != expected.bufferElementCountChecked() )
                throw std::runtime_error( "resumable tile run: compute returned a buffer of "
                                          + std::to_string(
                                                 payload.pixels ? payload.pixels->size() : 0 )
                                          + " floats, spec needs "
                                          + std::to_string( expected.bufferElementCount() ) );
            payload.spec = expected;
            DiskTileStore::writeFile( sicnu::portable::pathToUtf8( tilePath( index ) ),
                                      payload );
            appendCommit( index );
            cb.consume( payload );
            ++result.tilesComputed;
            telemetry.increment( observability::Counter::CacheMisses );
            journal.committed[static_cast<size_t>( index )] = true;
            ++journal.committedCount;
            ++sinceCheckpoint;
            if ( m_config.checkpointIntervalTiles > 0
                 && sinceCheckpoint >= m_config.checkpointIntervalTiles )
            {
                saveCheckpoint( journal.committedCount );
                sinceCheckpoint = 0;
            }
        }
        if ( cb.progress )
            cb.progress( static_cast<double>( index + 1 )
                         / static_cast<double>( m_totalTiles ) );
    }

    saveCheckpoint( journal.committedCount );

    if ( cancel.cancelled() )
        throw ChunkCancelled();

    if ( SICNU_FAULT_POINT( "exec11.publish" ) )
        throw std::runtime_error( "resumable tile run: injected publish failure" );
    cb.publish();
    writeMarker();
    return result;
}

void ResumableTileRun::abandon()
{
    ExclusivePathLock stateLock = acquireStateLock();
    wipeState( /*includeMarker=*/false );
}

void ResumableTileRun::cleanupAfterPublish()
{
    ExclusivePathLock stateLock = acquireStateLock();
    wipeState( /*includeMarker=*/false );
}

} // namespace sicnu::runtime::chunk
