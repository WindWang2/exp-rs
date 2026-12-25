// history_commands.cpp — see history_commands.h. `history list|show` plus
// the GOAL 05 WP B `history export` / `history prune` over the Qt-free
// RunRecordStore and the run_record_export module; the ADR 0211 envelope
// comes from CliIO::finish exactly like the `outputs` family. The command
// family never creates or appends: the resolved store file must already
// exist (the application creates the additive table on its first run); a
// project document argument resolves through
// WorkspaceService::defaultStorePathFor (the same <project>.governance.db
// derivation the governance mirror uses).
#include "cli_commands.h"
#include "exprs/exit_codes.h"
#include "history_commands.h"

#include <QDateTime>
#include <QFileInfo>
#include <QStringList>

#include <json/json.h>

#include <memory>
#include <optional>

#include "data/governance/workspace_service.h"
#include "processing/framework/run_record_export.h"
#include "processing/framework/run_record_store.h"

using namespace sicnu::cli;
namespace exprs_ns = exprs;

namespace
{

constexpr const char *kHistoryUsage =
    "history <list|show|export|prune> <project.qgz|.qgs|.governance.db> [options] "
    "(history list [--status=completed|failed|canceled] [--algorithm=<id>] "
    "[--surface=gui|cli|mcp|pi] [--from-ms=N] [--to-ms=N] [--search=<text>] "
    "[--limit=N] | history show --execution=task-N | history export "
    "--format=csv|json --out=<path> [list filters] | history prune "
    "[--older-than=<days>] [--dry-run|--apply])";

int invalidUsage( const CliIO &io, const QString &reason, const QString &actual )
{
    sicnu::cli::CliErrorDetails details;
    details.exitCode = exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput );
    details.expected = "usage: " + std::string( kHistoryUsage );
    details.actual = actual.toStdString();
    details.hint = "usage: " + std::string( kHistoryUsage );
    return io.finish( false, "history", Json::Value( Json::nullValue ),
                      exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ), {},
                      reason.toStdString(), &details );
}

int storeFailure( const CliIO &io, const std::string &error )
{
    // Unreadable input files are InvalidInput (6) across the published
    // exit-code table and the outputs family — the same failure class stays
    // on the same code here (review 3-P2-3).
    sicnu::cli::CliErrorDetails details;
    details.exitCode = exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput );
    details.expected = "a readable, existing governance DB";
    details.actual = error;
    details.hint = "check that the governance DB exists next to the project and is not locked";
    return io.finish( false, "history", Json::Value( Json::nullValue ),
                      details.exitCode, {}, error, &details );
}

QString argValue( const QStringList &args, const QString &key, bool *found = nullptr )
{
    for ( const QString &arg : args )
    {
        if ( arg.startsWith( key + QLatin1Char( '=' ) ) )
        {
            if ( found )
                *found = true;
            return arg.mid( key.length() + 1 );
        }
    }
    if ( found )
        *found = false;
    return QString();
}

QString positionalTarget( const QStringList &args )
{
    for ( const QString &arg : args )
        if ( !arg.startsWith( QLatin1Char( '-' ) ) )
            return arg;
    return QString();
}

/// A project document resolves through the governance facade; a .db path is
/// taken verbatim (tests and scripts point at the store directly).
QString resolveStorePath( const QString &target )
{
    const QFileInfo info( target );
    const QString suffix = info.suffix().toLower();
    if ( suffix == QLatin1String( "qgz" ) || suffix == QLatin1String( "qgs" ) )
        return sicnu::workspace::WorkspaceService::defaultStorePathFor( target );
    return target;
}

Json::Value recordJson( const sicnu::run_history::RunRecord &record )
{
    Json::Value json = record.toJson();
    json.removeMember( "schema" );
    return json;
}

/// The one filter grammar shared by `history list` and `history export` —
/// a filtered export must parse exactly like the list it mirrors.
/// Returns the finished exit code on invalid usage, std::nullopt on success.
std::optional<int> parseHistoryFilter( const QStringList &args, const CliIO &io,
                                       sicnu::run_history::RunRecordFilter &filter )
{
    if ( const QString status = argValue( args, QStringLiteral( "--status" ) ); !status.isEmpty() )
        filter.statuses = { status.toStdString() };
    if ( const QString algorithm = argValue( args, QStringLiteral( "--algorithm" ) ); !algorithm.isEmpty() )
        filter.algorithms = { algorithm.toStdString() };
    if ( const QString surface = argValue( args, QStringLiteral( "--surface" ) ); !surface.isEmpty() )
        filter.surfaces = { surface.toStdString() };
    bool hasFrom = false;
    if ( const QString from = argValue( args, QStringLiteral( "--from-ms" ), &hasFrom ); hasFrom )
    {
        bool ok = false;
        const long long parsed = from.toLongLong( &ok );
        if ( !ok )
        {
            invalidUsage( io, QStringLiteral( "--from-ms expects an integer (epoch ms)" ), from );
            return exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput );
        }
        filter.fromMs = parsed;
    }
    bool hasTo = false;
    if ( const QString to = argValue( args, QStringLiteral( "--to-ms" ), &hasTo ); hasTo )
    {
        bool ok = false;
        const long long parsed = to.toLongLong( &ok );
        if ( !ok )
        {
            invalidUsage( io, QStringLiteral( "--to-ms expects an integer (epoch ms)" ), to );
            return exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput );
        }
        filter.toMs = parsed;
    }
    filter.search = argValue( args, QStringLiteral( "--search" ) ).toStdString();
    bool hasLimit = false;
    if ( const QString limit = argValue( args, QStringLiteral( "--limit" ), &hasLimit ); hasLimit )
    {
        bool ok = false;
        const long long parsed = limit.toLongLong( &ok );
        if ( !ok || parsed < 0 )
        {
            invalidUsage( io, QStringLiteral( "--limit expects a non-negative integer" ), limit );
            return exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput );
        }
        filter.limit = parsed; // 0 = unbounded
    }
    return std::nullopt;
}

