/***************************************************************************
  tests/test_buildci_swarm_w6b_24.cpp — Cluster W6b-24 regression cases.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>
#include <QJsonValue>

namespace
{
QJsonObject exemptionsDocument()
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "data/contracts/contract_exemptions.json" ) ) );
  if ( !file.open( QIODevice::ReadOnly ) )
    return {};
  return QJsonDocument::fromJson( file.readAll() ).object();
}
}

TEST_CASE( "contract exemptions do not claim missing adapter capability sidecars [F-O-data-contracts-01-01]",
           "[buildci][w6b_24][contracts]" )
{
  const QJsonObject root = exemptionsDocument();
  REQUIRE_FALSE( root.isEmpty() );
  const QJsonArray exemptions = root.value( QStringLiteral( "exemptions" ) ).toArray();
  bool sawGaussian = false;
  for ( const QJsonValue &value : exemptions )
  {
    const QJsonObject entry = value.toObject();
    if ( entry.value( QStringLiteral( "operatorId" ) ).toString() == QLatin1String( "opencv:gaussian_blur" ) )
    {
      sawGaussian = true;
      const QString reason = entry.value( QStringLiteral( "reason" ) ).toString();
      CHECK( reason.contains( QStringLiteral( "live schema" ) ) );
      CHECK_FALSE( reason.contains( QStringLiteral( "capability sidecar" ) ) );
    }
  }
  REQUIRE( sawGaussian );
}

TEST_CASE( "contract exemptions distinguish first-party and adapter operators [F-O-data-contracts-01-02]",
           "[buildci][w6b_24][contracts]" )
{
  const QJsonObject root = exemptionsDocument();
  REQUIRE_FALSE( root.isEmpty() );
  QString note;
  const QJsonArray lines = root.value( QStringLiteral( "note" ) ).toArray();
  for ( const QJsonValue &line : lines )
    note += line.toString() + QLatin1Char( '\n' );

  CHECK( note.contains( QStringLiteral( "python: entries are first-party" ) ) );
  CHECK( note.contains( QStringLiteral( "gdal:/otb:/opencv: entries are adapter operators, not" ) ) );
  CHECK( note.contains( QStringLiteral( "first-party contract holders" ) ) );
  CHECK_FALSE( note.contains( QStringLiteral( "first-party REGISTERED operators" ) ) );
}
