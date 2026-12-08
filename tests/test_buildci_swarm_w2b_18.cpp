/***************************************************************************
  tests/test_buildci_swarm_w2b_18.cpp — Cluster W2b-18 regression case.

  Pins the observatory O6 oracle: the repository-status baseline is captured
  before the first checked run, and a failing cleanliness run cannot prove
  that the repository was left untouched.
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

TEST_CASE( "perf observatory verify: O6 baselines before all runs [F-O-scripts-02-03]", "[buildci][w2b_18][scripts]" )
{
  const QString script = readText( QStringLiteral( "scripts/bench/perf_observatory_verify.py" ) );
  REQUIRE_FALSE( script.isEmpty() );

  const auto baseline = script.indexOf( QStringLiteral( "before = git_status(TRACK_PATHS)" ) );
  const auto firstRun = script.indexOf( QStringLiteral( "ok_a, log_a = run_ctest(build, run_a, args.jobs)" ) );
  REQUIRE( baseline >= 0 );
  REQUIRE( firstRun >= 0 );
  CHECK( baseline < firstRun );

  CHECK( script.contains( QStringLiteral( "ok_c, log_c = run_ctest(build, os.path.join(workdir, \"run-c\"), args.jobs)" ) ) );
  CHECK( script.contains( QStringLiteral( "report.add(not added and ok_c," ) ) );
  CHECK_FALSE( script.contains( QStringLiteral( "pollution = git_status(TRACK_PATHS)" ) ) );
  CHECK_FALSE( script.contains( QStringLiteral( "status-before.txt" ) ) );
}
