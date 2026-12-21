#pragma once

#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace sicnu::outputs
{

/// Lifecycle state of one generated output. `temp` marks an output still in
/// its pre-publish staging location, `committed` a published/stable asset,
/// `archived` one moved into long-term storage by retention, `orphaned` one
/// whose backing file no longer exists (retention marks it, never deletes the
/// record silently).
enum class OutputState
{
  Temp,
  Committed,
  Archived,
  Orphaned,
};

/// Parses `temp|committed|archived|orphaned` (case-insensitive). Unknown
/// text yields `std::nullopt` — callers fail closed instead of guessing.
std::optional<OutputState> outputStateFromString( const std::string &text );

/// Stable wire name of a state (lowercase, matches the retention vocabulary).
std::string outputStateToString( OutputState state );

/// One generated output as listed by the catalog. Identity is
/// (executionId, assetId); `executionId` is the Execution Id wire form
/// "task-<taskId>" (see framework/execution_id.h — never hand-built).
/// Plain value, no live handles — safe to snapshot across threads.
struct OutputRecord
{
  std::string executionId;
  std::string assetId;
  /// Stable (published) path of the artifact on disk.
  std::string path;
  std::string displayName;
  /// "raster" | "vector" | "report" | … — the asset kind's wire name.
  std::string kind;
  /// File format hint from the governed mirror (e.g. "GTiff").
  std::string format;
  OutputState state = OutputState::Committed;
  long long sizeBytes = 0;
  long long mtimeMs = 0;
  /// When the producing execution reached its terminal state (epoch ms).
  long long completedAtMs = 0;
  /// True when downstream lineage references this asset — discard must
  /// refuse such records and the Dock must disable the discard action.
  bool lineageReferenced = false;
};

/// Filter for catalog queries. Zero-valued fields mean "no constraint".
struct OutputQuery
{
  /// Exact Execution Id wire form ("task-<taskId>"); empty = all executions.
  std::string executionId;
  /// Inclusive lower bound on completedAtMs (epoch ms); 0 = unbounded.
  long long fromMs = 0;
  /// Inclusive upper bound on completedAtMs (epoch ms); 0 = unbounded.
  long long toMs = 0;
  /// State filter, lowercase wire name; empty = all states.
  std::string state;
  /// Kind filter (exact match); empty = all kinds.
  std::string kind;
};

/// One page of catalog results. Ordering is stable:
/// completedAtMs descending, ties broken by assetId ascending, so cursors
/// stay meaningful across queries against an unchanged snapshot.
struct OutputPage
{
  std::vector<OutputRecord> records;
  /// Total records matching the query (independent of pagination).
  long long total = 0;
  /// Cursor for the next page; 0 when this page is the last one.
  int nextCursor = 0;
  /// Phase-2 (WP B): true when this answer came from the LINEAR fallback
  /// because a persisted reverse index was requested but missing, malformed,
  /// or stale — the catalog rebuilt the index in the same call, so the next
  /// query answers cleanly. Adapters surface this as `index: stale`.
  bool indexStale = false;
};

/// Hard pagination ceiling for every query — callers may pass a smaller
/// limit but never a larger one (GOAL 05: 分页 ≤ 200).
inline constexpr int kMaxPageSize = 200;

/// Phase-4 (WP A): candidate `sicnu.output-archive/1` ledger paths for a
/// workspace STORE path (`<dir>/<base>.governance.db`, the form
/// WorkspaceService::defaultStorePathFor produces). The phase-3 ledger
/// convention lives next to the PROJECT file
/// (`<projectPath>.output-archive.json`), and this seam cannot know which
/// project suffix was in use — so both candidates are returned, `.qgz`
/// first (the modern default). Pure path math over UTF-8: existence is the
/// caller's concern (loadArchiveLedgerNearStore in output_retention.h).
std::vector<std::string> archiveLedgerPathsForStore( const std::string &storePath );

/// Qt-free listing seam over generated outputs. The catalog holds a snapshot
/// of `OutputRecord` values; adapters (agent tools / CLI / Dock) collect that
/// snapshot from the authoritative stores (DataManager provenance +
/// governance mirror) and hand it here. Filtering, ordering, pagination and
/// lookup live in this class so every admission surface shares one seam.
///
/// Phase-2 (WP B) adds a persistent reverse index (schema
/// `sicnu.output-index/1`: executionId → assetIds[], builtAtMs epoch ms):
/// per-execution lookups answer O(1) from a hash bucket instead of scanning
/// the snapshot, every mutation (replace/add/remove) invalidates the index,
/// and a missing/stale on-disk index falls back to the linear scan with
/// OutputPage::indexStale set while rebuilding in the same frame.
class OutputCatalog
{
  public:
    /// Replaces the whole snapshot. Records with duplicate
    /// (executionId, assetId) keep the first occurrence — adapters own
    /// dedup against their source stores.
    void replaceRecords( std::vector<OutputRecord> records );

    /// Appends records, keeping the first occurrence of any duplicate
    /// (executionId, assetId) already known.
    void addRecords( const std::vector<OutputRecord> &records );

    /// Phase-2 (WP B): removes the given (executionId, assetId) pairs —
    /// discard/retention invalidation without rebuilding the whole
    /// snapshot. Unknown pairs are ignored. Invalidates the index.
    void removeRecords( const std::vector<std::pair<std::string, std::string>> &keys );

    const std::vector<OutputRecord> &records() const { return m_records; }

    /// Queries a page. `limit` is clamped to [1, kMaxPageSize] (0 → default
    /// page size 100); `cursor` is the previous page's `nextCursor` (0 =
    /// first page). A query constrained ONLY by executionId answers from the
    /// reverse index (same ordering/pagination contract as the linear path).
    OutputPage query( const OutputQuery &query, int limit, int cursor ) const;

    /// Phase-2 (WP B): O(1) execution lookup — one execution's records with
    /// the same ordering and pagination contract as query(). When the
    /// catalog holds no record snapshot but a loaded index mapping, the page
    /// answers empty with indexStale=true (the index is a directory, not a
    /// record store — adapters must collect records first).
    OutputPage queryByExecution( const std::string &executionId, int limit, int cursor ) const;

    /// Looks one record up by (executionId, assetId).
    std::optional<OutputRecord> find( const std::string &executionId, const std::string &assetId ) const;

    /// Phase-2 (WP B): persists the reverse index as `sicnu.output-index/1`
    /// (atomic: temp file + rename). Rebuilds first when invalid.
    bool saveIndex( const std::string &path ) const;

    /// Loads a persisted index. Returns true when it matches the live
    /// snapshot (fast path armed). Returns false — with the stale flag armed
    /// so the next query reports indexStale and rebuilds in the same frame —
    /// for a missing/malformed/foreign-schema file or a mapping that no
    /// longer matches the records (assets committed/discarded since).
    bool loadIndex( const std::string &path );

    /// Assets covered by the current (or last loaded) index.
    size_t indexRecordCount() const;

  private:
    /// Rebuilds the execution buckets from m_records (O(n)); called lazily
    /// on the first indexed query after any mutation.
    void rebuildIndex() const;

    std::vector<OutputRecord> m_records;
    /// Execution Id → slots into m_records. Valid while m_indexValid.
    mutable std::unordered_map<std::string, std::vector<size_t>> m_executionIndex;
    mutable bool m_indexValid = false;
    /// Total assets covered by the last build/load (indexRecordCount when
    /// the record snapshot is empty).
    mutable size_t m_indexAssetCount = 0;
    /// A loadIndex was attempted and could not be trusted — the next query
    /// answers via the linear fallback marked indexStale and rebuilds.
    mutable bool m_indexStaleRequested = false;
    /// A persisted index was loaded at least once (drives the empty-snapshot
    /// stale page contract).
    mutable bool m_indexLoaded = false;
    mutable long long m_indexBuiltAtMs = 0;
};

} // namespace sicnu::outputs
