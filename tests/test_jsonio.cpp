#include <catch2/catch_test_macros.hpp>

#include "agent/harness/jsonio.h"

#include <string>

TEST_CASE( "parseBounded rejects a depth bomb without throwing", "[jsonio]" )
{
  std::string bomb( 200, '[' );
  bomb.append( 200, ']' );
  Json::Value out( Json::objectValue );
  std::string error;
  const bool ok = sicnu::jsonio::parseBounded( bomb, out, &error, 32 );
  REQUIRE_FALSE( ok );
  REQUIRE_FALSE( error.empty() );
}

TEST_CASE( "parseBounded rejects an oversize document", "[jsonio]" )
{
  const std::string bytes( 64, ' ' );
  Json::Value out;
  std::string error;
  REQUIRE_FALSE( sicnu::jsonio::parseBounded( bytes, out, &error, 32, 16 ) );
  REQUIRE( error.find( "byte bound" ) != std::string::npos );
}

TEST_CASE( "copyInt rejects values that do not fit in int", "[jsonio]" )
{
  Json::Value big( Json::objectValue );
  big["n"] = static_cast<Json::UInt64>( 3000000000ull );
  int parsed = -1;
  REQUIRE_FALSE( sicnu::jsonio::copyInt( big["n"], parsed ) );
  REQUIRE( parsed == -1 );

  Json::Value small( 3 );
  REQUIRE( sicnu::jsonio::copyInt( small, parsed ) );
  REQUIRE( parsed == 3 );
}

TEST_CASE( "copyString rejects non-strings", "[jsonio]" )
{
  std::string text;
  REQUIRE_FALSE( sicnu::jsonio::copyString( Json::Value( Json::arrayValue ), text ) );
  REQUIRE( sicnu::jsonio::copyString( Json::Value( "band" ), text ) );
  REQUIRE( text == "band" );
}
