// test_recent_projects.cpp — GOAL 02 WP-C contract suite for the Qt-free
// recent-projects store: dedupe, 20-entry rolling cap, pin protection,
// missing-file marking at read time, corrupted-store tolerance.
#include <vector>
#include "support/exprs_test_env.h"
#include <catch2/catch_test_macros.hpp>

#include "app/session/recent_projects.h"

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
  const auto base = std::filesystem::temp_directory_path() / "sicnu-recent-tests";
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

std::string makeProjectFile( const std::filesystem::path &dir, const char *name )
{
  const auto file = dir / name;
  { std::ofstream out( file, std::ios::binary ); out << "<qgis/>"; }
  return file.string();
}

using namespace sicnu::app::session;

} // namespace

TEST_CASE( "recordOpen dedupes and moves the re-opened entry to front", "[recent_projects]" )
{
  const auto dir = makeTempDir( "dedupe" );
  const std::string sessionDir = dir.string();
  const auto projects = dir / "projects";
  std::filesystem::create_directories( projects );
  const std::string a = makeProjectFile( projects, "a.qgs" );
  const std::string b = makeProjectFile( projects, "b.qgs" );

  REQUIRE( RecentProjects::recordOpen( sessionDir, a, 1000LL ) );
  REQUIRE( RecentProjects::recordOpen( sessionDir, b, 2000LL ) );
  auto entries = RecentProjects::list( sessionDir );
  REQUIRE( entries.size() == 2 );
  REQUIRE( entries[ 0 ].path == b ); // newest first
  REQUIRE( entries[ 1 ].path == a );

  // Re-open a: front, fresh timestamp, single entry.
  REQUIRE( RecentProjects::recordOpen( sessionDir, a, 3000LL ) );
  entries = RecentProjects::list( sessionDir );
  REQUIRE( entries.size() == 2 );
  REQUIRE( entries[ 0 ].path == a );
  REQUIRE( entries[ 0 ].openedAtMs == 3000LL );
  REQUIRE( entries[ 1 ].openedAtMs == 2000LL );
}

TEST_CASE( "rolling cap holds 20 entries, oldest unpinned evicted", "[recent_projects]" )
{
  const auto dir = makeTempDir( "cap" );
  const std::string sessionDir = dir.string();
  const auto projects = dir / "projects";
  std::filesystem::create_directories( projects );

  std::vector<std::string> paths;
  for ( int i = 0; i < 25; ++i )
    paths.push_back( makeProjectFile( projects, ( "p" + std::to_string( i ) + ".qgs" ).c_str() ) );
  for ( int i = 0; i < 25; ++i )
    REQUIRE( RecentProjects::recordOpen( sessionDir, paths[ static_cast<size_t>( i ) ],
                                         1000LL + i ) );

  auto entries = RecentProjects::list( sessionDir );
  REQUIRE( entries.size() == RecentProjects::kMaxEntries );
  // Newest first: p24 … p05. The five oldest (p0–p4) were evicted.
  REQUIRE( entries.front().path == paths[ 24 ] );
  REQUIRE( entries.back().path == paths[ 5 ] );
}

TEST_CASE( "pinned entries survive the rolling eviction", "[recent_projects]" )
{
  const auto dir = makeTempDir( "pin" );
  const std::string sessionDir = dir.string();
  const auto projects = dir / "projects";
  std::filesystem::create_directories( projects );

  std::vector<std::string> paths;
  for ( int i = 0; i < 24; ++i )
    paths.push_back( makeProjectFile( projects, ( "q" + std::to_string( i ) + ".qgs" ).c_str() ) );
  // Fill exactly to the cap, THEN pin the two oldest, then overflow: the
  // eviction must skip the pins and drop the oldest unpinned (q2, q3, q4).
  for ( int i = 0; i < 20; ++i )
    REQUIRE( RecentProjects::recordOpen( sessionDir, paths[ static_cast<size_t>( i ) ],
                                         1000LL + i ) );
  REQUIRE( RecentProjects::setPinned( sessionDir, paths[ 0 ], true ) );
  REQUIRE( RecentProjects::setPinned( sessionDir, paths[ 1 ], true ) );
  for ( int i = 20; i < 24; ++i )
    REQUIRE( RecentProjects::recordOpen( sessionDir, paths[ static_cast<size_t>( i ) ],
                                         2000LL + i ) );

  auto entries = RecentProjects::list( sessionDir );
  REQUIRE( entries.size() == RecentProjects::kMaxEntries );
  bool q0 = false;
  bool q1 = false;
  for ( const RecentProjectEntry &entry : entries )
  {
    q0 = q0 || entry.path == paths[ 0 ];
    q1 = q1 || entry.path == paths[ 1 ];
    REQUIRE( entry.path != paths[ 2 ] ); // oldest unpinned — evicted
    REQUIRE( entry.path != paths[ 3 ] ); // evicted
  }
  REQUIRE( q0 );
  REQUIRE( q1 );
}

