// src/agent/harness/harness_error.cpp
#include "harness_error.h"

#include "harness_actions.h"
#include "sdk/exprs/exit_codes.h"

#include <cctype>
#include <string_view>
#include <utility>

namespace sicnu::agent::harness {

namespace {

struct CodeInfo {
  const char *category;
  RetryClass retryClass;
};

/// The authoritative code table. A code must be added here before producers
/// may emit it — `isKnownErrorCode` enforces the closed vocabulary, and
/// `allErrorCodes` derives listing surfaces from this one copy.
constexpr struct Entry {
    const char *code;
    CodeInfo info;
} kEntries[] = {
    // Mission-mandated codes.
    { "DATASET_NOT_FOUND",       { "validation", RetryClass::None } },
    { "BAND_ROLE_UNRESOLVED",    { "validation", RetryClass::None } },
    { "CRS_MISMATCH",            { "validation", RetryClass::None } },
    { "GRID_MISMATCH",           { "validation", RetryClass::None } },
    { "INVALID_RADIOMETRY",      { "validation", RetryClass::None } },
    { "INSUFFICIENT_MEMORY",     { "environment", RetryClass::Manual } },
    { "MODEL_INCOMPATIBLE",      { "validation", RetryClass::None } },
    { "MODEL_NOT_READY",         { "environment", RetryClass::Manual } },
    { "EXECUTION_FAILED",        { "runtime", RetryClass::Manual } },
    { "CANCELLED",               { "runtime", RetryClass::None } },
    { "OUTPUT_INVALID",          { "runtime", RetryClass::None } },
    { "MAP_PREFLIGHT_FAILED",    { "validation", RetryClass::None } },
    // Harness-internal codes (same style, same table).
    { "PREFLIGHT_BLOCKED",       { "validation", RetryClass::None } },
    { "ENTITY_AMBIGUOUS",        { "validation", RetryClass::None } },
    { "INTENT_AMBIGUOUS",        { "validation", RetryClass::None } },
    { "INVALID_PLAN",            { "validation", RetryClass::None } },
    { "INVALID_PARAMETER",       { "validation", RetryClass::None } },
    { "TRANSIENT_FAILURE",       { "io", RetryClass::Transient } },
    { "IO_ERROR",                { "io", RetryClass::Transient } },
    { "PATH_OUTSIDE_WORKSPACE",  { "validation", RetryClass::None } },
    { "WORKFLOW_NOT_FOUND",      { "validation", RetryClass::None } },
    { "TOOL_NOT_FOUND",          { "validation", RetryClass::None } },
    { "TIME_ORDER_INVALID",      { "validation", RetryClass::None } },
    { "MODALITY_MISMATCH",       { "validation", RetryClass::None } },
    { "POLARIZATION_MISMATCH",   { "validation", RetryClass::None } },
    { "CALIBRATION_MISMATCH",    { "validation", RetryClass::None } },
    { "TRAINING_INVALID",        { "validation", RetryClass::None } },
    { "NOT_SUPPORTED",           { "runtime", RetryClass::None } },
    // Harness 8.0: pinned identity (dataset/model/split) vs resolved entity.
    { "IDENTITY_MISMATCH",       { "validation", RetryClass::None } },
    // D9: the lab teaching constraint refused an artifact-producing action.
    { "TEACHING_REFUSAL",        { "validation", RetryClass::None } },
    // Advanced SAR / PolSAR / InSAR 10.0 (append-only).
    { "COMPLEX_BANDS_REQUIRED",  { "validation", RetryClass::None } },
    { "ACQUISITION_DATES_MISSING", { "validation", RetryClass::None } },
    { "DATES_NOT_ASCENDING",     { "validation", RetryClass::None } },
    { "UNWRAP_PROVIDER_UNAVAILABLE", { "environment", RetryClass::Manual } },
    // Compiler 10.0 (ADR 0149): workflow-compiler static-analysis codes.
    { "WAVELENGTH_INCOMPATIBLE", { "validation", RetryClass::None } },
    { "TEMPORAL_MISALIGNMENT",   { "validation", RetryClass::None } },
    { "CATEGORICAL_MISMATCH",    { "validation", RetryClass::None } },
    { "RESOURCE_OVER_BUDGET",    { "validation", RetryClass::None } },
    { "OUTPUT_PATH_COLLISION",   { "validation", RetryClass::None } },
    { "NONDETERMINISTIC_CHAIN",  { "validation", RetryClass::None } },
    { "FACT_CONFLICT",           { "validation", RetryClass::None } },
    // Advanced InSAR 11.0 (append-only): pair truth, DEM/orbit topographic
    // phase, local co-registration, external unwrap providers, pair
    // networks, small-baseline network inversion.
    { "GRID_CRS_MISSING",        { "validation", RetryClass::None } },
    { "DEM_CRS_MISMATCH",        { "validation", RetryClass::None } },
    { "SCENE_TRUTH_INVALID",     { "validation", RetryClass::None } },
    { "ORBIT_SEGMENT_INVALID",   { "validation", RetryClass::None } },
    { "ORBIT_EPOCH_MISMATCH",    { "validation", RetryClass::None } },
    // (R26) WAVELENGTH_INCOMPATIBLE is already registered by the Compiler
    // 10.0 block above — the InSAR 11.0 duplicate is dropped; a re-added
    // duplicate key in this brace-init would silently keep the first entry.
    // (swarm-review AG-H-4: the same duplicate allErrorCodes() emitted twice.)
    { "BASELINE_NO_ZERO_DOPPLER_MASTER", { "validation", RetryClass::None } },
    { "BASELINE_NO_ZERO_DOPPLER_SLAVE",  { "validation", RetryClass::None } },
    { "BASELINE_STATE_INTERPOLATION_FAILED", { "runtime", RetryClass::Manual } },
    { "DEM_GRID_UNSUPPORTED",    { "validation", RetryClass::None } },
    { "DEM_EXTENT_INSUFFICIENT", { "validation", RetryClass::None } },
    { "TOPO_PHASE_METADATA_MISSING", { "validation", RetryClass::None } },
    { "TOPO_PHASE_ORBIT_COVERAGE",   { "validation", RetryClass::None } },
    { "COREGISTRATION_FAILED",   { "validation", RetryClass::None } },
    { "PAIR_GRAPH_DISCONNECTED", { "validation", RetryClass::None } },
    { "UNWRAP_PROVIDER_FAILED",  { "environment", RetryClass::Manual } },
    { "UNWRAP_PROVIDER_TIMEOUT", { "environment", RetryClass::Manual } },
    { "UNWRAP_PROVIDER_INVALID_OUTPUT", { "runtime", RetryClass::None } },
    { "NETWORK_INVERSION_PATTERN_BLOWUP", { "validation", RetryClass::None } },
    { "NETWORK_INVERSION_RANK_DEFICIENT", { "validation", RetryClass::None } },
    { "NETWORK_INVERSION_PAIR_LIMIT",  { "validation", RetryClass::None } },
    { "NETWORK_INVERSION_EPOCH_LIMIT", { "validation", RetryClass::None } },
    // Compiler & Grounding 11.0: fact model 2.0 / analysis 2.0 (append-only).
    { "TEMPORAL_CALENDAR_CONFLICT", { "validation", RetryClass::None } },
    { "NUMERIC_DOMAIN_CHAIN",    { "validation", RetryClass::None } },
    { "BAND_IDENTITY_MISMATCH",  { "validation", RetryClass::None } },
    { "OUTPUT_IDENTITY_MISMATCH", { "validation", RetryClass::None } },
    // RS14-12 teaching autonomy ladder (append-only): policy-gate refusals.
    // AUTONOMY_ALLOWED is a decision, not an error, so it is not listed.
    { "AUTONOMY_UNKNOWN_CAPABILITY", { "validation", RetryClass::None } },
    { "AUTONOMY_LEVEL_TOO_LOW", { "validation", RetryClass::None } },
    { "AUTONOMY_DOWNGRADED",    { "validation", RetryClass::None } },
    { "AUTONOMY_MODE_CEILING",  { "validation", RetryClass::None } },
    { "AUTONOMY_COURSE_CAP",    { "validation", RetryClass::None } },
    { "AUTONOMY_OVERRIDE_DENIED", { "validation", RetryClass::None } },
    { "AUTONOMY_LAB_STUDENT_EXECUTION", { "validation", RetryClass::None } },
    { "AUTONOMY_AGENT_MODE_REQUIRED", { "validation", RetryClass::None } },
};
constexpr const Entry *kEntriesEnd = kEntries + sizeof( kEntries ) / sizeof( kEntries[0] );

/// swarm-review AG-H-4: the table must stay duplicate-free — allErrorCodes()
/// derives listing surfaces from this one copy, so a repeated code surfaces
/// twice to clients (WAVELENGTH_INCOMPATIBLE was listed in two sections).
/// Compile-time uniqueness guard over the whole table.
constexpr bool entriesHaveUniqueCodes()
{
  for ( const Entry *a = kEntries; a != kEntriesEnd; ++a )
    for ( const Entry *b = a + 1; b != kEntriesEnd; ++b )
    {
      const char *x = a->code;
      const char *y = b->code;
      while ( *x != '\0' && *x == *y )
      {
        ++x;
        ++y;
      }
      if ( *x == *y )
        return false; // both strings ended together — same code
    }
  return true;
}
static_assert( entriesHaveUniqueCodes(), "harness error code table has duplicate codes" );

const CodeInfo *codeInfo( const std::string &code )
{
  for ( const Entry *it = kEntries; it != kEntriesEnd; ++it )
  {
    if ( code == it->code )
      return &it->info;
  }
  return nullptr;
}

} // namespace

std::string errorCategoryForCode( const std::string &code )
{
  if ( const CodeInfo *info = codeInfo( code ) )
    return info->category;
  return "runtime";
}

RetryClass retryClassForCode( const std::string &code )
{
  if ( const CodeInfo *info = codeInfo( code ) )
    return info->retryClass;
  return RetryClass::Manual;
}

const char *retryClassToString( RetryClass retryClass )
{
  switch ( retryClass )
  {
    case RetryClass::None:
      return "none";
    case RetryClass::Manual:
      return "manual";
    case RetryClass::Transient:
      return "transient";
  }
  return "manual";
}

bool isKnownErrorCode( const std::string &code )
{
  return codeInfo( code ) != nullptr;
}

std::vector<std::string> allErrorCodes()
{
  std::vector<std::string> codes;
  codes.reserve( static_cast<size_t>( kEntriesEnd - kEntries ) );
  for ( const Entry *it = kEntries; it != kEntriesEnd; ++it )
    codes.push_back( it->code );
  return codes;
}

Json::Value suggestedAction( const std::string &action, Json::Value arguments )
{
  // Harness 9.0 (#881): every suggested action resolves through the closed
  // action vocabulary — the returned document carries the registered tool
  // id and/or workbench command a dispatcher can actually invoke.
  return resolvedSuggestedAction( action, std::move( arguments ) );
}

Json::Value HarnessError::toJson() const
{
  Json::Value v( Json::objectValue );
  v["code"] = code;
  v["summary"] = summary;
  v["details"] = details.isNull() ? Json::Value( Json::objectValue ) : details;
  v["recoverable"] = recoverable;
  v["suggested_actions"] = suggestedActions.isNull() ? Json::Value( Json::arrayValue )
                                                     : suggestedActions;
  v["category"] = errorCategoryForCode( code );
  v["retry_class"] = retryClassToString( retryClassForCode( code ) );
  return v;
}

HarnessError HarnessError::make( const std::string &code, const std::string &summary )
{
  HarnessError e;
  e.code = code;
  e.summary = summary;
  return e;
}

HarnessError HarnessError::make( const std::string &code, const std::string &summary,
                                 Json::Value details )
{
  HarnessError e = make( code, summary );
  e.details = std::move( details );
  return e;
}

HarnessError HarnessError::make( const std::string &code, const std::string &summary,
                                 Json::Value details, bool recoverable,
                                 Json::Value suggestedActions )
{
  HarnessError e = make( code, summary );
  e.details = std::move( details );
  e.recoverable = recoverable;
  e.suggestedActions = std::move( suggestedActions );
  return e;
}

HarnessError HarnessError::makeWithAction( const std::string &code, const std::string &summary,
                                           const std::string &action, Json::Value arguments )
{
  Json::Value actions( Json::arrayValue );
  actions.append( suggestedAction( action, std::move( arguments ) ) );
  return make( code, summary, Json::Value( Json::objectValue ), true, std::move( actions ) );
}

Json::Value errorEnvelope( const HarnessError &error )
{
  Json::Value v( Json::objectValue );
  v["success"] = false;
  Json::Value err( error.toJson() );
  err["message"] = error.summary;
  err["retryable"] = retryClassForCode( error.code ) == RetryClass::Transient;
  v["error"] = std::move( err );
  return v;
}

HarnessError normalizeLegacyError( const std::string &legacyCode, const std::string &message )
{
  if ( isKnownErrorCode( legacyCode ) )
    return HarnessError::make( legacyCode, message );

  // Historical codes from the spatial-tool and MCP surfaces (ADR 0122/0128).
  if ( legacyCode == "NOT_FOUND" || legacyCode == "FILE_NOT_FOUND" )
    return HarnessError::make( error_codes::kDatasetNotFound, message );
  if ( legacyCode == "PATH_OUTSIDE_WORKSPACE" )
    return HarnessError::make( error_codes::kPathOutsideWorkspace, message );
  if ( legacyCode == "MODEL_NOT_FOUND" )
    return HarnessError::make( error_codes::kModelNotReady, message );
  if ( legacyCode == "DATA_IO" || legacyCode == "IO" )
    return HarnessError::make( error_codes::kTransientFailure, message );
  if ( legacyCode == "INVALID_PARAMETER" || legacyCode == "VALIDATION" )
    return HarnessError::make( error_codes::kInvalidParameter, message );
  if ( legacyCode == "CANCELLED" || legacyCode == "CANCELED" )
    return HarnessError::make( error_codes::kCancelled, message );
  if ( legacyCode == "INSUFFICIENT_MEMORY" || legacyCode == "RAM" )
    return HarnessError::make( error_codes::kInsufficientMemory, message );

  // Unmapped codes still surface with a stable outer shape; the original
  // string is preserved in details so nothing is lost.
  Json::Value details( Json::objectValue );
  details["legacy_code"] = legacyCode;
  return HarnessError::make( error_codes::kExecutionFailed, message, details );
}

// --- Surface projection legs (single homes — see harness_error.h) ----------

int cliExitCodeForSessionRefusal( const std::string &code )
{
  // The OpsDriver errorDoc refusal vocabulary → published exit code. Moved
  // verbatim from the `session` command (whose outputs are pinned by
  // test_cli_agent_ops): argument/unknown-vocabulary refusals, the autonomy
  // gate family and the journal-verdict family ("unknown is never
  // resumable") all mean "the session/journal state refuses this operation"
  // → exit 2; an unavailable execution seam is a missing dependency → 5.
  if ( code == "MISSING_ARGS" || code == "UNKNOWN_MODE" || code == "UNKNOWN_SESSION" ||
       code == "UNKNOWN_ACTION" || code == "NO_SESSION" || code == "INVALID_ARGS" ||
       code.find( "AUTONOMY" ) != std::string::npos )
    return exprs::exitCodeValue( exprs::ExitCode::ValidationFailure );
  if ( code == "SEAMS_UNAVAILABLE" )
    return exprs::exitCodeValue( exprs::ExitCode::MissingDependency );
  if ( code == "SUBMITTED_RUN_EXISTS" || code == "DUPLICATE_SUBMIT_REFUSED" ||
       code == "RESUME_PAST_PLAN_SEAM" || code == "SESSION_RESUMABLE_USE_RESUME" ||
       code == "SESSION_GOAL_MISMATCH" || code == "CORRUPTED_OR_MISSING_JOURNAL" ||
       code == "INDETERMINATE_STATE" || code == "EMPTY_SESSION" ||
       code == "CORRUPTED_OR_AMBIGUOUS_JOURNAL" ||
       code == "RESUME_REJECTED" )
    return exprs::exitCodeValue( exprs::ExitCode::ValidationFailure );
  return exprs::exitCodeValue( exprs::ExitCode::GenericError );
}

std::string mcpToolCodeForLegacy( const std::string &legacyCode )
{
  // The spatial tools' lowercase io codes map to the MCP surface's DATA_IO
  // vocabulary and MODEL_NOT_FOUND to MODEL_NOT_READY (the taxonomy code the
  // harness envelope also lands on). Moved verbatim from mcp_server's
  // SpatialToolResult boundary (#644) so the alias exists exactly once.
  std::string upper;
  upper.reserve( legacyCode.size() );
  for ( const char c : legacyCode )
    upper += static_cast<char>( std::toupper( static_cast<unsigned char>( c ) ) );
  if ( upper == "LOCAL_FILE_NOT_FOUND" || upper == "GDAL_OPEN_FAILED" ||
       upper == "PROVIDER_OPEN_FAILED" )
    return "DATA_IO";
  if ( upper == "MODEL_NOT_FOUND" )
    return error_codes::kModelNotReady;
  return legacyCode;
}

} // namespace sicnu::agent::harness
