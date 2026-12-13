/***************************************************************************
  tests/test_buildci_swarm_w6b_03.cpp — Cluster W6b-03 regression cases.

  Model manifests must describe what the runtime actually writes and must not
  flatten input-specific radiometric requirements into a single model-level
  state for a multi-modal feed.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>

namespace
{
QJsonObject loadModelManifest( const QString &name )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "models/" ) + name + QStringLiteral( "/model.json" ) ) );
  if ( !file.open( QIODevice::ReadOnly ) )
    return QJsonObject();
  return QJsonDocument::fromJson( file.readAll() ).object();
}
} // namespace

TEST_CASE( "model manifests publish executable raster output contracts [F-O-models-01-02]",
           "[buildci][w6b_03][models]" )
{
  const QJsonObject manifest = loadModelManifest( QStringLiteral( "sam-buildings-hr" ) );
  REQUIRE_FALSE( manifest.isEmpty() );

  CHECK( manifest.value( QStringLiteral( "output" ) ).toObject().value( QStringLiteral( "type" ) ).toString() == QStringLiteral( "raster" ) );
  const QString description = manifest.value( QStringLiteral( "description" ) ).toString();
  CHECK( description.contains( QStringLiteral( "raster mask" ) ) );
  CHECK( description.contains( QStringLiteral( "gdal:polygonize" ) ) );
  CHECK_FALSE( description.contains( QStringLiteral( "outputs polygons" ) ) );
}

TEST_CASE( "fusion model radiometric metadata stays input specific [F-O-models-01-03]",
           "[buildci][w6b_03][models]" )
{
  const QJsonObject manifest = loadModelManifest( QStringLiteral( "unet-forest-s1s2" ) );
  REQUIRE_FALSE( manifest.isEmpty() );

  CHECK_FALSE( manifest.value( QStringLiteral( "domain" ) ).toObject().contains( QStringLiteral( "radiometric_state" ) ) );
  const QString description = manifest.value( QStringLiteral( "description" ) ).toString();
  CHECK( description.contains( QStringLiteral( "Sentinel-1 sigma0" ) ) );
  CHECK( description.contains( QStringLiteral( "Sentinel-2 reflectance" ) ) );

  const QJsonArray inputs = manifest.value( QStringLiteral( "inputs" ) ).toArray();
  REQUIRE( inputs.size() == 2 );
  CHECK( inputs.at( 0 ).toObject().value( QStringLiteral( "name" ) ).toString() == QStringLiteral( "sar" ) );
  CHECK( inputs.at( 1 ).toObject().value( QStringLiteral( "name" ) ).toString() == QStringLiteral( "optical" ) );
}
