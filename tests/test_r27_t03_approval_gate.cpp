// tests/test_r27_t03_approval_gate.cpp — #1733 (AS-007) human approval gate
//
// RED matrix for the P0: the model-facing channels (OpsDriver::apply, the
// session surface, the actions advertisement) can NEVER mint a repair
// approval — not with a projected plan, not with caller-supplied now/ttl,
// not with the legacy ttl=9e15 self-approve shape. Tokens are HMAC-bound to
// a process-local secret held by the coordinator; the only mint is the
// in-process human channel (mintRepairApprovalForOperator). The consumed
// ring only forgets EXPIRED entries and fails closed when full of live
// ones, so replay-through-eviction is impossible within a token's window.
#include <catch2/catch_test_macros.hpp>

#include "agent_loop/fake_seams.h"
#include "agent_ops/ops_driver.h"
#include "agent_ops/operations_coordinator.h"
#include "agent_ops/repair_approval.h"
#include "agent_ops/session_surface.h"

#include <map>
#include <memory>
#include <string>

using namespace sicnu::agent_ops;
using namespace sicnu::agent_loop;

namespace {

OpsRunRequest ndviRequest()
{
    OpsRunRequest req;
    req.session.goal = "compute NDVI for the scene";
    return req;
}

class FakeCapabilityProvider : public sicnu::repair::RepairCapabilityProvider
{
  public:
    void add(const std::string &kind, const Json::Value &entry) { mFamilies[kind].append(entry); }

    std::vector<Json::Value> capabilitiesForRequirement(
        const std::string &requirementKind) const override
    {
        const auto it = mFamilies.find(requirementKind);
        if (it == mFamilies.end())
            return {};
        std::vector<Json::Value> out;
        for (const Json::Value &entry : it->second)
            out.push_back(entry);
        return out;
    }

    bool knowsRequirementKind(const std::string &requirementKind) const override
    {
        return mFamilies.count(requirementKind) > 0;
    }

  private:
    std::map<std::string, Json::Value> mFamilies;
};

Json::Value capabilityOf(const char *id, const char *family, const char *costClass)
{
    Json::Value entry(Json::objectValue);
    entry["id"] = id;
    entry["family"] = family;
    entry["resource"]["cost_class"] = costClass;
    return entry;
}

OpDiagnostic preflightFixableDiagnostic(const std::string &code = "GRID_MISMATCH")
{
    OpDiagnostic diag;
    diag.code = "ops.preflight.FIXABLE";
    diag.rootCauseCode = "PREFLIGHT_FIXABLE";
    diag.repairable = true;
    diag.advisoryNext = recovery_action::kRepair;
    diag.confidence = 0.9;
    Json::Value report(Json::objectValue);
    report["verdict"] = "fixable";
    Json::Value issues(Json::arrayValue);
    Json::Value issue(Json::objectValue);
    issue["code"] = code;
    issue["severity"] = "error";
    issue["message"] = "grid does not match the reference grid";
    issues.append(issue);
    report["issues"] = issues;
    diag.sources["preflight"] = report;
    return diag;
}

/// Coordinator with a projected grid repair plan — the state a real
/// approve-the-plan flow arrives in.
struct WiredWithPlan
{
    long long nowMs = 1000;
    FakeCapabilityProvider provider;
    FakeScenario scenario;
    FakeSeams seams;
    OperationsCoordinator::Dependencies deps;
    std::unique_ptr<OperationsCoordinator> coord;

    WiredWithPlan() : scenario(), seams(scenario)
    {
        provider.add("grid_align", capabilityOf("rs:resample", "preprocess", "light"));
        deps.seams = {&seams.dataProvider(), &seams.planner(), &seams.preflight(),
                      &seams.executor(), &seams.verifier(), &seams.diagnoser()};
        deps.repairCapabilityProvider = &provider;
        deps.approvalClock = [this]() { return nowMs; };
        coord = std::make_unique<OperationsCoordinator>(deps);
    }

