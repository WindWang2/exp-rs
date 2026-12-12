#pragma once

#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <QList>
#include <QMap>
#include <QVector>
#include <QMultiHash>
#include <QDateTime>
#include <QJsonObject>
#include <QMutex>
#include <QSet>
#include <QWaitCondition>
#include <QPointer>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <optional>
#include <queue>
#include <string>
#include <functional>
#include <thread>
#include <utility>
#include <vector>

#include "qgstaskmanager.h"
#include "algorithm_engine.h"
#include "jobs/job_types.h"
#include "resource_monitor.h"
#include "task_resource_budget.h"
#include "task_resource_budget2.h"
#include "data/execution_fingerprint.h"
#include "workflow/placeholder_grammar.h"

namespace sicnu::operators {
class RSOperatorContext;
}

namespace sicnu::data {
class DataManager;
}

namespace sicnu::workflow {
struct WorkflowDefinition;
struct PlaceholderRef;
class WorkflowRun;
}

namespace sicnu {

using JobExecutor = std::function<Json::Value(const sicnu::jobs::JobRequest&,
                                               sicnu::operators::RSOperatorContext&)>;

enum class TaskStatus {
    Queued,
    Running,
    Paused,
    Completed,
    Failed,
    Canceled,
    /// Launch-eligible (parents satisfied, autoDispatch) but held back by
    /// resource admission: RAM budget, RSS watermark, profile/global worker
    /// slots. Re-evaluated on every terminal transition; never drops work.
    WaitingResource,
    /// Admitted and submitted to JobEngine, but no worker has picked the job
    /// yet. "Running" is reserved for actual worker start (the engine's first
    /// Running record / first progress tick flips this), so callers never see
    /// Running while the task is merely engine-queued.
    Dispatching,
    /// Cancel was requested on a dispatched task; the worker has not yet
    /// reported a terminal record. Transitions to Canceled via the listener.
    Cancelling
};

inline bool isTerminalStatus( TaskStatus status )
{
    return status == TaskStatus::Completed || status == TaskStatus::Failed || status == TaskStatus::Canceled;
}

/// 9.0 M3: typed cancellation source. Distinguishes WHY a task reached
/// Canceled — shutdown teardown must never read as a user cancel, and a
/// structured-join orphan must be attributable to its owner's exit.
enum class TaskCancelReason
{
    None,
    User,          ///< cancelTask / cancelPipeline from a caller surface
    Upstream,      ///< cascade from a failed/canceled DAG parent or owner
    Shutdown,      ///< application shutdown / engine teardown (#684)
    StructuredJoin, ///< owner reached a terminal state first (I9)
    Engine         ///< engine-side terminal Cancelled record with no
                   ///< TaskCenter request stamp (e.g. pre-armed flag)
};

const char *taskCancelReasonName( TaskCancelReason reason );

enum class TaskPriority {
    High,
    Normal,
    Low
};

/// Execution Plane 8.0 WP-D: formal TRANSIENT failure classification for the
/// bounded auto-retry. True only for the worker-INFRASTRUCTURE error classes
/// (crash / timeout / spawn exhaustion / broken write path / malformed
/// frame) — in every one of them the operator provably never produced a
/// result, so a bounded re-run cannot double-produce. Operator errors,
/// validation failures and cancellations are PERMANENT and never auto-retry.
/// The prefixes are infrastructure-owned namespace (see local_worker_pool /
/// local_worker_host, the only producers); an operator imitating them only
/// widens its own retry budget, which stays clamped to 0..3.
bool isTransientExecutionError( const QString &error );

/// Shuts the Task Center down if it exists and has not been shut down yet,
/// without constructing it: false when nothing has used the center so far.
/// Test support reaches this through a weak reference
/// (tests/support/exit_drain.cpp), so every test binary that links this
/// library shuts the center down while everything it touches is still
/// alive — and not from ~TaskCenter() inside exit(), where the workers'
/// last steps race the static destructors.
bool shutdownTaskCenterIfConstructed();

struct AlgorithmTaskInfo {
    long taskId = -1;
    long qgsTaskId = -1;
    QPointer<QgsTask> taskHandle;
    QString algorithmId;
    QString algorithmName;
    TaskStatus status = TaskStatus::Queued;
    TaskPriority priority = TaskPriority::Normal;
    QList<long> parentTaskIds;
    double progressPercentage = 0.0;
    QDateTime startTime;
    QDateTime endTime;
    QVariantMap parameterMap;
    QStringList logBuffer;
    QString errorMessage;
    std::string jobId;
    Json::Value resultPayload;
    sicnu::jobs::JobRequest jobRequest;
    bool hasJobRequest = false;
    JobExecutor jobExecutor;
    /// One-shot cancel hook handed to JobEngine at dispatch time (submitJob
    /// callers may supply one, e.g. to kill an external process). Moved into
    /// the PendingLaunch at staging; empty afterwards.
    std::function<void()> jobCancelHook;
    bool autoLoadLayer = true;
    /// When true, processNextQueuedTasks submits the task to JobEngine once parents complete.
    bool autoDispatch = false;
    /// Scheduling class used by resource-profile throttling (ADR Algorithm Provider Adapter).
    /// Resolved from AlgorithmEngine when the algorithm is registered; otherwise
    /// defaults to InProcessThread.
    ProviderResourceProfile resourceProfile = ProviderResourceProfile::InProcessThread;
    /// Per-task RAM estimate override (MiB) from the execution plane (e.g. a
    /// preflight- or request-supplied estimate). 0 → use the registry-backed
    /// resolver with its conservative per-class fallback.
    unsigned int resourceEstimateOverrideMb = 0;
    /// Entry tag propagated from the submitting surface ("agent", "mcp",
    /// "gui", "cli", "workflow") into the JobEngine request for provenance.
    QString source;
    QString outputLayerPath;
    bool outputDeclarationResolved = false;
    QStringList declaredFileOutputNames;
    QString stepId;
    long pipelineId = -1;
    /// Per-task resolved RAM estimate (MiB), computed once at enqueue from
    /// the registry-backed resolver (#702: re-resolving per scheduling pass
    /// hit the registry for every running task on every pass). Valid when
    /// estimateResolved is set; 0 otherwise.
    unsigned int resolvedEstimateMb = 0;
    bool estimateResolved = false;
    /// Fused-chain member (Phase C): the step's work is executed by its HEAD
    /// step's fused executor; this task never dispatches to JobEngine and is
    /// marked Completed with the chain's tail payload when the head completes
    /// (Canceled via the normal upstream-failure cascade when the head fails).
    bool fusedMember = false;
    /// Execution Plane 7.0: the task was routed to an isolated worker process
    /// (worker_execution_route). Informational + admission accounting: the
    /// isolated-slot gate counts active tasks with this flag.
    bool isolatedRoute = false;
    /// 9.0 M3: the typed source of the Canceled transition (None until the
    /// task is canceled). Meaningful only when status == Canceled.
    TaskCancelReason cancelReason = TaskCancelReason::None;
    /// Execution Plane 7.0: automatic TRANSIENT retries consumed so far
    /// (worker crash/timeout/spawn failure). Bounded by
    /// TaskCenter::maxAutoRetries; operator errors never auto-retry.
    int autoRetryAttempts = 0;
    /// 9.0 M0/M1 structured hierarchy: true when this task was submitted
    /// FROM a JobEngine worker thread, i.e. its submitter occupies a worker
    /// slot that cannot be released until this task (or whatever the
    /// submitter waits on) finishes. Immutable after creation. Such tasks
    /// get the bounded transient admission allowance (#862) and, when the
    /// owner is resolvable, form the ownership edge ownerTaskId→taskId.
    bool workerOriginated = false;
    /// 9.0 M0 review A-F3: true when THIS admission actually used the
    /// transient bypass (set at dispatch staging like isolatedRoute). The
    /// ActiveCounters.transientChildren budget counts only bypass-admitted
    /// tasks — a worker-originated task admitted through free normal slots
    /// must not consume the stranded-child budget.
    bool transientBypass = false;
    /// 9.0 M1: the running task whose executor submitted this task
    /// (resolved via JobEngine::currentJobId at submit time), or -1 for
    /// root submissions. Orthogonal to parentTaskIds (DAG data-dependency
    /// edges): ownerTaskId is the structured-concurrency OWNERSHIP edge.
    long ownerTaskId = -1;
    /// 12.0 fairness: steady-clock stamp of admission into the queue, feeding
    /// the aging promotion (sicnu::agedPriority). Kept across in-place
    /// auto-retries — queue-wait credit accumulates; a resurrected task does
    /// not rejoin the heap at zero wait.
    std::chrono::steady_clock::time_point enqueueSteadyStamp;
    /// Effective heap priority after aging (equals the base priority until
    /// promoted). Observability mirror of the value the ready heap carries.
    int effectivePriority = static_cast<int>( TaskPriority::Normal );
    /// 12.0: workload lane resolved at enqueue from the submission source.
    /// Feeds ResourceRequest.latencyClass so the interactive-reserve weight
    /// gate protects UI/agent work from batch saturation. Not a preemption
    /// mechanism — admission-only.
    LatencyClass latencyClass = LatencyClass::Background;
    /// 12.0 cancel watchdog: steady-clock deadline armed when the task enters
    /// Cancelling (cancelWatchdogMs). An expired deadline finalizes the task
    /// Canceled — keeping the request's typed reason — when the worker's
    /// terminal record never arrives (attribution rides the
    /// CancelWatchdogFired counter + cancel/watchdog_timeout trace). Zero
    /// time_point = unarmed.
    std::chrono::steady_clock::time_point cancelDeadline;
    /// Steady-clock stamp of the cancel request — the cancel-latency
    /// telemetry event measures against it. Zero until Cancelling.
    std::chrono::steady_clock::time_point cancelRequestStamp;
    /// Steady-clock stamp of the Dispatching→Running flip — ExecutionEnd
    /// duration telemetry measures against it. Zero until first Running.
    std::chrono::steady_clock::time_point runStartStamp;
};

struct PipelineExecutionInfo {
    long pipelineId = -1;
    QString definitionId;
    std::vector<std::string> orderedStepIds;
    QMap<std::string, long> stepToTaskId;
    QMap<long, std::string> taskToStepId;
    QMap<std::string, TaskStatus> stepStatuses;
    bool isCompleted = false;
    bool isFailed = false;
    QString errorMessage;
};

/// Point-in-time resource admission snapshot for a candidate task: the data
/// the ExecutionPlane consults (and exposes to preflight consumers) when
/// deciding whether a submission would launch now or be held in
/// WaitingResource. Pure information — no side effects.
struct TaskAdmissionSnapshot
{
    bool wouldAdmit = false;
    /// True when the RSS watermark alone holds the launch (global hold).
    bool rssHold = false;
    unsigned int candidateMb = 0;  ///< resolved estimate for the candidate
    unsigned int runningMb = 0;    ///< summed estimates of Running tasks
    unsigned int budgetMb = 0;     ///< configured RAM budget cap (0 = disabled)
    unsigned int runningCount = 0; ///< active tasks: Running/Cancelling/Dispatching/Paused
    unsigned int globalLimit = 0;
    /// 9.0 M5: transient-child allowance state at snapshot time.
    unsigned int transientActive = 0;
    unsigned int transientCap = 0;
    /// 12.0: bounded-pending state at snapshot time (cap 0 = unbounded).
    unsigned int pendingCount = 0;
    unsigned int pendingCap = 0;
    /// True when a submission would be REFUSED outright (pending cap hit) —
    /// distinct from wouldAdmit=false, which means "held, not dropped".
    bool queueFull = false;
    QString reason;                ///< human-readable hold reason when !wouldAdmit
};

class TaskCenter : public QObject {
    Q_OBJECT
public:
    using JobExecutor = std::function<Json::Value(const sicnu::jobs::JobRequest&,
                                                   sicnu::operators::RSOperatorContext&)>;
    using CancelHook = std::function<void()>;
    /// Thread-safe terminal notification: invoked EXACTLY ONCE per task, from
    /// the thread that performs the terminal transition (a JobEngine worker
    /// thread, or the thread that called cancel/mark*), always outside
    /// m_mutex. Callbacks must be cheap and lock-free; affinity marshaling is
    /// the callback's responsibility (see ExecutionPlane::watch). This is the
    /// event-loop-independent completion channel the ExecutionPlane uses —
    /// unlike Qt queued delivery it cannot deadlock a sync waiter.
    using TaskCompletionCallback = std::function<void(const AlgorithmTaskInfo&)>;

