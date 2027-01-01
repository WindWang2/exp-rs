/***************************************************************************
 * src/cli/cli_commands.cpp
 ***************************************************************************/
#include "cli_commands.h"
#include "cli_tool_commands.h"
#include "cli_passport_commands.h"

#include "cli_env_doctor.h"
#include "data_doctor_commands.h"

#include <cpl_vsi.h>

#include "platform/jsonio.h"
#include "data/import_preflight.h"

#include "geospatial/doctor/data_doctor.h"
#include "geospatial/formats/format_profiles.h"
#include "geospatial/products/product_registry.h"
#include "geospatial/probe/probe.h"
#include "geospatial/remote/remote_identity_token.h"
#include "geospatial/util/resource_uri.h"
#include "geospatial/remote/remote_source_validator.h"
#include "geospatial/remote/range_cache.h"
// ADR 0159 dry-run declaration for `data plan` (sicnu::operators::rs::
// dryRunCnProductImport); the call below referenced it without this
// declaration, so master HEAD failed to compile (C3083/C2039/C3861).
#include "operators/rs/rs_product_import_plan.h"
#include "geospatial/stac/stac_mapper.h"
// Cloud-Native Data Fabric / Data Cube 10.0 (additive surfaces).
#include "geospatial/fabric/catalog_service.h"
#include "geospatial/fabric/mirror.h"
#include "geospatial/fabric/prefetch.h"
#include "geospatial/fabric/query_planner.h"
#include "geospatial/raster/raster_writer.h"
#include "geospatial/util/atomic_fs.h"

#include "rs_pipeline_runner.h"
#include "cli_project_ops.h"
#include "outputs_commands.h"
#include "outputs_crypto_commands.h"
#include "history_commands.h"
#include "cli_dataset_commands.h"
#include "cli_lab_commands.h"
#include "cli_agent_ops_commands.h"

#include <array>
#include <chrono>
#include <condition_variable>
#include <future>
#include <mutex>

#include "exprs/exit_codes.h"
#include "exprs/external_process.h"
#include "exprs/plugin_capabilities.h"
#include "exprs/plugin_discovery.h"
#include "exprs/plugin_index.h"
#include "exprs/plugin_diagnostics.h"
#include "exprs/plugin_loader.h"
#include "exprs/plugin_manifest.h"
#include "exprs/plugin_package.h"
#include "exprs/plugin_registry.h"
#include "exprs/plugin_validator.h"
#include "exprs/version.h"
#include "exprs/workflow_schema.h"
#include "plugins/framework/data_provider_registry.h"
#include "plugins/framework/plugin_agent_tool_provider.h"
#include "plugins/framework/plugin_model_runtime_bridge.h"
#include "plugins/framework/plugin_runtime_host.h"

#include "operators/framework/model_catalog.h"
#include "operators/framework/rs_operator_registry.h"
#include "operators/runtime/model_runtime.h"
#include "processing/framework/algorithm_engine.h"
#include "processing/framework/algorithm_meta_store.h"
#include "operators/framework/rs_operator_error.h"
#include <csignal>
#include "platform/portable.h"
#include "processing/framework/algorithm_search.h"
#include "processing/framework/atomic_algorithm_registry.h"
#include "workflow/workflow_definition.h"
#include "workflow/workflow_checkpoint.h"
#include "workflow/workflow_run_coordinator.h"
#include "workflow/workflow_run_lock.h"

#include <filesystem>
#include <vector>

#include <QCoreApplication>
#include <QFileInfo>

#include <qgsproject.h>

#include <fstream>
#include <iostream>
#include <sstream>

#include <QJsonDocument>

using namespace sicnu::cli;
namespace operators = sicnu::operators;
namespace processing = sicnu::processing;
namespace exprs_ns = exprs;

namespace {

/// Track 14 (WP-B): one construction site for the usage-error four-tuple —
/// code + reason + the usage line as the suggested action. No call site
/// assembles error strings by hand.
int usageError( const CliIO &io, const std::string &command, const std::string &usage )
{
    // The usage line IS the reason and the suggested action in one; the
    // hint segment stays empty so text mode does not print it twice.
    const CliErrorDetails details {
        .exitCode = exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ) };
    return io.finish( false, command, {},
                      exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ), {},
                      usage, &details );
}

/// swarm-review WFC-3: this comment used to claim the fix covered the data
/// family while rejectUnknownCliFlag was only wired into pipeline / workflow /
/// / catalog — the data branches below silently dropped every `--`-shaped
/// typo. Every data branch below now runs this gate after consuming its own
/// known flags (`data catalog search` carries the equivalent inline gate,
/// which also parses its four value flags), so the claim is true again.
///
/// Issue #1597 (second half): dataset/experiment/reproduce already refuse
/// unknown flags (rejectUnknownArgs); the pipeline/workflow/catalog/data
/// families used to skip them silently, so a typo'd optional flag ran a
/// DIFFERENT command than typed and exited 0. Same rule as the algorithms
/// lane: only `--`-prefixed leftovers are refused (positional tokens keep
/// their per-subcommand meaning), and the four-tuple names the flag so the
/// typo is obvious. Returns the refusal exit code, or 0 when every token
/// was consumed.
int rejectUnknownCliFlag( const QStringList &args, const CliIO &io, const char *command,
                          const char *accepted )
{
    for ( const QString &token : args )
    {
        if ( !token.startsWith( QStringLiteral( "--" ) ) || token == QLatin1String( "--" ) )
            continue;
        const CliErrorDetails details {
            .exitCode = exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ),
            .expected = accepted,
            .actual = token.toStdString() };
        return io.finish( false, command, {},
                          exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ), {},
                          "unknown flag: " + token.toStdString(), &details );
    }
    return 0;
}

/// F-S-cli-02-04: type-tolerant readers for operator/plugin-supplied JSON.
/// A plugin that writes "success"/"cancelled"/"error" with the wrong type
/// used to throw Json::LogicError out of the conformance kit (or the run
/// envelope check), and the dispatch boundary collapsed every completed
/// check into one "uncaught exception" — treat a wrong type as absent
/// (the check then fails typed, with its own code).
std::string jsonStringOr( const Json::Value &value, const char *key, const std::string &fallback = {} )
{
    if ( !value.isObject() || !value.isMember( key ) )
        return fallback;
    const Json::Value &member = value[key];
    return member.isString() ? member.asString() : fallback;
}

bool jsonBoolOr( const Json::Value &value, const char *key, bool fallback = false )
{
    if ( !value.isObject() || !value.isMember( key ) )
        return fallback;
    const Json::Value &member = value[key];
    return member.isBool() ? member.asBool() : fallback;
}

// X-EN-05-F02 / X-UI-07-F04: the conformance probes (PT_CANCEL /
// PT_PERMISSIONS) run plugin operator code on runner threads that the
// budget loop DETACHES on timeout. Unloading the plugin (dlclose) while a
// detached runner is still inside factory-created code is use-after-unload
// — the crash the items name. Every runner registers itself here for its
// whole lifetime (including the detached tail), and the conformance unload
// sites drain the gate before touching the plugin's DSO.
struct BoundedProbeGate
{
    std::mutex mutex;
    std::condition_variable cv;
    int inFlight = 0;
};

BoundedProbeGate &boundedProbeGate()
{
    // Never destroyed: a probe runner still executing after the 30 s drain
    // timeout can outlive main(), and its ScopedBoundedProbe destructor must
    // never lock a destroyed mutex/condition_variable.
    static BoundedProbeGate *gate = new BoundedProbeGate();
    return *gate;
}

class ScopedBoundedProbe
{
  public:
    ScopedBoundedProbe()
    {
        BoundedProbeGate &gate = boundedProbeGate();
        std::lock_guard<std::mutex> lock( gate.mutex );
        ++gate.inFlight;
    }
    ~ScopedBoundedProbe()
    {
        BoundedProbeGate &gate = boundedProbeGate();
        {
            std::lock_guard<std::mutex> lock( gate.mutex );
            --gate.inFlight;
        }
        gate.cv.notify_all();
    }
};

/// Returns true once every probe runner finished; false when probes are
/// still executing after the grace window — callers must NOT unload.
bool waitForBoundedProbesDrained( int timeoutMs )
{
    BoundedProbeGate &gate = boundedProbeGate();
    std::unique_lock<std::mutex> lock( gate.mutex );
    return gate.cv.wait_for( lock, std::chrono::milliseconds( timeoutMs ),
                             [&gate] { return gate.inFlight == 0; } );
}

} // namespace

namespace {

// Workflow/pipeline documents are user-supplied files: the legacy
// The deprecated reader API recursed without a depth bound (a file of '[' bytes
// overflowed the stack), and the unbounded slurp read the whole file before
// any cap could refuse it. 8 MiB matches the harness workflow cap (#2270).
Json::Value parseJsonFile( const std::string &path, std::string &error )
{
    std::string bytes;
    if ( !sicnu::jsonio::readFileBounded( path, bytes, &error, 8 * 1024 * 1024 ) )
        return Json::Value( Json::nullValue );
    Json::Value parsed;
    if ( !sicnu::jsonio::parseBounded( bytes, parsed, &error, 128, 8 * 1024 * 1024 ) )
    {
        error = "invalid JSON in " + path + ": " + error;
        return Json::Value( Json::nullValue );
    }
    return parsed;
}

Json::Value parseScalar( const std::string &text )
{
    Json::Value parsed;
    // A scalar that fails to parse is just the literal string — but the
    // parse itself must still be depth-pinned: `--param k=` plus a few
    // thousand '[' is attacker-controlled input to the same recursive
    // parser.
    if ( sicnu::jsonio::parseBounded( text, parsed, nullptr ) )
        return parsed;
    return Json::Value( text );
}

bool takeFlag( QStringList &args, const QString &name )
{
    if ( !args.contains( name ) )
        return false;
    args.removeAll( name );
    return true;
}

QString takeValue( QStringList &args, const QString &name, bool &present )
{
    const int index = args.indexOf( name );
    if ( index < 0 )
    {
        present = false;
        return {};
    }
    // Never eat another flag as this flag's value: `--group --tag x` leaves
    // `--tag` for its own parse, and callers see an empty value for --group.
    if ( index + 1 >= args.size() || args[index + 1].startsWith( QStringLiteral( "--" ) ) )
    {
        args.removeAt( index );
        present = true;
        return {};
    }
    const QString value = args[index + 1];
    args.removeAt( index );
    args.removeAt( index );
    present = true;
    return value;
}



// ---------------------------------------------------------------------------
// algorithms
// ---------------------------------------------------------------------------

/// `algorithms search` — authoritative search over the descriptor universe
/// via processing::searchAlgorithms: the same engine and contract MCP's
/// search_algorithms drives, so both surfaces return identical ids/order.
/// Flags: --group g --tag a,b --purpose p --task f --modality m[,m2]
///        --input-type T --output-type T --large-raster-safe --limit n --cursor n
int commandAlgorithmsSearch( QStringList args,
                             const std::vector<processing::AlgorithmDescriptor> &descriptors,
                             const CliIO &io )
{
    processing::AlgorithmSearchQuery query;

    // A value-flag followed by another flag (or by nothing) is a usage error
    // — e.g. `--group --tag sar` — not an empty filter value.
    QString missingValueFlag;
    const auto value = [&args, &missingValueFlag]( const QString &name ) {
        bool present = false;
        const QString v = takeValue( args, name, present );
        if ( present && v.isEmpty() && missingValueFlag.isEmpty() )
            missingValueFlag = name;
        return v.toStdString();
    };
    query.group = value( QStringLiteral( "--group" ) );
    if ( args.contains( QStringLiteral( "--tag" ) ) )
        query.tags = processing::splitSearchList( value( QStringLiteral( "--tag" ) ) );
    query.purpose = value( QStringLiteral( "--purpose" ) );
    query.taskFamily = value( QStringLiteral( "--task" ) );
    if ( args.contains( QStringLiteral( "--modality" ) ) )
        query.modalities = processing::splitSearchList( value( QStringLiteral( "--modality" ) ) );
    query.inputType = value( QStringLiteral( "--input-type" ) );
    query.outputType = value( QStringLiteral( "--output-type" ) );
    query.largeRasterSafeOnly = takeFlag( args, QStringLiteral( "--large-raster-safe" ) );

    if ( !missingValueFlag.isEmpty() )
        return io.finish( false, "algorithms", {},
                          exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ), {},
                          "algorithms search: " + missingValueFlag.toStdString()
                              + " requires a value" );

    bool badNumber = false;
    const auto intValue = [&args, &badNumber]( const QString &name, int fallback ) {
        bool flag = false;
        const QString raw = takeValue( args, name, flag );
        if ( !flag )
            return fallback;
        bool ok = false;
        const int v = raw.toInt( &ok );
        if ( !ok )
            badNumber = true;
        return ok ? v : fallback;
    };
    query.limit = intValue( QStringLiteral( "--limit" ), 0 );
    query.cursor = intValue( QStringLiteral( "--cursor" ), 0 );
    if ( badNumber )
        return io.finish( false, "algorithms", {}, exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ), {},
                          "--limit/--cursor expect integers" );

    for ( const QString &leftover : args )
        if ( leftover.startsWith( QStringLiteral( "--" ) ) )
            return io.finish( false, "algorithms", {}, exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ), {},
                              "unknown flag: " + leftover.toStdString() );

    // Remaining positional args join as free text (space-separated).
    QStringList positional;
    for ( const QString &a : args )
        positional.push_back( a );
    query.text = positional.join( ' ' ).toStdString();

    const bool hasFilter = !query.group.empty() || !query.tags.empty()
                           || !query.purpose.empty() || !query.taskFamily.empty()
                           || !query.modalities.empty() || !query.inputType.empty()
                           || !query.outputType.empty() || query.largeRasterSafeOnly;
    if ( query.text.empty() && !hasFilter )
        return io.finish( false, "algorithms", {},
                          exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ), {},
                          "usage: algorithms search [text] [--group g] [--tag a,b] [--purpose p] "
                          "[--task f] [--modality m] [--input-type T] [--output-type T] "
                          "[--large-raster-safe] [--limit n] [--cursor n]" );

    const auto result = processing::searchAlgorithms( descriptors, query );
    if ( result.error.has_value() )
        return io.finish( false, "algorithms", {},
                          exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ), {},
                          "search_algorithms: " + *result.error );

    Json::Value entries( Json::arrayValue );
    for ( const auto &hit : result.hits )
    {
        const auto &descriptor = descriptors[hit.index];
        Json::Value entry( Json::objectValue );
        entry["id"] = descriptor.id;
        entry["display_name"] = descriptor.displayName;
        entry["group"] = descriptor.group;
        entry["description"] = descriptor.description;
        Json::Value tags( Json::arrayValue );
        for ( const auto &t : descriptor.agentMetadata.tags )
            tags.append( t );
        entry["tags"] = tags;
        entry["source"] = sicnu::plugins::PluginRuntimeHost::instance().isPluginOperator( descriptor.id )
                              ? "plugin"
                              : "builtin";
        entries.append( entry );
    }

    // Same object shape as MCP search_algorithms (ids/order identical by
    // construction): {algorithms, count, total, limit, cursor, next_cursor,
    // hints?}.
    Json::Value data( Json::objectValue );
    data["algorithms"] = entries;
    data["count"] = static_cast<int>( entries.size() );
    data["total"] = result.total;
    data["limit"] = result.limit;
    data["cursor"] = result.cursor;
    data["next_cursor"] = result.nextCursor;

    if ( result.total == 0 )
    {
        const auto toJson = []( const std::vector<std::string> &values ) {
            Json::Value list( Json::arrayValue );
            for ( const auto &v : values )
                list.append( v );
            return list;
        };
        Json::Value vocabulary( Json::objectValue );
        vocabulary["groups"] = toJson( result.vocabulary.groups );
        vocabulary["tags"] = toJson( result.vocabulary.tags );
        vocabulary["task_families"] = toJson( result.vocabulary.taskFamilies );
        vocabulary["modalities"] = toJson( result.vocabulary.modalities );
        vocabulary["data_types"] = toJson( result.vocabulary.dataTypes );
        Json::Value hints( Json::objectValue );
        hints["vocabulary"] = vocabulary;
        hints["suggestions"] = toJson( result.suggestions );
        data["hints"] = hints;
    }
    return io.finish( true, "algorithms", data, 0 );
}

int commandAlgorithms( QStringList args, const CliIO &io )
{
    extractGlobalFlags( args );
    QString sub = args.isEmpty() ? "list" : args.takeFirst();
    QString needle;
    if ( sub == "schema" )
    {
        if ( args.isEmpty() )
        {
            std::cerr << "algorithms schema requires an argument\n";
            return io.finish( false, "algorithms", {}, exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ), {},
                              "missing schema argument" );
        }
        needle = args.takeFirst();
    }

    const auto &registry = processing::AtomicAlgorithmRegistry::instance();
    const auto descriptors = registry.listDescriptors();

    if ( sub == "search" )
        return commandAlgorithmsSearch( args, descriptors, io );

    if ( sub == "schema" )
    {
        Json::Value schemaJson( Json::nullValue );
        std::string description;
        for ( const auto &descriptor : descriptors )
        {
            if ( descriptor.id == needle.toStdString() )
            {
                schemaJson = descriptor.toInputSchema();
                description = descriptor.description;
                break;
            }
        }
        if ( schemaJson.isNull() )
        {
            const CliErrorDetails details {
                .exitCode = exprs_ns::exitCodeValue( exprs_ns::ExitCode::MissingDependency ) };
            return io.finish( false, "algorithms", {},
                              exprs_ns::exitCodeValue( exprs_ns::ExitCode::MissingDependency ),
                              {}, "unknown algorithm: " + needle.toStdString(), &details );
        }
        Json::Value data( Json::objectValue );
        data["id"] = needle.toStdString();
        data["description"] = description;
        data["input_schema"] = schemaJson;
        return io.finish( true, "algorithms", data, 0 );
    }

    // Track 14 (WP-E): `algorithms list` accepts no flags; an unknown flag
    // used to be silently ignored while the list printed anyway.
    for ( const QString &leftover : args )
    {
        if ( leftover.startsWith( QStringLiteral( "--" ) ) )
        {
            const CliErrorDetails details {
                .exitCode = exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ),
                .expected = "list takes no flags (see: algorithms search)",
                .actual = leftover.toStdString() };
            return io.finish( false, "algorithms", {},
                              exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ), {},
                              "unknown flag: " + leftover.toStdString(), &details );
        }
    }

    // Track 14 (WP-E): an unknown subcommand used to fall through to `list`
    // and exit 0 — a silently-misleading verb. Reject it at parse time.
    if ( sub != "list" )
    {
        const sicnu::cli::CliErrorDetails details {
            .exitCode = exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ),
            .expected = "list|search|schema",
            .actual = sub.toStdString(),
            .hint = "usage: algorithms list | algorithms search [text] [filters] | "
                    "algorithms schema <id>" };
        return io.finish( false, "algorithms", {},
                          exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ), {},
                          "unknown algorithms subcommand: " + sub.toStdString(), &details );
    }

    // list
    Json::Value data( Json::arrayValue );
    for ( const auto &descriptor : descriptors )
    {
        Json::Value entry( Json::objectValue );
        entry["id"] = descriptor.id;
        entry["display_name"] = descriptor.displayName;
        entry["group"] = descriptor.group;
        entry["description"] = descriptor.description;
        entry["source"] = sicnu::plugins::PluginRuntimeHost::instance().isPluginOperator( descriptor.id )
                              ? "plugin"
                              : "builtin";
        data.append( entry );
    }
    return io.finish( true, "algorithms", data, 0 );
}

