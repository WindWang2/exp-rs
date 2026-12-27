// JSON I/O defense-in-depth (#2862): parse equivalence + depth-bomb typed
// rejection for the recipes-module CharReaderBuilder sites migrated to
// sicnu::jsonio::parseBounded (lab_document.cpp parseLabDocument,
// lab_source.cpp loadRegistry, scientific_recipe.cpp parseRecipeJson).
#include <catch2/catch_test_macros.hpp>

#include "recipes/lab_document.h"
#include "recipes/lab_source.h"
#include "recipes/provider_interfaces.h"
#include "recipes/scientific_recipe.h"

#include <atomic>
#include <filesystem>
#include <fstream>
#include <json/json.h>
#include <memory>
#include <random>
#include <system_error>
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

std::string readFileText( const std::filesystem::path &path )
{
  std::ifstream in( path, std::ios::binary );
  std::ostringstream buffer;
  buffer << in.rdbuf();
  return buffer.str();
}

void writeFile( const std::filesystem::path &path, const std::string &text )
{
  std::ofstream out( path, std::ios::binary | std::ios::trunc );
  REQUIRE( static_cast<bool>( out ) );
  out.write( text.data(), static_cast<std::streamsize>( text.size() ) );
}

// Process-colliding temporary names were a real flake source: ::clock() is
// CPU time and is nearly identical across concurrently started copies of the
// same test binary. Random suffixes plus RAII cleanup keep parallel ctest
// invocations isolated.
struct TempDir
{
  explicit TempDir( const std::string &prefix )
  {
    static std::atomic<int> counter{ 0 };
    std::random_device random;
    path = std::filesystem::temp_directory_path() /
           ( prefix + "_" + std::to_string( random() ) + std::to_string( random() ) +
             "_" + std::to_string( counter.fetch_add( 1 ) ) );
    std::filesystem::create_directories( path );
  }
  ~TempDir()
  {
    std::error_code error;
    std::filesystem::remove_all( path, error );
  }
  TempDir( const TempDir & ) = delete;
  TempDir &operator=( const TempDir & ) = delete;

  std::filesystem::path path;
};

} // namespace

TEST_CASE( "parseLabDocument projects the committed lab01 document and refuses depth bombs",
           "[recipes][jsonio_sites][lab_document]" )
{
  const std::string doc =
      readFileText( std::filesystem::path( CMAKE_SOURCE_DIR ) / "data/labs/lab01_image_enhancement.lab.json" );
  REQUIRE( !doc.empty() );

  sicnu::recipes::LabDocument out;
  sicnu::recipes::LabDocumentError error;
  REQUIRE( sicnu::recipes::parseLabDocument( doc, "lab01_image_enhancement.lab.json", out, &error ) );
  CHECK( error.reason.empty() );
  CHECK( out.sourcePath == "lab01_image_enhancement.lab.json" );
  // The fingerprint is the document bytes' FNV-1a — parse must not alter it.
  CHECK( out.sourceFingerprint == sicnu::recipes::fnv1a64Hex( doc ) );

  sicnu::recipes::LabDocument bombOut;
  sicnu::recipes::LabDocumentError bombError;
  REQUIRE_FALSE( sicnu::recipes::parseLabDocument( deepNestedArray( 500 ), "bomb", bombOut, &bombError ) );
  CHECK( bombError.reason.find( "invalid JSON" ) != std::string::npos );
}

TEST_CASE( "parseRecipeJson preserves a well-formed recipe value and refuses depth bombs",
           "[recipes][jsonio_sites][scientific_recipe]" )
{
  const std::string text = R"({"recipe_id": "probe", "stages": [{"op": "rs:recode"}]})";
  Json::Value out;
  std::string error;
  REQUIRE( sicnu::recipes::parseRecipeJson( text, out, &error ) );
  CHECK( error.empty() );
  CHECK( out["recipe_id"].asString() == "probe" );
  CHECK( out["stages"].size() == 1 );

  Json::Value bombOut;
  std::string bombError;
  REQUIRE_FALSE( sicnu::recipes::parseRecipeJson( deepNestedArray( 500 ), bombOut, &bombError ) );
  CHECK( !bombError.empty() );
}

TEST_CASE( "loadLabDirectory degrades a depth-bombed registry to registry-absent semantics",
           "[recipes][jsonio_sites][lab_source]" )
{
  // The registry parse failure must be indistinguishable from an
  // empty-canonical registry ("registry absent"): the shipped lab directory
  // resolves identically, with no crash and no injected errors.
  const std::string labsDir = std::string( CMAKE_SOURCE_DIR ) + "/data/labs";
  const TempDir tempDir( "jsonio_labregistry" );
  const std::filesystem::path validRegistry = tempDir.path / "valid.json";
  const std::filesystem::path bombRegistry = tempDir.path / "bomb.json";
  writeFile( validRegistry, R"({"schema": "sicnu.lab-registry/1", "canonical": {}})" );
  writeFile( bombRegistry, deepNestedArray( 500 ) );

  std::vector<sicnu::recipes::LabDocumentError> validErrors;
  const std::vector<sicnu::recipes::LabSourceEntry> validEntries =
      sicnu::recipes::loadLabDirectory( labsDir, validRegistry.string(), validErrors );
  std::vector<sicnu::recipes::LabDocumentError> bombErrors;
  std::vector<sicnu::recipes::LabSourceEntry> bombEntries;
  REQUIRE_NOTHROW( bombEntries =
                       sicnu::recipes::loadLabDirectory( labsDir, bombRegistry.string(), bombErrors ) );
  REQUIRE( bombEntries.size() == validEntries.size() );
  REQUIRE( bombErrors.size() == validErrors.size() );
  for ( size_t i = 0; i < bombEntries.size(); ++i )
    CHECK( bombEntries[i].canonicalId == validEntries[i].canonicalId );
}

