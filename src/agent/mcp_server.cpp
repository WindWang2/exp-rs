#include "mcp_server.h"

#include "help/adapters/operator_help_source.h"
#include "help/help_composition.h"
#include "help/help_presenter.h"
#include "help/help_id.h"
#include "help/help_registry.h"

#include "agent_ops/ops_driver.h"
#include "agent/harness/harness_error.h"
#include "agent/harness/harness_actions.h"
#include "agent/harness/lab_copilot.h"
#include "agent/harness/plan_tools.h"
#include "agent/autonomy/autonomy_projection.h"
#include "agent/harness/recipe_catalog.h"  // track 02 WP B: prompts projection
#include "agent/tool_catalog/surface_redaction.h"
#include "workflow/workflow_run_coordinator.h"
#include "experiment/bridge/workflow_experiment_adapter.h"
#include "core/sicnu_logging.h"
#include "env_flag.h"

#include <optional>
#include "data/data_asset.h"
#include "data/data_manager.h"
#include "data/asset_types.h"
#include "data/derivation_record.h"
#include "operators/framework/rs_operator_registry.h"
#include "operators/framework/rs_schema.h"
#include "operators/framework/rs_operator.h"
#include "processing/framework/atomic_algorithm_registry.h"
#include "processing/framework/algorithm_search.h"
#include "processing/framework/provider_algorithm_adapter.h"
#include "processing/framework/algorithm_meta_store.h"
#include "operators/framework/json_params_converter.h"
#include "data/governance/workspace_service.h" // full WorkspaceService for the run-history store-path provider
#include "processing/framework/run_record_store.h"
#include "processing/framework/algorithm_preflight.h"
#include "data/raster/gdal_dataset_wrapper.h"
#include "shell/processing_job_adapter.h"
#include "workflow/workflow_run.h"
#include "interaction_tool_registry.h"
#include "agent/tool_catalog/agent_tool_catalog.h"
#include "agent/tool_catalog/agent_tool.h"
#include "agent/tool_catalog/meta_protocol_tools.h"
#include "agent/tool_catalog/surface_registry.h"
#include "agent/tool_catalog/workspace_containment.h"
#include "agent/tool_catalog/surface_progress.h"
#include "agent/tool_catalog/surface_redaction.h"
#include "agent/spatial_tools/governance_tools.h"
#include "agent/mcp_resources.h"
#include "agent/spatial_tools/governance_tools.h"
#include "processing/framework/output_catalog.h"
#include "workspace_state.h"
#include "agent/spatial_tools/spatial_tool.h"
#include "agent/data_platform_tools.h"

#include <algorithm>
#include <cstdio>
#include <optional>
#include <iostream>
#include <cstdlib>
#include <deque>
#include <limits>
#include <mutex>
#include <vector>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QDebug>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QCryptographicHash>
#include <QDateTime>
#include <QStringDecoder>
#include <qgis.h>
#include <json/json.h>

#include <QDir>
#include <QFileInfo>
#include <QProcessEnvironment>
#include <QRegularExpression>

#include <qgsapplication.h>
#include <qgsproject.h>
#include <qgsrasterlayer.h>
#include <qgsvectorlayer.h>
#include <qgsrasterdataprovider.h>
#include <qgsvectordataprovider.h>
#include <processing/qgsprocessingregistry.h>
#include <processing/qgsprocessingalgorithm.h>
#include <qgscoordinatereferencesystem.h>
#include <qgsrectangle.h>
#include <qgsfields.h>

namespace {

// Outputs-management phase-3 (WP B) session-key sequence: per-process
// counter so two McpServer instances (dual stdio hosts, test doubles)
// never collide on the subscription session key. File-scope so the
// constructor can use it; atomic so an off-thread construction stays
// well-defined (today all constructions are main-thread, R2-11).
std::atomic<int> outputResourceSessionSeq{ 0 };

// Prompts surface budgets (track 02 WP B): one page ≤ 100 descriptors, one
// rendered prompt ≤ 64 KiB — both enforced where the wire payload is built.
constexpr int kMaxPromptsPerPage = 100;
constexpr int kDefaultPromptsPerPage = 50;
constexpr int kMaxPromptRenderBytes = 64 * 1024;

/// Structured MCP tool error that preserves machine-readable codes in the
/// JSON-RPC error.data field without losing the human-facing message.
/// Derives from std::runtime_error so existing `catch (std::runtime_error&)`
/// handlers in tests and callers keep compiling.
struct McpToolError : public std::runtime_error
{
    QString errorCode;
    QString errorCategory;
    int rpcCode = -32000;
    bool retryable = false;
    // AG-10-F02: a failing tool may attach partial structured output
    // (whatever it produced before failing); forwarded as the tool result's
    // structuredContent so the caller sees the diagnostics, not just text.
    QVariantMap toolData;

    McpToolError( const QString &msg, const QString &code = QString(), const QString &category = QString(), int rpc = -32000, bool retryable_ = false )
      : std::runtime_error( msg.toUtf8().constData() )
      , errorCode( code )
      , errorCategory( category )
      , rpcCode( rpc )
      , retryable( retryable_ )
    {
    }
};

/// X-AG-05-F02: the MCP workflow runners used to reach the engine with no
/// autonomy gate while harness:execute_plan refused before the engine was
/// touched. Run every workflow-starting tool through the same gate; a
/// non-Allow decision throws the typed McpToolError with the policy reason.
static void enforceWorkflowAutonomyGate( const QString &toolName,
                                         const QVariantMap &arguments )
{
    const Json::Value jsonArgs = sicnu::processing::variantToJsonValue( arguments );
    const sicnu::agent::autonomy::AutonomyDecision decision =
        sicnu::agent::harness::decideToolExecution( toolName.toStdString(), jsonArgs );
    if ( decision.kind != sicnu::agent::autonomy::AutonomyDecisionKind::Allow )
    {
        throw McpToolError(
            QString::fromStdString( sicnu::agent::autonomy::autonomyReasonZh( decision.reasonCode ) ),
            QString::fromStdString( decision.reasonCode ),
            QStringLiteral( "validation" ) );
    }
}

QString mcpDataTypeToString( Qgis::DataType type ) {
    switch ( type ) {
        case Qgis::DataType::UnknownDataType: return QStringLiteral("Unknown");
        case Qgis::DataType::Byte: return QStringLiteral("Byte");
        case Qgis::DataType::Int8: return QStringLiteral("Int8");
        case Qgis::DataType::UInt16: return QStringLiteral("UInt16");
        case Qgis::DataType::Int16: return QStringLiteral("Int16");
        case Qgis::DataType::UInt32: return QStringLiteral("UInt32");
        case Qgis::DataType::Int32: return QStringLiteral("Int32");
        case Qgis::DataType::Float32: return QStringLiteral("Float32");
        case Qgis::DataType::Float64: return QStringLiteral("Float64");
        case Qgis::DataType::CInt16: return QStringLiteral("CInt16");
        case Qgis::DataType::CInt32: return QStringLiteral("CInt32");
        case Qgis::DataType::CFloat32: return QStringLiteral("CFloat32");
        case Qgis::DataType::CFloat64: return QStringLiteral("CFloat64");
        case Qgis::DataType::ARGB32: return QStringLiteral("ARGB32");
        case Qgis::DataType::ARGB32_Premultiplied: return QStringLiteral("ARGB32_Premultiplied");
        default: return QStringLiteral("Unknown");
    }
}

// DataManager-backed catalog helpers (#688): the catalog is the primary
// source for list_layers/describe_dataset; QgsProject only enriches with
// display state. Headless sessions hold no QgsProject layers at all.



/// Resolves a describe target (asset id, canonical path, or display name) to
/// a catalog asset; nullopt lets the caller fall back to QgsProject layers.

bool idHasAllowedPrefix(const QString &id, bool *isCustomTools = nullptr)
{
    // Policy moved verbatim to tool_catalog/surface_registry.cpp so the CLI
    // and the surface projection enforce the SAME allow-prefix set.
    return sicnu::agent::tool_catalog::surfaceIdAllowed(id, isCustomTools);
}

/// io: is a SHARED namespace: io:inspect/io:doctor are RSOperators, while
/// io:probe/io:capabilities/io:product/io:product_plan are registered spatial
/// tools (Foundation 5.0). Only the latter route through the spatial handler;
/// the operator ids keep the algorithm dispatch path (#1056).
/// Generalized into registry-truth routing: a tool id that resolves in the
/// SpatialToolRegistry routes to the spatial handler REGARDLESS of prefix —
/// the hand-maintained prefix chains kept missing each new registry family
/// (io:, then solution:/style:/template:). The allow-list is enforced at the
/// call site, so an unallowed prefix inside the registry still cannot route.
bool isSpatialRegistryTool(const QString &toolId)
{
    auto &registry = sicnu::agent::spatial_tools::SpatialToolRegistry::instance();
    registry.registerBuiltinTools();
    return registry.find(toolId.toStdString()).has_value();
}

/// Resolve a path for workspace checks. Relative paths are allowed without check.
/// Absolute paths must canonicalize under workspace root.
bool absolutePathOutsideWorkspace(const QString &pathValue, const QString &workspaceRoot, QString *detail)
{
    // Containment policy moved verbatim to tool_catalog/surface_registry.cpp
    // (surfacePathOutsideWorkspace) so the data-platform store/artifact
    // handlers enforce the SAME workspace rule this gate validates with —
    // one authority, no second copy of the canonicalization policy.
    return sicnu::agent::tool_catalog::surfacePathOutsideWorkspace(pathValue, workspaceRoot, detail);
}

/// Free-text argument slots: their content is caller prose that tools persist
/// or echo verbatim (audit notes, error detail, provenance echoes) — never a
/// filesystem slot the tool opens. Scanning them as paths rejected whole
/// calls whose note/error_message/provenance merely CONTAINED an absolute
/// path or URL (mission:advance, spatial:assess_result), with a misleading
/// PATH_OUTSIDE_WORKSPACE. Exact key names only: an unknown key stays
/// scanned (fail-closed), so a path slot can never be exempted by accident.
bool isFreeTextSlot(const QString &key)
{
    static const QSet<QString> kFreeText = {
        QStringLiteral("note"),
        QStringLiteral("notes"),
        QStringLiteral("error_message"),
        QStringLiteral("errorMessage"),
        QStringLiteral("error_code"),
        QStringLiteral("errorCode"),
        QStringLiteral("provenance"), // echo object (algorithm/params/inputs)
        QStringLiteral("goal"),
        QStringLiteral("intent"),
        QStringLiteral("description"),
        QStringLiteral("reason"),
        QStringLiteral("detail"),
        QStringLiteral("details"),
        QStringLiteral("message"),
        QStringLiteral("comment"),
        QStringLiteral("comments"),
        QStringLiteral("summary"),
        QStringLiteral("prompt"),
        QStringLiteral("instructions"),
        QStringLiteral("text"),
        QStringLiteral("label"),
        QStringLiteral("title"),
    };
    return kFreeText.contains( key );
}

bool collectOutsideWorkspace(const QVariant &value, const QString &workspaceRoot, QString *detail,
                             const QString &key = QString())
{
    // Free-text slots are prose, not path candidates (see isFreeTextSlot).
    // The WHOLE subtree is exempt: a provenance echo object carries caller
    // text (algorithm/params/inputs) that tools persist or echo, never open.
    if (!key.isEmpty() && isFreeTextSlot(key))
        return false;
    if (value.userType() == QMetaType::QString) {
        return absolutePathOutsideWorkspace(value.toString(), workspaceRoot, detail);
    }
    if (value.userType() == QMetaType::QVariantList) {
        const QVariantList list = value.toList();
        for (const QVariant &item : list) {
            if (collectOutsideWorkspace(item, workspaceRoot, detail, key))
                return true;
        }
        return false;
    }
    if (value.userType() == QMetaType::QVariantMap) {
        const QVariantMap map = value.toMap();
        for (auto it = map.constBegin(); it != map.constEnd(); ++it) {
            if (collectOutsideWorkspace(it.value(), workspaceRoot, detail, it.key()))
                return true;
        }
        return false;
    }
    return false;
}

// ---------------------------------------------------------------------------
// Meta-tool catalog for tools/list: the table moved verbatim to
// tool_catalog/meta_protocol_tools.{h,cpp} so the surface projection (CLI
// `tools`, get_tool_schema fallback) consumes the SAME table. tools/list
// below renders it through collectSurfaceTools() — the union projection.
// ---------------------------------------------------------------------------

/// MCP response envelope for a TaskCenter task: mcpStatusForTask shape plus
/// the execution/algorithm identity echoed from the caller's execution id.
/// When the DataManager is available and the task completed, resolves the
/// committed asset id (via the derivation record's task reference) so agents
/// can continue to get_lineage(asset_id) — the execute→status→lineage loop.
QVariantMap executionStatusResponse( sicnu::data::DataManager *dataManager,
                                     const QString &executionId,
                                     const sicnu::AlgorithmTaskInfo &info )
{
    QVariantMap result = mcpStatusForTask(info);
    result[QStringLiteral("execution_id")] = executionId;
    result[QStringLiteral("algorithm_id")] = info.algorithmId;
    // Asset resolution (#634): the committed payload already carries the
    // asset id (both committers stamp it); the provenance scan below is a
    // FALLBACK that walked every asset x provenance() per poll - O(N) on
    // every get_execution_status. Only run it when the payload lacks the id
    // AND the catalog is small enough for the scan to be cheap.
    const QVariant payloadAssetId = result.value( QStringLiteral( "result" ) ).toMap()
                                        .value( QStringLiteral( "assetId" ) );
    if ( dataManager && info.status == sicnu::TaskStatus::Completed
         && payloadAssetId.toString().isEmpty() )
    {
        const QString taskRef = QString::number( info.taskId );
        const auto snapshots = dataManager->assets();
        if ( snapshots.size() <= 200 )
        {
            for ( const auto &snapshot : snapshots )
            {
                const auto prov = dataManager->provenance( snapshot.id() );
                if ( prov && prov->taskReference == taskRef )
                {
                    result[QStringLiteral("asset_id")] = snapshot.id().toString();
                    result[QStringLiteral("asset_name")] = snapshot.displayName();
                    break;
                }
            }
        }
    }
    return result;
}

/// Page size for the paginated list endpoints: absent/invalid limit means the
/// documented default (50), explicit values clamp to 1..500 (#701 review P0:
/// qBound(1, 0, 500) collapsed "no limit given" to a single-entry page).
static int mcpPageLimit(int requested)
{
    if (requested <= 0)
        return 50;
    return qBound(1, requested, 500);
}

/// Map key for the per-request cancel bookkeeping. JSON-RPC 2.0 ids are
/// numbers OR strings (#644) and QVariant::toString() collapses numeric 5 and
/// string "5" onto "5" — one request's cancel then fired the OTHER request's
/// task and consumed its one-shot map entry. The key must carry the id's
/// type (R18-C C05). JSON parsing yields Double for numbers, QString for
/// strings, so the metatype discriminates reliably at both the arming and
/// the notifications/cancelled side.
/// Typed cursor extraction for the paginated list tools: cursors are
/// numeric (nextCursor emits them as numbers); a non-numeric cursor is a
/// client contract violation and throws a typed refusal instead of the old
/// silent rewind to page 0 that hid pagination bugs (R18-C C01, same rule
/// as the tools/list method handler).
static int mcpTypedCursor( const QVariantMap &arguments, const QString &toolName )
{
    const QString raw = arguments.value( QStringLiteral( "cursor" ) ).toString();
    if ( raw.isEmpty() )
        return 0;
    bool ok = false;
    const int parsed = raw.toInt( &ok );
    if ( !ok || parsed < 0 )
        throw McpToolError(
            QStringLiteral( "%1: cursor must be a non-negative integer, got: %2" )
                .arg( toolName, raw.left( 64 ) ),
            QStringLiteral( "INVALID_PARAMETER" ),
            QStringLiteral( "validation" ) );
    return parsed;
}

static QString rpcCancelMapKey(const QVariant &id)
{
    const auto t = id.userType();
    if (t == QMetaType::Double || t == QMetaType::Float || t == QMetaType::Int
        || t == QMetaType::UInt || t == QMetaType::Long || t == QMetaType::ULong
        || t == QMetaType::LongLong || t == QMetaType::ULongLong || t == QMetaType::Short
        || t == QMetaType::UShort)
        // 'g' with 17 significant digits: round-trippable for every double, so
    // distinct numeric ids cannot collide onto one key (the default 6-digit
    // formatting collapsed e.g. 1234567 and 1234568 onto "n:1.23457e+06",
    // and the bounded map OVERWRITES duplicates — R18-C R2 F1).
    return QStringLiteral("n:%1").arg(QString::number(id.toDouble(), 'g', 17));
    return QStringLiteral("s:%1").arg(id.toString());
}

/// Attaches the ADR 0122 algorithm catalog sidecar (task/input/output/gpu/
/// accuracy) to a discovery entry when a manifest exists for the id. The
/// store loads data/processing/algorithm_meta/*.json once per process.
void attachCatalogEntry( QVariantMap &algMap, const QString &id )
{
    // One-time lazy load of data/processing/algorithm_meta/*.json.
    static const bool kMetaLoaded = [] {
        sicnu::processing::AlgorithmMetaStore::instance().loadDefaults();
        return true;
    }();
    Q_UNUSED( kMetaLoaded )
    // #707: the descriptor is the single source of truth — resolve the
    // sidecar against it so contradicting capability fields (the historical
    // "sidecar says no GPU" drift) cannot reach agents. Drift is logged.
    const auto adapter = sicnu::processing::AtomicAlgorithmRegistry::instance().findAdapter(
        id.toStdString() );
    const auto &store = sicnu::processing::AlgorithmMetaStore::instance();
    std::optional<sicnu::processing::AlgorithmMetaEntry> entry;
    if ( adapter )
    {
        std::vector<std::string> drift;
        entry = store.resolveAgainstDescriptor( id.toStdString(),
                                                adapter->descriptor().agentMetadata, &drift );
        for ( const auto &d : drift )
        {
            qWarning() << "[mcp] algorithm capability drift resolved:" << id << QString::fromStdString( d );
        }
    }
    else
    {
        entry = store.find( id.toStdString() );
    }
    if ( entry )
        algMap[QStringLiteral("catalog")] = sicnu::processing::jsonValueToVariant( entry->toJson() );
}

} // namespace

QVariantMap mcpStatusForTask(const sicnu::AlgorithmTaskInfo &info)
{
    QVariantMap result;
    switch (info.status) {
    case sicnu::TaskStatus::Completed:
        result[QStringLiteral("status")] = QStringLiteral("completed");
        if (!info.resultPayload.isNull()) {
            result[QStringLiteral("result")] = sicnu::processing::jsonValueToVariant(info.resultPayload);
        }
        break;
    case sicnu::TaskStatus::Failed:
        result[QStringLiteral("status")] = QStringLiteral("failed");
        result[QStringLiteral("errorMessage")] = info.errorMessage;
        break;
    case sicnu::TaskStatus::Canceled:
        result[QStringLiteral("status")] = QStringLiteral("canceled");
        break;
    case sicnu::TaskStatus::Queued:
    case sicnu::TaskStatus::Running:
    case sicnu::TaskStatus::Paused:
    default:
        result[QStringLiteral("status")] = QStringLiteral("running");
        break;
    case sicnu::TaskStatus::WaitingResource:
        result[QStringLiteral("status")] = QStringLiteral("waiting_resource");
        break;
    case sicnu::TaskStatus::Cancelling:
        result[QStringLiteral("status")] = QStringLiteral("cancelling");
        break;
    }
    result[QStringLiteral("progress")] = info.progressPercentage;
    if (!info.logBuffer.isEmpty())
        result[QStringLiteral("progressText")] = info.logBuffer.last();
    return result;
}

// StdinReader implementation
void StdinReader::requestStop()
{
    m_stopRequested = true;
}

void StdinReader::run()
{
    // #701: std::getline buffered the WHOLE line before the size check, so a
    // hostile/garbled peer could make the process buffer gigabytes before the
    // 4 MiB guard ever ran. istream::getline into a fixed buffer caps the
    // allocation up front; an oversized line sets failbit and is discarded
    // without ever being stored.
    constexpr std::streamsize kMaxMcpLine = 4 * 1024 * 1024;
    std::vector<char> buffer( static_cast<size_t>( kMaxMcpLine ) + 1, '\0' );
    while ( !m_stopRequested )
    {
        std::cin.getline( buffer.data(), kMaxMcpLine + 1 );
        if ( std::cin.fail() )
        {
            // Clean end-of-input: getline extracted zero characters because
            // the stream is exhausted (eofbit|failbit). That is not an
            // overlong line — emit nothing and stop. Previously this fell
            // into the sentinel branch and the server answered every normal
            // shutdown with a bogus "-32700 line too long" (id:null).
            if ( std::cin.eof() && std::cin.gcount() == 0 )
                break;
            // #1693: an "exact-boundary line" rescue branch used to live
            // here (fail() && gcount()==kMaxMcpLine → peek for '\n'). It
            // was dead code: istream::getline checks the DELIMITER before
            // the n-1 limit, so storing exactly kMaxMcpLine chars followed
            // by '\n' extracts the delimiter WITHOUT setting failbit (the
            // non-fail path below delivers it), and hitting EOF after
            // kMaxMcpLine stored chars sets eofbit, not failbit. Reaching
            // fail() with gcount()==kMaxMcpLine therefore means the next
            // character is neither '\n' nor EOF — the line is genuinely
            // over the cap and belongs to the sentinel path below.
            // Unrecoverable stream error (badbit): clear() cannot repair a
            // broken streambuf — without this the loop spins emitting
            // sentinels forever on a dead stdin.
            if ( std::cin.bad() )
                break;
            std::cin.clear();
            std::cin.ignore( std::numeric_limits<std::streamsize>::max(), '\n' );
            emit lineRead( QStringLiteral( "__MCP_LINE_TOO_LONG__" ) );
            // An overlong line that ended AT EOF leaves no further input:
            // without this break the loop would spin emitting TOO_LONG.
            if ( std::cin.eof() )
                break;
            continue;
        }
        if ( std::cin.eof() )
        {
            // A final frame without a trailing newline still counts: getline
            // stored it before hitting EOF (review P2 — the old getline loop
            // delivered it; dropping it loses the last request).
            if ( buffer.data()[0] != '\0' )
            {
                const QString line = QString::fromUtf8( buffer.data() ).trimmed();
                if ( !line.isEmpty() )
                    emit lineRead( line );
            }
            break;
        }
        // JSON-RPC frames are UTF-8.
        QString line = QString::fromUtf8( buffer.data() ).trimmed();
        if ( !line.isEmpty() )
        {
            emit lineRead( line );
        }
    }
}

// McpServer implementation
McpServer::McpServer(QObject *parent)
    : QObject(parent)
{
    // Outputs-management phase-3 (WP B): THIS connection's subscription
    // session key (GOAL autonomy default 1). Unique per instance so a
    // second server in the same process never addresses our subscriptions;
    // a multi-session transport rebinds via setResourcesSessionId().
    m_resourcesSessionId = QStringLiteral("stdio-%1-%2")
                               .arg(QCoreApplication::applicationPid())
                               .arg(outputResourceSessionSeq.fetch_add(1) + 1);
    ProcessingJobAdapter::registerProcessingJobExecutor();
    mDispatcher.setSourceTag(QStringLiteral("mcp"));
    mDispatcher.setInteractionActionHandler([](const std::string &name, const Json::Value &args) {
        return sicnu::agent::InteractionToolRegistry::instance().execute(name, args);
    });
    // Surface-11 progress relay: TaskCenter is the execution authority; the
    // server only projects its updates into notifications/progress for
    // subscribed calls. Signal delivery outside TaskCenter's mutex is a
    // documented invariant, so reading the snapshot here is safe.
    connect(&sicnu::TaskCenter::instance(), &sicnu::TaskCenter::taskUpdated,
            this, &McpServer::onTaskUpdated);
    // Outputs-management phase-2 (WP A): the coalesced list_changed flush.
    // Started on demand when an event anchors the merge window (GOAL default
    // 4); the projector owns the window math, the timer only drives flushes.
    m_outputListChangedTimer = new QTimer(this);
    m_outputListChangedTimer->setSingleShot(true);
    // Precise: the merge window is a protocol boundary, not a UI nicety —
    // a coarse timer waking early must not race the deadline check (the
    // flush re-arms for the remainder when it does).
    m_outputListChangedTimer->setTimerType(Qt::PreciseTimer);
    m_outputListChangedTimer->setInterval(sicnu::agent::kOutputListChangedMergeMs);
    connect(m_outputListChangedTimer, &QTimer::timeout,
            this, &McpServer::flushResourceListChanged);
}

void McpServer::flushExperimentRecording()
{
    if (m_experimentMonitor)
        m_experimentMonitor->flush();
}

McpServer::~McpServer()
{
    // Outputs-management phase-3 (WP B): connection teardown drops THIS
    // session's subscriptions only — a sibling connection's (or a test
    // double's) subscriptions survive.
    dropResourcesSession();
    // R29-T03 WP06: stop the serialized session worker BEFORE anything else
    // — a session mid-run keeps producing envelopes into the table. The
    // cancel-first order bounds the join: requestCancel is the
    // coordinator's documented cross-thread atomic and reaches the live
    // session through the loop's cancel-aware sliced poll (the same
    // destructor idiom the Control Center dock uses); without it, a host
    // dying mid-run would block here for the run's remaining minutes
    // (R1-P2E).
    if (mAgentSessionWorker.joinable())
    {
        if (m_agentOpsDriver)
            m_agentOpsDriver->apply("cancel", {});
        {
            std::lock_guard<std::mutex> lock(mAgentSessionTaskMutex);
            mAgentSessionWorkerQuit = true;
        }
        mAgentSessionTaskCv.notify_all();
        mAgentSessionWorker.join();
    }
    // Recording is bound to the server lifetime: drain queued lifecycle
    // events so a run completing right before shutdown is still recorded
    // (the coordinator emits queued; without this, the terminal transition
    // would wait for the next enable()'s reconciliation).
    if (m_experimentMonitor)
        m_experimentMonitor->flush();
    if (mReader)
    {
        mReader->requestStop();
        mReader->quit();
        if (!mReader->wait(1000))
        {
            // The reader is parked in a blocking std::cin.getline that no
            // cross-thread signal can unblock. QThread::terminate()
            // (TerminateThread) could kill it mid-read while it holds the
            // CRT stdin stream lock or a heap lock, leaving every later
            // std::cin/std::cout user in this process deadlocked or worse
            // (#1452). Abandon it instead: QThread has no detach(), so the
            // object is deliberately released from the parent chain and
            // NEVER deleted (deleting a running QThread is fatal) — the
            // parked reader is inert (a line arriving after shutdown is
            // discarded with its receiver disconnected) and the thread dies
            // with the process.
            qWarning("McpServer: stdin reader parked in a blocking read; "
                     "abandoning it instead of terminating");
            mReader->setParent(nullptr);
            mReader->disconnect();
            mReader = nullptr;
        }
    }
}

