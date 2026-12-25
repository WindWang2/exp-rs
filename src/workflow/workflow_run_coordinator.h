// src/workflow/workflow_run_coordinator.h — production wiring for Workflow v2
//
// Bridges the TaskCenter in-memory pipeline execution (the seam every
// production surface uses: GUI panel, agent plans, MCP run_workflow, CLI)
// to the persistent Workflow Engine 2.0 aggregate: per-transition atomic
// checkpoints, crash recovery, resumable interrupted runs, and ArtifactGC
// on completion (#697 / #668 — the checkpoint/recovery/GC subsystem used
// to have zero production callers).
#pragma once

#include <QString>
#include <QStringList>

#include <atomic>
#include <condition_variable>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include <QObject>

#include "workflow_checkpoint.h"
#include "workflow_definition.h"
#include "workflow_run.h"
#include "workflow_run_lock.h"

namespace sicnu {

struct AlgorithmTaskInfo; // match task_center.h definition tag (MSVC mangles class/struct differently)

namespace workflow {

/// Orchestrates the lifecycle of one tracked pipeline run:
/// TaskCenter pipeline -> live WorkflowRun updates -> checkpoint -> GC.
class WorkflowRunCoordinator : public QObject {
    Q_OBJECT
  public:
    struct RecoveryReport
    {
        int interruptedRuns = 0;  // runs transitioned to Interrupted + re-saved
        int resumedPipelines = 0; // runs actually resubmitted (autoResume only)
        QStringList runIds;
        QStringList errors;
    };

    static WorkflowRunCoordinator &instance();

    /// Submit a pipeline through TaskCenter while tracking it as a persisted
    /// WorkflowRun: checkpoint saved before dispatch, every task transition is
    /// folded into the run and persisted atomically, and a completed run is
    /// swept by ArtifactGC. Returns the TaskCenter pipelineId (> 0), or -1.
    long startTrackedPipeline( const WorkflowDefinition &def, bool autoLoad = true );

    /// Same as startTrackedPipeline, but the created run carries an explicit
    /// lineage envelope (`resumeOf`) naming the run it resumes. The resume
    /// submission is a TEMPORARY run: the envelope is what lets checkpoint
    /// election group a crash-leftover ghost with its original regardless of
    /// the generated filename — and what keeps a user-named `*_resume` run
    /// from being mistaken for one (Track 13).
    long startTrackedPipeline( const WorkflowDefinition &def, bool autoLoad,
                               const std::string &resumeOf );

    /// JSON flavor (MCP run_workflow): parses the pipeline JSON with the same
    /// rules as TaskCenter::submitPipelineJson and tracks it. -1 on a parse
    /// error (the caller reports the expected shape).
    long startTrackedPipelineJson( const std::string &jsonPipeline, bool autoLoad = true );

    /// Parses client-supplied workflow JSON with the ONE bounded reader both
    /// the tracked-pipeline submit path and the MCP run_workflow structural
    /// gate must use (stackLimit 64, #1154): a depth bomb throws
    /// Json::Exception instead of returning false, so the catch maps it to
    /// "not parsed". Shared so the two call sites can never drift into
    /// different dialects or bounds — the structural gate must only reject
    /// what the submit path would reject anyway.
    static bool parseBoundedWorkflowJson( const std::string &jsonText, Json::Value *root );

    /// Startup recovery (#697): mark non-terminal runs Interrupted (steps
    /// stuck Running/Cancelling reset to Pending) and optionally resubmit the
    /// remaining work. With @a autoResume false the runs stay resumable via
    /// resumeRun — nothing is silently re-executed.
    RecoveryReport recoverAtStartup( bool autoResume = false );

    /// Resume an Interrupted/Failed/Canceled run: steps whose recorded output
    /// still exists on disk are NOT re-executed — their outputs are resolved
    /// into the remaining steps' placeholder parameters ($stepId.port), a new
    /// tracked pipeline is submitted for the rest. Returns its pipelineId or
    /// -1 (@a error explains why). @p surface carries the resubmitted steps'
    /// run-history provenance (closed vocabulary {gui, cli, mcp, pi}); empty
    /// keeps the machinery fallback — pure provenance, never scheduling.
    long resumeRun( const std::string &runId, QString *error = nullptr,
                    const std::string &surface = {} );

