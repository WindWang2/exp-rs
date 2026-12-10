/***************************************************************************
  tests/test_buildci_swarm_w6b_08.cpp — Cluster W6b-08 regression case.

  The opt-in platform lane must fail closed: an empty ctest selection is a
  lane error, never a green pass.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

TEST_CASE( "platform opt-in lane errors on an empty ctest selection [F-O-ci-workflows-01-04]",
           "[buildci][w6b_08][ci]" )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath(
      QStringLiteral( ".github/workflows/platform-tests-optin.yml" ) ) );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  const QString workflow = QString::fromUtf8( file.readAll() );

  // Pre-fix the ctest invocation had no --no-tests=error, so a typo'd
  // test_regex matched zero tests and the opt-in lane exited 0 green.
  const int ctestPos = workflow.indexOf( QStringLiteral( "ctest \"${args[@]}\"" ) );
  REQUIRE( ctestPos >= 0 );
  const int argsPos = workflow.indexOf( QStringLiteral( "args=(--test-dir build-mac" ) );
  REQUIRE( argsPos >= 0 );
  CHECK( argsPos < ctestPos );
  CHECK( workflow.contains( QStringLiteral( "--no-tests=error" ) ) );
}
