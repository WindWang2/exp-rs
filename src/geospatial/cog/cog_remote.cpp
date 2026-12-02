/***************************************************************************
  geospatial/cog/cog_remote.cpp — bounded range validation of remote COGs
  (track 02 WP D). Contract in the header.
 ***************************************************************************/

#include "geospatial/cog/cog_remote.h"

#include "geospatial/remote/probe_remote.h"

#include <algorithm>
#include <cctype>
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
} // namespace

Json::Value CogRemoteReport::toJson() const
{
  Json::Value json;
  json["url"] = url;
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
  RemoteProbeOptions probeOptions;
  probeOptions.timeoutSeconds = options.timeoutSeconds;
  probeOptions.connectTimeoutSeconds = options.connectTimeoutSeconds;
  probeOptions.maxRetries = options.maxRetries;
  probeOptions.blockPrivateNetworks = options.blockPrivateNetworks;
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
  CogValidationReport validation;
  const std::string virtualPath = "/vsicurl/" + url;
  try
  {
    validation = validateCog( virtualPath );
  }
  catch ( const GeoError &error )
  {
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
