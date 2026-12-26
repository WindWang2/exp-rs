#include <random>
#include <catch2/catch_test_macros.hpp>

#include "platform/jsonio.h"


#include <cstdio>
#include <filesystem>
#include <fstream>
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

TEST_CASE( "readFileBounded refuses oversize and missing files", "[jsonio]" )
{
  // Oversize: a small cap turns even a tiny file into a typed refusal.
  // TE-07-F17: process-unique temp dir with RAII removal (no fixed filename).
  struct TempDirGuard
  {
    std::filesystem::path dir;
    TempDirGuard()
    {
      dir = std::filesystem::temp_directory_path() /
            ( "jsonio_rf_test_" + std::to_string( std::random_device{}() ) );
      std::filesystem::create_directories( dir );
    }
    ~TempDirGuard()
    {
      std::error_code ec;
      std::filesystem::remove_all( dir, ec );
    }
  } tempDir;
  const std::string path = ( tempDir.dir / "rf.json" ).string();
  {
    std::ofstream out( path );
    out << std::string( 64, 'x' );
  }
  std::string bytes;
  std::string error;
  REQUIRE_FALSE( sicnu::jsonio::readFileBounded( path, bytes, &error, 16 ) );
  REQUIRE( error.find( "byte bound" ) != std::string::npos );

  error.clear();
  REQUIRE( sicnu::jsonio::readFileBounded( path, bytes, &error, 1024 ) );
  REQUIRE( bytes.size() == 64 );

  bytes.clear();
  error.clear();
  REQUIRE_FALSE( sicnu::jsonio::readFileBounded( path + ".missing", bytes, &error ) );
  REQUIRE_FALSE( error.empty() );
  // path and its directory removed by tempDir guard
}

TEST_CASE( "Or-family getters: absent and wrong-typed both fall back", "[jsonio]" )
{
  Json::Value doc( Json::objectValue );
  doc["str"] = "value";
  doc["num"] = 7;
  doc["flag"] = true;
  doc["obj"] = Json::Value( Json::objectValue );

  REQUIRE( sicnu::jsonio::stringOr( doc, "str" ) == "value" );
  REQUIRE( sicnu::jsonio::stringOr( doc, "missing" ).empty() );
  // The get(k,default).asString() trap: present but wrong-typed must not throw.
  REQUIRE( sicnu::jsonio::stringOr( doc, "num" ).empty() );
  REQUIRE( sicnu::jsonio::stringOr( doc, "obj" ).empty() );

  REQUIRE( sicnu::jsonio::intOr( doc, "num", -1 ) == 7 );
  REQUIRE( sicnu::jsonio::intOr( doc, "missing", -1 ) == -1 );
  REQUIRE( sicnu::jsonio::intOr( doc, "str", -1 ) == -1 );

  REQUIRE( sicnu::jsonio::boolOr( doc, "flag", false ) );
  REQUIRE_FALSE( sicnu::jsonio::boolOr( doc, "missing", false ) );
  REQUIRE_FALSE( sicnu::jsonio::boolOr( doc, "str", false ) );

  REQUIRE( sicnu::jsonio::doubleOr( doc, "num", -1.0 ) == 7.0 );
  REQUIRE( sicnu::jsonio::doubleOr( doc, "str", -1.0 ) == -1.0 );

  // A non-object document never throws either.
  REQUIRE( sicnu::jsonio::stringOr( Json::Value( Json::arrayValue ), "str" ).empty() );
}
