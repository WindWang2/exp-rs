// tests/test_run_record_store.cpp — GOAL 04 WP A: sicnu.run-record/1 store
// semantics and the terminal-state hook: newest-first listing with all four
// filters, execution-id dedup, pin/unpin surviving reopen, the 10,000-record
// rolling cap dropping oldest-unpinned first, the volatile memory-only
// fallback with its warning sink, the four-surface terminal hook (gui/cli/
// mcp/pi — GOAL completion gate 1) with dispatcher surface notes, and the
// real TaskCenter integration path.
#include "support/exprs_test_env.h"
#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>
#include "support/task_center_lifecycle.h"

#include <QDateTime>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>
#include <QVariantMap>

#include <atomic>
#include <chrono>
#include <fstream>
#include <thread>
#include <filesystem>
#include <string>
#include <vector>

#include "support/sicnu_test_portability.h"

#include "processing/framework/run_record_store.h"
#include "processing/framework/task_center.h"
#include "processing/framework/atomic_algorithm_registry.h"
#include "jobs/job_engine.h"

#include <json/json.h>

using sicnu::run_history::RunRecord;
using sicnu::run_history::RunRecordFilter;
using sicnu::run_history::RunRecordStore;
using sicnu::run_history::RunSurface;

namespace
{

int g_dbCounter = 0;

std::string uniqueDbPath()
{
    std::string path = ( std::filesystem::temp_directory_path()
                         / ( "sicnu-run-record-test-"
                             + std::to_string( static_cast<int>( sicnu_test::pid() ) ) + "-"
                             + std::to_string( g_dbCounter++ ) + ".db" ) )
                       .string();
    // TE-16-F10: remove every DB file (and SQLite sidecars) at process exit.
    struct DbRegistry
    {
        std::vector<std::string> paths;
        ~DbRegistry()
        {
            std::error_code ec;
            for ( const auto &p : paths )
                for ( const char *suffix : { "", "-wal", "-shm", "-journal" } )
                    std::filesystem::remove( p + suffix, ec );
        }
    };
    static DbRegistry dbRegistry;
    dbRegistry.paths.push_back( path );
    return path;
}

RunRecord makeRecord( const std::string &executionId, const std::string &algorithmId,
                      const std::string &status, long long finishedAtMs,
                      RunSurface surface = RunSurface::Gui,
                      long long pinnedAtMs = 0 )
{
    RunRecord record;
    record.executionId = executionId;
    record.algorithmId = algorithmId;
    record.status = status;
    record.startedAtMs = finishedAtMs - 1000;
    record.finishedAtMs = finishedAtMs;
    record.surface = surface;
    record.pinnedAtMs = pinnedAtMs;
    return record;
}

/// RAII singleton hygiene for the terminal-hook tests: every test starts and
/// ends with a closed, provider-less instance.
class StoreGuard
{
  public:
    explicit StoreGuard( std::string providerPath )
    {
        RunRecordStore::instance().close();
        RunRecordStore::instance().resetOpenState();
        sicnu::run_history::setRunRecordStorePathProvider(
            [path = std::move( providerPath )] { return path; } );
    }
    ~StoreGuard()
    {
        sicnu::run_history::setRunRecordWarningSink( {} );
        sicnu::run_history::setRunRecordStorePathProvider( {} );
        RunRecordStore::instance().close();
        RunRecordStore::instance().resetOpenState();
    }
};

sicnu::run_history::TerminalRun terminalRun( long taskId, const char *algorithmId,
                                             const char *statusName,
                                             const char *source )
{
    sicnu::run_history::TerminalRun run;
    run.taskId = taskId;
    run.algorithmId = algorithmId;
    run.statusName = statusName;
    run.sourceTag = source;
    run.startedAtMs = 1766220000000LL + taskId;
    run.finishedAtMs = 1766220005000LL + taskId;
    run.params["input"] = "/data/scene.tif";
    run.params["threshold"] = 0.35;
    run.logLines = { "log line one", "log line two" };
    return run;
}

} // namespace

