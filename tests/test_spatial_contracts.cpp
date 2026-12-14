// tests/test_spatial_contracts.cpp
// Phase A — Spatial Reasoning Contract document tests (ADR 0128).
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <json/json.h>

#include "agent/contracts/spatial_contracts.h"
#include "agent/harness/band_facts.h"

using namespace sicnu::agent::contracts;

namespace {

Json::Value stringArray( std::initializer_list<const char *> values )
{
  Json::Value arr( Json::arrayValue );
  for ( const char *v : values )
    arr.append( v );
  return arr;
}

Json::Value sampleRasterInspect()
{
  Json::Value out( Json::objectValue );
  out["path"] = "/data/sentinel2.tif";
  out["driver"] = "GTiff";
  Json::Value size( Json::objectValue );
  size["width"] = 10980;
  size["height"] = 10980;
  out["size"] = size;
  Json::Value crs( Json::objectValue );
  crs["authid"] = "EPSG:32650";
  out["crs"] = crs;
  Json::Value bands( Json::arrayValue );
  for ( const char *role : { "blue", "green", "red", "nir" } )
  {
    Json::Value b( Json::objectValue );
    b["role"] = role;
    bands.append( b );
  }
  out["bands"] = bands;
  out["SICNU_RADIOMETRIC_STATE"] = "surface_reflectance";
  return out;
}

} // namespace

TEST_CASE( "Contract envelope stamps and checks schema version", "[agent][contracts]" )
{
  Json::Value payload( Json::objectValue );
  payload["target"] = "x";
  const Json::Value doc = makeEnvelope( "preflight_result", payload );
  REQUIRE( doc["schema_version"].asString() == std::string( kContractsSchemaVersion ) );
  REQUIRE( doc["kind"].asString() == "preflight_result" );
  REQUIRE( doc["target"].asString() == "x" );
  CHECK( checkEnvelope( doc, "preflight_result" ).empty() );
  CHECK_FALSE( checkEnvelope( doc, "execution_plan" ).empty() );

  Json::Value broken = doc;
  broken.removeMember( "schema_version" );
  CHECK_FALSE( checkEnvelope( broken, "preflight_result" ).empty() );

  broken = doc;
  broken["schema_version"] = "9.9";
  CHECK_FALSE( checkEnvelope( broken, "preflight_result" ).empty() );
}

TEST_CASE( "DatasetUnderstanding adapts raster inspection output", "[agent][contracts]" )
{
  const Json::Value doc = datasetUnderstandingFromRasterInspect( sampleRasterInspect() );
  REQUIRE( doc["kind"].asString() == "dataset_understanding" );
  CHECK( validateDatasetUnderstanding( doc ).empty() );
  REQUIRE( doc["band_roles"].size() == 4 );
  CHECK( doc["band_roles"][3].asString() == "nir" );
  CHECK( doc["radiometric_state"].asString() == "surface_reflectance" );
  CHECK( doc["crs"]["authid"].asString() == "EPSG:32650" );

  // Missing path is a validation failure.
  Json::Value incomplete = doc;
  incomplete.removeMember( "path" );
  CHECK_FALSE( validateDatasetUnderstanding( incomplete ).empty() );
}

TEST_CASE( "DatasetUnderstanding normalizes string wavelengths into numeric nm evidence (#2303)",
           "[agent][contracts][wavelength]" )
{
  // #2303: the raster-inspect producer emits GDAL metadata verbatim, so
  // per-band wavelength rides as a STRING; readers (band_facts /
  // workflow_analysis / probes) only accept numerics — the adapter is the
  // semantic boundary where the string becomes typed evidence.
  Json::Value inspect = sampleRasterInspect();
  Json::Value bands( Json::arrayValue );
  {
    Json::Value red( Json::objectValue );
    red["index"] = 3;
    red["role"] = "red";
    red["wavelength"] = "665";       // GDAL metadata is always a string
    red["wavelengthUnits"] = "nm";
    bands.append( red );
    Json::Value nir( Json::objectValue );
    nir["index"] = 4;
    nir["role"] = "nir";
    nir["wavelength"] = "0.842";     // micrometers, ENVI-style
    nir["wavelengthUnits"] = "um";
    bands.append( nir );
    Json::Value broken( Json::objectValue );
    broken["index"] = 5;
    broken["wavelength"] = "not-a-number";
    bands.append( broken );
  }
  inspect["bands"] = bands;

  const Json::Value doc = datasetUnderstandingFromRasterInspect( inspect );
  CHECK( validateDatasetUnderstanding( doc ).empty() );

  // Per-band evidence: numeric, normalized to nm.
  REQUIRE( doc.isMember( "bands" ) );
  REQUIRE( doc["bands"].size() == 3 );
  CHECK( doc["bands"][0]["wavelength"].isNumeric() );
  CHECK( doc["bands"][0]["wavelength"].asDouble() == Catch::Approx( 665.0 ) );
  CHECK( doc["bands"][1]["wavelength"].asDouble() == Catch::Approx( 842.0 ) );
  // Unparseable input stays absent — never a zero or a garbage guess.
  CHECK_FALSE( doc["bands"][2].isMember( "wavelength" ) );

  // Typed slot consumed by workflow_analysis/probes: center per band in nm.
  REQUIRE( doc.isMember( "wavelengths_nm" ) );
  REQUIRE( doc["wavelengths_nm"].isArray() );
  REQUIRE( doc["wavelengths_nm"].size() == 2 );
  CHECK( doc["wavelengths_nm"][0]["center"].asDouble() == Catch::Approx( 665.0 ) );
  CHECK( doc["wavelengths_nm"][1]["center"].asDouble() == Catch::Approx( 842.0 ) );
}

