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

#include <filesystem>
#include <fstream>
#include <json/json.h>
#include <string>
#include <system_error>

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
  REQUIRE_FALSE( exprs::Ipc::decodeEnvelopePayload( deepNestedArray( 500 ), decoded, error ) );
  CHECK( error.find( "frame payload is not valid JSON" ) != std::string::npos );
  CHECK( error.find( "E6002" ) != std::string::npos );
}

TEST_CASE( "verifyPluginSnapshot accepts a well-formed completion marker and refuses a depth bomb",
           "[sdk][jsonio_sites][plugin_snapshot]" )
{
  const std::filesystem::path dir =
      std::filesystem::temp_directory_path() / ( "jsonio_snapshot_" + std::to_string( ::clock() ) );
  writeFile( dir / std::filesystem::path( exprs::kPluginSnapshotMarker ),
             R"({"pluginId": "probe.plugin", "files": 0, "bytes": 0})" );

  std::string error;
  REQUIRE( exprs::verifyPluginSnapshot( dir.string(), "probe.plugin", error ) );
  CHECK( error.empty() );

  const std::filesystem::path bombDir =
      std::filesystem::temp_directory_path() / ( "jsonio_snapshot_bomb_" + std::to_string( ::clock() ) );
  writeFile( bombDir / std::filesystem::path( exprs::kPluginSnapshotMarker ), deepNestedArray( 500 ) );
  std::string bombError;
  REQUIRE_FALSE( exprs::verifyPluginSnapshot( bombDir.string(), "probe.plugin", bombError ) );
  CHECK( bombError == "snapshot marker does not parse" );
}

TEST_CASE( "plugin discovery scan treats a depth-bombed index cache exactly like an empty one",
           "[sdk][jsonio_sites][plugin_discovery]" )
{
  // loadIndex is file-local behind scan(); its documented refusal is "ignore
  // the cache and rescan" — observable as identical scan outcomes whether
  // the cache parses or not.
  const std::filesystem::path bombRoot =
      std::filesystem::temp_directory_path() / ( "jsonio_disc_bomb_" + std::to_string( ::clock() ) );
  writeFile( bombRoot / ".exprs-manifest-index.json", deepNestedArray( 500 ) );
  const std::filesystem::path emptyRoot =
      std::filesystem::temp_directory_path() / ( "jsonio_disc_empty_" + std::to_string( ::clock() ) );
  writeFile( emptyRoot / ".exprs-manifest-index.json", R"({})" );

  exprs::PluginDiscoveryOptions options;
  options.useCache = true;
  options.roots = { bombRoot.string() };
  exprs::PluginDiagnosticLog bombLog;
  std::vector<exprs::PluginRecord> bombRecords;
  REQUIRE_NOTHROW( bombRecords = exprs::PluginDiscovery::scan( options, bombLog ) );
  CHECK( bombRecords.empty() );

  options.roots = { emptyRoot.string() };
  exprs::PluginDiagnosticLog emptyLog;
  const std::vector<exprs::PluginRecord> emptyRecords =
      exprs::PluginDiscovery::scan( options, emptyLog );
  CHECK( emptyRecords.empty() );
}

TEST_CASE( "decodeEnvelopePayload bounds the payload at 1 MiB with the typed E6002 refusal",
           "[sdk][jsonio_sites][ipc_envelope]" )
{
  // Shallow and byte-legal — the SIZE is the offense. A payload just under
  // the cap still decodes, so the bound is pinned from both sides.
  const auto makePayload = []( std::size_t paddingBytes ) {
    exprs::Ipc::Envelope envelope;
    envelope.type = exprs::Ipc::MessageType::Request;
    envelope.id = 7;
    envelope.method = "manifest.list";
    envelope.params["padding"] = std::string( paddingBytes, 'x' );
    return Json::writeString( Json::StreamWriterBuilder(), exprs::Ipc::encodeEnvelope( envelope ) );
  };
  const std::string under = makePayload( 1024 * 1024 - 256 );
  const std::string over = makePayload( 1024 * 1024 );
  REQUIRE( under.size() <= 1024 * 1024 );
  REQUIRE( over.size() > 1024 * 1024 );

  exprs::Ipc::Envelope decoded;
  std::string error;
  REQUIRE( exprs::Ipc::decodeEnvelopePayload( under, decoded, error ) );
  CHECK( decoded.params["padding"].asString().size() == 1024 * 1024 - 256 );

  REQUIRE_FALSE( exprs::Ipc::decodeEnvelopePayload( over, decoded, error ) );
  CHECK( error.find( "E6002" ) != std::string::npos );
  CHECK( error.find( "1048576-byte bound" ) != std::string::npos );
}

TEST_CASE( "verifyPluginSnapshot refuses a marker larger than the 64 KiB read cap",
           "[sdk][jsonio_sites][plugin_snapshot]" )
{
  // Shallow and byte-legal — the SIZE is the offense; the refusal comes from
  // the pre-slurp size check, before any read proportional to the file.
  const std::filesystem::path dir =
      std::filesystem::temp_directory_path() / ( "jsonio_snapshot_oversize_" + std::to_string( ::clock() ) );
  std::filesystem::remove_all( dir );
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
  const std::filesystem::path dir =
      std::filesystem::temp_directory_path() /
      ( "jsonio_snapshot_\xe5\xae\x9e\xe9\xaa\x8c_" + std::to_string( ::clock() ) );
  std::filesystem::remove_all( dir );
  writeFile( dir / std::filesystem::path( exprs::kPluginSnapshotMarker ),
             R"({"pluginId": "probe.plugin", "files": 0, "bytes": 0})" );

  std::string error;
  REQUIRE( exprs::verifyPluginSnapshot( sicnu::portable::pathToUtf8( dir ), "probe.plugin", error ) );
  CHECK( error.empty() );
}