/// The shared open-and-resolve preamble of every read-only history command:
/// target exists, store path resolves and exists, openReadOnly succeeds.
/// Returns the opened store on success (exitCode 0); otherwise nullptr and
/// the finished exit code.
std::unique_ptr<sicnu::run_history::RunRecordStore>
openHistoryStore( const QStringList &args, const CliIO &io, QString &storePath, int &exitCode )
{
    const QString target = positionalTarget( args );
    if ( target.isEmpty() )
    {
        exitCode = invalidUsage( io, QStringLiteral( "a project or governance DB path is required" ),
                                 QStringLiteral( "(missing)" ) );
        return nullptr;
    }
    if ( !QFileInfo::exists( target ) )
    {
        exitCode = invalidUsage( io, QStringLiteral( "history target does not exist" ), target );
        return nullptr;
    }
    storePath = resolveStorePath( target );
    // The history family never creates: a missing store means the project has
    // no run history yet — a usage error, not a store failure (review 2-P1-3;
    // the application creates the additive table on its first run).
    if ( !QFileInfo::exists( storePath ) )
    {
        sicnu::cli::CliErrorDetails details;
        details.exitCode = exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput );
        details.expected = "an existing governance DB with run history";
        details.actual = storePath.toStdString();
        details.hint = "run the algorithm once from the application to establish run history";
        exitCode = io.finish( false, "history", Json::Value( Json::nullValue ),
                              details.exitCode, {},
                              QStringLiteral( "run history store does not exist: %1" )
                                  .arg( storePath )
                                  .toStdString(),
                              &details );
        return nullptr;
    }
    auto store = std::make_unique<sicnu::run_history::RunRecordStore>();
    std::string error;
    if ( !store->openReadOnly( storePath.toStdString(), &error ) )
    {
        exitCode = storeFailure( io, error );
        return nullptr;
    }
    return store;
}

} // namespace

int sicnu::cli::commandHistory( const QString &sub, QStringList args, const CliIO &io )
{
    extractGlobalFlags( args );
    if ( sub != QLatin1String( "list" ) && sub != QLatin1String( "show" ) )
        return invalidUsage( io,
                             QStringLiteral( "unknown history subcommand" ),
                             sub.isEmpty() ? QStringLiteral( "(none)" ) : sub );

    QString storePath;
    int exitCode = 0;
    const std::unique_ptr<sicnu::run_history::RunRecordStore> store =
        openHistoryStore( args, io, storePath, exitCode );
    if ( !store )
        return exitCode;

    if ( sub == QLatin1String( "show" ) )
    {
        bool found = false;
        const QString executionId = argValue( args, QStringLiteral( "--execution" ), &found );
        if ( !found || executionId.isEmpty() )
            return invalidUsage( io, QStringLiteral( "history show requires --execution=task-N" ),
                                 found ? QStringLiteral( "(empty)" )
                                       : QStringLiteral( "(missing)" ) );
        const std::optional<sicnu::run_history::RunRecord> record = store->find( executionId.toStdString() );
        if ( !record.has_value() )
        {
            sicnu::cli::CliErrorDetails details;
            details.exitCode = exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput );
            details.expected = "an execution id present in the history";
            details.actual = executionId.toStdString();
            details.hint = "run `history list` to discover execution ids";
            return io.finish( false, "history", Json::Value( Json::nullValue ),
                              details.exitCode, {}, "unknown execution: " + executionId.toStdString(),
                              &details );
        }
        Json::Value data( Json::objectValue );
        data["record"] = recordJson( *record );
        return io.finish( true, "history", data, 0, {}, {}, nullptr );
    }

    // history list
    sicnu::run_history::RunRecordFilter filter;
    if ( const std::optional<int> invalid = parseHistoryFilter( args, io, filter ) )
        return *invalid;

    const std::vector<sicnu::run_history::RunRecord> records = store->list( filter );
    Json::Value data( Json::objectValue );
    Json::Value rows( Json::arrayValue );
    for ( const sicnu::run_history::RunRecord &record : records )
        rows.append( recordJson( record ) );
    data["records"] = rows;
    data["count"] = static_cast<Json::Int64>( records.size() );
    return io.finish( true, "history", data, 0, {}, {}, nullptr );
}

