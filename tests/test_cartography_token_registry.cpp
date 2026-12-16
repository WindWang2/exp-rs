#include <catch2/catch_test_macros.hpp>

#include "agent/cartography/design_tokens.h"

#include <QFile>
#include <QTemporaryDir>

using namespace sicnu::agent::cartography;

namespace
{

void writeTextFile( const QString &path, const QString &text )
{
  QFile file( path );
  REQUIRE( file.open( QIODevice::WriteOnly ) );
  REQUIRE( file.write( text.toUtf8() ) == text.toUtf8().size() );
}

} // namespace

TEST_CASE( "TokenSetRegistry reports invalid files it refuses to load",
           "[cartography][tokens][registry]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  writeTextFile( dir.filePath( QStringLiteral( "valid.json" ) ),
                 QStringLiteral( R"({"id":"valid-test-set","version":1})" ) );
  writeTextFile( dir.filePath( QStringLiteral( "broken.json" ) ),
                 QStringLiteral( R"({"id":"broken-test-set","version":1,"colors":{"text":"not-a-color"}})" ) );
  writeTextFile( dir.filePath( QStringLiteral( "malformed.json" ) ),
                 QStringLiteral( "{" ) );

  TokenSetRegistry &registry = TokenSetRegistry::instance();
  const QString previousDirectory = registry.directory();
  registry.setDirectory( dir.path() );
  const Json::Value sets = registry.tokenSets();
  const QString problems = registry.loadProblems().join( QLatin1Char( '\n' ) );
  const bool validLoaded = !registry.find( QStringLiteral( "valid-test-set" ) ).isNull();
  const bool brokenLoaded = !registry.find( QStringLiteral( "broken-test-set" ) ).isNull();
  registry.setDirectory( previousDirectory );

  CHECK( validLoaded );
  CHECK_FALSE( brokenLoaded );
  CHECK( problems.contains( QStringLiteral( "broken.json" ) ) );
  CHECK( problems.contains( QStringLiteral( "colors.text" ) ) );
  CHECK( problems.contains( QStringLiteral( "malformed.json" ) ) );
  REQUIRE( sets.isArray() );
}