// ---------------------------------------------------------------------------
// run — execute one operator
// ---------------------------------------------------------------------------
int commandRun( QStringList args, const CliIO &io )
{
    extractGlobalFlags( args );
    if ( args.isEmpty() )
    {
        return usageError( io, "run", "usage: run <operator-id> [--param k=v ...] [--params-file f]" );
    }
    const std::string operatorId = args.takeFirst().toStdString();

    Json::Value params( Json::objectValue );
    while ( args.contains( "--param" ) )
    {
        bool present = false;
        const QString pair = takeValue( args, "--param", present );
        if ( !present )
            break;
        const int equals = pair.indexOf( '=' );
        if ( equals <= 0 )
        {
            return io.finish( false, "run", {}, exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ),
                              {}, "--param expects key=value, got: " + pair.toStdString() );
        }
        params[pair.left( equals ).toStdString()] = parseScalar( pair.mid( equals + 1 ).toStdString() );
    }
    if ( args.contains( "--params-file" ) )
    {
        bool present = false;
        const QString path = takeValue( args, "--params-file", present );
        if ( present )
        {
            std::string error;
            const Json::Value fileParams = parseJsonFile( path.toStdString(), error );
            if ( !error.empty() )
            {
                return io.finish( false, "run", {}, exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ),
                                  {}, error );
            }
            for ( const std::string &key : fileParams.getMemberNames() )
                params[key] = fileParams[key];
        }
    }

    // Track 14 (WP-E): unknown flags are rejected at parse time instead of
    // being silently ignored while the operator runs anyway.
    for ( const QString &leftover : args )
    {
        if ( leftover.startsWith( QStringLiteral( "--" ) ) )
        {
            const CliErrorDetails details {
                .exitCode = exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ),
                .expected = "--param k=v | --params-file <file>",
                .actual = leftover.toStdString() };
            return io.finish( false, "run", {},
                              exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ), {},
                              "unknown flag: " + leftover.toStdString(), &details );
        }
    }

    const auto adapter = processing::AtomicAlgorithmRegistry::instance().findAdapter( operatorId );
    if ( !adapter )
    {
        return io.finish( false, "run", {}, exprs_ns::exitCodeValue( exprs_ns::ExitCode::MissingDependency ),
                          {}, "unknown algorithm: " + operatorId );
    }

    Json::Value result;
    try
    {
        result = adapter->execute(
            params,
            [&io]( int percent, const std::string &message ) {
                io.reportProgress( 1, 1, percent / 100.0, message );
            },
            []() { return sicnu::cli::cliIsInterrupted(); } );
    }
    catch ( const sicnu::operators::RSOperatorError &error )
    {
        const bool cancelled = error.code() == sicnu::operators::ErrorCode::Cancelled;
        Json::Value details( Json::objectValue );
        details["code"] = sicnu::operators::errorCodeToString( error.code() );
        details["message"] = error.message();
        return io.finish( false, "run", details,
                          exprs_ns::exitCodeValue( cancelled ? exprs_ns::ExitCode::Cancelled
                                                             : exprs_ns::ExitCode::ExecutionFailure ),
                          error.toJson(), error.message() );
    }
    catch ( const std::exception &exception )
    {
        return io.finish( false, "run", {}, exprs_ns::exitCodeValue( exprs_ns::ExitCode::ExecutionFailure ),
                          {}, std::string( "operator threw: " ) + exception.what() );
    }

    // Envelope discipline: a non-object operator result reports nothing at
    // all, a non-boolean "success" is malformed, and a bare success:false
    // (no "error" member) is STILL a failure — requiring the member folded
    // it into ok/exit 0 (#1460).
    if ( !result.isObject()
         || ( result.isMember( "success" ) && !result["success"].isBool() )
         || result.get( "success", true ).asBool() == false )
    {
        const Json::Value pluginDiagnostics =
            exprs_ns::PluginRegistry::instance().diagnostics().toJson();
        const std::string failureMessage = !result.isObject()
            ? "operator returned a non-object result envelope"
            : ( result.isMember( "success" ) && !result["success"].isBool() )
                ? "operator envelope 'success' is not a boolean"
                : jsonStringOr( result, "error", "execution failed" );
        return io.finish( false, "run", result, exprs_ns::exitCodeValue( exprs_ns::ExitCode::ExecutionFailure ),
                          pluginDiagnostics,
                          failureMessage );
    }
    if ( sicnu::cli::cliIsInterrupted() )
    {
        return io.finish( false, "run", {}, exprs_ns::exitCodeValue( exprs_ns::ExitCode::Cancelled ),
                          {}, "cancelled by signal" );
    }
    return io.finish( true, "run", result, 0 );
}

// ---------------------------------------------------------------------------
// pipeline
// ---------------------------------------------------------------------------
int commandPipeline( QStringList args, const CliIO &io )
{
    extractGlobalFlags( args );
    QString sub = args.isEmpty() ? "run" : args.takeFirst();
    // Track 14 (WP-E): an unknown subcommand used to be treated as `run` —
    // reject it instead of executing the pipeline under a renamed verb.
    if ( sub != "run" && sub != "validate" && sub != "resume" )
    {
        const CliErrorDetails details {
            .exitCode = exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ),
            .expected = "run|validate|resume",
            .actual = sub.toStdString() };
        return io.finish( false, "pipeline", {},
                          exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ), {},
                          "unknown pipeline subcommand: " + sub.toStdString(), &details );
    }
    if ( args.isEmpty() )
    {
        return usageError( io, "pipeline", "usage: pipeline run <file.json>" );
    }
    const QString path = args.takeFirst();
    // #1597: pipeline takes the document path and nothing else — anything
    // `--`-shaped left over is a typo'd flag, never a silent modifier.
    if ( const int refused = rejectUnknownCliFlag( args, io, "pipeline",
                                                   "run|validate|resume <file.json|run_id>" ) )
        return refused;

    auto progressCb = [&io]( int stepIndex, int totalSteps, double stepProgress,
                             const std::string &message ) {
        io.reportProgress( stepIndex, totalSteps, stepProgress, message );
    };
    auto logCb = [&io]( const std::string &level, const std::string &message ) {
        io.reportLog( level, message );
    };

    RsPipelineRunner runner( progressCb, logCb );
    RsPipelineRunner::PipelineResult result;
    if ( sub == "validate" )
    {
        std::string error;
        const Json::Value document = parseJsonFile( path.toStdString(), error );
        if ( !error.empty() )
        {
            return io.finish( false, "pipeline", {}, exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ),
                              {}, error );
        }
        if ( !RsPipelineRunner::validatePipelineJson( document, &error ) )
        {
            return io.finish( false, "pipeline", {}, exprs_ns::exitCodeValue( exprs_ns::ExitCode::ValidationFailure ),
                              {}, error );
        }
        Json::Value data( Json::objectValue );
        data["valid"] = true;
        return io.finish( true, "pipeline", data, 0 );
    }
    // Track 14 (WP-A): a missing/unreadable file is InvalidInput(6) per the
    // published contract ("malformed arguments/unreadable files"); reserve
    // ExecutionFailure(3) for documents that exist but fail at run time.
    if ( sub == "run" && !QFileInfo::exists( path ) )
    {
        const sicnu::cli::CliErrorDetails details {
            .exitCode = exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ),
            .expected = "a readable pipeline document",
            .actual = path.toStdString(),
            .hint = "usage: pipeline run <file.json>" };
        return io.finish( false, "pipeline", {}, exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ),
                          {}, "pipeline document not found: " + path.toStdString(), &details );
    }
    if ( sub == "resume" )
    {
        result = runner.resumeRun( path.toStdString() );
    }
    else
    {
        result = runner.runFromFile( path.toStdString() );
    }

    if ( !result.success )
    {
        const auto code = result.invalidInput ? exprs_ns::ExitCode::InvalidInput
                                              : exprs_ns::ExitCode::ExecutionFailure;
        return io.finish( false, "pipeline", {}, exprs_ns::exitCodeValue( code ),
                          {}, result.errorMessage );
    }
    Json::Value steps( Json::arrayValue );
    for ( const auto &step : result.steps )
    {
        Json::Value entry( Json::objectValue );
        entry["operator"] = step.operatorName;
        entry["success"] = step.success;
        entry["result"] = step.result;
        steps.append( entry );
    }
    Json::Value data( Json::objectValue );
    data["steps"] = steps;
    return io.finish( true, "pipeline", data, 0 );
}

// ---------------------------------------------------------------------------
// workflow
// ---------------------------------------------------------------------------
int commandWorkflow( QStringList args, const CliIO &io )
{
    extractGlobalFlags( args );
    const QString sub = args.isEmpty() ? QString() : args.takeFirst();

    if ( sub == "list-runs" )
    {
        // #1597: list-runs takes no flags at all; a `--`-shaped leftover is
        // a typo'd filter the old parser silently dropped.
        if ( const int refused = rejectUnknownCliFlag( args, io, "workflow", "list-runs" ) )
            return refused;
        const QString dir = sicnu::workflow::WorkflowRunCoordinator::instance().checkpointDirectory();
        Json::Value runs( Json::arrayValue );
        const QStringList checkpoints = sicnu::workflow::WorkflowCheckpointManager().listCheckpoints( dir );
        for ( const QString &file : checkpoints )
        {
            QString loadError;
            auto run = sicnu::workflow::WorkflowCheckpointManager().loadCheckpoint( file, &loadError );
            if ( !run )
            {
                // A corrupt/unreadable checkpoint must not vanish from the
                // listing: operators otherwise cannot tell "no runs" from
                // "runs whose state can no longer be read". Surface the row
                // with the typed load error.
                Json::Value broken( Json::objectValue );
                broken["run_id"] = QFileInfo( file ).completeBaseName().toStdString();
                broken["state"] = "unreadable";
                broken["unreadable"] = true;
                broken["error"] = loadError.toStdString();
                runs.append( broken );
                io.reportLog( "warning", "workflow list-runs: unreadable checkpoint "
                                             + QFileInfo( file ).fileName().toStdString()
                                             + ": " + loadError.toStdString() );
                continue;
            }
            Json::Value entry( Json::objectValue );
            entry["run_id"] = run->runId();
            entry["state"] = sicnu::workflow::workflowRunStateToString( run->state() );
            entry["workflow"] = run->workflowId();
            entry["steps"] = static_cast<Json::Int>( run->stepPlans().size() );
            runs.append( entry );
        }
        return io.finish( true, "workflow", runs, 0 );
    }

    if ( sub == "resume" )
    {
        if ( args.isEmpty() )
        {
            return usageError( io, "workflow", "usage: workflow resume <run_id>" );
        }
        const QString runId = args.takeFirst();
        // #1597: resume takes the run id and nothing else.
        if ( const int refused = rejectUnknownCliFlag( args, io, "workflow", "resume <run_id>" ) )
            return refused;
        auto progressCb = [&io]( int stepIndex, int totalSteps, double stepProgress,
                                 const std::string &message ) {
            io.reportProgress( stepIndex, totalSteps, stepProgress, message );
        };
        auto logCb = [&io]( const std::string &level, const std::string &message ) {
            io.reportLog( level, message );
        };
        RsPipelineRunner runner( progressCb, logCb );
        const auto result = runner.resumeRun( runId.toStdString() );
        if ( !result.success )
        {
            return io.finish( false, "workflow", {}, exprs_ns::exitCodeValue( exprs_ns::ExitCode::ExecutionFailure ),
                              {}, result.errorMessage );
        }
        Json::Value data( Json::objectValue );
        data["steps"] = static_cast<Json::Int>( result.steps.size() );
        return io.finish( true, "workflow", data, 0 );
    }

    if ( sub == "validate" || sub == "run" )
    {
        if ( args.isEmpty() )
        {
            return io.finish( false, "workflow", {}, exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ),
                              {}, "usage: workflow " + sub.toStdString() + " <file.json>" );
        }
        const QString path = args.takeFirst();
        // #1597: validate/run take the document path and nothing else —
        // refuse a typo'd flag BEFORE the document is even read, so the
        // refusal never depends on the document's own validity.
        if ( const int refused = rejectUnknownCliFlag( args, io, "workflow",
                                                       "validate|run <file.json>" ) )
            return refused;
        std::string error;
        const Json::Value document = parseJsonFile( path.toStdString(), error );
        if ( !error.empty() )
        {
            return io.finish( false, "workflow", {}, exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ),
                              {}, error );
        }

        // Public schema validation (versioned contract).
        exprs_ns::PluginDiagnosticLog diagnostics;
        if ( !exprs_ns::validateWorkflowDocument( document, diagnostics ) )
        {
            return io.finish( false, "workflow", diagnostics.toJson(),
                              exprs_ns::exitCodeValue( exprs_ns::ExitCode::ValidationFailure ),
                              diagnostics.toJson(), "workflow document failed schema validation" );
        }

        // Engine-level semantic validation (topology, ports, aliases).
        sicnu::workflow::WorkflowDefinition definition;
        if ( !sicnu::workflow::workflowDefinitionFromJson( document, definition, error ) )
        {
            return io.finish( false, "workflow", {}, exprs_ns::exitCodeValue( exprs_ns::ExitCode::ValidationFailure ),
                              {}, "engine validation failed: " + error );
        }
        std::vector<std::string> ordered;
        if ( !sicnu::workflow::topologicalSortSteps( definition, ordered, error ) )
        {
            return io.finish( false, "workflow", {}, exprs_ns::exitCodeValue( exprs_ns::ExitCode::ValidationFailure ),
                              {}, error );
        }
        if ( sub == "validate" )
        {
            Json::Value data( Json::objectValue );
            data["valid"] = true;
            data["schema_version"] = exprs_ns::kWorkflowSchemaVersion;
            data["steps"] = static_cast<Json::Int>( definition.steps.size() );
            return io.finish( true, "workflow", data, 0 );
        }

        // run: convert the public document to pipeline JSON and execute it
        // through the TaskCenter DAG (RsPipelineRunner). Headless runs
        // operator steps only: interactive/review/composite steps are
        // session constructs and are refused with a clear diagnostic rather
        // than silently demoted; gates are GUI-session admission hints and
        // are reported as ignored.
        Json::Value pipeline( Json::objectValue );
        pipeline["name"] = document.get( "title", document.get( "id", "workflow" ).asString() ).asString();
        Json::Value steps( Json::arrayValue );
        Json::Value ignored( Json::arrayValue );
        for ( const Json::Value &step : document["steps"] )
        {
            std::string kind = "operator";
            if ( step.isMember( "kind" ) && step["kind"].isString() )
                kind = step["kind"].asString();
            if ( kind != "operator" )
            {
                Json::Value entry( Json::objectValue );
                entry["step"] = step.get( "id", "" ).asString();
                entry["kind"] = kind;
                ignored.append( entry );
                continue;
            }
            if ( step.isMember( "gates" ) && step["gates"].isArray()
                 && !step["gates"].empty() )
            {
                Json::Value entry( Json::objectValue );
                entry["step"] = step.get( "id", "" ).asString();
                entry["field"] = "gates";
                ignored.append( entry );
            }
            Json::Value pipelineStep( Json::objectValue );
            pipelineStep["id"] = step.get( "id", "" ).asString();
            pipelineStep["operator"] = step.isMember( "operator" )
                                           ? step["operator"]
                                           : step.get( "operatorId", step.get( "name", "" ) );
            Json::Value params = step.get( "params", Json::Value( Json::objectValue ) );
            for ( const Json::Value &input : step["inputs"] )
            {
                if ( !input.isObject() )
                    continue;
                // A connection without a target port still orders its two steps.
                if ( input["fromStepId"].isString() )
                    pipelineStep["parents"].append( input["fromStepId"] );
                // swarm-review WFC-8: validate reads the ENGINE input shape
                // ({fromStepId, fromPort, toPort} — workflow_definition.cpp's
                // StepConnection) while run used to read only the UI/port
                // shape ({port, source}); an engine-shaped document therefore
                // had its wiring silently ignored here and ran on defaults.
                // Accept both: the engine shape maps to the placeholder the
                // runner resolves against the producer step.
                if ( input.isMember( "port" ) && input.isMember( "source" ) )
                {
                    params[input["port"].asString()] = input["source"];
                    continue;
                }
                if ( input["fromStepId"].isString() && input["toPort"].isString()
                     && !input["toPort"].asString().empty() )
                {
                    const std::string fromPort =
                        input.isMember( "fromPort" ) && input["fromPort"].isString()
                            ? input["fromPort"].asString()
                            : std::string( "output" );
                    params[input["toPort"].asString()] = Json::Value(
                        "${" + input["fromStepId"].asString() + "." + fromPort + "}" );
                }
            }
            pipelineStep["params"] = params;
            steps.append( pipelineStep );
        }
        if ( steps.empty() )
        {
            return io.finish( false, "workflow", {},
                              exprs_ns::exitCodeValue( exprs_ns::ExitCode::ValidationFailure ),
                              {}, "no operator steps to run headless "
                                  "(interactive/review/composite steps require the GUI session)" );
        }
        pipeline["steps"] = steps;

        auto progressCb = [&io]( int stepIndex, int totalSteps, double stepProgress,
                                 const std::string &message ) {
            io.reportProgress( stepIndex, totalSteps, stepProgress, message );
        };
        auto logCb = [&io]( const std::string &level, const std::string &message ) {
            io.reportLog( level, message );
        };
        RsPipelineRunner runner( progressCb, logCb );
        const auto result = runner.runFromJson( pipeline, RsPipelineRunner::StepOrdering::ExplicitDependencies );
        if ( !result.success )
        {
            return io.finish( false, "workflow", {}, exprs_ns::exitCodeValue( exprs_ns::ExitCode::ExecutionFailure ),
                              {}, result.errorMessage );
        }
        Json::Value data( Json::objectValue );
        data["workflow"] = document.get( "id", "" ).asString();
        data["steps"] = static_cast<Json::Int>( result.steps.size() );
        if ( !ignored.empty() )
            data["ignored_steps"] = ignored;
        return io.finish( true, "workflow", data, 0 );
    }

    return usageError( io, "workflow", "usage: workflow validate|run|list-runs|resume ..." );
}

