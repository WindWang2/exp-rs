/***************************************************************************
  tests/test_buildci_swarm_w6b_38.cpp — Cluster W6b-38 regression case.

  The documented CLI must not advertise options argparse does not implement.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

TEST_CASE( "narrow_targets usage only documents implemented options [F-O-scripts-02-12]",
           "[buildci][w6b_38][scripts]" )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "scripts/dev/narrow_targets.py" ) ) );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  const QString script = QString::fromUtf8( file.readAll() );
  REQUIRE_FALSE( script.isEmpty() );

  CHECK( script.contains( QStringLiteral( "python scripts/dev/narrow_targets.py ... --json" ) ) );
  CHECK( script.contains( QStringLiteral( "parser.add_argument(\"paths\"" ) ) );
  CHECK( script.contains( QStringLiteral( "parser.add_argument(\"--base\"" ) ) );
  CHECK( script.contains( QStringLiteral( "parser.add_argument(\"--json\"" ) ) );
  CHECK_FALSE( script.contains( QStringLiteral( "--build-dir" ) ) );
}
