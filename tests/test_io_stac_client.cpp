/***************************************************************************
  tests/test_io_stac_client.cpp — Cloud-Native Geospatial I/O 7.0 (M3):
  STAC API client proven against a loopback fixture API:
    * search encodes bbox/datetime/collections/ids/limit into GET params
    * the query extension switches to POST with a JSON body
    * pagination follows rel="next" (GET token pages and POST bodies)
    * searchAll is bounded by maxItems and reports truncation truthfully
    * client-side filters: asset roles, media type, cloud cover
    * asset hrefs are credential-safe on every display surface
 ***************************************************************************/

#include "geospatial/stac/stac_client.h"
#include "support/http_stac_server.h"
#include "support/offline_probe.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <json/json.h>

#include <filesystem>
#include <fstream>
#include <sstream>

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <future>
#include <map>
#include <system_error>
#include <string>
#include <thread>
#include <vector>

using namespace sicnu::geo;
using sicnu::geo::testsupport::HttpStacServer;
using sicnu::geo::testsupport::StacRoute;
using Catch::Matchers::ContainsSubstring;

namespace
{

std::string renderItem( const std::string &id, const std::string &datetime,
                        const std::string &cloudCoverJson, const std::string &bbox )
{
  std::string item = "{";
  item += "\"type\": \"Feature\",";
  item += "\"stac_version\": \"1.0.0\",";
  item += "\"id\": \"" + id + "\",";
  item += "\"properties\": {";
  item += "  \"datetime\": \"" + datetime + "\"";
  if ( !cloudCoverJson.empty() )
    item += ", \"eo:cloud_cover\": " + cloudCoverJson;
  item += ", \"platform\": \"sentinel-2\"";
  item += "},";
  item += "\"bbox\": " + bbox + ",";
  item += "\"geometry\": {\"type\": \"Polygon\", \"coordinates\": [[[10,40],[11,40],[11,41],[10,41],[10,40]]]},";
  item += "\"assets\": {";
  item += "  \"image\": {\"href\": \"https://data.example.com/" + id + ".tif\","
          " \"type\": \"image/tiff\", \"roles\": [\"data\"]},";
  item += "  \"thumb\": {\"href\": \"https://data.example.com/" + id + ".jpg\","
          " \"type\": \"image/jpeg\", \"roles\": [\"thumbnail\"]}";
  item += "}";
  item += "}";
  return item;
}

std::string renderPage( const std::vector<std::string> &items, const std::string &nextHref )
{
  std::string page = "{\"type\": \"FeatureCollection\", \"features\": [";
  for ( std::size_t i = 0; i < items.size(); ++i )
  {
    if ( i > 0 )
      page += ",";
    page += items[i];
  }
  page += "], \"links\": [";
  if ( !nextHref.empty() )
    page += "{\"rel\": \"next\", \"href\": \"" + nextHref + "\", \"method\": \"GET\"}";
  page += "]}";
  return page;
}

} // namespace

// ADR 0146: never die by timeout when the loopback transport is missing —
// report `sicnu-skip: <reason>` + exit 77 instead.
SICNU_OFFLINE_GUARD()


TEST_CASE( "StacClient search encodes core filters as GET query params",
           "[io][stac][client]" )
{
  HttpStacServer server;
  REQUIRE( server.port() > 0 );
  const std::string body = renderPage(
    { renderItem( "s1", "2026-08-01T10:00:00Z", "12.5", "[10.0,40.0,11.0,41.0]" ) }, "" );
  testsupport::StacRoute route;
  route.body = body;
  server.setRoute( "/search", route );

  StacClient client( server.url() );
  StacSearchQuery query;
  query.bbox = { 10.0, 40.0, 11.0, 41.0 };
  query.datetime = "2026-08-01T00:00:00Z/2026-08-31T23:59:59Z";
  query.collections = { "sentinel-2-l2a" };
  query.ids = { "a", "b" };
  query.limit = 25;

  const StacPage page = client.search( query );
  REQUIRE( page.items.size() == 1 );
  CHECK( page.items[0].id == "s1" );
  CHECK( page.items[0].hasCloudCover );
  CHECK( page.items[0].cloudCover == 12.5 );
  CHECK( !page.hasMore() );

  // The request line must carry the encoded parameters.
  const auto requests = server.requests();
  REQUIRE( requests.size() == 1 );
  CHECK( requests[0].method == "GET" );
  CHECK( requests[0].path == "/search" );
  CHECK_THAT( requests[0].query, ContainsSubstring( "bbox=10%2C40%2C11%2C41" ) );
  CHECK_THAT( requests[0].query, ContainsSubstring( "datetime=2026-08-01T00" ) );
  CHECK_THAT( requests[0].query, ContainsSubstring( "collections=sentinel-2-l2a" ) );
  CHECK_THAT( requests[0].query, ContainsSubstring( "ids=a%2Cb" ) );
  CHECK_THAT( requests[0].query, ContainsSubstring( "limit=25" ) );
}

TEST_CASE( "httpFetchJson refuses a deeply-nested depth bomb cleanly (#1155)",
           "[io][stac][client][robustness]" )
{
  HttpStacServer server;
  REQUIRE( server.port() > 0 );
  std::string bomb;
  for ( int i = 0; i < 1000; ++i )
    bomb += '[';
  bomb += '1';
  for ( int i = 0; i < 1000; ++i )
    bomb += ']';
  testsupport::StacRoute route;
  route.body = bomb;
  server.setRoute( "/search", route );

  StacClient client( server.url() );
  StacSearchQuery query;
  query.limit = 1;
  // The pre-#1155 default reader overflowed its stack on this body; the
  // hardened reader must surface the ordinary invalid-JSON GeoError.
  bool typedRefusal = false;
  try
  {
    static_cast<void>( client.search( query ) );
  }
  catch ( const GeoError &e )
  {
    typedRefusal = true;
    CHECK( std::string( e.what() ).find( "not valid JSON" ) != std::string::npos );
  }
  REQUIRE( typedRefusal );

  // The fetch layer stays alive: a well-formed page parses.
  testsupport::StacRoute good;
  good.body = renderPage( { renderItem( "s1", "2026-08-01T10:00:00Z", "12.5",
                                        "[10.0,40.0,11.0,41.0]" ) },
                          "" );
  server.setRoute( "/search", good );
  const StacPage page = client.search( query );
  CHECK( page.items.size() == 1 );
}

TEST_CASE( "StacClient uses POST for the query extension and intersects",
           "[io][stac][client]" )
{
  HttpStacServer server;
  const std::string body = renderPage(
    { renderItem( "s2", "2026-08-02T10:00:00Z", "5", "[10.0,40.0,11.0,41.0]" ) }, "" );
  testsupport::StacRoute route;
  route.body = body;
  server.setRoute( "/search", route );

  StacClient client( server.url() );
  StacSearchQuery query;
  query.query = Json::Value( Json::objectValue );
  query.query["eo:cloud_cover"] = Json::Value( Json::objectValue );
  query.query["eo:cloud_cover"]["lt"] = 10.0;

  const StacPage page = client.search( query );
  REQUIRE( page.items.size() == 1 );
  const auto requests = server.requests();
  REQUIRE( requests.size() == 1 );
  CHECK( requests[0].method == "POST" );
  CHECK_THAT( requests[0].body, ContainsSubstring( "\"eo:cloud_cover\"" ) );
  CHECK_THAT( requests[0].body, ContainsSubstring( "\"lt\"" ) );
}

TEST_CASE( "pagination follows rel=next GET links and stays bounded",
           "[io][stac][client][pagination]" )
{
  HttpStacServer server;
  const std::string page1 = renderPage(
    { renderItem( "a", "2026-08-01T10:00:00Z", "1", "[10,40,11,41]" ),
      renderItem( "b", "2026-08-02T10:00:00Z", "2", "[10,40,11,41]" ) },
    server.url() + "/search?page=2" );
  const std::string page2 = renderPage(
    { renderItem( "c", "2026-08-03T10:00:00Z", "3", "[10,40,11,41]" ) },
    server.url() + "/search?page=3" );
  const std::string page3 = renderPage(
    { renderItem( "d", "2026-08-04T10:00:00Z", "4", "[10,40,11,41]" ) }, "" );
  testsupport::StacRoute r1; r1.body = page1;
  testsupport::StacRoute r2; r2.body = page2;
  testsupport::StacRoute r3; r3.body = page3;
  server.setRoute( "/search", r1 );
  server.setRoute( "/search?page=2", r2 );
  server.setRoute( "/search?page=3", r3 );

  StacClient client( server.url() );
  const StacSearchAllResult all = client.searchAll( StacSearchQuery{} );
  CHECK_FALSE( all.truncatedByLimit );
  REQUIRE( all.items.size() == 4 );
  CHECK( all.items[0].id == "a" );
  CHECK( all.items[3].id == "d" );

  // Explicit page walking matches.
  StacPage first = client.search( StacSearchQuery{} );
  REQUIRE( first.items.size() == 2 );
  StacPage second = client.nextPage( first );
  REQUIRE( second.items.size() == 1 );
  CHECK( second.items[0].id == "c" );
  StacPage third = client.nextPage( second );
  REQUIRE( third.items.size() == 1 );
  CHECK_FALSE( third.hasMore() );
  CHECK( client.nextPage( third ).items.empty() );
}

