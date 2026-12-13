/***************************************************************************
  tests/test_buildci_swarm_w6b_37.cpp — Cluster W6b-37 regression case.

  Predictable /tmp log paths are symlink-following redirection targets on a
  multi-user host.  Cleanroom smoke logs belong in a private mktemp directory.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

TEST_CASE( "cleanroom smoke writes logs only inside a private mktemp directory [F-O-scripts-02-07]",
           "[buildci][w6b_37][scripts]" )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "scripts/cleanroom/cleanroom_smoke.sh" ) ) );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  const QString script = QString::fromUtf8( file.readAll() );
  REQUIRE_FALSE( script.isEmpty() );

  CHECK( script.contains( QStringLiteral( "logdir=$(mktemp -d \"${TMPDIR:-/tmp}/cleanroom-smoke.XXXXXX\")" ) ) );
  CHECK( script.contains( QStringLiteral( "trap 'rm -rf \"$logdir\"' EXIT" ) ) );
  CHECK( script.contains( QStringLiteral( "trap 'exit 1' HUP INT TERM" ) ) );
  CHECK( script.contains( QStringLiteral( "> \"$logdir/cleanroom-verify.log\" 2>&1" ) ) );
  CHECK( script.contains( QStringLiteral( "> \"$logdir/cleanroom-env.log\" 2>&1" ) ) );
  CHECK( script.contains( QStringLiteral( "> \"$logdir/cleanroom-container.log\" 2>&1" ) ) );
  CHECK_FALSE( script.contains( QStringLiteral( "/tmp/cleanroom-verify.log" ) ) );
  CHECK_FALSE( script.contains( QStringLiteral( "/tmp/cleanroom-env.log" ) ) );
  CHECK_FALSE( script.contains( QStringLiteral( "/tmp/cleanroom-container.log" ) ) );
}
