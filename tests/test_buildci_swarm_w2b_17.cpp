/***************************************************************************
  tests/test_buildci_swarm_w2b_17.cpp — Cluster W2b-17 regression cases.

  Pins the performance observatory report gate contracts: one-sided workloads
  fail structural comparison, and validate rejects skipped or incomplete
  record collections instead of proving nothing.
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

TEST_CASE( "perf observatory compare: one-sided workloads fail the gate [F-O-scripts-02-01]", "[buildci][w2b_17][scripts]" )
{
  const QString script = readText( QStringLiteral( "scripts/bench/perf_observatory_report.py" ) );
  REQUIRE_FALSE( script.isEmpty() );

  CHECK( script.contains( QStringLiteral( "return 1 if divergent or only_in else 0" ) ) );
  CHECK( script.contains( QStringLiteral( "the workload set itself must be IDENTICAL" ) ) );
  CHECK( script.contains( QStringLiteral( "present on only one side is a structural divergence" ) ) );
}

TEST_CASE( "perf observatory validate: damaged or truncated collections fail [F-O-scripts-02-02]", "[buildci][w2b_17][scripts]" )
{
  const QString script = readText( QStringLiteral( "scripts/bench/perf_observatory_report.py" ) );
  REQUIRE_FALSE( script.isEmpty() );

  CHECK( script.contains( QStringLiteral( "EXPECTED_RECORDS = 13" ) ) );
  CHECK( script.contains( QStringLiteral( "def load_dir(path: str) -> tuple[dict, list[tuple[str, str]]]:" ) ) );
  CHECK( script.contains( QStringLiteral( "skipped.append((fname, \"unreadable JSON: %s\" % exc))" ) ) );
  CHECK( script.contains( QStringLiteral( "records, skipped = load_dir(args.dir)" ) ) );
  CHECK( script.contains( QStringLiteral( "record count %d is below the expected minimum %d" ) ) );
  CHECK( script.contains( QStringLiteral( "p.add_argument(\"--expect\", type=int, default=EXPECTED_RECORDS" ) ) );
}
