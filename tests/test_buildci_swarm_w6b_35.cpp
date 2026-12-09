/***************************************************************************
  tests/test_buildci_swarm_w6b_35.cpp — Cluster W6b-35 regression case.

  gen-meta must prove the complete in-memory sidecar+relations state before
  publishing either half.  A relations validation error cannot be allowed to
  strand freshly written sidecars next to the stale relations document.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

TEST_CASE( "capability gen-meta validates relations before publishing sidecars [F-O-scripts-01-06]",
           "[buildci][w6b_35][scripts]" )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "scripts/capability_knowledge_tool.cpp" ) ) );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  const QString source = QString::fromUtf8( file.readAll() );
  REQUIRE_FALSE( source.isEmpty() );

  const int validateRelations = source.indexOf( QStringLiteral( "validateRelations( relations, known )" ) );
  const int sidecarWriteLoop = source.indexOf( QStringLiteral( "for ( const auto &[ desc, doc ] : documents )" ) );
  const int relationsWrite = source.indexOf( QStringLiteral( "writeTextFile( relationsPath" ) );
  REQUIRE( validateRelations >= 0 );
  REQUIRE( sidecarWriteLoop >= 0 );
  REQUIRE( relationsWrite >= 0 );

  CHECK( validateRelations < sidecarWriteLoop );
  CHECK( sidecarWriteLoop < relationsWrite );
  CHECK( source.contains( QStringLiteral( "writing any sidecar:" ) ) );
  CHECK( source.contains( QStringLiteral( "== static_cast<qint64>( content.size() )" ) ) );
}
