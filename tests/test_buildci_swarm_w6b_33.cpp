/***************************************************************************
  tests/test_buildci_swarm_w6b_33.cpp — Cluster W6b-33 regression case.

  scripts/build.sh is a POSIX-lane wrapper and must not depend on bash 4
  namerefs/mapfile to fill the resource-guard prefix; macOS still ships bash
  3.2 as /bin/bash.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>
#include <QStringList>

namespace
{
bool containsCommandToken( const QString &text, const QString &token )
{
  const QStringList lines = text.split( QLatin1Char( '\n' ) );
  for ( const QString &line : lines )
  {
    const QString trimmed = line.trimmed();
    if ( trimmed.startsWith( QLatin1Char( '#' ) ) )
      continue;
    if ( trimmed.contains( token ) )
      return true;
  }
  return false;
}
} // namespace

TEST_CASE( "build lease prefix array is filled without bash4 namerefs [F-O-scripts-01-07]",
           "[buildci][w6b_33][scripts]" )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "scripts/build.sh" ) ) );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  const QString script = QString::fromUtf8( file.readAll() );
  REQUIRE_FALSE( script.isEmpty() );

  const int function = script.indexOf( QStringLiteral( "guard_prefix_into()" ) );
  REQUIRE( function >= 0 );
  const int nextSection = script.indexOf( QStringLiteral( "# selftest" ), function );
  REQUIRE( nextSection > function );
  const QString body = script.mid( function, nextSection - function );

  CHECK_FALSE( containsCommandToken( body, QStringLiteral( "local -n" ) ) );
  CHECK_FALSE( containsCommandToken( body, QStringLiteral( "mapfile" ) ) );
  CHECK( body.contains( QStringLiteral( "eval \"$__arr=()\"" ) ) );
  CHECK( body.contains( QStringLiteral( "while IFS= read -r line; do" ) ) );
  CHECK( body.contains( QStringLiteral( "eval \"$__arr+=(\\\"\\$line\\\")\"" ) ) );
  CHECK( body.contains( QStringLiteral( "done <<< \"$out\"" ) ) );
  CHECK( body.contains( QStringLiteral( "''|[0-9]*|*[!A-Za-z0-9_]*) return 2" ) ) );
}
