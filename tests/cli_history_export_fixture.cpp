// tests/cli_history_export_fixture.cpp — driver for the GOAL 05 WP B
// `history export` / `history prune` e2e (cli_history_export.py).
//
// The real dispatch branch for the two new subcommands lives in
// cli_commands.cpp (held by an open PR — the wiring is a recorded follow-up
// item, GOAL write-scope header). Until that lands, this fixture drives the
// REAL command functions with the REAL envelope writer (the mirrored CliIO,
// pinned by the drift guard in test_run_record_export.cpp), so the Python
// e2e asserts on the exact ADR 0211 surface the CLI will publish:
//
//   usage: cli_history_export_fixture <export|prune> <project|.governance.db>
//          [options…] [--json]
//
// Exit codes are whatever the command family returns (ADR 0211 contract).
#include "cli/cli_commands.h"
#include "cli/history_commands.h"
#include "processing/framework/run_record.h"
#include "processing/framework/run_record_store.h"

#include <QStringList>

#include <chrono>
#include <iostream>
#include <string>

namespace
{

/// `seed <db>` — creates a fresh sicnu.run-record/1 store through the REAL
/// store API (the schema can never drift from the store implementation) with
/// the four shapes the e2e exercises: old completed, old pinned, recent
/// completed, recent failed; every record carries a path param (basename
/// reduction) and a credential param ([redacted]).
int seedStore( const QString &dbPath )
{
    const long long now = sicnu::run_history::runRecordNowMs();
    const long long day = 24LL * 3600 * 1000;

    auto make = [ &now ]( const std::string &executionId, const std::string &algorithmId,
                          const std::string &status, long long finishedAtMs )
    {
        sicnu::run_history::RunRecord record;
        record.executionId = executionId;
        record.algorithmId = algorithmId;
        record.status = status;
        record.startedAtMs = finishedAtMs - 5000;
        record.finishedAtMs = finishedAtMs;
        record.surface = sicnu::run_history::RunSurface::Cli;
        Json::Value params( Json::objectValue );
        params["input"] = "/data/fixtures/survey.tif";
        params["token"] = "hunter2";
        record.paramSummary = sicnu::run_history::sanitizeParamSummary( params );
        return record;
    };

    sicnu::run_history::RunRecordStore store;
    if ( !store.open( dbPath.toStdString() ) )
    {
        std::cerr << "seed: cannot create store " << dbPath.toStdString() << "\n";
        return 1;
    }
    store.append( make( "task-old-completed", "rs:ndvi", "completed", now - 100 * day ) );
    sicnu::run_history::RunRecord pinned =
        make( "task-old-pinned", "rs:pca", "completed", now - 100 * day );
    pinned.pinnedAtMs = now - day;
    store.append( pinned );
    store.append( make( "task-recent-completed", "rs:ndvi", "completed", now - day ) );
    store.append( make( "task-recent-failed", "rs:pca", "failed", now - day ) );
    store.close();
    return 0;
}

} // namespace

int main( int argc, char **argv )
{
    if ( argc < 3 )
    {
        std::cerr << "usage: cli_history_export_fixture <seed|export|prune> "
                     "<db|project> [options…] [--json]\n";
        return 2;
    }
    const std::string mode = argv[1];
    const QString target = QString::fromLocal8Bit( argv[2] );
    if ( mode == "seed" )
        return seedStore( target );

    QStringList args;
    bool json = false;
    for ( int i = 2; i < argc; ++i )
    {
        const QString arg = QString::fromLocal8Bit( argv[i] );
        if ( arg == QLatin1String( "--json" ) )
            json = true; // main() reads the global envelope flags off argv
        args << arg;
    }

    sicnu::cli::CliIO io;
    io.json = json;
    if ( mode == "export" )
        return sicnu::cli::commandHistoryExport( args, io );
    if ( mode == "prune" )
        return sicnu::cli::commandHistoryPrune( args, io );
    std::cerr << "usage: cli_history_export_fixture <seed|export|prune> …\n";
    return 2;
}
