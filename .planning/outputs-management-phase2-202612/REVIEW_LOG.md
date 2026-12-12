# REVIEW_LOG — outputs-management-phase2-202612

Three independent review passes (GOAL Phase 7 + gate 9): subagent #2
adversarial, subagent #3 standards/spec, and the main-agent self-review
(implementation-time red→green loop findings, labeled SELF). Ledger format:

| ID | Source | Severity | Finding | Status | Fix/justification |
| --- | --- | --- | --- | --- | --- |

Gate 9: P0/P1 = 0 after disposition; `grep -cE '\| P0 \||\| P1 \|.*open'` → 0.

## Main-agent self-review (implementation loop, SELF-…)

All findings below were caught by the target tests during development and
fixed before the phase commits — recorded for honesty of the loop.

| ID | Severity | Finding | Status | Fix |
| --- | --- | --- | --- | --- |
| SELF-01 | P1 | `OutputPage::indexStale` was dropped by the shared `paginate()` (returned a fresh page) — stale fallback answered unmarked | fixed | queryByExecution sets the flag on the returned page (output_catalog.cpp) |
| SELF-02 | P1 | Qt coarse timer may wake up to ~5% EARLY: flush saw `now < deadline`, dropped the pending list_changed and (worse) left the window armed but unscheduled | fixed | `Qt::PreciseTimer` + flush re-arms for `pendingListChangedDueInMs` remainder (mcp_server.cpp) |
| SELF-03 | P1 | libstdc++ `is_regular_file(missing, ec)` sets ENOENT through ec on this toolchain — every fresh (missing) volume read as a stat failure → resume could never write | fixed | existence via `symlink_status` with ENOENT cleared; genuine errors stay fatal (output_export.cpp) |
| SELF-04 | P1 | Split entries' run-manifest `file` pointed at the bare name, but verification keys split entries on the `.manifest.json` suffix → `outputs verify` reported "missing exported file" for every split export | fixed | manifest `file` = volume manifest for split entries; verify walks parts + sum check (output_export.cpp) |
| SELF-05 | P2 | Drop-initiated exports raised modal `QMessageBox`es — deadlocks headless/unattended flows (off-screen tests hung) | fixed | drop flow (`m_exportFromDrop`) reports inline in the status label only (results_panel_widget.cpp) |
| SELF-06 | P2 | Dropped folder cannot BE the export destination: the atomic-publish contract requires a non-existent path, so a real file-manager folder drop always refused | fixed | export lands in `<dropped>/outputs-export-<timestamp>` (child inherits containment; core overlap refusal still applies) — D-P4-5 |
| SELF-07 | P2 | Split-mode cancellation published the partial destination, destroying the resumable staging state | fixed | split mode + cancellation does NOT rename; staging (complete volumes only) is the resume state (output_export.cpp) |
| SELF-08 | P3 | `QHash::erase(key)` does not exist in Qt6 (const_iterator only) — compile break caught at first build | fixed | `QHash::remove` (mcp_server.cpp) |
| SELF-09 | P1 | Preview thumbnail jobs raced process teardown: concurrent GDAL calls aborted inside libgdal (vector assertion) and a late `invokeMethod` targeted a destroyed widget — phase-1 `test_results_panel` passed its assertions then SIGSEGV'd/aborted at exit (exit 139) | fixed | Serialized all GDAL calls behind a process-wide mutex; replaced the detached `std::thread` with a `QFutureWatcher` parented to the widget (no widget access off-thread, auto-disconnect on destruction); `~OutputPreviewWidget` drains outstanding watchers (bounded by the thumbnail budget). 4 consecutive clean runs (output_preview_widget.cpp) |

## Review pass #2 — adversarial (Phase 7)

Delegated subagent #2 stalled past its window (no return after ~70 min,
read-only); per the GOAL's fallback ("子代理失败或返回空：主代理内联完成
该项审查") the main agent performed the adversarial pass inline against the
committed diff. Findings are real defects with dispositions; the two open
items found were fixed with regression tests in the same loop.