    static TaskCenter& instance();

    /// Bind this statically linked module to the host's process-lifetime Task
    /// Center before its first instance() access. Repeating the same binding
    /// is safe; a different already-published authority is refused. Ownership
    /// stays with the host. Public operations are virtual so their execution
    /// (including JobEngine and worker-pool access) stays in the owning module.
    static bool bindSharedInstance( TaskCenter &authority );

    /// @a latencyClassOverride (12.0 D2): an explicit workload lane wins over
    /// the `source`→lane map — callers that cannot express their class via a
    /// source tag (or intentionally run interactive-class work from a
    /// background-tagged entry) force it here. Unset → `source` mapping.
    virtual long enqueueTask(const QString& algorithmId,
                     const QVariantMap& params,
                     bool autoLoad = true,
                     TaskPriority priority = TaskPriority::Normal,
                     const QList<long>& parentTaskIds = QList<long>(),
                     bool autoDispatch = false,
                     unsigned int resourceEstimateOverrideMb = 0,
                     const QString& source = QString(),
                     std::optional<LatencyClass> latencyClassOverride = std::nullopt);

    /// Submit a DAG Task Pipeline for execution (auto-dispatched via JobEngine).
    virtual long submitPipeline( const sicnu::workflow::WorkflowDefinition &def, bool autoLoad = true );
    virtual long submitPipelineJson( const std::string &jsonPipeline, bool autoLoad = true );

    /// Submit a JobEngine request while keeping Task Center as the caller-facing seam.
    /// Both overloads go through the SAME gated admission as enqueueTask(autoDispatch):
    /// slots / RSS / RAM budget, WaitingResource holds, priority order, and
    /// Dispatching→Running on actual worker start.
    virtual long submitJob(const sicnu::jobs::JobRequest& request);
    virtual long submitJob(const sicnu::jobs::JobRequest& request,
                   JobExecutor executor,
                   CancelHook onCancel = {},
                   bool autoLoad = true,
                   TaskPriority priority = TaskPriority::Normal,
                   const QList<long>& parentTaskIds = QList<long>());

    virtual void attachQgsTask(long taskId, QgsTask* qgsTask);

