/***************************************************************************
  tests/test_buildci_swarm_w6b_22.cpp — Cluster W6b-22 regression case.

  The compiler launcher may retry only transient ICE-shaped failures. It must
  preserve toolchain/search/ccache environment instead of replacing the world
  with an under-specified env -i whitelist, and it must capture the child's
  status directly rather than the status of an if compound command.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

TEST_CASE( "compiler stack wrapper retries only ICE failures and preserves toolchain env [F-O-build-cmake-01-02]",
           "[buildci][w6b_22][cmake]" )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "cmake/raise-compiler-stack.sh" ) ) );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  const QString script = QString::fromUtf8( file.readAll() );
  REQUIRE_FALSE( script.isEmpty() );

  CHECK( script.contains( QStringLiteral( "run_trimmed() {" ) ) );
  CHECK( script.contains( QStringLiteral( "env \\") ) );
  CHECK( script.contains( QStringLiteral( "-u APPIMAGE" ) ) );
  CHECK( script.contains( QStringLiteral( "run_trimmed \"$@\" 2>\"$log\"\n    status=$?" ) ) );
  CHECK( script.contains( QStringLiteral( "grep -Eiq 'internal compiler error|Killed signal' \"$log\"" ) ) );
  CHECK( script.contains( QStringLiteral( "cat \"$log\" >&2\n        exit \"$status\"" ) ) );
  CHECK( script.contains( QStringLiteral( "transient compiler crash; retry" ) ) );
  CHECK_FALSE( script.contains( QStringLiteral( "env -i" ) ) );
}
