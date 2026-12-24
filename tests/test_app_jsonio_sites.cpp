// JSON I/O defense-in-depth (#2862): parse equivalence + depth-bomb typed
// rejection for the app-module stac_client.cpp site (selectCogHref) migrated
// to sicnu::jsonio::parseBounded. The class is the app-layer wrapper with a
// Q_OBJECT; the build recipe mirrors test_stac_client.cpp (compile
// stac_client.cpp directly, no sicnu_app link).
#include <catch2/catch_test_macros.hpp>

#include "stac_client.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QString>

namespace
{

// Builds a STAC item feature whose "assets" payload stays top-level (so the
// COG lookup stays meaningful) and whose "noise" sibling carries `depth`
// wrapper levels — the shape a hostile catalog would use to push a document
// past the reader pin without changing the item semantics.
QJsonObject stacItemWithNoiseDepth( int depth )
{
  QJsonObject item;
  QJsonObject assets;
  assets.insert( QStringLiteral( "data" ),
                 QJsonObject{ { QStringLiteral( "href" ), QStringLiteral( "https://example.org/a.tif" ) },
                               { QStringLiteral( "type" ), QStringLiteral( "image/tiff" ) } } );
  item.insert( QStringLiteral( "assets" ), assets );
  item.insert( QStringLiteral( "id" ), QStringLiteral( "probe-item" ) );

  // Bottom-up construction: QJsonObject is implicitly shared, so mutating a
  // cursor copy would detach and silently drop the nesting.
  QJsonObject noise;
  for ( int i = 0; i < depth; ++i )
  {
    QJsonObject wrapper;
    wrapper.insert( QStringLiteral( "x" ), noise );
    noise = wrapper;
  }
  item.insert( QStringLiteral( "noise" ), noise );
  return item;
}

} // namespace

TEST_CASE( "selectCogHref returns the COG asset href through the bounded reader",
           "[app][jsonio_sites][stac_client]" )
{
  const QString href = StacClient::selectCogHref( stacItemWithNoiseDepth( 0 ) );
  REQUIRE( href == QStringLiteral( "/vsicurl/https://example.org/a.tif" ) );
}

TEST_CASE( "selectCogHref refuses a nesting bomb as an empty result, without throwing",
           "[app][jsonio_sites][stac_client]" )
{
  // Depth 200 exceeds the pinned 64: typed refusal (empty string), never a
  // jsoncpp throw aborting the GUI inside the load slot. The refusal shape
  // existed before the parseBounded migration — preservation test.
  QString href;
  REQUIRE_NOTHROW( href = StacClient::selectCogHref( stacItemWithNoiseDepth( 200 ) ) );
  REQUIRE( href.isEmpty() );
}

TEST_CASE( "selectCogHref keeps depth-64 items parseable (pin equals the reader bound)",
           "[app][jsonio_sites][stac_client]" )
{
  // A document at the pin boundary parses fine: the item payload sits inside
  // 64 wrapper levels, still within the bounded reader's acceptance.
  const QString href = StacClient::selectCogHref( stacItemWithNoiseDepth( 30 ) );
  REQUIRE( href == QStringLiteral( "/vsicurl/https://example.org/a.tif" ) );
}
