#include "processing/framework/output_export.h"

#include "platform/digest.h"

#include "gdal.h"

#include "geospatial/common.h"
#include "geospatial/cog/cog_presets.h"
#include "geospatial/cog/cog_validator.h"
#include "geospatial/convert/raster_convert.h"
#include "geospatial/raster/raster_reader.h"
#include "geospatial/stac/publish/stac_item_writer.h"
#include "platform/portable.h"
#include "processing/framework/output_retention.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iomanip>
#include <json/json.h>
#include <optional>
#include <set>
#include <sstream>
#include <vector>

#include "platform/jsonio.h"
#include <set>
#include <thread>
#include <vector>

namespace sicnu::outputs
{

namespace fs = std::filesystem;

namespace
{

const bool kStacArchiveVerifierRegistered = []() {
    sicnu::geo::registerStacArchiveColdCopyVerifier(
        []( const ArchiveLedger &ledger,
            const std::string &executionId,
            const std::string &assetId,
            std::string &errorOut ) -> bool {
            const std::optional<ArchiveLedgerEntry> archivedEntry =
                findArchiveEntry( ledger, executionId, assetId );
            if ( !archivedEntry )
            {
                errorOut = "archived record has no ledger entry — cold copy unresolvable";
                return false;
            }
            const ColdCopyStatus cold = verifyColdCopy( ledger, *archivedEntry );
            if ( !cold.present || !cold.verified )
            {
                errorOut = "archived source failed verification: " + cold.error;
                return false;
            }
            return true;
        } );
    return true;
}();

} // namespace

namespace
{

constexpr const char *kManifestSchema = "sicnu.output-manifest/1";
constexpr size_t kShaChunkSize = 64 * 1024;

// GOAL phase-4 conversion budgets (autonomy defaults 7): one file conversion
// may not exceed 2 GiB of source or 120 s of wall clock — Native export
// stays the escape hatch for legitimately huge rasters.
constexpr long long kMaxConvertSourceBytes = 2LL * 1024 * 1024 * 1024;
constexpr int kConvertTimeoutSeconds = 120;

/// Cooperative-cancel watchdog for one conversion: at the budget it flips
/// `timedOut` (which is the ConvertProgress cancelFlag). The destructor sets
/// `done` first, so the worker returns within a poll tick and EVERY exit
/// path (typed refusal, exception, success) joins it — no detached threads.
struct ConvertWatchdog
{
    std::atomic<bool> done{ false };
    std::atomic<bool> timedOut{ false };
    std::thread worker;

