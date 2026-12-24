// src/agent_ops/operations_coordinator.h
#pragma once

//
// OperationsCoordinator — production integration surface over AgentLoop.
// Pause/cancel/resume, budgets, autonomy, evidence, live trace, diagnose,
// recovery, FinalDelivery. Does NOT reimplement the loop state machine.
//

#include "agent_ops/autonomy_ops_gate.h"
#include "agent_ops/benchmark_adapter.h"
#include "agent_ops/delivery_assembler.h"
#include "agent_ops/diagnostic_bridge.h"
#include "agent_ops/live_session_recorder.h"
#include "agent_ops/ops_projection.h"
#include "agent_ops/ops_types.h"
#include "agent_ops/recovery_bridge.h"
#include "agent_ops/resume_reconciler.h"
#include "agent_loop/scientific_agent_session.h"
#include "agent/autonomy/autonomy_holder.h"
#include "repair_planner/repair_provider.h"

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <optional>
#include <string>
#include <vector>

namespace sicnu::agent_ops {

struct OpsRunRequest {
    sicnu::agent_loop::SessionRunRequest session;
    sicnu::agent_loop::SessionPolicy policy = sicnu::agent_loop::SessionPolicy::defaults();
    OpsBudget budgets;
    std::string domain = "research";
    std::string role;
    std::string journalDirectory; ///< empty = in-memory only
    /// Caller-named session identity (R28-T03/WP05): when non-empty the
    /// journal is written as <sessionId>.json — the name the driver's
    /// duplicate-submit gate already reconciles against. Empty keeps the
    /// in-process auto mint ("session-N").
    std::string sessionId;
    /// Fallback when a diagnostic carries no per-proposal risk evidence.
    /// Empty (the default) means UNKNOWN, and unknown resolves to the
    /// STRICTEST class downstream — never shape_preserving.
    std::string leadingRepairRiskClass;
    /// Minted repair-approval token (optional). Verified against this
    /// coordinator, the last projected recovery plan and the coordinator's
    /// trusted host clock; anything unverifiable fails closed (the gate stays
    /// shut and asks).
    Json::Value repairApproval{Json::Value()};
    /// Deprecated compatibility field. Model-reachable drivers historically
    /// supplied this value; approval expiry now always uses the coordinator's
    /// trusted host clock. The value is ignored and reported diagnostically.
    long long approvalNowMs = 0;
    /// True when a wire caller explicitly supplied approval_now_ms, including
    /// a zero value. Used only to emit the ignored-argument diagnostic.
    bool approvalNowMsProvided = false;
};

struct OpsRunResult {
    bool ok = false;
    sicnu::agent_loop::SessionResult session;
    FinalDelivery delivery;
    OpsProjection projection;
    std::optional<sicnu::agentbench::AgentTrace> trace;
    std::optional<OpDiagnostic> lastDiagnostic;
    std::optional<RecoveryDecision> lastRecovery;
    ReconcileResult reconcile;
    std::string error;
    /// Non-empty when a presented repair approval was refused (expired,
    /// tampered, replayed, wrong plan/coordinator). The session outcome is
    /// unaffected: the repair simply runs WITHOUT the approval, and the
    /// human gate asks again.
    std::string approvalError;
    /// Compatibility diagnostic for the retired approval_now_ms wire input.
    /// Non-empty means the caller-supplied clock was ignored in favour of the
    /// coordinator's trusted host clock; it is not an approval refusal.
    std::string approvalClockDiagnostic;
    /// Non-empty when a mid-run journal checkpoint failed to persist (the
    /// terminal persist is a separate write reported through `error`); the
    /// session outcome itself stays authoritative.
    std::string checkpointError;
    /// Non-empty when the live-trajectory benchmark persist failed; the
    /// session outcome itself stays authoritative.
    std::string benchmarkError;
};

class OperationsCoordinator {
  public:
    struct Dependencies {
        sicnu::agent_loop::ScientificAgentSession::Dependencies seams;
        /// Injected policy override (tests, bespoke hosts). Nullopt — the
        /// production default — resolves the LIVE installed policy at every
        /// gate decision (#2760): a course/labspec policy installed after
        /// wiring must bind the ops channel exactly like ExecutePlanTool.
        std::optional<sicnu::agent::autonomy::AutonomyPolicy> autonomyPolicy;
        IBenchmarkResultSink *benchmarkSink = nullptr;
        /// Live capability knowledge (or a test fake) behind the recovery
        /// bridge's repair planning. Null = the bridge plans nothing (typed
        /// no_safe_repair) instead of fabricating candidates.
        const sicnu::repair::RepairCapabilityProvider *repairCapabilityProvider = nullptr;
        /// Trusted host wall clock for repair-approval expiry and consumed-ring
        /// cleanup, in epoch milliseconds. Empty uses std::chrono::system_clock
        /// in production; tests may inject a deterministic clock. Never populate
        /// this from model-reachable arguments.
        std::function<long long()> approvalClock;
    };

