// JobEngine — process-local worker pool for RSOperator / pluggable jobs (Qt-free)
#pragma once

#include "job_types.h"

#include "operators/framework/rs_operator_context.h"

#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace sicnu::jobs {

/**
 * Process-local job scheduler.
 *
 * Default path: algorithmId → RSOperatorRegistry::create().
 * Pluggable path: registerExecutor(prefix, …) matches algorithmId by prefix
 * (longest-prefix wins when multiple register; first registered with matching
 * starts_with is used — prefer unique prefixes like "module:", "processing:").
 * Per-job path: submit(req, executor) runs a one-shot callable (e.g. GDAL lambda).
 *
 * Resolution order in runOperatorJob (ADR 0062):
 *   1. per-job executor (submit(req, executor, …))
 *   2. longest-matching prefix executor (registerExecutor)
 *   3. RSOperatorRegistry::create(algorithmId)   — native rs:/opencv: operators
 *   4. fallback executor (setFallbackExecutor)   — e.g. AtomicAlgorithmRegistry,
 *      so provider algorithms (gdal:/otb:/native:) become executable from jobs.
 *
 * Exclusive policy ("drain then exclusive"):
 * - When an exclusive job is queued, no new non-exclusive jobs are started
 *   so in-flight work can finish (drain).
 * - When the pool is idle, the exclusive job runs alone (m_exclusiveRunning);
 *   no other job starts until it finishes.
 * - Multiple exclusive jobs in the queue run one after another after drain.
 */
class JobEngine
{
  public:
    using Listener = std::function<void( const JobRecord & )>;

    /** Body for pluggable / one-shot jobs. May throw RSOperatorError or std::exception. */
    using JobExecutor = std::function<Json::Value( const JobRequest &req,
                                                   sicnu::operators::RSOperatorContext &ctx )>;

    /**
     * Optional: invoked when cancel() is requested while the job is Running.
     * Hooks are invoked WITHOUT the engine lock held, so they may re-enter
     * JobEngine (e.g. snapshot()) without deadlocking.
     */
    using CancelHook = std::function<void()>;

    static JobEngine &instance();

    /// Default pool size policy (#661): one worker per hardware core minus
    /// the core reserved for UI (ADR 0002), floored at kMinWorkers.
    /// hardware_concurrency() == 0 (unknown) degrades to kMinWorkers.
    static int defaultWorkerCount();
    /// Injectable core-count overload: the pure policy so tests can pin
    /// "cap 8 -> pool 7" without depending on the host.
    static int defaultWorkerCount( unsigned hardwareConcurrency );

    /// Lower bound for pool sizes: keeps a worker from starving the very
    /// pool it runs on and preserves the historical floor.
    static constexpr int kMinWorkers = 2;
    /// Upper bound for explicit overrides, guarding against misconfiguration
    /// while still honoring real workstation sizes.
    static constexpr int kMaxWorkersOverride = 64;

    /// Explicit override of the pool size. Honored as-is within
    /// [kMinWorkers, kMaxWorkersOverride]; values outside are clamped.
    void setMaxWorkers( int n );
    int maxWorkers() const;

    /**
     * Stop the worker pool. Safe to call multiple times.
     * STICKY in production: after shutdown() the engine is terminated —
     * submit() returns a Cancelled record and never respawns workers
     * (#684). Only shutdownForTests() resets the terminated state.
     *
     * Bounded (#1767 / RIO-8): shutdown first waits on the worker-loop counter
     * with a deadline (setShutdownJoinTimeoutMs). Workers stuck in a
     * non-cancellable operator (e.g. a GDAL/network read that never polls its
     * cancel flag) are DETACHED and ABANDONED when the deadline passes: they
     * keep unwinding against this immortal singleton and can never pick another
     * job (generation/stop gates). Returns the number of workers still running
     * at the deadline (0 = clean).
     *
     * Once the counter is zero, the retained handles are joined, so shutdown
     * also waits for each worker's lambda return, pthread exit and
     * thread-local destructors: the counter cannot see that epilogue, and it
     * used to run while the caller went on to tear the process down. Those
     * joins are outside the deadline — the epilogue normally takes
     * microseconds, but a thread-local destructor that blocks holds shutdown()
     * until it returns.
     */
    std::size_t shutdown();