TEST_CASE( "searchAll reports truncation truthfully at maxItems",
           "[io][stac][client][pagination]" )
{
  HttpStacServer server;
  const std::string page1 = renderPage(
    { renderItem( "a", "2026-08-01T10:00:00Z", "1", "[10,40,11,41]" ) },
    server.url() + "/search?page=2" );
  const std::string page2 = renderPage(
    { renderItem( "b", "2026-08-02T10:00:00Z", "1", "[10,40,11,41]" ) },
    server.url() + "/search?page=3" );
  const std::string page3 = renderPage(
    { renderItem( "c", "2026-08-03T10:00:00Z", "1", "[10,40,11,41]" ) }, "" );
  testsupport::StacRoute r1; r1.body = page1;
  testsupport::StacRoute r2; r2.body = page2;
  testsupport::StacRoute r3; r3.body = page3;
  server.setRoute( "/search", r1 );
  server.setRoute( "/search?page=2", r2 );
  server.setRoute( "/search?page=3", r3 );

  StacClientOptions options;
  options.maxItems = 2;
  StacClient client( server.url(), options );
  const StacSearchAllResult all = client.searchAll( StacSearchQuery{} );
  CHECK( all.truncatedByLimit );
  REQUIRE( all.items.size() == 2 );
}

TEST_CASE( "collections surface and collection item pages",
           "[io][stac][client]" )
{
  HttpStacServer server;
  testsupport::StacRoute collectionsRoute;
  collectionsRoute.body =
    "{\"collections\": [{\"id\": \"sentinel-2-l2a\", \"type\": \"Collection\"}], \"links\": []}";
  server.setRoute( "/collections", collectionsRoute );
  testsupport::StacRoute collectionRoute;
  collectionRoute.body = "{\"id\": \"sentinel-2-l2a\", \"type\": \"Collection\"}";
  server.setRoute( "/collections/sentinel-2-l2a", collectionRoute );
  testsupport::StacRoute itemsRoute;
  itemsRoute.body = renderPage(
    { renderItem( "s1", "2026-08-01T10:00:00Z", "12.5", "[10,40,11,41]" ) }, "" );
  server.setRoute( "/collections/sentinel-2-l2a/items", itemsRoute );

  StacClient client( server.url() );
  const Json::Value collections = client.collections();
  CHECK( collections["collections"][0]["id"].asString() == "sentinel-2-l2a" );
  CHECK( client.collection( "sentinel-2-l2a" )["type"].asString() == "Collection" );

  StacSearchQuery query;
  query.datetime = "2026-08-01T00:00:00Z/..";
  query.limit = 10;
  const StacPage items = client.collectionItems( "sentinel-2-l2a", query );
  REQUIRE( items.items.size() == 1 );
  const auto requests = server.requests();
  CHECK( requests.back().path == "/collections/sentinel-2-l2a/items" );
  CHECK_THAT( requests.back().query, ContainsSubstring( "datetime=2026-08-01T00" ) );
  CHECK( requests.back().query.find( "collections=" ) == std::string::npos );
}

TEST_CASE( "client-side filters: roles, media type and cloud cover",
           "[io][stac][client][filters]" )
{
  const std::string itemJson = renderItem( "s1", "2026-08-01T10:00:00Z", "35", "[10,40,11,41]" );
  Json::Value parsed;
  Json::CharReaderBuilder builder;
  std::istringstream stream( itemJson );
  REQUIRE( Json::parseFromStream( builder, stream, &parsed, nullptr ) );
  const StacItem item = StacItem::parse( parsed );

  const std::vector<StacAsset> data = StacClient::assetsWithRole( item, "data" );
  REQUIRE( data.size() == 1 );
  CHECK( data[0].mediaType == "image/tiff" );
  const std::vector<StacAsset> thumbs = StacClient::assetsWithRole( item, "thumbnail" );
  REQUIRE( thumbs.size() == 1 );
  CHECK( StacClient::assetsWithRole( item, "missing" ).empty() );

  CHECK( StacClient::assetsOfMediaType( item, "image/tiff" ).size() == 1 );
  CHECK( StacClient::assetsOfMediaType( item, "jpeg" ).size() == 1 );
  CHECK( StacClient::assetsOfMediaType( item, "image/png" ).empty() );

  CHECK( StacClient::matchesCloudCover( item, 30.0 ) == false );
  CHECK( StacClient::matchesCloudCover( item, 40.0 ) == true );
  // Undeclared cloud cover is absence of evidence, not a match failure.
  StacItem noCloud = item;
  noCloud.hasCloudCover = false;
  CHECK( StacClient::matchesCloudCover( noCloud, 5.0 ) );
}

TEST_CASE( "asset href display is credential-safe",
           "[io][stac][client][redaction]" )
{
  StacAsset signedAsset;
  signedAsset.href = "https://data.example.com/a.tif?X-Amz-Signature=SECRETVALUE&x=1";
  const std::string display = StacClient::displayAssetHref( signedAsset );
  CHECK_THAT( display, !ContainsSubstring( "SECRETVALUE" ) );

  StacAsset userinfo;
  userinfo.href = "https://user:password@data.example.com/a.tif";
  CHECK_THAT( StacClient::displayAssetHref( userinfo ), !ContainsSubstring( "password" ) );
}

TEST_CASE( "temporal series adapter orders items and projects canonical metadata",
           "[io][stac][client][adapter]" )
{
  std::vector<std::string> jsons = {
    renderItem( "later", "2026-08-10T10:00:00Z", "5", "[10,40,11,41]" ),
    renderItem( "earlier", "2026-08-01T10:00:00Z", "5", "[10,40,11,41]" ),
    renderItem( "middle", "2026-08-05T10:00:00Z", "5", "[10,40,11,41]" ),
  };
  std::vector<StacItem> items;
  for ( const std::string &text : jsons )
  {
    Json::Value parsed;
    Json::CharReaderBuilder builder;
    std::istringstream stream( text );
    REQUIRE( Json::parseFromStream( builder, stream, &parsed, nullptr ) );
    items.push_back( StacItem::parse( parsed ) );
  }
  const std::vector<StacSeriesEntry> series = buildTemporalSeries( items );
  REQUIRE( series.size() == 3 );
  CHECK( series[0].item.id == "earlier" );
  CHECK( series[1].item.id == "middle" );
  CHECK( series[2].item.id == "later" );
  // The canonical projection rides along (sensor/platform vocabulary).
  CHECK( series[0].canonical.platform == "sentinel-2" );
  CHECK( series[0].canonical.acquisitionTime == "2026-08-01T10:00:00Z" );
}

TEST_CASE( "temporal series orders mixed-offset datetimes by instant, with UTC normalization",
           "[io][stac][client][adapter][utc8]" )
{
  // The same acquisition window expressed in three different offsets plus a
  // later item. Raw-string comparison would order these by text; instant
  // comparison must interleave them by actual time.
  std::vector<std::string> jsons = {
    renderItem( "zulu", "2026-08-10T12:30:00Z", "5", "[10,40,11,41]" ),
    renderItem( "plus2", "2026-08-10T16:15:00+02:00", "5", "[10,40,11,41]" ),  // 14:15Z
    renderItem( "minus5", "2026-08-10T09:00:00-05:00", "5", "[10,40,11,41]" ), // 14:00Z
    renderItem( "later", "2026-08-10T20:00:00+02:00", "5", "[10,40,11,41]" ),  // 18:00Z
  };
  std::vector<StacItem> items;
  for ( const std::string &text : jsons )
  {
    Json::Value parsed;
    Json::CharReaderBuilder builder;
    std::istringstream stream( text );
    REQUIRE( Json::parseFromStream( builder, stream, &parsed, nullptr ) );
    items.push_back( StacItem::parse( parsed ) );
  }
  const StacSeries series = buildTemporalSeriesDetailed( items );
  REQUIRE( series.entries.size() == 4 );
  // Ordered by instant: 12:30Z < 14:00Z < 14:15Z < 18:00Z.
  CHECK( series.entries[0].item.id == "zulu" );
  CHECK( series.entries[1].item.id == "minus5" );
  CHECK( series.entries[2].item.id == "plus2" );
  CHECK( series.entries[3].item.id == "later" );
  // Every entry's normalized UTC form is exposed and differs from the
  // verbatim source where the origin declared an offset.
  CHECK( series.entries[0].item.datetimeUtc == "2026-08-10T12:30:00Z" );
  CHECK( series.entries[1].item.datetimeUtc == "2026-08-10T14:00:00Z" );
  CHECK( series.entries[2].item.datetimeUtc == "2026-08-10T14:15:00Z" );
  CHECK( series.entries[2].item.datetimeNormalized );
  // No duplicate instants in this set.
  CHECK( series.duplicateEntryIndices.empty() );
}

