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
8. **跨项目视图（GOAL 05 WP A）.** The per-project sharding of
   `sicnu_run_record` stays authoritative; a read-only aggregation
   (`aggregateRunHistory`, `run_record_export.{h,cpp}`) merges the recent
   projects' governance DBs (session recent-projects + the open workspace,
   deduped, ≤30 volumes, newest 1,000 rows per volume) into one
   newest-first view. Every volume opens with `openReadOnly` semantics
   (`SQLITE_OPEN_READONLY` + `query_only`, no file/table/WAL creation, gov_meta
   forward-tolerance); an unreadable volume (corruption, missing table, newer
   schema) is skipped and reported — never fatal, never written. Aggregated
   rows are a view-layer projection (`AggregateRunRecord` = record + project
   path/label) and are never persisted; write actions (pin/rerun/prune) stay
   on the single-project view. (Placed verbatim from the
   "Pending ADR amendment" holding section in `docs/adr/README.md`, which
   this placement retires.)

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
  **Both closed by GOAL 05 (`zcode/foundation-test-portability-and-
  provenance-202612`, ADR follow-up section update):** (1) the submission
  surface now rides `WorkflowDefinition::surface` (closed vocabulary, set by
  the CLI pipeline runner — including the resume path — and consumed at the
  single TaskCenter write point; empty keeps the machinery fallback, and the
  tag never touches scheduling, priority or approval); (2) `McpServer::start`
  installs the process-wide store-path provider (`AgentServices::
  workspaceService` → governance DB), so MCP-process records persist across
  sessions with the memory-only fallback intact when no workspace is open.
  Regressions: `test_processing_ocr_p1_surface`, `test_agent_ocr_p1_mcp_persist`.
- Related work: GOAL 05's `sicnu.output-index/1` (executionId → assetIds)
  provides the live output view; the record keeps only the at-terminal
  count snapshot, and the panel links to the authoritative panel instead of
  duplicating it.

## Review hardening (Phase 7, reviews #2/#3 in REVIEW_LOG.md)

The adversarial and standards reviews drove these refinements; each is
behavior-covered in the run-history suites.

- **Param summary is lossless for non-paths.** Only absolute-looking paths
  (leading `/` or `\`, or a `X:\`/`X:/` drive prefix) are basename-reduced;
  relative paths, raster-calculator expressions and dates stay verbatim.
  Reduced entries carry the additive `pathReduced` flag in
  `paramSummary[].pathReduced`, and the rerun drift dialog lists every such
  entry ("recorded as the file name … — confirm the data source in the
  current workspace") before a resubmission is allowed — a basename alone
  cannot reproduce the original absolute path, so the confirmation is the
  contract (DECISIONS D-13 sibling ruling for reruns).
- **Value-level secret scrubbing.** Log-tail lines and non-path parameter
  strings pass `scrubSecretText` (`password=…`-style assignments and URI
  user info → `[redacted]`; per-line bound 500 chars); the terminal
  `metrics` snapshot is redacted recursively by credential-like key.
  Credential-key matching normalizes case and `-`/`_`, so `privateKey` and
  `PRIVATE-KEY` hit the same stems as `private_key` (both implementations —
  run records and conversation exports).
- **Placeholders are never resubmitted.** `null`/`array`/`object` and
  `[redacted]` entries are omitted from rerun params and listed as drift
  entries instead of riding the resubmission as literal strings.
- **Store resilience.** `open` swaps in the new connection only on success
  (a failed workspace switch never degrades the previous DB to
  session-local); dedup uses `INSERT OR IGNORE` plus a winner re-select, so
  a cross-process dedup race is a successful dedup, not a warning; the
  terminal hook is catch-all isolated — a throw degrades to the warning
  sink and can never break task-completion delivery; memory-fallback dedup
  is first-write-wins, identical to the DB path; execution-id search is
  case-insensitive on both paths.
- **CLI never creates or mutates.** `history` requires the resolved store
  file to exist and opens it with `SQLITE_OPEN_READONLY` + `query_only`;
  it never creates the file/table/indexes, switches WAL mode or appends.
  Missing store, unreadable store and a DB without the run-history table all
  exit `E-6:INVALID_INPUT` (a "run the algorithm once from the application"
  hint for the missing-schema case), aligned with the published exit-code
  table and the `outputs` family (exit 3 left this family; DECISIONS D-14).
  The dead constant `volatile` flag was removed from the CLI envelope
  (`data` is `{records, count}` / `{record}`).
- **Message-anchored fork granularity** (DECISIONS D-13): the session
  workbench lists the source checkpoint's leaf-chain message anchors
  (`listMessages`) and the Branch action carries the selected message id.
  `forkConversation` retains exactly that message's ancestor entries, sets
  the derived `leafId` to the selected message and saves a NEW binding;
  the source file bytes are never rewritten. A missing/off-chain anchor
  refuses with `checkpoint_fork_message_invalid`, and the UI points to the
  most recent valid checkpoint. Export path scrubbing anchors candidates to
  token starts (string start / whitespace / quote / open bracket), so
  nested URL paths (`https://host/data/scene.tif`) survive whole while
  embedded machine paths still reduce to basenames.
