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

TEST_CASE( "environment stamping is structural and the target-scan finaliser stays last", "[buildci][w2b_32][registration]" )
{
  const QString text = cmakeText();
  REQUIRE_FALSE( text.isEmpty() );
  // #2361: the ordering contract this test used to pin (the env applier had to
  // be registered after every test) is retired with the applier itself —
  // include-time stamping provably never reached PRE_TEST-discovered cases.
  // The replacement is structural: mods stamp each case at birth inside the
  // discovery wrapper, so a registration added anywhere in this file cannot
  // escape stamping. Pin the structural pieces; the target-scan finaliser
  // (modal watchdog injection, #2355) keeps its own last-position contract.
  CHECK_FALSE( text.contains( QStringLiteral( "sicnu_register_test_env_applier()" ) ) );
  CHECK( text.contains( QStringLiteral( "SICNU_TEST_ENV_MODS_FILE" ) ) );
  // Both finaliser sweeps (QML-scan suppression + modal watchdog) must sit
  // after the last registration or late targets escape them — the four
  // registrations that used to land after the QML sweep are exactly how this
  // class of bug looks (#2361 sweep-ordering family).
  const int qmlPos = text.indexOf( QStringLiteral( "get_property(_sicnu_test_targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)" ) );
  const int modalPos = text.indexOf( QStringLiteral( "get_property(_sicnu_modal_sweep_targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)" ) );
  REQUIRE( qmlPos >= 0 );
  REQUIRE( modalPos > qmlPos );
  CHECK( text.indexOf( QStringLiteral( "sicnu_add_test(" ), qmlPos ) < 0 );
  CHECK( text.indexOf( QStringLiteral( "sicnu_discover_tests(" ), qmlPos ) < 0 );
  CHECK( text.indexOf( QStringLiteral( "add_executable(" ), qmlPos ) < 0 );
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