QString McpServer::installWorkspaceSandbox()
{
    namespace containment = sicnu::agent::tool_catalog::containment;
    const auto publishWorkspace = [](const QString &workspace) {
#ifdef Q_OS_WIN
        // qputenv takes native narrow bytes on Windows. Passing UTF-8 here
        // corrupts an inherited Unicode root before start() re-reads it.
        // Update both the wide CRT and Win32 environment for all consumers.
        (void)_wputenv_s(L"SICNU_MCP_WORKSPACE", workspace.toStdWString().c_str());
#else
        qputenv("SICNU_MCP_WORKSPACE", workspace.toUtf8());
#endif
    };
    const QString configured = qEnvironmentVariable("SICNU_MCP_WORKSPACE").trimmed();
    const QString root = containment::effectiveMcpWorkspaceRoot();
    const QString canonical = containment::canonicalWorkspaceRoot(root);
    if (canonical.isEmpty() || !QFileInfo(canonical).isDir())
    {
        // Fail closed: keep the (unresolvable) root so every path argument
        // is rejected, and say so loudly instead of silently opening up.
        publishWorkspace(root);
        std::cerr << "MCP workspace sandbox: '" << root.toStdString()
                  << "' does not exist; file-path tool arguments will be rejected" << std::endl;
        return root;
    }
    // Publish the effective root so every downstream consumer that reads the
    // variable directly (data-platform anchoring, exprs external-process
    // effect policy, governance store) enforces the SAME sandbox.
    publishWorkspace(canonical);
    // Review P1-2: relative path arguments are VALIDATED against the
    // workspace, so they must also be OPENED against it. Algorithms receive
    // the raw strings and open them relative to the process CWD, so the MCP
    // process runs with the workspace as its working directory — check and
    // use resolve against the same base by construction.
    if (QDir::current().canonicalPath() != canonical && !QDir::setCurrent(canonical))
    {
        // Relative arguments are validated against the workspace and opened
        // from the process CWD. If the CWD cannot move, refuse them. The
        // flag is ASCII; qputenv is safe here (unlike SICNU_MCP_WORKSPACE).
        qputenv("SICNU_MCP_RELATIVE_DENY", "1");
        std::cerr << "MCP workspace sandbox: cannot chdir into '" << canonical.toStdString()
                  << "'; relative path arguments are rejected" << std::endl;
    }
    else
    {
        qunsetenv("SICNU_MCP_RELATIVE_DENY");
    }
    // main() installs the sandbox before start() re-asserts it: log once.
    static QString announced;
    if (announced != canonical)
    {
        announced = canonical;
        std::cerr << "MCP workspace sandbox: " << canonical.toStdString()
                  << (configured.isEmpty() ? " (default; set SICNU_MCP_WORKSPACE to change)" : "")
                  << std::endl;
    }
    return canonical;
}

void McpServer::start(QCoreApplication *app)
{
    installWorkspaceSandbox();
    ProcessingJobAdapter::registerProcessingJobExecutor();
    // ADR 0213 follow-up: an MCP-server process must persist run records
    // across sessions, so it opts into the governance DB through the
    // process-wide store-path provider (headless processes stay
    // session-local without this; an unresolvable path keeps the
    // memory-only fallback). Pure wiring — no new execution path.
    sicnu::run_history::setRunRecordStorePathProvider( []() -> std::string {
        sicnu::workspace::WorkspaceService *service =
            sicnu::agent::AgentServices::instance().workspaceService();
        if ( !service || !service->isStoreOpen() )
            return {};
        return service->storePath().toStdString();
    } );
    mApp = app;
    mReader = new StdinReader(this);
    connect(mReader, &StdinReader::lineRead, this, &McpServer::onLineRead);
    if (mApp)
        connect(mReader, &QThread::finished, mApp, &QCoreApplication::quit);
    mReader->start();
    // Outputs-management phase-2 (WP A): relay generated-output lifecycle
    // events into the resource subscriptions (no-op without a DataManager —
    // subscriptions simply never fire).
    wireOutputNotifications();
    SICNU_LOG_SUCCESS(SicnuLogTags::MCP, "MCP Server started on stdio");
}

void McpServer::onLineRead(const QString &line)
{
    if (line == QStringLiteral("__MCP_LINE_TOO_LONG__"))
    {
        sendError(QVariant(), -32700, QStringLiteral("Parse error: line too long (exceeds 4 MiB)"));
        return;
    }
    QJsonParseError error;
    QJsonDocument doc = QJsonDocument::fromJson(line.toUtf8(), &error);
    if (error.error != QJsonParseError::NoError)
    {
        sendError(QVariant(), -32700, QStringLiteral("Parse error: ") + error.errorString());
        return;
    }

    if (!doc.isObject())
    {
        sendError(QVariant(), -32600, QStringLiteral("Invalid Request: expected JSON object"));
        return;
    }

    handleRequest(doc.object().toVariantMap());
}

void McpServer::handleRequest(const QVariantMap &request)
{
    QVariant id = request.value(QStringLiteral("id"));
    const bool isNotification = !request.contains(QStringLiteral("id"));
    // JSON-RPC 2.0: an explicit "id": null identifies a REQUEST that must be
    // answered with "id": null; only an ABSENT id means notification. An
    // absent id arrives here as an invalid QVariant and an explicit null as
    // an invalid one too, so tag the latter with a valid Nullptr variant —
    // QJsonValue::fromVariant serializes it as null (#644).
    if ( !isNotification && !id.isValid() )
        id = QVariant::fromValue<std::nullptr_t>( nullptr );
    QString method = request.value(QStringLiteral("method")).toString();
    QVariantMap params = request.value(QStringLiteral("params")).toMap();

    // JSON-RPC 2.0: "method" is REQUIRED. A frame without one is not a
    // valid request, so it answers -32600 Invalid Request — routing it into
    // the unknown-method branch would report -32601, implying an empty
    // method name exists to be not found (Track 9 protocol hardening).
    // The check precedes the -32002 gate on purpose: Invalid Request ranks
    // the FRAME, the gate ranks requests, and a method-less frame is not a
    // request the gate could rank (review P2). Notifications stay silent
    // (nothing to answer to).
    if ( method.isEmpty() )
    {
        if ( !isNotification )
            sendError( id, -32600, QStringLiteral( "Invalid Request: missing method" ) );
        return;
    }

    // MCP spec: requests other than initialize/ping before the handshake
    // are rejected with -32002 Server not initialized (#701.7) — the old
    // server answered everything, so a mis-ordered client got confusing
    // half-valid responses instead of the protocol error.
    if ( !m_initialized && method != QStringLiteral( "initialize" )
         && method != QStringLiteral( "ping" ) && !method.startsWith( QStringLiteral( "notifications/" ) ) )
    {
        sendError( id, -32002, QStringLiteral( "Server not initialized" ) );
        return;
    }

    // #1186: never echo client-controlled method/id verbatim — CRLF/ANSI can
    // forge subsequent log lines. Keep a printable single-line scrub.
    const auto scrub = []( QString text ) {
      QString out;
      out.reserve( text.size() );
      for ( const QChar ch : text )
      {
        const ushort u = ch.unicode();
        if ( u < 0x20 || u == 0x7F || u == 0x1B )
          out += QLatin1Char( ' ' );
        else
          out += ch;
      }
      if ( out.size() > 128 )
        out = out.left( 128 ) + QLatin1String( "…" );
      return out;
    };
    SICNU_LOG_INFO( SicnuLogTags::MCP,
                    QStringLiteral( "MCP request: %1 (id=%2)" )
                      .arg( scrub( method ), scrub( id.toString() ) ) );

    if (method == QStringLiteral("initialize"))
    {
        QVariantMap result;
        // MCP spec version negotiation: the server responds with the latest
        // version IT supports (not an echo); a client that cannot handle it
        // disconnects. This build speaks exactly one version, so the
        // response is that version regardless of the request.
        static const QString kSupportedVersion = QStringLiteral("2024-11-05");
        Q_UNUSED(params.value(QStringLiteral("protocolVersion")))
        result[QStringLiteral("protocolVersion")] = kSupportedVersion;
        m_initialized = true;

        QVariantMap capabilities;
        QVariantMap toolsCap;
        toolsCap[QStringLiteral("listChanged")] = false;
        capabilities[QStringLiteral("tools")] = toolsCap;
        // Track 02 WP B: prompts are live (recipe-catalog projection below).
        QVariantMap promptsCap;
        promptsCap[QStringLiteral("listChanged")] = false;
        capabilities[QStringLiteral("prompts")] = promptsCap;
        result[QStringLiteral("capabilities")] = capabilities;

        QVariantMap serverInfo;
        serverInfo[QStringLiteral("name")] = QStringLiteral("exp-rs-mcp");
        serverInfo[QStringLiteral("version")] = QStringLiteral("1.0.0");
        result[QStringLiteral("serverInfo")] = serverInfo;

        // MCP initialize supports an instructions field (#701): document the
        // path-resolution rule every tool shares so clients do not have to
        // discover it from a rejection message.
        result[QStringLiteral("instructions")] = QStringLiteral(
            "File path arguments accept absolute paths or paths relative to the "
            "server's workspace directory (SICNU_MCP_WORKSPACE, defaulting to the "
            "server's working directory); paths resolving outside it are rejected. "
            "Committed outputs are registered in the data catalog and are listed "
            "by data:list_layers even when not displayed on a map.");

        sendResponse(id, result);
    }
    else if (method == QStringLiteral("notifications/cancelled"))
    {
        // MCP cancellation notification (#634): the client dropped a request
        // (e.g. user abort). Best-effort: when the cancelled request id maps
        // to a known tools/call execution, cancel its task so server-side
        // work actually stops.
        // MCP spec: notifications/cancelled carries { requestId } in params.
        // The params form is authoritative; the top-level form is accepted as
        // a defensive fallback (pre-spec clients, #645).
        const QVariantMap cancelledParams = request.value(QStringLiteral("params")).toMap();
        // The map key must be derived from the TYPED requestId variant, not
        // its toString(): numeric 5 and string "5" are distinct JSON-RPC ids
        // (#644) and must stay cancellable independently (R18-C C05).
        QVariant cancelledRequestId = cancelledParams.value(QStringLiteral("requestId"));
        if (cancelledRequestId.isNull() || !cancelledRequestId.isValid())
            cancelledRequestId = request.value(QStringLiteral("requestId"));
        QVariantMap cancelledInfo = request.value(QStringLiteral("requestInfo")).toMap();
        Q_UNUSED(cancelledInfo)
        const QString cancelledRpcId = rpcCancelMapKey(cancelledRequestId);
        if ( !cancelledRequestId.toString().isEmpty() || cancelledRequestId.userType() == QMetaType::Double )
        {
            const long taskId = m_cancelledRequestTasks.value( cancelledRpcId, -1 );
            if ( taskId > 0 )
                sicnu::TaskCenter::instance().cancelTask( taskId );
            // run_workflow / resume_workflow own a tracked pipeline rather
            // than a single task: cancel through the coordinator (the same
            // path the GUI shell uses) so the run folds to Canceled with a
            // durable checkpoint instead of only stopping the tasks. The
            // fallback covers an untracked pipeline id (#R14-C).
            const long pipelineId = m_cancelledRequestPipelines.value( cancelledRpcId, -1 );
            if ( pipelineId > 0
                 && !sicnu::workflow::WorkflowRunCoordinator::instance().cancelRun( pipelineId ) )
                sicnu::TaskCenter::instance().cancelPipeline( pipelineId );
            // Cancellation is one-shot: consume the entry so the map cannot
            // grow without bound (#644).
            m_cancelledRequestTasks.remove( cancelledRpcId );
            m_cancelledRequestPipelines.remove( cancelledRpcId );
        }
        // Notifications never get a response.
        return;
    }
    else if (method == QStringLiteral("notifications/initialized"))
    {
        SICNU_LOG_INFO(SicnuLogTags::MCP, QStringLiteral("MCP client initialized notification received"));
        return;
    }
    else if (method == QStringLiteral("ping"))
    {
        QVariantMap result;
        sendResponse(id, result);
    }
    else if (method == QStringLiteral("resources/list"))
    {
        // Same guard discipline as tools/call: resource collection touches
        // the governance stores and the filesystem — an exception must
        // degrade to a JSON-RPC internal error, never escape and terminate
        // the process.
        try
        {
            sendResourceList(id, params);
        }
        catch ( const std::exception &e )
        {
            if ( !isNotification )
                sendError( id, -32603,
                           QStringLiteral( "resources/list failed: " ) + QString::fromUtf8( e.what() ) );
        }
        catch ( ... )
        {
            if ( !isNotification )
                sendError( id, -32603, QStringLiteral( "resources/list failed" ) );
        }
    }
    else if (method == QStringLiteral("resources/read"))
    {
        try
        {
            sendResourceRead(id, params);
        }
        catch ( const std::exception &e )
        {
            if ( !isNotification )
                sendError( id, -32603,
                           QStringLiteral( "resources/read failed: " ) + QString::fromUtf8( e.what() ) );
        }
        catch ( ... )
        {
            if ( !isNotification )
                sendError( id, -32603, QStringLiteral( "resources/read failed" ) );
        }
    }
    else if (method == QStringLiteral("resources/templates/list"))
    {
        try
        {
            const Json::Value templates = sicnu::agent::outputResourceTemplates();
            const QByteArray raw = QByteArray::fromStdString( Json::writeString( Json::StreamWriterBuilder(), templates ) );
            QVariantMap result;
            result.insert( QStringLiteral("resourceTemplates"),
                           QJsonDocument::fromJson( raw ).toVariant() );
            sendResponse(id, result);
        }
        catch ( const std::exception &e )
        {
            if ( !isNotification )
                sendError( id, -32603,
                           QStringLiteral( "resources/templates/list failed: " ) + QString::fromUtf8( e.what() ) );
        }
        catch ( ... )
        {
            if ( !isNotification )
                sendError( id, -32603, QStringLiteral( "resources/templates/list failed" ) );
        }
    }
    else if (method == QStringLiteral("resources/subscribe"))
    {
        // Outputs-management phase-2 (WP A). Same guard discipline as
        // resources/list|read: subscription bookkeeping must degrade to a
        // JSON-RPC internal error, never escape and terminate the process.
        try
        {
            sendResourceSubscribe(id, params);
        }
        catch ( const std::exception &e )
        {
            if ( !isNotification )
                sendError( id, -32603,
                           QStringLiteral( "resources/subscribe failed: " ) + QString::fromUtf8( e.what() ) );
        }
        catch ( ... )
        {
            if ( !isNotification )
                sendError( id, -32603, QStringLiteral( "resources/subscribe failed" ) );
        }
    }
    else if (method == QStringLiteral("resources/unsubscribe"))
    {
        try
        {
            sendResourceUnsubscribe(id, params);
        }
        catch ( const std::exception &e )
        {
            if ( !isNotification )
                sendError( id, -32603,
                           QStringLiteral( "resources/unsubscribe failed: " ) + QString::fromUtf8( e.what() ) );
        }
        catch ( ... )
        {
            if ( !isNotification )
                sendError( id, -32603, QStringLiteral( "resources/unsubscribe failed" ) );
        }
    }
    else if (method == QStringLiteral("prompts/list"))
    {
        // Track 02 WP B: recipe-catalog projection. Same pagination protocol
        // as tools/list (#643): numeric cursor refusals are typed (-32602),
        // opt-in pagination via limit, one page ≤ kMaxPromptsPerPage.
        int promptsCursor = 0;
        const QString rawPromptCursor = params.value(QStringLiteral("cursor")).toString();
        if (!rawPromptCursor.isEmpty())
        {
            bool cursorOk = false;
            const int parsedCursor = rawPromptCursor.toInt(&cursorOk);
            if (!cursorOk || parsedCursor < 0)
            {
                sendError(id, -32602,
                          QStringLiteral("prompts/list: cursor must be a non-negative integer, got: %1")
                              .arg(rawPromptCursor.left(64)));
                return;
            }
            promptsCursor = parsedCursor;
        }
        int promptsLimit = params.value(QStringLiteral("limit")).toInt();
        promptsLimit = promptsLimit > 0 ? qBound(1, promptsLimit, kMaxPromptsPerPage)
                                        : kDefaultPromptsPerPage;
        // Same typed mapping as prompts/get: a catalog read must never let a
        // jsoncpp LogicError (hostile recipe document) escape a Qt slot.
        try
        {
            sendResponse(id, handlePromptsList(promptsLimit, promptsCursor));
        }
        catch (const McpToolError &e)
        {
            sendError(id, e.rpcCode, QString::fromUtf8(e.what()));
        }
        catch (const std::exception &e)
        {
            sendError(id, -32602, QString::fromUtf8(e.what()));
        }
    }
    else if (method == QStringLiteral("prompts/get"))
    {
        const QString promptName = params.value(QStringLiteral("name")).toString();
        if (promptName.isEmpty())
        {
            sendError(id, -32602, QStringLiteral("prompts/get: name is required"));
            return;
        }
        const QVariant rawPromptArguments = params.value(QStringLiteral("arguments"));
        if (rawPromptArguments.isValid() && !rawPromptArguments.isNull() &&
            rawPromptArguments.type() != QVariant::Map)
        {
            sendError(id, -32602, QStringLiteral("prompts/get 'arguments' must be an object"));
            return;
        }
        const QVariantMap promptArguments = rawPromptArguments.toMap();
        try
        {
            sendResponse(id, handlePromptsGet(promptName, promptArguments));
        }
        catch (const McpToolError &e)
        {
            sendError(id, e.rpcCode, QString::fromUtf8(e.what()));
        }
        catch (const std::exception &e)
        {
            sendError(id, -32602, QString::fromUtf8(e.what()));
        }
    }
    else if (method == QStringLiteral("tools/list"))
    {
        // Bounded discovery surface (#701): the DEFAULT listing is compact —
        // name + description only, so hundreds of full JSON Schemas never
        // enter an LLM context in one page. Schema detail is deferred to
        // get_tool_schema. Clients that need embedded schemas (harness
        // bridges registering tools with parameters) pass
        // includeSchemas=true; pagination is opt-in via limit/cursor with a
        // nextCursor continuation (same protocol as the list_tools meta
        // tool, #643).
        const bool includeSchemas = params.value(QStringLiteral("includeSchemas")).toBool();
        const int listLimit = params.value(QStringLiteral("limit")).toInt();
        // This server's cursors are numeric (its own nextCursor emits them);
        // a non-numeric cursor is a client contract violation and must be a
        // typed refusal — silently rewinding to page 0 hid client pagination
        // bugs behind an apparently successful re-listing (R18-C C01).
        int listCursor = 0;
        const QString rawCursor = params.value(QStringLiteral("cursor")).toString();
        if (!rawCursor.isEmpty())
        {
            bool cursorOk = false;
            const int parsedCursor = rawCursor.toInt(&cursorOk);
            if (!cursorOk || parsedCursor < 0)
            {
                sendError(id, -32602,
                          QStringLiteral("tools/list: cursor must be a non-negative integer, got: %1")
                              .arg(rawCursor.left(64)));
                return;
            }
            listCursor = parsedCursor;
        }

        QVariantMap result;
        QVariantList tools;
        // The union projection (meta protocol tools + data-platform tools +
        // AgentToolCatalog, in that deterministic order) — the SAME source the
        // CLI `tools` command and the get_tool_schema fallback render. Allow-
        // prefix and headless-GUI filtering live inside the projection now.
        for (const auto &surfaceTool : sicnu::agent::tool_catalog::collectSurfaceTools()) {
            QVariantMap tool;
            tool[QStringLiteral("name")] = QString::fromStdString(surfaceTool.name);
            tool[QStringLiteral("description")] = QString::fromStdString(surfaceTool.description);
            if (includeSchemas)
                tool[QStringLiteral("inputSchema")] = sicnu::processing::jsonValueToVariant(surfaceTool.inputSchema);
            tools.append(tool);
        }
        // The listing is deterministically ordered (meta tools first, then
        // the catalog's provider order), so a numeric cursor is stable.
        if (listLimit > 0) {
            QVariantList page;
            int nextCursor = -1;
            for (int i = listCursor; i < tools.size(); ++i) {
                if (page.size() >= listLimit) {
                    nextCursor = i;
                    break;
                }
                page.append(tools.at(i));
            }
            result[QStringLiteral("tools")] = page;
            result[QStringLiteral("count")] = page.size();
            result[QStringLiteral("total")] = tools.size();
            result[QStringLiteral("cursor")] = listCursor;
            if (nextCursor >= 0)
                result[QStringLiteral("nextCursor")] = nextCursor;
        } else {
            result[QStringLiteral("tools")] = tools;
            result[QStringLiteral("count")] = tools.size();
        }
        result[QStringLiteral("compact")] = !includeSchemas;
        sendResponse(id, result);
    }
    else if (method == QStringLiteral("tools/call"))
    {
        QString toolName = params.value(QStringLiteral("name")).toString();
        // MCP spec: tools/call arguments are OPTIONAL but must be an object
        // when present.
        QVariantMap arguments;
        const QVariant rawArguments = params.value(QStringLiteral("arguments"));
        if (!rawArguments.isValid() || rawArguments.isNull())
        {
            // absent: empty arguments
        }
        else if (rawArguments.type() != QVariant::Map)
        {
            sendError(id, -32602, QStringLiteral("tools/call 'arguments' must be an object"));
            return;
        }
        else
        {
            arguments = rawArguments.toMap();
        }

        QVariantMap callResult;
        QVariantList contentList;
        QVariantMap contentObj;
        contentObj[QStringLiteral("type")] = QStringLiteral("text");

        try
        {
            QVariantMap resultData;
            // Specific-over-family: `scientific:` is a data-platform prefix,
            // but THIS tool is the agent-ops session surface — it must be
            // matched before the isDataPlatformTool family check below.
            if (toolName == QStringLiteral("scientific:agent_session"))
            {
                // journal_directory (and refs) are caller-controlled paths:
                // they get the same SICNU_MCP_WORKSPACE containment as every
                // other path-consuming tool (#1033). Only real path slots
                // are scanned — the gate must not reject prose arguments
                // (goal/intent) that merely LOOK like paths.
                QVariantMap pathArgs;
                if (arguments.contains(QStringLiteral("journal_directory")))
                    pathArgs[QStringLiteral("journal_directory")] =
                        arguments.value(QStringLiteral("journal_directory"));
                if (arguments.contains(QStringLiteral("refs")))
                    pathArgs[QStringLiteral("refs")] =
                        arguments.value(QStringLiteral("refs"));
                QString denyReason;
                if (!pathArgs.isEmpty() && !validateWorkspacePaths(pathArgs, &denyReason))
                {
                    SICNU_LOG_ERROR(SicnuLogTags::MCP, denyReason);
                    throw McpToolError(toolName + QStringLiteral(": ") + denyReason,
                                       QStringLiteral("PATH_OUTSIDE_WORKSPACE"),
                                       QStringLiteral("validation"));
                }
                resultData = handleAgentSession(arguments);
            }
            else if (sicnu::agent::isDataPlatformTool(toolName))
            {
                // Data-platform tools take caller-controlled dataset_db/
                // experiment_db/out/bundle paths and open them READWRITE|CREATE
                // (plus stat() manifest paths in reproducibility:validate), so
                // they must honour the same SICNU_MCP_WORKSPACE containment as
                // every other path-consuming branch (#1033).
                QString denyReason;
                if (!validateWorkspacePaths(arguments, &denyReason))
                {
                    SICNU_LOG_ERROR(SicnuLogTags::MCP, denyReason);
                    throw McpToolError(toolName + QStringLiteral(": ") + denyReason,
                                       QStringLiteral("PATH_OUTSIDE_WORKSPACE"),
                                       QStringLiteral("validation"));
                }
                resultData = sicnu::agent::handleDataPlatformTool(toolName, arguments);
            }
            else if (toolName == QStringLiteral("list_algorithms"))
            {
                resultData = handleListAlgorithms(
                    mcpPageLimit(arguments.value(QStringLiteral("limit")).toInt()),
                    mcpTypedCursor(arguments, QStringLiteral("list_algorithms")));
            }
            else if (toolName == QStringLiteral("search_algorithms"))
            {
                resultData = handleSearchAlgorithms( arguments );
            }
            else if (toolName == QStringLiteral("get_algorithm_schema"))
            {
                resultData = handleGetAlgorithmSchema(arguments.value(QStringLiteral("algorithm_id")).toString());
            }
            else if (toolName == QStringLiteral("preflight_algorithm"))
            {
                // R21-C F2: the schema declares parameters as an object; a
                // non-object (string/array) used to be silently downgraded
                // to an empty map — preflight then validated the algorithm's
                // DEFAULTS and answered ok (a lying preflight), and execute
                // ran with defaults instead of refusing. Same typed refusal
                // run_workflow already gives its pipeline argument.
                const QVariant parametersArg = arguments.value(QStringLiteral("parameters"));
                if (parametersArg.isValid() && !parametersArg.isNull()
                    && parametersArg.typeId() != QMetaType::QVariantMap)
                    throw McpToolError(toolName + QStringLiteral(": parameters must be an object"),
                                       QStringLiteral("INVALID_PARAMETER"),
                                       QStringLiteral("validation"));
                resultData = handlePreflightAlgorithm(arguments.value(QStringLiteral("algorithm_id")).toString(),
                                                      parametersArg.toMap());
            }
            else if (toolName == QStringLiteral("execute_algorithm"))
            {
                const QVariant parametersArg = arguments.value(QStringLiteral("parameters"));
                if (parametersArg.isValid() && !parametersArg.isNull()
                    && parametersArg.typeId() != QMetaType::QVariantMap)
                    throw McpToolError(toolName + QStringLiteral(": parameters must be an object"),
                                       QStringLiteral("INVALID_PARAMETER"),
                                       QStringLiteral("validation"));
                resultData = handleExecuteAlgorithm(arguments.value(QStringLiteral("algorithm_id")).toString(), parametersArg.toMap());
            }
            else if (toolName == QStringLiteral("list_operators"))
            {
                resultData = handleListOperators(
                    mcpPageLimit(arguments.value(QStringLiteral("limit")).toInt()),
                    mcpTypedCursor(arguments, QStringLiteral("list_operators")));
            }
            else if (toolName == QStringLiteral("get_operator_schema"))
            {
                resultData = handleGetOperatorSchema(arguments.value(QStringLiteral("operator_id")).toString());
            }
            else if (toolName == QStringLiteral("execute_operator"))
            {
                const QVariant parametersArg = arguments.value(QStringLiteral("parameters"));
                if (parametersArg.isValid() && !parametersArg.isNull()
                    && parametersArg.typeId() != QMetaType::QVariantMap)
                    throw McpToolError(toolName + QStringLiteral(": parameters must be an object"),
                                       QStringLiteral("INVALID_PARAMETER"),
                                       QStringLiteral("validation"));
                resultData = handleExecuteOperator(arguments.value(QStringLiteral("operator_id")).toString(),
                                                   parametersArg.toMap());
            }
            else if (toolName == QStringLiteral("get_execution_status"))
            {
                resultData = handleGetExecutionStatus(arguments.value(QStringLiteral("execution_id")).toString());
            }
            else if (toolName == QStringLiteral("cancel_execution"))
            {
                resultData = handleCancelExecution(arguments.value(QStringLiteral("execution_id")).toString());
            }
            else if (toolName == QStringLiteral("list_layers") || toolName == QStringLiteral("data:list_layers"))
            {
                resultData = handleListLayers();
            }
            else if (toolName == QStringLiteral("describe_dataset") || toolName == QStringLiteral("data:describe_dataset"))
            {
                resultData = handleDescribeDataset(arguments.value(QStringLiteral("layer_id")).toString());
            }
            else if (toolName == QStringLiteral("get_lineage") || toolName == QStringLiteral("data:get_lineage"))
            {
                resultData = handleGetLineage(arguments.value(QStringLiteral("asset_id")).toString());
            }
            else if (toolName == QStringLiteral("list_interaction_tools"))
            {
                resultData = handleListInteractionTools();
            }
            else if (toolName == QStringLiteral("get_interaction_schema"))
            {
                const QString targetTool = arguments.value(QStringLiteral("tool_name")).toString().isEmpty()
                    ? arguments.value(QStringLiteral("tool_id")).toString()
                    : arguments.value(QStringLiteral("tool_name")).toString();
                resultData = handleGetInteractionSchema(targetTool);
            }
            else if (toolName == QStringLiteral("list_tools"))
            {
                // Compact mode (#643): omit per-entry input schemas — pull the
                // full schema for a candidate via get_tool_schema. Default
                // remains full-schema so existing clients are unaffected.
                resultData = handleListTools(arguments.value(QStringLiteral("category")).toString(),
                                             arguments.contains(QStringLiteral("compact"))
                                                 ? arguments.value(QStringLiteral("compact")).toBool()
                                                 : true,
                                             arguments.value(QStringLiteral("limit")).toInt(),
                                             mcpTypedCursor(arguments, QStringLiteral("list_tools")));
            }
            else if (toolName == QStringLiteral("search_tools"))
            {
                SearchToolsFacets facets;
                facets.task = arguments.value(QStringLiteral("task")).toString();
                facets.modality = arguments.value(QStringLiteral("modality")).toString();
                if (arguments.contains(QStringLiteral("modalities")))
                {
                    const auto modVal = arguments.value(QStringLiteral("modalities"));
                    if (modVal.typeId() == QMetaType::QVariantList)
                    {
                        for (const auto &m : modVal.toList())
                        {
                            const QString trimmed = m.toString().trimmed();
                            if (!trimmed.isEmpty())
                                facets.modalities.append(trimmed);
                        }
                    }
                    else if (modVal.typeId() == QMetaType::QString)
                    {
                        for (const auto &m : modVal.toString().split(QLatin1Char(',')))
                        {
                            const QString trimmed = m.trimmed();
                            if (!trimmed.isEmpty())
                                facets.modalities.append(trimmed);
                        }
                    }
                }
                facets.bandRoles = arguments.value(QStringLiteral("band_roles")).toString();
                facets.memoryPolicy = arguments.value(QStringLiteral("memory_policy")).toString();
                facets.costClass = arguments.value(QStringLiteral("cost_class")).toString();
                if (arguments.contains(QStringLiteral("deterministic")))
                {
                    facets.hasDeterministic = true;
                    facets.deterministic = arguments.value(QStringLiteral("deterministic")).toBool();
                }
                if (arguments.contains(QStringLiteral("gpu")))
                {
                    facets.hasGpu = true;
                    facets.gpu = arguments.value(QStringLiteral("gpu")).toBool();
                }
                if (arguments.contains(QStringLiteral("temporal")))
                {
                    facets.hasTemporal = true;
                    facets.temporal = arguments.value(QStringLiteral("temporal")).toBool();
                }
                if (arguments.contains(QStringLiteral("large_raster_safe"))
                    && arguments.value(QStringLiteral("large_raster_safe")).toBool())
                {
                    facets.largeRasterSafe = true;
                }
                resultData = handleSearchTools(
                    arguments.value(QStringLiteral("query")).toString(),
                    arguments.value(QStringLiteral("group")).toString(),
                    arguments.value(QStringLiteral("tag")).toString(),
                    arguments.value(QStringLiteral("input_type")).toString(),
                    arguments.value(QStringLiteral("output_type")).toString(),
                    arguments.contains(QStringLiteral("compact"))
                        ? arguments.value(QStringLiteral("compact")).toBool()
                        : true,
                    arguments.value(QStringLiteral("limit")).toInt(),
                    mcpTypedCursor(arguments, QStringLiteral("search_tools")),
                    facets);
            }
            else if (toolName == QStringLiteral("get_tool_schema"))
            {
                resultData = handleGetToolSchema(arguments.value(QStringLiteral("tool_id")).toString());
            }
            else if (toolName == QStringLiteral("get_tool_help"))
            {
                resultData = handleGetToolHelp(arguments.value(QStringLiteral("tool_id")).toString());
            }
            else if (toolName == QStringLiteral("run_workflow"))
            {
                enforceWorkflowAutonomyGate( toolName, arguments );
                resultData = handleRunWorkflow(arguments);
            }
            else if (toolName == QStringLiteral("get_workflow_status"))
            {
                // R25-C: run_id routes to the checkpoint-backed diagnostic
                // path — after a restart pipeline ids are gone, but the
                // agent still holds run ids from the previous session.
                const QString runId = arguments.value(QStringLiteral("run_id")).toString().trimmed();
                if (!runId.isEmpty())
                {
                    resultData = handleGetWorkflowStatusByRun(runId);
                }
                else
                {
                    bool idOk = false;
                    const long pipelineId = arguments.value(QStringLiteral("pipeline_id")).toLongLong(&idOk);
                    if (!idOk || pipelineId < 0)
                        throw McpToolError(
                            QStringLiteral("get_workflow_status: Invalid or missing pipeline_id"),
                            QStringLiteral("INVALID_PARAMETER"), QStringLiteral("validation"));
                    resultData = handleGetWorkflowStatus(pipelineId);
                }
            }
            else if (toolName == QStringLiteral("resume_workflow"))
            {
                const QString runId = arguments.value(QStringLiteral("run_id")).toString().trimmed();
                if (runId.isEmpty())
                    // Same structured vocabulary as the handler's own gate
                    // (invalid characters) — one code per failure class.
                    throw McpToolError(QStringLiteral("resume_workflow: Invalid or missing run_id"),
                                       QStringLiteral("INVALID_PARAMETER"), QStringLiteral("validation"));
                enforceWorkflowAutonomyGate( toolName, arguments );
                resultData = handleResumeWorkflow(runId);
            }
            else if (toolName == QStringLiteral("artifact_read"))
            {
                resultData = handleArtifactRead(arguments);
            }
            else if (isToolIdAllowed(toolName) && isSpatialRegistryTool(toolName))
            {
                // Registry-truth routing: every SpatialToolRegistry member is
                // reachable here without a per-family routing entry. The
                // allow-list check keeps the policy identical to dispatchToolCall
                // (an allowed prefix in the registry routes; an unallowed one
                // cannot). Allowed-but-unregistered ids fall through to the
                // algorithm dispatcher below, which reports the truthful
                // "Algorithm not found" for operator/algorithm ids (#1056).
                resultData = handleSpatialToolCall(toolName, arguments);
            }
            else if (toolName.startsWith(QStringLiteral("view:")) ||
                     toolName.startsWith(QStringLiteral("roi:")) ||
                     toolName.startsWith(QStringLiteral("canvas:")) ||
                     toolName.startsWith(QStringLiteral("layer:")) ||
                     toolName.startsWith(QStringLiteral("raster:")))
            {
                resultData = dispatchToolCall(toolName, arguments, false);
            }
            else if (isToolIdAllowed(toolName))
            {
                resultData = dispatchToolCall(toolName, arguments, false);
            }
            else
            {
                if (isNotification)
                    return;
                // Unknown TOOL inside a valid tools/call is an invalid-params
                // problem (-32602), not an unknown method (#620).
                sendError(id, -32602, QStringLiteral("Unknown tool: ") + toolName);
                return;
            }

            // Remember the rpc-id -> task-id mapping so a later
            // notifications/cancelled for this request can cancel the task.
            // run_workflow / resume_workflow own a PIPELINE instead: arm the
            // pipeline map from the SUBMITTING call only. A get_workflow_status
            // poll also returns a pipeline_id, but aborting a read-only status
            // probe must never cancel the run it reports (R14-C FIX-1).
            if ( ( toolName == QStringLiteral( "run_workflow" )
                   || toolName == QStringLiteral( "resume_workflow" ) )
                 && resultData.contains( QStringLiteral( "pipeline_id" ) )
                 && !id.toString().isEmpty() )
            {
                insertBoundedKeepingNewest(
                    m_cancelledRequestPipelines, rpcCancelMapKey(id),
                    resultData.value( QStringLiteral( "pipeline_id" ) ).toLongLong(), 1024 );
            }
            // R21-C F1: every result carrying an execution_id used to arm
            // the cancel map — including get_execution_status polls (they
            // always echo it back), so an abort/timeout of the POLL itself
            // cancelled the long-running execution the poll was merely
            // reporting on. The gate is a POLLER blacklist, not a submitter
            // whitelist: submitters also arrive through the direct-routed
            // dispatchToolCall branches (view:/roi:/canvas:/layer:/raster:
            // and every allowed tool id), and those must keep their cancel
            // channel (R1-P2-1). Only the read-only status poll (and the
            // cancel call itself — its id cancelling nothing is a no-op)
            // are excluded.
            if ( toolName != QStringLiteral( "get_execution_status" )
                 && toolName != QStringLiteral( "cancel_execution" )
                 && resultData.contains( QStringLiteral( "execution_id" ) ) )
            {
                const auto executionId = sicnu::processing::ExecutionId::fromWire(
                    resultData.value( QStringLiteral( "execution_id" ) ).toString() );
                if ( executionId && !id.toString().isEmpty() )
                {
                    // JSON-RPC 2.0 request ids may be numbers OR strings —
                    // both must be cancellable (#644). Keep the map bounded;
                    // the eviction preserves the JUST-INSERTED in-flight
                    // request (#1452), mirroring the progress map below.
                    insertBoundedKeepingNewest( m_cancelledRequestTasks, rpcCancelMapKey(id),
                                                executionId->taskId(), 1024 );

                    // Surface-11 progress subscription: a client requesting
                    // _meta.progressToken (MCP 2024-11-05) receives
                    // notifications/progress for this task instead of having
                    // to poll get_execution_status. Bounded like the cancel
                    // map; unsubscribed on the terminal notification.
                    const QVariant progressToken = params.value( QStringLiteral( "_meta" ) ).toMap()
                                                       .value( QStringLiteral( "progressToken" ) );
                    if ( progressToken.isValid() && !progressToken.isNull() )
                    {
                        // Bounded like the cancel map; unsubscribed on the
                        // terminal notification. The eviction preserves the
                        // JUST-INSERTED live subscription (#1452).
                        insertBoundedKeepingNewest(
                            m_progressSubscriptions, executionId->taskId(),
                            ProgressSubscription{
                                progressToken,
                                // 0.05 on the 0..1 fraction contract — ~5
                                // percentage points between emissions.
                                sicnu::agent::tool_catalog::progress::RateLimiter( 0.05 ) },
                            256 );
                    }
                }
            }

            QJsonDocument resultDoc = QJsonDocument::fromVariant(resultData);
            // Compact (#634): indented JSON inflated every tools/call payload
            // (whitespace is pure transport cost for the model).
            contentObj[QStringLiteral("text")] = QString::fromUtf8(resultDoc.toJson(QJsonDocument::Compact));
            contentList.append(contentObj);
            callResult[QStringLiteral("content")] = contentList;
            sendResponse(id, callResult);
        }
        // Tool EXECUTION failures are tool results with isError:true (MCP
        // spec) so the model can read the failure and react; JSON-RPC error
        // responses are reserved for protocol faults (#620). The structured
        // errorCode/errorCategory ride along in the result object.
        catch (const McpToolError &e)
        {
            if (!isNotification)
                sendToolErrorResult(id, QString::fromUtf8(e.what()), e.errorCode, e.errorCategory, e.retryable, e.toolData);
        }
        catch (const std::exception &e)
        {
            if (!isNotification)
                sendToolErrorResult(id, QString::fromUtf8(e.what()), QString(), QString());
        }
        catch (...)
        {
            if (!isNotification)
                sendToolErrorResult(id, QStringLiteral("Unknown error during tool execution"), QString(), QString());
        }
    }
    else
    {
        if (isNotification)
            return;
        sendError(id, -32601, QStringLiteral("Method not found: ") + method);
    }
}