TEST_CASE( "SidecarOperatorCatalog collects ids from a real capability sidecar through the bounded reader",
           "[recipes][jsonio_sites][provider_interfaces]" )
{
  const TempDir scratch( "jsonio_sidecar" );
  const std::filesystem::path dir = scratch.path;
  writeFile( dir / "probe.json",
             readFileText( std::filesystem::path( CMAKE_SOURCE_DIR ) / "data/agent/capabilities/classify.json" ) );

  const sicnu::recipes::SidecarOperatorCatalog catalog( dir.string() );
  CHECK_FALSE( catalog.operatorIds().empty() );
}

TEST_CASE( "SidecarOperatorCatalog skips a depth-bombed sidecar without crashing",
           "[recipes][jsonio_sites][provider_interfaces]" )
{
  // The skip must be distinguishable, not vacuous (R2-F03): a directory
  // holding both the committed sidecar and a bomb still collects the valid
  // ids — the bomb is skipped, not fatal — and a bomb-only directory yields
  // nothing. (collectDocIds only reads top-level "id" fields, so a bare
  // nested-array bomb parses-to-nothing as well as refusing; the observable
  // contract is that the scan survives and the valid sidecar survives.)
  // The constructors are the throw boundary: a depth bomb that escaped
  // parseBounded would surface here as an uncaught exception, so the
  // assertions below only need to pin the value-level contract.
  const TempDir mixedScratch( "jsonio_sidecar_mixed" );
  const std::filesystem::path mixedDir = mixedScratch.path;
  writeFile( mixedDir / "good.json",
             readFileText( std::filesystem::path( CMAKE_SOURCE_DIR ) / "data/agent/capabilities/classify.json" ) );
  writeFile( mixedDir / "bomb.json", deepNestedArray( 500 ) );

  const TempDir bombScratch( "jsonio_sidecar_bomb" );
  const std::filesystem::path bombDir = bombScratch.path;
  writeFile( bombDir / "bomb.json", deepNestedArray( 500 ) );

  sicnu::recipes::SidecarOperatorCatalog mixedCatalog( mixedDir.string() );
  CHECK_FALSE( mixedCatalog.operatorIds().empty() );

  sicnu::recipes::SidecarOperatorCatalog bombCatalog( bombDir.string() );
  CHECK( bombCatalog.operatorIds().empty() );
}

TEST_CASE( "parseLabDocument admits a document between 1 MiB and the reader's 16 MiB budget",
           "[recipes][jsonio_sites][lab_document]" )
{
  // #2862 D-017: master's read gate for lab documents is 16 MiB
  // (kMaxLabDocumentBytes) and its parse had no byte bound; an earlier
  // revision of this migration put a 1 MiB cap on the parse and silently cut
  // the authored budget 16x. The committed document with one long field
  // stands in for any such document.
  const std::string committed =
      readFileText( std::filesystem::path( CMAKE_SOURCE_DIR ) / "data/labs/lab01_image_enhancement.lab.json" );
  Json::Value doc;
  std::string parseError;
  std::unique_ptr<Json::CharReader> reader( Json::CharReaderBuilder().newCharReader() );
  REQUIRE( reader->parse( committed.data(), committed.data() + committed.size(), &doc, &parseError ) );
  doc["objective"] = std::string( 2 * 1024 * 1024, 'x' );
  const std::string inflated = Json::writeString( Json::StreamWriterBuilder(), doc );
  REQUIRE( inflated.size() > 1024 * 1024 );

  sicnu::recipes::LabDocument out;
  sicnu::recipes::LabDocumentError error;
  INFO( error.reason );
  REQUIRE( sicnu::recipes::parseLabDocument( inflated, "lab01_image_enhancement.lab.json", out, &error ) );
}

TEST_CASE( "parseRecipeJson admits a document above 1 MiB: the registry reader admits 16 MiB",
           "[recipes][jsonio_sites][scientific_recipe]" )
{
  // #2862 D-017: the registry reads recipes with a 16 MiB budget
  // (recipe_registry.cpp kMaxRecipeBytes) and master's parse had no byte
  // bound; a 1 MiB parse cap refused what the read gate had just admitted.
  Json::Value out;
  std::string error;
  const std::string text = R"({"recipe_id": "probe", "padding": ")" + std::string( 2 * 1024 * 1024, 'x' ) + R"("})";
  REQUIRE( sicnu::recipes::parseRecipeJson( text, out, &error ) );
  CHECK( out["recipe_id"].asString() == "probe" );
}
