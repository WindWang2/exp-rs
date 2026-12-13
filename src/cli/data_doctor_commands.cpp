/***************************************************************************
 * data_doctor_commands.cpp — `data-doctor` subcommand (phase-2 WP B).
 *
 * Composes the Qt-free batch kernel (runBatchConcurrent) with the report
 * renderer. Exit codes follow the stable contract (docs/headless/README.md);
 * data-quality verdicts live in the report itself, so a completed batch with
 * error findings is a successful ANSWER (exit 0) — scripts tell "bad data"
 * from "failed tool" via summary.errors, not the exit code.
 ***************************************************************************/

#include "data_doctor_commands.h"

#include "geospatial/doctor/data_doctor_batch.h"
#include "geospatial/doctor/data_doctor_report_render.h"

#include "exprs/exit_codes.h"

#include <QFile>
#include <QTextStream>

#include <json/json.h>

#include "agent/harness/jsonio.h"

#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace exprs_ns = exprs;

namespace sicnu::cli
{
namespace
{

int usageError( const CliIO &io, const std::string &command, const std::string &reason,
                const std::string &expected, const std::string &actual, const std::string &hint )
{
    CliErrorDetails details;
    details.exitCode = exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput );
    details.expected = expected;
    details.actual = actual;
    details.hint = hint;
    return io.finish( false, command, {}, details.exitCode, {}, reason, &details );
}

constexpr const char *kRunUsage =
    "usage: data-doctor run <path…> [--timeout <seconds>] [--json]";
constexpr const char *kReportUsage =
    "usage: data-doctor report <in> --format html|json --out <path>";

/// Reads @p path as a strict single JSON document; false when unreadable,
/// over the size budget, or unparseable.
bool readJsonDocument( const QString &path, Json::Value &doc )
{
    QFile file( path );
    if ( path.isEmpty() || !file.open( QIODevice::ReadOnly ) )
        return false;
    // `report` re-renders run outputs, which live in the low KiB range; a
    // 50 MiB budget is generous headroom, not a data plane (review C-2).
    // #2315: the budget must gate BEFORE the slurp, and the parse must pin
    // depth — parseFromStream here used the deployment-dependent default.
    constexpr qint64 kMaxInputBytes = 50 * 1024 * 1024;
    if ( file.size() > kMaxInputBytes )
        return false;
    const QByteArray bytes = file.readAll();
    std::string errors;
    return sicnu::jsonio::parseBounded(
        sicnu::jsonio::bytesOf( bytes.constData(), bytes.size() ), doc, &errors, 128,
        static_cast<std::size_t>( kMaxInputBytes ) );
}

/// `run` body: batch diagnosis over the ordered paths.
int runSubcommand( const QStringList &paths, int timeoutSeconds, const CliIO &io )
{
    std::vector<std::string> stdPaths;
    stdPaths.reserve( paths.size() );
    for ( const QString &path : paths )
        stdPaths.push_back( path.toStdString() );

    sicnu::geo::DoctorBatchOptions options;
    options.perFileTimeoutSeconds = timeoutSeconds;

    const std::vector<sicnu::geo::DoctorBatchItem> items = sicnu::geo::runBatchConcurrent(
        stdPaths, options,
        []( const std::string & ) { return cliIsInterrupted(); }, 2 );

    const Json::Value report = sicnu::geo::renderDoctorReportJson( items );
    // Exit 4 speaks about the PROCESS (SIGINT/cooperative stop), not about
    // how far the batch got: a partially completed batch interrupted by the
    // operator still returns Cancelled — the completed reports ride along in
    // the document (review S1: the mapping must hold in --json mode too,
    // which is exactly the mode scripts consume).
    const bool interrupted = cliIsInterrupted();

    if ( io.json || io.jsonLines )
        return io.finish( !interrupted, "data-doctor", report,
                          interrupted
                              ? exprs_ns::exitCodeValue( exprs_ns::ExitCode::Cancelled )
                              : exprs_ns::exitCodeValue( exprs_ns::ExitCode::Ok ) );

    // Text report: one honest line per state-bearing row, then the summary.
    for ( const Json::Value &finding : report["findings"] )
    {
        std::string tag = "OK  ";
        const std::string severity = finding["severity"].asString();
        if ( severity == "error" )
            tag = "ERROR";
        else if ( severity == "warning" )
            tag = "WARN";
        else if ( severity == "info" )
            tag = "INFO";
        std::cout << tag << " [" << finding["check"].asString() << "] "
                  << finding["path"].asString() << " — " << finding["message"].asString() << "\n";
    }
    const Json::Value &summary = report["summary"];
    std::cout << "DATA DOCTOR " << summary["total"].asInt() << " input(s), "
              << summary["completed"].asInt() << " completed, " << summary["cancelled"].asInt()
              << " cancelled, " << summary["timeout"].asInt() << " timed out, "
              << summary["errors"].asInt() << " error(s), " << summary["warnings"].asInt()
              << " warning(s)\n";
    if ( interrupted )
        return exprs_ns::exitCodeValue( exprs_ns::ExitCode::Cancelled );
    return exprs_ns::exitCodeValue( exprs_ns::ExitCode::Ok );
}

/// `report` body: re-render a sicnu.doctor-report/1 document.
int reportSubcommand( const QString &inputPath, const QString &format, const QString &outPath,
                      const CliIO &io )
{
    Json::Value doc;
    if ( !readJsonDocument( inputPath, doc ) || !doc.isObject() ||
         doc.get( "kind", "" ).asString() != "sicnu.doctor-report" )
    {
        return usageError( io, "data-doctor report",
                           "input is not a sicnu.doctor-report/1 document: " + inputPath.toStdString(),
                           "a sicnu.doctor-report/1 JSON document (kind \"sicnu.doctor-report\")",
                           inputPath.toStdString(),
                           "produce one with: data-doctor run <path…> --json > report.json" );
    }

    // A structurally hostile document (object/array where the renderer wants
    // string/int) must answer exit 6 like any other unusable input — the
    // same threat model the MCP surface guards at its dispatch (review C-1):
    // jsoncpp raises LogicError on typed member access, and an uncaught one
    // would abort the process instead of answering the contract.
    std::string payload;
    try
    {
        if ( format == QLatin1String( "html" ) )
            payload = sicnu::geo::renderDoctorReportHtmlFromDoc( doc );
        else
            payload = Json::writeString( Json::StreamWriterBuilder(), doc ); // normalized passthrough
    }
    catch ( const Json::LogicError &e )
    {
        return usageError( io, "data-doctor report",
                           std::string( "input document is not a usable sicnu.doctor-report/1 "
                                        "document (type mismatch): " ) +
                               e.what(),
                           "a well-typed sicnu.doctor-report/1 document",
                           inputPath.toStdString(),
                           "produce one with: data-doctor run <paths> --json > report.json" );
    }

    std::ofstream out( outPath.toStdString(), std::ios::binary );
    if ( !out.is_open() )
    {
        return usageError( io, "data-doctor report",
                           "cannot write output file: " + outPath.toStdString(),
                           "a writable --out path", outPath.toStdString(), kReportUsage );
    }
    out << payload;
    out.flush();
    if ( !out.good() )
    {
        return usageError( io, "data-doctor report",
                           "failed while writing output file: " + outPath.toStdString(),
                           "a writable --out path", outPath.toStdString(), kReportUsage );
    }

    if ( io.json || io.jsonLines )
    {
        Json::Value data( Json::objectValue );
        data["input"] = inputPath.toStdString();
        data["format"] = format.toStdString();
        data["out"] = outPath.toStdString();
        data["bytes"] = static_cast<Json::Int64>( payload.size() );
        return io.finish( true, "data-doctor report", data, exprs_ns::exitCodeValue( exprs_ns::ExitCode::Ok ) );
    }
    std::cout << "DATA DOCTOR report written: " << outPath.toStdString() << " ("
              << payload.size() << " bytes)\n";
    return exprs_ns::exitCodeValue( exprs_ns::ExitCode::Ok );
}

} // namespace