    virtual bool cancelTask(long taskId, TaskCancelReason reason = TaskCancelReason::User);
    virtual bool cancelPipeline(long pipelineId, TaskCancelReason reason = TaskCancelReason::User);
    virtual bool pauseTask(long taskId);
    virtual bool resumeTask(long taskId);
    /// Re-run a terminal task. Returns the NEW task id (> 0) on success and 0
    /// on failure (0 preserves legacy bool-style checks: a failed retry is
    /// falsy). The retry drops parents that are not Completed (#685) and
    /// stays attached to the original pipeline step (#702).
    virtual long retryTask(long taskId);

    /// --- Execution Plane 7.0: bounded transient auto-retry -----------------
    /// Automatic retries for TRANSIENT execution failures only (isolated
    /// worker crash / timeout / spawn exhaustion — infrastructure died, the
    /// operator never reported a result). Operator errors, validation
    /// failures and cancellations are NEVER auto-retried. The task is
    /// resurrected in place (children keep their DAG edges); the attempt
    /// count and the hard cap (clamped 0..3, default from
    /// SICNU_TASK_MAX_AUTO_RETRIES, else 1) keep every retry bounded.
    virtual void setMaxAutoRetries( int maxRetries );
    virtual int maxAutoRetries() const;

    virtual void updateTaskProgress(long taskId, double progress);
    virtual void appendTaskLog(long taskId, const QString& message);
    virtual void markTaskRunning(long taskId);
    virtual void markTaskCompleted(long taskId,
                           const QVariantMap& results = QVariantMap(),
                           const Json::Value& resultPayload = Json::Value());
    virtual void markTaskFailed(long taskId, const QString& error);
    virtual void markTaskCanceled(long taskId, const QString& reason = QStringLiteral("Task canceled"),
                          TaskCancelReason cancelReason = TaskCancelReason::User);

    virtual QList<AlgorithmTaskInfo> allTasks() const;
    virtual AlgorithmTaskInfo getTaskInfo(long taskId) const;
    /// Query the worker plane through this Task Center's owning module.
    /// Use only together with an already observed terminal task: an empty or
    /// missing job record alone does not establish task completion. A saved
    /// job ID remains usable after clearCompletedTasks removes its task row.
    virtual bool isExecutionQuiescent( const std::string &jobId ) const;
    virtual PipelineExecutionInfo getPipelineInfo(long pipelineId) const;
    long pipelineStepTaskId( long pipelineId, const std::string &stepId ) const;
    virtual void clearCompletedTasks();
    virtual void shutdown();

    /// 9.0 M7: bounded, human-readable execution-plane diagnostic dump —
    /// active-set sums, effective limits, per-status task counts, queue
    /// depths and the transient-child allowance state. A stuck run is
    /// diagnosable from this evidence alone (M8 asserts the key fields).
    /// Pure read: state is copied under m_mutex, formatted outside it.
    virtual QString explainDump() const;

    /// Test-only: run the real shutdown semantics (cancel-all, terminate the
    /// engine) and then RESET both singletons to a clean reusable state.
    /// Production shutdown is sticky (no new work ever); tests that verify
    /// shutdown behavior call this afterwards so later tests in the same
    /// binary can still submit.
    virtual void shutdownForTests();

    /// Test-only pass-through to the engine-record consumer (onJobRecord).
    /// The engine listener is a single replacing slot whose synchronous
    /// delivery cannot be re-ordered from a test, so the exactly-once log
    /// forwarding contract under #1705 retention eviction (cumulative vs
    /// absolute-index delta records) is only observable through controlled
    /// record injection here.
    virtual void deliverJobRecordForTests( const sicnu::jobs::JobRecord &record );

    /// True once shutdown() has been called (await loops poll this so a
    /// shutdown never leaves a sync waiter blocked until its timeout).
    virtual bool isShuttingDown() const { return m_isShuttingDown.load(); }

    /// Register a terminal-transition callback for @a taskId. Returns a
    /// removal token (> 0), or 0 when the task is unknown. When the task is
    /// ALREADY terminal the callback fires inline immediately on the calling
    /// thread and 0 is returned (nothing left to remove). Exactly-once per
    /// registration: terminal transitions are deduplicated, and fired
    /// callbacks are removed automatically.
    virtual long addTaskCompletionCallback(long taskId, TaskCompletionCallback callback);
    /// Remove a not-yet-fired callback registration (e.g. handle destroyed).
    virtual void removeTaskCompletionCallback(long taskId, long token);

    /// Point-in-time admission snapshot for a candidate (see struct). Pure
    /// query shared by the ExecutionPlane and preflight consumers so
    /// "Preflight → Resource Admission → TaskCenter" consults one logic.
    /// @a source is the submission tag (JobRequest.source vocabulary) — the
    /// weight gate evaluates that lane's latency class so a preflight for a
    /// "gui"/"mcp" candidate reports the interactive-reserve verdict it
    /// would actually get (review P2; empty = Background, pre-12.0 behavior).
    /// @a latencyClassOverride mirrors the enqueueTask override (D2): set it
    /// when the eventual submission would carry an explicit lane.
    /// Known limits vs the live pass: the candidate is modeled at
    /// TaskPriority::Normal with no queue stamp (aging is not simulated) and
    /// the worker-originated transient-child bypass does not apply — both
    /// are conservative (snapshot may under-report admission, never over-).
    virtual TaskAdmissionSnapshot admissionSnapshot(const QString& algorithmId,
                                            unsigned int resourceEstimateOverrideMb = 0,
                                            const QString& source = QString(),
                                            std::optional<LatencyClass> latencyClassOverride = std::nullopt) const;

    /// Wait for task to reach a terminal status or timeout.
    virtual AlgorithmTaskInfo waitForTask( long taskId,
                                    std::chrono::milliseconds timeout = std::chrono::minutes( 30 ),
                                    std::chrono::milliseconds pollInterval = std::chrono::milliseconds( 10 ) ) const;

    /// Wait for pipeline execution to complete or timeout.
    virtual PipelineExecutionInfo waitForPipeline( long pipelineId,
                                            std::chrono::milliseconds timeout = std::chrono::minutes( 30 ),
                                            std::chrono::milliseconds pollInterval = std::chrono::milliseconds( 10 ) ) const;

    /// Catalog seam for revision-aware execution caching (#667): the host
    /// wires the DataManager instance it owns (GUI / MCP / CLI each construct
    /// their own); TaskCenter never owns it. Without a catalog, cache
    /// fingerprinting is disabled — a step whose inputs cannot be
    /// revision-identified must never be served from cache.
    virtual void setCatalog( sicnu::data::DataManager *catalog );

    /// Severs the m_catalog destroyed() guard by its stored handle. Caller
    /// holds m_mutex. Idempotent; independent of m_catalog's current value
    /// so shutdown() (which nulls the pointer) can still sever it.
    virtual void disconnectCatalogGuardLocked();

    /// Cap concurrent Running tasks for @a profile (minimum 1). Used by processNextQueuedTasks.
    virtual void setResourceProfileLimit( ProviderResourceProfile profile, unsigned int maxConcurrent );
    virtual unsigned int resourceProfileLimit( ProviderResourceProfile profile ) const;
    /// Restore built-in per-profile defaults (InProcess tracks JobEngine::maxWorkers(), CLI/Python lower).
    virtual void resetResourceProfileLimits();
    /// Global concurrent Running cap across all profiles (minimum 1).
    virtual void setGlobalConcurrencyLimit( unsigned int maxConcurrent );
    virtual unsigned int globalConcurrencyLimit() const;

    /// Memory watermark (MB) above which new task launches are held until RSS
    /// drops (ADR 0063). 0 disables the gate. Defaults to 75% of system RAM.
    virtual void setMemoryLimitMb( unsigned int mb );
    virtual unsigned int memoryLimitMb() const;
    /// Inject a custom RSS sampler (MB) for tests; {} restores the default.
    virtual void setRssSampler( std::function<unsigned int()> sampler );

