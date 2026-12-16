// src/agent/contracts/spatial_contracts.cpp
#include "spatial_contracts.h"
#include "agent/harness/harness_actions.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>

#include <json/writer.h>

namespace sicnu::agent::contracts {

namespace {

Json::Value stringArray( std::initializer_list<const char *> values )
{
  Json::Value arr( Json::arrayValue );
  for ( const char *v : values )
    arr.append( v );
  return arr;
}

// #2303: the raster-inspect producer carries GDAL metadata verbatim, so a
// per-band wavelength arrives as a string in its declared unit. The adapter
// is the semantic boundary where that string becomes typed numeric evidence.
// Strict full-string parse: trailing junk or empty input is not a number.
bool parseWavelengthValue( const std::string &text, double &out )
{
  const std::string trimmed = [&]()
  {
    std::string t = text;
    const auto first = t.find_first_not_of( " \t" );
    if ( first == std::string::npos )
      return std::string();
    const auto last = t.find_last_not_of( " \t" );
    return t.substr( first, last - first + 1 );
  }();
  if ( trimmed.empty() )
    return false;
  char *end = nullptr;
  out = std::strtod( trimmed.c_str(), &end );
  return end == trimmed.c_str() + trimmed.size() && std::isfinite( out ) && out > 0.0;
}

// Unit normalization identical to canonical_metadata.cpp's table: an
// UNRECOGNIZED unit returns false so the caller leaves the value unset —
// absence stays absence instead of a guessed magnitude.
bool wavelengthUnitFactorNmAdapter( const std::string &unitIn, double &factorNm )
{
  factorNm = 1.0;
  std::string unit = unitIn;
  std::transform( unit.begin(), unit.end(), unit.begin(),
                  []( unsigned char c ) { return static_cast<char>( std::tolower( c ) ); } );
  const auto isMicron = []( const std::string &u )
  { return u == "µm" || u == "μm" || u == "um" || u == "micron" || u == "microns"
           || u == "micrometer" || u == "micrometers"; };
  if ( unit.empty() || unit == "nm" || unit == "nanometer" || unit == "nanometers" )
    factorNm = 1.0;
  else if ( isMicron( unit ) )
    factorNm = 1000.0;
  else if ( unit == "mm" || unit == "millimeter" || unit == "millimeters" )
    factorNm = 1e6;
  else if ( unit == "cm" || unit == "centimeter" || unit == "centimeters" )
    factorNm = 1e7;
  else if ( unit == "m" || unit == "meter" || unit == "meters" )
    factorNm = 1e9;
  else
    return false;
  return true;
}

} // namespace

Json::Value makeEnvelope( const std::string &kind, Json::Value payload )
{
  Json::Value doc( Json::objectValue );
  for ( const auto &key : payload.getMemberNames() )
    doc[key] = payload[key];
  // The envelope's reserved keys are written AFTER the payload copy: a
  // payload carrying its own "kind"/"schema_version" member must never
  // smuggle past the envelope — otherwise the produced document could
  // misreport its kind (or fail checkEnvelope downstream) instead of the
  // conflict being dropped at construction.
  doc["schema_version"] = kContractsSchemaVersion;
  doc["kind"] = kind;
  return doc;
}

std::string checkEnvelope( const Json::Value &doc, const std::string &expectedKind )
{
  if ( !doc.isObject() )
    return "document must be a JSON object";
  if ( !doc.isMember( "schema_version" ) || !doc["schema_version"].isString() )
    return "missing string field 'schema_version'";
  if ( doc["schema_version"].asString() != kContractsSchemaVersion )
    return "unsupported schema_version '" + doc["schema_version"].asString() + "'";
  if ( !doc.isMember( "kind" ) || !doc["kind"].isString() )
    return "missing string field 'kind'";
  if ( !expectedKind.empty() && doc["kind"].asString() != expectedKind )
    return "expected kind '" + expectedKind + "', got '" + doc["kind"].asString() + "'";
  return std::string();
}

// ---------------------------------------------------------------------------
// DatasetUnderstanding
// ---------------------------------------------------------------------------

/// Harness 8.0 (typed context 2.0): band roles that carry quality/mask
/// semantics rather than spectral content. Roles are the SICNU_BAND_ROLE
/// vocabulary written by the import/qa operators (e.g. rs:qa_mask).
/// X-AG-06-F02 (#2317): THE single mask-role vocabulary — workflow_facts used
/// to carry a second copy differing only in case handling; both readers now
/// share this one, case-insensitively (the producers write lowercase by
/// convention, so the only behavioral delta is robustness).
bool isMaskRole( const std::string &role )
{
  // scene_classification included (X-AG-06-F02): an SCL layer is not spectral
  // content — it is mask-derivation evidence (sicnu::data::BandRole canonical
  // vocabulary agrees), and preflight masking decisions depend on seeing it.
  static const char *kMaskRoles[] = { "mask", "qa", "quality", "cloud", "cloud_mask",
                                      "cloud_and_shadow", "cloud_shadow", "snow", "validity",
                                      "scene_classification" };
  std::string loweredRole = role;
  for ( char &c : loweredRole )
    c = static_cast<char>( std::tolower( static_cast<unsigned char>( c ) ) );
  for ( const char *maskRole : kMaskRoles )
    if ( loweredRole == maskRole )
      return true;
  return false;
}


// Harness 9.0 (typed context 3.0): per-slot fact status — "known" (declared
// by the file/inspection), "assumed" (heuristic inference, e.g. modality —
// stamped by the caller), "unknown" (absent). Consumers can now tell an
// honest unknown apart from a verified fact without comparing to sentinel
// values. The status map is bounded to the named slots.
void attachFactStatus( Json::Value &body )
{
  static const char *kSlots[] = {
    "source_kind", "path", "driver", "size", "pixel_size", "extent", "crs",
    "band_roles", "band_count", "radiometric_state", "sensor", "product_type",
    "product_id", "processing_level", "acquisition_time", "nodata",
    "quality_masks", "product_metadata", "feature_count", "geometry_type",
    "fields",
  };
  // Harness 9.0 review fix: several slots are inserted unconditionally (a
  // failed lookup stores a null member) and band_roles can carry empty
  // strings when role resolution failed — those are UNKNOWN facts, and
  // stamping them "known" would make the honesty contract lie exactly for
  // the under-described datasets it exists for.
  const auto knownFact = []( const Json::Value &value ) {
    if ( value.isNull() )
      return false;
    if ( value.isString() && value.asString().empty() )
      return false;
    if ( ( value.isArray() || value.isObject() ) && value.empty() )
      return false;
    if ( value.isArray() )
    {
      for ( const Json::Value &entry : value )
        if ( !( entry.isString() && entry.asString().empty() ) )
          return true;
      return false; // array of only empty strings
    }
    return true;
  };
  Json::Value status( Json::objectValue );
  for ( const char *slot : kSlots )
    status[slot] = ( body.isMember( slot ) && knownFact( body[slot] ) ) ? "known" : "unknown";
  body["fact_status"] = status;
}

Json::Value datasetUnderstandingFromRasterInspect( const Json::Value &rasterInspect )
{
  Json::Value body( Json::objectValue );
  body["source_kind"] = "raster";
  body["path"] = rasterInspect.get( "path", "" );
  body["driver"] = rasterInspect.get( "driver", "" );
  body["size"] = rasterInspect.get( "size", Json::Value( Json::objectValue ) );
  body["pixel_size"] = rasterInspect.get( "pixelSize", Json::Value() );
  body["extent"] = rasterInspect.get( "extent", Json::Value() );
  body["crs"] = rasterInspect.get( "crs", Json::Value() );

  // Band roles in band order — the field algorithms actually dispatch on.
  Json::Value bandRoles( Json::arrayValue );
  if ( rasterInspect.isMember( "bands" ) && rasterInspect["bands"].isArray() )
  {
    for ( const auto &band : rasterInspect["bands"] )
      bandRoles.append( band.get( "role", "" ) );
  }
  body["band_roles"] = bandRoles;
  body["band_count"] = static_cast<Json::Int>( bandRoles.size() );

  // #2303: per-band wavelength evidence. The producer writes GDAL metadata
  // verbatim (strings); every downstream reader (band_facts, the c6/c7
  // wavelength windows, band-scope probes) only accepts numerics, so the
  // string form never reached them and role-less spectral data was falsely
  // reported as kBandRoleUnresolved. Normalize once here — values in nm,
  // units pinned to "nm" so the readers' own unit conversion is a no-op —
  // and mirror the typed wavelengths_nm slot declared in workflow_ir.
  //
  // Shape canon (post-#2317 convergence): the per-band entries are the
  // CANONICAL spelling — band_facts extracts every wavelength fact from
  // them, and no other layer parses either shape. wavelengths_nm is a
  // derived projection kept because the fact-merge machinery tracks
  // per-key provenance at key granularity (its presence is what lets the
  // c7 declared-vs-observed severity distinction work); removing it would
  // degrade incompatible-wavelength findings from fail to warn. Consumers
  // must never parse wavelengths_nm content directly — extend BandFacts.
  if ( rasterInspect.isMember( "bands" ) && rasterInspect["bands"].isArray() )
  {
    Json::Value bands( Json::arrayValue );
    Json::Value wavelengthsNm( Json::arrayValue );
    for ( const auto &band : rasterInspect["bands"] )
    {
      if ( !band.isObject() )
        continue;
      Json::Value entry( Json::objectValue );
      entry["index"] = band.get( "index", static_cast<int>( bands.size() ) );
      const Json::Value role = band.get( "role", Json::Value() );
      if ( role.isString() && !role.asString().empty() )
        entry["role"] = role;
      const Json::Value wavelength = band.get( "wavelength", Json::Value() );
      double value = 0.0;
      double factorNm = 1.0;
      bool parseable = false;
      if ( wavelength.isNumeric() )
      {
        value = wavelength.asDouble();
        parseable = std::isfinite( value ) && value > 0.0;
      }
      else if ( wavelength.isString() )
      {
        parseable = parseWavelengthValue( wavelength.asString(), value );
      }
      if ( parseable )
      {
        const Json::Value units = band.get( "wavelengthUnits", Json::Value() );
        const bool unitKnown =
          !units.isString() || wavelengthUnitFactorNmAdapter( units.asString(), factorNm );
        if ( unitKnown )
        {
          const double nm = value * factorNm;
          entry["wavelength"] = nm;
          entry["wavelengthUnits"] = "nm";
          Json::Value center( Json::objectValue );
          center["band"] = entry["index"];
          center["center"] = nm;
          wavelengthsNm.append( center );
        }
      }
      bands.append( entry );
    }
    if ( !bands.empty() )
      body["bands"] = bands;
    if ( !wavelengthsNm.empty() )
      body["wavelengths_nm"] = wavelengthsNm;
  }

  // Harness 8.0 typed context 2.0: each product fact gets its own typed slot.
  // The 7.0 builder folded all SICNU_* keys into "radiometric_state" — the
  // last present key won, so a scene with both spacecraft and acquisition
  // date reported the date as its radiometric state.
  if ( rasterInspect.isMember( "SICNU_RADIOMETRIC_STATE" ) )
    body["radiometric_state"] = rasterInspect["SICNU_RADIOMETRIC_STATE"];
  if ( rasterInspect.isMember( "SICNU_SPACECRAFT" ) )
    body["sensor"] = rasterInspect["SICNU_SPACECRAFT"];
  if ( rasterInspect.isMember( "SICNU_PRODUCT_TYPE" ) )
    body["product_type"] = rasterInspect["SICNU_PRODUCT_TYPE"];
  if ( rasterInspect.isMember( "SICNU_PRODUCT_ID" ) )
    body["product_id"] = rasterInspect["SICNU_PRODUCT_ID"];
  if ( rasterInspect.isMember( "SICNU_PROCESSING_LEVEL" ) )
    body["processing_level"] = rasterInspect["SICNU_PROCESSING_LEVEL"];
  if ( rasterInspect.isMember( "SICNU_ACQUISITION_DATE" ) )
    body["acquisition_time"] = rasterInspect["SICNU_ACQUISITION_DATE"];

  // Bounded passthrough of every dataset-level SICNU_* fact the inspect
  // reported (orbit/geometry metadata ride here automatically as importers
  // add them); named slots above stay the dispatch surface.
  Json::Value productMetadata( Json::objectValue );
  for ( const std::string &key : rasterInspect.getMemberNames() )
    if ( key.rfind( "SICNU_", 0 ) == 0 )
      productMetadata[key] = rasterInspect[key];
  if ( !productMetadata.empty() )
    body["product_metadata"] = productMetadata;

  // NoData per band (sparse — only bands that declare a sentinel).
  Json::Value nodata( Json::arrayValue );
  Json::Value maskBands( Json::arrayValue );
  if ( rasterInspect.isMember( "bands" ) && rasterInspect["bands"].isArray() )
  {
    for ( const auto &band : rasterInspect["bands"] )
    {
      if ( band.isMember( "nodata" ) )
      {
        Json::Value entry( Json::objectValue );
        entry["band"] = band.get( "index", 0 );
        entry["nodata"] = band["nodata"];
        nodata.append( entry );
      }
      if ( band.isMember( "role" ) && band["role"].isString() &&
           isMaskRole( band["role"].asString() ) )
      {
        Json::Value entry( Json::objectValue );
        entry["band"] = band.get( "index", 0 );
        entry["role"] = band["role"];
        maskBands.append( entry );
      }
    }
  }
  if ( !nodata.empty() )
    body["nodata"] = nodata;
  if ( !maskBands.empty() )
    body["quality_masks"] = maskBands;

  attachFactStatus( body );
  return makeEnvelope( "dataset_understanding", std::move( body ) );
}

Json::Value datasetUnderstandingFromVectorInspect( const Json::Value &vectorInspect )
{
  Json::Value body( Json::objectValue );
  body["source_kind"] = "vector";
  body["path"] = vectorInspect.get( "path", "" );
  // swarm-review AG-C-1: vector_inspect reports crs/featureCount/geometryType/
  // fields per layer under "layers[i]" (vector_inspect_tool.cpp), never at the
  // top level — reading the root keys left every vector fact "unknown" and
  // cached that into the ContextLedger. Adapt the first layer; multi-layer
  // sources disclose layer_count so consumers know the scalar slots describe
  // layer 0 only (aggregating heterogeneous geometry types would lie).
  const Json::Value layers = vectorInspect.get( "layers", Json::Value( Json::arrayValue ) );
  if ( layers.isArray() && !layers.empty() && layers[0].isObject() )
  {
    const Json::Value &layer = layers[0];
    body["crs"] = layer.get( "crs", Json::Value() );
    // vector_inspect uses the string "unknown" as a display convenience when
    // a cheap count is unavailable. DatasetUnderstanding/workflow facts type
    // feature_count as numeric, so that display sentinel must remain absent —
    // absence is what fact_status projects as an honest unknown.
    if ( layer.isMember( "featureCount" ) && layer["featureCount"].isNumeric() )
      body["feature_count"] = layer["featureCount"];
    body["geometry_type"] = layer.get( "geometryType", Json::Value() );
    if ( layer.isMember( "fields" ) )
      body["fields"] = layer["fields"];
    if ( layer.isMember( "extent" ) )
      body["extent"] = layer["extent"];
  }
  const Json::Int64 layerCount = vectorInspect.isMember( "layerCount" ) &&
                                         vectorInspect["layerCount"].isInt64()
                                       ? vectorInspect["layerCount"].asInt64()
                                       : static_cast<Json::Int64>( layers.size() );
  if ( layerCount > 0 )
    body["layer_count"] = layerCount;

  attachFactStatus( body );
  return makeEnvelope( "dataset_understanding", std::move( body ) );
}

std::vector<std::string> validateDatasetUnderstanding( const Json::Value &doc )
{
  std::vector<std::string> problems;
  const std::string env = checkEnvelope( doc, "dataset_understanding" );
  if ( !env.empty() )
  {
    problems.push_back( env );
    return problems;
  }
  if ( !doc.isMember( "source_kind" ) || !doc["source_kind"].isString() )
    problems.push_back( "missing string field 'source_kind'" );
  if ( !doc.isMember( "path" ) || !doc["path"].isString() || doc["path"].asString().empty() )
    problems.push_back( "missing string field 'path'" );
  if ( doc.isMember( "band_roles" ) && !doc["band_roles"].isArray() )
    problems.push_back( "'band_roles' must be an array" );
  // Harness 8.0 typed context 2.0 slots (all optional; shape-checked when
  // present so downstream consumers can rely on the envelope).
  if ( doc.isMember( "nodata" ) && !doc["nodata"].isArray() )
    problems.push_back( "'nodata' must be an array" );
  if ( doc.isMember( "quality_masks" ) && !doc["quality_masks"].isArray() )
    problems.push_back( "'quality_masks' must be an array" );
  if ( doc.isMember( "product_metadata" ) && !doc["product_metadata"].isObject() )
    problems.push_back( "'product_metadata' must be an object" );
  for ( const char *key : { "sensor", "product_type", "product_id", "processing_level",
                            "acquisition_time", "radiometric_state" } )
    if ( doc.isMember( key ) && !doc[key].isString() )
      problems.push_back( std::string( "'" ) + key + "' must be a string" );
  return problems;
}

// ---------------------------------------------------------------------------
// CapabilityCandidate
// ---------------------------------------------------------------------------

Json::Value makeCostEstimate( const std::string &costClass, Json::Int estimatedRamMb,
                              Json::Int estimatedSeconds, bool gpuAccelerated,
                              bool largeRasterSafe )
{
  Json::Value cost( Json::objectValue );
  cost["cost_class"] = costClass;
  if ( estimatedRamMb > 0 )
    cost["estimated_ram_mb"] = estimatedRamMb;
  if ( estimatedSeconds > 0 )
    cost["estimated_seconds"] = estimatedSeconds;
  cost["gpu_accelerated"] = gpuAccelerated;
  cost["large_raster_safe"] = largeRasterSafe;
  return cost;
}

Json::Value makeCapabilityCandidate( const std::string &candidateId, const std::string &kind,
                                     double compatibility, Json::Value reasons,
                                     Json::Value warnings, Json::Value estimatedCost )
{
  Json::Value c( Json::objectValue );
  c["candidate"] = candidateId;
  c["kind"] = kind;
  // Non-finite input is not a score at all: NaN fed through the min/max
  // clamp came out as 1.0 — a perfect match — the worst direction for a
  // ranking score to fail. Clamp finite values into [0,1]; anything else
  // scores 0.
  c["compatibility"] =
    std::isfinite( compatibility ) ? std::max( 0.0, std::min( 1.0, compatibility ) ) : 0.0;
  c["reasons"] = reasons.isArray() ? reasons : Json::Value( Json::arrayValue );
  c["warnings"] = warnings.isArray() ? warnings : Json::Value( Json::arrayValue );
  c["estimated_cost"] = estimatedCost.isObject() ? estimatedCost : Json::Value( Json::objectValue );
  return c;
}

std::vector<std::string> validateCapabilityCandidate( const Json::Value &candidate )
{
  std::vector<std::string> problems;
  if ( !candidate.isObject() )
  {
    problems.push_back( "candidate must be an object" );
    return problems;
  }
  if ( !candidate.isMember( "candidate" ) || !candidate["candidate"].isString() ||
       candidate["candidate"].asString().empty() )
    problems.push_back( "missing string field 'candidate'" );
  if ( !candidate.isMember( "kind" ) || !candidate["kind"].isString() )
    problems.push_back( "missing string field 'kind'" );
  else if ( candidate["kind"].asString() != "algorithm" && candidate["kind"].asString() != "model" )
    problems.push_back( "'kind' must be 'algorithm' or 'model'" );
  // NaN passes both range comparisons, so finiteness is checked explicitly —
  // a non-finite score is invalid, never a perfect match.
  if ( !candidate.isMember( "compatibility" ) || !candidate["compatibility"].isNumeric() )
    problems.push_back( "missing numeric field 'compatibility'" );
  else if ( !std::isfinite( candidate["compatibility"].asDouble() ) ||
            candidate["compatibility"].asDouble() < 0.0 ||
            candidate["compatibility"].asDouble() > 1.0 )
    problems.push_back( "'compatibility' must be within [0,1]" );
  for ( const char *key : { "reasons", "warnings" } )
    if ( candidate.isMember( key ) && !candidate[key].isArray() )
      problems.push_back( std::string( "'" ) + key + "' must be an array" );
  return problems;
}

// ---------------------------------------------------------------------------
// PreflightResult
// ---------------------------------------------------------------------------

Json::Value makeRepairSuggestion( const std::string &action, Json::Value arguments )
{
  // Harness 9.0 (#881 review): the contracts layer shares ONE action
  // vocabulary with the harness — every suggested action resolves through
  // the closed table, whatever layer constructs it. (Same library; the
  // header carries no harness types, so layering stays include-clean.)
  return sicnu::agent::harness::resolvedSuggestedAction( action,
                                                         std::move( arguments ) );
}

Json::Value makeIssue( const std::string &code, const std::string &severity,
                       const std::string &message, bool repairable,
                       const std::string &itemId, Json::Value suggestedAction )
{
  Json::Value issue( Json::objectValue );
  issue["code"] = code;
  issue["severity"] = severity; // "error" | "warning" | "info"
  issue["message"] = message;
  issue["repairable"] = repairable;
  if ( !itemId.empty() )
    issue["item_id"] = itemId;
  if ( suggestedAction.isObject() && suggestedAction.isMember( "action" ) )
    issue["suggested_action"] = suggestedAction;
  return issue;
}

std::string verdictFromIssues( const Json::Value &issues )
{
  bool blocking = false;
  bool repairable = false;
  if ( issues.isArray() )
  {
    for ( const auto &issue : issues )
    {
      const std::string severity = issue.get( "severity", "" ).asString();
      if ( severity == "error" )
        blocking = true;
      else if ( issue.get( "repairable", false ).asBool() )
        repairable = true;
    }
  }
  if ( blocking )
    return "blocked";
  if ( repairable )
    return "fixable";
  return "ok";
}

Json::Value makePreflightResult( const std::string &subject, const std::string &verdict,
                                 Json::Value issues, Json::Value checks )
{
  Json::Value body( Json::objectValue );
  body["subject"] = subject;
  body["verdict"] = verdict;
  body["issues"] = issues.isArray() ? issues : Json::Value( Json::arrayValue );
  body["checks"] = checks.isArray() ? checks : Json::Value( Json::arrayValue );
  return makeEnvelope( "preflight_result", std::move( body ) );
}

std::vector<std::string> validatePreflightResult( const Json::Value &doc )
{
  std::vector<std::string> problems;
  const std::string env = checkEnvelope( doc, "preflight_result" );
  if ( !env.empty() )
  {
    problems.push_back( env );
    return problems;
  }
  if ( !doc.isMember( "verdict" ) || !doc["verdict"].isString() )
    problems.push_back( "missing string field 'verdict'" );
  else
  {
    const std::string v = doc["verdict"].asString();
    if ( v != "ok" && v != "fixable" && v != "blocked" )
      problems.push_back( "'verdict' must be ok|fixable|blocked" );
  }
  if ( !doc.isMember( "subject" ) || !doc["subject"].isString() )
    problems.push_back( "missing string field 'subject'" );
  if ( doc.isMember( "issues" ) && doc["issues"].isArray() )
  {
    for ( const auto &issue : doc["issues"] )
    {
      if ( !issue.isObject() || !issue.isMember( "code" ) || !issue.isMember( "severity" ) ||
           !issue.isMember( "message" ) )
      {
        problems.push_back( "each issue needs code/severity/message" );
        break;
      }
    }
  }
  return problems;
}

// ---------------------------------------------------------------------------
// ExecutionPlan
// ---------------------------------------------------------------------------

Json::Value makeExecutionStep( const std::string &stepId, const std::string &operatorId,
                               Json::Value params, Json::Value inputs )
{
  Json::Value step( Json::objectValue );
  step["id"] = stepId;
  step["operator_id"] = operatorId;
  step["params"] = params.isObject() ? params : Json::Value( Json::objectValue );
  step["inputs"] = inputs.isArray() ? inputs : Json::Value( Json::arrayValue );
  return step;
}

Json::Value makeExecutionPlan( const std::string &planId, Json::Value steps, Json::Value estimates )
{
  Json::Value body( Json::objectValue );
  body["plan_id"] = planId;
  body["steps"] = steps.isArray() ? steps : Json::Value( Json::arrayValue );
  body["estimates"] = estimates.isObject() ? estimates : Json::Value( Json::objectValue );
  return makeEnvelope( "execution_plan", std::move( body ) );
}

std::vector<std::string> validateExecutionPlan( const Json::Value &doc )
{
  std::vector<std::string> problems;
  const std::string env = checkEnvelope( doc, "execution_plan" );
  if ( !env.empty() )
  {
    problems.push_back( env );
    return problems;
  }
  if ( !doc.isMember( "steps" ) || !doc["steps"].isArray() )
  {
    problems.push_back( "missing array field 'steps'" );
    return problems;
  }
  // #2315 AG-03-F04: this validator's contract is "return problems" — a
  // wrong-typed id/operator_id/step is itself the problem to report, never
  // a thrown LogicError.
  std::vector<std::string> ids;
  for ( const auto &step : doc["steps"] )
  {
    if ( !step.isObject() || !step.isMember( "id" ) || !step.isMember( "operator_id" ) )
    {
      problems.push_back( "each step needs id/operator_id" );
      return problems;
    }
    if ( !step["id"].isString() || !step["operator_id"].isString() )
    {
      problems.push_back( "step id/operator_id must be strings" );
      return problems;
    }
    ids.push_back( step["id"].asString() );
  }
  // Unique step ids.
  for ( size_t i = 0; i < ids.size(); ++i )
    for ( size_t j = i + 1; j < ids.size(); ++j )
      if ( ids[i] == ids[j] )
        problems.push_back( "duplicate step id '" + ids[i] + "'" );
  // Referential integrity of inputs.
  for ( const auto &step : doc["steps"] )
  {
    if ( !step.isMember( "inputs" ) || !step["inputs"].isArray() )
      continue;
    for ( const auto &input : step["inputs"] )
    {
      if ( !input.isObject() )
        continue;
      if ( input.isMember( "step" ) && !input["step"].isString() )
      {
        problems.push_back( "input.step must be a string" );
        continue;
      }
      const std::string from = input.get( "step", "" ).asString();
      bool found = false;
      for ( const auto &id : ids )
        found = found || id == from;
      if ( !found )
        problems.push_back( "step '" + step["id"].asString() + "' references unknown step '" +
                            from + "'" );
    }
  }
  return problems;
}

// ---------------------------------------------------------------------------
// ResultAssessment
// ---------------------------------------------------------------------------

Json::Value makeAssessmentCheck( const std::string &check, bool passed,
                                 const std::string &severity, const std::string &code,
                                 Json::Value details )
{
  Json::Value c( Json::objectValue );
  c["check"] = check;
  c["passed"] = passed;
  c["severity"] = severity; // "info" when passed; "warning"/"error" allowed when failed
  c["code"] = code;
  c["details"] = details.isObject() ? details : Json::Value( Json::objectValue );
  return c;
}

Json::Value makeResultAssessment( const std::string &target, const std::string &verdict,
                                  Json::Value checks, Json::Value provenance )
{
  Json::Value body( Json::objectValue );
  body["target"] = target;
  body["verdict"] = verdict; // "pass" | "warn" | "fail"
  body["checks"] = checks.isArray() ? checks : Json::Value( Json::arrayValue );
  body["provenance"] = provenance.isObject() ? provenance : Json::Value( Json::objectValue );
  return makeEnvelope( "result_assessment", std::move( body ) );
}

std::vector<std::string> validateResultAssessment( const Json::Value &doc )
{
  std::vector<std::string> problems;
  const std::string env = checkEnvelope( doc, "result_assessment" );
  if ( !env.empty() )
  {
    problems.push_back( env );
    return problems;
  }
  if ( !doc.isMember( "target" ) || !doc["target"].isString() )
    problems.push_back( "missing string field 'target'" );
  if ( !doc.isMember( "verdict" ) || !doc["verdict"].isString() )
    problems.push_back( "missing string field 'verdict'" );
  else
  {
    const std::string v = doc["verdict"].asString();
    if ( v != "pass" && v != "warn" && v != "fail" )
      problems.push_back( "'verdict' must be pass|warn|fail" );
  }
  if ( doc.isMember( "checks" ) && doc["checks"].isArray() )
  {
    for ( const auto &check : doc["checks"] )
    {
      if ( !check.isObject() || !check.isMember( "check" ) || !check.isMember( "passed" ) )
      {
        problems.push_back( "each check needs check/passed" );
        break;
      }
    }
  }
  return problems;
}

// ---------------------------------------------------------------------------
// Bounded-output helpers
// ---------------------------------------------------------------------------

Json::Value paginate( const Json::Value &items, int offset, int limit )
{
  const int total = items.isArray() ? static_cast<int>( items.size() ) : 0;
  if ( limit <= 0 )
    limit = 50;
  if ( offset < 0 )
    offset = 0;

  Json::Value page( Json::objectValue );
  Json::Value slice( Json::arrayValue );
  // offset + limit can overflow int (both are caller-controlled, e.g.
  // limit == INT_MAX): widening to 64-bit keeps the sum exact; the result
  // is clamped to total, which always fits int.
  const int end = static_cast<int>(
    std::min<int64_t>( total, static_cast<int64_t>( offset ) + static_cast<int64_t>( limit ) ) );
  for ( int i = offset; i < end; ++i )
    slice.append( items[i] );
  page["items"] = slice;
  page["total"] = total;
  page["offset"] = offset;
  page["next_offset"] = ( end < total ) ? end : -1;
  return page;
}

size_t serializedSize( const Json::Value &doc )
{
  Json::StreamWriterBuilder builder;
  builder["indentation"] = "";
  builder["commentStyle"] = "None";
  return Json::writeString( builder, doc ).size();
}

} // namespace sicnu::agent::contracts