TEST_CASE( "duplicate acquisitions keep deterministic order and are reported",
           "[io][stac][client][adapter][utc8]" )
{
  // Two items claiming the SAME instant (same acquisition, duplicate
  // publication) plus an unrelated third. Nothing is dropped; the duplicates
  // tie-break by item id; the second occurrence is reported.
  std::vector<std::string> jsons = {
    renderItem( "dup-b", "2026-08-10T12:00:00Z", "5", "[10,40,11,41]" ),
    renderItem( "other", "2026-08-11T09:00:00Z", "5", "[10,40,11,41]" ),
    renderItem( "dup-a", "2026-08-10T14:00:00+02:00", "5", "[10,40,11,41]" ), // 12:00Z — same instant as dup-b
  };
  std::vector<StacItem> items;
  for ( const std::string &text : jsons )
  {
    Json::Value parsed;
    Json::CharReaderBuilder builder;
    std::istringstream stream( text );
    REQUIRE( Json::parseFromStream( builder, stream, &parsed, nullptr ) );
    items.push_back( StacItem::parse( parsed ) );
  }
  const StacSeries series = buildTemporalSeriesDetailed( items );
  REQUIRE( series.entries.size() == 3 );
  CHECK( series.entries[0].item.id == "dup-a" ); // earlier instant; id tie-break within the pair
  CHECK( series.entries[1].item.id == "dup-b" );
  CHECK( series.entries[2].item.id == "other" );
  REQUIRE( series.duplicateEntryIndices.size() == 1 );
  CHECK( series.duplicateEntryIndices[0] == 1 ); // dup-b is the second occurrence
}

TEST_CASE( "item UTC normalization flags assumed-UTC naive datetimes",
           "[io][stac][client][adapter][utc8]" )
{
  Json::Value parsed;
  Json::CharReaderBuilder builder;
  std::istringstream stream( renderItem( "naive", "2026-08-10T12:30:00", "5", "[10,40,11,41]" ) );
  REQUIRE( Json::parseFromStream( builder, stream, &parsed, nullptr ) );
  const StacItem item = StacItem::parse( parsed );
  // STAC's documented reading: offset-less datetimes are UTC — applied and
  // flagged, never silently treated as declared.
  CHECK( item.datetimeUtc == "2026-08-10T12:30:00Z" );
  CHECK( item.datetimeAssumedUtc );
  CHECK( item.datetimeNormalized );
  // toJson() stays the origin's verbatim wire form.
  CHECK( item.toJson()["properties"]["datetime"].asString() == "2026-08-10T12:30:00" );
}

TEST_CASE( "client contract violations are typed before the network",
           "[io][stac][client]" )
{
  CHECK_THROWS_AS( StacClient( "C:/local/root" ), GeoError );
  StacClient client( "http://127.0.0.1:1" ); // offline root: construction is fine
  StacSearchQuery badBbox;
  badBbox.bbox = { 1.0, 2.0, 3.0 };
  CHECK_THROWS_AS( client.search( badBbox ), GeoError );
  Json::Value notGeometry( Json::arrayValue );
  StacSearchQuery badIntersects;
  badIntersects.intersects = notGeometry;
  CHECK_THROWS_AS( client.search( badIntersects ), GeoError );
  CHECK_THROWS_AS( client.collection( "" ), GeoError );
}

TEST_CASE( "POST pagination merges the continuation into the original body",
           "[io][stac][client][pagination][merge]" )
{
  HttpStacServer server;
  const std::string page1 =
    "{\"type\": \"FeatureCollection\", \"features\": [" +
    renderItem( "m1", "2026-08-01T10:00:00Z", "1", "[10,40,11,41]" ) +
    "], \"links\": [{\"rel\": \"next\", \"href\": \"" + server.url() +
    "/search?page=2\", \"method\": \"POST\", \"merge\": true, \"body\": {\"page\": 2}}]}";
  const std::string page2 =
    "{\"type\": \"FeatureCollection\", \"features\": [" +
    renderItem( "m2", "2026-08-02T10:00:00Z", "1", "[10,40,11,41]" ) +
    "], \"links\": []}";
  testsupport::StacRoute r1;
  r1.body = page1;
  testsupport::StacRoute r2;
  r2.body = page2;
  server.setRoute( "/search", r1 );
  server.setRoute( "/search?page=2", r2 );

  StacClient client( server.url() );
  StacSearchQuery query;
  query.bbox = { 10.0, 40.0, 11.0, 41.0 };
  query.datetime = "2026-08-01T00:00:00Z/..";
  const StacSearchAllResult all = client.searchAll( query );
  REQUIRE( all.items.size() == 2 );

  // Page 2's POST body must carry the ORIGINAL filters (merged delta), not
  // the bare continuation — an unfiltered page-2 would silently widen the
  // query.
  const auto requests = server.requests();
  REQUIRE( requests.size() == 2 );
  CHECK( requests[1].method == "POST" );
  CHECK_THAT( requests[1].body, ContainsSubstring( "\"bbox\"" ) );
  CHECK_THAT( requests[1].body, ContainsSubstring( "\"datetime\"" ) );
  CHECK_THAT( requests[1].body, ContainsSubstring( "\"page\":2" ) );
}

TEST_CASE( "searchAll survives empty-page walkers and detects pagination loops",
           "[io][stac][client][pagination][bounds]" )
{
  HttpStacServer server;
  // An origin that answers EMPTY feature lists with a next link forever.
  const std::string empty =
    "{\"type\": \"FeatureCollection\", \"features\": [], \"links\": "
    "[{\"rel\": \"next\", \"href\": \"next-page\", \"method\": \"GET\"}]}";
  testsupport::StacRoute route;
  route.body = empty;
  server.setRoute( "/search", route );
  server.setRoute( "/next-page", route );

  StacClient client( server.url() );
  CHECK_THROWS_AS( client.searchAll( StacSearchQuery{} ), GeoError );
}

TEST_CASE( "series ordering stays total when unparseable datetimes mix with offsets",
           "[io][stac][client][adapter][utc8]" )
{
  // Regression (adversarial review): parseable items must form their own
  // ordering class — ordering parseable-vs-unparseable pairs by raw string
  // while parseable pairs order by instant is intransitive (stable_sort UB).
  std::vector<std::string> jsons = {
    renderItem( "broken", "2026-01-01T00:45:00Q", "5", "[10,40,11,41]" ),      // unparseable
    renderItem( "c-offset", "2026-01-01T01:00:00+02:00", "5", "[10,40,11,41]" ), // 2025-12-31T23:00Z
    renderItem( "a-utc", "2026-01-01T00:30:00Z", "5", "[10,40,11,41]" ),
  };
  std::vector<StacItem> items;
  for ( const std::string &text : jsons )
  {
    Json::Value parsed;
    Json::CharReaderBuilder builder;
    std::istringstream stream( text );
    REQUIRE( Json::parseFromStream( builder, stream, &parsed, nullptr ) );
    items.push_back( StacItem::parse( parsed ) );
  }
  const StacSeries series = buildTemporalSeriesDetailed( items );
  REQUIRE( series.entries.size() == 3 );
  // Parseable class first (by instant), unparseable class last.
  CHECK( series.entries[0].item.id == "c-offset" );
  CHECK( series.entries[1].item.id == "a-utc" );
  CHECK( series.entries[2].item.id == "broken" );
  // Deterministic across runs (same input, same order).
  const StacSeries again = buildTemporalSeriesDetailed( items );
  CHECK( again.entries[0].item.id == series.entries[0].item.id );
  CHECK( again.entries[1].item.id == series.entries[1].item.id );
  CHECK( again.entries[2].item.id == series.entries[2].item.id );
}

