// test_safe_mode.cpp — GOAL 02 WP-B contract suite for the Qt-free one-shot
// safe-mode state: marker write/read/clear, one-shot consumption, backend
// override preservation across the marker (crash-safe restore), corrupted
// marker tolerance, process flag round trip. Links Catch2 + Sicnu::session_core.
#include <vector>
#include "support/exprs_test_env.h"
#include <catch2/catch_test_macros.hpp>

#include "app/session/safe_mode.h"

#include <atomic>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

#include "support/sicnu_test_portability.h"

namespace
{

std::filesystem::path makeTempDir( const char *tag )
{
  static std::atomic<int> counter{ 0 };
  const auto base = std::filesystem::temp_directory_path() / "sicnu-safe-mode-tests";
  std::filesystem::create_directories( base );
  const auto dir = base / ( tag + std::to_string( sicnu_test::pid() ) + "-" +
                            std::to_string( counter.fetch_add( 1 ) ) );
  std::filesystem::create_directories( dir );
  // TE-16-F10: remove every temp directory created by this run at exit.
  struct Registry
  {
    std::vector<std::filesystem::path> dirs;
    std::filesystem::path baseDir;
    ~Registry()
    {
      std::error_code ec;
      for ( const auto &d : dirs )
        std::filesystem::remove_all( d, ec );
      std::filesystem::remove( baseDir, ec );
    }
  };
  static Registry registry;
  registry.baseDir = base;
  registry.dirs.push_back( dir );
  return dir;
}

} // namespace

using namespace sicnu::app::session;


namespace
{
void portableSetEnv( const char *name, const char *value )
{
#ifdef _WIN32
  if ( value )
    _putenv_s( name, value );
  else
    _putenv_s( name, "" );
#else
  if ( value )
    ::setenv( name, value, 1 );
  else
    ::unsetenv( name );
#endif
}
} // namespace

TEST_CASE( "request marker round trip and one-shot consumption", "[safe_mode]" )
{
  const auto dir = makeTempDir( "oneshot" );
  const std::string sessionDir = dir.string();

  SECTION( "absent marker reads invalid" )
  {
    REQUIRE_FALSE( SafeMode::readRequestMarker( sessionDir ).valid );
  }

  SECTION( "write → read → clear → invalid (one launch only)" )
  {
    REQUIRE( SafeMode::writeRequestMarker( sessionDir, 1700000000000LL ) );
    const SafeModeRequest read = SafeMode::readRequestMarker( sessionDir );
    REQUIRE( read.valid );
    REQUIRE( read.requestedAtMs == 1700000000000LL );
    REQUIRE( read.originalBackend.empty() );

    REQUIRE( SafeMode::clearRequestMarker( sessionDir ) );
    REQUIRE_FALSE( SafeMode::readRequestMarker( sessionDir ).valid );
    // Clearing an absent marker still succeeds.
    REQUIRE( SafeMode::clearRequestMarker( sessionDir ) );
  }
}

TEST_CASE( "backend override survives the marker for crash-safe restore", "[safe_mode]" )
{
  const auto dir = makeTempDir( "backend" );
  const std::string sessionDir = dir.string();

  SafeModeRequest request;
  request.valid = true;
  request.requestedAtMs = 1700000001000LL;
  request.originalBackend = "pi";
  REQUIRE( SafeMode::writeRequestMarkerWithState( sessionDir, request ) );

  const SafeModeRequest restored = SafeMode::readRequestMarker( sessionDir );
  REQUIRE( restored.valid );
  REQUIRE( restored.originalBackend == "pi" );

  // Empty original (backend was already Native) round trips as empty.
  SafeModeRequest nativeRequest;
  nativeRequest.valid = true;
  nativeRequest.originalBackend = "";
  REQUIRE( SafeMode::writeRequestMarkerWithState( sessionDir, nativeRequest ) );
  REQUIRE( SafeMode::readRequestMarker( sessionDir ).originalBackend.empty() );
}

