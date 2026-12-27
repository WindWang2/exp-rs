// JSON I/O defense-in-depth (#2862): parse equivalence + depth-bomb typed
// rejection for the sdk-module CharReaderBuilder sites migrated to
// sicnu::jsonio::parseBounded — ipc_envelope.cpp decodeEnvelopePayload,
// plugin_discovery.cpp loadIndex, plugin_package.cpp verifyManifestTrust
// (source contract below — the trust-store read is file-local behind the
// install flow), plugin_snapshot.cpp verifyPluginSnapshot.
#include <catch2/catch_test_macros.hpp>

#include "exprs/ipc_envelope.h"
#include "exprs/plugin_discovery.h"
#include "exprs/plugin_snapshot.h"
#include "platform/portable.h"

#include <cstdio>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <random>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <json/json.h>
#include <string>
#include <system_error>
#include <vector>

namespace
{

std::string deepNestedArray( int depth )
{
  std::string text;
  for ( int i = 0; i < depth; ++i )
    text += '[';
  text += '1';
  for ( int i = 0; i < depth; ++i )
    text += ']';
  return text;
}

void writeFile( const std::filesystem::path &path, const std::string &text )
{
  std::filesystem::create_directories( path.parent_path() );
  std::ofstream out( path, std::ios::binary | std::ios::trunc );
  REQUIRE( static_cast<bool>( out ) );
  out.write( text.data(), static_cast<std::streamsize>( text.size() ) );
}

std::string readFileText( const std::filesystem::path &path )
{
  std::ifstream input( path, std::ios::binary );
  REQUIRE( static_cast<bool>( input ) );
  return std::string( std::istreambuf_iterator<char>( input ), std::istreambuf_iterator<char>() );
}

std::string envelopeWithDeepParams( int depth )
{
  return std::string( R"({"v":1,"type":"request","id":7,"method":"probe","params":{"payload":)" ) +
         deepNestedArray( depth ) + "}}";
}

std::string snapshotMarkerWithDeepPayload( int depth )
{
  return std::string( R"({"pluginId":"probe.plugin","files":0,"bytes":0,"payload":)" ) +
         deepNestedArray( depth ) + "}";
}

// Random suffixes plus RAII cleanup: ::clock() is process CPU time, so
// concurrently started copies of this binary used to choose almost identical
// temp names and delete each other's fixtures.
struct TempDir
{
  explicit TempDir( const std::string &prefix )
  {
    static std::atomic<int> counter{ 0 };
    std::random_device random;
    path = std::filesystem::temp_directory_path() /
           ( prefix + "_" + std::to_string( random() ) + std::to_string( random() ) +
             "_" + std::to_string( counter.fetch_add( 1 ) ) );
    std::filesystem::create_directories( path );
  }
  ~TempDir()
  {
    std::error_code error;
    std::filesystem::remove_all( path, error );
  }
  TempDir( const TempDir & ) = delete;
  TempDir &operator=( const TempDir & ) = delete;

  std::filesystem::path path;
};

std::string genericPathUtf8( const std::filesystem::path &path )
{
  std::string utf8 = sicnu::portable::pathToUtf8( path );
#if defined( _WIN32 )
  std::replace( utf8.begin(), utf8.end(), '\\', '/' );
#endif
  return utf8;
}

long long modificationTicks( const std::filesystem::path &path )
{
  std::error_code error;
  const auto time = std::filesystem::last_write_time( path, error );
  return error ? 0 : static_cast<long long>( time.time_since_epoch().count() );
}

// Same cache fingerprint contract as plugin_discovery.cpp ("<size>:<fnv64>").
std::string contentFingerprint( const std::filesystem::path &path )
{
  std::ifstream input( path, std::ios::binary );
  REQUIRE( static_cast<bool>( input ) );
  std::uint64_t hash = 1469598103934665603ULL;
  std::uint64_t size = 0;
  char byte = 0;
  while ( input.get( byte ) )
  {
    hash ^= static_cast<unsigned char>( byte );
    hash *= 1099511628211ULL;
    ++size;
  }
  char hex[17];
  std::snprintf( hex, sizeof hex, "%016llx", static_cast<unsigned long long>( hash ) );
  return std::to_string( size ) + ":" + hex;
}

Json::Value nestedArrayValue( int depth )
{
  Json::Value nested( 1 );
  for ( int i = 0; i < depth; ++i )
  {
    Json::Value parent( Json::arrayValue );
    parent.append( nested );
    nested = parent;
  }
  return nested;
}

} // namespace

