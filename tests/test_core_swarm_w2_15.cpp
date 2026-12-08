/***************************************************************************
  tests/test_core_swarm_w2_15.cpp — Cluster W2-15 regression cases.

  Pins the locally observable repairs from this cluster:
    * an MVT polygon whose first command is ClosePath no longer indexes
      tmpPoints.first() on an empty vector (R1-core-P2-260);
    * setStyle() outside [0,N-1] is a documented no-op instead of a write
      past the style list (R1-core-P2-269);
    * encodeUri() writes extra url_N/urlName_N pairs from the input map
      instead of reading them back from the half-built URI and stopping at
      the first pair (R1-core-P2-273).
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include "qgsapplication.h"
#include "qgscoordinatetransform.h"
#include "qgsfields.h"
#include "qgsprovidermetadata.h"
#include "qgsproviderregistry.h"
#include "qgsvectortilebasicrenderer.h"
#include "qgsvectortileloader.h"
#include "qgsvectortilematrixset.h"
#include "qgsvectortilemvtdecoder.h"

#include <QByteArray>
#include <QMap>
#include <QString>
#include <QVariantMap>

namespace
{
void ensureQgisApplication()
{
  static int argc = 1;
  static char name[] = "test_core_swarm_w2_15";
  static char *argv[] = { name, nullptr };
  static auto *application = new QgsApplication( argc, argv, false );
  (void)application;
}
} // namespace

TEST_CASE( "MVT ClosePath before MoveTo is rejected without reading an empty ring",
           "[core][w2_15][vectortile]" )
{
  // command = (count << 3) | id, ClosePath id = 7 with count 1.
  vector_tile::Tile tile;
  auto *layer = tile.add_layers();
  layer->set_version( 2 );
  layer->set_name( "malformed" );
  layer->set_extent( 4096 );
  auto *feature = layer->add_features();
  feature->set_type( vector_tile::Tile_GeomType_POLYGON );
  feature->add_geometry( ( 1u << 3 ) | 7u );

  const std::string bytes = tile.SerializeAsString();
  QMap<QString, QByteArray> sources;
  sources.insert( QStringLiteral( "0" ), QByteArray( bytes.data(), static_cast<int>( bytes.size() ) ) );

  const QgsVectorTileMatrixSet structure = QgsVectorTileMatrixSet::fromWebMercator( 0, 0 );
  QgsVectorTileMVTDecoder decoder( structure );
  REQUIRE( decoder.decode( QgsVectorTileRawData( QgsTileXYZ( 0, 0, 0 ), sources ) ) );

  const QgsVectorTileFeatures features = decoder.layerFeatures( QMap<QString, QgsFields>(), QgsCoordinateTransform() );
  REQUIRE( features.contains( QStringLiteral( "malformed" ) ) );
  REQUIRE( features.value( QStringLiteral( "malformed" ) ).size() == 1 );
  // The ring never opened, so the feature ends up with an empty geometry.
  CHECK( features.value( QStringLiteral( "malformed" ) ).at( 0 ).geometry().isEmpty() );
}

TEST_CASE( "basic renderer setStyle ignores out-of-range indices",
           "[core][w2_15][vectortile]" )
{
  QgsVectorTileBasicRenderer renderer;
  QList<QgsVectorTileBasicRendererStyle> styles;
  styles << QgsVectorTileBasicRendererStyle( QStringLiteral( "first" ), QStringLiteral( "layer" ), Qgis::GeometryType::Polygon );
  styles << QgsVectorTileBasicRendererStyle( QStringLiteral( "second" ), QStringLiteral( "layer" ), Qgis::GeometryType::Polygon );
  renderer.setStyles( styles );

  renderer.setStyle( -1, QgsVectorTileBasicRendererStyle( QStringLiteral( "bad-low" ) ) );
  renderer.setStyle( 2, QgsVectorTileBasicRendererStyle( QStringLiteral( "bad-high" ) ) );

  REQUIRE( renderer.styles().size() == 2 );
  CHECK( renderer.styles().at( 0 ).styleName() == QStringLiteral( "first" ) );
  CHECK( renderer.styles().at( 1 ).styleName() == QStringLiteral( "second" ) );
}

TEST_CASE( "xyz vector tile URI round-trips multiple source URLs",
           "[core][w2_15][vectortile]" )
{
  ensureQgisApplication();
  QgsProviderMetadata *metadata = QgsProviderRegistry::instance()->providerMetadata( QStringLiteral( "xyzvectortiles" ) );
  REQUIRE( metadata );

  QVariantMap parts;
  parts.insert( QStringLiteral( "url" ), QStringLiteral( "https://example.com/one/{z}/{x}/{y}.png" ) );
  parts.insert( QStringLiteral( "urlName" ), QStringLiteral( "one" ) );
  parts.insert( QStringLiteral( "url_2" ), QStringLiteral( "https://example.com/two/{z}/{x}/{y}.png" ) );
  parts.insert( QStringLiteral( "urlName_2" ), QStringLiteral( "two" ) );

  const QString uri = metadata->encodeUri( parts );
  REQUIRE_FALSE( uri.isEmpty() );

  const QVariantMap decoded = metadata->decodeUri( uri );
  CHECK( decoded.value( QStringLiteral( "urlName_2" ) ).toString() == QStringLiteral( "two" ) );
  CHECK( decoded.value( QStringLiteral( "url_2" ) ).toString() == QStringLiteral( "https://example.com/two/{z}/{x}/{y}.png" ) );
}
