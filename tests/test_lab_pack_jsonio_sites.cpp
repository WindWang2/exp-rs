// JSON I/O defense-in-depth (#2862): parse equivalence + depth-bomb typed
// rejection for the lab_pack.cpp PackVerifier::loadFromBytes site migrated to
// sicnu::jsonio::parseBounded.
#include <catch2/catch_test_macros.hpp>

#include "lab_pack/lab_pack.h"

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

TEST_CASE( "PackVerifier::loadFromBytes parses a well-formed pack header through the bounded reader",
           "[lab_pack][jsonio_sites][pack_verifier]" )
{
  // The three header fields (schema_version/lab_id/pack_version/license) are
  // the parse-then-validate frontier: a pack_field refusal means the JSON
  // parse itself succeeded.
  const std::string pack = R"({"schema_version": "sicnu.lab-pack/1", "lab_id": "probe-lab",)"
                           R"( "pack_version": "1.0.0", "license": "CC-BY-4.0"})";
  const sicnu::labpack::PackLoadResult result =
      sicnu::labpack::PackVerifier::loadFromBytes( pack, "probe" );
  // Whatever the schema id resolves to, a parse refusal would surface as
  // lab.pack_schema with "not valid JSON" context; a field refusal means the
  // bounded parse accepted the document.
  CHECK( result.errorCode != std::string( "lab.pack_schema" ) );
}

TEST_CASE( "PackVerifier::loadFromBytes refuses a depth bomb as a typed pack_schema failure",
           "[lab_pack][jsonio_sites][pack_verifier]" )
{
  const sicnu::labpack::PackLoadResult result =
      sicnu::labpack::PackVerifier::loadFromBytes( deepNestedArray( 500 ), "probe" );
  REQUIRE( result.errorCode == std::string( "lab.pack_schema" ) );
  CHECK( result.errorMessage.find( "probe" ) != std::string::npos );
}

TEST_CASE( "PackVerifier::loadFromBytes refuses non-JSON bytes with the same typed failure",
           "[lab_pack][jsonio_sites][pack_verifier]" )
{
  const sicnu::labpack::PackLoadResult result =
      sicnu::labpack::PackVerifier::loadFromBytes( "{ not json", "probe" );
  REQUIRE( result.errorCode == std::string( "lab.pack_schema" ) );
}