// ---------------------------------------------------------------------------
// plugin
// ---------------------------------------------------------------------------
int commandPlugin( QStringList args, const CliIO &io )
{
    extractGlobalFlags( args );
    const QString sub = args.isEmpty() ? "list" : args.takeFirst();
    exprs_ns::PluginRegistry &registry = exprs_ns::PluginRegistry::instance();

    if ( sub == "list" )
    {
        Json::Value plugins( Json::arrayValue );
        // pluginIds + copyRecord: never hold a live records() reference across
        // a concurrent refresh() (#943 / leftover of #932).
        for ( const std::string &pluginId : registry.pluginIds() )
        {
            exprs_ns::PluginRecord record;
            if ( !registry.copyRecord( pluginId, record ) )
                continue;
            Json::Value entry( Json::objectValue );
            entry["id"] = record.manifest.id;
            entry["name"] = record.manifest.name;
            entry["version"] = record.manifest.version;
            entry["state"] = exprs_ns::pluginStateName( record.state );
            entry["origin"] = exprs_ns::pluginOriginName( record.origin );
            Json::Value caps( Json::arrayValue );
            for ( const std::string &capability : record.manifest.capabilities )
                caps.append( capability );
            entry["capabilities"] = caps;
            plugins.append( entry );
        }
        return io.finish( true, "plugin", plugins, 0 );
    }

    if ( sub == "validate" || sub == "doctor" )
    {
        if ( args.isEmpty() )
        {
            return usageError( io, "plugin", "usage: plugin validate|doctor <plugin-dir>" );
        }
        const std::string directory = args.takeFirst().toStdString();
        exprs_ns::PluginDiagnosticLog diagnostics;
        exprs_ns::PluginRecord record = exprs_ns::PluginDiscovery::inspectDirectory( directory, diagnostics );
        Json::Value data( Json::objectValue );
        data["directory"] = directory;
        data["state"] = exprs_ns::pluginStateName( record.state );
        data["valid"] = record.state == exprs_ns::PluginState::Validated;
        if ( sub == "doctor" && record.state == exprs_ns::PluginState::Validated
             && record.manifest.entrypointKind == exprs_ns::PluginEntrypointKind::Native
             && !record.manifest.entrypoint.empty() )
        {
            std::string probeError;
            const bool entrypointOk = exprs_ns::PluginLoader::probeEntrypoint(
                directory + "/" + record.manifest.entrypoint, probeError );
            data["entrypoint_symbol"] = entrypointOk;
            if ( !entrypointOk )
                data["entrypoint_error"] = probeError;
            data["api_version"] = record.manifest.apiVersion;
            data["abi_version"] = record.manifest.abiVersion;
            data["host_api_version"] = std::string( EXP_RS_PLUGIN_API_VERSION );
            data["host_abi_version"] = exprs_ns::pluginAbiVersion();
        }
        data["diagnostics"] = diagnostics.toJson();
        // Plugin-platform 9.0: doctor quotes the enforcement matrix and, for
        // a LIVE host-process session, the health snapshot (worker pid,
        // in-flight, typed last failure, ...). The full support bundle —
        // including the retired-groups trail and redacted diagnostics — is
        // `plugin debug-bundle <plugin-id>`.
        data["capabilityEnforcement"] = exprs_ns::pluginCapabilityEnforcementMatrixJson();
        {
            const Json::Value snapshot =
                sicnu::plugins::PluginRuntimeHost::instance().hostProcessSnapshot();
            if ( snapshot.isObject() && snapshot["plugins"].isMember( record.manifest.id ) )
                data["health"] = snapshot["plugins"][ record.manifest.id ];
        }
        const bool ok = record.state == exprs_ns::PluginState::Validated
                        && !diagnostics.hasErrors();
        return io.finish( ok, "plugin", data,
                          ok ? 0 : exprs_ns::exitCodeValue( exprs_ns::ExitCode::ValidationFailure ),
                          diagnostics.toJson(), ok ? "" : "plugin validation failed" );
    }

    if ( sub == "enable" || sub == "disable" )
    {
        if ( args.isEmpty() )
        {
            return io.finish( false, "plugin", {}, exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ),
                              {}, "usage: plugin " + sub.toStdString() + " <plugin-id>" );
        }
        const std::string pluginId = args.takeFirst().toStdString();
        {
            exprs_ns::PluginRecord unused;
            if ( !registry.copyRecord( pluginId, unused ) )
            {
                return io.finish( false, "plugin", {}, exprs_ns::exitCodeValue( exprs_ns::ExitCode::MissingDependency ),
                                  {}, "unknown plugin: " + pluginId );
            }
        }
        // Same round-trip contract as the GUI Plugin Manager (ADR 0130):
        // disable unloads (refused with E4005 while executing, persisted
        // flag untouched), enable re-loads and re-attaches — no restart.
        bool ok = false;
        std::string error;
        if ( sub == "disable" )
        {
            const bool unloaded = registry.unload( pluginId );
            const bool stillLoaded = registry.isLoaded( pluginId );
            if ( !unloaded && stillLoaded )
            {
                for ( const auto &item : registry.diagnostics().forPlugin( pluginId ) )
                {
                    if ( item.code == exprs_ns::PluginDiagnosticCode::PluginInUse )
                        error = item.message;
                }
                if ( error.empty() )
                    error = "plugin is in use; disable refused";
            }
            else
            {
                ok = registry.setEnabled( pluginId, false );
            }
        }
        else
        {
            ok = registry.setEnabled( pluginId, true ) && registry.load( pluginId );
            if ( !ok )
                error = "enabled, but the plugin failed to load (see plugin doctor)";
        }
        Json::Value data( Json::objectValue );
        data["id"] = pluginId;
        data["enabled"] = sub == "enable";
        data["loaded"] = registry.isLoaded( pluginId );
        // Typed-exit-code parity with install/uninstall: a refused disable
        // (drain gate) or a failed reload is an execution failure, not the
        // bare GenericError(1) this path used to collapse them into.
        return io.finish( ok, "plugin", data,
                          ok ? 0
                             : exprs_ns::exitCodeValue( exprs_ns::ExitCode::ExecutionFailure ),
                          registry.diagnostics().toJson(), error );
    }

    if ( sub == "install" )
    {
        if ( args.isEmpty() )
        {
            return usageError( io, "plugin", "usage: plugin install <package-dir>" );
        }
        // Track 13.0: install over an EXISTING plugin is a lifecycle-aware
        // atomic upgrade (drain -> swap -> load -> rollback on failure),
        // not the raw two-step package install. First-time installs still
        // run the same staged atomic copy inside.
        const exprs_ns::PluginRegistry::PluginUpgradeResult outcome =
            registry.installOrUpgrade( args.takeFirst().toStdString(), {} );
        const Json::Value diagnostics = registry.diagnostics().toJson();
        const bool ok = outcome.status == exprs_ns::PluginRegistry::PluginUpgradeStatus::Installed
                        || outcome.status
                               == exprs_ns::PluginRegistry::PluginUpgradeStatus::Upgraded;
        Json::Value data( Json::objectValue );
        data["installed_to"] = outcome.installedDir;
        data["id"] = outcome.pluginId;
        data["status"] =
            outcome.status == exprs_ns::PluginRegistry::PluginUpgradeStatus::Installed ? "installed"
            : outcome.status == exprs_ns::PluginRegistry::PluginUpgradeStatus::Upgraded ? "upgraded"
            : outcome.status == exprs_ns::PluginRegistry::PluginUpgradeStatus::RolledBack
                ? "rolled-back"
            : outcome.status == exprs_ns::PluginRegistry::PluginUpgradeStatus::Failed ? "failed"
                                                                                      : "refused";
        return io.finish( ok, "plugin", data,
                          ok ? 0
                             : exprs_ns::exitCodeValue( exprs_ns::ExitCode::ValidationFailure ),
                          diagnostics, ok ? "" : "install/upgrade failed" );
    }

    if ( sub == "uninstall" )
    {
        if ( args.isEmpty() )
        {
            return usageError( io, "plugin", "usage: plugin uninstall <plugin-id>" );
        }
        // Track 13.0: drain-gated uninstall — a loaded plugin unloads
        // first (E4005 while executing), and its last-good snapshot is
        // removed with the package.
        // Track 14 (WP-A/WP-B): an unknown id is MissingDependency(5) — the
        // same class `plugin inspect` reports — while a real uninstall
        // failure (drain gate etc.) is ExecutionFailure(3) with the host
        // diagnostics. The id used to collapse both into a bare
        // GenericError(1).
        const std::string uninstallId = args.takeFirst().toStdString();
        exprs_ns::PluginRecord uninstallRecord;
        if ( !registry.copyRecord( uninstallId, uninstallRecord ) )
        {
            const sicnu::cli::CliErrorDetails details {
                .exitCode = exprs_ns::exitCodeValue( exprs_ns::ExitCode::MissingDependency ),
                .expected = "an installed plugin id",
                .actual = uninstallId,
                .hint = "usage: sicnu_geo_rs_cli plugin list" };
            return io.finish( false, "plugin", {},
                              exprs_ns::exitCodeValue( exprs_ns::ExitCode::MissingDependency ),
                              {}, "unknown plugin: " + uninstallId, &details );
        }
        if ( !registry.uninstallPlugin( uninstallId ) )
        {
            const Json::Value diagnostics = registry.diagnostics().toJson();
            const sicnu::cli::CliErrorDetails details {
                .exitCode = exprs_ns::exitCodeValue( exprs_ns::ExitCode::ExecutionFailure ),
                .hint = "plugin doctor <plugin-dir> explains load/drain failures" };
            return io.finish( false, "plugin", {},
                              exprs_ns::exitCodeValue( exprs_ns::ExitCode::ExecutionFailure ),
                              diagnostics, "uninstall failed", &details );
        }
        return io.finish( true, "plugin", {}, 0, registry.diagnostics().toJson() );
    }

    if ( sub == "inspect" )
    {
        if ( args.isEmpty() )
        {
            return usageError( io, "plugin", "usage: plugin inspect <plugin-id>" );
        }
        const std::string pluginId = args.takeFirst().toStdString();
        exprs_ns::PluginRecord record;
        if ( !registry.copyRecord( pluginId, record ) )
        {
            return io.finish( false, "plugin", {}, exprs_ns::exitCodeValue( exprs_ns::ExitCode::MissingDependency ),
                              {}, "unknown plugin: " + pluginId );
        }
        Json::Value data = record.toJson();
        // Plugin-platform 9.0: the machine-readable capability enforcement
        // matrix rides along so one command answers "what does this plugin
        // declare and what actually enforces it".
        data["capabilityEnforcement"] = exprs_ns::pluginCapabilityEnforcementMatrixJson();
        return io.finish( true, "plugin", data, 0 );
    }

    if ( sub == "debug-bundle" )
    {
        // Plugin-platform 9.0: one JSON bundle answering "what is this
        // plugin doing and why is it failing" — manifest, capability
        // enforcement matrix, quotas, host-process health, typed last
        // failure, retirement trail and diagnostics. EVERYTHING passes
        // through secret redaction before it leaves the process.
        if ( args.isEmpty() )
        {
            return usageError( io, "plugin", "usage: plugin debug-bundle <plugin-id>" );
        }
        const std::string pluginId = args.takeFirst().toStdString();
        exprs_ns::PluginRecord record;
        if ( !registry.copyRecord( pluginId, record ) )
        {
            return io.finish( false, "plugin", {},
                              exprs_ns::exitCodeValue( exprs_ns::ExitCode::MissingDependency ),
                              {}, "unknown plugin: " + pluginId );
        }
        Json::Value bundle( Json::objectValue );
        bundle["pluginId"] = pluginId;
        bundle["state"] = exprs_ns::pluginStateName( record.state );
        bundle["manifest"] = exprs_ns::redactSecrets( record.manifest.toJson() );
        Json::Value capabilities( Json::objectValue );
        capabilities["access"] = exprs_ns::redactSecrets( record.manifest.access );
        capabilities["enforcementMatrix"] = exprs_ns::pluginCapabilityEnforcementMatrixJson();
        bundle["capabilities"] = capabilities;

        const Json::Value snapshot =
            sicnu::plugins::PluginRuntimeHost::instance().hostProcessSnapshot();
        if ( snapshot.isObject() )
        {
            Json::Value health( Json::objectValue );
            health["protocolVersion"] = snapshot["protocolVersion"];
            health["restartPolicy"] = snapshot["restartPolicy"];
            health["session"] = exprs_ns::redactSecrets( snapshot["plugins"][ pluginId ] );
            health["retiredGroups"] = snapshot["retiredGroups"][ pluginId ];
            bundle["health"] = health;
        }
        Json::Value diagnostics( Json::arrayValue );
        for ( const auto &item : registry.diagnostics().forPlugin( pluginId ) )
            diagnostics.append( exprs_ns::redactSecrets( item.toJson() ) );
        bundle["diagnostics"] = diagnostics;
        return io.finish( true, "plugin", exprs_ns::redactSecrets( bundle ), 0 );
    }

    if ( sub == "index" )
    {
        // Plugin-platform 9.0: LOCAL/OFFLINE index over the given (or
        // default) plugin directories. Manifest-only scan — no dlopen, no
        // network, no service. `--pins id=version` annotates pin status.
        std::vector<std::string> directories;
        std::map<std::string, std::string> pins;
        for ( const QString &argument : args )
        {
            const std::string value = argument.toStdString();
            if ( value == "--json" )
                continue;
            if ( value.rfind( "--pins=", 0 ) == 0 )
            {
                // id=version[,id=version...]
                std::istringstream pairs( value.substr( 7 ) );
                std::string pair;
                while ( std::getline( pairs, pair, ',' ) )
                {
                    const size_t eq = pair.find( '=' );
                    if ( eq != std::string::npos && eq > 0 )
                        pins[ pair.substr( 0, eq ) ] = pair.substr( eq + 1 );
                }
                continue;
            }
            directories.push_back( value );
        }
        if ( directories.empty() )
            directories = exprs_ns::PluginDiscovery::defaultRoots();
        Json::Value index = exprs_ns::PluginIndex::build( directories );
        if ( !pins.empty() )
            index = exprs_ns::PluginIndex::applyPins( index, pins );
        return io.finish( true, "plugin", index, 0 );
    }

    if ( sub == "test" )
    {
        // Conformance kit (epic 4.0): exercises a third-party plugin the way
        // the host would — manifest schema, containment, compatibility, load,
        // contribution registration, unload revocation, and the enable
        // round-trip. Structured PT_* checks; exit code reflects the verdict.
        if ( args.isEmpty() )
        {
            return usageError( io, "plugin", "usage: plugin test <plugin-dir>" );
        }
        const std::string directory = args.takeFirst().toStdString();

        Json::Value checks( Json::arrayValue );
        // Plugin-platform 9.0: every check carries a machine-readable
        // "status" (pass/fail/skipped) NEXT TO the legacy boolean so
        // automation can separate not-applicable from green.
        auto addCheck = [&checks]( const char *code, bool ok, const std::string &detail ) {
            Json::Value check( Json::objectValue );
            check["code"] = code;
            check["ok"] = ok;
            check["status"] = ok ? "pass" : "fail";
            check["detail"] = detail;
            checks.append( check );
            return ok;
        };
        auto addSkipped = [&checks]( const char *code, const std::string &detail ) {
            Json::Value check( Json::objectValue );
            check["code"] = code;
            check["ok"] = true;
            check["status"] = "skipped";
            check["detail"] = detail;
            checks.append( check );
            return true;
        };

        exprs_ns::PluginDiagnosticLog diagnostics;
        exprs_ns::PluginRecord record = exprs_ns::PluginDiscovery::inspectDirectory( directory, diagnostics );
        const std::string pluginId = record.manifest.id;

        // PT_MANIFEST: parse + structural validity.
        if ( !addCheck( "PT_MANIFEST", record.state != exprs_ns::PluginState::Broken,
                        record.state == exprs_ns::PluginState::Broken
                            ? "manifest unreadable or structurally invalid"
                            : "manifest parsed" ) )
        {
            Json::Value data( Json::objectValue );
            data["directory"] = directory;
            data["checks"] = checks;
            data["diagnostics"] = diagnostics.toJson();
            return io.finish( false, "plugin", data,
                              exprs_ns::exitCodeValue( exprs_ns::ExitCode::ValidationFailure ),
                              diagnostics.toJson(), "PT_MANIFEST failed" );
        }

        // PT_COMPAT + PT_CONTAINMENT: classify validator errors by group.
        exprs_ns::PluginDiagnosticLog validationLog;
        exprs_ns::PluginValidationRequest request;
        request.pluginDir = directory;
        const bool valid =
            exprs_ns::PluginManifestValidator::validate( record.manifest, request, validationLog );
        bool compatErrors = false;
        bool containmentErrors = false;
        for ( const auto &item : validationLog.items() )
        {
            if ( item.severity != exprs_ns::PluginDiagnosticSeverity::Error )
                continue;
            if ( item.code >= exprs_ns::PluginDiagnosticCode::ApiVersionMismatch
                 && item.code <= exprs_ns::PluginDiagnosticCode::PlatformUnsupported )
                compatErrors = true;
            if ( item.code == exprs_ns::PluginDiagnosticCode::EntrypointOutsideRoot
                 || item.code == exprs_ns::PluginDiagnosticCode::EntrypointNotLibrary )
                containmentErrors = true;
        }
        addCheck( "PT_COMPAT", !compatErrors,
                  compatErrors ? "API/ABI/platform gate failed" : "compatible with this host" );
        addCheck( "PT_CONTAINMENT", !containmentErrors,
                  containmentErrors ? "entrypoint escapes the plugin directory"
                                    : "entrypoint contained" );

        // Host the plugin in a registry scope rooted at its parent directory
        // and drive load → revoke → reload the way the shell would.
        exprs_ns::PluginRegistryOptions options;
        options.roots = { std::filesystem::path( directory ).parent_path().generic_string() };
        options.policy.allowThirdPartyNative = true;
        // Deterministic temp scope: the plugin's ${temp} (and the worker-side
        // containment temp directory) is THIS run's directory, not the whole
        // system temp — so the PT_PERMISSIONS escape probe escapes it.
        options.tempDirectory =
            ( std::filesystem::temp_directory_path()
              / ( "pt9-conformance-"
                  + std::to_string( static_cast<long>( sicnu::portable::pid() ) ) ) )
                .generic_string();
        std::filesystem::create_directories( options.tempDirectory );
        sicnu::plugins::PluginRuntimeHost::instance().bootstrap( options );

        exprs_ns::PluginRegistry &registry = exprs_ns::PluginRegistry::instance();
        // Conformance must not mutate the user's persisted enable/disable
        // choices: snapshot, clear the target, restore afterwards (P2 review
        // finding).
        const std::vector<std::string> savedDisabled = registry.userDisabledIds();
        std::vector<std::string> runDisabled = savedDisabled;
        runDisabled.erase( std::remove( runDisabled.begin(), runDisabled.end(), pluginId ),
                           runDisabled.end() );
        registry.setUserDisabledIds( runDisabled );
        const bool loadOk = registry.load( pluginId );
        addCheck( "PT_LOAD", loadOk,
                  loadOk ? "plugin loaded and contributions registered"
                         : "plugin failed to load (see diagnostics)" );

        bool registrationsOk = true;
        std::string offendingOperator;
        for ( const exprs_ns::ManifestOperator &op : record.manifest.operators )
        {
            if ( !sicnu::processing::AtomicAlgorithmRegistry::instance().findAdapter( op.id ) )
            {
                registrationsOk = false;
                offendingOperator = op.id;
                break;
            }
        }
        addCheck( "PT_REGISTER", registrationsOk,
                  registrationsOk ? "all declared operators registered"
                                  : "operator not registered after load: " + offendingOperator );

        // Isolation runtime 5.0: host-process plugins are additionally
        // checked for worker launch and a real execution round-trip.
        if ( record.manifest.runtime == exprs_ns::PluginRuntimeKind::HostProcess )
        {
            const Json::Value snapshot =
                sicnu::plugins::PluginRuntimeHost::instance().hostProcessSnapshot();
            const Json::Value &entry = snapshot["plugins"][pluginId];
            addCheck( "PT_HOST_LAUNCH", entry.isObject() && entry["workerAlive"].asBool(),
                      entry.isObject() && entry["workerAlive"].asBool()
                          ? "worker process launched and handshake passed"
                          : "no live worker for the host-process plugin" );

            // Execute the first declared operator with empty params: any
            // structured answer is fine; the refusal family (E6005 worker
            // died / E6004 timeout / E6002 protocol) fails the check.
            if ( !record.manifest.operators.empty() )
            {
                const std::string operatorId = record.manifest.operators.front().id;
                const auto adapter =
                    sicnu::processing::AtomicAlgorithmRegistry::instance().findAdapter( operatorId );
                Json::Value executeResult;
                if ( !adapter )
                {
                    executeResult["error"] = "no adapter registered for " + operatorId;
                }
                else
                {
                    try
                    {
                        executeResult = adapter->execute( Json::Value( Json::objectValue ),
                                                          nullptr, nullptr );
                    }
                    catch ( const std::exception &exception )
                    {
                        executeResult["error"] = exception.what();
                    }
                }
                const std::string errorText =
                    executeResult.get( "error", "" ).isConvertibleTo( Json::stringValue )
                        ? jsonStringOr( executeResult, "error" )
                        : std::string();
                const bool refused = errorText.find( "E6005" ) != std::string::npos
                                     || errorText.find( "E6004" ) != std::string::npos
                                     || errorText.find( "E6002" ) != std::string::npos;
                addCheck( "PT_EXECUTE", !refused,
                          refused ? "operator execution failed inside the worker: " + errorText
                                  : "operator executed through the worker round-trip" );
            }
        }

        // ---- plugin-platform 8.0 conformance additions -------------------
        // Driven by the optional "conformance" manifest object; undeclared
        // targets report "skipped" — the kit never invents behavior a
        // plugin does not declare.
        const Json::Value &conformance = record.manifest.conformance;

        // Runs the adapter on an OWNED, DETACHED thread with a shared
        // result slot: a wedged target cannot hang the CLI (a std::async
        // future would BLOCK its destructor until the task returns — the
        // exact hang the budgets exist to prevent, P1 review finding).
        const auto executeBounded = []( const std::string &operatorId,
                                        const Json::Value &params,
                                        int timeoutMs, bool cancelAfterMs,
                                        Json::Value &result ) -> bool {
            const auto adapter =
                sicnu::processing::AtomicAlgorithmRegistry::instance().findAdapter( operatorId );
            if ( !adapter )
            {
                result["error"] = "no adapter registered for " + operatorId;
                return false;
            }
            struct BoundedRun
            {
                std::mutex mutex;
                bool finished = false;
                Json::Value result;
            };
            auto state = std::make_shared<BoundedRun>();
            std::thread runner( [adapter, params, cancelAfterMs, state] {
                // X-EN-05-F02 / X-UI-07-F04: adapter->execute is plugin DSO
                // code for in-process plugins and this thread is detached on
                // timeout — count it for its whole lifetime too.
                ScopedBoundedProbe probeInFlight;
                Json::Value local;
                const auto cancelDeadline = std::chrono::steady_clock::now()
                                            + std::chrono::milliseconds( cancelAfterMs ? 300 : 0 );
                try
                {
                    local = adapter->execute(
                        params, nullptr,
                        [cancelDeadline, cancelAfterMs]() {
                            return cancelAfterMs
                                   && std::chrono::steady_clock::now() >= cancelDeadline;
                        } );
                }
                catch ( const sicnu::operators::RSOperatorError &error )
                {
                    // Typed catch FIRST: the stable numeric code is what
                    // PT_CANCEL's verdict matches (never message text).
                    local = Json::Value( Json::objectValue );
                    local["error"] = error.message();
                    local["code"] = std::to_string( static_cast<int>( error.code() ) );
                }
                catch ( const std::exception &exception )
                {
                    local = Json::Value( Json::objectValue );
                    local["error"] = exception.what();
                }
                std::lock_guard<std::mutex> lock( state->mutex );
                state->result = std::move( local );
                state->finished = true;
            } );
            const auto deadline = std::chrono::steady_clock::now()
                                  + std::chrono::milliseconds( timeoutMs );
            for ( ;; )
            {
                {
                    std::lock_guard<std::mutex> lock( state->mutex );
                    if ( state->finished )
                    {
                        result = state->result;
                        runner.join();
                        return true;
                    }
                }
                if ( std::chrono::steady_clock::now() >= deadline )
                {
                    // Abandon the runner thread (detached at scope exit);
                    // the target's own deadline/kill ladder bounds it.
                    result = Json::Value( Json::objectValue );
                    result["error"] = "execution exceeded the conformance budget ("
                                          + std::to_string( timeoutMs ) + " ms)";
                    runner.detach();
                    return false;
                }
                std::this_thread::sleep_for( std::chrono::milliseconds( 20 ) );
            }
        };

        // Plugin-platform 9.0: factory-driven bounded run with an EXPLICIT
        // context. The adapter path creates its own default context (system
        // temp), which a plugin with narrow declared write roots would rightly
        // refuse — the probes must not mistake that policy refusal for the
        // behavior they are probing. workDir = THIS run's temp directory,
        // which the worker-side containment always allows (services temp).
        const auto runBounded =
            [&options]( const std::string &operatorId, const std::string &workDir,
                        int timeoutMs, bool cancelAfterMs, Json::Value &result ) -> bool {
            auto factory =
                sicnu::plugins::PluginRuntimeHost::instance().resolveOperatorFactory( operatorId );
            if ( !factory )
            {
                result["error"] = "no operator factory registered for " + operatorId;
                return false;
            }
            struct BoundedRun
            {
                std::mutex mutex;
                bool finished = false;
                Json::Value result;
            };
            auto state = std::make_shared<BoundedRun>();
            std::thread runner( [factory, workDir, cancelAfterMs, state] {
                // X-EN-05-F02 / X-UI-07-F04: counted for the whole runner
                // lifetime — the budget loop may detach this thread, so the
                // counter must ride the lambda's own scope, not the caller's.
                ScopedBoundedProbe probeInFlight;
                Json::Value local;
                const auto cancelDeadline = std::chrono::steady_clock::now()
                                            + std::chrono::milliseconds( cancelAfterMs ? 300 : 0 );
                try
                {
                    auto instance = factory();
                    sicnu::operators::RSOperatorContext context( workDir );
                    context.setCancelCallback( [cancelDeadline, cancelAfterMs]() {
                        return cancelAfterMs
                               && std::chrono::steady_clock::now() >= cancelDeadline;
                    } );
                    local = instance->run( Json::Value( Json::objectValue ), context );
                }
                catch ( const sicnu::operators::RSOperatorError &error )
                {
                    local = Json::Value( Json::objectValue );
                    local["error"] = error.message();
                    local["code"] = std::to_string( static_cast<int>( error.code() ) );
                }
                catch ( const std::exception &exception )
                {
                    local = Json::Value( Json::objectValue );
                    local["error"] = exception.what();
                }
                std::lock_guard<std::mutex> lock( state->mutex );
                state->result = std::move( local );
                state->finished = true;
            } );
            const auto deadline =
                std::chrono::steady_clock::now() + std::chrono::milliseconds( timeoutMs );
            for ( ;; )
            {
                {
                    std::lock_guard<std::mutex> lock( state->mutex );
                    if ( state->finished )
                    {
                        result = state->result;
                        runner.join();
                        return true;
                    }
                }
                if ( std::chrono::steady_clock::now() >= deadline )
                {
                    result = Json::Value( Json::objectValue );
                    result["error"] = "execution exceeded the conformance budget ("
                                          + std::to_string( timeoutMs ) + " ms)";
                    runner.detach();
                    return false;
                }
                std::this_thread::sleep_for( std::chrono::milliseconds( 20 ) );
            }
        };

        if ( conformance.isMember( "cancelTarget" ) && conformance["cancelTarget"].isString() )
        {
            const std::string target = jsonStringOr( conformance, "cancelTarget" );
            Json::Value result;
            const bool finished = runBounded( target, options.tempDirectory, 20000, true, result );
            const std::string errorText = jsonStringOr( result, "error" );
            // Typed matching ONLY: the adapter envelope's "cancelled" flag
            // (set from RSOperatorError::code == Cancelled), the exception
            // path's numeric code (4000), or the E6009 transport code.
            // Message substring matching passed any error merely MENTIONING
            // "cancel".
            const std::string resultCode = result.get( "code", "" ).asString();
            const bool typedCancel =
                jsonBoolOr( result, "cancelled" )
                || resultCode == "4000" || errorText.find( "E6009" ) != std::string::npos;
            const bool completedEarly = finished && errorText.empty();
            addCheck( "PT_CANCEL", finished && ( typedCancel || completedEarly ),
                      typedCancel ? "operator answered the cooperative cancel (typed E6009)"
                      : completedEarly
                          ? "cancel NOT exercised: operator completed inside the 300 ms "
                            "cancel window (declare a slower target for a hard verdict)"
                          : "cancelTarget did not honor cancellation: " + errorText );
        }
        else
        {
            addSkipped( "PT_CANCEL", "no conformance.cancelTarget declared" );
        }

        if ( conformance.isMember( "concurrencyTarget" )
             && conformance["concurrencyTarget"].isString() )
        {
            const std::string target = conformance["concurrencyTarget"].asString();
            constexpr int kParallel = 3;
            // #1185: the probe used to launch raw std::async futures — an
            // unretrieved future's destructor BLOCKS until the task returns,
            // so the diagnostic hung on exactly the wedged target it exists
            // to detect (the policy the bounded helpers implement 200 lines
            // up). Route the probe through executeBounded like PT_QUOTA.
            std::vector<Json::Value> results( static_cast<size_t>( kParallel ) );
            // One byte per probe: a std::vector<bool> packs the three flags
            // into a single machine word, so the concurrent `boundedOk[i] =`
            // below was a read-modify-write data race that could drop a
            // success and fail PT_CONCURRENCY spuriously.
            std::array<bool, kParallel> boundedOk {};
            std::vector<std::thread> probes;
            probes.reserve( static_cast<size_t>( kParallel ) );
            const auto start = std::chrono::steady_clock::now();
            {
                const auto adapter =
                    sicnu::processing::AtomicAlgorithmRegistry::instance().findAdapter( target );
                if ( adapter )
                {
                    for ( int i = 0; i < kParallel; ++i )
                    {
                        probes.emplace_back( [ &executeBounded, target, i, &results, &boundedOk ] {
                            boundedOk[ static_cast<size_t>( i ) ] = executeBounded(
                                target, Json::Value( Json::objectValue ), 30000, false,
                                results[ static_cast<size_t>( i ) ] );
                        } );
                    }
                }
            }
            // executeBounded returns within its 30 s budget by contract
            // (it detaches its own runner on timeout), so joining the probe
            // threads is bounded too — never the raw-future hang.
            bool allReady = boundedOk.size() == static_cast<size_t>( kParallel );
            for ( auto &probe : probes )
                probe.join();
            if ( allReady )
                for ( int i = 0; i < kParallel; ++i )
                    if ( !boundedOk[ static_cast<size_t>( i ) ] )
                    {
                        allReady = false;
                        break;
                    }
            const auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                                       std::chrono::steady_clock::now() - start )
                                       .count();
            const bool pass = allReady;
            addCheck( "PT_CONCURRENCY", pass,
                      pass ? "3 concurrent executions completed without hang or crash ("
                               + std::to_string( elapsedMs )
                               + " ms; liveness check — output equivalence is not asserted)"
                           : "concurrent executions hung or misbehaved" );
        }
        else
        {
            addSkipped( "PT_CONCURRENCY", "no conformance.concurrencyTarget declared" );
        }

        if ( conformance.isMember( "crashTarget" ) && conformance["crashTarget"].isString() )
        {
            const std::string target = conformance["crashTarget"].asString();
            Json::Value result;
            const bool finished = executeBounded( target, Json::Value( Json::objectValue ),
                                                  30000, false, result );
            const std::string errorText = jsonStringOr( result, "error" );
            const bool crashed = !errorText.empty();
            // A declared crash target kills workers BY DESIGN (the retry
            // crashes again): restore a healthy hosted worker before the
            // checks that follow so the kit observes steady-state behavior.
            std::string restored;
            if ( finished && crashed )
            {
                // X-EN-05-F02 / X-UI-07-F04: a timed-out probe runner may
                // still be inside the plugin's code — never dlclose under
                // live code. Drain the gate first; skipping the restore is
                // reported as a failed check, not silently swallowed.
                if ( waitForBoundedProbesDrained( 30000 ) )
                {
                    registry.unload( pluginId );
                    restored = registry.load( pluginId ) ? " worker restored"
                                                         : " worker restore FAILED";
                }
                else
                {
                    restored = " worker restore SKIPPED (probe runners still executing)";
                }
            }
            // restored is ALWAYS non-empty when finished && crashed (the
            // restore branch above assigns it either way), so the old first
            // disjunct `… && restored.empty()` was dead — the surviving
            // condition is "crash produced the typed failure AND the host
            // worker was restored successfully".
            addCheck( "PT_RESTART", finished && crashed
                                        && restored.find( "FAILED" ) == std::string::npos
                                        && restored.find( "SKIPPED" ) == std::string::npos,
                      finished && crashed
                          ? "worker crash degraded to a typed failure; host stayed up;"
                                + restored
                          : "crashTarget did not produce the expected typed failure" );
        }
        else
        {
            addSkipped( "PT_RESTART", "no conformance.crashTarget declared" );
        }

        const Json::Value &uiSchemaFlag = conformance.get( "uiSchema", Json::Value( false ) );
        const bool wantsUiSchema =
            ( conformance.isMember( "uiSchema" ) && uiSchemaFlag.isBool() && uiSchemaFlag.asBool() )
            || ( record.manifest.runtime == exprs_ns::PluginRuntimeKind::HostProcess
                 && record.manifest.hasUi );
        if ( wantsUiSchema )
        {
            const Json::Value described =
                sicnu::plugins::PluginRuntimeHost::instance().describePluginUiSchema( pluginId );
            const bool pass = jsonBoolOr( described, "ok" );
            addCheck( "PT_UI_SCHEMA", pass,
                      pass ? "declarative UI schema fetched and validated"
                           : "declarative UI declared but unavailable: "
                                + jsonStringOr( described, "error" ) );
        }
        else
        {
            addSkipped( "PT_UI_SCHEMA", "no declarative UI declared" );
        }

        // ---- plugin-platform 9.0 conformance additions --------------------
        // PT_PROVIDERS / PT_AGENTTOOL / PT_MODEL drive every remaining
        // contribution kind through its production proxy/registry path.
        if ( conformance.isMember( "dataProviderTarget" )
             && conformance["dataProviderTarget"].isString() )
        {
            const std::string target = conformance["dataProviderTarget"].asString();
            // #1449: the registry returns a co-owning provider handle — a
            // raw entry pointer would dangle on a concurrent unregister.
            const auto provider = sicnu::plugins::DataProviderRegistry::instance().find( target );
            if ( !provider )
            {
                addCheck( "PT_PROVIDERS", false,
                          "declared provider is not registered after load: " + target );
            }
            else
            {
                // Drive discover → inspect → open on the FIRST declared
                // scheme; the worker-side scheme gate (protocol 1.2) refuses
                // undeclared schemes, so the kit uses declared ones only.
                std::string probeUri = target;
                for ( const exprs_ns::ManifestDataProvider &declared :
                      record.manifest.dataProviders )
                {
                    if ( declared.id == target && !declared.schemes.empty() )
                    {
                        probeUri = declared.schemes.front() + "probe";
                        break;
                    }
                }
                const Json::Value listed =
                    provider->discover( Json::Value( Json::objectValue ) );
                const Json::Value meta = provider->inspect( probeUri );
                const Json::Value opened = provider->open( probeUri );
                // The data-provider proxy wraps worker answers in a
                // {"result": ...} envelope; unwrapped failures are objects.
                const bool ok = listed["result"].isArray() && meta["result"].isObject()
                                && opened["result"].isObject();
                addCheck( "PT_PROVIDERS", ok,
                          ok ? "provider discover/inspect/open round-trip through the registry"
                             : "provider surfaces returned malformed envelopes" );
            }
        }
        else
        {
            addSkipped( "PT_PROVIDERS", "no conformance.dataProviderTarget declared" );
        }

        if ( conformance.isMember( "agentToolTarget" )
             && conformance["agentToolTarget"].isString() )
        {
            const std::string target = conformance["agentToolTarget"].asString();
            if ( !sicnu::plugins::PluginAgentToolProvider::hasExecutor( target ) )
            {
                addCheck( "PT_AGENTTOOL", false,
                          "declared agent tool has no executor after load: " + target );
            }
            else
            {
                const Json::Value envelope = sicnu::plugins::PluginAgentToolProvider::execute(
                    target, Json::Value( Json::objectValue ) );
                const bool ok = envelope.isObject() && jsonBoolOr( envelope, "success" );
                addCheck( "PT_AGENTTOOL", ok,
                          ok ? "agent tool executed through the SpatialTool envelope"
                             : "agent tool execution failed" );
            }
        }
        else
        {
            addSkipped( "PT_AGENTTOOL", "no conformance.agentToolTarget declared" );
        }

        if ( conformance.isMember( "modelFrameworkTarget" )
             && conformance["modelFrameworkTarget"].isString() )
        {
            const std::string target = conformance["modelFrameworkTarget"].asString();
            auto factory = sicnu::plugins::pluginModelRuntimeFactoryFor( target );
            if ( !factory )
            {
                addCheck( "PT_MODEL", false,
                          "declared model runtime has no loaded factory: " + target );
            }
            else
            {
                exprs_ns::PluginModelRequestV1 modelRequest;
                std::string modelError;
                auto runtime = factory( modelRequest, modelError );
                if ( !runtime )
                {
                    addCheck( "PT_MODEL", false,
                              "model runtime factory failed: "
                                  + ( modelError.empty() ? std::string( "unknown error" )
                                                         : modelError ) );
                }
                else
                {
                    // Generic known-shape probe: one 1x1x1x1 tensor must
                    // produce a successful inference envelope. (Known-answer
                    // VALUE checks are fixture territory, not kit territory.)
                    exprs_ns::PluginTensorV1 input;
                    input.data = { 1.0f };
                    input.channels = 1;
                    input.rows = 1;
                    input.cols = 1;
                    const auto result = runtime->infer( input, {} );
                    addCheck( "PT_MODEL", result.success,
                              result.success
                                  ? "model runtime constructed and answered inference ("
                                        + runtime->backendName() + " on " + runtime->deviceName()
                                        + ")"
                                  : "inference failed: " + result.error );
                }
            }
        }
        else
        {
            addSkipped( "PT_MODEL", "no conformance.modelFrameworkTarget declared" );
        }

        // PT_PERMISSIONS: with declared write roots, handing an operator an
        // out-of-root workDir must be refused typed (E5005 family).
        if ( conformance.isMember( "permissionProbeTarget" )
             && conformance["permissionProbeTarget"].isString() )
        {
            const bool declaresWriteRoots =
                record.manifest.access.isObject()
                && record.manifest.access.get( "filesystem", Json::Value() ).isObject()
                && record.manifest.access["filesystem"].isMember( "write" )
                && record.manifest.access["filesystem"]["write"].isArray()
                && !record.manifest.access["filesystem"]["write"].empty();
            if ( !declaresWriteRoots )
            {
                addSkipped( "PT_PERMISSIONS",
                            "probe target declared but the manifest declares no write roots" );
            }
            else
            {
                // Drive the REAL workDir seam: the operator proxy forwards
                // context.workDir() (not params) to the worker, so the probe
                // constructs a proxy instance directly and hands it an
                // out-of-root context.
                auto factory = sicnu::plugins::PluginRuntimeHost::instance()
                                   .resolveOperatorFactory(
                                       conformance["permissionProbeTarget"].asString() );
                if ( !factory )
                {
                    addCheck( "PT_PERMISSIONS", false,
                              "probe target has no operator factory: "
                                  + conformance["permissionProbeTarget"].asString() );
                }
                else
                {
                    const std::string escapeDir =
                        ( std::filesystem::temp_directory_path() / "pt-permissions-escape" )
                            .generic_string();
                    Json::Value result;
                    const bool finished = runBounded(
                        conformance["permissionProbeTarget"].asString(), escapeDir, 15000, false,
                        result );
                    bool refused = false;
                    std::string detail = jsonStringOr( result, "error" );
                    if ( !finished )
                    {
                        // Inconclusive, not a refusal: the probe budget blew.
                        detail = "probe budget exceeded before a verdict";
                    }
                    else if ( result.get( "code", "" ).asString() == "4102"
                              || detail.find( "E5005" ) != std::string::npos )
                    {
                        refused = true;
                    }
                    addCheck( "PT_PERMISSIONS", refused,
                              refused
                                  ? "out-of-root workDir was refused typed by the containment gate"
                                  : "out-of-root workDir was NOT refused: " + detail );
                }
            }
        }
        else
        {
            addSkipped( "PT_PERMISSIONS", "no conformance.permissionProbeTarget declared" );
        }

        // PT_QUOTA: with quotas.maxRequestConcurrency = 1 AND a short
        // requestDeadlineMs, a caller that holds the slot past the second
        // caller's whole deadline must produce typed quota-consequence
        // failures (E6007 gate refusal / E6004 deadline ladder / E6005
        // worker killed by the ladder) — never a silent double success.
        if ( conformance.isMember( "quotaTarget" ) && conformance["quotaTarget"].isString() )
        {
            const Json::Value &declaredConcurrency =
                record.manifest.quotas.get( "maxRequestConcurrency", Json::Value() );
            const Json::Value &declaredDeadline =
                record.manifest.quotas.get( "requestDeadlineMs", Json::Value() );
            const bool quotaDeclared = declaredConcurrency.isInt()
                                       && declaredConcurrency.asInt() == 1
                                       && declaredDeadline.isInt()
                                       && declaredDeadline.asInt() > 0
                                       && declaredDeadline.asInt() <= 30000;
            if ( !quotaDeclared )
            {
                addSkipped( "PT_QUOTA",
                            "quotaTarget requires quotas.maxRequestConcurrency = 1 and a "
                            "requestDeadlineMs <= 30000 declared" );
            }
            else
            {
                std::future<Json::Value> first = std::async( std::launch::async, [&] {
                    Json::Value out;
                    runBounded( conformance["quotaTarget"].asString(), options.tempDirectory,
                                30000, false, out );
                    return out;
                } );
                std::future<Json::Value> second = std::async( std::launch::async, [&] {
                    Json::Value out;
                    runBounded( conformance["quotaTarget"].asString(), options.tempDirectory,
                                30000, false, out );
                    return out;
                } );
                const Json::Value firstResult = first.get();
                const Json::Value secondResult = second.get();
                auto typedQuotaFailure = []( const Json::Value &outcome ) {
                    const std::string text = jsonStringOr( outcome, "error" );
                    return text.find( "E6007" ) != std::string::npos
                           || text.find( "E6004" ) != std::string::npos
                           || text.find( "E6005" ) != std::string::npos;
                };
                const bool typedOverload =
                    typedQuotaFailure( firstResult ) || typedQuotaFailure( secondResult );
                addCheck( "PT_QUOTA", typedOverload,
                          typedOverload
                              ? "width-1 quota produced typed quota-consequence failures "
                                "(E6007/E6004/E6005)"
                              : "both concurrent calls succeeded with a width-1 quota" );
            }
        }
        else
        {
            addSkipped( "PT_QUOTA", "no conformance.quotaTarget declared" );
        }

        // X-EN-05-F02 / X-UI-07-F04: revoke unload only once no probe
        // runner is inside the plugin DSO; a hung probe keeps the plugin
        // loaded and fails the checks honestly instead of crashing.
        const bool probesDrainedForRevoke = waitForBoundedProbesDrained( 30000 );
        const bool unloadOk = probesDrainedForRevoke && registry.unload( pluginId );
        bool revocationOk = unloadOk;
        for ( const exprs_ns::ManifestOperator &op : record.manifest.operators )
        {
            if ( sicnu::processing::AtomicAlgorithmRegistry::instance().findAdapter( op.id ) )
            {
                revocationOk = false;
                offendingOperator = op.id;
                break;
            }
        }
        addCheck( "PT_REVOKE", revocationOk,
                  revocationOk
                    ? "unload revoked every contribution"
                    : ( probesDrainedForRevoke
                          ? "contributions survived unload: " + offendingOperator
                          : "unload skipped: probe runners still execute plugin code "
                            "(X-EN-05-F02/X-UI-07-F04 gate); revocation unverified" ) );

        bool roundTripRegistrations = false;
        if ( probesDrainedForRevoke )
        {
            const bool roundTripOk =
                registry.setEnabled( pluginId, true ) && registry.load( pluginId );
            std::string roundTripError;
            for ( const auto &item : registry.diagnostics().forPlugin( pluginId ) )
                if ( item.severity == exprs_ns::PluginDiagnosticSeverity::Error )
                    roundTripError = exprs_ns::PluginDiagnostic::codeString( item.code ) + ": "
                                     + item.message;
            // Verify the round-trip restored the actual contributions, not just
            // the record state (P0 review finding).
            roundTripRegistrations = roundTripOk;
            for ( const exprs_ns::ManifestOperator &op : record.manifest.operators )
            {
                if ( !sicnu::processing::AtomicAlgorithmRegistry::instance().findAdapter( op.id ) )
                {
                    roundTripRegistrations = false;
                    break;
                }
            }
            if ( !roundTripRegistrations )
            {
                std::string missing;
                for ( const exprs_ns::ManifestOperator &op : record.manifest.operators )
                    if ( !sicnu::processing::AtomicAlgorithmRegistry::instance().findAdapter( op.id ) )
                        missing += ( missing.empty() ? "" : ", " ) + op.id;
                addCheck( "PT_ROUNDTRIP", false,
                          "enable-after-unload did not restore the plugin: " + roundTripError
                              + " loaded=" + ( registry.isLoaded( pluginId ) ? "true" : "false" )
                              + ( missing.empty() ? "" : " missingAdapters=[" + missing + "]" ) );
            }
            else
            {
                addCheck( "PT_ROUNDTRIP", true,
                          "enable → load round-trip restored contributions without restart" );
            }
            registry.unload( pluginId );
        }
        else
        {
            // X-EN-05-F02 / X-UI-07-F04: PT_REVOKE left the plugin loaded
            // because probes still execute its code — never run a round-trip
            // or a final cleanup unload behind the drain gate's back.
            addCheck( "PT_ROUNDTRIP", false,
                      "unload was skipped (probe runners still executing plugin "
                      "code); enable-after-unload round-trip not run" );
        }
        registry.setUserDisabledIds( savedDisabled );

        // PT_PROCESS_CLEANUP (9.0): for a host-process plugin, the final
        // unload must leave evidence that the worker's process group is
        // fully reaped ("no"). "unknown" is accepted with a warning (EPERM
        // containers); a live group after unload fails. In-process plugins
        // skip (there is no worker).
        if ( record.manifest.runtime == exprs_ns::PluginRuntimeKind::HostProcess )
        {
            const Json::Value snapshot =
                sicnu::plugins::PluginRuntimeHost::instance().hostProcessSnapshot();
            const Json::Value &retired = snapshot["retiredGroups"][ pluginId ];
            const std::string state = retired.isString() ? retired.asString() : "unknown";
            if ( state == "no" )
            {
                addCheck( "PT_PROCESS_CLEANUP", true,
                          "worker process group fully reaped after unload (probe: ESRCH)" );
            }
            else if ( state == "unknown" )
            {
                // Honest not-decidable: recorded as skipped, never as a
                // claim that cleanup was verified.
                addSkipped( "PT_PROCESS_CLEANUP",
                            "process-group probe could not decide on this platform; "
                            "cleanup NOT verified" );
            }
            else
            {
                addCheck( "PT_PROCESS_CLEANUP", false,
                          "worker process group still has members after unload" );
            }
        }
        else
        {
            addSkipped( "PT_PROCESS_CLEANUP", "not a host-process plugin (no worker)" );
        }

        diagnostics.merge( validationLog );
        Json::Value data( Json::objectValue );
        data["directory"] = directory;
        data["plugin"] = pluginId;
        data["checks"] = checks;
        data["diagnostics"] = diagnostics.toJson();
        Json::Value summary( Json::objectValue );
        int passed = 0;
        int skipped = 0;
        for ( const Json::Value &check : checks )
        {
            if ( check["ok"].asBool() )
            {
                // Status is authoritative in 9.0 (the legacy detail-prefix
                // heuristic remains as a fallback for hand-built checks).
                const std::string status = check.get( "status", "pass" ).asString();
                if ( status == "skipped"
                     || check["detail"].asString().rfind( "skipped", 0 ) == 0 )
                    ++skipped;
                else
                    ++passed;
            }
        }
        summary["passed"] = passed;
        summary["skipped"] = skipped;
        summary["total"] = checks.size();
        data["summary"] = summary;
        bool allChecksOk =
            valid && loadOk && registrationsOk && revocationOk && roundTripRegistrations;
        // 9.0 verdict: EVERY failed check fails the run. (Before, declared
        // 8.0 targets could fail without changing the verdict — a kit that
        // reports failure but exits 0 is dishonest automation.)
        for ( const Json::Value &check : checks )
            if ( !check["ok"].asBool() )
                allChecksOk = false;
        const bool ok = allChecksOk;
        // Human-mode verdicts: name the failing checks in the error line so
        // a conformance run is diagnosable without parsing JSON.
        std::string failedChecks;
        for ( const Json::Value &check : checks )
            if ( !check["ok"].asBool() )
                failedChecks += ( failedChecks.empty() ? "" : ", " ) + check["code"].asString();
        return io.finish( ok, "plugin", data,
                          ok ? 0 : exprs_ns::exitCodeValue( exprs_ns::ExitCode::ValidationFailure ),
                          diagnostics.toJson(),
                          ok ? "" : "plugin conformance failed: " + failedChecks );
    }

    return usageError( io, "plugin", "usage: plugin list|validate|doctor|test|enable|disable|install|uninstall|inspect|index|debug-bundle ..." );
}

