/***************************************************************************
  tests/test_buildci_swarm_w2b_28.cpp — Cluster W2b-28 regression case.

  Ninja does not read CMAKE_BUILD_PARALLEL_LEVEL. The legacy Workbench helper
  must pass its resource bound to ninja explicitly.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

TEST_CASE( "legacy ninja build passes the parallel cap explicitly [F-O-scripts-05-03]", "[buildci][w2b_28][scripts]" )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "scripts/legacy/build_wb7.cmd" ) ) );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  const QString script = QString::fromUtf8( file.readAll() );
  REQUIRE_FALSE( script.isEmpty() );

  CHECK( script.contains( QStringLiteral( "Ninja itself does not read CMAKE_BUILD_PARALLEL_LEVEL" ) ) );
  CHECK( script.contains( QStringLiteral( "ninja.exe -C build-dev -j2 %*" ) ) );
  CHECK_FALSE( script.contains( QStringLiteral( "set \"CMAKE_BUILD_PARALLEL_LEVEL=2\"" ) ) );
  CHECK_FALSE( script.contains( QStringLiteral( "ninja.exe -C build-dev %*" ) ) );
}
