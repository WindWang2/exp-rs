// src/workflow/workflow_types.h
#pragma once
#include <json/json.h>
#include <functional>
#include <string>
#include <vector>
#include <unordered_map>
#include <optional>

namespace sicnu::workflow {

enum class StepKind { Operator, Interactive, Review, Composite };
enum class HostKind { TaskPanel, Workspace };
enum class SessionMode { Wizard, Expert };

struct GateDef {
  std::string require; // e.g. "hasArtifact:output", "paramNonEmpty:input"
  std::string hint;
};

struct StepUiMeta {
  double x = 0.0;
  double y = 0.0;
  std::unordered_map<std::string, bool> portAddToMap;
};

struct StepConnection {
  std::string fromStepId;
  std::string fromPort; // e.g. "output" or "result"
  std::string toPort;   // e.g. "input" or "A"
};

struct StepDef {
  std::string id;
  std::string title;
  StepKind kind = StepKind::Operator;
  std::string operatorId; // when kind == Operator
  std::vector<GateDef> gates;
  std::string artifactOnSuccess = "output"; // default artifact name from operator result["output"]
  StepUiMeta uiMeta;
  std::vector<StepConnection> inputs; // incoming dependency edges
  Json::Value params; // default or configured operator parameters
  unsigned int resourceEstimateMb = 0; // 0 = auto (estimateFromPreflight / registry fallback)
  std::string verificationPolicy; // "" = auto, "raster"/"vector"/"skip"
};

struct WorkflowDefinition {
  std::string id;
  std::string title;
  HostKind host = HostKind::TaskPanel;
  std::string workspaceKind; // classify | georef | obia | empty
  std::vector<StepDef> steps;
  /// Submission-surface provenance for the pipeline steps' run-history
  /// records (ADR 0213 follow-up): closed vocabulary {gui, cli, mcp, pi},
  /// set by the submitting entry point (CLI pipeline runner → "cli").
  /// Empty = the machinery/unknown fallback (records as gui, DECISIONS D-08
  /// of the run-history track). Pure provenance: it never touches
  /// scheduling, priority or approval.
  std::string surface;
};

struct CanRunResult {
  bool ok = true;
  std::vector<std::string> hints;
};

struct SessionSnapshot {
  std::string sessionId;
  std::string definitionId;
  std::string currentStepId;
  std::vector<std::string> completedStepIds;
  SessionMode mode = SessionMode::Wizard;
  bool dirty = false;
  long pipelineId = -1;
  Json::Value paramsByStep; // object: stepId -> params object
  std::unordered_map<std::string, std::string> artifacts; // name -> path/value
};

/// Status of an individual step as reported by the pipeline executor.
enum class PipelineStepStatus { Queued, Running, Completed, Failed, Canceled };

/// Callback that resolves step statuses for a given pipeline ID.
/// Returns a map of stepId -> status.  Injected by the app layer to keep
/// `WorkflowSession` decoupled from `TaskCenter`.
using PipelineStatusResolver = std::function<
    std::unordered_map<std::string, PipelineStepStatus>( long pipelineId )
>;

} // namespace sicnu::workflow