    /// Deadline for shutdown()'s worker-loop wait in milliseconds (default
    /// 5000); the joins that follow a clean wait are not covered by it. Values
    /// <= 0 mean "return immediately after arming cancels". Tests shrink this
    /// to keep stuck-worker cases fast.
    void setShutdownJoinTimeoutMs( int ms );
    int shutdownJoinTimeoutMs() const;

    /** Submit RSOperator (or prefix-registered executor) job. */
    std::string submit( JobRequest req );

    /**
     * Submit a one-shot callable job (preferred for dialog GDAL lambdas and
     * module QgsTask bodies that cannot be pure RSOperators yet).
     * algorithmId should use a stable id for the job panel (e.g. "callable:gdal",
     * "module:classify:apply").
     */
    std::string submit( JobRequest req, JobExecutor executor, CancelHook onCancel = {} );

    /**
     * Submit with a CALLER-CHOSEN job id (#799). TaskCenter uses this to
     * register its task↔job mapping BEFORE the job exists, so a job that
     * completes instantly can never be mis-recorded as unknown and strand its
     * task in Dispatching. Returns @p jobId, or an empty string when the id is
     * already taken (the engine then owns nothing — no record is created).
     * The id must be unique across the engine's record retention window.
     */
    std::string submitWithId( JobRequest req, const std::string &jobId,
                              JobExecutor executor = {}, CancelHook onCancel = {} );

    /**
     * Synchronously wait for a job to reach a terminal state (Succeeded, Failed, Cancelled).
     * Deadlock prevention (#798): worker threads detect self-execution and reject
     * synchronous child waits, returning false immediately.
     */
    bool waitForJob( const std::string &jobId, int timeoutMs = -1 );

    /**
     * Returns true if the calling thread is an active JobEngine worker thread (#798).
     */
    static bool isWorkerThread();

    /**
     * Structured hierarchy 9.0 (M1): the id of the job this worker thread is
     * currently executing, or an empty string off-worker / between jobs.
     * TaskCenter resolves a worker-originated submission's OWNER task through
     * this id, giving sub-job submissions an explicit parent edge for join
     * and cancellation propagation (invariant I9).
     */
    static const std::string &currentJobId();

    /**
     * Register a prefix executor. algorithmId that starts with \a prefix uses
     * this executor instead of RSOperatorRegistry (unless a per-job executor
     * was supplied). Empty prefix is ignored.
     */
    void registerExecutor( const std::string &prefix, JobExecutor executor );

    /**
     * Remove all prefix executors (tests). Running jobs retain their copied
     * executors. Callers dropping state captured by those executors must first
     * call waitUntilIdleForTests() or shutdownForTests(); this method does not
     * stop or join workers.
     */
    void clearExecutors();

    /**
     * Install a catch-all fallback executor, tried after the prefix executor and
     * RSOperatorRegistry both miss (ADR 0062). Production wires this to
     * AtomicAlgorithmRegistry::findAdapter so provider algorithms (gdal:/otb:/
     * native:) that the Agent already sees in the exported tool catalog become
     * executable when submitted as jobs. Pass an empty function to clear.
     */
    void setFallbackExecutor( JobExecutor executor );

    /**
     * Cancel a job. For a Queued job the record is cancelled synchronously.
     * For a Running job this returns immediately after setting the cancel flag
     * and (if any) copying out the per-job CancelHook; the terminal state
     * arrives asynchronously via the listener / snapshot once the operator
     * observes cancellation and exits.
     */
    bool cancel( const std::string &jobId );
    std::optional<JobRecord> snapshot( const std::string &jobId ) const;
    std::vector<JobRecord> list() const;

    /**
     * Record retention (ADR 0052): prune terminal records so m_jobs stays
     * bounded for the process lifetime. Queued/running records are never
     * touched, and a record is only pruned after its terminal state was set
     * under m_mutex (the final listener notification uses a pre-copied
     * record, so an in-flight notify still lands).
     *
     * Remove the oldest terminal records beyond \a maxKeep ("oldest" = the
     * record's own timestamps: finishedAtMs, then createdAtMs, then id) and
     * return the count removed. \a maxKeep 0 removes all terminal records.
     */
    std::size_t pruneCompleted( std::size_t maxKeep );