TEST_CASE( "decodeEnvelopePayload round-trips an encoded envelope through the bounded reader",
           "[sdk][jsonio_sites][ipc_envelope]" )
{
  exprs::Ipc::Envelope envelope;
  envelope.type = exprs::Ipc::MessageType::Request;
  envelope.id = 42;
  envelope.method = "manifest.list";
  envelope.params["root"] = "/plugins";
  const Json::Value encoded = exprs::Ipc::encodeEnvelope( envelope );
  const std::string payload = Json::writeString( Json::StreamWriterBuilder(), encoded );
  REQUIRE( !payload.empty() );

  exprs::Ipc::Envelope decoded;
  std::string error;
  REQUIRE( exprs::Ipc::decodeEnvelopePayload( payload, decoded, error ) );
  CHECK( decoded.id == 42 );
  CHECK( decoded.method == "manifest.list" );
  CHECK( decoded.params["root"].asString() == "/plugins" );
}

TEST_CASE( "decodeEnvelopePayload refuses a depth-bombed frame with the typed E6002 error",
           "[sdk][jsonio_sites][ipc_envelope]" )
{
  exprs::Ipc::Envelope decoded;
  std::string error;

  // The envelope itself is schema-valid; only params.payload is deep. The
  // reader pin is 128 and jsoncpp refuses at the limit: root + params + 125
  // array levels is the deepest accepted shape, one more array level fails.
  REQUIRE( exprs::Ipc::decodeEnvelopePayload( envelopeWithDeepParams( 125 ), decoded, error ) );
  CHECK( decoded.method == "probe" );

  decoded = exprs::Ipc::Envelope();
  error.clear();
  REQUIRE_FALSE( exprs::Ipc::decodeEnvelopePayload( envelopeWithDeepParams( 126 ), decoded, error ) );
  CHECK( error.find( "frame payload is not valid JSON" ) != std::string::npos );
  CHECK( error.find( "E6002" ) != std::string::npos );
}

TEST_CASE( "verifyPluginSnapshot accepts a well-formed completion marker and refuses a depth bomb",
           "[sdk][jsonio_sites][plugin_snapshot]" )
{
  const TempDir scratch( "jsonio_snapshot" );
  const std::filesystem::path dir = scratch.path;
  writeFile( dir / std::filesystem::path( exprs::kPluginSnapshotMarker ),
             R"({"pluginId": "probe.plugin", "files": 0, "bytes": 0})" );

  std::string error;
  REQUIRE( exprs::verifyPluginSnapshot( dir.string(), "probe.plugin", error ) );
  CHECK( error.empty() );

  // Schema-valid marker: the depth lives in an optional payload field, so the
  // object-shape check cannot masquerade as depth protection. The marker pin
  // is 32; root object + 30 array levels is accepted, one more reaches the
  // first refused depth.
  const TempDir boundaryScratch( "jsonio_snapshot_boundary" );
  writeFile( boundaryScratch.path / std::filesystem::path( exprs::kPluginSnapshotMarker ),
             snapshotMarkerWithDeepPayload( 30 ) );
  error.clear();
  REQUIRE( exprs::verifyPluginSnapshot( boundaryScratch.path.string(), "probe.plugin", error ) );

  const TempDir bombScratch( "jsonio_snapshot_bomb" );
  writeFile( bombScratch.path / std::filesystem::path( exprs::kPluginSnapshotMarker ),
             snapshotMarkerWithDeepPayload( 31 ) );
  std::string bombError;
  REQUIRE_FALSE( exprs::verifyPluginSnapshot( bombScratch.path.string(), "probe.plugin", bombError ) );
  CHECK( bombError == "snapshot marker does not parse" );
}

