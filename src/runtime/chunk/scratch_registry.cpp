// scratch_registry.cpp — see scratch_registry.h for the lease contract.
#include "scratch_registry.h"
#include "fsync_compat.h"

#include "memory_planner.h" // saturatingAdd (F-A-14)
#include "platform/durable_sidecar.h" // R6: the single sidecar write authority
#include "platform/portable.h" // UTF-8 <-> fs::path boundary (ACP-safe on Windows)

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>
#include <utility>
#include <vector>

#if !defined( _WIN32 )
#include <fcntl.h>
#include <unistd.h>
#endif

namespace sicnu::runtime::chunk
{

namespace
{
constexpr const char *kPartSuffix = ".part";

/// FNV-1a 64-bit content digest — a fast CORRUPTION tripwire for scratch
/// files, not a security primitive. Spilled tiles are re-verified after a
/// crash before reuse; a failed verify means "recompute the tile"
/// (fail-closed, no correctness edge).
std::uint64_t fnv1a( const void *data, std::size_t size )
{
    const auto *bytes = static_cast<const std::uint8_t *>( data );
    std::uint64_t hash = 14695981039346656037ull; // EN-20-F10: standard FNV-1a basis (family-aligned)
    for ( std::size_t i = 0; i < size; ++i )
    {
        hash ^= bytes[i];
        hash *= 1099511628211ull;
    }
    return hash;
}

/// Streaming continuation of fnv1a over one chunk (#1459): lets sealDigest
/// and verifyDigest hash arbitrarily large spills in a fixed-size buffer
/// instead of reading the whole file into memory (a large low-memory tile
/// spill must not create a full-file allocation spike — same discipline as
/// the chunk plane's 1 MiB streaming fingerprint).
std::uint64_t fnv1aContinue( const void *data, std::size_t size, std::uint64_t hash )
{
    const auto *bytes = static_cast<const std::uint8_t *>( data );
    for ( std::size_t i = 0; i < size; ++i )
    {
        hash ^= bytes[i];
        hash *= 1099511628211ull;
    }
    return hash;
}

/// Streams @p path through the digest in 1 MiB chunks. False (with @p hash /
/// @p bytes untouched semantics: @p bytes reports what was READ) when the
/// stream is short — the caller compares against the expected size and
/// refuses to trust a torn read.
bool streamFnv1a( const std::string &path, std::uint64_t &hash, std::uint64_t &bytesRead )
{
    std::ifstream in( sicnu::portable::pathFromUtf8( path ), std::ios::binary );
    if ( !in )
        return false;
    std::vector<char> buffer( 1024 * 1024 );
    std::uint64_t running = 14695981039346656037ull; // EN-20-F10: standard FNV-1a basis (family-aligned)
    std::uint64_t total = 0;
    while ( in )
    {
        in.read( buffer.data(), static_cast<std::streamsize>( buffer.size() ) );
        const std::streamsize got = in.gcount();
        if ( got <= 0 )
            break;
        running = fnv1aContinue( buffer.data(), static_cast<std::size_t>( got ), running );
        total += static_cast<std::uint64_t>( got );
    }
    if ( in.bad() )
        return false;
    hash = running;
    bytesRead = total;
    return true;
}

std::string sidecarPath( const std::string &path )
{
    return path + ".digest";
}

void fsyncPath( const std::string &path, bool directory )
{
    // Best-effort: scratch publish already treats durability as optimization
    // under rename atomicity, but we still FlushFileBuffers on Windows so the
    // journal cannot outlive unflushed bytes (#1228 / #1186).
    fsyncPathBestEffort( path, directory );
}

/// Best-effort parse of the `.digest` sidecar; false on any malformed input.
bool readDigestSidecar( const std::string &path, std::uint64_t &hash, std::uint64_t &size )
{
    std::ifstream in( sicnu::portable::pathFromUtf8( sidecarPath( path ) ),
                      std::ios::binary );
    std::string hashHex;
    if ( !( in >> hashHex ) )
        return false;
    if ( hashHex.size() > 16 )
        return false;
    for ( const char c : hashHex )
        if ( !std::isxdigit( static_cast<unsigned char>( c ) ) )
            return false;
    hash = std::stoull( hashHex, nullptr, 16 );
    if ( !( in >> size ) )
        return false;
    return true;
}
} // namespace

struct ScratchRegistry::LifecycleToken
{
    mutable std::mutex mutex;
    std::atomic<bool> alive{ true };
    ScratchRegistry *registry = nullptr;
};

struct ScratchLease::Entry
{
    // Lifecycle token (#1449): eliminates check-then-lock destruction window.
    // Locking the weak token guarantees registry memory is valid during release.
    std::weak_ptr<ScratchRegistry::LifecycleToken> registryToken;
    std::string path;                    ///< provisional `<name>.part` path (writable)
    std::string finalPath;               ///< post-finalize name (no suffix)
    std::string runId;
    std::uint64_t bytes = 0;
    std::atomic<bool> finalized{ false };
    std::atomic<bool> released{ false };
};

const std::string ScratchLease::k_empty;
ScratchLease::ScratchLease( std::shared_ptr<Entry> impl ) : m_impl( std::move( impl ) ) {}

const std::string &ScratchLease::path() const
{
    return m_impl ? m_impl->path : k_empty;
}

const std::string &ScratchLease::finalPath() const
{
    return m_impl ? m_impl->finalPath : k_empty;
}

std::uint64_t ScratchLease::bytes() const
{
    return m_impl ? m_impl->bytes : 0;
}

bool ScratchLease::isFinalized() const
{
    return m_impl && m_impl->finalized.load();
}

void ScratchLease::sealDigest() const
{
    if ( !m_impl )
        return;
    std::error_code ec;
    const auto size =
        std::filesystem::file_size( sicnu::portable::pathFromUtf8( m_impl->path ), ec );
    if ( ec )
        return;
    // Streaming digest (#1459): the old whole-file read allocated the entire
    // spill in memory — a large low-memory tile created a full-file spike
    // exactly when memory is scarcest. Same FNV over 1 MiB chunks.
    std::uint64_t hash = 0;
    std::uint64_t bytesRead = 0;
    if ( !streamFnv1a( m_impl->path, hash, bytesRead ) || bytesRead != size )
        return;
    std::string hexDigest;
    {
        std::ostringstream os;
        os << std::hex << hash << "\n"
           << std::dec << size << "\n";
        hexDigest = os.str();
    }

    // R6: route the digest sidecar through the single sidecar write authority
    // (unique tmp + fsync + atomic publish). No last-good rotation (""): the
    // digest is a derived cache — verifyDigest() fails closed without it and
    // the tile is simply recomputed — and a rotated snapshot would strand a
    // second file the finalize() rename below does not own.
    static_cast< void >( sicnu::platform::sidecar::write(
      { sidecarPath( m_impl->path ), hexDigest, "" } ) );
}

const std::string &ScratchLease::finalize() const
{
    if ( !m_impl )
        return k_empty;
    bool expected = false;
    if ( m_impl->finalized.compare_exchange_strong( expected, true ) )
    {
        // fsync the file and its directory, then rename — the checkpoint
        // atomicity family (tmp + durable + atomic replace).
        fsyncPath( m_impl->path, /*directory=*/false );
        if ( auto dir = sicnu::portable::pathFromUtf8( m_impl->path ).parent_path(); !dir.empty() )
            fsyncPath( sicnu::portable::pathToUtf8( dir ), /*directory=*/true );
        std::error_code ec;
        std::filesystem::rename( sicnu::portable::pathFromUtf8( m_impl->path ),
                                 sicnu::portable::pathFromUtf8( m_impl->finalPath ), ec );
        if ( !ec )
        {
            // Rename is atomic; the sidecar follows with a non-atomic move —
            // a crash between the two leaves the final file without a
            // digest, which verifyDigest() answers fail-closed (recompute).
            std::error_code ec2;
            std::filesystem::rename(
                sicnu::portable::pathFromUtf8( sidecarPath( m_impl->path ) ),
                sicnu::portable::pathFromUtf8( sidecarPath( m_impl->finalPath ) ), ec2 );
        }
        else
        {
            // Roll the flag back so a retry can re-attempt the publish and
            // the release path still cleans the provisional file (F-A-6) —
            // a swallowed failure used to strand the .part forever.
            m_impl->finalized.store( false, std::memory_order_release );
            throw std::runtime_error( "scratch finalize: rename failed for "
                                      + m_impl->finalPath + ": " + ec.message() );
        }
    }
    return m_impl->finalPath;
}

bool ScratchLease::verifyDigest() const
{
    if ( !m_impl )
        return false;
    std::error_code ec;
    if ( !std::filesystem::exists( sicnu::portable::pathFromUtf8( m_impl->finalPath ), ec ) )
        return false;
    std::uint64_t expectedHash = 0;
    std::uint64_t expectedSize = 0;
    if ( !readDigestSidecar( m_impl->finalPath, expectedHash, expectedSize ) )
        return false;
    const auto size =
        std::filesystem::file_size( sicnu::portable::pathFromUtf8( m_impl->finalPath ), ec );
    if ( ec || size != expectedSize )
        return false;
    // Streaming verify (#1459): no whole-file allocation on the reuse path
    // either; a short/torn read fails closed (recompute the tile).
    std::uint64_t hash = 0;
    std::uint64_t bytesRead = 0;
    if ( !streamFnv1a( m_impl->finalPath, hash, bytesRead ) || bytesRead != size )
        return false;
    return hash == expectedHash;
}

void ScratchLease::Deleter::operator()( Entry *entry ) const
{
    if ( !entry )
        return;
    // #1449: lock the lifecycle token to serialize lease release against
    // ~ScratchRegistry. If the registry is alive, its mutex and memory are
    // guaranteed valid for the entire releaseEntry call.
    if ( auto token = entry->registryToken.lock() )
    {
        std::lock_guard<std::mutex> lock( token->mutex );
        if ( token->alive.load( std::memory_order_acquire ) && token->registry )
        {
            token->registry->releaseEntry( entry );
            return;
        }
    }
    delete entry; // registry died first: no accounting to undo
}

// ── ScratchRegistry ────────────────────────────────────────────────────────

/// #1056 (latent): runId/stem are spliced into filesystem paths at this API
/// boundary — a component containing separators or a ".." element escapes
/// the per-run directory (`<root>/../../elsewhere`). The registry is the
/// last line of defense, so it validates REGARDLESS of how trusted the
/// current production callers are: a strict allowlist keeps every legal run
/// identifier in and every traversal/injection out (Windows-reserved device
/// names and trailing dots included — they resolve to devices or get
/// silently truncated on Windows hosts).
void validatePathComponent( const std::string &value, const char *what )
{
    static constexpr std::size_t kMaxComponentBytes = 200;
    /// Message echoes are sanitized: a rejected value may contain control
    /// characters that would corrupt logs.
    const auto safeEcho = []( const std::string &raw ) {
        std::string out;
        out.reserve( raw.size() );
        for ( const char c : raw )
            out += ( c >= 0x20 && c < 0x7f ) ? c : '?';
        return out;
    };

    if ( value.empty() )
        throw std::invalid_argument( std::string( "scratch acquire: " ) + what +
                                     " must not be empty" );
    if ( value.size() > kMaxComponentBytes )
        throw std::invalid_argument( std::string( "scratch acquire: " ) + what + " is " +
                                     std::to_string( value.size() ) +
                                     " bytes; the path-component bound is " +
                                     std::to_string( kMaxComponentBytes ) );
    if ( value == "." || value == ".." )
        throw std::invalid_argument( std::string( "scratch acquire: " ) + what +
                                     " must not be a path dot element" );
    if ( value.back() == '.' )
        throw std::invalid_argument( std::string( "scratch acquire: " ) + what +
                                     " must not end with a dot (silent truncation on "
                                     "Windows hosts): '" +
                                     safeEcho( value ) + "'" );
    for ( const char c : value )
    {
        const bool safe = ( c >= 'a' && c <= 'z' ) || ( c >= 'A' && c <= 'Z' ) ||
                          ( c >= '0' && c <= '9' ) || c == '-' || c == '_' || c == '.';
        if ( !safe )
            throw std::invalid_argument(
                std::string( "scratch acquire: " ) + what +
                " must match [A-Za-z0-9._-] to stay inside the run directory (got '" +
                safeEcho( value ) + "')" );
    }
    // Windows reserves device names in every directory (case-insensitive).
    std::string upper;
    upper.reserve( value.size() );
    for ( const char c : value )
        upper += static_cast<char>( std::toupper( static_cast<unsigned char>( c ) ) );
    static const char *kReserved[] = { "CON",  "PRN",  "AUX",   "NUL",
                                       "COM1", "COM2", "COM3",  "COM4", "COM5", "COM6",
                                       "COM7", "COM8", "COM9",  "LPT1", "LPT2", "LPT3",
                                       "LPT4", "LPT5", "LPT6",  "LPT7", "LPT8", "LPT9" };
    // Windows reserves the device basename with or without an extension:
    // CON and CON.txt both open the device. Only the part before the first
    // dot participates in that lookup.
    const std::string upperBase = upper.substr( 0, upper.find( '.' ) );
    for ( const char *reserved : kReserved )
        if ( upperBase == reserved )
            throw std::invalid_argument( std::string( "scratch acquire: " ) + what +
                                         " uses a reserved device name: '" + value + "'" );
}

ScratchRegistry::ScratchRegistry( Config config )
    : m_config( std::move( config ) )
    , m_token( std::make_shared<LifecycleToken>() )
{
    m_token->registry = this;
    if ( m_config.root.empty() )
    {
        std::error_code ec;
        m_rootPath = std::filesystem::temp_directory_path( ec );
        if ( ec )
            m_rootPath = std::filesystem::path( "/tmp" );
        m_rootPath /= "sicnu-scratch";
    }
    else
    {
        m_rootPath = sicnu::portable::pathFromUtf8( m_config.root );
    }
    std::error_code ec;
    std::filesystem::create_directories( m_rootPath, ec );
}

ScratchRegistry::~ScratchRegistry()
{
    // Detach every live lease under token lock (#1449): its release path must
    // not touch this dying registry or dereference freed memory.
    {
        std::lock_guard<std::mutex> lock( m_token->mutex );
        m_token->alive.store( false, std::memory_order_release );
        m_token->registry = nullptr;
    }
    std::lock_guard<std::mutex> lock( m_mutex );
    m_liveEntries.clear();
}

std::string ScratchRegistry::root() const
{
    return sicnu::portable::pathToUtf8( m_rootPath );
}

ScratchLease ScratchRegistry::acquire( const std::string &runId, const std::string &stem,
                                       std::uint64_t bytes )
{
    validatePathComponent( runId, "runId" );
    validatePathComponent( stem, "stem" );

    std::lock_guard<std::mutex> lock( m_mutex );
    if ( m_config.budgetBytes != 0
         && saturatingAdd( m_outstandingTotal, bytes ) > m_config.budgetBytes )
        throw ScratchBudgetExceeded( bytes, m_outstandingTotal, m_config.budgetBytes );

    const auto runDir = m_rootPath / runId;
    std::error_code ec;
    std::filesystem::create_directories( runDir, ec );

    const std::string name = stem + "-" + std::to_string( m_nextFileCounter++ );
    const auto provisional = runDir / ( name + kPartSuffix );
    const auto final = runDir / name;

    {
        // provisional is already an fs::path built from the (UTF-8-safe)
        // root — the fs::path stream overload is encoding-correct as-is.
        std::ofstream create( provisional, std::ios::binary | std::ios::trunc );
        if ( !create )
            throw std::runtime_error( "scratch acquire: cannot create "
                                      + sicnu::portable::pathToUtf8( provisional ) );
    }

    // Raw new + custom deleter: the shared_ptr refcount IS the lease
    // refcount, and the LAST release must unaccount the bytes (the default
    // delete would leak the accounting and the provisional file).
    ScratchLease::Entry *rawEntry = new ScratchLease::Entry();
    rawEntry->registryToken = m_token;
    rawEntry->path = sicnu::portable::pathToUtf8( provisional );
    rawEntry->finalPath = sicnu::portable::pathToUtf8( final );
    rawEntry->runId = runId;
    rawEntry->bytes = bytes;
    std::shared_ptr<ScratchLease::Entry> entry( rawEntry, ScratchLease::Deleter{} );
    m_liveEntries.emplace_back( entry );
    if ( m_liveEntries.size() >= 256 )
    {
        // Amortized prune of expired weak refs (released leases).
        m_liveEntries.erase(
            std::remove_if( m_liveEntries.begin(), m_liveEntries.end(),
                            []( const auto &weak ) { return weak.expired(); } ),
            m_liveEntries.end() );
    }

    m_outstandingTotal = saturatingAdd( m_outstandingTotal, bytes );
    m_outstandingByRun[runId] = saturatingAdd( m_outstandingByRun[runId], bytes );
    return ScratchLease( std::move( entry ) );
}

void ScratchRegistry::unaccountLocked( const std::string &runId, std::uint64_t bytes )
{
    m_outstandingTotal = bytes >= m_outstandingTotal ? 0 : m_outstandingTotal - bytes;
    auto it = m_outstandingByRun.find( runId );
    if ( it != m_outstandingByRun.end() )
    {
        it->second = bytes >= it->second ? 0 : it->second - bytes;
        if ( it->second == 0 )
            m_outstandingByRun.erase( it );
    }
}

void ScratchRegistry::releaseEntry( ScratchLease::Entry *entry )
{
    const bool wasReleased = entry->released.exchange( true );
    if ( !wasReleased )
    {
        std::lock_guard<std::mutex> lock( m_mutex );
        unaccountLocked( entry->runId, entry->bytes );
        // Delete ONLY the provisional file: a finalized file may still be
        // referenced by a disk-backed tile consumer and dies with the run
        // sweep (or an explicit cleanup), never mid-stream.
        if ( !entry->finalized.load() )
        {
            std::error_code ec;
            std::filesystem::remove( sicnu::portable::pathFromUtf8( entry->path ), ec );
            std::filesystem::remove(
                sicnu::portable::pathFromUtf8( sidecarPath( entry->path ) ), ec );
        }
    }
    delete entry;
}

std::uint64_t ScratchRegistry::outstandingBytes() const
{
    std::lock_guard<std::mutex> lock( m_mutex );
    return m_outstandingTotal;
}

std::uint64_t ScratchRegistry::outstandingBytes( const std::string &runId ) const
{
    std::lock_guard<std::mutex> lock( m_mutex );
    auto it = m_outstandingByRun.find( runId );
    return it == m_outstandingByRun.end() ? 0 : it->second;
}

std::size_t ScratchRegistry::sweepStale( const std::string &root,
                                         std::chrono::milliseconds age )
{
    std::size_t removed = 0;
    std::error_code ec;
    const auto rootDir = sicnu::portable::pathFromUtf8( root );
    if ( !std::filesystem::exists( rootDir, ec ) )
        return 0;
    const auto now = std::filesystem::file_time_type::clock::now();
    const auto cutoff = std::chrono::duration_cast<std::filesystem::file_time_type::duration>( age );
    for ( const auto &entry : std::filesystem::directory_iterator( rootDir, ec ) )
    {
        if ( ec || !entry.is_directory() )
            continue;
        const auto lastWrite = entry.last_write_time( ec );
        if ( ec )
            continue;
        if ( now - lastWrite > cutoff )
        {
            std::filesystem::remove_all( entry.path(), ec );
            if ( !ec )
                ++removed;
        }
    }
    return removed;
}

} // namespace sicnu::runtime::chunk