TEST_CASE( "X-AG-06-F01 acceptance: role-less spectral bands resolve roles end-to-end "
           "from wavelength evidence (#2303/#2317)",
           "[agent][contracts][wavelength]" )
{
  // The external spectral dataset case: bands carry wavelength evidence but
  // NO role annotations. The full chain — producer string metadata → adapter
  // normalization → band_facts wavelength windows — must resolve the roles,
  // or index workflows (ndvi needs red+nir) refuse a perfectly good dataset.
  Json::Value inspect = sampleRasterInspect();
  Json::Value bands( Json::arrayValue );
  auto addBand = [&bands]( int index, const char *wavelength, const char *units ) {
    Json::Value band( Json::objectValue );
    band["index"] = index;
    band["wavelength"] = wavelength;   // string form, as GDAL reports it
    band["wavelengthUnits"] = units;
    bands.append( band );
  };
  addBand( 1, "485", "nm" );    // blue window 430-520
  addBand( 2, "560", "nm" );    // green window 500-600
  addBand( 3, "665", "nm" );    // red window 600-700
  addBand( 4, "0.842", "um" );  // nir window 750-1100 (842 nm)
  addBand( 5, "1.650", "um" );  // swir window 1550-1750 (1650 nm)
  inspect["bands"] = bands;

  const Json::Value doc = datasetUnderstandingFromRasterInspect( inspect );
  REQUIRE( validateDatasetUnderstanding( doc ).empty() );

  const sicnu::agent::harness::facts::BandFacts facts =
    sicnu::agent::harness::facts::bandFacts( doc );
  CHECK( facts.bandCount == 5 );
  CHECK( facts.hasBlue );
  CHECK( facts.hasGreen );
  CHECK( facts.hasRed );
  CHECK( facts.hasNir );
  CHECK( facts.hasSwir );
  // No explicit roles anywhere — every resolution is wavelength-derived.
  CHECK( facts.redByWavelength );
  CHECK( facts.nirByWavelength );
  CHECK( facts.roles.empty() );
  // Role counts feed the feasibility arithmetic (swir aggregate included).
  CHECK( facts.roleCounts.at( "nir" ) == 1 );
  CHECK( facts.roleCounts.at( "red" ) == 1 );
  CHECK( facts.roleCounts.at( "swir" ) == 1 );
}

