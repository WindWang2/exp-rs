/***************************************************************************
  tests/test_buildci_swarm_w6b_30.cpp — Cluster W6b-30 regression case.

  The starter pack has 24 suite entries in total: 20 goal-level cases and
  4 recorded-trajectory replays.  The generator must not describe the 20+4
  split as 24 cases plus another 4 replays.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

TEST_CASE( "agent bench corpus generator describes 20 cases plus 4 replays [F-O-scripts-02-10]",
           "[buildci][w6b_30][scripts]" )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "scripts/bench/generate_agent_bench_corpus.py" ) ) );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  const QString script = QString::fromUtf8( file.readAll() );
  REQUIRE_FALSE( script.isEmpty() );

  CHECK( script.contains( QStringLiteral( "\"version\": \"1.1.1\"" ) ) );
  CHECK( script.contains( QStringLiteral( "20 goal-level agent benchmark cases across six task families" ) ) );
  CHECK( script.contains( QStringLiteral( "24 suite entries" ) ) );
  CHECK( script.contains( QStringLiteral( "4 recorded-trajectory replays" ) ) );
  CHECK_FALSE( script.contains( QStringLiteral( "24 goal-level agent benchmark cases across six task families, plus 4 recorded-trajectory replays" ) ) );
}