TEST_CASE( "Store round trip: newest-first listing with filters",
           "[run_history][store]" )
{
    RunRecordStore store;
    const std::string dbPath = uniqueDbPath();
    REQUIRE( store.open( dbPath ) );
    REQUIRE_FALSE( store.memoryOnly() );

    REQUIRE( store.append( makeRecord( "task-1", "rs:ndvi", "completed", 1000, RunSurface::Gui ) ) > 0 );
    REQUIRE( store.append( makeRecord( "task-2", "rs:pca", "failed", 2000, RunSurface::Cli ) ) > 0 );
    REQUIRE( store.append( makeRecord( "task-3", "rs:ndvi", "canceled", 3000, RunSurface::Mcp ) ) > 0 );
    REQUIRE( store.append( makeRecord( "task-4", "rs:kmeans", "completed", 4000, RunSurface::Pi ) ) > 0 );

    const std::vector<RunRecord> all = store.list( {} );
    REQUIRE( all.size() == 4 );
    REQUIRE( all[0].executionId == "task-4" ); // newest first
    REQUIRE( all[3].executionId == "task-1" );
    REQUIRE( all[0].surface == RunSurface::Pi );
    REQUIRE( all[3].startedAtMs == 0 );
    REQUIRE( all[3].finishedAtMs == 1000 );

    // Status filter.
    RunRecordFilter failedOnly;
    failedOnly.statuses = { "failed" };
    const std::vector<RunRecord> failed = store.list( failedOnly );
    REQUIRE( failed.size() == 1 );
    REQUIRE( failed[0].executionId == "task-2" );

    // Algorithm filter (ANY-of).
    RunRecordFilter ndviFamily;
    ndviFamily.algorithms = { "rs:ndvi", "rs:kmeans" };
    REQUIRE( store.list( ndviFamily ).size() == 3 );

    // Surface filter.
    RunRecordFilter cliOnly;
    cliOnly.surfaces = { "cli" };
    const std::vector<RunRecord> cli = store.list( cliOnly );
    REQUIRE( cli.size() == 1 );
    REQUIRE( cli[0].algorithmId == "rs:pca" );

    // Time range filter on finishedAtMs.
    RunRecordFilter window;
    window.fromMs = 1500;
    window.toMs = 3500;
    REQUIRE( store.list( window ).size() == 2 );

    // Substring search over algorithm id / execution id / parameter summary.
    RunRecordFilter search;
    search.search = "PCA";
    REQUIRE( store.list( search ).size() == 1 );
    search.search = "task-3";
    REQUIRE( store.list( search ).size() == 1 );
    search.search = "no-such-thing";
    REQUIRE( store.list( search ).empty() );

    // Limit clamps after ordering.
    RunRecordFilter limited;
    limited.limit = 2;
    const std::vector<RunRecord> two = store.list( limited );
    REQUIRE( two.size() == 2 );
    REQUIRE( two[0].executionId == "task-4" );

    // find() round trip.
    const std::optional<RunRecord> found = store.find( "task-2" );
    REQUIRE( found.has_value() );
    REQUIRE( found->status == "failed" );
    REQUIRE( found->surface == RunSurface::Cli );
    REQUIRE_FALSE( store.find( "task-999" ).has_value() );

    // Counts.
    const auto counts = store.counts();
    REQUIRE( counts.total == 4 );
    REQUIRE( counts.pinned == 0 );
}

TEST_CASE( "Append deduplicates on executionId", "[run_history][store]" )
{
    RunRecordStore store;
    REQUIRE( store.open( uniqueDbPath() ) );

    const long long first = store.append( makeRecord( "task-7", "rs:ndvi", "completed", 5000 ) );
    REQUIRE( first > 0 );
    // A repeated terminal write for the same execution is absorbed.
    const long long again = store.append( makeRecord( "task-7", "rs:ndvi", "completed", 6000 ) );
    REQUIRE( again == first );
    REQUIRE( store.counts().total == 1 );
    REQUIRE( store.find( "task-7" )->finishedAtMs == 5000 ); // first write wins
}

