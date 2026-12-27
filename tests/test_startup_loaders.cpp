// tests/test_startup_loaders.cpp
//
// #2315 acceptance: startup-time loaders give typed failures on hostile
// documents — deep nesting, oversize, wrong-typed key fields — record the
// broken file in load problems, and keep loading the good documents. These
// loaders run inside dock/application construction, so an escaped exception
// is std::terminate at startup (the closed P0/P1 family #2269-#2282).

#include <QScopeGuard>
#include <vector>
#include <random>
#include <atomic>
#include <catch2/catch_test_macros.hpp>

#include <json/json.h>

#include <filesystem>
#include <fstream>
#include <string>

#include <QString>

#include "agent/cartography/registry.h"
#include "agent/harness/capability_knowledge.h"
#include "agent/harness/recipe_catalog.h"

namespace {

std::filesystem::path makeTempDir( const std::string &name )
{
  // TE-17-F07: per-run unique suffix + exit cleanup so overlapping runs or
  // worktrees never share and delete the same directory.
  static std::atomic<int> counter{ 0 };
  const std::filesystem::path dir = std::filesystem::temp_directory_path() /
      ( name + "_" + std::to_string( std::random_device{}() ) + "_" +
        std::to_string( counter.fetch_add( 1 ) ) );
  std::filesystem::remove_all( dir );
  std::filesystem::create_directories( dir );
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

void writeFile( const std::filesystem::path &dir, const std::string &name, const std::string &content )
{
  std::ofstream out( dir / name );
  out << content;
}

std::string depthBomb( int depth = 600 )
{
  std::string bomb( static_cast<size_t>( depth ), '[' );
  bomb.append( static_cast<size_t>( depth ), ']' );
  return bomb;
}

} // namespace

TEST_CASE( "recipe catalog: depth bomb and wrong-typed id are load problems, never throws",
           "[startup_loaders]" )
{
  const auto dir = makeTempDir( "sicnu_loader_recipes" );

  // One good recipe proves the catalog keeps loading past the bad files.
  writeFile( dir, "good.recipe.json",
             R"({"kind":"harness_recipe","recipe_id":"test.good","schema_version":"1.0",
                 "intent":"ndvi","steps":[]})" );
  // Depth bomb: 600 levels of nesting blows past any stackLimit pin.
  writeFile( dir, "bomb.recipe.json", depthBomb() );
  // Wrong-typed recipe_id: AG-04-F01 — membership alone is not a string.
  writeFile( dir, "badid.recipe.json",
             R"({"kind":"harness_recipe","recipe_id":{"nested":1},"schema_version":"1.0"})" );

  auto &catalog = sicnu::agent::harness::RecipeCatalog::instance();
  catalog.setDirectory( dir.string() );
  int loaded = -1;
  REQUIRE_NOTHROW( loaded = catalog.reload() );
  CHECK( loaded >= 1 ); // the good recipe survived

  const std::vector<std::string> problems = catalog.loadProblems();
  REQUIRE_FALSE( problems.empty() );
  bool bombRecorded = false;
  bool badIdRecorded = false;
  for ( const std::string &problem : problems )
  {
    bombRecorded = bombRecorded || problem.find( "bomb" ) != std::string::npos;
    badIdRecorded = badIdRecorded || problem.find( "badid" ) != std::string::npos;
  }
  CHECK( bombRecorded );
  CHECK( badIdRecorded );

  catalog.setDirectory( {} );
  catalog.reload();
  std::filesystem::remove_all( dir );
}

