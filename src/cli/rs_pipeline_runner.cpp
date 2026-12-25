/***************************************************************************
 * rs_pipeline_runner.cpp  —  Headless pipeline executor via TaskCenter
 ***************************************************************************/
#include "rs_pipeline_runner.h"

#include "agent/harness/jsonio.h"

#include "processing/framework/task_center.h"
#include "processing/algorithms/temporal/temporal_workspace.h"
#include "processing/gdal/gdal_dataset_wrapper.h"
#include "workflow/workflow_definition.h"
#include "workflow/workflow_run_coordinator.h"
#include "processing/framework/json_params_converter.h"
#include "workflow/workflow_types.h"
#include "workflow/placeholder_grammar.h"
// swarm-review WFC-2: one SICNU_PIPELINE_TIMEOUT_SEC policy shared with the
// workflow runtime's ExecutionPlane await (no second hardcoded copy).
#include "workflow/pipeline_timeout.h"
#include "workflow/workflow_run.h"
#include "experiment/bridge/workflow_experiment_adapter.h"

#if defined( SICNU_EMBED_PYTHON ) && SICNU_EMBED_PYTHON
#include "core/plugin_host.h"
#include "app/project_context.h"
#include "app/python/sicnu_app_interface.h"
#endif

#include "data/data_manager.h"
#include "data/data_asset.h"
#include "data/derivation_record.h"
#include "data/source_descriptor.h"

#include <algorithm>
#include <gdal.h>

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonObject>
#include <QProcessEnvironment>
#include <QTextStream>

#include <chrono>
#include <cstdio>
#include <cctype>
#include <thread>
#include <cstdlib>
#include <csignal>
#include <regex>
#include <sstream>
#include <unordered_set>

#include "jobs/job_engine.h"
// Shared workspace containment policy (header-only, Qt Core): the CLI and
// the MCP gate enforce the SAME rule (review P1-4).
#include "agent/tool_catalog/workspace_containment.h"