TEST_CASE( "missing files are marked at read time, never persisted", "[recent_projects]" )
{
  const auto dir = makeTempDir( "missing" );
  const std::string sessionDir = dir.string();
  const auto projects = dir / "projects";
  std::filesystem::create_directories( projects );
  const std::string existing = makeProjectFile( projects, "here.qgs" );
  const std::string vanished = ( projects / "vanished.qgs" ).string();

  REQUIRE( RecentProjects::recordOpen( sessionDir, existing, 1000LL ) );
  REQUIRE( RecentProjects::recordOpen( sessionDir, vanished, 2000LL ) );

  auto entries = RecentProjects::list( sessionDir );
  REQUIRE( entries.size() == 2 );
  REQUIRE( entries[ 0 ].path == vanished );
  REQUIRE( entries[ 0 ].missing );
  REQUIRE_FALSE( entries[ 1 ].missing );

  // Recreate the file: the mark follows the disk, not the store.
  { std::ofstream out( vanished, std::ios::binary ); out << "<qgis/>"; }
  for ( const RecentProjectEntry &entry : RecentProjects::list( sessionDir ) )
    REQUIRE_FALSE( entry.missing );
}

TEST_CASE( "re-opening a pinned project keeps the pin", "[recent_projects]" )
{
  const auto dir = makeTempDir( "repin" );
  const std::string sessionDir = dir.string();
  const auto projects = dir / "projects";
  std::filesystem::create_directories( projects );
  const std::string a = makeProjectFile( projects, "a.qgs" );
  const std::string b = makeProjectFile( projects, "b.qgs" );

  REQUIRE( RecentProjects::recordOpen( sessionDir, a, 1000LL ) );
  REQUIRE( RecentProjects::setPinned( sessionDir, a, true ) );
  // Re-open a (also through a different spelling): the pin survives and
  // the entry stays single (review #2 F-05).
  REQUIRE( RecentProjects::recordOpen( sessionDir, a, 3000LL ) );
  auto entries = RecentProjects::list( sessionDir );
  REQUIRE( entries.size() == 1 );
  REQUIRE( entries.front().pin );

  REQUIRE( RecentProjects::recordOpen( sessionDir, b, 2000LL ) );
  entries = RecentProjects::list( sessionDir );
  REQUIRE( entries.size() == 2 );
  // list() is newest-first (the UI layers pin-first ordering on top): a's
  // re-open at 3000 ms makes it the newest AND it kept its pin.
  REQUIRE( entries.front().path == a );
  REQUIRE( entries.front().pin );
  REQUIRE( entries.back().path == b );
  REQUIRE_FALSE( entries.back().pin );
}

TEST_CASE( "recovery-copy sidecar paths are never recorded", "[recent_projects]" )
{
  const auto dir = makeTempDir( "recoverypath" );
  const std::string sessionDir = dir.string();
  const auto projects = dir / "projects";
  std::filesystem::create_directories( projects );
  const std::string real = makeProjectFile( projects, "real.qgs" );
  REQUIRE( RecentProjects::recordOpen( sessionDir, real, 1000LL ) );

  // The recovery flow opens <x>.qgs.sicnu-autosave/project.qgs — a transient
  // copy of the real project, never a list entry (ADR 0213 / review F-09).
  const std::string copy =
    ( projects / "real.qgs.sicnu-autosave" / "project.qgs" ).string();
  std::filesystem::create_directories(
    std::filesystem::path( copy ).parent_path() );
  { std::ofstream out( copy, std::ios::binary ); out << "<qgs-copy/>"; }

  REQUIRE( RecentProjects::recordOpen( sessionDir, copy, 2000LL ) );
  auto entries = RecentProjects::list( sessionDir );
  REQUIRE( entries.size() == 1 );
  REQUIRE( entries.front().path == real );
}

TEST_CASE( "corrupted store reads empty and clear resets", "[recent_projects]" )
{
  const auto dir = makeTempDir( "corrupt" );
  const std::string sessionDir = dir.string();
  const auto storePath = std::filesystem::path( RecentProjects::storePathFor( sessionDir ) );

  SECTION( "unparsable store tolerated" )
  {
    { std::ofstream out( storePath, std::ios::binary ); out << "{nope"; }
    REQUIRE( RecentProjects::list( sessionDir ).empty() );
    // A subsequent open still works and rewrites the store.
    const auto projects = dir / "projects";
    std::filesystem::create_directories( projects );
    const std::string a = makeProjectFile( projects, "a.qgs" );
    REQUIRE( RecentProjects::recordOpen( sessionDir, a, 1000LL ) );
    REQUIRE( RecentProjects::list( sessionDir ).size() == 1 );
  }

  SECTION( "foreign schema tolerated" )
  {
    { std::ofstream out( storePath, std::ios::binary );
      out << "{\"schema\":\"other/2\",\"projects\":[]}"; }
    REQUIRE( RecentProjects::list( sessionDir ).empty() );
  }

  SECTION( "clear removes the store" )
  {
    const auto projects = dir / "projects";
    std::filesystem::create_directories( projects );
    const std::string a = makeProjectFile( projects, "a.qgs" );
    REQUIRE( RecentProjects::recordOpen( sessionDir, a, 1000LL ) );
    REQUIRE( RecentProjects::clear( sessionDir ) );
    REQUIRE( RecentProjects::list( sessionDir ).empty() );
  }
}
