/***************************************************************************
  tests/test_buildcitests_swarm_w6b_13.cpp — Cluster W6b-13 regression case.

  FindDraco version parsing must never abort configure: file(STRINGS)
  hard-errors on a missing header, and list(GET 0) hard-errors on an empty
  result — the library was already found either way.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

TEST_CASE( "FindDraco version parsing cannot hard-error configure [R1-build-ci-tests-P3-09]",
           "[buildcitests][w6b_13][cmake]" )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath(
      QStringLiteral( "cmake/FindDraco.cmake" ) ) );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  const QString source = QString::fromUtf8( file.readAll() );

  const int stringsPos = source.indexOf( QStringLiteral( "file(STRINGS \"${draco_version_file}\"" ) );
  const int existsPos = source.indexOf( QStringLiteral( "if(EXISTS \"${draco_version_file}\"" ) );
  const int guardPos = source.indexOf( QStringLiteral( "if(NOT draco_version)" ) );
  const int getPos = source.indexOf( QStringLiteral( "list(GET draco_version 0" ) );

  REQUIRE( stringsPos >= 0 );
  REQUIRE( getPos >= 0 );
  // Missing header: file(STRINGS) itself is a fatal configure error, so the
  // read must sit inside an EXISTS guard.
  CHECK( existsPos >= 0 );
  CHECK( existsPos < stringsPos );
  // Empty match: list(GET 0) on an empty list is a fatal configure error, so
  // the NOT-empty guard must precede it.
  CHECK( guardPos >= 0 );
  CHECK( guardPos < getPos );
  CHECK( source.contains( QStringLiteral( "set(DRACO_VERSION \"unknown\")" ) ) );
  // The pre-fix comment claimed a missing header merely yields an empty
  // result — experimentally false (cmake errors out), so that claim is gone.
  CHECK_FALSE( source.contains( QStringLiteral( "(missing header, or a version macro" ) ) );
}
