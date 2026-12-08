/***************************************************************************
  runtime/observability/observability_export.{h,cpp}
  Phase-2 WP C — Qt-free metrics export + threshold evaluation for the
  runtime observability panel. Read-only: the export never mutates the trace
  sink, the session pool, or the fault registry, and the threshold evaluator
  is a pure function — the panel stays a projection (its no-write contract
  is enforced by its own test).
  ---------------------------
  Contract:
  * records are caller-projected from the trace sink (the kernel does not
    know TraceEvent); `limit` keeps the most RECENT N records, capped at
    kMaxExportRecords (10,000, GOAL budget)
  * CSV is one header row + one row per record, RFC 4180 quoting; JSON is a
    {"kind":"observability-metrics/1","count":N,"records":[…]} document
  * thresholds (GOAL defaults): pool usage = cached*100/max ≥ 90%, and ≥ 5
    fault-registry additions within a 60 s window. Both are evaluated from
    caller-supplied numbers — the kernel never polls; disabled checks are
    expressed by the documented sentinel values, never by guessing
 ***************************************************************************/

#ifndef SICNU_RUNTIME_OBSERVABILITY_OBSERVABILITY_EXPORT_H
#define SICNU_RUNTIME_OBSERVABILITY_OBSERVABILITY_EXPORT_H

#include <json/json.h>

#include <cstdint>
#include <string>
#include <vector>

namespace sicnu::runtime::observability
{

/// Hard cap for one export document (GOAL autonomy default #4).
constexpr int kMaxExportRecords = 10000;

/// One agent.run.metrics record, projected by the caller from the sink.
struct ObservabilityExportRecord
{
    std::string run;
    std::string status;
    std::int64_t durationMs = 0;
    std::int64_t tsMs = 0;   ///< event epoch ms (0 = absent)
    std::string detail;
};

/// The most recent @p limit records (input order preserved), never more than
/// kMaxExportRecords. limit <= 0 means "everything" (still capped).
std::vector<ObservabilityExportRecord> recentExportRecords(
    const std::vector<ObservabilityExportRecord> &records, int limit );

/// RFC 4180 CSV: header + one row per record.
std::string exportMetricsCsv( const std::vector<ObservabilityExportRecord> &records );

/// {"kind":"observability-metrics/1","count":N,"records":[…]}.
Json::Value exportMetricsJson( const std::vector<ObservabilityExportRecord> &records );

/// Threshold configuration; the GOAL defaults are the struct defaults.
/// poolUsagePercent <= 0 or > 100 disables the pool check; faultWindowSeconds
/// <= 0 or faultMinNewCount <= 0 disables the fault check.
struct ObservabilityThresholds
{
    int poolUsagePercent = 90;
    int faultWindowSeconds = 60;
    int faultMinNewCount = 5;
};

/// One firing threshold ("pool_usage" | "fault_rate") with a human-readable
/// message naming the observed and configured values.
struct ObservabilityAlert
{
    std::string code;
    std::string message;
};

/// Pure threshold evaluation. @p cachedSessions/@p maxSessions come from the
/// model-session pool stats (max <= 0 → pool not evaluable, no alert);
/// @p newFaultsInWindow is the caller's count of fault-registry additions
/// within @p thresholds.faultWindowSeconds (the window is informational in
/// the message; counting is the caller's clock).
std::vector<ObservabilityAlert> evaluateObservabilityThresholds(
    int cachedSessions, int maxSessions, int newFaultsInWindow,
    const ObservabilityThresholds &thresholds = {} );

} // namespace sicnu::runtime::observability

#endif // SICNU_RUNTIME_OBSERVABILITY_OBSERVABILITY_EXPORT_H
