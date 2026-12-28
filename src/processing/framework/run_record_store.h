// src/processing/framework/run_record_store.h
//
// Governance-DB persistence for sicnu.run-record/1 (GOAL 04 WP A) plus the
// terminal-state hook machinery every execution surface funnels through.
//
// Storage mirrors the GOAL 02 notification precedent: one dedicated sqlite
// connection and an ADDITIVE sicnu_run_record table in the workspace
// governance DB (the shared GovernanceStore schema is untouched). With no DB
// open the store degrades to a bounded in-memory buffer marked volatile
// (memoryOnly()) so the history still works for the session.
//
// Rolling cap: 10,000 records; overflow drops the OLDEST UNPINNED records
// first (pinned records are never evicted — GOAL autonomy default 4).
//
// The unit carries no QGIS/QObject dependency: the terminal hook consumes a
// TerminalRun value (plain strings / JSON), and the Qt-side conversion from
// the Task Center's AlgorithmTaskInfo lives in the caller (task_center.cpp
// hook), so CLI/test consumers never pull task_center.h or QGIS headers in.
// It is NOT strictly Qt-free — run_record_store.cpp includes execution_id.h
// (QString wire form) and the target links Qt6::Core PUBLIC (EN-01-F22).
#pragma once

#include "processing/framework/run_record.h"

#include <json/json.h>

#include <functional>
#include <list>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

struct sqlite3;

namespace sicnu::run_history
{

/// One terminal execution observation, already converted out of Qt types by
/// the caller (GOAL 04: keeps this unit Qt-free — DECISIONS D-10).
struct TerminalRun
{
    long taskId = -1;
    std::string algorithmId;
    /// "completed" | "failed" | "canceled"; empty = non-terminal → ignored.
    std::string statusName;
    /// Task Center source tag; a dispatcher note (noteTaskSurface) wins.
    std::string sourceTag;
    long long startedAtMs = 0;
    long long finishedAtMs = 0;
    Json::Value params{ Json::objectValue };
    std::vector<std::string> logLines;
    std::vector<long> parentTaskIds;
    Json::Value resultPayload{ Json::objectValue };
};

struct RunRecordFilter
{
  /// Empty = any status ("completed"/"failed"/"canceled").
  std::vector<std::string> statuses;
  /// Empty = any algorithm (exact ids).
  std::vector<std::string> algorithms;
  /// Empty = any surface (canonical names).
  std::vector<std::string> surfaces;
  /// finishedAtMs range; 0 = unbounded on that side.
  long long fromMs = 0;
  long long toMs = 0;
  /// Substring (case-insensitive) over algorithmId, executionId and the
  /// serialized parameter summary.
  std::string search;
  /// 0 = unbounded.
  long long limit = 0;
};

class RunRecordStore
{
  public:
    /// Rolling history cap; overflow drops oldest unpinned first.
    static constexpr long long kMaxRecords = 10000;

    RunRecordStore() = default;
    ~RunRecordStore();

    RunRecordStore( const RunRecordStore & ) = delete;
    RunRecordStore &operator=( const RunRecordStore & ) = delete;

    /// Process-wide store the app surfaces (dock, terminal hook, CLI) share.
    static RunRecordStore &instance();

    /// Opens (or reopens) the history DB at @p dbPath — the workspace
    /// governance DB file — creating the additive sicnu_run_record table.
    /// The connection is swapped in only on success: a failed (re)open never
    /// destroys a previously working DB. Returns false on failure and leaves
    /// the previous state untouched (memory-only when nothing was open).
    bool open( const std::string &dbPath, std::string *errorOut = nullptr );
    /// Read-only open for CLI consumers: never creates the file, table,
    /// indexes or WAL side effects. Missing run-history schema is an error.
    bool openReadOnly( const std::string &dbPath, std::string *errorOut = nullptr );
    void close();
    bool isOpen() const { return m_db != nullptr; }
    /// True when history is session-only (no DB open or open failed).
    bool memoryOnly() const { return m_db == nullptr; }

    /// Appends one record. Rows are deduplicated on executionId (a repeated
    /// terminal write for the same execution returns the existing row id).
    /// Returns 0 when the write could not land at all (DB error).
    long long append( const RunRecord &record );

    /// Newest-first records matching @p filter.
    std::vector<RunRecord> list( const RunRecordFilter &filter ) const;

    std::optional<RunRecord> find( const std::string &executionId ) const;

    /// Pins/unpins a record (pinned records survive the rolling cap).
    /// @p atMs 0 means wall-clock now. Returns true when a row changed.
    bool pin( const std::string &executionId, long long atMs = 0 );
    bool unpin( const std::string &executionId );

    struct Counts
    {
        long long total = 0;
        long long pinned = 0;
    };
    Counts counts() const;

    /// Clears the lazy-open latch so the next record write re-evaluates the
    /// store path provider (called when a new provider is installed).
    void resetOpenState();

  private:
    void ensureOpenLocked();
    /// open() with m_mutex already held (std::mutex is non-recursive).
    bool openLocked( const std::string &dbPath, std::string *errorOut,
                     bool readOnly = false );
    /// Callers hold m_mutex.
    Counts countsLocked() const;
    void trimLocked();

    mutable std::mutex m_mutex;
    sqlite3 *m_db = nullptr;
    std::string m_dbPath;
    /// Memory-only fallback (m_db == nullptr), same semantics, capped too.
    /// list + id/unpinned indexes make dedup, find/pin/unpin and oldest-unpinned
    /// eviction O(1)/O(log N) instead of an O(N) scan plus vector erase/move per
    /// completed short job (quadratic drain cliff once m_memory hits the cap).
    using MemoryRowIt = std::list<RunRecord>::iterator;
    using UnpinnedIndex =
        std::multimap<std::pair<long long, long long>, MemoryRowIt>;
    struct MemoryEntry
    {
        MemoryRowIt row;
        UnpinnedIndex::iterator unpinnedIt{};
        bool inUnpinned = false;
    };
    std::list<RunRecord> m_memory;
    std::unordered_map<std::string, MemoryEntry> m_memoryById;
    UnpinnedIndex m_memoryUnpinned;
    bool m_openAttempted = false;
};

/// Installs the provider that resolves the governance DB path the history
/// should follow (called on the first record write; empty string keeps the
/// store memory-only). Wired by the dock creator so headless processes stay
/// session-local unless they opt in.
void setRunRecordStorePathProvider( std::function<std::string()> provider );

/// Installs the sink for terminal-hook warnings (record-write failures, DB
/// open failures). Never called from the store's fast paths; the app forwards
/// to the notification center (DECISIONS D-11 — mirrors the GOAL 02
/// retention sink pattern). Unset/empty sink = silent degradation.
void setRunRecordWarningSink( std::function<void( const std::string &message )> sink );

/// Records the surface provenance of a dispatcher-mediated submission
/// (tool_call_dispatcher submit seam). The note refines the surface of the
/// terminal record written by recordTerminalRun(); entries are consumed on
/// write and capped, so unfinished tasks cannot grow it without bound.
void noteTaskSurface( long taskId, const std::string &sourceTag );

/// Task Center terminal hook entry (TaskCenter::fireTaskCompletionCallbacks):
/// writes exactly one run record for a terminal execution. Runs with an
/// empty statusName (non-terminal) or a non-positive taskId are ignored;
/// the record write never affects the task state — failures degrade to the
/// warning sink (GOAL autonomy default 2).
void recordTerminalRun( const TerminalRun &run );

} // namespace sicnu::run_history
