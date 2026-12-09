/***************************************************************************
  tests/test_buildci_swarm_w6b_32.cpp — Cluster W6b-32 regression case.

  Building five SDK examples but validating only one (or skipping validation
  silently when the CLI is absent) does not satisfy the every-example contract.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

TEST_CASE( "build-examples validates every example and fails when no CLI exists [F-O-scripts-01-08]",
           "[buildci][w6b_32][scripts]" )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "scripts/build-examples.sh" ) ) );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  const QString script = QString::fromUtf8( file.readAll() );
  REQUIRE_FALSE( script.isEmpty() );

  const int validationBanner = script.indexOf( QStringLiteral( "echo \"== validating example manifests\"" ) );
  const int validationLoop = script.indexOf( QStringLiteral( "for example in \"${EXAMPLES[@]}\"; do" ), validationBanner );
  REQUIRE( validationBanner >= 0 );
  REQUIRE( validationLoop > validationBanner );

  CHECK( script.contains( QStringLiteral( "\"${REPO_BUILD_DIR}/bin/sicnu_geo_rs_cli\"" ) ) );
  CHECK( script.contains( QStringLiteral( "sicnu_geo_rs_cli not found" ) ) );
  CHECK( script.contains( QStringLiteral( "exit 1" ) ) );
  CHECK_FALSE( script.contains( QStringLiteral( "skipping CLI validation" ) ) );
  CHECK_FALSE( script.contains( QStringLiteral( "exit 0" ) ) );

  const int validateCommand = script.indexOf( QStringLiteral( "plugin validate" ), validationLoop );
  REQUIRE( validateCommand > validationLoop );
  CHECK( script.mid( validateCommand, 180 ).contains( QStringLiteral( "examples/plugins/${example}" ) ) );
  CHECK_FALSE( script.mid( validationLoop ).contains( QStringLiteral( "examples/plugins/cpp-operator-demo\" --json" ) ) );
}