void McpServer::sendToolErrorResult(const QVariant &id, const QString &message,
                                    const QString &errorCode, const QString &errorCategory,
                                    bool retryable, const QVariantMap &toolData)
{
    // MCP-spec failure surface (#620): a tools/call execution error is a
    // RESULT object with isError:true, never a JSON-RPC error response
    // (those are transport/protocol faults). The structured code/category
    // let agent runtimes classify (retry vs re-plan vs abort). Error text is
    // redacted at the protocol boundary: exception messages can embed
    // credential-shaped strings from arguments or environment (Surface-11 G).
    const QString redacted = sicnu::agent::tool_catalog::redaction::redact( message );
    QVariantMap contentObj;
    contentObj[QStringLiteral("type")] = QStringLiteral("text");
    contentObj[QStringLiteral("text")] = redacted;
    QVariantList contentList;
    contentList.append(contentObj);

    QVariantMap callResult;
    callResult[QStringLiteral("content")] = contentList;
    callResult[QStringLiteral("isError")] = true;
    if (!errorCode.isEmpty())
        callResult[QStringLiteral("errorCode")] = errorCode;
    if (!errorCategory.isEmpty())
        callResult[QStringLiteral("errorCategory")] = errorCategory;
    callResult[QStringLiteral("retryable")] = retryable;
    if (!toolData.isEmpty())
        callResult[QStringLiteral("structuredContent")] = toolData;
    sendResponse(id, callResult);
}

void McpServer::sendResponse(const QVariant &id, const QVariantMap &result)
{
    // An absent id means notification (no response). An explicit "id": null
    // request arrives as a valid Nullptr marker and IS answered — the
    // response carries "id": null on the wire (#644).
    if (!id.isValid())
        return;
    if (id.metaType().id() == QMetaType::Nullptr)
    {
        QJsonObject resp;
        resp[QStringLiteral("jsonrpc")] = QStringLiteral("2.0");
        resp[QStringLiteral("id")] = QJsonValue(QJsonValue::Null);
        const QJsonObject resultObj = QJsonObject::fromVariantMap(result);
        resp[QStringLiteral("result")] = resultObj;
        QJsonDocument doc(resp);
        std::cout << doc.toJson(QJsonDocument::Compact).constData() << std::endl;
        return;
    }

    QVariantMap response;
    response[QStringLiteral("jsonrpc")] = QStringLiteral("2.0");
    response[QStringLiteral("id")] = id;
    response[QStringLiteral("result")] = result;

    QJsonDocument doc = QJsonDocument::fromVariant(response);
    std::cout << doc.toJson(QJsonDocument::Compact).constData() << std::endl;
}

void McpServer::sendError(const QVariant &id, int code, const QString &message)
{
    sendError(id, code, message, QVariantMap());
}

void McpServer::sendError(const QVariant &id, int code, const QString &message, const QVariantMap &data)
{
    // The explicit-null marker (Nullptr) is answerable like any other id; only
    // a truly ABSENT id (invalid, not Nullptr) suppresses regular error
    // responses (#644).
    const bool explicitNullId = id.metaType().id() == QMetaType::Nullptr;
    const bool absentId = !id.isValid() || ( id.isNull() && !explicitNullId );
    if (absentId && code != -32700 && code != -32600)
        return;

    const bool hasData = !data.isEmpty();

    if (absentId || explicitNullId)
    {
        QJsonObject resp;
        resp[QStringLiteral("jsonrpc")] = QStringLiteral("2.0");
        resp[QStringLiteral("id")] = QJsonValue(QJsonValue::Null);
        QJsonObject err;
        err[QStringLiteral("code")] = code;
        err[QStringLiteral("message")] = message;
        if (hasData)
            err[QStringLiteral("data")] = QJsonObject::fromVariantMap(data);
        resp[QStringLiteral("error")] = err;
        QJsonDocument doc(resp);
        std::cout << doc.toJson(QJsonDocument::Compact).constData() << std::endl;
        return;
    }

    QVariantMap response;
    response[QStringLiteral("jsonrpc")] = QStringLiteral("2.0");
    response[QStringLiteral("id")] = id;

    QVariantMap errorObj;
    errorObj[QStringLiteral("code")] = code;
    errorObj[QStringLiteral("message")] = message;
    if (hasData)
        errorObj[QStringLiteral("data")] = data;
    response[QStringLiteral("error")] = errorObj;

    QJsonDocument doc = QJsonDocument::fromVariant(response);
    std::cout << doc.toJson(QJsonDocument::Compact).constData() << std::endl;
}

void McpServer::sendNotification(const QString &method, const QVariantMap &params)
{
    QVariantMap notification;
    notification[QStringLiteral("jsonrpc")] = QStringLiteral("2.0");
    notification[QStringLiteral("method")] = method;
    notification[QStringLiteral("params")] = params;

    QJsonDocument doc = QJsonDocument::fromVariant(notification);
    std::cout << doc.toJson(QJsonDocument::Compact).constData() << std::endl;
}

void McpServer::onTaskUpdated(const sicnu::AlgorithmTaskInfo &info)
{
    auto it = m_progressSubscriptions.find( info.taskId );
    if ( it == m_progressSubscriptions.end() )
        return;

    // ADR 0022 status vocabulary; empty label while still active.
    QString state;
    bool terminal = false;
    switch ( info.status )
    {
        case sicnu::TaskStatus::Completed:
            state = QStringLiteral( "completed" );
            terminal = true;
            break;
        case sicnu::TaskStatus::Failed:
            state = QStringLiteral( "failed" );
            terminal = true;
            break;
        case sicnu::TaskStatus::Canceled:
            state = QStringLiteral( "canceled" );
            terminal = true;
            break;
        case sicnu::TaskStatus::Cancelling:
            state = QStringLiteral( "cancelling" );
            break;
        case sicnu::TaskStatus::WaitingResource:
            state = QStringLiteral( "waiting_resource" );
            break;
        default:
            state = QStringLiteral( "running" );
            break;
    }

    const double progress = info.progressPercentage;
    if ( !it->limiter.shouldEmit( progress, terminal, state.toStdString() ) )
        return;

    // MCP 2024-11-05 notifications/progress: {progressToken, progress,
    // total}. TaskCenter progress is already the 0..1 fraction the wire
    // shape wants (total=1.0) — relay it unchanged. It used to be divided
    // by 100 here, so a completed task (1.0) announced progress 0.01 while
    // the 5-point limiter (in the same 0..100 misunderstanding) suppressed
    // every intermediate step (R18-C C03).
    QVariantMap params;
    params[QStringLiteral( "progressToken" )] = it->progressToken;
    params[QStringLiteral( "progress" )] = qBound( 0.0, progress, 1.0 );
    params[QStringLiteral( "total" )] = 1.0;
    sendNotification( QStringLiteral( "notifications/progress" ), params );

    if ( terminal )
        m_progressSubscriptions.erase( it );
}

QVariantMap McpServer::handleArtifactRead(const QVariantMap &arguments)
{
    // Bounded artifact reader (Surface-11 E): tool results stay under the
    // payload cap by referencing files; this is the retrieval contract that
    // makes such references actionable. Hard bounds: one read returns at
    // most kMaxArtifactChunk raw bytes (≤ the 512 KiB result envelope even
    // after base64 inflation); the sha256 covers the WHOLE file so a cursor
    // walk can verify it never changed underneath.
    constexpr qint64 kMaxArtifactChunk = 256 * 1024;

    const QString rawPath = arguments.value(QStringLiteral("path")).toString().trimmed();
    if (rawPath.isEmpty())
        throw McpToolError(QStringLiteral("artifact_read requires 'path'"));

    // Resolve relative arguments against the workspace root FIRST, then run
    // the containment check on the resolved path: canonicalization inside
    // absolutePathOutsideWorkspace must see the joined path or a crafted
    // "../" segment would escape the sandbox.
    // Default-deny (review P1-1): with SICNU_MCP_WORKSPACE unset the sandbox
    // is the effective default root, never "every path is allowed".
    const QString workspace = sicnu::agent::tool_catalog::containment::effectiveMcpWorkspaceRoot();
    const QString resolved =
        sicnu::agent::tool_catalog::containment::resolveAgainstWorkspace(rawPath, workspace);

    QString detail;
    if (absolutePathOutsideWorkspace(resolved, workspace, &detail))
        throw McpToolError(
            QStringLiteral("artifact_read path rejected: %1").arg(detail));

    QFile file;
    if (!sicnu::agent::tool_catalog::containment::openFileWithinWorkspace(
            file, resolved, workspace, &detail))
        throw McpToolError(QStringLiteral("artifact_read: cannot safely open '%1': %2")
                               .arg(resolved, detail));
    const qint64 sizeBytes = file.size();

    bool offsetOk = false;
    const qint64 offset = qMax<qint64>(0, arguments.value(QStringLiteral("offset")).toLongLong(&offsetOk));
    if (arguments.contains(QStringLiteral("offset")) && !offsetOk)
        throw McpToolError(QStringLiteral("artifact_read: 'offset' must be an integer"));
    if (offset > sizeBytes)
        throw McpToolError(QStringLiteral("artifact_read: offset %1 beyond file size %2")
                               .arg(offset).arg(sizeBytes));

    qint64 length = kMaxArtifactChunk;
    if (arguments.contains(QStringLiteral("length")))
    {
        bool lengthOk = false;
        length = arguments.value(QStringLiteral("length")).toLongLong(&lengthOk);
        if (!lengthOk || length <= 0)
            throw McpToolError(QStringLiteral("artifact_read: 'length' must be a positive integer"));
        length = qMin(length, kMaxArtifactChunk);
    }
    const qint64 readable = qMin(length, sizeBytes - offset);

    const QString encoding = arguments.value(QStringLiteral("encoding")).toString().trimmed()
                                 .toLower();
    if (!encoding.isEmpty() && encoding != QStringLiteral("text")
        && encoding != QStringLiteral("base64"))
        throw McpToolError(QStringLiteral("artifact_read: encoding must be 'text' or 'base64'"));

    // F-S-agent-04-01 (#2163): a cursor walk over an N-byte artifact used to
    // re-read and re-hash the WHOLE file for every 256 KiB page — O(N²) bytes
    // of I/O on the MCP loop. The digest is cached by (canonical path, size,
    // mtime, metadata-change time): a rewrite changes size, mtime or the
    // OS-level change stamp, so a stale digest is never served, and a cached
    // page read touches only [offset, offset+readable). The change stamp
    // (AG3-01-F10) closes the same-size + restored-mtime rewrite case
    // (cp -p, atomic replace with the old timestamp): restoring an mtime
    // always updates the change stamp, which a user cannot set back.
    struct DigestEntry
    {
        QString path;
        qint64 size = 0;
        qint64 mtimeMs = 0;
        qint64 changeMs = 0;
        QByteArray digest;
    };
    struct DigestCache
    {
        std::mutex mutex;
        std::deque<DigestEntry> entries; // newest first, bounded
    };
    static DigestCache sDigestCache;
    static constexpr std::size_t kDigestCacheEntries = 8;

    const QFileInfo resolvedInfo( resolved );
    const qint64 mtimeMs = resolvedInfo.lastModified().toMSecsSinceEpoch();
    const qint64 changeMs = resolvedInfo.metadataChangeTime().toMSecsSinceEpoch();
    QByteArray digest;
    bool digestCached = false;
    {
        std::lock_guard<std::mutex> lock( sDigestCache.mutex );
        for ( const DigestEntry &entry : sDigestCache.entries )
        {
            if ( entry.path == resolved && entry.size == sizeBytes &&
                 entry.mtimeMs == mtimeMs && entry.changeMs == changeMs )
            {
                digest = entry.digest;
                digestCached = true;
                break;
            }
        }
    }

    QByteArray slice;
    slice.reserve(static_cast<int>(qMin<qint64>(readable, kMaxArtifactChunk)));
    if ( digestCached )
    {
        // Page-only read: the whole-file digest is already known.
        if ( !file.seek( offset ) )
            throw McpToolError(QStringLiteral("artifact_read: seek failed at %1: %2")
                                   .arg(offset).arg(file.errorString()));
        if ( readable > 0 )
        {
            slice = file.read( readable );
            if ( slice.size() != readable )
                throw McpToolError(QStringLiteral("artifact_read: read failed at %1: %2")
                                       .arg(offset).arg(file.errorString()));
        }
    }
    else
    {
        // One streaming pass: hash the whole file, keep [offset, offset+readable).
        QCryptographicHash hash(QCryptographicHash::Sha256);
        QByteArray buffer( 1024 * 1024, Qt::Uninitialized ); // QIODevice::read needs a writable char*
        qint64 pos = 0;
        while ( pos < sizeBytes )
        {
            const qint64 want = qMin<qint64>( buffer.size(), sizeBytes - pos );
            const qint64 chunk = file.read( buffer.data(), want );
            if ( chunk < 0 )
                throw McpToolError(QStringLiteral("artifact_read: read failed at %1: %2")
                                       .arg(pos).arg(file.errorString()));
            if ( chunk == 0 )
                break;
            hash.addData( buffer.constData(), static_cast<int>( chunk ) );
            if ( pos + chunk > offset && slice.size() < readable )
            {
                const qint64 from = qMax<qint64>( 0, offset - pos );
                const qint64 take = qMin<qint64>( chunk - from, readable - slice.size() );
                if ( take > 0 )
                    slice.append( buffer.constData() + from, static_cast<int>( take ) );
            }
            pos += chunk;
        }
        digest = hash.result().toHex();
        {
            std::lock_guard<std::mutex> lock( sDigestCache.mutex );
            if ( sDigestCache.entries.size() >= kDigestCacheEntries )
                sDigestCache.entries.pop_back();
            sDigestCache.entries.push_front( { resolved, sizeBytes, mtimeMs, changeMs, digest } );
        }
    }

    QVariantMap result;
    result[QStringLiteral("path")] = resolved;
    result[QStringLiteral("size_bytes")] = sizeBytes;
    result[QStringLiteral("offset")] = offset;
    result[QStringLiteral("length")] = slice.size();
    result[QStringLiteral("encoding")] = encoding.isEmpty() ? QStringLiteral("text") : encoding;
    result[QStringLiteral("sha256")] = QString::fromLatin1(digest);
    const bool truncated = offset + slice.size() < sizeBytes;
    result[QStringLiteral("truncated")] = truncated;
    if (truncated)
        result[QStringLiteral("next_offset")] = offset + slice.size();

    if (encoding == QStringLiteral("base64"))
    {
        result[QStringLiteral("content")] = QString::fromLatin1(slice.toBase64());
    }
    else
    {
        // Text mode must be lossless: a binary slice would silently corrupt
        // under lossy UTF-8 conversion, so reject it and point at base64.
        //
        // swarm-review AG-H-3: a chunk boundary can fall inside a multi-byte
        // UTF-8 sequence (256 KiB pages vs CJK text), which strict decoding
        // then misreports as "not valid UTF-8" for a perfectly valid file.
        // Paginated reads therefore strip the boundary-incomplete sequence
        // at each end — counted into length/next_offset so a cursor walk
        // stays lossless and next_offset keeps strictly advancing. Only a
        // whole-file read (offset==0 && !truncated) is validated strictly;
        // a chunk that strips down to nothing keeps the old strict path
        // (there is no complete character to return, and a non-advancing
        // page would break the paging contract).
        int contentStart = 0;
        int contentEnd = static_cast<int>( slice.size() ); // slice ≤ kMaxArtifactChunk
        if ( offset != 0 || truncated )
        {
            // Leading continuation bytes belong to a sequence begun before
            // this chunk.
            while ( contentStart < contentEnd &&
                    ( static_cast<unsigned char>( slice.at( contentStart ) ) & 0xC0 ) == 0x80 )
                ++contentStart;
            // Trailing sequence whose declared length overruns the chunk:
            // its lead byte (if any) sits within the final 3 bytes.
            for ( int i = contentEnd - 1; i >= contentStart && i > contentEnd - 4; --i )
            {
                const unsigned char c = static_cast<unsigned char>( slice.at( i ) );
                if ( ( c & 0xC0 ) == 0x80 )
                    continue; // continuation byte — keep walking back
                int expected = 1;
                if ( ( c & 0xE0 ) == 0xC0 )
                    expected = 2;
                else if ( ( c & 0xF0 ) == 0xE0 )
                    expected = 3;
                else if ( ( c & 0xF8 ) == 0xF0 )
                    expected = 4;
                if ( expected > 1 && contentEnd - i < expected )
                    contentEnd = i; // sequence continues past the chunk end
                break;
            }
        }
        QStringDecoder decoder(QStringConverter::Utf8);
        QByteArrayView contentView( slice.constData(), slice.size() );
        if ( contentEnd - contentStart > 0 &&
             ( contentStart > 0 || contentEnd < slice.size() ) )
        {
            contentView = QByteArrayView( slice.constData() + contentStart,
                                          contentEnd - contentStart );
            // Report the bytes actually returned; a cursor walk resumes at
            // the first stripped tail byte so no byte is lost or repeated.
            result[QStringLiteral("length")] = static_cast<qint64>( contentEnd - contentStart );
            if ( truncated )
                result[QStringLiteral("next_offset")] = offset + contentEnd;
        }
        const QString text = decoder(contentView);
        if (decoder.hasError())
            throw McpToolError(
                QStringLiteral("artifact_read: slice is not valid UTF-8; re-read with "
                               "encoding='base64'"));
        result[QStringLiteral("content")] = text;
    }
    return result;
}