    /// Cancel a tracked run's pipeline (delegates to TaskCenter::cancelPipeline;
    /// the run state rolls up from the step outcomes).
    bool cancelRun( long pipelineId );

    /// Snapshot of the run tracked for @a pipelineId (null when untracked).
    /// WorkflowRun is mutex-guarded and non-copyable, so the shared run is
    /// handed out directly; its internal locking keeps concurrent reads safe.
    std::shared_ptr<WorkflowRun> runForPipeline( long pipelineId ) const;

    /// R25-C read-only diagnostic lookup for a caller holding only a run id:
    /// after a restart the in-memory pipeline map is gone, but the run's
    /// checkpoint outlives the process. Prefers this process's tracked run;
    /// otherwise loads the checkpoint read-only — checkpoints are saved
    /// atomically, so the snapshot is consistent though possibly stale
    /// while a live owner keeps writing. Null when neither exists. Never
    /// takes the run lock and never mutates state: this is an OBSERVATION,
    /// not recovery — resumeRun keeps its own ownership-reconcile
    /// semantics, and a stale active checkpoint state must not be treated
    /// as resumable without resumeRun's live-owner check.
    std::shared_ptr<WorkflowRun> runForRunIdReadOnly( const std::string &runId );

    /// True when a checkpoint file exists for @p runId right now. Read-only
    /// existence probe (no load, no lock): callers reporting resumability
    /// distinguish "tracked in memory" from "survives a process crash".
    bool hasCheckpointFor( const std::string &runId ) const;

    /// Current TaskCenter pipeline id tracked for @a runId (-1 when none).
    long pipelineIdForRun( const std::string &runId ) const;

    /// All runs tracked by this process (live + terminal).
    std::vector<std::shared_ptr<WorkflowRun>> runs() const;

    /// 9.0 M7: run-level diagnostic dump — run state, per-step plan statuses,
    /// pipeline mapping, ownership lock and resuming flag — so a stuck or
    /// ghost-suspect run is explainable from evidence (pairs with
    /// TaskCenter::explainDump for the scheduling side).
    QString explainRun( long pipelineId ) const;
    /// Diagnostic dump covering coordinator-level queues and maps.
    QString explainDump() const;

    /// Checkpoint directory override (tests); empty restores the default
    /// ($SICNU_CHECKPOINT_DIR when set, else ~/.rs_studio/checkpoints, see
    /// WorkflowCheckpointManager::defaultCheckpointDirectory). An explicit
    /// override wins over the env var for this process.
    void setCheckpointDirectory( const QString &directory );
    QString checkpointDirectory() const;
    /// Test-only: the next persistRun sleeps this many milliseconds AFTER
    /// dropping m_mutex (one-shot). Used to bound concurrent runForPipeline /
    /// resumeRun of a different run against a delayed checkpoint write.
    void setCheckpointIoDelayForTests( int milliseconds );
    /// Test-only: the next resumeRunImpl sleeps this many milliseconds BEFORE
    /// loadCheckpoint (one-shot), still with no m_mutex held. Bounds concurrent
    /// runs()/runForPipeline of a different run against a delayed resume load.
    void setCheckpointLoadDelayForTests( int milliseconds );
    /// Calls beforeHandover after submission and before replacing the temporary run.
    long resumeRunForTests( const std::string &runId, QString *error,
                            const std::function<void( long )> &beforeHandover );

    /// Blocks caller until all in-flight background persistRun executions complete
    /// and m_checkpointIoMutex is unlocked.
    void drainPersists();

    /// Test teardown helper: disconnects from TaskCenter, drains all in-flight persists
    /// and queued notifications, and resets internal coordinator maps and sequence trackers.
    void shutdownForTests();

  private:
    /// Resume body. Every exit drains pending notifications outside m_mutex.
    long resumeRunImpl( const std::string &runId, QString *error,
                        const std::function<void( long )> &beforeHandover = {},
                        const std::string &surface = {} );