TEST_CASE( "cartography template registry: hostile descriptors are load problems, never throws",
           "[startup_loaders]" )
{
  const auto dir = makeTempDir( "sicnu_loader_templates" );

  writeFile( dir, "depth.template.json", depthBomb() );
  // One descriptor with a valid string id is the positive control: without
  // it, a loader that drops every entry still satisfies the negative checks.
  writeFile( dir, "good.template.json",
             R"({"id":"good","kind":"map_template","version":2,"title":"good"})" );
  // AG-09-F01 family: a non-string template id used to throw out of the
  // dock constructor at startup.
  writeFile( dir, "badid.template.json",
             R"({"id":[1,2],"kind":"map_template","version":2,"title":"bad"})" );
  writeFile( dir, "badtitle.template.json",
             R"({"id":"badtitle","kind":"map_template","version":2,"title":[1,2]})" );
  writeFile( dir, "childbadparent.template.json",
             R"({"id":"childbadparent","kind":"map_template","version":2,"extends":"badtitle"})" );

  auto &registry = sicnu::agent::cartography::TemplateRegistry::instance();
  registry.setDirectory( QString::fromStdString( dir.string() ) );
  auto resetRegistry = qScopeGuard( [&]() { registry.setDirectory( QString() ); registry.reload(); } );
  REQUIRE_NOTHROW( registry.reload() );
  const QStringList problems = registry.loadProblems();
  // TE-17-F13: the header contract (#2315) is "record the broken file in load
  // problems". Pin non-empty loadProblems naming both broken files and that
  // neither hostile template is served by find().
  REQUIRE_FALSE( problems.isEmpty() );
  bool depthRecorded = false;
  bool badIdRecorded = false;
  bool badTitleRecorded = false;
  bool childBadParentRecorded = false;
  for ( const QString &problem : problems )
  {
    depthRecorded = depthRecorded || problem.contains( QStringLiteral( "depth.template.json" ) );
    badIdRecorded = badIdRecorded || problem.contains( QStringLiteral( "badid.template.json" ) );
    badTitleRecorded = badTitleRecorded || problem.contains( QStringLiteral( "badtitle" ) );
    childBadParentRecorded = childBadParentRecorded || problem.contains( QStringLiteral( "childbadparent" ) );
  }
  CHECK( depthRecorded );
  CHECK( badIdRecorded );
  CHECK( badTitleRecorded );
  CHECK( childBadParentRecorded );
  CHECK( registry.templates().isArray() );
  CHECK( registry.templates().size() == 1 );
  CHECK( registry.find( QStringLiteral( "good" ) ).isObject() );
  CHECK( registry.find( QStringLiteral( "bad" ) ).isNull() );
  CHECK( registry.find( QStringLiteral( "badtitle" ) ).isNull() );
  CHECK( registry.find( QStringLiteral( "childbadparent" ) ).isNull() );

  std::filesystem::remove_all( dir );
}

TEST_CASE( "capability knowledge: hostile catalog entries are load problems, never throws",
           "[startup_loaders]" )
{
  const auto dir = makeTempDir( "sicnu_loader_capabilities" );

  writeFile( dir, "depth.capability.json", depthBomb() );
  writeFile( dir, "badtypes.capability.json",
             R"({"operator_id":{"x":1},"intent":5,"capabilities":"not-an-array"})" );

  auto &knowledge = sicnu::agent::harness::CapabilityKnowledge::instance();
  knowledge.setDirectory( dir.string() );
  auto resetKnowledge = qScopeGuard( [&]() { knowledge.setDirectory( std::string() ); knowledge.reload(); } );
  REQUIRE_NOTHROW( knowledge.reload() );
  // TE-17-F13: silent drop without loadProblems() used to pass here. Require
  // explicit load problems naming both broken files, and that wrong-shaped
  // content is never served as authoritative knowledge.
  const std::vector<std::string> problems = knowledge.loadProblems();
  REQUIRE_FALSE( problems.empty() );
  bool depthRecorded = false;
  bool badTypesRecorded = false;
  for ( const std::string &problem : problems )
  {
    depthRecorded = depthRecorded || problem.find( "depth.capability.json" ) != std::string::npos;
    badTypesRecorded = badTypesRecorded || problem.find( "badtypes.capability.json" ) != std::string::npos;
  }
  CHECK( depthRecorded );
  CHECK( badTypesRecorded );
  CHECK( knowledge.operatorsForIntent( "ndvi" ).empty() );

  std::filesystem::remove_all( dir );
}
