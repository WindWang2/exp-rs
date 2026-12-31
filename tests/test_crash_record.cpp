// test_crash_record.cpp — GOAL 02 WP-B contract suite for the Qt-free crash
// record core: marker lifecycle (arm → clean), startup triage (Clean /
// Crashed / Unclean), record generation with the bounded live payload
// (notifications ≤ 20, tasks ≤ 20), torn-record tolerance. Links
// Catch2 + Sicnu::session_core only.
#include <catch2/catch_test_macros.hpp>

#include "app/session/crash_record.h"
#include "platform/jsonio.h"

#include <json/json.h>

#include <atomic>
#include <filesystem>
#include <fstream>
#include <string>
#include "support/sicnu_test_portability.h"

namespace
{

std::filesystem::path makeTempDir( const char *tag )
{
  static std::atomic<int> counter{ 0 };
  const auto base = std::filesystem::temp_directory_path() / "sicnu-crash-tests";
  std::filesystem::create_directories( base );
  const auto dir = base / ( tag + std::to_string( sicnu_test::pid() ) + "-" +
                            std::to_string( counter.fetch_add( 1 ) ) );
  std::filesystem::create_directories( dir );
  return dir;
}

std::string readFile( const std::filesystem::path &p )
{
  std::ifstream in( p, std::ios::binary );
  std::ostringstream buffer;
  buffer << in.rdbuf();
  return buffer.str();
}

void writeFile( const std::filesystem::path &p, const std::string &bytes )
{
  std::ofstream out( p, std::ios::binary );
  out << bytes;
}

} // namespace

using namespace sicnu::app::session;

TEST_CASE( "arm + clean exit cycle leaves no markers", "[crash_record]" )
{
  const auto dir = makeTempDir( "clean" );
  const std::string sessionDir = dir.string();

  REQUIRE( CrashRecord::armSession( sessionDir, "build-1", 1700000000000LL ) );
  REQUIRE( std::filesystem::exists( dir / "session-live.json" ) );

  REQUIRE( CrashRecord::markCleanExit( sessionDir ) );
  REQUIRE_FALSE( std::filesystem::exists( dir / "session-live.json" ) );
  REQUIRE_FALSE( std::filesystem::exists( dir / "crash-record.json" ) );
  // Idempotent.
  REQUIRE( CrashRecord::markCleanExit( sessionDir ) );
}

TEST_CASE( "startup triage distinguishes Clean / Crashed / Unclean", "[crash_record]" )
{
  const auto dir = makeTempDir( "triage" );
  const std::string sessionDir = dir.string();

  SECTION( "nothing on disk → Clean" )
  {
    REQUIRE( CrashRecord::detectAtStartup( sessionDir ).state ==
             CrashRecord::StartupState::Clean );
  }

  SECTION( "liveness marker only → Unclean (SIGKILL / power loss)" )
  {
    REQUIRE( CrashRecord::armSession( sessionDir, "build-1", 1LL ) );
    REQUIRE( CrashRecord::detectAtStartup( sessionDir ).state ==
             CrashRecord::StartupState::Unclean );
  }

  SECTION( "crash record beats a stale liveness marker → Crashed" )
  {
    REQUIRE( CrashRecord::armSession( sessionDir, "build-1", 1LL ) );
    REQUIRE( CrashRecord::writeCrashRecordSync( sessionDir, "build-1", "SIGSEGV",
                                                1700000001000LL ) );
    const auto detection = CrashRecord::detectAtStartup( sessionDir );
    REQUIRE( detection.state == CrashRecord::StartupState::Crashed );
    REQUIRE_FALSE( detection.crashRecordJson.empty() );
    const CrashRecordData data = CrashRecord::parseCrashRecord( detection.crashRecordJson );
    REQUIRE( data.valid );
    REQUIRE( data.signal == "SIGSEGV" );
    REQUIRE( data.buildId == "build-1" );
    REQUIRE( data.crashedAtMs == 1700000001000LL );
  }

  SECTION( "empty session dir degrades to Clean with a reason" )
  {
    const auto detection = CrashRecord::detectAtStartup( "" );
    REQUIRE( detection.state == CrashRecord::StartupState::Clean );
    REQUIRE_FALSE( detection.error.empty() );
  }
}