// ---------------------------------------------------------------------------
// models / data-providers
// ---------------------------------------------------------------------------
int commandModels( QStringList args, const CliIO &io )
{
    extractGlobalFlags( args );
    const QString sub = args.isEmpty() ? "list" : args.takeFirst();
    const auto &catalog = operators::ModelCatalog::instance();
    const auto models = catalog.models();

    if ( sub == "inspect" && !args.isEmpty() )
    {
        const std::string name = args.takeFirst().toStdString();
        const auto model = catalog.find( name );
        if ( !model.has_value() )
        {
            return io.finish( false, "models", {}, exprs_ns::exitCodeValue( exprs_ns::ExitCode::MissingDependency ),
                              {}, "unknown model: " + name );
        }
        Json::Value data = model->toJson();
        data["readiness"] = operators::modelReadinessName( model->readiness );
        return io.finish( true, "models", data, 0 );
    }

    // Track 14 (WP-E): `models inspect` without an id and unknown subcommands
    // used to fall through to `list` and exit 0. Reject both at parse time.
    if ( sub != "list" )
    {
        const sicnu::cli::CliErrorDetails details {
            .exitCode = exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ),
            .expected = sub == "inspect" ? "models inspect <name>" : std::string( "list|inspect" ),
            .actual = sub == "inspect" ? std::string( "missing <name>" ) : sub.toStdString(),
            .hint = "usage: models list | models inspect <name>" };
        return io.finish( false, "models", {},
                          exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ), {},
                          sub == "inspect" ? std::string( "models inspect requires a model name" )
                                           : "unknown models subcommand: " + sub.toStdString(),
                          &details );
    }

    Json::Value list( Json::arrayValue );
    for ( const auto &model : models )
    {
        Json::Value entry( Json::objectValue );
        entry["name"] = model.name;
        entry["task"] = model.task;
        entry["framework"] = model.framework;
        entry["gpu"] = model.gpu;
        entry["readiness"] = operators::modelReadinessName( model.readiness );
        list.append( entry );
    }
    return io.finish( true, "models", list, 0 );
}