TEST_CASE( "corrupted or foreign markers degrade to invalid, never fatal", "[safe_mode]" )
{
  const auto dir = makeTempDir( "corrupt" );
  const auto marker = dir / "safe-mode-once.json";

  SECTION( "unparsable" )
  {
    std::ofstream out( marker, std::ios::binary );
    out << "{ safe-mode, maybe?";
    REQUIRE_FALSE( SafeMode::readRequestMarker( dir.string() ).valid );
  }

  SECTION( "foreign schema" )
  {
    std::ofstream out( marker, std::ios::binary );
    out << "{\"schema\":\"nope/1\",\"requestedAtMs\":5}";
    REQUIRE_FALSE( SafeMode::readRequestMarker( dir.string() ).valid );
  }

  SECTION( "empty session dir" )
  {
    REQUIRE_FALSE( SafeMode::writeRequestMarker( "", 1LL ) );
    REQUIRE_FALSE( SafeMode::readRequestMarker( "" ).valid );
    // An empty dir refuses every marker operation.
    REQUIRE_FALSE( SafeMode::clearRequestMarker( "" ) );
  }
}

TEST_CASE( "engagement channels", "[safe_mode]" )
{
  SECTION( "argv --safe-mode engages" )
  {
    char arg0[] = "sicnu_geo_rs";
    char arg1[] = "--safe-mode";
    char arg2[] = "--mcp";
    char *argv[] = { arg0, arg1, arg2, nullptr };
    REQUIRE( SafeMode::engagedFromArgv( 3, argv ) );
    char *argvNo[] = { arg0, arg2, nullptr };
    REQUIRE_FALSE( SafeMode::engagedFromArgv( 2, argvNo ) );
  }

  SECTION( "environment channel reads SICNU_SAFE_MODE (real env)" )
  {
    portableSetEnv( "SICNU_SAFE_MODE", "1" );
    REQUIRE( SafeMode::engagedFromEnvironment() );
    portableSetEnv( "SICNU_SAFE_MODE", "0" );
    REQUIRE_FALSE( SafeMode::engagedFromEnvironment() );
    portableSetEnv( "SICNU_SAFE_MODE", "" );
    REQUIRE_FALSE( SafeMode::engagedFromEnvironment() );
    portableSetEnv( "SICNU_SAFE_MODE" , nullptr );
  }

  SECTION( "process flag round trip" )
  {
    REQUIRE_FALSE( safeModeActive() );
    setSafeModeActive( true );
    REQUIRE( safeModeActive() );
    setSafeModeActive( false );
    REQUIRE_FALSE( safeModeActive() );
  }
}

TEST_CASE( "backend override forces Native and restores the original", "[safe_mode]" )
{
  SECTION( "pi → native with restore duty" )
  {
    std::string stored = "pi";
    const std::string original = forceConversationBackendNative(
      [&stored] { return stored; },
      [&stored]( const std::string &v ) { stored = v; } );
    REQUIRE( original == "pi" );
    REQUIRE( stored == kNativeBackend );

    // …and the restore path puts the user's choice back.
    REQUIRE( restoreConversationBackend( original,
                                         [&stored]( const std::string &v ) { stored = v; } ) );
    REQUIRE( stored == "pi" );
  }

  SECTION( "already-native → no override, nothing to restore" )
  {
    std::string stored = "native";
    const std::string original = forceConversationBackendNative(
      [&stored] { return stored; },
      [&stored]( const std::string &v ) { stored = v; } );
    REQUIRE( original.empty() );
    REQUIRE( stored == kNativeBackend );
    REQUIRE_FALSE( restoreConversationBackend( original,
                                               [&stored]( const std::string &v ) { stored = v; } ) );
  }

  SECTION( "unset backend behaves like native" )
  {
    std::string stored;
    const std::string original = forceConversationBackendNative(
      [&stored] { return stored; },
      [&stored]( const std::string &v ) { stored = v; } );
    REQUIRE( original.empty() );
    REQUIRE( stored.empty() );
  }

  SECTION( "exact key binding: the accessor names the real preference key" )
  {
    // The core constant the copilot dock reads (agent_copilot_dock_widget.cpp
    // builds the same literal) — a rename here breaks the fallback silently,
    // so pin it.
    REQUIRE( std::string( kConversationBackendKey ) == "agent/conversationBackend" );
    REQUIRE( std::string( kNativeBackend ) == "native" );
  }
}
