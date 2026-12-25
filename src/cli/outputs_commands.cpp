// outputs_commands.cpp — see outputs_commands.h for the contract.
#include "cli_commands.h"
#include "exprs/exit_codes.h"
#include "cli_project_ops.h"
#include "outputs_commands.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStringList>

#include <json/json.h>

#include "agent/spatial_tools/governance_tools.h"
#include "agent/tool_catalog/workspace_containment.h"
#include "app/data_project_serializer.h"
#include "app/project_context.h"
#include "data/asset_types.h"
#include "data/data_asset.h"
#include "data/governance/governance_types.h"
#include "data/governance/retention_records.h"
#include "data/governance/workspace_service.h"
#include "processing/framework/output_catalog.h"
#include "processing/framework/output_export.h"
#include "geospatial/stac/publish/stac_item_writer.h"
#include "processing/framework/output_retention.h"

#include <qgsproject.h>

#include <QDateTime>
#include <QSettings>

#include <cstdio>
#include <QDomDocument>

#include <memory>

using namespace sicnu::cli;
namespace exprs_ns = exprs;

namespace
{

struct LoadedProject
{
    std::unique_ptr<sicnu::app::ProjectContext> context;
    QgsProject project;
};

/// Loads a project + governance store (same seam as cli_project_ops).
bool loadProject( const QString &path, LoadedProject &out, QString *error )
{
    if ( !QFileInfo::exists( path ) )
    {
        if ( error )
            *error = QStringLiteral( "project file not found: %1" ).arg( path );
        return false;
    }
    auto created = sicnu::app::ProjectContext::createHeadless();
    if ( !created )
    {
        if ( error )
            *error = QStringLiteral( "cannot create headless project context" );
        return false;
    }
    out.context = created.take();
    out.context->openWorkspaceStore( path );

    // Restore diagnostics are warnings on a SUCCESSFUL read (same contract
    // as cli_project_ops::loadGovernedProject).
    sicnu::app::DataProjectSerializer serializer;
    QObject::connect( &out.project, &QgsProject::readProject, &out.project,
                      [&]( const QDomDocument &document ) {
                          const sicnu::data::Result<void> restored =
                              serializer.read( document, out.project, *out.context );
                          for ( const sicnu::data::Diagnostic &d : restored.diagnostics() )
                              std::fprintf( stderr, "[workspace] %s: %s\n",
                                            qPrintable( d.code ), qPrintable( d.message ) );
                      } );
    if ( !out.project.read( path ) )
    {
        if ( error )
            *error = QStringLiteral( "cannot read project: %1" ).arg( out.project.error() );
        return false;
    }
    out.context->workspaceService().mirrorAllAssets();
    return true;
}

/// Collects the generated-outputs snapshot through the shared collector
/// (governance mirror + provenance — the same seam as the agent tools).
QVector<sicnu::outputs::OutputRecord> collectFromProject( const LoadedProject &loaded )
{
    return sicnu::agent::spatial_tools::collectOutputRecords( &loaded.context->dataManager(),
                                                              &loaded.context->workspaceService() );
}

Json::Value recordToJson( const sicnu::outputs::OutputRecord &record )
{
    Json::Value out( Json::objectValue );
    out["executionId"] = record.executionId;
    out["assetId"] = record.assetId;
    out["path"] = record.path;
    out["displayName"] = record.displayName;
    out["kind"] = record.kind;
    out["format"] = record.format;
    out["state"] = sicnu::outputs::outputStateToString( record.state );
    out["sizeBytes"] = static_cast<Json::Int64>( record.sizeBytes );
    out["completedAtMs"] = static_cast<Json::Int64>( record.completedAtMs );
    out["lineageReferenced"] = record.lineageReferenced;
    return out;
}

int invalidUsage( const CliIO &io, const QString &sub, const QString &usage,
                  const QString &reason = QString() )
{
    sicnu::cli::CliErrorDetails details;
    details.exitCode = exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput );
    details.expected = "usage: " + usage.toStdString();
    details.actual = reason.toStdString();
    details.hint = "usage: " + usage.toStdString();
    return io.finish( false, "outputs", Json::Value( Json::nullValue ),
                      exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ), {},
                      reason.isEmpty() ? QStringLiteral( "invalid arguments for outputs %1" ).arg( sub ).toStdString()
                                       : reason.toStdString(),
                      &details );
}

int projectLoadFailure( const CliIO &io, const QString &error )
{
    sicnu::cli::CliErrorDetails details;
    details.exitCode = exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput );
    details.expected = "a readable project document";
    details.actual = error.toStdString();
    details.hint = "usage: outputs <list|export|verify|purge|archive|restore> ... <file.qgz|.qgs>";
    return io.finish( false, "outputs", Json::Value( Json::nullValue ),
                      exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ), {},
                      error.toStdString(), &details );
}

QString argValue( const QStringList &args, const QString &key, bool *found = nullptr )
{
    for ( const QString &arg : args )
    {
        if ( arg.startsWith( key + QLatin1Char( '=' ) ) )
        {
            if ( found )
                *found = true;
            return arg.mid( key.size() + 1 );
        }
    }
    if ( found )
        *found = false;
    return QString();
}

bool hasFlag( const QStringList &args, const QString &flag )
{
    return args.contains( flag );
}

/// Maps an archive/restore typed failure class onto the ADR 0211 exit-code
/// table (GOAL 三期 default 1): budget/refused/containment class → E-2
/// VALIDATION_FAILURE, bad selection → E-6 INVALID_INPUT, disk/ledger
/// rollback → E-3 EXECUTION_FAILURE.
int archiveFailure( const CliIO &io, const Json::Value &data,
                    const std::string &errorCode, const std::string &error )
{
    exprs_ns::ExitCode code = exprs_ns::ExitCode::ExecutionFailure;
    QString hint;
    if ( errorCode == "budget" || errorCode == "referenced" || errorCode == "invalid-path" )
    {
        code = exprs_ns::ExitCode::ValidationFailure;
        hint = QStringLiteral( "narrow the selection / choose another --dest / pass --force" );
    }
    else if ( errorCode == "invalid-state" || errorCode == "unknown-asset" )
    {
        code = exprs_ns::ExitCode::InvalidInput;
        hint = QStringLiteral( "run `outputs list` to discover execution ids and asset ids" );
    }
    else
    {
        code = exprs_ns::ExitCode::ExecutionFailure;
        hint = QStringLiteral( "the batch was rolled back; check disk/volume state and retry" );
    }
    sicnu::cli::CliErrorDetails details;
    details.exitCode = exprs_ns::exitCodeValue( code );
    details.expected = "a completable archive/restore batch";
    details.actual = error;
    details.hint = hint.toStdString();
    return io.finish( false, "outputs", data, details.exitCode, {}, error, &details );
}

} // namespace