int commandProject( QStringList args, const CliIO &io )
{
    extractGlobalFlags( args );
    const QString sub = args.isEmpty() ? "info" : args.takeFirst();
    // Workspace Governance 3.0 (Phase U): governance subcommands delegate to
    // the shared service layer — the CLI never re-parses project state.
    if ( sub != "info" && !args.isEmpty() )
        return runProjectGovernanceCommand( sub, args, io );
    if ( sub != "info" || args.isEmpty() )
    {
        return usageError( io, "project", "usage: project info <file.qgz|.qgs>" );
    }
    const QString path = args.takeFirst();
    if ( !QFileInfo::exists( path ) )
    {
        return io.finish( false, "project", {}, exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ),
                          {}, "project file not found: " + path.toStdString() );
    }
    QgsProject project;
    if ( !project.read( path ) )
    {
        return io.finish( false, "project", {}, exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ),
                          {}, "cannot read project: " + project.error().toStdString() );
    }
    Json::Value data( Json::objectValue );
    data["path"] = path.toStdString();
    data["title"] = project.title().toStdString();
    data["crs"] = project.crs().authid().toStdString();
    Json::Value layers( Json::arrayValue );
    const auto layerIds = project.mapLayers().keys();
    for ( const QString &layerId : layerIds )
    {
        const QgsMapLayer *layer = project.mapLayer( layerId );
        if ( !layer )
            continue;
        Json::Value entry( Json::objectValue );
        entry["id"] = layerId.toStdString();
        entry["name"] = layer->name().toStdString();
        entry["type"] = layer->type() == Qgis::LayerType::Raster
                            ? "raster"
                            : ( layer->type() == Qgis::LayerType::Vector ? "vector" : "other" );
        entry["source"] = layer->source().toStdString();
        entry["crs"] = layer->crs().authid().toStdString();
        layers.append( entry );
    }
    data["layers"] = layers;
    return io.finish( true, "project", data, 0 );
}

