#ifndef MCP_SERVER_H
#define MCP_SERVER_H

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QVariantMap>
#include <QThread>
#include <QCoreApplication>

#include <atomic>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>

#include <json/json.h>

namespace sicnu::experiment {
class WorkflowExperimentMonitor;
}

namespace sicnu::agent_ops {
class OpsDriver;
}

#include "processing/framework/execution_id.h"
#include "processing/framework/task_center.h"
#include "processing/framework/tool_call_dispatcher.h"
#include "tool_catalog/surface_progress.h"
#include "mcp_resources.h"

namespace sicnu::data
{
class DataManager;
class AssetId;
}

class QgsProcessingAlgorithm;
class QgsProcessingContext;
class QgsProcessingFeedback;

/// MCP status shape for a TaskCenter task (ADR 0022 status mapping):
/// - Queued / Running / Paused → "running"
/// - Completed → "completed" + `result` from resultPayload (omitted when null)
/// - Failed → "failed" + `errorMessage`
/// - Canceled → "canceled"
/// `progress` ← progressPercentage; `progressText` ← last logBuffer line
/// (omitted when empty).
QVariantMap mcpStatusForTask(const sicnu::AlgorithmTaskInfo &info);

/// Bounded insert with fair eviction for the server's request-tracking
/// maps: the JUST-INSERTED entry must survive (an in-flight request has to
/// stay cancellable; a live progress subscription must stay subscribed).
/// QHash's begin() is arbitrary bucket order, so evicting begin() can hit
/// the newest entry; the victim is any OTHER entry when one exists (#1452).
/// Header-inline so the regression test compiles against the same code.
template<typename Hash>
void insertBoundedKeepingNewest(Hash &map, const typename Hash::key_type &key,
                                typename Hash::mapped_type value, qsizetype limit)
{
    map.insert(key, std::move(value));
    while (map.size() > limit)
    {
        auto victim = map.begin();
        if (victim.key() == key && map.size() > 1)
            victim = std::next(victim);
        map.erase(victim);
    }
}

class StdinReader : public QThread
{
    Q_OBJECT
public:
    StdinReader(QObject *parent = nullptr) : QThread(parent) {}
    void requestStop();
signals:
    void lineRead(const QString &line);
protected:
    void run() override;
private:
    std::atomic<bool> m_stopRequested{false};
};

/// Stateless JSON-RPC protocol adapter at the Task Center seam (ADR 0022):
/// owns stdio framing, the tool allow-list / workspace-path policy, and status
/// mapping — no execution machinery of its own. Single calls reach the Task
/// Center through ToolCallDispatcher (rs: operators) or TaskCenter::enqueueTask
/// (provider algorithms); execution ids are TaskCenter task ids ("task-<id>").
/// Capability facets for handleSearchTools (#701): string facets are
/// substring/exact filters, bool facets apply only when their has* flag is
/// set (tri-state, so an absent parameter never filters). Namespace scope so
/// it can serve as a default argument of a McpServer member function.
struct SearchToolsFacets
{
    QString task;
    QString modality;
    QStringList modalities;
    QString bandRoles;
    QString memoryPolicy;
    QString costClass;
    bool hasDeterministic = false;
    bool deterministic = false;
    bool hasGpu = false;
    bool gpu = false;
    bool hasTemporal = false;
    bool temporal = false;
    bool largeRasterSafe = false;
};

class McpServer : public QObject
{
    Q_OBJECT
public:
    McpServer(QObject *parent = nullptr);
    ~McpServer();

    void start(QCoreApplication *app);

    /// Resolves the effective MCP workspace root (default-deny, review P1-1),
    /// publishes it as SICNU_MCP_WORKSPACE for every downstream consumer and
    /// makes it the process working directory so relative path arguments are
    /// opened where they were validated (P1-2). Called by start(); hosts that
    /// read the variable before start() (main.cpp --mcp) call it first.
    /// Returns the installed root.
    static QString installWorkspaceSandbox();

    /// Drains queued experiment-recording lifecycle events (call at shutdown;
    /// the destructor also does this).
    void flushExperimentRecording();

    /// Injects DataManager asset authority so the dispatcher commits tool-call
    /// outputs transactionally (TICKET-23) and provenance queries resolve.
    /// Call before start().
    void setDataManager( sicnu::data::DataManager *dataManager )
    {
      m_dataManager = dataManager;
      mDispatcher.setDataManager( dataManager );
    }