    ConvertWatchdog()
    {
        worker = std::thread( [this]
        {
            for ( int waited = 0; waited < kConvertTimeoutSeconds; ++waited )
            {
                if ( done.load() )
                    return;
                std::this_thread::sleep_for( std::chrono::seconds( 1 ) );
            }
            timedOut.store( true );
        } );
    }
    ~ConvertWatchdog()
    {
        done.store( true );
        if ( worker.joinable() )
            worker.join();
    }
    ConvertWatchdog( const ConvertWatchdog & ) = delete;
    ConvertWatchdog &operator=( const ConvertWatchdog & ) = delete;
};

/// True when `child` equals or lives below directory `parent` (both paths
/// already weakly canonical). Lexicographic component-wise comparison.
bool canonicalContains( const fs::path &parent, const fs::path &child )
{
  if ( parent == child )
    return true;
  auto pIt = parent.begin();
  auto cIt = child.begin();
  for ( ; pIt != parent.end(); ++pIt, ++cIt )
  {
    if ( cIt == child.end() || *pIt != *cIt )
      return false;
  }
  return true;
}

/// True when any existing component of `path` (deepest first) is a symlink
/// whose target does not resolve. std::filesystem::weakly_canonical folds
/// such components lexically into the non-existent tail, so a dangling
/// `link/out` destination would otherwise slip past the overlap check and
/// only fail late at rename time.
bool hasDanglingSymlinkComponent( const fs::path &path )
{
  std::error_code walkEc;
  fs::path head = path;
  while ( !head.empty() && head != head.root_path() )
  {
    if ( fs::is_symlink( head, walkEc ) )
    {
      if ( walkEc )
        return true;
      const fs::path target = fs::read_symlink( head, walkEc );
      if ( walkEc )
        return true;
      const fs::path resolved = target.is_absolute() ? target : head.parent_path() / target;
      if ( !fs::exists( resolved, walkEc ) || walkEc )
        return true;
      return false; // a resolving symlink is safe — the canonical pass handles it
    }
    if ( fs::exists( head, walkEc ) )
      return false; // deepest existing component reached: no dangling link below it
    if ( walkEc )
      return true;
    head = head.parent_path();
  }
  return false;
}

std::string uniqueSuffix()
{
  // Portable uniqueness: monotonic counter + thread id hash + steady clock.
  static std::atomic<long long> counter{ 0 };
  const auto now = std::chrono::steady_clock::now().time_since_epoch().count();
  const auto tid = std::hash<std::thread::id>{}( std::this_thread::get_id() );
  return std::to_string( counter.fetch_add( 1 ) ) + "-" + std::to_string( tid ) + "-" + std::to_string( now );
}

/// EN-06-F06: collision keys are CASE-FOLDED — on Windows (and any
/// case-insensitive filesystem) `a.tif` and `A.tif` are one name, and a
/// case-sensitive set let the second export silently overwrite the first.
/// ASCII-only fold: file names here are the caller's bytes; the fold is a
/// collision heuristic, not a locale operation.
std::string foldNameKey( const std::string &name )
{
  std::string folded = name;
  for ( char &c : folded )
  {
    const unsigned char u = static_cast<unsigned char>( c );
    if ( u >= 'A' && u <= 'Z' )
      c = static_cast<char>( u - 'A' + 'a' );
  }
  return folded;
}

/// Reserve @p name in the (case-folded) used-names set; false when the name
/// — under any casing — is already taken. The ORIGINAL bytes stay in the
/// returned file name; only the key is folded.
bool reserveName( std::set<std::string> &usedNames, const std::string &name )
{
  return usedNames.insert( foldNameKey( name ) ).second;
}

/// File name inside the export: base name of the source, disambiguated with
/// the assetId when two records collide on one name. Traversal-safe: the
/// result is a single path component — "." / ".." / separators never pass.
/// Never the literal `manifest.json`: that name is the published manifest,
/// and writing it would truncate a staged artifact that used the same name.
std::string exportFileNameFor( const OutputRecord &record, std::set<std::string> &usedNames )
{
  std::string name = sicnu::portable::pathToUtf8( sicnu::portable::pathFromUtf8( record.path ).filename() );
  if ( name.empty() || name == "." || name == ".." ||
       name.find( '/' ) != std::string::npos || name.find( '\\' ) != std::string::npos )
    name = record.assetId + ".bin";
  // Reserve the manifest document name so the collision path below renames
  // the artifact. The manifest itself is written later as manifest.json and
  // records this disambiguated file name.
  if ( name == "manifest.json" )
    usedNames.insert( name );
  if ( !reserveName( usedNames, name ) )
  {
    const size_t dot = name.rfind( '.' );
    const std::string stem = dot == std::string::npos ? name : name.substr( 0, dot );
    const std::string ext = dot == std::string::npos ? std::string() : name.substr( dot );
    name = record.assetId + "-" + stem + ext;
    // UUID-asset collisions are practically impossible; still, keep the
    // loop bounded instead of silently writing one file over another.
    int attempt = 1;
    while ( ( name == "manifest.json" || !reserveName( usedNames, name ) ) && attempt < 100 )
      name = record.assetId + "-" + stem + "-" + std::to_string( attempt++ ) + ext;
  }
  return name;
}

} // namespace

std::string exportStatusToString( ExportStatus status )
{
  switch ( status )
  {
    case ExportStatus::Success:
      return "EXPORT_OK";
    case ExportStatus::Partial:
      return "EXPORT_PARTIAL";
    case ExportStatus::TooLarge:
      return "EXPORT_TOO_LARGE";
    case ExportStatus::InvalidDestination:
      return "EXPORT_DEST_INVALID";
    case ExportStatus::SplitFormatConflict:
      return "EXPORT_SPLIT_FORMAT_CONFLICT";
    case ExportStatus::IoError:
      return "EXPORT_IO_ERROR";
  }
  return "EXPORT_IO_ERROR";
}

std::optional<ExportFormat> exportFormatFromString( const std::string &text )
{
  std::string lowered;
  lowered.reserve( text.size() );
  for ( const char c : text )
    lowered.push_back( static_cast<char>( std::tolower( static_cast<unsigned char>( c ) ) ) );
  if ( lowered == "native" )
    return ExportFormat::Native;
  if ( lowered == "cog" )
    return ExportFormat::Cog;
  if ( lowered == "pngw" )
    return ExportFormat::Pngw;
  if ( lowered == "kmz" )
    return ExportFormat::Kmz;
  return std::nullopt;
}

std::string exportFormatToString( ExportFormat format )
{
  switch ( format )
  {
    case ExportFormat::Native:
      return "native";
    case ExportFormat::Cog:
      return "cog";
    case ExportFormat::Pngw:
      return "pngw";
    case ExportFormat::Kmz:
      return "kmz";
  }
  return "native";
}

bool gdalDriverAvailable( const std::string &driverName )
{
  // GDAL 3.x registers the built-in drivers on first use; the explicit
  // one-time register keeps the probe honest even in bare test binaries.
  static const bool registered = [] {
    GDALAllRegister();
    return true;
  }();
  ( void ) registered;
  return GDALGetDriverByName( driverName.c_str() ) != nullptr;
}

// ---------------------------------------------------------------------------
// SHA-256 (FIPS 180-4) — via the repository's single implementation
// (platform/digest, ADR 0218). The compact local context this file used to
// carry is retired; the file-local helpers keep their names and semantics.
// ---------------------------------------------------------------------------

std::string sha256HexBytes( const char *data, size_t length )
{
  return sicnu::digest::sha256Hex( data, length );
}

std::string sha256HexFile( const std::string &path )
{
  // #2766: path is UTF-8 — a bare ifstream decodes it through the ANSI code
  // page on Windows and the digest comes back empty for every non-ASCII
  // cold-copy path.
  std::ifstream in( sicnu::portable::pathFromUtf8( path ), std::ios::binary );
  if ( !in )
    return {};
  sicnu::digest::Sha256 hash;
  std::vector<char> chunk( kShaChunkSize );
  while ( in.good() )
  {
    in.read( chunk.data(), static_cast<std::streamsize>( chunk.size() ) );
    const size_t got = static_cast<size_t>( in.gcount() );
    if ( got > 0 )
      hash.update( chunk.data(), got );
  }
  return in.eof() ? hash.finalizeHex() : std::string();
}

// ---------------------------------------------------------------------------
// Manifest
// ---------------------------------------------------------------------------

namespace
{

/// Typed string getter — jsoncpp's typed accessors throw Json::LogicError on
/// a type mismatch, and manifests are untrusted input (verify must answer
/// "malformed", not crash).
bool jsonString( const Json::Value &parent, const char *key, std::string &out )
{
  const Json::Value &value = parent[key];
  if ( !value.isString() )
    return false;
  out = value.asString();
  return true;
}

bool jsonInt64( const Json::Value &parent, const char *key, long long &out )
{
  const Json::Value &value = parent[key];
  if ( !value.isNumeric() )
    return false;
  out = value.asInt64();
  return true;
}

} // namespace

std::optional<Manifest> parseManifestJson( const std::string &jsonText )
{
  Json::Value root;
  // Export manifests round-trip through the filesystem: depth-pin the parse
  // so a corrupted or hand-edited manifest fails closed instead of
  // overflowing the parser stack (#2315).
  if ( !sicnu::jsonio::parseBounded( jsonText, root, nullptr, 128, 8 * 1024 * 1024 ) || !root.isObject() )
    return std::nullopt;
  Manifest manifest;
  if ( !jsonString( root, "schema", manifest.schema ) || manifest.schema != kManifestSchema )
    return std::nullopt;
  if ( !jsonString( root, "destination", manifest.destination ) )
    return std::nullopt;
  const Json::Value &entries = root["entries"];
  if ( !entries.isArray() )
    return std::nullopt;
  for ( const Json::Value &entry : entries )
  {
    if ( !entry.isObject() )
      return std::nullopt;
    ManifestEntry parsed;
    if ( !jsonString( entry, "assetId", parsed.assetId ) ||
         !jsonString( entry, "executionId", parsed.executionId ) ||
         !jsonString( entry, "file", parsed.file ) ||
         !jsonString( entry, "sourcePath", parsed.sourcePath ) ||
         !jsonInt64( entry, "bytes", parsed.bytes ) ||
         !jsonString( entry, "sha256", parsed.sha256 ) ||
         !jsonString( entry, "status", parsed.status ) )
      return std::nullopt;
    // format is optional in older manifests; absent means native.
    parsed.format = entry.isMember( "format" ) && entry["format"].isString()
                        ? entry["format"].asString()
                        : std::string();
    manifest.entries.push_back( parsed );
  }
  const Json::Value &summary = root["summary"];
  if ( summary.isObject() )
  {
    long long value = 0;
    if ( !jsonInt64( summary, "total", value ) )
      return std::nullopt;
    manifest.summary.total = static_cast<int>( value );
    if ( !jsonInt64( summary, "copied", value ) )
      return std::nullopt;
    manifest.summary.copied = static_cast<int>( value );
    if ( !jsonInt64( summary, "missing", value ) )
      return std::nullopt;
    manifest.summary.missing = static_cast<int>( value );
    if ( !jsonInt64( summary, "bytes", manifest.summary.bytes ) )
      return std::nullopt;
  }
  return manifest;
}

// ---------------------------------------------------------------------------
// Phase-2 (WP C): split volumes + resume
// ---------------------------------------------------------------------------

namespace
{

constexpr const char *kSplitManifestSchema = "sicnu.output-split-manifest/1";

/// Lowercase hex SHA-256 of `length` bytes of `path` starting at `offset`
/// (streamed); empty string when the file cannot be read that far.
std::string sha256HexSourceRange( const std::string &path, long long offset, long long length )
{
  if ( length < 0 || offset < 0 )
    return {};
  // #2766: UTF-8 boundary — see sha256HexFile.
  std::ifstream in( sicnu::portable::pathFromUtf8( path ), std::ios::binary );
  if ( !in )
    return {};
  in.seekg( offset, std::ios::beg );
  if ( !in )
    return {};
  sicnu::digest::Sha256 hash;
  std::vector<char> chunk( 64 * 1024 );
  long long remaining = length;
  while ( remaining > 0 )
  {
    const auto want = static_cast<std::streamsize>( std::min<long long>( remaining, chunk.size() ) );
    in.read( chunk.data(), want );
    const std::streamsize got = in.gcount();
    if ( got <= 0 )
      return {}; // shorter than requested — refuse rather than hash less
    hash.update( chunk.data(), static_cast<size_t>( got ) );
    remaining -= got;
  }
  return hash.finalizeHex();
}

/// Streams source bytes [offset, offset+length) into `dest` (truncate or
/// append). Returns an empty string on success, an I/O description otherwise.
std::string copySourceRange( const fs::path &source, long long offset, long long length,
                             const fs::path &dest, bool append )
{
  std::ifstream in( source, std::ios::binary );
  if ( !in )
    return "cannot open source: " + source.string();
  in.seekg( offset, std::ios::beg );
  if ( !in )
    return "cannot seek source: " + source.string();
  std::ofstream out( dest, std::ios::binary | ( append ? std::ios::app : std::ios::trunc ) );
  if ( !out )
    return "cannot open volume: " + dest.string();
  std::vector<char> chunk( 1024 * 1024 );
  long long remaining = length;
  while ( remaining > 0 )
  {
    const auto want = static_cast<std::streamsize>( std::min<long long>( remaining, chunk.size() ) );
    in.read( chunk.data(), want );
    const std::streamsize got = in.gcount();
    if ( got <= 0 )
      return "source ended early (grew/truncated during export): " + source.string();
    out.write( chunk.data(), got );
    if ( !out )
      return "volume write failed: " + dest.string();
    remaining -= got;
  }
  out.flush();
  if ( !out )
    return "volume write failed: " + dest.string();
  return {};
}

std::string volumeName( const std::string &fileName, int index )
{
  char suffix[32];
  std::snprintf( suffix, sizeof( suffix ), ".part%02d", index );
  return fileName + suffix;
}

struct SplitWriteOutcome
{
  bool ok = false;
  bool cancelled = false;
  std::string error;
  std::string volumeManifestName;
  int volumes = 0;
  long long bytes = 0;
  int resumed = 0;
  int rejected = 0;
  std::vector<std::string> notes;
};

/// Writes one artifact as split volumes under `staging`, resume-aware:
/// complete volumes are validated (size + sha256 of the SAME source prefix)
/// and reused; a mismatched volume restarts and is reported as
/// "resume-rejected"; `shouldStop` is honoured between volumes (volumes are
/// atomic). Writes `<fileName>.manifest.json` on completion.
SplitWriteOutcome writeSplitArtifact( const fs::path &sourcePath, long long sourceSize,
                                      const fs::path &staging, const std::string &fileName,
                                      long long partSize, bool resume,
                                      const std::function<bool()> &shouldStop )
{
  SplitWriteOutcome outcome;
  outcome.bytes = sourceSize;
  outcome.volumeManifestName = fileName + ".manifest.json";
  const long long partCount = std::max( 1LL, ( sourceSize + partSize - 1 ) / partSize );
  // Volume-index bound: the manifest parser (and every downstream consumer)
  // reads part.index as int and caps it at 100000 — a pathological split
  // size would explode the volume count and the ordinal space, so refuse
  // that artifact honestly instead.
  if ( partCount > 100000 )
  {
    outcome.error = "split size too small: would create more than 100000 volumes";
    return outcome;
  }

  Json::Value parts( Json::arrayValue );
  for ( long long i = 0; i < partCount; ++i )
  {
    if ( shouldStop && shouldStop() )
    {
      outcome.cancelled = true;
      outcome.error = "cancelled";
      return outcome;
    }
    const int index = static_cast<int>( i + 1 );
    const long long offset = i * partSize;
    const long long expected = std::min( partSize, sourceSize - offset );
    const std::string name = volumeName( fileName, index );
    const fs::path partPath = staging / name;

    std::error_code partEc;
    // NOTE: this toolchain's is_regular_file(path, ec) reports ENOENT
    // through ec for a MISSING path — existence is checked first and that
    // specific code cleared, so "not written yet" never reads as failure.
    const fs::file_status partStatus = fs::symlink_status( partPath, partEc );
    if ( partEc == std::errc::no_such_file_or_directory )
      partEc.clear();
    if ( partEc )
    {
      outcome.error = "volume stat failed: " + partEc.message();
      return outcome;
    }
    long long existing = 0;
    if ( resume && fs::is_regular_file( partStatus ) )
    {
      existing = static_cast<long long>( fs::file_size( partPath, partEc ) );
      if ( partEc )
      {
        outcome.error = "volume stat failed: " + partEc.message();
        return outcome;
      }
    }

    bool reused = false;
    if ( resume && existing > 0 && existing <= expected )
    {
      // The written prefix must equal the source prefix byte-for-byte:
      // compare digests of the SAME source range against the part file.
      const std::string partDigest = sha256HexFile( sicnu::portable::pathToUtf8( partPath ) );
      const std::string sourceDigest = sha256HexSourceRange( sicnu::portable::pathToUtf8( sourcePath ), offset, existing );
      if ( !sourceDigest.empty() && sourceDigest == partDigest )
      {
        if ( existing == expected )
        {
          // Whole volume already correct — reuse as-is.
          Json::Value part( Json::objectValue );
          part["index"] = index;
          part["file"] = name;
          part["bytes"] = static_cast<Json::Int64>( expected );
          part["sha256"] = partDigest;
          parts.append( part );
          outcome.resumed++;
          reused = true;
        }
        else
        {
          // Partial volume with a valid prefix: continue appending.
          const std::string copyError =
              copySourceRange( sourcePath, offset + existing, expected - existing, partPath, /*append=*/true );
          if ( !copyError.empty() )
          {
            outcome.error = copyError;
            return outcome;
          }
          const std::string digest = sha256HexFile( sicnu::portable::pathToUtf8( partPath ) );
          if ( digest.empty() )
          {
            outcome.error = "cannot hash volume: " + name;
            return outcome;
          }
          Json::Value part( Json::objectValue );
          part["index"] = index;
          part["file"] = name;
          part["bytes"] = static_cast<Json::Int64>( expected );
          part["sha256"] = digest;
          parts.append( part );
          outcome.resumed++;
          reused = true;
        }
      }
      else
      {
        // Mismatch: the retained bytes cannot be trusted — restart this
        // volume from the source (GOAL default 2: resume-rejected).
        outcome.rejected++;
        outcome.notes.push_back( "resume-rejected: " + name );
        std::error_code rmEc;
        fs::remove( partPath, rmEc );
      }
    }
    else if ( resume && existing > expected )
    {
      outcome.rejected++;
      outcome.notes.push_back( "resume-rejected: " + name + " (oversized)" );
      std::error_code rmEc;
      fs::remove( partPath, rmEc );
    }

    if ( reused )
      continue;

    const std::string copyError = copySourceRange( sourcePath, offset, expected, partPath, /*append=*/false );
    if ( !copyError.empty() )
    {
      outcome.error = copyError;
      return outcome;
    }
    const std::string digest = sha256HexFile( sicnu::portable::pathToUtf8( partPath ) );
    if ( digest.empty() )
    {
      outcome.error = "cannot hash volume: " + name;
      return outcome;
    }
    Json::Value part( Json::objectValue );
    part["index"] = index;
    part["file"] = name;
    part["bytes"] = static_cast<Json::Int64>( expected );
    part["sha256"] = digest;
    parts.append( part );
  }

  // Volume manifest (GOAL autonomy default 1: volume order, per-volume
  // sha256, total size).
  Json::Value manifest( Json::objectValue );
  manifest["schema"] = kSplitManifestSchema;
  manifest["name"] = fileName;
  manifest["totalBytes"] = static_cast<Json::Int64>( sourceSize );
  manifest["partSize"] = static_cast<Json::Int64>( partSize );
  manifest["parts"] = parts;
  {
    Json::StreamWriterBuilder builder;
    builder["indentation"] = "  ";
    std::ofstream out( staging / outcome.volumeManifestName, std::ios::binary | std::ios::trunc );
    if ( !out )
    {
      outcome.error = "cannot write volume manifest: " + outcome.volumeManifestName;
      return outcome;
    }
    out << Json::writeString( builder, manifest );
    out.flush();
    if ( !out )
    {
      outcome.error = "volume manifest write failed: " + outcome.volumeManifestName;
      return outcome;
    }
  }
  outcome.ok = true;
  outcome.volumes = static_cast<int>( partCount );
  return outcome;
}

} // namespace

std::optional<SplitManifest> parseSplitManifestJson( const std::string &jsonText )
{
  Json::Value root;
  if ( !sicnu::jsonio::parseBounded( jsonText, root, nullptr, 128, 8 * 1024 * 1024 ) || !root.isObject() )
    return std::nullopt;
  SplitManifest manifest;
  if ( !jsonString( root, "schema", manifest.schema ) || manifest.schema != kSplitManifestSchema )
    return std::nullopt;
  if ( !jsonString( root, "name", manifest.name ) )
    return std::nullopt;
  if ( !jsonInt64( root, "totalBytes", manifest.totalBytes ) ||
       !jsonInt64( root, "partSize", manifest.partSize ) )
    return std::nullopt;
  const Json::Value &parts = root["parts"];
  if ( !parts.isArray() || parts.empty() )
    return std::nullopt;
  for ( const Json::Value &part : parts )
  {
    if ( !part.isObject() )
      return std::nullopt;
    SplitManifestPart parsed;
    long long index = 0;
    if ( !jsonInt64( part, "index", index ) || index < 1 || index > 100000 )
      return std::nullopt;
    parsed.index = static_cast<int>( index );
    if ( !jsonString( part, "file", parsed.file ) || !jsonInt64( part, "bytes", parsed.bytes ) ||
         !jsonString( part, "sha256", parsed.sha256 ) )
      return std::nullopt;
    manifest.parts.push_back( parsed );
  }
  return manifest;
}

std::string verifyExportedTree( const std::string &manifestPath )
{
  std::ifstream in( sicnu::portable::pathFromUtf8( manifestPath ), std::ios::binary );
  if ( !in )
    return "manifest not readable: " + manifestPath;
  // EN-06-F12: parseBounded's 8MiB cap runs after the bytes are already in
  // memory. Refuse before the read.
  in.seekg( 0, std::ios::end );
  const std::streamoff manifestBytes = in.tellg();
  if ( manifestBytes < 0 || manifestBytes > 8 * 1024 * 1024 )
    return "manifest exceeds 8MiB cap: " + manifestPath;
  in.seekg( 0 );
  const std::string text( ( std::istreambuf_iterator<char>( in ) ), std::istreambuf_iterator<char>() );
  const auto manifest = parseManifestJson( text );
  if ( !manifest )
    return "manifest malformed or foreign schema";
  const fs::path root = sicnu::portable::pathFromUtf8( manifestPath ).parent_path();
  for ( const ManifestEntry &entry : manifest->entries )
  {
    if ( entry.status != "ok" )
      continue;
    // Manifests are untrusted input: `file` must be a bare filename — never
    // a path that escapes (or probes outside) the verified tree.
    if ( entry.file.empty() || entry.file == "." || entry.file == ".." ||
         entry.file.find( '/' ) != std::string::npos ||
         entry.file.find( '\\' ) != std::string::npos )
      return "unsafe manifest file name: " + entry.file;
    const fs::path file = root / sicnu::portable::pathFromUtf8( entry.file );
    std::error_code ec;
    if ( !fs::is_regular_file( file, ec ) )
      return "missing exported file: " + entry.file;
    // X-DATA-01-F11: a pngw export is only complete with its world file —
    // the manifest lists the PNG but the georeferencing rides the .pgw
    // companion; a deleted or tampered one must fail verification.
    if ( entry.format == "pngw" )
    {
      fs::path pgw = file;
      pgw.replace_extension( ".pgw" );
      if ( !fs::is_regular_file( pgw, ec ) )
        return "missing world file companion: " + sicnu::portable::pathToUtf8( pgw.filename() );
    }

    // Phase-2 (WP C): a split entry points at its volume manifest — verify
    // every volume (size + sha256) and that the volumes sum to the entry's
    // recorded artifact size.
    constexpr const char *kSplitSuffix = ".manifest.json";
    if ( entry.file.size() > std::strlen( kSplitSuffix ) &&
         entry.file.compare( entry.file.size() - std::strlen( kSplitSuffix ),
                             std::strlen( kSplitSuffix ), kSplitSuffix ) == 0 )
    {
      std::ifstream splitIn( file, std::ios::binary );
      if ( !splitIn )
        return "split manifest not readable: " + entry.file;
      // EN-06-F12: same pre-parse cap as the export manifest.
      splitIn.seekg( 0, std::ios::end );
      const std::streamoff splitBytes = splitIn.tellg();
      if ( splitBytes < 0 || splitBytes > 8 * 1024 * 1024 )
        return "split manifest exceeds 8MiB cap: " + entry.file;
      splitIn.seekg( 0 );
      const std::string splitText( ( std::istreambuf_iterator<char>( splitIn ) ),
                                   std::istreambuf_iterator<char>() );
      const auto split = parseSplitManifestJson( splitText );
      if ( !split )
        return "split manifest malformed or foreign schema: " + entry.file;
      long long sum = 0;
      std::set<std::string> seenParts;
      int expectedIndex = 1;
      for ( const SplitManifestPart &part : split->parts )
      {
        // Strict volume order + uniqueness: a crafted manifest that repeats
        // entries could otherwise reconcile its own sum.
        if ( part.index != expectedIndex )
          return "volume order invalid in " + entry.file;
        ++expectedIndex;
        if ( !seenParts.insert( part.file ).second )
          return "duplicate split volume in " + entry.file;
        if ( part.file.empty() || part.file == "." || part.file == ".." ||
             part.file.find( '/' ) != std::string::npos ||
             part.file.find( '\\' ) != std::string::npos )
          return "unsafe split volume name: " + part.file;
        const fs::path partPath = root / sicnu::portable::pathFromUtf8( part.file );
        if ( !fs::is_regular_file( partPath, ec ) )
          return "missing split volume: " + part.file;
        const long long partSize = static_cast<long long>( fs::file_size( partPath, ec ) );
        if ( ec || partSize != part.bytes )
          return "size mismatch for split volume " + part.file;
        const std::string partDigest = sha256HexFile( sicnu::portable::pathToUtf8( partPath ) );
        if ( partDigest.empty() || partDigest != part.sha256 )
          return "sha256 mismatch for split volume " + part.file;
        sum += part.bytes;
      }
      if ( sum != entry.bytes )
        return "split volumes do not sum to the recorded size: " + entry.file;
      continue;
    }

    const long long size = static_cast<long long>( fs::file_size( file, ec ) );
    if ( ec )
      return "stat failed: " + entry.file;
    if ( size != entry.bytes )
      return "size mismatch for " + entry.file;
    const std::string digest = sha256HexFile( sicnu::portable::pathToUtf8( file ) );
    if ( digest.empty() || digest != entry.sha256 )
      return "sha256 mismatch for " + entry.file;
  }
  return {};
}

// ---------------------------------------------------------------------------
// Export
// ---------------------------------------------------------------------------

namespace
{

/// Phase-4 (WP B): converts one STAGED source copy into the delivery
/// format. `sourceName` names the staged copy; returns the delivered file
/// name inside `staging` (raw copy removed) or std::nullopt with a typed
/// reason — never throws (raster_convert's GeoError is caught here). Pngw
/// also writes the 6-line world file beside the PNG; both Pngw and Kmz
/// require a CRS (GOAL phase-4 autonomy default 2) and refuse typed
/// otherwise. Conversion itself goes through the EXISTING kernels
/// (makeCog's sanctioned preset path / translateRaster); the delivered
/// file is atomically renamed into place, so a failed conversion leaves
/// the staging tree untouched except for removed intermediates.
std::optional<std::string> convertStagedCopy( const fs::path &staging,
                                              const std::string &sourceName,
                                              ExportFormat format,
                                              std::string *error )
{
    const std::string stem = fs::path( sourceName ).replace_extension().string();
    const fs::path source = staging / sourceName;
    // Function scope so the catch block can consult timedOut too; the
    // destructor joins on EVERY path (typed refusals, exceptions, success).
    ConvertWatchdog watchdog;
    try
    {
        // Per-file size budget: refuse typed before any driver work.
        std::error_code sizeEc;
        const std::uintmax_t sourceSize = fs::file_size( source, sizeEc );
        if ( !sizeEc && static_cast<long long>( sourceSize ) > kMaxConvertSourceBytes )
        {
            if ( error )
                *error = "conversion refused: source exceeds the 2 GiB per-file conversion budget ("
                         + std::to_string( sourceSize ) + " bytes; export Native instead)";
            return std::nullopt;
        }
        sicnu::geo::ConvertProgress progress;
        progress.cancelFlag = &watchdog.timedOut;
        switch ( format )
        {
            case ExportFormat::Native:
                return sourceName;

            case ExportFormat::Cog:
            {
                // Preset by dtype: floats take the float predictor preset,
                // everything else the lossless scientific one (both
                // bit-exact; the presets refuse mismatched dtypes typed).
                const auto metadata = sicnu::geo::RasterReader::open(
                                          sicnu::portable::pathToUtf8( source ) )
                                          .metadata();
                std::string dtype;
                if ( !metadata.bands.empty() )
                    dtype = metadata.bands.front().dtype;
                const bool isFloat = dtype.rfind( "Float", 0 ) == 0 || dtype.rfind( "CFloat", 0 ) == 0;
                const fs::path building = staging / ( stem + ".building.tif" );
                sicnu::geo::TranslateResult converted =
                    isFloat ? sicnu::geo::makeCog( sicnu::portable::pathToUtf8( source ),
                                                   sicnu::portable::pathToUtf8( building ),
                                                   sicnu::geo::CogPreset::ContinuousFloat, {}, &progress )
                            : sicnu::geo::makeCog( sicnu::portable::pathToUtf8( source ),
                                                   sicnu::portable::pathToUtf8( building ),
                                                   sicnu::geo::CogPreset::LosslessScientific, {}, &progress );
                if ( converted.output.empty() && !fs::exists( building ) )
                {
                    if ( error )
                        *error = watchdog.timedOut.load()
                                     ? "conversion failed: exceeded the 120 s per-file conversion budget"
                                     : "conversion failed: COG driver produced no output";
                    return std::nullopt;
                }
                const fs::path final = staging / ( stem + ".tif" );
                std::error_code renameEc;
                fs::rename( building, final, renameEc );
                if ( renameEc )
                {
                    // The staged source survives (removed only after a
                    // successful rename) and the building file is swept —
                    // a failed publish leaves the staging tree exactly as
                    // a native copy would have.
                    std::error_code ignored;
                    fs::remove( building, ignored );
                    if ( error )
                        *error = "conversion failed: cannot publish COG: " + renameEc.message();
                    return std::nullopt;
                }
                if ( sourceName != stem + ".tif" )
                    fs::remove( source );
                return stem + ".tif";
            }

            case ExportFormat::Pngw:
            case ExportFormat::Kmz:
            {
                // Both deliverables are georeferenced views of the source:
                // without a CRS they would silently misplace pixels in the
                // consuming app — refuse typed instead (GOAL autonomy
                // default 2; COG needs no CRS and stays available).
                const auto metadata = sicnu::geo::RasterReader::open(
                                          sicnu::portable::pathToUtf8( source ) )
                                          .metadata();
                if ( !metadata.crs.valid )
                {
                    if ( error )
                        *error = format == ExportFormat::Kmz
                                     ? "conversion refused: source has no CRS (KMZ overlay needs one)"
                                     : "conversion refused: source has no CRS (world file needs one)";
                    return std::nullopt;
                }
                // KMZ overlays are Byte-only; KMLSUPEROVERLAY would silently
                // quantize wider dtypes — refuse typed instead (GOAL phase-4
                // autonomy default 2: never overstate the deliverable).
                if ( format == ExportFormat::Kmz && !metadata.bands.empty()
                     && metadata.bands.front().dtype != "Byte" )
                {
                    if ( error )
                        *error = "conversion refused: KMZ overlay needs Byte pixels (source is "
                                 + metadata.bands.front().dtype
                                 + "; KMLSUPEROVERLAY would quantize — export COG or PNGW instead)";
                    return std::nullopt;
                }
                sicnu::geo::TranslateOptions translate;
                translate.outputFormat = format == ExportFormat::Kmz ? "KMLSUPEROVERLAY" : "PNG";
                // KMLSUPEROVERLAY decides KMZ vs bare KML by the TARGET
                // EXTENSION — the building name must END in the real
                // extension (<stem>.building.kmz), then rename onto the
                // final name after success.
                const fs::path building = staging / ( stem + ( format == ExportFormat::Kmz
                                                                  ? ".building.kmz"
                                                                  : ".building.png" ) );
                sicnu::geo::TranslateResult converted =
                    sicnu::geo::translateRaster( sicnu::portable::pathToUtf8( source ),
                                                 sicnu::portable::pathToUtf8( building ),
                                                 translate, &progress );
                const std::string extension = format == ExportFormat::Kmz ? ".kmz" : ".png";
                const fs::path produced = building; // translateRaster renames onto the target
                if ( !fs::exists( produced ) )
                {
                    if ( error )
                        *error = watchdog.timedOut.load()
                                     ? "conversion failed: exceeded the 120 s per-file conversion budget"
                                     : "conversion failed: driver produced no output (" + converted.output + ")";
                    return std::nullopt;
                }
                if ( format == ExportFormat::Pngw )
                {
                    // The world file rides AFTER a successful conversion
                    // (written from the SOURCE geotransform — 6 lines:
                    // pixel size, no rotation, top-left pixel CENTER) so a
                    // failed conversion never leaks a stale .pgw into the
                    // published tree.
                    const double gt[6] = { metadata.geotransform[0], metadata.geotransform[1],
                                           metadata.geotransform[2], metadata.geotransform[3],
                                           metadata.geotransform[4], metadata.geotransform[5] };
                    std::ostringstream pgw;
                    pgw << std::setprecision( 12 )
                        << gt[1] << "\n"
                        << gt[4] << "\n"
                        << gt[2] << "\n"
                        << gt[5] << "\n"
                        << ( gt[0] + gt[1] / 2.0 ) << "\n"
                        << ( gt[3] + gt[5] / 2.0 ) << "\n";
                    std::ofstream out( staging / ( stem + ".pgw" ), std::ios::binary | std::ios::trunc );
                    if ( !out || !( out << pgw.str() ).flush() )
                    {
                        std::error_code ignored;
                        fs::remove( produced, ignored );
                        if ( error )
                            *error = "conversion failed: cannot write the world file";
                        return std::nullopt;
                    }
                }
                const fs::path final = staging / ( stem + extension );
                std::error_code renameEc;
                fs::rename( produced, final, renameEc );
                if ( renameEc )
                {
                    // Same publish-failure contract as the COG path: the
                    // staged source survives, the deliverable + world file
                    // are swept.
                    std::error_code ignored;
                    fs::remove( produced, ignored );
                    if ( format == ExportFormat::Pngw )
                        fs::remove( staging / ( stem + ".pgw" ), ignored );
                    if ( error )
                        *error = "conversion failed: cannot publish: " + renameEc.message();
                    return std::nullopt;
                }
                if ( sourceName != stem + extension )
                    fs::remove( source );
                return stem + extension;
            }
        }
        if ( error )
            *error = "conversion failed: unknown format";
        return std::nullopt;
    }
    catch ( const std::exception &e )
    {
        // GeoError and anything else: typed per-entry failure, run continues.
        if ( error )
            *error = watchdog.timedOut.load()
                         ? "conversion failed: exceeded the 120 s per-file conversion budget"
                         : std::string( "conversion failed: " ) + e.what();
        // Best-effort cleanup of building artifacts.
        std::error_code ignored;
        fs::remove( staging / ( stem + ".building.tif" ), ignored );
        fs::remove( staging / ( stem + ".building.png" ), ignored );
        fs::remove( staging / ( stem + ".building.kmz" ), ignored );
        fs::remove( staging / ( stem + ".building.pgw" ), ignored );
        return std::nullopt;
    }
}

} // namespace

namespace
{

/// The export pipeline proper (rename-only wrapper seam, GOAL 05 WP B): the
/// public exportOutputsToDirectory fires the restore-point hook around this.
ExportResult exportOutputsToDirectoryCore( const std::vector<OutputRecord> &records,
                                           const std::string &destDirText,
                                           const ExportOptions &options )
{
  ExportResult result;

  const long long byteBudget = options.maxTotalBytes < 0 ? kMaxExportBytes : options.maxTotalBytes;
  const int fileBudget = options.maxFiles < 0 ? kMaxExportFiles : options.maxFiles;

  if ( destDirText.empty() )
  {
    result.status = ExportStatus::InvalidDestination;
    result.error = "destination is empty";
    return result;
  }
  if ( options.splitSizeBytes < 0 )
  {
    result.status = ExportStatus::InvalidDestination;
    result.error = "invalid split size: must be positive bytes (0 disables split mode)";
    return result;
  }
  // #2834: split volumes stream NATIVE bytes and never pass through the
  // delivery-format conversion below — accepting split+format used to
  // silently ship untransformed volumes while the CLI report still claimed
  // format=cog/pngw/…. Refuse with the dedicated typed status
  // ExportStatus::SplitFormatConflict (output_export.h documents it, and
  // `exportStatusToString` maps it to EXPORT_SPLIT_FORMAT_CONFLICT).
  const bool splitMode = options.splitSizeBytes > 0;
  if ( splitMode && options.format != ExportFormat::Native )
  {
    // #2834: the split branch streams raw volumes and does not run the
    // delivery-format conversion; accepting the combination would publish
    // native volumes under a cog/pngw/kmz label. Typed refusal BEFORE any
    // filesystem work — NOTHING is created.
    result.status = ExportStatus::SplitFormatConflict;
    result.error = "split export delivers native volumes only: "
                   "--split-size requires --format=native (got " +
                   exportFormatToString( options.format ) + ")";
    return result;
  }
  const fs::path destDir = sicnu::portable::pathFromUtf8( destDirText );
  std::error_code ec;
  if ( fs::exists( destDir, ec ) )
  {
    result.status = ExportStatus::InvalidDestination;
    result.error = "destination already exists: " + destDirText;
    return result;
  }

  // Governed-tree overlap refusal (GOAL autonomy default 5: the destination
  // must not live inside the asset tree). Both directions are compared on the
  // weakly-canonical form — canonicalizing the deepest EXISTING ancestor — so
  // a symlinked destination cannot smuggle the export into a governed
  // directory, and an ancestor of one cannot escape the other. A path that
  // cannot be classified safely refuses closed.
  const fs::path destCanon = [&]
  {
    if ( hasDanglingSymlinkComponent( destDir ) )
    {
      ec = std::make_error_code( std::errc::invalid_argument );
      return fs::path();
    }
    return fs::weakly_canonical( destDir, ec );
  }();
  if ( ec || destCanon.empty() )
  {
    result.status = ExportStatus::InvalidDestination;
    result.error = "destination cannot be resolved safely: " + destDirText;
    return result;
  }
    for ( const OutputRecord &record : records )
    {
      const fs::path sourceDir = sicnu::portable::pathFromUtf8( record.path ).parent_path();
      const fs::path sourceCanon = fs::weakly_canonical( sourceDir, ec );
      if ( ec || sourceCanon.empty() )
      {
        result.status = ExportStatus::InvalidDestination;
        result.error = "source directory cannot be resolved safely: " + sicnu::portable::pathToUtf8( sourceDir );
        return result;
      }
      if ( canonicalContains( sourceCanon, destCanon ) || canonicalContains( destCanon, sourceCanon ) )
      {
        result.status = ExportStatus::InvalidDestination;
        result.error = "destination overlaps the governed asset tree: " + destDirText;
        return result;
      }
      // WP A: an archived record's ORIGINAL governed location still gates
      // the destination — record.path now points at the cold dir, so the
      // check above would let a destination slip into the (stale) governed
      // directory the file lived in before archiving.
      if ( options.archiveLedger && record.state == OutputState::Archived )
      {
        if ( const std::optional<ArchiveLedgerEntry> archivedEntry =
                 findArchiveEntry( *options.archiveLedger, record.executionId, record.assetId ) )
        {
          const fs::path originalDir =
              sicnu::portable::pathFromUtf8( archivedEntry->originalPath ).parent_path();
          const fs::path originalCanon = fs::weakly_canonical( originalDir, ec );
          if ( ec || originalCanon.empty() )
          {
            result.status = ExportStatus::InvalidDestination;
            result.error = "archived original directory cannot be resolved safely: "
                           + sicnu::portable::pathToUtf8( originalDir );
            return result;
          }
          if ( canonicalContains( originalCanon, destCanon ) ||
               canonicalContains( destCanon, originalCanon ) )
          {
            result.status = ExportStatus::InvalidDestination;
            result.error = "destination overlaps the archived original's governed directory: " + destDirText;
            return result;
          }
        }
      }
    }

  // Pre-flight budget check: nothing may be created on a TooLarge outcome.
  // sizeBytes <= 0 means unknown (OutputRecord's default). Measure the
  // regular file itself — do not follow a symlink and do not charge 0,
  // which would skip this gate and copy the file anyway. A size that
  // cannot be measured fails closed before any copy.
  long long totalBytes = 0;
  for ( const OutputRecord &record : records )
  {
    long long accounted = record.sizeBytes;
    if ( accounted <= 0 )
    {
      // An unmeasurable source (vanished, symlink, IO error) is charged
      // nothing here: the copy loop records it as a "missing" manifest entry
      // and the export stays partial — the honest inventory contract
      // (cli_outputs "partial export reports EXPORT_PARTIAL"). Charging a
      // guessed size would be worse than charging none; the byte gate still
      // applies to every measurable source.
      std::error_code measureEc;
      const fs::file_status sourceStatus =
        fs::symlink_status( sicnu::portable::pathFromUtf8( record.path ), measureEc );
      if ( measureEc || !fs::is_regular_file( sourceStatus ) )
        continue;
      const auto measured = fs::file_size( sicnu::portable::pathFromUtf8( record.path ), measureEc );
      if ( measureEc )
        continue;
      accounted = static_cast<long long>( measured );
    }
    totalBytes += accounted;
    if ( totalBytes > byteBudget )
    {
      result.status = ExportStatus::TooLarge;
      result.error = "combined size " + std::to_string( totalBytes ) + " exceeds budget " +
                     std::to_string( byteBudget );
      return result;
    }
  }
  if ( static_cast<int>( records.size() ) > fileBudget )
  {
    result.status = ExportStatus::TooLarge;
    result.error = "file count " + std::to_string( records.size() ) + " exceeds budget " +
                   std::to_string( fileBudget );
    return result;
  }

  // Staging directory lives next to the destination so the final rename is
  // a same-filesystem atomic move. Split mode uses a DETERMINISTIC name so
  // an interrupted run's volumes can be found and validated by --resume;
  // every other mode keeps the unique suffix (concurrent exports never
  // collide). A fresh (non-resume) split run clears any retained staging.
  const fs::path stagingRoot = options.stagingRoot.empty() ? destDir.parent_path() : sicnu::portable::pathFromUtf8( options.stagingRoot );
  if ( stagingRoot.empty() )
  {
    result.status = ExportStatus::InvalidDestination;
    result.error = "destination has no parent directory";
    return result;
  }
  // Split mode uses a deterministic leaf name; non-split keeps unique suffixes.
  // Either way the leaf is created with create_directory (single level, fails
  // when ANY entry with that name exists — including a symlink planted at the
  // predictable ".exp-rs-export-*" name, which create_directories would have
  // followed). Non-split retries pick a fresh suffix; a same-user attacker
  // winning 64 races in a row is outside the documented trust domain, but a
  // single planted symlink must not redirect the export (R2-13).
  fs::path staging;
  bool stagingCreated = false;
  std::error_code mkEc;
  if ( splitMode )
  {
    staging = stagingRoot / ( ".exp-rs-export-" + sicnu::portable::pathToUtf8( destDir.filename() ) );
    if ( !options.resume )
    {
      std::error_code cleanupEc;
      fs::remove_all( staging, cleanupEc );
    }
    if ( !fs::exists( stagingRoot ) )
    {
      // The staging root itself is missing (fresh parent): create it once.
      std::error_code rootEc;
      fs::create_directories( stagingRoot, rootEc );
    }
    mkEc.clear();
    stagingCreated = fs::create_directory( staging, mkEc );
    if ( !stagingCreated && options.resume )
    {
      // Resume reuses the staging tree retained by the interrupted run — but
      // only when it is a real directory. symlink_status does not follow, so
      // a planted symlink at the predictable split name fails closed instead
      // of redirecting volume writes outside the staging root.
      std::error_code statEc;
      const fs::file_status stagingStatus = fs::symlink_status( staging, statEc );
      if ( !statEc && fs::is_directory( stagingStatus ) )
      {
        stagingCreated = true;
        mkEc.clear();
      }
    }
  }
  else
  {
    for ( int attempt = 0; attempt < 64 && !stagingCreated; ++attempt )
    {
      staging = stagingRoot / ( ".exp-rs-export-" + uniqueSuffix() );
      mkEc.clear();
      stagingCreated = fs::create_directory( staging, mkEc );
      if ( !stagingCreated && attempt == 0 && !fs::exists( stagingRoot ) )
      {
        // The staging root itself is missing (fresh parent): create it once,
        // then let the next attempt retry leaf creation.
        std::error_code rootEc;
        fs::create_directories( stagingRoot, rootEc );
      }
    }
  }
  if ( !stagingCreated )
  {
    result.status = ExportStatus::IoError;
    result.error = "cannot create staging directory " + sicnu::portable::pathToUtf8( staging ) + ": " + mkEc.message();
    return result;
  }

  auto failOut = [&]( ExportStatus status, const std::string &message )
  {
    std::error_code rmEc;
    fs::remove_all( staging, rmEc );
    result.status = status;
    result.error = message;
    return result;
  };

  std::set<std::string> usedNames;
  bool cancelledAny = false;
  for ( const OutputRecord &record : records )
  {
    // Split mode checks cancellation at VOLUME boundaries inside
    // writeSplitArtifact (a volume is atomic); the per-file check below is
    // the non-split contract.
    if ( !splitMode && options.shouldStop && options.shouldStop() )
    {
      // Cooperative cancel: everything not yet copied is recorded as a
      // cancelled entry (status "missing" + error note) so the manifest
      // stays an honest inventory; the loop keeps the accounting intact.
      ExportEntry entry;
      entry.assetId = record.assetId;
      entry.executionId = record.executionId;
      entry.sourcePath = record.path;
      entry.fileName = exportFileNameFor( record, usedNames );
      entry.ok = false;
      entry.status = "missing";
      entry.error = "cancelled";
      result.missing++;
      result.entries.push_back( std::move( entry ) );
      continue;
    }

    ExportEntry entry;
    entry.assetId = record.assetId;
    entry.executionId = record.executionId;
    entry.sourcePath = record.path;
    entry.fileName = exportFileNameFor( record, usedNames );

    // Phase-4 (WP A): an overlay-projected Archived record is served from
    // the ledger's cold dir only when the cold batch manifest still proves
    // it. "failed" (not "missing") — the record and the cold dir exist; the
    // bytes are untrustworthy. The run continues; the deliverable never
    // ships unverified bytes.
    if ( options.archiveLedger && record.state == OutputState::Archived )
    {
      if ( const std::optional<ArchiveLedgerEntry> archivedEntry =
               findArchiveEntry( *options.archiveLedger, record.executionId, record.assetId ) )
      {
        const ColdCopyStatus cold = verifyColdCopy( *options.archiveLedger, *archivedEntry );
        entry.fromArchive = true;
        if ( !cold.present || !cold.verified )
        {
          entry.ok = false;
          entry.status = "failed";
          entry.error = "archived source failed verification: " + cold.error;
          result.failed++;
          result.entries.push_back( std::move( entry ) );
          continue;
        }
      }
      else
      {
        // EN-06-F09: an Archived record whose (executionId, assetId) is
        // absent from the supplied ledger (corruption, older ledger version,
        // partial write) must NOT fall through to a direct export of
        // record.path — that silently skipped cold-copy verification and
        // shipped bytes nobody vouched for. Same "failed" contract as the
        // verification failure above.
        entry.ok = false;
        entry.status = "failed";
        entry.error = "archived record has no ledger entry — cold copy unresolvable";
        result.failed++;
        result.entries.push_back( std::move( entry ) );
        continue;
      }
    }

    std::error_code fileEc;
    // symlink_status does not follow. is_regular_file(path) would, and
    // copy_file would then copy a target outside the asset tree.
    const fs::file_status sourceStatus =
      fs::symlink_status( sicnu::portable::pathFromUtf8( record.path ), fileEc );
    if ( fileEc || !fs::is_regular_file( sourceStatus ) )
    {
      entry.ok = false;
      entry.status = "missing";
      entry.error = "source is not a readable regular file";
      result.missing++;
      result.entries.push_back( std::move( entry ) );
      continue;
    }

    const long long size =
      static_cast<long long>( fs::file_size( sicnu::portable::pathFromUtf8( record.path ), fileEc ) );
    if ( fileEc )
    {
      entry.ok = false;
      entry.status = "missing";
      entry.error = "stat failed: " + fileEc.message();
      result.missing++;
      result.entries.push_back( std::move( entry ) );
      continue;
    }

    if ( splitMode )
    {
      // Phase-2 (WP C): stream the artifact into <name>.partNN volumes with
      // a per-name volume manifest. Cancellation is honoured between
      // volumes; on cancel the staging tree is RETAINED (complete volumes
      // only) so a later --resume continues from validated bytes.
      const SplitWriteOutcome outcome =
          writeSplitArtifact( sicnu::portable::pathFromUtf8( record.path ), size, staging, entry.fileName,
                              options.splitSizeBytes, options.resume, options.shouldStop );
      result.resumedParts += outcome.resumed;
      result.rejectedParts += outcome.rejected;
      result.notes.insert( result.notes.end(), outcome.notes.begin(), outcome.notes.end() );
      if ( outcome.cancelled )
      {
        entry.ok = false;
        entry.status = "missing";
        entry.error = "cancelled";
        result.missing++;
        result.notes.push_back( "cancelled: " + entry.fileName );
        cancelledAny = true;
        result.entries.push_back( std::move( entry ) );
        continue;
      }
      if ( !outcome.ok )
      {
        entry.ok = false;
        entry.status = "missing";
        entry.error = outcome.error;
        result.missing++;
        result.entries.push_back( std::move( entry ) );
        continue;
      }
      entry.bytes = outcome.bytes;
      entry.volumes = outcome.volumes;
      entry.volumeManifest = outcome.volumeManifestName;
      entry.ok = true;
      entry.status = "ok";
      result.copied++;
      result.totalBytes += outcome.bytes;
      if ( result.totalBytes > byteBudget )
      {
        return failOut( ExportStatus::TooLarge,
                        "combined size " + std::to_string( result.totalBytes ) + " exceeds budget " +
                            std::to_string( byteBudget ) );
      }
      result.entries.push_back( std::move( entry ) );
      continue;
    }

    std::error_code copyEc;
    fs::copy_file( sicnu::portable::pathFromUtf8( record.path ), staging / entry.fileName,
                   fs::copy_options::overwrite_existing, copyEc );
    if ( copyEc )
    {
      entry.ok = false;
      entry.status = "missing";
      entry.error = "copy failed: " + copyEc.message();
      result.missing++;
      result.entries.push_back( std::move( entry ) );
      continue;
    }

    // Phase-4 (WP B): convert the staged copy into the delivery format.
    // The converted file REPLACES the raw copy in staging (manifest names
    // the deliverable, not the intermediate); failure is a typed per-entry
    // "failed" and the run continues.
    if ( options.format != ExportFormat::Native )
    {
      std::string convError;
      const std::optional<std::string> converted =
          convertStagedCopy( staging, entry.fileName, options.format, &convError );
      if ( !converted )
      {
        entry.ok = false;
        entry.status = "failed";
        entry.error = convError;
        result.failed++;
        result.entries.push_back( std::move( entry ) );
        continue;
      }
      if ( *converted != entry.fileName )
      {
        // Name collision across converted entries (two sources sharing a
        // stem): re-disambiguate exactly like exportFileNameFor — assetId
        // prefix first, then a bounded "-N" loop so even a second collision
        // cannot silently overwrite a previously delivered file.
        std::string renamed = *converted;
        if ( !reserveName( usedNames, renamed ) )
        {
          // `renamed` collided: re-reserve under the assetId prefix with the
          // same bounded "-N" loop exportFileNameFor uses — even a second
          // collision cannot silently overwrite a delivered file.
          const size_t dot = renamed.rfind( '.' );
          const std::string stem = dot == std::string::npos ? renamed : renamed.substr( 0, dot );
          const std::string ext = dot == std::string::npos ? std::string() : renamed.substr( dot );
          renamed = record.assetId + "-" + stem + ext;
          bool reserved = false;
          for ( int attempt = 1; attempt < 100 && !reserved; ++attempt )
          {
            if ( renamed != "manifest.json" )
              reserved = reserveName( usedNames, renamed );
            if ( !reserved )
              renamed = record.assetId + "-" + stem + "-" + std::to_string( attempt ) + ext;
          }
          if ( !reserved )
          {
            entry.ok = false;
            entry.status = "failed";
            entry.error = "conversion failed: cannot disambiguate the converted name";
            result.failed++;
            result.entries.push_back( std::move( entry ) );
            continue;
          }
          std::error_code renameEc;
          fs::rename( staging / *converted, staging / renamed, renameEc );
          if ( renameEc )
          {
            usedNames.erase( foldNameKey( renamed ) );
            entry.ok = false;
            entry.status = "failed";
            entry.error = "conversion failed: name collision: " + renameEc.message();
            result.failed++;
            result.entries.push_back( std::move( entry ) );
            continue;
          }
          entry.fileName = renamed;
        }
        else
        {
          entry.fileName = *converted;
        }
      }
      entry.format = exportFormatToString( options.format );
      entry.derivedFrom = record.assetId;
    }

    // Account the COPIED bytes: a source appended during the copy must not
    // leave a manifest that misstates what was actually delivered.
    const long long copiedSize = static_cast<long long>( fs::file_size( staging / entry.fileName, copyEc ) );
    if ( copyEc )
    {
      entry.ok = false;
      entry.status = "missing";
      entry.error = "staged stat failed: " + copyEc.message();
      result.missing++;
      result.entries.push_back( std::move( entry ) );
      continue;
    }

    entry.bytes = copiedSize;
    // Charge the bytes actually staged. A declared size (or a preflight
    // measurement) can understate the copy; over budget, drop the staging
    // directory and do not publish the destination.
    result.totalBytes += copiedSize;
    if ( result.totalBytes > byteBudget )
    {
      return failOut( ExportStatus::TooLarge,
                      "combined size " + std::to_string( result.totalBytes ) + " exceeds budget " +
                          std::to_string( byteBudget ) );
    }
    entry.sha256 = sha256HexFile( sicnu::portable::pathToUtf8( staging / sicnu::portable::pathFromUtf8( entry.fileName ) ) );
    if ( entry.sha256.empty() )
    {
      entry.ok = false;
      entry.status = "failed";
      entry.error = "cannot hash: " + entry.fileName;
      result.failed++;
      result.entries.push_back( std::move( entry ) );
      continue;
    }
    entry.ok = true;
    entry.status = "ok";
    result.copied++;
    result.entries.push_back( std::move( entry ) );
  }

  // Manifest first inside staging, then one rename publishes everything.
  Json::Value manifestRoot( Json::objectValue );
  manifestRoot["schema"] = kManifestSchema;
  const auto nowMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                       std::chrono::system_clock::now().time_since_epoch() )
                       .count();
  manifestRoot["createdAtMs"] = static_cast<Json::Int64>( nowMs );
  fs::weakly_canonical( destDir, ec ); // R2-05: best effort — the destination may not exist yet
  manifestRoot["destination"] = ec ? destDirText : sicnu::portable::pathToUtf8( fs::weakly_canonical( destDir, ec ) );
  Json::Value entriesJson( Json::arrayValue );
  for ( const ExportEntry &entry : result.entries )
  {
    Json::Value entryJson( Json::objectValue );
    entryJson["assetId"] = entry.assetId;
    entryJson["executionId"] = entry.executionId;
    // Split ok entries point at their volume manifest (the verification and
    // reassembly handle); everything else points at the copied file.
    const bool splitEntry = splitMode && !entry.volumeManifest.empty();
    entryJson["file"] = splitEntry ? entry.volumeManifest : entry.fileName;
    entryJson["sourcePath"] = entry.sourcePath;
    entryJson["bytes"] = static_cast<Json::Int64>( entry.bytes );
    entryJson["sha256"] = entry.sha256;
    entryJson["status"] = entry.status;
    // Phase-4 (WP A): disclose archived sourcing (additive — older parsers
    // ignore the key).
    if ( entry.fromArchive )
      entryJson["fromArchive"] = true;
    // Phase-4 (WP B): conversion provenance (additive — Native entries omit
    // both keys, keeping phase-1..3 manifests byte-compatible).
    if ( !entry.format.empty() )
      entryJson["format"] = entry.format;
    if ( !entry.derivedFrom.empty() )
      entryJson["derivedFrom"] = entry.derivedFrom;
    if ( splitMode )
    {
      // Split entries verify through their volume manifest (no single-file
      // digest exists without reassembly — honest empty sha256 above).
      entryJson["volumes"] = entry.volumes;
      if ( !entry.volumeManifest.empty() )
        entryJson["volumeManifest"] = entry.volumeManifest;
    }
    if ( !entry.error.empty() )
      entryJson["error"] = entry.error;
    entriesJson.append( entryJson );
  }
  manifestRoot["entries"] = entriesJson;
  Json::Value summary( Json::objectValue );
  summary["total"] = static_cast<Json::Int>( result.entries.size() );
  summary["copied"] = result.copied;
  summary["missing"] = result.missing;
  summary["failed"] = result.failed;
  summary["bytes"] = static_cast<Json::Int64>( result.totalBytes );
  manifestRoot["summary"] = summary;

