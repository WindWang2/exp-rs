// JSON I/O defense-in-depth (#2862): parse equivalence + depth-bomb typed
// rejection for the preflight capability_mirror.cpp parseText site migrated
// to sicnu::jsonio::parseBounded (1000-pin tightened to 128, unchecked
// parseFromStream return now typed — DECISIONS D-009).
#include <catch2/catch_test_macros.hpp>

#include "preflight/capability_mirror.h"

#include <filesystem>
#include <fstream>
#include <string>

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
  std::ofstream out( path, std::ios::binary | std::ios::trunc );
  REQUIRE( static_cast<bool>( out ) );
  out.write( text.data(), static_cast<std::streamsize>( text.size() ) );
}

std::string readCorpusDoc( const char *name )
{
  const std::filesystem::path path =
      std::filesystem::path( CMAKE_SOURCE_DIR ) / "data/agent/capabilities" / name;
  std::ifstream in( path, std::ios::binary );
  std::ostringstream buffer;
  buffer << in.rdbuf();
  REQUIRE( !buffer.str().empty() );
  return buffer.str();
}

} // namespace

TEST_CASE( "CapabilityMirrorProjection loads the committed capability corpus through the bounded reader",
           "[preflight][jsonio_sites][capability_mirror]" )
{
  const std::filesystem::path dir = std::filesystem::temp_directory_path() /
                                    ( "jsonio_mirror_valid_" + std::to_string( ::clock() ) );
  std::filesystem::create_directories( dir );
  writeFile( dir / "classify.json", readCorpusDoc( "classify.json" ) );

  sicnu::preflight::CapabilityMirrorProjection mirror;
  const int loaded = mirror.loadDirectory( dir.string() );
  CHECK( loaded == 1 );
  CHECK( mirror.healthy() );
  CHECK( mirror.problems().empty() );
}

TEST_CASE( "CapabilityMirrorProjection records a depth bomb as a typed load problem",
           "[preflight][jsonio_sites][capability_mirror]" )
{
  const std::filesystem::path dir = std::filesystem::temp_directory_path() /
                                    ( "jsonio_mirror_bomb_" + std::to_string( ::clock() ) );
  std::filesystem::create_directories( dir );
  writeFile( dir / "bomb.json", deepNestedArray( 500 ) );

  sicnu::preflight::CapabilityMirrorProjection mirror;
  const int loaded = mirror.loadDirectory( dir.string() );
  CHECK( loaded == 0 );
  REQUIRE_FALSE( mirror.healthy() );
  bool bombReported = false;
  for ( const std::string &problem : mirror.problems() )
    if ( problem.find( "bomb.json" ) != std::string::npos )
      bombReported = true;
  CHECK( bombReported );
}
