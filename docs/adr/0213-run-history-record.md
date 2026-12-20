# ADR 0213: Run history — persisted cross-session run records at the TaskCenter terminal chokepoint

Status: accepted · Branch `zcode/feature-run-history-center-202612` · Baseline `origin/master@07758c42c` · GOAL 04 (run history center)

## Context

Executions had no cross-session memory: the Workbench 7.0 processing history
(`ProcessingHistoryModel`, §17) is an in-memory projection of TaskCenter and
WorkflowRunCoordinator — restart discards it, the CLI has no access, and
nothing links a run back to its parameters, log tail, metrics or committed
outputs. Agent-facing surfaces (GUI dialogs, CLI pipelines, MCP, copilot/Pi)
all converge on TaskCenter, but no seam recorded terminal executions
durably.

## Decision

**One record per Task Center execution, written exactly once at the
terminal-transmission chokepoint.** Schema `sicnu.run-record/1`
(`run_record.{h,cpp}`, Qt-free): executionId (wire form `task-<taskId>`,
byte-frozen), algorithmId, sanitized paramSummary (key + type + redacted
value; path values keep only the basename; credential-like keys →
`[redacted]`; numbers via shortest round-trip), status
(`completed|failed|canceled`), epoch-ms `startedAtMs`/`finishedAtMs`
(JSON double ↔ qint64 — the #51 governance-DB precision lesson),
outputCount (committed-asset snapshot at terminal), parentExecutionIds,
surface ∈ {gui, cli, mcp, pi}, pinnedAtMs, plus additive `logTail`
(≤200 lines) and `metrics` fields under the same /1 schema.

1. **Single write point.** `TaskCenter::fireTaskCompletionCallbacks` is the
   only place every terminal transition crosses (GUI dialogs enqueue
   directly, CLI pipelines submit directly, MCP/copilot/Pi via the
   dispatcher→ExecutionPlane→TaskCenter path). The write never affects the
   task state; failures degrade to an injectable warning sink that the app
   forwards to the notification center (the GOAL 02 `setRetentionDryRunSink`
   pattern). The function no longer returns early when no completion
   callback is registered — unobserved tasks still record.
2. **Surface provenance.** TaskCenter's `source` tag is mapped onto the
   closed surface enum (interactive tags → gui, `cli` → cli, `mcp` → mcp,
   copilot `agent`/`pi` → pi). Dispatcher-mediated flows carry a
   submit-time note (`noteTaskSurface`, written by
   `ToolCallDispatcher::submitParsed` from the dispatcher's `mSourceTag`)
   that wins over the generic tag, because the dispatcher knows the exact
   per-flow origin. Machinery tags (`workflow`/`plane`/`dispatcher`) and
   unknown tags map to gui — a known limitation for CLI-initiated pipeline
   steps, whose per-step tagging would require files outside this track's
   write scope.
3. **CLI `run` is out.** Direct adapter execution has no Task Center
   execution identity; fabricating one would break the byte-frozen
   `task-<taskId>` provenance contract. CLI-surface history comes from
   pipeline steps (which do have task ids).
4. **Store = additive table in the governance DB** (`sicnu_run_record`,
   WAL + busy_timeout + gov_meta forward-tolerance — the GOAL 02
   NotificationStore pattern; the shared GovernanceStore schema is
   untouched). 10,000-record rolling cap dropping oldest-unpinned first;
   pinned rows survive. A session-local in-memory fallback keeps the panel
   working when no governance DB is open (surfaced as "volatile").
5. **Rerun reuses the original seam.** Parameters are reconstructed from the
   sanitized summary (typed by the recorded type); the schema-drift list
   compares the summary against the CURRENT descriptor input ports
   (unregistered algorithm, missing required ports, drifted port types) and
   a confirmation dialog with cancel-as-default gates the resubmission.
   Resubmission goes through `TaskCenter::enqueueTask` — the same path as
   the original GUI submission, same approval gates, no new execution path.
   A rerun lands as its own execution (own task id, own record); the
   original record is never rewritten.
6. **Interaction/canvas tool calls are not runs.** The dispatcher's inline
   sentinel path never reaches TaskCenter and produces no record — spatial
   interactions are not executions.
7. **Copilot sessions.** The conversation workbench rides the existing Pi
   checkpoint store: envelope-facts listing, forking derives a NEW
   conversation file (same history, new conversation id; the source bytes
   are never rewritten; interrupted/unacknowledged markers refuse the fork),
   and export produces redacted `sicnu.conversation-export/1` Markdown and
   JSON from the same document (credential-like keys masked,
   machine-absolute paths reduced to basenames, URL schemes preserved). The
   export payload reaches only an operator-chosen file.

## Consequences

- Restart-safe parameter recall ("what parameters did last week's
  classification use") and one-click rerun with schema-drift awareness.
- The four surfaces share one history; the panel (`RunHistoryDock`), the
  CLI (`history list|show`, ADR 0211 contract) and the outputs link (jump
  to the copilot Outputs tab for the same execution) are thin shells over
  one Qt-free core (`Sicnu::run_history_core`).
- Known limitation (P3, documented): CLI-initiated pipeline steps record as
  surface gui; per-step provenance would need tagging inside the pipeline
  runner (out of write scope). MCP-server-process records stay session-local
  unless the process opts into a governance DB (mcp_server.cpp is outside
  this track's write scope).
- Related work: GOAL 05's `sicnu.output-index/1` (executionId → assetIds)
  provides the live output view; the record keeps only the at-terminal
  count snapshot, and the panel links to the authoritative panel instead of
  duplicating it.