    /// Injects the agent-ops driver backing the `scientific:agent_session`
    /// tool. Call before start(). Without an injected driver the tool fails
    /// closed (typed AGENT_OPS_UNAVAILABLE) — no fake sessions.
    void setAgentOpsDriver( sicnu::agent_ops::OpsDriver *driver )
    {
      m_agentOpsDriver = driver;
    }

    /// Outputs-management phase-2 (WP A): feeds one outputs lifecycle event
    /// through the subscription table + projector — the seam the DataManager
    /// signal wiring and the tests drive. Sends
    /// notifications/resources/updated immediately for matching subscriptions
    /// and anchors the coalesced notifications/resources/list_changed (250 ms
    /// merge window, flushed from the timer). Unknown or malformed events are
    /// dropped silently (they never notify).
    void notifyOutputEvent(const sicnu::agent::OutputResourceEvent &event);

    /// Outputs-management phase-3 (WP B): the subscription session key for
    /// THIS connection (GOAL autonomy default 1: 订阅会话键 = MCP 连接的会话
    /// id). Generated per instance at construction (`stdio-<pid>-<seq>`),
    /// so two server instances in one process never collide; a multi-session
    /// transport overrides it per connection via setResourcesSessionId().
    QString resourcesSessionId() const { return m_resourcesSessionId; }
    /// Rebinds the connection's session key (multi-session transport seam;
    /// the resources/subscribe|unsubscribe branches and dropResourcesSession
    /// always address the CURRENT key). Call dropResourcesSession() BEFORE
    /// rebinding — the destructor only drops the CURRENT key, so rebinding
    /// without dropping leaks the previous connection's rows (R2-11).
    void setResourcesSessionId(const QString &sessionId) { m_resourcesSessionId = sessionId; }
    /// Drops every subscription held under the CURRENT session key
    /// (connection teardown). Scoped: other sessions' subscriptions are
    /// untouched.
    void dropResourcesSession()
    {
        m_outputSubscriptions.dropSession(m_resourcesSessionId.toStdString());
    }

private slots:
    void onLineRead(const QString &line);
    /// Surface-11 progress relay: projects TaskCenter task updates into MCP
    /// notifications/progress for calls that subscribed via
    /// arguments._meta.progressToken. Rate-limited; exactly one terminal
    /// notification per task.
    void onTaskUpdated(const sicnu::AlgorithmTaskInfo &info);
    /// Outputs-management phase-2 (WP A): DataManager lifecycle relays —
    /// assetAdded/assetChanged of a generated output become created/updated
    /// events; assetAboutToUnload captures the record identity so the later
    /// assetRemoved can emit the discarded event with its uri.
    void handleOutputAssetAdded(sicnu::data::AssetId id);
    void handleOutputAssetChanged(sicnu::data::AssetId id);
    void handleOutputAssetAboutToUnload(sicnu::data::AssetId id);
    void handleOutputAssetRemoved(sicnu::data::AssetId id);
    /// Timer callback: emits the coalesced notifications/resources/list_changed.
    void flushResourceListChanged();

protected:
    void handleRequest(const QVariantMap &request);
    /// Sends a tools/call execution failure as an MCP result object with
    /// isError:true (plus structured errorCode/errorCategory when known)
    /// instead of a JSON-RPC error response (#620).
    void sendToolErrorResult(const QVariant &id, const QString &message,
                             const QString &errorCode = QString(),
                             const QString &errorCategory = QString(),
                             bool retryable = false,
                             const QVariantMap &toolData = QVariantMap());

    virtual void sendResponse(const QVariant &id, const QVariantMap &result);
    virtual void sendError(const QVariant &id, int code, const QString &message);
    virtual void sendError(const QVariant &id, int code, const QString &message, const QVariantMap &data);
    virtual void sendNotification(const QString &method, const QVariantMap &params);

    // MCP Methods — canonical algorithm surface
    QVariantMap handleListAlgorithms(int limit = 50, int cursor = 0);
    /// Authoritative algorithm search (capability search track): all query
    /// fields map to declared descriptor metadata via
    /// processing::searchAlgorithms — the same engine the CLI drives.
    /// Returns {algorithms, count, total, limit, cursor, nextCursor, hints?}.
    QVariantMap handleSearchAlgorithms(const QVariantMap &arguments);
    QVariantMap handleGetAlgorithmSchema(const QString &algorithmId);
    QVariantMap handlePreflightAlgorithm(const QString &algorithmId, const QVariantMap &parameters);
    QVariantMap handleExecuteAlgorithm(const QString &algorithmId, const QVariantMap &parameters);
    QVariantMap handleGetExecutionStatus(const QString &executionId);
    QVariantMap handleCancelExecution(const QString &executionId);
    QVariantMap handleListLayers();
    QVariantMap handleDescribeDataset(const QString &layerId);
    QVariantMap handleGetLineage(const QString &assetId);

