// JSON I/O defense-in-depth (#2862): parse equivalence + depth-bomb typed
// rejection for the scientific_state CharReaderBuilder sites migrated to
// sicnu::jsonio::parseBounded (asset_state_json.cpp assetStateFromJson text
// overload, model_sidecar.cpp parseClassifierSidecarJson).
#include <catch2/catch_test_macros.hpp>

#include "scientific_state/asset_state_json.h"
#include "scientific_state/model_sidecar.h"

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

TEST_CASE( "assetStateFromJson round-trips the serialized default state (parse equivalence)",
           "[scientific_state][jsonio_sites][asset_state_json]" )
{
  // The canonical writer is the independent truth source: the text the
  // project itself produces must parse back to the same state.
  sicnu::state::RemoteSensingAssetState state{};
  const std::string text = sicnu::state::serializeState( state );

  sicnu::state::RemoteSensingAssetState parsed{};
  sicnu::state::AssetStateError error;
  REQUIRE( sicnu::state::assetStateFromJson( text, parsed, error ) );
  CHECK( error.code == sicnu::state::StateErrorCode::None );
  const std::string reparsed = sicnu::state::serializeState( parsed );
  CHECK( reparsed == text );
}

TEST_CASE( "assetStateFromJson turns a depth bomb into the typed MalformedJson error",
           "[scientific_state][jsonio_sites][asset_state_json]" )
{
  sicnu::state::RemoteSensingAssetState parsed{};
  sicnu::state::AssetStateError error;
  REQUIRE_FALSE( sicnu::state::assetStateFromJson( deepNestedArray( 500 ), parsed, error ) );
  CHECK( error.code == sicnu::state::StateErrorCode::MalformedJson );
  CHECK( error.message == "document is not valid JSON" );
}

TEST_CASE( "parseClassifierSidecarJson projects a minimal sidecar and refuses depth bombs",
           "[scientific_state][jsonio_sites][model_sidecar]" )
{
  sicnu::state::ModelSidecarFacts facts;
  sicnu::state::AssetStateError error;
  REQUIRE( sicnu::state::parseClassifierSidecarJson(
    R"({"version": 1, "method": "randomforest", "classes": [{"id": 2}, {"id": 1}]})",
    "probe.meta.json", facts, error ) );
  CHECK( facts.modelKind == "randomforest" );
  CHECK( facts.sidecarPath == "probe.meta.json" );
  // Labels are the integral class ids, sorted + deduped by the projection.
  REQUIRE( facts.labels.size() == 2 );
  CHECK( facts.labels[0] == "1" );
  CHECK( facts.labels[1] == "2" );

  sicnu::state::AssetStateError bombError;
  sicnu::state::ModelSidecarFacts bombFacts;
  REQUIRE_FALSE( sicnu::state::parseClassifierSidecarJson(
    deepNestedArray( 500 ), "bomb.meta.json", bombFacts, bombError ) );
  CHECK( bombError.code == sicnu::state::StateErrorCode::MalformedJson );
  CHECK( bombError.message == "sidecar is not valid JSON" );
}

TEST_CASE( "assetStateFromJson admits a state document above 1 MiB (a state scales with its notes)",
           "[scientific_state][jsonio_sites][asset_state_json]" )
{
  // #2862 D-017: nothing caps the note count and the passport CLI reads the
  // file uncapped on master; an earlier 1 MiB cap refused such a passport as
  // malformed JSON. The canonical writer produces the document.
  sicnu::state::RemoteSensingAssetState state{};
  for ( int i = 0; i < 6000; ++i )
    state.notes.push_back( { "probe.note", "assets." + std::to_string( i ), std::string( 200, 'd' ) } );
  const std::string text = sicnu::state::serializeState( state );
  REQUIRE( text.size() > 1024 * 1024 );

  sicnu::state::RemoteSensingAssetState parsed{};
  sicnu::state::AssetStateError error;
  REQUIRE( sicnu::state::assetStateFromJson( text, parsed, error ) );
  CHECK( parsed.notes.size() == 6000 );
}
