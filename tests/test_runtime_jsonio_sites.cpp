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

std::string frameWithDeepPayload( int depth )
{
  return std::string( R"({"v":1,"op":"probe","payload":)" ) + deepNestedArray( depth ) + "}";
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
  // The frame itself is schema-valid; only payload is deep. The reader pin is
  // 128 and jsoncpp refuses at the limit: root object + 126 array levels is
  // the deepest accepted shape, one more array level fails.
  Json::Value parsed;
  REQUIRE( sicnu::runtime::worker::parseFrame( frameWithDeepPayload( 126 ), parsed ) );
  CHECK( parsed["op"].asString() == "probe" );

  parsed = Json::Value();
  REQUIRE_FALSE( sicnu::runtime::worker::parseFrame( frameWithDeepPayload( 127 ), parsed ) );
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

TEST_CASE( "parseFrame bounds the frame at the 32 MiB ceiling and refuses a larger one as a protocol violation",
           "[runtime][jsonio_sites][worker_protocol]" )
{
  // The line reader upstream has no framing bound, so the decoder is the only
  // byte bound — and it sits at the repo's frame hard ceiling, not lower: an
  // earlier 1 MiB cap here had no basis on master (which had no byte bound)
  // and would have refused any larger legal frame (#2862, D-017). A frame
  // just under the ceiling still parses, so the bound is pinned from both
  // sides.
  const auto makeFrame = []( std::size_t paddingBytes ) {
    return std::string( R"({"v":1,"op":"run","jobId":"job-1","padding":")" ) +
           std::string( paddingBytes, 'x' ) + R"("})";
  };
  const std::size_t cap = sicnu::runtime::worker::kMaxFrameBytes;
  // Pin the value, not just the mechanism: a re-tightened cap would otherwise
  // move both sides of this case along with it and stay green (R5-N1).
  REQUIRE( cap == 32u * 1024u * 1024u );
  const std::string under = makeFrame( cap - 256 );
  const std::string over = makeFrame( cap );
  REQUIRE( under.size() <= cap );
  REQUIRE( over.size() > cap );

  Json::Value parsed;
  REQUIRE( sicnu::runtime::worker::parseFrame( under, parsed ) );
  REQUIRE_FALSE( sicnu::runtime::worker::parseFrame( over, parsed ) );
}
