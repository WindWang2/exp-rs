// JSON I/O defense-in-depth (#2862): parse equivalence + depth-bomb typed
// rejection for the app-module stac_client.cpp site (selectCogHref) migrated
// to sicnu::jsonio::parseBounded. The class is the app-layer wrapper with a
// Q_OBJECT; the build recipe mirrors test_stac_client.cpp (compile
// stac_client.cpp directly, no sicnu_app link).
#include <catch2/catch_test_macros.hpp>

#include "stac_client.h"

#include "app/teaching/lab_operator_launch.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QString>

#include <string>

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

// Balanced nested-object text: depth counts the outermost object wrapper, so
// depth == jsoncpp stackLimit is the first failing input.
std::string deepNestedObject( int depth )
{
  std::string text = "1";
  for ( int i = 0; i < depth; ++i )
    text = std::string( "{\"x\":" ) + text + "}";
  return text;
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
  // For this fixture's root/noise shape, loop depth 62 is the deepest
  // parseable STAC item under the pinned 64-level reader and 63 is the first
  // typed refusal. Both inputs are syntactically complete, so the contrast
  // isolates the depth pin rather than malformed-JSON handling.
  const QString href = StacClient::selectCogHref( stacItemWithNoiseDepth( 62 ) );
  REQUIRE( href == QStringLiteral( "/vsicurl/https://example.org/a.tif" ) );
  CHECK( StacClient::selectCogHref( stacItemWithNoiseDepth( 63 ) ).isEmpty() );
}

TEST_CASE( "prepareLabOperatorLaunch rejects a depth-bombed params document with the typed parse issue",
           "[app][jsonio_sites][lab_operator_launch]" )
{
  const std::string bomb = deepNestedObject( 256 );
  const sicnu::app::teaching::LabOperatorLaunchPlan plan =
      sicnu::app::teaching::prepareLabOperatorLaunch( QStringLiteral( "rs:recode" ),
                                                      QString::fromStdString( bomb ) );
  REQUIRE_FALSE( plan.ok );
  REQUIRE_FALSE( plan.issuesZh.empty() );
  // The refusal is the parse issue (user-typed params), never a crash.
  CHECK( plan.issuesZh.front().find( "不是合法 JSON" ) != std::string::npos );
}

TEST_CASE( "prepareLabOperatorLaunch moves past params parsing for a well-formed document",
           "[app][jsonio_sites][lab_operator_launch]" )
{
  // Valid JSON object: the parse succeeds and the flow reaches operator
  // validation — a knowingly-unknown operator id is a registry refusal, not
  // a parse refusal.
  const sicnu::app::teaching::LabOperatorLaunchPlan plan =
      sicnu::app::teaching::prepareLabOperatorLaunch( QStringLiteral( "rs:recode" ),
                                                      QStringLiteral( "{\"x\": 1}" ) );
  REQUIRE_FALSE( plan.ok );
  REQUIRE_FALSE( plan.issuesZh.empty() );
  CHECK( plan.issuesZh.front().find( "不是合法 JSON" ) == std::string::npos );
}

TEST_CASE( "parseLabPrefillParams projects a well-formed prefill document and refuses depth bombs",
           "[app][jsonio_sites][lab_operator_launch]" )
{
  std::string error;
  const Json::Value ok = sicnu::app::teaching::parseLabPrefillParams(
      QStringLiteral( "{\"band\": 2}" ), &error );
  REQUIRE( error.empty() );
  CHECK( ok.isObject() );
  CHECK( ok["band"].asInt() == 2 );

  // Pin boundary for the 256-level reader: 255 nested object levels remain
  // parseable; 256 is the first depth-only refusal. Both documents are
  // syntactically complete, so a malformed-input parse error cannot mask a
  // missing depth pin.
  error.clear();
  const Json::Value boundary = sicnu::app::teaching::parseLabPrefillParams(
      QString::fromStdString( deepNestedObject( 255 ) ), &error );
  CHECK( error.empty() );
  CHECK( boundary.isObject() );

  error.clear();
  const Json::Value bomb = sicnu::app::teaching::parseLabPrefillParams(
      QString::fromStdString( deepNestedObject( 256 ) ), &error );
  CHECK( bomb.isNull() );
  CHECK_FALSE( error.empty() );
}

// #2862 D-017: master had no byte bound at these sites, so a migrated cap must
// not sit below anything a catalog or a user could legally supply. Each case
// sends a document well above the cap an earlier revision of the migration
// carried.
TEST_CASE( "selectCogHref keeps an item above 8 MiB parseable (master had no byte bound)",
           "[app][jsonio_sites][stac_client]" )
{
  QJsonObject item = stacItemWithNoiseDepth( 0 );
  item.insert( QStringLiteral( "padding" ), QString( 8 * 1024 * 1024 + 64 * 1024, QChar( u'x' ) ) );
  const QString href = StacClient::selectCogHref( item );
  CHECK( href == QStringLiteral( "/vsicurl/https://example.org/a.tif" ) );
}

TEST_CASE( "prepareLabOperatorLaunch parses a params document above 256 KiB (master had no byte bound)",
           "[app][jsonio_sites][lab_operator_launch]" )
{
  // The parse succeeds and the flow reaches operator validation — a
  // knowingly-unknown operator id is a registry refusal, not a parse refusal.
  const std::string params = R"({"x": ")" + std::string( 1024 * 1024, 'x' ) + R"("})";
  const sicnu::app::teaching::LabOperatorLaunchPlan plan =
      sicnu::app::teaching::prepareLabOperatorLaunch( QStringLiteral( "rs:recode" ),
                                                      QString::fromStdString( params ) );
  REQUIRE_FALSE( plan.ok );
  REQUIRE_FALSE( plan.issuesZh.empty() );
  CHECK( plan.issuesZh.front().find( "不是合法 JSON" ) == std::string::npos );
}

TEST_CASE( "parseLabPrefillParams parses a prefill document above 256 KiB (master had no byte bound)",
           "[app][jsonio_sites][lab_operator_launch]" )
{
  std::string error;
  const Json::Value ok = sicnu::app::teaching::parseLabPrefillParams(
      QString::fromStdString( R"({"band": 2, "padding": ")" + std::string( 1024 * 1024, 'x' ) + R"("})" ),
      &error );
  CHECK( error.empty() );
  CHECK_FALSE( ok.isNull() );
}
