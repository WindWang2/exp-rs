// src/agent_ops/session_surface.cpp
#include "agent_ops/session_surface.h"

#include "agent_ops/delivery_assembler.h"
#include "agent_ops/repair_approval.h"

namespace sicnu::agent_ops {

Json::Value sessionSurfaceStatus(const OpsRunResult &result)
{
    Json::Value doc(Json::objectValue);
    doc["schema"] = kSessionSurfaceSchema;
    doc["tool"] = kSessionSurfaceTool;
    doc["ok"] = result.ok;
    doc["session_id"] = result.session.sessionId;
    doc["outcome"] = result.delivery.outcome;
    doc["stop_reason"] = result.delivery.stopReason;
    doc["projection"] = result.projection.toJson();
    doc["delivery"] = result.delivery.toJson();
    if (!result.approvalError.empty())
        doc["approval_error"] = result.approvalError;
    if (!result.approvalClockDiagnostic.empty())
        doc["approval_clock_diagnostic"] = result.approvalClockDiagnostic;
    if (result.lastDiagnostic)
        doc["diagnostic"] = result.lastDiagnostic->toJson();
    if (result.lastRecovery)
        doc["recovery"] = result.lastRecovery->toJson();
    if (result.trace)
    {
        doc["trace_id"] = result.trace->traceId;
        doc["trace_schema"] = sicnu::agentbench::kAgentTraceSchemaTag;
    }
    if (!result.benchmarkError.empty())
        doc["benchmark_error"] = result.benchmarkError;
    if (!result.checkpointError.empty())
        doc["checkpoint_error"] = result.checkpointError;
    // Resume/restart evidence on the wire: the reconciler's typed verdict
    // (incl. duplicate-submit hazard + submitted run ids) rides with every
    // status so a driver never has to guess whether a restart is safe.
    doc["reconcile"] = result.reconcile.toJson();
    doc["error"] = result.error;
    return doc;
}

Json::Value sessionSurfaceActions()
{
    Json::Value actions(Json::arrayValue);
    // The published vocabulary is what drivers can discover: `actions` was
    // implemented but unadvertised, so it was invisible to drivers — and
    // the parity test only walks THIS list, so it could not catch the
    // omission. Keep the list in sync with the dispatch below (the legacy
    // resume_clear_pause alias is deliberately unadvertised). (#1629)
    // `approve_repair` is deliberately NOT advertised and NOT callable here
    // (#1733): this surface is driver-reachable (CLI session, MCP
    // scientific:agent_session), and a driver-reachable mint let the MODEL
    // self-approve repairs. Approvals are minted only by the trusted local
    // UI (the Control Center dock) via
    // OperationsCoordinator::mintRepairApprovalForOperator.
    for (const char *a : {"run", "pause", "cancel", "clear_pause", "clear_cancel", "resume",
                          "export", "timeline", "status", "actions"})
        actions.append(a);
    Json::Value doc(Json::objectValue);
    doc["schema"] = kSessionSurfaceSchema;
    doc["tool"] = kSessionSurfaceTool;
    doc["actions"] = actions;
    doc["note"] = "Drivers share OperationsCoordinator; no vendor LLM SDK in core. "
                  "Repair approval is human-gated (local UI only).";
    return doc;
}

namespace {

/// Typed failure on the surface wire: ok=false with a machine reason, never
/// a silent success.
Json::Value errorDoc(const std::string &action, const std::string &error)
{
    Json::Value doc(Json::objectValue);
    doc["schema"] = kSessionSurfaceSchema;
    doc["action"] = action;
    doc["ok"] = false;
    doc["error"] = error;
    return doc;
}

std::string safeString(const Json::Value &doc, const char *key, const std::string &fallback = {})
{
    if (doc.isObject() && doc.isMember(key) && doc[key].isString())
        return doc[key].asString();
    return fallback;
}

/// Reads the run/resume approval arguments into the request. The legacy
/// bare-bool `approve_pending_repair` spelling is refused explicitly: an
/// approval without a bound token is exactly what this surface must never
/// accept. A driver-held token is verified by the coordinator at launch.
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
    // Compatibility only: accept the old field so existing clients do not
    // break, but never forward its value as approval authority. The
    // coordinator uses its trusted host clock and emits a diagnostic.
    if (args.isMember("approval_now_ms"))
    {
        request.approvalNowMsProvided = true;
        if (args["approval_now_ms"].isInt64())
            request.approvalNowMs = args["approval_now_ms"].asInt64();
    }
    return {};
}

} // namespace

