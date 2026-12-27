// src/processing/framework/run_record_export.cpp — see run_record_export.h.
#include "processing/framework/run_record_export.h"

#include "processing/framework/run_record_store.h"
#include "platform/durable_sidecar.h"

#include <sqlite3.h>

#include <algorithm>
#include <fstream>
#include <limits>

namespace sicnu::run_history
{

int AggregateResult::unreadableCount() const
{
    int count = 0;
    for ( const AggregateVolumeResult &volume : volumes )
    {
        if ( !volume.readable )
            ++count;
    }
    return count;
}

AggregateResult aggregateRunHistory( const std::vector<AggregateVolume> &volumes,
                                     const AggregateOptions &options )
{
    AggregateResult result;
    const int volumeCap = options.maxVolumes > 0
                              ? options.maxVolumes
                              : static_cast<int>( volumes.size() );
    for ( const AggregateVolume &volume : volumes )
    {
        if ( static_cast<int>( result.volumes.size() ) >= volumeCap )
            break;

        AggregateVolumeResult entry;
        entry.dbPath = volume.dbPath;
        entry.projectPath = volume.projectPath;
        entry.projectLabel = volume.projectLabel;

        // A throwaway store instance per volume: openReadOnly never creates
        // the file, table, indexes or a WAL side effect (query_only defense
        // in depth) and its forward tolerance turns a missing table or a
        // newer governance schema into the skip path — GOAL autonomy
        // default 2, without re-implementing any SQL here.
        RunRecordStore store;
        std::string error;
        if ( !store.openReadOnly( volume.dbPath, &error ) )
        {
            entry.error = error;
            result.volumes.push_back( std::move( entry ) );
            continue;
        }
        RunRecordFilter filter = options.filter;
        if ( options.perVolumeLimit > 0 )
            filter.limit = options.perVolumeLimit;
        entry.records = store.list( filter );
        // Silent-partial-read guard (review 2-P2): the store's list() stops
        // quietly on a mid-scan corruption (run_record_store.cpp — held by an
        // open PR). With no narrowing filter the expected row count is known
        // exactly, so a shortfall is reported instead of shown as complete.
        const bool narrowing = !filter.statuses.empty() || !filter.algorithms.empty()
                               || !filter.surfaces.empty() || filter.fromMs > 0
                               || filter.toMs > 0 || !filter.search.empty();
        if ( !narrowing )
        {
            const long long total = store.counts().total;
            const long long expected =
                options.perVolumeLimit > 0 ? std::min( total, options.perVolumeLimit )
                                           : total;
            if ( static_cast<long long>( entry.records.size() ) < expected )
            {
                entry.error = "partial read: storage layer returned "
                              + std::to_string( entry.records.size() ) + " of "
                              + std::to_string( expected )
                              + " rows (mid-scan corruption?)";
                entry.records.clear();
                result.volumes.push_back( std::move( entry ) );
                continue;
            }
        }
        entry.readable = true;
        for ( const RunRecord &record : entry.records )
            result.merged.push_back( { record, volume.projectPath, volume.projectLabel } );
        result.volumes.push_back( std::move( entry ) );
    }

    // Newest first ACROSS the volumes; deterministic ties (store order is
    // already newest-first per volume, and executionId is unique).
    std::stable_sort( result.merged.begin(), result.merged.end(),
                      []( const AggregateRunRecord &a, const AggregateRunRecord &b )
                      {
                          if ( a.record.finishedAtMs != b.record.finishedAtMs )
                              return a.record.finishedAtMs > b.record.finishedAtMs;
                          if ( a.record.startedAtMs != b.record.startedAtMs )
                              return a.record.startedAtMs > b.record.startedAtMs;
                          return a.record.executionId < b.record.executionId;
                      } );
    return result;
}

// ── Export ────────────────────────────────────────────────────────────────

namespace
{

/// RFC 4180: quote a cell when it contains separator, quote, CR or LF; a
/// quote inside doubles up. A leading = + - @ TAB CR would turn the cell
/// into a spreadsheet formula, so it is prefixed with an apostrophe — the
/// same rule and character set as csvSafeCell (cli/lab_batch_runner.cpp,
/// classroom-safety 13.0; scripts/run_classroom_batch.py::csv_safe). The
/// apostrophe must be the FIRST character or the rest still parses.
std::string csvCell( const std::string &raw )
{
    std::string safe = raw;
    if ( !safe.empty() )
    {
        switch ( safe[0] )
        {
            case '=':
            case '+':
            case '-':
            case '@':
            case '\t':
            case '\r':
                safe = "'" + safe;
                break;
            default:
                break;
        }
    }
    if ( safe.find_first_of( ",\"\r\n" ) == std::string::npos )
        return safe;
    std::string cell = "\"";
    for ( const char ch : safe )
    {
        if ( ch == '"' )
            cell += "\"\"";
        else
            cell += ch;
    }
    cell += "\"";
    return cell;
}

/// Compact JSON for CSV cells — pretty-printed cells would embed newlines
/// (legal RFC 4180, but row-scanning consumers and file size both suffer).
std::string writeCompact( const Json::Value &value )
{
    Json::StreamWriterBuilder builder;
    builder["indentation"] = "";
    return Json::writeString( builder, value );
}

std::string joinParamSummary( const std::vector<RunParamValue> &params )
{
    Json::Value array( Json::arrayValue );
    for ( const RunParamValue &param : params )
    {
        Json::Value entry( Json::objectValue );
        entry["name"] = param.name;
        entry["type"] = param.type;
        entry["value"] = param.value;
        if ( param.pathReduced )
            entry["pathReduced"] = true;
        array.append( entry );
    }
    return writeCompact( array );
}

std::string joinStringArray( const std::vector<std::string> &values )
{
    Json::Value array( Json::arrayValue );
    for ( const std::string &value : values )
        array.append( value );
    return writeCompact( array );
}

} // namespace

Json::Value exportRunsJson( const std::vector<RunRecord> &records,
                            const std::string &source, long long generatedAtMs,
                            const std::vector<std::string> *projectLabels )
{
    Json::Value document( Json::objectValue );
    document["schema"] = "sicnu.run-history-export/1";
    document["generatedAtMs"] = epochMsToJson( generatedAtMs );
    document["source"] = source;
    Json::Value rows( Json::arrayValue );
    for ( size_t i = 0; i < records.size(); ++i )
    {
        Json::Value row = records[i].toJson();
        if ( projectLabels && i < projectLabels->size() )
            row["project"] = ( *projectLabels )[i]; // additive /1 provenance
        rows.append( row );
    }
    document["count"] = static_cast<Json::Int64>( records.size() );
    document["records"] = rows;
    return document;
}

std::string exportRunsCsv( const std::vector<RunRecord> &records,
                           const std::vector<std::string> *projectLabels )
{
    static const char *const kColumns[] = { "executionId", "algorithmId",
                                            "paramSummary", "status",
                                            "startedAtMs", "finishedAtMs",
                                            "outputCount", "parentExecutionIds",
                                            "surface", "pinnedAtMs",
                                            "logTail", "metrics" };
    std::string csv;
    for ( const char *column : kColumns )
    {
        if ( column != kColumns[0] )
            csv += ',';
        csv += column;
    }
    if ( projectLabels )
        csv += ",project";
    csv += "\r\n";
    for ( size_t i = 0; i < records.size(); ++i )
    {
        const RunRecord &record = records[i];
        const Json::Value json = record.toJson();
        const auto cell = [ &json ]( const char *key )
        {
            const Json::Value value = json[key];
            if ( value.isString() )
                return value.asString();
            return writeCompact( value );
        };
        csv += csvCell( cell( "executionId" ) ); csv += ',';
        csv += csvCell( cell( "algorithmId" ) ); csv += ',';
        csv += csvCell( joinParamSummary( record.paramSummary ) ); csv += ',';
        csv += csvCell( record.status ); csv += ',';
        csv += csvCell( std::to_string( record.startedAtMs ) ); csv += ',';
        csv += csvCell( std::to_string( record.finishedAtMs ) ); csv += ',';
        csv += csvCell( std::to_string( record.outputCount ) ); csv += ',';
        csv += csvCell( joinStringArray( record.parentExecutionIds ) ); csv += ',';
        csv += csvCell( runSurfaceName( record.surface ) ); csv += ',';
        csv += csvCell( std::to_string( record.pinnedAtMs ) ); csv += ',';
        csv += csvCell( record.logTail ); csv += ',';
        csv += csvCell( writeCompact( record.metrics ) );
        if ( projectLabels )
        {
            csv += ',';
            csv += csvCell( i < projectLabels->size() ? ( *projectLabels )[i]
                                                      : std::string() );
        }
        csv += "\r\n";
    }
    return csv;
}

RunHistoryExportResult exportRunHistory( const std::vector<RunRecord> &records,
                                         const std::string &format,
                                         const std::string &outPath,
                                         const std::string &source,
                                         const std::vector<std::string> *projectLabels )
{
    RunHistoryExportResult result;
    if ( format != "csv" && format != "json" )
    {
        result.error = "unsupported export format: " + format;
        return result;
    }
    if ( outPath.empty() )
    {
        result.error = "an explicit output path is required";
        return result;
    }

    const long long now = runRecordNowMs();
    std::string bytes;
    if ( format == "csv" )
    {
        result.rows = static_cast<long long>( records.size() );
        bytes = exportRunsCsv( records, projectLabels );
    }
    else
    {
        const Json::Value document = exportRunsJson( records, source, now, projectLabels );
        result.rows = static_cast<long long>( records.size() );
        bytes = Json::writeString( Json::StreamWriterBuilder(), document );
    }

    sicnu::platform::sidecar::WriteRequest write;
    write.targetPath = outPath;
    write.bytes = bytes;
    write.lastGoodSuffix.clear();
    write.maxBytes = std::numeric_limits<std::size_t>::max();
    write.verifyReadBack = false;
    const sicnu::platform::sidecar::WriteResult written = sicnu::platform::sidecar::write( write );
    if ( !written )
    {
        result.error = "cannot write export destination: " + outPath + ": " + written.error;
        return result;
    }
    result.ok = true;
    result.bytes = std::move( bytes );
    return result;
}

// ── Prune ─────────────────────────────────────────────────────────────────

RunHistoryPrunePlan planRunHistoryPrune( const std::string &dbPath,
                                         long long olderThanDays, long long nowMs )
{
    RunHistoryPrunePlan plan;
    plan.dbPath = dbPath;
    plan.olderThanDays = olderThanDays > 0 ? olderThanDays
                                           : RunHistoryPrunePlan::kDefaultOlderThanDays;
    plan.generatedAtMs = nowMs;
    constexpr long long kMillisPerDay = 24LL * 3600 * 1000;
    constexpr long long kMaxOlderThanDays = 365000; // 1000 years, far beyond audit retention use
    if ( plan.olderThanDays > kMaxOlderThanDays )
    {
        plan.error = "older-than-days is too large: " + std::to_string( olderThanDays );
        return plan;
    }
    plan.cutoffMs = nowMs - plan.olderThanDays * kMillisPerDay;

    RunRecordStore store;
    std::string error;
    if ( !store.openReadOnly( dbPath, &error ) )
    {
        plan.error = error;
        return plan;
    }
    // Every terminal record (no time window, no limit) — the store caps the
    // table at 10,000 rows, so this is bounded.
    RunRecordFilter all;
    const std::vector<RunRecord> records = store.list( all );
    plan.total = static_cast<long long>( records.size() );
    for ( const RunRecord &record : records )
    {
        if ( record.pinnedAtMs > 0 )
            ++plan.pinned;
        else if ( record.finishedAtMs > 0 && record.finishedAtMs < plan.cutoffMs )
            plan.candidates.push_back( record.executionId );
    }
    plan.readable = true;
    return plan;
}

RunHistoryPruneResult applyRunHistoryPrune( const RunHistoryPrunePlan &plan )
{
    RunHistoryPruneResult result;
    if ( plan.candidates.empty() )
    {
        result.ok = true;
        return result;
    }

    // The deletion is the one explicitly confirmed write path (CLI --apply /
    // panel confirmation); everything stays inside one transaction so a
    // failure leaves the store byte-identical to before (GOAL autonomy
    // default 2: a failing volume rolls back alone).
    sqlite3 *db = nullptr;
    if ( sqlite3_open_v2( plan.dbPath.c_str(), &db, SQLITE_OPEN_READWRITE, nullptr )
         != SQLITE_OK )
    {
        if ( db )
            sqlite3_close( db );
        result.error = "cannot open store read-write: " + plan.dbPath;
        return result;
    }
    sqlite3_busy_timeout( db, 5000 );
    result.ok = true;
    if ( sqlite3_exec( db, "BEGIN IMMEDIATE", nullptr, nullptr, nullptr ) != SQLITE_OK )
    {
        result.error = "cannot begin prune transaction";
        result.ok = false;
    }

    static const char *const kDelete =
        "DELETE FROM sicnu_run_record WHERE execution_id = ? AND pinned_at_ms <= 0";
    for ( const std::string &executionId : plan.candidates )
    {
        if ( !result.ok )
            break;
        sqlite3_stmt *stmt = nullptr;
        if ( sqlite3_prepare_v2( db, kDelete, -1, &stmt, nullptr ) != SQLITE_OK )
        {
            result.error = "prune statement failed: "
                           + std::string( sqlite3_errmsg( db ) );
            result.ok = false;
            break;
        }
        sqlite3_bind_text( stmt, 1, executionId.c_str(), -1, SQLITE_TRANSIENT );
        if ( sqlite3_step( stmt ) != SQLITE_DONE )
        {
            result.error = "prune delete failed for " + executionId + ": "
                           + std::string( sqlite3_errmsg( db ) );
            result.ok = false;
        }
        else
        {
            result.deleted += sqlite3_changes( db );
        }
        sqlite3_finalize( stmt );
    }

    if ( result.ok )
    {
        if ( sqlite3_exec( db, "COMMIT", nullptr, nullptr, nullptr ) != SQLITE_OK )
        {
            result.error = "cannot commit prune: " + std::string( sqlite3_errmsg( db ) );
            result.ok = false;
        }
    }
    else
    {
        sqlite3_exec( db, "ROLLBACK", nullptr, nullptr, nullptr );
        result.deleted = 0;
    }
    sqlite3_close( db );
    return result;
}

} // namespace sicnu::run_history