TEST_CASE( "Pin and unpin survive reopen; pinned rows survive the rolling cap",
           "[run_history][store][cap]" )
{
    const std::string dbPath = uniqueDbPath();
    const long long pinnedAt = 1766220100000LL;

    // Seed: the oldest record pinned, the rest unpinned.
    {
        RunRecordStore store;
        REQUIRE( store.open( dbPath ) );
        REQUIRE( store.append( makeRecord( "task-1", "rs:old", "completed", 100, RunSurface::Gui, pinnedAt ) ) > 0 );
        REQUIRE( store.append( makeRecord( "task-2", "rs:older", "completed", 50 ) ) > 0 );
        REQUIRE( store.counts().pinned == 1 );
        // Unknown ids and double-pin/unpin are truthful no-ops or row ops.
        REQUIRE_FALSE( store.pin( "task-404", pinnedAt ) );
        REQUIRE( store.unpin( "task-2" ) );
        REQUIRE( store.pin( "task-2" ) );
    }

    // Reopen: pin state persisted.
    {
        RunRecordStore store;
        REQUIRE( store.open( dbPath ) );
        REQUIRE( store.find( "task-1" )->pinnedAtMs == pinnedAt );
        REQUIRE( store.find( "task-2" )->pinnedAtMs > 0 );
        // Unpin → pin cycle on a reopened row.
        REQUIRE( store.unpin( "task-1" ) );
        REQUIRE( store.find( "task-1" )->pinnedAtMs == 0 );
        REQUIRE( store.pin( "task-1", pinnedAt ) );
        REQUIRE_FALSE( store.unpin( "task-404" ) );

        for ( long long i = 0; i < RunRecordStore::kMaxRecords + 5; ++i )
        {
            RunRecord record = makeRecord( "task-bulk-" + std::to_string( i ),
                                           "rs:bulk", "completed", 1000 + i );
            REQUIRE( store.append( record ) > 0 );
        }
        // Cap: exactly kMaxRecords retained; oldest UNPINNED dropped first —
        // the pinned row survives even though it is the oldest record overall.
        REQUIRE( store.counts().total == RunRecordStore::kMaxRecords );
        REQUIRE( store.find( "task-1" ).has_value() );
        REQUIRE( store.find( "task-1" )->pinnedAtMs == pinnedAt );
        REQUIRE_FALSE( store.find( "task-bulk-0" ).has_value() ); // oldest unpinned, evicted
        REQUIRE( store.find( "task-bulk-9999" ).has_value() );    // newest, kept
        REQUIRE( store.find( "task-2" ).has_value() );
    }
}

TEST_CASE( "Memory-only fallback marks the store volatile and still serves queries",
           "[run_history][store][volatile]" )
{
    RunRecordStore store; // never opened
    REQUIRE( store.memoryOnly() );
    REQUIRE( store.append( makeRecord( "task-m1", "rs:ndvi", "completed", 7000, RunSurface::Cli ) ) > 0 );
    REQUIRE( store.memoryOnly() );
    REQUIRE( store.counts().total == 1 );
    const std::vector<RunRecord> rows = store.list( {} );
    REQUIRE( rows.size() == 1 );
    REQUIRE( rows[0].executionId == "task-m1" );
    REQUIRE( rows[0].surface == RunSurface::Cli );

    // Memory rows also dedup.
    store.append( makeRecord( "task-m1", "rs:ndvi", "completed", 8000 ) );
    REQUIRE( store.counts().total == 1 );
}