namespace
{
bool cliReadFileUtf8( const std::string &path, std::string &out )
{
    std::ifstream in( path, std::ios::binary );
    if ( !in.is_open() )
        return false;
    std::ostringstream buffer;
    buffer << in.rdbuf();
    out = buffer.str();
    return true;
}

// R15-B (#1505 T11): the production default of every CLI remote entry point
// is to REFUSE loopback / RFC 1918 / CGNAT / link-local / metadata origins
// (the range cache and validator guards, DNS-pinned per fc712c72). A caller
// that genuinely needs a private origin opts in per invocation with
// --allow-private-network; the flag is consumed so it never reaches the
// positional grammar.
bool g_cliAllowPrivateNetwork = false;

bool cliTakeAllowPrivateNetwork( QStringList &args )
{
    // The entry point (main_cli) consumes the flag process-wide first; an
    // in-process caller of the command layer may still pass it per command.
    return takeFlag( args, QStringLiteral( "--allow-private-network" ) ) || g_cliAllowPrivateNetwork;
}

sicnu::geo::RangeCacheConfig cliRangeCacheConfig( bool allowPrivateNetwork )
{
    sicnu::geo::RangeCacheConfig config;
    config.blockPrivateNetworks = !allowPrivateNetwork;
    return config;
}

// R28-T02 WP04 (`data preflight`): ImportPreflight speaks QJsonObject; the
// CLI envelope speaks jsoncpp. Same compact round-trip as
// cli_project_ops.cpp's qJsonObjectToJson — kept local because that helper
// has no shared declaration.
Json::Value qPreflightBatchToJson( const QJsonObject &object, bool *ok )
{
    // A failed round-trip surfaces through *ok (R1 P3): an empty object with
    // exit Ok would be a dishonest success shape. Unreachable in practice —
    // QJsonDocument's own serialization always re-parses — but the failure
    // direction must still be explicit.
    const QByteArray raw = QJsonDocument( object ).toJson( QJsonDocument::Compact );
    Json::Value parsed;
    const bool parsedOk = sicnu::jsonio::parseBounded( std::string_view( raw.constData(), static_cast<std::size_t>( raw.size() ) ), parsed, nullptr );
    if ( ok )
        *ok = parsedOk;
    return parsed;
}
} // namespace

