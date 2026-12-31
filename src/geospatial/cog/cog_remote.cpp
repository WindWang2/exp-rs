/***************************************************************************
  geospatial/cog/cog_remote.cpp — bounded range validation of remote COGs
  (track 02 WP D). Contract in the header.
 ***************************************************************************/

#include "geospatial/cog/cog_remote.h"

#include "geospatial/util/resource_uri.h"

#include "geospatial/remote/offline_gate.h"
#include "geospatial/remote/process_network_policy.h"
#include "geospatial/remote/probe_remote.h"
#include "geospatial/remote/safe_remote_open.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <string>

namespace sicnu::geo
{
namespace
{
/// A declared content type that cannot carry a COG short-circuits the work
/// (badge state "not-applicable"). Absent, generic and raster-ish types are
/// all considered applicable — the structural pass decides.
bool mediaTypeCanBeCog( const std::string &contentType )
{
  if ( contentType.empty() )
    return true;
  std::string lowered = contentType;
  std::transform( lowered.begin(), lowered.end(), lowered.begin(),
                  []( unsigned char c ) { return static_cast<char>( std::tolower( c ) ); } );
  const std::string mediaType = lowered.substr( 0, lowered.find( ';' ) );
  return mediaType.rfind( "image/", 0 ) == 0 || mediaType == "application/octet-stream";
}

/// First failing check's verdict text — the fail() reason the UI renders.
std::string failingCheckReason( const Json::Value &checks )
{
  for ( const Json::Value &check : checks )
  {
    const std::string verdict = check.get( "verdict", "" ).asString();
    if ( verdict != "pass" && verdict != "info" && verdict != "warn" )
    {
      const std::string checkName = check.get( "check", "" ).asString();
      const std::string detail = check.get( "detail", "" ).asString();
      return checkName + ( detail.empty() ? std::string() : ( ": " + detail ) );
    }
  }
  return std::string();
}

/// Cooperative cancel at the phase boundaries (see CogRemoteOptions).
bool callCancelled( const std::function<bool()> &cancelled )
{
  return static_cast<bool>( cancelled ) && cancelled();
}

bool sicnuEnvFlagEnabled( const char *name )
{
  const char *raw = std::getenv( name );
  if ( raw == nullptr )
    return false;
  std::string value;
  for ( const char *c = raw; *c; ++c )
  {
    if ( *c == ' ' || *c == '\t' )
      continue;
    value += static_cast<char>( std::tolower( static_cast<unsigned char>( *c ) ) );
  }
  return value == "1" || value == "true" || value == "yes" || value == "on";
}

// EN-16-P3-10 (ADR 0224): open-phase failures are classified by error code /
// transport signature. GDAL has no structured network error category on every
// supported version — CPL/VSI transport failures surface as error TEXT, so
// the transport signatures that layer actually emits (curl, HTTP status,
// connection, DNS, TLS, timeout) classify the failure as the typed
// NetworkError family; everything else stays OpenFailed.
bool isNetworkClassOpenFailure( const GeoError &error )
{
  if ( error.code() == ErrorCode::NetworkError || error.code() == ErrorCode::Timeout )
    return true;
  std::string text = error.what();
  const Json::Value &details = error.details();
  if ( details.isObject() && details["gdal_error"].isString() )
    text += std::string( " " ) + details["gdal_error"].asString();
  // Review F13: prefer specific transport signatures over bare "HTTP" — a
  // structural failure whose CPL text merely mentions HTTP must not re-badge.
  for ( const char *needle : { "CURL", "curl", "HTTP response code", "HTTP status",
                               "connection", "Connection", "timed out", "timeout",
                               "SSL", "TLS", "certificate", "getaddrinfo",
                               "Name or service", "connection refused",
                               "reset by peer" } )
  {
    if ( text.find( needle ) != std::string::npos )
      return true;
  }
  return false;
}
} // namespace

Json::Value CogRemoteReport::toJson() const
{
  Json::Value json;
  // #2850: the report is an export artifact users share and archive — the raw
  // url can carry presigned tokens in userinfo or credential-shaped query
  // values. display() is the redacted form; the raw locator stays memory-only
  // on the fetch path.
  json["url"] = ResourceUri::parse( url ).display();
  json["state"] = state;
  if ( !reason.empty() )
    json["reason"] = reason;
  json["accepts_ranges"] = acceptsRanges;
  json["checks"] = checks;
  return json;
}

CogRemoteReport validateCogRemote( const std::string &url, const CogRemoteOptions &options )
{
  CogRemoteReport report;
  report.url = url;

  // Phase-boundary cancel: see CogRemoteOptions::cancelled.
  if ( callCancelled( options.cancelled ) )
  {
    report.state = "cancelled";
    report.reason = "canceled before the probe";
    return report;
  }

  // ── bounded reachability probe (ADR 0139: typed, never a download) ──────
  // OCR-D-003: default follows the process private-network policy.
  const bool blockPrivate =
    options.blockPrivateNetworks || offline::blockPrivateNetworks();
  RemoteProbeOptions probeOptions;
  probeOptions.timeoutSeconds = options.timeoutSeconds;
  probeOptions.connectTimeoutSeconds = options.connectTimeoutSeconds;
  probeOptions.maxRetries = options.maxRetries;
  probeOptions.blockPrivateNetworks = blockPrivate;
  probeOptions.maxProbeBytes = 1;

  RemoteProbeResult probe;
  try
  {
    probe = probeRemote( url, probeOptions );
  }
  catch ( const GeoError &error )
  {
    report.state = "unreachable";
    report.reason = error.what();
    return report;
  }

  report.acceptsRanges = probe.acceptsRanges;
  if ( callCancelled( options.cancelled ) )
  {
    report.state = "cancelled";
    report.reason = "canceled after the probe";
    return report;
  }
  if ( !probe.reachable )
  {
    report.state = "unreachable";
    report.reason = probe.httpStatus > 0
                      ? ( "HTTP " + std::to_string( probe.httpStatus ) )
                      : "No response from the origin";
    return report;
  }
  if ( !mediaTypeCanBeCog( probe.contentType ) )
  {
    report.state = "not-applicable";
    report.reason = "declared content type is not a raster media type: " + probe.contentType;
    return report;
  }

  // ── structural validation over /vsicurl/ (range requests only) ──────────
  if ( callCancelled( options.cancelled ) )
  {
    report.state = "cancelled";
    report.reason = "canceled before the structural validation";
    return report;
  }
  // The structural pass itself is a single kernel call without an internal
  // cancel seam: each range read is bounded by the transport's per-request
  // timeout (guarded range cache in the default desktop process), not by a
  // per-asset wall clock.
  // Prefer the guarded safeRemoteRasterPath; fall back to raw /vsicurl/
  // only when the process policy is off and the cache/guard are absent
  // (library default / loopback fixtures). Private targets still need
  // SICNU_COG_ALLOW_PRIVATE (validateCog re-checks).
  std::string openPath;
  if ( blockPrivate )
    network_policy::ensureGuardedRangeCacheInstalled();
  const remote::SafeRemotePathResult safe = remote::safeRemoteRasterPath( url );
  if ( safe.ok() )
  {
    openPath = safe.path;
  }
  else if ( safe.status == remote::SafeOpenStatus::PrivateTarget
            && sicnuEnvFlagEnabled( "SICNU_COG_ALLOW_PRIVATE" ) )
  {
    openPath = std::string( "/vsicurl/" ) + url;
  }
  else if ( ( safe.status == remote::SafeOpenStatus::CacheUnavailable
              || safe.status == remote::SafeOpenStatus::GuardUnavailable )
            && !blockPrivate )
  {
    openPath = std::string( "/vsicurl/" ) + url;
  }
  else
  {
    report.state = "unreachable";
    report.reason = safe.message.empty() ? std::string( safe.code() ) : safe.message;
    return report;
  }

  CogValidationReport validation;
  try
  {
    validation = validateCog( openPath );
  }
  catch ( const GeoError &error )
  {
    // EN-16-P3-10 (ADR 0224): an open-phase transport failure reports the
    // honest "unreachable" badge (the origin could not be reached), not a
    // structural "fail"; everything else keeps the OpenFailed → "fail"
    // reading.
    if ( isNetworkClassOpenFailure( error ) )
    {
      report.state = "unreachable";
      report.reason = std::string( "the origin could not be reached during the structural open: " ) + error.what();
      return report;
    }
    report.state = "fail";
    report.reason = std::string( "not openable as a dataset over ranged access: " ) + error.what();
    return report;
  }
  report.checks = validation.checks;

  if ( !validation.isCog )
  {
    report.state = "fail";
    std::string reason = failingCheckReason( validation.checks );
    report.reason = reason.empty() ? "failed COG structural validation" : reason;
    return report;
  }
  if ( !probe.acceptsRanges )
  {
    // A structurally valid COG on a server that ignores Range headers would
    // trigger whole-file downloads — the badge says so instead of lying.
    report.state = "fail";
    report.reason = "the origin does not accept byte ranges; COG random access would "
                    "degrade to whole-file downloads";
    return report;
  }

  report.state = "pass";
  return report;
}

} // namespace sicnu::geo