    // MCP Methods — RSOperator kernel (preferred Agent surface)
    QVariantMap handleListOperators(int limit = 50, int cursor = 0);
    QVariantMap handleGetOperatorSchema(const QString &operatorId);
    QVariantMap handleExecuteOperator(const QString &operatorId, const QVariantMap &parameters);

    // MCP Methods — Unified Agent Tool Catalog (Algorithms + Interaction + Data)
    // Meta discovery tools default to compact (#643): agents list names +
    // descriptions and pull a candidate's schema via get_tool_schema. The
    // PROTOCOL tools/list (consumed by bridges, which need every
    // inputSchema to register tools) is compact by default too; bridges pass
    // includeSchemas=true when they need embedded schemas.
    QVariantMap handleListTools(const QString &category = QString(), bool compact = true,
                                int limit = 0, int cursor = 0);
    QVariantMap handleSearchTools(const QString &query, const QString &group = QString(),
                                  const QString &tag = QString(), const QString &inputType = QString(),
                                  const QString &outputType = QString(), bool compact = true,
                                  int limit = 0, int cursor = 0,
                                  const SearchToolsFacets &facets = SearchToolsFacets());
    QVariantMap handleGetToolSchema(const QString &toolId);

    // ── prompts surface (track 02 WP B) — read-only recipe projection ────
    /// MCP prompts/list over the harness recipe catalog: one page of prompt
    /// descriptors (name "recipe/<id>", title, description, arguments from
    /// the recipe's slots). @p limit clamps to [1,100] (default 50);
    /// @p cursor is a validated non-negative offset. An unloaded catalog
    /// lazily loads via the catalog's own default-directory path — the
    /// projection adds no initialization order of its own.
    QVariantMap handlePromptsList(int limit = 0, int cursor = 0);
    /// MCP prompts/get for "recipe/<id>" with slot arguments: validated
    /// against the declared slots (unknown prompt / unknown argument /
    /// missing required slot are typed failures), rendered to a bounded,
    /// path-safe text (≤ kMaxPromptRenderBytes, credential-redacted).
    QVariantMap handlePromptsGet(const QString &name, const QVariantMap &arguments);
    /// Unified Help 6.0: bounded help for a tool (summary, prerequisites,
    /// key parameters, related diagnostics). Token-budgeted: fields are
    /// char-capped so agents never ingest full documentation pages.
    QVariantMap handleGetToolHelp(const QString &toolId);

    // MCP Methods — Agent Interaction Layer
    QVariantMap handleListInteractionTools();
    QVariantMap handleGetInteractionSchema(const QString &toolName);

    // MCP Methods — Spatial workflow & spatial tool layer (ADR 0122)
    QVariantMap handleRunWorkflow(const QVariantMap &arguments);
    QVariantMap handleGetWorkflowStatus(long pipelineId);
    /// R25-C run_id diagnostic path: after a server restart the pipeline
    /// map is gone but checkpoints outlive the process — an agent holding
    /// only a run_id gets run state, per-step plan statuses, checkpoint
    /// presence, and a resumability verdict mirroring resumeRun's state
    /// wall (advisory only; resumeRun keeps the ownership authority).
    QVariantMap handleGetWorkflowStatusByRun(const QString &runId);
    QVariantMap handleResumeWorkflow(const QString &runId);
    QVariantMap handleAgentSession(const QVariantMap &arguments);
    QVariantMap handleSpatialToolCall(const QString &toolId, const QVariantMap &parameters);

    /// Surface-11 large-result handle (meta tool `artifact_read`): bounded
    /// slice of a file artifact — offset/length clamped to kMaxArtifactChunk,
    /// sha256 digest, next_offset cursor, workspace-sandbox enforced.
    QVariantMap handleArtifactRead(const QVariantMap &arguments);

