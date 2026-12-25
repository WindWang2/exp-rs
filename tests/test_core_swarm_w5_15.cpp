// tests/test_core_swarm_w5_15.cpp
//
// Source-contract regression coverage for issue-sweep cluster W5-15.  The
// cluster mostly repairs vendored QGIS vector-tile provider/parser edge cases
// whose red state is directly visible as a missing guard, stale copy, or
// malformed string construction.  These needles pin the exact repaired
// contracts without requiring network services or VTPK/MBTiles fixtures.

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

TEST_CASE( "arcgis vector tile clone preserves tilemap metadata [R1-core-P3-635]", "[core][w5_15][vectortile]" )
{
  const QString source = readRepoText( QStringLiteral( "src/core/vectortile/qgsarcgisvectortileservicedataprovider.cpp" ) );
  requireContains( source, QStringLiteral( "mTileMapUrl = other.mTileMapUrl;" ) );
}

TEST_CASE( "arcgis vector tile URI conversion has no dead parse [R1-core-P3-643]", "[core][w5_15][vectortile]" )
{
  const QString source = readRepoText( QStringLiteral( "src/core/vectortile/qgsarcgisvectortileservicedataprovider.cpp" ) );
  requireNotContains( source, QStringLiteral( "QgsDataSourceUri dsUri;\n  dsUri.setEncodedUri( uri );\n  return uri;" ) );
}

TEST_CASE( "mapbox match branches context and sprite ratio are guarded [R1-core-P3-649][R1-core-P3-650][R1-core-P3-659]", "[core][w5_15][vectortile]" )
{
  const QString source = readRepoText( QStringLiteral( "src/core/vectortile/qgsmapboxglstyleconverter.cpp" ) );
  requireContains( source, QStringLiteral( "QgsMapBoxGlStyleConversionContext &context = contextPtr ? *contextPtr : fallbackContext;" ) );
  requireContains( source, QStringLiteral( "if ( whenString.isEmpty() )" ) );
  requireContains( source, QStringLiteral( "if ( !hasBranch )" ) );
  requireNotContains( source, QStringLiteral( "caseString += u\"THEN %1 \"_s.arg( parseValue( expression.at( i + 1 ), context, colorExpected ) );\n      }\n      caseString += u\"ELSE" ) );
  requireContains( source, QStringLiteral( "spriteDefinition.value( u\"pixelRatio\"_s, 1.0 ).toDouble()" ) );
  requireContains( source, QStringLiteral( "if ( pixelRatio <= 0.0 )" ) );
}

TEST_CASE( "vector tile layer setup state is reset deduplicated delegated and null-safe [R1-core-P3-654][R1-core-P3-645][R1-core-P3-655][R1-core-P3-646]", "[core][w5_15][vectortile]" )
{
  const QString labeling = readRepoText( QStringLiteral( "src/core/vectortile/qgsvectortilebasiclabeling.cpp" ) );
  requireContains( labeling, QStringLiteral( "for ( auto layerIt = tileData.constBegin(); layerIt != tileData.constEnd(); ++layerIt )" ) );
  requireNotContains( labeling, QStringLiteral( "if ( layerStyle.layerName().isEmpty() )\n    {\n      // matching all layers" ) );

  const QString renderer = readRepoText( QStringLiteral( "src/core/vectortile/qgsvectortilebasicrenderer.cpp" ) );
  requireContains( renderer, QStringLiteral( "mRequiredFields.clear();" ) );

  const QString connection = readRepoText( QStringLiteral( "src/core/vectortile/qgsvectortileconnection.cpp" ) );
  requireContains( connection, QStringLiteral( "return encodedUri( conn );" ) );

  const QString layerRenderer = readRepoText( QStringLiteral( "src/core/vectortile/qgsvectortilelayerrenderer.cpp" ) );
  requireContains( layerRenderer, QStringLiteral( "layer->dataProvider() ? qgis::down_cast< const QgsVectorTileDataProvider * >( layer->dataProvider() )->clone() : nullptr" ) );
  requireContains( layerRenderer, QStringLiteral( "if ( ctx.renderingStopped() || !mDataProvider )" ) );
}