// --- Outputs management track (GOAL 05 / WP-B): MCP resources/* ------------

namespace
{

/// The generated-outputs snapshot for resources/*: shared collector over the
/// wired services; either missing service yields an empty snapshot (resources
/// answer "no outputs" instead of failing the protocol surface).
std::vector<sicnu::outputs::OutputRecord> outputRecordsForResources()
{
    const auto &services = sicnu::agent::AgentServices::instance();
    const QVector<sicnu::outputs::OutputRecord> records =
        sicnu::agent::spatial_tools::collectOutputRecords( services.dataManager(),
                                                           services.workspaceService() );
    return std::vector<sicnu::outputs::OutputRecord>( records.cbegin(), records.cend() );
}

} // namespace

void McpServer::sendResourceList(const QVariant &id, const QVariantMap &params)
{
    int cursor = 0;
    const QString rawCursor = params.value(QStringLiteral("cursor")).toString();
    if (!rawCursor.isEmpty())
    {
        bool cursorOk = false;
        const int parsedCursor = rawCursor.toInt(&cursorOk);
        if (!cursorOk || parsedCursor < 0)
        {
            sendError(id, -32602,
                      QStringLiteral("resources/list: cursor must be a non-negative integer, got: %1")
                          .arg(rawCursor.left(64)));
            return;
        }
        cursor = parsedCursor;
    }
    const int limit = params.value(QStringLiteral("limit")).toInt();

    const sicnu::agent::OutputResourcePage page =
        sicnu::agent::listOutputResources( outputRecordsForResources(), limit, cursor );
    QVariantList resources;
    for (const sicnu::agent::OutputResourceDescriptor &descriptor : page.resources)
    {
        QVariantMap entry;
        entry.insert(QStringLiteral("uri"), QString::fromStdString(descriptor.uri));
        entry.insert(QStringLiteral("name"), QString::fromStdString(descriptor.name));
        entry.insert(QStringLiteral("description"), QString::fromStdString(descriptor.description));
        if (!descriptor.mimeType.empty())
            entry.insert(QStringLiteral("mimeType"), QString::fromStdString(descriptor.mimeType));
        resources.append(entry);
    }
    QVariantMap result;
    result.insert(QStringLiteral("resources"), resources);
    if (page.nextCursor != 0)
        result.insert(QStringLiteral("nextCursor"), page.nextCursor);
    sendResponse(id, result);
}

void McpServer::sendResourceRead(const QVariant &id, const QVariantMap &params)
{
    const QString uri = params.value(QStringLiteral("uri")).toString();
    if (uri.isEmpty())
    {
        sendError(id, -32602, QStringLiteral("resources/read: uri is required"));
        return;
    }
    const sicnu::agent::OutputResourceRead read =
        sicnu::agent::readOutputResource( outputRecordsForResources(), uri.toStdString() );
    if (!read.ok)
    {
        sendError(id, read.errorCode, QString::fromStdString(read.errorMessage));
        return;
    }
    QVariantMap content;
    content.insert(QStringLiteral("uri"), QString::fromStdString(read.uri));
    content.insert(QStringLiteral("mimeType"), QString::fromStdString(read.mimeType));
    if (read.blob)
        content.insert(QStringLiteral("blob"), QString::fromStdString(read.blobBase64));
    else
    {
        // Large artifact: the manifest rides as the text content; the chunked
        // traversal hint is inside it (artifact_read on manifestJson.path).
        content.insert(QStringLiteral("text"),
                       QString::fromStdString(Json::writeString(Json::StreamWriterBuilder(), read.manifestJson)));
    }
    QVariantList contents;
    contents.append(content);
    QVariantMap result;
    result.insert(QStringLiteral("contents"), contents);
    sendResponse(id, result);
}

// --- Outputs management phase-2 (WP A): resources/subscribe|unsubscribe ----

namespace
{

/// Builds a lifecycle event for a record snapshot (uri via the canonical
/// scheme, kind = created|updated|discarded|archived).
sicnu::agent::OutputResourceEvent outputEventForRecord(
    const sicnu::outputs::OutputRecord &record, const char *kind)
{
    sicnu::agent::OutputResourceEvent event;
    event.uri = sicnu::agent::outputResourceUriFor(record);
    event.kind = kind;
    event.executionId = record.executionId;
    event.assetId = record.assetId;
    return event;
}

/// Locates the record for an asset id in the current snapshot (the commit /
/// change events arrive after registration, so the snapshot already holds
/// the record; the newest match wins when several executions mirror one id).
std::optional<sicnu::outputs::OutputRecord> findRecordByAssetId(
    const std::vector<sicnu::outputs::OutputRecord> &records, const QString &assetIdText)
{
    const std::string assetId = assetIdText.toStdString();
    const sicnu::outputs::OutputRecord *best = nullptr;
    for (const sicnu::outputs::OutputRecord &record : records)
    {
        if (record.assetId != assetId)
            continue;
        if (!best || record.completedAtMs > best->completedAtMs)
            best = &record;
    }
    if (!best)
        return std::nullopt;
    return *best;
}

} // namespace

void McpServer::sendResourceSubscribe(const QVariant &id, const QVariantMap &params)
{
    const QString uri = params.value(QStringLiteral("uri")).toString();
    if (uri.isEmpty())
    {
        sendError(id, -32602, QStringLiteral("resources/subscribe: uri is required"));
        return;
    }
    const sicnu::agent::OutputSubscriptionTarget target =
        sicnu::agent::parseOutputSubscriptionTarget(uri.toStdString());
    if (!target.valid)
    {
        sendError(id, -32602,
                  QStringLiteral("resources/subscribe: ") + QString::fromStdString(target.error));
        return;
    }
    if (!m_outputSubscriptions.subscribe(m_resourcesSessionId.toStdString(), target.uri))
    {
        sendError(id, -32602,
                  QStringLiteral("resources/subscribe: too many subscriptions (max %1 per session)")
                      .arg(sicnu::agent::kMaxSubscriptionsPerSession));
        return;
    }
    // MCP spec: success answers an empty result.
    sendResponse(id, QVariantMap());
}

void McpServer::sendResourceUnsubscribe(const QVariant &id, const QVariantMap &params)
{
    const QString uri = params.value(QStringLiteral("uri")).toString();
    if (uri.isEmpty())
    {
        sendError(id, -32602, QStringLiteral("resources/unsubscribe: uri is required"));
        return;
    }
    // Canonicalize like subscribe does, so equivalent spellings address the
    // same table entry (parse refuses foreign uris; unknown → "not
    // subscribed" below).
    const sicnu::agent::OutputSubscriptionTarget target =
        sicnu::agent::parseOutputSubscriptionTarget(uri.toStdString());
    const std::string canonicalUri = target.valid ? target.uri : uri.toStdString();
    if (!m_outputSubscriptions.unsubscribe(m_resourcesSessionId.toStdString(), canonicalUri))
    {
        sendError(id, -32602,
                  QStringLiteral("resources/unsubscribe: not subscribed: %1").arg(uri.left(128)));
        return;
    }
    sendResponse(id, QVariantMap());
}

void McpServer::sendProjectedNotification(const sicnu::agent::OutputResourceNotification &notification)
{
    const QByteArray raw = QByteArray::fromStdString(
        Json::writeString(Json::StreamWriterBuilder(), notification.params));
    sendNotification(QString::fromStdString(notification.method),
                     QJsonDocument::fromJson(raw).toVariant().toMap());
}

void McpServer::notifyOutputEvent(const sicnu::agent::OutputResourceEvent &event)
{
    const long long nowMs = QDateTime::currentMSecsSinceEpoch();
    const std::vector<sicnu::agent::OutputResourceNotification> immediate =
        m_outputProjector.project(event, nowMs);
    for (const sicnu::agent::OutputResourceNotification &notification : immediate)
        sendProjectedNotification(notification);
    if (m_outputProjector.pendingListChanged() && m_outputListChangedTimer
        && !m_outputListChangedTimer->isActive())
        m_outputListChangedTimer->start();
}

void McpServer::flushResourceListChanged()
{
    const long long nowMs = QDateTime::currentMSecsSinceEpoch();
    const std::vector<sicnu::agent::OutputResourceNotification> due = m_outputProjector.flushDue(nowMs);
    for (const sicnu::agent::OutputResourceNotification &notification : due)
        sendProjectedNotification(notification);
    // A timer that woke before the deadline (coarse-clock early wake) must
    // re-arm for the remainder instead of dropping the pending notification.
    if (m_outputProjector.pendingListChanged() && m_outputListChangedTimer)
    {
        const long long remainingMs =
            m_outputProjector.pendingListChangedDueInMs(QDateTime::currentMSecsSinceEpoch());
        m_outputListChangedTimer->start(static_cast<int>(std::max<long long>(1, remainingMs)));
    }
}

void McpServer::handleOutputAssetAdded(sicnu::data::AssetId id)
{
    // The commit stack emits assetAdded from OutputCommitter::commitImpl's
    // registerSource() BEFORE attachDerivationRecord() writes the provenance
    // a record snapshot needs (the execution identity comes from the
    // provenance task reference). A lookup at emission time therefore misses
    // — the notification never fires and a subscribed session never learns
    // the artifact exists (observed live: resources/list sees the record
    // moments later while zero notifications/* had been delivered). Defer
    // the lookup by one loop turn: the commit stack always completes before
    // a queued call runs, so the provenance (and the governance mirror row)
    // is in place. Context-object lifetime drops the call if this session
    // goes away first.
    QMetaObject::invokeMethod( this, [this, id] {
        const std::optional<sicnu::outputs::OutputRecord> record =
            findRecordByAssetId( outputRecordsForResources(), id.toString() );
        if ( record )
            notifyOutputEvent( outputEventForRecord( *record, "created" ) );
    }, Qt::QueuedConnection );
}

void McpServer::handleOutputAssetChanged(sicnu::data::AssetId id)
{
    const std::optional<sicnu::outputs::OutputRecord> record =
        findRecordByAssetId(outputRecordsForResources(), id.toString());
    if (record)
        notifyOutputEvent(outputEventForRecord(*record, "updated"));
}

void McpServer::handleOutputAssetAboutToUnload(sicnu::data::AssetId id)
{
    // Capture the record identity BEFORE the removal so the discarded event
    // can carry the canonical uri once the record is gone. Bounded like the
    // other request-tracking maps (#644 discipline).
    const std::optional<sicnu::outputs::OutputRecord> record =
        findRecordByAssetId(outputRecordsForResources(), id.toString());
    if (!record)
        return;
    insertBoundedKeepingNewest(
        m_outputUnloadCapture, id.toString(),
        qMakePair(QString::fromStdString(sicnu::agent::outputResourceUriFor(*record)),
                  QString::fromStdString(record->executionId)),
        kMaxTrackedOutputUnloads);
}

void McpServer::handleOutputAssetRemoved(sicnu::data::AssetId id)
{
    const QString key = id.toString();
    const auto it = m_outputUnloadCapture.constFind(key);
    if (it == m_outputUnloadCapture.constEnd())
        return;
    const QString uri = it->first;
    const QString executionId = it->second;
    m_outputUnloadCapture.remove(key); // one-shot, like the cancelled-request maps
    sicnu::agent::OutputResourceEvent event;
    event.uri = uri.toStdString();
    event.kind = "discarded";
    event.executionId = executionId.toStdString();
    event.assetId = key.toStdString();
    notifyOutputEvent(event);
}

void McpServer::wireOutputNotifications()
{
    if (!m_dataManager)
        return;
    connect(m_dataManager, &sicnu::data::DataManager::assetAdded,
            this, &McpServer::handleOutputAssetAdded, Qt::UniqueConnection);
    connect(m_dataManager, &sicnu::data::DataManager::assetChanged,
            this, &McpServer::handleOutputAssetChanged, Qt::UniqueConnection);
    connect(m_dataManager, &sicnu::data::DataManager::assetAboutToUnload,
            this, &McpServer::handleOutputAssetAboutToUnload, Qt::UniqueConnection);
    connect(m_dataManager, &sicnu::data::DataManager::assetRemoved,
            this, &McpServer::handleOutputAssetRemoved, Qt::UniqueConnection);
}

// MCP Handlers implementation
/// Projects one registry descriptor into the canonical discovery entry —
/// shared by list_algorithms and search_algorithms so the two surfaces can
/// never drift on entry shape (capability search track).
static QVariantMap algorithmEntryMap( const sicnu::processing::AlgorithmDescriptor &desc )
{
    const QString id = QString::fromStdString(desc.id);

    QVariantMap algMap;
    algMap[QStringLiteral("id")] = id;
    algMap[QStringLiteral("displayName")] = QString::fromStdString(desc.displayName);
    algMap[QStringLiteral("group")] = QString::fromStdString(desc.group);
    algMap[QStringLiteral("description")] = QString::fromStdString(desc.description);
    algMap[QStringLiteral("source")] = QStringLiteral("rs");

    QVariantList tags;
    for (const auto &t : desc.agentMetadata.tags)
        tags.append(QString::fromStdString(t));
    algMap[QStringLiteral("tags")] = tags;
    algMap[QStringLiteral("memoryPolicy")] = QString::fromStdString(desc.agentMetadata.memoryPolicy);
    algMap[QStringLiteral("largeRasterSafe")] = desc.agentMetadata.largeRasterSafe;

    // R25-C capability honesty: declared prerequisites/limitations were
    // dropped from the discovery projection while get_algorithm_schema and
    // preflight already consumed them — an agent choosing from list/search
    // saw memory policy and tags but no required preconditions or known
    // limits. Keys are OMITTED when nothing is declared: bounded token
    // cost, never empty arrays.
    if (!desc.agentMetadata.prerequisites.empty())
    {
        QVariantList prereqs;
        for (const auto &p : desc.agentMetadata.prerequisites)
            prereqs.append(QString::fromStdString(p));
        algMap[QStringLiteral("prerequisites")] = prereqs;
    }
    if (!desc.agentMetadata.limitations.empty())
    {
        QVariantList limits;
        for (const auto &l : desc.agentMetadata.limitations)
            limits.append(QString::fromStdString(l));
        algMap[QStringLiteral("limitations")] = limits;
    }
    {
        // Compact planning guarantees preflight already advertises
        // per-parameter; exposing them at discovery lets an agent reason
        // about re-run safety BEFORE committing to an algorithm.
        QVariantMap guarantees;
        guarantees[QStringLiteral("deterministic")] = desc.agentMetadata.deterministic;
        guarantees[QStringLiteral("idempotent")] = desc.agentMetadata.idempotent;
        guarantees[QStringLiteral("supportsCancellation")] = desc.agentMetadata.supportsCancellation;
        algMap[QStringLiteral("guarantees")] = guarantees;
    }

    // Surface the descriptor's agent purpose (provider metadata() or
    // generated) under the same "metadata" key the provider branch
    // below uses, so both listing paths speak one shape (#620).
    if (!desc.agentMetadata.purpose.empty())
    {
        QVariantMap metaMap;
        metaMap[QStringLiteral("purpose")] = QString::fromStdString(desc.agentMetadata.purpose);
        algMap[QStringLiteral("metadata")] = metaMap;
    }

    QVariantList outList;
    for (const auto &out : desc.outputs)
    {
        QVariantMap outMap;
        outMap[QStringLiteral("name")] = QString::fromStdString(out.name);
        outMap[QStringLiteral("type")] = QString::fromUtf8(sicnu::processing::dataTypeToString(out.type).c_str());
        outList.append(outMap);
    }
    algMap[QStringLiteral("outputs")] = outList;

    attachCatalogEntry( algMap, id );
    return algMap;
}

/// Projects one QGIS processing-registry algorithm into the canonical
/// provider discovery entry — shared by list_algorithms and
/// search_algorithms so the two surfaces can never drift on entry shape.
static QVariantMap providerEntryMap( const QgsProcessingAlgorithm *alg )
{
    QVariantMap algMap;
    algMap[QStringLiteral("id")] = alg->id();
    algMap[QStringLiteral("displayName")] = alg->displayName();
    algMap[QStringLiteral("group")] = alg->group();
    const QString help = alg->shortHelpString();
    algMap[QStringLiteral("description")] = help.isEmpty() ? alg->shortDescription() : help;
    algMap[QStringLiteral("source")] = QStringLiteral("provider");

    QVariantList tags;
    const QStringList algTags = alg->tags();
    for (const QString &t : algTags)
        tags.append(t);
    algMap[QStringLiteral("tags")] = tags;
    algMap[QStringLiteral("memoryPolicy")] = QStringLiteral("unknown");
    algMap[QStringLiteral("largeRasterSafe")] = false;
    // R25-C shape symmetry with descriptor entries: provider algorithms
    // declare no determinism/idempotency contract, so both keys are
    // present and honestly null (absent metadata) — not fabricated trues.
    QVariantMap providerGuarantees;
    providerGuarantees[QStringLiteral("deterministic")] = QVariant();
    providerGuarantees[QStringLiteral("idempotent")] = QVariant();
    providerGuarantees[QStringLiteral("supportsCancellation")] = QVariant();
    algMap[QStringLiteral("guarantees")] = providerGuarantees;

    // Preserve the provider's native metadata map (purpose, help, ...)
    // for backward compatibility with MCP clients.
    QVariantMap providerMeta = alg->metadata();
    if (!providerMeta.isEmpty())
        algMap[QStringLiteral("metadata")] = providerMeta;

    QVariantList outList;
    const auto outputs = alg->outputDefinitions();
    for (const QgsProcessingOutputDefinition *out : outputs)
    {
        if (!out)
            continue;
        QVariantMap outMap;
        outMap[QStringLiteral("name")] = out->name();
        outMap[QStringLiteral("type")] = out->type();
        outList.append(outMap);
    }
    algMap[QStringLiteral("outputs")] = outList;
    return algMap;
}

/// Search-side descriptor for a provider algorithm: the same view the old
/// adapter-lookup contract produced (ProviderAlgorithmAdapter carries typed
/// input/output ports, provider tags, and purpose), so free-text/group/tag,
/// purpose, and input/output-type facets all resolve. Facets that live only
/// in authored agentMetadata (taskFamily, modality, largeRasterSafe) remain
/// unmatched for providers, exactly as before.
static sicnu::processing::AlgorithmDescriptor providerSearchDescriptor(
    const QgsProcessingAlgorithm *alg )
{
    return sicnu::processing::ProviderAlgorithmAdapter( *alg ).descriptor();
}

QVariantMap McpServer::handleListAlgorithms(int limit, int cursor)
{
    QVariantMap result;
    QVariantList algList;

    // Canonical Agent-facing catalog: the AtomicAlgorithmRegistry descriptors
    // (rs: operators with real input/output ports) plus provider algorithms
    // (gdal:/otb:/native:/qgis:) — the same sources ToolCallDispatcher resolves
    // at execution time, so list/get/execute all speak one catalog.
    auto &registry = sicnu::processing::AtomicAlgorithmRegistry::instance();
    const auto descriptors = registry.listDescriptors();
    QSet<QString> seenIds;
    seenIds.reserve(descriptors.size() + 200);

    for (const auto &desc : descriptors)
    {
        seenIds.insert(QString::fromStdString(desc.id));
        algList.append(algorithmEntryMap(desc));
    }

    // Provider algorithms reachable through the same dispatcher (findAdapter
    // fallback): enumerate the QGIS processing registry for discovery.
    if (QgsApplication::processingRegistry())
    {
        const QList<const QgsProcessingAlgorithm *> algs = QgsApplication::processingRegistry()->algorithms();
        for (const QgsProcessingAlgorithm *alg : algs)
        {
            if (!alg)
                continue;
            const QString id = alg->id();
            // rs: operators win when ids collide.
            if (seenIds.contains(id))
                continue;
            seenIds.insert(id);
            algList.append(providerEntryMap(alg));
        }
    }

    // #701: the catalog runs to hundreds of entries; unbounded responses
    // flooded agent contexts. Mirror list_tools pagination (limit/cursor,
    // nextCursor empty on the last page). limit <= 0 returns everything.
    const int totalCount = static_cast<int>(algList.size());
    if (limit > 0)
    {
        const int start = qMax(0, cursor);
        const int end = start >= totalCount
                          ? totalCount
                          : static_cast<int>( qMin<qint64>( totalCount, static_cast<qint64>( start ) + limit ) );
        QVariantList page;
        for (int i = start; i < end; ++i)
            page.append(algList.at(i));
        result[QStringLiteral("algorithms")] = page;
        result[QStringLiteral("count")] = static_cast<int>(page.size());
        result[QStringLiteral("total")] = totalCount;
        result[QStringLiteral("limit")] = limit;
        result[QStringLiteral("cursor")] = start;
        result[QStringLiteral("nextCursor")] = (end < totalCount) ? end : QVariant(-1);
    }
    else
    {
        result[QStringLiteral("algorithms")] = algList;
        result[QStringLiteral("count")] = totalCount;
    }
    return result;
}

