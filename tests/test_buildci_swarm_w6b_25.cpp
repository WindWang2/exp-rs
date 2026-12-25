/***************************************************************************
  tests/test_buildci_swarm_w6b_25.cpp — Cluster W6b-25 regression case.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QString>
#include <QJsonValue>

TEST_CASE( "contract graph snapshot origins omit unstable source line numbers [F-O-data-contracts-02-02]",
           "[buildci][w6b_25][contracts]" )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "data/contracts/contract_graph.snap.json" ) ) );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  const QJsonObject root = QJsonDocument::fromJson( file.readAll() ).object();
  REQUIRE_FALSE( root.isEmpty() );

  const QRegularExpression lineSuffix( QStringLiteral( ":\\d+$" ) );
  int checked = 0;
  const auto checkOrigins = [&]( const QJsonArray &items ) {
    for ( const QJsonValue &value : items )
    {
      const QString origin = value.toObject().value( QStringLiteral( "origin" ) ).toString();
      if ( origin.isEmpty() )
        continue;
      ++checked;
      CHECK_FALSE( lineSuffix.match( origin ).hasMatch() );
    }
  };
  checkOrigins( root.value( QStringLiteral( "nodes" ) ).toArray() );
  checkOrigins( root.value( QStringLiteral( "edges" ) ).toArray() );
  CHECK( checked > 0 );
}