TEST_CASE( "vector tile decoder and utility edge cases are guarded [R1-core-P3-661][R1-core-P3-647][R1-core-P3-648][R1-core-P3-652][R1-core-P3-653]", "[core][w5_15][vectortile]" )
{
  const QString decoder = readRepoText( QStringLiteral( "src/core/vectortile/qgsvectortilemvtdecoder.cpp" ) );
  requireContains( decoder, QStringLiteral( "const int extent = layer.extent() > 0 ? static_cast<int>( layer.extent() ) : 4096;" ) );

  const QString utils = readRepoText( QStringLiteral( "src/core/vectortile/qgsvectortileutils.cpp" ) );
  requireContains( utils, QStringLiteral( "context.spriteDefinitions( spritesIterator.key() ).isEmpty()" ) );
  requireContains( utils, QStringLiteral( "QUrl::toPercentEncoding( it.key() )" ) );
  requireContains( utils, QStringLiteral( "QUrl::toPercentEncoding( it.value() )" ) );
  requireContains( utils, QStringLiteral( "QRandomGenerator::system()->bounded( tiles.count() )" ) );
  requireContains( utils, QStringLiteral( "if ( !decoder.decode( rawTile ) )" ) );
  requireContains( utils, QStringLiteral( "if ( !gg )" ) );
  requireNotContains( utils, QStringLiteral( "tiles[rand() % tiles.count()]" ) );
}

TEST_CASE( "vector tile writer checks output and reports numeric field types [R1-core-P3-651][R1-core-P3-657]", "[core][w5_15][vectortile]" )
{
  const QString writer = readRepoText( QStringLiteral( "src/core/vectortile/qgsvectortilewriter.cpp" ) );
  requireContains( writer, QStringLiteral( "if ( f.write( tileData ) != tileData.size() )" ) );
  requireContains( writer, QStringLiteral( "if ( mbtiles->tileData( tileID.zoomLevel(), tileID.column(), rowTMS ) != gzipTileData )" ) );
  requireContains( writer, QStringLiteral( "field.type() == QMetaType::Type::LongLong" ) );
  requireContains( writer, QStringLiteral( "field.type() == QMetaType::Type::Float" ) );
}

TEST_CASE( "tile package readers and xyz/web helpers fail explicitly [R1-core-P3-658][R1-core-P3-663][R1-core-P3-664][R1-core-P3-665][R1-core-P3-666]", "[core][w5_15][vectortile]" )
{
  const QString mbtiles = readRepoText( QStringLiteral( "src/core/vectortile/qgsmbtilesvectortiledataprovider.cpp" ) );
  CHECK( mbtiles.count( QStringLiteral( "if ( !mbReader.open() )" ) ) == 2 );

  const QString vtpkTiles = readRepoText( QStringLiteral( "src/core/vectortile/qgsvtpktiles.cpp" ) );
  CHECK( vtpkTiles.count( QStringLiteral( "== static_cast<zip_int64_t>( len )" ) ) == 7 );
  requireNotContains( vtpkTiles, QStringLiteral( "zip_fread( file, buf.get(), len ) != -1" ) );
  requireNotContains( vtpkTiles, QStringLiteral( "zip_fread( file, buf.data(), len ) != -1" ) );

  const QString vtpkProvider = readRepoText( QStringLiteral( "src/core/vectortile/qgsvtpkvectortiledataprovider.cpp" ) );
  requireContains( vtpkProvider, QStringLiteral( "if ( !reader.open() )" ) );
  requireContains( vtpkProvider, QStringLiteral( "if ( !reader->open() )" ) );
  requireNotContains( vtpkProvider, QStringLiteral( "mCrs = other.mCrs;\n  ;" ) );

  const QString xyz = readRepoText( QStringLiteral( "src/core/vectortile/qgsxyzvectortiledataprovider.cpp" ) );
  requireNotContains( xyz, QStringLiteral( "uriComponents[u\"type\"_s] == \"mbtiles\"_L1" ) );
  const QString xyzHeader = readRepoText( QStringLiteral( "src/core/vectortile/qgsxyzvectortiledataprovider.h" ) );
  CHECK( xyzHeader.count( QStringLiteral( "loadFromNetwork" ) ) == 1 );

  const QString web = readRepoText( QStringLiteral( "src/core/web/qgswebenginepage.cpp" ) );
  requireContains( web, QStringLiteral( "qgswebenginepage.cpp" ) );
  CHECK( web.count( QStringLiteral( "QTimer::singleShot( 30000, &loop, &QEventLoop::quit );" ) ) == 6 );
  requireContains( web, QStringLiteral( "bool result = false;" ) );
}
