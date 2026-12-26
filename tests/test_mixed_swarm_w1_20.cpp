/***************************************************************************
  tests/test_mixed_swarm_w1_20.cpp — Cluster W1-20 regression cases.

  Covers remote/HTTP + STAC + atomic-fs + help honesty:
    * CPL redirect headers: the FINAL answer's Content-Type/Length wins;
    * egress-refusal hop chains never echo credential-bearing URLs;
    * the offline GDAL backstop uses an exact-filename deny gate (an
      extension whitelist is bypassable by appending the sentinel);
    * safe-remote-open refusal messages use display (redacted) URLs;
    * canonicalToStacItem reprojects a projected extent to WGS84;
    * publishStagedGroup removes a target sidecar the new generation lacks;
    * ResourceUri display redacts percent-encoded credential query keys;
    * operator help tolerates foreign-typed schema members.
 ***************************************************************************/

#include <vector>
#include <random>
#include "geospatial/common.h"
#include "geospatial/remote/http_fetch.h"
#include "geospatial/remote/offline_gate.h"
#include "geospatial/remote/safe_remote_open.h"
#include "geospatial/stac/stac_mapper.h"
#include "geospatial/util/atomic_fs.h"
#include "geospatial/util/resource_uri.h"
#include "help/help_catalog_source.h"
#include "help/operator_help_provider.h"

#include "support/http_stac_server.h"

#include <catch2/catch_test_macros.hpp>

#include <gdal.h>
#include <cpl_conv.h>

#include <QStringList>

#include <filesystem>
#include <fstream>
#include <string>

namespace fs = std::filesystem;
using namespace sicnu::geo;
using namespace sicnu::geo::offline;
using namespace sicnu::geo::remote;
using namespace sicnu::help;
using sicnu::geo::testsupport::HttpStacServer;
using sicnu::geo::testsupport::StacRoute;

namespace
{

std::string scratch( const char *name )
{
  // TE-08-F03: per-process root (fs::temp_directory_path, never hardcoded /tmp)
  // so overlapping processes never remove each other's fixtures; exit cleanup.
  static const fs::path procRoot =
      fs::temp_directory_path() / ( "sicnu_mixed_w1_20_" + std::to_string( std::random_device{}() ) );
  struct RootCleaner
  {
    fs::path root;
    ~RootCleaner() { std::error_code ec; fs::remove_all( root, ec ); }
  };
  static RootCleaner cleaner{ procRoot };
  const fs::path dir = procRoot / name;
  std::error_code ec;
  fs::remove_all( dir, ec );
  fs::create_directories( dir );
  return dir.string();
}

void writeText( const std::string &path, const std::string &content )
{
  std::ofstream out( fs::u8path( path ), std::ios::binary );
  out << content;
}

std::string readText( const std::string &path )
{
  std::ifstream in( fs::u8path( path ), std::ios::binary );
  return std::string( ( std::istreambuf_iterator<char>( in ) ), std::istreambuf_iterator<char>() );
}

StacRoute redirectRoute( int status, const std::string &location,
                         const std::string &contentType = "text/html" )
{
  StacRoute route;
  route.status = status;
  route.contentType = contentType;
  route.headers["Location"] = location;
  return route;
}

} // namespace

TEST_CASE( "redirect hops do not shadow the final answer's headers [F-S-geospatial-09-02]",
           "[io][remote][w1_20]" )
{
  HttpStacServer server;
  REQUIRE( server.port() > 0 );
  server.setRoute( "/first", redirectRoute( 302, "/final" ) );
  StacRoute finalRoute;
  finalRoute.contentType = "application/json";
  finalRoute.body = "{}";
  server.setRoute( "/final", finalRoute );

  const HttpFetchResult result = httpFetch( server.url() + "/first" );
  // This GDAL build may leave nStatus 0 for a followed CPL answer; the
  // header/body contract is what the fix is about.
  CHECK( result.headerValue( "content-type" ).find( "json" ) != std::string::npos );
  // The 302 hop declared a 0-length html body; first-wins reported that.
  CHECK( result.headerValue( "content-length" ) == "2" );
  REQUIRE( result.body.size() == 2 );
  CHECK( result.body[0] == '{' );
  CHECK( result.body[1] == '}' );
}

TEST_CASE( "egress refusals never echo credentials in the hop chain [F-S-geospatial-09-04]",
           "[io][remote][w1_20]" )
{
  HttpStacServer server;
  REQUIRE( server.port() > 0 );
  const std::string secretTarget =
    "http://user:secret@127.0.0.1:" + std::to_string( server.port() ) + "/next";
  server.setRoute( "/start", redirectRoute( 302, secretTarget ) );
  StacRoute next;
  next.body = "{}";
  server.setRoute( "/next", next );

  HttpFetchOptions options;
  options.redirectGuard = []( const std::string &hopUrl ) {
    return hopUrl.find( "/next" ) != std::string::npos ? "blocked by policy" : std::string();
  };

  bool refused = false;
  try
  {
    static_cast<void>( httpFetch( server.url() + "/start", options ) );
  }
  catch ( const GeoError &error )
  {
    refused = true;
    CHECK( error.code() == ErrorCode::PermissionDenied );
    const Json::Value details = error.details();
    REQUIRE( details["hop_chain"].isArray() );
    REQUIRE( details["hop_chain"].size() == 1 );
    const std::string hop = details["hop_chain"][0].asString();
    CHECK( hop.find( "secret" ) == std::string::npos );
  }
  CHECK( refused );
}