TEST_CASE( "range-only items do not claim normalization from the derived instant",
           "[io][stac][client][adapter][utc8]" )
{
  Json::Value parsed;
  Json::CharReaderBuilder builder;
  std::string item = "{";
  item += "\"type\": \"Feature\",";
  item += "\"stac_version\": \"1.0.0\",";
  item += "\"id\": \"range-only\",";
  item += "\"properties\": {";
  item += "  \"start_datetime\": \"2026-01-01T00:00:00Z\",";
  item += "  \"end_datetime\": \"2026-01-02T00:00:00Z\"";
  item += "},";
  item += "\"bbox\": [10,40,11,41],";
  item += "\"geometry\": {\"type\": \"Polygon\", \"coordinates\": [[[10,40],[11,40],[11,41],[10,41],[10,40]]]},";
  item += "\"assets\": {\"image\": {\"href\": \"https://data.example.com/r.tif\", \"roles\": [\"data\"]}}";
  item += "}";
  std::istringstream stream( item );
  REQUIRE( Json::parseFromStream( builder, stream, &parsed, nullptr ) );
  const StacItem parsedItem = StacItem::parse( parsed );
  // The effective instant is derived from the start; the origin's declared
  // fields were NOT rewritten, so datetimeNormalized stays false.
  CHECK( parsedItem.datetimeUtc == "2026-01-01T00:00:00Z" );
  CHECK_FALSE( parsedItem.datetimeNormalized );
}

// ---------------------------------------------------------------------------
// 9.0 M4 — relative asset hrefs resolve against item provenance (rel="self"
// preferred, else the delivering page URL); local items (parseFromFile)
// resolve lexically with directory containment; unprovenanced items fail
// typed instead of guessing.
// ---------------------------------------------------------------------------

TEST_CASE( "relative asset hrefs resolve against item provenance",
           "[io][stac][client][fabric9][href]" )
{
  HttpStacServer server;
  const std::string itemWithRelativeAssets = "{"
    "\"type\": \"Feature\","
    "\"stac_version\": \"1.0.0\","
    "\"id\": \"relative-one\","
    "\"properties\": { \"datetime\": \"2026-01-05T10:00:00Z\" },"
    "\"bbox\": [10, 40, 11, 41],"
    "\"links\": [ {\"rel\": \"self\", \"href\": \"/collections/scenes/items/relative-one\"} ],"
    "\"assets\": {"
    "  \"image\": {\"href\": \"./images/relative-one.tif\", \"type\": \"image/tiff\", \"roles\": [\"data\"]},"
    "  \"up\": {\"href\": \"../shared/overview.jpg\"}"
    "}"
  "}";
  StacRoute route;
  route.body = "{\"type\": \"FeatureCollection\", \"features\": [" + itemWithRelativeAssets + "]}";
  server.setRoute( "/search", route );
  StacClient client( server.url() );

  StacSearchQuery query;
  const StacPage page = client.search( query );
  REQUIRE( page.items.size() == 1 );
  const StacItem &item = page.items[0];
  CHECK( item.sourceHref == server.url() + "/collections/scenes/items/relative-one" );

  const StacAsset &image = item.assets.at( "image" );
  CHECK( client.resolveAssetHref( item, image ) == server.url() + "/collections/scenes/items/images/relative-one.tif" );
  const StacAsset &up = item.assets.at( "up" );
  CHECK( client.resolveAssetHref( item, up ) == server.url() + "/collections/scenes/shared/overview.jpg" );

  // Absolute hrefs pass through verbatim.
  StacAsset absolute;
  absolute.href = "https://data.example.com/x.tif";
  CHECK( client.resolveAssetHref( item, absolute ) == "https://data.example.com/x.tif" );
}

TEST_CASE( "local items resolve relative hrefs lexically with containment",
           "[io][stac][client][fabric9][href][local]" )
{
  const std::string dir = ( std::filesystem::temp_directory_path()
                            / "sicnu_io_stac9_local" ).string();
  std::error_code ec;
  std::filesystem::remove_all( dir, ec );
  std::filesystem::create_directories( dir + "/items" );
  const std::string itemPath = dir + "/items/one.json";
  {
    std::ofstream out( itemPath, std::ios::binary );
    out << "{"
        << "\"type\": \"Feature\","
        << "\"stac_version\": \"1.0.0\","
        << "\"id\": \"local-one\","
        << "\"properties\": { \"datetime\": \"2026-01-05T10:00:00Z\" },"
        << "\"assets\": {"
        << "  \"image\": {\"href\": \"./scene.tif\", \"roles\": [\"data\"]}"
        << "}}";
  }
  StacItem item = StacItem::parseFromFile( itemPath );
  CHECK( !item.sourceHref.empty() );

  StacClient client( "https://stac.example.com" ); // root unused for local resolution
  StacAsset image = item.assets.at( "image" );
  const std::string resolved = client.resolveAssetHref( item, image );
  // Canonicalized on both sides: the resolver answers the long form while
  // temp_directory_path() on this host returns the 8.3 short profile form.
  std::error_code canonEc;
  const std::string expected = std::filesystem::weakly_canonical(
    std::filesystem::path( dir ) / "items" / "scene.tif", canonEc ).string();
  CHECK( resolved == expected );

  // A relative href escaping the item directory is refused — never a guess.
  StacAsset escape;
  escape.href = "../../outside.tif";
  CHECK_THROWS_AS( client.resolveAssetHref( item, escape ), sicnu::geo::GeoError );

  // An item delivered without provenance cannot resolve relative hrefs.
  StacItem unprovenanced = StacItem::parseText( "{"
    "\"type\": \"Feature\", \"stac_version\": \"1.0.0\", \"id\": \"x\","
    "\"properties\": { \"datetime\": \"2026-01-05T10:00:00Z\" },"
    "\"assets\": {\"a\": {\"href\": \"./x.tif\"}}}" );
  CHECK( unprovenanced.sourceHref.empty() );
  StacAsset rel = unprovenanced.assets.at( "a" );
  CHECK_THROWS_AS( client.resolveAssetHref( unprovenanced, rel ), sicnu::geo::GeoError );
}

// ---------------------------------------------------------------------------
// 9.0 M4 — bounded client-side response cache: opt-in, request-count proven
// via the fixture's request log, entry-capped.
// ---------------------------------------------------------------------------

TEST_CASE( "the query cache serves repeat searches without origin requests",
           "[io][stac][client][fabric9][cache]" )
{
  HttpStacServer server;
  StacRoute route;
  route.body = "{\"type\": \"FeatureCollection\", \"features\": ["
             + renderItem( "cached-one", "2026-02-01T00:00:00Z", "5", "[10,40,11,41]" ) + "]}";
  server.setRoute( "/search", route );

  StacClientOptions options;
  options.cacheEnabled = true;
  options.cacheMaxEntries = 4;
  StacClient client( server.url(), options );

  StacSearchQuery query;
  query.collections = { "scenes" };

  const StacPage first = client.search( query );
  REQUIRE( first.items.size() == 1 );
  CHECK( first.items[0].id == "cached-one" );
  const std::size_t requestsAfterFirst = server.requests().size();
  CHECK( requestsAfterFirst == 1 );

  const StacPage second = client.search( query );
  REQUIRE( second.items.size() == 1 );
  CHECK( second.items[0].id == "cached-one" );
  CHECK( server.requests().size() == requestsAfterFirst ); // no second origin hit

  Json::Value stats = client.cacheStats();
  CHECK( stats["hits"].asUInt64() == 1 );
  CHECK( stats["misses"].asUInt64() == 1 );
  CHECK( stats["entries"].asUInt64() == 1 );

  // A different query is a real miss (different canonical key).
  StacSearchQuery other;
  other.collections = { "other" };
  client.search( other );
  stats = client.cacheStats();
  CHECK( stats["misses"].asUInt64() == 2 );
}

TEST_CASE( "the query cache evicts under the entry cap and stays correct",
           "[io][stac][client][fabric9][cache]" )
{
  HttpStacServer server;
  StacClientOptions options;
  options.cacheEnabled = true;
  options.cacheMaxEntries = 1; // every new query evicts the previous one
  StacClient client( server.url(), options );

  for ( const std::string &collection : { "a", "b", "a" } )
  {
    StacRoute route;
    route.body = "{\"type\": \"FeatureCollection\", \"features\": []}";
    server.setRoute( "/search?collections=" + collection, route );
    StacSearchQuery query;
    query.collections = { collection };
    const StacPage page = client.search( query );
    CHECK( page.items.empty() );
  }
  const Json::Value stats = client.cacheStats();
  CHECK( stats["entries"].asUInt64() <= 1 );
  CHECK( stats["evictions"].asUInt64() >= 1 );
  // The final "a" search re-fetched honestly (its entry had been evicted).
  CHECK( server.requests().size() == 3 );
}