    /// Resource-aware scheduling (perf/architecture goal 2026-08-08): the RAM
    /// budget (MiB) gates launch so a FullRaster high-memory operator is not
    /// started alongside others when the budget can't safely hold them. 0
    /// disables the gate (legacy behavior). Defaults to the memory watermark.
    virtual void setResourceBudgetMb( unsigned int mb );
    virtual unsigned int resourceBudgetMb() const;
    /// Inject a custom estimate resolver for tests; {} restores the
    /// registry-backed default resolver.
    virtual void setEstimateResolver( TaskEstimateResolver resolver );
    /// Resolve the RAM estimate (MiB) for an algorithm, applying the
    /// conservative per-class fallback when the operator declares none.
    virtual unsigned int resolveEstimateMb( const std::string &algorithmId ) const;

    /// --- Execution Plane 7.0: multi-dimension admission -------------------
    /// Declared temporary-disk budget (MiB) across active tasks (descriptor
    /// execution.temporaryDiskBytes). 0 = gate off (default).
    virtual void setTempDiskBudgetMb( unsigned int mb );
    virtual unsigned int tempDiskBudgetMb() const;
    /// Declared VRAM budget (MiB) across active tasks (descriptor
    /// execution.estimatedVramBytes). 0 = gate off (default; the model
    /// session pool keeps its own per-device VRAM admission).
    virtual void setVramBudgetMb( unsigned int mb );
    virtual unsigned int vramBudgetMb() const;
    /// Concurrency cap for tasks whose descriptor declares ioHeavy. 0 = gate
    /// off (default).
    virtual void setIoHeavyLimit( unsigned int maxConcurrent );
    virtual unsigned int ioHeavyLimit() const;

    /// --- Track 12: fairness / bounded queue / cancel watchdog -------------
    /// Starvation-free scheduling: a queued candidate's effective priority
    /// improves by one level per @a intervalMs of queue wait (floor 0),
    /// applied by an aging sweep at the head of every admission pass —
    /// static High beats static Low immediately, but a long-waiting Low
    /// eventually outranks fresh High work so a sustained high-priority
    /// stream cannot starve it forever. 0 disables aging (strict static
    /// priority, pre-12.0 behavior). Default: SICNU_TASK_AGING_MS else 5000.
    virtual void setAgingIntervalMs( unsigned int intervalMs );
    virtual unsigned int agingIntervalMs() const;
    /// Hard bound on live (non-terminal) tasks. A submission arriving while
    /// the bound is saturated is REFUSED with -1 (the same sentinel as the
    /// shutdown path) plus a TasksRefused telemetry increment — bounded
    /// backpressure instead of unbounded queue growth. A pipeline submission
    /// is refused atomically before creating any step task. 0 = unbounded.
    /// Default: SICNU_TASK_MAX_PENDING else 4096.
    virtual void setMaxPendingTasks( unsigned int maxTasks );
    virtual unsigned int maxPendingTasks() const;
    virtual unsigned int pendingTaskCount() const;
    /// Bounded cancel latency: a task still in Cancelling @a timeoutMs after
    /// the request (worker gone without a terminal record) is finalized
    /// Canceled with reason Engine so waiters and slots never strand.
    /// 0 disables. Default: SICNU_TASK_CANCEL_TIMEOUT_MS else 30000.
    virtual void setCancelWatchdogMs( unsigned int timeoutMs );
    virtual unsigned int cancelWatchdogMs() const;
    /// Sum cap on descriptor-declared cpuThreads across active tasks
    /// (execution.cpuThreads). 0 = gate off (default — the RAM/slot gates
    /// already bound parallelism; opt-in).
    virtual void setCpuThreadLimit( unsigned int maxThreads );
    /// Sum caps on descriptor-declared 0..100 disk/network weights across
    /// active tasks (execution.diskReadWeight / diskWriteWeight /
    /// networkWeight). Each cap 0 = gate off; SchedulerLimits defaults are
    /// 100. Non-interactive candidates also respect the interactive reserve.
    virtual void setIoWeightLimits( unsigned int diskRead, unsigned int diskWrite,
                            unsigned int network );
    /// Fraction (0..100) of each weight cap reserved for Interactive-class
    /// candidates (and candidates aged to top priority). Default 25.
    virtual void setInteractiveReservePercent( unsigned int percent );

signals:
    /// Lifecycle notifications are always emitted **outside** m_mutex so slots may
    /// safely re-enter TaskCenter (getTaskInfo, enqueue, cancel, …) without deadlock.
    void taskAdded(const AlgorithmTaskInfo& info);
    void taskUpdated(const AlgorithmTaskInfo& info);
    void taskLogAdded(long taskId, const QString& message);
    /// F-05 (ui-backend-state-parity-r4): carries the originating task id so
    /// the shell can pair the request with the session that submitted it.
    /// The default keeps 1-argument slots (and QSignalSpy users) compatible.
    void layerAutoLoadRequested(const QString& filePath, long taskId = -1);

private:
    TaskCenter();
    ~TaskCenter() override;
    TaskCenter(const TaskCenter&) = delete;
    TaskCenter& operator=(const TaskCenter&) = delete;