    void project(const char *code = "GRID_MISMATCH")
    {
        RecoveryContext ctx;
        auto decision = coord->evaluateRecovery(preflightFixableDiagnostic(code), ctx);
        REQUIRE(decision.repairPlan["status"].asString() == "planned");
    }
};

} // namespace

TEST_CASE("r27/t03 approval: the driver surface cannot mint, whatever it sends",
          "[r27t03][approval][p0]")
{
    WiredWithPlan wired;
    wired.project();
    REQUIRE_FALSE(wired.coord->lastProjectedFindingsDigest().empty());

    OpsDriver::Options options;
    options.deps = wired.deps;
    OpsDriver driver(options);

    // The exact AS-007 attack shape: a model relays now/ttl for an
    // unbounded window and expects a minted token back.
    Json::Value attack(Json::objectValue);
    attack["now_ms"] = Json::Int64(1000);
    attack["ttl_ms"] = Json::Int64(9000000000000000LL);
    auto refused = driver.apply("approve_repair", attack);
    REQUIRE_FALSE(refused["ok"].asBool());
    REQUIRE(refused["error"].asString() == "APPROVAL_HUMAN_CHANNEL_ONLY");
    REQUIRE_FALSE(refused.isMember("repair_approval"));
    REQUIRE_FALSE(wired.coord->hasPendingRepairApproval());

    // Bounded-ttl shapes are equally refused; the refusal is about the
    // CHANNEL, not the arguments.
    Json::Value polite(Json::objectValue);
    polite["now_ms"] = Json::Int64(1000);
    polite["ttl_ms"] = Json::Int64(5000);
    auto refused2 = driver.apply("approve_repair", polite);
    REQUIRE(refused2["error"].asString() == "APPROVAL_HUMAN_CHANNEL_ONLY");

    // The actions advertisement no longer offers the action at all.
    auto actions = driver.apply("actions", Json::Value(Json::objectValue));
    bool advertised = false;
    for (const auto &a : actions["actions"])
        if (a.asString() == "approve_repair")
            advertised = true;
    REQUIRE_FALSE(advertised);

    // A hand-forged token riding `run` never arms either: no secret, no
    // authenticity — the run proceeds WITHOUT approval and says so.
    Json::Value forged(Json::objectValue);
    forged["kind"] = kRepairApprovalKind;
    forged["schema_version"] = kRepairApprovalSchema;
    forged["findings_digest"] = wired.coord->lastProjectedFindingsDigest();
    forged["coordinator_id"] = Json::Int64(wired.coord->instanceId());
    forged["issued_at_ms"] = Json::Int64(1000);
    forged["expires_at_ms"] = Json::Int64(1000 + 5000);
    forged["nonce"] = "0011223344556677";
    forged["digest"] = "0844e5f3b72315f1"; // well-formed hex, wrong MAC
    Json::Value runArgs(Json::objectValue);
    runArgs["goal"] = "compute NDVI for the scene";
    runArgs["repair_approval"] = forged;
    runArgs["approval_now_ms"] = Json::Int64(2000);
    auto runDoc = driver.apply("run", runArgs);
    REQUIRE_FALSE(runDoc["approval_error"].asString().empty());
}