// ---------------------------------------------------------------------------
// 12.0 — bounded-concurrent item fetch: worker count is a real bound
// (server-side peak gauge), results keep input order, and one failure is
// one slot's record — never an aborted batch.
// ---------------------------------------------------------------------------

TEST_CASE( "fetchItemsConcurrent keeps the bound, the order and the isolation",
           "[io][stac][concurrency][utc12]" )
{
  HttpStacServer server;
  server.setConcurrency( 8 );
  for ( int i = 0; i < 6; ++i )
  {
    const std::string path = "/collections/scenes/items/scene-" + std::to_string( i );
    StacRoute route;
    route.delayMs = 150;   // hold the handler long enough that overlap is certain
    route.body = renderItem( "scene-" + std::to_string( i ), "2026-01-0" + std::to_string( i + 1 ) +
                                                       "T00:00:00Z", "5", "[0,0,1,1]" );
    server.setRoute( path, route );
  }
  StacRoute broken;
  broken.status = 404;
  broken.delayMs = 150;
  broken.body = "{\"error\": \"no such item\"}";
  server.setRoute( "/collections/scenes/items/broken", broken );

  StacClientOptions options;
  options.cacheEnabled = false;
  StacClient client( server.url(), options );

  // A mixed batch: six good items plus a broken one at index 2 (and a
  // second broken one at the end — failures stay isolated at BOTH ends).
  const std::string base = server.url() + "/collections/scenes/items/";
  std::vector<std::string> hrefs;
  for ( int i = 0; i < 6; ++i )
    hrefs.push_back( base + "scene-" + std::to_string( i ) );
  hrefs.insert( hrefs.begin() + 2, base + "broken" );
  hrefs.push_back( base + "broken" );

  const std::vector<StacClient::ItemFetchResult> results = client.fetchItemsConcurrent( hrefs, 4 );
  REQUIRE( results.size() == hrefs.size() );
  for ( std::size_t i = 0; i < results.size(); ++i )
    REQUIRE( results[i].index == i );             // input order preserved
  for ( std::size_t i = 0; i < results.size(); ++i )
  {
    const bool brokenSlot = ( i == 2 || i == results.size() - 1 );
    if ( brokenSlot )
    {
      CHECK( !results[i].ok );
      CHECK( !results[i].errorText.empty() );
    }
    else
    {
      CHECK( results[i].ok );
      CHECK( results[i].item.id ==
             "scene-" + std::to_string( i < 2 ? i : i - 1 ) ); // the right item per slot
    }
  }

  // The worker count is a REAL bound: with 4 workers against a server that
  // is always answering, the observed server-side peak was ≥2 (concurrency
  // actually happened — with 6+ queued connections a serial server would
  // peak at 1).
  CHECK( server.maxInFlightObserved() >= 2 );
  // The same gauge is also the upper-bound oracle: an implementation that
  // starts every request at once would pass all ordering/isolation checks
  // above but must fail here because eight delayed requests exceed workerCount=4.
  CHECK( server.maxInFlightObserved() <= 4 );
}

TEST_CASE( "fetchItemsConcurrent defaults to the serial contract",
           "[io][stac][concurrency][utc12]" )
{
  HttpStacServer server;   // serial mode: the gauge peaks at 1 by design
  for ( int i = 0; i < 3; ++i )
  {
    const std::string path = "/collections/scenes/items/scene-" + std::to_string( i );
    StacRoute route;
    route.body = renderItem( "scene-" + std::to_string( i ), "2026-01-0" + std::to_string( i + 1 ) +
                                                       "T00:00:00Z", "5", "[0,0,1,1]" );
    server.setRoute( path, route );
  }
  StacClientOptions options;
  StacClient client( server.url(), options );   // maxConcurrency default 1

  const std::string base = server.url() + "/collections/scenes/items/";
  const std::vector<std::string> hrefs = { base + "scene-0", base + "scene-1", base + "scene-2" };
  const std::vector<StacClient::ItemFetchResult> results = client.fetchItemsConcurrent( hrefs );
  REQUIRE( results.size() == 3 );
  CHECK( results[0].ok );
  CHECK( results[1].ok );
  CHECK( results[2].ok );
  CHECK( results[0].item.id == "scene-0" );
  CHECK( results[2].item.id == "scene-2" );
  // Serial default: the server never saw two connections at once.
  CHECK( server.maxInFlightObserved() <= 1 );
}

TEST_CASE( "a hostile rel link (object-typed) never aborts the search walk",
           "[io][stac][hostile][utc12]" )
{
  // `link["rel"].asString()` on an object throws Json::LogicError — a plain
  // std::exception, not a GeoError — and the searchAll walk has no net. One
  // poisoned item in an origin's answer used to kill the whole search;
  // foreign-typed fields must be inert instead (same doctrine as
  // extractNextLink's isString guards).
  HttpStacServer server;
  REQUIRE( server.port() > 0 );
  std::string item = renderItem( "poisoned", "2026-08-01T10:00:00Z", "12.5", "[10.0,40.0,11.0,41.0]" );
  item.insert( item.size() - 1,
               ", \"links\": [{\"rel\": {}, \"href\": \"https://evil.example.com/x\"}]" );
  const std::string body = renderPage( { item }, "" );
  testsupport::StacRoute route;
  route.body = body;
  server.setRoute( "/search", route );

  StacClient client( server.url() );
  StacSearchQuery query;
  query.bbox = { 10.0, 40.0, 11.0, 41.0 };

  const StacPage page = client.search( query );   // used to throw Json::LogicError
  REQUIRE( page.items.size() == 1 );
  CHECK( page.items[0].id == "poisoned" );
  // No usable rel=self link: provenance falls back to the delivering URL
  // (the full request URL, query included).
  using Catch::Matchers::ContainsSubstring;
  CHECK_THAT( page.items[0].sourceHref, ContainsSubstring( server.url() + "/search" ) );
}

TEST_CASE( "a hostile merge link (string-typed) never aborts the pagination walk",
           "[io][stac][hostile][utc12]" )
{
  // `link["merge"].asBool()` throws Json::LogicError for non-bool JSON. A
  // foreign-typed merge must degrade to false (the documented absent/false
  // semantic), not kill the walk mid-pagination.
  HttpStacServer server;
  REQUIRE( server.port() > 0 );
  const std::string page1 = renderPage(
    { renderItem( "p1", "2026-08-01T10:00:00Z", "12.5", "[10.0,40.0,11.0,41.0]" ) },
    server.url() + "/search?page=2" );
  {
    testsupport::StacRoute route;
    route.body = page1;
    server.setRoute( "/search", route );
  }
  // Page 2 carries the poisoned next link — a STRING merge on an otherwise
  // followable (absolute) href.
  std::string page2 = renderPage(
    { renderItem( "p2", "2026-08-02T10:00:00Z", "13.5", "[10.0,40.0,11.0,41.0]" ) },
    server.url() + "/search?page=3" );
  const std::string methodTail = "\"method\": \"GET\"}";
  const std::string poisonedTail = "\"method\": \"GET\", \"merge\": \"yes\"}";
  const auto tail = page2.find( methodTail );
  REQUIRE( tail != std::string::npos );
  page2.replace( tail, methodTail.size(), poisonedTail );
  {
    testsupport::StacRoute route;
    route.body = page2;
    server.setRoute( "/search?page=2", route );
  }
  {
    testsupport::StacRoute route;
    route.body = renderPage(
      { renderItem( "p3", "2026-08-03T10:00:00Z", "14.5", "[10.0,40.0,11.0,41.0]" ) }, "" );
    server.setRoute( "/search?page=3", route );
  }

  StacClient client( server.url() );
  StacSearchQuery query;
  query.bbox = { 10.0, 40.0, 11.0, 41.0 };

  const StacSearchAllResult result = client.searchAll( query );   // used to throw
  REQUIRE( result.items.size() == 3 );
  CHECK( result.items[0].id == "p1" );
  CHECK( result.items[1].id == "p2" );
  CHECK( result.items[2].id == "p3" );
  CHECK( !result.truncatedByLimit );
}

// --- #1456: redirect egress closure ---------------------------------------
//
// CPLHTTPFetch follows redirects unconditionally (pinned GDAL hardcodes
// CURLOPT_FOLLOWLOCATION=1) and never surfaces the hops, so a first-hop
// egress check cannot see where a 302 lands. These cases pin the
// redirect-controlling transport: per-hop policy, scheme admission, hop
// budget, Location resolution, method semantics and the byte budget.

#include "geospatial/remote/http_fetch.h"