    OperationsCoordinator(Dependencies deps, LiveSessionRecorder::Options recorderOptions = {});

    /// This coordinator's process-unique instance id — the value repair
    /// approval tokens bind to.
    long long instanceId() const { return mInstanceId; }

    /// The injected seam bundle (read-only) — drivers use it to report
    /// which production seams are missing BEFORE the loop is launched.
    const Dependencies &dependencies() const { return mDeps; }

    void requestPause() { mPauseRequested.store(true); }
    /// Cancel also reaches sessions already inside run()/resume(): the
    /// pre-launch check there races a cancel arriving mid-run, so the stop
    /// propagates to the live loop's cooperative cancel flag (safe from any
    /// thread). (#1451)
    void requestCancel();
    void clearPause() { mPauseRequested.store(false); }
    /// Relaunch path: after a cancel was consumed or refused, the driver
    /// must be able to arm the coordinator for new work again.
    void clearCancel() { mCancelRequested.store(false); }
    bool isPauseRequested() const { return mPauseRequested.load(); }
    bool isCancelRequested() const { return mCancelRequested.load(); }

    /// Arms a minted repair-approval token for the NEXT launch. The token is
    /// verified here (binding to this coordinator and the last projected
    /// recovery plan, HMAC digest, expiry at the trusted host clock) and
    /// verified AGAIN at launch. `nowMs` is retained for source compatibility
    /// but ignored. Returns an empty string on success, else a typed refusal
    /// code (NO_PENDING_REPAIR_PLAN, APPROVAL_MALFORMED, APPROVAL_TAMPERED,
    /// APPROVAL_WRONG_PLAN, APPROVAL_WRONG_COORDINATOR, APPROVAL_EXPIRED,
    /// APPROVAL_TTL_EXCESSIVE, APPROVAL_REPLAYED, APPROVAL_REPLAY_RING_FULL).
    /// One-shot: the next run() consumes the armed approval, and a consumed
    /// token is refused as a replay.
    std::string armRepairApproval(const Json::Value &tokenDoc, long long nowMs);

    /// The HUMAN mint channel (#1733): mints a token for the last projected
    /// repair plan, HMAC-keyed by this coordinator's process-local secret.
    /// Never exposed on the session surface / OpsDriver / MCP — those paths
    /// refuse approve_repair (APPROVAL_HUMAN_CHANNEL_ONLY); only trusted
    /// local UI code reaches this method. `nowMs` is retained for source
    /// compatibility but ignored; minting uses the same trusted host clock as
    /// verification. Returns a null token on refusal with `error` set
    /// (NO_PENDING_REPAIR_PLAN, APPROVAL_TTL_EXCESSIVE,
    /// APPROVAL_MINTING_FAILED). Coordinator-thread only (reads the
    /// last-projection bookkeeping like armRepairApproval).
    Json::Value mintRepairApprovalForOperator(long long nowMs, long long ttlMs,
                                              std::string *error = nullptr) const;