  public:
    /// Emitted on tracked-run lifecycle transitions — Running when a tracked
    /// pipeline starts, the real terminal state (Completed/Failed/Canceled)
    /// at finalize, and Interrupted when crash recovery reconciles the run.
    /// Mirrored after every persisted transition so terminal/Interrupted
    /// entries carry truthful started/finished ms (issue #754).
    /// Governance (WorkspaceService::recordRun) subscribes so the runs index
    /// reflects what actually happened instead of fabricating states.
    /// Lifecycle-safe eventing 9.0 (#860): emitted ONLY from
    /// drainRunNotifications, never under m_mutex — a slot may safely call
    /// back into the coordinator synchronously from any thread.
    //  (Fresh-build repair: churn on master had declared this signal three
    //  times across three signals: sections — moc emitted one body per
    //  declaration and the translation unit failed with C2084.)
  signals:
    void runStateChanged( const QString &runId, const QString &workflowId,
                          const QString &state, qint64 startedMs, qint64 finishedMs );

  private slots:
    void onTaskUpdated( const sicnu::AlgorithmTaskInfo &info );

  private:
    void foldTaskSnapshot( const sicnu::AlgorithmTaskInfo &info, bool persistUpdate );
    WorkflowRunCoordinator();
    ~WorkflowRunCoordinator() override;
    WorkflowRunCoordinator( const WorkflowRunCoordinator & ) = delete;
    WorkflowRunCoordinator &operator=( const WorkflowRunCoordinator & ) = delete;

    /// Queues a runStateChanged notification for @p run's current state.
    /// Requires m_mutex held. NOTHING is emitted here: state mutation and
    /// observer notification are strictly separated (#860) — the old
    /// emit-under-lock let a same-thread observer slot that queried any
    /// coordinator method self-deadlock on the non-recursive m_mutex, and
    /// exposed every transition to lock-order inversion. The queued payload
    /// is drained lock-free by drainRunNotifications().
    /// Falls back to the run's creation stamp when @a startedMs <= 0
    /// (issue #754).
    void queueRunStateNotificationLocked( const WorkflowRun &run,
                                          qint64 startedMs, qint64 finishedMs );
    /// Emits every queued runStateChanged OUTSIDE m_mutex, in FIFO order.
    /// Reentrancy-safe: the queue is swapped out under the lock first, so a
    /// slot that synchronously re-enters the coordinator (and drains again)
    /// can only ever swap an empty queue. Returns without emitting anything
    /// when the queue is empty (one locked size check).
    void drainRunNotifications();
    /// Snapshot of a checkpoint write (and optional completed-run GC/archive)
    /// captured under m_mutex. Disk happens in persistRun with NO coordinator
    /// mutex held; @a seq is last-writer-wins against later folds of the same
    /// runId.
    struct PersistRequest
    {
        std::shared_ptr<WorkflowRun> run;
        QString directory;
        std::string runId;
        quint64 seq = 0;
        bool terminalPersist = false;
    };
    /// Must be called with m_mutex held. Copies directory + seq; does not
    /// serialize JSON or touch disk.
    PersistRequest capturePersistLocked( const std::shared_ptr<WorkflowRun> &run,
                                         bool terminalPersist = false );
    /// saveCheckpoint (+ optional ArtifactGC / archive) with NO m_mutex.
    /// Last-writer-wins: a request whose seq is behind the run's latest
    /// issued seq is dropped unless it is a terminal-state persist.
    void persistRun( PersistRequest request );
    /// Terminal roll-up (state + notification). Called with m_mutex held when
    /// the last step of a tracked run went terminal. Checkpoint IO, ArtifactGC
    /// and archive run AFTER the lock drops via persistRun (issue #931) — and
    /// so does the ownership release: the run lock stays held until the
    /// terminal checkpoint is durable (releaseRunOwnership), otherwise a
    /// concurrent resumeRun of the just-finalized run loads the still-stale
    /// non-terminal checkpoint and re-executes a finished lineage.
    void finalizeRunLocked( long pipelineId, WorkflowRun &run );
    /// Drops the ownership record for @p runId (run-lock shared_ptr + reverse
    /// pipeline map entry). Must be called WITHOUT m_mutex held, and only
    /// AFTER the run's terminal checkpoint has been persisted — this is the
    /// atomic ownership handover point for the next resume/recovery owner.
    void releaseRunOwnership( const std::string &runId );
    void noteTerminalSaveOutcome( const std::string &runId, bool durable );
    bool terminalSaveRetentionActive( const std::string &runId );
    /// True when THIS process still holds @p runId's run lock AND the tracked
    /// run has already reached a terminal state — by construction the
    /// finalize window (state flipped under m_mutex; the lock is dropped by
    /// releaseRunOwnership only after the terminal checkpoint is durable).
    /// A live run holding its lock is NOT in flight; neither is an
    /// untracked runId (a holder in another process).
    bool finalizeInFlight( const std::string &runId ) const;
    /// m_mutex-free directory read for call paths that already hold it.
    QString checkpointDirectoryLocked() const;
    QString checkpointPathLocked( const std::string &runId ) const;
    QString checkpointPathFor( const std::string &runId ) const;