QVariantMap McpServer::handleSearchAlgorithms(const QVariantMap &arguments)
{
    // Authoritative search contract (capability search track): every filter
    // maps to declared descriptor metadata, evaluated by the same engine the
    // CLI drives — identical ids and ordering across surfaces by
    // construction.
    sicnu::processing::AlgorithmSearchQuery query;
    query.text = arguments.value(QStringLiteral("query")).toString().toStdString();
    query.group = arguments.value(QStringLiteral("group")).toString().toStdString();
    query.tags = sicnu::processing::splitSearchList(
        arguments.value(QStringLiteral("tag")).toString().toStdString() );
    query.purpose = arguments.value(QStringLiteral("purpose")).toString().toStdString();
    query.taskFamily = arguments.value(QStringLiteral("task")).toString().toStdString();
    query.modalities = sicnu::processing::splitSearchList(
        arguments.value(QStringLiteral("modality")).toString().toStdString() );
    query.inputType = arguments.value(QStringLiteral("input_type")).toString().toStdString();
    query.outputType = arguments.value(QStringLiteral("output_type")).toString().toStdString();
    query.largeRasterSafeOnly =
        arguments.value(QStringLiteral("large_raster_safe")).toBool();
    query.limit = mcpPageLimit(arguments.value(QStringLiteral("limit")).toInt());
    query.cursor = mcpTypedCursor(arguments, QStringLiteral("search_algorithms"));

    // Search universe mirrors list_algorithms exactly: registry descriptors
    // plus provider algorithms (gdal:/otb:/native:/qgis:) reachable through
    // the same dispatcher. Providers enter through their adapter descriptor —
    // the same typed-port view the old findAdapter path produced — so
    // text/group/tag/purpose and input/output-type filters all resolve;
    // facets that only exist in authored agentMetadata (taskFamily,
    // modality, largeRasterSafe) still don't match providers.
    auto universe = sicnu::processing::AtomicAlgorithmRegistry::instance().listDescriptors();
    QSet<QString> seenIds;
    seenIds.reserve( universe.size() + 200 );
    for ( const auto &desc : universe )
        seenIds.insert( QString::fromStdString( desc.id ) );

    QHash<QString, const QgsProcessingAlgorithm *> providers;
    if ( QgsApplication::processingRegistry() )
    {
        const QList<const QgsProcessingAlgorithm *> algs =
            QgsApplication::processingRegistry()->algorithms();
        providers.reserve( algs.size() );
        for ( const QgsProcessingAlgorithm *alg : algs )
        {
            if ( !alg || seenIds.contains( alg->id() ) )
                continue;
            seenIds.insert( alg->id() );
            providers.insert( alg->id(), alg );
            universe.push_back( providerSearchDescriptor( alg ) );
        }
    }

    const auto result = sicnu::processing::searchAlgorithms( universe, query );
    if ( result.error.has_value() )
        throw McpToolError( QStringLiteral("search_algorithms: ")
                                + QString::fromStdString( *result.error ),
                            QStringLiteral("INVALID_QUERY"), QStringLiteral("validation") );

    QVariantList page;
    for ( const auto &hit : result.hits )
    {
        const auto &desc = universe[hit.index];
        const auto providerIt = providers.constFind( QString::fromStdString( desc.id ) );
        page.append( providerIt != providers.constEnd()
                         ? providerEntryMap( providerIt.value() )
                         : algorithmEntryMap( desc ) );
    }

    QVariantMap out;
    out[QStringLiteral("algorithms")] = page;
    out[QStringLiteral("count")] = static_cast<int>(page.size());
    out[QStringLiteral("total")] = result.total;
    out[QStringLiteral("limit")] = result.limit;
    out[QStringLiteral("cursor")] = result.cursor;
    out[QStringLiteral("nextCursor")] = result.nextCursor;

    // Zero hits: hand the agent the honest filter vocabulary (declared
    // metadata only) plus closest id suggestions, so a bad filter value is
    // debuggable instead of a silent empty list.
    if ( result.total == 0 )
    {
        const auto toList = []( const std::vector<std::string> &values ) {
            QVariantList list;
            for ( const auto &v : values )
                list.append( QString::fromStdString( v ) );
            return list;
        };
        QVariantMap vocabulary;
        vocabulary[QStringLiteral("groups")] = toList( result.vocabulary.groups );
        vocabulary[QStringLiteral("tags")] = toList( result.vocabulary.tags );
        vocabulary[QStringLiteral("taskFamilies")] = toList( result.vocabulary.taskFamilies );
        vocabulary[QStringLiteral("modalities")] = toList( result.vocabulary.modalities );
        vocabulary[QStringLiteral("dataTypes")] = toList( result.vocabulary.dataTypes );
        QVariantMap hints;
        hints[QStringLiteral("vocabulary")] = vocabulary;
        hints[QStringLiteral("suggestions")] = toList( result.suggestions );
        out[QStringLiteral("hints")] = hints;
    }
    return out;
}

QVariantMap McpServer::handleListOperators(int limit, int cursor)
{
    QVariantMap result;
    QVariantList opList;

    auto &registry = sicnu::operators::RSOperatorRegistry::instance();
    const auto names = registry.operatorNames();
    for (const std::string &name : names) {
        auto op = registry.create(name);
        if (!op)
            continue;

        QVariantMap opMap;
        opMap[QStringLiteral("id")] = QString::fromStdString(op->name());
        opMap[QStringLiteral("displayName")] = QString::fromStdString(op->displayName());
        opMap[QStringLiteral("group")] = QString::fromStdString(op->group());
        opMap[QStringLiteral("description")] = QString::fromStdString(op->description());

        const Json::Value meta = op->metadata();
        if (meta.isObject() && !meta.empty()) {
            opMap[QStringLiteral("metadata")] = sicnu::processing::jsonObjectToVariantMap(meta);
        }

        opList.append(opMap);
    }

    result[QStringLiteral("operators")] = opList;
    const int totalCount = static_cast<int>(opList.size());
    if (limit > 0)
    {
        const int start = qMax(0, cursor);
        const int end = start >= totalCount
                          ? totalCount
                          : static_cast<int>( qMin<qint64>( totalCount, static_cast<qint64>( start ) + limit ) );
        QVariantList page;
        for (int i = start; i < end; ++i)
            page.append(opList.at(i));
        result[QStringLiteral("operators")] = page;
        result[QStringLiteral("count")] = static_cast<int>(page.size());
        result[QStringLiteral("total")] = totalCount;
        result[QStringLiteral("limit")] = limit;
        result[QStringLiteral("cursor")] = start;
        result[QStringLiteral("nextCursor")] = (end < totalCount) ? end : QVariant(-1);
    }
    else
    {
        result[QStringLiteral("count")] = totalCount;
    }
    return result;
}

QVariantMap McpServer::handleGetOperatorSchema(const QString &operatorId)
{
    auto op = sicnu::operators::RSOperatorRegistry::instance().create(operatorId.toStdString());
    if (!op) {
        throw std::runtime_error(QStringLiteral("Operator not found: %1").arg(operatorId).toStdString());
    }

    // Uniform schema surface carries the Determinism Grade (#659, ADR 0124)
    // so GUI / CLI / MCP / agents see one vocabulary.
    Json::Value schemaJson = op->schema();
    sicnu::operators::schema::stampDeterminismGrade(schemaJson, op->determinismGrade());
    QVariantMap result = sicnu::processing::jsonObjectToVariantMap(schemaJson);
    result[QStringLiteral("operator_id")] = operatorId;
    result[QStringLiteral("metadata")] = sicnu::processing::jsonObjectToVariantMap(op->metadata());
    return result;
}

bool McpServer::isToolIdAllowed(const QString &toolId, QString *reason)
{
    bool isCustom = false;
    if (idHasAllowedPrefix(toolId, &isCustom))
        return true;

    if (isCustom || toolId.startsWith(QStringLiteral("custom_tools:"))) {
        if (envFlagEnabled("SICNU_MCP_TRUST_CUSTOM_TOOLS"))
            return true;
        if (reason) {
            *reason = QStringLiteral(
                "Tool id '%1' is blocked by default (custom_tools). "
                "Set SICNU_MCP_TRUST_CUSTOM_TOOLS=1 to allow.").arg(toolId);
        }
        return false;
    }

    if (reason) {
        // Render the enforced policy from surface_registry's table — the
        // message used to hand-enumerate a long-stale prefix subset, which
        // misdirected agents trying to recover from a denial.
        const QStringList prefixes =
            sicnu::agent::tool_catalog::surfaceAllowedPrefixes();
        QStringList quoted;
        quoted.reserve(prefixes.size());
        for (const QString &prefix : prefixes)
            quoted.append(prefix);
        *reason = QStringLiteral(
                      "Tool id '%1' is not in the MCP allow-list (%2).")
                      .arg(toolId, quoted.join(QStringLiteral(", ")));
    }
    return false;
}

bool McpServer::validateWorkspacePaths(const QVariantMap &parameters, QString *reason)
{
    // Default-deny (review P1-1): an unset SICNU_MCP_WORKSPACE no longer
    // means "every path is allowed" — the sandbox falls back to the process
    // CWD (or ~/.exp-rs/workspace when the CWD is / or $HOME).
    const QString workspace = sicnu::agent::tool_catalog::containment::effectiveMcpWorkspaceRoot();

    QString detail;
    if (collectOutsideWorkspace(parameters, workspace, &detail)) {
        if (reason)
            *reason = detail;
        return false;
    }
    return true;
}

QVariantMap McpServer::dispatchToolCall(const QString &toolId, const QVariantMap &parameters, bool isOperatorCall)
{
    SICNU_LOG_INFO(SicnuLogTags::MCP, QString("Executing tool: %1").arg(toolId));

    const bool pythonScript = toolId == QStringLiteral("python:run_script")
                              || toolId == QStringLiteral("python_run_script");
    const QString policyToolId = pythonScript ? QStringLiteral("python:run_script") : toolId;
    QString denyReason;
    if (!isToolIdAllowed(policyToolId, &denyReason)) {
        SICNU_LOG_ERROR(SicnuLogTags::MCP, denyReason);
        throw std::runtime_error(denyReason.toStdString());
    }
    // Inline Python is source text. Keep its file inputs and destinations
    // under the ordinary policy, and retain the source in the real envelope.
    QVariantMap pathArgs = parameters;
    if (pythonScript)
        pathArgs.remove(QStringLiteral("script"));
    if (!validateWorkspacePaths(pathArgs, &denyReason)) {
        SICNU_LOG_ERROR(SicnuLogTags::MCP, denyReason);
        throw std::runtime_error(denyReason.toStdString());
    }

    // Tool calls enter the Task Center through the ToolCallDispatcher,
    // which parses the envelope, normalizes the id, and validates required
    // descriptor inputs before submission. MCP never blocks on completion.
    Json::Value envelope(Json::objectValue);
    envelope["name"] = toolId.toStdString();
    envelope["parameters"] = sicnu::processing::variantToJsonValue(parameters);

    const QString reason = mDispatcher.rejectionReason(envelope);
    if (!reason.isEmpty()) {
        if (reason.startsWith(QStringLiteral("Algorithm not registered:"))) {
            const QString msg = isOperatorCall
                ? (QStringLiteral("Operator not found: ") + toolId)
                : (QStringLiteral("Algorithm not found: ") + toolId);
            SICNU_LOG_ERROR(SicnuLogTags::MCP, msg);
            throw std::runtime_error(msg.toStdString());
        }
        SICNU_LOG_ERROR(SicnuLogTags::MCP, reason);
        throw std::runtime_error(reason.toStdString());
    }

    if (sicnu::processing::ToolCallDispatcher::isInteractionAction(toolId.toStdString())) {
        const Json::Value resVal = mDispatcher.dispatchAndAwait(envelope);
        if (resVal.isObject() && resVal.isMember("status") && resVal["status"].asString() == "error") {
            const QString errMsg = resVal.isMember("errorMessage")
                ? QString::fromStdString(resVal["errorMessage"].asString())
                : QStringLiteral("Interaction tool execution failed");
            const QString errCode = resVal.isMember("errorCode")
                ? QString::fromStdString(resVal["errorCode"].asString())
                : QStringLiteral("INTERACTION_ERROR");
            throw McpToolError(errMsg, errCode, QStringLiteral("runtime"));
        }
        return sicnu::processing::jsonObjectToVariantMap(resVal);
    }

    long taskId = -1;
    QString submitError;
    if (!mDispatcher.submit(envelope, {}, &submitError, &taskId) || taskId <= 0) {
        const QString msg = submitError.isEmpty()
            ? QStringLiteral("Failed to submit tool execution to Task Center")
            : submitError;
        SICNU_LOG_ERROR(SicnuLogTags::MCP, msg);
        throw std::runtime_error(msg.toStdString());
    }

    QVariantMap result;
    result[QStringLiteral("execution_id")] = sicnu::processing::ExecutionId::fromTaskId(taskId).toWire();
    result[QStringLiteral("status")] = QStringLiteral("running");
    if (isOperatorCall) {
        result[QStringLiteral("operator_id")] = toolId;
    } else {
        result[QStringLiteral("algorithm_id")] = toolId;
    }
    return result;
}

QVariantMap McpServer::handleExecuteOperator(const QString &operatorId, const QVariantMap &parameters)
{
    return dispatchToolCall(operatorId, parameters, /*isOperatorCall=*/true);
}

QVariantMap McpServer::handleGetAlgorithmSchema(const QString &algorithmId)
{
    const auto adapter = sicnu::processing::AtomicAlgorithmRegistry::instance().findAdapter(algorithmId.toStdString());
    if (!adapter)
    {
        throw std::runtime_error(QStringLiteral("Algorithm not found: %1").arg(algorithmId).toStdString());
    }

    const auto desc = adapter->descriptor();
    QVariantMap result = sicnu::processing::jsonObjectToVariantMap(desc.toInputSchema());
    result[QStringLiteral("algorithm_id")] = algorithmId;
    result[QStringLiteral("outputs")] = sicnu::processing::jsonObjectToVariantMap(desc.toOutputSchema());
    result[QStringLiteral("metadata")] = sicnu::processing::jsonObjectToVariantMap(desc.agentMetadata.toJson());
    attachCatalogEntry( result, algorithmId );
    return result;
}

QVariantMap McpServer::handlePreflightAlgorithm(const QString &algorithmId, const QVariantMap &parameters)
{
    // Preflight probes datasets (size/bands/CRS) at the caller-provided paths,
    // so it must honour the same SICNU_MCP_WORKSPACE containment as the
    // execute path - otherwise read-probing any file outside the workspace is
    // possible through this meta tool (#640).
    const bool pythonScript = algorithmId == QStringLiteral("python:run_script")
                              || algorithmId == QStringLiteral("python_run_script");
    QVariantMap pathArgs = parameters;
    if (pythonScript)
        pathArgs.remove(QStringLiteral("script"));
    QString denyReason;
    if (!validateWorkspacePaths(pathArgs, &denyReason))
    {
        SICNU_LOG_ERROR(SicnuLogTags::MCP, denyReason);
        throw McpToolError(algorithmId + QStringLiteral(": ") + denyReason,
                           QStringLiteral("PATH_OUTSIDE_WORKSPACE"),
                           QStringLiteral("validation"));
    }

    const Json::Value paramsJson = sicnu::processing::variantToJsonValue(parameters);
    const std::string canonicalId = pythonScript ? "python:run_script" : algorithmId.toStdString();
    const Json::Value preflight = sicnu::processing::preflightAlgorithm(canonicalId, paramsJson);
    return sicnu::processing::jsonObjectToVariantMap(preflight);
}

QVariantMap McpServer::handleExecuteAlgorithm(const QString &algorithmId, const QVariantMap &parameters)
{
    return dispatchToolCall(algorithmId, parameters, /*isOperatorCall=*/false);
}

QVariantMap McpServer::handleGetExecutionStatus(const QString &executionId)
{
    const auto parsedId = sicnu::processing::ExecutionId::fromWire(executionId);
    if (!parsedId)
        throw std::runtime_error("Execution ID not found: " + executionId.toStdString());
    const long taskId = parsedId->taskId();

    sicnu::AlgorithmTaskInfo info = sicnu::TaskCenter::instance().getTaskInfo(taskId);
    if (info.taskId != taskId)
        throw std::runtime_error("Execution ID not found: " + executionId.toStdString());

    if (info.algorithmId == QStringLiteral("python:run_script") && info.status == sicnu::TaskStatus::Completed)
    {
        // A worker completing is not the same as delivering its Data Asset.
        // Publish on this owner thread (or reuse the commit-once outcome)
        // before exposing the final path and asset identity to the agent.
        info.resultPayload = mDispatcher.buildCommittedResultPayload(info);
        if (info.resultPayload["status"].asString() != "success"
            || !info.resultPayload["assetId"].isString() || info.resultPayload["assetId"].asString().empty())
        {
            info.status = sicnu::TaskStatus::Failed;
            info.errorMessage = QString::fromStdString(
                info.resultPayload.get("errorMessage", "Python output was not delivered as an asset").asString());
        }
    }
    return executionStatusResponse(m_dataManager, executionId, info);
}

QVariantMap McpServer::handleCancelExecution(const QString &executionId)
{
    const auto parsedId = sicnu::processing::ExecutionId::fromWire(executionId);
    if (!parsedId)
        throw std::runtime_error("Execution ID not found: " + executionId.toStdString());
    const long taskId = parsedId->taskId();

    if (!sicnu::TaskCenter::instance().cancelTask(taskId)) {
        // cancelTask returned false: the task is already terminal (or gone).
        // Report its ACTUAL status instead of a blanket "canceled" (ADR 0022).
        const sicnu::AlgorithmTaskInfo info = sicnu::TaskCenter::instance().getTaskInfo(taskId);
        if (info.taskId != taskId)
            throw std::runtime_error("Execution ID not found: " + executionId.toStdString());

        return handleGetExecutionStatus(executionId);
    }

    QVariantMap result;
    result[QStringLiteral("execution_id")] = executionId;
    result[QStringLiteral("status")] = QStringLiteral("canceled");
    return result;
}

QVariantMap McpServer::handleListLayers()
{
    QVariantMap result;
    QVariantList layerList;

    // Displayed-layer state, resolved up front (secondary source): path -> Qgs
    // layer id. QgsProject::mapLayers() is empty headless and never contains
    // committed-but-not-displayed assets (#688).
    QMap<QString, QString> displayedLayerIdByPath;
    if (QgsProject::instance())
    {
        const QMap<QString, QgsMapLayer *> layers = QgsProject::instance()->mapLayers();
        for (auto it = layers.begin(); it != layers.end(); ++it)
        {
            QgsMapLayer *layer = it.value();
            if (layer)
                displayedLayerIdByPath.insert(layer->source(), layer->id());
        }
    }

    // Primary source: the DataManager catalog.
    if (m_dataManager)
    {
        for (const auto &snapshot : m_dataManager->assets())
        {
            QVariantMap layerMap;
            const QString assetId = snapshot.id().toString();
            layerMap[QStringLiteral("id")] = assetId;
            layerMap[QStringLiteral("assetId")] = assetId;
            layerMap[QStringLiteral("revision")] = qulonglong(snapshot.revision().value());
            layerMap[QStringLiteral("name")] = snapshot.displayName();
            const bool isVector = snapshot.kind() == sicnu::data::AssetKind::Vector;
            layerMap[QStringLiteral("type")] = isVector ? QStringLiteral("vector") : QStringLiteral("raster");
            layerMap[QStringLiteral("kind")] = sicnu::agent::catalogKindLabel(snapshot.kind());
            layerMap[QStringLiteral("path")] = snapshot.source().canonicalSource;
            layerMap[QStringLiteral("source")] = snapshot.source().canonicalSource;
            if (const auto *raster = std::get_if<sicnu::data::RasterStructure>(&snapshot.structure());
                raster && raster->bandCount >= 0)
            {
                layerMap[QStringLiteral("bandCount")] = raster->bandCount;
                layerMap[QStringLiteral("crs")] = sicnu::agent::catalogCrsAuthidFromWkt(raster->crsWkt);
            }
            const QString layerId = displayedLayerIdByPath.value(snapshot.source().canonicalSource);
            if (!layerId.isEmpty())
            {
                layerMap[QStringLiteral("displayed")] = true;
                layerMap[QStringLiteral("layerId")] = layerId;
            }
            layerList.append(layerMap);
        }
    }

    // Secondary enrichment: displayed layers absent from the catalog keep the
    // original entry shape (a pure-Qgs project still lists layers).
    if (QgsProject::instance())
    {
        QMap<QString, QgsMapLayer *> layers = QgsProject::instance()->mapLayers();
        for (auto it = layers.begin(); it != layers.end(); ++it)
        {
            QgsMapLayer *layer = it.value();
            if (!layer)
                continue;
            bool inCatalog = false;
            if (m_dataManager)
            {
                for (const auto &snapshot : m_dataManager->assets())
                {
                    if (sicnu::agent::catalogSameSourcePath(snapshot.source().canonicalSource, layer->source()))
                    {
                        inCatalog = true;
                        break;
                    }
                }
            }
            if (inCatalog)
                continue;

            QVariantMap layerMap;
            layerMap[QStringLiteral("id")] = layer->id();
            layerMap[QStringLiteral("name")] = layer->name();
            layerMap[QStringLiteral("type")] = (layer->type() == Qgis::LayerType::Raster) ? QStringLiteral("raster") : QStringLiteral("vector");
            layerMap[QStringLiteral("source")] = layer->source();
            layerMap[QStringLiteral("displayed")] = true;
            layerList.append(layerMap);
        }
    }

    result[QStringLiteral("layers")] = layerList;
    return result;
}

QVariantMap McpServer::handleDescribeDataset(const QString &layerId)
{
    // Primary source: the DataManager catalog — an asset id, canonical path,
    // or display name. Covers headless sessions and every committed asset,
    // displayed or not (#688).
    if (const auto snapshot = sicnu::agent::catalogResolveAsset(m_dataManager, layerId))
    {
        QVariantMap result;
        const QString assetIdText = snapshot->id().toString();
        result[QStringLiteral("id")] = assetIdText;
        result[QStringLiteral("assetId")] = assetIdText;
        result[QStringLiteral("revision")] = qulonglong(snapshot->revision().value());
        result[QStringLiteral("name")] = snapshot->displayName();
        result[QStringLiteral("kind")] = sicnu::agent::catalogKindLabel(snapshot->kind());
        const bool isVector = snapshot->kind() == sicnu::data::AssetKind::Vector;
        result[QStringLiteral("type")] = isVector ? QStringLiteral("vector") : QStringLiteral("raster");
        result[QStringLiteral("path")] = snapshot->source().canonicalSource;
        result[QStringLiteral("source")] = snapshot->source().canonicalSource;

        if (const auto *raster = std::get_if<sicnu::data::RasterStructure>(&snapshot->structure()))
        {
            result[QStringLiteral("crs")] = sicnu::agent::catalogCrsAuthidFromWkt(raster->crsWkt);
            result[QStringLiteral("width")] = raster->width;
            result[QStringLiteral("height")] = raster->height;
            result[QStringLiteral("band_count")] = raster->bandCount;

            if (raster->extent.valid)
            {
                result[QStringLiteral("extent")] = QVariantMap{
                    {QStringLiteral("xmin"), raster->extent.minimumX},
                    {QStringLiteral("ymin"), raster->extent.minimumY},
                    {QStringLiteral("xmax"), raster->extent.maximumX},
                    {QStringLiteral("ymax"), raster->extent.maximumY}
                };
            }

            QVariantList bands;
            for (int i = 0; i < raster->bands.size(); ++i)
            {
                const sicnu::data::RasterBandStructure &band = raster->bands.at(i);
                QVariantMap bandMap;
                bandMap[QStringLiteral("index")] = band.number > 0 ? band.number : i + 1;
                bandMap[QStringLiteral("dataType")] = band.dataType;
                bandMap[QStringLiteral("color_interpretation")] = band.colorInterpretation;
                bandMap[QStringLiteral("has_nodata")] = band.noDataValue.has_value();
                if (band.noDataValue)
                    bandMap[QStringLiteral("nodata_value")] = *band.noDataValue;
                bandMap[QStringLiteral("role")] = sicnu::data::bandRoleToString(band.role);
                bands.append(bandMap);
            }
            result[QStringLiteral("bands")] = bands;
        }
        else if (const auto *vector = std::get_if<sicnu::data::VectorStructure>(&snapshot->structure()))
        {
            result[QStringLiteral("layer_count")] = vector->layerCount;
            if (!vector->layers.isEmpty())
                result[QStringLiteral("crs")] = sicnu::agent::catalogCrsAuthidFromWkt(vector->layers.first().crsWkt);
            QVariantList layers;
            for (const sicnu::data::VectorLayerStructure &layer : vector->layers)
            {
                QVariantMap layerMap;
                layerMap[QStringLiteral("name")] = layer.name;
                layerMap[QStringLiteral("feature_count")] = static_cast<qlonglong>(layer.featureCount);
                layerMap[QStringLiteral("geometry_type")] = layer.geometryType;
                layerMap[QStringLiteral("crs")] = sicnu::agent::catalogCrsAuthidFromWkt(layer.crsWkt);
                layers.append(layerMap);
            }
            result[QStringLiteral("layers")] = layers;
        }
        return result;
    }

    // Secondary source: QgsProject displayed layers.
    QgsMapLayer *layer = QgsProject::instance()->mapLayer(layerId);
    if (!layer)
    {
        // Try resolving by name
        QList<QgsMapLayer *> layers = QgsProject::instance()->mapLayersByName(layerId);
        if (!layers.isEmpty())
        {
            layer = layers.first();
        }
    }

    if (!layer && m_dataManager)
    {
        // #688: headless fallback — resolve the target against the asset
        // catalog (by AssetId, then by display name) and answer from the
        // registered structure instead of failing with "Layer not found".
        const auto id = sicnu::data::AssetId::fromString(layerId);
        std::optional<sicnu::data::AssetSnapshot> snapshot;
        if (id)
            snapshot = m_dataManager->asset(*id);
        if (!snapshot)
        {
            for (const auto &candidate : m_dataManager->assets())
            {
                if (candidate.displayName() == layerId)
                {
                    snapshot = candidate;
                    break;
                }
            }
        }
        if (snapshot)
        {
            QVariantMap assetResult;
            assetResult[QStringLiteral("id")] = snapshot->id().toString();
            assetResult[QStringLiteral("name")] = snapshot->displayName();
            assetResult[QStringLiteral("source")] = snapshot->source().canonicalSource;
            const auto &structure = snapshot->structure();
            if (const auto *raster = std::get_if<sicnu::data::RasterStructure>(&structure))
            {
                assetResult[QStringLiteral("type")] = QStringLiteral("raster");
                assetResult[QStringLiteral("width")] = raster->width;
                assetResult[QStringLiteral("height")] = raster->height;
                assetResult[QStringLiteral("bands")] = raster->bandCount;
                assetResult[QStringLiteral("crs")] = raster->crsWkt;
                if (raster->extent.valid)
                {
                    assetResult[QStringLiteral("extent")] = QVariantMap{
                        {QStringLiteral("xmin"), raster->extent.minimumX},
                        {QStringLiteral("ymin"), raster->extent.minimumY},
                        {QStringLiteral("xmax"), raster->extent.maximumX},
                        {QStringLiteral("ymax"), raster->extent.maximumY}
                    };
                }
            }
            else if (const auto *vector = std::get_if<sicnu::data::VectorStructure>(&structure))
            {
                assetResult[QStringLiteral("type")] = QStringLiteral("vector");
                assetResult[QStringLiteral("layerCount")] = vector->layerCount;
                if (!vector->layers.isEmpty())
                    assetResult[QStringLiteral("crs")] = vector->layers.first().crsWkt;
            }
            return assetResult;
        }
    }

    if (!layer)
    {
        throw std::runtime_error("Layer not found: " + layerId.toStdString());
    }

    QVariantMap result;
    result[QStringLiteral("id")] = layer->id();
    result[QStringLiteral("name")] = layer->name();
    result[QStringLiteral("type")] = (layer->type() == Qgis::LayerType::Raster) ? QStringLiteral("raster") : QStringLiteral("vector");
    result[QStringLiteral("crs")] = layer->crs().authid();

    QgsRectangle extent = layer->extent();
    result[QStringLiteral("extent")] = QVariantMap{
        {QStringLiteral("xmin"), extent.xMinimum()},
        {QStringLiteral("ymin"), extent.yMinimum()},
        {QStringLiteral("xmax"), extent.xMaximum()},
        {QStringLiteral("ymax"), extent.yMaximum()}
    };

    if (layer->type() == Qgis::LayerType::Raster)
    {
        QgsRasterLayer *raster = qobject_cast<QgsRasterLayer *>(layer);
        if (raster && raster->dataProvider())
        {
            QgsRasterDataProvider *provider = raster->dataProvider();
            result[QStringLiteral("width")] = raster->width();
            result[QStringLiteral("height")] = raster->height();
            result[QStringLiteral("band_count")] = provider->bandCount();

            // Semantic band roles (SICNU_BAND_ROLE product metadata) so the
            // agent can select bands by role ("nir", "red", "qa") instead of
            // band numbers (ADR 0087). Empty when the raster carries none.
            GdalDatasetWrapper ds;
            const bool rolesAvailable = ds.open(raster->source());

            QVariantList bands;
            for (int i = 1; i <= provider->bandCount(); ++i)
            {
                QVariantMap bandMap;
                bandMap[QStringLiteral("index")] = i;
                bandMap[QStringLiteral("color_interpretation")] = provider->colorInterpretationName(i);
                bandMap[QStringLiteral("dataType")] = mcpDataTypeToString(provider->dataType(i));
                bandMap[QStringLiteral("has_nodata")] = provider->sourceHasNoDataValue(i);
                if (provider->sourceHasNoDataValue(i))
                {
                    bandMap[QStringLiteral("nodata_value")] = provider->sourceNoDataValue(i);
                }
                bandMap[QStringLiteral("role")] =
                    rolesAvailable ? ds.bandMetadataItem(i, "SICNU_BAND_ROLE") : QString();
                bands.append(bandMap);
            }
            result[QStringLiteral("bands")] = bands;
        }
    }
    else if (layer->type() == Qgis::LayerType::Vector)
    {
        QgsVectorLayer *vector = qobject_cast<QgsVectorLayer *>(layer);
        if (vector)
        {
            // #701: featureCount() can force a full provider-side scan on
            // layers whose count is not cached; surface the provider count
            // only when it is cheap/known, "unknown" otherwise (mirrors
            // vector_inspect_tool).
            const qlonglong providerCount = vector->dataProvider()
                                                 ? static_cast<qlonglong>( vector->dataProvider()->featureCount() )
                                                 : -1;
            // Omit when unknown: the key's type must stay numeric for
            // clients (review P2 — number/string wobble breaks typed parsers).
            if ( providerCount >= 0 )
                result[QStringLiteral("feature_count")] = providerCount;

            QString geomType = QStringLiteral("Unknown");
            switch (vector->geometryType())
            {
                case Qgis::GeometryType::Point: geomType = QStringLiteral("Point"); break;
                case Qgis::GeometryType::Line: geomType = QStringLiteral("Line"); break;
                case Qgis::GeometryType::Polygon: geomType = QStringLiteral("Polygon"); break;
                case Qgis::GeometryType::Null: geomType = QStringLiteral("Null"); break;
                default: break;
            }
            result[QStringLiteral("geometry_type")] = geomType;

            QVariantList fields;
            QgsFields layerFields = vector->fields();
            for (int i = 0; i < layerFields.count(); ++i)
            {
                QVariantMap fieldMap;
                fieldMap[QStringLiteral("name")] = layerFields.at(i).name();
                fieldMap[QStringLiteral("type")] = layerFields.at(i).typeName();
                fields.append(fieldMap);
            }
            result[QStringLiteral("fields")] = fields;
        }
    }

    return result;
}

