/***************************************************************************
  tests/test_buildci_swarm_w6b_43.cpp — Cluster W6b-43 regression case.

  A mutant that crashes with NameError proves nothing about oracle strength.
  Mutation proof requires a compilable mutant and a unittest assertion failure,
  not merely any non-zero process status.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

TEST_CASE( "mutation checks require compilable assertion failures not error crashes [F-O-scripts-04-02]",
           "[buildci][w6b_43][scripts]" )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "scripts/dev/tests/mutation_checks.py" ) ) );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  const QString script = QString::fromUtf8( file.readAll() );
  REQUIRE_FALSE( script.isEmpty() );

  CHECK( script.contains( QStringLiteral( "return True, _read_holder(path)" ) ) );
  CHECK( script.contains( QStringLiteral( "[sys.executable, \"-m\", \"py_compile\", str(tool)]" ) ) );
  CHECK( script.contains( QStringLiteral( "assertion_failure = (\"FAIL:\" in mutated_output" ) ) );
  CHECK( script.contains( QStringLiteral( "or \"AssertionError\" in mutated_output)" ) ) );
  CHECK( script.contains( QStringLiteral( "error_traceback = \"ERROR:\" in mutated_output" ) ) );
  CHECK( script.contains( QStringLiteral( "compile_run.returncode == 0" ) ) );
  CHECK( script.contains( QStringLiteral( "and not error_traceback" ) ) );
  CHECK_FALSE( script.contains( QStringLiteral( "new='''    return True, holder'''" ) ) );
  CHECK_FALSE( script.contains( QStringLiteral( "failed_as_required = mutated_run.returncode != 0" ) ) );
}