TEST_CASE( "Terminal hook writes one record per surface across gui/cli/mcp/pi",
           "[run_history][hook][surfaces]" )
{
    StoreGuard guard( uniqueDbPath() );

    sicnu::run_history::recordTerminalRun(
        terminalRun( 11, "rs:ndvi", "completed", "gui" ) );
    sicnu::run_history::recordTerminalRun(
        terminalRun( 12, "rs:pca", "failed", "cli" ) );
    sicnu::run_history::recordTerminalRun(
        terminalRun( 13, "rs:kmeans", "completed", "mcp" ) );
    sicnu::run_history::recordTerminalRun(
        terminalRun( 14, "rs:ndvi", "canceled", "agent" ) );

    RunRecordStore &store = RunRecordStore::instance();
    REQUIRE( store.counts().total == 4 );
    const std::vector<RunRecord> rows = store.list( {} );
    REQUIRE( rows.size() == 4 );
    REQUIRE( rows[0].executionId == "task-14" ); // newest first
    REQUIRE( rows[0].surface == RunSurface::Pi ); // copilot tag "agent" → pi
    // Surface + algorithm + sanitization + ms precision all in one row.
    const std::optional<RunRecord> gui = store.find( "task-11" );
    REQUIRE( gui.has_value() );
    REQUIRE( gui->surface == RunSurface::Gui );
    REQUIRE( gui->algorithmId == "rs:ndvi" );
    REQUIRE( gui->startedAtMs == 1766220000000LL + 11 );
    REQUIRE( gui->finishedAtMs == 1766220005000LL + 11 );
    REQUIRE( gui->status == "completed" );
    bool pathSanitized = false;
    for ( const auto &param : gui->paramSummary )
    {
        REQUIRE( param.value.find( "/data/" ) == std::string::npos );
        if ( param.name == "input" && param.value == "scene.tif" )
            pathSanitized = true;
    }
    REQUIRE( pathSanitized );
    REQUIRE( gui->logTail == "log line one\nlog line two" );

    // Non-terminal observations (empty status name) never write.
    sicnu::run_history::recordTerminalRun(
        terminalRun( 15, "rs:ndvi", "", "gui" ) );
    REQUIRE( store.counts().total == 4 );

    // Failure sentinels (taskId <= 0) never write.
    sicnu::run_history::recordTerminalRun(
        terminalRun( -1, "rs:ndvi", "failed", "gui" ) );
    REQUIRE( store.counts().total == 4 );
}

TEST_CASE( "Dispatcher surface note refines the terminal record and is consumed once",
           "[run_history][hook][note]" )
{
    StoreGuard guard( uniqueDbPath() );
    RunRecordStore &store = RunRecordStore::instance();

    // MCP server tags its dispatcher "mcp" — the note wins over the task tag.
    sicnu::run_history::noteTaskSurface( 21, "mcp" );
    sicnu::run_history::recordTerminalRun(
        terminalRun( 21, "rs:ndvi", "completed", "gui" ) );
    REQUIRE( store.find( "task-21" )->surface == RunSurface::Mcp );

    // The note is consumed by the write: a second terminal write for the
    // same execution dedups, so the original surface is preserved.
    REQUIRE( store.counts().total == 1 );

    // Unknown task ids and empty tags are ignored; machinery tags map to gui.
    sicnu::run_history::noteTaskSurface( -5, "mcp" );
    sicnu::run_history::recordTerminalRun(
        terminalRun( 22, "rs:pca", "failed", "workflow" ) );
    REQUIRE( store.find( "task-22" )->surface == RunSurface::Gui );
}

TEST_CASE( "Record-write failures degrade to the warning sink without affecting the caller",
           "[run_history][hook][warnings]" )
{
    // Provider returns an un-openable path (a directory) — the store falls
    // back to the volatile buffer and emits exactly one warning.
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    StoreGuard guard( dir.path().toStdString() ); // open() fails: it's a directory

    std::atomic<int> warnings{ 0 };
    sicnu::run_history::setRunRecordWarningSink(
        [&warnings]( const std::string &message )
        {
            ++warnings;
            REQUIRE( message.find( "governance DB unavailable" ) != std::string::npos );
        } );

    sicnu::run_history::recordTerminalRun(
        terminalRun( 31, "rs:ndvi", "completed", "gui" ) );
    REQUIRE( warnings.load() == 1 ); // only the open failure, not per record
    REQUIRE( RunRecordStore::instance().memoryOnly() );

    // The record still landed (volatile), and no further warnings fire.
    REQUIRE( RunRecordStore::instance().find( "task-31" ).has_value() );
    sicnu::run_history::recordTerminalRun(
        terminalRun( 32, "rs:pca", "failed", "cli" ) );
    REQUIRE( warnings.load() == 1 );
    REQUIRE( RunRecordStore::instance().counts().total == 2 );
}