    /// Must be called with m_mutex held. Stages auto-dispatch work into m_pendingLaunches.
    void processNextQueuedTasks();
    /// Must be called without m_mutex held.
    void flushPendingLaunches();
    /// Queue signal payloads while holding m_mutex (copies task snapshot).
    void queueTaskAddedLocked( long taskId );
    void queueTaskUpdatedLocked( long taskId );
    void queueTaskLogLocked( long taskId, const QString &message );
    /// Drain queued signals; never holds m_mutex across emit. Safe if slots re-enter.
    void flushPendingSignals();
    /// 9.0 M1: drains m_pendingOwnedCancels — terminal-cancel of orphaned
    /// owned children (invariant I9). Called from flushPendingSignals, so
    /// every mutation path drains it; re-entrant staging (a canceled child
    /// owning grandchildren) loops until the staging list is empty.
    void flushOwnedCancels();
    /// Pop + invoke the completion callbacks registered for a task that just
    /// reached a terminal status. Called WITHOUT m_mutex held; each callback
    /// sees the terminal task snapshot. Exactly-once: registrations are
    /// removed before invocation and terminal transitions are deduplicated.
    void fireTaskCompletionCallbacks( long taskId );
    QList<long> collectTransitiveDescendantsLocked( long rootTaskId ) const;
    static QVariant substituteVariantRecursive( const QVariant &value,
                                                const std::function<std::string( const sicnu::workflow::PlaceholderRef & )> &resolver,
                                                bool *changed = nullptr );
    void applyPlaceholdersForTask(long taskId);
    /// Shared descendant-cascade body for markTaskFailed / markTaskCanceled /
    /// cancelTask. Must be called with m_mutex held. @a userRootId is the
    /// caller-facing root task (gets the "by user" messages) or -1 when the
    /// root was already marked by the caller. @a upstreamCause is "failure" or
    /// "cancellation". @a cleanupScratchOutputs collects cancelTask's
    /// scratch-file paths into @a scratchPathsToUnlink (never QFile::remove
    /// under m_mutex). Cancelling targets are appended to
    /// @a jobCancelTargets as (jobId, taskId) pairs; attached QgsTask handles
    /// are collected in @a handlesToCancel for thread-marshaled cancellation.
    void cascadeCancelTargetsLocked( const QList<long> &targets, long userRootId,
                                     const QString &upstreamCause, bool cleanupScratchOutputs,
                                     QList<long> &cascadeCanceledIds,
                                     std::vector<std::pair<std::string, long>> &jobCancelTargets,
                                     QList<QPointer<QgsTask>> &handlesToCancel,
                                     QStringList &scratchPathsToUnlink,
                                     TaskCancelReason reason = TaskCancelReason::Upstream );
    /// Post-lock half of the cascade: marshals attached QgsTask cancellation
    /// to the handle's own thread, asks JobEngine to cancel dispatched jobs,
    /// and finalizes tasks whose job id the engine no longer knows (they
    /// would otherwise strand in Cancelling forever). Must be called without
    /// m_mutex held.
    void dispatchPendingCancels( const QList<QPointer<QgsTask>> &handlesToCancel,
                                 const std::vector<std::pair<std::string, long>> &jobCancelTargets,
                                 const QString &strandedReason,
                                 TaskCancelReason reason = TaskCancelReason::User );
    void updatePipelineForTaskLocked(long taskId);
    long submitJobImpl(const sicnu::jobs::JobRequest& request,
                       JobExecutor executor,
                       CancelHook onCancel,
                       bool autoLoad,
                       TaskPriority priority,
                       const QList<long>& parentTaskIds,
                       std::optional<LatencyClass> latencyClassOverride = std::nullopt);
    /// Shutdown finalization (#684): cancel every non-terminal task (engine
    /// flags armed, queued jobs cancelled), then — after the engine joined —
    /// force any task still in Dispatching/Running/Cancelling to Canceled so
    /// waiters and completion callbacks always observe a terminal state.
    void cancelAllForShutdown();
    /// Owns JobEngine's single listener slot (ADR 0051). Re-installed on every
    /// submit so a test-side reset (shutdownForTests / EngineGuard) cannot
    /// silently detach task bookkeeping; tests driving TaskCenter and
    /// JobEngine in the same process must not install their own listener
    /// while TaskCenter jobs are in flight (the slot replaces, not stacks).
    void ensureJobListener();
    /// JobEngine listener entry: dispatch by jobId, ignore foreign jobs.
    void onJobRecord( const sicnu::jobs::JobRecord &record );
    /// Forward progress/log deltas; on terminal records mark the task.
    void processJobRecord( long taskId, const sicnu::jobs::JobRecord &record );
public:
    static Json::Value variantMapToJsonParams(const QVariantMap& params);
private:
    ProviderResourceProfile resolveResourceProfile( const QString &algorithmId ) const;
    unsigned int defaultLimitForProfile( ProviderResourceProfile profile ) const;
    unsigned int limitForProfileLocked( ProviderResourceProfile profile ) const;

    struct PendingLaunch {
        long taskId = -1;
        /// Captured at staging (review P1 fix): the flush thread runs outside
        /// m_mutex and must not touch m_tasks (e.g. for trace labels).
        QString algorithmId;
        sicnu::jobs::JobRequest request;
        JobExecutor executor;
        bool hasExecutor = false;
        CancelHook onCancel;
        /// Execution Plane 7.0: the executor runs the job in an isolated
        /// worker process (worker_execution_route); the shared pool must be
        /// started before this launch is submitted.
        bool isolated = false;
    };

    /// Fused-chain binding (Phase C): head task → member tasks. When the head
    /// completes, members are completed with the chain's tail payload; when
    /// the head fails/cancels, members are canceled by the standard upstream
    /// cascade (they are DAG children of the head).
    struct FusedChainBinding {
        QList<long> memberTaskIds;
    };

    struct PendingLog {
        long taskId = -1;
        QString message;
    };

    mutable QMutex m_mutex;
    mutable QWaitCondition m_waitCondition;
    std::atomic<bool> m_isShuttingDown{false};
    QMap<long, AlgorithmTaskInfo> m_tasks;
    QMap<long, PipelineExecutionInfo> m_pipelines;
    QList<PendingLaunch> m_pendingLaunches;
    QList<AlgorithmTaskInfo> m_pendingTaskAdded;
    QList<AlgorithmTaskInfo> m_pendingTaskUpdated;
    QList<PendingLog> m_pendingLogs;
    QMap<std::string, long> m_taskByJobId; ///< jobId → taskId, listener dispatch (ADR 0051)
    /// Jobs retired by an auto-retry: late/duplicate engine records (including
    /// clientTag recovery) for these ids must never reach the resurrected task.
    QSet<QString> m_retiredJobIds;
    /// Terminal failures deferred out of processNextQueuedTasks (which runs
    /// under m_mutex and cannot call markTaskFailed, a re-locking public API).
    /// Drained by flushPendingLaunches() outside the scheduler lock.
    QList<QPair<long, QString>> m_deferredTaskFailures;
    QMap<long, FusedChainBinding> m_fusedChains; ///< head taskId → members (Phase C)
    QMap<long, std::size_t> m_forwardedLogCounts; ///< per-task log dedup key: count of ABSOLUTE engine log lines already forwarded (delta offsets and cumulative droppedLogLines+size share this space)
    QMap<long, double> m_lastForwardedProgress; ///< per-task progress dedup
    QMap<long, QMap<long, TaskCompletionCallback>> m_completionCallbacks; ///< per-task terminal callbacks
    /// Per-task cached RAM estimate (#702): the registry-backed resolver runs
    /// a locked registry lookup; an algorithm's estimate is immutable for the
    /// task's lifetime, so resolve once per task instead of on every
    /// scheduling pass. Invalidated by shutdownForTests/setEstimateResolver.
    mutable QMap<long, unsigned int> m_estimateMbCache;
    long m_nextCompletionToken = 1;
    QMap<ProviderResourceProfile, unsigned int> m_profileLimits; ///< empty entry → use defaultLimitForProfile
    unsigned int m_globalConcurrencyLimit = 0; ///< 0 → follow JobEngine::maxWorkers() (min 2) each pass
    long m_nextTaskId = 1;
    long m_nextPipelineId = 1;
    ResourceMonitor m_resourceMonitor;
    TaskResourceBudget m_resourceBudget;
    /// Execution Plane 7.0: multi-dimension admission over the ACTIVE set
    /// (temp disk / VRAM absolute dims; RAM stays on m_resourceBudget).
    /// Caps default to 0 = gate off, so master behavior is unchanged.
    TaskResourceBudget2 m_budget2;
    unsigned int m_ioHeavyLimit = 0;
    /// Bounded transient auto-retry cap (0..3; default 1, env-overridable).
    int m_maxAutoRetries = 1;
    /// Per-task declared admission dimensions (descriptor-derived, resolved
    /// once per task like the RAM estimate cache). Weight dims are 0..100
    /// relative loads; a dimension of 0 means "does not gate on this
    /// resource" (TaskResourceBudget2 contract).
    struct AdmissionDims
    {
        unsigned int tempDiskMb = 0;
        unsigned int vramMb = 0;
        unsigned int cpuThreads = 0;
        unsigned int diskReadWeight = 0;
        unsigned int diskWriteWeight = 0;
        unsigned int networkWeight = 0;
        bool ioHeavy = false;
        /// Copy the six declared dimensions into a budget2 request shell —
        /// latencyClass / priority / submitStamp stay caller-owned (the
        /// admission pass fills task state, the snapshot fills the lane).
        sicnu::ResourceRequest toResourceRequest() const;
    };
    mutable QMap<long, AdmissionDims> m_admissionDimsCache;
    /// Descriptor-backed admission dimensions for @a task (cached; a
    /// descriptor failure yields all-zero dims = no gating).
    AdmissionDims admissionDimsLocked( const AlgorithmTaskInfo &task ) const;
    /// 12.0: lock-free descriptor warm — adapter lookup + execution dims +
    /// ioHeavy (+ optional display name) for the warm paths (enqueueTask /
    /// submitPipeline / snapshot). All-zero dims on any failure.
    static AdmissionDims descriptorDimsForAlgorithm( const QString &algorithmId,
                                                     QString *displayNameOut = nullptr );
    /// Resolver + conservative class fallback, mirroring
    /// TaskResourceBudget::resolve without touching m_resourceBudget
    /// unlocked (residual #1097). 0 on failure/unknown.
    static unsigned int estimateMbForAlgorithm( const TaskEstimateResolver &resolver,
                                                const QString &algorithmId );
    /// Shared descriptor agentMetadata.execution parser for the warm paths.
    static AdmissionDims parseAdmissionDims( const Json::Value &execution );
    /// Per-algorithm cached RAM estimate for paths with NO per-task id
    /// (admissionSnapshot's candidate, resolveEstimateMb): the registry-backed
    /// resolver parses descriptor JSON, so without this cache every admission
    /// snapshot re-parsed it under m_mutex. Same assumption as the per-task
    /// caches above — an algorithm's estimate is immutable unless the resolver
    /// is replaced (cleared there and in shutdownForTests).
    mutable QMap<std::string, unsigned int> m_resolveMbCache;
    /// Cache-backed TaskResourceBudget::resolve for @p algorithmId.
    /// m_mutex held.
    unsigned int estimateMbForAlgorithmLocked( const std::string &algorithmId ) const;

