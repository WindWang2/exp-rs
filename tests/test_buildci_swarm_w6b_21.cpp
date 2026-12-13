/***************************************************************************
  tests/test_buildci_swarm_w6b_21.cpp — Cluster W6b-21 regression case.

  ENVIRONMENT_MODIFICATION exists only in CMake 3.22+. On older supported
  configure versions the harness must stop explicitly rather than write an
  inert arbitrary test property and silently lose its environment contract.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

TEST_CASE( "test environment injection fails closed before CMake 3.22 [F-O-build-cmake-01-07]",
           "[buildci][w6b_21][cmake]" )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "cmake/SicnuTestEnv.cmake" ) ) );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  const QString text = QString::fromUtf8( file.readAll() );
  REQUIRE_FALSE( text.isEmpty() );

  CHECK( text.contains( QStringLiteral( "if(CMAKE_VERSION VERSION_LESS 3.22)" ) ) );
  CHECK( text.contains( QStringLiteral( "message(FATAL_ERROR" ) ) );
  CHECK( text.contains( QStringLiteral( "injection uses ENVIRONMENT_MODIFICATION" ) ) );
  CHECK( text.count( QStringLiteral( "_sicnu_require_test_env_cmake_version()" ) ) == 3 );
  CHECK( text.contains( QStringLiteral( "function(sicnu_configure_test_harness_env)\n  _sicnu_require_test_env_cmake_version()" ) ) );
  CHECK( text.contains( QStringLiteral( "function(sicnu_set_test_env test_name)\n  _sicnu_require_test_env_cmake_version()" ) ) );
  CHECK( text.contains( QStringLiteral( "function(sicnu_register_test_env_applier)\n  _sicnu_require_test_env_cmake_version()" ) ) );
}
