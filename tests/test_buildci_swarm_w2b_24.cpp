/***************************************************************************
  tests/test_buildci_swarm_w2b_24.cpp — Cluster W2b-24 regression case.

  Pins the resource-guard parallelism contract: zero, negative and bare -j
  forms are unlimited parallelism and must be rewritten to the caller's cap.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

namespace
{
QString readText( const QString &relativePath )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( relativePath ) );
  if ( !file.open( QIODevice::ReadOnly ) )
    return QString();
  return QString::fromUtf8( file.readAll() );
}
} // namespace

TEST_CASE( "resource guard: unlimited -j forms are clamped [F-O-scripts-02-04]", "[buildci][w2b_24][scripts]" )
{
  const QString script = readText( QStringLiteral( "scripts/dev/resource_guard.py" ) );
  REQUIRE_FALSE( script.isEmpty() );

  CHECK( script.contains( QStringLiteral( "if value <= 0 or value > cap:" ) ) );
  CHECK( script.contains( QStringLiteral( "if arg == \"-j\":" ) ) );
  CHECK( script.contains( QStringLiteral( "re.fullmatch(r\"[+-]?\\d+\", out[i + 1])" ) ) );
  CHECK( script.contains( QStringLiteral( "out[i] = f\"-j{cap}\"" ) ) );
  CHECK( script.contains( QStringLiteral( "elif arg.startswith(\"-j\") and re.fullmatch(r\"[+-]?\\d+\", arg[2:]):" ) ) );
  CHECK_FALSE( script.contains( QStringLiteral( "if value > cap:" ) ) );
}
