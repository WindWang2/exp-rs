// JSON I/O defense-in-depth (#2862): per-site parse equivalence + depth-bomb
// typed rejection for the agent-module CharReaderBuilder sites migrated to
// sicnu::jsonio::parseBounded. Equivalence uses the committed corpus as the
// independent truth source; the depth-bomb cases assert typed rejection
// (recorded problem, document skipped) instead of a crash or an escaping
// Json::Exception.
#include <catch2/catch_test_macros.hpp>

#include "agent/cartography/solution_registry.h"
#include "agent/cartography/style_spec.h"

#include <QDir>
#include <QFile>
#include <QString>
#include <QTemporaryDir>

#include <string>

namespace
{

// Copies a committed corpus document into the registry scan directory.
void plantCorpusDoc( const QString &dirPath, const QString &sourcePath, const QString &name )
{
  QFile source( sourcePath );
  REQUIRE( source.open( QIODevice::ReadOnly ) );
  QFile planted( QDir( dirPath ).filePath( name ) );
  REQUIRE( planted.open( QIODevice::WriteOnly | QIODevice::Truncate ) );
  planted.write( source.readAll() );
}

void plantText( const QString &dirPath, const QString &name, const std::string &text )
{
  QFile planted( QDir( dirPath ).filePath( name ) );
  REQUIRE( planted.open( QIODevice::WriteOnly | QIODevice::Truncate ) );
  planted.write( text.data(), static_cast<qint64>( text.size() ) );
}

// A nesting bomb is small but deep: depth 500 exceeds every pin this repo
// uses (128/256) while staying far below the byte budgets.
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

TEST_CASE( "SolutionRegistry parse pipeline is content-equivalent for a committed solution document",
           "[agent][jsonio_sites][solution_registry]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  plantCorpusDoc( dir.path(),
                  QString( CMAKE_SOURCE_DIR ) + "/data/agent/solutions/solution.accuracy.assessment.json",
                  QStringLiteral( "solution.probe-equivalence.json" ) );

  auto &registry = sicnu::agent::cartography::SolutionRegistry::instance();
  registry.setDirectory( dir.path() );
  registry.reload();

  // The document the loader stored must carry the corpus facts (parse did not
  // drift), and the parse must not surface as a load problem.
  const Json::Value doc = registry.find( QStringLiteral( "solution.accuracy.assessment" ) );
  REQUIRE( doc.isObject() );
  REQUIRE( doc["id"].asString() == "solution.accuracy.assessment" );
  REQUIRE( doc["title"].asString() == "Classification accuracy assessment" );

  bool mentionsProbe = false;
  for ( const QString &problem : registry.loadProblems() )
    if ( problem.contains( "solution.probe-equivalence" ) )
      mentionsProbe = true;
  REQUIRE_FALSE( mentionsProbe );
}

TEST_CASE( "SolutionRegistry rejects a depth bomb with a recorded load problem instead of crashing",
           "[agent][jsonio_sites][solution_registry]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  plantCorpusDoc( dir.path(),
                  QString( CMAKE_SOURCE_DIR ) + "/data/agent/solutions/solution.accuracy.assessment.json",
                  QStringLiteral( "solution.accuracy.assessment.json" ) );
  plantText( dir.path(), "solution.probe-depthbomb.json", deepNestedArray( 500 ) );

  auto &registry = sicnu::agent::cartography::SolutionRegistry::instance();
  registry.setDirectory( dir.path() );
  registry.reload();

  bool depthBombReported = false;
  for ( const QString &problem : registry.loadProblems() )
    if ( problem.contains( "solution.probe-depthbomb" ) )
      depthBombReported = true;
  REQUIRE( depthBombReported );
  // The good document in the same directory still loads: the bomb is rejected,
  // never fatal.
  REQUIRE( registry.find( QStringLiteral( "solution.accuracy.assessment" ) ).isObject() );
  // A skipped document is not retrievable.
  REQUIRE( registry.find( QStringLiteral( "solution.probe-depthbomb" ) ).isNull() );
}

TEST_CASE( "StyleRegistry parse pipeline is content-equivalent for a committed style document",
           "[agent][jsonio_sites][style_spec]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  plantCorpusDoc( dir.path(),
                  QString( CMAKE_SOURCE_DIR ) + "/data/cartography/styles/style.aoi-boundary.json",
                  QStringLiteral( "style.probe-equivalence.json" ) );

  auto &registry = sicnu::agent::cartography::StyleRegistry::instance();
  registry.setDirectory( dir.path() );
  registry.reload();

  const Json::Value doc = registry.find( QStringLiteral( "style.aoi-boundary" ) );
  REQUIRE( doc.isObject() );
  REQUIRE( doc["id"].asString() == "style.aoi-boundary" );
  REQUIRE( doc["applies_to"].asString() == "vector" );

  bool mentionsProbe = false;
  for ( const QString &problem : registry.loadProblems() )
    if ( problem.contains( "style.probe-equivalence" ) )
      mentionsProbe = true;
  REQUIRE_FALSE( mentionsProbe );
}

TEST_CASE( "StyleRegistry rejects a depth bomb with a recorded load problem instead of crashing",
           "[agent][jsonio_sites][style_spec]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  plantCorpusDoc( dir.path(),
                  QString( CMAKE_SOURCE_DIR ) + "/data/cartography/styles/style.aoi-boundary.json",
                  QStringLiteral( "style.aoi-boundary.json" ) );
  plantText( dir.path(), "style.probe-depthbomb.json", deepNestedArray( 500 ) );

  auto &registry = sicnu::agent::cartography::StyleRegistry::instance();
  registry.setDirectory( dir.path() );
  registry.reload();

  bool depthBombReported = false;
  for ( const QString &problem : registry.loadProblems() )
    if ( problem.contains( "style.probe-depthbomb" ) )
      depthBombReported = true;
  REQUIRE( depthBombReported );
  REQUIRE( registry.find( QStringLiteral( "style.aoi-boundary" ) ).isObject() );
  REQUIRE( registry.find( QStringLiteral( "style.probe-depthbomb" ) ).isNull() );
}