TEST_CASE( "generated record embeds the bounded live payload", "[crash_record]" )
{
  const auto dir = makeTempDir( "payload" );
  const std::string sessionDir = dir.string();

  std::vector<CrashRecordEntry> notifications;
  for ( int i = 0; i < 20; ++i )
  {
    CrashRecordEntry entry;
    entry.severity = "error";
    entry.title = "任务失败 " + std::to_string( i );
    entry.detail = "details";
    entry.atMs = 1700000000000LL + i;
    notifications.push_back( entry );
  }
  std::vector<CrashTaskEntry> tasks;
  for ( int i = 0; i < 20; ++i )
  {
    CrashTaskEntry entry;
    entry.name = "rs:pca " + std::to_string( i );
    entry.status = "Failed";
    entry.startMs = 1700000000000LL + i;
    tasks.push_back( entry );
  }

  CrashRecord::publishLivePayload( CrashRecord::buildLivePayload( notifications, tasks ) );
  REQUIRE( CrashRecord::writeCrashRecordSync( sessionDir, "build-9", "SIGABRT",
                                              1700000005000LL ) );

  const CrashRecordData data = CrashRecord::readCrashRecord( sessionDir );
  REQUIRE( data.valid );
  REQUIRE( data.signal == "SIGABRT" );
  REQUIRE( data.notifications.isArray() );
  REQUIRE( data.tasks.isArray() );
  REQUIRE( static_cast<int>( data.notifications.size() ) == 20 );
  REQUIRE( static_cast<int>( data.tasks.size() ) == 20 );
  REQUIRE( data.notifications[ 0 ][ "title" ].asString() == "任务失败 0" );
  REQUIRE( data.tasks[ 19 ][ "name" ].asString() == "rs:pca 19" );

  SECTION( "payload above the cap is clamped at build time" )
  {
    std::vector<CrashRecordEntry> overflow;
    for ( int i = 0; i < 25; ++i )
    {
      CrashRecordEntry entry;
      entry.severity = "info";
      entry.title = "n" + std::to_string( i );
      overflow.push_back( entry );
    }
    const std::string fragment = CrashRecord::buildLivePayload( overflow, {} );
    REQUIRE( fragment.find( "\"notifications\"" ) != std::string::npos );
    CrashRecord::publishLivePayload( fragment );
    REQUIRE( CrashRecord::writeCrashRecordSync( sessionDir, "build-9", "SIGABRT",
                                                1700000005000LL ) );
    const CrashRecordData clamped = CrashRecord::readCrashRecord( sessionDir );
    REQUIRE( clamped.valid );
    REQUIRE( static_cast<int>( clamped.notifications.size() ) == 20 );
    REQUIRE( clamped.tasks.isArray() );
    REQUIRE( clamped.tasks.empty() );
  }
}

// Sequential verification (review #2 F-09): these cases prove the
// double-buffer SELECTION logic (a write after publish B never shows A).
// True concurrent handler-vs-publisher safety is argued from the
// release/acquire index swap, not exercised here — an in-process test
// cannot deliver a real signal on another thread mid-publish.
TEST_CASE( "payload swap is atomic — handler sees whole payloads", "[crash_record]" )
{
  // Publish A, then B; the record written after each publish must contain
  // exactly one of them, never a mix or a torn fragment.
  const auto dir = makeTempDir( "swap" );
  const std::string sessionDir = dir.string();

  const std::string payloadA =
    CrashRecord::buildLivePayload( { { "error", "payload-A", "", 1LL } }, {} );
  const std::string payloadB =
    CrashRecord::buildLivePayload( { { "error", "payload-B", "", 2LL } }, {} );

  CrashRecord::publishLivePayload( payloadA );
  REQUIRE( CrashRecord::writeCrashRecordSync( sessionDir, "b", "SIGSEGV", 1LL ) );
  std::string bytes = readFile( dir / "crash-record.json" );
  REQUIRE( bytes.find( "payload-A" ) != std::string::npos );
  REQUIRE( bytes.find( "payload-B" ) == std::string::npos );

  CrashRecord::publishLivePayload( payloadB );
  REQUIRE( CrashRecord::writeCrashRecordSync( sessionDir, "b", "SIGSEGV", 2LL ) );
  bytes = readFile( dir / "crash-record.json" );
  REQUIRE( bytes.find( "payload-B" ) != std::string::npos );
  REQUIRE( bytes.find( "payload-A" ) == std::string::npos );
}