namespace sicnu::cli {

// Defined here (not in main_cli.cpp) so test_pipeline_runner — which links
// this TU without the CLI entry point — resolves them (#455).
volatile sig_atomic_t g_cliInterrupted = 0;

bool cliIsInterrupted()
{
    return g_cliInterrupted != 0;
}

namespace {

// --- Input lineage resolution (#698) ---------------------------------------
// Input-side counterpart of TaskCenter's findOutputPathInParams: collects the
// step's "input"-like parameter values that are existing file paths, then
// resolves them against the DataManager catalog into (AssetId, revision)
// lineage records. Paths that do not resolve are reported in unresolvedPaths
// so provenance records them instead of dropping them silently. (Kept local to
// this TU, mirroring how providerKeyFor-style helpers are shared by copy
// across the commit pipeline.)

QStringList findPipelineInputPaths( const QVariantMap &params )
{
  QStringList paths;
  for ( auto it = params.begin(); it != params.end(); ++it )
  {
    if ( !it.key().contains( QStringLiteral( "input" ), Qt::CaseInsensitive ) )
      continue;

    const QVariant &value = it.value();
    QStringList candidates;
    if ( value.userType() == qMetaTypeId<QStringList>() )
      candidates = value.toStringList();
    else
      candidates.append( value.toString() );

    for ( const QString &candidate : candidates )
    {
      const QString trimmed = candidate.trimmed();
      if ( trimmed.isEmpty() || trimmed.startsWith( QLatin1Char( '$' ) ) )
        continue;
      if ( !paths.contains( trimmed ) && QFileInfo::exists( trimmed ) )
        paths.append( trimmed );
    }
  }
  return paths;
}


// swarm-review WFC-6: the placeholder grammar (placeholder_grammar.cpp,
// parseSingleBracedRef) classifies a dotless ${...} token as an environment
// variable ONLY when its name is all uppercase/digits/underscores; anything
// else is a step reference. This CLI conversion layer used to expand ANY
// ${name} ([A-Za-z0-9_]+), so the same document meant an env var on the CLI
// path and a step reference on the grammar path — one doc, two results.
// Same predicate as the grammar now, so both paths agree.
bool isGrammarEnvVarName( const std::string &name )
{
  if ( name.empty() )
    return false;
  for ( char c : name )
  {
    if ( !std::isupper( static_cast<unsigned char>( c ) )
         && !std::isdigit( static_cast<unsigned char>( c ) ) && c != '_' )
      return false;
  }
  return true;
}

std::string expandEnvironmentPlaceholders( const std::string &input,
                                           const std::unordered_set<std::string> &knownStepIds )
{
  std::regex envRegex( R"(\$\{([A-Za-z0-9_]+)\})" );
  std::smatch match;
  std::string::const_iterator searchStart( input.cbegin() );
  std::string out;
  while ( std::regex_search( searchStart, input.cend(), match, envRegex ) )
  {
    out.append( searchStart, match[0].first );
    std::string varName = match[1].str();
    // swarm-review WFC-6: a name the grammar would read as a step reference
    // (not all-uppercase) is NEVER expanded here either — it stays verbatim
    // so inferStepConnections sees the same ref the grammar does.
    if ( knownStepIds.find( varName ) == knownStepIds.end() && isGrammarEnvVarName( varName ) )
    {
      const char *envVal = std::getenv( varName.c_str() );
      if ( envVal )
        out.append( envVal );
      else
        out.append( match[0].str() );
    }
    else
    {
      out.append( match[0].str() );
    }
    searchStart = match[0].second;
  }
  out.append( searchStart, input.cend() );
  return out;
}

constexpr int kMaxPipelineSteps = 100;
constexpr auto kPipelinePollInterval = std::chrono::milliseconds( 10 );
// swarm-review WFC-2: the timeout itself is no longer a constant here — both
// deadline loops below resolve the ONE SICNU_PIPELINE_TIMEOUT_SEC policy
// (workflow/pipeline_timeout.h, shared with the runtime's plane await).

/// Workspace containment for CLI pipelines. There is deliberately NO local
/// copy of the policy here any more (review P1-4): the drifted duplicate had
/// no URL-scheme handling, so "https://host/x.tif" was treated as a relative
/// path, joined into the workspace, classified "inside" and handed to GDAL —
/// bypassing the SICNU_MCP_ALLOW_REMOTE default-deny. The shared
/// workspace_containment.h policy is the single source of truth.
///
/// @p workspaceRoot empty (SICNU_PIPELINE_WORKSPACE unset) still applies the
/// URL-scheme policy: remote http(s)/vsicurl references are rejected unless
/// SICNU_MCP_ALLOW_REMOTE=1, and unsupported schemes / /vsi* prefixes fail.
bool absolutePathOutsideWorkspace( const std::string &pathValue,
                                   const QString &workspaceRoot,
                                   std::string *detail )
{
  QString why;
  const bool outside = sicnu::agent::tool_catalog::containment::pathOutsideWorkspace(
    QString::fromStdString( pathValue ), workspaceRoot, &why,
    QStringLiteral( "SICNU_PIPELINE_WORKSPACE" ) );
  if ( outside && detail )
    *detail = why.toStdString();
  return outside;
}

/// Review P1-2: relative pipeline paths are VALIDATED against
/// SICNU_PIPELINE_WORKSPACE, so they must also be OPENED against it. The
/// operators open the raw strings relative to the process CWD, so the run
/// executes with the workspace as working directory (restored afterwards).
class ScopedWorkspaceCwd
{
public:
  explicit ScopedWorkspaceCwd( const QString &workspaceRoot )
  {
    if ( workspaceRoot.trimmed().isEmpty() )
      return;
    const QString canonical =
      sicnu::agent::tool_catalog::containment::canonicalWorkspaceRoot( workspaceRoot );
    if ( canonical.isEmpty() || !QFileInfo( canonical ).isDir() )
      return; // containment fails closed for an unresolvable root anyway
    const QString current = QDir::currentPath();
    if ( QDir( current ).canonicalPath() == canonical )
      return;
    if ( QDir::setCurrent( canonical ) )
      m_previous = current;
  }
  ~ScopedWorkspaceCwd()
  {
    if ( !m_previous.isEmpty() )
      QDir::setCurrent( m_previous );
  }
  ScopedWorkspaceCwd( const ScopedWorkspaceCwd & ) = delete;
  ScopedWorkspaceCwd &operator=( const ScopedWorkspaceCwd & ) = delete;

private:
  QString m_previous;
};

QString pipelineWorkspaceRoot()
{
  return QProcessEnvironment::systemEnvironment().value( QStringLiteral( "SICNU_PIPELINE_WORKSPACE" ) );
}

bool jsonValueOutsideWorkspace( const Json::Value &value,
                                const QString &workspaceRoot,
                                std::string *detail )
{
  if ( value.isString() )
    return absolutePathOutsideWorkspace( value.asString(), workspaceRoot, detail );

  if ( value.isArray() )
  {
    for ( Json::ArrayIndex i = 0; i < value.size(); ++i )
    {
      if ( jsonValueOutsideWorkspace( value[i], workspaceRoot, detail ) )
        return true;
    }
    return false;
  }

  if ( value.isObject() )
  {
    for ( const auto &name : value.getMemberNames() )
    {
      if ( jsonValueOutsideWorkspace( value[name], workspaceRoot, detail ) )
        return true;
    }
    return false;
  }

  return false;
}

/// Convert CLI pipeline JSON ({ steps: [ { operator, params } ] }) into a WorkflowDefinition
/// accepted by TaskCenter::submitPipeline. Legacy pipelines gain sequential edges;
/// workflow documents retain explicit parent IDs and edges inferred from their port bindings.
bool cliJsonToWorkflowDefinition( const Json::Value &pipelineJson,
                                  RsPipelineRunner::StepOrdering ordering,
                                  sicnu::workflow::WorkflowDefinition &def,
                                  std::string *errorMessage )
{
  def = sicnu::workflow::WorkflowDefinition{};
  def.id = "cli_pipeline";
  def.title = pipelineJson.isMember( "name" ) && pipelineJson["name"].isString()
                ? pipelineJson["name"].asString()
                : "unnamed";

  const Json::Value &steps = pipelineJson["steps"];
  std::unordered_set<std::string> allStepIds;
  for ( Json::ArrayIndex i = 0; i < steps.size(); ++i )
  {
    const Json::Value &step = steps[i];
    std::string sid;
    if ( step.isMember( "id" ) && step["id"].isString() && !step["id"].asString().empty() )
      sid = step["id"].asString();
    else
      sid = "step_" + std::to_string( i );
    // Reject duplicate explicit ids (#634/F16): TaskCenter keys steps by id,
    // so duplicates silently collided one task per id.
    if ( !allStepIds.insert( sid ).second )
    {
      if ( errorMessage )
        *errorMessage = "Duplicate step id: " + sid;
      return false;
    }
  }

  std::string prevStepId;
  for ( Json::ArrayIndex i = 0; i < steps.size(); ++i )
  {
    const Json::Value &step = steps[i];
    sicnu::workflow::StepDef stepDef;
    if ( step.isMember( "id" ) && step["id"].isString() && !step["id"].asString().empty() )
      stepDef.id = step["id"].asString();
    else
      stepDef.id = "step_" + std::to_string( i );

    stepDef.kind = sicnu::workflow::StepKind::Operator;
    stepDef.operatorId = step["operator"].asString();
    stepDef.title = stepDef.operatorId;
    if ( step.isMember( "params" ) && step["params"].isObject() )
      stepDef.params = step["params"];
    else
      stepDef.params = Json::Value( Json::objectValue );

    // Sequential dependency: step i waits for step i-1 (TaskCenter parent gating).
    if ( ordering == RsPipelineRunner::StepOrdering::Sequential && !prevStepId.empty() )
    {
      sicnu::workflow::StepConnection conn;
      conn.fromStepId = prevStepId;
      conn.fromPort = "output";
      conn.toPort = "input";
      stepDef.inputs.push_back( conn );
    }

    // Explicit $fromStep.output placeholders also create parent edges if missing.
    if ( stepDef.params.isObject() )
    {
      for ( const auto &key : stepDef.params.getMemberNames() )
      {
        if ( !stepDef.params[key].isString() )
          continue;
        std::string strVal = stepDef.params[key].asString();
        strVal = expandEnvironmentPlaceholders( strVal, allStepIds );
        stepDef.params[key] = strVal;

        auto inferredConns = sicnu::workflow::inferStepConnections( key, strVal );
        for ( const auto &conn : inferredConns )
        {
          if ( allStepIds.find( conn.fromStepId ) == allStepIds.end() )
            continue; // Not a declared step ID in this pipeline, do not add phantom DAG edge

          bool hasEdge = false;
          for ( const auto &c : stepDef.inputs )
          {
            if ( c.fromStepId == conn.fromStepId &&
                 ( ordering == RsPipelineRunner::StepOrdering::Sequential ||
                   ( c.fromPort == conn.fromPort && c.toPort == conn.toPort ) ) )
            {
              hasEdge = true;
              break;
            }
          }
          if ( !hasEdge )
          {
            stepDef.inputs.push_back( conn );
          }
        }
      }
    }

    if ( ordering == RsPipelineRunner::StepOrdering::ExplicitDependencies )
    {
      for ( const auto &parent : step["parents"] )
      {
        const std::string parentId = parent.asString();
        if ( allStepIds.count( parentId ) &&
             std::none_of( stepDef.inputs.begin(), stepDef.inputs.end(),
                           [&]( const auto &edge ) { return edge.fromStepId == parentId; } ) )
          stepDef.inputs.push_back( { parentId, {}, {} } );
      }
    }

    // Always evaluated (review P1-4): with SICNU_PIPELINE_WORKSPACE unset
    // only the URL-scheme policy applies (remote references default-deny).
    const QString workspace = pipelineWorkspaceRoot();
    if ( stepDef.params.isObject() )
    {
      std::string detail;
      if ( jsonValueOutsideWorkspace( stepDef.params, workspace, &detail ) )
      {
        if ( errorMessage )
          *errorMessage = "Step " + stepDef.id + ": " + detail;
        return false;
      }
    }

    def.steps.push_back( stepDef );
    prevStepId = stepDef.id;
  }

  if ( def.steps.empty() )
  {
    if ( errorMessage )
      *errorMessage = "Pipeline has no operator steps";
    return false;
  }
  return true;
}

} // namespace

RsPipelineRunner::RsPipelineRunner( ProgressCallback progressCallback,
                                    LogCallback logCallback )
  : m_progressCallback( std::move( progressCallback ) )
  , m_logCallback( std::move( logCallback ) )
{
}

RsPipelineRunner::~RsPipelineRunner() = default;

bool RsPipelineRunner::addPythonPluginDirectory( const std::string &dirPath, std::string *errorOut )
{
  if ( dirPath.empty() )
  {
    if ( errorOut )
      *errorOut = "Directory path is empty";
    return false;
  }
  if ( !QDir( QString::fromStdString( dirPath ) ).exists() )
  {
    if ( errorOut )
      *errorOut = "Plugin directory does not exist: " + dirPath;
    return false;
  }
  // Deduplicate (#634): repeated --python-plugin flags reloaded the same
  // plugin once per occurrence.
  if ( std::find( m_pythonPluginDirs.begin(), m_pythonPluginDirs.end(), dirPath ) == m_pythonPluginDirs.end() )
    m_pythonPluginDirs.push_back( dirPath );
  return true;
}

bool RsPipelineRunner::ensureCatalogSeams()
{
  // Output registration + provenance + the execution cache are CORE run
  // concerns, not Python-plugin conveniences: the runner owns a DataManager
  // whenever no external registry was injected (setAssetRegistry), and wires
  // both process-wide catalog seams on this (the owning) thread. Before this
  // split, the catalog was only created inside the SICNU_EMBED_PYTHON plugin
  // bootstrap — a plain --pipeline / --resume run in an OFF build never
  // registered step outputs or recorded lineage (adversarial review of #724).
  if ( !m_dataManager )
  {
    m_ownedDataManager = std::make_unique<sicnu::data::DataManager>();
    m_dataManager = m_ownedDataManager.get();
  }
  sicnu::TaskCenter::instance().setCatalog( m_dataManager );
  sicnu::temporal::setWorkspaceCatalog( m_dataManager );
  return true;
}

bool RsPipelineRunner::ensurePythonPluginsLoaded()
{
  if ( m_pythonPluginDirs.empty() )
    return true;

  if ( m_pluginHost )
    return true;

#if defined( SICNU_EMBED_PYTHON ) && SICNU_EMBED_PYTHON
  if ( !m_dataManager )
  {
    m_ownedDataManager = std::make_unique<sicnu::data::DataManager>();
    m_dataManager = m_ownedDataManager.get();
  }
  // Catalog seam for revision-aware execution caching + provenance (#667):
  // the runner thread owns the catalog, matching TaskCenter's affinity rule.
  sicnu::TaskCenter::instance().setCatalog( m_dataManager );
  sicnu::temporal::setWorkspaceCatalog( m_dataManager );

  // Headless plugin stack (ADR 0023, TICKET-14): a view-less ProjectContext, a
  // widget-free SicnuAppInterface, and the sanctioned PluginHost lifecycle owner.
  auto createdContext = sicnu::app::ProjectContext::createHeadless();
  if ( !createdContext )
  {
    reportLog( "error", "Failed to create headless project context for Python plugins" );
    return false;
  }
  m_projectContext = std::shared_ptr<sicnu::app::ProjectContext>( createdContext.take() );

  m_appInterface = std::make_shared<SicnuAppInterface>( nullptr, nullptr, m_projectContext.get() );
  m_pluginHost = std::make_shared<PluginHost>( 2 );
  m_pluginHost->setAppInterface( m_appInterface.get() );

  for ( const auto &dir : m_pythonPluginDirs )
  {
    if ( !m_pluginHost->loadPythonPlugin( QString::fromStdString( dir ) ) )
    {
      reportLog( "error", "Failed to load Python plugin '" + dir + "'" );
      return false;
    }
    reportLog( "info", "Loaded Python plugin: " + dir );
  }
  return true;
#else
  reportLog( "error", "Python plugin support is disabled (SICNU_EMBED_PYTHON=OFF)" );
  return false;
#endif
}

/// Drains the monitor's queued terminal transitions before a return path —
/// the CLI has no long-lived event loop, so shutdown-time flush() is what
/// makes recording land reliably (a flushed record is the whole point of
/// auto-recording).


namespace {
/// Bounded drain so the coordinator's run aggregate has folded the terminal
/// task updates before the monitor flushes (a poll can observe the pipeline
/// terminal a beat before the aggregate absorbs the last fold — same race
/// resumeRun handles). 100 × 5 ms keeps the worst case bounded.
void drainCoordinator( long pipelineId )
{
  for ( int drain = 0; drain < 100; ++drain )
  {
    const auto aggregate =
        sicnu::workflow::WorkflowRunCoordinator::instance().runForPipeline( pipelineId );
    if ( !aggregate )
      break;
    const auto plans = aggregate->stepPlans();
    const bool plansTerminal =
      !plans.empty() && std::all_of( plans.begin(), plans.end(),
          []( const sicnu::workflow::StepPlan &p ) {
            return p.status == "Completed" || p.status == "Failed"
                   || p.status == "Canceled" || p.status == "Skipped";
          } );
    // The run STATE folds separately from the step plans; recording needs
    // the state (the experiment record follows run state, not task states).
    if ( plansTerminal && sicnu::workflow::isTerminalRunState( aggregate->state() ) )
    {
      break;
    }
    QCoreApplication::processEvents();
    std::this_thread::sleep_for( std::chrono::milliseconds( 5 ) );
  }
  QCoreApplication::processEvents();
}
} // namespace

/// Terminal recording for CLI shutdown paths: the queued runStateChanged
/// delivery may still be pending when a headless run returns (no long-lived
/// event loop), so the terminal outcome is recorded DIRECTLY from the
/// coordinator's run aggregate — content-identical to what the queued event
/// would carry (same snapshot code path). flush() drains any duplicate
/// queued delivery afterwards; the bridge treats repeats idempotently.
void RsPipelineRunner::flushRecording( long pipelineId )
{
  if ( !m_monitor )
    return;
  const auto aggregate =
      sicnu::workflow::WorkflowRunCoordinator::instance().runForPipeline( pipelineId );
  if ( aggregate )
  {
    // Never silent: a refused terminal record (e.g. the fold had not landed
    // within the drain window) leaves a Running record behind and must be
    // visible in the operator's log (review round 1).
    const auto recorded = m_monitor->recordAggregateState( *aggregate );
    if ( !recorded )
    {
      const std::string detail =
          recorded.diagnostics().isEmpty() ? std::string( "no diagnostic" )
                                           : recorded.diagnostics().first().message.toStdString();
      reportLog( "warn", "terminal experiment recording not written: " + detail );
    }
  }
  m_monitor->flush();
}

RsPipelineRunner::PipelineResult RsPipelineRunner::runFromJson( const Json::Value &pipelineJson,
                                                                StepOrdering ordering )
{
  PipelineResult result;
  result.success = false;

  // #1798 (SPP-6): the legacy --pipeline path historically had ZERO catch
  // blocks between here and main(); one unchecked jsoncpp accessor on a
  // caller-controlled document escaped as Json::LogicError and terminated
  // the process (exit 134) instead of the typed invalid_input contract.
  // Validation below gates the shapes, and this boundary converts any
  // residual logic error into the same typed refusal.
  try
  {
    return runFromJsonChecked( pipelineJson, ordering );
  }
  catch ( const Json::LogicError &logicError )
  {
    PipelineResult typed;
    typed.success = false;
    typed.invalidInput = true;
    typed.errorMessage = std::string( "Invalid pipeline JSON: " ) + logicError.what();
    return typed;
  }
}

RsPipelineRunner::PipelineResult RsPipelineRunner::runFromJsonChecked( const Json::Value &pipelineJson,
                                                                       StepOrdering ordering )
{
  PipelineResult result;
  result.success = false;

  ensureCatalogSeams();
  if ( !ensurePythonPluginsLoaded() )
  {
    result.errorMessage = "Failed to initialize Python plugins";
    return result;
  }

  // Validate AND execute with relative paths anchored at the workspace
  // (review P1-2); a no-op when SICNU_PIPELINE_WORKSPACE is unset.
  const ScopedWorkspaceCwd workspaceCwd( pipelineWorkspaceRoot() );

  std::string validationError;
  if ( !validatePipelineJson( pipelineJson, &validationError ) )
  {
    result.errorMessage = "Invalid pipeline JSON: " + validationError;
    result.invalidInput = true; // #1798: shape refusals are InvalidInput(6)
    return result;
  }

  sicnu::workflow::WorkflowDefinition def;
  std::string convertError;
  if ( !cliJsonToWorkflowDefinition( pipelineJson, ordering, def, &convertError ) )
  {
    result.errorMessage = convertError.empty() ? "Failed to convert pipeline to WorkflowDefinition"
                                               : convertError;
    result.invalidInput = true; // conversion refusals are shape refusals too
    return result;
  }

  const int totalSteps = static_cast<int>( def.steps.size() );
  reportLog( "info", "Starting pipeline via TaskCenter: " + def.title +
                       " (" + std::to_string( totalSteps ) + " steps)" );

  // Tracked submission (#697): CLI pipelines persist per-transition
  // checkpoints and are resumable after an interrupted run.
  // ADR 0213 follow-up: every step of a CLI-initiated pipeline records its
  // run-history surface as "cli" — the provenance tag rides the definition
  // into TaskCenter's terminal write (pure provenance; scheduling, priority
  // and approval are untouched).
  def.surface = "cli";
  const long pipelineId = sicnu::workflow::WorkflowRunCoordinator::instance().startTrackedPipeline(
      def, /*autoLoad=*/false );
  if ( pipelineId < 0 )
  {
    result.errorMessage = "TaskCenter rejected the pipeline DAG";
    reportLog( "error", result.errorMessage );
    return result;
  }

  // MLOps 9.0 auto-recording (opt-in): identity pins bind at start, terminal
  // transitions ride the coordinator's authoritative lifecycle events.
  if ( m_recordingOptions.enabled )
    recordSubmission( pipelineId );

  // swarm-review WFC-2: SICNU_PIPELINE_TIMEOUT_SEC (0 = unlimited) overrides
  // the 30-minute default, so a long run finishes instead of looping back
  // into the same wall through --resume.
  const auto deadline = std::chrono::steady_clock::now() + sicnu::workflow::pipelineTimeoutMs();
  for ( ;; )
  {
    if ( g_cliInterrupted || cliIsInterrupted() )
    {
        sicnu::TaskCenter::instance().cancelPipeline( pipelineId );
        sicnu::TaskCenter::instance().shutdown();
        sicnu::jobs::JobEngine::instance().shutdown();
        result.errorMessage = "Pipeline interrupted by signal";
        reportLog( "error", result.errorMessage );
        result.success = false;
        drainCoordinator( pipelineId );
        flushRecording( pipelineId );
        return result;
    }
    // Wait for completion, waking every poll interval to emit progress.
    const auto pipeInfo = sicnu::TaskCenter::instance().waitForPipeline( pipelineId, kPipelinePollInterval );

    // Deliver marshaled py: executions (ADR 0023): the py: prefix executor
    // blocks a JobEngine worker on a BlockingQueuedConnection to this thread.
    QCoreApplication::processEvents();

    // Emit coarse progress from task states.
    int completedCount = 0;
    int runningIndex = -1;
    double runningProgress = 0.0;
    for ( int i = 0; i < totalSteps; ++i )
    {
      const std::string &stepId = def.steps[static_cast<size_t>( i )].id;
      if ( !pipeInfo.stepToTaskId.contains( stepId ) )
        continue;
      const auto info = sicnu::TaskCenter::instance().getTaskInfo( pipeInfo.stepToTaskId[stepId] );
      if ( info.status == sicnu::TaskStatus::Completed )
        ++completedCount;
      else if ( info.status == sicnu::TaskStatus::Running )
      {
        runningIndex = i;
        runningProgress = info.progressPercentage;
      }
    }
    if ( runningIndex >= 0 )
    {
      reportProgress( runningIndex, totalSteps, runningProgress,
                      "Running " + def.steps[static_cast<size_t>( runningIndex )].operatorId );
    }
    else if ( completedCount > 0 && completedCount < totalSteps )
    {
      reportProgress( completedCount, totalSteps, 0.0, "Waiting for next step" );
    }

    if ( pipeInfo.isCompleted || pipeInfo.isFailed )
    {
      result.steps.clear();
      result.steps.reserve( static_cast<size_t>( totalSteps ) );
      bool anyFailed = pipeInfo.isFailed;

      for ( int i = 0; i < totalSteps; ++i )
      {
        const auto &stepDef = def.steps[static_cast<size_t>( i )];
        StepResult stepResult;
        stepResult.operatorName = stepDef.operatorId;
        stepResult.params = stepDef.params;

        if ( !pipeInfo.stepToTaskId.contains( stepDef.id ) )
        {
          stepResult.success = false;
          stepResult.errorMessage = "Step was not scheduled by TaskCenter";
          anyFailed = true;
          result.steps.push_back( stepResult );
          continue;
        }

        const long taskId = pipeInfo.stepToTaskId[stepDef.id];
        const auto info = sicnu::TaskCenter::instance().getTaskInfo( taskId );
        stepResult.params = stepDef.params; // may have been substituted on the task
        // Prefer live substituted params from the task when available.
        if ( !info.parameterMap.isEmpty() )
        {
          // Type-aware conversion (#647): stringifying every QVariant turned
          // numeric params into "512"-style strings and list params into
          // empty strings, misreporting what actually ran.
          Json::Value liveParams( Json::objectValue );
          for ( auto it = info.parameterMap.begin(); it != info.parameterMap.end(); ++it )
          {
            const QVariant &value = it.value();
            switch ( value.typeId() )
            {
              case QMetaType::Bool:
                liveParams[it.key().toStdString()] = value.toBool();
                break;
              case QMetaType::Int:
              case QMetaType::LongLong:
              case QMetaType::UInt:
              case QMetaType::ULongLong:
                liveParams[it.key().toStdString()] = Json::Int64( value.toLongLong() );
                break;
              case QMetaType::Double:
              case QMetaType::Float:
                liveParams[it.key().toStdString()] = value.toDouble();
                break;
              case QMetaType::QStringList:
              case QMetaType::QVariantList:
              {
                Json::Value arr( Json::arrayValue );
                for ( const QVariant &item : value.toList() )
                  arr.append( item.toString().toStdString() );
                liveParams[it.key().toStdString()] = arr;
                break;
              }
              default:
                liveParams[it.key().toStdString()] = value.toString().toStdString();
                break;
            }
          }
          stepResult.params = liveParams;
        }

        if ( info.status == sicnu::TaskStatus::Completed )
        {
          stepResult.success = true;
          stepResult.result = info.resultPayload.isNull() ? Json::Value( Json::objectValue )
                                                          : info.resultPayload;
          reportProgress( i, totalSteps, 1.0, "Finished " + stepDef.operatorId );
        }
        else if ( sicnu::isTerminalStatus( info.status ) )
        {
          stepResult.success = false;
          stepResult.errorMessage = info.errorMessage.toStdString();
          if ( stepResult.errorMessage.empty() )
            stepResult.errorMessage = "Step failed";
          // Normalize JobEngine wording for CLI tests / users.
          if ( stepResult.errorMessage.find( "Unknown algorithm" ) != std::string::npos )
            stepResult.errorMessage = "Operator not registered: " + stepDef.operatorId;
          anyFailed = true;
          result.errorMessage = "Step " + std::to_string( i + 1 ) + " (" + stepDef.operatorId +
                                ") failed: " + stepResult.errorMessage;
          reportLog( "error", result.errorMessage );
        }
        else
        {
          // Still in flight (Queued/Running/Cancelling/...) when a sibling
          // failed and the wait loop exited early: the cancelPipeline below
          // kills these. Report them as canceled by the sibling failure -
          // not as failed - and leave result.errorMessage to the real
          // failure reported above.
          stepResult.success = false;
          stepResult.errorMessage = "Canceled: sibling step failed while this step was still in flight";
          reportLog( "warn", "Step " + std::to_string( i + 1 ) + " (" + stepDef.operatorId +
                             ") " + stepResult.errorMessage );
        }
        result.steps.push_back( stepResult );
      }

      if ( anyFailed )
      {
        sicnu::TaskCenter::instance().cancelPipeline( pipelineId );
        if ( result.errorMessage.empty() )
          result.errorMessage = pipeInfo.errorMessage.isEmpty()
                                  ? "Pipeline failed"
                                  : pipeInfo.errorMessage.toStdString();
        result.success = false;
        drainCoordinator( pipelineId );
        flushRecording( pipelineId );
        return result;
      }

      result.success = true;
      if ( m_dataManager && result.success )
      {
        registerStepOutputs( pipelineId );
      }
      reportLog( "info", "Pipeline completed successfully: " + def.title );
      flushRecording( pipelineId );
      return result;
    }

    if ( std::chrono::steady_clock::now() > deadline )
    {
      sicnu::TaskCenter::instance().cancelPipeline( pipelineId );
      result.errorMessage = "Pipeline timed out waiting for TaskCenter";
      reportLog( "error", result.errorMessage );
      drainCoordinator( pipelineId );
      flushRecording( pipelineId );
      return result;
    }
  }
}

void RsPipelineRunner::setAssetRegistry( sicnu::data::DataManager *dataManager )
{
  m_dataManager = dataManager;
}

void RsPipelineRunner::setRecordingOptions( const RecordingOptions &options )
{
  m_recordingOptions = options;
}

bool RsPipelineRunner::ensureRecordingEnabled()
{
  if ( m_monitor )
    return true;
  m_monitor = std::make_shared<sicnu::experiment::WorkflowExperimentMonitor>(
      sicnu::workflow::WorkflowRunCoordinator::instance() );
  QString error;
  QString experimentId = QString::fromStdString( m_recordingOptions.experimentId );
  if ( experimentId.isEmpty() )
    experimentId = sicnu::experiment::ExperimentId::generate().toString();
  const QString name = m_recordingOptions.experimentName.empty()
                           ? experimentId
                           : QString::fromStdString( m_recordingOptions.experimentName );
  if ( !m_monitor->enable( QString::fromStdString( m_recordingOptions.experimentDbPath ),
                           experimentId, name,
                           QString::fromStdString( m_recordingOptions.objective ),
                           QString::fromStdString( m_recordingOptions.datasetDbPath ),
                           &error ) )
  {
    reportLog( "error", "experiment recording unavailable: " + error.toStdString() );
    m_monitor.reset();
    return false;
  }
  return true;
}

void RsPipelineRunner::recordSubmission( long pipelineId )
{
  if ( !ensureRecordingEnabled() )
    return;
  const auto run =
      sicnu::workflow::WorkflowRunCoordinator::instance().runForPipeline( pipelineId );
  if ( !run )
  {
    reportLog( "warn", "experiment recording: no tracked run for pipeline " +
                           std::to_string( pipelineId ) );
    return;
  }
  sicnu::experiment::RunPins pins;
  pins.datasetVersionId = QString::fromStdString( m_recordingOptions.datasetVersionId );
  pins.splitManifestId = QString::fromStdString( m_recordingOptions.splitManifestId );
  pins.modelId = QString::fromStdString( m_recordingOptions.modelId );
  pins.modelDigest = QString::fromStdString( m_recordingOptions.modelDigest );
  pins.seed = m_recordingOptions.seed;
  pins.hasSeed = m_recordingOptions.hasSeed;
  const auto recorded = m_monitor->recordSubmission( *run, pins );
  if ( !recorded )
  {
    const std::string detail =
        recorded.diagnostics().isEmpty() ? std::string( "no diagnostic" )
                                         : recorded.diagnostics().first().message.toStdString();
    reportLog( "warn", "experiment recording refused the submission: " + detail );
  }
}


void RsPipelineRunner::registerOutputAsset( const QString &path, const QString &algorithmId,
                                            const QVariantMap &parameterMap,
                                            const QString &taskReference,
                                            const QString &workflowId,
                                            const QString &workflowRunId,
                                            const QString &stepId,
                                            const QString &executionFingerprint )
{
  ensureGdalInit();
  GDALDatasetH ds = GDALOpenEx( path.toUtf8().constData(),
                                GDAL_OF_READONLY | GDAL_OF_RASTER | GDAL_OF_VECTOR,
                                nullptr, nullptr, nullptr );
  if ( !ds )
  {
    reportLog( "warning", "Skipping asset registration; output not openable: " +
                          path.toStdString() );
    return;
  }
  const bool isRaster = GDALGetRasterCount( ds ) > 0;
  GDALClose( ds );

  // ADR 0023: user-declared final output paths are registered in place as
  // TaskTemporary assets — no temp->stable move, no DeletableSource ownership.
  sicnu::data::SourceDescriptor source;
  source.providerKey = isRaster ? QStringLiteral( "gdal" ) : QStringLiteral( "ogr" );
  source.canonicalSource = path;

  sicnu::data::RegisterRequest request;
  request.source = source;
  request.persistence = sicnu::data::PersistencePolicy::TaskTemporary;
  // Re-runs replace the bytes at this stable path: bump the revision and
  // emit assetChanged like OutputCommitter's commit path (#687/#703 review
  // P2 — a silent dedup here left displayed layers stale). The exception is
  // the #726 convergence contract: a re-publication whose producing
  // execution is unchanged (same executionFingerprint) is a silent reuse —
  // the DataManager decides, by comparing against the registered
  // derivation's fingerprint.
  request.notifyUpdateOnReuse = true;
  request.executionFingerprint = executionFingerprint;

  const auto registered = m_dataManager->registerSource( request );
  if ( registered.assetId.isNull() )
  {
    reportLog( "warning", "Asset registration failed for: " + path.toStdString() );
    return;
  }
  reportLog( "info", "Registered step output asset: " + path.toStdString() );

  // Provenance is attached after successful registration (ADR 0023). The
  // step's parameter paths are resolved against the catalog so the record
  // carries real derivedFrom edges (#698); paths that do not resolve are
  // recorded in unresolvedInputPaths, never dropped silently. The step's
  // own output path is excluded (#718).
  const sicnu::data::InputLineage lineage =
    sicnu::data::resolveInputLineageForParams( m_dataManager, parameterMap, { path } );
  sicnu::data::DerivationRecord derivation =
    sicnu::data::makeTaskDerivation( algorithmId,
                                     QJsonObject::fromVariantMap( parameterMap ),
                                     taskReference,
                                     lineage.inputs,
                                     lineage.unresolvedPaths,
                                     lineage.collectionId,
                                     lineage.collectionRevision );
  derivation.workflowId = workflowId;
  derivation.workflowRunId = workflowRunId;
  derivation.stepId = stepId;
  derivation.executionFingerprint = executionFingerprint;
  m_dataManager->attachDerivationRecord( registered.assetId, derivation );
}

void RsPipelineRunner::registerStepOutputs( long pipelineId )
{
  if ( !m_dataManager )
    return;

  auto &taskCenter = sicnu::TaskCenter::instance();
  const auto pipeInfo = taskCenter.getPipelineInfo( pipelineId );

  // Workflow context for the derivation records (#727): the tracked run
  // aggregate (null for untracked submissions — context fields stay empty).
  const auto trackedRun =
    sicnu::workflow::WorkflowRunCoordinator::instance().runForPipeline( pipelineId );

  for ( const auto &stepId : pipeInfo.orderedStepIds )
  {
    if ( !pipeInfo.stepToTaskId.contains( stepId ) )
      continue;
    const long taskId = pipeInfo.stepToTaskId[stepId];
    const auto task = taskCenter.getTaskInfo( taskId );
    if ( task.status != sicnu::TaskStatus::Completed || task.outputLayerPath.isEmpty() )
      continue;
    // The execution fingerprint rides the stamped result payload (#726); it
    // binds the registration (and its revision-convergence decision) to the
    // exact producing execution.
    const QString executionFingerprint = task.resultPayload.isObject()
        && task.resultPayload.isMember( "executionFingerprint" )
        && task.resultPayload["executionFingerprint"].isString()
      ? QString::fromStdString( task.resultPayload["executionFingerprint"].asString() )
      : QString();
    registerOutputAsset( task.outputLayerPath, task.algorithmId, task.parameterMap,
                         QString::number( taskId ),
                         trackedRun ? QString::fromStdString( trackedRun->workflowId() )
                                    : QString(),
                         trackedRun ? QString::fromStdString( trackedRun->runId() )
                                    : QString(),
                         task.stepId,
                         executionFingerprint );
  }
}

void RsPipelineRunner::registerCheckpointServedOutputs( const sicnu::workflow::WorkflowRun *run )
{
  // Called BEFORE registerStepOutputs (#727 RC3): fresh steps consume
  // checkpoint-served outputs, so the checkpointed side of the crash
  // boundary must already be registered — asset AND derivation — when the
  // fresh side resolves its lineage.
  if ( !m_dataManager || !run )
    return;

  const auto freshInfo = sicnu::TaskCenter::instance().getPipelineInfo(
    sicnu::workflow::WorkflowRunCoordinator::instance().pipelineIdForRun( run->runId() ) );

  const QString workflowId = QString::fromStdString( run->workflowId() );
  const QString runId = QString::fromStdString( run->runId() );
  for ( const auto &plan : run->stepPlans() )
  {
    if ( plan.status != "Completed" || plan.outputLayerPath.empty() )
      continue;
    if ( freshInfo.stepToTaskId.contains( plan.stepId ) )
      continue; // freshly executed: registered by registerStepOutputs
    const QString path = QString::fromStdString( plan.outputLayerPath );
    QVariantMap parameterMap;
    const QVariant paramsVariant =
      sicnu::processing::jsonValueToVariant( plan.resolvedParams );
    if ( paramsVariant.typeId() == QMetaType::Type::QVariantMap )
      parameterMap = paramsVariant.toMap();
    registerOutputAsset( path, QString::fromStdString( plan.operatorId ),
                         parameterMap,
                         QStringLiteral( "resumed:%1:%2" ).arg( runId,
                           QString::fromStdString( plan.stepId ) ),
                         workflowId, runId, QString::fromStdString( plan.stepId ) );
  }
}

RsPipelineRunner::PipelineResult RsPipelineRunner::runFromFile( const std::string &filePath )
{
  PipelineResult result;
  result.success = false;

  // Read budget: the legacy --pipeline document is slurped whole, so an
  // oversized (accidental or planted) JSON-shaped file went straight into
  // memory before parsing. 16 MiB matches the batch-manifest discipline.
  constexpr qint64 kMaxPipelineFileBytes = 16 * 1024 * 1024;
  if ( QFileInfo( QString::fromStdString( filePath ) ).size() > kMaxPipelineFileBytes )
  {
    result.errorMessage = "Pipeline file exceeds the 16 MiB read budget: " + filePath;
    result.invalidInput = true;
    return result;
  }

  QFile file( QString::fromStdString( filePath ) );
  if ( !file.open( QIODevice::ReadOnly | QIODevice::Text ) )
  {
    result.errorMessage = "Cannot open pipeline file: " + filePath;
    result.invalidInput = true; // unreadable input file: InvalidInput(6)
    return result;
  }

  // #2315: pipeline documents are operator-supplied input — cap before the
  // slurp and pin the parse depth (8 MiB matches the harness workflow cap).
  if ( file.size() > 8 * 1024 * 1024 )
  {
    result.errorMessage = "Pipeline file exceeds the 8 MiB bound: " + filePath;
    result.invalidInput = true;
    return result;
  }
  const QByteArray jsonBytes = file.readAll();

  Json::Value root;
  std::string parseError;
  if ( !sicnu::jsonio::parseBounded( sicnu::jsonio::bytesOf( jsonBytes.constData(), jsonBytes.size() ),
                                     root, &parseError, 128, 8 * 1024 * 1024 ) )
  {
    result.errorMessage = "JSON parse error in " + filePath + ": " + parseError;
    result.invalidInput = true; // unparseable input file: InvalidInput(6)
    return result;
  }

  return runFromJson( root );
}

RsPipelineRunner::PipelineResult RsPipelineRunner::resumeRun( const std::string &runId )
{
  PipelineResult result;
  result.success = false;

  ensureCatalogSeams();
  if ( !ensurePythonPluginsLoaded() )
  {
    result.errorMessage = "Failed to initialize the headless plugin stack";
    return result;
  }
  // Same relative-path base as the original run (review P1-2).
  const ScopedWorkspaceCwd workspaceCwd( pipelineWorkspaceRoot() );

  auto &coordinator = sicnu::workflow::WorkflowRunCoordinator::instance();

  // Startup reconciliation (#668): a checkpoint left Running by a crashed
  // process must become Interrupted before it is resumable. Idempotent for
  // runs that already reached a terminal state.
  const auto recovery = coordinator.recoverAtStartup( /*autoResume=*/false );
  for ( const QString &note : recovery.errors )
    reportLog( "warn", "recovery: " + note.toStdString() );

  // MLOps 9.0: enable recording BEFORE the resume so an invalid
  // --experiment-record configuration is reported before any execution work,
  // and so the store exists (holding zero runs for a refused resume —
  // nothing fabricated) regardless of the resume outcome.
  if ( m_recordingOptions.enabled && ensureRecordingEnabled() )
    m_monitor->optInResume( QString::fromStdString( runId ) );

  QString resumeError;
  // Same surface provenance as the fresh submission path: a resumed CLI
  // pipeline is still CLI-initiated (ADR 0213 follow-up).
  const long pipelineId = coordinator.resumeRun( runId, &resumeError, "cli" );
  if ( pipelineId < 0 )
  {
    result.errorMessage = "Cannot resume run " + runId + ": "
                          + ( resumeError.isEmpty() ? QStringLiteral( "unknown run" )
                                                    : resumeError ).toStdString();
    // #1798: an unknown/unusable caller-supplied run id is invalid input,
    // not an execution failure (R1-F4: the exit-6 mapping was dead code).
    result.invalidInput = true;
    reportLog( "error", result.errorMessage );
    flushRecording( 0 );
    return result;
  }
  if ( pipelineId == 0 )
  {
    // All steps already complete — resume finalized the Interrupted run
    // without starting a new pipeline (#1078a).
    reportLog( "info", "Run " + runId + " had nothing left to resume; "
                       "checkpoint finalized to its terminal state" );
    result.success = true;
    flushRecording( 0 );
    return result;
  }

  reportLog( "info", "Resuming tracked run " + runId + " (pipeline "
                     + std::to_string( pipelineId ) + "): completed steps with "
                     + "existing outputs are resolved from the checkpoint, only "
                     + "the remaining steps execute" );

  // swarm-review WFC-2: same override as the fresh-run deadline — a resume
  // of a long run must not restart against a fixed 30-minute wall.
  const auto deadline = std::chrono::steady_clock::now() + sicnu::workflow::pipelineTimeoutMs();
  for ( ;; )
  {
    if ( g_cliInterrupted || cliIsInterrupted() )
    {
      sicnu::TaskCenter::instance().cancelPipeline( pipelineId );
      result.errorMessage = "Resumed run interrupted by signal";
      reportLog( "error", result.errorMessage );
      flushRecording( pipelineId );
      return result;
    }
    const auto pipeInfo = sicnu::TaskCenter::instance().waitForPipeline( pipelineId,
                                                                         kPipelinePollInterval );
    // py: steps block a worker on a marshaled execution (see runFromJson).
    QCoreApplication::processEvents();

    if ( pipeInfo.isCompleted || pipeInfo.isFailed )
    {
      // The coordinator folds terminal task updates through the event loop,
      // so a poll can observe the pipeline terminal a beat before the run
      // aggregate absorbs the last fold. Drain (bounded) so the aggregate we
      // report from reflects every terminal outcome — never a mid-fold
      // snapshot where the final step still reads "Running".
      for ( int drain = 0; drain < 100; ++drain )
      {
        const auto aggregateNow = coordinator.runForPipeline( pipelineId );
        if ( !aggregateNow )
          break;
        const auto aggregatePlans = aggregateNow->stepPlans();
        const bool aggregateTerminal =
          !aggregatePlans.empty()
          && std::all_of( aggregatePlans.begin(), aggregatePlans.end(),
                          []( const sicnu::workflow::StepPlan &p ) {
                            return p.status == "Completed" || p.status == "Failed"
                                   || p.status == "Canceled" || p.status == "Skipped";
                          } );
        if ( aggregateTerminal )
          break;
        QCoreApplication::processEvents();
        std::this_thread::sleep_for( std::chrono::milliseconds( 5 ) );
      }
      // Report from the run aggregate: it carries EVERY step (pre-completed
      // ones resolved from the checkpoint + the freshly executed remainder).
      const auto run = coordinator.runForPipeline( pipelineId );
      if ( run )
      {
        const auto plans = run->stepPlans();
        result.steps.reserve( plans.size() );
        bool anyFailed = false;
        for ( const auto &plan : plans )
        {
          StepResult stepResult;
          stepResult.operatorName = plan.operatorId;
          stepResult.success = ( plan.status == "Completed" );
          anyFailed = anyFailed || !stepResult.success;
          if ( !stepResult.success )
            stepResult.errorMessage = plan.status + ( plan.errorMessage.empty()
                                                        ? "" : ": " + plan.errorMessage );
          if ( !plan.outputLayerPath.empty() )
            stepResult.result["output"] = plan.outputLayerPath;
          result.steps.push_back( stepResult );
        }
        result.success = !anyFailed;
        if ( anyFailed && result.errorMessage.empty() )
        {
          // Carry the per-step verdicts: a plan can be non-Completed with
          // no errorMessage at all (Skipped or a still-non-terminal state
          // folded after the verdict), and "Resumed run failed" alone tells
          // the operator nothing about which step or why.
          std::string detail;
          for ( const auto &stepResult : result.steps )
          {
            if ( stepResult.success )
              continue;
            if ( !detail.empty() )
              detail += "; ";
            detail += stepResult.operatorName
                      + ( stepResult.errorMessage.empty() ? " (no detail recorded)"
                                                          : ": " + stepResult.errorMessage );
          }
          result.errorMessage = "Resumed run failed"
                                + ( detail.empty() ? std::string() : " [" + detail + "]" );
        }
        if ( result.success )
        {
          if ( m_dataManager )
          {
            // Registration order follows the data dependency (#727 RC3):
            // checkpoint-served (pre-crash) outputs are registered — asset
            // AND derivation — BEFORE the fresh resume pipeline's outputs,
            // because fresh steps consume them. The resuming process's
            // DataManager is brand-new, so the old order (fresh first)
            // built fresh derivations while the checkpoint-served input was
            // not yet an asset, stranding those edges in
            // unresolvedInputPaths forever.
            registerCheckpointServedOutputs( run.get() );
            registerStepOutputs( pipelineId );
          }
          reportLog( "info", "Resumed run completed: " + runId );
        }
        flushRecording( pipelineId );
        return result;
      }
      // No aggregate (defensive): fall back to the pipeline verdict.
      result.success = pipeInfo.isCompleted;
      result.errorMessage = pipeInfo.errorMessage.toStdString();
      flushRecording( pipelineId );
      return result;
    }

    if ( std::chrono::steady_clock::now() > deadline )
    {
      sicnu::TaskCenter::instance().cancelPipeline( pipelineId );
      result.errorMessage = "Resumed run timed out waiting for TaskCenter";
      reportLog( "error", result.errorMessage );
      flushRecording( pipelineId );
      return result;
    }
  }
}

bool RsPipelineRunner::validatePipelineJson( const Json::Value &pipelineJson,
                                             std::string *errorMessage )
{
  if ( !pipelineJson.isObject() )
  {
    if ( errorMessage )
      *errorMessage = "Root must be a JSON object";
    return false;
  }

  if ( !pipelineJson.isMember( "steps" ) || !pipelineJson["steps"].isArray() )
  {
    if ( errorMessage )
      *errorMessage = "Missing or invalid 'steps' array";
    return false;
  }

  const Json::Value &steps = pipelineJson["steps"];
  if ( static_cast<int>( steps.size() ) > kMaxPipelineSteps )
  {
    if ( errorMessage )
    {
      *errorMessage = "Pipeline exceeds maximum of " + std::to_string( kMaxPipelineSteps )
                      + " steps (got " + std::to_string( steps.size() ) + ")";
    }
    return false;
  }

  std::unordered_set<std::string> seenStepIds;
  for ( Json::ArrayIndex i = 0; i < steps.size(); ++i )
  {
    const Json::Value &step = steps[i];
    if ( !step.isObject() )
    {
      if ( errorMessage )
        *errorMessage = "Step " + std::to_string( i ) + " is not an object";
      return false;
    }
    if ( !step.isMember( "operator" ) || !step["operator"].isString() )
    {
      if ( errorMessage )
        *errorMessage = "Step " + std::to_string( i ) + " missing 'operator' string";
      return false;
    }
    if ( step.isMember( "params" ) && !step["params"].isObject() )
    {
      if ( errorMessage )
        *errorMessage = "Step " + std::to_string( i ) + " 'params' is not an object";
      return false;
    }
    // Workspace path containment is enforced post-expansion in
    // cliJsonToWorkflowDefinition (after ${VAR} expansion and CWD
    // resolution) — pre-expansion checks here would be bypassable
    // (issue #313) and are intentionally omitted.

    // Duplicate step ids must fail validation, not just conversion: the
    // conversion-time check alone lets an invalid pipeline pass validation
    // and surface only at submit (#634).
    std::string sid;
    if ( step.isMember( "id" ) && step["id"].isString() && !step["id"].asString().empty() )
      sid = step["id"].asString();
    else
      sid = "step_" + std::to_string( i );
    if ( !seenStepIds.insert( sid ).second )
    {
      if ( errorMessage )
        *errorMessage = "Duplicate step id: " + sid;
      return false;
    }
  }
  return true;
}

void RsPipelineRunner::reportProgress( int stepIndex, int totalSteps, double stepProgress,
                                       const std::string &message ) const
{
  if ( m_progressCallback )
    m_progressCallback( stepIndex, totalSteps, stepProgress, message );
}

void RsPipelineRunner::reportLog( const std::string &level, const std::string &message ) const
{
  if ( m_logCallback )
    m_logCallback( level, message );
}

} // namespace sicnu::cli
