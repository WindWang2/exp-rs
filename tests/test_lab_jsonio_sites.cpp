// JSON I/O defense-in-depth (#2862): parse equivalence + depth-bomb typed
// rejection for the lab-module session_store.cpp site (readJsonFile:
// portable::pathFromUtf8 open → 16 MiB pre-slurp size check → parseBounded
// depth 64). Harness mirrors test_lab_session_store_r16_c_t05.cpp.
#include <catch2/catch_test_macros.hpp>

#include "lab/session_store.h"
#include "platform/portable.h"

#include <QFile>
#include <QString>

#include <filesystem>
#include <fstream>
#include <string>

namespace
{

std::string makeRoot( const char *tag )
{
  const std::filesystem::path rootPath =
    std::filesystem::temp_directory_path() /
    ( "jsonio_lab_" + std::string( tag ) + "_" + std::to_string( ::clock() ) );
  const std::string root = rootPath.generic_string();
  std::filesystem::remove_all( root );
  std::filesystem::create_directories( root );
  return root;
}

sicnu::lab::SessionMeta metaFor( const std::string &labId )
{
  sicnu::lab::SessionMeta meta;
  meta.labId = labId;
  meta.studentId = "student1";
  meta.labSpecVersion = 3;
  meta.planSource = "authored_v3";
  return meta;
}

// The saved session file lives at <root>/<labId>/<studentId>-<seq>.session.json.
std::filesystem::path findSavedSessionFile( const std::string &root )
{
  for ( const auto &entry : std::filesystem::recursive_directory_iterator( root ) )
    if ( entry.is_regular_file() && entry.path().extension() == ".json" &&
         entry.path().filename().string().find( ".session.json" ) != std::string::npos )
      return entry.path();
  return {};
}

void overwriteFile( const std::filesystem::path &path, const std::string &text )
{
  std::ofstream out( path, std::ios::binary | std::ios::trunc );
  REQUIRE( static_cast<bool>( out ) );
  out.write( text.data(), static_cast<std::streamsize>( text.size() ) );
}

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

} // namespace

TEST_CASE( "LabSessionStore save/load round-trips a session through the bounded reader",
           "[lab][jsonio_sites][session_store]" )
{
  const std::string root = makeRoot( "roundtrip" );
  sicnu::lab::LabSessionStore store( root );

  const sicnu::lab::LabRuntimePlan plan; // empty plan: startSession mirrors stages only
  auto created = store.create( plan, metaFor( "lab.jsonio_probe" ), "fp-probe" );
  REQUIRE( created.ok );
  REQUIRE( store.save( created.value ).ok );

  auto loaded = store.load( created.value.sessionId, "fp-probe" );
  REQUIRE( loaded.ok );
  CHECK( loaded.value.sessionId == created.value.sessionId );
  CHECK( loaded.value.labId == "lab.jsonio_probe" );
}

TEST_CASE( "LabSessionStore turns a depth-bombed session file into a typed load failure",
           "[lab][jsonio_sites][session_store]" )
{
  const std::string root = makeRoot( "depthbomb" );
  sicnu::lab::LabSessionStore store( root );

  const sicnu::lab::LabRuntimePlan plan;
  auto created = store.create( plan, metaFor( "lab.jsonio_bomb" ), "fp-bomb" );
  REQUIRE( created.ok );
  REQUIRE( store.save( created.value ).ok );

  // Tamper: replace the saved session bytes with a 500-level nesting bomb.
  const std::filesystem::path file = findSavedSessionFile( root );
  REQUIRE( !file.empty() );
  overwriteFile( file, deepNestedArray( 500 ) );

  auto loaded = store.load( created.value.sessionId, "" );
  REQUIRE_FALSE( loaded.ok );
  REQUIRE_FALSE( loaded.diagnostics.empty() );
  CHECK( loaded.diagnostics.front().code == "lab.session.corrupt" );
}

TEST_CASE( "LabSessionStore refuses a session document larger than the 16 MiB read cap",
           "[lab][jsonio_sites][session_store]" )
{
  const std::string root = makeRoot( "oversize" );
  sicnu::lab::LabSessionStore store( root );

  const sicnu::lab::LabRuntimePlan plan;
  auto created = store.create( plan, metaFor( "lab.jsonio_oversize" ), "fp-oversize" );
  REQUIRE( created.ok );
  REQUIRE( store.save( created.value ).ok );

  // Shallow and byte-legal — the SIZE is the offense. The refusal comes from
  // the pre-slurp size check, before any allocation proportional to the file.
  const std::filesystem::path file = findSavedSessionFile( root );
  REQUIRE( !file.empty() );
  overwriteFile( file, std::string( 16 * 1024 * 1024 + 1, ' ' ) );

  auto loaded = store.load( created.value.sessionId, "" );
  REQUIRE_FALSE( loaded.ok );
  REQUIRE_FALSE( loaded.diagnostics.empty() );
  CHECK( loaded.diagnostics.front().code == "lab.session.corrupt" );
  CHECK( loaded.diagnostics.front().message.find( "exceeds the 16 MiB cap" ) != std::string::npos );
}

TEST_CASE( "LabSessionStore saves and loads a session under a non-ASCII store root",
           "[lab][jsonio_sites][session_store]" )
{
  // R2-F02: the session read opens through portable::pathFromUtf8 — a
  // narrow-string open does not resolve non-ASCII paths on Windows, so this
  // round trip locks the UTF-8 path mapping at the platform seam (it is
  // load-bearing on Windows; POSIX is byte-transparent). "实验" is spelled
  // as explicit UTF-8 bytes so the case is independent of the compiler's
  // source encoding, and the root is rendered with pathToUtf8 (never
  // path::string(), which is ACP-encoded on Windows).
  const std::filesystem::path rootPath = std::filesystem::temp_directory_path() /
                                         ( "jsonio_lab_\xe5\xae\x9e\xe9\xaa\x8c_" +
                                           std::to_string( ::clock() ) );
  std::filesystem::remove_all( rootPath );
  std::filesystem::create_directories( rootPath );
  const std::string root = sicnu::portable::pathToUtf8( rootPath );
  REQUIRE( !root.empty() );

  sicnu::lab::LabSessionStore store( root );

  const sicnu::lab::LabRuntimePlan plan;
  auto created = store.create( plan, metaFor( "lab.jsonio_utf8" ), "fp-utf8" );
  REQUIRE( created.ok );
  REQUIRE( store.save( created.value ).ok );

  auto loaded = store.load( created.value.sessionId, "fp-utf8" );
  REQUIRE( loaded.ok );
  CHECK( loaded.value.sessionId == created.value.sessionId );
}
