// notification_store.cpp — see notification_store.h. SQLite-backed history
// with a memory-only fallback; both capped at kMaxRecords with the
// oldest-acknowledged-first eviction and the 250 ms merge window.
#include "app/notification_store.h"

#include <sqlite3.h>

#include <algorithm>

namespace sicnu::app
{
namespace
{

bool execSimple( sqlite3 *db, const char *sql, std::string *errorOut )
{
    char *message = nullptr;
    if ( sqlite3_exec( db, sql, nullptr, nullptr, &message ) != SQLITE_OK )
    {
        if ( errorOut )
            *errorOut = message ? message : sqlite3_errmsg( db );
        sqlite3_free( message );
        return false;
    }
    return true;
}

bool bindText( sqlite3_stmt *stmt, int index, const std::string &value )
{
    return sqlite3_bind_text( stmt, index, value.c_str(),
                              static_cast<int>( value.size() ), SQLITE_TRANSIENT )
           == SQLITE_OK;
}

bool bindInt64( sqlite3_stmt *stmt, int index, long long value )
{
    return sqlite3_bind_int64( stmt, index, value ) == SQLITE_OK;
}

// NULL column text yields nullptr; keep the fields plain empty strings.
std::string columnText( sqlite3_stmt *stmt, int index )
{
    const char *text = reinterpret_cast<const char *>( sqlite3_column_text( stmt, index ) );
    return text ? text : std::string();
}

NotificationRecord readRecord( sqlite3_stmt *stmt )
{
    NotificationRecord record;
    record.id = sqlite3_column_int64( stmt, 0 );
    record.source = columnText( stmt, 1 );
    record.severity = columnText( stmt, 2 );
    record.title = columnText( stmt, 3 );
    record.detail = columnText( stmt, 4 );
    record.createdAtMs = sqlite3_column_int64( stmt, 5 );
    record.acknowledgedAtMs = sqlite3_column_int64( stmt, 6 );
    return record;
}

} // namespace

Json::Value NotificationRecord::toJson() const
{
    Json::Value json;
    json["id"] = static_cast<Json::Int64>( id );
    json["source"] = source;
    json["severity"] = severity;
    json["title"] = title;
    json["detail"] = detail;
    json["createdAtMs"] = static_cast<Json::Int64>( createdAtMs );
    json["acknowledgedAtMs"] = static_cast<Json::Int64>( acknowledgedAtMs );
    return json;
}

NotificationStore::~NotificationStore()
{
    close();
}

NotificationStore &NotificationStore::instance()
{
    static NotificationStore store;
    return store;
}

bool NotificationStore::open( const std::string &dbPath, std::string *errorOut )
{
    std::lock_guard<std::mutex> lock( m_mutex );
    close();
    sqlite3 *db = nullptr;
    if ( sqlite3_open_v2( dbPath.c_str(), &db,
                          SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE,
                          nullptr ) != SQLITE_OK )
    {
        if ( errorOut )
            *errorOut = db ? sqlite3_errmsg( db ) : "sqlite3_open_v2 failed";
        sqlite3_close( db );
        return false;
    }
    // Forward-tolerance (review R2-16): a governance DB written by a newer
    // schema is deliberately treated read-only by GovernanceStore — this
    // connection must not mutate it either. Standalone notification DBs
    // (tests, no gov_meta) have no marker row and proceed normally.
    {
        sqlite3_stmt *stmt = nullptr;
        if ( sqlite3_prepare_v2(
                 db,
                 "SELECT value FROM gov_meta WHERE key = 'schema_version'",
                 -1, &stmt, nullptr )
             == SQLITE_OK )
        {
            if ( sqlite3_step( stmt ) == SQLITE_ROW )
            {
                const std::string version = columnText( stmt, 0 );
                sqlite3_finalize( stmt );
                const long long numeric = version.empty() ? 1 : strtoll( version.c_str(), nullptr, 10 );
                if ( numeric > 1 )
                {
                    if ( errorOut )
                        *errorOut = "governance DB schema v" + version
                            + " is read-only for this build; notifications stay session-local";
                    sqlite3_close( db );
                    return false;
                }
            }
            else
            {
                sqlite3_finalize( stmt );
            }
        }
        else
        {
            sqlite3_finalize( stmt ); // no gov_meta table → not a governance DB
        }
    }

    std::string error;
    if ( !execSimple( db, "PRAGMA busy_timeout = 5000;", &error )
         || !execSimple(
             db,
             "BEGIN;"
             "CREATE TABLE IF NOT EXISTS sicnu_notification ("
             " id INTEGER PRIMARY KEY AUTOINCREMENT,"
             " source TEXT NOT NULL,"
             " severity TEXT NOT NULL,"
             " title TEXT NOT NULL,"
             " detail TEXT NOT NULL DEFAULT '',"
             " created_at_ms INTEGER NOT NULL,"
             " acknowledged_at_ms INTEGER NOT NULL DEFAULT 0"
             ");"
             "CREATE INDEX IF NOT EXISTS sicnu_notification_created"
             " ON sicnu_notification(created_at_ms DESC);"
             "COMMIT;",
             &error ) )
    {
        if ( errorOut )
            *errorOut = error;
        sqlite3_close( db );
        return false;
    }
    m_db = db;
    m_dbPath = dbPath;
    return true;
}

void NotificationStore::close()
{
    if ( m_db )
        sqlite3_close( m_db );
    m_db = nullptr;
    m_dbPath.clear();
}

std::string NotificationStore::databasePath() const
{
    std::lock_guard<std::mutex> lock( m_mutex );
    return m_dbPath;
}

long long NotificationStore::append( const std::string &source,
                                     const std::string &severity,
                                     const std::string &title,
                                     const std::string &detail,
                                     long long createdAtMs )
{
    std::lock_guard<std::mutex> lock( m_mutex );
    return appendLocked( source, severity, title, detail, createdAtMs );
}

long long NotificationStore::appendLocked( const std::string &source,
                                           const std::string &severity,
                                           const std::string &title,
                                           const std::string &detail,
                                           long long createdAtMs )
{
    if ( createdAtMs <= 0 )
        createdAtMs = notificationNowMs();

    if ( !m_db )
    {
        // Memory-only fallback: same merge + cap semantics, session lifetime.
        // Merge guards (review R2-11): only unacknowledged rows, only
        // forward-in-time writes.
        for ( NotificationRecord &row : m_memory )
        {
            if ( row.source == source && row.severity == severity
                 && row.title == title && row.acknowledgedAtMs == 0
                 && createdAtMs >= row.createdAtMs
                 && createdAtMs - row.createdAtMs <= kMergeWindowMs )
            {
                // Bounded detail accumulation (review R2-7): keep earlier
                // distinct messages, cap the growth, latest wins on overflow.
                if ( detail.empty() || row.detail.find( detail ) != std::string::npos )
                {
                    row.createdAtMs = createdAtMs;
                }
                else if ( row.detail.size() + detail.size() < 2000 )
                {
                    row.detail += "\n· " + detail;
                    row.createdAtMs = createdAtMs;
                }
                else
                {
                    row.detail = detail;
                    row.createdAtMs = createdAtMs;
                }
                return row.id;
            }
        }
        NotificationRecord record;
        record.id = m_nextMemoryId++;
        record.source = source;
        record.severity = severity;
        record.title = title;
        record.detail = detail;
        record.createdAtMs = createdAtMs;
        m_memory.push_back( record );
        trimLocked();
        return record.id;
    }

    // Merge probe: newest stored occurrence of the same alert key that is
    // still unacknowledged and forward in time (review R2-11 — merging into
    // an acknowledged row would hide the new occurrence; time going
    // backwards must not rewind the row).
    long long mergedId = 0;
    std::string mergedDetail;
    long long latestMs = 0;
    {
        sqlite3_stmt *stmt = nullptr;
        if ( sqlite3_prepare_v2(
                 m_db,
                 "SELECT id, created_at_ms, detail FROM sicnu_notification"
                 " WHERE source = ? AND severity = ? AND title = ?"
                 " AND acknowledged_at_ms = 0"
                 " ORDER BY created_at_ms DESC, id DESC LIMIT 1",
                 -1, &stmt, nullptr )
             == SQLITE_OK )
        {
            bindText( stmt, 1, source );
            bindText( stmt, 2, severity );
            bindText( stmt, 3, title );
            if ( sqlite3_step( stmt ) == SQLITE_ROW )
            {
                mergedId = sqlite3_column_int64( stmt, 0 );
                latestMs = sqlite3_column_int64( stmt, 1 );
                mergedDetail = columnText( stmt, 2 );
                if ( createdAtMs < latestMs
                     || createdAtMs - latestMs > kMergeWindowMs )
                    mergedId = 0;
            }
        }
        sqlite3_finalize( stmt );
    }
    if ( mergedId != 0 )
    {
        std::string newDetail = mergedDetail;
        if ( detail.empty() || mergedDetail.find( detail ) != std::string::npos )
        {
            // nothing new to record
        }
        else if ( mergedDetail.size() + detail.size() < 2000 )
        {
            newDetail = mergedDetail + "\n· " + detail;
        }
        else
        {
            newDetail = detail; // saturated: latest wins, growth stays bounded
        }
        bool updated = false;
        sqlite3_stmt *stmt = nullptr;
        if ( sqlite3_prepare_v2(
                 m_db,
                 "UPDATE sicnu_notification SET detail = ?, created_at_ms = ?"
                 " WHERE id = ?",
                 -1, &stmt, nullptr )
             == SQLITE_OK )
        {
            bindText( stmt, 1, newDetail );
            bindInt64( stmt, 2, createdAtMs );
            bindInt64( stmt, 3, mergedId );
            updated = sqlite3_step( stmt ) == SQLITE_DONE;
        }
        sqlite3_finalize( stmt );
        if ( updated )
            return mergedId;
        // UPDATE lost a race (e.g. SQLITE_BUSY): fall through to a fresh
        // INSERT so the alert is never silently dropped (review R2-12).
    }

    long long newId = 0;
    {
        sqlite3_stmt *stmt = nullptr;
        if ( sqlite3_prepare_v2(
                 m_db,
                 "INSERT INTO sicnu_notification"
                 " (source, severity, title, detail, created_at_ms,"
                 "  acknowledged_at_ms) VALUES (?, ?, ?, ?, ?, 0)",
                 -1, &stmt, nullptr )
             == SQLITE_OK )
        {
            bindText( stmt, 1, source );
            bindText( stmt, 2, severity );
            bindText( stmt, 3, title );
            bindText( stmt, 4, detail );
            bindInt64( stmt, 5, createdAtMs );
            if ( sqlite3_step( stmt ) == SQLITE_DONE )
                newId = sqlite3_last_insert_rowid( m_db );
        }
        sqlite3_finalize( stmt );
    }
    trimLocked();
    return newId;
}

void NotificationStore::trimLocked()
{
    const long long overage = countsLocked().total - kMaxRecords;
    if ( overage <= 0 )
        return;
    if ( !m_db )
    {
        // Evict oldest acknowledged first, then oldest overall.
        std::vector<std::size_t> order;
        order.reserve( m_memory.size() );
        for ( std::size_t i = 0; i < m_memory.size(); ++i )
            order.push_back( i );
        std::sort( order.begin(), order.end(), [this]( std::size_t a, std::size_t b ) {
            const NotificationRecord &left = m_memory[a];
            const NotificationRecord &right = m_memory[b];
            const bool leftAcked = left.acknowledgedAtMs > 0;
            const bool rightAcked = right.acknowledgedAtMs > 0;
            if ( leftAcked != rightAcked )
                return leftAcked; // acknowledged first
            if ( left.createdAtMs != right.createdAtMs )
                return left.createdAtMs < right.createdAtMs;
            return left.id < right.id;
        } );
        std::vector<bool> evict( m_memory.size(), false );
        for ( long long i = 0; i < overage; ++i )
            evict[order[static_cast<std::size_t>( i )]] = true;
        std::vector<NotificationRecord> kept;
        kept.reserve( m_memory.size() - static_cast<std::size_t>( overage ) );
        for ( std::size_t i = 0; i < m_memory.size(); ++i )
            if ( !evict[i] )
                kept.push_back( m_memory[i] );
        m_memory.swap( kept );
        return;
    }
    sqlite3_stmt *stmt = nullptr;
    if ( sqlite3_prepare_v2(
             m_db,
             "DELETE FROM sicnu_notification WHERE id IN ("
             " SELECT id FROM ("
             "  SELECT id, CASE WHEN acknowledged_at_ms > 0 THEN 0 ELSE 1 END AS ackprio"
             "  FROM sicnu_notification"
             "  ORDER BY ackprio ASC, created_at_ms ASC, id ASC LIMIT ?"
             " ) )",
             -1, &stmt, nullptr )
         == SQLITE_OK )
    {
        bindInt64( stmt, 1, overage );
        sqlite3_step( stmt );
    }
    sqlite3_finalize( stmt );
}

std::vector<NotificationRecord> NotificationStore::list(
    const NotificationFilter &filter ) const
{
    std::lock_guard<std::mutex> lock( m_mutex );

    std::vector<NotificationRecord> rows;
    const auto matches = [&filter]( const NotificationRecord &row ) {
        if ( !filter.sources.empty()
             && std::find( filter.sources.begin(), filter.sources.end(), row.source )
                    == filter.sources.end() )
            return false;
        if ( !filter.severities.empty()
             && std::find( filter.severities.begin(), filter.severities.end(),
                           row.severity )
                    == filter.severities.end() )
            return false;
        if ( filter.unacknowledgedOnly && row.acknowledgedAtMs != 0 )
            return false;
        if ( filter.beforeMs > 0 && row.createdAtMs > filter.beforeMs )
            return false;
        return true;
    };
    const auto newerThan = []( const NotificationRecord &a, const NotificationRecord &b ) {
        if ( a.createdAtMs != b.createdAtMs )
            return a.createdAtMs > b.createdAtMs;
        return a.id > b.id;
    };

    if ( !m_db )
    {
        rows.reserve( m_memory.size() );
        for ( const NotificationRecord &row : m_memory )
            if ( matches( row ) )
                rows.push_back( row );
        std::sort( rows.begin(), rows.end(), newerThan );
        if ( filter.limit > 0
             && rows.size() > static_cast<std::size_t>( filter.limit ) )
            rows.resize( static_cast<std::size_t>( filter.limit ) );
        return rows;
    }

    std::string sql =
        "SELECT id, source, severity, title, detail, created_at_ms,"
        " acknowledged_at_ms FROM sicnu_notification";
    std::string where;
    const auto appendGroup = [ &where ]( const char *column,
                                         const std::vector<std::string> &values ) {
        if ( values.empty() )
            return;
        std::string group;
        for ( std::size_t i = 0; i < values.size(); ++i )
            group += ( i == 0 ? std::string( column ) + " = ?"
                              : std::string( " OR " ) + column + " = ?" );
        where += ( where.empty() ? " WHERE (" : " AND (" ) + group + " )";
    };
    appendGroup( "source", filter.sources );
    appendGroup( "severity", filter.severities );
    if ( filter.unacknowledgedOnly )
        where += ( where.empty() ? " WHERE acknowledged_at_ms = 0"
                                 : " AND acknowledged_at_ms = 0" );
    if ( filter.beforeMs > 0 )
        where += ( where.empty() ? " WHERE created_at_ms <= ?"
                                 : " AND created_at_ms <= ?" );
    sql += where;
    sql += " ORDER BY created_at_ms DESC, id DESC";
    if ( filter.limit > 0 )
        sql += " LIMIT ?";

    sqlite3_stmt *stmt = nullptr;
    if ( sqlite3_prepare_v2( m_db, sql.c_str(), -1, &stmt, nullptr ) == SQLITE_OK )
    {
        int index = 1;
        for ( const std::string &source : filter.sources )
            bindText( stmt, index++, source );
        for ( const std::string &severity : filter.severities )
            bindText( stmt, index++, severity );
        if ( filter.beforeMs > 0 )
            bindInt64( stmt, index++, filter.beforeMs );
        if ( filter.limit > 0 )
            bindInt64( stmt, index++, filter.limit );
        while ( sqlite3_step( stmt ) == SQLITE_ROW )
            rows.push_back( readRecord( stmt ) );
    }
    sqlite3_finalize( stmt );
    return rows;
}

bool NotificationStore::acknowledge( const std::vector<long long> &ids,
                                     long long atMs )
{
    std::lock_guard<std::mutex> lock( m_mutex );
    if ( ids.empty() )
        return false;
    if ( atMs <= 0 )
        atMs = notificationNowMs();

    if ( !m_db )
    {
        bool all = true;
        for ( long long id : ids )
        {
            bool found = false;
            for ( NotificationRecord &row : m_memory )
            {
                if ( row.id == id )
                {
                    row.acknowledgedAtMs = atMs;
                    found = true;
                    break;
                }
            }
            all = all && found;
        }
        return all;
    }

    bool all = true;
    for ( long long id : ids )
    {
        sqlite3_stmt *stmt = nullptr;
        if ( sqlite3_prepare_v2(
                 m_db,
                 "UPDATE sicnu_notification SET acknowledged_at_ms = ?"
                 " WHERE id = ?",
                 -1, &stmt, nullptr )
             == SQLITE_OK )
        {
            bindInt64( stmt, 1, atMs );
            bindInt64( stmt, 2, id );
            sqlite3_step( stmt );
            all = all && sqlite3_changes( m_db ) == 1;
        }
        else
        {
            all = false;
        }
        sqlite3_finalize( stmt );
    }
    return all;
}

long long NotificationStore::acknowledgeAll( long long beforeMs )
{
    std::lock_guard<std::mutex> lock( m_mutex );
    if ( beforeMs <= 0 )
        beforeMs = notificationNowMs();

    if ( !m_db )
    {
        long long count = 0;
        for ( NotificationRecord &row : m_memory )
        {
            if ( row.acknowledgedAtMs == 0 && row.createdAtMs <= beforeMs )
            {
                row.acknowledgedAtMs = beforeMs;
                ++count;
            }
        }
        return count;
    }

    sqlite3_stmt *stmt = nullptr;
    long long count = 0;
    if ( sqlite3_prepare_v2(
             m_db,
             "UPDATE sicnu_notification SET acknowledged_at_ms = ?"
             " WHERE acknowledged_at_ms = 0 AND created_at_ms <= ?",
             -1, &stmt, nullptr )
         == SQLITE_OK )
    {
        bindInt64( stmt, 1, beforeMs );
        bindInt64( stmt, 2, beforeMs );
        sqlite3_step( stmt );
        count = sqlite3_changes( m_db );
    }
    sqlite3_finalize( stmt );
    return count;
}

long long NotificationStore::clearAcknowledged()
{
    std::lock_guard<std::mutex> lock( m_mutex );
    if ( !m_db )
    {
        const long long removed = std::count_if(
            m_memory.begin(), m_memory.end(),
            []( const NotificationRecord &row ) { return row.acknowledgedAtMs > 0; } );
        std::vector<NotificationRecord> kept;
        kept.reserve( m_memory.size() );
        for ( NotificationRecord &row : m_memory )
            if ( row.acknowledgedAtMs == 0 )
                kept.push_back( row );
        m_memory.swap( kept );
        return removed;
    }

    sqlite3_stmt *stmt = nullptr;
    long long count = 0;
    if ( sqlite3_prepare_v2(
             m_db, "DELETE FROM sicnu_notification WHERE acknowledged_at_ms > 0",
             -1, &stmt, nullptr )
         == SQLITE_OK )
    {
        sqlite3_step( stmt );
        count = sqlite3_changes( m_db );
    }
    sqlite3_finalize( stmt );
    return count;
}

NotificationStore::Counts NotificationStore::counts() const
{
    std::lock_guard<std::mutex> lock( m_mutex );
    return countsLocked();
}

NotificationStore::Counts NotificationStore::countsLocked() const
{
    Counts counts;
    if ( !m_db )
    {
        counts.total = static_cast<long long>( m_memory.size() );
        for ( const NotificationRecord &row : m_memory )
            if ( row.acknowledgedAtMs == 0 )
                ++counts.unacknowledged;
        return counts;
    }
    sqlite3_stmt *stmt = nullptr;
    if ( sqlite3_prepare_v2(
             m_db,
             "SELECT COUNT(*),"
             " SUM(CASE WHEN acknowledged_at_ms = 0 THEN 1 ELSE 0 END)"
             " FROM sicnu_notification",
             -1, &stmt, nullptr )
         == SQLITE_OK )
    {
        if ( sqlite3_step( stmt ) == SQLITE_ROW )
        {
            counts.total = sqlite3_column_int64( stmt, 0 );
            counts.unacknowledged = sqlite3_column_int64( stmt, 1 );
        }
    }
    sqlite3_finalize( stmt );
    return counts;
}

} // namespace sicnu::app