  Json::StreamWriterBuilder builder;
  builder["indentation"] = "  ";
  const std::string manifestText = Json::writeString( builder, manifestRoot );
  {
    std::ofstream out( staging / "manifest.json", std::ios::binary | std::ios::trunc );
    if ( !out )
      return failOut( ExportStatus::IoError, "cannot write manifest" );
    out << manifestText;
    out.flush();
    if ( !out )
      return failOut( ExportStatus::IoError, "manifest write failed" );
  }
  result.manifestPath = sicnu::portable::pathToUtf8( staging / "manifest.json" );

  if ( splitMode && cancelledAny )
  {
    // Resumable state (WP C): the staging tree — complete volumes plus this
    // manifest — stays in place for --resume; the destination is NOT
    // published, so the next run can validate and continue the volumes.
    result.status = ExportStatus::Partial;
    result.error = "cancelled";
    return result;
  }

  fs::rename( staging, destDir, ec );
  if ( !ec )
  {
    // The staged manifest moved with the rename — repoint the result at its
    // published location.
    result.manifestPath = sicnu::portable::pathToUtf8( destDir / "manifest.json" );
  }
  else
  {
    // The pre-flight existence check and this rename race with concurrent
    // publishers: if the destination appeared in between, FAIL CLOSED —
    // never merge our staged files into a tree someone else created.
    std::error_code existsEc;
    if ( fs::exists( destDir, existsEc ) )
      return failOut( ExportStatus::InvalidDestination,
                      "destination appeared concurrently: " + destDirText );
    // Destination still absent: retry the rename once (transient failures);
    // a recursive copy fallback would risk exactly the half-populated /
    // merged-destination outcomes the header contract forbids.
    ec.clear();
    fs::rename( staging, destDir, ec );
    if ( ec )
      return failOut( ExportStatus::IoError, "publish failed: " + ec.message() );
    result.manifestPath = sicnu::portable::pathToUtf8( destDir / "manifest.json" );
  }