    /**
     * Remove the terminal records identified by \a jobIds (unknown ids and
     * non-terminal records are ignored). Returns the count removed.
     * Used by TaskCenter::clearCompletedTasks to drop exactly the records of
     * the tasks it cleared without touching untracked engine jobs.
     */
    std::size_t removeCompleted( const std::vector<std::string> &jobIds );

    /** Remove ALL terminal records (equivalent to pruneCompleted(0)). */
    void clearCompleted();

    /**
     * Install the single listener slot (REPLACING any previous listener).
     * TaskCenter owns this slot in production (ADR 0051); tests may install
     * their own listener instead, and must re-install TaskCenter's listener
     * (implicitly done on TaskCenter's next submit) if they need both.
     * The listener may be invoked from worker threads — UI must marshal.
     */
    void setListener( Listener listener );

    // Test helpers
    /// Wait for queued jobs and picked jobs to finish, including terminal
    /// listener delivery and worker-local executor/context destruction.
    void waitUntilIdleForTests( int timeoutMs = 10000 );
    /// Join workers with the default bounded wait and reset for reuse.
    void shutdownForTests();
    /// Same as above with an injectable worker-exit deadline, so abandonment
    /// tests need not wait 30 seconds.
    void shutdownForTests( int workerExitTimeoutMs );

    /// True once production shutdown() ran (sticky; cleared only by
    /// shutdownForTests). Used by tests to assert no-resurrect semantics.
    bool isTerminated() const;

  private:
    JobEngine();
    ~JobEngine();
    JobEngine( const JobEngine & ) = delete;
    JobEngine &operator=( const JobEngine & ) = delete;

    void workerLoop( uint64_t gen );
    void ensureWorkersLocked(); // requires m_mutex
    /// Bounded wait until every spawned worker reported exit (#1767).
    /// Returns the count still running at the deadline. Requires m_mutex NOT
    /// held (waits on m_cv).
    std::size_t waitWorkersExitedBounded( int timeoutMs );
    /// Per-job wall-clock watchdog (#1767): one lazily-started detached
    /// thread that sleeps until the earliest armed deadline and fires the
    /// job's cancellation path (flag + CancelHook via cancel()).
    void ensureWatchdogLocked(); // requires m_mutex
    void watchdogLoop();
    std::optional<std::string> tryPickJobLocked(); // requires m_mutex
    /// Adds a queued job id to its priority bucket (or the exclusive FIFO).
    /// Requires m_mutex. @p req must be the job's immutable request.
    void enqueueJobLocked( const std::string &jobId, const JobRequest &req );
    /// Removes a still-queued job id from its bucket / the exclusive FIFO.
    /// Requires m_mutex. Returns false when the id was not queued.
    bool dequeueJobLocked( const std::string &jobId, const JobRequest &req );
    void appendLog( JobRecord &rec, JobLogLevel level, const std::string &text );
    void notify( const JobRecord &rec );
    void runOperatorJob( const std::string &jobId );
    void finishJobLocked( JobRecord &rec, bool wasExclusive ); // requires m_mutex
    JobExecutor findPrefixExecutorLocked( const std::string &algorithmId ) const;

    struct JobBody
    {
      JobExecutor executor;
      CancelHook onCancel;
    };

