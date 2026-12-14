/***************************************************************************
  tests/test_buildci_swarm_w6b_48.cpp — Cluster W6b-48 regression case.

  The dependency installer must not finish by telling users to run an
  uncapped make -j$(nproc); the printed build path is the repository preset
  whose build jobs are explicitly capped.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

TEST_CASE( "install deps prints the capped CMake preset build path [F-O-scripts-03-09]",
           "[buildci][w6b_48][scripts]" )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "scripts/install_deps.sh" ) ) );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  const QString script = QString::fromUtf8( file.readAll() );
  REQUIRE_FALSE( script.isEmpty() );

  CHECK( script.contains( QStringLiteral( "echo \"  cmake --preset linux-dev\"" ) ) );
  CHECK( script.contains( QStringLiteral( "echo \"  cmake --build --preset linux-dev\"" ) ) );
  CHECK( script.contains( QStringLiteral( "echo \"  ./.build/linux-dev/sicnu_geo_rs\"" ) ) );
  CHECK_FALSE( script.contains( QStringLiteral( "make -j\\$(nproc)" ) ) );
  CHECK_FALSE( script.contains( QStringLiteral( "mkdir build && cd build" ) ) );

  const int configurePos = script.indexOf( QStringLiteral( "cmake --preset linux-dev" ) );
  const int buildPos = script.indexOf( QStringLiteral( "cmake --build --preset linux-dev" ) );
  const int launchPos = script.indexOf( QStringLiteral( "./.build/linux-dev/sicnu_geo_rs" ) );
  REQUIRE( configurePos >= 0 );
  CHECK( buildPos > configurePos );
  CHECK( launchPos > buildPos );
}
