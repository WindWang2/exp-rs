// src/agent_ops/ops_driver.cpp
#include "agent_ops/ops_driver.h"

#include "agent_ops/session_surface.h"

#include "agent_loop/session_journal.h"
#include "platform/portable.h"


#include <exception>
#include <filesystem>
#include <fstream>

namespace sicnu::agent_ops {
namespace {

Json::Value errorDoc(const std::string &action, const std::string &error)
{
    Json::Value doc(Json::objectValue);
    doc["schema"] = kOpsDriverSchema;
    doc["action"] = action;
    doc["ok"] = false;
    doc["error"] = error;
    return doc;
}

/// String argument that never throws: a wrong-typed value counts as absent
/// (the caller asked for something the driver cannot read — typed refusal
/// downstream, never a Json::LogicError escaping the wire contract).
std::string getStringArg(const Json::Value &args, const char *key)
{
    if (!args.isObject() || !args.isMember(key) || !args[key].isString())
        return {};
    return args[key].asString();
}

/// Reads the run/resume approval arguments into the request. The human
/// repair gate is a bound, single-use token (`repair_approval`). The legacy
/// `approval_now_ms` field is accepted for wire compatibility but ignored:
/// expiry is a coordinator security decision and uses its trusted host clock.
/// The SAME token path is shared with the session surface (#1539). The legacy
/// bare-bool `approve_pending_repair` spelling is refused explicitly: an
/// approval that binds nothing is exactly what this driver must never
/// accept (the coordinator reads no such field). A driver-held token is
/// verified — and, when it survives, armed — by the coordinator at launch.
/// Returns a typed refusal code, or an empty string on success (including
/// no approval at all).
std::string readApprovalArgs(const std::string &action, const Json::Value &args,
                             OpsRunRequest &request)
{
    if (args.isObject() && args.isMember("approve_pending_repair"))
        return "APPROVAL_TOKEN_REQUIRED";
    if (!args.isObject())
        return {};
    // A malformed token document is a typed refusal, never a silent drop.
    if (args.isMember("repair_approval") && !args["repair_approval"].isNull() &&
        !args["repair_approval"].isObject())
        return "APPROVAL_MALFORMED";
    // resume() never evaluates the recovery bridge, so an approval could
    // not be consumed honestly there — refuse instead of ignoring.
    if (action == "resume" && args.isMember("repair_approval"))
        return "APPROVAL_TOKEN_REQUIRED";
    if (args["repair_approval"].isObject())
        request.repairApproval = args["repair_approval"];
    // Compatibility only: retain the old field for diagnostics, never as
    // approval authority. The coordinator reads its own trusted host clock.
    if (args.isMember("approval_now_ms"))
    {
        request.approvalNowMsProvided = true;
        if (args["approval_now_ms"].isInt64())
            request.approvalNowMs = args["approval_now_ms"].asInt64();
    }
    return {};
}

/// Bounded scan of a journal directory: non-terminal journals with SUBMITTED
/// runs are restart hazards. Surfaced as a warning on new launches into the
/// same directory — a blind fresh session would silently redo that science.
Json::Value scanRestartHazards(const std::string &directory, ResumeReconciler &reconciler)
{
    static constexpr std::size_t kMaxScanned = 256;
    Json::Value hazards(Json::arrayValue);
    std::error_code ec;
    std::filesystem::directory_iterator it(directory, ec), end;
    if (ec)
        return hazards;
    std::size_t scanned = 0;
    for (; it != end && scanned < kMaxScanned; it.increment(ec))
    {
        // Count every directory increment toward the bounded scan, not only
        // journal-shaped files: non-json entries are hostile workload too.
        ++scanned;
        // is_regular_file() is the THROWING overload by default: a stat
        // failure on a DT_UNKNOWN or unreadable entry would escape the typed
        // wire contract as std::filesystem_error. Use the error_code overload
        // like the iterator construction/increment above (#1574). A dedicated
        // ec keeps the loop's own error state (a failed increment) untouched.
        std::error_code fileEc;
        if (ec || !it->is_regular_file(fileEc) || it->path().extension() != ".json")
            continue;
        const std::string stem = it->path().stem().string();
        auto recon = reconciler.reconcileFile(directory, stem);
        if (recon.ok && !recon.resumable && recon.duplicateSubmitRisk)
        {
            Json::Value entry(Json::objectValue);
            entry["session_id"] = stem;
            entry["reason_code"] = recon.reasonCode;
            Json::Value runs(Json::arrayValue);
            for (const auto &id : recon.submittedRunIds)
                runs.append(id);
            entry["submitted_run_ids"] = runs;
            hazards.append(entry);
        }
    }
    return hazards;
}

/// The seams each run mode needs to serve a session honestly. The loop
/// itself refuses missing seams mid-run; the driver refuses BEFORE launch
/// with a precise typed code so hosts fail closed without a half-run.
std::vector<std::string> requiredSeamsFor(sicnu::agent_loop::RunMode mode)
{
    using sicnu::agent_loop::RunMode;
    // Every mode snapshots data state, plans and preflights.
    std::vector<std::string> required = {"data", "planner", "preflight"};
    if (mode == RunMode::ExecuteWithVerify)
    {
        required.push_back("executor");
        required.push_back("verifier");
        // A failed verified execution routes to diagnose; running real
        // science without a diagnoser would dead-end in an internal error
        // instead of a typed refusal — require it up front.
        required.push_back("diagnoser");
    }
    return required;
}

} // namespace

OpsDriver::OpsDriver(Options options)
    : mCoordinator(std::move(options.deps), std::move(options.recorder))
{
}

Json::Value OpsDriver::actions() const
{
    Json::Value doc = sessionSurfaceActions();
    doc["schema"] = kOpsDriverSchema;
    Json::Value extended(Json::arrayValue);
    extended.append("reconcile");
    for (const auto &a : doc["actions"])
        extended.append(a);
    doc["actions"] = extended;
    return doc;
}

std::string OpsDriver::missingSeamsFor(sicnu::agent_loop::RunMode mode) const
{
    const auto &seams = mCoordinator.dependencies().seams;
    std::string missing;
    for (const auto &name : requiredSeamsFor(mode))
    {
        const bool present = name == "data"       ? seams.data != nullptr
                             : name == "planner"  ? seams.planner != nullptr
                             : name == "preflight"? seams.preflight != nullptr
                             : name == "executor" ? seams.executor != nullptr
                             : name == "diagnoser"? seams.diagnoser != nullptr
                                                  : seams.verifier != nullptr;
        if (!present)
            missing += (missing.empty() ? "" : ",") + name;
    }
    return missing;
}

const OpsRunResult *OpsDriver::findResult(const std::string &sessionId) const
{
    const auto it = mSessions.find(sessionId);
    return it == mSessions.end() ? nullptr : &it->second;
}

void OpsDriver::remember(const OpsRunResult &result)
{
    const std::string id = result.session.sessionId;
    if (id.empty())
        return;
    if (mSessions.find(id) == mSessions.end())
    {
        mOrder.push_back(id);
        while (mOrder.size() > kMaxTrackedSessions)
        {
            mSessions.erase(mOrder.front());
            mOrder.pop_front();
        }
    }
    mSessions[id] = result;
    mLastSessionId = id;
}

Json::Value OpsDriver::statusFor(const OpsRunResult &result, const std::string &action) const
{
    // The surface document IS the wire contract (CLI/MCP/panel parity); the
    // driver only adds its own schema tag.
    Json::Value doc = sessionSurfaceStatus(result);
    doc["schema"] = kSessionSurfaceSchema;
    doc["action"] = action;
    doc["driver_schema"] = kOpsDriverSchema;
    return doc;
}

Json::Value OpsDriver::apply(const std::string &action, const Json::Value &args)
{
    // Single boundary for wrong-typed arguments: jsoncpp throws LogicError
    // on type mismatches; the wire contract is typed documents, so the
    // exception is translated ONCE here for every action path.
    try
    {
        return applyChecked(action, args);
    }
    catch (const Json::LogicError &)
    {
        return errorDoc(action, "INVALID_ARGS");
    }
    catch (const std::exception &)
    {
        // #1574: LogicError is the typed-args case. Anything else that
        // escapes applyChecked (filesystem_error, Json::RuntimeError,
        // bad_alloc) used to terminate the process. The wire contract
        // is a typed document on every path.
        return errorDoc(action, "INTERNAL");
    }
}

Json::Value OpsDriver::applyChecked(const std::string &action, const Json::Value &args)
{
    if (action == "run")
    {
        const std::string goal = getStringArg(args, "goal");
        if (goal.empty())
            return errorDoc(action, "MISSING_ARGS");

        // Wire-visible mode selection (defaults to the loop's own default).
        sicnu::agent_loop::RunMode mode = sicnu::agent_loop::RunMode::ExecuteWithVerify;
        const std::string modeText = getStringArg(args, "mode");
        if (!modeText.empty() && !sicnu::agent_loop::parseRunMode(modeText, mode))
            return errorDoc(action, "UNKNOWN_MODE");

        const std::string missing = missingSeamsFor(mode);
        if (!missing.empty())
        {
            Json::Value doc = errorDoc(action, "SEAMS_UNAVAILABLE");
            doc["missing_seams"] = missing;
            return doc;
        }

        // No silent duplicate submit: a NAMED session must never be blind
        // re-run. Resumable journals belong to resume(); journals holding
        // submitted runs or terminal outcomes are refused with the evidence
        // attached — restart as a NEW session, or reconcile and decide.
        const std::string journalDirectory = getStringArg(args, "journal_directory");
        const std::string namedSession = getStringArg(args, "session_id");
        // R2: reject an unsafe session id at the wire boundary — a "../x"
        // style id would otherwise reach the journal save (charset refusal)
        // only after the duplicate gate probed a path OUTSIDE the journal
        // directory (a read-only stat escape).
        if (!namedSession.empty() && !sicnu::agent_loop::SessionJournal::isSafeSessionId(namedSession))
            return errorDoc(action, "INVALID_SESSION_ID");
        if (!journalDirectory.empty() && !namedSession.empty())
        {
            auto recon = mReconciler.reconcileFile(journalDirectory, namedSession);
            if (recon.ok && recon.resumable)
            {
                Json::Value doc = errorDoc(action, "SESSION_RESUMABLE_USE_RESUME");
                doc["reconcile"] = recon.toJson();
                return doc;
            }
            if (!recon.ok)
            {
                // std::filesystem::exists is the THROWING overload by default:
                // a stat failure on the journal path (e.g. EACCES on the
                // directory) would escape the typed wire contract as
                // std::filesystem_error (#1574). Use the error_code overload;
                // an undeterminable existence simply does not trip the
                // corrupted-journal refusal (any real write failure surfaces
                // through the launch's own checkpoint error instead).
                std::error_code existsEc;
                const std::filesystem::path journalPath =
                    sicnu::portable::pathFromUtf8(journalDirectory) /
                    sicnu::portable::pathFromUtf8(namedSession + ".json");
                if (std::filesystem::exists(journalPath, existsEc))
                {
                    // A journal file that exists but cannot be loaded is never
                    // bypassed by a silent fresh launch: the operator named THIS
                    // session; the corrupted evidence gets a typed refusal.
                    Json::Value doc = errorDoc(action, "CORRUPTED_OR_MISSING_JOURNAL");
                    doc["reconcile"] = recon.toJson();
                    return doc;
                }
            }
            if (recon.ok && !recon.resumable && recon.duplicateSubmitRisk)
            {
                // Same typed code the coordinator resume path reports for
                // delivered journals; crashed mid-run journals report the
                // submitted-run variant.
                Json::Value doc = errorDoc(action, recon.terminalState == "delivered"
                                                             ? "DUPLICATE_SUBMIT_REFUSED"
                                                             : "SUBMITTED_RUN_EXISTS");
                doc["reconcile"] = recon.toJson();
                return doc;
            }
        }

        OpsRunRequest request;
        request.session.goal = goal;
        request.session.intent = getStringArg(args, "intent");
        request.sessionId = namedSession; // journals (and the duplicate gate) use the caller's name
        if (args.isObject() && args.isMember("refs"))
        {
            if (!args["refs"].isObject())
                return errorDoc(action, "INVALID_ARGS");
            request.session.refs = args["refs"];
        }
        request.policy.mode = mode;
        request.journalDirectory = journalDirectory;
        request.domain = getStringArg(args, "domain").empty()
                             ? std::string("research")
                             : getStringArg(args, "domain");
        request.role = getStringArg(args, "role");
        // Human repair approval rides the wire as a bound token. The old
        // clock field is accepted only for compatibility and diagnosed as
        // ignored; the coordinator owns expiry.
        const std::string approvalError = readApprovalArgs(action, args, request);
        if (!approvalError.empty())
            return errorDoc(action, approvalError);
        OpsRunResult result = mCoordinator.run(request);
        remember(result);
        Json::Value doc = statusFor(result, action);
        // A launch into a directory that holds crashed journals with
        // submitted runs is honest work only when the operator SEES them:
        // attach the hazard list without refusing the (legitimate) new
        // session.
        if (!journalDirectory.empty() && namedSession.empty())
            doc["restart_hazards"] = scanRestartHazards(journalDirectory, mReconciler);
        return doc;
    }

    if (action == "resume")
    {
        const std::string goal = getStringArg(args, "goal");
        const std::string journalDirectory = getStringArg(args, "journal_directory");
        const std::string sessionId = getStringArg(args, "session_id");
        if (goal.empty() || journalDirectory.empty() || sessionId.empty())
            return errorDoc(action, "MISSING_ARGS");
        if (!sicnu::agent_loop::SessionJournal::isSafeSessionId(sessionId))
            return errorDoc(action, "INVALID_SESSION_ID");

        sicnu::agent_loop::RunMode mode = sicnu::agent_loop::RunMode::ExecuteWithVerify;
        const std::string modeText = getStringArg(args, "mode");
        if (!modeText.empty() && !sicnu::agent_loop::parseRunMode(modeText, mode))
            return errorDoc(action, "UNKNOWN_MODE");
        const std::string missing = missingSeamsFor(mode);
        if (!missing.empty())
        {
            Json::Value doc = errorDoc(action, "SEAMS_UNAVAILABLE");
            doc["missing_seams"] = missing;
            return doc;
        }

        OpsRunRequest request;
        request.session.goal = goal;
        request.session.intent = getStringArg(args, "intent");
        request.sessionId = sessionId; // the journal being resumed IS this session's name
        request.policy.mode = mode;
        request.journalDirectory = journalDirectory;
        request.domain = getStringArg(args, "domain").empty()
                             ? std::string("research")
                             : getStringArg(args, "domain");
        request.role = getStringArg(args, "role");
        // Human repair approval rides the wire as a bound token. The old
        // clock field is accepted only for compatibility and diagnosed as
        // ignored; the coordinator owns expiry.
        const std::string approvalError = readApprovalArgs(action, args, request);
        if (!approvalError.empty())
            return errorDoc(action, approvalError);
        OpsRunResult result = mCoordinator.resume(journalDirectory, sessionId, request);
        // A refused resume carries no session result (typed refusal only),
        // so remember() is a no-op there and a previously tracked session
        // is never clobbered by the refusal.
        remember(result);
        return statusFor(result, action);
    }

    if (action == "reconcile")
    {
        const std::string journalDir = getStringArg(args, "journal_directory");
        const std::string sessId = getStringArg(args, "session_id");
        if (journalDir.empty() || sessId.empty())
            return errorDoc(action, "MISSING_ARGS");
        auto recon = mReconciler.reconcileFile(journalDir, sessId);
        Json::Value doc(Json::objectValue);
        doc["schema"] = kOpsDriverSchema;
        doc["action"] = action;
        doc["ok"] = true; // the report succeeded; the verdict lives inside
        doc["reconcile"] = recon.toJson();
        return doc;
    }

    if (action == "status")
    {
        std::string sessionId = getStringArg(args, "session_id");
        if (sessionId.empty())
            sessionId = mLastSessionId;
        if (sessionId.empty())
            return errorDoc(action, "NO_SESSION");
        const OpsRunResult *result = findResult(sessionId);
        if (!result)
            return errorDoc(action, "UNKNOWN_SESSION");
        return statusFor(*result, action);
    }

    if (action == "timeline")
    {
        std::string sessionId = getStringArg(args, "session_id");
        if (sessionId.empty())
            sessionId = mLastSessionId;
        if (sessionId.empty())
            return errorDoc(action, "NO_SESSION");
        const OpsRunResult *result = findResult(sessionId);
        if (!result)
            return errorDoc(action, "UNKNOWN_SESSION");
        Json::Value doc(Json::objectValue);
        doc["schema"] = kSessionSurfaceSchema;
        doc["driver_schema"] = kOpsDriverSchema;
        doc["action"] = action;
        doc["projection"] = result->projection.toJson();
        doc["ok"] = result->ok;
        return doc;
    }

    if (action == "export")
    {
        std::string sessionId = getStringArg(args, "session_id");
        if (sessionId.empty())
            sessionId = mLastSessionId;
        if (sessionId.empty())
            return errorDoc(action, "NO_SESSION");
        const OpsRunResult *result = findResult(sessionId);
        if (!result)
            return errorDoc(action, "UNKNOWN_SESSION");
        // The capsule payload IS the export document (drivers save it
        // as-is), rebuilt from the NAMED session — never from whatever the
        // coordinator happened to run last.
        Json::Value doc = DeliveryAssembler().capsuleExportDocument(result->delivery);
        doc["action"] = action;
        doc["ok"] = true;
        doc["driver_schema"] = kOpsDriverSchema;
        return doc;
    }

    if (action == "actions")
        return actions();

    // Control actions: pause/cancel/clear_*/approve_repair and the legacy
    // resume_clear_pause alias pass straight through to the surface
    // (wrong-typed arguments are caught by the apply() boundary above).
    return sessionSurfaceApply(mCoordinator, action, args);
}

} // namespace sicnu::agent_ops