TEST_CASE("r27/t03 approval: HMAC core matches an independent implementation",
          "[r27t03][approval][crypto]")
{
    // Canonical binding "v2|findings|coordinator|issued|expires|nonce" MACed
    // with HMAC-SHA256 truncated to 16 hex. The expected value was computed
    // by python3's hmac/hashlib (independent implementation) — this pins
    // the C++ core against self-consistent-but-wrong digests.
    const std::string secret = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
    Json::Value doc(Json::objectValue);
    doc["kind"] = kRepairApprovalKind;
    doc["schema_version"] = kRepairApprovalSchema;
    doc["findings_digest"] = "aaaabbbbccccdddd";
    doc["coordinator_id"] = Json::Int64(7);
    doc["issued_at_ms"] = Json::Int64(1000);
    doc["expires_at_ms"] = Json::Int64(6000);
    doc["nonce"] = "0011223344556677";
    // Full 64-char HMAC-SHA256 of canonicalBinding v2|aaaabbbbccccdddd|7|1000|6000|0011223344556677
    // under the test secret (the previous vector was truncated to its first 16
    // chars — correct prefix, but the shape validation requires the full MAC).
    doc["digest"] = "0844e5f3b72315f1193ab88395586ef3189a56a3cd0573932ce3ba4b1bffef71";
    REQUIRE(std::string(verifyRepairApprovalToken(doc, "aaaabbbbccccdddd", 7, 2000,
                                                  secret)) == approval_check::kOk);
}

TEST_CASE("r27/t03 approval: the consumed ring only forgets expired entries",
          "[r27t03][approval][replay]")
{
    WiredWithPlan wired;
    wired.project();

    // Fill the ring with LIVE consumed tokens (mint+arm+consume via the
    // human channel; each run consumes the armed approval). A ttl longer
    // than the whole loop keeps every consumed entry inside its window.
    // Capacity is kMaxConsumedDigests (64): each entry required a human
    // mint inside one TTL window (R1-F3). The fake seams' runs do not carry
    // a repair plan, so each cycle re-projects through evaluateRecovery —
    // the same shape the operator flow uses between launches.
    for (std::size_t i = 0; i < wired.coord->consumedApprovalCapacity(); ++i)
    {
        RecoveryContext reproject;
        (void)wired.coord->evaluateRecovery(preflightFixableDiagnostic(), reproject);
        std::string err;
        Json::Value token = wired.coord->mintRepairApprovalForOperator(1000 + i * 10,
                                                                       60000, &err);
        REQUIRE(token.isObject());
        REQUIRE(wired.coord->armRepairApproval(token, 1000 + i * 10).empty());
        OpsRunRequest req = ndviRequest();
        req.approvalNowMs = 1000 + i * 10 + 1;
        (void)wired.coord->run(req);
        REQUIRE_FALSE(wired.coord->hasPendingRepairApproval());
    }

    // Ring full of unexpired consumptions: arming one more LIVE token fails
    // CLOSED (#1733) — the old oldest-first eviction was the replay window.
    // The last consumption cleared the projection (same as between any two
    // operator launches): re-project before minting the overflow probe.
    RecoveryContext overflowReproject;
    (void)wired.coord->evaluateRecovery(preflightFixableDiagnostic(), overflowReproject);
    std::string err;
    Json::Value live = wired.coord->mintRepairApprovalForOperator(2000, 60000, &err);
    REQUIRE(live.isObject());
    REQUIRE(wired.coord->armRepairApproval(live, 2000) == "APPROVAL_REPLAY_RING_FULL");

    // After the window expires at the TRUSTED host clock, the entries are
    // forgotten and arming works again: eviction is time-bounded, not
    // count-bounded.
    wired.nowMs = 100000;
    RecoveryContext expiredReproject;
    (void)wired.coord->evaluateRecovery(preflightFixableDiagnostic(), expiredReproject);
    Json::Value fresh = wired.coord->mintRepairApprovalForOperator(100000, 60000, &err);
    REQUIRE(fresh.isObject());
    REQUIRE(wired.coord->armRepairApproval(fresh, 100000).empty());
}

