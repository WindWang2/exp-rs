/***************************************************************************
  geospatial/remote/probe_remote.cpp
  Remote Sensing I/O Foundation 5.0 — bounded remote reachability probe.
  ---------------------------
  Begin                : 2026-09
  Copyright            : (C) 2026 SICNU GEO RS

  Implementation notes (proven against GDAL 3.10+/curl 8.x on this stack):
  * The probe runs on the shared guarded transport (httpFetchStatus), NOT
    on a raw CPLHTTPFetch: the pinned GDAL follows redirects
    unconditionally inside one CPLHTTPFetch call, so a first-hop egress
    check made before the fetch never sees the redirect target (#1637
    sub-4 / #1456 transport note). When the effective private-network
    policy is on (per-call RemoteProbeOptions::blockPrivateNetworks, or
    the process-wide flag), the probe installs redirectGuard itself so
    every hop is checked even if the process policy is still off. The
    process policy defaults OFF; loopback probes keep working.
  * Status code, filtered response headers, body and size-guard state
    arrive structured; reachability is derived from the whole answer, not
    the status line alone (guarded builds may report 0).
  * The probe range goes through the structured range option and stays
    double-bounded by maxResponseBytes so even a range-ignoring origin
    cannot push more than maxProbeBytes into this process.
 ***************************************************************************/

#include "geospatial/remote/probe_remote.h"

#include "geospatial/remote/http_fetch.h"
#include "geospatial/remote/offline_gate.h"
#include "geospatial/util/resource_uri.h"

#include <algorithm>
#include <cctype>
#include <system_error>
#include <charconv>

