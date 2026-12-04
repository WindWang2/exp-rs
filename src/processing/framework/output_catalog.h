#pragma once

#include <optional>
#include <string>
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
};

/// Hard pagination ceiling for every query — callers may pass a smaller
/// limit but never a larger one (GOAL 05: 分页 ≤ 200).
inline constexpr int kMaxPageSize = 200;

/// Qt-free listing seam over generated outputs. The catalog holds a snapshot
/// of `OutputRecord` values; adapters (agent tools / CLI / Dock) collect that
/// snapshot from the authoritative stores (DataManager provenance +
/// governance mirror) and hand it here. Filtering, ordering, pagination and
/// lookup live in this class so every admission surface shares one seam.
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

    const std::vector<OutputRecord> &records() const { return m_records; }

    /// Queries a page. `limit` is clamped to [1, kMaxPageSize] (0 → default
    /// page size 100); `cursor` is the previous page's `nextCursor` (0 =
    /// first page).
    OutputPage query( const OutputQuery &query, int limit, int cursor ) const;

    /// Looks one record up by (executionId, assetId).
    std::optional<OutputRecord> find( const std::string &executionId, const std::string &assetId ) const;

  private:
    std::vector<OutputRecord> m_records;
};

} // namespace sicnu::outputs
