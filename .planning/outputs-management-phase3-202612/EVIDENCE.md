# EVIDENCE — outputs-management-phase3-202612

Local evidence only (GOAL: never block on, trigger, or cite online CI). Every claim maps to a command + exit code.

## Phase 0

Clock: 2026-12-17 (CST, Linux host `cachyos-lts`, 16 cores / 62 GB — see AGENTS.md resource caps).

| Check | Command | Result |
| --- | --- | --- |
| fetch | `git fetch origin --prune` | exit 0 |
| new baseline | `git rev-parse origin/master` | `1797bdcf19bb256782d8f9b4c62ffb7df89c5bc5` |
| delta | `git log --oneline 239ce0303..origin/master \| wc -l` | 140 |
| gh auth | `gh auth status` | exit 0 (WindWang2, keyring) |
| PR scan | `gh pr list --state open --limit 50 --json number,title,headRefName,files` | 2 open PRs (#2582, #2566); overlap analysis in BASELINE.md §2 + DECISIONS.md D-0-3 |
| bridge drop point | `rg -n 'notifications/resources' pi/mcp_bridge.ts` | 0 hits (pre-change) |
| whitelist | `git add -n .planning/outputs-management-phase3-202612/GOAL.md` | `add '.planning/...GOAL.md'` (addable ✓; `check-ignore -v` shows only the `!` negation rule for the untracked file) |
| GOAL verbatim gate | `grep -E "尽量\|适当\|必要时\|合理\|充分\|酌情" GOAL.md \| grep -vc "grep -E"` | 0 |

Worktree: `git worktree add ../exp-rs-outputs-management-phase3-202612 -b zcode/outputs-management-phase3-202612 origin/master` → HEAD `1797bdcf19`, clean checkout (17734 files).

Subagent #1 (baseline audit): launched read-only Explore agent; report lands in REVIEW_LOG.md §Phase 0 and BASELINE.md §6. (Result pending at first-commit time; appended below on arrival, or inline-audited per the GOAL failure rule.)

`git status --porcelain` (first commit content):

```
 M .gitignore
?? .planning/outputs-management-phase3-202612/
```

## Phase 1 — WP A: bridge real-time push

Clock: 2026-12-17, ~2.5 h into the track.

Implementation:
- `pi/mcp_bridge.ts` (exclusive): inbound notification seam — `onNotificationFrame` routes every inbound notification frame (the old line-639 drop) into a bounded FIFO (`NOTIFICATION_QUEUE_CAP = 256`, drop-oldest + `droppedNotifications` counter), drained asynchronously via `setImmediate`; handler exceptions contained per frame (`handlerFailures`); queue cleared on generation change (no cross-generation replay); server capabilities captured from the initialize result (`serverCapabilities` / `pushCapable` getters).
- `pi/exp-rs-spatial.ts` (notification-handling section only): `handleServerNotification` converts `notifications/resources/updated` payloads to `exp-rs.outputs.updated` Pi session messages (shared `emitOutputDeltaMessage` with the poll path); `list_changed` → one re-list + `diffOutputResourceLists`; unknown kinds/methods → `pushStats` counters (GOAL default 2); push mode when `bridge.pushCapable` (no poll timer, baseline seeded at subscribe); fallback keeps the 2 s diff poll; `exprs_status` reports `outputs push: push|fallback-polling` + counters; `resubscribeAfterRespawn` re-issues active URIs after a respawn.
- `pi/test/fake_mcp_server.mjs`: opt-in `--push-capabilities`, `--push-trigger-uri`, `--push-trigger-kind`, `--resources-file`, `--delay-resources-list`, `--list-changed-after-list`, tools/call args `emit_notification`/`emit_notifications` (storm burst = ONE stdout write).

Verification (all exit 0 unless noted):

| Check | Command | Result |
| --- | --- | --- |
| Gate A | `node --test pi/test/r43_push_forward.test.mjs pi/test/r43_push_fallback.test.mjs` | exit 0, 14/14 pass |
| Gate A rg | `rg -n 'notifications/resources' pi/mcp_bridge.ts` | ≥ 1 (line 28) |
| Storm | `node --test pi/test/r43_push_storm.test.mjs` × 3 | 2/2 pass, stable ×3 (301-frame burst → 45 drops oldest-first, poison handler contained, bridge healthy after) |
| Pi regression | `node --test $(ls pi/test/*.test.mjs \|\| grep -v scientific_workflow_compiler_11)` | 118/118 pass ×2 consecutive runs |

Pre-existing / recorded:
- `pi/test/scientific_workflow_compiler_11.test.mjs` "capability-temporal.md is 34883 content bytes" — fails on PRISTINE `origin/master` (verified in the main checkout at `/home/kevin/projects/rs-studio/main`, 4 pass / 1 fail). Knowledge-page budget drift, untouched by this track → OUT_OF_SCOPE note.
- `pi/test/r29_t03_status_tool.test.mjs` registration-list assertions stale since phase 2 (subscription pair registered unconditionally but the two "no binary / failed start" tests pinned the pre-phase-2 list) — verified failing on pristine master, fixed here (2-line expected-list update) because the file contracts this track's status-tool surface.
- `resources_subscribe_bridge.test.mjs` poll-failure assertion updated to the fallback-conditional shape (`if (!bridge.pushCapable) stopSubscriptionWatcher();`) — semantics preserved (poll failure stops the watcher in fallback mode).
- Flake fixed in the shell, not papered over: the fallback baseline seed raced list rewrites (fire-and-forget seed) — `ensureSubscriptionWatcher` now awaits the seed inside the subscribe tool, making "baseline fixed before execute returns" the contract.

`git status --porcelain` (phase commit content):

```
 M .planning/outputs-management-phase3-202612/REVIEW_LOG.md
 M pi/exp-rs-spatial.ts
 M pi/mcp_bridge.ts
 M pi/test/fake_mcp_server.mjs
 M pi/test/r29_t03_status_tool.test.mjs
 M pi/test/resources_subscribe_bridge.test.mjs
?? pi/test/r43_push_fallback.test.mjs
?? pi/test/r43_push_forward.test.mjs
?? pi/test/r43_push_storm.test.mjs
```

## Phase 2 — WP B: session isolation

Implementation: per-connection session key `stdio-<pid>-<seq>` (file-scope counter; constructor-generated), `resourcesSessionId()` / `setResourcesSessionId()` / `dropResourcesSession()` seams (mcp_server.{h,cpp}); subscribe/unsubscribe branches address the current key; destructor drops its own session. `tests/test_mcp_resources_sessions.cpp` + CMake target (McpServer TU compiled in, same recipe as test_mcp_resources_subscribe).

| Check | Command | Result |
| --- | --- | --- |
| Gate B | `ctest -R test_mcp_resources_sessions -j1` | 100% passed (dual-instance distinct keys + no cross-notify; one session's unsubscribe/drop leaves the other intact; 64-cap per session; Qt-free table facts) |
| regression | `ctest -R test_mcp_resources_subscribe` (recompiles mcp_server.cpp) | passed (in the 10/10 theme+subscribe run) |

## Phase 3 — WP C: archive & restore

Implementation: `output_retention.{h,cpp}` gains the production actions (Qt-free: std::filesystem + jsoncpp + output_export hashing) — `archiveOutputs` (metadata-first budget ≤ 500 files / ≤ 2 GiB, duplicate-target guard, lineage protection, per-file atomic rename, whole-batch rollback incl. created-dir cleanup, cold manifest in `sicnu.output-manifest/1` vocabulary → `outputs verify <cold-dir>` works, ledger `sicnu.output-archive/1` saved atomically), `restoreOutputs` (resolve-before-move, traversal guard, manifest rewrite, ledger rows removed, same rollback), `applyArchiveOverlay`, ledger load/save. CLI: `outputs archive|restore` subcommands with the ADR 0211 mapping (`archiveFailure`: budget/referenced/invalid-path → E-2, invalid-state/unknown-asset → E-6, io/ledger → E-3); `cli_commands.cpp` untouched. `outputs list` applies the ledger overlay (D-0-4).

| Check | Command | Result |
| --- | --- | --- |
| Gate C unit | `ctest -R test_output_retention_archive -j1` | 100% passed (move+ledger+manifest, mid-batch rollback via deterministic EISDIR trigger, referenced refusal + --force, metadata-first budget refusals, restore + manifest rewrite, traversal refusal, overlay keeps lineage/index answering, dry-run purity) |
| Gate C e2e | `ctest -R cli_outputs_archive -j1` | 100% passed (usage ×5, containment refusal E-2, dry-run, applied archive + cold verify + archived projection, restore + projection cleared) |
| cross-volume | manual replay with cold dir on /tmp (tmpfs) vs build tree | typed E-3 rollback, originals intact (EXDEV — exactly the GOAL default-2 contract) |

## Phase 4 — WP D: download center

Implementation: `DownloadCenterWidget` (`src/agent/widgets/download_center_widget.{h,cpp}`; history rows time/dest/files/size/status, open/rerun/copy-manifest actions, `sicnu.download-history/1` persistence rolling ≤ 500 via QSaveFile, `SICNU_DOWNLOAD_HISTORY` store override for offscreen tests); results panel emits `exportRecorded` on the success/partial path (records captured per launch); dock adds the `DownloadCenterTab` tab (`tr("Downloads")`), wires `exportRecorded → recordExport` and `rerunRequested → resolve ids via AgentServices + startExportToDirectory` (no second export implementation).

| Check | Command | Result |
| --- | --- | --- |
| Gate D ctest | `ctest -R test_download_center -j1` | 100% passed (history fields, persistence round trip + rolling cap 500, open/rerun/copy signals incl. clipboard payload, out-of-range refusals) |
| Gate D rg | `rg -n 'DownloadCenterTab' src/agent/agent_copilot_dock_widget.cpp` | 1 |

## Phase 5 — regression + docs + i18n

| Check | Command | Result |
| --- | --- | --- |
| Gate 5 ctest | `ctest -R 'cli_outputs_fixture_setup\|test_output_catalog\|test_asset_output_tools\|test_mcp_resources\|test_results_panel\|cli_outputs\|test_output_retention\|test_download_center\|test_mcp_resources_sessions' -j1` | 100% passed out of 80 |
| Gate 5 pi | `node --test pi/test/resources_subscribe_bridge.test.mjs` | exit 0 |
| Pi full suite | `node --test $(ls pi/test/*.test.mjs \|\| grep -v scientific_workflow_compiler_11)` | 122 pass / 0 fail (the excluded file fails on pristine master — M-1) |
| Gate 6 i18n | `python scripts/check_translation_freshness.py --repo-root .` | PASS (unfinished=0<=0, new messages=0) — required translating 264+2 pending entries incl. ~253 master-drift strings (the gate FAILS on pristine master, verified) |
| Gate 6 tokens | `ctest -R test_theme_selector_parity -j1` | passed (10/10 run incl. test_mcp_resources_subscribe) |

Build evidence: `cmake --preset linux-dev` configure exit 0 (36 s); full build GREEN via a keep-going retry loop — the host toolchain (GCC 16.2.1 snapshot + binutils 2.47) throws TRANSIENT cc1plus/ld segfaults on large TUs (~1 per 150–300 steps; every retry of a failed step succeeded; one segfault had corrupted `libqgis_core.so` mid-write → detected via readelf, deleted, relinked). All 7 real defects found by the build were in this track's code and were fixed (missing include ×2, QStringLiteral on a constant, Q_UNUSED in a Qt-free TU, scope of the session-key counter, private qEnvironmentVariableSet API, missing output_export.cpp in a test target, missing ledger overlay wiring in `outputs list`).

`git status --porcelain` (phase 2-4 commit content): appended below after the commits.





## Phase 6 — cross-review

(appended during Phase 6)

## Phase 7 — fixes

(appended during Phase 7)

## Phase 8 — rebase + PR

(appended during Phase 8)

## OUT_OF_SCOPE (findings recorded, not fixed in this track)

- 导出加密 (carried from phase 2; still no crypto primitives — re-verified in Phase 0 audit).
- (appended as found)