    // --- 8.0 WP-A: incremental admission bookkeeping --------------------------
    // The admission pass used to rescan the WHOLE task map (active counters,
    // parent-satisfied collection, full re-sort) plus re-apply placeholder
    // substitution for every eligible candidate on every call — O(n²) over a
    // drain (10k short jobs ≈ 83s in Debug). The structures below keep the
    // same launch semantics (priority order, fairness, never-starve, resource
    // gates, cancellation) with incremental maintenance instead.
    //
    /// Active-set membership: statuses that hold an engine/QgsTask slot and
    /// consume admission dimensions.
    static bool isActiveStatus( TaskStatus status );
    /// Incremental active-set counters. Derived ONLY through
    /// setTaskStatusLocked; every status write outside enqueue() must go
    /// through it or the admission gates run on stale sums.
    struct ActiveCounters
    {
        unsigned int total = 0;
        unsigned int ramMb = 0;
        unsigned int isolated = 0;
        unsigned int ioHeavy = 0;
        /// 9.0 M0 (#862): active tasks carrying the worker-originated
        /// transient allowance. Maintained by setTaskStatusLocked like the
        /// other sums; bounded by kMaxTransientChildren at admission.
        unsigned int transientChildren = 0;
        QMap<ProviderResourceProfile, unsigned int> byProfile;
        sicnu::ResourceUsage usage2;
    };
    ActiveCounters m_active;
    /// The one status-transition seam (m_mutex held): updates m_active by
    /// comparing active-set membership before/after, and maintains the
    /// manual-queued tracking used by the legacy placeholder pass.
    void setTaskStatusLocked( AlgorithmTaskInfo &task, TaskStatus newStatus );
    /// Removes every derived-structure trace of @p taskId (task pruned or
    /// everything reset). m_mutex held.
    void forgetDerivedTaskStateLocked( long taskId );
    /// Drops estimate/dims cache entries for NON-active tasks only — active
    /// tasks' charged values must stay stable for the leave transition.
    /// m_mutex held.
    void purgeAdmissionCachesForIdleTasksLocked();

    /// Parent → children index for O(children) promotion on completion (the
    /// cancel/failure cascade keeps its own O(V+E) traversal: terminal cascades
    /// are user-paced and rare). Registration happens at enqueue; edges of a
    /// pruned parent are dropped with the task.
    QMultiHash<long, long> m_children;
    /// 9.0 M1: ownership edges (ownerTaskId → child taskId), registered at
    /// submit when the submission came from a worker running a tracked task.
    /// Drives the join rule (I9: owner terminal ⇒ owned child terminal) and
    /// cancellation propagation (cancel owner ⇒ cancel owned, transitively).
    QMultiHash<long, long> m_ownedChildren;
    /// Owned children staged for terminal-cancel by setTaskStatusLocked
    /// (m_mutex held, no engine calls in-lock). Drained by
    /// flushOwnedCancels() outside the lock (flushPendingSignals calls it).
    QList<long> m_pendingOwnedCancels;
    /// 9.0 M0 (#862): bound on concurrently ACTIVE worker-originated tasks.
    /// Mirrors JobEngine's #798 kMaxTransientWorkers: a worker-originated
    /// child bypasses the global/profile slot gates (its submitter's slot
    /// cannot be freed until it runs), so the bypass must be bounded.
    static constexpr unsigned int kMaxTransientChildren = 8;
    /// Per-task count of parents that are present in the map and NOT
    /// Completed (a missing parent counts as satisfied — the eligibility rule).
    /// A child becomes launch-ready when this reaches 0.
    QMap<long, int> m_incompleteParentCount;
    void registerParentLinksLocked( const AlgorithmTaskInfo &task );
    /// Decrements the children's incomplete-parent counters and pushes the
    /// newly-ready ones onto the candidate heap. m_mutex held.
    void promoteChildrenOfLocked( long parentTaskId );

    /// Launch-ready candidate heap. Key (priority, epoch, taskId, serial) —
    /// PRIORITY-MAJOR (review P1 fix): the old full sort launched a
    /// previously-blocked HIGH-priority candidate the moment its gate opened,
    /// ahead of lower-priority fresh work; an epoch-major key would starve it
    /// behind a steady low-priority arrival stream. The corrected order:
    ///   priority  — strict, exactly the old full sort's primary key;
    ///   epoch     — within one priority: 0 = never admitted-blocked (the old
    ///               (priority, taskId) order among them); > 0 = the pass
    ///               number when last held by a per-candidate gate, rotating
    ///               FIFO across passes (never-starve among same-priority
    ///               blocked candidates);
    ///   serial    — lazily invalidates superseded entries (dispatch, cancel,
    ///               retry, re-promotion) without erase-on-cancel.
    struct ReadyEntry
    {
        unsigned long long epoch = 0;
        int priority = 1;
        int latencyRank = 1; ///< 0 = Interactive, 1 = Background, 2 = Batch (R7 FM-6)
        long taskId = 0;
        unsigned long long serial = 0;
    };
    struct ReadyEntryGreater
    {
        bool operator()( const ReadyEntry &a, const ReadyEntry &b ) const
        {
            if ( a.priority != b.priority ) return a.priority > b.priority;
            if ( a.latencyRank != b.latencyRank ) return a.latencyRank > b.latencyRank;
            if ( a.epoch != b.epoch ) return a.epoch > b.epoch;
            if ( a.taskId != b.taskId ) return a.taskId > b.taskId;
            return a.serial > b.serial;
        }
    };
    std::priority_queue<ReadyEntry, std::vector<ReadyEntry>, ReadyEntryGreater> m_readyHeap;
    QMap<long, unsigned long long> m_readySerial; ///< taskId → current valid heap serial
    unsigned long long m_nextReadySerial = 1;
    unsigned long long m_admissionPass = 0;
    /// Per-pass bound on examined candidates: keeps a pass O(bound·log n) even
    /// when every candidate is held by a per-candidate gate. Blocked
    /// candidates rotate FIFO across passes, so the cap never strands work.
    static constexpr unsigned int kAdmissionScanFloor = 32;