TEST_CASE( "plugin discovery scan ignores a depth-bombed index cache instead of trusting it",
           "[sdk][jsonio_sites][plugin_discovery]" )
{
  // A bare top-level array cannot distinguish depth rejection from the cache
  // object-shape check. This fixture instead creates a schema-valid cache hit
  // whose payload is too deep: when the depth pin works, the whole cache is
  // ignored and the intentionally broken on-disk manifest scans as Broken;
  // if the pin is removed, the forged valid cached manifest is trusted and
  // the record becomes Discovered.
  const TempDir rootScratch( "jsonio_disc_depth" );
  const std::filesystem::path root = rootScratch.path;
  const std::filesystem::path pluginDir = root / "probe.cache";
  const std::filesystem::path manifestPath = pluginDir / "plugin.json";
  writeFile( manifestPath,
             R"({"manifest_version":1,"id":"probe.cache","name":"Cache Probe","version":"1.0.0","api_version":"3.0","abi_version":1,"entrypoint_kind":"manifest","operators":[]})" );

  exprs::PluginDiscoveryOptions options;
  options.useCache = true;
  options.roots = { root.string() };
  exprs::PluginDiagnosticLog seedLog;
  const std::vector<exprs::PluginRecord> seedRecords = exprs::PluginDiscovery::scan( options, seedLog );
  REQUIRE( seedRecords.size() == 1 );
  REQUIRE( seedRecords.front().state == exprs::PluginState::Discovered );
  const std::filesystem::path indexPath = root / ".exprs-manifest-index.json";
  REQUIRE( std::filesystem::exists( indexPath ) );

  // The bytes on disk are now broken, but the cache entry still carries the
  // previously valid manifest. Re-stamp mtime/content so the entry is a real
  // cache hit whenever the deep index parses at all.
  writeFile( manifestPath, "[1]" );
  Json::Value cache;
  Json::Reader reader;
  const std::string cacheText = readFileText( indexPath );
  REQUIRE( reader.parse( cacheText, cache, false ) );
  const std::string dirKey = genericPathUtf8( pluginDir );
  REQUIRE( cache.isMember( dirKey ) );
  cache[dirKey]["mtime"] = static_cast<Json::Int64>( modificationTicks( manifestPath ) );
  cache[dirKey]["content"] = contentFingerprint( manifestPath );
  cache["payload"] = nestedArrayValue( 126 ); // root + 126 array levels is the deepest accepted shape
  writeFile( indexPath, Json::writeString( Json::StreamWriterBuilder(), cache ) );

  // Positive control first: the same re-stamped cache entry is trusted at the
  // pin-1 depth boundary, even though the manifest bytes on disk are broken.
  // Without this control, a wrong cache key/fingerprint would make the depth
  // check below vacuous.
  exprs::PluginDiagnosticLog hitLog;
  const std::vector<exprs::PluginRecord> hitRecords = exprs::PluginDiscovery::scan( options, hitLog );
  REQUIRE( hitRecords.size() == 1 );
  REQUIRE( hitRecords.front().state == exprs::PluginState::Discovered );

  const std::string hitCacheText = readFileText( indexPath );
  REQUIRE( reader.parse( hitCacheText, cache, false ) );
  cache["payload"] = nestedArrayValue( 127 ); // root + 127 array levels hits depth 128
  writeFile( indexPath, Json::writeString( Json::StreamWriterBuilder(), cache ) );

  exprs::PluginDiagnosticLog scanLog;
  const std::vector<exprs::PluginRecord> records = exprs::PluginDiscovery::scan( options, scanLog );
  REQUIRE( records.size() == 1 );
  CHECK( records.front().state == exprs::PluginState::Broken );
}

