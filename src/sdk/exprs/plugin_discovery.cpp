/***************************************************************************
 * exprs/plugin_discovery.cpp
 ***************************************************************************/
#include "exprs/plugin_discovery.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>

#include "exprs/plugin_validator.h"
#include "platform/durable_sidecar.h"
#include "platform/portable.h"

namespace exprs {

namespace {

namespace fs = std::filesystem;

std::string genericPathUtf8( const fs::path &path )
{
    std::string utf8 = sicnu::portable::pathToUtf8( path );
#if defined( _WIN32 )
    std::replace( utf8.begin(), utf8.end(), '\\', '/' );
#endif
    return utf8;
}

bool isDirectory( const std::string &path )
{
    std::error_code error;
    return fs::is_directory( sicnu::portable::pathFromUtf8( path ), error );
}

bool isRegularFile( const std::string &path )
{
    std::error_code error;
    return fs::is_regular_file( sicnu::portable::pathFromUtf8( path ), error );
}

/// Modification time of @p path as a stable counter for the manifest index
/// cache (nanosecond tick count; only equality across two runs matters).
long long modificationTicks( const std::string &path )
{
    std::error_code error;
    const fs::file_time_type time = fs::last_write_time( sicnu::portable::pathFromUtf8( path ), error );
    if ( error )
        return 0;
    return time.time_since_epoch().count();
}

/// Content fingerprint of the manifest bytes ("<size>:<fnv1a64-hex>"), or
/// empty when unreadable. mtime alone is NOT a sufficient cache key: file
/// timestamps come from the kernel's coarse clock (one scheduler tick), so
/// two same-length manifests written within one tick — an upgrade's v1 and
/// v2, a rollback's restored copy — share an mtime and the scan would serve
/// the stale cached manifest. The fingerprint makes the cache re-parse
/// whenever the bytes actually differ; it still saves the JSON parse and
/// the full manifest validation on the hit path.
std::string contentFingerprint( const std::string &path )
{
    std::ifstream input( sicnu::portable::pathFromUtf8( path ), std::ios::binary );
    if ( !input )
        return {};
    std::uint64_t hash = 1469598103934665603ULL; // FNV-1a 64 offset basis
    std::uint64_t size = 0;
    char buffer[4096];
    while ( input.read( buffer, sizeof buffer ) || input.gcount() > 0 )
    {
        const std::streamsize got = input.gcount();
        for ( std::streamsize i = 0; i < got; ++i )
        {
            hash ^= static_cast<unsigned char>( buffer[i] );
            hash *= 1099511628211ULL; // FNV-1a 64 prime
        }
        size += static_cast<std::uint64_t>( got );
        if ( !input )
            break;
    }
    char hex[17];
    std::snprintf( hex, sizeof hex, "%016llx", static_cast<unsigned long long>( hash ) );
    return std::to_string( size ) + ":" + hex;
}

std::vector<std::string> listSubdirectories( const std::string &root )
{
    std::vector<std::string> result;
    std::error_code error;
    fs::directory_iterator iterator( sicnu::portable::pathFromUtf8( root ), error );
    if ( error )
        return result;
    for ( const fs::directory_entry &entry : iterator )
    {
        const std::string name = genericPathUtf8( entry.path().filename() );
        if ( name.empty() || name.front() == '.' )
            continue; // skip hidden + . / ..
        std::error_code entryError;
        if ( entry.is_directory( entryError ) && !entryError )
            result.push_back( genericPathUtf8( entry.path() ) );
    }
    std::sort( result.begin(), result.end() );
    return result;
}

// Manifest index cache -------------------------------------------------------

struct IndexEntry
{
    long long mtime = 0;
    Json::Value manifest;
};

Json::Value loadIndex( const std::string &root )
{
    const std::string indexPath = root + "/.exprs-manifest-index.json";
    std::error_code sizeError;
    const std::uintmax_t bytes = fs::file_size( sicnu::portable::pathFromUtf8( indexPath ), sizeError );
    if ( sizeError || bytes > 1024 * 1024 )
        return Json::Value( Json::nullValue );
    std::ifstream input( sicnu::portable::pathFromUtf8( indexPath ) );
    if ( !input )
        return Json::Value( Json::nullValue );
    std::string document;
    char chunk[8192];
    while ( input && document.size() <= 1024 * 1024 )
    {
        input.read( chunk, sizeof( chunk ) );
        document.append( chunk, static_cast<size_t>( input.gcount() ) );
    }
    if ( input.bad() || document.size() > 1024 * 1024 )
        return Json::Value( Json::nullValue );
    Json::Value parsed;
    // Bounded reader: the index is a cache file that anything on the machine
    // can rewrite, and an unbounded parse of a deeply nested document
    // stack-overflows the scanning thread instead of being ignored.
    Json::CharReaderBuilder builder;
    builder[ "allowComments" ] = true;
    builder[ "stackLimit" ] = 128;
    std::string parseError;
    const std::unique_ptr<Json::CharReader> reader( builder.newCharReader() );
    // Guarded: the reader THROWS when the depth bound is exceeded — a rewritten
    // cache file must be ignored, not crash the scanning thread.
    try
    {
        if ( !reader->parse( document.data(), document.data() + document.size(), &parsed,
                             &parseError )
             || !parsed.isObject() )
            return Json::Value( Json::nullValue );
    }
    catch ( const Json::Exception & )
    {
        return Json::Value( Json::nullValue );
    }
    return parsed;
}

void storeIndex( const std::string &root, const Json::Value &index )
{
    const std::string path = root + "/.exprs-manifest-index.json";
    // R6: the single sidecar write authority replaces the fixed shared
    // "<path>.tmp" (two processes writing the same root interleaved on one
    // temp name and could rename a torn index). Best-effort as before: a
    // failed publish keeps the stale index, which only costs a cache miss.
    Json::StyledWriter writer;
    sicnu::platform::sidecar::write( { path, writer.write( index ), "" } );
}

// Parses a manifest from an embedded index value without touching the file.
bool manifestFromIndexValue( const Json::Value &root, PluginManifest &out,
                             PluginDiagnostic &error )
{
    if ( !root.isObject() )
        return false;
    return PluginManifest::fromJson( root, out, error );
}

bool tryCachedManifest( const Json::Value &index, const std::string &dir,
                        const std::string &manifestPath, PluginManifest &out )
{
    if ( !index.isObject() || !index.isMember( dir ) )
        return false;
    const Json::Value &entry = index[dir];
    if ( !entry.isObject() || !entry.isMember( "mtime" ) || !entry.isMember( "manifest" ) )
        return false;
    // The index is a cache file anything on the machine can rewrite, so a
    // non-integral "mtime" must read as a cache miss (re-parse below), not
    // throw out of asInt64() and kill the scan (#1447).
    if ( !entry["mtime"].isInt64() )
        return false;
    if ( modificationTicks( manifestPath ) != entry["mtime"].asInt64() )
        return false;
    // Entries written before the fingerprint existed carry no "content"
    // member: treat them as misses so they are re-parsed and re-stamped.
    if ( !entry.isMember( "content" ) || !entry["content"].isString() )
        return false;
    const std::string fingerprint = contentFingerprint( manifestPath );
    if ( fingerprint.empty() || fingerprint != entry["content"].asString() )
        return false;
    PluginDiagnostic ignored;
    return manifestFromIndexValue( entry["manifest"], out, ignored );
}

void appendToIndex( Json::Value &index, const std::string &dir, const std::string &manifestPath,
                    const PluginManifest &manifest )
{
    const long long ticks = modificationTicks( manifestPath );
    if ( ticks == 0 )
        return;
    const std::string fingerprint = contentFingerprint( manifestPath );
    if ( fingerprint.empty() )
        return;
    Json::Value entry( Json::objectValue );
    entry["mtime"] = static_cast<Json::Int64>( ticks );
    entry["content"] = fingerprint;
    entry["manifest"] = manifest.toJson();
    index[dir] = entry;
}

/// E2xxx (API/ABI/platform) failures are the loader compatibility gate ->
/// Incompatible; every other structural failure -> Broken.
PluginState incompatibleStateFor( const std::string &pluginId, const PluginDiagnosticLog &log )
{
    for ( const PluginDiagnostic &item : log.items() )
    {
        if ( item.pluginId == pluginId && item.severity == PluginDiagnosticSeverity::Error
             && item.code >= PluginDiagnosticCode::ApiVersionMismatch
             && item.code <= PluginDiagnosticCode::PlatformUnsupported )
            return PluginState::Incompatible;
    }
    return PluginState::Broken;
}

PluginOrigin originForRootIndex( size_t index )
{
    return index == 0 ? PluginOrigin::Builtin : PluginOrigin::System;
}

} // namespace

std::string PluginDiscovery::userPluginRoot()
{
    // Overridable so tests, sandboxes and multi-instance setups can redirect
    // the user plugin root (and the enable/disable index next to it).
    // Root strings must honor the UTF-8 convention the index opens below
    // assume: a localized Windows profile read through ACP getenv would
    // decode to an empty path inside pathFromUtf8.
    const std::string overrideRoot = sicnu::portable::envUtf8( "SICNU_PLUGIN_USER_ROOT" );
    if ( !overrideRoot.empty() )
        return overrideRoot;
    // Per-platform home directory; falls back to the temp directory when no
    // home is available (headless/service contexts).
#if defined( _WIN32 )
    std::string homeDir = sicnu::portable::envUtf8( "USERPROFILE" );
    if ( homeDir.empty() )
        homeDir = ".";
    return homeDir + "/sicnu_geo_rs/plugins";
#else
    std::string homeDir = sicnu::portable::envUtf8( "HOME" );
    if ( homeDir.empty() )
        homeDir = "/tmp";
    return homeDir + "/.local/share/sicnu_geo_rs/plugins";
#endif
}

std::vector<std::string> PluginDiscovery::defaultRoots( const std::string &appDir,
                                                        const std::string &installDataDir )
{
    std::vector<std::string> roots;
    if ( !appDir.empty() )
        roots.push_back( appDir + "/../plugins" );
    if ( !installDataDir.empty() )
        roots.push_back( installDataDir + "/plugins" );
    roots.push_back( userPluginRoot() );
    const std::string extra = sicnu::portable::envUtf8( "SICNU_PLUGIN_PATH" );
    if ( !extra.empty() )
    {
#if defined( _WIN32 )
        const char separator = ';';
#else
        const char separator = ':';
#endif
        const std::string &text = extra;
        size_t start = 0;
        while ( start <= text.size() )
        {
            const size_t colon = text.find( separator, start );
            const size_t end = colon == std::string::npos ? text.size() : colon;
            const std::string candidate = text.substr( start, end - start );
            if ( !candidate.empty() )
                roots.push_back( candidate );
            if ( colon == std::string::npos )
                break;
            start = colon + 1;
        }
    }
    return roots;
}

std::vector<PluginRecord> PluginDiscovery::scan( const PluginDiscoveryOptions &options,
                                                 PluginDiagnosticLog &log )
{
    std::vector<PluginRecord> records;
    std::map<std::string, size_t> idOwner; // plugin id -> records index (first root wins)

    const std::string userRoot = userPluginRoot();
    for ( size_t rootIndex = 0; rootIndex < options.roots.size(); ++rootIndex )
    {
        const std::string &root = options.roots[rootIndex];
        if ( root.empty() || !isDirectory( root ) )
            continue;

        Json::Value indexCache = options.useCache ? loadIndex( root ) : Json::Value( Json::nullValue );
        Json::Value indexFresh( Json::objectValue );
        bool indexDirty = false;

        for ( const std::string &dir : listSubdirectories( root ) )
        {
            const std::string manifestPath = dir + "/plugin.json";
            if ( !isRegularFile( manifestPath ) )
                continue;

            PluginRecord record;
            record.directory = dir;
            record.manifestPath = manifestPath;
            record.origin = root == userRoot ? PluginOrigin::User
                                             : originForRootIndex( rootIndex );

            bool parsed = false;
            if ( options.useCache && tryCachedManifest( indexCache, dir, manifestPath,
                                                        record.manifest ) )
            {
                parsed = true;
                indexFresh[dir] = indexCache[dir];
            }
            else
            {
                PluginDiagnostic error;
                error.file = manifestPath;
                if ( loadManifestFromFile( manifestPath, record.manifest, error ) )
                {
                    parsed = true;
                    appendToIndex( indexFresh, dir, manifestPath, record.manifest );
                    indexDirty = true;
                }
                else
                {
                    record.diagnostics.add( error );
                    record.state = PluginState::Broken;
                }
            }

            if ( parsed )
            {
                record.state = PluginState::Discovered;
                if ( idOwner.count( record.manifest.id ) )
                {
                    const size_t ownerIndex = idOwner[record.manifest.id];
                    PluginDiagnostic duplicate;
                    duplicate.code = PluginDiagnosticCode::ManifestDuplicateId;
                    duplicate.severity = PluginDiagnosticSeverity::Error;
                    duplicate.pluginId = record.manifest.id;
                    duplicate.message = "duplicate plugin id; '" + records[ownerIndex].directory
                                        + "' has priority over '" + dir + "'";
                    record.diagnostics.add( duplicate );
                    record.state = PluginState::Broken;
                }
                else
                {
                    idOwner[record.manifest.id] = records.size();
                }
            }
            // The scan signature owns a diagnostic sink, and inspectDirectory
            // already follows that contract. Broken manifests and duplicate
            // ids must not disappear merely because scan() was used instead.
            log.merge( record.diagnostics );
            records.push_back( std::move( record ) );
        }

        if ( options.useCache && indexDirty )
            storeIndex( root, indexFresh );
    }
    return records;
}

PluginRecord PluginDiscovery::inspectDirectory( const std::string &directory,
                                                PluginDiagnosticLog &log )
{
    PluginRecord record;
    record.directory = directory;
    record.manifestPath = directory + "/plugin.json";
    record.origin = PluginOrigin::External;

    PluginDiagnostic error;
    error.file = record.manifestPath;
    if ( !loadManifestFromFile( record.manifestPath, record.manifest, error ) )
    {
        record.diagnostics.add( error );
        record.state = PluginState::Broken;
        log.merge( record.diagnostics );
        return record;
    }
    record.state = PluginState::Discovered;

    PluginValidationRequest request;
    request.pluginDir = directory;
    if ( PluginManifestValidator::validate( record.manifest, request, record.diagnostics ) )
        record.state = PluginState::Validated;
    else
        record.state = incompatibleStateFor( record.manifest.id, record.diagnostics );

    log.merge( record.diagnostics );
    return record;
}

} // namespace exprs
