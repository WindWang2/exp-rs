/***************************************************************************
  geospatial/remote/range_cache_disk.cpp — optional disk block layer (M3).
  ---------------------------
  Begin                : 2026-09
  Copyright            : (C) 2026 SICNU GEO RS
 ***************************************************************************/

#include "geospatial/remote/range_cache_disk.h"

#include "geospatial/util/atomic_fs.h"
#include "platform/digest.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <vector>

#include "platform/portable.h"

#ifdef _WIN32
#include <windows.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

#include <atomic>

namespace fs = std::filesystem;

namespace sicnu::geo
{

namespace
{

constexpr char kBlockMagic[4] = { 'S', 'R', 'B', '2' }; // sicnu range block, v2
constexpr std::uint64_t kEvictionScanEntryCap = 200000;  // bounded directory walk

struct DiskState
{
    std::mutex mutex; // guards name allocation, stats mutation, eviction scan
    std::string directory;
    std::uint64_t maxBytes = 0;
    bool enabled = false;
    RangeDiskCacheStats stats;
    std::uint64_t approxBytes = 0; // put-accounted bytes; walk only when over cap
    std::atomic<std::uint64_t> tempCounter{ 0 }; // collision-free temp names
};

DiskState &disk()
{
  static DiskState state;
  return state;
}

/// Portable process id for staging-name uniqueness (platform/portable.h).
/// `::getpid()` is NOT a Windows API and only compiles there by accident
/// when <process.h> arrives transitively (MSVC deprecation C4996).
long long currentProcessId()
{
  return static_cast<long long>( sicnu::portable::pid() );
}

/// Block file name: content-keyed, fixed layout
/// "<basis-hash>.<blockIndex>.blk".
std::string blockFileName( const std::string &basisHash, std::uint64_t blockIndex )
{
  return basisHash + "." + std::to_string( blockIndex ) + ".blk";
}

/// Serialized block: magic | blockIndex | dataLen | sha256(key||data) | data.
std::vector<unsigned char> serializeBlock( const std::string &basisHash, std::uint64_t blockIndex,
                                           const unsigned char *data, std::size_t size )
{
  sicnu::digest::Sha256 integrity;
  integrity.update( basisHash );
  integrity.update( std::to_string( blockIndex ) );
  integrity.update( data, size );

  std::vector<unsigned char> out;
  out.reserve( 4 + 8 + 8 + 32 + size );
  const auto appendU64 = [ &out ]( std::uint64_t value ) {
    for ( int shift = 56; shift >= 0; shift -= 8 )
      out.push_back( static_cast<unsigned char>( ( value >> shift ) & 0xFF ) );
  };
  out.insert( out.end(), kBlockMagic, kBlockMagic + 4 );
  appendU64( blockIndex );
  appendU64( static_cast<std::uint64_t>( size ) );
  const std::vector<unsigned char> digest = integrity.finalize();
  out.insert( out.end(), digest.begin(), digest.end() );
  out.insert( out.end(), data, data + size );
  return out;
}

struct ParsedBlock
{
  bool ok = false;
  std::uint64_t blockIndex = 0;
  std::size_t dataSize = 0;
  std::vector<unsigned char> data;
};

ParsedBlock parseBlock( const std::string &basisHash, const std::vector<unsigned char> &raw )
{
  ParsedBlock parsed;
  if ( raw.size() < 4 + 8 + 8 + 32 )
    return parsed;
  if ( std::memcmp( raw.data(), kBlockMagic, 4 ) != 0 )
    return parsed;
  const auto readU64 = [ &raw ]( std::size_t offset ) {
    std::uint64_t value = 0;
    for ( std::size_t i = 0; i < 8; ++i )
      value = ( value << 8 ) | raw[offset + i];
    return value;
  };
  parsed.blockIndex = readU64( 4 );
  parsed.dataSize = static_cast<std::size_t>( readU64( 12 ) );
  if ( parsed.dataSize == 0 || raw.size() != 4 + 8 + 8 + 32 + parsed.dataSize )
    return parsed;

  // Integrity: the stored digest must recompute over (basis, index, data).
  const unsigned char *storedDigest = raw.data() + 20;
  const unsigned char *data = raw.data() + 4 + 8 + 8 + 32;
  sicnu::digest::Sha256 integrity;
  integrity.update( basisHash );
  integrity.update( std::to_string( parsed.blockIndex ) );
  integrity.update( data, parsed.dataSize );
  const std::vector<unsigned char> computed = integrity.finalize();
  if ( std::memcmp( storedDigest, computed.data(), 32 ) != 0 )
    return parsed;

  parsed.data.assign( data, data + parsed.dataSize );
  parsed.ok = true;
  return parsed;
}

void fsyncPath( const fs::path &path )
{
  // Best-effort flush through platform/portable.h — the repo's single
  // authority for the fsync/FlushFileBuffers branches (this file used to
  // hand-roll a second copy, with the O_RDONLY fsync spelling the XSI-strict
  // lane refuses; syncFileUtf8 opens O_WRONLY and fails the block publish
  // path exactly where the atomic lane would).
  (void)sicnu::portable::syncFileUtf8( sicnu::portable::pathToUtf8( path ) );
}

/// LRU (mtime) eviction under the byte cap. Bounded walk: a pathological
/// directory beyond the entry cap is trimmed by age ordering of what the
/// walk saw — never an unbounded scan.
void evictUnderCap( DiskState &state, std::uint64_t &bytesOnDiskOut )
{
  std::error_code ec;
  std::vector<std::pair<std::uint64_t, fs::path>> entries; // (mtime ticks, path)
  std::uint64_t total = 0;
  std::size_t scanned = 0;
  for ( const fs::directory_entry &entry : fs::directory_iterator( sicnu::portable::pathFromUtf8( state.directory ), ec ) )
  {
    if ( ec )
      break;
    if ( ++scanned > kEvictionScanEntryCap )
      break;
    if ( !entry.is_regular_file( ec ) || ec )
      continue;
    const std::string name = [&] {
      const std::u8string u8 = entry.path().filename().u8string();
      return std::string( u8.begin(), u8.end() );
    }();
    // 9.0 review: abandoned ".tmp" files (a crash mid-put) are eviction
    // candidates too — otherwise they leak forever.
    const bool isBlock = name.size() >= 6 && name.substr( name.size() - 4 ) == ".blk";
    const bool isTemp = name.size() > 4 && name.substr( name.size() - 4 ) == ".tmp";
    if ( !isBlock && !isTemp )
      continue;
    const std::uintmax_t size = entry.file_size( ec );
    if ( ec )
      continue; // unreadable entry: exclude from accounting, never wrap total
    total += size;
    entries.emplace_back( entry.last_write_time( ec ).time_since_epoch().count(), entry.path() );
  }
  if ( total <= state.maxBytes )
  {
    bytesOnDiskOut = total;
    return;
  }
  std::sort( entries.begin(), entries.end(),
             []( const auto &a, const auto &b ) { return a.first < b.first; } ); // oldest first
  for ( const auto &[ mtime, path ] : entries )
  {
    if ( total <= state.maxBytes )
      break;
    std::error_code removeEc;
    const std::uintmax_t size = fs::file_size( path, removeEc );
    if ( fs::remove( path, removeEc ) && !removeEc )
    {
      total = total > size ? total - size : 0;
      state.stats.evictions += 1;
    }
  }
  bytesOnDiskOut = total;
}

} // namespace

Json::Value RangeDiskCacheStats::toJson() const
{
  Json::Value json;
  json["hits"] = static_cast<Json::UInt64>( hits );
  json["puts"] = static_cast<Json::UInt64>( puts );
  json["corrupt"] = static_cast<Json::UInt64>( corrupt );
  json["evictions"] = static_cast<Json::UInt64>( evictions );
  json["bytes_stored"] = static_cast<Json::UInt64>( bytesStored );
  return json;
}

void RangeDiskBlockStore::configure( const std::string &directory, std::uint64_t maxBytes )
{
  DiskState &state = disk();
  std::lock_guard<std::mutex> lock( state.mutex );
  state.directory = directory;
  state.maxBytes = maxBytes;
  state.enabled = !directory.empty();
  state.stats = RangeDiskCacheStats{};
  state.approxBytes = 0; // never carry put-accounting across reconfigure
  if ( state.enabled )
  {
    std::error_code ec;
    fs::create_directories( sicnu::portable::pathFromUtf8( directory ), ec );
    // An unusable directory disables the layer (an optimization, never a
    // correctness gate): reads/writes become honest no-op misses.
    state.enabled = !ec || fs::is_directory( sicnu::portable::pathFromUtf8( directory ) );
    if ( state.enabled )
    {
      // Recount existing .blk files so approxBytes matches the directory we
      // just attached (a prior configure/put cycle must not drift forever).
      std::uint64_t bytesOnDisk = 0;
      for ( const fs::directory_entry &entry :
            fs::directory_iterator( sicnu::portable::pathFromUtf8( directory ), ec ) )
      {
        if ( ec )
          break;
        const std::string name = sicnu::portable::pathToUtf8( entry.path().filename() );
        if ( name.size() >= 4 && name.substr( name.size() - 4 ) == ".blk" )
        {
          std::error_code sizeEc;
          const auto sz = entry.file_size( sizeEc );
          if ( !sizeEc )
            bytesOnDisk += static_cast<std::uint64_t>( sz );
        }
      }
      state.approxBytes = bytesOnDisk;
      state.stats.bytesStored = bytesOnDisk;
    }
  }
}

bool RangeDiskBlockStore::enabled()
{
  DiskState &state = disk();
  std::lock_guard<std::mutex> lock( state.mutex );
  return state.enabled;
}

void RangeDiskBlockStore::clear()
{
  DiskState &state = disk();
  std::lock_guard<std::mutex> lock( state.mutex );
  if ( !state.enabled )
    return;
  std::error_code ec;
  for ( fs::directory_iterator it( sicnu::portable::pathFromUtf8( state.directory ), ec ), end;
        !ec && it != end; it.increment( ec ) )
  {
    const std::string name = [&] {
      const std::u8string u8 = it->path().filename().u8string();
      return std::string( u8.begin(), u8.end() );
    }();
    // Drop blocks AND abandoned ".tmp" files (a crash mid-put).
    const bool isBlock = name.size() >= 6 && name.substr( name.size() - 4 ) == ".blk";
    const bool isTemp = name.size() > 4 && name.substr( name.size() - 4 ) == ".tmp";
    if ( isBlock || isTemp )
    {
      // A single failed unlink must not abort clearing the rest: iteration
      // and removal use SEPARATE error codes (#1941).
      std::error_code removeEc;
      fs::remove( it->path(), removeEc );
    }
  }
  state.stats = RangeDiskCacheStats{};
  state.approxBytes = 0;
}

RangeDiskCacheStats RangeDiskBlockStore::stats()
{
  DiskState &state = disk();
  std::lock_guard<std::mutex> lock( state.mutex );
  return state.stats;
}

std::string RangeDiskBlockStore::identityBasis( const std::string &requestUrl, bool hasStrongEtag,
                                                const std::string &etag, bool hasSize,
                                                std::uint64_t sizeBytes,
                                                const std::string &lastModified,
                                                std::uint64_t blockSize,
                                                const std::string &credentialContext )
{
  // Strong ETag only (byte-level provability). Size + Last-Modified is NOT
  // accepted for the disk layer (#1228 / #1186): HTTP Last-Modified is
  // second-resolution, so a same-second same-size rewrite would keep serving
  // the previous object's bytes under the old basis. Unprovable identity
  // never masquerades as disk-cacheable. (hasSize/sizeBytes/lastModified
  // retained in the signature for call-site stability; unused.)
  (void) hasSize;
  (void) sizeBytes;
  (void) lastModified;
  if ( hasStrongEtag && !etag.empty() )
    // X-EN-06-F10: the credential window is part of the on-disk identity —
    // an origin may serve different bytes under one strong ETag to two
    // principals; without the context both windows would share disk blocks.
    return "etag\n" + requestUrl + "\n" + etag + "\nbs=" + std::to_string( blockSize ) +
           "\ncc=" + credentialContext;
  return std::string();
}

bool RangeDiskBlockStore::readBlock( const std::string &basis, std::uint64_t blockIndex,
                                     std::vector<unsigned char> &outData )
{
  DiskState &state = disk();
  if ( basis.empty() )
    return false;
  {
    std::lock_guard<std::mutex> lock( state.mutex );
    if ( !state.enabled )
      return false;
  }
  std::string directory;
  {
    std::lock_guard<std::mutex> lock( state.mutex );
    directory = state.directory; // configure() may reassign it concurrently
  }
  const std::string basisHash = sicnu::digest::sha256Hex( basis );
  // Path values stay UTF-8 bytes by repo convention: pathToUtf8 (never
  // fs::path::string(), which re-encodes into the Windows ANSI code page),
  // and the C file API goes through fileOpenUtf8 so the open widens back to
  // the same file on Windows.
  const std::string path = sicnu::portable::pathToUtf8(
    sicnu::portable::pathFromUtf8( directory ) / blockFileName( basisHash, blockIndex ) );

  // Read OUTSIDE every lock: open/read is the slow part and the file layout
  // is immutable once published under its final name.
  std::FILE *file = sicnu::portable::fileOpenUtf8( path, "rb" );
  if ( !file )
    return false;
  // One cache block. The default budget is 64 MiB and a single block is
  // far smaller; a planted multi-GB .blk used to be allocated in full
  // before parseBlock could reject it (#1941). Size is taken before the
  // read so the allocation is bounded even when the file is not a block.
  constexpr std::uint64_t kMaxDiskBlockFileBytes = 64ull * 1024 * 1024;
  std::error_code sizeEc;
  const auto fileBytes = fs::file_size( sicnu::portable::pathFromUtf8( path ), sizeEc );
  if ( sizeEc || fileBytes > kMaxDiskBlockFileBytes )
  {
    std::fclose( file );
    return false;
  }
  std::vector<unsigned char> raw( static_cast<std::size_t>( fileBytes ) );
  if ( !raw.empty() )
  {
    const std::size_t got = std::fread( raw.data(), 1, raw.size(), file );
    if ( got != raw.size() )
    {
      std::fclose( file );
      return false;
    }
  }
  std::fclose( file );

  const ParsedBlock parsed = parseBlock( basisHash, raw );
  if ( !parsed.ok )
  {
    // Corrupt or torn: refuse and unlink. A miss, never wrong bytes.
    std::lock_guard<std::mutex> lock( state.mutex );
    state.stats.corrupt += 1;
    std::error_code ec;
    fs::remove( sicnu::portable::pathFromUtf8( path ), ec );
    return false;
  }
  if ( parsed.blockIndex != blockIndex )
  {
    std::lock_guard<std::mutex> lock( state.mutex );
    state.stats.corrupt += 1;
    return false;
  }
  outData = std::move( parsed.data );
  // Refresh mtime on read so LRU eviction sees true recency (a never-touched
  // hit would otherwise look as cold as its publish time forever).
  {
    std::error_code touchEc;
    fs::last_write_time( sicnu::portable::pathFromUtf8( path ), fs::file_time_type::clock::now(), touchEc );
  }
  {
    std::lock_guard<std::mutex> lock( state.mutex );
    state.stats.hits += 1;
  }
  return true;
}

// R6 exemption note: this is a CACHE lane (loss degrades to a miss, never to
// lost user state), with a deliberate 9.0 lock-scope design (I/O outside the
// accounting lock) and its own digest format. It does NOT migrate to the
// platform::sidecar authority; state sidecars (JSON metadata, indexes,
// checkpoints) do.
void RangeDiskBlockStore::putBlock( const std::string &basis, std::uint64_t blockIndex,
                                    const unsigned char *data, std::size_t size )
{
  DiskState &state = disk();
  if ( basis.empty() || size == 0 )
    return;

  // Name allocation + accounting snapshot under the lock only (9.0 review:
  // the file write/fsync/rename happen OUTSIDE — the old version serialized
  // every resource's disk publish behind one thread's I/O plus a full
  // directory walk per put).
  std::string tempPath;
  std::string finalPath;
  {
    std::lock_guard<std::mutex> lock( state.mutex );
    if ( !state.enabled )
      return;
    const std::string basisHash = sicnu::digest::sha256Hex( basis );
    const std::string finalName = blockFileName( basisHash, blockIndex );
    const fs::path directory = sicnu::portable::pathFromUtf8( state.directory );
    const std::string unique = std::to_string( currentProcessId() ) + "." +
                               std::to_string( state.tempCounter.fetch_add( 1 ) );
    // UTF-8 bytes out (never .string()'s ACP re-encode), UTF-8 bytes back in
    // at the fopen below — the same file on every platform.
    tempPath = sicnu::portable::pathToUtf8( directory / sicnu::portable::pathFromUtf8( finalName + "." + unique + ".tmp" ) );
    finalPath = sicnu::portable::pathToUtf8( directory / sicnu::portable::pathFromUtf8( finalName ) );
  }

  const std::string basisHash = sicnu::digest::sha256Hex( basis ); // recomputed: cheap vs. shared state
  const std::vector<unsigned char> serialized = serializeBlock( basisHash, blockIndex, data, size );

  std::FILE *file = sicnu::portable::fileOpenUtf8( tempPath, "wb" );
  if ( !file )
    return; // optimization layer: unusable disk degrades to misses
  const std::size_t written = std::fwrite( serialized.data(), 1, serialized.size(), file );
  std::fclose( file );
  if ( written != serialized.size() )
  {
    std::error_code ec;
    fs::remove( sicnu::portable::pathFromUtf8( tempPath ), ec );
    return;
  }
  fsyncPath( sicnu::portable::pathFromUtf8( tempPath ) );
  // Re-put of the same block index replaces the file: subtract the old size
  // before adding the new one so approxBytes cannot drift upward forever.
  std::uint64_t replacedBytes = 0;
  {
    std::error_code sizeEc;
    if ( fs::exists( sicnu::portable::pathFromUtf8( finalPath ), sizeEc ) && !sizeEc )
    {
      const auto oldSize = fs::file_size( sicnu::portable::pathFromUtf8( finalPath ), sizeEc );
      if ( !sizeEc )
        replacedBytes = static_cast<std::uint64_t>( oldSize );
    }
  }
  std::error_code ec;
  fs::rename( sicnu::portable::pathFromUtf8( tempPath ), sicnu::portable::pathFromUtf8( finalPath ), ec );
  if ( ec )
  {
    fs::remove( sicnu::portable::pathFromUtf8( tempPath ), ec );
    return;
  }

  {
    std::lock_guard<std::mutex> lock( state.mutex );
    state.stats.puts += 1;
    if ( replacedBytes > 0 )
    {
      if ( state.approxBytes >= replacedBytes )
        state.approxBytes -= replacedBytes;
      else
        state.approxBytes = 0;
    }
    state.approxBytes += serialized.size();
    // Full directory walk only when the put-accounted estimate says we are
    // over the cap — amortized instead of per-put.
    if ( state.approxBytes > state.maxBytes )
    {
      std::uint64_t bytesOnDisk = 0;
      evictUnderCap( state, bytesOnDisk );
      state.stats.bytesStored = bytesOnDisk;
      state.approxBytes = bytesOnDisk;
    }
    else
    {
      state.stats.bytesStored = state.approxBytes;
    }
  }
}

} // namespace sicnu::geo
