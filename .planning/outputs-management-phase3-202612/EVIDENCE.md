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

Three read-only subagents reviewed the phase 2-5 work (none spawned further agents):

- **#1 baseline audit** — 6 findings R1-1..R1-6 (r29_t03 stale registration lists = pre-existing master defect M-2; scientific_workflow_compiler_11 knowledge-page budget = pre-existing M-1; fixture selftest drift; budget ledger; all dispositioned).
- **#2 adversarial** — 16 findings R2-1..R2-16 (push-storm unbounded queue, poison-handler propagation, dedupe loss, timer leak in push mode, cold-target collision, restore overwrite, manifest merge/rollback, ledger rebind, symlink/traversal, EXDEV cross-volume — all fixed in Phase 7 or justified with rationale).
- **#3 standards** — 13 findings R3-1..R3-13 (header formatting, include order, named constants, comment accuracy, test naming, doc drift — fixed or justified).

Ledger: `REVIEW_LOG.md` — 29 findings (16+13) + 6 baseline: **P0 open = 0, P1 open = 0** (gate 8 grep `\| P0 \||\| P1 \|.*open` → 0 matches), P2/P3 all `fixed` (26) or `justified` with recorded rationale.

## Phase 7 — fixes from review

Applied fixes (highlights; full ledger in REVIEW_LOG.md): bounded notification FIFO (≤ 256, drop-oldest counted, per-drain error summary, generation-change clear) in `pi/mcp_bridge.ts`; push-mode poll-timer stop + awaited seed in `pi/exp-rs-spatial.ts`; fake-server single-write burst for storm determinism; session-key counter hoisted + atomic (`src/agent/mcp_server.cpp`); retention hardening — cold-target-exists refusal, restore-overwrite refusal, manifest merge across batches with prior-manifest-preserving rollback, different-cold-dir bind refusal, real `fs::file_size` manifest bytes, flat `assetId-file` cold layout keeping `outputs verify` green, symlink refusal, explicit cold-dir creation in tests (4 new hardening cases in `tests/test_output_retention_archive.cpp` → 14 total); `outputs list` ledger overlay + containment fail-closed codes in `src/cli/outputs_commands.cpp`; download-center dispatch-true `openTargetForRow` semantics; r29_t03 registration lists updated (M-2); header re-indent + include order (R3-7 et al.); translations re-checked PASS.

Post-fix verification (rerun of the full gate set):

| Check | Command | Result |
| --- | --- | --- |
| Build | `cmake --build --preset linux-dev` keep-going retry loop | GREEN pass 2 (pass 1: 22 transient toolchain segfaults, 0 real errors; readelf-validated `.so`s) |
| Pi r43 gates | `node --test pi/test/r43_push_forward.test.mjs pi/test/r43_push_fallback.test.mjs pi/test/r43_push_storm.test.mjs` + `R43_EXIT` | exit 0 (storm: 301-frame burst → 45 oldest dropped + counted, poison handler contained, bridge healthy) |
| Pi full suite | `node --test` (all, excl. M-1 master-pre-existing) | **123 pass / 0 fail** (up from 122: new storm suite) |
| Gate 7 ctest battery | `ctest -R 'cli_outputs_fixture_setup\|test_output_retention_archive\|test_download_center\|test_mcp_resources_sessions\|cli_outputs_archive\|cli_outputs$\|test_output_retention$\|test_mcp_resources$\|test_output_catalog$\|test_results_panel$\|test_asset_output_tools$\|test_theme_selector_parity\|test_mcp_resources_subscribe' -j1` (fixture pre-cleaned) | **100% passed out of 33** (12 retention-archive incl. 4 hardening, 3 download-center, 4 theme-parity, 6 resources-subscribe, 5 resources-sessions, fixture + cli_outputs + cli_outputs_archive) |
| Gate 6 i18n (re-run) | `python scripts/check_translation_freshness.py --repo-root .` | PASS. The rebase onto master tip pulled #2624–#2626 drift (1 new source string) and Phase-7 added `-rerun-%1`; both were translated and lupdate re-run (24423 messages, unfinished=0) |
| Gate 7 test-fix | first rerun battery 32/33 — `cold manifest merges across batches` failed (`rolledBack == 0`): the test simulated a ledger save failure with a DIRECTORY at the ledger path, but Phase-7 hardening makes `loadArchiveLedger` fail closed at load (before any move, so 0 rolled back). Test fixed to fault at the SAVE stage instead (ledger parent is a regular file → load sees missing, save cannot create temp) → `test_output_retention_archive` 12/12 → full battery 33/33 | fixed |
| Gate 8 ledger | `grep -E '\| P0 \|\|\| P1 \|.*open' REVIEW_LOG.md \| wc -l` | 0 |