    /// 12.0 D3: live (non-terminal) task count for the pending bound.
    /// Incremented on task insertion, decremented on the terminal transition
    /// inside setTaskStatusLocked (the single transition seam), reset by
    /// shutdownForTests. clearCompletedTasks only removes terminal tasks, so
    /// it never touches the count.
    unsigned int m_liveTaskCount = 0;
    /// 12.0 D1: aging promotion interval (0 = off). Set from
    /// SICNU_TASK_AGING_MS (default 5000) in resetResourceProfileLimits.
    unsigned int m_agingIntervalMs = 5000;
    std::chrono::steady_clock::time_point m_lastAgingSweepStamp;
    /// 12.0 D3: pending bound (0 = unbounded). SICNU_TASK_MAX_PENDING, else 4096.
    unsigned int m_maxPendingTasks = 4096;
    /// 12.0 D4: cancel watchdog timeout (0 = off).
    /// SICNU_TASK_CANCEL_TIMEOUT_MS, else 30000.
    unsigned int m_cancelWatchdogMs = 30000;
    /// Count of Cancelling tasks with an armed deadline — enforceCancelDeadlines
    /// early-outs on 0 so opportunistic calls cost one comparison.
    unsigned int m_armedCancelDeadlines = 0;
    /// #1159: the armed-deadline INDEX — enforceCancelDeadlines scans only
    /// these ids (transitions into/out of Cancelling keep it in sync with
    /// the counter above), so the 25 ms watchdog tick and every onJobRecord
    /// stay O(armed), never O(total tasks ever created).
    QSet<long> m_armedCancelTaskIds;
    /// 12.0 D4 watchdog thread. Lock discipline: watchdogMain alternates
    /// m_watchdogMutex (cv wait) and m_mutex (enforce) — never holds one while
    /// acquiring the other, and scheduler code never touches m_watchdogMutex,
    /// so the two lock domains cannot deadlock. stopWatchdog takes the thread
    /// object under m_mutex (atomic against ensureWatchdogStartedLocked's
    /// check+spawn) and joins it WITHOUT m_mutex (the thread needs it to
    /// finish its enforce pass).
    std::thread m_watchdogThread;
    std::atomic<bool> m_watchdogStop{ false };
    std::mutex m_watchdogMutex;
    std::condition_variable m_watchdogCv;

    /// True when @p task may be staged for launch by the admission pass
    /// (launch-candidate predicate). m_mutex held.
    bool isLaunchCandidateLocked( const AlgorithmTaskInfo &task ) const;
    /// True when every parent of @p task is Completed or absent.
    bool parentsSatisfiedLocked( const AlgorithmTaskInfo &task ) const;
    /// Stamps a fresh serial and pushes the candidate (no-op when the task is
    /// not a launch candidate). m_mutex held.
    void pushReadyCandidateLocked( long taskId );
    /// Invalidates the task's heap entries (lazy deletion on next pop).
    void dropReadyCandidateLocked( long taskId );

    /// 12.0 D1: aging sweep at the head of every admission pass — recomputes
    /// each live candidate's effective priority (agedPriority over the
    /// enqueue stamp) and re-pushes improvers with fresh serials; stale heap
    /// entries die lazily on pop. Bounded by the ready-candidate count.
    /// m_mutex held; a no-op when m_agingIntervalMs == 0.
    void applyAgingSweepLocked();
    /// The task's effective heap priority at @a now: base priority promoted
    /// by one level per m_agingIntervalMs of queue wait (floor 0). m_mutex held.
    int effectivePriorityLocked( const AlgorithmTaskInfo &task,
                                 std::chrono::steady_clock::time_point now ) const;
    /// Workload lane from the submission source tag (D2): UI/dialog/agent/
    /// panel surfaces map to Interactive, workflow/pipeline machinery to
    /// Background, prefetch/batch-dialog to Batch. Static — no scheduler state.
    static LatencyClass latencyClassForSource( const QString &source );

    /// 12.0 D4: finalize Cancelling tasks whose cancelDeadline has passed
    /// (the worker vanished without a terminal record). Takes and releases
    /// m_mutex internally; safe to call from any thread. Called by the
    /// watchdog thread (25 ms tick) and opportunistically at the top of
    /// onJobRecord (early-out when nothing is armed).
    void enforceCancelDeadlines();
    /// Lazily starts the watchdog thread on the first armed deadline.
    /// m_mutex held (thread creation itself takes no scheduler locks).
    void ensureWatchdogStartedLocked();
    /// Signals + joins the watchdog thread. Must be called WITHOUT m_mutex
    /// (the thread needs it to make progress before exiting).
    void stopWatchdog();
    void watchdogMain();

    /// Non-autoDispatch (manual/QgsTask) queued tasks with satisfied parents:
    /// legacy behavior applies placeholder substitution to them on every
    /// admission pass (they never stage a launch). Kept OUT of the launch
    /// heap; this list is user-paced and small.
    QList<long> m_manualQueued;
    /// Transient auto-retry decision for markTaskFailed (m_mutex held): the
    /// error class is transient AND the task's retry budget is not exhausted.
    bool shouldAutoRetryLocked( const AlgorithmTaskInfo &task, const QString &error ) const;
    /// Installs the registry-backed estimate resolver (idempotent). Called once
    /// from the constructor; re-installed if a test clears it via {}.
    void installDefaultEstimateResolver();
    /// Per-task resolved estimate: the task's override when set, else the
    /// budget resolver (registry estimate + conservative class fallback).
    unsigned int taskEstimateMbLocked( const AlgorithmTaskInfo &task ) const;

    // NOTE: the Workflow Engine 2.0 run aggregate lives in
    // WorkflowRunCoordinator (single source of truth for lifecycle state,
    // checkpoints and per-step fingerprints); the never-implemented TaskCenter
    // mirror declarations from the #708 draft were removed (#697).

    // --- Revision-aware execution cache (#667, #726; ADR 0123) ----------------
    /// Resolves a placeholder reference to its upstream producer's DECLARED
    /// output path at submission time (the actual dispatch-time substitution
    /// resolves from the producer's result payload; the dispatch verification
    /// below fails closed when the two ever diverge). The producer task id is
    /// reported for chained identity; -1 when the reference does not address
    /// a known upstream producer.
    struct UpstreamResolution
    {
        long producerTaskId = -1;
        QString declaredOutputPath;
    };
    using UpstreamResolver = std::function<UpstreamResolution( const sicnu::workflow::PlaceholderRef &ref,
                                                              const QString &paramKey )>;

    /// Submission fingerprint snapshotted UP TO input-identity resolution:
    /// in-memory gates and statically-resolved parameters are prepared
    /// under m_mutex. Operator construction / schema hashing and the
    /// input-identity collector (which can reach the installed
    /// remote-identity resolver, a BLOCKING network probe) run later in
    /// commitSubmissionFingerprint with NO scheduler mutex held
    /// (review P1: never consult the registry or resolver under m_mutex).
    struct PendingSubmissionFingerprint
    {
        long taskId = -1;
        /// Guarded like TaskCenter::m_catalog (#1454-5): the commit phase
        /// runs lock-free on the submitting thread, possibly after the host
        /// dropped its DataManager.
        QPointer<sicnu::data::DataManager> catalog;
        QString algorithmId;
        QString implementationHash;            // schema + contract + platform version hex
        QJsonObject hashedParams;              // output-vocabulary keys excluded (identity)
        QVariantMap resolvedAll;               // full statically-resolved map (dispatch verification)
        QVariantMap parameterMap;              // task parameter map at prepare time (staleness gate)
        /// One placeholder occurrence: several producers may feed the SAME
        /// parameter key (a list/array of upstream outputs). A QMap keyed by
        /// param name silently kept only the last one.
        struct ChainedProducerRef
        {
            QString paramKey;
            long producerTaskId = -1;
            QString declaredOutputPath;
        };
        QVector<ChainedProducerRef> chainedProducers;
        QStringList chainedKeys;               // chained param keys (excluded from the input scan)
    };