    // Outputs management track (GOAL 05 / WP-B): MCP resources/* for
    // generated outputs (exp-rs://outputs URIs; ≤8 MiB blob, larger files
    // answer with the export manifest + chunked-read guidance).
    void sendResourceList(const QVariant &id, const QVariantMap &params);
    void sendResourceRead(const QVariant &id, const QVariantMap &params);
    /// Outputs management phase-2 (WP A): resources/subscribe and
    /// resources/unsubscribe over exp-rs://outputs targets (per-asset or
    /// execution-level; `recent` is not subscribable). Breaching the
    /// per-session cap answers -32602 "too many subscriptions"; unsubscribing
    /// an unknown uri answers -32602 "not subscribed".
    void sendResourceSubscribe(const QVariant &id, const QVariantMap &params);
    void sendResourceUnsubscribe(const QVariant &id, const QVariantMap &params);
    /// Connects the DataManager lifecycle relays (assetAdded/assetChanged/
    /// assetAboutToUnload/assetRemoved → output events). Called from start()
    /// where the concrete DataManager definition is available.
    void wireOutputNotifications();
    /// Sends one projected notification through the stdio channel
    /// (member form — sendNotification is protected).
    void sendProjectedNotification(const sicnu::agent::OutputResourceNotification &notification);

private:
    /// Set by the initialize handshake; gates other requests with -32002.
    bool m_initialized = false;
    /// Unified tool execution helper routing calls through ToolCallDispatcher
    QVariantMap dispatchToolCall(const QString &toolId, const QVariantMap &parameters, bool isOperatorCall);
    /// Allow-list (surface_registry surfaceIdAllowed): the rs:/gdal:/otb:/qgis:/
    /// opencv: operator families plus every agent tool namespace (io:, spatial:,
    /// harness:, mission:, … — full table in surfaceAllowedPrefixes(), the one
    /// authority; custom_tools: only with SICNU_MCP_TRUST_CUSTOM_TOOLS=1).
    static bool isToolIdAllowed(const QString &toolId, QString *reason = nullptr);
    /// Reject string params resolving outside the effective workspace root
    /// (SICNU_MCP_WORKSPACE, else the default root — see
    /// containment::effectiveMcpWorkspaceRoot; never unrestricted).
    static bool validateWorkspacePaths(const QVariantMap &parameters, QString *reason = nullptr);

    StdinReader *mReader = nullptr;
    /// TaskCenter sink for rs: operator calls (autoLoad=false; MCP has no canvas).
    sicnu::processing::ToolCallDispatcher mDispatcher;
    QCoreApplication *mApp = nullptr;
    /// Data Manager asset authority for lineage/provenance queries.
    sicnu::data::DataManager *m_dataManager = nullptr;
    sicnu::agent_ops::OpsDriver *m_agentOpsDriver = nullptr;
    /// rpc request id -> TaskCenter task id for in-flight tools/call
    /// executions, so a notifications/cancelled can cancel the mapped task
    /// (#634). Bound: entries are only added, never queried after terminal.
    /// rpc request id (numeric OR string, JSON-RPC 2.0 allows both) -> task
    /// id; entries are removed when consumed by notifications/cancelled and
    /// the map is bounded (#644).
    QHash<QString, long> m_cancelledRequestTasks;
    /// rpc request id -> pipeline id for run_workflow / resume_workflow
    /// submissions, so a notifications/cancelled can stop the whole run
    /// server-side (the Pi bridge abort path, #623). Only the SUBMITTING
    /// call arms an entry — a get_workflow_status poll also returns a
    /// pipeline_id but must never arm cancellation. Consumed on cancel;
    /// bounded like m_cancelledRequestTasks.
    QHash<QString, long> m_cancelledRequestPipelines;
    /// Surface-11: taskId → progress subscription for tools/call requests
    /// carrying arguments._meta.progressToken. Entries are removed on the
    /// terminal notification; the map is bounded like m_cancelledRequestTasks.
    struct ProgressSubscription
    {
        QVariant progressToken;
        sicnu::agent::tool_catalog::progress::RateLimiter limiter;
    };
    QHash<long, ProgressSubscription> m_progressSubscriptions;
    /// Outputs-management phase-2 (WP A): subscription table + notification
    /// projector for the exp-rs://outputs space. Phase-3 (WP B): the table
    /// is addressed under the per-connection m_resourcesSessionId (see
    /// resourcesSessionId()), never a process-wide constant.
    sicnu::agent::OutputSubscriptionTable m_outputSubscriptions;
    /// THIS connection's subscription session key — generated per instance
    /// (stdio-<pid>-<seq>) in the constructor; a multi-session transport
    /// rebinds it per connection (WP B).
    QString m_resourcesSessionId;
    sicnu::agent::OutputNotificationProjector m_outputProjector{m_outputSubscriptions};
    /// Coalesced list_changed flush timer (250 ms window — GOAL default 4).
    QTimer *m_outputListChangedTimer = nullptr;
    /// assetAboutToUnload → assetRemoved capture: asset id text →
    /// {uri, executionId} of the record seen just before removal, so the
    /// discarded event can carry the uri after the record is gone. Bounded.
    QHash<QString, QPair<QString, QString>> m_outputUnloadCapture;
    static constexpr int kMaxTrackedOutputUnloads = 256;
    /// Opt-in auto-recording of tracked workflow runs into the ExperimentStore
    /// (goal 8.0 §A). Created lazily by run_workflow when experiment recording
    /// arguments arrive; inert (and null) otherwise.
    std::unique_ptr<sicnu::experiment::WorkflowExperimentMonitor> m_experimentMonitor;

