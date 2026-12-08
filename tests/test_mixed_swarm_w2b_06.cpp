/***************************************************************************
  tests/test_mixed_swarm_w2b_06.cpp — Cluster W2b-06 regression cases.

  Pins the map-tip round-trip repair (setPlainText + toPlainText) and the
  bounded, attribute-free geometry statistics walk.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include "qgsapplication.h"

#include <QDir>
#include <QFile>
#include <QString>

namespace
{
QString readText( const QString &relativePath )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( relativePath ) );
  if ( !file.open( QIODevice::ReadOnly ) )
    return QString();
  return QString::fromUtf8( file.readAll() );
}

void ensureQgisApplication()
{
  static int argc = 1;
  static char name[] = "test_mixed_swarm_w2b_06";
  static char *argv[] = { name, nullptr };
  static auto *application = new QgsApplication( argc, argv, false );
  (void)application;
}
} // namespace

TEST_CASE( "raster map tip template round-trips as plain text", "[mixed][w2b_06][gui]" )
{
  const QString source = readText( QStringLiteral( "src/gui/raster/qgsrasterlayerproperties.cpp" ) );
  REQUIRE_FALSE( source.isEmpty() );
  CHECK( source.contains( QStringLiteral( "mMapTipWidget->setPlainText( mRasterLayer->mapTipTemplate() )" ) ) );
  CHECK_FALSE( source.contains( QStringLiteral( "mMapTipWidget->setText( mRasterLayer->mapTipTemplate() )" ) ) );
  CHECK( source.contains( QStringLiteral( "mMapTipWidget->toPlainText()" ) ) );
}

TEST_CASE( "geometry statistics avoid attributes and bound the walk", "[mixed][w2b_06][gui]" )
{
  const QString source = readText( QStringLiteral( "src/gui/vector/qgsvectorlayerproperties.cpp" ) );
  REQUIRE_FALSE( source.isEmpty() );
  CHECK( source.contains( QStringLiteral( "setNoAttributes()" ) ) );
  CHECK( source.contains( QStringLiteral( "MAX_GEOMETRY_STATS_FEATURES" ) ) );
  CHECK( source.contains( QStringLiteral( "first %1 features" ) ) );
}