int sicnu::cli::commandOutputs( const QString &sub, QStringList args, const CliIO &io )
{
    const QString usage = QStringLiteral(
        "outputs <list|export|verify|purge|archive|restore> ... (outputs list <project> [--execution=task-N] "
        "[--state=temp|committed|archived|orphaned] [--limit=N] [--cursor=N] | "
        "outputs export <project> --dest=<dir> (--execution=task-N | --asset=<id>[,...]) [--zip] "
        "[--split-size=<MiB>] [--resume] [--format=native|cog|pngw|kmz] | "
        "outputs verify <dir> | outputs purge --temp <project> [--dry-run] | "
        "outputs archive <project> (--execution=task-N | --older-than=<days>) --dest=<dir> "
        "[--dry-run] [--force] | "
        "outputs restore <project> --asset=<id>[,...] | "
        "outputs publish <project> --execution=task-N --dest=<dir>)" );

    static const QStringList kKnownSubs = { QStringLiteral( "list" ), QStringLiteral( "export" ),
                                            QStringLiteral( "verify" ), QStringLiteral( "purge" ),
                                            QStringLiteral( "archive" ), QStringLiteral( "restore" ),
                                            QStringLiteral( "publish" ) };
    if ( !kKnownSubs.contains( sub ) )
        return invalidUsage( io, sub, usage,
                             QStringLiteral( "unknown subcommand '%1'" ).arg( sub ) );

    // ---------------- verify (no project needed) ----------------
    if ( sub == QLatin1String( "verify" ) )
    {
        if ( args.isEmpty() )
            return invalidUsage( io, sub, usage, QStringLiteral( "verify needs a directory" ) );
        const QString dir = args.takeFirst();
        const QString manifestPath = QDir( dir ).filePath( QStringLiteral( "manifest.json" ) );
        if ( !QFileInfo::exists( manifestPath ) )
        {
            sicnu::cli::CliErrorDetails details;
            details.exitCode = exprs_ns::exitCodeValue( exprs_ns::ExitCode::ValidationFailure );
            details.expected = "a directory containing manifest.json (sicnu.output-manifest/1)";
            details.actual = dir.toStdString();
            details.hint = "usage: outputs verify <dir>";
            return io.finish( false, "outputs", Json::Value( Json::nullValue ),
                              exprs_ns::exitCodeValue( exprs_ns::ExitCode::ValidationFailure ), {},
                              "manifest not found: " + manifestPath.toStdString(), &details );
        }
        // A manifest is untrusted input; the parsers are type-guarded, and
        // this guard keeps any residual exception on the documented exit-2
        // path instead of terminating the CLI.
        std::string mismatch;
        try
        {
            mismatch = sicnu::outputs::verifyExportedTree( manifestPath.toStdString() );
        }
        catch ( const std::exception &e )
        {
            mismatch = std::string( "manifest verification failed: " ) + e.what();
        }
        catch ( ... )
        {
            mismatch = "manifest verification failed";
        }
        Json::Value data( Json::objectValue );
        data["manifest"] = manifestPath.toStdString();
        data["verified"] = mismatch.empty();
        QFile manifestFile( manifestPath );
        if ( manifestFile.open( QIODevice::ReadOnly ) )
        {
            if ( const auto parsed = sicnu::outputs::parseManifestJson(
                     manifestFile.readAll().toStdString() ) )
            {
                data["entries"] = static_cast<Json::Int64>( parsed->entries.size() );
                data["copied"] = parsed->summary.copied;
                data["missing"] = parsed->summary.missing;
            }
        }
        if ( !mismatch.empty() )
        {
            sicnu::cli::CliErrorDetails details;
            details.exitCode = exprs_ns::exitCodeValue( exprs_ns::ExitCode::ValidationFailure );
            details.actual = mismatch;
            details.hint = "re-export the outputs; a mismatch means bytes or sizes changed after export";
            return io.finish( false, "outputs", data,
                              exprs_ns::exitCodeValue( exprs_ns::ExitCode::ValidationFailure ), {},
                              mismatch, &details );
        }
        return io.finish( true, "outputs", data,
                          exprs_ns::exitCodeValue( exprs_ns::ExitCode::Ok ), {} );
    }

    // ---------------- project-backed subcommands ----------------
    // Flags and the positional project file may appear in any order
    // (`outputs purge --temp <project> --dry-run` is as legal as the reverse).
    QString projectPath;
    for ( int i = 0; i < args.size(); ++i )
    {
        if ( !args.at( i ).startsWith( QLatin1String( "--" ) ) )
        {
            projectPath = args.takeAt( i );
            break;
        }
    }
    if ( projectPath.isEmpty() )
        return invalidUsage( io, sub, usage, QStringLiteral( "a project file (.qgz/.qgs) is required" ) );

    LoadedProject loaded;
    QString loadError;
    if ( !loadProject( projectPath, loaded, &loadError ) )
        return projectLoadFailure( io, loadError );

    // ---------------- list ----------------
    if ( sub == QLatin1String( "list" ) )
    {
        sicnu::outputs::OutputQuery query;
        bool found = false;
        const QString execution = argValue( args, QStringLiteral( "--execution" ), &found );
        if ( found )
            query.executionId = execution.toStdString();
        const QString state = argValue( args, QStringLiteral( "--state" ), &found );
        if ( found )
        {
            if ( !sicnu::outputs::outputStateFromString( state.toStdString() ) )
                return invalidUsage( io, sub, usage,
                                     QStringLiteral( "unknown --state '%1' (temp|committed|archived|orphaned)" )
                                         .arg( state ) );
            query.state = state.toStdString();
        }
        const QString fromMs = argValue( args, QStringLiteral( "--from-ms" ), &found );
        if ( found )
            query.fromMs = fromMs.toLongLong();
        const QString toMs = argValue( args, QStringLiteral( "--to-ms" ), &found );
        if ( found )
            query.toMs = toMs.toLongLong();

        QVector<sicnu::outputs::OutputRecord> records = collectFromProject( loaded );
        // 三期 (WP C): project the archive ledger — an asset whose original
        // file vanished and whose assetId sits in the ledger surfaces as
        // state=archived with the cold path (DECISIONS D-0-4). A missing or
        // empty ledger leaves the collection unchanged.
        sicnu::outputs::ArchiveLedger ledgerOverlay;
        if ( sicnu::outputs::loadArchiveLedger(
                 projectPath.toUtf8().toStdString() + ".output-archive.json", ledgerOverlay ) &&
             !ledgerOverlay.entries.empty() )
        {
            const std::vector<sicnu::outputs::OutputRecord> overlaid =
                sicnu::outputs::applyArchiveOverlay(
                    std::vector<sicnu::outputs::OutputRecord>( records.cbegin(), records.cend() ),
                    ledgerOverlay );
            records = QVector<sicnu::outputs::OutputRecord>( overlaid.cbegin(), overlaid.cend() );
        }
        sicnu::outputs::OutputCatalog catalog;
        catalog.replaceRecords( std::vector<sicnu::outputs::OutputRecord>( records.cbegin(), records.cend() ) );
        bool limitFound = false;
        const QString limitText = argValue( args, QStringLiteral( "--limit" ), &limitFound );
        bool cursorFound = false;
        const QString cursorText = argValue( args, QStringLiteral( "--cursor" ), &cursorFound );
        if ( cursorText.isEmpty() && hasFlag( args, QStringLiteral( "--cursor" ) ) )
            return invalidUsage( io, sub, usage, QStringLiteral( "--cursor needs a numeric value" ) );
        const int limit = limitFound ? limitText.toInt() : 100;
        if ( limitFound && limit <= 0 )
            return invalidUsage( io, sub, usage, QStringLiteral( "--limit must be positive" ) );
        const int cursor = cursorFound ? cursorText.toInt() : 0;
        const sicnu::outputs::OutputPage page = catalog.query( query, limit, cursor );

        Json::Value data( Json::objectValue );
        Json::Value outputs( Json::arrayValue );
        for ( const sicnu::outputs::OutputRecord &record : page.records )
            outputs.append( recordToJson( record ) );
        data["outputs"] = outputs;
        data["count"] = static_cast<Json::Int64>( page.records.size() );
        data["total"] = static_cast<Json::Int64>( page.total );
        if ( page.nextCursor != 0 )
            data["nextCursor"] = page.nextCursor;
        return io.finish( true, "outputs", data,
                          exprs_ns::exitCodeValue( exprs_ns::ExitCode::Ok ), {} );
    }

    // ---------------- export ----------------
    if ( sub == QLatin1String( "export" ) )
    {
        bool destFound = false;
        const QString dest = argValue( args, QStringLiteral( "--dest" ), &destFound );
        if ( !destFound || dest.isEmpty() )
            return invalidUsage( io, sub, usage, QStringLiteral( "--dest=<dir> is required" ) );

        QVector<sicnu::outputs::OutputRecord> records = collectFromProject( loaded );
        bool executionFound = false;
        const QString execution = argValue( args, QStringLiteral( "--execution" ), &executionFound );
        bool assetFound = false;
        const QString assets = argValue( args, QStringLiteral( "--asset" ), &assetFound );

        if ( assetFound && !assets.isEmpty() )
        {
            const QStringList ids = assets.split( QLatin1Char( ',' ), Qt::SkipEmptyParts );
            QVector<sicnu::outputs::OutputRecord> selected;
            for ( const sicnu::outputs::OutputRecord &record : records )
                if ( ids.contains( QString::fromStdString( record.assetId ) ) )
                    selected.push_back( record );
            if ( selected.size() != ids.size() )
            {
                sicnu::cli::CliErrorDetails details;
                details.exitCode = exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput );
                details.expected = "asset ids of generated outputs in this project";
                details.actual = assets.toStdString();
                details.hint = "run `outputs list` to discover execution ids and asset ids";
                return io.finish( false, "outputs", Json::Value( Json::nullValue ),
                                  exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ), {},
                                  "unknown asset id(s)", &details );
            }
            records = selected;
        }
        else if ( executionFound && !execution.isEmpty() )
        {
            // Phase-2 (WP B): the execution filter rides the catalog's
            // reverse index (queryByExecution) instead of a hand-rolled
            // scan; missing/stale indexes answer via the linear fallback
            // and rebuild in the same frame.
            sicnu::outputs::OutputCatalog catalog;
            catalog.replaceRecords( std::vector<sicnu::outputs::OutputRecord>( records.cbegin(), records.cend() ) );
            QVector<sicnu::outputs::OutputRecord> selected;
            const sicnu::outputs::OutputPage page =
                catalog.queryByExecution( execution.toStdString(), sicnu::outputs::kMaxPageSize, 0 );
            for ( const sicnu::outputs::OutputRecord &record : page.records )
                selected.push_back( record );
            int cursor = page.nextCursor;
            while ( cursor != 0
                    && static_cast<long long>( selected.size() ) < page.total )
            {
                const sicnu::outputs::OutputPage next =
                    catalog.queryByExecution( execution.toStdString(), sicnu::outputs::kMaxPageSize, cursor );
                for ( const sicnu::outputs::OutputRecord &record : next.records )
                    selected.push_back( record );
                if ( next.nextCursor == cursor )
                    break; // defensive: never loop on a stuck cursor
                cursor = next.nextCursor;
            }
            if ( selected.isEmpty() )
            {
                sicnu::cli::CliErrorDetails details;
                details.exitCode = exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput );
                details.expected = "an execution id with committed outputs in this project";
                details.actual = execution.toStdString();
                details.hint = "run `outputs list` to discover execution ids";
                return io.finish( false, "outputs", Json::Value( Json::nullValue ),
                                  exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ), {},
                                  "no outputs for execution " + execution.toStdString(), &details );
            }
            records = selected;
        }
        else
        {
            return invalidUsage( io, sub, usage,
                                 QStringLiteral( "one of --execution or --asset is required (unbounded export is refused)" ) );
        }

        sicnu::outputs::ExportOptions options;

        // Phase-4 (WP B): --format=native|cog|pngw|kmz (default native).
        // The driver gate follows the LINKED GDAL: a missing driver refuses
        // upfront instead of failing per entry — the format is greyed out
        // in the UI and refused with a hint here (GOAL autonomy default 2).
        bool formatFound = false;
        const QString formatText = argValue( args, QStringLiteral( "--format" ), &formatFound );
        if ( formatFound )
        {
            const auto parsedFormat = sicnu::outputs::exportFormatFromString( formatText.toStdString() );
            if ( !parsedFormat )
                return invalidUsage( io, sub, usage,
                                     QStringLiteral( "--format must be native|cog|pngw|kmz, got '%1'" )
                                         .arg( formatText ) );
            const char *driver = nullptr;
            switch ( *parsedFormat )
            {
                case sicnu::outputs::ExportFormat::Cog:
                    driver = "COG";
                    break;
                case sicnu::outputs::ExportFormat::Pngw:
                    driver = "PNG";
                    break;
                case sicnu::outputs::ExportFormat::Kmz:
                    driver = "KMLSUPEROVERLAY";
                    break;
                case sicnu::outputs::ExportFormat::Native:
                    driver = nullptr;
                    break;
            }
            if ( driver && !sicnu::outputs::gdalDriverAvailable( driver ) )
            {
                sicnu::cli::CliErrorDetails details;
                details.exitCode = exprs_ns::exitCodeValue( exprs_ns::ExitCode::ValidationFailure );
                details.expected =
                    QStringLiteral( "a linked GDAL with the %1 driver" ).arg( driver ).toStdString();
                details.actual = QStringLiteral( "the linked GDAL lacks the %1 driver" ).arg( driver ).toStdString();
                details.hint = "re-run without --format (native copy) or pick another delivery format";
                return io.finish( false, "outputs", Json::Value( Json::nullValue ), details.exitCode, {},
                                  QStringLiteral( "driver missing: %1" ).arg( driver ).toStdString(),
                                  &details );
            }
            options.format = *parsedFormat;
        }

        // Phase-2 (WP C): --split-size=<MiB> streams files into
        // <name>.partNN volumes with per-volume sha256 manifests;
        // --resume continues an interrupted split export from the already
        // written part bytes (validated by size + streamed sha256 prefix;
        // a mismatched part restarts and is reported as "resume-rejected").
        // Epoch/byte arithmetic stays in long long (review rule: never
        // toInt on 64-bit quantities).
        bool splitFound = false;
        const QString splitText = argValue( args, QStringLiteral( "--split-size" ), &splitFound );
        if ( splitFound )
        {
            bool splitOk = false;
            const long long splitMiB = splitText.toLongLong( &splitOk );
            if ( !splitOk || splitMiB <= 0 )
            {
                return invalidUsage( io, sub, usage,
                                     QStringLiteral( "--split-size needs a positive integer (MiB), got '%1'" )
                                         .arg( splitText ) );
            }
            options.splitSizeBytes = splitMiB * 1024LL * 1024LL;
            // #2834: split volumes are raw bytes — the delivery-format
            // conversion does not run on the split branch, so a non-native
            // format would be reported but never produced. Typed refusal at
            // the CLI surface (the export seam refuses too).
            if ( options.format != sicnu::outputs::ExportFormat::Native )
            {
                return invalidUsage( io, sub, usage,
                                     QStringLiteral( "--split-size delivers native volumes only; combine it with --format=native (got %1)" )
                                         .arg( QString::fromStdString( sicnu::outputs::exportFormatToString( options.format ) ) ) );
            }
        }
        if ( hasFlag( args, QStringLiteral( "--resume" ) ) )
        {
            if ( options.splitSizeBytes <= 0 )
                return invalidUsage( io, sub, usage,
                                     QStringLiteral( "--resume is only meaningful together with --split-size=<MiB>" ) );
            options.resume = true;
        }

        // ACP-safe boundary via portable::toLocalPath: the destination crosses
        // to the fs-consuming export seam as UTF-8 bytes; the seam converts
        // through toLocalPath/pathFromUtf8 internally (never a bare
        // fs::path(std::string)).
        const sicnu::outputs::ExportResult result = sicnu::outputs::exportOutputsToDirectory(
            std::vector<sicnu::outputs::OutputRecord>( records.cbegin(), records.cend() ), dest.toStdString(), options );
        if ( result.status == sicnu::outputs::ExportStatus::TooLarge ||
             result.status == sicnu::outputs::ExportStatus::InvalidDestination ||
             result.status == sicnu::outputs::ExportStatus::SplitFormatConflict ||
             result.status == sicnu::outputs::ExportStatus::IoError )
        {
            sicnu::cli::CliErrorDetails details;
            const bool budget = result.status == sicnu::outputs::ExportStatus::TooLarge;
            const bool conflict = result.status == sicnu::outputs::ExportStatus::SplitFormatConflict;
            details.exitCode = exprs_ns::exitCodeValue(
                ( budget || conflict ) ? exprs_ns::ExitCode::ValidationFailure
                                       : exprs_ns::ExitCode::ExecutionFailure );
            details.expected = budget ? "an export within 2 GiB and 500 files"
                              : conflict ? "split exports with --format=native (the split branch does not convert)"
                                         : "a usable destination directory";
            details.actual = result.error;
            details.hint = budget ? "narrow the selection (--execution / --asset)"
                            : conflict ? "drop --split-size or drop --format"
                                       : "choose another --dest";
            return io.finish( false, "outputs", Json::Value( Json::nullValue ), details.exitCode, {},
                              sicnu::outputs::exportStatusToString( result.status ) + ": " + result.error,
                              &details );
        }

        // Optional zip deliverable (Qt-side adapter over the exported tree).
        bool zipFound = false;
        const QString zipPath = argValue( args, QStringLiteral( "--zip" ), &zipFound );
        Json::Value data( Json::objectValue );
        data["destination"] = dest.toStdString();
        data["manifest"] = result.manifestPath;
        data["copied"] = result.copied;
        data["missing"] = result.missing;
        data["totalBytes"] = static_cast<Json::Int64>( result.totalBytes );
        data["status"] = sicnu::outputs::exportStatusToString( result.status );
        // Phase-4 (WP B): the delivery format rides the report; per-entry
        // conversion provenance lives in the manifest (format/derivedFrom).
        data["format"] = sicnu::outputs::exportFormatToString( options.format );
        if ( result.failed > 0 )
            data["failed"] = result.failed;
        // Phase-2 (WP C): split/resume bookkeeping surfaces in the report.
        if ( options.splitSizeBytes > 0 )
            data["splitSizeBytes"] = static_cast<Json::Int64>( options.splitSizeBytes );
        if ( !result.notes.empty() )
        {
            Json::Value notes( Json::arrayValue );
            for ( const std::string &note : result.notes )
                notes.append( note );
            data["notes"] = notes;
        }
        if ( options.resume )
        {
            data["resumedParts"] = result.resumedParts;
            data["rejectedParts"] = result.rejectedParts;
        }
        if ( hasFlag( args, QStringLiteral( "--zip" ) ) || zipFound )
        {
            const QString zip = zipFound && !zipPath.isEmpty()
                                    ? zipPath
                                    : dest + QStringLiteral( ".zip" );
            QString zipError;
            if ( !sicnu::agent::spatial_tools::zipExportedDirectory( dest, zip, &zipError ) )
            {
                sicnu::cli::CliErrorDetails details;
                details.exitCode = exprs_ns::exitCodeValue( exprs_ns::ExitCode::ExecutionFailure );
                details.actual = zipError.toStdString();
                details.hint = "the directory export itself is still intact";
                return io.finish( false, "outputs", data,
                                  exprs_ns::exitCodeValue( exprs_ns::ExitCode::ExecutionFailure ), {},
                                  zipError.toStdString(), &details );
            }
            data["zip"] = zip.toStdString();
        }

        if ( result.status == sicnu::outputs::ExportStatus::Partial )
        {
            // Partial delivery is a degraded outcome: non-zero exit, the
            // manifest names the missing entries.
            sicnu::cli::CliErrorDetails details;
            details.exitCode = exprs_ns::exitCodeValue( exprs_ns::ExitCode::ExecutionFailure );
            details.expected = "every selected artifact exported";
            details.actual = QStringLiteral( "%1 copied, %2 missing" ).arg( result.copied ).arg( result.missing ).toStdString();
            details.hint = "see manifest.json entries with status=missing";
            return io.finish( false, "outputs", data, details.exitCode, {},
                              "EXPORT_PARTIAL: some artifacts could not be exported", &details );
        }
        return io.finish( true, "outputs", data,
                          exprs_ns::exitCodeValue( exprs_ns::ExitCode::Ok ), {} );
    }

    // ---------------- purge ----------------
    // purge --temp is the EXPLICIT "evaluate now" surface for the retention
    // rules (GOAL autonomy default 5 — the policy never runs at startup).
    // The evaluator (output_retention) decides: committed records protected,
    // lineage-referenced records protected, age window (default 7 days,
    // 0 = keep forever), quota sweep oldest-first. --temp scopes the applied
    // sweep to temp-state candidates (archived purge candidates are reported,
    // never touched here). --dry-run prints the pure plan: nothing deleted,
    // nothing audited.
    if ( sub == QLatin1String( "purge" ) )
    {
        if ( !hasFlag( args, QStringLiteral( "--temp" ) ) )
            return invalidUsage( io, sub, usage, QStringLiteral( "purge requires --temp (only the temporary scope is implemented)" ) );
        const bool dryRun = hasFlag( args, QStringLiteral( "--dry-run" ) );

        // Rules come from the SAME preferences the desktop app writes —
        // constructed with the app's org/app explicitly, because the CLI's
        // own QSettings identity differs.
        const QSettings appPreferences( QStringLiteral( "SICNU" ), QStringLiteral( "SICNU GEO RS" ) );
        sicnu::outputs::RetentionRule rule;
        rule.retentionDays =
            appPreferences.value( QStringLiteral( "preferences/outputs/retentionDays" ), 7 ).toInt();
        rule.quotaMB =
            appPreferences.value( QStringLiteral( "preferences/outputs/quotaMB" ), 0 ).toInt();

        QVector<sicnu::outputs::OutputRecord> records = collectFromProject( loaded );
        // The lineage fact is a hard protection (referenced records are never
        // purged): stamp it before evaluation — one bounded query per record.
        sicnu::agent::spatial_tools::applyLineageReferences(
            records, &loaded.context->workspaceService() );

        const long long nowMs = QDateTime::currentMSecsSinceEpoch();
        const sicnu::outputs::RetentionPlan plan = sicnu::outputs::evaluateRetention(
            std::vector<sicnu::outputs::OutputRecord>( records.cbegin(), records.cend() ),
            rule, nowMs, dryRun );

        // --temp scope: reap only temp-state purge candidates.
        std::vector<sicnu::outputs::RetentionCandidate> scoped;
        int archivedCandidates = 0;
        for ( const sicnu::outputs::RetentionCandidate &candidate : plan.candidates )
        {
            if ( candidate.action != sicnu::outputs::RetentionAction::Purge )
                continue;
            if ( candidate.record.state == sicnu::outputs::OutputState::Temp )
                scoped.push_back( candidate );
            else
                archivedCandidates++;
        }

        Json::Value data( Json::objectValue );
        data["dryRun"] = dryRun;
        Json::Value ruleJson( Json::objectValue );
        ruleJson["retentionDays"] = static_cast<Json::Int64>( rule.retentionDays );
        ruleJson["quotaMB"] = static_cast<Json::Int64>( rule.quotaMB );
        data["rule"] = ruleJson;
        Json::Value candidates( Json::arrayValue );
        for ( const sicnu::outputs::RetentionCandidate &candidate : scoped )
        {
            Json::Value entry = recordToJson( candidate.record );
            entry["reason"] = candidate.reason;
            candidates.append( entry );
        }
        data["candidates"] = candidates;
        data["candidateCount"] = static_cast<Json::Int64>( scoped.size() );
        data["archivedPurgeCandidates"] = archivedCandidates;
        data["kept"] = plan.kept;
        data["markedOrphaned"] = plan.markedOrphaned;
        data["liveBytes"] = static_cast<Json::Int64>( plan.totalBytes );

        if ( dryRun )
        {
            // Dry-run is a pure plan: nothing is deleted, nothing audited.
            return io.finish( true, "outputs", data,
                              exprs_ns::exitCodeValue( exprs_ns::ExitCode::Ok ), {} );
        }

        // Applied purge: per-record transactional reap — a failing file
        // deletion never aborts the sweep (the catalog entry still goes,
        // the warning is audited into failed[]), and there is never a
        // half-deleted record.
        int purged = 0;
        QStringList failed;
        Json::Value discarded( Json::arrayValue );
        for ( const sicnu::outputs::RetentionCandidate &candidate : scoped )
        {
            const sicnu::outputs::OutputRecord &record = candidate.record;
            const auto assetId =
                sicnu::data::AssetId::fromString( QString::fromStdString( record.assetId ) );
            if ( !assetId )
            {
                failed << QString::fromStdString( record.assetId );
                continue;
            }
            const sicnu::data::ReapResult result =
                loaded.context->dataManager().reap( sicnu::data::ReapRequest{ *assetId } );
            if ( result.unloaded )
            {
                purged++;
                discarded.append( record.assetId );
                // Unload with diagnostics is still a failed reap: the catalog
                // entry is gone, but the warning stays in failed[].
                for ( const sicnu::data::Diagnostic &diagnostic : result.diagnostics )
                    failed << QStringLiteral( "%1: %2" )
                                  .arg( QString::fromStdString( record.assetId ), diagnostic.message );
            }
            else
            {
                // unloaded==false: the candidate was not reaped. Record it so
                // the audit matches the non-zero exit below.
                if ( result.diagnostics.isEmpty() )
                    failed << QString::fromStdString( record.assetId );
                else
                {
                    for ( const sicnu::data::Diagnostic &diagnostic : result.diagnostics )
                        failed << QStringLiteral( "%1: %2" )
                                      .arg( QString::fromStdString( record.assetId ),
                                            diagnostic.message );
                }
            }
        }
        data["discarded"] = discarded;
        data["discardedCount"] = purged;
        data["kept"] = static_cast<Json::Int64>( scoped.size() ) - purged;

        // Audit record (schema sicnu.retention-record/1) appended to the
        // workspace audit trail — every applied retention run is audited.
        sicnu::workspace::RetentionRecord auditRecord;
        auditRecord.evaluatedAtMs = nowMs;
        auditRecord.dryRun = false;
        auditRecord.actor = QStringLiteral( "cli" );
        auditRecord.kept = scoped.size() - purged;
        auditRecord.purged = purged;
        auditRecord.markedOrphaned = plan.markedOrphaned;
        auditRecord.totalBytes = plan.totalBytes;
        auditRecord.failed = failed;
        sicnu::workspace::RetentionRecord::append( loaded.context->workspaceService(),
                                                   auditRecord );
        // An unparseable asset id, a reap that did not unload, or an unload
        // that still produced diagnostics is a degraded outcome — same exit
        // as a partial export. A clean unload (empty diagnostics) stays Ok.
        if ( !failed.isEmpty() )
        {
            sicnu::cli::CliErrorDetails details;
            details.exitCode = exprs_ns::exitCodeValue( exprs_ns::ExitCode::ExecutionFailure );
            details.expected = "every temp purge candidate reaped";
            details.actual = QStringLiteral( "%1 reaped, %2 failed" )
                                 .arg( purged )
                                 .arg( failed.size() )
                                 .toStdString();
            details.hint = "see the retention audit failed list";
            return io.finish( false, "outputs", data, details.exitCode, {},
                              "PURGE_FAILED: some temporary outputs could not be reaped",
                              &details );
        }
        return io.finish( true, "outputs", data,
                          exprs_ns::exitCodeValue( exprs_ns::ExitCode::Ok ), {} );
    }

    // ---------------- archive ----------------
    // The production committed→archived surface (GOAL 05 三期 WP C): moves
    // selected outputs into a user-named cold directory with per-file
    // atomic renames, batch rollback on any failure, lineage protection
    // (--force overrides), and a sicnu.output-archive/1 sidecar ledger next
    // to the project. The cold dir must be OUTSIDE the workspace asset root
    // (GOAL default 5) — checked with the ONE containment implementation.
    if ( sub == QLatin1String( "archive" ) )
    {
        bool destFound = false;
        const QString dest = argValue( args, QStringLiteral( "--dest" ), &destFound );
        if ( !destFound || dest.isEmpty() )
            return invalidUsage( io, sub, usage, QStringLiteral( "--dest=<dir> is required" ) );
        const bool dryRun = hasFlag( args, QStringLiteral( "--dry-run" ) );
        const bool force = hasFlag( args, QStringLiteral( "--force" ) );
        bool executionFound = false;
        const QString execution = argValue( args, QStringLiteral( "--execution" ), &executionFound );
        bool olderFound = false;
        const QString olderText = argValue( args, QStringLiteral( "--older-than" ), &olderFound );
        if ( !executionFound && !olderFound )
            return invalidUsage( io, sub, usage,
                                 QStringLiteral( "one of --execution=<id> or --older-than=<days> is required" ) );
        long long olderDays = 0;
        if ( olderFound )
        {
            bool daysOk = false;
            olderDays = olderText.toLongLong( &daysOk );
            if ( !daysOk || olderDays <= 0 )
                return invalidUsage( io, sub, usage,
                                     QStringLiteral( "--older-than needs a positive integer (days), got '%1'" )
                                         .arg( olderText ) );
        }

        QVector<sicnu::outputs::OutputRecord> records = collectFromProject( loaded );
        sicnu::agent::spatial_tools::applyLineageReferences(
            records, &loaded.context->workspaceService() );
        const long long nowMs = QDateTime::currentMSecsSinceEpoch();

        // The selection grammar is exclusive (docs: (--execution | --older-than));
        // giving both is a usage error, not a silent precedence (R3-5).
        if ( executionFound && olderFound )
            return invalidUsage( io, sub, usage,
                                 QStringLiteral( "--execution and --older-than are mutually exclusive" ) );

        QVector<sicnu::outputs::OutputRecord> selected;
        for ( const sicnu::outputs::OutputRecord &record : records )
        {
            // Only live outputs are archivable — orphaned/archived records
            // are skipped by the selection here (the library-level typed
            // refusals for those states stay covered by the unit tests).
            if ( record.state != sicnu::outputs::OutputState::Committed &&
                 record.state != sicnu::outputs::OutputState::Temp )
                continue;
            if ( executionFound )
            {
                if ( record.executionId != execution.toStdString() )
                    continue;
            }
            else
            {
                const long long ageMs = nowMs - record.completedAtMs;
                if ( record.completedAtMs <= 0 || ageMs < olderDays * 24LL * 60 * 60 * 1000 )
                    continue;
            }
            selected.push_back( record );
        }
        if ( selected.empty() )
            return invalidUsage( io, sub, usage,
                                 QStringLiteral( "no archivable outputs for the selection" ) );

        // Containment (GOAL default 5): the cold dir must be outside the
        // workspace asset root — the ONE sandbox policy
        // (workspace_containment.h), and it FAILS CLOSED: an unresolvable
        // --dest (.. in an unresolvable tail, dangling symlink) refuses
        // instead of skipping the check (R3-1).
        const QString storeRoot = QFileInfo( loaded.context->workspaceService().storePath() ).absolutePath();
        const QString canonicalDest =
            sicnu::agent::tool_catalog::containment::weaklyCanonicalPath( dest );
        sicnu::cli::CliErrorDetails containmentDetails;
        containmentDetails.exitCode = exprs_ns::exitCodeValue( exprs_ns::ExitCode::ValidationFailure );
        containmentDetails.actual = dest.toStdString();
        if ( canonicalDest.isEmpty() )
        {
            containmentDetails.expected = "a resolvable cold directory path";
            containmentDetails.hint = "the path could not be resolved (dangling symlink or .. in an "
                                      "unresolvable path); choose a plain directory";
            return io.finish( false, "outputs", Json::Value( Json::nullValue ), containmentDetails.exitCode, {},
                              "COLD_DIR_UNRESOLVABLE: " + dest.toStdString(), &containmentDetails );
        }
        if ( !storeRoot.isEmpty() &&
             sicnu::agent::tool_catalog::containment::canonicalPathWithin(
                 canonicalDest,
                 sicnu::agent::tool_catalog::containment::canonicalWorkspaceRoot( storeRoot ) ) )
        {
            containmentDetails.expected = "a cold directory outside the workspace asset root";
            containmentDetails.hint = "choose a directory outside the project's governed store";
            return io.finish( false, "outputs", Json::Value( Json::nullValue ), containmentDetails.exitCode, {},
                              "COLD_DIR_INSIDE_ASSET_ROOT: " + dest.toStdString(), &containmentDetails );
        }

        sicnu::outputs::ArchiveRequest request;
        // X-EN-04-F10: UTF-8 boundary — archiveOutputs decodes coldDir
        // through portable::pathFromUtf8; the narrow conversion mangled
        // non-ASCII cold directories on Windows.
        request.coldDir = dest.toUtf8().toStdString();
        request.nowMs = nowMs;
        request.force = force;
        request.dryRun = dryRun;
        const std::string ledgerPath = projectPath.toUtf8().toStdString() + ".output-archive.json";
        const sicnu::outputs::ArchiveResult result = sicnu::outputs::archiveOutputs(
            std::vector<sicnu::outputs::OutputRecord>( selected.cbegin(), selected.cend() ),
            request, ledgerPath );

        Json::Value data( Json::objectValue );
        data["dryRun"] = dryRun;
        data["coldDir"] = dest.toStdString();
        data["candidateCount"] = static_cast<Json::Int64>( selected.size() );
        data["totalBytes"] = static_cast<Json::Int64>( result.totalBytes );
        data["ledger"] = ledgerPath;
        Json::Value archived( Json::arrayValue );
        for ( const sicnu::outputs::ArchiveFileResult &row : result.archived )
        {
            Json::Value entry( Json::objectValue );
            entry["assetId"] = row.assetId;
            entry["executionId"] = row.executionId;
            entry["coldRelativePath"] = row.coldRelativePath;
            entry["bytes"] = static_cast<Json::Int64>( row.bytes );
            archived.append( entry );
        }
        data["archived"] = archived;
        if ( !dryRun )
        {
            data["rolledBack"] = result.rolledBack;
            if ( !result.manifestPath.empty() )
                data["manifest"] = result.manifestPath;
            if ( !result.manifestSha256.empty() )
                data["manifestSha256"] = result.manifestSha256;
        }
        if ( !result.ok )
            return archiveFailure( io, data, result.errorCode, result.error );
        return io.finish( true, "outputs", data,
                          exprs_ns::exitCodeValue( exprs_ns::ExitCode::Ok ), {} );
    }

    // ---------------- publish (phase-4 WP C) ----------------
    // `outputs publish <project> --execution=task-N --dest=<dir>`: one run's
    // outputs become a self-contained static STAC catalog (relative hrefs,
    // COG verdicts as asset properties, datetime from metadata with the
    // disclosed completedAt fallback). Missing --dest / --execution are
    // ADR 0211 usage errors (E-6); the destination contract mirrors export
    // (must not exist, must not overlap the governed tree).
    if ( sub == QLatin1String( "publish" ) )
    {
        bool destFound = false;
        const QString dest = argValue( args, QStringLiteral( "--dest" ), &destFound );
        if ( !destFound || dest.isEmpty() )
            return invalidUsage( io, sub, usage, QStringLiteral( "--dest=<dir> is required" ) );
        bool executionFound = false;
        const QString execution = argValue( args, QStringLiteral( "--execution" ), &executionFound );
        if ( !executionFound || execution.isEmpty() )
            return invalidUsage( io, sub, usage, QStringLiteral( "--execution=task-N is required" ) );

        QVector<sicnu::outputs::OutputRecord> records = collectFromProject( loaded );
        sicnu::outputs::ArchiveLedger ledgerOverlay;
        if ( sicnu::outputs::loadArchiveLedgerNearStore(
                 loaded.context->workspaceService().storePath().toStdString(), ledgerOverlay ) &&
             !ledgerOverlay.entries.empty() )
        {
            const std::vector<sicnu::outputs::OutputRecord> projected = sicnu::outputs::applyArchiveOverlay(
                std::vector<sicnu::outputs::OutputRecord>( records.cbegin(), records.cend() ),
                ledgerOverlay );
            records = QVector<sicnu::outputs::OutputRecord>( projected.cbegin(), projected.cend() );
        }

        sicnu::outputs::OutputCatalog catalog;
        catalog.replaceRecords( std::vector<sicnu::outputs::OutputRecord>( records.cbegin(), records.cend() ) );
        const sicnu::outputs::OutputPage page =
            catalog.queryByExecution( execution.toStdString(), sicnu::outputs::kMaxPageSize, 0 );
        std::vector<sicnu::outputs::OutputRecord> selected( page.records.cbegin(), page.records.cend() );
        int cursor = page.nextCursor;
        while ( cursor != 0 && static_cast<long long>( selected.size() ) < page.total )
        {
            const sicnu::outputs::OutputPage next =
                catalog.queryByExecution( execution.toStdString(), sicnu::outputs::kMaxPageSize, cursor );
            selected.insert( selected.end(), next.records.cbegin(), next.records.cend() );
            if ( next.nextCursor == cursor )
                break; // defensive: never loop on a stuck cursor
            cursor = next.nextCursor;
        }
        if ( selected.empty() )
        {
            sicnu::cli::CliErrorDetails details;
            details.exitCode = exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput );
            details.expected = "an execution id with committed outputs in this project";
            details.actual = execution.toStdString();
            details.hint = "run `outputs list` to discover execution ids";
            return io.finish( false, "outputs", Json::Value( Json::nullValue ),
                              details.exitCode, {}, "no outputs for execution " + execution.toStdString(),
                              &details );
        }

        // Destination contract: outside the governed tree, FAILS CLOSED —
        // the archive surface's exact discipline: an unresolvable --dest is
        // a typed ValidationFailure (not a usage error), and the workspace
        // asset ROOT is refused outright (a destination between governed
        // source dirs but still inside the store would slip a per-record
        // check only).
        const QString storeRoot = QFileInfo( loaded.context->workspaceService().storePath() ).absolutePath();
        const QString destCanon =
            sicnu::agent::tool_catalog::containment::weaklyCanonicalPath( dest );
        sicnu::cli::CliErrorDetails destDetails;
        destDetails.actual = dest.toStdString();
        if ( destCanon.isEmpty() )
        {
            destDetails.exitCode = exprs_ns::exitCodeValue( exprs_ns::ExitCode::ValidationFailure );
            destDetails.expected = "a resolvable publish destination";
            destDetails.hint = "the path could not be resolved (dangling symlink or .. in an "
                               "unresolvable path); choose a plain directory";
            return io.finish( false, "outputs", Json::Value( Json::nullValue ), destDetails.exitCode, {},
                              "PUBLISH_DEST_UNRESOLVABLE: " + dest.toStdString(), &destDetails );
        }
        if ( !storeRoot.isEmpty() &&
             sicnu::agent::tool_catalog::containment::canonicalPathWithin(
                 destCanon,
                 sicnu::agent::tool_catalog::containment::canonicalWorkspaceRoot( storeRoot ) ) )
        {
            destDetails.exitCode = exprs_ns::exitCodeValue( exprs_ns::ExitCode::ValidationFailure );
            destDetails.expected = "a destination outside the workspace asset root";
            destDetails.hint = "choose a directory outside the project's governed store";
            return io.finish( false, "outputs", Json::Value( Json::nullValue ), destDetails.exitCode, {},
                              "PUBLISH_DEST_INSIDE_ASSET_ROOT: " + dest.toStdString(), &destDetails );
        }
        for ( const sicnu::outputs::OutputRecord &record : selected )
        {
            const QString sourceDir = QFileInfo( QString::fromStdString( record.path ) ).absolutePath();
            const QString sourceCanon =
                sicnu::agent::tool_catalog::containment::weaklyCanonicalPath( sourceDir );
            if ( sourceCanon.isEmpty() )
            {
                destDetails.exitCode = exprs_ns::exitCodeValue( exprs_ns::ExitCode::ValidationFailure );
                destDetails.expected = "a resolvable governed source directory";
                destDetails.hint = "the source path could not be resolved safely (refusing closed)";
                return io.finish( false, "outputs", Json::Value( Json::nullValue ), destDetails.exitCode, {},
                                  "PUBLISH_SOURCE_UNRESOLVABLE: " + sourceDir.toStdString(),
                                  &destDetails );
            }
            if ( sicnu::agent::tool_catalog::containment::canonicalPathWithin( sourceCanon, destCanon ) ||
                 sicnu::agent::tool_catalog::containment::canonicalPathWithin( destCanon, sourceCanon ) )
            {
                sicnu::cli::CliErrorDetails details;
                details.exitCode = exprs_ns::exitCodeValue( exprs_ns::ExitCode::ExecutionFailure );
                details.expected = "a destination outside the governed asset tree";
                details.actual = dest.toStdString();
                details.hint = "the publish destination must not overlap any governed source directory";
                return io.finish( false, "outputs", Json::Value( Json::nullValue ), details.exitCode, {},
                                  QStringLiteral( "destination %1 overlaps the governed asset tree of %2" )
                                      .arg( dest, QString::fromStdString( record.path ) )
                                      .toStdString(),
                                  &details );
            }
        }

        std::vector<sicnu::geo::StacPublishAsset> assets;
        assets.reserve( selected.size() );
        for ( const sicnu::outputs::OutputRecord &record : selected )
        {
            sicnu::geo::StacPublishAsset asset;
            asset.assetId = record.assetId;
            asset.executionId = record.executionId;
            asset.path = record.path;
            asset.displayName = record.displayName;
            asset.kind = record.kind;
            asset.fromArchive = record.state == sicnu::outputs::OutputState::Archived;
            asset.completedAtMs = record.completedAtMs;
            assets.push_back( asset );
        }
        sicnu::geo::StacPublishOptions options;
        options.generatedAtMs = QDateTime::currentMSecsSinceEpoch();
        // WP A contract: an Archived record's cold copy is served only after
        // the ledger batch manifest verifies it (same rule as export).
        if ( !ledgerOverlay.entries.empty() )
            options.archiveLedger = &ledgerOverlay;
        const sicnu::geo::StacPublishResult result = sicnu::geo::publishRunAsStac( assets, dest.toStdString(), options );
        if ( !result.ok )
        {
            sicnu::cli::CliErrorDetails details;
            const bool budget = result.errorCode == "budget";
            const bool destination = result.errorCode == "destination";
            details.exitCode = exprs_ns::exitCodeValue(
                budget ? exprs_ns::ExitCode::ValidationFailure : exprs_ns::ExitCode::ExecutionFailure );
            details.expected = budget ? "a publish within the 500-item ceiling"
                              : destination ? "a non-existing destination directory"
                                            : "at least one publishable raster asset";
            details.actual = result.error;
            details.hint = budget ? "split the selection" : "check the destination and the run's outputs";
            return io.finish( false, "outputs", Json::Value( Json::nullValue ), details.exitCode, {},
                              result.errorCode + ": " + result.error, &details );
        }

        Json::Value data( Json::objectValue );
        data["destination"] = dest.toStdString();
        data["catalog"] = result.catalogHref;
        data["published"] = result.published;
        data["skipped"] = static_cast<Json::Int64>( result.entries.size() - result.published );
        data["totalBytes"] = static_cast<Json::Int64>( result.totalBytes );
        data["manifest"] = result.manifestPath;
        return io.finish( true, "outputs", data,
                          exprs_ns::exitCodeValue( exprs_ns::ExitCode::Ok ), {} );
    }

    // ---------------- restore ----------------
    if ( sub == QLatin1String( "restore" ) )
    {
        bool assetFound = false;
        const QString assets = argValue( args, QStringLiteral( "--asset" ), &assetFound );
        if ( !assetFound || assets.isEmpty() )
            return invalidUsage( io, sub, usage, QStringLiteral( "--asset=<id>[,...] is required" ) );
        const QStringList ids = assets.split( QLatin1Char( ',' ), Qt::SkipEmptyParts );
        std::vector<std::string> assetIds;
        for ( const QString &id : ids )
            assetIds.push_back( id.trimmed().toStdString() );
        if ( assetIds.empty() )
            return invalidUsage( io, sub, usage, QStringLiteral( "--asset=<id>[,...] is required" ) );

        const std::string ledgerPath = projectPath.toUtf8().toStdString() + ".output-archive.json";
        sicnu::outputs::RestoreRequest request;
        request.nowMs = QDateTime::currentMSecsSinceEpoch();
        const sicnu::outputs::RestoreResult result =
            sicnu::outputs::restoreOutputs( assetIds, ledgerPath, request );

        Json::Value data( Json::objectValue );
        Json::Value restored( Json::arrayValue );
        for ( const sicnu::outputs::ArchiveLedgerEntry &entry : result.restored )
        {
            Json::Value row( Json::objectValue );
            row["assetId"] = entry.assetId;
            row["executionId"] = entry.executionId;
            row["originalPath"] = entry.originalPath;
            restored.append( row );
        }
        data["restored"] = restored;
        data["restoredCount"] = static_cast<Json::Int64>( result.restored.size() );
        data["rolledBack"] = result.rolledBack;
        if ( !result.ok )
            return archiveFailure( io, data, result.errorCode, result.error );
        return io.finish( true, "outputs", data,
                          exprs_ns::exitCodeValue( exprs_ns::ExitCode::Ok ), {} );
    }

    return invalidUsage( io, sub, usage );
}
