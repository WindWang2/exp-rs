/***************************************************************************
  tests/test_buildci_swarm_w6b_51.cpp — Cluster W6b-51 regression cases.

  The verification ladder's own bounds must apply to target builds, and the
  GNU-77 skip contract must not be triggered by a sentinel printed by a
  failing process.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

namespace
{

QString readLadder()
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "scripts/verification_ladder.py" ) ) );
  if ( !file.open( QIODevice::ReadOnly ) )
    return {};
  return QString::fromUtf8( file.readAll() );
}

} // namespace

TEST_CASE( "verification ladder enforces target build timeout budgets [F-O-scripts-06-03]",
           "[buildci][w6b_51][scripts]" )
{
  const QString script = readLadder();
  REQUIRE_FALSE( script.isEmpty() );

  CHECK( script.contains( QStringLiteral( "def build_target(build_dir: Path, target: str, jobs: int,\n                 timeout: float) -> tuple[str, str]:" ) ) );
  CHECK( script.contains( QStringLiteral( "proc = subprocess.run(cmd, capture_output=True, text=True,\n                              timeout=timeout)" ) ) );
  CHECK( script.contains( QStringLiteral( "except subprocess.TimeoutExpired:" ) ) );
  CHECK( script.contains( QStringLiteral( "return \"timeout\", f\"exceeded {timeout:.0f}s build budget\"" ) ) );
  CHECK( script.contains( QStringLiteral( "status, detail = build_target(build_dir, name, args.build_jobs,\n                                              timeout)" ) ) );
}

TEST_CASE( "verification ladder requires exit 77 for skipped verdicts [F-O-scripts-06-04]",
           "[buildci][w6b_51][scripts]" )
{
  const QString script = readLadder();
  REQUIRE_FALSE( script.isEmpty() );

  CHECK( script.contains( QStringLiteral( "if proc.returncode == SKIP_EXIT_CODE:" ) ) );
  CHECK( script.contains( QStringLiteral( "return \"skipped\", reason or \"exit-77 without a reason code\", elapsed" ) ) );
  CHECK( script.contains( QStringLiteral( "if SKIP_SENTINEL in proc.stdout:" ) ) );
  CHECK( script.contains( QStringLiteral( "broken skip contract: stdout carries {SKIP_SENTINEL!r}" ) ) );
  CHECK( script.contains( QStringLiteral( "but exit code is {proc.returncode}, not {SKIP_EXIT_CODE}" ) ) );
  CHECK_FALSE( script.contains( QStringLiteral( "if proc.returncode == SKIP_EXIT_CODE or SKIP_SENTINEL in proc.stdout:" ) ) );

  const int exit77Pos = script.indexOf( QStringLiteral( "if proc.returncode == SKIP_EXIT_CODE:" ) );
  const int sentinelPos = script.indexOf( QStringLiteral( "if SKIP_SENTINEL in proc.stdout:" ), exit77Pos );
  const int failedPos = script.indexOf( QStringLiteral( "broken skip contract:" ), sentinelPos );
  REQUIRE( exit77Pos >= 0 );
  CHECK( sentinelPos > exit77Pos );
  CHECK( failedPos > sentinelPos );
}