TEST_CASE( "DatasetUnderstanding keeps product facts in separate typed slots "
           "(Harness 8.0 typed context 2.0)",
           "[agent][contracts][context8]" )
{
  // Failing-before: the 7.0 builder folded every SICNU_* key into
  // "radiometric_state" — the last present key won, so spacecraft and
  // acquisition date clobbered the radiometric state.
  Json::Value inspect = sampleRasterInspect();
  inspect["SICNU_PRODUCT_TYPE"] = "S2MSI2A";
  inspect["SICNU_SPACECRAFT"] = "SENTINEL-2";
  inspect["SICNU_ACQUISITION_DATE"] = "2026-08-01T10:30:00Z";
  inspect["SICNU_PROCESSING_LEVEL"] = "L2A";
  inspect["SICNU_PRODUCT_ID"] = "S2A_MSIL2A_20260801";

  const Json::Value doc = datasetUnderstandingFromRasterInspect( inspect );
  CHECK( validateDatasetUnderstanding( doc ).empty() );
  CHECK( doc["radiometric_state"].asString() == "surface_reflectance" );
  CHECK( doc["sensor"].asString() == "SENTINEL-2" );
  CHECK( doc["product_type"].asString() == "S2MSI2A" );
  CHECK( doc["processing_level"].asString() == "L2A" );
  CHECK( doc["product_id"].asString() == "S2A_MSIL2A_20260801" );
  CHECK( doc["acquisition_time"].asString() == "2026-08-01T10:30:00Z" );

  // Bounded product-metadata passthrough (orbit facts ride here as
  // importers add them) carries every SICNU_* key.
  CHECK( doc["product_metadata"].isMember( "SICNU_SPACECRAFT" ) );
  CHECK( doc["product_metadata"].isMember( "SICNU_ACQUISITION_DATE" ) );

  // NoData and quality/mask slots are typed, sparse, and validated.
  inspect["bands"][3]["nodata"] = -9999.0;
  inspect["bands"][3]["index"] = 4;
  Json::Value maskBand( Json::objectValue );
  maskBand["index"] = 5;
  maskBand["role"] = "cloud";
  inspect["bands"].append( maskBand );
  const Json::Value masked = datasetUnderstandingFromRasterInspect( inspect );
  REQUIRE( masked["nodata"].size() == 1 );
  CHECK( masked["nodata"][0]["band"].asInt() == 4 );
  CHECK( masked["nodata"][0]["nodata"].asDouble() == -9999.0 );
  REQUIRE( masked["quality_masks"].size() == 1 );
  CHECK( masked["quality_masks"][0]["role"].asString() == "cloud" );
  CHECK( validateDatasetUnderstanding( masked ).empty() );

  // Spectral-only scenes carry no empty mask/nodata noise.
  CHECK_FALSE( doc.isMember( "nodata" ) );
  CHECK_FALSE( doc.isMember( "quality_masks" ) );

  // Shape violations are caught by the validator.
  Json::Value malformed = doc;
  malformed["nodata"] = "not-an-array";
  CHECK_FALSE( validateDatasetUnderstanding( malformed ).empty() );
  malformed = doc;
  malformed["sensor"] = 42;
  CHECK_FALSE( validateDatasetUnderstanding( malformed ).empty() );
}

TEST_CASE( "CapabilityCandidate validates compatibility bounds", "[agent][contracts]" )
{
  const Json::Value candidate = makeCapabilityCandidate(
    "rs:spectral_index", "algorithm", 0.92,
    stringArray( { "band roles red+nir available" } ),
    Json::Value( Json::arrayValue ),
    makeCostEstimate( "low", 512, 30, false, true ) );
  CHECK( validateCapabilityCandidate( candidate ).empty() );
  CHECK( candidate["compatibility"].asDouble() == Catch::Approx( 0.92 ) );
  CHECK( candidate["estimated_cost"]["large_raster_safe"].asBool() );

  CHECK_FALSE( validateCapabilityCandidate( makeCapabilityCandidate( "", "algorithm", 0.5,
                                                                     Json::Value(), Json::Value(),
                                                                     Json::Value() ) )
                 .empty() );
  // The builder clamps out-of-range scores; the validator still rejects
  // documents that arrive with them (e.g. round-tripped from an agent).
  Json::Value outOfRange = makeCapabilityCandidate( "x", "algorithm", 1.0, Json::Value(),
                                                    Json::Value(), Json::Value() );
  outOfRange["compatibility"] = 1.5;
  CHECK_FALSE( validateCapabilityCandidate( outOfRange ).empty() );
  CHECK_FALSE( validateCapabilityCandidate( makeCapabilityCandidate( "x", "alien", 0.5,
                                                                     Json::Value(), Json::Value(),
                                                                     Json::Value() ) )
                 .empty() );
}

TEST_CASE( "PreflightResult verdict derivation", "[agent][contracts]" )
{
  Json::Value issues( Json::arrayValue );
  issues.append( makeIssue( "WF_UNKNOWN_OPERATOR", "error", "operator rs:nope missing", false,
                            "step1", Json::Value() ) );
  CHECK( verdictFromIssues( issues ) == "blocked" );

  Json::Value fixable( Json::arrayValue );
  fixable.append( makeIssue( "MAP_MISSING_TITLE", "warning", "no title", true, "",
                             makeRepairSuggestion( "add_title", Json::Value() ) ) );
  CHECK( verdictFromIssues( fixable ) == "fixable" );

  Json::Value clean( Json::arrayValue );
  CHECK( verdictFromIssues( clean ) == "ok" );

  const Json::Value doc = makePreflightResult( "wf-1", "blocked", issues, Json::Value( Json::arrayValue ) );
  CHECK( validatePreflightResult( doc ).empty() );
  CHECK( doc["issues"][0]["code"].asString() == "WF_UNKNOWN_OPERATOR" );
  CHECK( doc["issues"][0]["item_id"].asString() == "step1" );

  // Issue with suggested action and item id round-trips.
  Json::Value withFix( Json::arrayValue );
  withFix.append( makeIssue( "MAP_MISSING_LEGEND", "warning", "no legend", true, "map-1",
                             makeRepairSuggestion( "add_legend", Json::Value() ) ) );
  CHECK( withFix[0]["item_id"].asString() == "map-1" );
  CHECK( withFix[0]["suggested_action"]["action"].asString() == "add_legend" );
}

