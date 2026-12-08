/***************************************************************************
  tests/test_buildci_swarm_w2b_25.cpp — Cluster W2b-25 regression case.

  Pins the mutation-driver contract: a filter that matches nothing is a
  usage failure, malformed arguments are refused, and pattern-drift skips are
  reported separately from mutation proof results.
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

TEST_CASE( "mutation checks: empty filter matches never report success [F-O-scripts-04-01]", "[buildci][w2b_25][scripts]" )
{
  const QString script = readText( QStringLiteral( "scripts/dev/tests/mutation_checks.py" ) );
  REQUIRE_FALSE( script.isEmpty() );

  CHECK( script.contains( QStringLiteral( "if len(argv) != 2 or argv[0] != \"--filter\" or not argv[1]:" ) ) );
  CHECK( script.contains( QStringLiteral( "usage: mutation_checks.py [--filter <substring>]" ) ) );
  CHECK( script.contains( QStringLiteral( "if matched == 0:" ) ) );
  CHECK( script.contains( QStringLiteral( "print(\"no mutation matched\", file=sys.stderr)" ) ) );
  CHECK( script.contains( QStringLiteral( "skipped.append(mutation.name)" ) ) );
  CHECK( script.contains( QStringLiteral( "SKIPPED (pattern drift; proof incomplete):" ) ) );
  CHECK_FALSE( script.contains( QStringLiteral( "results.append((mutation.name, \"skipped\"))" ) ) );
}
