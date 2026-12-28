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

#include <optional>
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

// ── Outputs phase-5 (WP D): structured evaluation output + since-last delta
//
// The plan answers "what would happen"; the surfaces need two numbers it
// does not carry: how much TEMP product is recoverable right now (the Data
// Doctor hint line) and what appeared since the previous evaluation (五期
// WP D). Both are pure computations over records + the plan — the evaluator
// itself stays untouched.

/// Temp-state breakdown of one evaluation: the recoverable-space numbers
/// behind the Data Doctor's "可回收的临时产物" hint.
struct RetentionTempStats
{
    /// Records in state Temp (whatever the plan decided for them).
    int tempCount = 0;
    long long tempBytes = 0;
    /// Temp records the plan marks Purge (age or quota) — the recoverable
    /// set. Committed/orphaned/kept records are never recoverable.
    int recoverableCount = 0;
    long long recoverableBytes = 0;
};

/// Walks `plan.candidates` (which carries every record) and returns the
/// temp-state breakdown. Pure.
RetentionTempStats retentionTempStats( const RetentionPlan &plan );

/// "自上次评估以来新增的 temp 产物" (五期 WP D): temp records whose
/// completedAtMs is newer than the persisted evaluation timestamp.
struct RetentionEvalDelta
{
    /// The state's timestamp this delta was computed against (0 = first
    /// evaluation — every temp record counts as new).
    long long sinceMs = 0;
    int newTempCount = 0;
    long long newTempBytes = 0;
};

/// The `sicnu.retention-eval-state/1` sidecar (store-adjacent, the same
/// convention as the archive ledger). Carries the last evaluation
/// timestamp only — deliberately no seen-set (the timestamp IS the delta
/// boundary; a full seen-set would outgrow its value here).
struct RetentionEvalState
{
    std::string schema = "sicnu.retention-eval-state/1";
    long long lastEvaluatedAtMs = 0;
};

/// Computes the delta over `records` against `state`. Pure.
RetentionEvalDelta retentionEvalDelta( const std::vector<OutputRecord> &records,
                                       const RetentionEvalState &state );

/// Loads @p statePath. A missing file yields the zero state and true;
/// malformed JSON or a foreign schema yields false (fail closed).
bool loadRetentionEvalState( const std::string &statePath, RetentionEvalState &out );

/// Persists the state atomically (temp file + rename).
bool saveRetentionEvalState( const std::string &statePath, const RetentionEvalState &state );

/// The state transition the surfaces may apply between evaluations:
/// temp → archived. Returns the record unchanged unless it was `temp`.
OutputRecord applyRetentionTransition( const OutputRecord &record );

// ── Outputs management phase-3 (WP C): the production archive surface ────
//
// committed → archived migration (DECISIONS D-P1-2 gap closed). The action
// MOVES each backing file into a user-named cold directory with a per-file
// atomic rename; any failure rolls the WHOLE batch back (already-moved
// files renamed back, created directories removed best-effort) and reports
// a typed error (GOAL autonomy default 2 — a cross-volume rename is the
// canonical failure case, no copy fallback). On success it writes a
// batch manifest (sicnu.output-manifest/1 shape — `outputs verify` works
// on the cold dir unchanged) into the cold dir and records the migration
// in a sidecar ledger `sicnu.output-archive/1` next to the project, so
// `outputs restore --asset` and the archived projection of `outputs list`
// work without the cold dir being reachable.
//
// Asset identity is untouched (assetId-keyed): lineage queries and the
// persisted reverse index keep answering after an archive (the index maps
// executionId→assetIds; neither changes). Qt-free core: std::filesystem +
// jsoncpp + the output_export hashing helpers, same idiom as output_export.

/// Single-run budget (GOAL autonomy default 4): ≤ 500 files / ≤ 2 GiB.
inline constexpr int kMaxArchiveFiles = 500;
inline constexpr long long kMaxArchiveTotalBytes = 2LL * 1024 * 1024 * 1024;

/// Ledger wire schema (GOAL autonomy default 1). The document carries the
/// cold dir once; each entry carries the GOAL-mandated fields.
inline constexpr const char *kOutputArchiveSchema = "sicnu.output-archive/1";

/// One ledger row.
struct ArchiveLedgerEntry
{
  std::string assetId;
  std::string executionId;
  /// Where the file lived before the move (restore target).
  std::string originalPath;
  /// Path INSIDE the cold dir (never absolute — restore joins it with the
  /// document's coldDir and refuses traversal, adversarial-review guard).
  std::string coldRelativePath;
  long long archivedAtMs = 0;
  /// sha256 of the batch manifest at archive time (historical fact).
  std::string manifestSha256;
  /// Kind as archived (raster | vector | report | …) — display only.
  std::string kind;
  long long sizeBytes = 0;
};

/// The `sicnu.output-archive/1` document (sidecar next to the project —
/// DECISIONS D-3-2: restore must be discoverable from the project alone).
struct ArchiveLedger
{
  std::string schema = kOutputArchiveSchema;
  std::string coldDir;
  std::vector<ArchiveLedgerEntry> entries;
};

/// Loads `ledgerPath`. A missing file yields an empty ledger and true;
/// malformed JSON or a foreign schema yields false (callers fail closed).
bool loadArchiveLedger( const std::string &ledgerPath, ArchiveLedger &out );

/// Persists the ledger atomically (temp file + rename).
bool saveArchiveLedger( const std::string &ledgerPath, const ArchiveLedger &ledger );