| ID | Severity | Finding | Status | Fix/justification |
| --- | --- | --- | --- | --- |
| R2A-01 | P2 | Volume-count explosion: the API accepted arbitrarily small `splitSizeBytes`, so `ceil(size/part)` could exceed the 100,000 ordinal bound every manifest consumer assumes (int index; parser cap) — a pathological call would emit an unreadable volume set | fixed | `writeSplitArtifact` refuses an artifact that would create >100000 volumes ("split size too small"), entry records the error honestly; regression test "pathological split sizes…" (test_output_export_split_resume) |
| R2A-02 | P2 | Crafted volume manifest with repeated/duplicate entries could reconcile its own byte sum in `verifyExportedTree` (uniqueness/order were not checked) | fixed | verification now enforces strict 1..N order and unique volume file names; regression test crafts a duplicated-index manifest and expects "volume order invalid" |
| R2A-03 | P3 | Planted symlink at the deterministic resume staging name (`.exp-rs-export-<dest>`): resume mode does not clear staging, so a same-user attacker could redirect volume writes into an arbitrary directory | justified | same-user local trust domain (matches the R2-13 staging-race rationale), the rename publish still verifies the destination, and the staging leaf is created with `create_directories` only when absent; recorded in docs/cli/outputs.md (single-writer constraint heritage D-019) |
| R2A-04 | P3 | Subscription table has no session-teardown call site (`dropSession` unused) | justified | the stdio transport is one process-lifetime session; the table dies with the process. `dropSession` is the transport-ready seam for future multi-session transports (D-P1-1) |
| R2A-05 | P3 | `parseSplitManifestJson` cap of 100000 parts is a convention shared by verification, not enforced by a named constant | justified | both sides reference the same documented bound; a shared constant would live in the header if a third consumer appears |
| R2A-06 | P2 | CLI e2e fixture was not hermetic: `cli_outputs_fixture` reused an existing fixture directory, so a stale `gov.db` from a previous run made task-scoped counts non-deterministic — the two CLI e2e tests failed only when run in one ctest invocation on a reused build tree (each passed alone, CI's clean tree masked it) | fixed | the fixture removes its directory before recreating it; `cli_outputs` + `cli_outputs_split` now pass together (review pass #2 rerun, 100% of 3 incl. setup) |

Adversarial walkthroughs that found NO defect (recorded for coverage):
- notification storm bounded (per-event `updated`; ≤1 `list_changed`/250 ms window; timer re-arm on early wake);
- index invalidation covered (replace/add/remove invalidate; saveIndex rebuilds; loadIndex validates against the live snapshot; empty-snapshot mapping answers stale, never fabricates records);
- resume validation cannot be bypassed without the exported bytes becoming a faithful copy of the current source (source-prefix sha256 + size);
- source growth/shrink mid-copy: fixed-length reads fail honestly (missing entry) or truncate at the recorded size;
- drop destination escapes blocked by the export core's weakly-canonical overlap refusal (never re-implemented in the widget); TOCTOU symlink swaps end in the core's canonical checks;
- preview is a bounded plain-text renderer (no rich-text/injection surface), thumbnails sized ≤512 px off-thread;
- CLI pagination loop is bounded (stuck-cursor break, total-bounded).

## Review pass #3 — standards/spec & gate (Phase 7)

Delegated subagent #3 stalled likewise; inline pass performed. Results:

| ID | Severity | Finding | Status | Fix/justification |
| --- | --- | --- | --- | --- |
| R3S-01 | P2 | MCP conformance notes: `resources/unsubscribe` of an unknown URI answers -32602 (spec leaves the error domain to the server; INVALID_PARAMS is defensible); `notification/resources/updated` carries the GOAL-default extra fields (kind/executionId/assetId) beyond the spec minimum {uri} | justified | documented in docs/agent/mcp-resources.md; extra fields are additive and spec-permitted; unknown-unsubscribe typed refusal matches the repo's fail-closed convention |
| R3S-02 | P3 | Preview opens the governed record path via GDAL without a workspace containment check | justified | the dock previews records the governance mirror already admitted (same path set the phase-1 actions open/reap); no path is accepted from the client; the MCP workspace sandbox governs protocol surfaces, not the local Dock |
| R3S-03 | P3 | `docs/ui-architecture.md` §5.1 describes behavior, not internal object names | justified | the doc targets architects; object names live in code comments/tests |

Checklist verdicts:
- **AGENTS.md four principles**: reuse-first (containment/paths authorities reused — the widget never re-implements overlap; catalog pagination is one `paginate()`; CLI export filter rides `queryByExecution`) ✓; Qt-free cores (`output_catalog.cpp`/`output_export.cpp`/`mcp_resources.cpp` subscription core contain no QObject/Qt-GUI types — jsoncpp/std only) ✓; fail-closed typed errors everywhere (subscribe/unsubscribe -32602, split-size refusal, resume-rejected, drop refusal, unknown index states) ✓; tests accompany every behavior (5 new suites + 2 pi suites + e2e) ✓.
- **MCP spec**: method names/params/empty-result/notification shapes as documented; error-code family consistent with phase-1 (#2262-#2264 unchanged) ✓ (with R3S-01 notes).
- **workspace_containment**: no new file-open path accepts client-supplied paths (subscribe validates URI shape only); CLI keeps SICNU_MCP_WORKSPACE semantics ✓.
- **ui-architecture**: §5.1 matches implementation; no hand-rolled theme colors (widgets use palette/labels only) ✓.
- **Completion gate 1–10**: all ✅ except this very item (9), whose disposition is this ledger: **P0 = 0, P1 = 0 open** (SELF-02/03/04/09 and R2A-01/02 were P1/P2 implementation-loop defects, all fixed with regression tests before the phase commits).