QVariantMap McpServer::handleGetLineage(const QString &assetIdText)
{
    if (!m_dataManager)
    {
        throw std::runtime_error("Data manager is not available");
    }
    const auto id = sicnu::data::AssetId::fromString(assetIdText);
    if (!id)
    {
        throw std::runtime_error("Invalid asset id: " + assetIdText.toStdString());
    }
    const auto snapshot = m_dataManager->asset(*id);
    if (!snapshot)
    {
        throw std::runtime_error("Asset not found: " + assetIdText.toStdString());
    }

    QVariantMap result;
    result[QStringLiteral("id")] = snapshot->id().toString();
    result[QStringLiteral("name")] = snapshot->displayName();
    result[QStringLiteral("source")] = snapshot->source().canonicalSource;

    // The deriving algorithm + parameters when this asset was produced.
    if (const auto prov = m_dataManager->provenance(*id))
    {
        result[QStringLiteral("provenance")] = prov->toJson().toVariantMap();
    }

    // Input assets this one was derived from, with display names resolved.
    QVariantList inputs;
    for (const auto &inputId : m_dataManager->derivedFrom(*id))
    {
        QVariantMap entry;
        entry[QStringLiteral("id")] = inputId.toString();
        if (const auto inputSnapshot = m_dataManager->asset(inputId))
        {
            entry[QStringLiteral("name")] = inputSnapshot->displayName();
        }
        inputs.append(entry);
    }
    result[QStringLiteral("derivedFrom")] = inputs;

    // Assets derived from this one.
    QVariantList outputs;
    for (const auto &outputId : m_dataManager->derivedOutputsOf(*id))
    {
        QVariantMap entry;
        entry[QStringLiteral("id")] = outputId.toString();
        if (const auto outputSnapshot = m_dataManager->asset(outputId))
        {
            entry[QStringLiteral("name")] = outputSnapshot->displayName();
        }
        outputs.append(entry);
    }
    result[QStringLiteral("derivedOutputsOf")] = outputs;

    return result;
}

QVariantMap McpServer::handleListInteractionTools()
{
    QVariantMap result;
    QVariantList tools;
    const auto toolList = sicnu::agent::InteractionToolRegistry::instance().listTools();
    for (const auto &def : toolList)
    {
        QVariantMap tool;
        tool[QStringLiteral("name")] = QString::fromStdString(def.name);
        tool[QStringLiteral("displayName")] = QString::fromStdString(def.displayName);
        tool[QStringLiteral("category")] = QString::fromStdString(def.category);
        tool[QStringLiteral("description")] = QString::fromStdString(def.description);
        tool[QStringLiteral("inputSchema")] = sicnu::processing::jsonObjectToVariantMap(def.inputSchema);
        tools.append(tool);
    }
    result[QStringLiteral("tools")] = tools;
    return result;
}

QVariantMap McpServer::handleGetInteractionSchema(const QString &toolName)
{
    const auto toolOpt = sicnu::agent::InteractionToolRegistry::instance().findTool(toolName.toStdString());
    if (!toolOpt.has_value())
    {
        throw std::runtime_error("Interaction tool not found: " + toolName.toStdString());
    }
    QVariantMap result;
    result[QStringLiteral("name")] = QString::fromStdString(toolOpt->name);
    result[QStringLiteral("displayName")] = QString::fromStdString(toolOpt->displayName);
    result[QStringLiteral("category")] = QString::fromStdString(toolOpt->category);
    result[QStringLiteral("description")] = QString::fromStdString(toolOpt->description);
    result[QStringLiteral("inputSchema")] = sicnu::processing::jsonObjectToVariantMap(toolOpt->inputSchema);
    return result;
}

// ── prompts surface (track 02 WP B): recipe-catalog projection ──────────────

QVariantMap McpServer::handlePromptsList(int limit, int cursor)
{
    QVariantMap result;
    auto &catalog = sicnu::agent::harness::RecipeCatalog::instance();
    if (!catalog.loaded())
        catalog.reload(); // catalog's own default-directory load path — the projection adds no order
    const Json::Value prompts = catalog.promptSummaries();
    const int total = static_cast<int>(prompts.size());
    QVariantList page;
    int nextCursor = -1;
    for (int i = cursor; i < total; ++i)
    {
        if (page.size() >= limit)
        {
            nextCursor = i;
            break;
        }
        page.append(sicnu::processing::jsonValueToVariant(prompts[static_cast<Json::ArrayIndex>(i)]));
    }
    result[QStringLiteral("prompts")] = page;
    result[QStringLiteral("count")] = page.size();
    result[QStringLiteral("total")] = total;
    result[QStringLiteral("cursor")] = cursor;
    if (nextCursor >= 0)
        result[QStringLiteral("nextCursor")] = nextCursor;
    return result;
}

QVariantMap McpServer::handlePromptsGet(const QString &name, const QVariantMap &arguments)
{
    auto &catalog = sicnu::agent::harness::RecipeCatalog::instance();
    if (!catalog.loaded())
        catalog.reload();

    if (name.size() > 256)
        throw McpToolError(QStringLiteral("prompts/get: name too long"),
                           QStringLiteral("INVALID_PARAMETER"), QStringLiteral("validation"), -32602);

    Json::Value argsJson(Json::objectValue);
    for (auto it = arguments.constBegin(); it != arguments.constEnd(); ++it)
        argsJson[it.key().toStdString()] = sicnu::processing::variantToJsonValue(it.value());

    sicnu::agent::harness::HarnessError harnessError;
    const std::string rendered =
        catalog.promptDocument(name.toStdString(), argsJson, harnessError);
    if (rendered.empty() || !harnessError.summary.empty())
    {
        // Unknown prompt, unknown argument and missing required slot are all
        // invalid-params protocol faults (-32602); the harness code rides along.
        throw McpToolError(harnessError.summary.empty()
                               ? QStringLiteral("prompts/get: unknown failure")
                               : QString::fromStdString(harnessError.summary),
                           QString::fromStdString(harnessError.code),
                           QStringLiteral("validation"), -32602);
    }

    // Wire budgets: the shared redaction pass first (credentials never leave
    // the process), then the 64 KiB render cap.
    const QString redacted =
        sicnu::agent::tool_catalog::redaction::redact(QString::fromStdString(rendered));
    const QByteArray utf8 = redacted.toUtf8();
    if (utf8.size() > kMaxPromptRenderBytes)
        throw McpToolError(
            QStringLiteral("rendered prompt exceeds the %1 KiB budget (%2 bytes)")
                .arg(kMaxPromptRenderBytes / 1024)
                .arg(utf8.size()),
            QStringLiteral("PROMPT_TOO_LARGE"), QStringLiteral("validation"), -32000);

    QVariantMap content;
    content[QStringLiteral("type")] = QStringLiteral("text");
    content[QStringLiteral("text")] = QString::fromUtf8(utf8);
    QVariantMap message;
    message[QStringLiteral("role")] = QStringLiteral("user");
    message[QStringLiteral("content")] = content;
    QVariantMap result;
    result[QStringLiteral("description")] = QStringLiteral("Recipe prompt: ") + name;
    result[QStringLiteral("messages")] = QVariantList{ message };
    // Phase-2 WP E: machine-readable argument contracts ride along so the
    // model never guesses parameter shapes from prose — the same projection
    // prompts/list carries (single source: RecipeCatalog).
    sicnu::agent::harness::HarnessError argumentsError;
    const Json::Value argumentDescriptors =
        catalog.promptArguments(name.toStdString(), argumentsError);
    if (argumentsError.summary.empty())
        result[QStringLiteral("arguments")] =
            sicnu::processing::jsonValueToVariant(argumentDescriptors);
    return result;
}

QVariantMap McpServer::handleListTools(const QString &category, bool compact,
                                       int limit, int cursor)
{
    using namespace sicnu::agent::tool_catalog;
    std::optional<ToolCategory> catFilter = std::nullopt;
    if (!category.isEmpty()) {
        catFilter = tryParseToolCategory(category.toStdString());
        if (!catFilter.has_value()) {
            throw std::runtime_error(QStringLiteral("Unknown category: %1").arg(category).toStdString());
        }
    }

    const auto tools = AgentToolCatalog::instance().listTools(catFilter);
    QVariantList toolList;
    toolList.reserve(static_cast<int>(tools.size()));

    for (const auto &t : tools) {
        // ONE shared headless rule (surface_registry): a GUI-only interaction
        // entry the live registry does not actually register is hidden from
        // tools/list, list_tools, and search_tools alike.
        if (sicnu::agent::tool_catalog::headlessHidesCatalogTool(t))
            continue;
        QVariantMap toolMap;
        toolMap[QStringLiteral("category")] = QString::fromStdString(toolCategoryToString(t.category));
        toolMap[QStringLiteral("name")] = QString::fromStdString(t.name);
        toolMap[QStringLiteral("description")] = QString::fromStdString(t.description.empty() ? t.displayName : t.description);
        if (!compact)
            toolMap[QStringLiteral("schema")] = sicnu::processing::jsonValueToVariant(t.normalizedInputSchema());
        toolList.append(toolMap);
    }

    // Opt-in offset pagination (#643): limit <= 0 keeps the full payload so
    // existing clients (Pi bridge) are unaffected. The listing is
    // deterministically ordered, so a numeric cursor is stable.
    QVariantMap result;
    if (limit > 0) {
        const int start = cursor > 0 ? cursor : 0;
        QVariantList page;
        int nextCursor = -1;
        for (int i = start; i < toolList.size(); ++i) {
            if (limit > 0 && page.size() >= limit) {
                nextCursor = i;
                break;
            }
            page.append(toolList.at(i));
        }
        result[QStringLiteral("tools")] = page;
        result[QStringLiteral("count")] = page.size();
        result[QStringLiteral("total")] = toolList.size();
        result[QStringLiteral("cursor")] = start;
        if (nextCursor >= 0)
            result[QStringLiteral("nextCursor")] = nextCursor;
        result[QStringLiteral("compact")] = compact;
        return result;
    }
    result[QStringLiteral("tools")] = toolList;
    result[QStringLiteral("count")] = toolList.size();
    result[QStringLiteral("compact")] = compact;
    return result;
}

QVariantMap McpServer::handleSearchTools(const QString &query, const QString &group,
                                        const QString &tag, const QString &inputType,
                                        const QString &outputType, bool compact,
                                        int limit, int cursor,
                                        const SearchToolsFacets &facets)
{
    using namespace sicnu::agent::tool_catalog;
    SearchQuery sq;
    sq.text = query.toStdString();
    sq.group = group.toStdString();
    sq.tag = tag.toStdString();
    sq.inputType = inputType.toStdString();
    sq.outputType = outputType.toStdString();
    sq.taskFamily = facets.task.toStdString();
    sq.modality = facets.modality.toStdString();
    for ( const QString &m : facets.modalities )
        sq.modalities.push_back( m.toStdString() );
    sq.bandRoles = facets.bandRoles.toStdString();
    sq.memoryPolicy = facets.memoryPolicy.toStdString();
    sq.costClass = facets.costClass.toStdString();
    if ( facets.hasDeterministic )
        sq.deterministic = facets.deterministic;
    if ( facets.hasGpu )
        sq.gpu = facets.gpu;
    if ( facets.hasTemporal )
        sq.temporal = facets.temporal;
    if ( facets.largeRasterSafe )
        sq.largeRasterSafeOnly = true;

    const auto tools = AgentToolCatalog::instance().searchTools(sq);
    QVariantList toolList;
    toolList.reserve(static_cast<int>(tools.size()));

    for (const auto &t : tools) {
        // Same shared headless rule as handleListTools — one predicate,
        // three surfaces.
        if (sicnu::agent::tool_catalog::headlessHidesCatalogTool(t))
            continue;
        QVariantMap toolMap;
        toolMap[QStringLiteral("category")] = QString::fromStdString(toolCategoryToString(t.category));
        toolMap[QStringLiteral("name")] = QString::fromStdString(t.name);
        toolMap[QStringLiteral("description")] = QString::fromStdString(t.description.empty() ? t.displayName : t.description);
        if (!compact)
            toolMap[QStringLiteral("schema")] = sicnu::processing::jsonValueToVariant(t.normalizedInputSchema());
        toolList.append(toolMap);
    }

    // Opt-in offset pagination (#643): limit <= 0 keeps the full payload so
    // existing clients (Pi bridge) are unaffected. The listing is
    // deterministically ordered, so a numeric cursor is stable.
    QVariantMap result;
    if (limit > 0) {
        const int start = cursor > 0 ? cursor : 0;
        QVariantList page;
        int nextCursor = -1;
        for (int i = start; i < toolList.size(); ++i) {
            if (limit > 0 && page.size() >= limit) {
                nextCursor = i;
                break;
            }
            page.append(toolList.at(i));
        }
        result[QStringLiteral("tools")] = page;
        result[QStringLiteral("count")] = page.size();
        result[QStringLiteral("total")] = toolList.size();
        result[QStringLiteral("cursor")] = start;
        if (nextCursor >= 0)
            result[QStringLiteral("nextCursor")] = nextCursor;
        result[QStringLiteral("compact")] = compact;
        return result;
    }
    result[QStringLiteral("tools")] = toolList;
    result[QStringLiteral("count")] = toolList.size();
    result[QStringLiteral("compact")] = compact;
    return result;
}

QVariantMap McpServer::handleGetToolSchema(const QString &toolId)
{
    using namespace sicnu::agent::tool_catalog;
    // Discovery-authority order (R18-C C01): for Meta/Data surface entries
    // the union projection is the SAME source tools/list renders, so an
    // exact hit is answered from it FIRST — the bare aliases (list_layers /
    // describe_dataset) exist in the meta table AND as catalog data:
    // entries with DIFFERENT schemas and descriptions (list_layers,
    // describe_dataset, get_lineage), and findTool() answered with the
    // catalog copy while tools/list showed the meta copy.
    // Catalog-source hits keep the richer catalog branch below (real
    // category vocabulary + human displayName); the projection renders the
    // same normalized schema, so parity is preserved either way. findTool()
    // (with its underscore-normalization fallback) remains the last resort
    // for names the projection does not list.
    const auto surface = findSurfaceTool( toolId.toStdString() );
    if ( surface && surface->source != SurfaceToolSource::Catalog )
    {
        QVariantMap surfaceResult;
        surfaceResult[QStringLiteral("category")] =
            surface->source == SurfaceToolSource::MetaProtocol
                ? QStringLiteral("Meta")
                : QStringLiteral("Data");
        surfaceResult[QStringLiteral("name")] = QString::fromStdString(surface->name);
        surfaceResult[QStringLiteral("displayName")] = QString::fromStdString(surface->name);
        surfaceResult[QStringLiteral("description")] =
            QString::fromStdString(surface->description);
        surfaceResult[QStringLiteral("schema")] =
            sicnu::processing::jsonValueToVariant(surface->inputSchema);
        return surfaceResult;
    }

    auto tool = AgentToolCatalog::instance().findTool(toolId.toStdString());
    if (!tool) {
        throw std::runtime_error(QStringLiteral("Unknown tool: %1").arg(toolId).toStdString());
    }

    QVariantMap result;
    result[QStringLiteral("category")] = QString::fromStdString(toolCategoryToString(tool->category));
    result[QStringLiteral("name")] = QString::fromStdString(tool->name);
    result[QStringLiteral("displayName")] = QString::fromStdString(tool->displayName);
    result[QStringLiteral("description")] = QString::fromStdString(tool->description);
    // Same malformed-registration tolerance as the projection (R18-C R2 F3):
    // a registration whose raw schema is malformed keeps the RAW value here
    // too, so tools/list and get_tool_schema stay in parity instead of the
    // detail endpoint answering a generic tool-error for a listed tool.
    try
    {
        result[QStringLiteral("schema")] =
            sicnu::processing::jsonValueToVariant(tool->normalizedInputSchema());
    }
    catch (const std::invalid_argument &)
    {
        result[QStringLiteral("schema")] = sicnu::processing::jsonValueToVariant(tool->inputSchema);
    }
    return result;
}

QVariantMap McpServer::handleGetToolHelp(const QString &toolId)
{
    // Unified Help 6.0 (bounded projection): compose the shared knowledge
    // base once (idempotent; embedded data/help content + operator facts)
    // and return a char-capped summary so Pi never ingests full pages.
    if (sicnu::help::globalHelpRegistry().count() == 0) {
        sicnu::help::adapters::OperatorHelpSource operatorSource;
        sicnu::help::composeHelpSystem(sicnu::help::globalHelpRegistry(),
                                       nullptr, &operatorSource);
    }

    const QString helpId = QStringLiteral("operator.%1").arg(QString(toolId).replace(':', '.'));
    const auto *d = sicnu::help::globalHelpRegistry().find(helpId);
    if (!d)
        throw std::runtime_error(QStringLiteral("No help topic for tool: %1").arg(toolId).toStdString());

    QVariantMap result;
    result.insert(QStringLiteral("help_id"), d->id);
    result.insert(QStringLiteral("title"), d->title);
    // ≤220 chars — one-line summary including key parameters.
    result.insert(QStringLiteral("summary"),
                  sicnu::help::HelpCompact::summary(*d, 220));
    if (d->algorithm.has_value()) {
        const auto &page = *d->algorithm;
        // key parameters listed compactly (name only, char-capped list)
        QStringList keyParameters;
        keyParameters.reserve(page.keyParameters.size());
        for (const QString &name : page.keyParameters)
            keyParameters.append(name.left(64));
        if (!page.keyParameters.isEmpty())
            result.insert(QStringLiteral("key_parameters"), keyParameters);
        if (!page.assumptions.isEmpty())
            result.insert(QStringLiteral("assumptions"), page.assumptions);
        if (!page.limitations.isEmpty())
            result.insert(QStringLiteral("limitations"), page.limitations);
    }
    if (!d->diagnosticIds.isEmpty())
        result.insert(QStringLiteral("diagnostics"), d->diagnosticIds);
    if (!d->relatedIds.isEmpty())
        result.insert(QStringLiteral("related"), d->relatedIds);
    result.insert(QStringLiteral("hint"),
                  QStringLiteral("deeper help: CLI --help-topic %1").arg(d->id));
    return result;
}

// ---------------------------------------------------------------------------
// Spatial workflow & spatial tool layer (ADR 0122)
// ---------------------------------------------------------------------------