TEST_CASE( "decodeEnvelopePayload leaves the byte bound to the framing layer: a flood-size response decodes",
           "[sdk][jsonio_sites][ipc_envelope]" )
{
  // Regression lock (#2862, D-017): master's decoder had no byte cap. An
  // earlier 1 MiB cap here refused the ~1 MiB plugin response that
  // test_plugin_host_process "protocol 1.2 directional caps" sends under a
  // 4 MiB response quota. The framing layer admits a payload against the
  // negotiated cap on both sides, so the decoder must not carry a cap of its
  // own — only the depth bound applies (depth-bomb case above).
  const auto makePayload = []( std::size_t paddingBytes ) {
    exprs::Ipc::Envelope envelope;
    envelope.type = exprs::Ipc::MessageType::Request;
    envelope.id = 7;
    envelope.method = "manifest.list";
    envelope.params["padding"] = std::string( paddingBytes, 'x' );
    return Json::writeString( Json::StreamWriterBuilder(), exprs::Ipc::encodeEnvelope( envelope ) );
  };
  exprs::Ipc::Envelope decoded;
  std::string error;

  // The negotiated-path test's exact size.
  const std::string flood = makePayload( 1024 * 1024 );
  REQUIRE( flood.size() > 1024 * 1024 );
  REQUIRE( exprs::Ipc::decodeEnvelopePayload( flood, decoded, error ) );
  CHECK( decoded.params["padding"].asString().size() == 1024 * 1024 );

  // Just under the 4 MiB response quota that test negotiates.
  const std::string quota = makePayload( 4 * 1024 * 1024 - 256 );
  REQUIRE( quota.size() <= 4 * 1024 * 1024 );
  REQUIRE( exprs::Ipc::decodeEnvelopePayload( quota, decoded, error ) );
  CHECK( decoded.params["padding"].asString().size() == 4 * 1024 * 1024 - 256 );
}

TEST_CASE( "verifyPluginSnapshot refuses a marker larger than the 64 KiB read cap",
           "[sdk][jsonio_sites][plugin_snapshot]" )
{
  // Shallow and byte-legal — the SIZE is the offense; the refusal comes from
  // the pre-slurp size check, before any read proportional to the file.
  const TempDir scratch( "jsonio_snapshot_oversize" );
  const std::filesystem::path dir = scratch.path;
  writeFile( dir / std::filesystem::path( exprs::kPluginSnapshotMarker ),
             R"({"pluginId": "probe.plugin", "padding": ")" + std::string( 64 * 1024, 'x' ) + R"("})" );

  std::string error;
  REQUIRE_FALSE( exprs::verifyPluginSnapshot( dir.string(), "probe.plugin", error ) );
  CHECK( error == "snapshot marker is unreadable: exceeds the 64 KiB cap" );
}

TEST_CASE( "verifyPluginSnapshot resolves a non-ASCII snapshot directory path",
           "[sdk][jsonio_sites][plugin_snapshot]" )
{
  // R2-F02: the marker read opens through portable::pathFromUtf8 (a narrow
  // std::string open does not resolve non-ASCII paths on Windows). "实验" is
  // spelled as explicit UTF-8 bytes (compiler-source-encoding independent)
  // and the directory is rendered with pathToUtf8 — never path::string().
  const TempDir scratch( "jsonio_snapshot_\xe5\xae\x9e\xe9\xaa\x8c" );
  const std::filesystem::path dir = scratch.path;
  writeFile( dir / std::filesystem::path( exprs::kPluginSnapshotMarker ),
             R"({"pluginId": "probe.plugin", "files": 0, "bytes": 0})" );

  std::string error;
  REQUIRE( exprs::verifyPluginSnapshot( sicnu::portable::pathToUtf8( dir ), "probe.plugin", error ) );
  CHECK( error.empty() );
}
