/***************************************************************************
  geospatial/cog/cog_remote.h — bounded range validation of remote COGs
  (track 02 WP D; ADR 0139 network contract).
  ---------------------------
  Contract:
  * the ONLY network stack is GDAL's CPL/VSI layer: the reachability probe
    goes through probe_remote (typed bounds), the structural validation
    opens through safeRemoteRasterPath / the guarded range cache when the
    process policy is engaged (raw /vsicurl/ only as a documented fallback
    when policy+cache are absent, still under validateCog's private gate) —
    this entry never streams URLs itself and never installs caches
  * states are the badge taxonomy the UI renders, decided honestly:
      pass           — reachable, range-capable, structurally a COG
      fail(reason)   — reachable but not a usable COG (structure, ranges)
      not-applicable — the declared media type cannot be a COG
      unreachable    — probe or open could not reach the server
  * read-only: no pixel fetch, no cache install, no config mutation
 ***************************************************************************/

#ifndef SICNU_GEOSPATIAL_COG_REMOTE_H
#define SICNU_GEOSPATIAL_COG_REMOTE_H

#include "geospatial/cog/cog_validator.h"

#include <json/json.h>

#include <functional>
#include <string>

namespace sicnu::geo
{

struct CogRemoteOptions
{
    /// Probe bounds (the /vsicurl/ open uses the process-configured remote
    /// defaults from ADR 0139 — this entry does not mutate GDAL config).
    int timeoutSeconds = 20;        ///< GOAL cap: one asset ≤ 20 s of probing
    int connectTimeoutSeconds = 5;
    int maxRetries = 1;
    /// When false (default), validateCogRemote still honors the process-wide
    /// private-network policy (`offline::blockPrivateNetworks()`). Set true to
    /// force the gate on even when the process policy is off. Loopback test
    /// fixtures keep the process policy off and set SICNU_COG_ALLOW_PRIVATE=1.
    bool blockPrivateNetworks = false;

    /// Cooperative cancel polled at the entry's phase boundaries (entry,
    /// post-probe, pre-structural). It cannot interrupt GDAL mid-read —
    /// in-flight reads stay bounded by the transport's per-request
    /// timeouts — but a superseded/canceled caller frees its worker at the
    /// next boundary instead of running every remaining phase. When it
    /// fires, the report carries state "cancelled" (NOT a badge state:
    /// callers that cancel drop the landing; the five badge states in the
    /// header contract are unchanged).
    std::function<bool()> cancelled;
};

struct CogRemoteReport
{
    std::string url;
    std::string state;   ///< "pass" | "fail" | "not-applicable" | "unreachable"
    std::string reason;  ///< non-empty for fail / not-applicable / unreachable
    bool acceptsRanges = false;
    Json::Value checks;  ///< validation checks array (empty when not reached)

    Json::Value toJson() const;
};

/// Bounded remote COG validation (see header contract).
CogRemoteReport validateCogRemote( const std::string &url, const CogRemoteOptions &options = {} );

} // namespace sicnu::geo

#endif // SICNU_GEOSPATIAL_COG_REMOTE_H
