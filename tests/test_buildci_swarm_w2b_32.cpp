/***************************************************************************
  tests/test_buildci_swarm_w2b_32.cpp — Cluster W2b-32 regression cases.

  These cases pin the test-registration contracts themselves: Catch-discovered
  serialisation must live on the discovered ctest entries, environment/QML
  finalisers must be the last registration step, teaching helper arguments must
  be forwarded, and tests must use the interpreter pinned by the harness.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

namespace
{
QString cmakeText()
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "tests/CMakeLists.txt" ) ) );
  if ( !file.open( QIODevice::ReadOnly ) )
    return QString();
  return QString::fromUtf8( file.readAll() );
}
}

TEST_CASE( "Catch discovered benchmarks carry RUN_SERIAL as test properties", "[buildci][w2b_32][registration]" )
{
  const QString text = cmakeText();
  REQUIRE_FALSE( text.isEmpty() );
  CHECK_FALSE( text.contains( QStringLiteral( "set_property(TARGET test_dataset_quality_scale PROPERTY RUN_SERIAL" ) ) );
  CHECK_FALSE( text.contains( QStringLiteral( "set_property(TARGET test_data_foundation_scale PROPERTY RUN_SERIAL" ) ) );
  CHECK_FALSE( text.contains( QStringLiteral( "set_property(TARGET test_platform7_library PROPERTY RUN_SERIAL" ) ) );
  CHECK_FALSE( text.contains( QStringLiteral( "set_property(TARGET test_mlops8_scale PROPERTY RUN_SERIAL" ) ) );
  CHECK( text.contains( QStringLiteral( "sicnu_add_test(test_dataset_quality_scale TIMEOUT 600 RUN_SERIAL TRUE" ) ) );
  CHECK( text.contains( QStringLiteral( "sicnu_discover_tests(test_workflow_resume_provenance RUN_SERIAL TRUE)" ) ) );
}

TEST_CASE( "environment and QML finalisers are the last registration step", "[buildci][w2b_32][registration]" )
{
  const QString text = cmakeText();
  REQUIRE_FALSE( text.isEmpty() );
  const int envPos = text.indexOf( QStringLiteral( "sicnu_register_test_env_applier()" ) );
  const int qmlPos = text.indexOf( QStringLiteral( "get_property(_sicnu_test_targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)" ) );
  REQUIRE( envPos >= 0 );
  REQUIRE( qmlPos > envPos );
  CHECK( text.indexOf( QStringLiteral( "sicnu_add_test(" ), envPos ) < 0 );
  CHECK( text.indexOf( QStringLiteral( "sicnu_discover_tests(" ), envPos ) < 0 );
}

TEST_CASE( "teaching registration forwards discovery arguments", "[buildci][w2b_32][registration]" )
{
  const QString text = cmakeText();
  REQUIRE_FALSE( text.isEmpty() );
  CHECK( text.contains( QStringLiteral( "cmake_parse_arguments(SAT \"\" \"TEST_PREFIX;TEST_SPEC\" \"\" ${ARGN})" ) ) );
  CHECK( text.contains( QStringLiteral( "sicnu_discover_tests(${NAME} ${_sat_discovery_args})" ) ) );
  CHECK( text.contains( QStringLiteral( "unrecognized or incomplete arguments" ) ) );
}

TEST_CASE( "tests use the harness-pinned Python interpreter", "[buildci][w2b_32][registration]" )
{
  const QString text = cmakeText();
  REQUIRE_FALSE( text.isEmpty() );
  CHECK_FALSE( text.contains( QStringLiteral( "find_package(Python3 COMPONENTS Interpreter QUIET)" ) ) );
  CHECK_FALSE( text.contains( QStringLiteral( "Python3_EXECUTABLE" ) ) );
  CHECK( text.contains( QStringLiteral( "file(TO_CMAKE_PATH \"${Python_EXECUTABLE}\" _python_mvp_interpreter)" ) ) );
}

TEST_CASE( "test CMake stays compatible with the declared CMake 3.20 floor", "[buildci][w2b_32][registration]" )
{
  const QString text = cmakeText();
  REQUIRE_FALSE( text.isEmpty() );
  CHECK_FALSE( text.contains( QStringLiteral( "$CACHE{_CATCH_DISCOVER_TESTS_SCRIPT}" ) ) );
  CHECK( text.contains( QStringLiteral( "get_property(SICNU_CATCH_ADD_TESTS_UPSTREAM CACHE _CATCH_DISCOVER_TESTS_SCRIPT PROPERTY VALUE)" ) ) );
}