    mutable std::mutex m_mutex;
    std::condition_variable m_cv;
    /// Queued jobs, bucketed by request priority (8.0): the pick used to scan
    /// the whole FIFO deque per pop (exclusive detection + best-priority scan,
    /// O(q) each, which was quadratic over a deep queue). request.priority and
    /// request.exclusive are set once at submit and never mutated, so bucket
    /// keys cannot go stale. Non-exclusive jobs pick from the lowest-priority
    /// bucket, FIFO within it (same order the linear scan produced). Exclusive
    /// jobs keep their own FIFO in submission order — the historical
    /// drain-then-exclusive order among exclusives was submission order, not
    /// priority order.
    std::map<int, std::deque<std::string>> m_queueBuckets;
    std::deque<std::string> m_exclusiveQueue;
    std::size_t m_queuedCount = 0;
    std::unordered_map<std::string, JobRecord> m_jobs;
    std::unordered_map<std::string, std::shared_ptr<std::atomic<bool>>> m_cancelFlags;
    /// Per-job index of the first log line not yet shipped in a delta notify
    /// (#638); cleaned up with the job's other transient state on finish.
    std::unordered_map<std::string, std::size_t> m_deltaLogCursor;
    std::unordered_map<std::string, JobBody> m_jobBodies; // per-job one-shot
    std::vector<std::pair<std::string, JobExecutor>> m_prefixExecutors;
    JobExecutor m_fallbackExecutor; // catch-all, tried after RSOperatorRegistry
    /// Spawned workers are retained as JOINABLE handles against the immortal
    /// singleton. shutdown() waits on m_liveWorkers with a deadline, then joins
    /// cleanly exited workers through their pthread/TLS epilogue; a worker
    /// stuck past the deadline is detached and abandoned.
    std::vector<std::thread> m_workers;
    /// Live worker-loop count: incremented at spawn, decremented + notified at
    /// every workerLoop() exit. Zero gates the join phase; it does not prove
    /// that pthread/TLS teardown has finished.
    std::atomic<int> m_liveWorkers{ 0 };
    /// Set when shutdown() ABANDONED at least one stuck worker (R1-5):
    /// their late unwind must not touch process-exit-destroyed trace
    /// statics, so the trace end-guard goes quiet for them.
    std::atomic<bool> m_abandonedWorkers{ false };
    /// Deadline for shutdown()'s worker-exit wait (ms).
    int m_shutdownJoinTimeoutMs = 5000;
    /// Per-job wall-clock deadlines (#1767): jobId -> absolute unix-ms
    /// deadline of RUNNING jobs carrying request.timeoutMs > 0.
    std::map<std::string, int64_t> m_jobDeadlines;
    std::thread m_watchdog;      // lazily started, JOINABLE (see ensureWatchdogLocked)
    bool m_watchdogStarted = false;
    /// Set by stopWatchdog(): asks watchdogLoop() to return. Separate from
    /// m_stop so a teardown that does not go through shutdown() can still
    /// retire the thread.
    std::atomic<bool> m_watchdogStop{false};

    /// Signals the watchdog to exit and joins it (idempotent). Must be called
    /// with m_mutex NOT held — the watchdog takes m_mutex in its loop.
    void stopWatchdog();
    Listener m_listener;
    int m_maxWorkers = defaultWorkerCount();
    /// Jobs picked by workers but not yet returned from runOperatorJob(),
    /// including terminal listener delivery and executor/context destruction.
    int m_running = 0;
    bool m_exclusiveRunning = false;
    bool m_shuttingDown = false;
    /// Sticky production termination (#684): set by shutdown(), never cleared
    /// except by shutdownForTests(). submit()/ensureWorkersLocked() refuse
    /// while set so a post-shutdown submit cannot resurrect worker threads.
    bool m_terminated = false;
    uint64_t m_generation = 0;
    std::atomic<bool> m_stop{false};
    std::atomic<uint64_t> m_nextId{1};

    // ── Sub-job starvation guard (#798) ────────────────────────────────
    /// A job body that submits a sub-job and blocks on it must never deadlock
    /// the pool: when ALL workers are blocked waiting for queued sub-jobs, no
    /// thread would remain to pick them. submit() called FROM a worker thread
    /// therefore raises m_transientAllowance so the pool temporarily exceeds
    /// m_maxWorkers and the sub-job is always runnable. Bounded by
    /// kMaxTransientWorkers; each transient-backed job's completion restores
    /// one slot. Blocking waits remain forbidden on worker threads
    /// (waitUntilIdleForTests refuses there).
    static constexpr int kMaxTransientWorkers = 8;
    /// Bounded per-job log retention (#1705): above kMaxJobLogLines the
    /// oldest block is evicted down to kJobLogKeepLines (block eviction
    /// amortizes the vector front-erase). ~10k x 4 KiB worst case keeps a
    /// chatty job's retained history well under control while the delta
    /// protocol keeps streaming the recent window.
    static constexpr std::size_t kMaxJobLogLines = 10'000;
    static constexpr std::size_t kJobLogKeepLines = 5'000;
    int m_transientAllowance = 0;
    std::unordered_set<std::string> m_transientBacked; // sub-jobs holding +1 capacity
};

} // namespace sicnu::jobs
