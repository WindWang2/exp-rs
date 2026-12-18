# PLAN — outputs-management-phase3-202612

Execution order per GOAL; each phase ends with one commit + rebase (runbook steps 3-4).

## Phase 0 — Baseline (done at first commit)

- fetch + PR overlap scan + interface inventory → BASELINE.md; GOAL.md verbatim; .gitignore whitelist; first commit.

## Phase 1 — WP A: bridge real-time push

1. `pi/mcp_bridge.ts`:
   - Parse server capabilities from the initialize result (`resources.subscribe`).
   - Inbound notification seam: replace the line-639 drop with a typed dispatch — `notifications/resources/*` frames go to an `onNotification` handler through a bounded FIFO queue (cap 256, drop-oldest + counter, async drain, exceptions contained); other notification methods ignored; queue cleared on generation change (no cross-generation replay).
   - Expose `serverCapabilities`, `pushCapable`, `droppedNotifications`, `receivedNotifications` for shell + tests.
2. `pi/exp-rs-spatial.ts` (notification-handling section ONLY — track-03 overlap respected):
   - Register the handler at bridge construction; convert `notifications/resources/updated` payloads to `exp-rs.outputs.updated` Pi session messages (same shape as the poll path).
   - `list_changed` → one on-demand `resources/list` diff → deltas (reuses `diffOutputResourceLists` + snapshot).
   - Unknown `kind`/method → ignore + counter. Push mode when `bridge.pushCapable`; fallback to the 2 s poll otherwise (`push: fallback-polling` in `exprs_status`); re-subscribe active URIs after a respawn (generation ≥ 2).
3. Tests: extend `fake_mcp_server.mjs` (`--push-capabilities` initialize capability, `resources/subscribe` bookkeeping, scripted notification emission); `pi/test/r43_push_forward.test.mjs` (push → session message), `r43_push_storm.test.mjs` (backpressure cap + drop counter), `r43_push_fallback.test.mjs` (no capability → poll fallback + status flag). Source-level contracts: `rg 'notifications/resources' pi/mcp_bridge.ts` ≥ 1.

## Phase 2 — WP B: session-key isolation

1. `src/agent/mcp_server.{h,cpp}` (resources/subscribe branch scope): per-connection session id replaces the `"stdio"` constant (unique per McpServer instance); `dropSession` teardown seam; session id accessor for tests.
2. `src/agent/mcp_resources.{h,cpp}`: expose the smallest seam the isolation test needs (per-session subscriber query) without changing wire behavior.
3. `tests/test_mcp_resources_sessions.cpp` + CMake target `test_mcp_resources_sessions`: two sessions subscribe/dis unsubscribe independently — no cross-talk, single-session unsubscribe leaves the other intact, cap is per-session, dropSession is scoped.

## Phase 3 — WP C: archive & restore

1. `src/processing/framework/output_retention.{h,cpp}` (Qt Core only, following the retention_records precedent):
   - `ArchiveRequest`/`ArchiveResult` + `archiveOutputs(...)`: batch ≤ 500 files / ≤ 2 GiB; per-file atomic `QFile::rename` into the cold dir (relative path recorded); any failure → full rollback (moved files restored) + typed error; lineage-referenced records refused unless force; writes ledger `sicnu.output-archive/1` (assetId, original path, cold relative path, archivedAtMs, batch manifest sha256) next to the project; batch manifest (sha256 per file) written into the cold dir.
   - `restoreOutputs(...)`: moves files back from the cold dir to the recorded original paths, removes ledger entries, updates the batch manifest; same atomicity/rollback discipline.
   - `loadArchiveLedger` / ledger overlay helper so `outputs list` can project `state=archived` without touching read-only scope (governance collector keeps its own vocabulary).
2. `src/cli/outputs_commands.{h,cpp}`: `outputs archive <project> (--execution=<id> | --older-than=<days>) --dest=<dir> [--dry-run] [--force]`; `outputs restore <project> --asset=<id>[,...]`. ADR-0211 exits: InvalidInput (usage/unknown ids/over-limit), ValidationFailure (dest inside asset root / referenced without --force / budget), ExecutionFailure (IO rollback). `cli_commands.cpp` untouched (dispatcher already routes by `kKnownSubs`).
3. Tests: `tests/test_output_retention_archive.cpp` (Qt Core: move/rollback/referenced-refusal/ledger round trip/restore/path traversal refusal); `tests/cli_outputs_archive.py` + CMake registration `cli_outputs_archive` over the shared fixture (archive → list --state=archived shows entries; restore → file back at original path; referenced refusal; cross-volume rollback simulated at the unit level).

## Phase 4 — WP D: download center

1. `src/agent/widgets/download_center_widget.{h,cpp}` (class `DownloadCenterWidget`): table of export history rows {finishedAtMs, dest, fileCount, sizeBytes, status, manifestPath}; actions: open destination folder (QDesktopServices), re-run export, copy manifest path; persistence `sicnu.download-history/1` JSON (rolling ≤ 500) under QSettings-managed user data dir.
2. `src/agent/agent_copilot_dock_widget.{h,cpp}`: add the tab (objectName `DownloadCenterTab`); refresh triggered by export-completed events from the results panel surface.
3. `src/agent/widgets/results_panel_*.{h,cpp}`: emit/export-completion hook the center subscribes to (smallest change; no behavior change to existing flows).
4. Tests: `tests/test_download_center.cpp` + CMake `test_download_center` (history write/read/rolling cap, open-target signal, re-run signal, copy-manifest signal).

## Phase 5 — Regression + docs + i18n

- Full targeted regression per Completion gate 5-6; translations (`resources/translations/*.ts`) via lupdate; docs: `docs/agent/mcp-resources.md` (push + fallback), `docs/cli/outputs.md` (archive/restore), `docs/ui-architecture.md` (download center contract).

## Phase 6 — Cross-review (3 read-only subagents)

- #2 adversarial (storm/backpressure, session-key collision, archive atomicity/cross-volume, restore path traversal, sensitive-path display); #3 standards/spec (AGENTS.md 4 rules, MCP spec, workspace containment, ADR 0211, completion gate audit). Subagent #1 already ran in Phase 0; its report lands in REVIEW_LOG.md. If any fails/returns empty → inline review + EVIDENCE.md note (no extra slots).

## Phase 7 — Fix findings

- P0/P1 must be 0; P2/P3 fixed or justified in REVIEW_LOG.md.

## Phase 8 — Rebase + docs sync + PR

- Existence assertions (goal-template §存在性断言), push, `gh pr create` with PR_BODY.md (must contain 未完成工作包 section), report URL, stop. Do not merge.
