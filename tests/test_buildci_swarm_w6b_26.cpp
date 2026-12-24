/***************************************************************************
  tests/test_buildci_swarm_w6b_26.cpp — Cluster W6b-26 regression cases.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QString>
#include <QJsonValue>

namespace
{
QJsonArray censusEntries()
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "data/contracts/determinism_census.snap.json" ) ) );
  if ( !file.open( QIODevice::ReadOnly ) )
    return {};
  return QJsonDocument::fromJson( file.readAll() ).object().value( QStringLiteral( "entries" ) ).toArray();
}
}

TEST_CASE( "determinism census scans OpenCV and OTB ancestor classes [F-O-data-contracts-03-02]",
           "[buildci][w6b_26][contracts]" )
{
  const QJsonArray entries = censusEntries();
  REQUIRE_FALSE( entries.isEmpty() );
  int adapterEntries = 0;
  for ( const QJsonValue &value : entries )
  {
    const QJsonObject entry = value.toObject();
    const QString prefix = entry.value( QStringLiteral( "prefix" ) ).toString();
    if ( prefix != QLatin1String( "opencv:" ) && prefix != QLatin1String( "otb:" ) )
      continue;
    ++adapterEntries;
    const QString note = entry.value( QStringLiteral( "source" ) ).toObject().value( QStringLiteral( "note" ) ).toString();
    CHECK_FALSE( note.contains( QStringLiteral( "OpenCvOperatorBase' not in scan" ) ) );
    CHECK_FALSE( note.contains( QStringLiteral( "OtbOperatorBase' not in scan" ) ) );
  }
  CHECK( adapterEntries == 10 );
}

TEST_CASE( "determinism census covers python runtime operators [F-O-data-contracts-03-03]",
           "[buildci][w6b_26][contracts]" )
{
  const QJsonArray entries = censusEntries();
  REQUIRE_FALSE( entries.isEmpty() );
  QSet<QString> ids;
  QSet<QString> exempted;
  for ( const QJsonValue &value : entries )
  {
    const QJsonObject entry = value.toObject();
    const QString id = entry.value( QStringLiteral( "operatorId" ) ).toString();
    ids.insert( id );
    if ( entry.value( QStringLiteral( "exempted" ) ).toBool() )
      exempted.insert( id );
  }
  CHECK( ids.contains( QStringLiteral( "python:environment" ) ) );
  CHECK( ids.contains( QStringLiteral( "python:run_script" ) ) );
  CHECK( exempted.contains( QStringLiteral( "python:environment" ) ) );
  CHECK( exempted.contains( QStringLiteral( "python:run_script" ) ) );
}