TEST_CASE( "torn or foreign crash records never crash the reader", "[crash_record]" )
{
  const auto dir = makeTempDir( "torn" );

  SECTION( "unparsable bytes" )
  {
    writeFile( dir / "crash-record.json", "{\"schema\":\"sicnu.crash-rec" );
    const CrashRecordData data = CrashRecord::readCrashRecord( dir.string() );
    REQUIRE_FALSE( data.valid );
    REQUIRE_FALSE( data.error.empty() );
  }

  SECTION( "foreign schema" )
  {
    writeFile( dir / "crash-record.json",
               "{\"schema\":\"other/3\",\"buildId\":\"x\",\"signal\":\"SIGX\",\"crashedAtMs\":1}" );
    REQUIRE_FALSE( CrashRecord::readCrashRecord( dir.string() ).valid );
  }

  SECTION( "missing file" )
  {
    REQUIRE_FALSE( CrashRecord::readCrashRecord( dir.string() ).valid );
  }
}

// UI3-02-F15: an oversized payload must stay a VALID JSON fragment — the
// old raw byte clamp cut mid-token and made the live record unparseable,
// dropping the recent notifications and task diagnostics on recovery.
TEST_CASE( "oversized live payload shrinks by entries, never by raw bytes",
           "[crash_record][w2-r10]" )
{
  std::vector<CrashRecordEntry> notes;
  for ( int i = 0; i < 40; ++i )
  {
    CrashRecordEntry entry;
    entry.severity = "error";
    entry.title = "task diagnostic";
    entry.detail = std::string( 2048, 'x' ); // 40 * ~2 KiB > the 32 KiB cap
    entry.atMs = i;
    notes.push_back( entry );
  }
  const std::string fragment = CrashRecord::buildLivePayload( notes, {} );
  REQUIRE( fragment.size() < 32 * 1024 );

  // The fragment is embedded verbatim between the handler's record braces
  // (`header,` + fragment + `}`) — wrapped the same way it must parse as a
  // JSON OBJECT.
  Json::Value parsed;
  std::string errors;
  REQUIRE( sicnu::jsonio::parseBounded( "{" + fragment + "}", parsed, &errors, 32, 64 * 1024 ) );
  REQUIRE( parsed.isObject() );
  REQUIRE( parsed.isMember( "notifications" ) );
  REQUIRE( parsed.isMember( "tasks" ) );
  // Shrinking dropped ENTRIES, never bytes: every surviving notification is
  // a complete record.
  REQUIRE( parsed["notifications"].isArray() );
  REQUIRE( static_cast<int>( parsed["notifications"].size() ) < 40 );
  for ( const auto &note : parsed["notifications"] )
    REQUIRE( note["detail"].asString() == std::string( 2048, 'x' ) );

  // A single entry larger than the whole slot: the limit case degrades to
  // the minimal valid document with an explicit truncation marker.
  std::vector<CrashRecordEntry> giant;
  CrashRecordEntry one;
  one.severity = "error";
  one.title = "giant";
  one.detail = std::string( 64 * 1024, 'g' );
  giant.push_back( one );
  const std::string minimal = CrashRecord::buildLivePayload( giant, {} );
  REQUIRE( minimal == "\"notifications\":[],\"tasks\":[],\"truncated\":true" );

  // The publish seam holds the same invariant for a caller that bypasses
  // the builder: an oversized raw fragment still yields a parseable record.
  const auto dir = makeTempDir( "oversized-publish" );
  CrashRecord::publishLivePayload( std::string( 64 * 1024, 'x' ) );
  REQUIRE( CrashRecord::writeCrashRecordSync( dir.string(), "build-9", "SIGSEGV", 1LL ) );
  const CrashRecordData data = CrashRecord::readCrashRecord( dir.string() );
  REQUIRE( data.valid );
  REQUIRE( data.notifications.isArray() );
  REQUIRE( data.notifications.empty() );
  REQUIRE( readFile( dir / "crash-record.json" ).find( "\"truncated\":true" ) != std::string::npos );
}