namespace sicnu::geo
{

namespace
{

bool containsIgnoreCase( const std::string &haystack, const char *needle )
{
  if ( haystack.empty() )
    return false;
  std::string lowered = haystack;
  std::transform( lowered.begin(), lowered.end(), lowered.begin(),
                  [] ( unsigned char c ) { return static_cast<char>( std::tolower( c ) ); } );
  return lowered.find( needle ) != std::string::npos;
}

bool parseStrictUint( const std::string &text, std::uintmax_t &out )
{
  if ( text.empty() )
    return false;
  for ( const unsigned char c : text )
  {
    if ( !std::isdigit( c ) )
      return false;
  }
  std::uintmax_t parsed = 0;
  const char *first = text.data();
  const char *last = first + text.size();
  const auto result = std::from_chars( first, last, parsed );
  if ( result.ec != std::errc() || result.ptr != last )
    return false;
  out = parsed;
  return true;
}

} // namespace

// Defined in http_fetch.cpp as the transport-level implementation of the
// documented probe-only HEAD mode; intentionally absent from the public
// fetch header.
HttpFetchResult httpFetchHeadStatus( const std::string &url, const HttpFetchOptions &options );

Json::Value RemoteProbeResult::toJson() const
{
  Json::Value json;
  json["reachable"] = reachable;
  json["http_status"] = httpStatus;
  json["accepts_ranges"] = acceptsRanges;
  json["has_size"] = hasSize;
  if ( hasSize )
    json["size_bytes"] = static_cast<Json::UInt64>( sizeBytes );
  json["content_type"] = contentType;
  json["effective_url"] = effectiveUrl;
  return json;
}

RemoteProbeResult probeRemote( const std::string &url, const RemoteProbeOptions &options )
{
  const ResourceUri uri = ResourceUri::parse( url );
  const bool remoteSpelling =
    uri.kind == ResourceKind::RemoteHttp ||
    ( uri.kind == ResourceKind::VsiRemote && !uri.remoteUrl().empty() );
  if ( !remoteSpelling )
  {
    Json::Value details;
    details["url"] = uri.display();
    throw GeoError( ErrorCode::InvalidArgument, "probeRemote: not a remote http(s) resource", details );
  }
  const std::string target =
    uri.kind == ResourceKind::RemoteHttp ? uri.canonical() : uri.remoteUrl();

  if ( offline::enabled() )
    throw GeoError( ErrorCode::NetworkError, offline::refusalMessage( uri.display() ) );
  // Default options follow the process policy (library default OFF, so
  // loopback fixture servers stay reachable). An explicit true installs
  // the same per-hop refusal the other remote entries use, including when
  // the process flag is still off — otherwise CPLHTTPFetch follows a
  // redirect onto a private host unseen (#1637-4).
  const bool blockPrivate =
    options.blockPrivateNetworks || offline::blockPrivateNetworks();
  if ( blockPrivate && offline::isPrivateHost( target ) )
  {
    Json::Value details;
    details["url"] = uri.display();
    throw GeoError( ErrorCode::PermissionDenied,
                    "probeRemote: private / loopback / link-local hosts are blocked", details );
  }

  const bool headOnly = options.maxProbeBytes == 0;
  const std::uintmax_t probeBytes =
    headOnly ? 0 : std::min<std::uintmax_t>( options.maxProbeBytes, 1024 * 1024 );
  HttpFetchOptions fetchOptions;
  fetchOptions.timeoutSeconds = options.timeoutSeconds;
  fetchOptions.connectTimeoutSeconds = options.connectTimeoutSeconds;
  fetchOptions.maxRetries = options.maxRetries;
  fetchOptions.maxResponseBytes = headOnly ? 1 : probeBytes;
  if ( !headOnly )
    fetchOptions.range = "bytes=0-" + std::to_string( probeBytes - 1 );
  if ( blockPrivate )
  {
    fetchOptions.redirectGuard = []( const std::string &hopUrl ) -> std::string {
      return offline::isPrivateHost( hopUrl ) ? "private network blocked" : "";
    };
  }

  // httpFetchStatus: transport failures (dispatch, timeout, per-hop policy
  // refusals) throw typed GeoErrors; HTTP error statuses come back
  // structured so the probe's own 404/410 vs >=400 mapping stays intact.
  const HttpFetchResult result =
    headOnly ? httpFetchHeadStatus( target, fetchOptions ) : httpFetchStatus( target, fetchOptions );

  RemoteProbeResult probe;
  probe.httpStatus = result.httpStatus;
  // effectiveUrl stays empty: the result's displayUrl is the REQUESTED url
  // in redacted form, not the post-redirect target; the field is reserved
  // for transports that expose it. Redaction is applied by consumers via
  // ResourceUri::display().

  bool declaredLength = false;
  std::uintmax_t declaredLengthBytes = 0;
  bool rangeRewritten = false; // origin answered with Content-Range
  if ( const std::string value = result.headerValue( "content-range" ); !value.empty() )
  {
    rangeRewritten = true;
    probe.acceptsRanges = true; // a Content-Range answer is the strongest proof
    // "bytes 0-1023/4195070" → full size after '/'
    const std::size_t slash = value.rfind( '/' );
    if ( slash != std::string::npos )
    {
      declaredLength = parseStrictUint( value.substr( slash + 1 ), declaredLengthBytes );
    }
  }
  if ( const std::string value = result.headerValue( "accept-ranges" ); !value.empty() && !rangeRewritten )
    probe.acceptsRanges = containsIgnoreCase( value, "bytes" );
  if ( !rangeRewritten )
  {
    if ( const std::string value = result.headerValue( "content-length" ); !value.empty() )
    {
      // Content-Range carries the authoritative full size; a plain
      // Content-Length on a ranged answer would only be the slice size.
      declaredLength = parseStrictUint( value, declaredLengthBytes );
    }
  }
  if ( const std::string value = result.headerValue( "content-type" ); !value.empty() )
    probe.contentType = value;

  const bool fetched = !result.body.empty();

  // Reachability: a body, an explicit status, or a declared length.
  probe.reachable = fetched || probe.httpStatus > 0 || declaredLength;
  if ( !probe.reachable )
    throw GeoError( ErrorCode::NetworkError, "probeRemote: no usable answer from origin: " + uri.display() );
  // 404/410 must be tested BEFORE the generic >=400 branch, or the
  // documented NotFound mapping is unreachable.
  if ( probe.httpStatus == 404 || probe.httpStatus == 410 )
    throw GeoError( ErrorCode::NotFound, "probeRemote: remote resource is gone: " + uri.display() );
  if ( probe.httpStatus >= 400 )
  {
    Json::Value details;
    details["status"] = probe.httpStatus;
    throw GeoError( ErrorCode::NetworkError, "probeRemote: remote origin reported an error: " + uri.display(), details );
  }
  if ( !fetched && declaredLength && declaredLengthBytes == 0 )
  {
    // No status code exposed by this build, but an empty declared
    // length with no body is an origin error (5xx) or an empty object —
    // never a usable asset.
    throw GeoError( ErrorCode::NetworkError, "probeRemote: remote origin reported an error: " + uri.display() );
  }

  // Range support comes from a rewritten Content-Range (a real 206) or the
  // explicit Accept-Ranges header — already parsed above. A truncated 200
  // from a range-ignoring origin must NOT be read as range support.
  if ( declaredLength )
  {
    probe.hasSize = true;
    probe.sizeBytes = declaredLengthBytes;
  }

  return probe;
}

} // namespace sicnu::geo
