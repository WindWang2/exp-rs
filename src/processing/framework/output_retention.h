// output_retention.h — retention policy evaluation over generated outputs
// (Outputs management track, GOAL 05 / WP-E). Qt-free, pure evaluation: the
// caller owns the snapshot (same OutputRecord seam as listing/export) and
// applies the returned plan. Policy is NEVER auto-run at startup — surfaces
// expose "evaluate now" and dry-run only.
//
// State machine vocabulary: temp → committed → archived (+ orphaned when the
// backing file vanished). committed is never auto-deleted; lineage-referenced
// records are never purged; quota enforcement (when enabled) purges oldest
// temp/archived first. A record with an unknown size (sizeBytes <= 0) counts
// as 0 against the quota budget but is still eligible for quota purge — its
// candidate reason stays "quota" (R2-12: deliberate, documented semantics).
#pragma once

#include "processing/framework/output_catalog.h"

#include <string>
#include <vector>

namespace sicnu::outputs
{

/// Defaults (GOAL 05 autonomy default 1 / WP-E): 7 days, quota disabled.
inline constexpr long long kDefaultRetentionDays = 7;
inline constexpr long long kDefaultQuotaMB = 0; // 0 = quota off

enum class RetentionAction
{
  Keep,
  Archive,
  Purge,
  /// Evaluation-time finding only: the record stays, the file is gone.
  MarkOrphaned,
};

std::string retentionActionToString( RetentionAction action );

struct RetentionRule
{
  /// Age (days since completedAtMs) after which temp/archived outputs are
  /// purged. 0 disables age-based purging entirely.
  long long retentionDays = kDefaultRetentionDays;
  /// Combined size budget (MB) over non-committed outputs; 0 = quota off.
  long long quotaMB = kDefaultQuotaMB;
};

struct RetentionCandidate
{
  OutputRecord record;
  RetentionAction action = RetentionAction::Keep;
  /// Machine-readable reason (age|quota|committed-protected|referenced|...).
  std::string reason;
};

struct RetentionPlan
{
  std::vector<RetentionCandidate> candidates;
  long long evaluatedAtMs = 0;
  int kept = 0;
  int toArchive = 0;
  int toPurge = 0;
  int markedOrphaned = 0;
  long long totalBytes = 0;
  long long quotaBytes = 0;
  /// True when the plan is only informational (dry-run / evaluation); the
  /// caller decides application — the evaluator never deletes anything.
  bool dryRun = true;
};

/// Evaluates `records` under `rule`. Deterministic and bounded: O(n log n)
/// over ≤ 10,000 records (GOAL budget 5 s). Semantics:
///   • missing file (state orphaned) → MarkOrphaned, record kept;
///   • committed → Keep (committed is never auto-deleted);
///   • lineageReferenced → Keep (referenced is never purged);
///   • temp/archived older than retentionDays → Purge (archived first in
///     quota order);
///   • temp newer than the window stays Temp (an Archive candidate only
///     appears when the caller drives the temp→archived transition via
///     `applyRetentionTransition` on a record the caller controls);
///   • quota (when > 0): while non-committed bytes exceed the budget, oldest
///     temp/archived unreferenced records gain Purge (reason "quota").
RetentionPlan evaluateRetention( const std::vector<OutputRecord> &records,
                                 const RetentionRule &rule, long long nowMs,
                                 bool dryRun = true );

/// The state transition the surfaces may apply between evaluations:
/// temp → archived. Returns the record unchanged unless it was `temp`.
OutputRecord applyRetentionTransition( const OutputRecord &record );

} // namespace sicnu::outputs