namespace
{

/// RAII env override for SICNU_STAC_ALLOW_PRIVATE (the loopback fixture
/// needs it; production code reads the variable per call, no caching).
class ScopedEnvFlag
{
  public:
    ScopedEnvFlag( const char *name, const char *value )
      : mName( name ), mHadValue( std::getenv( name ) != nullptr )
    {
      if ( mHadValue )
        mOldValue = std::getenv( name );
#ifdef _WIN32
      _putenv_s( name, value );
#else
      setenv( name, value, 1 );
#endif
    }
    ~ScopedEnvFlag()
    {
#ifdef _WIN32
      _putenv_s( mName.c_str(), mHadValue ? mOldValue.c_str() : "" );
#else
      if ( mHadValue )
        setenv( mName.c_str(), mOldValue.c_str(), 1 );
      else
        unsetenv( mName.c_str() );
#endif
    }
    ScopedEnvFlag( const ScopedEnvFlag & ) = delete;
    ScopedEnvFlag &operator=( const ScopedEnvFlag & ) = delete;

  private:
    std::string mName;
    bool mHadValue;
    std::string mOldValue;
};

/// Route answering @p status with a Location header pointing at @p target.
testsupport::StacRoute redirectRoute( int status, const std::string &target )
{
  testsupport::StacRoute route;
  route.status = status;
  route.contentType.clear();
  route.headers["Location"] = target;
  return route;
}

bool sawRequestTo( const std::vector<testsupport::StacRequestRecord> &requests,
                   const std::string &path )
{
  for ( const auto &record : requests )
  {
    if ( record.path == path )
      return true;
  }
  return false;
}

} // namespace

TEST_CASE( "guarded fetch refuses a redirect hop the policy rejects (#1456)",
           "[io][stac][client][egress]" )
{
  HttpStacServer server;
  REQUIRE( server.port() > 0 );
  server.setRoute( "/first", redirectRoute( 302, server.url() + "/private" ) );
  testsupport::StacRoute privateTarget;
  privateTarget.body = "{\"ok\": true}";
  server.setRoute( "/private", privateTarget );

  HttpFetchOptions options;
  options.redirectGuard = []( const std::string &hopUrl ) {
    return hopUrl.find( "/private" ) != std::string::npos
             ? "private network targets are blocked"
             : std::string();
  };

  bool refused = false;
  try
  {
    static_cast<void>( httpFetchJson( server.url() + "/first", options ) );
  }
  catch ( const GeoError &e )
  {
    refused = true;
    CHECK( e.code() == ErrorCode::PermissionDenied );
    CHECK_THAT( e.what(), ContainsSubstring( "redirect hop 1" ) );
    CHECK_THAT( e.what(), ContainsSubstring( "private network targets are blocked" ) );
  }
  REQUIRE( refused );

  // The refused hop was never dispatched — the guard fired BEFORE the
  // request, not after observing it.
  const auto requests = server.requests();
  REQUIRE( requests.size() == 1 );
  CHECK( requests[0].path == "/first" );
  CHECK( !sawRequestTo( requests, "/private" ) );
}

TEST_CASE( "guarded fetch follows an allowed redirect and parses the target (#1456)",
           "[io][stac][client][egress]" )
{
  HttpStacServer server;
  REQUIRE( server.port() > 0 );
  server.setRoute( "/first", redirectRoute( 302, server.url() + "/public" ) );
  testsupport::StacRoute publicTarget;
  publicTarget.body = "{\"ok\": true}";
  server.setRoute( "/public", publicTarget );

  HttpFetchOptions options;
  options.redirectGuard = []( const std::string & ) { return std::string(); };
  const Json::Value parsed = httpFetchJson( server.url() + "/first", options );
  CHECK( parsed["ok"].asBool() );

  const auto requests = server.requests();
  REQUIRE( requests.size() == 2 );
  CHECK( requests[0].path == "/first" );
  CHECK( requests[1].path == "/public" );

  // A guard does not change plain answers: no redirect, one request.
  testsupport::StacRoute plain;
  plain.body = "{\"plain\": true}";
  server.setRoute( "/plain", plain );
  const Json::Value direct = httpFetchJson( server.url() + "/plain", options );
  CHECK( direct["plain"].asBool() );

  // Mechanism baseline: the UNGUARDED CPL transport follows the same 302
  // internally (FOLLOWLOCATION is hardcoded in the pinned GDAL) — exactly
  // the #1456 bypass shape, where policy saw the first hop only. The
  // guarded transport above is what closes it; this check documents the
  // un-guarded behavior so a future transport swap cannot silently change
  // it either.
  HttpFetchOptions unguarded;
  const Json::Value followed = httpFetchJson( server.url() + "/first", unguarded );
  CHECK( followed["ok"].asBool() );
  CHECK( sawRequestTo( server.requests(), "/public" ) );
}

TEST_CASE( "guarded fetch resolves relative and absolute-path Location targets (#1456)",
           "[io][stac][client][egress]" )
{
  HttpStacServer server;
  REQUIRE( server.port() > 0 );
  server.setRoute( "/dir/rel", redirectRoute( 302, "next.json" ) );
  server.setRoute( "/dir/parent", redirectRoute( 302, "../root.json" ) );
  server.setRoute( "/anywhere", redirectRoute( 302, "/abs.json" ) );
  testsupport::StacRoute target;
  target.body = "{\"ok\": true}";
  server.setRoute( "/dir/next.json", target );
  server.setRoute( "/root.json", target );
  server.setRoute( "/abs.json", target );

  HttpFetchOptions options;
  options.redirectGuard = []( const std::string & ) { return std::string(); };
  CHECK( httpFetchJson( server.url() + "/dir/rel", options )["ok"].asBool() );
  CHECK( httpFetchJson( server.url() + "/dir/parent", options )["ok"].asBool() );
  CHECK( httpFetchJson( server.url() + "/anywhere", options )["ok"].asBool() );

  const auto requests = server.requests();
  REQUIRE( requests.size() == 6 );
  CHECK( requests[1].path == "/dir/next.json" );  // same-directory relative
  CHECK( requests[3].path == "/root.json" );      // .. escapes the directory
  CHECK( requests[5].path == "/abs.json" );       // absolute-path
}

TEST_CASE( "guarded fetch enforces the redirect hop budget (#1456)",
           "[io][stac][client][egress]" )
{
  HttpStacServer server;
  REQUIRE( server.port() > 0 );
  for ( int hop = 0; hop <= kMaxRedirectHops + 1; ++hop )
    server.setRoute( "/r" + std::to_string( hop ),
                     redirectRoute( 302, "/r" + std::to_string( hop + 1 ) ) );
  testsupport::StacRoute end;
  end.body = "{\"ok\": true}";
  server.setRoute( "/end", end );

  HttpFetchOptions options;
  options.redirectGuard = []( const std::string & ) { return std::string(); };
  bool refused = false;
  try
  {
    static_cast<void>( httpFetchJson( server.url() + "/r0", options ) );
  }
  catch ( const GeoError &e )
  {
    refused = true;
    CHECK( e.code() == ErrorCode::NetworkError );
    CHECK_THAT( e.what(), ContainsSubstring( "redirect budget" ) );
  }
  REQUIRE( refused );
  // One origin + kMaxRedirectHops followed hops — never more.
  CHECK( static_cast<int>( server.requests().size() ) == kMaxRedirectHops + 1 );
}

TEST_CASE( "guarded fetch applies curl method semantics across redirects (#1456)",
           "[io][stac][client][egress]" )
{
  HttpStacServer server;
  REQUIRE( server.port() > 0 );
  server.setRoute( "/submit302", redirectRoute( 302, server.url() + "/result" ) );
  server.setRoute( "/submit307", redirectRoute( 307, server.url() + "/result" ) );
  testsupport::StacRoute result;
  result.body = "{\"ok\": true}";
  server.setRoute( "/result", result );

  HttpFetchOptions options;
  options.redirectGuard = []( const std::string & ) { return std::string(); };
  options.headers.push_back( "Content-Type: application/json" );
  options.postBody = "{\"query\": true}";

  // 302 after POST degrades to GET (the historical curl behavior the
  // auto-following CPL transport had).
  CHECK( httpFetchJson( server.url() + "/submit302", options )["ok"].asBool() );
  // 307 replays the POST, body included.
  CHECK( httpFetchJson( server.url() + "/submit307", options )["ok"].asBool() );

  const auto requests = server.requests();
  REQUIRE( requests.size() == 4 );
  CHECK( requests[0].method == "POST" );
  CHECK( requests[1].method == "GET" );
  CHECK( requests[1].body.empty() );
  CHECK( requests[2].method == "POST" );
  CHECK( requests[3].method == "POST" );
  CHECK_THAT( requests[3].body, ContainsSubstring( "\"query\"" ) );
}