int sicnu::cli::commandHistoryExport( QStringList args, const CliIO &io )
{
    extractGlobalFlags( args );
    bool formatFound = false;
    const QString format = argValue( args, QStringLiteral( "--format" ), &formatFound );
    if ( !formatFound || ( format != QLatin1String( "csv" ) && format != QLatin1String( "json" ) ) )
        return invalidUsage( io, QStringLiteral( "history export requires --format=csv|json" ),
                             formatFound ? format : QStringLiteral( "(missing)" ) );
    bool outFound = false;
    const QString out = argValue( args, QStringLiteral( "--out" ), &outFound );
    if ( !outFound || out.isEmpty() )
        return invalidUsage( io, QStringLiteral( "history export requires --out=<path> — the export lands only where you explicitly point it" ),
                             outFound ? QStringLiteral( "(empty)" ) : QStringLiteral( "(missing)" ) );

    sicnu::run_history::RunRecordFilter filter;
    if ( const std::optional<int> invalid = parseHistoryFilter( args, io, filter ) )
        return *invalid;

    QString storePath;
    int exitCode = 0;
    const std::unique_ptr<sicnu::run_history::RunRecordStore> store =
        openHistoryStore( args, io, storePath, exitCode );
    if ( !store )
        return exitCode;

    const std::vector<sicnu::run_history::RunRecord> records = store->list( filter );
    const sicnu::run_history::RunHistoryExportResult result =
        sicnu::run_history::exportRunHistory( records, format.toStdString(),
                                              out.toStdString(),
                                              storePath.toStdString() );
    if ( !result.ok )
        return storeFailure( io, result.error );

    Json::Value data( Json::objectValue );
    data["format"] = format.toStdString();
    data["out"] = out.toStdString();
    data["rows"] = static_cast<Json::Int64>( result.rows );
    data["bytes"] = static_cast<Json::Int64>( result.bytes.size() );
    return io.finish( true, "history", data, 0, {}, {}, nullptr );
}

int sicnu::cli::commandHistoryPrune( QStringList args, const CliIO &io )
{
    extractGlobalFlags( args );
    long long olderThanDays = sicnu::run_history::RunHistoryPrunePlan::kDefaultOlderThanDays;
    bool hasOlder = false;
    if ( const QString older = argValue( args, QStringLiteral( "--older-than" ), &hasOlder ); hasOlder )
    {
        bool ok = false;
        const long long parsed = older.toLongLong( &ok );
        if ( !ok || parsed <= 0 )
            return invalidUsage( io, QStringLiteral( "--older-than expects a positive integer (days)" ), older );
        olderThanDays = parsed;
    }
    // Dry-run is the default; execution requires the explicit --apply (GOAL
    // autonomy default 5). The two modes are mutually exclusive.
    const bool apply = args.contains( QLatin1String( "--apply" ) );
    const bool dryRun = args.contains( QLatin1String( "--dry-run" ) );
    if ( apply && dryRun )
        return invalidUsage( io, QStringLiteral( "--apply and --dry-run are mutually exclusive" ),
                             QStringLiteral( "--apply --dry-run" ) );

    QString storePath;
    int exitCode = 0;
    std::unique_ptr<sicnu::run_history::RunRecordStore> store =
        openHistoryStore( args, io, storePath, exitCode );
    if ( !store )
        return exitCode;
    store.reset(); // the plan/apply paths manage their own connections

    const sicnu::run_history::RunHistoryPrunePlan plan =
        sicnu::run_history::planRunHistoryPrune( storePath.toStdString(), olderThanDays,
                                                 sicnu::run_history::runRecordNowMs() );
    if ( !plan.readable )
        return storeFailure( io, plan.error );

    Json::Value data( Json::objectValue );
    data["schema"] = sicnu::run_history::RunHistoryPrunePlan::kSchema;
    data["db"] = plan.dbPath;
    data["older_than_days"] = static_cast<Json::Int64>( plan.olderThanDays );
    data["cutoff_ms"] = static_cast<Json::Int64>( plan.cutoffMs );
    data["total"] = static_cast<Json::Int64>( plan.total );
    data["pinned"] = static_cast<Json::Int64>( plan.pinned );
    Json::Value candidates( Json::arrayValue );
    for ( const std::string &executionId : plan.candidates )
        candidates.append( executionId );
    data["candidates"] = candidates;
    data["candidate_count"] = static_cast<Json::Int64>( plan.candidates.size() );

    if ( !apply )
    {
        data["mode"] = "dry-run";
        return io.finish( true, "history", data, 0, {}, {}, nullptr );
    }

    const sicnu::run_history::RunHistoryPruneResult result =
        sicnu::run_history::applyRunHistoryPrune( plan );
    if ( !result.ok )
        return storeFailure( io, result.error );
    data["mode"] = "apply";
    data["deleted"] = static_cast<Json::Int64>( result.deleted );
    return io.finish( true, "history", data, 0, {}, {}, nullptr );
}
