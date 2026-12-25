// src/processing/framework/run_record_export.h
//
// GOAL 05 read-only aggregation over the per-project governance-DB
// run-history volumes (the "All projects" view). Deliberately a separate
// unit from run_record_store.cpp (held by an open PR — GOAL header rule):
// new entry points live here; the store keeps its frozen list/find/pin/
// counts surface. Qt-free like the rest of sicnu_run_history_core.
//
// Every volume is read through RunRecordStore::openReadOnly semantics:
// the file is never created, no table/index/WAL write happens, and a
// missing table or a newer governance schema turns into a per-volume
// skip — one broken project can never take the whole view down, and no
// aggregation path can ever mutate a project database (GOAL autonomy
// defaults 2 and 5).
#pragma once

#include "processing/framework/run_record.h"
#include "processing/framework/run_record_store.h"

#include <string>
#include <vector>

namespace sicnu::run_history
{

/// One per-project governance-DB volume to aggregate over.
struct AggregateVolume
{
    std::string dbPath;
    std::string projectPath; ///< project document the volume belongs to
    std::string projectLabel; ///< display label (project base name)
};

/// Per-volume outcome: readable volumes carry their newest-first records,
/// unreadable ones carry a non-empty error and no records.
struct AggregateVolumeResult
{
    std::string dbPath;
    std::string projectPath;
    std::string projectLabel;
    bool readable = false;
    std::string error;              ///< non-empty when !readable
    std::vector<RunRecord> records; ///< newest-first within the volume
};

/// View-layer projection: one record plus the project it came from. Never
/// persisted — sicnu.run-record/1 stays untouched (GOAL 05 D-8).
struct AggregateRunRecord
{
    RunRecord record;
    std::string projectPath;
    std::string projectLabel;
};

struct AggregateOptions
{
    /// Same filter semantics as RunRecordStore::list, applied per volume.
    RunRecordFilter filter;
    /// Per-volume newest-N cap (0 = unbounded; GOAL default 1,000).
    long long perVolumeLimit = 1000;
    /// Volume-count cap (<= 0 = unbounded; GOAL default 30).
    int maxVolumes = 30;
};

struct AggregateResult
{
    /// One entry per visited volume, input order (capped by maxVolumes).
    std::vector<AggregateVolumeResult> volumes;
    /// Readable volumes' records merged newest-first across projects
    /// (finishedAtMs desc, then startedAtMs desc, then executionId asc).
    std::vector<AggregateRunRecord> merged;

    /// Volumes that could not be read (corruption, missing file, missing
    /// run-history table, newer schema) — the UI surfaces this as "unreadable".
    int unreadableCount() const;
};

/// Read-only cross-project aggregation. Never writes any volume.
AggregateResult aggregateRunHistory( const std::vector<AggregateVolume> &volumes,
                                     const AggregateOptions &options );

// ── Export (sicnu.run-history-export/1, GOAL 05 WP B) ────────────────────

/// One export of a run-record set. CSV and JSON are the SAME source: the
/// caller passes one record vector; the two writers serialize exactly those
/// records. Records arrive already sanitized (basename-reduced paths,
/// redacted credentials — sicnu.run-record/1 invariants); export re-uses
/// those values verbatim and never widens redaction (DECISIONS D-11).
struct RunHistoryExportResult
{
    bool ok = false;
    std::string error;      ///< non-empty when !ok
    long long rows = 0;     ///< records written
    std::string bytes;      ///< the serialized document (JSON form / CSV text)
};

/// Serializes @p records as the JSON form: {"schema":
/// "sicnu.run-history-export/1", "generatedAtMs": …, "source": @p source,
/// "count": N, "records": [record.toJson()…]} (record schema fields exactly).
/// @p projectLabels (optional, same length as @p records) adds an additive
/// "project" member per record — the aggregate view's provenance, so a
/// cross-project export keeps rows distinguishable (GOAL 05 review 2-P2).
Json::Value exportRunsJson( const std::vector<RunRecord> &records,
                            const std::string &source, long long generatedAtMs,
                            const std::vector<std::string> *projectLabels = nullptr );

/// Serializes @p records as the CSV form: one header row with the record
/// fields in schema order, then one RFC 4180 row per record. Array/object /
/// summary fields (paramSummary, parentExecutionIds, metrics) ride as JSON
/// text cells; path-like values stay the sanitized ones from the record.
/// @p projectLabels adds a trailing "project" column (see exportRunsJson).
std::string exportRunsCsv( const std::vector<RunRecord> &records,
                           const std::vector<std::string> *projectLabels = nullptr );

/// Writes @p records in @p format ("csv" | "json") to @p outPath — the
/// operator-provided destination (GOAL autonomy default 5: the export file
/// lands only where the user explicitly asked). Fails without touching the
/// destination on an unknown format.
RunHistoryExportResult exportRunHistory( const std::vector<RunRecord> &records,
                                         const std::string &format,
                                         const std::string &outPath,
                                         const std::string &source,
                                         const std::vector<std::string> *projectLabels = nullptr );

// ── Prune (sicnu.run-history-prune-plan/1, GOAL 05 WP B) ─────────────────

/// Dry-run plan: which rows WOULD go (older than the cutoff and unpinned),
/// per store. Pinned records are never candidates (GOAL autonomy default 1).
struct RunHistoryPrunePlan
{
    static constexpr const char *kSchema = "sicnu.run-history-prune-plan/1";
    static constexpr long long kDefaultOlderThanDays = 90;

    std::string dbPath;
    long long olderThanDays = kDefaultOlderThanDays;
    long long cutoffMs = 0;       ///< nowMs - days*86400000
    long long generatedAtMs = 0;
    bool readable = false;
    std::string error;            ///< non-empty when !readable
    long long total = 0;          ///< rows in the store at plan time
    long long pinned = 0;         ///< pinned rows (kept unconditionally)
    /// Newest-first candidate execution ids (finished before the cutoff,
    /// unpinned). Re-verified at apply time so a pin landed after planning
    /// still survives.
    std::vector<std::string> candidates;
};

/// Builds the plan read-only (openReadOnly semantics; never writes).
RunHistoryPrunePlan planRunHistoryPrune( const std::string &dbPath,
                                         long long olderThanDays, long long nowMs );

struct RunHistoryPruneResult
{
    long long deleted = 0;        ///< rows actually removed
    bool ok = false;
    std::string error;            ///< non-empty when !ok (volume rolled back)
};

/// Applies @p plan in one per-store transaction: every candidate is deleted
/// only WHERE execution_id matches AND pinned_at_ms <= 0 (a pin that landed
/// after planning survives). Any failure rolls the WHOLE store's deletion
/// back and reports !ok — a partial prune is never left behind.
RunHistoryPruneResult applyRunHistoryPrune( const RunHistoryPrunePlan &plan );

} // namespace sicnu::run_history