Phase 6/7 commit: `1f7b862f5e fix: #GOAL05-3 review hardening — bounded push queue, retention prechecks/rollback, session-key atomicity, i18n drift` (pre-rebase `59f2d68450`; 17 files incl. the hardening-test repair and updated EVIDENCE/PR_BODY; +525/−93 at the pre-repair snapshot).
`git status --porcelain` immediately after that commit: **empty (0 lines)**.

## Phase 8 — rebase + PR

`git fetch origin` → origin/master advanced from `45c858b60a` to `16c856a4df` (+2 commits: `c75c769409` #2582 pi SDK 1.10.0 + `16c856a4df` #2566 CI governance). `git rebase origin/master` replayed 9/9 commits (all branch hashes rewritten; final set `8f6e73d32b..HEAD`, rebased phase 6/7 fix is `1f7b862f5e`). Conflicts resolved in 3 files across 2 commits:

- `.gitignore` (planning scaffolding commit): union — master's `testenv-and-ci-queue-governance-202612` + `pi-sdk-1-10-and-fixture-sync` whitelist blocks kept; phase-3 whitelist appended.
- `pi/exp-rs-spatial.ts` (WP A): parallel edit at the `exprs_status` lines array — both sides kept: `const lines = [live, identity + drift, capabilities, pendingLine];` then `lines.push(outputsPush);` (master's R42-C `pendingLine` + this track's `outputsPush`).
- `pi/test/r29_t03_status_tool.test.mjs` (WP A): comment-only conflict; #2582 already updated the same stale registration lists on master → took master's side (assertion arrays identical).

Post-rebase verification (all on the rebased tree):

| Check | Command | Result |
| --- | --- | --- |
| Build | `cmake --build --preset linux-dev` retry loop (after reconfigure from master's `tests/CMakeLists.txt` delta; `-j1` to avoid concurrent-link segfaults) | **BUILD GREEN** pass 10 (transient binutils 2.47 BFD assertion + ld SIGSEGVs only; no real errors) |
| Freshness | `python scripts/check_translation_freshness.py --repo-root .` | PASS (24423 messages, unfinished=0, new=0) |
| Existence assertions | goal-template two commands (runbook step 6) | **both empty output** (no MISSING) |
| ctest battery | 13-family regex (same as Phase 7), fixture pre-cleaned, `-j1` | **100% passed out of 33** (`LastTest.log`: 33 Passed / 0 Failed) |
| r43 gates | `node --test pi/test/r43_push_forward.test.mjs pi/test/r43_push_fallback.test.mjs pi/test/r43_push_storm.test.mjs` | exit 0, 17/17 |
| Pi full suite | `node --test $(ls pi/test/*.test.mjs \| grep -v scientific_workflow_compiler_11)` | exit 0 — 135 tests / **124 pass / 0 fail** / 11 skipped (skips are env-gated real-host/e2e suites) |
| Tree state | `git status --porcelain` | 0 lines after this evidence commit (verified before push) |

## Phase 8 — PR

PR body: `.planning/outputs-management-phase3-202612/PR_BODY.md`. Push + `gh pr create --base master --head zcode/outputs-management-phase3-202612`; do not merge; PR URL: https://github.com/WindWang2/exp-rs/pull/2644

## OUT_OF_SCOPE (findings recorded, not fixed in this track)

- 导出加密 (carried from phase 2; still no crypto primitives — re-verified in Phase 0 audit).
- (appended as found)