int commandDataDoctor( QStringList args, const CliIO &io )
{
    // All four global envelope flags must leave the argument list before
    // subcommand parsing (review S2): --json-lines/--quiet/--progress-json
    // would otherwise fall into the unknown-argument path as usage errors.
    // extractGlobalFlags is the shared inline in cli_commands.h (the same
    // idiom the session/lab/dataset command families use).
    extractGlobalFlags( args );

    if ( args.isEmpty() )
        return usageError( io, "data-doctor", "no data-doctor subcommand given",
                           "run|report", "", kRunUsage );

    const QString sub = args.takeFirst();
    if ( sub == QLatin1String( "run" ) )
    {
        int timeoutSeconds = 30; // GOAL budget: one dataset ≤ 30 s (overridable, capped)
        QStringList paths;
        while ( !args.isEmpty() )
        {
            const QString arg = args.takeFirst();
            if ( arg == QLatin1String( "--timeout" ) )
            {
                if ( args.isEmpty() )
                    return usageError( io, "data-doctor", "--timeout needs a value",
                                       "--timeout <seconds>", "--timeout", kRunUsage );
                bool ok = false;
                timeoutSeconds = args.takeFirst().toInt( &ok );
                if ( !ok || timeoutSeconds <= 0 || timeoutSeconds > 120 )
                    return usageError( io, "data-doctor", "--timeout must be 1..120 seconds",
                                       "1..120", QString::number( timeoutSeconds ).toStdString(),
                                       kRunUsage );
            }
            else if ( arg.startsWith( QLatin1String( "--" ) ) )
            {
                return usageError( io, "data-doctor", "unknown data-doctor run argument",
                                   "<path…> | --timeout <seconds>", arg.toStdString(), kRunUsage );
            }
            else
            {
                paths << arg;
            }
        }
        if ( paths.isEmpty() )
            return usageError( io, "data-doctor", "no dataset path given",
                               "at least one <path>", "", kRunUsage );
        return runSubcommand( paths, timeoutSeconds, io );
    }

    if ( sub == QLatin1String( "report" ) )
    {
        QString inputPath;
        QString format = QStringLiteral( "json" );
        QString outPath;
        while ( !args.isEmpty() )
        {
            const QString arg = args.takeFirst();
            if ( arg == QLatin1String( "--format" ) )
            {
                if ( args.isEmpty() )
                    return usageError( io, "data-doctor report", "--format needs a value",
                                       "html|json", "--format", kReportUsage );
                format = args.takeFirst();
                if ( format != QLatin1String( "html" ) && format != QLatin1String( "json" ) )
                    return usageError( io, "data-doctor report", "unknown --format",
                                       "html|json", format.toStdString(), kReportUsage );
            }
            else if ( arg == QLatin1String( "--out" ) )
            {
                if ( args.isEmpty() )
                    return usageError( io, "data-doctor report", "--out needs a value",
                                       "--out <path>", "--out", kReportUsage );
                outPath = args.takeFirst();
            }
            else if ( arg.startsWith( QLatin1String( "--" ) ) )
            {
                return usageError( io, "data-doctor report", "unknown data-doctor report argument",
                                   "<in> | --format html|json | --out <path>", arg.toStdString(),
                                   kReportUsage );
            }
            else if ( inputPath.isEmpty() )
            {
                inputPath = arg;
            }
            else
            {
                return usageError( io, "data-doctor report", "more than one input document given",
                                   "exactly one <in>", arg.toStdString(), kReportUsage );
            }
        }
        if ( inputPath.isEmpty() )
            return usageError( io, "data-doctor report", "no input document given",
                               "exactly one <in>", "", kReportUsage );
        if ( outPath.isEmpty() )
            return usageError( io, "data-doctor report", "--out <path> is required",
                               "--out <path>", "", kReportUsage );
        return reportSubcommand( inputPath, format, outPath, io );
    }

    return usageError( io, "data-doctor", "unknown data-doctor subcommand",
                       "run|report", sub.toStdString(), kRunUsage );
}

} // namespace sicnu::cli
