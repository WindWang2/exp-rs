// JSON I/O defense-in-depth (#2862): parse equivalence + depth-bomb typed
// rejection for the runtime worker_protocol.h parseFrame site migrated to
// sicnu::jsonio::parseBounded (header-only — the peer-controlled frame gate).
#include <catch2/catch_test_macros.hpp>

#include "runtime/worker/worker_protocol.h"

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

TEST_CASE( "parseFrame round-trips a made run-request frame through the bounded reader",
           "[runtime][jsonio_sites][worker_protocol]" )
{
  const std::string frame = sicnu::runtime::worker::makeRunRequest( "job-1", "rs:recode", Json::Value( Json::objectValue ) );
  Json::Value parsed;
  REQUIRE( sicnu::runtime::worker::parseFrame( frame, parsed ) );
  CHECK( parsed["v"].asInt() == 1 );
  CHECK( parsed["op"].asString() == "run" );
  CHECK( parsed["jobId"].asString() == "job-1" );
  CHECK( parsed["algorithmId"].asString() == "rs:recode" );
}

TEST_CASE( "parseFrame refuses a depth-bombed peer frame as a protocol violation",
           "[runtime][jsonio_sites][worker_protocol]" )
{
  Json::Value parsed;
  REQUIRE_FALSE( sicnu::runtime::worker::parseFrame( deepNestedArray( 500 ), parsed ) );
  // The refusal is a clean false — no exception escapes the protocol gate.
  // (The out value may hold partial content; callers must not read it on false
  // — the protocol gate owns that discipline.)
}

TEST_CASE( "parseFrame refuses malformed and non-object peer frames",
           "[runtime][jsonio_sites][worker_protocol]" )
{
  Json::Value parsed;
  CHECK_FALSE( sicnu::runtime::worker::parseFrame( "{ not json", parsed ) );
  CHECK_FALSE( sicnu::runtime::worker::parseFrame( "[1, 2, 3]", parsed ) );
  CHECK_FALSE( sicnu::runtime::worker::parseFrame( "", parsed ) );
}