  result.status =
      ( result.missing > 0 || result.failed > 0 ) ? ExportStatus::Partial : ExportStatus::Success;
  return result;
}

} // namespace

ExportResult exportOutputsToDirectory( const std::vector<OutputRecord> &records,
                                       const std::string &destDirText,
                                       const ExportOptions &options )
{
  // GOAL 05 (WP B): the restore-point hook fires at the three time points —
  // started, completed, interrupted — around the untouched pipeline above.
  if ( options.onRestorePoint )
  {
    RestorePointEvent started;
    started.phase = RestorePointEvent::Phase::Started;
    started.status = "running";
    started.destinationDir = destDirText;
    started.timestampMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                            std::chrono::system_clock::now().time_since_epoch() )
                            .count();
    options.onRestorePoint( started );
  }

  const ExportResult result = exportOutputsToDirectoryCore( records, destDirText, options );

  if ( options.onRestorePoint )
  {
    RestorePointEvent ending;
    ending.destinationDir = destDirText;
    ending.manifestPath = result.manifestPath;
    ending.fileCount = result.copied;
    ending.totalBytes = result.totalBytes;
    ending.timestampMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                           std::chrono::system_clock::now().time_since_epoch() )
                           .count();
    if ( result.status == ExportStatus::Success || result.status == ExportStatus::Partial )
    {
      if ( result.error == "cancelled" )
      {
        // Split-cancel: staging (volumes + manifest) is retained for
        // --resume and the destination was NOT published — the interrupted
        // ending the restore-point view offers cleanup for.
        ending.phase = RestorePointEvent::Phase::Interrupted;
        ending.status = "cancelled";
        ending.error = result.error;
      }
      else
      {
        // Published (Success, or Partial with missing entries / a cancelled
        // non-split run — those delivered their manifest honestly).
        ending.phase = RestorePointEvent::Phase::Completed;
        ending.status =
            ( result.status == ExportStatus::Partial ) ? "partial" : "ok";
        ending.error = result.error;
      }
    }
    else
    {
      // Nothing published (pre-flight refusal, mid-run failure).
      ending.phase = RestorePointEvent::Phase::Interrupted;
      ending.status = "failed";
      ending.error = result.error;
    }
    options.onRestorePoint( ending );
  }
  return result;
}

} // namespace sicnu::outputs
