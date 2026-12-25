// tests/test_gui_swarm_w5_25.cpp
//
// Source-contract regression coverage for issue-sweep cluster W5-25: vector
// tile labeling-widget layer switching/model ownership, expression zoom
// consistency, dead connection-dialog declarations, and browser-menu item
// lifetimes.

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

namespace
{
QString readRepoText( const QString &relativePath )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( relativePath ) );
  if ( !file.open( QIODevice::ReadOnly ) )
  {
    // X-TE-01-F01: fail closed — an unreadable repo file used to yield an
    // empty string, which passes every negative-assertion pin
    // (REQUIRE(!contains)) and fails every positive one in confusing ways.
    FAIL( "readRepoText cannot open repo file: " + relativePath.toStdString() );
    return {};
  }
  return QString::fromUtf8( file.readAll() );
}

void requireContains( const QString &text, const QString &needle )
{
  INFO( needle.toStdString() );
  REQUIRE( text.contains( needle ) );
}

void requireNotContains( const QString &text, const QString &needle )
{
  INFO( needle.toStdString() );
  REQUIRE( !text.contains( needle ) );
}
} // namespace

TEST_CASE( "vector tile labeling widget layer switching and model replacement are safe [R1-gui-P3-405][R1-gui-P3-406]", "[gui][w5_25][vectortile]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/vectortile/qgsvectortilebasiclabelingwidget.cpp" ) );
  requireContains( source, QStringLiteral( "if ( layer && mVTLayer != layer )" ) );
  requireContains( source, QStringLiteral( "viewStyles->setModel( nullptr );" ) );
  requireContains( source, QStringLiteral( "delete mProxyModel;" ) );
  requireContains( source, QStringLiteral( "delete mModel;" ) );
  requireNotContains( source, QStringLiteral( "else if ( layer )\n  {\n    connect( layer, &QgsMapLayer::styleChanged" ) );
}

TEST_CASE( "vector tile labeling expression zoom variables use the same tile scale [R1-gui-P3-407]", "[gui][w5_25][vectortile]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/vectortile/qgsvectortilebasiclabelingwidget.cpp" ) );
  requireContains( source, QStringLiteral( "tileScope.setVariable( \"vector_tile_zoom\", mVTLayer ? mVTLayer->tileMatrixSet().scaleToZoom( tileScale ) : QgsVectorTileUtils::scaleToZoom( tileScale ), true );" ) );
  requireNotContains( source, QStringLiteral( "scaleToZoom( mMapCanvas->scale() )" ) );
}

TEST_CASE( "vector tile connection dialog has no undefined settings declaration [R1-gui-P3-404]", "[gui][w5_25][vectortile]" )
{
  const QString header = readRepoText( QStringLiteral( "src/gui/vectortile/qgsvectortileconnectiondialog.h" ) );
  requireNotContains( header, QStringLiteral( "settingsLastLoadingMode" ) );
  requireNotContains( header, QStringLiteral( "LoadingMode" ) );
  requireNotContains( header, QStringLiteral( "qgssettingsentryenumflag.h" ) );
}

TEST_CASE( "vector tile browser menu actions guard data item lifetimes [R1-gui-P3-408]", "[gui][w5_25][vectortile]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/vectortile/qgsvectortiledataitemguiprovider.cpp" ) );
  requireContains( source, QStringLiteral( "#include <QPointer>" ) );
  requireContains( source, QStringLiteral( "QList<QPointer<QgsVectorTileLayerItem>> vtConnectionItemPointers" ) );
  requireContains( source, QStringLiteral( "item = QPointer<QgsVectorTileLayerItem>( layerItem )" ) );
  requireContains( source, QStringLiteral( "item = QPointer<QgsVectorTileRootItem>( rootItem )" ) );
  requireContains( source, QStringLiteral( "if ( !liveItems.isEmpty() )" ) );
  requireNotContains( source, QStringLiteral( "[layerItem] { editConnection( layerItem ); }" ) );
  requireNotContains( source, QStringLiteral( "[layerItem] { duplicateConnection( layerItem ); }" ) );
  requireNotContains( source, QStringLiteral( "[rootItem] { newConnection( rootItem ); }" ) );
}
