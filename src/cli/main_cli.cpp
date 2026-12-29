#include "rs_pipeline_runner.h"
#include "agent/cartography/cartography_operators.h"
#include "cli_commands.h"
#include "help_cli_projections.h"
#include "sdk/exprs/exit_codes.h"

#include "data/offline_mode.h"
#include "geospatial/remote/process_network_policy.h"

#include "operators/framework/rs_operator_registry.h"
#include "data/raster/gdal_dataset_wrapper.h"
#include "processing/framework/algorithm_engine.h"
#include "processing/framework/atomic_algorithm_registry.h"
#include "jobs/job_engine.h"
#include "processing/framework/task_center.h"
#include "python/isolated/python_plugin_host.h"
#include "data/data_manager.h"
#include "data/execution_fingerprint.h"
#include "data/execution_identity_bridge.h"
#include "workflow/workflow_run_coordinator.h"
#include "workflow/workflow_checkpoint.h"
#include "workflow/workflow_run_lock.h"
#include "processing/framework/algorithm_meta_store.h"
#include "processing/framework/algorithm_descriptor_validator.h"
#include "exprs/plugin_registry.h"
#include "plugins/framework/plugin_runtime_host.h"

#include <QCoreApplication>

#ifdef Q_OS_WIN
#  include <windows.h>
#endif
#include <QCommandLineParser>
#include <QDebug>
#include <QFileInfo>

#include <csignal>
#include <iostream>
#include <memory>

#include <qgsapplication.h>
#include "operators/framework/runtime_paths.h" // install prefix (sunk; was app/app_paths.h)

using namespace sicnu::cli;
namespace operators = sicnu::operators;

// g_cliInterrupted / cliIsInterrupted are defined in rs_pipeline_runner.cpp
// so targets that link the runner without the CLI main() still resolve them (#455).
namespace sicnu::cli {
extern volatile sig_atomic_t g_cliInterrupted;
} // namespace sicnu::cli

namespace {
void handleSignal( int )
{
    sicnu::cli::g_cliInterrupted = 1;
}

struct ShutdownGuard {
    ~ShutdownGuard() {
        // Drain the executor pools FIRST — a worker may still be running
        // plugin code. Then unload plugin binaries while every host-side
        // registry is alive (contributions revoked, then dlclose).
        sicnu::TaskCenter::instance().shutdown();
        sicnu::jobs::JobEngine::instance().shutdown();
        exprs::PluginRegistry::instance().unloadAll();
        QgsApplication::exitQgis();
    }
};
}