QVariantMap McpServer::handleRunWorkflow(const QVariantMap &arguments)
{
    const QVariant pipelineArg = arguments.value(QStringLiteral("pipeline"));
    QString pipelineJson;
    if (pipelineArg.typeId() == QMetaType::QString) {
        pipelineJson = pipelineArg.toString();
    } else if (pipelineArg.canConvert<QVariantMap>()) {
        const QJsonDocument doc(QJsonObject::fromVariantMap(pipelineArg.toMap()));
        pipelineJson = QString::fromUtf8(doc.toJson(QJsonDocument::Compact));
    }
    if (pipelineJson.trimmed().isEmpty())
        // Stable structured code (Track 10 R5): an empty workflow document is
        // the INVALID_PIPELINE class, not an untyped transport error.
        throw McpToolError(QStringLiteral("run_workflow: pipeline parameter is missing or empty — "
                                          "expected {id, steps: [{id, operator, params, inputs}]}"),
                           QStringLiteral("INVALID_PIPELINE"), QStringLiteral("validation"));

    // run_workflow submits straight into TaskCenter, so it must satisfy the
    // same SICNU_MCP_WORKSPACE containment as execute_algorithm - otherwise
    // step params can read/write any caller-chosen path (#640). The pipeline
    // may arrive as JSON text, so validate the parsed structure rather than
    // the raw argument strings.
    {
        QVariant pipelineValue = pipelineArg;
        if (pipelineArg.typeId() == QMetaType::QString) {
            // Parse with THE SAME reader and bounds startTrackedPipelineJson
            // uses (stackLimit 64, #1154) so this structural gate can only
            // reject what the submit path would reject anyway — never a
            // stricter dialect (jsoncpp accepts JSON comments).
            Json::Value root;
            const std::string pipelineBytes = pipelineJson.toStdString();
            // #1154: a depth bomb makes the bounded reader THROW
            // (Json::Exception), never return false — the shared helper maps
            // it to "not parsed" so the gate stays a typed INVALID_PIPELINE,
            // exactly like startTrackedPipelineJson.
            if (!sicnu::workflow::WorkflowRunCoordinator::parseBoundedWorkflowJson(pipelineBytes, &root)
                || !root.isObject())
                // The pipeline text is not a JSON object (malformed JSON, a
                // bare array, a depth bomb): typed INVALID_PIPELINE, BEFORE
                // containment. Scanning the raw text as a path would
                // misclassify a '/'-prefixed malformed document as
                // PATH_OUTSIDE_WORKSPACE (Track 10 R5); the text is also not
                // a structural pipeline, so startTrackedPipelineJson could
                // only reject it anyway.
                throw McpToolError(
                    QStringLiteral("run_workflow: pipeline rejected; the pipeline text is not a JSON "
                                   "object — expected {id, steps: [{id, operator, params, inputs}]}"),
                    QStringLiteral("INVALID_PIPELINE"), QStringLiteral("validation"));
            pipelineValue = sicnu::processing::jsonObjectToVariantMap(root);
        }
        QVariantMap containmentArgs;
        containmentArgs.insert(QStringLiteral("pipeline"), pipelineValue);
        // Opt-in recording arguments are opened READWRITE|CREATE by
        // WorkflowExperimentMonitor::enable() -> ExperimentStore/DatasetStore,
        // so they are part of the containment contract too — and they must be
        // validated BEFORE the first enable(), which binds the monitor (#1033).
        // Validate the exact trimmed string form the recording path uses.
        for (const QString &key : {QStringLiteral("experiment_db"), QStringLiteral("dataset_db")})
        {
            const QString pathText = arguments.value(key).toString().trimmed();
            if (!pathText.isEmpty())
                containmentArgs.insert(key, pathText);
        }
        QString denyReason;
        if (!validateWorkspacePaths(containmentArgs, &denyReason))
        {
            SICNU_LOG_ERROR(SicnuLogTags::MCP, denyReason);
            throw McpToolError(QStringLiteral("run_workflow: ") + denyReason,
                               QStringLiteral("PATH_OUTSIDE_WORKSPACE"),
                               QStringLiteral("validation"));
        }
    }

    const bool autoLoad = arguments.value(QStringLiteral("auto_load")).toBool();

    // Opt-in experiment auto-recording (goal 8.0 §A): when experiment_db +
    // experiment_id arrive, THIS submission is recorded truthfully into the
    // ExperimentStore through the authoritative coordinator lifecycle.
    // Absent arguments leave behavior identical to a build without recording.
    // Recording binds to the SUBMISSION (recordSubmission right after the
    // tracked submit), never to the process: other runs are not recorded.
    const QString experimentDb =
        arguments.value(QStringLiteral("experiment_db")).toString().trimmed();
    sicnu::experiment::RunPins pins;
    bool recordingRequested = false;
    QString recordedExperimentRunId;
    if (!experimentDb.isEmpty()) {
        const QString experimentId =
            arguments.value(QStringLiteral("experiment_id")).toString().trimmed();
        if (experimentId.isEmpty())
            throw McpToolError(QStringLiteral("run_workflow: experiment_db requires experiment_id"),
                               QStringLiteral("INVALID_ARGUMENTS"), QStringLiteral("validation"));
        pins.datasetVersionId =
            arguments.value(QStringLiteral("dataset_version")).toString().trimmed();
        pins.splitManifestId =
            arguments.value(QStringLiteral("split_manifest")).toString().trimmed();
        pins.modelId = arguments.value(QStringLiteral("model_id")).toString().trimmed();
        pins.modelDigest = arguments.value(QStringLiteral("model_digest")).toString().trimmed();
        const QVariant seedValue = arguments.value(QStringLiteral("seed"));
        if (!seedValue.isNull() && seedValue.isValid()) {
            bool seedOk = false;
            const qlonglong seed = seedValue.toLongLong(&seedOk);
            // An explicit pin that is silently dropped would produce an
            // untruthful record: refuse instead.
            if (!seedOk || seed < 0)
                throw McpToolError(QStringLiteral("run_workflow: seed must be a non-negative integer"),
                                   QStringLiteral("INVALID_ARGUMENTS"), QStringLiteral("validation"));
            pins.seed = static_cast<quint64>(seed);
            pins.hasSeed = true;
        }
        recordingRequested = true;
        // Recording handshake, stage 1 — PREPARE (#1469 review P1): decide
        // every recording refusal that writes nothing (required ids, the
        // one-db-per-monitor rebind contract, an unwritable/locked
        // experiment db) BEFORE the pipeline is dispatched. enable() — the
        // COMMIT that opens the store and writes the experiment row — runs
        // only after the submission gate below, so a rejected pipeline
        // leaves nothing recorded (#1448), and the prepare probe closes the
        // common post-dispatch refusal window in which a workflow would
        // already be running unrecorded.
        if (!m_experimentMonitor)
            m_experimentMonitor = std::make_unique<sicnu::experiment::WorkflowExperimentMonitor>(
                sicnu::workflow::WorkflowRunCoordinator::instance());
        QString recordError;
        if (!m_experimentMonitor->prepare(
                experimentDb,
                arguments.value(QStringLiteral("experiment_id")).toString().trimmed(),
                arguments.value(QStringLiteral("dataset_db")).toString().trimmed(), &recordError)) {
            SICNU_LOG_ERROR(SicnuLogTags::MCP,
                            QStringLiteral("run_workflow recording refused: %1").arg(recordError));
            throw McpToolError(QStringLiteral("run_workflow: experiment recording refused: ")
                                   + recordError,
                               QStringLiteral("EXPERIMENT_RECORDING_REFUSED"),
                               QStringLiteral("validation"));
        }
    }

    // Tracked submission (#697): MCP workflows persist checkpoints per step
    // transition and become resumable after a crash instead of vanishing.
    const long pipelineId = sicnu::workflow::WorkflowRunCoordinator::instance().startTrackedPipelineJson(
        pipelineJson.toStdString(), autoLoad);

    // Single rejection gate: one handler for BOTH the recording and
    // non-recording paths (was duplicated with two different exception
    // types). McpToolError — not bare std::runtime_error — keeps the
    // structured INVALID_PIPELINE code in the tool-error payload.
    if (pipelineId < 0)
        throw McpToolError(
            QStringLiteral("run_workflow: pipeline rejected; nothing submitted or recorded — "
                           "invalid pipeline definition, expected {id, steps: [{id, operator, params, inputs}]}"),
            QStringLiteral("INVALID_PIPELINE"), QStringLiteral("validation"));

    if (recordingRequested) {
        // Recording handshake, stage 2 — COMMIT (#1469 review P1, #1448):
        // enable() opens the experiment store, writes the experiment row
        // and binds the monitor. It runs only AFTER the submission gate
        // above, so a rejected pipeline leaves no orphan experiment record
        // and no monitor bound to a refused run. Every failure on this
        // stage COMPENSATES by canceling the dispatched pipeline before
        // the typed refusal leaves: without it, an unrecorded workflow
        // keeps running behind a EXPERIMENT_RECORDING_REFUSED response and
        // a caller retry duplicates its side effects.
        auto refuseRecordingAndRollback = [pipelineId](const QString &stage,
                                                       const QString &failureMessage) {
            // Compensation: the pipeline is dispatched but recording is
            // refused — tear it down before the typed refusal leaves, so no
            // unrecorded execution keeps running and a caller retry cannot
            // duplicate side effects. cancelRun returns false when the run
            // already left the coordinator's registry (finished or
            // untracked): fall back to the TaskCenter cancel so the
            // pipeline is still addressed, and report the outcome
            // truthfully either way.
            const bool canceledByCoordinator =
                sicnu::workflow::WorkflowRunCoordinator::instance().cancelRun(pipelineId);
            const bool rolledBack = canceledByCoordinator
                || sicnu::TaskCenter::instance().cancelPipeline(pipelineId);
            SICNU_LOG_ERROR(
                SicnuLogTags::MCP,
                QStringLiteral("run_workflow recording failed at %1: %2 — dispatched pipeline %3")
                    .arg(stage, failureMessage,
                         rolledBack ? QStringLiteral("rolled back (cancel requested)")
                                    : QStringLiteral("cancel not confirmed (already terminal?)")));
            throw McpToolError(
                QStringLiteral("run_workflow: experiment recording %1: %2; the dispatched "
                               "pipeline %3")
                    .arg(stage == QStringLiteral("refused") ? QStringLiteral("refused")
                                                             : QStringLiteral("failed"),
                         failureMessage,
                         rolledBack ? QStringLiteral("was rolled back (cancel requested)")
                                    : QStringLiteral("could not be confirmed canceled "
                                                     "(already terminal)")),
                QStringLiteral("EXPERIMENT_RECORDING_REFUSED"), QStringLiteral("validation"));
        };
        QString commitError;
        if (!m_experimentMonitor->enable(
                experimentDb,
                arguments.value(QStringLiteral("experiment_id")).toString().trimmed(),
                arguments.value(QStringLiteral("experiment_name")).toString(),
                arguments.value(QStringLiteral("experiment_objective")).toString(),
                arguments.value(QStringLiteral("dataset_db")).toString().trimmed(),
                &commitError)) {
            refuseRecordingAndRollback(QStringLiteral("refused"), commitError);
        }
        // Record the submission SYNCHRONOUSLY with its own pins: the run id
        // is known the moment the tracked submit returns, so identity pins
        // are part of the record from the first transition — immune to
        // queued-signal reordering or later submissions of the same
        // workflow. The Running transition was broadcast before enable()
        // connected the monitor (the connection is made after dispatch on
        // purpose), so this synchronous event is the authoritative Running
        // record; later transitions flow through the signal path (this run
        // only).
        const auto run = sicnu::workflow::WorkflowRunCoordinator::instance()
                             .runForPipeline(pipelineId);
        if (!run)
            refuseRecordingAndRollback(QStringLiteral("failed"),
                                       QStringLiteral("submitted pipeline is untracked"));
        const auto recorded = m_experimentMonitor->recordSubmission(*run, pins);
        if (!recorded) {
            // Result::failure(QVector<Diagnostic>) accepts an EMPTY vector,
            // so .first() here is conditional UB on the failure path — fall
            // back to a stable message when no diagnostic was produced.
            const QString failureMessage =
                recorded.diagnostics().isEmpty()
                    ? QStringLiteral("recording failed without a diagnostic")
                    : recorded.diagnostics().first().message;
            refuseRecordingAndRollback(QStringLiteral("failed"), failureMessage);
        }
        // #1448/#1469 catch-up: the coordinator folds task transitions on
        // worker threads, so a fast pipeline can already be terminal by the
        // time the monitor's queued connection was made inside enable() —
        // that emission predates the connect and is lost, and the
        // synchronous recordSubmission above writes the RUNNING snapshot.
        // Record the current aggregate directly (content-identical to the
        // lost delivery; any queued duplicate is idempotent). A non-terminal
        // run needs nothing: later transitions flow through the connection.
        if (sicnu::workflow::isTerminalRunState(run->state())) {
            const auto caughtUp = m_experimentMonitor->recordAggregateState(*run);
            if (!caughtUp) {
                const QString catchUpFailure =
                    caughtUp.diagnostics().isEmpty()
                        ? QStringLiteral("recording failed without a diagnostic")
                        : caughtUp.diagnostics().first().message;
                refuseRecordingAndRollback(
                    QStringLiteral("failed"),
                    QStringLiteral("terminal-state catch-up: ") + catchUpFailure);
            }
        }
        recordedExperimentRunId = recorded.value();
    }

    QVariantMap result;
    result[QStringLiteral("pipeline_id")] = static_cast<qlonglong>(pipelineId);
    if (!recordedExperimentRunId.isEmpty())
        result[QStringLiteral("experiment_run_id")] = recordedExperimentRunId;

    const sicnu::PipelineExecutionInfo info = sicnu::TaskCenter::instance().getPipelineInfo(pipelineId);
    QVariantList steps;
    for (const auto &stepId : info.orderedStepIds) {
        const auto taskIdIt = info.stepToTaskId.find(stepId);
        if (taskIdIt == info.stepToTaskId.end())
            continue;
        const sicnu::AlgorithmTaskInfo task =
            sicnu::TaskCenter::instance().getTaskInfo(taskIdIt.value());
        QVariantMap step;
        step[QStringLiteral("step_id")] = QString::fromStdString(stepId);
        step[QStringLiteral("execution_id")] = sicnu::processing::ExecutionId::fromTaskId(taskIdIt.value()).toWire();
        step[QStringLiteral("algorithm_id")] = task.algorithmId;
        step[QStringLiteral("status")] = mcpStatusForTask(task).value(QStringLiteral("status"));
        steps.append(step);
    }
    result[QStringLiteral("steps")] = steps;
    result[QStringLiteral("stepCount")] = steps.size();
    result[QStringLiteral("status")] =
        info.isFailed ? QStringLiteral("failed") : QStringLiteral("running");
    return result;
}

QVariantMap McpServer::handleGetWorkflowStatus(long pipelineId)
{
    const sicnu::PipelineExecutionInfo info =
        sicnu::TaskCenter::instance().getPipelineInfo(pipelineId);
    if (info.pipelineId < 0)
        throw std::runtime_error(QStringLiteral("Unknown pipeline id: %1").arg(pipelineId).toStdString());

    QVariantMap result;
    result[QStringLiteral("pipeline_id")] = static_cast<qlonglong>(pipelineId);
    result[QStringLiteral("definition_id")] = info.definitionId;
    result[QStringLiteral("isCompleted")] = info.isCompleted;
    result[QStringLiteral("isFailed")] = info.isFailed;
    if (!info.errorMessage.isEmpty())
        result[QStringLiteral("errorMessage")] = info.errorMessage;

    // Workflow Engine 2.0 lifecycle (ADR 0123, #662): additive keys — the
    // run aggregate mirrors this pipeline when it exists.
    if (const auto run = sicnu::workflow::WorkflowRunCoordinator::instance().runForPipeline(pipelineId)) {
        result[QStringLiteral("run_id")] = QString::fromStdString(run->runId());
        result[QStringLiteral("run_state")] =
            QString::fromStdString(sicnu::workflow::workflowRunStateToString(run->state()));
        result[QStringLiteral("run_progress")] = run->progress();
        // R25-C: same resumability advisory as the run_id path, so a
        // canceled/failed live run tells the agent its recovery move.
        const QString state = result[QStringLiteral("run_state")].toString();
        const bool resumable = ( state == QStringLiteral( "Interrupted" ) || state == QStringLiteral( "Failed" )
                                 || state == QStringLiteral( "Canceled" ) )
                               && !run->definition().steps.empty();
        result[QStringLiteral("resumable")] = resumable;
        if ( resumable )
            result[QStringLiteral("resume_hint")] =
                QStringLiteral( "call resume_workflow with run_id '%1'; completed steps whose outputs still verify are skipped" )
                    .arg( result[QStringLiteral("run_id")].toString() );
    }

    QVariantList steps;
    for (const auto &stepId : info.orderedStepIds) {
        QVariantMap step;
        step[QStringLiteral("step_id")] = QString::fromStdString(stepId);
        const auto taskIdIt = info.stepToTaskId.find(stepId);
        if (taskIdIt != info.stepToTaskId.end()) {
            const sicnu::AlgorithmTaskInfo task =
                sicnu::TaskCenter::instance().getTaskInfo(taskIdIt.value());
            step[QStringLiteral("execution_id")] = sicnu::processing::ExecutionId::fromTaskId(taskIdIt.value()).toWire();
            step[QStringLiteral("algorithm_id")] = task.algorithmId;
            const QVariantMap status = mcpStatusForTask(task);
            step[QStringLiteral("status")] = status.value(QStringLiteral("status"));
            step[QStringLiteral("progress")] = status.value(QStringLiteral("progress"));
        } else {
            step[QStringLiteral("status")] = QStringLiteral("skipped");
        }
        steps.append(step);
    }
    result[QStringLiteral("steps")] = steps;
    return result;
}

/// R25-C: a checkpoint-recorded output path shown in a diagnostic must not
/// disclose more than the workspace sandbox allows. Paths inside the root
/// pass through verbatim (the agent needs them to resolve artifacts);
/// anything outside collapses to its file name, and a non-path string
/// (placeholder tokens) is returned unchanged.
static bool pathHasDotDotSegment( const QString &path )
{
    const QString normalized = QDir::fromNativeSeparators( path );
    const QStringList parts = normalized.split( QLatin1Char( '/' ), Qt::SkipEmptyParts );
    for ( const QString &part : parts )
    {
        if ( part == QLatin1String( ".." ) )
            return true;
    }
    return false;
}

static std::string diagnosticLeafName( const QFileInfo &info )
{
    const QString leaf = info.fileName();
    if ( leaf.isEmpty() || leaf == QLatin1String( "." ) || leaf == QLatin1String( ".." ) )
        return {};
    return leaf.toStdString();
}

static std::string diagnosticArtifactPath( const std::string &rawPath, const QString &wsRoot )
{
    const QString path = QString::fromStdString( rawPath );
    if ( path.isEmpty() )
        return rawPath;
    const bool dotDot = pathHasDotDotSegment( path );
    QFileInfo info( path );
    const bool absolute = info.isAbsolute() || path.startsWith( QLatin1Char( '/' ) );
    // Placeholder / token. Relative text without ".." is not a filesystem path.
    if ( !absolute && !dotDot )
        return rawPath;
    // containment::canonicalPathWithin is the sandbox's own rule (it handles
    // a "/" root, where a naive `root + "/"` becomes "//" and nothing
    // matches — R2 P2-2). A missing file has an empty canonicalFilePath;
    // prefix-testing the raw string would treat "/ws/../.ssh/id_rsa" as inside.
    const QString canonical = info.canonicalFilePath();
    if ( !canonical.isEmpty() &&
         sicnu::agent::tool_catalog::containment::canonicalPathWithin( canonical, wsRoot ) )
        return dotDot ? canonical.toStdString() : rawPath;
    if ( canonical.isEmpty() && absolute )
    {
        const QString cleaned = QDir::cleanPath( QDir::fromNativeSeparators( path ) );
        if ( !pathHasDotDotSegment( cleaned ) &&
             sicnu::agent::tool_catalog::containment::canonicalPathWithin( cleaned, wsRoot ) )
            return cleaned.toStdString();
    }
    // Outside, missing with "..", or a relative ".." path: leaf name only.
    return diagnosticLeafName( info );
}

QVariantMap McpServer::handleGetWorkflowStatusByRun(const QString &runId)
{
    // Same filesystem-reach guard as resume_workflow: the run id reaches
    // checkpointPathFor's path interpolation, so "foo/../../bar" must not
    // probe outside the checkpoint directory.
    // \z (PCRE2 absolute end): $ AND \Z both also match BEFORE a trailing
    // newline, which would admit "run\n" as an id (R2 P3, proven with
    // pcre2test). \z anchors the true end-of-subject only.
    static const QRegularExpression kRunIdPattern( QStringLiteral( "^[A-Za-z0-9_.-]+\\z" ) );
    if ( !kRunIdPattern.match( runId ).hasMatch() || runId.contains( QStringLiteral( ".." ) ) )
    {
        throw McpToolError(
          QStringLiteral( "get_workflow_status: run_id contains invalid characters (allowed: letters, digits, '_', '-', '.')" ),
          QStringLiteral( "INVALID_PARAMETER" ),
          QStringLiteral( "validation" ) );
    }

    auto &coordinator = sicnu::workflow::WorkflowRunCoordinator::instance();
    // Read-only observation: in-memory run first (freshest), else the
    // checkpoint (atomic saves ⇒ consistent, possibly one save stale). No
    // run lock, no state mutation — resumeRun keeps the ownership authority.
    const std::string id = runId.toStdString();
    const long pipelineId = coordinator.pipelineIdForRun( id );
    const auto run = coordinator.runForRunIdReadOnly( id );
    if ( !run )
    {
        throw McpToolError(
          QStringLiteral( "get_workflow_status: no in-memory run and no checkpoint for run id '%1'" ).arg( runId ),
          QStringLiteral( "UNKNOWN_RUN" ),
          QStringLiteral( "validation" ) );
    }

    QVariantMap result;
    result[QStringLiteral("run_id")] = runId;
    const QString state = QString::fromStdString( sicnu::workflow::workflowRunStateToString( run->state() ) );
    result[QStringLiteral("run_state")] = state;
    result[QStringLiteral("run_progress")] = run->progress();
    if ( pipelineId >= 0 )
    {
        result[QStringLiteral("pipeline_id")] = static_cast<qlonglong>( pipelineId );
        result[QStringLiteral("source")] = QStringLiteral( "live" );
    }
    else
    {
        result[QStringLiteral("source")] = QStringLiteral( "checkpoint" );
    }
    // Honest presence probe (not implied by resolution): a live run whose
    // checkpoint has not been persisted yet does not survive a crash.
    result[QStringLiteral("checkpoint_present")] = coordinator.hasCheckpointFor( id );

    // Resumability ADVISORY mirroring resumeRun's state wall: only
    // Interrupted/Failed/Canceled runs resume, and a degenerate zero-step
    // lineage never does (its checkpoint carries no executable steps).
    // Active states stay non-resumable here on purpose: whether a dead
    // owner's active checkpoint may be reconciled is resumeRun's
    // live-owner decision, not an observation's.
    bool resumable = state == QStringLiteral( "Interrupted" ) || state == QStringLiteral( "Failed" )
                     || state == QStringLiteral( "Canceled" );
    QString hint;
    if ( run->definition().steps.empty() )
    {
        resumable = false;
        hint = QStringLiteral( "zero-step lineage: a rejected degenerate run cannot be resumed" );
    }
    else if ( resumable )
    {
        hint = QStringLiteral( "call resume_workflow with this run_id; completed steps whose outputs still verify are skipped" );
    }
    else if ( state == QStringLiteral( "Completed" ) )
    {
        hint = QStringLiteral( "run is terminal (Completed): nothing to resume" );
    }
    else
    {
        hint = QStringLiteral( "run state is %1 (active); if the owning process died, resume_workflow's ownership check reconciles it to Interrupted" ).arg( state );
    }
    result[QStringLiteral("resumable")] = resumable;
    result[QStringLiteral("resume_hint")] = hint;

    QVariantList steps;
    const QString wsRoot = sicnu::agent::tool_catalog::containment::effectiveMcpWorkspaceRoot();
    for ( const auto &plan : run->stepPlans() )
    {
        QVariantMap step;
        step[QStringLiteral("step_id")] = QString::fromStdString( plan.stepId );
        step[QStringLiteral("operator")] = QString::fromStdString( plan.operatorId );
        step[QStringLiteral("status")] = QString::fromStdString( plan.status );
        if ( !plan.outputLayerPath.empty() )
            step[QStringLiteral("output_path")] =
                QString::fromStdString( diagnosticArtifactPath( plan.outputLayerPath, wsRoot ) );
        steps.append( step );
    }
    result[QStringLiteral("steps")] = steps;
    return result;
}

QVariantMap McpServer::handleAgentSession(const QVariantMap &arguments)
{
    // One MCP tool over the SAME session surface the CLI `session` command
    // and the workbench panel drive (single wire contract). The tool itself
    // holds no session state: everything below the envelope is OpsDriver →
    // OperationsCoordinator → agent_loop (the only state machine).
    if (!m_agentOpsDriver)
    {
        throw McpToolError(QStringLiteral("scientific:agent_session: no OpsDriver injected "
                                          "in this host (fail closed; no fake sessions)"),
                           QStringLiteral("AGENT_OPS_UNAVAILABLE"),
                           QStringLiteral("availability"));
    }
    const std::string action = arguments.value(QStringLiteral("action")).toString().toStdString();
    if (action.empty())
    {
        throw McpToolError(QStringLiteral("scientific:agent_session: 'action' is required"),
                           QStringLiteral("INVALID_PARAMETER"),
                           QStringLiteral("validation"));
    }
    // #1733 (AS-007): this tool is the MODEL-facing channel. Approval
    // minting is human-only — refuse here (fail fast, typed) instead of
    // relying on the session surface refusal further down, so the boundary
    // rule is enforced at the trust transition itself. The operator mints
    // through the trusted local UI (Control Center dock).
    if (action == "approve_repair")
    {
        throw McpToolError(
            QStringLiteral("scientific:agent_session: approve_repair is a human-only "
                           "action; repair approvals are minted by the operator in the "
                           "local Control Center UI, never over the model tool channel"),
            QStringLiteral("APPROVAL_HUMAN_CHANNEL_ONLY"),
            QStringLiteral("authorization"));
    }
    QVariantMap sanitized = arguments;
    // Workspace path discipline (same as artifact_read): refs values and
    // journal_directory are PATH arguments — resolve relative values against
    // the workspace root and containment-check the resolved path, so the
    // session sees absolute workspace paths and the sandbox cannot be
    // escaped through a relative "../" ref.
    const QString workspace =
        sicnu::agent::tool_catalog::containment::effectiveMcpWorkspaceRoot();
    if (sanitized.contains(QStringLiteral("refs"))) {
        const QVariant rawRefs = sanitized.value(QStringLiteral("refs"));
        if (rawRefs.metaType().id() != QMetaType::QVariantMap)
            throw McpToolError(QStringLiteral("scientific:agent_session 'refs' must be an object"),
                               QStringLiteral("INVALID_PARAMETER"), QStringLiteral("validation"));
        const QVariantMap refs = rawRefs.toMap();
        QVariantMap resolvedRefs;
        for (auto it = refs.constBegin(); it != refs.constEnd(); ++it) {
            const QString &slot = it.key();
            // R29-T03 (WP05) — EXPLICIT reference typing. A ref value may be
            // an object removing the id/path ambiguity the legacy string
            // heuristic cannot: {"path": ...} is ALWAYS a filesystem path
            // (anchored, contained, scheme-classified like artifact_read —
            // file://, /vsi*/ driver strings and allowed remote forms ride
            // the same policy), {"asset_id": ...} is ALWAYS a registry id
            // (never anchored — a dotted or UUID-shaped id stays an id; the
            // model's free text can no longer change what a slot MEANS).
            // Both keys, neither key, or non-string values are typed
            // refusals. The resolved value is ONE string per slot, so
            // planning → preflight → execution → resume all bind the same
            // determined object identity downstream.
            if (static_cast<QMetaType::Type>(it.value().metaType().id()) ==
                QMetaType::QVariantMap) {
                const QVariantMap typed = it.value().toMap();
                const bool hasPath = typed.contains(QStringLiteral("path"));
                const bool hasAssetId = typed.contains(QStringLiteral("asset_id"));
                if (hasPath == hasAssetId) {
                    throw McpToolError(
                        QStringLiteral(
                            "scientific:agent_session refs.%1: an explicit reference object "
                            "must carry exactly one of 'path' or 'asset_id'")
                            .arg(slot),
                        QStringLiteral("INVALID_PARAMETER"),
                        QStringLiteral("validation"));
                }
                if (hasPath) {
                    const QVariant pathValue = typed.value(QStringLiteral("path"));
                    if (pathValue.metaType().id() != QMetaType::QString) {
                        throw McpToolError(
                            QStringLiteral("scientific:agent_session refs.%1.path must be a "
                                           "string")
                                .arg(slot),
                            QStringLiteral("INVALID_PARAMETER"),
                            QStringLiteral("validation"));
                    }
                    const QString rawPath = pathValue.toString().trimmed();
                    if (rawPath.isEmpty()) {
                        throw McpToolError(
                            QStringLiteral("scientific:agent_session refs.%1.path is empty")
                                .arg(slot),
                            QStringLiteral("INVALID_PARAMETER"),
                            QStringLiteral("validation"));
                    }
                    // R2-N1: classify FIRST, resolve only what is actually a
                    // local path. Pre-resolving scheme strings (file://,
                    // /vsicurl/, http(s):// with remote allowed) joined them
                    // onto the workspace into unopenable mangled "paths";
                    // pathOutsideWorkspace already resolves LocalPath
                    // values internally, so the raw value rides the full
                    // scheme policy (same policy as artifact_read).
                    using sicnu::agent::tool_catalog::containment::ReferenceKind;
                    using sicnu::agent::tool_catalog::containment::ReferenceVerdict;
                    using sicnu::agent::tool_catalog::containment::classifyReference;
                    const ReferenceVerdict verdict = classifyReference( rawPath );
                    QString detail;
                    if (sicnu::agent::tool_catalog::containment::pathOutsideWorkspace(
                            rawPath, workspace, &detail))
                        throw McpToolError(
                            QStringLiteral("scientific:agent_session refs.%1 rejected: %2")
                                .arg(slot, detail),
                            QStringLiteral("PATH_OUTSIDE_WORKSPACE"),
                            QStringLiteral("validation"));
                    QString refValue = rawPath;
                    if (verdict.kind == ReferenceKind::LocalPath)
                        refValue = sicnu::agent::tool_catalog::containment::
                            resolveAgainstWorkspace( rawPath, workspace );
                    else if (verdict.kind == ReferenceKind::FileUrl && !verdict.localPath.isEmpty() )
                        refValue = verdict.localPath;
                    resolvedRefs.insert( slot, refValue );
                } else {
                    const QVariant idValue = typed.value(QStringLiteral("asset_id"));
                    if (idValue.metaType().id() != QMetaType::QString ||
                        idValue.toString().trimmed().isEmpty()) {
                        throw McpToolError(
                            QStringLiteral("scientific:agent_session refs.%1.asset_id must "
                                           "be a non-empty string")
                                .arg(slot),
                            QStringLiteral("INVALID_PARAMETER"),
                            QStringLiteral("validation"));
                    }
                    // Registry identity: no anchoring, no filesystem touch.
                    resolvedRefs.insert(slot, idValue.toString().trimmed());
                }
                continue;
            }
            const QString ref = it.value().toString().trimmed();
            if (ref.isEmpty()) {
                resolvedRefs.insert(it.key(), it.value());
                continue;
            }
            // LEGACY string form — behavior preserved verbatim (#1826 kept
            // this heuristic deliberately; callers that cannot send typed
            // objects keep the documented diagnostics/migration path). The
            // tool description advertises the explicit object form.
            // Only PATH-shaped values (a separator or a dotted extension)
            // anchor against the workspace and face containment; id/UUID
            // forms resolve through the registry and never touch the
            // filesystem — anchoring them (R2) turned valid ids into
            // nonexistent workspace paths.
            const bool pathShaped =
                ref.contains(QLatin1Char('/')) || ref.contains(QLatin1Char('\\')) ||
                (ref.lastIndexOf(QLatin1Char('.')) > 0 &&
                 !ref.contains(QLatin1Char(' ')));
            if (!pathShaped) {
                resolvedRefs.insert(it.key(), ref);
                continue;
            }
            const QString resolved =
                sicnu::agent::tool_catalog::containment::resolveAgainstWorkspace(ref, workspace);
            QString detail;
            if (absolutePathOutsideWorkspace(resolved, workspace, &detail))
                throw McpToolError(
                    QStringLiteral("scientific:agent_session refs.%1 rejected: %2")
                        .arg(it.key(), detail),
                    QStringLiteral("PATH_OUTSIDE_WORKSPACE"),
                    QStringLiteral("validation"));
            resolvedRefs.insert(it.key(), resolved);
        }
        sanitized.insert(QStringLiteral("refs"), resolvedRefs);
    }
    if (sanitized.contains(QStringLiteral("journal_directory"))) {
        const QString rawDir = sanitized.value(QStringLiteral("journal_directory")).toString().trimmed();
        if (!rawDir.isEmpty()) {
            const QString resolved =
                sicnu::agent::tool_catalog::containment::resolveAgainstWorkspace(rawDir, workspace);
            QString detail;
            if (absolutePathOutsideWorkspace(resolved, workspace, &detail))
                throw McpToolError(
                    QStringLiteral("scientific:agent_session journal_directory rejected: %1")
                        .arg(detail),
                    QStringLiteral("PATH_OUTSIDE_WORKSPACE"),
                    QStringLiteral("validation"));
            sanitized.insert(QStringLiteral("journal_directory"), resolved);
        }
    }
    // #2760: domain and role decide the ops autonomy gate, so they are
    // trust-transition fields — derive them HERE at the model boundary
    // exactly like harness:execute_plan does, never from model-controlled
    // wire values:
    //   - a teacher/admin claim is honored only with the host-injected
    //     credential and degrades to student otherwise;
    //   - a self-declared or credential-stripped student executes in the
    //     lab domain (the structural execution ban applies);
    //   - only a credential-valid teacher may carry an explicit wire
    //     domain; every other caller gets the derived default.
    {
        const Json::Value gateInput = sicnu::processing::variantToJsonValue(sanitized);
        std::string role;
        if (gateInput.isMember("role") && gateInput["role"].isString())
            role = sicnu::agent::harness::normalizeLabRole(gateInput["role"].asString());
        const bool credentialed = sicnu::agent::harness::teacherCredentialValid(gateInput);
        const bool strippedInstructor =
            role != "student" && !role.empty() && !credentialed;
        if (strippedInstructor)
            role = "student";
        std::string domain = "agent";
        if (role == "student")
            domain = "lab";
        else if (credentialed && gateInput.isMember("domain") &&
                 gateInput["domain"].isString() && !gateInput["domain"].asString().empty())
            domain = gateInput["domain"].asString();
        sanitized.insert(QStringLiteral("domain"), QString::fromStdString(domain));
        if (role.empty())
            sanitized.remove(QStringLiteral("role"));
        else
            sanitized.insert(QStringLiteral("role"), QString::fromStdString(role));
        // The credential itself never travels further down — the ops layer
        // consumes only the derived scope.
        sanitized.remove(QStringLiteral("teacher_token"));
    }
    const Json::Value args = sicnu::processing::variantToJsonValue(sanitized);
    // R29-T03 WP06: control availability during long runs. run/resume drive
    // minutes-scale science; executing them inline on the Qt main loop
    // blocked every later request (status/cancel queued behind the run).
    // Split by the coordinator's own thread contract:
    //   - pause/cancel/clear_pause/clear_cancel are the DOCUMENTED
    //     cross-thread atomics (operations_coordinator.h) → inline on the
    //     main loop, answerable while a session executes;
    //   - run/resume submit to the serialized session worker with a BOUNDED
    //     wait (fast typed refusals/dry runs still return their full
    //     envelope synchronously); a still-running session returns a typed
    //     RUNNING envelope instead of blocking;
    //   - status/timeline/export/reconcile are coordinator-thread state →
    //     served from the mutex-guarded session table while a submission
    //     is active, else executed on the (idle) worker.
    if (action == "pause" || action == "cancel" || action == "clear_pause" ||
        action == "clear_cancel" || action == "actions")
    {
        const Json::Value doc = m_agentOpsDriver->apply(action, args);
        QVariantMap result = sicnu::processing::jsonValueToVariant(doc).toMap();
        // Control visibility: if a submission is mid-flight, say which
        // session the pause/cancel gates (the flag is coordinator-scope).
        {
            std::lock_guard<std::mutex> lock(mAgentSessionTableMutex);
            for (auto it = mAgentSessionStates.constBegin();
                 it != mAgentSessionStates.constEnd(); ++it)
            {
                if (it.value().running)
                {
                    result[QStringLiteral("active_session_id")] = it.key();
                    result[QStringLiteral("note")] =
                        QStringLiteral("a session submitted by this host is still running; "
                                       "its next launch boundary observes this control flag");
                    break;
                }
            }
        }
        return result;
    }
    if (action == "run" || action == "resume")
        return handleAgentSessionLaunch(QString::fromStdString(action), sanitized, args);
    return handleAgentSessionQuery(QString::fromStdString(action), sanitized, args);
}

