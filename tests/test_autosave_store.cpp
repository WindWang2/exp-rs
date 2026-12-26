// test_autosave_store.cpp — GOAL 02 WP-A contract suite for the Qt-free
// autosave sidecar core (sicnu.autosave/1): timed marker write, atomicity
// (torn copy never reads as Ok), clean-exit clearing, corrupted sidecars are
// refused but kept. Qt-free: links Catch2 + Sicnu::session_core only.
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#include "app/session/autosave_store.h"

#include <atomic>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include <json/json.h>
#include "platform/portable.h"

namespace
{

std::filesystem::path makeTempDir( const char *tag )
{
  static std::atomic<int> counter{ 0 };
  const auto base =
    std::filesystem::temp_directory_path() / "sicnu-autosave-tests";
  std::filesystem::create_directories( base );
  const auto dir = base / ( tag + std::to_string( sicnu::portable::pid() ) + "-" +
                            std::to_string( counter.fetch_add( 1 ) ) );
  std::filesystem::create_directories( dir );
  // TE-03-F05: process-exit RAII removes every directory this run created,
  // including ones belonging to cases that failed midway.
  struct Registry
  {
    std::vector<std::filesystem::path> dirs;
    ~Registry()
    {
      std::error_code ec;
      for ( const auto &d : dirs )
        std::filesystem::remove_all( d, ec );
    }
  };
  static Registry registry;
  registry.dirs.push_back( dir );
  return dir;
}

std::string readFile( const std::filesystem::path &p )
{
  std::ifstream in( p, std::ios::binary );
  std::ostringstream buffer;
  buffer << in.rdbuf();
  return buffer.str();
}

std::string stateSchema( const std::filesystem::path &project )
{
  const std::string bytes = readFile(
    sicnu::app::session::AutosaveStore::sidecarStatePathFor( project.string() ) );
  Json::Value root;
  Json::CharReaderBuilder builder;
  std::istringstream stream( bytes );
  std::string errors;
  Json::parseFromStream( builder, stream, &root, &errors );
  return root.isObject() && root[ "schema" ].isString() ? root[ "schema" ].asString()
                                                        : std::string();
}

} // namespace

using namespace sicnu::app::session;

TEST_CASE( "sidecar paths derive beside the project file", "[autosave]" )
{
  const auto dir = makeTempDir( "paths" );
  const std::string project = ( dir / "survey.qgs" ).string();

  const std::string sidecarDir = AutosaveStore::sidecarDirFor( project );
  REQUIRE( sidecarDir == ( dir / "survey.sicnu-autosave" ).string() );
  REQUIRE( AutosaveStore::sidecarProjectPathFor( project ) ==
           ( dir / "survey.sicnu-autosave" / "project.qgs" ).string() );
  REQUIRE( AutosaveStore::sidecarStatePathFor( project ) ==
           ( dir / "survey.sicnu-autosave" / "state.json" ).string() );
  // Degenerate names never produce a writable sidecar path.
  REQUIRE( AutosaveStore::sidecarDirFor( "" ).empty() );
  REQUIRE( AutosaveStore::sidecarDirFor( "/" ).empty() );
  REQUIRE( AutosaveStore::sidecarDirFor( "/tmp/." ).empty() );
}

TEST_CASE( "write + read round trip carries the sicnu.autosave/1 fields", "[autosave]" )
{
  const auto dir = makeTempDir( "roundtrip" );
  const std::string project = ( dir / "lab.qgs" ).string();

  AutosaveSummary summary;
  summary.savedAtMs = 1700000000000LL;
  summary.sourceProjectPath = project;
  summary.summary = "3 layers";

  const AutosaveWriteResult written =
    AutosaveStore::writeSidecar( project, "<qgis/>", summary );
  REQUIRE( written.ok );

  REQUIRE( stateSchema( project ) == "sicnu.autosave/1" );
  REQUIRE( AutosaveStore::sidecarExists( project ) );

  const AutosaveReadResult read = AutosaveStore::readSidecar( project );
  REQUIRE( read.status == AutosaveReadStatus::Ok );
  REQUIRE( read.summary.savedAtMs == 1700000000000LL );
  REQUIRE( read.summary.sourceProjectPath == project );
  REQUIRE( read.summary.summary == "3 layers" );
  REQUIRE( readFile( AutosaveStore::sidecarProjectPathFor( project ) ) == "<qgis/>" );
}