    /// True when an approval is armed for the next launch (tests/surface).
    bool hasPendingRepairApproval() const;

    /// Capacity of the consumed-approval ring (tests size the fill loop to
    /// it instead of hardcoding the constant twice).
    static constexpr std::size_t consumedApprovalCapacity() { return kMaxConsumedDigests; }

    /// The most recent run()/resume() outcome on this coordinator (nullopt
    /// before the first one) — the backing store for the status/timeline/
    /// export surface actions.
    const std::optional<OpsRunResult> &lastResult() const { return mLastResult; }

    /// Run a full session through AgentLoop, recording + projecting + delivering.
    OpsRunResult run(const OpsRunRequest &request);

    /// Resume from journal directory (Feature F).
    OpsRunResult resume(const std::string &journalDirectory, const std::string &sessionId,
                        const OpsRunRequest &request);

    /// The driver's recovery flow: diagnose → recovery decide over THIS
    /// coordinator's provider and armed approval state. When an approval is
    /// armed, it is verified (this coordinator, the projected plan, the
    /// trusted host clock) and CONSUMED here: on success
    /// ctx.humanApprovedRepair / ctx.approvedFindingsDigest are derived from
    /// the token — a bare ctx bool is never trusted. ctx.approvalNowMs is a
    /// deprecated compatibility field and is ignored. A refused token leaves
    /// the gate shut and sets decision.approvalError. The projected repair
    /// plan (when the decision carries one) is remembered as this
    /// coordinator's last projected plan — the binding target for
    /// armRepairApproval.
    RecoveryDecision evaluateRecovery(const OpDiagnostic &diagnostic, RecoveryContext &ctx);

    /// The findings digest of the last projected repair plan: the one
    /// remembered from evaluateRecovery(), else the last run()'s recovery
    /// decision. Empty when this coordinator never projected one. This is
    /// the binding target approvals mint and verify against.
    std::string lastProjectedFindingsDigest() const;

    OpsProjection timeline(const sicnu::agent_loop::SessionJournal &journal,
                           const OpsBudget &budgets = {}) const;

  private:
    OpsRunResult finish(sicnu::agent_loop::SessionResult &&session, const OpsRunRequest &request,
                        const std::optional<OpDiagnostic> &diag,
                        const std::optional<RecoveryDecision> &recovery,
                        const std::string &checkpointError = {},
                        const std::string &approvalError = {});

    /// The coordinator's trusted epoch-millisecond clock. Production defaults
    /// to std::chrono::system_clock; tests inject through Dependencies.
    long long approvalNowMs() const;

    /// Verifies `tokenDoc` against this coordinator and the last projected
    /// repair science at the trusted host clock. Empty string = ok, else typed
    /// code.
    std::string verifyApprovalAgainstLastProjection(const Json::Value &tokenDoc) const;

    /// Forgets consumed-approval entries whose token window has expired at
    /// the trusted host clock. Coordinator-thread only (called from
    /// arm/launch paths).
    void dropExpiredConsumedApprovals();