TEST_CASE("#2215: driver approval clocks cannot expire, replay, or revive tokens",
          "[r27t03][approval][trusted-clock]")
{
    WiredWithPlan wired;
    OpsDriver::Options options;
    options.deps = wired.deps;
    OpsDriver driver(options);
    auto &coord = driver.coordinator();

    auto project = [&coord]() {
        RecoveryContext ctx;
        auto decision = coord.evaluateRecovery(preflightFixableDiagnostic(), ctx);
        REQUIRE(decision.repairPlan["status"].asString() == "planned");
    };
    auto mint = [&coord](long long ttlMs, std::string *error) {
        // The legacy mint-time argument is deliberately forged too; the
        // coordinator must stamp the token from its trusted host clock.
        return coord.mintRepairApprovalForOperator(9999999999LL, ttlMs, error);
    };

    // (a) A future caller clock must not make a live token expire, and once
    // consumed it must not be evicted from the replay ring. The second call
    // uses an in-window clock, matching the original #2215 exploit shape.
    project();
    std::string mintError;
    Json::Value token = mint(5000, &mintError);
    REQUIRE(token.isObject());
    REQUIRE(token["issued_at_ms"].asInt64() == wired.nowMs);
    REQUIRE(coord.armRepairApproval(token, 9999999999LL).empty());

    Json::Value runArgs(Json::objectValue);
    runArgs["goal"] = "compute NDVI for the scene";
    runArgs["repair_approval"] = token;
    runArgs["approval_now_ms"] = Json::Int64(9999999999LL);
    auto first = driver.apply("run", runArgs);
    REQUIRE(first["approval_clock_diagnostic"].asString() ==
            "APPROVAL_NOW_MS_IGNORED_USING_HOST_CLOCK");
    REQUIRE_FALSE(first.isMember("approval_error"));

    runArgs["approval_now_ms"] = Json::Int64(2000);
    auto replay = driver.apply("run", runArgs);
    REQUIRE(replay["approval_error"].asString() == "APPROVAL_REPLAYED");

    // (b) A past caller clock must not revive a token after the trusted host
    // clock has moved beyond its expiry.
    wired.nowMs = 6001;
    project();
    Json::Value shortLived = mint(100, &mintError);
    REQUIRE(shortLived.isObject());
    REQUIRE(coord.armRepairApproval(shortLived, 6001).empty());
    wired.nowMs = 6202;
    runArgs["repair_approval"] = shortLived;
    runArgs["approval_now_ms"] = Json::Int64(6001);
    auto expired = driver.apply("run", runArgs);
    REQUIRE(expired["approval_error"].asString() == "APPROVAL_EXPIRED");

    // (d) Normal time remains unchanged: a token consumed inside its trusted
    // host-clock window authorizes normally and emits no approval refusal.
    project();
    Json::Value normal = mint(5000, &mintError);
    REQUIRE(normal.isObject());
    REQUIRE(coord.armRepairApproval(normal, wired.nowMs).empty());
    runArgs["repair_approval"] = normal;
    runArgs["approval_now_ms"] = Json::Int64(wired.nowMs);
    auto accepted = driver.apply("run", runArgs);
    REQUIRE_FALSE(accepted.isMember("approval_error"));
    REQUIRE(accepted["approval_clock_diagnostic"].asString() ==
            "APPROVAL_NOW_MS_IGNORED_USING_HOST_CLOCK");
}

TEST_CASE("r27/t03 approval: ttl bound and fail-closed clock at the human channel",
          "[r27t03][approval][ttl]")
{
    WiredWithPlan wired;
    wired.project();

    std::string err;
    REQUIRE(wired.coord->mintRepairApprovalForOperator(1000, kRepairApprovalMaxTtlMs + 1,
                                                       &err).isNull());
    REQUIRE(err == "APPROVAL_TTL_EXCESSIVE");

    // Default ttl when the operator does not name one; at the boundary the
    // mint succeeds.
    err.clear();
    Json::Value bounded = wired.coord->mintRepairApprovalForOperator(
        1000, kRepairApprovalMaxTtlMs, &err);
    REQUIRE(bounded.isObject());
    REQUIRE(err.empty());

    // With no projected plan the channel mints nothing, by name.
    WiredWithPlan bare; // no project() call
    err.clear();
    REQUIRE(bare.coord->mintRepairApprovalForOperator(1000, 5000, &err).isNull());
    REQUIRE(err == "NO_PENDING_REPAIR_PLAN");
}