TEST_CASE( "TaskCenter integration: a real terminal task lands one sanitized record",
           "[run_history][hook][taskcenter]" )
{
    StoreGuard guard( uniqueDbPath() );

    sicnu::processing::AtomicAlgorithmRegistry::instance().reset();
    class HookStubAdapter : public sicnu::processing::AtomicAlgorithmAdapter
    {
      public:
        std::string algorithmId() const override { return "stub:run_history_hook"; }
        sicnu::processing::AlgorithmDescriptor descriptor() const override { return {}; }
        Json::Value execute( const Json::Value &params,
                             sicnu::processing::ProgressCallback,
                             std::function<bool()> ) override
        {
            Json::Value result( Json::objectValue );
            result["status"] = "ok";
            result["metrics"] = Json::Value( Json::objectValue );
            result["metrics"]["elapsedMs"] = 1.0;
            result["echo"] = params;
            return result;
        }
    };
    sicnu::processing::AtomicAlgorithmRegistry::instance().registerAdapter(
        std::make_shared<HookStubAdapter>() );
    // The atomic-registry → JobEngine fallback is host-installed (ADR 0062,
    // main.cpp/main_cli.cpp) — headless test binaries must bridge it
    // themselves or enqueueTask() reports "Unknown algorithm".
    sicnu::jobs::JobEngine::instance().setFallbackExecutor(
        []( const sicnu::jobs::JobRequest &req,
            sicnu::operators::RSOperatorContext &ctx )
        {
            const auto adapter =
                sicnu::processing::AtomicAlgorithmRegistry::instance().findAdapter(
                    req.algorithmId );
            if ( !adapter )
                throw std::runtime_error( "Unknown algorithm: " + req.algorithmId );
            return adapter->execute(
                req.params,
                [&ctx]( int percent, const std::string &message )
                { ctx.reportProgress( percent / 100.0, message ); },
                [&ctx]() { return ctx.isCancelled(); } );
        } );

    QVariantMap params;
    params.insert( "input", QStringLiteral( "/home/kevin/data/scene.tif" ) );
    params.insert( "api_key", QStringLiteral( "sk-secret-42" ) );
    const long taskId = sicnu::TaskCenter::instance().enqueueTask(
        QStringLiteral( "stub:run_history_hook" ), params,
        /*autoLoad=*/false, sicnu::TaskPriority::Normal, {}, /*autoDispatch=*/true,
        /*resourceEstimateOverrideMb=*/0,
        QStringLiteral( "cli" ) );
    REQUIRE( taskId > 0 );

    const sicnu::AlgorithmTaskInfo info =
        sicnu::TaskCenter::instance().waitForTask(
            taskId, std::chrono::seconds( 60 ) );
    INFO( "task error: [" << info.errorMessage.toStdString() << "] logs: ["
                          << info.logBuffer.join( QStringLiteral( " | " ) ).toStdString()
                          << "]" );
    REQUIRE( info.status == sicnu::TaskStatus::Completed );

    RunRecordStore &store = RunRecordStore::instance();
    // The terminal record is written inside the terminal transition, which is
    // asynchronous to waitForTask's status polling — bound the wait instead
    // of assuming the row is already visible when the status flips.
    std::optional<RunRecord> record;
    for ( int i = 0; i < 500 && !record.has_value(); ++i )
    {
        record = store.find( "task-" + std::to_string( taskId ) );
        if ( !record.has_value() )
            std::this_thread::sleep_for( std::chrono::milliseconds( 10 ) );
    }
    REQUIRE( record.has_value() );
    REQUIRE( record->algorithmId == "stub:run_history_hook" );
    REQUIRE( record->status == "completed" );
    REQUIRE( record->surface == RunSurface::Cli ); // enqueue source tag "cli"
    REQUIRE( record->startedAtMs > 0 );
    REQUIRE( record->finishedAtMs >= record->startedAtMs );
    // Sanitization on the real parameter map.
    bool sawRedacted = false;
    for ( const auto &param : record->paramSummary )
    {
        if ( param.name == "api_key" )
        {
            REQUIRE( param.value == "[redacted]" );
            sawRedacted = true;
        }
        REQUIRE( param.value.find( "/home/kevin" ) == std::string::npos );
    }
    REQUIRE( sawRedacted );
    REQUIRE( record->metrics.isObject() );
    REQUIRE( record->metrics["elapsedMs"].asDouble() == 1.0 );
}