    Dependencies mDeps;
    LiveSessionRecorder mRecorder;
    DiagnosticBridge mDiagnostic;
    RecoveryBridge mRecovery;
    DeliveryAssembler mDelivery;
    OpsProjector mProjector;
    ResumeReconciler mReconciler;
    BenchmarkAdapter mBenchmark;
    BridgedDiagnoser mBridgedDiagnoser;
    std::atomic<bool> mPauseRequested{false};
    std::atomic<bool> mCancelRequested{false};
    // In-flight cancel propagation: while run()/resume() are inside
    // session.run(), their live session is registered here so requestCancel()
    // from another thread reaches the loop's cooperative cancel flag — the
    // pre-launch check alone races any cancel arriving mid-run. Guarded by
    // mActiveSessionsMutex: a registration brackets its session.run() exactly
    // (RAII below), so propagation can never dereference a returned session.
    std::mutex mActiveSessionsMutex;
    std::vector<sicnu::agent_loop::ScientificAgentSession *> mActiveSessions;
    /// Registers `session` for the remainder of the enclosing scope. RAII so
    /// a throwing seam inside session.run() cannot leave a dangling entry.
    struct ActiveSessionGuard {
        ActiveSessionGuard(OperationsCoordinator &coordinator,
                           sicnu::agent_loop::ScientificAgentSession *session);
        ~ActiveSessionGuard();
        OperationsCoordinator &mCoordinator;
        sicnu::agent_loop::ScientificAgentSession *mSession;
    };
    // THREADING CONTRACT — an invariant to uphold, not a hint: the state
    // below is plain and unsynchronized (approval arming, the
    // consumed-digest ring, the last projected findings digest, lastResult —
    // like run()/resume() themselves). It belongs to exactly ONE thread: the
    // coordinator thread, i.e. whichever thread is executing run()/resume()
    // (a driver's worker). Every entry point that touches this state
    // (armRepairApproval, mintRepairApprovalForOperator,
    // hasPendingRepairApproval, lastProjectedFindingsDigest, lastResult,
    // evaluateRecovery, run, resume) must be called FROM that thread; a
    // surface on another thread (the GUI) hands its request to the
    // coordinator thread instead of calling in — the Control Center dock
    // mints and arms its remembered approval inside its worker task,
    // immediately before the launch that consumes it. pause/cancel remain
    // the cross-thread-safe exceptions (atomics), and the active-session
    // registry they propagate through is the one mutex-guarded exception.
    const long long mInstanceId;
    /// Process-local HMAC key for repair-approval tokens (#1733). Generated
    /// once per coordinator from the OS entropy source; never copied, never
    /// serialized, never returned on any wire surface — the model-facing
    /// surfaces cannot mint, and relayed tokens cannot be forged.
    const std::string mApprovalSecret;
    struct ArmedApproval {
        Json::Value token;
        std::string findingsDigest;
    };
    std::optional<ArmedApproval> mPendingRepairApproval;
    /// X-AG-05-F07 enforcement half of the threading contract: the thread that
    /// successfully arms an approval is the thread the contract says must
    /// consume it (the coordinator worker). Recorded at arm time — pinning at
    /// construction cannot work because the owning thread is per-run, not
    /// per-coordinator — and the consumption point asserts the match in
    /// debug/dev builds.
    std::thread::id mArmingThreadId;
    /// The findings digest of the last projected repair plan (bookkeeping of
    /// the most recent projection; evaluateRecovery is deliberately
    /// non-const because it consumes approval state and refreshes this).
    std::string mLastProjectedFindingsDigest;
    /// Digests of tokens already consumed by a launch: re-presenting one is
    /// a replay, refused even though the token itself is still intact. Each
    /// entry carries the token's own expiry; only EXPIRED entries are
    /// evicted, so a still-live token can never be aged out of the ring
    /// (#1733 — the old oldest-first eviction plus an unbounded ttl was a
    /// replay window). Arming fails closed (APPROVAL_REPLAY_RING_FULL) when
    /// the ring is full of live entries; consuming while full of live
    /// entries also fails closed (R1-F3: the launch proceeds WITHOUT the
    /// approval and the gate asks again — never a silent eviction of a
    /// still-live entry that a held token could then replay).
    /// Capacity 64: every entry required a human mint within one ≤30 min
    /// TTL window, so overflow without the fail-closed refusal already
    /// implies an operator-driven storm, not a model-reachable state.
    struct ConsumedApproval {
        std::string digest;
        long long expiresAtMs;
    };
    std::vector<ConsumedApproval> mConsumedApprovals;
    static constexpr std::size_t kMaxConsumedDigests = 64;
    std::optional<OpsRunResult> mLastResult;
};

} // namespace sicnu::agent_ops