TEST_CASE( "the offline GDAL backstop denies by exact filename, not extension [F-S-geospatial-09-05]",
           "[io][remote][w1_20]" )
{
  struct DenyReset
  {
    ~DenyReset() { clearGdalNetworkDeny(); }
  } reset;
  applyGdalNetworkDeny();
  // No requested /vsicurl/ name can equal this literal, so every open is
  // refused; an extension allowlist would let ".../x.__offline_blocked__"
  // through to the network.
  CHECK( std::string( CPLGetConfigOption( "CPL_VSIL_CURL_ALLOWED_FILENAME", "" ) ) ==
         "/__sicnu_offline_denied__" );
  CHECK( std::string( CPLGetConfigOption( "CPL_VSIL_CURL_ALLOWED_EXTENSIONS", "" ) ) ==
         ".__offline_blocked__" );
}

TEST_CASE( "safe remote open refusals redact credential URLs [F-S-geospatial-11-02]",
           "[io][remote][w1_20]" )
{
  const SafeRemotePathResult result =
    safeRemoteRasterPath( "http://user:secret@127.0.0.1:9/a.tif" );
  CHECK( result.status == SafeOpenStatus::PrivateTarget );
  CHECK( result.message.find( "secret" ) == std::string::npos );
  CHECK( result.message.find( "user:***@" ) != std::string::npos );
}

TEST_CASE( "canonicalToStacItem reprojects projected extents to WGS84 [F-S-geospatial-11-03]",
           "[io][stac][w1_20]" )
{
  RasterMetadata metadata;
  metadata.acquisitionTime = "2024-04-15T03:00:00Z";
  metadata.hasExtent = true;
  metadata.minX = 500000.0;
  metadata.minY = 4400000.0;
  metadata.maxX = 500256.0;
  metadata.maxY = 4400256.0;
  metadata.crs.valid = true;
  metadata.crs.authid = "EPSG:32649";   // UTM 49N, centimetre-safe test extent

  const Json::Value item = canonicalToStacItem( metadata, "file:///a.tif", "id" );
  REQUIRE( item["bbox"].isArray() );
  REQUIRE( item["bbox"].size() == 4 );
  const double lonMin = item["bbox"][0].asDouble();
  const double latMin = item["bbox"][1].asDouble();
  const double lonMax = item["bbox"][2].asDouble();
  const double latMax = item["bbox"][3].asDouble();
  // UTM 49N: central meridian 111°E; 500 km easting is the meridian, the
  // 256 m extent stays a sub-degree box there.
  CHECK( lonMin > 110.5 );
  CHECK( lonMax < 111.5 );
  CHECK( latMin > 39.0 );
  CHECK( latMax < 41.0 );

  // An EPSG:4326 extent stays untouched.
  RasterMetadata geographic = metadata;
  geographic.crs.authid = "EPSG:4326";
  geographic.minX = 8.0;
  geographic.minY = 50.0;
  geographic.maxX = 9.0;
  geographic.maxY = 51.0;
  const Json::Value direct = canonicalToStacItem( geographic, "file:///a.tif", "id" );
  CHECK( direct["bbox"][0].asDouble() == 8.0 );
  CHECK( direct["bbox"][3].asDouble() == 51.0 );
}

TEST_CASE( "publishStagedGroup drops target sidecars the new generation lacks [F-S-geospatial-12-02]",
           "[io][atomic][w1_20]" )
{
  const std::string dir = scratch( "stale_sidecar" );
  const std::string target = dir + "/out.tif";
  const std::string staleSidecar = dir + "/out.prj";
  const std::string staged = dir + "/out.new.tif";
  writeText( target, "old-main" );
  writeText( staleSidecar, "old-projection" );
  writeText( staged, "new-main" );

  atomic_fs::publishStagedGroup( staged, target );

  CHECK( readText( target ) == "new-main" );
  CHECK_FALSE( atomic_fs::fileExists( staleSidecar ) );
  CHECK_FALSE( atomic_fs::fileExists( target + ".publish-journal" ) );
}

TEST_CASE( "display redacts percent-encoded credential query keys [R1-geospatial-P2-10]",
           "[io][uri][w1_20]" )
{
  const std::string display =
    ResourceUri::parse( "https://example.invalid/p?%74oken=SECRET&x=1" ).display();
  CHECK( display.find( "SECRET" ) == std::string::npos );
  // The benign pair survives byte-for-byte.
  CHECK( display.find( "x=1" ) != std::string::npos );
}

TEST_CASE( "operator help tolerates foreign-typed schema members [R1-_longtail-P2-02]",
           "[help][w1_20]" )
{
  OperatorFact fact;
  fact.id = "rs:demo";
  Json::Value property;
  property["description"] = 42;      // should be a string
  property["required"] = "yes";      // should be a bool
  property["type"] = 7;              // should be a string
  property["minimum"] = "low";       // should be a number
  property["maximum"] = 10;          // present but the pair is untyped
  property["enum"] = Json::Value( Json::arrayValue );
  property["enum"].append( 5 );
  property["enum"].append( "red" );
  Json::Value items;
  items["type"] = 9;
  property["items"] = items;
  fact.schema["properties"]["threshold"] = property;

  const QVector<ParameterFact> facts = OperatorHelpProvider::parameterFacts( fact );
  REQUIRE( facts.size() == 1 );
  CHECK( facts.front().description.isEmpty() );
  CHECK_FALSE( facts.front().required );
  CHECK_FALSE( facts.front().hasRange );
  REQUIRE( facts.front().enumValues.size() == 1 );
  CHECK( facts.front().enumValues.front() == QStringLiteral( "red" ) );
}