TEST_CASE( "A failed reopen keeps the previous DB connected", "[run_history][store]" )
{
    RunRecordStore store;
    const std::string goodPath = uniqueDbPath();
    REQUIRE( store.open( goodPath ) );
    REQUIRE( store.append( makeRecord( "task-1", "rs:ndvi", "completed", 1000 ) ) > 0 );

    // A corrupt sibling file fails to open — and must not destroy the live
    // connection (review 2-P1-4: workspace A→B keeps A writable, so history
    // never silently degrades to session-local on a failed switch).
    const std::string corruptPath = uniqueDbPath();
    {
        std::ofstream corrupt( corruptPath, std::ios::binary );
        REQUIRE( corrupt.is_open() );
        corrupt << "this file is not a sqlite database\n";
    }
    std::string error;
    REQUIRE_FALSE( store.open( corruptPath, &error ) );
    REQUIRE( store.isOpen() );
    REQUIRE_FALSE( store.memoryOnly() );
    REQUIRE( store.append( makeRecord( "task-2", "rs:pca", "failed", 2000, RunSurface::Cli ) ) > 0 );
    REQUIRE( store.list( {} ).size() == 2 );

    // Returning to the good path reopens cleanly with both rows.
    REQUIRE( store.open( goodPath ) );
    REQUIRE( store.find( "task-2" ).has_value() );
}

TEST_CASE( "Search is case-insensitive over the execution id on both paths",
           "[run_history][store][search]" )
{
    RunRecordFilter upper;
    upper.search = "TASK-1";

    // DB path (reviews #2/#3: the execution_id column now lower-cases too).
    RunRecordStore store;
    REQUIRE( store.open( uniqueDbPath() ) );
    REQUIRE( store.append( makeRecord( "task-1", "rs:ndvi", "completed", 1000 ) ) > 0 );
    REQUIRE( store.list( upper ).size() == 1 );

    // Memory path.
    RunRecordStore memory;
    REQUIRE( memory.append( makeRecord( "task-1", "rs:ndvi", "completed", 1000 ) ) > 0 );
    REQUIRE( memory.list( upper ).size() == 1 );
}

TEST_CASE( "Read-only open serves history without creating schema or accepting writes",
           "[run_history][store][readonly]" )
{
    const std::string dbPath = uniqueDbPath();
    {
        RunRecordStore writer;
        REQUIRE( writer.open( dbPath ) );
        REQUIRE( writer.append( makeRecord( "task-1", "rs:ndvi", "completed", 1000 ) ) > 0 );
    }

    RunRecordStore reader;
    std::string error;
    REQUIRE( reader.openReadOnly( dbPath, &error ) );
    REQUIRE( reader.list( {} ).size() == 1 );
    // query_only is real: the CLI seam cannot append even through the shared
    // store API.
    REQUIRE( reader.append( makeRecord( "task-2", "rs:pca", "failed", 2000 ) ) == 0 );
    REQUIRE( reader.list( {} ).size() == 1 );

    // An existing zero-byte file is not a governance DB with run history;
    // read-only open must refuse it without creating a table or growing it.
    const std::string emptyPath = uniqueDbPath();
    {
        std::ofstream empty( emptyPath, std::ios::binary );
        REQUIRE( empty.is_open() );
    }
    RunRecordStore emptyReader;
    REQUIRE_FALSE( emptyReader.openReadOnly( emptyPath, &error ) );
    REQUIRE( std::filesystem::file_size( emptyPath ) == 0 );
}