TEST_CASE( "guarded fetch keeps the byte budget across the hop (#1456)",
           "[io][stac][client][egress]" )
{
  HttpStacServer server;
  REQUIRE( server.port() > 0 );
  server.setRoute( "/big", redirectRoute( 302, server.url() + "/payload" ) );
  testsupport::StacRoute payload;
  payload.contentType = "application/json";
  payload.body = std::string( 64 * 1024, 'a' );
  server.setRoute( "/payload", payload );

  HttpFetchOptions options;
  options.redirectGuard = []( const std::string & ) { return std::string(); };
  options.maxResponseBytes = 1024;
  const HttpFetchResult fetch = httpFetchStatus( server.url() + "/big", options );
  CHECK( fetch.reachedServer );
  CHECK( fetch.sizeGuardHit );
  CHECK( fetch.truncated );
  CHECK( fetch.body.size() == 1024 );
}

TEST_CASE( "StacClient carries the egress policy onto redirect hops (#1456)",
           "[io][stac][client][egress]" )
{
  // Loopback root needs the documented private-host override; the scheme
  // admission of egressPolicyError does NOT depend on it, so the redirect
  // hop below is still refused with blockPrivateNetworks armed.
  ScopedEnvFlag allowPrivate( "SICNU_STAC_ALLOW_PRIVATE", "1" );
  HttpStacServer server;
  REQUIRE( server.port() > 0 );
  server.setRoute( "/collections", redirectRoute( 302, "ftp://internal/host/catalog.json" ) );

  StacClientOptions options;
  options.blockPrivateNetworks = true;
  StacClient client( server.url(), options );

  bool refused = false;
  try
  {
    static_cast<void>( client.collections() );
  }
  catch ( const GeoError &e )
  {
    refused = true;
    CHECK( e.code() == ErrorCode::PermissionDenied );
    CHECK_THAT( e.what(), ContainsSubstring( "scheme must be http or https" ) );
    CHECK_THAT( e.what(), ContainsSubstring( "redirect hop 1" ) );
  }
  REQUIRE( refused );
  // The smuggled target was never fetched.
  CHECK( server.requests().size() == 1 );
}

TEST_CASE( "the egress policy judges IPv4-mapped IPv6 literals by their embedded v4 (#1456)",
           "[io][stac][egress]" )
{
  // ::ffff:a.b.c.d must face the SAME private-range verdict as its dotted
  // spelling — before #1456 the v6 form slipped past the v4 policy.
  CHECK_FALSE( StacClient::egressPolicyError( "https://[::ffff:10.0.0.5]/stac" ).empty() );
  CHECK_FALSE( StacClient::egressPolicyError( "https://[::ffff:172.31.255.1]/stac" ).empty() );
  CHECK_FALSE( StacClient::egressPolicyError( "https://[::ffff:192.168.1.7]/stac" ).empty() );
  CHECK_FALSE( StacClient::egressPolicyError( "https://[::ffff:127.0.0.1]/stac" ).empty() );
  CHECK_FALSE( StacClient::egressPolicyError( "https://[::ffff:169.254.169.254]/latest/meta-data" ).empty() );
  CHECK_FALSE( StacClient::egressPolicyError( "https://[::ffff:100.64.0.1]/stac" ).empty() );
  CHECK_FALSE( StacClient::egressPolicyError( "https://[::ffff:0.0.0.1]/stac" ).empty() );

  // Dotted spellings keep their historical verdict (shared v4 policy).
  CHECK_FALSE( StacClient::egressPolicyError( "https://10.0.0.5/stac" ).empty() );

  // The v6 spellings of PUBLIC hosts stay allowed, and the native v6
  // verdicts are unchanged.
  CHECK( StacClient::egressPolicyError( "https://[::ffff:8.8.8.8]/stac" ).empty() );
  CHECK( StacClient::egressPolicyError( "https://[2001:db8::1]/stac" ).empty() );
  CHECK_FALSE( StacClient::egressPolicyError( "https://[::1]/stac" ).empty() );
  CHECK_FALSE( StacClient::egressPolicyError( "https://[fe80::1]/stac" ).empty() );
  CHECK_FALSE( StacClient::egressPolicyError( "https://[fd12::1]/stac" ).empty() );
}

TEST_CASE( "pagination follows RFC 3986 §5.2.2 query-only relative next link",
           "[io][stac][client][pagination]" )
{
  HttpStacServer server;
  REQUIRE( server.port() > 0 );
  const std::string page1 = renderPage(
    { renderItem( "item1", "2026-08-01T10:00:00Z", "1", "[10,40,11,41]" ) },
    "?cursor=page2&limit=1" );
  const std::string page2 = renderPage(
    { renderItem( "item2", "2026-08-02T10:00:00Z", "2", "[10,40,11,41]" ) }, "" );
  testsupport::StacRoute r1; r1.body = page1;
  testsupport::StacRoute r2; r2.body = page2;
  server.setRoute( "/search", r1 );
  server.setRoute( "/search?cursor=page2&limit=1", r2 );

  StacClient client( server.url() );
  const StacSearchAllResult all = client.searchAll( StacSearchQuery{} );
  REQUIRE( all.items.size() == 2 );
  CHECK( all.items[0].id == "item1" );
  CHECK( all.items[1].id == "item2" );

  const auto requests = server.requests();
  REQUIRE( requests.size() == 2 );
  CHECK( requests[0].path == "/search" );
  CHECK( requests[1].path == "/search" );
  CHECK( requests[1].query == "cursor=page2&limit=1" );
}

TEST_CASE( "link relation matches case-insensitively with whitespace trimmed and normalizes method",
           "[io][stac][client][pagination]" )
{
  HttpStacServer server;
  REQUIRE( server.port() > 0 );
  const std::string page1 =
    "{\"type\": \"FeatureCollection\", \"features\": [" +
    renderItem( "w1", "2026-08-01T10:00:00Z", "1", "[10,40,11,41]" ) +
    "], \"links\": [{\"rel\": \"  NEXT  \", \"href\": \"" + server.url() +
    "/search?page=2\", \"method\": \"get\"}]}";
  const std::string page2 =
    "{\"type\": \"FeatureCollection\", \"features\": [" +
    renderItem( "w2", "2026-08-02T10:00:00Z", "1", "[10,40,11,41]" ) +
    "], \"links\": []}";
  testsupport::StacRoute r1; r1.body = page1;
  testsupport::StacRoute r2; r2.body = page2;
  server.setRoute( "/search", r1 );
  server.setRoute( "/search?page=2", r2 );

  StacClient client( server.url() );
  StacPage first = client.search( StacSearchQuery{} );
  REQUIRE( first.items.size() == 1 );
  CHECK( first.hasMore() );
  CHECK( first.nextMethod == "GET" );

  StacPage second = client.nextPage( first );
  REQUIRE( second.items.size() == 1 );
  CHECK( second.items[0].id == "w2" );
  CHECK_FALSE( second.hasMore() );
}

TEST_CASE( "POST next link without body falls back to selfBody",
           "[io][stac][client][pagination]" )
{
  HttpStacServer server;
  REQUIRE( server.port() > 0 );
  const std::string page1 =
    "{\"type\": \"FeatureCollection\", \"features\": [" +
    renderItem( "p1", "2026-08-01T10:00:00Z", "1", "[10,40,11,41]" ) +
    "], \"links\": [{\"rel\": \"Next\", \"href\": \"" + server.url() +
    "/search2\", \"method\": \"post\"}]}";
  const std::string page2 =
    "{\"type\": \"FeatureCollection\", \"features\": [" +
    renderItem( "p2", "2026-08-02T10:00:00Z", "1", "[10,40,11,41]" ) +
    "], \"links\": []}";
  testsupport::StacRoute r1; r1.body = page1;
  testsupport::StacRoute r2; r2.body = page2;
  server.setRoute( "/search", r1 );
  server.setRoute( "/search2", r2 );

  StacClient client( server.url() );
  StacSearchQuery query;
  query.bbox = { 10.0, 40.0, 11.0, 41.0 };
  query.datetime = "2026-08-01T00:00:00Z/..";
  StacPage first = client.search( query );
  CHECK( first.nextMethod == "POST" );
  StacPage second = client.nextPage( first );
  REQUIRE( second.items.size() == 1 );
  CHECK( second.items[0].id == "p2" );

  const auto requests = server.requests();
  REQUIRE( requests.size() == 2 );
  CHECK( requests[1].method == "POST" );
  CHECK( requests[1].path == "/search2" );
  CHECK_THAT( requests[1].body, ContainsSubstring( "\"bbox\"" ) );
}

