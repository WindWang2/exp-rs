// src/processing/framework/run_record_store.cpp — see run_record_store.h.
// SQLite-backed sicnu.run-record/1 history (additive sicnu_run_record table
// in the workspace governance DB) with a volatile memory-only fallback, plus
// the terminal-state hook machinery shared by every execution surface.
#include "platform/jsonio.h"
#include "processing/framework/run_record_store.h"

#include "processing/framework/execution_id.h"

#include <sqlite3.h>

#include <algorithm>
#include <cmath>
#include <map>

namespace sicnu::run_history
{
namespace
{

constexpr long long kMaxSurfaceNotes = 4096;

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

// Epoch-ms columns are REAL (double, #51 convention); read back through a
// double→qint64 hop so millisecond precision survives the round trip.
long long columnMs( sqlite3_stmt *stmt, int index )
{
    if ( sqlite3_column_type( stmt, index ) == SQLITE_NULL )
        return 0;
    return static_cast<long long>(
        std::llround( sqlite3_column_double( stmt, index ) ) );
}

std::vector<RunParamValue> readParamSummary( sqlite3_stmt *stmt, int index )
{
    std::vector<RunParamValue> summary;
    const std::string raw = columnText( stmt, index );
    if ( raw.empty() )
        return summary;
    // #2852: rows can be corrupted, hand-edited, or written by an older
    // schema — the reader must be total: bounded parse (the legacy Reader
    // has no depth pin and can SIGSEGV) and per-field type gates (a bare
    // asString() on an object/array throws Json::LogicError past the GUI).
    Json::Value parsed;
    if ( !sicnu::jsonio::parseBounded( raw, parsed, nullptr, 128, 16 * 1024 * 1024 ) )
        return summary;
    if ( !parsed.isArray() )
        return summary;
    for ( const Json::Value &item : parsed )
    {
        if ( !item.isObject() )
            continue;
        if ( !item["name"].isString() || !item["type"].isString() || !item["value"].isString() )
            continue;
        RunParamValue entry;
        entry.name = item["name"].asString();
        entry.type = item["type"].asString();
        entry.value = item["value"].asString();
        summary.push_back( std::move( entry ) );
    }
    return summary;
}

std::vector<std::string> readParentIds( sqlite3_stmt *stmt, int index )
{
    std::vector<std::string> parents;
    const std::string raw = columnText( stmt, index );
    if ( raw.empty() )
        return parents;
    // #2852: bounded parse — same corrupted-row discipline as the summary.
    Json::Value parsed;
    if ( !sicnu::jsonio::parseBounded( raw, parsed, nullptr, 128, 16 * 1024 * 1024 ) )
        return parents;
    if ( !parsed.isArray() )
        return parents;
    for ( const Json::Value &parent : parsed )
        if ( parent.isString() )
            parents.push_back( parent.asString() );
    return parents;
}

RunRecord readRecord( sqlite3_stmt *stmt )
{
    RunRecord record;
    record.executionId = columnText( stmt, 0 );
    record.algorithmId = columnText( stmt, 1 );
    record.paramSummary = readParamSummary( stmt, 2 );
    record.status = columnText( stmt, 3 );
    record.startedAtMs = columnMs( stmt, 4 );
    record.finishedAtMs = columnMs( stmt, 5 );
    record.outputCount = sqlite3_column_int64( stmt, 6 );
    record.parentExecutionIds = readParentIds( stmt, 7 );
    record.surface = runSurfaceFromName( columnText( stmt, 8 ) ).value_or( RunSurface::Gui );
    record.pinnedAtMs = columnMs( stmt, 9 );
    record.logTail = columnText( stmt, 10 );
    const std::string metricsRaw = columnText( stmt, 11 );
    if ( !metricsRaw.empty() )
    {
        // #2852: bounded parse — deep nesting in a metrics row must not
        // crash history refreshes.
        Json::Value parsed;
        if ( sicnu::jsonio::parseBounded( metricsRaw, parsed, nullptr, 128, 16 * 1024 * 1024 ) && parsed.isObject() )
            record.metrics = parsed;
    }
    return record;
}

Json::Value paramSummaryToJson( const std::vector<RunParamValue> &summary )
{
    Json::Value array( Json::arrayValue );
    for ( const RunParamValue &entry : summary )
    {
        Json::Value item( Json::objectValue );
        item["name"] = entry.name;
        item["type"] = entry.type;
        item["value"] = entry.value;
        array.append( item );
    }
    return array;
}

Json::Value parentIdsToJson( const std::vector<std::string> &parents )
{
    Json::Value array( Json::arrayValue );
    for ( const std::string &parent : parents )
        array.append( parent );
    return array;
}

std::string serializeOrDefault( const Json::Value &value, const char *fallback )
{
    if ( value.isNull() )
        return fallback;
    return value.toStyledString();
}

// ── Terminal-hook singletons (provider / sink / surface notes) ─────────────

std::mutex &hookMutex()
{
    static std::mutex mutex;
    return mutex;
}

std::function<std::string()> &pathProvider()
{
    static std::function<std::string()> provider;
    return provider;
}

std::function<void( const std::string & )> &warningSink()
{
    static std::function<void( const std::string & )> sink;
    return sink;
}

std::map<long, std::string> &surfaceNotes()
{
    static std::map<long, std::string> notes;
    return notes;
}

void emitWarning( const std::string &message )
{
    // X-EN-05-F12: copy the sink under the lock, invoke outside it — a
    // callback that re-enters the hook setters or noteTaskSurface() would
    // otherwise self-deadlock on the non-recursive hook mutex.
    std::function<void( const std::string & )> sink;
    {
        std::lock_guard<std::mutex> lock( hookMutex() );
        sink = warningSink();
    }
    if ( sink )
        sink( message );
}

} // namespace

RunRecordStore::~RunRecordStore()
{
    close();
}

RunRecordStore &RunRecordStore::instance()
{
    static RunRecordStore store;
    return store;
}

bool RunRecordStore::open( const std::string &dbPath, std::string *errorOut )
{
    std::lock_guard<std::mutex> lock( m_mutex );
    return openLocked( dbPath, errorOut, false );
}

bool RunRecordStore::openReadOnly( const std::string &dbPath, std::string *errorOut )
{
    std::lock_guard<std::mutex> lock( m_mutex );
    return openLocked( dbPath, errorOut, true );
}

bool RunRecordStore::openLocked( const std::string &dbPath, std::string *errorOut,
                                bool readOnly )
{
    // m_mutex held by the caller (open() or ensureOpenLocked() — std::mutex
    // is non-recursive, so the lazy-open path must not re-lock).
    // Everything opens onto the LOCAL handle below; m_db is swapped only on
    // success, so a failed (re)open never destroys a previously working
    // connection (workspace A→B→A must not degrade A to session-local).
    sqlite3 *db = nullptr;
    const int flags = readOnly ? SQLITE_OPEN_READONLY
                               : ( SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE );
    if ( sqlite3_open_v2( dbPath.c_str(), &db, flags, nullptr ) != SQLITE_OK )
    {
        if ( errorOut )
            *errorOut = db ? sqlite3_errmsg( db ) : "sqlite3_open_v2 failed";
        sqlite3_close( db );
        return false;
    }
    // Forward-tolerance (GOAL 02 precedent R2-16): a governance DB written by
    // a newer schema is read-only for this build — never mutate it.
    {
        sqlite3_stmt *stmt = nullptr;
        if ( sqlite3_prepare_v2(
                 db, "SELECT value FROM gov_meta WHERE key = 'schema_version'",
                 -1, &stmt, nullptr )
             == SQLITE_OK )
        {
            if ( sqlite3_step( stmt ) == SQLITE_ROW )
            {
                const std::string version = columnText( stmt, 0 );
                sqlite3_finalize( stmt );
                const long long numeric =
                    version.empty() ? 1 : strtoll( version.c_str(), nullptr, 10 );
                if ( numeric > 1 )
                {
                    if ( errorOut )
                        *errorOut = "governance DB schema v" + version
                            + " is read-only for this build; run history stays"
                              " session-local";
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
    if ( readOnly )
    {
        // CLI path: connection-local pragmas only — no CREATE, no WAL mode
        // switch, no schema mutation. query_only is defense in depth.
        if ( !execSimple( db, "PRAGMA busy_timeout = 5000;"
                              "PRAGMA query_only = ON;",
                          &error ) )
        {
            if ( errorOut )
                *errorOut = error;
            sqlite3_close( db );
            return false;
        }
        sqlite3_stmt *stmt = nullptr;
        bool hasTable = false;
        if ( sqlite3_prepare_v2( db,
                                 "SELECT 1 FROM sqlite_master WHERE type = 'table'"
                                 " AND name = 'sicnu_run_record'",
                                 -1, &stmt, nullptr )
             == SQLITE_OK )
        {
            hasTable = sqlite3_step( stmt ) == SQLITE_ROW;
            sqlite3_finalize( stmt );
        }
        if ( !hasTable )
        {
            if ( errorOut )
                *errorOut = "run history table not found; run the algorithm once"
                            " from the application to establish run history";
            sqlite3_close( db );
            return false;
        }
    }
    else
    {
        // WAL + NORMAL synchronous = the governance DB house style
        // (governance_store.cpp) — the additive table lives in that same file.
        if ( !execSimple( db, "PRAGMA busy_timeout = 5000;"
                              "PRAGMA journal_mode = WAL;"
                              "PRAGMA synchronous = NORMAL;",
                          &error )
             || !execSimple(
                 db,
                 "BEGIN;"
                 "CREATE TABLE IF NOT EXISTS sicnu_run_record ("
                 " id INTEGER PRIMARY KEY AUTOINCREMENT,"
                 " execution_id TEXT NOT NULL UNIQUE,"
                 " algorithm_id TEXT NOT NULL,"
                 " param_summary TEXT NOT NULL DEFAULT '[]',"
                 " status TEXT NOT NULL,"
                 " started_at_ms REAL NOT NULL DEFAULT 0,"
                 " finished_at_ms REAL NOT NULL DEFAULT 0,"
                 " output_count INTEGER NOT NULL DEFAULT 0,"
                 " parent_execution_ids TEXT NOT NULL DEFAULT '[]',"
                 " surface TEXT NOT NULL,"
                 " pinned_at_ms REAL NOT NULL DEFAULT 0,"
                 " log_tail TEXT NOT NULL DEFAULT '',"
                 " metrics TEXT NOT NULL DEFAULT '{}'"
                 ");"
                 "CREATE INDEX IF NOT EXISTS sicnu_run_record_finished"
                 " ON sicnu_run_record(finished_at_ms DESC);"
                 "CREATE INDEX IF NOT EXISTS sicnu_run_record_algorithm"
                 " ON sicnu_run_record(algorithm_id);"
                 "CREATE INDEX IF NOT EXISTS sicnu_run_record_surface"
                 " ON sicnu_run_record(surface);"
                 "COMMIT;",
                 &error ) )
        {
            if ( errorOut )
                *errorOut = error;
            sqlite3_close( db );
            return false;
        }
    }
    // Success only now: retire the previous connection, install the new one.
    if ( m_db )
        sqlite3_close( m_db );
    m_db = db;
    m_dbPath = dbPath;
    m_openAttempted = true;
    return true;
}

void RunRecordStore::close()
{
    if ( m_db )
        sqlite3_close( m_db );
    m_db = nullptr;
    m_dbPath.clear();
    // Deliberately does NOT clear m_openAttempted: the lazy-open latch must
    // survive a failed open (one warning per failed path, not per record).
    // resetOpenState() is the explicit re-arm.
}

void RunRecordStore::ensureOpenLocked()
{
    if ( m_db || m_openAttempted )
        return;
    m_openAttempted = true;
    std::string path;
    std::function<std::string()> provider;
    {
        std::lock_guard<std::mutex> hookLock( hookMutex() );
        provider = pathProvider();
    }
    if ( provider )
        path = provider();
    if ( path.empty() )
        return; // headless process without a provider stays session-local
    std::string error;
    if ( !openLocked( path, &error ) )
        emitWarning( "run history: governance DB unavailable, history is"
                     " session-local (" + error + ")" );
}

long long RunRecordStore::append( const RunRecord &record )
{
    std::lock_guard<std::mutex> lock( m_mutex );
    ensureOpenLocked();

    if ( !m_db )
    {
        // Memory-only fallback: same dedup + cap semantics, session lifetime.
        // First write wins — identical to the DB path (a repeated terminal
        // write is the idempotence backstop, not new information).
        const auto found = m_memoryById.find( record.executionId );
        if ( found != m_memoryById.end() )
            return static_cast<long long>(
                       std::distance( m_memory.begin(), found->second.row ) )
                   + 1;
        m_memory.push_back( record );
        MemoryRowIt rowIt = std::prev( m_memory.end() );
        MemoryEntry entry{ rowIt, UnpinnedIndex::iterator(), false };
        if ( rowIt->pinnedAtMs == 0 )
        {
            entry.unpinnedIt = m_memoryUnpinned.emplace(
                std::make_pair( rowIt->finishedAtMs, rowIt->startedAtMs ), rowIt );
            entry.inUnpinned = true;
        }
        m_memoryById.emplace( record.executionId, entry );
        trimLocked();
        return static_cast<long long>( m_memory.size() );
    }

    // Dedup: a repeated terminal write for the same execution returns the
    // existing row (terminal transitions are exactly-once in TaskCenter; the
    // dedup is the idempotence backstop for retry/resurrect edge cases).
    {
        sqlite3_stmt *stmt = nullptr;
        long long existing = 0;
        if ( sqlite3_prepare_v2( m_db, "SELECT id FROM sicnu_run_record WHERE"
                                      " execution_id = ?",
                                 -1, &stmt, nullptr )
             == SQLITE_OK )
        {
            bindText( stmt, 1, record.executionId );
            if ( sqlite3_step( stmt ) == SQLITE_ROW )
                existing = sqlite3_column_int64( stmt, 0 );
        }
        sqlite3_finalize( stmt );
        if ( existing != 0 )
            return existing;
    }

    long long newId = 0;
    sqlite3_stmt *stmt = nullptr;
    // OR IGNORE: a concurrent writer (second app/CLI instance on the same
    // governance DB) may insert the same execution between our SELECT above
    // and this INSERT — losing that race is a successful dedup, not a
    // failed write.
    if ( sqlite3_prepare_v2(
             m_db,
             "INSERT OR IGNORE INTO sicnu_run_record"
             " (execution_id, algorithm_id, param_summary, status,"
             "  started_at_ms, finished_at_ms, output_count,"
             "  parent_execution_ids, surface, pinned_at_ms, log_tail, metrics)"
             " VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)",
             -1, &stmt, nullptr )
         == SQLITE_OK )
    {
        bindText( stmt, 1, record.executionId );
        bindText( stmt, 2, record.algorithmId );
        bindText( stmt, 3, serializeOrDefault( paramSummaryToJson( record.paramSummary ), "[]" ) );
        bindText( stmt, 4, record.status );
        sqlite3_bind_double( stmt, 5, static_cast<double>( record.startedAtMs ) );
        sqlite3_bind_double( stmt, 6, static_cast<double>( record.finishedAtMs ) );
        bindInt64( stmt, 7, record.outputCount );
        bindText( stmt, 8, serializeOrDefault( parentIdsToJson( record.parentExecutionIds ), "[]" ) );
        bindText( stmt, 9, runSurfaceName( record.surface ) );
        sqlite3_bind_double( stmt, 10, static_cast<double>( record.pinnedAtMs ) );
        bindText( stmt, 11, record.logTail );
        bindText( stmt, 12, record.metrics.isNull() ? "{}"
                                                    : serializeOrDefault( record.metrics, "{}" ) );
        if ( sqlite3_step( stmt ) == SQLITE_DONE )
        {
            if ( sqlite3_changes( m_db ) == 0 )
            {
                // Lost the dedup race: surface the winner's row id.
                sqlite3_stmt *sel = nullptr;
                if ( sqlite3_prepare_v2( m_db, "SELECT id FROM sicnu_run_record"
                                               " WHERE execution_id = ?",
                                         -1, &sel, nullptr )
                     == SQLITE_OK )
                {
                    bindText( sel, 1, record.executionId );
                    if ( sqlite3_step( sel ) == SQLITE_ROW )
                        newId = sqlite3_column_int64( sel, 0 );
                }
                sqlite3_finalize( sel );
                sqlite3_finalize( stmt );
                return newId;
            }
            newId = sqlite3_last_insert_rowid( m_db );
        }
    }
    sqlite3_finalize( stmt );
    trimLocked();
    return newId;
}

void RunRecordStore::trimLocked()
{
    if ( !m_db )
    {
        // Evict oldest UNPINNED first (pinned rows survive; GOAL default 4).
        // Tie order among equal (finishedAtMs, startedAtMs) is multimap insertion
        // order, matching the previous first-index tie rule for appended rows.
        while ( static_cast<long long>( m_memory.size() ) > kMaxRecords )
        {
            if ( m_memoryUnpinned.empty() )
                return; // everything pinned — keep (pinned volume is bounded by usage)
            const auto uIt = m_memoryUnpinned.begin();
            MemoryRowIt rowIt = uIt->second;
            m_memoryUnpinned.erase( uIt );
            m_memoryById.erase( rowIt->executionId );
            m_memory.erase( rowIt );
        }
        return;
    }
    sqlite3_stmt *stmt = nullptr;
    const long long overage = countsLocked().total - kMaxRecords;
    if ( overage <= 0 )
        return;
    if ( sqlite3_prepare_v2(
             m_db,
             "DELETE FROM sicnu_run_record WHERE id IN ("
             " SELECT id FROM sicnu_run_record WHERE pinned_at_ms = 0"
             " ORDER BY finished_at_ms ASC, started_at_ms ASC, id ASC LIMIT ?"
             " )",
             -1, &stmt, nullptr )
         == SQLITE_OK )
    {
        bindInt64( stmt, 1, overage );
        sqlite3_step( stmt );
    }
    sqlite3_finalize( stmt );
}

std::vector<RunRecord> RunRecordStore::list( const RunRecordFilter &filter ) const
{
    std::lock_guard<std::mutex> lock( m_mutex );

    const auto matches = [&filter]( const RunRecord &row ) {
        if ( !filter.statuses.empty()
             && std::find( filter.statuses.begin(), filter.statuses.end(), row.status )
                    == filter.statuses.end() )
            return false;
        if ( !filter.algorithms.empty()
             && std::find( filter.algorithms.begin(), filter.algorithms.end(),
                           row.algorithmId )
                    == filter.algorithms.end() )
            return false;
        if ( !filter.surfaces.empty()
             && std::find( filter.surfaces.begin(), filter.surfaces.end(),
                           runSurfaceName( row.surface ) )
                    == filter.surfaces.end() )
            return false;
        if ( filter.fromMs > 0 && row.finishedAtMs < filter.fromMs )
            return false;
        if ( filter.toMs > 0 && row.finishedAtMs > filter.toMs )
            return false;
        if ( !filter.search.empty() )
        {
            const std::string needle = [&]
            {
                std::string lower = filter.search;
                std::transform( lower.begin(), lower.end(), lower.begin(),
                                []( unsigned char c ) { return static_cast<char>( std::tolower( c ) ); } );
                return lower;
            }();
            std::string haystack = row.algorithmId + " " + row.executionId + " "
                                   + serializeOrDefault( paramSummaryToJson( row.paramSummary ), "[]" );
            std::transform( haystack.begin(), haystack.end(), haystack.begin(),
                            []( unsigned char c ) { return static_cast<char>( std::tolower( c ) ); } );
            if ( haystack.find( needle ) == std::string::npos )
                return false;
        }
        return true;
    };
    const auto newerThan = []( const RunRecord &a, const RunRecord &b ) {
        if ( a.finishedAtMs != b.finishedAtMs )
            return a.finishedAtMs > b.finishedAtMs;
        return a.startedAtMs > b.startedAtMs;
    };

    if ( !m_db )
    {
        std::vector<RunRecord> rows;
        rows.reserve( m_memory.size() );
        for ( const RunRecord &row : m_memory )
            if ( matches( row ) )
                rows.push_back( row );
        std::sort( rows.begin(), rows.end(), newerThan );
        if ( filter.limit > 0 && rows.size() > static_cast<size_t>( filter.limit ) )
            rows.resize( static_cast<size_t>( filter.limit ) );
        return rows;
    }

    std::string sql =
        "SELECT execution_id, algorithm_id, param_summary, status,"
        " started_at_ms, finished_at_ms, output_count, parent_execution_ids,"
        " surface, pinned_at_ms, log_tail, metrics FROM sicnu_run_record";
    std::string where;
    const auto appendGroup = [&where]( const char *column,
                                       const std::vector<std::string> &values ) {
        if ( values.empty() )
            return;
        std::string group;
        for ( size_t i = 0; i < values.size(); ++i )
            group += ( i == 0 ? std::string( column ) + " = ?"
                              : std::string( " OR " ) + column + " = ?" );
        where += ( where.empty() ? " WHERE (" : " AND (" ) + group + " )";
    };
    appendGroup( "status", filter.statuses );
    appendGroup( "algorithm_id", filter.algorithms );
    appendGroup( "surface", filter.surfaces );
    if ( filter.fromMs > 0 )
        where += ( where.empty() ? " WHERE finished_at_ms >= ?" : " AND finished_at_ms >= ?" );
    if ( filter.toMs > 0 )
        where += ( where.empty() ? " WHERE finished_at_ms <= ?" : " AND finished_at_ms <= ?" );
    if ( !filter.search.empty() )
        where += ( where.empty() ? " WHERE (" : " AND (" )
                 + std::string( "instr(lower(algorithm_id), lower(?)) > 0" )
                 + " OR instr(lower(execution_id), lower(?)) > 0"
                 + " OR instr(lower(param_summary), lower(?)) > 0 )";
    sql += where;
    sql += " ORDER BY finished_at_ms DESC, started_at_ms DESC";
    if ( filter.limit > 0 )
        sql += " LIMIT ?";

    std::vector<RunRecord> rows;
    sqlite3_stmt *stmt = nullptr;
    if ( sqlite3_prepare_v2( m_db, sql.c_str(), -1, &stmt, nullptr ) == SQLITE_OK )
    {
        int index = 1;
        for ( const std::string &status : filter.statuses )
            bindText( stmt, index++, status );
        for ( const std::string &algorithm : filter.algorithms )
            bindText( stmt, index++, algorithm );
        for ( const std::string &surface : filter.surfaces )
            bindText( stmt, index++, surface );
        if ( filter.fromMs > 0 )
            sqlite3_bind_double( stmt, index++, static_cast<double>( filter.fromMs ) );
        if ( filter.toMs > 0 )
            sqlite3_bind_double( stmt, index++, static_cast<double>( filter.toMs ) );
        if ( !filter.search.empty() )
            for ( int i = 0; i < 3; ++i )
                bindText( stmt, index++, filter.search );
        if ( filter.limit > 0 )
            bindInt64( stmt, index++, filter.limit );
        while ( sqlite3_step( stmt ) == SQLITE_ROW )
            rows.push_back( readRecord( stmt ) );
    }
    sqlite3_finalize( stmt );
    return rows;
}

std::optional<RunRecord> RunRecordStore::find( const std::string &executionId ) const
{
    // Identity lookup has its own single-column paths (SQL equality / memory
    // scan) — cheaper than the list() projection when only one row is wanted.
    std::lock_guard<std::mutex> lock( m_mutex );
    if ( !m_db )
    {
        const auto it = m_memoryById.find( executionId );
        if ( it == m_memoryById.end() )
            return std::nullopt;
        return *it->second.row;
    }
    sqlite3_stmt *stmt = nullptr;
    std::optional<RunRecord> found;
    if ( sqlite3_prepare_v2(
             m_db,
             "SELECT execution_id, algorithm_id, param_summary, status,"
             " started_at_ms, finished_at_ms, output_count, parent_execution_ids,"
             " surface, pinned_at_ms, log_tail, metrics FROM sicnu_run_record"
             " WHERE execution_id = ?",
             -1, &stmt, nullptr )
         == SQLITE_OK )
    {
        bindText( stmt, 1, executionId );
        if ( sqlite3_step( stmt ) == SQLITE_ROW )
            found = readRecord( stmt );
    }
    sqlite3_finalize( stmt );
    return found;
}

bool RunRecordStore::pin( const std::string &executionId, long long atMs )
{
    if ( atMs <= 0 )
        atMs = runRecordNowMs();
    std::lock_guard<std::mutex> lock( m_mutex );
    if ( !m_db )
    {
        const auto it = m_memoryById.find( executionId );
        if ( it == m_memoryById.end() )
            return false;
        MemoryEntry &entry = it->second;
        entry.row->pinnedAtMs = atMs;
        if ( entry.inUnpinned )
        {
            m_memoryUnpinned.erase( entry.unpinnedIt );
            entry.inUnpinned = false;
        }
        return true;
    }
    sqlite3_stmt *stmt = nullptr;
    bool updated = false;
    if ( sqlite3_prepare_v2(
             m_db, "UPDATE sicnu_run_record SET pinned_at_ms = ? WHERE execution_id = ?",
             -1, &stmt, nullptr )
         == SQLITE_OK )
    {
        sqlite3_bind_double( stmt, 1, static_cast<double>( atMs ) );
        bindText( stmt, 2, executionId );
        sqlite3_step( stmt );
        updated = sqlite3_changes( m_db ) == 1;
    }
    sqlite3_finalize( stmt );
    return updated;
}

bool RunRecordStore::unpin( const std::string &executionId )
{
    std::lock_guard<std::mutex> lock( m_mutex );
    if ( !m_db )
    {
        const auto it = m_memoryById.find( executionId );
        if ( it == m_memoryById.end() )
            return false;
        MemoryEntry &entry = it->second;
        entry.row->pinnedAtMs = 0;
        if ( !entry.inUnpinned )
        {
            entry.unpinnedIt = m_memoryUnpinned.emplace(
                std::make_pair( entry.row->finishedAtMs, entry.row->startedAtMs ),
                entry.row );
            entry.inUnpinned = true;
        }
        return true;
    }
    sqlite3_stmt *stmt = nullptr;
    bool updated = false;
    if ( sqlite3_prepare_v2(
             m_db, "UPDATE sicnu_run_record SET pinned_at_ms = 0 WHERE execution_id = ?",
             -1, &stmt, nullptr )
         == SQLITE_OK )
    {
        bindText( stmt, 1, executionId );
        sqlite3_step( stmt );
        updated = sqlite3_changes( m_db ) == 1;
    }
    sqlite3_finalize( stmt );
    return updated;
}

RunRecordStore::Counts RunRecordStore::countsLocked() const
{
    Counts counts;
    if ( !m_db )
    {
        counts.total = static_cast<long long>( m_memory.size() );
        for ( const RunRecord &row : m_memory )
            if ( row.pinnedAtMs != 0 )
                ++counts.pinned;
        return counts;
    }
    sqlite3_stmt *stmt = nullptr;
    if ( sqlite3_prepare_v2(
             m_db,
             "SELECT COUNT(*),"
             " SUM(CASE WHEN pinned_at_ms > 0 THEN 1 ELSE 0 END)"
             " FROM sicnu_run_record",
             -1, &stmt, nullptr )
         == SQLITE_OK )
    {
        if ( sqlite3_step( stmt ) == SQLITE_ROW )
        {
            counts.total = sqlite3_column_int64( stmt, 0 );
            counts.pinned = sqlite3_column_int64( stmt, 1 );
        }
    }
    sqlite3_finalize( stmt );
    return counts;
}

RunRecordStore::Counts RunRecordStore::counts() const
{
    std::lock_guard<std::mutex> lock( m_mutex );
    return countsLocked();
}

void RunRecordStore::resetOpenState()
{
    std::lock_guard<std::mutex> lock( m_mutex );
    m_openAttempted = false;
}

void setRunRecordStorePathProvider( std::function<std::string()> provider )
{
    {
        std::lock_guard<std::mutex> lock( hookMutex() );
        pathProvider() = std::move( provider );
    }
    // A newly installed provider must be able to (re)open on the next write.
    RunRecordStore::instance().resetOpenState();
}

void setRunRecordWarningSink( std::function<void( const std::string & )> sink )
{
    std::lock_guard<std::mutex> lock( hookMutex() );
    warningSink() = std::move( sink );
}

void noteTaskSurface( long taskId, const std::string &sourceTag )
{
    if ( taskId <= 0 )
        return;
    std::lock_guard<std::mutex> lock( hookMutex() );
    auto &notes = surfaceNotes();
    if ( notes.size() >= kMaxSurfaceNotes && notes.find( taskId ) == notes.end() )
    {
        // Task ids grow monotonically — the smallest id is the oldest entry.
        notes.erase( notes.begin() );
    }
    notes[taskId] = sourceTag;
}

void recordTerminalRun( const TerminalRun &run )
{
    if ( run.statusName.empty() )
        return; // non-terminal observation — nothing to record
    if ( run.taskId <= 0 )
        return; // failure sentinels have no execution identity
    try
    {
        RunRecord record;
        record.executionId =
            sicnu::processing::ExecutionId::fromTaskId( run.taskId ).toWire().toStdString();
        record.algorithmId = run.algorithmId;
        record.status = run.statusName;
        record.startedAtMs = run.startedAtMs;
        record.finishedAtMs = run.finishedAtMs;
        record.paramSummary = sanitizeParamSummary( run.params );
        record.outputCount = countCommittedOutputs( run.resultPayload );
        record.parentExecutionIds.reserve( run.parentTaskIds.size() );
        for ( long parent : run.parentTaskIds )
            if ( parent > 0 )
                record.parentExecutionIds.push_back(
                    sicnu::processing::ExecutionId::fromTaskId( parent ).toWire().toStdString() );
        record.logTail = joinLogTail( run.logLines );
        if ( run.resultPayload.isObject() && run.resultPayload["metrics"].isObject() )
        {
            record.metrics = run.resultPayload["metrics"];
            redactCredentialKeys( record.metrics );
        }

        // Surface provenance: the dispatcher's submit-time note (exact per-flow
        // tag) wins over the generic task source tag (DECISIONS D-07/D-08).
        std::string notedTag;
        {
            std::lock_guard<std::mutex> lock( hookMutex() );
            auto &notes = surfaceNotes();
            const auto it = notes.find( run.taskId );
            if ( it != notes.end() )
            {
                notedTag = it->second;
                notes.erase( it );
            }
        }
        record.surface =
            runSurfaceFromSourceTag( !notedTag.empty() ? notedTag : run.sourceTag );

        RunRecordStore &store = RunRecordStore::instance();
        if ( store.append( record ) == 0 )
            emitWarning( "run history: record write failed for " + record.executionId );
    }
    catch ( ... )
    {
        // The terminal hook must never break task-completion delivery (the
        // completion callbacks are already erased at this point — exactly
        // once). Any failure degrades to the warning sink.
        emitWarning( "run history: record capture failed for a terminal run" );
    }
}

} // namespace sicnu::run_history
