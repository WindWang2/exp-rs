/***************************************************************************
  tests/test_buildci_swarm_w6b_44.cpp — Cluster W6b-44 regression case.

  A no-action test is vacuous when the tool crashes before it can act.  The
  stale-branch oracle must require a successful JSON report containing the
  fixture branch before comparing branch sets.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

TEST_CASE( "stale branch no-action oracle requires successful branch evidence [F-O-scripts-04-04]",
           "[buildci][w6b_44][scripts]" )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "scripts/dev/tests/test_stale_branches.py" ) ) );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  const QString script = QString::fromUtf8( file.readAll() );
  REQUIRE_FALSE( script.isEmpty() );

  CHECK( script.contains( QStringLiteral( "proc = run_tool(\"stale_branches.py\", [\"--json\"], cwd=fx.repo)" ) ) );
  CHECK( script.contains( QStringLiteral( "self.assertEqual(proc.returncode, 0, proc.stderr)" ) ) );
  CHECK( script.contains( QStringLiteral( "data = json.loads(proc.stdout)" ) ) );
  CHECK( script.contains( QStringLiteral( "self.assertIn(\"origin/feature/keep\", classifications(data))" ) ) );
  CHECK( script.contains( QStringLiteral( "self.assertEqual(before, after)" ) ) );
  CHECK_FALSE( script.contains( QStringLiteral( "run_tool(\"stale_branches.py\", [], cwd=fx.repo)" ) ) );
}