// Bounded wait for a submitted launch before answering with a RUNNING
// envelope: fast outcomes (typed refusals, seam gates, dry runs) are by far
// the common case and keep their synchronous envelope byte-for-byte.
static constexpr qint64 kAgentSessionSubmitWaitMs = 750;
// Query actions execute on the idle worker (journal reads, projections) —
// generous but bounded so a pathological query cannot wedge the loop.
static constexpr qint64 kAgentSessionQueryWaitMs = 5000;

void McpServer::ensureAgentSessionWorker()
{
    if (mAgentSessionWorker.joinable())
        return;
    mAgentSessionWorkerQuit = false;
    mAgentSessionWorker = std::thread([this] {
        for (;;)
        {
            std::shared_ptr<AgentSessionTask> task;
            {
                std::unique_lock<std::mutex> lock(mAgentSessionTaskMutex);
                mAgentSessionTaskCv.wait(lock, [this] {
                    return mAgentSessionWorkerQuit || mAgentSessionTask != nullptr;
                });
                if (mAgentSessionWorkerQuit)
                    return;
                task = std::move(mAgentSessionTask);
                mAgentSessionTask = nullptr;
            }
            // The ONLY thread that calls the driver for launch/query actions
            // (coordinator-thread affinity). Exceptions cannot escape the
            // driver: apply() translates them into typed documents.
            const Json::Value doc = m_agentOpsDriver->apply(task->action.toStdString(), task->args);
            QVariantMap envelope = sicnu::processing::jsonValueToVariant(doc).toMap();
            // R1-P1B: ONLY launch tasks (run/resume) mirror into the session
            // table — a query's document (timeline/export/reconcile) must
            // never masquerade as a session's status envelope.
            if (task->isLaunch)
            {
                std::lock_guard<std::mutex> tableLock(mAgentSessionTableMutex);
                auto &state = mAgentSessionStates[task->sessionId];
                state.sessionId = task->sessionId;
                state.action = task->action;
                state.running = false;
                state.finalEnvelope = envelope;
                mAgentSessionLastFinished = task->sessionId;
                // R1-P3: bounded table — evict the oldest FINISHED entry
                // beyond the cap (launch entries only; the running entry is
                // never evicted). R2-N3: the order list is DEDUPED per id
                // (the driver's remember() discipline) — run→cancel→resume
                // chains of one id append once, so 65 completions across
                // fewer distinct ids cannot evict a still-relevant current
                // state (and with it the last-finished pointer's entry).
                mAgentSessionOrder.removeAll( task->sessionId );
                mAgentSessionOrder.append( task->sessionId );
                while ( mAgentSessionOrder.size() > kMaxTrackedAgentSessions )
                {
                    const QString oldest = mAgentSessionOrder.takeFirst();
                    const auto it = mAgentSessionStates.constFind( oldest );
                    if ( it != mAgentSessionStates.constEnd() && !it.value().running )
                        mAgentSessionStates.erase( it );
                }
            }
            {
                // R1-P1C: the envelope assignment rides the same mutex as
                // `done` — a submitter whose bounded wait just expired must
                // never copy-construct the QVariantMap concurrently with
                // this write.
                std::lock_guard<std::mutex> lock(mAgentSessionTaskMutex);
                task->envelope = envelope;
                task->done = true;
            }
            mAgentSessionTaskCv.notify_all();
        }
    });
}

QVariantMap McpServer::submitAgentSessionTask(const QString &action, const Json::Value &args,
                                              const QString &sessionId, bool isLaunch,
                                              qint64 waitMs, SessionSubmitOutcome *outcome)
{
    ensureAgentSessionWorker();
    auto task = std::make_shared<AgentSessionTask>();
    task->action = action;
    task->args = args;
    task->sessionId = sessionId;
    task->isLaunch = isLaunch;
    {
        std::unique_lock<std::mutex> lock(mAgentSessionTaskMutex);
        // Serialized like the dock's executor: one driver call at a time.
        // An occupied slot can be a running launch OR a long query the
        // caller could not see — the honest answer is BUSY, never a queued
        // wait (R1-P2D).
        if (mAgentSessionTask != nullptr)
        {
            *outcome = SessionSubmitOutcome::Busy;
            return {};
        }
        mAgentSessionTask = task;
    }
    mAgentSessionTaskCv.notify_all();
    {
        std::unique_lock<std::mutex> lock(mAgentSessionTaskMutex);
        const bool finished = mAgentSessionTaskCv.wait_for(
            lock, std::chrono::milliseconds(waitMs), [&task] { return task->done; });
        *outcome = finished ? SessionSubmitOutcome::Done : SessionSubmitOutcome::Timeout;
        if (!finished)
        {
            // R1-P1C: do NOT touch task->envelope on the timeout path — the
            // worker may be writing it right now; the launch/query caller
            // builds its own RUNNING/BUSY envelope and later polls read the
            // mutex-guarded session table instead.
            return {};
        }
    }
    return task->envelope;
}

QVariantMap McpServer::handleAgentSessionLaunch(const QString &action, QVariantMap sanitized,
                                                const Json::Value & /*args*/)
{
    // Every MCP submission carries a traceable session id: a caller-provided
    // name wins (journals and the duplicate-submit gate key on it); an
    // absent one is generated (isSafeSessionId-legal) so the RUNNING
    // envelope, the session table and the journal all name the same run.
    QString sessionId = sanitized.value(QStringLiteral("session_id")).toString().trimmed();
    const bool generated = sessionId.isEmpty();
    if (generated)
        sessionId = QStringLiteral("mcp-%1-%2")
                        .arg(QDateTime::currentMSecsSinceEpoch())
                        .arg(++mAgentSessionSeq);
    sanitized.insert(QStringLiteral("session_id"), sessionId);
    const Json::Value finalArgs = sicnu::processing::variantToJsonValue(sanitized);

    // One launch at a time (the dock's serialized-executor semantics).
    QString alreadyRunning;
    {
        std::lock_guard<std::mutex> lock(mAgentSessionTableMutex);
        for (auto it = mAgentSessionStates.constBegin(); it != mAgentSessionStates.constEnd();
             ++it)
        {
            if (it.value().running)
            {
                alreadyRunning = it.key();
                break;
            }
        }
        if (alreadyRunning.isEmpty())
        {
            // Optimistically mark running (the submit below may finish fast and
            // overwrite with the final envelope): concurrent queries between
            // submit and settle see the honest in-flight state. Rolled back
            // below when the executor slot itself turns out busy (R1-P2D).
            AgentSessionState &state = mAgentSessionStates[sessionId];
            state.sessionId = sessionId;
            state.action = action;
            state.running = true;
            state.submittedMs = QDateTime::currentMSecsSinceEpoch();
            state.finalEnvelope.clear();
        }
    }
    if (!alreadyRunning.isEmpty())
        return sessionExecutorBusyEnvelope(action, alreadyRunning,
                                           QStringLiteral("another agent-session submitted by "
                                                          "this host is still running; poll its "
                                                          "status (action=status) or cancel it "
                                                          "(action=cancel) first"));

    SessionSubmitOutcome outcome = SessionSubmitOutcome::Timeout;
    const QVariantMap envelope =
        submitAgentSessionTask(action, finalArgs, sessionId, /*isLaunch=*/true,
                               kAgentSessionSubmitWaitMs, &outcome);
    if (outcome == SessionSubmitOutcome::Done)
        return envelope;
    if (outcome == SessionSubmitOutcome::Busy)
    {
        // The worker slot is occupied (a long query the table could not
        // show): roll the optimistic entry back and refuse honestly — a
        // fabricated "running" envelope for a never-submitted session
        // would wedge every later launch behind SESSION_EXECUTOR_BUSY
        // forever (R1-P2D).
        {
            std::lock_guard<std::mutex> lock(mAgentSessionTableMutex);
            const auto it = mAgentSessionStates.find(sessionId);
            if (it != mAgentSessionStates.end() && it.value().running &&
                it.value().finalEnvelope.isEmpty())
                mAgentSessionStates.erase(it);
        }
        return sessionExecutorBusyEnvelope(
            action, QString(),
            QStringLiteral("the session executor is busy with an in-flight query "
                           "(e.g. a large reconcile); retry the launch shortly"));
    }

    QVariantMap running;
    running[QStringLiteral("ok")] = true;
    running[QStringLiteral("action")] = action;
    running[QStringLiteral("status")] = QStringLiteral("running");
    running[QStringLiteral("submitted")] = true;
    running[QStringLiteral("session_id")] = sessionId;
    running[QStringLiteral("message")] = QStringLiteral(
        "session submitted and still running (long science does not block the MCP host); "
        "poll with action=status, control with action=cancel / action=pause");
    // Accepted cost: the run may complete in the window between the wait
    // expiry and this envelope — the next status poll self-corrects.
    if (generated)
        running[QStringLiteral("session_id_note")] =
            QStringLiteral("generated by the host; journals and the duplicate-submit gate "
                           "use this name");
    return running;
}

QVariantMap McpServer::handleAgentSessionQuery(const QString &action,
                                               const QVariantMap &sanitized,
                                               const Json::Value &args)
{
    // R1-P1A: status HONORS session_id. The session table is this host's
    // launch ledger — an id it knows is answered from the table (live or
    // final), an id it does NOT know is a typed refusal pointing at
    // reconcile (a session from a previous host process lives in its
    // journal, not in this process's memory).
    if (action == "status")
    {
        const QString requestedId = sanitized.value(QStringLiteral("session_id")).toString().trimmed();
        if (!requestedId.isEmpty())
        {
            std::lock_guard<std::mutex> lock(mAgentSessionTableMutex);
            const auto it = mAgentSessionStates.constFind(requestedId);
            if (it != mAgentSessionStates.constEnd())
            {
                if (it.value().running)
                {
                    // fall through to the live-envelope branch below (the
                    // lock is released first; the entry cannot vanish —
                    // only the worker mutates it and it is mid-run).
                }
                else if (!it.value().finalEnvelope.isEmpty())
                {
                    return it.value().finalEnvelope;
                }
            }
            else
            {
                QVariantMap unknown;
                unknown[QStringLiteral("ok")] = false;
                unknown[QStringLiteral("action")] = action;
                unknown[QStringLiteral("error")] = QStringLiteral("UNKNOWN_SESSION");
                unknown[QStringLiteral("session_id")] = requestedId;
                unknown[QStringLiteral("message")] = QStringLiteral(
                    "this host did not launch that session; inspect its journal with "
                    "action=reconcile (journal_directory + session_id) — a session from a "
                    "previous host process is answered there, not from memory");
                return unknown;
            }
        }
    }
    QString runningSessionId;
    {
        std::lock_guard<std::mutex> lock(mAgentSessionTableMutex);
        for (auto it = mAgentSessionStates.constBegin(); it != mAgentSessionStates.constEnd();
             ++it)
        {
            if (it.value().running)
            {
                runningSessionId = it.key();
                break;
            }
        }
    }
    if (!runningSessionId.isEmpty())
    {
        // The driver's status/timeline/export read coordinator state owned
        // by the busy worker — answer live from the table instead, and
        // refuse the projections honestly rather than queueing them behind
        // the run (the WP06 contract is CONTROL availability).
        if (action == "status")
        {
            QVariantMap live = runningSessionEnvelope();
            if (!live.isEmpty())
                return live;
        }
        QVariantMap busy;
        busy[QStringLiteral("ok")] = false;
        busy[QStringLiteral("action")] = action;
        busy[QStringLiteral("error")] = QStringLiteral("SESSION_RUNNING");
        busy[QStringLiteral("running_session_id")] = runningSessionId;
        busy[QStringLiteral("message")] = QStringLiteral(
            "a session submitted by this host is running; status is served live, other "
            "projections return after the run settles (cancel first if needed)");
        return busy;
    }
    // No active submission: the worker is idle — execute the query on the
    // coordinator thread with a bounded wait. An id-less status prefers
    // this host's own table copy of the LAST LAUNCH's final envelope
    // (identical content to the driver's lastResult, no worker roundtrip;
    // query documents never enter the table — R1-P1B).
    if (action == "status" && !sanitized.contains(QStringLiteral("session_id")))
    {
        const QVariantMap final = finalEnvelopeForStatus();
        if (!final.isEmpty())
            return final;
    }
    QString queryId = QStringLiteral("query-%1").arg(++mAgentSessionSeq);
    SessionSubmitOutcome outcome = SessionSubmitOutcome::Timeout;
    QVariantMap envelope = submitAgentSessionTask(action, args, queryId, /*isLaunch=*/false,
                                                  kAgentSessionQueryWaitMs, &outcome);
    if (outcome == SessionSubmitOutcome::Done)
        return envelope;
    if (outcome == SessionSubmitOutcome::Busy)
        return sessionExecutorBusyEnvelope(
            action, QString(),
            QStringLiteral("the session executor is busy; retry the query shortly"));
    QVariantMap busy;
    busy[QStringLiteral("ok")] = false;
    busy[QStringLiteral("action")] = action;
    busy[QStringLiteral("error")] = QStringLiteral("SESSION_EXECUTOR_BUSY");
    busy[QStringLiteral("message")] =
        QStringLiteral("the session query did not settle within the bounded wait");
    return busy;
}

QVariantMap McpServer::runningSessionEnvelope() const
{
    std::lock_guard<std::mutex> lock(mAgentSessionTableMutex);
    for (auto it = mAgentSessionStates.constBegin(); it != mAgentSessionStates.constEnd(); ++it)
    {
        if (!it.value().running)
            continue;
        QVariantMap live;
        live[QStringLiteral("ok")] = true;
        live[QStringLiteral("action")] = QStringLiteral("status");
        live[QStringLiteral("status")] = QStringLiteral("running");
        live[QStringLiteral("session_id")] = it.key();
        live[QStringLiteral("running_since_ms")] = it.value().submittedMs;
        live[QStringLiteral("elapsed_ms")] =
            QDateTime::currentMSecsSinceEpoch() - it.value().submittedMs;
        live[QStringLiteral("message")] = QStringLiteral(
            "session still running (submitted via this host's serialized session executor); "
            "control with action=cancel / action=pause; final envelope appears here when "
            "the run settles");
        // The last COMPLETED envelope rides along when one exists: agents
        // polling status keep seeing prior terminal facts, not a void.
        const QString last = mAgentSessionLastFinished;
        if (!last.isEmpty())
        {
            const auto finishedIt = mAgentSessionStates.constFind(last);
            if (finishedIt != mAgentSessionStates.constEnd() && !finishedIt.value().running &&
                !finishedIt.value().finalEnvelope.isEmpty())
            {
                QVariantMap lastFinal = finishedIt.value().finalEnvelope;
                lastFinal[QStringLiteral("is_last_completed")] = true;
                live[QStringLiteral("last_completed")] = lastFinal;
            }
        }
        return live;
    }
    return {};
}

QVariantMap McpServer::finalEnvelopeForStatus() const
{
    std::lock_guard<std::mutex> lock(mAgentSessionTableMutex);
    const QString last = mAgentSessionLastFinished;
    if (last.isEmpty())
        return {};
    const auto it = mAgentSessionStates.constFind(last);
    if (it == mAgentSessionStates.constEnd() || it.value().running)
        return {};
    return it.value().finalEnvelope;
}

QVariantMap McpServer::sessionExecutorBusyEnvelope(const QString &action,
                                                   const QString &runningSessionId,
                                                   const QString &message) const
{
    QVariantMap busy;
    busy[QStringLiteral("ok")] = false;
    busy[QStringLiteral("action")] = action;
    busy[QStringLiteral("error")] = QStringLiteral("SESSION_EXECUTOR_BUSY");
    if (!runningSessionId.isEmpty())
        busy[QStringLiteral("running_session_id")] = runningSessionId;
    busy[QStringLiteral("message")] = message;
    return busy;
}

QVariantMap McpServer::handleResumeWorkflow(const QString &runId)
{
    // Production trigger for WorkflowRunCoordinator::resumeRun (#697): a
    // crashed/canceled run becomes resumable from its last checkpoint instead
    // of being report-only. Step params come from the server-side checkpoint
    // (already workspace-validated at run_workflow submit time), so no
    // re-validation of caller input is needed beyond the run id itself.
    // The run id is interpolated into the checkpoint file path, so restrict
    // it to run-id characters — a caller-supplied "foo/../../bar" must not
    // escape the checkpoint directory and load an arbitrary JSON document.
    // \z (PCRE2 absolute end): $ AND \Z both also match BEFORE a trailing
    // newline, which would admit "run\n" as an id (R2 P3, proven with
    // pcre2test). \z anchors the true end-of-subject only.
    static const QRegularExpression kRunIdPattern( QStringLiteral( "^[A-Za-z0-9_.-]+\\z" ) );
    if ( !kRunIdPattern.match( runId ).hasMatch() || runId.contains( QStringLiteral( ".." ) ) )
    {
        throw McpToolError(
          QStringLiteral( "resume_workflow: run_id contains invalid characters (allowed: letters, digits, '_', '-', '.')" ),
          QStringLiteral( "INVALID_PARAMETER" ),
          QStringLiteral( "validation" ) );
    }
    QString error;
    const long pipelineId =
        sicnu::workflow::WorkflowRunCoordinator::instance().resumeRun(runId.toStdString(), &error);
    if (pipelineId < 0) {
        throw McpToolError(QStringLiteral("resume_workflow: ") + error,
                           QStringLiteral("RESUME_FAILED"),
                           QStringLiteral("execution"));
    }

    QVariantMap result;
    result[QStringLiteral("run_id")] = runId;
    result[QStringLiteral("pipeline_id")] = static_cast<qlonglong>(pipelineId);
    const sicnu::PipelineExecutionInfo info =
        sicnu::TaskCenter::instance().getPipelineInfo(pipelineId);
    result[QStringLiteral("step_count")] = static_cast<int>(info.orderedStepIds.size());
    result[QStringLiteral("status")] = QStringLiteral("resumed");
    return result;
}

QVariantMap McpServer::handleSpatialToolCall(const QString &toolId, const QVariantMap &parameters)
{
    auto &registry = sicnu::agent::spatial_tools::SpatialToolRegistry::instance();
    // Idempotent: a tools/call may arrive before anything constructed the
    // AgentToolCatalog (which is what normally registers the built-ins).
    registry.registerBuiltinTools();
    const auto tool = registry.find(toolId.toStdString());
    if (!tool)
        throw McpToolError(QStringLiteral("Unknown spatial tool: %1").arg(toolId),
                           QStringLiteral("UNKNOWN_TOOL"),
                           QStringLiteral("validation"));

    // The ADR-0122 inline path must honour the same SICNU_MCP_WORKSPACE
    // containment as dispatchToolCall: raster/vector inspect GDALOpen any
    // caller path, which would otherwise probe the filesystem outside the
    // configured workspace (#620).
    QString denyReason;
    if (!validateWorkspacePaths(parameters, &denyReason))
    {
        SICNU_LOG_ERROR(SicnuLogTags::MCP, denyReason);
        throw McpToolError(toolId + QStringLiteral(": ") + denyReason,
                           QStringLiteral("PATH_OUTSIDE_WORKSPACE"),
                           QStringLiteral("validation"));
    }

    const Json::Value input = sicnu::processing::variantToJsonValue(parameters);
    const std::string schemaError =
        sicnu::agent::spatial_tools::validateAgainstRequired(input, (*tool)->inputSchema());
    if (!schemaError.empty())
        throw McpToolError(QString::fromStdString(toolId.toStdString() + ": " + schemaError),
                           QStringLiteral("INVALID_PARAMETER"),
                           QStringLiteral("validation"));

    SICNU_LOG_INFO(SicnuLogTags::MCP, QString("Executing spatial tool: %1").arg(toolId));
    const auto result = (*tool)->execute(input);
    if (!result.success)
    {
        // Preserve the existing message contract; callers that ignore `data`
        // still see the same human-readable text. Codes are normalized to
        // the structured vocabulary at this boundary (#644); the legacy-code
        // alias mapping lives ONCE in harness_error (R6 #1394 item 4) so it
        // cannot drift from the harness envelope's alias leg.
        // SpatialToolResult::retryable is forwarded instead of being dropped.
        const QString errorCode = QString::fromStdString(
            sicnu::agent::harness::mcpToolCodeForLegacy( result.errorCode ) );
        McpToolError err(QString::fromStdString(toolId.toStdString() + ": " + result.error),
                         errorCode,
                         QString::fromStdString(result.errorCategory),
                         -32000,
                         result.retryable);
        // AG-10-F02: the failure envelope keeps the partial output the tool
        // attached (same key the success branch serializes), so diagnostics
        // survive the last hop instead of being swallowed.
        err.toolData = sicnu::processing::jsonValueToVariant(result.output).toMap();
        throw err;
    }

    QVariantMap out;
    out[QStringLiteral("status")] = QStringLiteral("ok");
    out[QStringLiteral("result")] = sicnu::processing::jsonValueToVariant(result.output);
    return out;
}
