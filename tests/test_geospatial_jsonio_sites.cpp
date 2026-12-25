// JSON I/O defense-in-depth (#2862): parse equivalence + depth-bomb typed
// rejection for the geospatial-module CharReaderBuilder sites migrated to
// sicnu::jsonio::parseBounded. rasterMetadataFromJsonText is the module's
// exported text entry (canonical_metadata.h:309).
#include <catch2/catch_test_macros.hpp>

#include "geospatial/metadata/canonical_metadata.h"

#include <json/json.h>
#include <string>

namespace
{

std::string deepNestedArray( int depth )
{
  std::string text;
  for ( int i = 0; i < depth; ++i )
    text += '[';
  text += '1';
  for ( int i = 0; i < depth; ++i )
    text += ']';
  return text;
}

} // namespace

TEST_CASE( "rasterMetadataFromJsonText projects a well-formed metadata document",
           "[geospatial][jsonio_sites][canonical_metadata]" )
{
  const std::string text = R"JSON({
    "sensor": "sentinel-2",
    "platform": "S2B",
    "product_id": "S2B_MSIL2A_probe",
    "extent": [10.0, 45.0, 11.0, 46.0],
    "resolution_x": 10.0,
    "resolution_y": 10.0,
    "has_cloud_cover": true,
    "cloud_cover": 12.5,
    "has_gsd": true,
    "gsd": 10.0,
    "metadata": { "orbit": "R043" }
  })JSON";

  Json::Value errors;
  const sicnu::geo::RasterMetadata meta =
      sicnu::geo::rasterMetadataFromJsonText( text, &errors );
  REQUIRE( errors.isNull() );
  REQUIRE( meta.sensor == "sentinel-2" );
  REQUIRE( meta.platform == "S2B" );
  REQUIRE( meta.productId == "S2B_MSIL2A_probe" );
  REQUIRE( meta.hasCloudCover );
  REQUIRE( meta.cloudCover == 12.5 );
  REQUIRE( meta.hasGsd );
  REQUIRE( meta.gsd == 10.0 );
  REQUIRE( meta.metadata.count( "orbit" ) == 1 );
  REQUIRE( meta.metadata.at( "orbit" ) == "R043" );
}

TEST_CASE( "rasterMetadataFromJsonText turns a depth bomb into a typed error, not a crash",
           "[geospatial][jsonio_sites][canonical_metadata]" )
{
  Json::Value errors;
  sicnu::geo::RasterMetadata meta;
  REQUIRE_NOTHROW( meta = sicnu::geo::rasterMetadataFromJsonText( deepNestedArray( 500 ), &errors ) );
  // Typed failure: empty metadata plus a populated error value.
  REQUIRE( errors.isString() );
  REQUIRE_FALSE( errors.asString().empty() );
  REQUIRE( meta.sensor.empty() );
  REQUIRE( meta.platform.empty() );
}

TEST_CASE( "rasterMetadataFromJsonText reports malformed JSON through the same error channel",
           "[geospatial][jsonio_sites][canonical_metadata]" )
{
  Json::Value errors;
  const sicnu::geo::RasterMetadata meta =
      sicnu::geo::rasterMetadataFromJsonText( "{ not json", &errors );
  REQUIRE( errors.isString() );
  REQUIRE_FALSE( errors.asString().empty() );
  REQUIRE( meta.sensor.empty() );
}