TEST_CASE( "ExecutionPlan referential integrity", "[agent][contracts]" )
{
  Json::Value steps( Json::arrayValue );
  Json::Value in1( Json::arrayValue );
  Json::Value ref1( Json::objectValue );
  ref1["step"] = "ndvi";
  ref1["port"] = "output";
  in1.append( ref1 );
  steps.append( makeExecutionStep( "ndvi", "rs:spectral_index", Json::Value(), Json::Value() ) );
  steps.append( makeExecutionStep( "stats", "rs:band_math", Json::Value(), in1 ) );

  const Json::Value plan = makeExecutionPlan( "plan-1", steps, Json::Value() );
  CHECK( validateExecutionPlan( plan ).empty() );

  // Broken reference
  Json::Value badRef( Json::objectValue );
  badRef["step"] = "ghost";
  badRef["port"] = "output";
  Json::Value badInputs( Json::arrayValue );
  badInputs.append( badRef );
  steps[1]["inputs"] = badInputs;
  const Json::Value brokenPlan = makeExecutionPlan( "plan-1", steps, Json::Value() );
  CHECK_FALSE( validateExecutionPlan( brokenPlan ).empty() );

  // Duplicate ids
  Json::Value dupSteps( Json::arrayValue );
  dupSteps.append( makeExecutionStep( "a", "rs:x", Json::Value(), Json::Value() ) );
  dupSteps.append( makeExecutionStep( "a", "rs:y", Json::Value(), Json::Value() ) );
  CHECK_FALSE( validateExecutionPlan( makeExecutionPlan( "p", dupSteps, Json::Value() ) ).empty() );
}

TEST_CASE( "ResultAssessment document shape", "[agent][contracts]" )
{
  Json::Value checks( Json::arrayValue );
  checks.append( makeAssessmentCheck( "nodata_ratio", true, "info", "", Json::Value() ) );
  Json::Value details( Json::objectValue );
  details["actual"] = -1.0;
  details["expected_min"] = -1.0;
  details["expected_max"] = 1.0;
  checks.append( makeAssessmentCheck( "value_range", true, "info", "", details ) );

  const Json::Value doc = makeResultAssessment( "asset-12", "pass", checks, Json::Value() );
  CHECK( validateResultAssessment( doc ).empty() );
  REQUIRE( doc["checks"].size() == 2 );
  CHECK( doc["checks"][1]["details"]["expected_max"].asDouble() == Catch::Approx( 1.0 ) );

  Json::Value bad = doc;
  bad["verdict"] = "maybe";
  CHECK_FALSE( validateResultAssessment( bad ).empty() );
}

TEST_CASE( "paginate slices with terminal next_offset", "[agent][contracts]" )
{
  Json::Value items( Json::arrayValue );
  for ( int i = 0; i < 12; ++i )
    items.append( i );

  Json::Value page = paginate( items, 0, 5 );
  CHECK( page["items"].size() == 5 );
  CHECK( page["total"].asInt() == 12 );
  CHECK( page["next_offset"].asInt() == 5 );

  page = paginate( items, 5, 5 );
  CHECK( page["items"].size() == 5 );
  CHECK( page["next_offset"].asInt() == 10 );

  page = paginate( items, 10, 5 );
  CHECK( page["items"].size() == 2 );
  CHECK( page["next_offset"].asInt() == -1 );

  page = paginate( items, 99, 5 );
  CHECK( page["items"].size() == 0 );
  CHECK( page["next_offset"].asInt() == -1 );

  // limit<=0 falls back to the default page size
  page = paginate( items, 0, 0 );
  CHECK( page["items"].size() == 12 ); // default 50 covers all 12
  CHECK( page["next_offset"].asInt() == -1 );
}

TEST_CASE( "serializedSize is bounded-reportable", "[agent][contracts]" )
{
  Json::Value doc = sampleRasterInspect();
  const size_t size = serializedSize( doc );
  CHECK( size > 0 );
  CHECK( size < kMaxToolOutputBytes );
}