int main(int argc, char *argv[])
{
#ifdef Q_OS_WIN
    // Qt otherwise opens a modal message box when the CLI has no console
    // or redirected stream, leaving unattended callers waiting for a click.
    qputenv( "QT_COMMAND_LINE_PARSER_NO_GUI_MESSAGE_BOXES", "1" );
    // #1186: UTF-8 console so non-ASCII paths/names are not OEM-garbled.
    SetConsoleOutputCP( CP_UTF8 );
    SetConsoleCP( CP_UTF8 );
#endif
    std::signal( SIGINT, handleSignal );
    std::signal( SIGTERM, handleSignal );

    // Track 14: QgsApplication derives QApplication, whose platform
    // integration consumes `-name/--name <value>` (the classic X11
    // application-name option) out of argv DURING construction — before any
    // of our code runs. dataset/experiment `--name <x>` therefore never
    // reached the command layer: master's `dataset create --name x` failed
    // with "--name is required" on every invocation. Route from a snapshot
    // of the user's argv taken before the Qt constructor runs.
    QStringList originalArguments;
    originalArguments.reserve( argc );
    for ( int i = 0; i < argc; ++i )
        originalArguments << QString::fromLocal8Bit( argv[i] );

    // R21-C (R1-P1-1): the same argv-collision class as the --name case
    // above, but fatal. Qt's own parser consumes `-platform/--platform
    // <value>` during QGuiApplication construction and ABORTS the process
    // when the value is not a loadable platform plugin — `data catalog
    // search --platform sentinel-2` died with exit 134 and no envelope at
    // all, while `--platform offscreen` was silently swallowed (the value
    // doubled as the catalog filter). The command layer routes from
    // originalArguments, so the token is removed from the QT VIEW only:
    // Qt falls back to its default platform (or QT_QPA_PLATFORM, which the
    // headless harness sets) and the CLI still parses the flag.
    for ( int i = 1; i < argc; ++i )
    {
        const QString token = QString::fromLocal8Bit( argv[i] );
        const bool attachedForm = token.startsWith( QLatin1String( "-platform=" ) )
                                  || token.startsWith( QLatin1String( "--platform=" ) );
        if ( !attachedForm && token != QLatin1String( "-platform" )
             && token != QLatin1String( "--platform" ) )
            continue;
        const int removeCount = ( !attachedForm && i + 1 < argc ) ? 2 : 1;
        for ( int j = i; j + removeCount < argc; ++j )
            argv[j] = argv[j + removeCount];
        argc -= removeCount;
        argv[argc] = nullptr;
        --i; // re-examine the token shifted into position i
    }

    QgsApplication app(argc, argv, false);
    app.setApplicationName("sicnu_geo_rs_cli");
    QCoreApplication::setApplicationVersion("0.9.2-dev");

    // Data Fabric 8.0: remote inputs participate in execution-cache identity
    // (fail-closed geospatial remote-identity resolver).
    sicnu::data::installGeospatialInputIdentityResolver();

    QCommandLineParser parser;
    parser.setApplicationDescription(
        "SICNU GEO RS — headless pipeline executor (TaskCenter).\n"
        "Runs a JSON-defined DAG of algorithm steps without GUI via TaskCenter.");
    parser.addHelpOption();
    parser.addVersionOption();

    const QCommandLineOption pipelineOption(
        QStringList() << "p" << "pipeline",
        "Path to pipeline JSON file.",
        "file");
    parser.addOption(pipelineOption);

    const QCommandLineOption listOption(
        QStringList() << "l" << "list",
        "List all registered operators and exit.");
    parser.addOption(listOption);

    const QCommandLineOption schemaOption(
        QStringList() << "s" << "schema",
        "Print JSON Schema for a specific operator and exit.",
        "operator");
    parser.addOption(schemaOption);

    const QCommandLineOption pythonPluginOption(
        QStringList() << "python-plugin",
        "Load the Python plugin directory before running the pipeline (repeatable).",
        "dir");
    parser.addOption(pythonPluginOption);

    const QCommandLineOption listRunsOption(
        QStringList() << "list-runs",
        "List checkpointed workflow runs (id, state, steps) and exit. Runs left "
        "Running by a crashed process are shown as interrupted.");
    parser.addOption(listRunsOption);

    const QCommandLineOption resumeOption(
        QStringList() << "resume",
        "Resume a checkpointed run by id (see --list-runs): steps whose recorded "
        "output still exists are not re-executed.",
        "run_id");
    parser.addOption(resumeOption);

    // MLOps 9.0 opt-in scientific recording: pipelines (and resumes) are
    // recorded into an ExperimentStore through the workflow lifecycle.
    // Nothing records without --experiment-record.
    const QCommandLineOption experimentRecordOption(
        QStringList() << "experiment-record",
        "Record this run into the experiment store at <db_path> (created when "
        "missing). Pairs with --experiment-id/--experiment-name/--experiment-"
        "objective and the --pin-* identity flags.",
        "db_path");
    parser.addOption(experimentRecordOption);
    const QCommandLineOption experimentIdOption(
        QStringList() << "experiment-id",
        "Experiment id for --experiment-record (default: an id is generated).",
        "id");
    parser.addOption(experimentIdOption);
    const QCommandLineOption experimentNameOption(
        QStringList() << "experiment-name", "Experiment display name.", "name");
    parser.addOption(experimentNameOption);
    const QCommandLineOption experimentObjectiveOption(
        QStringList() << "experiment-objective",
        "Research question this experiment answers.", "text");
    parser.addOption(experimentObjectiveOption);
    const QCommandLineOption datasetDbOption(
        QStringList() << "dataset-db",
        "Dataset store path: enables verification of --pin-dataset-version.",
        "db_path");
    parser.addOption(datasetDbOption);
    const QCommandLineOption pinDatasetOption(
        QStringList() << "pin-dataset-version",
        "Identity pin: dataset version id used by this run.", "id");
    parser.addOption(pinDatasetOption);
    const QCommandLineOption pinSplitOption(
        QStringList() << "pin-split",
        "Identity pin: split manifest id used by this run.", "id");
    parser.addOption(pinSplitOption);
    const QCommandLineOption pinModelOption(
        QStringList() << "pin-model", "Identity pin: model catalog id.", "id");
    parser.addOption(pinModelOption);
    const QCommandLineOption pinModelDigestOption(
        QStringList() << "pin-model-digest", "Identity pin: model content digest.",
        "digest");
    parser.addOption(pinModelDigestOption);
    const QCommandLineOption pinSeedOption(
        QStringList() << "pin-seed", "Identity pin: run seed (hex or decimal).",
        "seed");
    parser.addOption(pinSeedOption);

    const QCommandLineOption noCacheOption(
        QStringList() << "no-execution-cache",
        "Disable the revision-aware execution cache for this run (it is enabled "
        "via SICNU_EXECUTION_CACHE=1). Re-executes every deterministic step.");
    parser.addOption(noCacheOption);

    // Offline classroom deployment (goal D7): refuses every remote input with
    // a typed error instead of attempting network I/O. Env twin: SICNU_OFFLINE.
    // Engaged before routing so both the legacy pipeline surface and the
    // CLI 3.0 subcommands honor it in one place.
    const QCommandLineOption offlineOption(
        QStringList() << "offline",
        "Offline mode: refuse all remote inputs (STAC, http(s)/cloud raster "
        "sources) without any network attempt. Zero startup network calls "
        "either way. Env twin: SICNU_OFFLINE=1.");
    parser.addOption(offlineOption);

    // R15-B (#1505 T11 / R4-03): private-network blocking is the process
    // default; this flag (any position, either routing mode) opts one run out.
    const QCommandLineOption allowPrivateNetworkOption(
        QStringList() << "allow-private-network",
        "Allow remote reads/probes of loopback, RFC 1918, CGNAT, link-local "
        "and metadata hosts (blocked by default).");
    parser.addOption(allowPrivateNetworkOption);

    const QCommandLineOption exportCatalogOption(
        QStringList() << "export-catalog",
        "Regenerate the algorithm catalog sidecars from the descriptor-resolved "
        "registry state (ADR 0122 / #707: descriptors are the single source of "
        "truth; shipped sidecars are generated artifacts, never hand-edited). "
        "Writes one <id>.json per algorithm into the given directory.",
        "dir");
    parser.addOption(exportCatalogOption);

    // Offline gate (goal D7): the flag (any position, either routing mode) or
    // SICNU_OFFLINE engages the process-wide refusal of remote inputs plus the
    // GDAL cloud-/vsi* deny. Engaged before routing so CLI 3.0 subcommands
    // (which parse their own flags) honor it without knowing it exists.
    QStringList routedArguments = originalArguments;
    const bool offlineFlag = routedArguments.removeAll( QStringLiteral( "--offline" ) ) > 0;
    if ( offlineFlag || sicnu::data::offline::enabledFromEnv() )
    {
        sicnu::data::offline::setEnabled( true );
        sicnu::data::offline::applyGdalNetworkDeny();
        // Export so child processes (sicnu_worker spawns) inherit the gate —
        // the flag itself cannot cross a process boundary.
        qputenv( "SICNU_OFFLINE", "1" );
        std::cerr << "offline mode enabled (--offline / SICNU_OFFLINE): "
                     "remote inputs will be refused\n";
    }

    // R15-B (#1505 T11 / R4-03): process-wide private-network policy, engaged
    // before routing like the offline gate. Covers our own transport
    // (httpFetch, range cache) and the GDAL-level paths (/vsicurl/,
    // CPLHTTPFetch). Exported so spawned workers engage it too.
    const bool allowPrivateNetwork =
        routedArguments.removeAll( QStringLiteral( "--allow-private-network" ) ) > 0;
    sicnu::cli::setAllowPrivateNetwork( allowPrivateNetwork );
    if ( allowPrivateNetwork )
    {
        qunsetenv( "SICNU_BLOCK_PRIVATE_NETWORKS" );
    }
    else
    {
        sicnu::geo::network_policy::engageProcessPrivateNetworkBlocking();
        qputenv( "SICNU_BLOCK_PRIVATE_NETWORKS", "1" );
    }

    // swarm-review WFC-7: --no-execution-cache used to be read only through
    // the legacy QCommandLineParser below (parser.process runs solely when
    // !commandMode), so under CLI 3.0 subcommands the flag was rejected as an
    // unknown flag (or silently ignored by the data family) — the main
    // surface could not disable the execution cache at all. Strip it from
    // argv before routing, like --offline, so both modes honor it in one
    // place; the parser still knows the option so --help documents it.
    const bool noExecutionCache =
        routedArguments.removeAll( QStringLiteral( "--no-execution-cache" ) ) > 0;
    if ( noExecutionCache )
    {
        sicnu::data::ExecutionResultCache::instance().setEnabled( false );
        // Export so the flag survives process boundaries and cannot be
        // re-enabled by ExecutionResultCache::instance()'s one-shot
        // SICNU_EXECUTION_CACHE bootstrap (it applies the env on first use,
        // which can happen after this line).
        qputenv( "SICNU_EXECUTION_CACHE", "0" );
    }

    // CLI 3.0 commands carry their own parsers and global flags (--json etc.);
    // the legacy parser below must not see them.
    const bool commandMode = routedArguments.size() > 1
                             && sicnu::cli::isCliCommand( routedArguments.at( 1 ) );
    // Unified Help 6.0 projections: handled before the legacy parser so a
    // --help-topic style query never trips pipeline argument validation.
    if ( int handled = sicnu::cli::runHelpProjections( app.arguments() ); handled >= 0 )
        return handled;

    if ( !commandMode )
        parser.process(app);

    ensureGdalInit();

    // Bootstrap QgsApplication on main thread before JobEngine workers can log
    // (issue #365: first QgsMessageLog from worker lazily constructs
    // QgsApplication::members() off main thread → Q_ASSERT → SIGABRT).
    QgsApplication::setPrefixPath(
        sicnu::processing::prefixPathForApplicationDir( QCoreApplication::applicationDirPath() ), true);
    QgsApplication::initQgis();

    // The shutdown guard is constructed only AFTER initQgis: its destructor
    // unconditionally called QgsApplication::exitQgis(), and on the early
    // return paths above (help projections, --list, --schema) that meant
    // tearing down a QGIS runtime that was never initialized (R1-cli-P3-12).
    // Nothing before this point starts TaskCenter/JobEngine/plugin work, so
    // no cleanup is owed on those paths.
    ShutdownGuard shutdownGuard;

    // Initialize AlgorithmEngine facade (registers providers and tool paths)
    sicnu::AlgorithmEngine::instance().initialize();

    // Workbench 10.0 (C-1): cartography compose/preflight/repair/export as
    // pipeline operators — headless pipelines can declare map-export steps.
    sicnu::agent::cartography::initCartographyOperators();

    // ADR 0062: bridge the unified registry to JobEngine so provider algorithms (gdal:/otb:/qgis:)
    // become executable when submitted as jobs.
    sicnu::jobs::JobEngine::instance().setFallbackExecutor(
        []( const sicnu::jobs::JobRequest &req, sicnu::operators::RSOperatorContext &ctx ) {
            const auto adapter = sicnu::processing::AtomicAlgorithmRegistry::instance().findAdapter( req.algorithmId );
            if ( !adapter )
                throw std::runtime_error( "Unknown algorithm: " + req.algorithmId );
            sicnu::processing::ProgressCallback progressBridge;
            progressBridge = [&ctx]( int percent, const std::string &message ) {
                ctx.reportProgress( percent / 100.0, message );
            };
            return adapter->execute( req.params, progressBridge,
                                     [&ctx]() { return ctx.isCancelled(); } );
        } );

    // ExpRS Developer Platform 3.0: bootstrap the plugin subsystem before any
    // command runs. Discovery is manifest-only (no dlopen), so this is cheap.
    {
        exprs::PluginRegistryOptions pluginOptions;
        pluginOptions.appDir = QCoreApplication::applicationDirPath().toStdString();
        pluginOptions.installDataDir =
            ( sicnu::processing::prefixPathForApplicationDir( QCoreApplication::applicationDirPath() )
              + "/share/exp-rs" ).toStdString();
        sicnu::plugins::PluginRuntimeHost::instance().bootstrap( pluginOptions );
    }

    // CLI 3.0 subcommand routing: `sicnu_geo_rs_cli <command> ...`.
    // routedArguments has the global --offline flag already stripped.
    const QStringList arguments = routedArguments;
    if ( arguments.size() > 1 && sicnu::cli::isCliCommand( arguments.at( 1 ) ) ) {
        sicnu::cli::CliIO io;
        io.json = arguments.contains("--json");
        io.jsonLines = arguments.contains("--json-lines");
        io.quiet = arguments.contains("--quiet");
        io.progressJson = arguments.contains("--progress-json");
        return sicnu::cli::dispatchCliCommand( arguments.mid(1), io );
    }

    // List operators
    if (parser.isSet(listOption)) {
        const auto names = operators::RSOperatorRegistry::instance().operatorNames();
        std::cout << "Registered operators (" << names.size() << "):\n";
        for (const auto& name : names) {
            std::cout << "  " << name << "\n";
        }
        return 0;
    }

    // Print operator schema
    if (parser.isSet(schemaOption)) {
        const std::string opName = parser.value(schemaOption).toStdString();
        auto op = operators::RSOperatorRegistry::instance().create(opName);
        if (!op) {
            std::cerr << "Unknown operator: " << opName << "\n";
            return 1;
        }
        Json::StreamWriterBuilder builder;
        builder["indentation"] = "  ";
        std::cout << Json::writeString(builder, op->schema()) << "\n";
        return 0;
    }

    // Regenerate the algorithm catalog sidecars from descriptors (#707).
    if (parser.isSet(exportCatalogOption)) {
        const QString outDir = parser.value(exportCatalogOption);
        const auto descriptors =
            sicnu::processing::AtomicAlgorithmRegistry::instance().listDescriptors();
        // Fail-closed: validation ERRORS used to print as "warning" and the
        // export went ahead anyway — the sidecar catalog on disk could then
        // contradict the registry contract it is supposed to certify. Error
        // severity refuses the export; the write happens only on a clean
        // catalog.
        bool catalogInvalid = false;
        const auto catReport = sicnu::processing::AlgorithmDescriptorValidator::validateCatalog(descriptors, false);
        if (!catReport.ok) {
            for (const auto &err : catReport.globalErrors) {
                std::cerr << "Catalog validation error: " << err << "\n";
                catalogInvalid = true;
            }
        }
        for (const auto &desc : descriptors) {
            const auto valReport = sicnu::processing::AlgorithmDescriptorValidator::validateDescriptor(desc, false);
            if (!valReport.ok) {
                for (const auto &issue : valReport.issues) {
                    if (issue.severity == sicnu::processing::ValidationIssue::Severity::Error) {
                        std::cerr << "Descriptor validation error [" << desc.id << "]: " << issue.message << "\n";
                        catalogInvalid = true;
                    }
                }
            }
        }
        if (catalogInvalid) {
            std::cerr << "Catalog export refused: validation errors above\n";
            return exprs::exitCodeValue(exprs::ExitCode::InvalidInput);
        }
        std::string error;
        const int written = sicnu::processing::AlgorithmMetaStore::exportCatalog(
            outDir.toStdString(), descriptors, &error );
        if (written < 0) {
            std::cerr << "Failed to export catalog: " << error << "\n";
            return 1;
        }
        std::cout << "Generated " << written << " catalog sidecars in "
                  << outDir.toStdString() << "\n";
        return 0;
    }

    // List checkpointed runs (--list-runs, #668): strictly READ-ONLY (#727).
    // A run being executed by a live process holds its run lock — it is
    // shown as running and its checkpoint is never rewritten to Interrupted
    // by a listing. A stale Running checkpoint (owner process gone, lock
    // free) is DISPLAYED as interrupted; the actual reconciliation to
    // Interrupted happens on the next recovery/resume pass, under the lock.
    if (parser.isSet(listRunsOption)) {
        const QString dir = sicnu::workflow::WorkflowRunCoordinator::instance().checkpointDirectory();
        std::cout << "Checkpointed runs in " << dir.toStdString() << ":\n";
        const QStringList checkpoints =
            sicnu::workflow::WorkflowCheckpointManager().listCheckpoints(dir);
        if (checkpoints.isEmpty()) {
            std::cout << "  (none)\n";
            return 0;
        }
        for (const QString &file : checkpoints) {
            QString loadError;
            auto run = sicnu::workflow::WorkflowCheckpointManager().loadCheckpoint(
                file, &loadError);
            if (!run) {
                std::cout << "  <un-readable checkpoint: "
                          << QFileInfo(file).fileName().toStdString() << " — "
                          << loadError.toStdString() << ">\n";
                continue;
            }
            const auto plans = run->stepPlans();
            int completed = 0;
            for (const auto &plan : plans)
                completed += (plan.status == "Completed") ? 1 : 0;
            std::string stateText = sicnu::workflow::workflowRunStateToString(run->state());
            const auto st = run->state();
            if (st == sicnu::workflow::WorkflowRunState::Running
                || st == sicnu::workflow::WorkflowRunState::Planning
                || st == sicnu::workflow::WorkflowRunState::WaitingResource
                || st == sicnu::workflow::WorkflowRunState::Cancelling) {
                const auto probe = sicnu::workflow::WorkflowRunLock::probeOwner(
                    sicnu::workflow::WorkflowRunLock::lockPathForRun(dir, run->runId()));
                if (probe.state == sicnu::workflow::WorkflowRunLock::OwnerProbe::State::LiveOwner) {
                    std::cout << "  " << run->runId() << "  state=" << stateText
                              << "  owner=pid " << probe.pid << " (alive)";
                } else {
                    // Stale: the owner is gone; resume/recovery reconciles
                    // this to Interrupted under the lock.
                    std::cout << "  " << run->runId() << "  state=interrupted"
                              << "  (stale — owner pid " << probe.pid
                              << " is gone; resume reconciles)";
                }
                std::cout << "  steps=" << plans.size() << " (completed " << completed
                          << ")  workflow=" << run->workflowId() << "\n";
                continue;
            }
            std::cout << "  " << run->runId() << "  state=" << stateText
                      << "  steps=" << plans.size() << " (completed " << completed
                      << ")  workflow=" << run->workflowId() << "\n";
        }
        return 0;
    }

    // Resume a checkpointed run (--resume <run_id>, #668 production surface).
    const QString resumeRunId = parser.value(resumeOption);
    if (!resumeRunId.isEmpty()) {
        auto progressCb = [](int stepIndex, int totalSteps, double stepProgress,
                             const std::string& message) {
            const int percent = static_cast<int>(stepProgress * 100.0);
            std::cout << "[Step " << (stepIndex + 1) << "/" << totalSteps
                      << " " << percent << "%] " << message << "\n";
        };
        auto logCb = [](const std::string& level, const std::string& message) {
            std::cout << "[" << level << "] " << message << "\n";
        };
        RsPipelineRunner runner(progressCb, logCb);
        if (parser.isSet(experimentRecordOption)) {
            RsPipelineRunner::RecordingOptions recording;
            recording.enabled = true;
            recording.experimentDbPath = parser.value(experimentRecordOption).toStdString();
            recording.experimentId = parser.value(experimentIdOption).toStdString();
            recording.experimentName = parser.value(experimentNameOption).toStdString();
            recording.objective = parser.value(experimentObjectiveOption).toStdString();
            recording.datasetDbPath = parser.value(datasetDbOption).toStdString();
            recording.datasetVersionId = parser.value(pinDatasetOption).toStdString();
            recording.splitManifestId = parser.value(pinSplitOption).toStdString();
            recording.modelId = parser.value(pinModelOption).toStdString();
            recording.modelDigest = parser.value(pinModelDigestOption).toStdString();
            if (parser.isSet(pinSeedOption)) {
                const QString seedText = parser.value(pinSeedOption);
                bool ok = false;
                const quint64 seed = seedText.startsWith(QStringLiteral("0x"))
                                         ? seedText.toULongLong(&ok, 16)
                                         : seedText.toULongLong(&ok, 10);
                if (!ok) {
                    std::cerr << "Invalid --pin-seed value: "
                              << seedText.toStdString() << "\n";
                    return 1;
                }
                recording.seed = seed;
                recording.hasSeed = true;
            }
            runner.setRecordingOptions(recording);
        }
        // --python-plugin applies to resume exactly as to a fresh run: the
        // checkpointed pipeline can reference python: operators, and the
        // resume path used to skip directory registration entirely, so the
        // run failed with "unknown operator" even when the user passed the
        // same plugin flags as the original invocation.
        for (const QString& dir : parser.values(pythonPluginOption)) {
            std::string error;
            if (!runner.addPythonPluginDirectory(dir.toStdString(), &error)) {
                std::cerr << "Invalid Python plugin directory: " << error << "\n";
                return 1;
            }
        }
        const auto result = runner.resumeRun(resumeRunId.toStdString());
        if (!result.success) {
            std::cerr << "Resume failed: " << result.errorMessage << "\n";
            // #1798: the machine-readable exit-code contract — malformed or
            // unreadable INPUT is InvalidInput(6), not the generic 1.
            // F-S-cli-04-01: a SIGINT/SIGTERM interruption is cancellation
            // (exit 4), not the generic failure 1.
            if (sicnu::cli::g_cliInterrupted)
                return exprs::exitCodeValue(exprs::ExitCode::Cancelled);
            return result.invalidInput
                       ? exprs::exitCodeValue(exprs::ExitCode::InvalidInput)
                       : 1;
        }
        std::cout << "Resumed run succeeded (" << result.steps.size() << " steps)\n";
        return 0;
    }

    // Run pipeline
    const QString pipelinePath = parser.value(pipelineOption);
    if (pipelinePath.isEmpty()) {
        std::cerr << "No pipeline specified. Use --pipeline <file.json>\n";
        parser.showHelp(1);
    }

    auto progressCb = [](int stepIndex, int totalSteps, double stepProgress,
                         const std::string& message) {
        const int percent = static_cast<int>(stepProgress * 100.0);
        std::cout << "[Step " << (stepIndex + 1) << "/" << totalSteps
                  << " " << percent << "%] " << message << "\n";
    };

    auto logCb = [](const std::string& level, const std::string& message) {
        std::cout << "[" << level << "] " << message << "\n";
    };

    RsPipelineRunner runner(progressCb, logCb);
    for (const QString& dir : parser.values(pythonPluginOption)) {
        std::string error;
        if (!runner.addPythonPluginDirectory(dir.toStdString(), &error)) {
            std::cerr << "Invalid Python plugin directory: " << error << "\n";
            return 1;
        }
    }
    if (parser.isSet(experimentRecordOption)) {
        RsPipelineRunner::RecordingOptions recording;
        recording.enabled = true;
        recording.experimentDbPath = parser.value(experimentRecordOption).toStdString();
        recording.experimentId = parser.value(experimentIdOption).toStdString();
        recording.experimentName = parser.value(experimentNameOption).toStdString();
        recording.objective = parser.value(experimentObjectiveOption).toStdString();
        recording.datasetDbPath = parser.value(datasetDbOption).toStdString();
        recording.datasetVersionId = parser.value(pinDatasetOption).toStdString();
        recording.splitManifestId = parser.value(pinSplitOption).toStdString();
        recording.modelId = parser.value(pinModelOption).toStdString();
        recording.modelDigest = parser.value(pinModelDigestOption).toStdString();
        if (parser.isSet(pinSeedOption)) {
            const QString seedText = parser.value(pinSeedOption);
            bool ok = false;
            const quint64 seed = seedText.startsWith(QStringLiteral("0x"))
                                     ? seedText.toULongLong(&ok, 16)
                                     : seedText.toULongLong(&ok, 10);
            if (!ok) {
                std::cerr << "Invalid --pin-seed value: " << seedText.toStdString() << "\n";
                return 1;
            }
            recording.seed = seed;
            recording.hasSeed = true;
        }
        runner.setRecordingOptions(recording);
    }

    const auto result = runner.runFromFile(pipelinePath.toStdString());

    if (!result.success) {
        std::cerr << "Pipeline failed: " << result.errorMessage << "\n";
        // #1798 (SPP-6): malformed/unreadable pipeline input terminates with
        // the typed invalid_input code (6), never a std::terminate (134)
        // and never a silently generic 1.
        // F-S-cli-04-01: a SIGINT/SIGTERM interruption is cancellation (4).
        if (sicnu::cli::g_cliInterrupted)
            return exprs::exitCodeValue(exprs::ExitCode::Cancelled);
        return result.invalidInput
                   ? exprs::exitCodeValue(exprs::ExitCode::InvalidInput)
                   : 1;
    }

    std::cout << "Pipeline succeeded (" << result.steps.size() << " steps)\n";
    return 0;
}
