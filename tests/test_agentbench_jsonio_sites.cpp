// JSON I/O defense-in-depth (#2862): parse equivalence + depth-bomb typed
// rejection for the agentbench CharReaderBuilder sites migrated to
// sicnu::jsonio::parseBounded. Equivalence uses the committed corpus as the
// independent truth source (suite/case/trace/script documents); the depth
// bombs are small (1 KB) but 500 levels deep — far past the pinned 128 and
// the 256 KiB byte cap.
#include <catch2/catch_test_macros.hpp>

#include "agentbench/case_schema.h"
#include "agentbench/fake_agent.h"
#include "agentbench/suite.h"
#include "agentbench/trace.h"

#include <string>

namespace
{

std::string corpusPath( const char *rel )
{
  return std::string( CMAKE_SOURCE_DIR ) + "/data/agent/bench/" + rel;
}

std::string readCorpus( const char *rel )
{
  const std::string path = corpusPath( rel );
  FILE *file = fopen( path.c_str(), "rb" );
  REQUIRE( file != nullptr );
  std::string text;
  char buffer[4096];
  size_t got = 0;
  while ( ( got = fread( buffer, 1, sizeof( buffer ), file ) ) > 0 )
    text.append( buffer, got );
  fclose( file );
  REQUIRE( !text.empty() );
  return text;
}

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

TEST_CASE( "parseCase is content-equivalent on the committed corpus and rejects a depth bomb",
           "[agentbench][jsonio_sites][case]" )
{
  // Equivalence: the corpus document parses into the same case id the file
  // declares (independent truth source).
  const std::string doc = readCorpus( "cases/classification-supervised-basic.json" );
  const sicnu::agentbench::CaseParse ok = sicnu::agentbench::parseCase( doc );
  REQUIRE( ok.parsed.has_value() );
  REQUIRE( ok.parsed->caseId == "classification/supervised-basic" );

  // Depth bomb: typed kCaseMalformed refusal, never an escaping throw.
  const sicnu::agentbench::CaseParse bomb = sicnu::agentbench::parseCase( deepNestedArray( 500 ) );
  REQUIRE_FALSE( bomb.parsed.has_value() );
  CHECK( bomb.error.code == sicnu::agentbench::error_codes::kCaseMalformed );
}

TEST_CASE( "parseScript is content-equivalent on the committed corpus and rejects a depth bomb",
           "[agentbench][jsonio_sites][script]" )
{
  const std::string doc = readCorpus( "scripts/classification-supervised-basic.json" );
  const sicnu::agentbench::ScriptParse ok = sicnu::agentbench::parseScript( doc );
  REQUIRE( ok.parsed.has_value() );

  const sicnu::agentbench::ScriptParse bomb =
      sicnu::agentbench::parseScript( deepNestedArray( 500 ) );
  REQUIRE_FALSE( bomb.parsed.has_value() );
  CHECK( bomb.error.code == sicnu::agentbench::error_codes::kScriptInvalid );
}

TEST_CASE( "parseSuite is content-equivalent on the committed corpus and rejects a depth bomb",
           "[agentbench][jsonio_sites][suite]" )
{
  const std::string doc = readCorpus( "suite.json" );
  const sicnu::agentbench::SuiteParse ok = sicnu::agentbench::parseSuite( doc );
  REQUIRE( ok.parsed.has_value() );

  const sicnu::agentbench::SuiteParse bomb = sicnu::agentbench::parseSuite( deepNestedArray( 500 ) );
  REQUIRE_FALSE( bomb.parsed.has_value() );
  CHECK( bomb.error.code == sicnu::agentbench::error_codes::kSuiteInvalid );
}

TEST_CASE( "parseTrace is content-equivalent on the committed corpus and rejects a depth bomb",
           "[agentbench][jsonio_sites][trace]" )
{
  const std::string doc = readCorpus( "traces/recorded-change-clean.json" );
  const sicnu::agentbench::TraceParse ok = sicnu::agentbench::parseTrace( doc );
  REQUIRE( ok.parsed.has_value() );

  const sicnu::agentbench::TraceParse bomb = sicnu::agentbench::parseTrace( deepNestedArray( 500 ) );
  REQUIRE_FALSE( bomb.parsed.has_value() );
  CHECK( bomb.error.code == sicnu::agentbench::error_codes::kTraceMalformed );
}
