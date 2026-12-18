// src/agent/harness/plan_tools.h
#pragma once

#include "agent_plan.h"

#include "agent/autonomy/autonomy_decision.h"

#include "../spatial_tools/spatial_tool.h"

#include <workflow/workflow_run.h>

#include <json/json.h>

#include <memory>

namespace sicnu::agent::harness {

/// Registers the plan lifecycle tools (mission Phases 5-10, 13):
///   harness:preflight     deterministic scientific preflight
///   harness:plan          validate + compile a plan (workflow JSON + estimates)
///   harness:execute_plan  preflight -> compile -> authoritative workflow run
///   harness:run_status    observe the real run state + verify outputs
///   harness:explain       evidence-driven explanation of a run (8.0)
/// Idempotent.
void registerPlanTools();

/// Harness 8.0 (Area E): validates a plan's identity pins against the
/// resolved datasets. Empty error = all pins hold; otherwise a typed
/// blocking error (IDENTITY_MISMATCH or the resolution failure).
HarnessError validatePlanIdentity( const AgentPlan &plan );

/// Builds the harness:run_status result document for a run: per-step
/// states, the aggregate verification verdict over the run's completed
/// outputs (FAIL can never surface as success), and the evidence sidecar
/// report. `persistEvidence` (default true) controls the evidence sidecar
/// writes, the ledger rebind, and map confirmation — observation surfaces
/// (harness:explain) pass false so they stay strictly read-only
/// (adversarial review P1). Declared here so the document contract is
/// directly testable.
Json::Value runResultDocument( const std::shared_ptr<sicnu::workflow::WorkflowRun> &run,
                               const AgentPlan *plan, bool persistEvidence = true );

/// RS14-12 autonomy gate for one harness/MCP tool invocation: classifies the
/// tool's risk via the manifest, resolves role/domain from host-injected
/// input and consults the effective policy. X-AG-05-F02: exported so the
/// workflow runners (run_workflow / resume_workflow) get the same gate the
/// plan executor has — they used to reach the engine unchecked.
sicnu::agent::autonomy::AutonomyDecision decideToolExecution( const std::string &toolId,
                                                              const Json::Value &input );

/// The execute_plan gate (kept as the named seam existing callers/tests use).
sicnu::agent::autonomy::AutonomyDecision decidePlanExecution( const Json::Value &input );

} // namespace sicnu::agent::harness
