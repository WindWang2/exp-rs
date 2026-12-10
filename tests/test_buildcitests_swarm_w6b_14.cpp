/***************************************************************************
  tests/test_buildcitests_swarm_w6b_14.cpp — Cluster W6b-14 regression case.

  gdal-config output is a CMake list. Prefix stripping must operate on each
  element and remove only the leading compiler flag, never text embedded in a
  path or library name.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

TEST_CASE( "GDAL config prefix stripping preserves embedded flag text [R1-build-ci-tests-P3-08]",
           "[buildci][w6b_14][cmake]" )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "cmake/FindGDAL.cmake" ) ) );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  const QString text = QString::fromUtf8( file.readAll() );
  REQUIRE_FALSE( text.isEmpty() );

  CHECK( text.contains( QStringLiteral( "SET(GDAL_LINK_DIRECTORIES ${GDAL_LINK_DIRECTORIES_WITH_PREFIX})" ) ) );
  CHECK( text.contains( QStringLiteral( "LIST(TRANSFORM GDAL_LINK_DIRECTORIES REPLACE \"^[-][L]\" \"\")" ) ) );
  CHECK( text.contains( QStringLiteral( "SET(GDAL_LIB_NAME ${GDAL_LIB_NAME_WITH_PREFIX})" ) ) );
  CHECK( text.contains( QStringLiteral( "LIST(TRANSFORM GDAL_LIB_NAME REPLACE \"^[-][l]\" \"\")" ) ) );
  CHECK_FALSE( text.contains( QStringLiteral( "STRING(REGEX REPLACE \"[-][L]\" \"\" GDAL_LINK_DIRECTORIES" ) ) );
  CHECK_FALSE( text.contains( QStringLiteral( "STRING(REGEX REPLACE \"[-][l]\" \"\" GDAL_LIB_NAME" ) ) );
}
