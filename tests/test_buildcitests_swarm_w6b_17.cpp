/***************************************************************************
  tests/test_buildcitests_swarm_w6b_17.cpp — Cluster W6b-17 regression cases.

  The tolerant Catch discovery wrapper generates CMake code. That generated
  text must be written as one argument, while the wrapper template itself is
  never a direct include target: tests/CMakeLists.txt configures it first.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

namespace
{
QString repoText( const QString &path )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( path ) );
  if ( !file.open( QIODevice::ReadOnly ) )
    return QString();
  return QString::fromUtf8( file.readAll() );
}
}

TEST_CASE( "Catch discovery placeholder script writes semicolons losslessly [R1-build-ci-tests-P3-16]",
           "[buildci][w6b_17][cmake]" )
{
  const QString text = repoText( QStringLiteral( "cmake/SicnuCatchAddTests.cmake" ) );
  REQUIRE_FALSE( text.isEmpty() );

  // The placeholder script is handed to file(WRITE) as ONE quoted argument
  // (an unquoted expansion list-joins its semicolons into a corrupt
  // fragment). Since GOAL-02 I1 it lands on a per-caller staging file that
  // is published over the registry by rename, so a concurrent ctest never
  // reads a half-written placeholder; the quoting contract rides along
  // unchanged. The publish goes through _sicnu_publish because this wrapper
  // runs inside ctest's include processing: a rename must report failure
  // (RESULT) instead of raising, which would abort the whole run. Both
  // unquoted forms are forbidden: a direct one beside the staged publish
  // would still corrupt the registry (review 2-E1).
  CHECK( text.contains( QStringLiteral( "file(WRITE \"${_ctest_file}.tmp.${_SICNU_stage_id}\" \"${_placeholder_script}\")" ) ) );
  CHECK_FALSE( text.contains( QStringLiteral( "file(WRITE \"${_ctest_file}.tmp.${_SICNU_stage_id}\" ${_placeholder_script})" ) ) );
  CHECK_FALSE( text.contains( QStringLiteral( "file(WRITE \"${_ctest_file}\" \"${_placeholder_script}\")" ) ) );
  CHECK_FALSE( text.contains( QStringLiteral( "file(WRITE \"${_ctest_file}\" ${_placeholder_script})" ) ) );
  CHECK( text.contains( QStringLiteral( "_sicnu_publish(\"${_ctest_file}.tmp.${_SICNU_stage_id}\" \"${_ctest_file}\")" ) ) );
  CHECK( text.contains( QStringLiteral( "file(RENAME \"${FROM}\" \"${TO}\" RESULT _sicnu_publish_rc)" ) ) );
}

TEST_CASE( "Catch discovery wrapper is configured before inclusion [R1-build-ci-tests-P3-17]",
           "[buildci][w6b_17][cmake]" )
{
  const QString wrapper = repoText( QStringLiteral( "cmake/SicnuCatchAddTests.cmake" ) );
  const QString registration = repoText( QStringLiteral( "tests/CMakeLists.txt" ) );
  REQUIRE_FALSE( wrapper.isEmpty() );
  REQUIRE_FALSE( registration.isEmpty() );

  CHECK( wrapper.contains( QStringLiteral( "include(\"@SICNU_CATCH_ADD_TESTS_UPSTREAM@\")" ) ) );
  CHECK( registration.contains( QStringLiteral( "get_property(SICNU_CATCH_ADD_TESTS_UPSTREAM CACHE _CATCH_DISCOVER_TESTS_SCRIPT PROPERTY VALUE)" ) ) );
  CHECK( registration.contains( QStringLiteral( "configure_file(" ) ) );
  CHECK( registration.contains( QStringLiteral( "\"${CMAKE_BINARY_DIR}/cmake/SicnuCatchAddTests.cmake\"" ) ) );
  CHECK( registration.contains( QStringLiteral( "set(_CATCH_DISCOVER_TESTS_SCRIPT \"${CMAKE_BINARY_DIR}/cmake/SicnuCatchAddTests.cmake\")" ) ) );
}
