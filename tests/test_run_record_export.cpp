/***************************************************************************
  tests/test_run_record_export.cpp — GOAL 05 WP B: run-record export and
  prune over the Qt-free run_record_export module.

  Seams under test (public surface only):
  * exportRunsJson / exportRunsCsv serialize the SAME record set (schema
    sicnu.run-history-export/1; one CSV row per JSON record, same order)
  * redaction is the record's own: basename-reduced paths and [redacted]
    credentials in both formats — export never widens exposure
  * exportRunHistory writes only to the operator-provided path and rejects
    an unknown format / empty path without touching the destination
  * planRunHistoryPrune is read-only, exempts pinned records, and defaults
    to 90 days
  * applyRunHistoryPrune deletes only the planned candidates, keeps rows
    pinned after planning, rolls back the whole store on failure
  * commandHistoryExport / commandHistoryPrune speak the ADR 0211 contract
    (exit codes, --json envelope, dry-run default, --apply required)
  * the cli_history_export_fixture's CliIO mirror stays byte-identical to
    src/cli/cli_commands.cpp (drift guard)
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <sqlite3.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <sstream>
#include <string>
#include <vector>

#include "support/sicnu_test_portability.h"

#include "cli/cli_commands.h"
#include "cli/history_commands.h"
#include "processing/framework/run_record_export.h"
#include "processing/framework/run_record_store.h"

namespace fs = std::filesystem;
using sicnu::run_history::RunHistoryExportResult;
using sicnu::run_history::RunHistoryPrunePlan;
using sicnu::run_history::RunHistoryPruneResult;
using sicnu::run_history::RunRecord;
using sicnu::run_history::RunRecordFilter;
using sicnu::run_history::RunRecordStore;
using sicnu::run_history::RunSurface;

namespace
{

int g_dirCounter = 0;

std::string uniqueDir()
{
    return ( fs::temp_directory_path()
             / ( "sicnu-run-record-export-test-"
                 + std::to_string( sicnu_test::pid() ) + "-"
                 + std::to_string( g_dirCounter++ ) ) )
        .string();
}

RunRecord makeRecord( const std::string &executionId, const std::string &algorithmId,
                      const std::string &status, long long finishedAtMs,
                      RunSurface surface = RunSurface::Gui )
{
    RunRecord record;
    record.executionId = executionId;
    record.algorithmId = algorithmId;
    record.status = status;
    record.startedAtMs = finishedAtMs - 5000;
    record.finishedAtMs = finishedAtMs;
    record.surface = surface;
    return record;
}

/// Seeds one store; every record gets one path param (reduced by the record
/// sanitizer) and one credential param ([redacted] by the same rules).
std::string seedStore( const std::string &dir, const std::string &name,
                       const std::vector<RunRecord> &records )
{
    fs::create_directories( dir );
    const std::string dbPath = ( fs::path( dir ) / ( name + ".governance.db" ) ).string();
    RunRecordStore store;
    REQUIRE( store.open( dbPath ) );
    for ( RunRecord record : records )
    {
        const Json::Value params = [ &record ]
        {
            Json::Value value( Json::objectValue );
            value["input"] = "/data/sensitive/survey.tif";
            value["token"] = "super-secret-value";
            return value;
        }();
        record.paramSummary = sicnu::run_history::sanitizeParamSummary( params );
        REQUIRE( store.append( record ) > 0 );
    }
    store.close();
    return dbPath;
}

long long daysAgoMs( long long days )
{
    return sicnu::run_history::runRecordNowMs() - days * 24LL * 3600 * 1000;
}

std::string fileText( const std::string &path )
{
    std::ifstream in( path, std::ios::binary );
    return std::string( std::istreambuf_iterator<char>( in ),
                        std::istreambuf_iterator<char>() );
}

/// Whitespace-normalized function-body extraction (the drift guard's basis).
/// From the first line containing @p signature to the first line that is
/// exactly "}" at column 0.
std::string functionBody( const std::string &text, const std::string &signature )
{
    const size_t start = text.find( signature );
    if ( start == std::string::npos )
        return {};
    size_t bodyStart = text.find( '\n', start );
    if ( bodyStart == std::string::npos )
        return {};
    ++bodyStart;
    size_t pos = bodyStart;
    while ( true )
    {
        const size_t lineEnd = text.find( '\n', pos );
        if ( lineEnd == std::string::npos )
            return {};
        const std::string line = text.substr( pos, lineEnd - pos );
        if ( line == "}" )
            return text.substr( bodyStart, lineEnd - bodyStart );
        pos = lineEnd + 1;
    }
}

std::string normalize( const std::string &text )
{
    std::string out;
    for ( const char ch : text )
    {
        if ( ch == ' ' || ch == '\t' || ch == '\r' )
            continue;
        out += ch;
    }
    return out;
}

std::string readFile( const std::string &path )
{
    std::ifstream in( path, std::ios::binary );
    std::ostringstream buffer;
    buffer << in.rdbuf();
    return buffer.str();
}

} // namespace

TEST_CASE( "json and csv exports serialize the same records in the same order",
           "[run_record_export]" )
{
    const std::string dir = uniqueDir();
    const std::string db = seedStore( dir, "proj", {
        makeRecord( "task-1", "rs:ndvi", "completed", 1000 ),
        makeRecord( "task-2", "rs:pca", "failed", 2000 ),
        makeRecord( "task-3", "rs:kmeans", "canceled", 3000 ),
    } );

    RunRecordStore store;
    REQUIRE( store.openReadOnly( db ) );
    const std::vector<RunRecord> records = store.list( RunRecordFilter{} );
    store.close();
    REQUIRE( records.size() == 3 );

    const Json::Value document = sicnu::run_history::exportRunsJson( records, db, 42 );
    CHECK( document["schema"].asString() == "sicnu.run-history-export/1" );
    CHECK( document["source"].asString() == db );
    CHECK( document["count"].asInt64() == 3 );
    CHECK( sicnu::run_history::jsonToEpochMs( document["generatedAtMs"] ) == 42 );
    REQUIRE( document["records"].size() == 3 );
    // store.list() is newest-first: the export serializes exactly that order.
    CHECK( document["records"][0]["executionId"].asString() == "task-3" );
    CHECK( document["records"][2]["executionId"].asString() == "task-1" );

    const std::string csv = sicnu::run_history::exportRunsCsv( records );
    // One header + one row per record, CRLF terminated, same order.
    REQUIRE( csv.find( "executionId,algorithmId,paramSummary,status," ) == 0 );
    std::vector<std::string> rows;
    size_t start = 0;
    while ( start < csv.size() )
    {
        const size_t end = csv.find( "\r\n", start );
        rows.push_back( csv.substr( start, end - start ) );
        start = end + 2;
    }
    REQUIRE( rows.size() == 4 ); // header + 3 records
    CHECK( rows[1].find( "task-3" ) != std::string::npos );
    CHECK( rows[3].find( "task-1" ) != std::string::npos );
}

TEST_CASE( "exports keep the record's own redaction and never widen it",
           "[run_record_export]" )
{
    const std::string dir = uniqueDir();
    const std::string db = seedStore( dir, "proj", {
        makeRecord( "task-1", "rs:ndvi", "completed", 1000 ),
    } );

    RunRecordStore store;
    REQUIRE( store.openReadOnly( db ) );
    const std::vector<RunRecord> records = store.list( RunRecordFilter{} );
    store.close();
    REQUIRE( records.size() == 1 );

    // The record layer already reduced the path and redacted the credential.
    REQUIRE( records[0].paramSummary.size() == 2 );
    bool sawPath = false;
    bool sawToken = false;
    for ( const sicnu::run_history::RunParamValue &param : records[0].paramSummary )
    {
        if ( param.name == "input" )
        {
            sawPath = true;
            // The reduced VALUE survives the store round trip; the additive
            // pathReduced flag itself is dropped by the store's persisted
            // param serialization (run_record_store.cpp is held by an open
            // PR — recorded as an OUT_OF_SCOPE master observation, and the
            // export never needs the flag: it rides the value).
            CHECK( param.value == "survey.tif" );
        }
        if ( param.name == "token" )
        {
            sawToken = true;
            CHECK( param.value == "[redacted]" );
        }
    }
    REQUIRE( sawPath );
    REQUIRE( sawToken );

    // Both export formats ride exactly those sanitized values.
    const Json::Value document = sicnu::run_history::exportRunsJson( records, db, 1 );
    const std::string paramsJson =
        Json::writeString( Json::StreamWriterBuilder(), document["records"][0]["paramSummary"] );
    const std::string csv = sicnu::run_history::exportRunsCsv( records );
    for ( const std::string &text : { paramsJson, csv } )
    {
        CHECK( text.find( "survey.tif" ) != std::string::npos );
        CHECK( text.find( "/data/sensitive" ) == std::string::npos );
        CHECK( text.find( "super-secret-value" ) == std::string::npos );
        CHECK( text.find( "[redacted]" ) != std::string::npos );
    }
}

TEST_CASE( "exportRunHistory writes the operator path and rejects bad calls",
           "[run_record_export]" )
{
    const std::string dir = uniqueDir();
    const std::string db = seedStore( dir, "proj", {
        makeRecord( "task-1", "rs:ndvi", "completed", 1000 ),
    } );
    RunRecordStore store;
    REQUIRE( store.openReadOnly( db ) );
    const std::vector<RunRecord> records = store.list( RunRecordFilter{} );
    store.close();

    const std::string jsonOut = ( fs::path( dir ) / "export.json" ).string();
    const RunHistoryExportResult jsonResult = sicnu::run_history::exportRunHistory(
        records, "json", jsonOut, db );
    REQUIRE( jsonResult.ok );
    CHECK( jsonResult.rows == 1 );
    CHECK( !fileText( jsonOut ).empty() );

    const std::string csvOut = ( fs::path( dir ) / "export.csv" ).string();
    const RunHistoryExportResult csvResult = sicnu::run_history::exportRunHistory(
        records, "csv", csvOut, db );
    REQUIRE( csvResult.ok );
    CHECK( !fileText( csvOut ).empty() );

    // Unknown format and empty path fail WITHOUT touching the destination.
    const std::string untouched = ( fs::path( dir ) / "untouched.bin" ).string();
    {
        std::ofstream out( untouched );
        out << "keep";
    }
    const std::string before = fileText( untouched );
    const RunHistoryExportResult badFormat = sicnu::run_history::exportRunHistory(
        records, "xml", untouched, db );
    CHECK_FALSE( badFormat.ok );
    CHECK( fileText( untouched ) == before );
    const RunHistoryExportResult noPath =
        sicnu::run_history::exportRunHistory( records, "json", "", db );
    CHECK_FALSE( noPath.ok );
}

TEST_CASE( "a failed staged export preserves the previous destination bytes",
           "[run_record_export][atomic]" )
{
#ifdef _WIN32
    // Same assertion as POSIX (a refused staged write must not replace the
    // previous bytes). NTFS ignores the mode bits this case clears, so the
    // failure cannot be provoked here.
    SKIP( "NTFS does not enforce POSIX directory write-permission bits" );
#else
    if ( ::geteuid() == 0 )
        return; // directory-write permissions do not constrain root
    const std::string dir = uniqueDir();
    const std::string db = seedStore( dir, "proj", {
        makeRecord( "task-1", "rs:ndvi", "completed", 1000 ),
    } );
    RunRecordStore store;
    REQUIRE( store.openReadOnly( db ) );
    const std::vector<RunRecord> records = store.list( RunRecordFilter{} );
    store.close();

    const std::string out = ( fs::path( dir ) / "export.json" ).string();
    {
        std::ofstream existing( out, std::ios::binary | std::ios::trunc );
        existing << "previous-complete-export";
    }
    fs::permissions( dir, fs::perms::owner_read | fs::perms::owner_exec,
                     fs::perm_options::replace );
    const RunHistoryExportResult result = sicnu::run_history::exportRunHistory(
        records, "json", out, db );
    fs::permissions( dir, fs::perms::owner_all, fs::perm_options::replace );

    CHECK_FALSE( result.ok );
    CHECK( fileText( out ) == "previous-complete-export" );
#endif
}

TEST_CASE( "csv cells neutralize spreadsheet formula prefixes",
           "[run_record_export]" )
{
    std::vector<RunRecord> records;
    RunRecord hostile = makeRecord( "task-1", "=cmd|'/c calc'!A1", "completed", 1000 );
    records.push_back( hostile );
    RunRecord leading = makeRecord( "task-2", "-2+3", "completed", 2000 );
    records.push_back( leading );

    const std::string csv = sicnu::run_history::exportRunsCsv( records );
    // The apostrophe must be the FIRST character (same rule as csvSafeCell).
    CHECK( csv.find( "'=cmd|'/c calc'!A1" ) != std::string::npos );
    CHECK( csv.find( "'-2+3" ) != std::string::npos );
    CHECK( csv.find( "\r\n=cmd" ) == std::string::npos );
}

TEST_CASE( "project provenance rides the aggregate export (additive /1)",
           "[run_record_export]" )
{
    const std::string dir = uniqueDir();
    const std::string db = seedStore( dir, "proj", {
        makeRecord( "task-1", "rs:ndvi", "completed", 1000 ),
        makeRecord( "task-2", "rs:pca", "failed", 2000 ),
    } );
    RunRecordStore store;
    REQUIRE( store.openReadOnly( db ) );
    const std::vector<RunRecord> records = store.list( RunRecordFilter{} );
    store.close();
    REQUIRE( records.size() == 2 );

    const std::vector<std::string> labels{ "alpha", "beta" };
    const Json::Value document =
        sicnu::run_history::exportRunsJson( records, db, 7, &labels );
    CHECK( document["records"][0]["project"].asString() == "alpha" );
    CHECK( document["records"][1]["project"].asString() == "beta" );
    // Without labels the additive member is absent (single-store exports
    // keep the exact record schema).
    const Json::Value plain = sicnu::run_history::exportRunsJson( records, db, 7 );
    CHECK( plain["records"][0].isMember( "project" ) == false );

    const std::string csv = sicnu::run_history::exportRunsCsv( records, &labels );
    CHECK( csv.find( ",project\r\n" ) != std::string::npos );
    CHECK( csv.find( ",alpha" ) != std::string::npos );

    const std::string out = ( fs::path( dir ) / "labeled.json" ).string();
    const RunHistoryExportResult result = sicnu::run_history::exportRunHistory(
        records, "json", out, db, &labels );
    REQUIRE( result.ok );
    // Styled JSON writes "key" : "value" — check member and value apart.
    const std::string written = fileText( out );
    CHECK( written.find( "\"project\"" ) != std::string::npos );
    CHECK( written.find( "alpha" ) != std::string::npos );
}

TEST_CASE( "prune plans are read-only, pin-exempt and default to 90 days",
           "[run_record_export]" )
{
    const std::string dir = uniqueDir();
    const std::string db = seedStore( dir, "proj", {
        makeRecord( "task-old", "rs:ndvi", "completed", daysAgoMs( 100 ) ),
        makeRecord( "task-pinned", "rs:pca", "completed", daysAgoMs( 100 ) ),
        makeRecord( "task-recent", "rs:pca", "completed", daysAgoMs( 1 ) ),
    } );
    {
        RunRecordStore store;
        REQUIRE( store.open( db ) );
        REQUIRE( store.pin( "task-pinned", daysAgoMs( 99 ) ) );
        store.close();
    }

    const std::string before = fileText( db );

    const RunHistoryPrunePlan plan =
        sicnu::run_history::planRunHistoryPrune( db, 90, sicnu::run_history::runRecordNowMs() );
    REQUIRE( plan.readable );
    CHECK( plan.total == 3 );
    CHECK( plan.pinned == 1 );
    REQUIRE( plan.candidates.size() == 1 );
    CHECK( plan.candidates[0] == "task-old" );

    // Reading the plan must not change a single byte of the store.
    CHECK( fileText( db ) == before );

    // The default (olderThanDays <= 0) is 90 days.
    const RunHistoryPrunePlan defaulted =
        sicnu::run_history::planRunHistoryPrune( db, 0, sicnu::run_history::runRecordNowMs() );
    CHECK( defaulted.olderThanDays == RunHistoryPrunePlan::kDefaultOlderThanDays );
    CHECK( defaulted.candidates.size() == plan.candidates.size() );
}

TEST_CASE( "prune rejects older-than values outside the bounded retention range",
           "[run_record_export][overflow]" )
{
    const std::string dir = uniqueDir();
    const std::string db = seedStore( dir, "proj", {
        makeRecord( "task-old", "rs:ndvi", "completed", daysAgoMs( 100 ) ),
    } );
    constexpr long long kOverflowingDays =
        std::numeric_limits<long long>::max() / ( 24LL * 3600 * 1000 ) + 1;
    const RunHistoryPrunePlan plan = sicnu::run_history::planRunHistoryPrune(
        db, kOverflowingDays, sicnu::run_history::runRecordNowMs() );
    CHECK_FALSE( plan.readable );
    CHECK( plan.error.find( "too large" ) != std::string::npos );
}

TEST_CASE( "apply deletes only the candidates; a pin after planning survives",
           "[run_record_export]" )
{
    const std::string dir = uniqueDir();
    const std::string db = seedStore( dir, "proj", {
        makeRecord( "task-old", "rs:ndvi", "completed", daysAgoMs( 100 ) ),
        makeRecord( "task-late-pinned", "rs:pca", "completed", daysAgoMs( 100 ) ),
        makeRecord( "task-recent", "rs:pca", "completed", daysAgoMs( 1 ) ),
    } );

    RunHistoryPrunePlan plan =
        sicnu::run_history::planRunHistoryPrune( db, 90, sicnu::run_history::runRecordNowMs() );
    REQUIRE( plan.readable );
    CHECK( plan.candidates.size() == 2 );

    // A pin that lands between plan and apply must keep the row alive.
    {
        RunRecordStore store;
        REQUIRE( store.open( db ) );
        REQUIRE( store.pin( "task-late-pinned" ) );
        store.close();
    }

    const RunHistoryPruneResult result = sicnu::run_history::applyRunHistoryPrune( plan );
    REQUIRE( result.ok );
    CHECK( result.deleted == 1 );

    RunRecordStore store;
    REQUIRE( store.openReadOnly( db ) );
    CHECK( store.find( "task-old" ) == std::nullopt );
    CHECK( store.find( "task-late-pinned" ).has_value() );
    CHECK( store.find( "task-recent" ).has_value() );
    CHECK( store.counts().total == 2 );
    store.close();

    // An empty plan is a clean no-op.
    const RunHistoryPrunePlan empty =
        sicnu::run_history::planRunHistoryPrune( db, 90, sicnu::run_history::runRecordNowMs() );
    CHECK( empty.candidates.empty() );
    const RunHistoryPruneResult noop = sicnu::run_history::applyRunHistoryPrune( empty );
    CHECK( noop.ok );
    CHECK( noop.deleted == 0 );
}

TEST_CASE( "a failing prune rolls the whole store back", "[run_record_export]" )
{
    const std::string dir = uniqueDir();
    const std::string db = seedStore( dir, "proj", {
        // list() orders newest-first, so task-first is deleted before
        // task-second although both are prune candidates.
        makeRecord( "task-first", "rs:ndvi", "completed", daysAgoMs( 99 ) ),
        makeRecord( "task-second", "rs:pca", "completed", daysAgoMs( 100 ) ),
    } );
    RunHistoryPrunePlan plan =
        sicnu::run_history::planRunHistoryPrune( db, 90, sicnu::run_history::runRecordNowMs() );
    REQUIRE( plan.readable );
    REQUIRE( plan.candidates.size() == 2 );

    // Inject failure only on the second DELETE. Without the transaction this
    // leaves task-first committed-deleted and the test still cannot pass; with
    // the documented transaction both rows survive the failed apply.
    {
        sqlite3 *raw = nullptr;
        REQUIRE( sqlite3_open_v2( db.c_str(), &raw, SQLITE_OPEN_READWRITE, nullptr )
                 == SQLITE_OK );
        char *error = nullptr;
        REQUIRE( sqlite3_exec( raw,
                               "CREATE TRIGGER fail_second_prune_delete BEFORE DELETE"
                               " ON sicnu_run_record"
                               " WHEN OLD.execution_id = 'task-second'"
                               " BEGIN SELECT RAISE(FAIL, 'injected prune failure'); END",
                               nullptr, nullptr, &error )
                 == SQLITE_OK );
        sqlite3_free( error );
        sqlite3_close( raw );
    }

    const RunHistoryPruneResult result = sicnu::run_history::applyRunHistoryPrune( plan );
    CHECK_FALSE( result.ok );
    CHECK( result.deleted == 0 );
    CHECK( !result.error.empty() );

    RunRecordStore store;
    REQUIRE( store.openReadOnly( db ) );
    CHECK( store.find( "task-first" ).has_value() );
    CHECK( store.find( "task-second" ).has_value() );
    store.close();
}

TEST_CASE( "commandHistoryExport speaks the ADR 0211 contract", "[run_record_export]" )
{
    const std::string dir = uniqueDir();
    const std::string db = seedStore( dir, "proj", {
        makeRecord( "task-1", "rs:ndvi", "completed", 1000 ),
        makeRecord( "task-2", "rs:pca", "failed", 2000 ),
    } );
    const QString target = QString::fromStdString( db );

    sicnu::cli::CliIO io;
    io.json = true;
    io.quiet = true;

    const QString out = QString::fromStdString( ( fs::path( dir ) / "out.json" ).string() );
    const QString csvOut = QString::fromStdString( ( fs::path( dir ) / "out.csv" ).string() );

    CHECK( sicnu::cli::commandHistoryExport( { target, "--out=" + out }, io ) == 6 );
    CHECK( sicnu::cli::commandHistoryExport( { target, "--format=xml", "--out=" + out }, io ) == 6 );
    CHECK( sicnu::cli::commandHistoryExport( { target, "--format=json" }, io ) == 6 );
    CHECK( sicnu::cli::commandHistoryExport( { "--format=json", "--out=" + out }, io ) == 6 );
    CHECK( sicnu::cli::commandHistoryExport(
               { QString::fromStdString( ( fs::path( dir ) / "nope.qgz" ).string() ),
                 "--format=json", "--out=" + out },
               io ) == 6 );
    CHECK( sicnu::cli::commandHistoryExport(
               { QString::fromStdString( ( fs::path( dir ) / "nogovernance.db" ).string() ),
                 "--format=json", "--out=" + out },
               io ) == 6 );

    REQUIRE( sicnu::cli::commandHistoryExport( { target, "--format=json", "--out=" + out },
                                               io ) == 0 );
    CHECK( !fileText( out.toStdString() ).empty() );
    REQUIRE( sicnu::cli::commandHistoryExport( { target, "--format=csv", "--out=" + csvOut },
                                               io ) == 0 );
    CHECK( fileText( csvOut.toStdString() ).find( "task-1" ) != std::string::npos );

    // The list filters ride along: a filtered export exports the projection.
    const QString filteredOut =
        QString::fromStdString( ( fs::path( dir ) / "filtered.json" ).string() );
    REQUIRE( sicnu::cli::commandHistoryExport(
                 { target, "--format=json", "--out=" + filteredOut,
                   "--status=failed" },
                 io ) == 0 );
    const std::string filtered = fileText( filteredOut.toStdString() );
    CHECK( filtered.find( "task-2" ) != std::string::npos );
    CHECK( filtered.find( "task-1" ) == std::string::npos );

    // The export never creates or appends: a missing store is a usage error.
    CHECK( sicnu::cli::commandHistoryExport(
               { QString::fromStdString( ( fs::path( dir ) / "ghost.governance.db" ).string() ),
                 "--format=json", "--out=" + out },
               io ) == 6 );
}

TEST_CASE( "commandHistoryPrune is dry-run by default and applies only on request",
           "[run_record_export]" )
{
    const std::string dir = uniqueDir();
    const std::string db = seedStore( dir, "proj", {
        makeRecord( "task-old", "rs:ndvi", "completed", daysAgoMs( 100 ) ),
        makeRecord( "task-recent", "rs:pca", "completed", daysAgoMs( 1 ) ),
    } );
    const QString target = QString::fromStdString( db );
    sicnu::cli::CliIO io;
    io.json = true;
    io.quiet = true;

    CHECK( sicnu::cli::commandHistoryPrune( { target, "--older-than=abc" }, io ) == 6 );
    CHECK( sicnu::cli::commandHistoryPrune( { target, "--older-than=0" }, io ) == 6 );
    CHECK( sicnu::cli::commandHistoryPrune( { target, "--dry-run", "--apply" }, io ) == 6 );

    // Dry-run (explicit or implicit) must not delete anything.
    REQUIRE( sicnu::cli::commandHistoryPrune( { target }, io ) == 0 );
    {
        RunRecordStore store;
        REQUIRE( store.openReadOnly( db ) );
        CHECK( store.counts().total == 2 );
        store.close();
    }
    REQUIRE( sicnu::cli::commandHistoryPrune( { target, "--dry-run" }, io ) == 0 );
    {
        RunRecordStore store;
        REQUIRE( store.openReadOnly( db ) );
        CHECK( store.counts().total == 2 );
        store.close();
    }

    // Explicit --apply executes the plan.
    REQUIRE( sicnu::cli::commandHistoryPrune( { target, "--older-than=90", "--apply" },
                                              io ) == 0 );
    {
        RunRecordStore store;
        REQUIRE( store.openReadOnly( db ) );
        CHECK( store.counts().total == 1 );
        CHECK( store.find( "task-old" ) == std::nullopt );
        CHECK( store.find( "task-recent" ).has_value() );
        store.close();
    }
}

TEST_CASE( "the fixture CliIO mirror stays identical to cli_commands.cpp",
           "[run_record_export][drift_guard]" )
{
    const std::string root = std::string( CMAKE_SOURCE_DIR );
    const std::string real = readFile( root + "/src/cli/cli_commands.cpp" );
    const std::string mirror = readFile( root + "/tests/cli_history_export_cli_io.cpp" );
    REQUIRE( !real.empty() );
    REQUIRE( !mirror.empty() );
    for ( const std::string signature :
          { std::string( "int CliIO::finish(" ), std::string( "void CliIO::reportProgress(" ),
            std::string( "void CliIO::reportLog(" ) } )
    {
        const std::string expected = normalize( functionBody( real, signature ) );
        const std::string actual = normalize( functionBody( mirror, signature ) );
        INFO( "signature: " << signature );
        REQUIRE( !expected.empty() );
        CHECK( expected == actual );
    }
}