    mutable std::mutex m_mutex;
    // LOCK ORDER (9.0 review A-F8): flock(run lock) → m_mutex →
    // TaskCenter::instance()'s internal m_mutex (taken via
    // getPipelineInfo/getTaskInfo inside the fold and resume-swap blocks).
    // NEVER the reverse: TaskCenter must not call the coordinator while
    // holding its own mutex. TaskCenter signals reach onTaskUpdated via
    // DirectConnection only from TaskCenter's LOCK-FREE flush paths.
    WorkflowCheckpointManager m_checkpoints;
    QString m_checkpointDir; // empty → defaultCheckpointDirectory()
    std::map<long, std::shared_ptr<WorkflowRun>> m_runsByPipeline;
    std::map<std::string, long> m_pipelineByRunId;
    std::set<std::string> m_resuming; ///< concurrent resumeRun guard
    /// Cross-process run ownership (#727): one held lock per executing run,
    /// released at finalize / resume swap / submission failure.
    std::map<std::string, std::shared_ptr<WorkflowRunLock>> m_locksByRunId;
    bool m_connected = false;

    /// --- Lifecycle-Safe Eventing 9.0 (#860, M0/M4) -------------------------
    /// Queued run-state notifications: filled under m_mutex by
    /// queueRunStateNotificationLocked, drained outside it by
    /// drainRunNotifications(). @a seq is a process-wide monotonic order
    /// stamp assigned at enqueue time so observers (and traces) can detect
    /// the cross-thread drain interleaving where a later-queued event from
    /// another thread is emitted first.
    struct RunNotification
    {
      quint64 seq = 0;
      QString runId;
      QString workflowId;
      QString state;
      qint64 startedMs = 0;
      qint64 finishedMs = 0;
    };
    std::vector<RunNotification> m_pendingRunNotifications;
    quint64 m_nextNotifySeq = 1;

    /// --- Checkpoint IO off m_mutex (#931) ---------------------------------
    /// Issued persist seq per runId; a later fold's capture wins. Checkpoint
    /// writes themselves serialize on m_checkpointIoMutex so a stale writer
    /// cannot publish after a newer one.
    quint64 m_nextPersistSeq = 1;
    std::map<std::string, quint64> m_latestPersistSeq;
    std::mutex m_checkpointIoMutex;
    // A failed terminal save retains ownership until a later durable save.
    // Worker callbacks can finish during process teardown, so this state must
    // live as long as the coordinator. Its leaf mutex can be taken from both
    // checkpoint I/O and ownership bookkeeping.
    std::mutex m_terminalSaveRetentionMutex;
    std::set<std::string> m_terminalSaveRetentions;
    std::atomic<int> m_checkpointIoDelayMs{ 0 };
    std::atomic<int> m_checkpointLoadDelayMs{ 0 };
    std::atomic<int> m_inFlightPersists{ 0 };
    std::atomic<int> m_inFlightTerminalHandouts{ 0 };
    mutable std::condition_variable m_persistCv;
    mutable std::mutex m_persistCvMutex;
};

} // namespace workflow
} // namespace sicnu