// Geospatial I/O Foundation 4.0 (Phase 10): read-only dataset inspection and
// diagnostics. Same JSON envelope and stable exit codes as the other commands.
int commandData( QStringList args, const CliIO &io )
{
    extractGlobalFlags( args );
    const QString sub = args.isEmpty() ? "inspect" : args.takeFirst();
    if ( args.isEmpty() )
        return usageError( io, "data",
                          "usage: data inspect|doctor|probe|capabilities|preflight <paths>|product describe|plan|"
                          "stac <dataset>|identity <url>|cache status|clear|<url> [--bytes N]|"
                          "[--allow-private-network] (identity, cache <url>, cache prefetch)|"
                          "cube plan|window <spec.json> [-o out.tif]|mirror materialize|stats" );
    // R28-T02 WP04: `data preflight <path> [<path> ...]` — BATCH import
    // preflight over the same ImportPreflight the import session uses:
    // per-source verdicts plus counts and one suggested action
    // (schema sicnu.import.preflight.batch/1). Read-only — no registration,
    // no network (remote spellings are reported OutOfScope by doctrine).
    // Exit code: Ok unless some source is Refused (needs-user-choice is a
    // decision, not a defect).
    if ( sub == QStringLiteral( "preflight" ) )
    {
        if ( const int refused = rejectUnknownCliFlag( args, io, "data", "preflight" ) )
            return refused;
        if ( args.isEmpty() )
            return usageError( io, "data", "usage: data preflight <path> [<path> ...]" );
        const sicnu::data::ImportPreflightBatchReport batch =
            sicnu::data::ImportPreflight::inspectBatch( args );
        const bool healthy = batch.refusedCount() == 0;
        bool converted = true;
        Json::Value payload = qPreflightBatchToJson( batch.toJson(), &converted );
        if ( !converted )
        {
            payload = Json::Value( Json::objectValue );
            payload["error"] = "conversion_failed";
            return io.finish( false, "data", payload,
                              exprs_ns::exitCodeValue( exprs_ns::ExitCode::GenericError ) );
        }
        return io.finish( healthy, "data", std::move( payload ),
                          exprs_ns::exitCodeValue( healthy ? exprs_ns::ExitCode::Ok
                                                           : exprs_ns::ExitCode::InvalidInput ) );
    }
    // Fabric 8.0 (D8): `data cache status|clear`. Claimed ONLY in the exact
    // single-argument form — `status`/`clear` must be the first token after
    // `cache` and the only one. Any other shape (a URL, or `status <url>`)
    // falls through to the positional-URL grammar unchanged: REVIEW_LOG F7 —
    // a grammar token must never swallow the positional path, so only the
    // bare token changes meaning (a real cache target is a URL and never
    // equals these words; anything else keeps parsing exactly as before).
    // 11.0 (D-1012 delivered): `data cache prefetch <spec.json> [--max-bytes N]`
    // — plan a chunk walk through the ONE shared intent parser and warm the
    // range cache along it. Cache install/uninstall are RAII-scoped here so
    // the process never leaks a handler on any exit path.
    if ( sub == QStringLiteral( "cache" ) && !args.isEmpty() &&
         args.first() == QStringLiteral( "prefetch" ) )
    {
        args.removeFirst();   // "prefetch" — the rest is <spec.json> + flags
        const bool allowPrivateNetwork = cliTakeAllowPrivateNetwork( args );
        // swarm-review WFC-3: parse the known value flag FIRST so the
        // unknown-flag gate below runs BEFORE the spec is read — a typo must
        // not depend on the document's own validity. The old loop stopped at
        // `i + 1 < size`, so a trailing --max-bytes was silently ignored.
        std::uint64_t maxBytes = 0;   // 0 = the plan's declared estimate
        for ( int i = 0; i < args.size(); ++i )
        {
            if ( args[i] != QStringLiteral( "--max-bytes" ) )
                continue;
            if ( i + 1 >= args.size() || args[i + 1].startsWith( QStringLiteral( "--" ) ) )
                return io.finish( false, "data", {},
                                  exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ),
                                  {}, "--max-bytes needs a value" );
            bool parsed = false;
            const std::uint64_t value = args[i + 1].toULongLong( &parsed );
            if ( !parsed )
                return io.finish( false, "data", {},
                                  exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ),
                                  {}, "--max-bytes needs an integer" );
            maxBytes = value;
            args.removeAt( i );
            args.removeAt( i );
            break;
        }
        // swarm-review WFC-3: same gate as pipeline/workflow/catalog — a
        // `--`-shaped leftover is a typo, never a silent modifier.
        if ( const int refused = rejectUnknownCliFlag(
                 args, io, "data", "cache prefetch <spec.json> [--max-bytes N]" ) )
            return refused;
        if ( args.isEmpty() )
            return io.finish( false, "data", {}, exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ),
                              {}, "cache prefetch requires a spec.json path" );
        const std::string specPath = args.takeFirst().toStdString();
        std::string specText;
        if ( !cliReadFileUtf8( specPath, specText ) )
            return io.finish( false, "data", {}, exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ),
                              {}, "cannot read prefetch spec: " + specPath );
        Json::Value spec;
        {
            // #2759: bounded parse — depth pin + byte cap.
            std::string errors;
            if ( !sicnu::jsonio::parseBounded( specText, spec, &errors, 128, 64 * 1024 * 1024 ) )
                return io.finish( false, "data", {}, exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ),
                                  {}, "invalid prefetch spec JSON: " + errors );
        }
        try
        {
            sicnu::geo::FabricIntent intent = sicnu::geo::fabricIntentFromJson( spec );
            sicnu::geo::CancelToken cancel;
            // T11: the guarded cache is installed BEFORE planning — chunk
            // planning opens the first asset through fabricCachedPath(),
            // which without an installed cache is raw (unguarded) /vsicurl/.
            struct CacheGuard
            {
                ~CacheGuard() { sicnu::geo::RemoteRangeCache::uninstall(); }
            } cacheGuard;
            sicnu::geo::RemoteRangeCache::install( cliRangeCacheConfig( allowPrivateNetwork ) );
            sicnu::geo::FabricPlanOptions planOptions;
            planOptions.blockPrivateNetworks = !allowPrivateNetwork; // planner identity probes
            const sicnu::geo::FabricPlan plan = sicnu::geo::planFabric( intent, planOptions, cancel );
            sicnu::geo::PrefetchOptions options;
            options.maxBytes = maxBytes;
            const Json::Value before = sicnu::geo::RemoteRangeCache::telemetryJson();
            const sicnu::geo::PrefetchReport report =
              sicnu::geo::prefetchChunks( plan, options, cancel );
            const Json::Value after = sicnu::geo::RemoteRangeCache::telemetryJson();
            Json::Value out = report.toJson();
            out["chunks_planned"] = static_cast<Json::UInt64>( plan.cost().chunks );
            out["telemetry_before"]["bytes_fetched"] = before["bytes_fetched"];
            out["telemetry_after"]["bytes_fetched"] = after["bytes_fetched"];
            return io.finish( true, "data", out, 0 );
        }
        catch ( const sicnu::geo::GeoError &error )
        {
            return io.finish( false, "data", error.toJson(),
                              exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ),
                              {}, error.what() );
        }
    }
    if ( sub == QStringLiteral( "cache" ) && args.size() == 1 &&
         ( args.first() == QStringLiteral( "status" ) ||
           args.first() == QStringLiteral( "clear" ) ) )
    {
        // swarm-review WFC-3: cache status/clear take no flags at all — a
        // `--`-shaped leftover is a typo'd filter the old parser dropped.
        if ( const int refused = rejectUnknownCliFlag( args, io, "data", "cache status|clear" ) )
            return refused;
        if ( args.first() == QStringLiteral( "status" ) )
        {
            // Read-only: reports the live process-local state without
            // installing anything, so `installed` is the honest answer and
            // `telemetry` is null when this process never cached a byte.
            Json::Value out;
            out["scope"] = "process";
            out["installed"] = sicnu::geo::RemoteRangeCache::installed();
            out["config"] = sicnu::geo::RemoteRangeCache::currentConfig().toJson();
            out["telemetry"] = sicnu::geo::RemoteRangeCache::telemetryJson();
            out["disk"] = sicnu::geo::RemoteRangeCache::diskCacheStatsJson();
            return io.finish( true, "data", out, 0 );
        }
        // Clear drops memory AND disk entries by reusing exactly the read
        // path's teardown mechanism: install() guarantees a store exists
        // (uninstall() early-returns without one), then the same RAII guard
        // the `<url>` handler uses runs uninstall() on scope exit —
        // g_store->dropAll() + RangeDiskBlockStore::clear(). The CURRENT
        // config is re-applied so an in-process disk layer keeps its
        // directory and uninstall()'s disk clear reaches its blocks.
        // Process-local by contract (PLAN D8): only that directory is
        // cleared.
        try
        {
            struct CacheGuard
            {
                ~CacheGuard() { sicnu::geo::RemoteRangeCache::uninstall(); }
            } cacheGuard;
            sicnu::geo::RemoteRangeCache::install(
                sicnu::geo::RemoteRangeCache::currentConfig() );
        }
        catch ( const sicnu::geo::GeoError &error )
        {
            return io.finish( false, "data", error.toJson(),
                              exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ),
                              {}, error.what() );
        }
        Json::Value out;
        out["cleared"] = true;
        out["scope"] = "process";
        out["disk"] = sicnu::geo::RemoteRangeCache::diskCacheStatsJson();
        return io.finish( true, "data", out, 0 );
    }
    // R1-cli-P2-03 (#1936): every published document spells the product
    // surface verb-first (`data product describe|plan <path>`, like
    // inspect/doctor/stac/cube/mirror), while the implementation consumed the
    // path first and the verb second — the documented spelling answered
    // "unknown data product subcommand: <path>". Accept both orders: move a
    // leading verb behind the path before the positional parse below.
    if ( sub == QStringLiteral( "product" ) && args.size() >= 2 &&
         ( args.first() == QStringLiteral( "describe" ) ||
           args.first() == QStringLiteral( "plan" ) ) )
        args.move( 0, 1 );
    const QString path = args.takeFirst();

    sicnu::geo::InspectOptions options;
    // --stats is consumed inside the branches that HONOR it: taken here (in
    // the shared scope) it vanished for probe/capabilities/product/stac
    // invocations, which then silently accepted a flag they do not support.
    const std::string stdPath = path.toStdString();

    try
    {
        // swarm-review WFC-3: the data family now runs the SAME unknown-flag
        // gate as pipeline/workflow/catalog. Every branch below consumes its
        // own known flags first, so a `--`-shaped leftover is a typo the old
        // parser silently dropped (running a different command, exit 0).
        if ( sub == "inspect" )
        {
            options.includeStatistics = takeFlag( args, "--stats" );
            if ( const int refused = rejectUnknownCliFlag( args, io, "data", "inspect [--stats]" ) )
                return refused;
            return io.finish( true, "data", sicnu::geo::runInspect( stdPath, options ), 0 );
        }
        if ( sub == "doctor" )
        {
            options.includeStatistics = takeFlag( args, "--stats" );
            options.includeRemoteProbe = takeFlag( args, "--remote-probe" );
            if ( const int refused = rejectUnknownCliFlag( args, io, "data", "doctor [--stats] [--remote-probe]" ) )
                return refused;
            const sicnu::geo::DoctorReport report = sicnu::geo::runDoctor( stdPath, options );
            const bool healthy = report.errorCount == 0;
            return io.finish( healthy, "data", report.toJson(),
                              exprs_ns::exitCodeValue( healthy ? exprs_ns::ExitCode::Ok
                                                               : exprs_ns::ExitCode::InvalidInput ) );
        }
        // Foundation 5.0: probe / capabilities / product / stac surfaces over
        // the same read-only foundation contracts (no pixel scans).
        if ( sub == "probe" )
        {
            if ( const int refused = rejectUnknownCliFlag( args, io, "data", "probe" ) )
                return refused;
            sicnu::geo::ProbeOptions probeOptions;
            probeOptions.includeMetadata = true;
            return io.finish( true, "data", sicnu::geo::probeResource( stdPath, probeOptions ).toJson(), 0 );
        }
        if ( sub == "capabilities" )
        {
            if ( const int refused = rejectUnknownCliFlag( args, io, "data", "capabilities" ) )
                return refused;
            return io.finish( true, "data", sicnu::geo::resolveDatasetCapabilities( stdPath ).toJson(), 0 );
        }
        if ( sub == "product" )
        {
            const QString sub2 = args.isEmpty() ? "describe" : args.takeFirst();
            if ( sub2 == "describe" )
            {
                if ( const int refused = rejectUnknownCliFlag( args, io, "data", "product describe" ) )
                    return refused;
                const sicnu::geo::ProductAssets assets = sicnu::geo::ProductAdapterRegistry::instance().describe( stdPath );
                return io.finish( true, "data", assets.toJson(), 0 );
            }
            if ( sub2 == "plan" )
            {
                // ADR 0159 dry-run: constituent graph + budget-capped sha256,
                // purely read-only over the source product.
                qint64 hashBudget = 268435456;
                bool budgetInvalid = false;
                bool budgetMissingValue = false;
                // swarm-review WFC-3: the loop bound used to be `i + 1 < size`,
                // so a --hash-budget in LAST position was never visited — the
                // typed "needs a value" error below was unreachable and the
                // flag vanished. The flag (and its value) are consumed so the
                // shared gate below can see any real leftover.
                for ( int i = 0; i < args.size(); ++i )
                {
                    if ( args[i] != "--hash-budget" )
                        continue;
                    if ( i + 1 >= args.size() || args[i + 1].startsWith( QStringLiteral( "--" ) ) )
                    {
                        budgetMissingValue = true;
                        budgetInvalid = true;
                        break;
                    }
                    bool parsedOk = false;
                    hashBudget = args[i + 1].toLongLong( &parsedOk );
                    budgetInvalid |= !parsedOk || hashBudget <= 0;
                    args.removeAt( i );
                    args.removeAt( i );
                    break;
                }
                if ( budgetInvalid )
                    return io.finish( false, "data", {},
                                      exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ),
                                      {}, budgetMissingValue ? "--hash-budget needs a value"
                                                             : "--hash-budget must be a positive integer" );
                if ( const int refused = rejectUnknownCliFlag( args, io, "data",
                                                               "product plan [--hash-budget N]" ) )
                    return refused;
                try
                {
                    const auto dryRun = operators::rs::dryRunCnProductImport( stdPath, nullptr, hashBudget );
                    return io.finish( true, "data", dryRun.toJson(), 0 );
                }
                catch ( const sicnu::operators::RSOperatorError &error )
                {
                    return io.finish( false, "data", {},
                                      exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ),
                                      {}, error.what() );
                }
            }
            return io.finish( false, "data", {}, exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ),
                              {}, "unknown data product subcommand: " + sub2.toStdString() );
        }
        if ( sub == "stac" )
        {
            // swarm-review WFC-3: stac reads one document and takes no flags.
            if ( const int refused = rejectUnknownCliFlag( args, io, "data", "stac <document>" ) )
                return refused;
            std::string jsonText;
            if ( !cliReadFileUtf8( stdPath, jsonText ) )
                return io.finish( false, "data", {}, exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ),
                                  {}, "cannot read STAC document: " + stdPath );
            const sicnu::geo::StacItem item = sicnu::geo::StacItem::parseText( jsonText );
            Json::Value out;
            out["id"] = item.id;
            out["datetime"] = item.datetime;
            out["platform"] = item.platform;
            out["assets"] = static_cast<int>( item.assets.size() );
            out["canonical_preview"] = sicnu::geo::stacItemToCanonical( item ).toJson();
            return io.finish( true, "data", out, 0 );
        }
        // Cloud-Native Data Fabric 10.0: unified catalog search — one
        // filter vocabulary across local STAC trees and remote STAC APIs
        // (bounded, offline-typed; display paths stay credential-redacted).
        if ( sub == "catalog" )
        {
            // Grammar: `data catalog search <root> [flags]` — the outer
            // dispatch already consumed "catalog" and the second token.
            const QString sub2 = stdPath.c_str();
            if ( sub2 != "search" )
                return io.finish( false, "data", {}, exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ),
                                  {}, "unknown data catalog subcommand: " + sub2.toStdString() );
            if ( args.isEmpty() )
                return io.finish( false, "data", {}, exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ),
                                  {}, "data catalog search needs a catalog root" );
            const std::string catalogRoot = args.takeFirst().toStdString();
            sicnu::geo::CatalogQuery query;
            // #1597: the loop must VISIT every token — the old `i + 1 < size`
            // bound never looked at a flag in last position, the loudest
            // silent drop of the family. A known value flag without its
            // value is a typed refusal too, never an out-of-bounds read.
            for ( int i = 0; i < args.size(); ++i )
            {
                // #1597: every `--` token must be one of the four value
                // flags below — anything else is a typo the old loop
                // skipped together with its value, silently narrowing the
                // query the user believed they had typed.
                const bool takesValue = args[i] == "--cloud-max" || args[i] == "--limit" ||
                                        args[i] == "--max-items" || args[i] == "--platform";
                if ( args[i].startsWith( QStringLiteral( "--" ) ) && !takesValue )
                {
                    const CliErrorDetails details {
                        .exitCode = exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ),
                        .expected = "--cloud-max n|--limit n|--max-items n|--platform s",
                        .actual = args[i].toStdString() };
                    return io.finish( false, "data", {},
                                      exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ),
                                      {}, "unknown flag: " + args[i].toStdString(), &details );
                }
                if ( !takesValue )
                    continue;
                if ( i + 1 >= args.size()
                     || args[i + 1].startsWith( QStringLiteral( "--" ) ) )
                {
                    // A value that is itself a flag is a MISSING value, not a
                    // value: `--platform --limit 5` used to set the platform
                    // filter to "--limit" (same rule as the session lane's
                    // next() and algorithms search).
                    const CliErrorDetails details {
                        .exitCode = exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ),
                        .expected = "a value after " + args[i].toStdString(),
                        .actual = i + 1 >= args.size()
                                      ? std::string( "(end of arguments)" )
                                      : args[i + 1].toStdString() };
                    return io.finish( false, "data", {},
                                      exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ),
                                      {}, args[i].toStdString() + " needs a value", &details );
                }
                if ( args[i] == "--cloud-max" )
                {
                    // Parse-ok parity with --max-bytes/--bytes: a failed
                    // toDouble() used to yield 0.0, which passes
                    // CatalogQuery::validate and then excludes every record.
                    bool parsed = false;
                    const double value = args[i + 1].toDouble( &parsed );
                    if ( !parsed )
                    {
                        const CliErrorDetails details {
                            .exitCode =
                                exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ),
                            .expected = "a number in [0,100]",
                            .actual = args[i + 1].toStdString() };
                        return io.finish( false, "data", {},
                                          exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ),
                                          {}, "--cloud-max needs a number", &details );
                    }
                    query.hasCloudCoverMax = true;
                    query.cloudCoverMax = value;
                }
                else if ( args[i] == "--limit" )
                {
                    bool parsed = false;
                    const int value = args[i + 1].toInt( &parsed );
                    if ( !parsed )
                    {
                        const CliErrorDetails details {
                            .exitCode =
                                exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ),
                            .expected = "an integer",
                            .actual = args[i + 1].toStdString() };
                        return io.finish( false, "data", {},
                                          exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ),
                                          {}, "--limit needs an integer", &details );
                    }
                    query.limit = value;
                }
                else if ( args[i] == "--max-items" )
                {
                    // #1595 residue: same parse-ok gate as --limit — a bare
                    // toInt() used to turn garbage into maxItems=0.
                    bool parsed = false;
                    const int value = args[i + 1].toInt( &parsed );
                    if ( !parsed )
                    {
                        const CliErrorDetails details {
                            .exitCode =
                                exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ),
                            .expected = "an integer",
                            .actual = args[i + 1].toStdString() };
                        return io.finish( false, "data", {},
                                          exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ),
                                          {}, "--max-items needs an integer", &details );
                    }
                    query.maxItems = value;
                }
                else if ( args[i] == "--platform" )
                    query.platformEquals = args[i + 1].toStdString();
            }
            sicnu::geo::CatalogServiceOptions serviceOptions;
            sicnu::geo::CatalogService service =
                sicnu::geo::openCatalogService( catalogRoot, serviceOptions );
            sicnu::geo::CancelToken cancel;
            const sicnu::geo::CatalogService::SearchAllResult result = service.searchAll( query, cancel );
            Json::Value records( Json::arrayValue );
            for ( const sicnu::geo::AssetRecord &record : result.records )
            {
                Json::Value entry;
                entry["id"] = record.id;
                entry["displayPath"] = sicnu::geo::ResourceUri::parse( record.path ).display();
                entry["instantUtc"] = record.datetimeUtc;
                entry["cloudCover"] = record.cloudCover;
                records.append( entry );
            }
            Json::Value out;
            out["backend"] = sicnu::geo::catalogBackendKindName( service.info().kind );
            out["records"] = records;
            out["truncatedByCap"] = result.truncatedByCap;
            out["unresolvable"] = static_cast<Json::UInt64>( result.unresolvable );
            return io.finish( true, "data", out, 0 );
        }
        // Cloud-Native Data Fabric 10.0: cube plans and window execution
        // from a spec JSON (the ONE shared intent parser — no CLI dialect).
        if ( sub == "cube" )
        {
            // Grammar: `data cube plan|window <spec.json> [-o out.tif]` —
            // the outer dispatch already consumed "cube" and the sub2 token.
            const QString sub2 = stdPath.c_str();
            if ( sub2 != "plan" && sub2 != "window" )
                return usageError( io, "data", "usage: data cube plan|window <spec.json> [-o out.tif] [--allow-private-network]" );
            if ( args.isEmpty() )
                return io.finish( false, "data", {}, exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ),
                                  {}, "data cube " + sub2.toStdString() + " needs a spec JSON path" );
            const std::string specPath = args.takeFirst().toStdString();
            std::string specText;
            if ( !cliReadFileUtf8( specPath, specText ) )
                return io.finish( false, "data", {}, exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ),
                                  {}, "cannot read cube spec: " + specPath );
            Json::Value spec;
            {
                // #2759: bounded parse — depth pin + byte cap.
                std::string errors;
                if ( !sicnu::jsonio::parseBounded( specText, spec, &errors, 128, 64 * 1024 * 1024 ) )
                    return io.finish( false, "data", {}, exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ),
                                      {}, "invalid cube spec JSON: " + errors );
            }
            // R28-T02 WP06 (R1 P2-1): cube planning reads remote assets through
            // fabricCachedPath, which fail-closes a remote http spelling when
            // the guarded range cache is absent (#1765). Install it here with
            // the same RAII + egress-config discipline as `data cache prefetch`
            // so cube plan/window keep working over remote COGs — guarded,
            // not raw. --allow-private-network follows the shared egress flag.
            {
                const bool allowPrivateNetwork = cliTakeAllowPrivateNetwork( args );
                try
                {
                    struct CacheGuard
                    {
                        ~CacheGuard() { sicnu::geo::RemoteRangeCache::uninstall(); }
                    } cacheGuard;
                    sicnu::geo::RemoteRangeCache::install( cliRangeCacheConfig( allowPrivateNetwork ) );
                    sicnu::geo::FabricIntent intent = sicnu::geo::fabricIntentFromJson( spec );
            sicnu::geo::CancelToken cancel;
            // The planner's identity probes obey the same egress policy as the
            // cache above: a bare default let them reach loopback/private
            // addresses even without --allow-private-network (F-S-cli-02-02).
            // Flag validation runs BEFORE planFabric: planning opens remote
            // assets (raster IO over the network), and the old order only
            // rejected a typo'd flag after that expense — or never, when the
            // remote IO failed first.
            QString outputArg;
            if ( sub2 != "plan" )
            {
                // swarm-review WFC-3: consume -o/--output (the old read-only
                // scan left the pair in args, so a trailing -o was invisible)
                // before the shared gate runs.
                for ( int i = 0; i < args.size(); ++i )
                {
                    if ( args[i] != "-o" && args[i] != "--output" )
                        continue;
                    if ( i + 1 >= args.size() || args[i + 1].startsWith( QStringLiteral( "--" ) ) )
                        return io.finish( false, "data", {},
                                          exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ),
                                          {}, "data cube window needs -o <out.tif>" );
                    outputArg = args[i + 1];
                    args.removeAt( i );
                    args.removeAt( i );
                    break;
                }
            }
            if ( const int refused = rejectUnknownCliFlag(
                     args, io, "data",
                     sub2 == "plan"
                         ? "cube plan <spec.json> [--allow-private-network]"
                         : "cube window <spec.json> [-o out.tif] [--allow-private-network]" ) )
                return refused;
            if ( sub2 != "plan" && outputArg.isEmpty() )
                return io.finish( false, "data", {}, exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ),
                                  {}, "data cube window needs -o <out.tif>" );
            sicnu::geo::FabricPlanOptions planOptions;
            planOptions.blockPrivateNetworks = !allowPrivateNetwork;
            const sicnu::geo::FabricPlan plan = sicnu::geo::planFabric( intent, planOptions, cancel );
            if ( sub2 == "plan" )
                return io.finish( true, "data", plan.toJson(), 0 );
            sicnu::geo::VirtualCubeReadOptions readOptions;
            sicnu::geo::FabricExecutionReport report;
            const sicnu::geo::VirtualCubeWindowResult window =
                sicnu::geo::executeWindow( plan, readOptions, report, cancel );
            const std::string output = outputArg.toStdString();
            sicnu::geo::atomic_fs::writeFileAtomic( output, [ & ]( const std::string &staged ) {
                // Band parity with the io:cube_window operator (A-R3): the
                // band declares the window's NoData (uncovered cells are NOT
                // valid data) and keeps Float64 precision.
                sicnu::geo::RasterBandSpec band;
                band.dtype = "Float64";
                band.hasNoData = true;
                band.noDataIsNaN = window.noDataIsNaN;
                band.noDataValue = window.noDataIsNaN ? 0.0 : window.gridNoData;
                sicnu::geo::RasterWriter writer = sicnu::geo::RasterWriter::create(
                    staged, window.width, window.height, { band },
                    { "GTiff", { "TILED=YES", "BLOCKXSIZE=64", "BLOCKYSIZE=64" }, true } );
                const sicnu::geo::VirtualCubeGrid &grid = plan.grid();
                // A-R6: a derived grid may legally carry no CRS — publish
                // without a CRS label instead of throwing after the read.
                if ( grid.crs.valid && !grid.crs.authid.empty() )
                    writer.setCrs( sicnu::geo::Crs::fromAuthid( grid.crs.authid ) );
                writer.setGeotransform(
                    { grid.minX, grid.scaleX, 0.0, grid.maxY, 0.0, -grid.scaleY } );
                writer.writeWindow( 1, { 0, 0, window.width, window.height },
                                    window.values.data() );
                writer.finalize();
            } );
            Json::Value out;
            out["output"] = output;
            out["width"] = window.width;
            out["height"] = window.height;
            out["gridNoData"] = window.gridNoData;
            out["provenance"] = window.provenanceJson();
            out["report"] = report.toJson();
            return io.finish( true, "data", out, 0 );
                }
                catch ( const sicnu::geo::GeoError &error )
                {
                    return io.finish( false, "data", error.toJson(),
                                      exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ),
                                      {}, error.what() );
                }
            }
        }
        // Data Fabric 8.0: bounded remote-identity probe/revalidate. Offline
        // or weak identities are honest outcomes (exit stays 0 with the
        // state in the payload) — only caller-contract violations fail.
        // 11.0: offline mirror surfaces — the mirrorChunks/resolve path
        // becomes operable from the shell (D-1103 surface parity).
        //   data mirror materialize <spec.json> -o <dir> [--max-bytes N]
        //   data mirror stats <dir>
        if ( sub == "mirror" )
        {
            const QString sub2 = stdPath.c_str();
            if ( sub2 == "stats" )
            {
                if ( const int refused = rejectUnknownCliFlag( args, io, "data",
                                                               "mirror stats <dir>" ) )
                    return refused;
                if ( args.isEmpty() )
                    return io.finish( false, "data", {},
                                      exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ),
                                      {}, "data mirror stats needs a mirror directory" );
                const std::string mirrorDir = args.takeFirst().toStdString();
                Json::Value out = sicnu::geo::mirrorStatsJson( mirrorDir );
                return io.finish( true, "data", out, 0 );
            }
            if ( sub2 == "materialize" )
            {
                if ( args.isEmpty() )
                    return io.finish( false, "data", {},
                                      exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ),
                                      {}, "data mirror materialize needs a spec JSON path" );
                const std::string specPath = args.takeFirst().toStdString();
                std::string specText;
                if ( !cliReadFileUtf8( specPath, specText ) )
                    return io.finish( false, "data", {},
                                      exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ),
                                      {}, "cannot read mirror spec: " + specPath );
                Json::Value spec;
                {
                    // #2759: bounded parse — depth pin + byte cap.
                    std::string errors;
                    if ( !sicnu::jsonio::parseBounded( specText, spec, &errors, 128, 64 * 1024 * 1024 ) )
                        return io.finish( false, "data", {},
                                          exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ),
                                          {}, "invalid mirror spec JSON: " + errors );
                }
                std::string mirrorDir;
                std::uint64_t maxBytes = 0;
                bool maxBytesParsed = true;
                // swarm-review WFC-3: consume the known flags as they are
                // parsed (the old read-only scan left them in args, and its
                // `i + 1 < size` bound never visited a trailing one) so the
                // shared gate below sees only real leftovers. A missing value
                // is a typed refusal, never a swallowed token.
                for ( int i = 0; i < args.size(); ++i )
                {
                    if ( args[i] == QStringLiteral( "-o" ) || args[i] == QStringLiteral( "--output" ) )
                    {
                        if ( i + 1 >= args.size() || args[i + 1].startsWith( QStringLiteral( "--" ) ) )
                            return io.finish( false, "data", {},
                                              exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ),
                                              {}, "data mirror materialize needs -o <mirror dir>" );
                        mirrorDir = args[i + 1].toStdString();
                        args.removeAt( i );
                        args.removeAt( i );
                        --i;
                    }
                    else if ( args[i] == QStringLiteral( "--max-bytes" ) )
                    {
                        if ( i + 1 >= args.size() || args[i + 1].startsWith( QStringLiteral( "--" ) ) )
                            return io.finish( false, "data", {},
                                              exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ),
                                              {}, "--max-bytes needs a value" );
                        maxBytes = args[i + 1].toULongLong( &maxBytesParsed );
                        if ( !maxBytesParsed )
                            return io.finish( false, "data", {},
                                              exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ),
                                              {}, "--max-bytes needs an integer" );
                        args.removeAt( i );
                        args.removeAt( i );
                        --i;
                    }
                }
                // R2 P3-1: consume the egress flag BEFORE the unknown-flag
                // gate — every sibling surface (cache/cube/identity) does the
                // same; taking it inside the try left an in-process
                // commandData caller passing the flag per-command refused by
                // the gate (the shipped binary strips it process-wide in
                // main_cli, so only the library contract was inconsistent).
                const bool mirrorAllowPrivateNetwork = cliTakeAllowPrivateNetwork( args );
                if ( const int refused = rejectUnknownCliFlag(
                         args, io, "data", "mirror materialize <spec.json> -o <dir> [--max-bytes N] [--allow-private-network]" ) )
                    return refused;
                if ( mirrorDir.empty() )
                    return io.finish( false, "data", {},
                                      exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ),
                                      {}, "data mirror materialize needs -o <mirror dir>" );
                try
                {
                    // R28-T02 WP06 (R1 P2-1): mirror reads remote assets through
                    // fabricCachedPath — install the guarded cache with the
                    // same RAII discipline as prefetch/cube so remote COG
                    // mirrors stay operable (guarded, never raw).
                    struct MirrorCacheGuard
                    {
                        ~MirrorCacheGuard() { sicnu::geo::RemoteRangeCache::uninstall(); }
                    } mirrorCacheGuard;
                    sicnu::geo::RemoteRangeCache::install(
                        cliRangeCacheConfig( mirrorAllowPrivateNetwork ) );
                    sicnu::geo::FabricIntent intent = sicnu::geo::fabricIntentFromJson( spec );
                    sicnu::geo::CancelToken cancel;
                    // Same egress policy as the cache above: the planner's
                    // identity probes must block private addresses unless the
                    // operator passed --allow-private-network
                    // (F-S-cli-02-02).
                    sicnu::geo::FabricPlanOptions planOptions;
                    planOptions.blockPrivateNetworks = !mirrorAllowPrivateNetwork;
                    const sicnu::geo::FabricPlan plan = sicnu::geo::planFabric( intent, planOptions, cancel );
                    sicnu::geo::MirrorOptions options;
                    options.mirrorDirectory = mirrorDir;
                    options.maxBytes = maxBytes;
                    const sicnu::geo::MirrorReport report =
                      sicnu::geo::mirrorChunks( plan, options, cancel );
                    Json::Value out = report.toJson();
                    out["mirror"] = mirrorDir;
                    return io.finish( true, "data", out, 0 );
                }
                catch ( const sicnu::geo::GeoError &error )
                {
                    return io.finish( false, "data", error.toJson(),
                                      exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ),
                                      {}, error.what() );
                }
            }
            return usageError( io, "data", "usage: data mirror materialize|stats …" );
        }
        if ( sub == "identity" )
        {
            sicnu::geo::RemoteValidatorOptions identityOptions;
            identityOptions.blockPrivateNetworks = !cliTakeAllowPrivateNetwork( args );
            const bool revalidate = takeFlag( args, "--revalidate" );
            // swarm-review WFC-3: identity takes only the two flags consumed
            // above; a `--`-shaped leftover is a typo, not a silent modifier.
            if ( const int refused = rejectUnknownCliFlag(
                     args, io, "data", "identity <url> [--allow-private-network] [--revalidate]" ) )
                return refused;
            Json::Value out;
            sicnu::geo::RemoteSourceValidator validator = sicnu::geo::RemoteSourceValidator::probe( stdPath, identityOptions );
            out["identity"] = validator.identity().toJson();
            // Single probe: derive provability from the identity above
            // (remoteIdentityToken(url) would probe a second time).
            out["token_provable"] =
                !sicnu::geo::remoteIdentityTokenFromIdentity( stdPath, validator.identity() ).empty();
            if ( revalidate )
            {
                const sicnu::geo::RevalidationResult result = validator.revalidate( identityOptions );
                out["revalidation"] = result.toJson();
            }
            return io.finish( true, "data", out, 0 );
        }
        // Data Fabric 8.0: a bounded through-the-cache read proving byte
        // accounting on a remote source (config in the payload, nothing
        // persisted). Reads at most --bytes (default 1 MiB) through
        // /vsirangecache/ and reports the cache telemetry delta.
        if ( sub == "cache" )
        {
            std::uint64_t readBytes = 1024 * 1024;
            const bool allowPrivateNetwork = cliTakeAllowPrivateNetwork( args );
            // swarm-review WFC-3: visit EVERY token (the old `i + 1 < size`
            // bound never saw a trailing --bytes) and refuse a value that is
            // itself a flag before the shared gate runs.
            for ( int i = 0; i < args.size(); ++i )
            {
                if ( args[i] != QStringLiteral( "--bytes" ) )
                    continue;
                if ( i + 1 >= args.size() || args[i + 1].startsWith( QStringLiteral( "--" ) ) )
                    return io.finish( false, "data", {},
                                      exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ),
                                      {}, "--bytes needs a value (1..67108864)" );
                bool parsed = false;
                const std::uint64_t value = args[i + 1].toULongLong( &parsed );
                if ( !parsed || value == 0 || value > 64ull * 1024 * 1024 )
                    return io.finish( false, "data", {},
                                      exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ),
                                      {}, "--bytes requires 1..67108864" );
                readBytes = value;
                args.removeAt( i );
                args.removeAt( i );
                break;
            }
            // swarm-review WFC-3: same gate as the other data branches.
            if ( const int refused = rejectUnknownCliFlag(
                     args, io, "data", "cache <url> [--bytes N] [--allow-private-network]" ) )
                return refused;
            // RAII: the installed cache must come down on every exit path.
            struct CacheGuard
            {
                ~CacheGuard() { sicnu::geo::RemoteRangeCache::uninstall(); }
            } cacheGuard;
            // Default bounded config with the private-network guard on (T11).
            sicnu::geo::RemoteRangeCache::install( cliRangeCacheConfig( allowPrivateNetwork ) );
            Json::Value out;
            // Report the REDACTED display form — a signed URL passed on the
            // command line must not be echoed verbatim into logs/output.
            out["cached_path"] = sicnu::geo::ResourceUri::parse( stdPath ).display();
            out["requested_bytes"] = static_cast<Json::UInt64>( readBytes );
            out["config"] = sicnu::geo::RemoteRangeCache::currentConfig().toJson();
            const Json::Value before = sicnu::geo::RemoteRangeCache::telemetryJson();
            VSILFILE *handle = VSIFOpenL( sicnu::geo::RemoteRangeCache::cachedPath( stdPath ).c_str(), "rb" );
            if ( handle == nullptr )
            {
                return io.finish( false, "data", {}, exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ),
                                  {}, "cannot open remote source through the range cache: " +
                                          sicnu::geo::ResourceUri::parse( stdPath ).display() );
            }
            std::vector<char> buffer( static_cast<std::size_t>( readBytes ) );
            const size_t got = VSIFReadL( buffer.data(), 1, buffer.size(), handle );
            VSIFCloseL( handle );
            const Json::Value after = sicnu::geo::RemoteRangeCache::telemetryJson();
            out["bytes_read"] = static_cast<Json::UInt64>( got );
            out["telemetry_delta"]["bytes_served"] =
                Json::Value( after["bytes_served"].asUInt64() - before["bytes_served"].asUInt64() );
            out["telemetry_delta"]["bytes_fetched"] =
                Json::Value( after["bytes_fetched"].asUInt64() - before["bytes_fetched"].asUInt64() );
            out["telemetry_delta"]["coalesced_fetches"] =
                Json::Value( after["coalesced_fetches"].asUInt64() - before["coalesced_fetches"].asUInt64() );
            return io.finish( true, "data", out, 0 );
        }
    }
    catch ( const sicnu::geo::GeoError &error )
    {
        return io.finish( false, "data", error.toJson(),
                          exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ),
                          {}, error.what() );
    }
    const CliErrorDetails dataDetails {
        .exitCode = exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ),
        .expected = "inspect|doctor|probe|capabilities|product|plan|stac|identity|cache|"
                    "cube|mirror|<url>",
        .actual = sub.toStdString() };
    return io.finish( false, "data", {}, exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ),
                      {}, "unknown data subcommand: " + sub.toStdString(), &dataDetails );
}