    /// One chained in-pipeline producer edge: the consuming parameter key,
    /// the producer's declared output path (statted into the consumer's cache
    /// entry so a corrupted intermediate invalidates it), and the producer
    /// task (whose stamped payload fingerprint re-verifies the edge at
    /// dispatch).
    struct ChainedEdge
    {
        QString paramKey;
        QString producerPath;
        QString producerFingerprintHex; // what this consumer's identity was keyed on
        long producerTaskId = -1;
    };

    /// Snapshot consumed from the fingerprint maps at Completed, to be
    /// stored AFTER m_mutex drops (QFileInfo + ExecutionResultCache::storeExecution
    /// are filesystem / optional artifact-pool copy).
    struct ExecutionStoreRequest
    {
        long taskId = -1;
        sicnu::data::ExecutionFingerprint fingerprint;
        QString declaredOutputPath;
        Json::Value resultPayload;
        QVector<ChainedEdge> edges;
        QMap<QString, qint64> registeredInputSizes;
        QMap<QString, qint64> registeredInputMsecs;
    };

    /// Prepares the SUBMISSION-TIME execution fingerprint for @a taskId
    /// (#726): the params are statically placeholder-resolved via @a
    /// resolver, destination keys are excluded from the hashed parameters
    /// by KEY (platform output vocabulary, never string-value equality),
    /// and the result is returned as a pending record. nullopt when the
    /// task records NO fingerprint (cache disabled, missing catalog,
    /// off-affinity submitting thread, unknown task — conservative
    /// uncacheable). Does NOT construct the operator or hash its schema:
    /// that work runs in commitSubmissionFingerprint outside m_mutex.
    /// Must be called with m_mutex held, once per task at enqueue/submit
    /// time, so downstream steps admitted on JobEngine worker threads
    /// never need the catalog. Finish the record with
    /// commitSubmissionFingerprint, OUTSIDE m_mutex, before the first
    /// admission pass that can dispatch the task.
    std::optional<PendingSubmissionFingerprint>
    prepareSubmissionFingerprintLocked( long taskId, const UpstreamResolver &resolver,
                                        const QJsonObject &extraHashedParams = QJsonObject() );

    /// Commits a pending submission fingerprint: constructs the operator
    /// and hashes its schema (determinism gate), then resolves every
    /// input's identity (may invoke the installed remote-identity resolver
    /// — BLOCKING network I/O) WITHOUT m_mutex — admission, progress and
    /// cancel stay live throughout — then re-acquires the mutex only for
    /// the pure in-memory record. The record phase re-validates the
    /// snapshot (cache still enabled, task alive, parameters unchanged,
    /// every chained producer fingerprint recorded); any divergence drops
    /// the fingerprint (conservative miss — dispatch verification would
    /// fail closed identically). Call pending records in submission
    /// (topological) order so a producer's fingerprint is already recorded
    /// when its consumer commits.
    void commitSubmissionFingerprint( PendingSubmissionFingerprint pending );

    /// Dispatch-time verification (#726): the stored fingerprint was computed
    /// over statically-resolved parameters; once the real placeholder
    /// substitution has run, any divergence between the two means the
    /// fingerprint does not describe what will actually execute ⇒ drop it
    /// (conservative miss). Cheap QVariantMap comparison — no catalog access,
    /// safe on worker threads. Must be called with m_mutex held, after
    /// applyPlaceholdersForTask.
    void verifyDispatchFingerprintLocked( long taskId );
    /// Serves a task from the execution cache when a prior identical
    /// execution produced a still-valid result. Materializes the cached
    /// artifacts transactionally (temp copy + atomic rename) onto this run's
    /// declared output path(s) and restores the producing run's full result
    /// payload (multi-output shapes included). Called WITHOUT m_mutex
    /// (file copies, terminal transition). True when served; every failure
    /// mode falls through to a real execution.
    bool serveFromExecutionCache( long taskId, const sicnu::data::ExecutionFingerprint &fp );
    /// Must be called with m_mutex held. Consumes the task's submission-time
    /// fingerprint maps (if any) and returns the snapshot needed to record
    /// the execution result after the lock drops. nullopt when there is
    /// nothing to store (no fingerprint, missing task, empty declared output).
    std::optional<ExecutionStoreRequest> takeExecutionStoreRequestLocked( long taskId );
    /// Records the execution result in the process cache: declared output,
    /// produced artifacts (existing files referenced by the stamped result
    /// payload) and the payload itself, each artifact stat'ed so a later
    /// lookup can refuse a replaced file. Called WITHOUT m_mutex (QFileInfo
    /// + optional artifact-pool copy). Drops the store if the task is gone
    /// or no longer Completed when the record would be written.
    void storeExecutionResult( ExecutionStoreRequest request );

    /// Catalog seam (#1454-5): guarded so a host that destroys its
    /// DataManager without TaskCenter::shutdown()/setCatalog(nullptr) cannot
    /// leave a dangling pointer behind — QPointer auto-nulls on completed
    /// QObject destruction and setCatalog() additionally wires the
    /// destroyed() signal. Residual window (documented): calls racing INTO
    /// the DataManager destructor body are the host's destruction-order
    /// contract, not this seam's.
    QPointer<sicnu::data::DataManager> m_catalog;
    /// The destroyed() guard connection for m_catalog. Held as a handle (not
    /// re-derived from m_catalog) because shutdown() nulls the pointer while
    /// the connection must stay severable: a stale catalog destroyed after a
    /// shutdown() + setCatalog(B) would otherwise clear the NEW seam (R9
    /// review P1). DirectConnection, so the clearing lambda runs ON the
    /// destroying thread — callers must therefore never destroy a
    /// DataManager while holding m_mutex (TaskCenter never owns one, and
    /// every catalog-touching callback runs outside the lock).
    QMetaObject::Connection m_catalogGuard;
    /// Submission-time fingerprints (dispatch order → completion store).
    /// Entries are removed on every terminal transition and on clear/reset.
    QMap<long, sicnu::data::ExecutionFingerprint> m_taskFingerprints;
    /// The statically-resolved parameter snapshot each stored fingerprint was
    /// computed over (#726); dispatch-time verification compares it against
    /// the actually-substituted parameterMap and drops the fingerprint on
    /// divergence.
    QMap<long, QVariantMap> m_taskFingerprintParams;
    QMap<long, QVector<ChainedEdge>> m_taskChainedEdges;
    /// Registered (non-chained) input stat bindings captured at submission
    /// (issue #749): merged into the cache entry at store time so an
    /// out-of-band rewrite of a registered input invalidates it at lookup.
    QMap<long, QPair<QMap<QString, qint64>, QMap<QString, qint64>>> m_taskRegisteredInputStats;
};

} // namespace sicnu

Q_DECLARE_METATYPE(sicnu::AlgorithmTaskInfo)
