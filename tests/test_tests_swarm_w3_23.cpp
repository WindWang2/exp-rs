/***************************************************************************
  tests/test_tests_swarm_w3_23.cpp — Cluster W3-23 regression case.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

TEST_CASE( "io test helper forwards offline skip exit codes to discovery", "[tests][w3_23][registration]" )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "tests/CMakeLists.txt" ) ) );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  const QString text = QString::fromUtf8( file.readAll() );
  const int helper = text.indexOf( QStringLiteral( "function(sicnu_add_io_test NAME)" ) );
  REQUIRE( helper >= 0 );
  const int end = text.indexOf( QStringLiteral( "endfunction()" ), helper );
  REQUIRE( end > helper );
  const QString body = text.mid( helper, end - helper );
  CHECK( body.contains( QStringLiteral( "cmake_parse_arguments(IOT" ) ) );
  CHECK( body.contains( QStringLiteral( "${IOT_UNPARSED_ARGUMENTS}" ) ) );
  CHECK( text.contains( QStringLiteral( "sicnu_add_io_test(test_io_remote_range SKIP_RETURN_CODE 77)" ) ) );
  CHECK( text.contains( QStringLiteral( "sicnu_add_io_test(test_io_doctor SKIP_RETURN_CODE 77)" ) ) );
  CHECK( text.contains( QStringLiteral( "sicnu_add_io_test(test_io_stac_client SKIP_RETURN_CODE 77)" ) ) );
  CHECK( text.contains( QStringLiteral( "sicnu_add_io_test(test_io_identity SKIP_RETURN_CODE 77)" ) ) );
  CHECK( text.contains( QStringLiteral( "if(\"SKIP_RETURN_CODE\" IN_LIST SDT_UNPARSED_ARGUMENTS)" ) ) );
  CHECK( text.contains( QStringLiteral( "set(_sat_skip_is_failure SKIP_IS_FAILURE)" ) ) );
}