int commandDataProviders( QStringList args, const CliIO &io )
{
    extractGlobalFlags( args );
    const auto providers = sicnu::plugins::DataProviderRegistry::instance().providers();
    Json::Value list( Json::arrayValue );
    for ( const auto &provider : providers )
    {
        Json::Value entry( Json::objectValue );
        entry["id"] = provider.providerId;
        entry["plugin"] = provider.pluginId;
        entry["display_name"] = provider.displayName;
        entry["description"] = provider.description;
        Json::Value schemes( Json::arrayValue );
        for ( const std::string &scheme : provider.schemes )
            schemes.append( scheme );
        entry["schemes"] = schemes;
        list.append( entry );
    }
    return io.finish( true, "data-providers", list, 0 );
}

int commandCatalogExport( QStringList args, const CliIO &io )
{
    extractGlobalFlags( args );
    if ( args.isEmpty() )
    {
        return usageError( io, "catalog", "usage: catalog export <dir>" );
    }
    const QString outDir = args.takeFirst();
    // #1597: export takes the output directory and nothing else.
    if ( const int refused = rejectUnknownCliFlag( args, io, "catalog", "export <dir>" ) )
        return refused;
    const auto descriptors = processing::AtomicAlgorithmRegistry::instance().listDescriptors();
    std::string error;
    const int written = sicnu::processing::AlgorithmMetaStore::exportCatalog(
        outDir.toStdString(), descriptors, &error );
    if ( written < 0 )
    {
        // Typed-exit-code parity: the export step failed at run time
        // (uncreatable directory / short write) — not a bare GenericError(1).
        return io.finish( false, "catalog", {},
                          exprs_ns::exitCodeValue( exprs_ns::ExitCode::ExecutionFailure ), {},
                          "failed to export catalog: " + error );
    }
    Json::Value data( Json::objectValue );
    data["written"] = written;
    data["directory"] = outDir.toStdString();
    return io.finish( true, "catalog", data, 0 );
}

} // namespace

namespace sicnu::cli {

void setAllowPrivateNetwork( bool allow )
{
    g_cliAllowPrivateNetwork = allow;
}

// cliIsInterrupted() is defined in rs_pipeline_runner.cpp (#455) alongside
// the g_cliInterrupted flag; declared in cli_commands.h.

void CliIO::reportProgress( int stepIndex, int totalSteps, double stepProgress,
                            const std::string &message ) const
{
    if ( quiet )
        return;
    const int percent = static_cast<int>( stepProgress * 100.0 );
    if ( progressJson || json || jsonLines )
    {
        Json::Value record( Json::objectValue );
        record["type"] = "progress";
        record["step"] = stepIndex;
        record["steps"] = totalSteps;
        record["percent"] = percent;
        record["message"] = message;
        Json::StreamWriterBuilder builder;
        builder["indentation"] = "";
        std::cerr << Json::writeString( builder, record ) << "\n";
        return;
    }
    std::cerr << "[Step " << stepIndex << "/" << totalSteps << " " << percent << "%] " << message
              << "\n";
}

void CliIO::reportLog( const std::string &level, const std::string &message ) const
{
    if ( quiet )
        return;
    if ( json || jsonLines || progressJson )
    {
        Json::Value record( Json::objectValue );
        record["type"] = "log";
        record["level"] = level;
        record["message"] = message;
        Json::StreamWriterBuilder builder;
        builder["indentation"] = "";
        std::cerr << Json::writeString( builder, record ) << "\n";
        return;
    }
    std::cerr << "[" << level << "] " << message << "\n";
}

int CliIO::finish( bool ok, const std::string &command, Json::Value data, int exitCode,
                   const Json::Value &diagnostics, const std::string &errorMessage,
                   const CliErrorDetails *errorDetails ) const
{
    if ( json || jsonLines )
    {
        Json::Value envelope( Json::objectValue );
        envelope["ok"] = ok;
        envelope["command"] = command;
        if ( !errorMessage.empty() )
            envelope["error"] = errorMessage;
        envelope["data"] = data;
        if ( !diagnostics.isNull() )
            envelope["diagnostics"] = diagnostics;
        if ( errorDetails )
            envelope["error_details"] = errorDetails->toJson();
        envelope["api_version"] = std::string( EXP_RS_PLUGIN_API_VERSION );
        Json::StreamWriterBuilder builder;
        builder["indentation"] = "";
        std::cout << Json::writeString( builder, envelope ) << "\n";
    }
    else if ( !ok && !errorMessage.empty() )
    {
        if ( !errorDetails )
        {
            std::cerr << errorMessage << "\n";
        }
        else
        {
            // One structured stderr line: code + reason + optional
            // expected/actual/hint segments (the four-tuple).
            std::string line = "[" + errorDetails->codeToken() + "] " + errorMessage;
            if ( !errorDetails->expected.empty() )
                line += "; expected: " + errorDetails->expected;
            if ( !errorDetails->actual.empty() )
                line += "; actual: " + errorDetails->actual;
            if ( !errorDetails->hint.empty() )
                line += "; hint: " + errorDetails->hint;
            std::cerr << line << "\n";
        }
    }
    return exitCode;
}

bool isCliCommand( const QString &firstArg )
{
    static const QStringList kCommands = { "algorithms", "run", "pipeline", "workflow", "plugin",
                                           "models",    "catalog", "project",  "data",
                                           "data-providers",
                                           // Foundation 5.0/7.0 dataset-experiment surface.
                                           "dataset", "experiment", "reproduce",
                                           // D4 teaching auto-grader (ADR 0150).
                                           "lab",
                                           // Deployment 11.0 (F19): first-run env self-check.
                                           "env-doctor",
                                           // Phase-2 WP B: batch data doctor.
                                           "data-doctor",
                                           // Surface-11: union discovery + batch manifests.
                                           "tools", "batch",
                                           // RS14-01: read-only scientific asset passport.
                                           "passport",
                                           // Agent ops driver (run/resume/cancel/status/
                                           // export over OperationsCoordinator).
                                           "session",
                                           // Outputs management (GOAL 05): generated
                                           // outputs list/export/verify/purge.
                                           "outputs",
                                           // Run history center (GOAL 04 WP-C):
                                           // read-only list/show over the
                                           // persisted run records.
                                           "history",
                                           // GOAL 02 WP-B: one-shot support bundle.
                                           "doctor" };
    return kCommands.contains( firstArg );
}

/// The original dispatch chain; dispatchCliCommand wraps it in the outermost
/// exception boundary (Track 14 WP-F).
int dispatchCliCommandImpl( const QStringList &arguments, const CliIO &io );

int dispatchCliCommand( const QStringList &arguments, const CliIO &io )
{
    // Track 14 (WP-F): the dispatch layer is the outermost exception boundary
    // of every CLI 3.0 command. main() has no try/catch, so before this
    // boundary an exception escaping a subcommand TU ran to std::terminate —
    // a crash (SIGABRT) with zero structured output. Now it leaves through
    // the published contract: the four-tuple on stderr / error_details in the
    // envelope, exit code ExecutionFailure(3) — never a silent 0, never a
    // terminate().
    try
    {
        return dispatchCliCommandImpl( arguments, io );
    }
    catch ( const sicnu::operators::RSOperatorError &error )
    {
        const bool cancelled = error.code() == sicnu::operators::ErrorCode::Cancelled;
        Json::Value details( Json::objectValue );
        details["code"] = sicnu::operators::errorCodeToString( error.code() );
        details["message"] = error.message();
        const CliErrorDetails errorDetails {
            .exitCode = exprs_ns::exitCodeValue( cancelled ? exprs_ns::ExitCode::Cancelled
                                                           : exprs_ns::ExitCode::ExecutionFailure ),
            .hint = "re-run with --json for the full diagnostics payload" };
        return io.finish( false, arguments.value( 0 ).toStdString(), details,
                          errorDetails.exitCode, error.toJson(), error.message(),
                          &errorDetails );
    }
    catch ( const std::exception &exception )
    {
        const CliErrorDetails errorDetails {
            .exitCode = exprs_ns::exitCodeValue( exprs_ns::ExitCode::ExecutionFailure ),
            .hint = "re-run with --json for the full diagnostics payload" };
        return io.finish( false, arguments.value( 0 ).toStdString(), {},
                          errorDetails.exitCode, {}, std::string( "uncaught exception: " ) + exception.what(),
                          &errorDetails );
    }
    catch ( ... )
    {
        const CliErrorDetails errorDetails {
            .exitCode = exprs_ns::exitCodeValue( exprs_ns::ExitCode::ExecutionFailure ),
            .hint = "re-run with --json for the full diagnostics payload" };
        return io.finish( false, arguments.value( 0 ).toStdString(), {},
                          errorDetails.exitCode, {}, "uncaught non-standard exception",
                          &errorDetails );
    }
}

int dispatchCliCommandImpl( const QStringList &arguments, const CliIO &io )
{
    if ( arguments.isEmpty() )
        return exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput );

    QStringList args = arguments;
    const QString command = args.takeFirst();

    if ( command == "algorithms" )
        return commandAlgorithms( std::move( args ), io );
    if ( command == "run" )
        return commandRun( std::move( args ), io );
    if ( command == "pipeline" )
        return commandPipeline( std::move( args ), io );
    if ( command == "workflow" )
        return commandWorkflow( std::move( args ), io );
    if ( command == "plugin" )
        return commandPlugin( std::move( args ), io );
    if ( command == "models" )
        return commandModels( std::move( args ), io );
    if ( command == "project" )
        return commandProject( std::move( args ), io );
    if ( command == "data" )
        return commandData( std::move( args ), io );
    if ( command == "data-providers" )
        return commandDataProviders( std::move( args ), io );
    if ( command == "dataset" )
        return commandDataset( std::move( args ), io );
    if ( command == "experiment" )
        return commandExperiment( std::move( args ), io );
    if ( command == "reproduce" )
        return commandReproduce( std::move( args ), io );
    if ( command == "lab" )
        return commandLab( std::move( args ), io );
    if ( command == "env-doctor" )
        return commandEnvDoctor( std::move( args ), io );
    if ( command == "data-doctor" )
        return commandDataDoctor( std::move( args ), io );
    // GOAL 02 WP-B: doctor bundle --out <zip>.
    if ( command == "doctor" )
        return commandDoctor( std::move( args ), io );
    if ( command == "tools" )
        return commandTools( std::move( args ), io );
    if ( command == "passport" )
        return sicnu::cli::commandPassport( std::move( args ), io );
    if ( command == "batch" )
        return commandBatch( std::move( args ), io );
    if ( command == "session" )
        return sicnu::cli::commandAgentSession( std::move( args ), io,
                                                sicnu::cli::defaultCliAgentOpsDriver() );
    if ( command == "outputs" )
    {
        // Outputs management (GOAL 05): list/export/verify/purge over the
        // governed project seam.
        const QString sub = args.isEmpty() ? QString() : args.takeFirst();
        // Outputs crypto vault (GOAL 04 WP-B wiring follow-up): the
        // password-protected pack/unpack pair routes to its own family
        // dispatcher; the password comes from SICNU_EXPORT_VAULT_PASSWORD
        // or an echo-disabled prompt — never from argv.
        if ( sub == QLatin1String( "pack" ) || sub == QLatin1String( "unpack" ) )
            return sicnu::cli::commandOutputsCrypto( sub, std::move( args ), io );
        return sicnu::cli::commandOutputs( sub, std::move( args ), io );
    }
    if ( command == "history" )
    {
        // Run history center (GOAL 04 WP C): read-only list/show over the
        // persisted sicnu.run-record/1 store.
        const QString sub = args.isEmpty() ? QString() : args.takeFirst();
        // GOAL 05 WP B wiring follow-up: the export/prune verbs route to
        // their own entry points; list/show stay on the family dispatcher.
        if ( sub == QLatin1String( "export" ) )
            return sicnu::cli::commandHistoryExport( std::move( args ), io );
        if ( sub == QLatin1String( "prune" ) )
            return sicnu::cli::commandHistoryPrune( std::move( args ), io );
        return sicnu::cli::commandHistory( sub, std::move( args ), io );
    }
    if ( command == "catalog" )
    {
        // catalog export <dir> — the legacy --export-catalog surface.
        const QString sub = args.isEmpty() ? "export" : args.takeFirst();
        if ( sub != "export" || args.isEmpty() )
            return usageError( io, "catalog", "usage: catalog export <dir>" );
        return commandCatalogExport( args, io );
    }
    return exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput );
}

} // namespace sicnu::cli
