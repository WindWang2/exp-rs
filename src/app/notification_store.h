// notification_store.h — Qt-free persistent notification history for the
// notification center (GOAL 02 WP-A). One alert row = schema
// `sicnu.notification/1` (id, source, severity, title, detail, createdAtMs,
// acknowledgedAtMs). History lives in the workspace governance DB through a
// dedicated sqlite connection and an additive `sicnu_notification` table
// (DECISIONS D-008 — the shared GovernanceStore schema is not touched, and
// the append-only audit trail has no delete API, so a rolling cap is not
// expressible there). With no DB open the store degrades to a bounded
// in-memory buffer so the notification center still works for the session.
#pragma once

#include <json/json.h>

#include <chrono>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

struct sqlite3;

namespace sicnu::outputs
{
struct RetentionPlan;

/// Defined in output_retention.cpp (its own header is outside the GOAL 02
/// write scope — DECISIONS D-012): registers the sink that turns retention
/// dry-run plans into notification-center rows. Pass an empty std::function
/// to unregister. No notification is produced when nothing registered (e.g.
/// the CLI process).
void setRetentionDryRunSink(
    std::function<void( const RetentionPlan & )> sink );
} // namespace sicnu::outputs

namespace sicnu::app
{

/// Wall-clock epoch milliseconds, the common time base of every field below.
inline long long notificationNowMs()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::system_clock::now().time_since_epoch() )
        .count();
}

struct NotificationRecord
{
    long long id = 0;
    std::string source;
    std::string severity;
    std::string title;
    std::string detail;
    long long createdAtMs = 0;
    /// 0 = not yet acknowledged.
    long long acknowledgedAtMs = 0;

    /// Exactly the seven `sicnu.notification/1` fields, in schema order.
    Json::Value toJson() const;
};

struct NotificationFilter
{
    /// Empty = any source.
    std::vector<std::string> sources;
    /// Empty = any severity.
    std::vector<std::string> severities;
    bool unacknowledgedOnly = false;
    /// 0 = unbounded.
    long long limit = 0;
    /// Only rows created at or before this epoch ms; 0 = unbounded.
    long long beforeMs = 0;
};

class NotificationStore
{
  public:
    inline static const std::string kSchema{ "sicnu.notification/1" };
    /// Rolling history cap; overflow drops oldest acknowledged first, then
    /// oldest overall (GOAL autonomy default 4).
    static constexpr long long kMaxRecords = 1000;
    /// Writes of the same source+severity+title within this window collapse
    /// onto the existing row (latest occurrence wins).
    static constexpr long long kMergeWindowMs = 250;

    NotificationStore() = default;
    ~NotificationStore();

    NotificationStore( const NotificationStore & ) = delete;
    NotificationStore &operator=( const NotificationStore & ) = delete;

    /// Process-wide store the app surfaces (dock, alert hooks, the
    /// spatial:notifications tool) share.
    static NotificationStore &instance();

    /// Opens (or reopens) the history DB at @p dbPath — the workspace
    /// governance DB file — and creates the additive sicnu_notification
    /// table. Returns false on failure and leaves the store memory-only.
    bool open( const std::string &dbPath, std::string *errorOut = nullptr );
    void close();
    bool isOpen() const { return m_db != nullptr; }
    /// True when history is session-only (no DB open or open failed).
    bool memoryOnly() const { return m_db == nullptr; }
    std::string databasePath() const;

    /// Appends one alert; @p createdAtMs 0 means wall-clock now. Returns the
    /// row id (the existing id when the write merged into the 250 ms window).
    long long append( const std::string &source, const std::string &severity,
                      const std::string &title, const std::string &detail,
                      long long createdAtMs = 0 );

    /// Newest-first rows matching @p filter.
    std::vector<NotificationRecord> list( const NotificationFilter &filter ) const;

    bool acknowledge( const std::vector<long long> &ids, long long atMs );
    /// Acknowledges every unacknowledged row created at or before @p beforeMs
    /// (inclusive, 0 = all). Returns the number of rows acknowledged.
    long long acknowledgeAll( long long beforeMs );
    /// Deletes every acknowledged row. Returns the number removed.
    long long clearAcknowledged();

    struct Counts
    {
        long long total = 0;
        long long unacknowledged = 0;
    };
    Counts counts() const;

  private:
    long long appendLocked( const std::string &source, const std::string &severity,
                            const std::string &title, const std::string &detail,
                            long long createdAtMs );
    /// Callers hold m_mutex.
    Counts countsLocked() const;
    void trimLocked();

    mutable std::mutex m_mutex;
    sqlite3 *m_db = nullptr;
    std::string m_dbPath;
    /// Memory-only fallback (m_db == nullptr), same semantics, capped too.
    std::vector<NotificationRecord> m_memory;
    long long m_nextMemoryId = 1;
};

} // namespace sicnu::app