struct ArchiveRequest
{
  /// User-explicit cold directory (the caller enforces asset-root
  /// containment — the core refuses only self-archival inside the cold
  /// dir, which it can see from the record paths).
  std::string coldDir;
  long long nowMs = 0;
  /// Archive lineage-referenced records anyway (default: refuse).
  bool force = false;
  /// Dry-run: validate + plan, move nothing (mirrors purge --dry-run).
  bool dryRun = false;
};

/// One successfully archived file (result row / dry-run plan row).
struct ArchiveFileResult
{
  std::string assetId;
  std::string executionId;
  std::string originalPath;
  std::string coldRelativePath;
  long long bytes = 0;
  std::string sha256;
};

struct ArchiveResult
{
  bool ok = false;
  /// Typed failure class when !ok: "budget" | "referenced" | "io" |
  /// "ledger" | "invalid-path" | "invalid-state".
  std::string errorCode;
  std::string error;
  std::vector<ArchiveFileResult> archived;
  int rolledBack = 0;
  std::string manifestPath;
  std::string manifestSha256;
  long long totalBytes = 0;
};

/// Archives `records` into `request.coldDir`. Eligible states: committed
/// and temp (live published files); orphaned (missing file) and already-
/// archived records are typed refusals. Lineage-referenced records refuse
/// unless `request.force`. The whole batch is atomic: any move, manifest,
/// or ledger failure rolls everything back.
ArchiveResult archiveOutputs( const std::vector<OutputRecord> &records,
                              const ArchiveRequest &request,
                              const std::string &ledgerPath );

struct RestoreRequest
{
  long long nowMs = 0;
};

struct RestoreResult
{
  bool ok = false;
  /// Typed failure class when !ok: "unknown-asset" | "invalid-path" |
  /// "io" | "ledger".
  std::string errorCode;
  std::string error;
  std::vector<ArchiveLedgerEntry> restored;
  int rolledBack = 0;
};

/// Restores the named assets: moves each file from the ledger's cold dir
/// back to its original path, rewrites the cold manifest without the
/// restored entries, and removes the ledger rows (atomic save). All-or-
/// nothing: unknown assets fail typed BEFORE any move; any move or write
/// failure rolls the batch back.
RestoreResult restoreOutputs( const std::vector<std::string> &assetIds,
                              const std::string &ledgerPath,
                              const RestoreRequest &request );

/// Projects the archived overlay onto a record snapshot (DECISIONS D-0-4):
/// an asset present in `ledger` whose original file no longer exists
/// projects state=Archived with the cold path — the shared collector cannot
/// know about the ledger, so `outputs list` applies this after collection.
std::vector<OutputRecord> applyArchiveOverlay( std::vector<OutputRecord> records,
                                               const ArchiveLedger &ledger );

// ── Outputs management phase-4 (WP A): the cold-dir query interface ──────
//
// Archived outputs stay READABLE (GOAL 05 phase 4, work package A). The
// ledger already locates the cold copy; the helpers below answer "is the
// cold copy there, and is it still the bytes we archived?" for the three
// read surfaces (asset:list_outputs / asset:export / resources/read).
// Qt-free, same fail-closed discipline as restore: a recorded relative
// path must resolve inside the cold dir, symlinks are never followed, and
// archived bytes are only served when the cold batch manifest proves them.

/// Loads the first EXISTING ledger among the candidates for a workspace
/// store path (see output_catalog.h archiveLedgerPathsForStore). No
/// candidate exists → true with an empty ledger (the no-archive case is
/// normal; phase-1..3 behavior must keep working unchanged). A candidate
/// that exists but fails to load (malformed JSON / foreign schema) →
/// false, fail closed: a corrupted ledger must not silently disable
/// archived reads that verification would otherwise catch.
bool loadArchiveLedgerNearStore( const std::string &storePath, ArchiveLedger &out,
                                 std::string *loadedPathOut = nullptr );

/// One (executionId, assetId) lookup in the ledger; std::nullopt when the
/// ledger has no such row.
std::optional<ArchiveLedgerEntry> findArchiveEntry( const ArchiveLedger &ledger,
                                                    const std::string &executionId,
                                                    const std::string &assetId );

/// Verdict for one cold copy. `present` requires the recorded relative
/// path to resolve inside the cold dir as a non-symlink regular file;
/// `verified` additionally requires the cold batch manifest
/// (sicnu.output-manifest/1, written by archiveOutputs) to declare this
/// file with matching size and sha256. Missing or malformed cold manifest
/// → present but NOT verified (fail closed). `error` carries a typed
/// reason whenever present or verified is false.
struct ColdCopyStatus
{
    bool present = false;
    bool verified = false;
    /// Resolved cold-dir path of the copy (set when present).
    std::string coldPath;
    long long sizeBytes = 0;
    /// Streamed sha256 of the cold copy (set when present).
    std::string sha256;
    std::string error;
};

ColdCopyStatus verifyColdCopy( const ArchiveLedger &ledger, const ArchiveLedgerEntry &entry );

/// The `outputs list` wire state for one record after the archive overlay:
/// an Archived record whose cold copy is GONE (missing, symlink, or
/// escaping the cold dir) reads "archived-missing" (phase-4 autonomy
/// default 2); every other state keeps its plain wire name. Presence-only
/// — listings never pay a content digest per row.
std::string archivedListState( const OutputRecord &record, const ArchiveLedger &ledger );

} // namespace sicnu::outputs