TEST_CASE( "a torn sidecar never reads as recoverable", "[autosave]" )
{
  const auto dir = makeTempDir( "torn" );
  const std::string project = ( dir / "torn.qgs" ).string();

  SECTION( "no marker at all → Missing" )
  {
    REQUIRE( AutosaveStore::readSidecar( project ).status == AutosaveReadStatus::Missing );
    REQUIRE_FALSE( AutosaveStore::sidecarExists( project ) );
  }

  SECTION( "marker invalidated before copy rewrite → Missing (torn write window)" )
  {
    AutosaveSummary summary;
    summary.sourceProjectPath = project;
    REQUIRE( AutosaveStore::writeSidecar( project, "<qgis/>", summary ).ok );
    REQUIRE( AutosaveStore::invalidateSidecar( project ).ok );
    REQUIRE( AutosaveStore::readSidecar( project ).status == AutosaveReadStatus::Missing );
    // The copy file is left in place, but nothing may recover from it.
    REQUIRE( std::filesystem::exists( AutosaveStore::sidecarProjectPathFor( project ) ) );
    REQUIRE_FALSE( AutosaveStore::sidecarExists( project ) );
  }
}

TEST_CASE( "corrupted sidecars are refused but kept on disk", "[autosave]" )
{
  const auto dir = makeTempDir( "corrupt" );
  const std::string project = ( dir / "corrupt.qgs" ).string();
  const auto sidecarDir = std::filesystem::path( AutosaveStore::sidecarDirFor( project ) );
  std::filesystem::create_directories( sidecarDir );

  SECTION( "unparsable JSON" )
  {
    { std::ofstream out( sidecarDir / "state.json", std::ios::binary );
      out << "{ this is not json"; }
    const AutosaveReadResult read = AutosaveStore::readSidecar( project );
    REQUIRE( read.status == AutosaveReadStatus::Corrupted );
    REQUIRE_FALSE( read.error.empty() );
  }

  SECTION( "foreign schema" )
  {
    { std::ofstream out( sidecarDir / "state.json", std::ios::binary );
      out << "{\"schema\":\"someone-else/9\",\"savedAtMs\":1,\"sourceProjectPath\":\"x\"}"; }
    REQUIRE( AutosaveStore::readSidecar( project ).status == AutosaveReadStatus::Corrupted );
  }

  SECTION( "missing required fields" )
  {
    { std::ofstream out( sidecarDir / "state.json", std::ios::binary );
      out << "{\"schema\":\"sicnu.autosave/1\"}"; }
    REQUIRE( AutosaveStore::readSidecar( project ).status == AutosaveReadStatus::Corrupted );
  }

  // Refusal never deletes: the user keeps the evidence (GOAL default 2).
  REQUIRE( std::filesystem::exists( sidecarDir / "state.json" ) );
}

TEST_CASE( "clearSidecar removes the whole directory and is safe", "[autosave]" )
{
  const auto dir = makeTempDir( "clear" );
  const std::string project = ( dir / "gone.qgs" ).string();

  AutosaveSummary summary;
  summary.sourceProjectPath = project;
  REQUIRE( AutosaveStore::writeSidecar( project, "<qgis/>", summary ).ok );
  REQUIRE( std::filesystem::exists( AutosaveStore::sidecarDirFor( project ) ) );

  REQUIRE( AutosaveStore::clearSidecar( project ) );
  REQUIRE_FALSE( std::filesystem::exists( AutosaveStore::sidecarDirFor( project ) ) );
  // Clearing an absent sidecar still reports success (idempotent).
  REQUIRE( AutosaveStore::clearSidecar( project ) );
  // Degenerate paths refuse.
  REQUIRE_FALSE( AutosaveStore::clearSidecar( "" ) );
}

TEST_CASE( "writeFileSyncAtomic replaces atomically and survives readers", "[autosave]" )
{
  const auto dir = makeTempDir( "atomic" );
  const auto target = dir / "blob.bin";

  REQUIRE( writeFileSyncAtomic( target.string(), "first" ) );
  REQUIRE( readFile( target ) == "first" );
  REQUIRE( writeFileSyncAtomic( target.string(), "second-payload" ) );
  REQUIRE( readFile( target ) == "second-payload" );
  // No temp litter.
  for ( const auto &entry : std::filesystem::directory_iterator( dir ) )
    REQUIRE( entry.path().filename() == "blob.bin" );
  // Failure keeps the old content.
  REQUIRE_FALSE( writeFileSyncAtomic( "", "x" ) );
  REQUIRE( readFile( target ) == "second-payload" );
}
