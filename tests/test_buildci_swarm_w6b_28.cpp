/***************************************************************************
  tests/test_buildci_swarm_w6b_28.cpp — Cluster W6b-28 regression case.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

TEST_CASE( "mission parity CMake source gate is line-oriented and comment-aware [F-O-tools-packaging-01-04]",
           "[buildci][w6b_28][packaging]" )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "mission-runtime-gate/tests/test_mission_runtime_parity.cpp" ) ) );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  const QString text = QString::fromUtf8( file.readAll() );
  REQUIRE_FALSE( text.isEmpty() );

  CHECK( text.contains( QStringLiteral( "Match one complete source-list" ) ) );
  CHECK( text.contains( QStringLiteral( "text.split( QLatin1Char( '\\n' ) )" ) ) );
  CHECK( text.contains( QStringLiteral( "line.indexOf( QLatin1Char( '#' ) )" ) ) );
  CHECK( text.contains( QStringLiteral( "line.truncate( commentAt )" ) ) );
  CHECK( text.contains( QStringLiteral( "relativePaths.contains( token )" ) ) );
  CHECK( text.contains( QStringLiteral( "\"../app/workbench/%1\"" ) ) );
  CHECK_FALSE( text.contains( QStringLiteral( "re.match( readRepoFile( cmake ).simplified() )" ) ) );
}
