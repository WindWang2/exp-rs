/***************************************************************************
  tests/test_buildcitests_swarm_w6b_20.cpp — Cluster W6b-20 regression case.

  The shared mission-runtime source list must fail closed with a targeted
  configure error instead of expanding an unset or wrong source root into
  misleading /src/... paths.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

TEST_CASE( "mission runtime source list validates its source root [R1-build-ci-tests-P3-20]",
           "[buildci][w6b_20][cmake]" )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "cmake/SicnuMissionRuntimeSources.cmake" ) ) );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  const QString text = QString::fromUtf8( file.readAll() );
  REQUIRE_FALSE( text.isEmpty() );

  const int guard = text.indexOf( QStringLiteral( "if(NOT DEFINED SICNU_MISSION_SRC_ROOT OR \"${SICNU_MISSION_SRC_ROOT}\" STREQUAL \"\")" ) );
  const int sources = text.indexOf( QStringLiteral( "set(SICNU_MISSION_RUNTIME_SOURCES_FULL" ) );
  REQUIRE( guard >= 0 );
  REQUIRE( sources > guard );

  CHECK( text.contains( QStringLiteral( "requires SICNU_MISSION_SRC_ROOT" ) ) );
  CHECK( text.contains( QStringLiteral( "get_filename_component(SICNU_MISSION_SRC_ROOT \"${SICNU_MISSION_SRC_ROOT}\" ABSOLUTE)" ) ) );
  CHECK( text.contains( QStringLiteral( "if(NOT EXISTS \"${SICNU_MISSION_SRC_ROOT}/src/app/workbench/mission_stage.cpp\")" ) ) );
  CHECK( text.contains( QStringLiteral( "does not name the repository source root" ) ) );
}