Json::Value sessionSurfaceApply(OperationsCoordinator &coordinator, const std::string &action,
                                const Json::Value &args)
{
    Json::Value doc(Json::objectValue);
    doc["schema"] = kSessionSurfaceSchema;
    doc["action"] = action;

    if (action == "run")
    {
        if (!args.isObject() || !args.isMember("goal") || !args["goal"].isString() ||
            args["goal"].asString().empty())
            return errorDoc(action, "MISSING_ARGS");
        OpsRunRequest request;
        request.session.goal = args["goal"].asString();
        request.session.intent = safeString(args, "intent");
        if (args.isMember("refs"))
            request.session.refs = args["refs"];
        request.journalDirectory = safeString(args, "journal_directory");
        request.domain = safeString(args, "domain", "research");
        request.role = safeString(args, "role");
        const std::string approvalError = readApprovalArgs(action, args, request);
        if (!approvalError.empty())
            return errorDoc(action, approvalError);
        doc = sessionSurfaceStatus(coordinator.run(request));
        doc["schema"] = kSessionSurfaceSchema;
        doc["action"] = action;
        return doc;
    }
    if (action == "pause")
    {
        coordinator.requestPause();
        doc["ok"] = true;
        // Honest scope: the flag gates the launch of new sessions on this
        // coordinator; the loop state machine is authoritative mid-run.
        doc["effective_scope"] = "session_launch";
        return doc;
    }
    if (action == "cancel")
    {
        coordinator.requestCancel();
        doc["ok"] = true;
        doc["effective_scope"] = "session_launch_and_next_run";
        return doc;
    }
    if (action == "clear_pause")
    {
        coordinator.clearPause();
        doc["ok"] = true;
        return doc;
    }
    if (action == "clear_cancel")
    {
        // Relaunch path: cancel latches (it must survive until the in-flight
        // or next run actually consumed it), so the driver needs an explicit
        // typed way to arm the coordinator for new work after the aborted
        // run was observed. Without this the wire had no disarm at all and
        // every later run on a cancelled coordinator aborted as CANCELLED.
        coordinator.clearCancel();
        doc["ok"] = true;
        return doc;
    }
    if (action == "resume")
    {
        // The loop refuses a resume whose run() does not restate the
        // journalled goal (SESSION_GOAL_MISMATCH) — and a goal-less attempt
        // would overwrite the parked journal with the refused terminal one.
        // Requiring the goal here fails the request before anything runs.
        const std::string journalDir = safeString(args, "journal_directory");
        const std::string sessionId = safeString(args, "session_id");
        const std::string goal = safeString(args, "goal");
        if (journalDir.empty() || sessionId.empty() || goal.empty())
            return errorDoc(action, "MISSING_ARGS");
        OpsRunRequest request;
        request.session.goal = goal;
        request.session.intent = safeString(args, "intent");
        request.journalDirectory = journalDir;
        request.domain = safeString(args, "domain", "research");
        request.role = safeString(args, "role");
        const std::string approvalError = readApprovalArgs(action, args, request);
        if (!approvalError.empty())
            return errorDoc(action, approvalError);
        doc = sessionSurfaceStatus(
            coordinator.resume(request.journalDirectory, sessionId,
                               request));
        doc["schema"] = kSessionSurfaceSchema;
        doc["action"] = action;
        return doc;
    }
    if (action == "resume_clear_pause")
    {
        // Legacy name kept for wire compatibility; clear_pause is the
        // advertised spelling.
        coordinator.clearPause();
        doc["ok"] = true;
        return doc;
    }
    if (action == "approve_repair")
    {
        // #1733: the approval mint is NOT a driver action. This surface is
        // reachable from the MCP tool and the CLI (model-addressable
        // channels); when it minted tokens from caller-supplied now/ttl
        // with an unkeyed digest, an agent could self-approve any repair
        // with an unbounded ttl and replay it. The human gate mints out of
        // band: the operator confirms in the trusted local UI (Control
        // Center dock), which asks its coordinator to mint an HMAC-bound,
        // ttl-capped, single-use token. The action name stays RECOGNIZED so
        // drivers get a typed, actionable refusal instead of
        // UNKNOWN_ACTION.
        return errorDoc(action, "APPROVAL_HUMAN_CHANNEL_ONLY");
    }
    if (action == "export")
    {
        const auto &last = coordinator.lastResult();
        if (!last)
            return errorDoc(action, "NO_SESSION");
        // The export payload IS the capsule document (drivers save it
        // as-is); only the surface action tag and the response `ok` are
        // added, so the usual driver check keeps working.
        doc = DeliveryAssembler().capsuleExportDocument(last->delivery);
        doc["action"] = action;
        doc["ok"] = true;
        return doc;
    }
    if (action == "timeline")
    {
        const auto &last = coordinator.lastResult();
        if (!last)
            return errorDoc(action, "NO_SESSION");
        doc["projection"] = last->projection.toJson();
        doc["ok"] = last->ok;
        return doc;
    }
    if (action == "status")
    {
        const auto &last = coordinator.lastResult();
        if (!last)
            return errorDoc(action, "NO_SESSION");
        doc = sessionSurfaceStatus(*last);
        doc["schema"] = kSessionSurfaceSchema;
        doc["action"] = action;
        return doc;
    }
    if (action == "actions")
        return sessionSurfaceActions();

    Json::Value unknown = errorDoc(action, "UNKNOWN_ACTION");
    unknown["args"] = args;
    return unknown;
}

} // namespace sicnu::agent_ops