TEST_CASE( "POST pagination detects identical loop key incorporating body",
           "[io][stac][client][pagination][bounds]" )
{
  HttpStacServer server;
  REQUIRE( server.port() > 0 );
  const std::string loopPage =
    "{\"type\": \"FeatureCollection\", \"features\": [" +
    renderItem( "loop1", "2026-08-01T10:00:00Z", "1", "[10,40,11,41]" ) +
    "], \"links\": [{\"rel\": \"next\", \"href\": \"" + server.url() +
    "/loop\", \"method\": \"POST\", \"body\": {\"cursor\": \"c1\"}}]}";
  testsupport::StacRoute route;
  route.body = loopPage;
  server.setRoute( "/search", route );
  server.setRoute( "/loop", route );

  StacClient client( server.url() );
  CHECK_THROWS_AS( client.searchAll( StacSearchQuery{} ), GeoError );
}

TEST_CASE( "StacClient resolves query-only relative next link without stripping endpoint",
           "[io][stac][client][pagination]" )
{
  HttpStacServer server;
  REQUIRE( server.port() > 0 );
  server.setRoute( "/api/v1/search?limit=1", { 200, "application/json", renderPage(
    { renderItem( "s1", "2026-08-01T10:00:00Z", "5", "[10,40,11,41]" ) },
    "?cursor=page2&limit=1" ) } );
  server.setRoute( "/api/v1/search?cursor=page2&limit=1", { 200, "application/json", renderPage(
    { renderItem( "s2", "2026-08-02T10:00:00Z", "5", "[10,40,11,41]" ) }, "" ) } );

  StacClient client( server.url() + "/api/v1" );
  StacSearchQuery q;
  q.limit = 1;
  const StacSearchAllResult all = client.searchAll( q );
  REQUIRE( all.items.size() == 2 );
  CHECK( all.items[0].id == "s1" );
  CHECK( all.items[1].id == "s2" );
}

TEST_CASE( "StacClient extracts rel=next link with whitespace and mixed-case relation or method",
           "[io][stac][client][pagination]" )
{
  HttpStacServer server;
  REQUIRE( server.port() > 0 );
  const std::string page1 =
    "{\"type\": \"FeatureCollection\", \"features\": [" +
    renderItem( "w1", "2026-08-01T10:00:00Z", "1", "[10,40,11,41]" ) +
    "], \"links\": [{\"rel\": \" Next \", \"href\": \"" + server.url() +
    "/p2\", \"method\": \"post\", \"body\": {\"cursor\": \"c2\"}}]}";
  const std::string page2 =
    "{\"type\": \"FeatureCollection\", \"features\": [" +
    renderItem( "w2", "2026-08-02T10:00:00Z", "1", "[10,40,11,41]" ) +
    "], \"links\": []}";

  server.setRoute( "/search", { 200, "application/json", page1 } );
  server.setRoute( "/p2", { 200, "application/json", page2 } );

  StacClient client( server.url() );
  StacPage first = client.search( StacSearchQuery{} );
  CHECK( first.hasMore() );
  CHECK( first.nextMethod == "POST" );
  StacPage second = client.nextPage( first );
  REQUIRE( second.items.size() == 1 );
  CHECK( second.items[0].id == "w2" );
}

TEST_CASE( "StacClient buildNextRequest falls back to selfBody when next body is null",
           "[io][stac][client][pagination]" )
{
  HttpStacServer server;
  REQUIRE( server.port() > 0 );
  const std::string page1 =
    "{\"type\": \"FeatureCollection\", \"features\": [" +
    renderItem( "fb1", "2026-08-01T10:00:00Z", "1", "[10,40,11,41]" ) +
    "], \"links\": [{\"rel\": \"next\", \"href\": \"" + server.url() +
    "/search2?page=2\", \"method\": \"POST\"}]}";
  const std::string page2 =
    "{\"type\": \"FeatureCollection\", \"features\": [" +
    renderItem( "fb2", "2026-08-02T10:00:00Z", "1", "[10,40,11,41]" ) +
    "], \"links\": []}";

  server.setRoute( "/search", { 200, "application/json", page1 } );
  server.setRoute( "/search2", { 200, "application/json", page2 } );

  StacClient client( server.url() );
  StacSearchQuery query;
  query.bbox = { 10.0, 40.0, 11.0, 41.0 };
  StacPage first = client.search( query );
  CHECK( first.nextMethod == "POST" );
  CHECK( first.nextBody.isNull() );
  StacPage second = client.nextPage( first );
  REQUIRE( second.items.size() == 1 );
  CHECK( second.items[0].id == "fb2" );
}

TEST_CASE( "a detached page fetch is registered, joined and reaped (#1456)",
           "[io][stac][concurrency][teardown]" )
{
  HttpStacServer server;
  REQUIRE( server.port() > 0 );
  StacRoute route;
  route.delayMs = 300;   // hold the handler long enough to overlap the first drain
  route.body = renderPage(
    { renderItem( "d1", "2026-08-01T10:00:00Z", "1", "[10,40,11,41]" ) }, "" );
  server.setRoute( "/search", route );

  StacClient client( server.url() );
  const StacRequest request = client.buildSearchRequest( StacSearchQuery{} );

  // --- fetch #1: the non-blocking drain reaps without joining ---------------
  std::atomic<int> calls{ 0 };
  std::string pageId;
  std::promise<void> done;
  auto future = done.get_future();
  client.requestPageDetached(
    request, [ &calls, &pageId, &done ]( StacPage page, const std::string &errorText ) {
      calls.fetch_add( 1, std::memory_order_acq_rel );
      if ( errorText.empty() && !page.items.empty() )
        pageId = page.items[0].id;
      try { done.set_value(); } catch ( ... ) {}
    } );

  // Non-blocking: only fetches whose callback already returned are collected,
  // so this returns whether or not #1 is still in flight.
  StacClient::drainDetachedRequests( false );

  REQUIRE( future.wait_for( std::chrono::seconds( 10 ) ) == std::future_status::ready );
  CHECK( calls.load( std::memory_order_acquire ) == 1 );   // exactly one invocation
  CHECK( pageId == "d1" );
  CHECK( !server.requests().empty() );

  // #1 has now finished: the opportunistic reap must collect its handle
  // instead of keeping it for the rest of the session.
  StacClient::drainDetachedRequests( false );

  // --- fetch #2: the WAITING drain must join an in-flight fetch -------------
  std::atomic<int> calls2{ 0 };
  std::string pageId2;
  std::promise<void> done2;
  auto future2 = done2.get_future();
  client.requestPageDetached(
    request, [ &calls2, &pageId2, &done2 ]( StacPage page, const std::string &errorText ) {
      calls2.fetch_add( 1, std::memory_order_acq_rel );
      if ( errorText.empty() && !page.items.empty() )
        pageId2 = page.items[0].id;
      try { done2.set_value(); } catch ( ... ) {}
    } );

  // Blocks until every outstanding fetch has returned. The #1456 hazard was a
  // callback firing during static teardown; once this returns, none can.
  StacClient::drainDetachedRequests( true );
  CHECK( calls2.load( std::memory_order_acquire ) == 1 );
  CHECK( pageId2 == "d1" );
  CHECK( future2.wait_for( std::chrono::seconds( 0 ) ) == std::future_status::ready );
}

TEST_CASE( "drainDetachedRequests refuses new detached work once closed (#1456)",
           "[io][stac][concurrency][teardown]" )
{
  HttpStacServer server;
  REQUIRE( server.port() > 0 );
  StacRoute route;
  route.body = renderPage(
    { renderItem( "d2", "2026-08-01T10:00:00Z", "1", "[10,40,11,41]" ) }, "" );
  server.setRoute( "/search", route );

  StacClient client( server.url() );
  const StacRequest request = client.buildSearchRequest( StacSearchQuery{} );

  // Closing the registry is a one-way door — exactly like application shutdown.
  StacClient::drainDetachedRequests( true );

  std::atomic<int> calls{ 0 };
  std::string errorText;
  client.requestPageDetached(
    request, [ &calls, &errorText ]( StacPage page, const std::string &error ) {
      calls.fetch_add( 1, std::memory_order_acq_rel );
      errorText = error;
      CHECK( page.items.empty() );
    } );

  // The refusal is synchronous on the calling thread: no worker is spawned, so
  // nothing can fire later during teardown — and the origin never saw a request.
  CHECK( calls.load( std::memory_order_acquire ) == 1 );
  CHECK_THAT( errorText, ContainsSubstring( "shutting down" ) );
  CHECK( server.requests().empty() );
}