    // ── R29-T03 WP06: serialized agent-session executor ──────────────────
    // agent_session run/resume drive minutes-scale science. handleRequest
    // runs on the Qt main loop, so a synchronous driver call would block
    // every later request (status/cancel could not be answered DURING a
    // run — the exact control-availability gap WP06 closes). Model: the
    // SAME serialized-executor pattern the Control Center dock uses
    // (#1540/#1742) — ONE persistent worker thread owns every driver call
    // (the coordinator-thread affinity contract, operations_coordinator.h:
    // run/resume/status/timeline/export/reconcile belong to exactly one
    // thread; pause/cancel are the documented cross-thread atomics). A
    // run/resume tools/call waits only a bounded time for a fast outcome
    // (typed refusals, dry runs) and otherwise returns a typed RUNNING
    // envelope; control actions run inline on the main loop and the
    // mutex-guarded session table serves live/final envelopes for status.
    struct AgentSessionState
    {
        QString sessionId;
        QString action;
        bool running = false;
        qint64 submittedMs = 0;
        QVariantMap finalEnvelope; ///< set when the worker's driver call returned
    };
    /// One queued driver call handed to the worker (shared with the
    /// submitting handler thread for the bounded wait).
    struct AgentSessionTask
    {
        QString action;
        Json::Value args;
        QString sessionId;
        bool isLaunch = false;          ///< run/resume mirror into the table
        bool done = false;              ///< guarded by mAgentSessionTaskMutex
        QVariantMap envelope;           ///< guarded by mAgentSessionTaskMutex (R1-P1C)
    };
    /// Result of a submitAgentSessionTask bounded wait.
    enum class SessionSubmitOutcome
    {
        Done,    ///< the worker finished within the wait; envelope is valid
        Timeout, ///< still running (launch) / not settled (query)
        Busy     ///< the single-slot executor already holds a task
    };
    /// Bounded session table: launch entries only, oldest FINISHED evicted
    /// beyond this cap (the driver's own map is capped the same way).
    static constexpr int kMaxTrackedAgentSessions = 64;
    void ensureAgentSessionWorker();
    QVariantMap submitAgentSessionTask(const QString &action, const Json::Value &args,
                                       const QString &sessionId, bool isLaunch, qint64 waitMs,
                                       SessionSubmitOutcome *outcome);
    QVariantMap handleAgentSessionLaunch(const QString &action, QVariantMap sanitized,
                                         const Json::Value &args);
    QVariantMap handleAgentSessionQuery(const QString &action, const QVariantMap &sanitized,
                                        const Json::Value &args);
    QVariantMap runningSessionEnvelope() const;
    QVariantMap finalEnvelopeForStatus() const;
    QVariantMap sessionExecutorBusyEnvelope(const QString &action, const QString &runningSessionId,
                                            const QString &message) const;
    std::thread mAgentSessionWorker;
    std::mutex mAgentSessionTaskMutex;
    std::condition_variable mAgentSessionTaskCv;
    std::shared_ptr<AgentSessionTask> mAgentSessionTask; ///< pending/active task
    bool mAgentSessionWorkerQuit = false;
    /// Session-id → live/final envelope mirror (mutex-guarded; written by
    /// the worker at LAUNCH completion only — R1-P1B; read by status from
    /// the main loop).
    mutable std::mutex mAgentSessionTableMutex;
    QHash<QString, AgentSessionState> mAgentSessionStates;
    QStringList mAgentSessionOrder; ///< insertion order for the bounded eviction
    QString mAgentSessionLastFinished;
    std::atomic<qint64> mAgentSessionSeq{0};
};

#endif // MCP_SERVER_H
