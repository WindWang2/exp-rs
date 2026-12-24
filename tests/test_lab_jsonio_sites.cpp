// JSON I/O defense-in-depth (#2862): parse equivalence + depth-bomb typed
// rejection for the lab-module session_store.cpp site (readJsonFile) migrated
// to sicnu::jsonio::readFileBounded + parseBounded. Harness mirrors
// test_lab_session_store_r16_c_t05.cpp.
#include <catch2/catch_test_macros.hpp>

#include "lab/session_store.h"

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
