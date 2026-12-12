/***************************************************************************
  geospatial/cog/cog_batch.{h,cpp} — bounded batch validation of remote COGs
  (Desktop track 02 phase 2, WP D; add-only over validateCogRemote).
  ---------------------------
  Contract:
  * add-only entry: every asset goes through validateCogRemote with its own
    CogRemoteOptions — this entry never touches that kernel's internals, its
    badge taxonomy, or its transport behavior
  * concurrency ≤ maxConcurrency (production: 4, GOAL cap) workers pulling
    from an atomic index; results are placed back in input order
  * per-asset wall-clock budget (GOAL: ≤ 20 s): enforced at the phase
    boundaries the kernel exposes through its cancelled predicate — an asset
    whose budget runs out reports state "unreachable" with the distinguishing
    reason "Per-asset budget of N s exhausted at a phase boundary…" and NEVER
    blocks the remaining assets (GOAL failure-handling default)
  * @p cancelled(url) is the batch-level stop predicate, invoked concurrently
    from worker threads (thread-safe callers only, e.g. RsScanPool::isStale);
    a cancelled asset reports state "cancelled" with no open performed
  * onProgress(assetIndex, total) is invoked from worker threads once per
    finished asset — callers that touch UI state marshal themselves
  * the aggregate document kind is "cog_batch" with the same badge states
    validateCogRemote reports plus the batch-level "cancelled" state
 ***************************************************************************/

#ifndef SICNU_GEOSPATIAL_COG_BATCH_H
#define SICNU_GEOSPATIAL_COG_BATCH_H

#include "geospatial/cog/cog_remote.h"

#include <json/json.h>

#include <functional>
#include <string>
#include <vector>

namespace sicnu::geo
{

struct CogBatchOptions
{
    /// Per-asset options forwarded to validateCogRemote (defaults match the
    /// GOAL budget: probe ≤ 20 s). The cancelled member of these options is
    /// OWNED by the batch (budget + batch-cancel wiring); set nothing there.
    CogRemoteOptions perAsset;
    int maxConcurrency = 4;           ///< GOAL cap: ≤ 4 concurrent validations
    int perAssetBudgetSeconds = 20;   ///< wall-clock budget per asset
};

struct CogBatchItem
{
    std::string url;
    std::string state;    ///< badge state | "cancelled" (batch-level only)
    std::string reason;   ///< detail for non-pass states / timeout marker
    CogRemoteReport report;  ///< always present; partial after cancel/timeout

    Json::Value toJson() const;
};

/// Batch validation over an ordered URL list (see header contract).
std::vector<CogBatchItem> validateCogBatch(
    const std::vector<std::string> &urls,
    const CogBatchOptions &options = {},
    const std::function<bool( const std::string &url )> &cancelled = {},
    const std::function<void( int finished, int total )> &onProgress = {} );

/// Aggregate wire document: kind "cog_batch", honest counters, one entry per
/// URL in input order.
Json::Value cogBatchReportToJson( const std::vector<CogBatchItem> &items );

} // namespace sicnu::geo

#endif // SICNU_GEOSPATIAL_COG_BATCH_H
