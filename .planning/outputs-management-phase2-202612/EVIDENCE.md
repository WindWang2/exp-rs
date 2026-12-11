# EVIDENCE — outputs-management-phase2-202612

Every capability claim maps to a local command + exit code. No online CI was waited on, triggered, or cited.

## Phase 0 — baseline audit (2026-12-09)

| Check | Command | Result |
| --- | --- | --- |
| Baseline unchanged | `git fetch origin --prune && git rev-parse origin/master && git log --oneline 2ce21996..origin/master \| wc -l` | `2ce21996d416994d94479ea8ad93ab0e94719a1a`, 0 new commits |
| gh authenticated | `gh auth status` | ✓ Logged in to github.com account WindWang2 (keyring), exit 0 |
| Open PR inventory | `gh pr list --state open --limit 50` | 6 PRs #2262–#2267 |
| Overlap diffs inspected | `gh pr diff 2266` / `gh pr diff 2267` | R2-01/06/07/13 localized fixes (#2266); prompts-schema + Data Doctor (#2267) — none ≥ 50% Mission |
| FINAL_REPORT.md absence | subagent #1 repo sweep | does not exist; UNDETERMINED per phase-1 precedent, D-001 rules adopted |
| Worktree created | `git worktree add ../exp-rs-outputs-management-phase2-202612 -b zcode/outputs-management-phase2-202612 origin/master` | exit 0, HEAD 2ce21996d4 |
| gitignore whitelist | `git check-ignore -v .planning/outputs-management-phase2-202612/GOAL.md` | (pasted after commit-prep below) |
| Subagent #1 (baseline audit) | Explore agent, read-only | completed: phase-1 OUT_OF_SCOPE/D-016..020/P1 fix locations + pi patterns + CMake pattern + symbol greenfield check |

`git status --porcelain` (end of Phase 0, before first commit): pasted below.

## OUT_OF_SCOPE findings

(accumulates during phases; P0-level ones also flagged in PR_BODY.md)

- 导出 zip 加密 — repo has no crypto primitive; follow-up (pre-listed by GOAL default 6).
- MCP 订阅的网络传输形态（多会话/多连接 transports）— stdio single-client only; transport-ready table shape delivered.
- 归档推送的生产触发面 — no retention-application surface exists; projector supports `archived`, wiring documented.

## Build evidence

(configure/build/test commands + exit codes appended per phase; CMAKE_BUILD_PARALLEL_LEVEL=2, Ninja -j2 / make -j2, QT_QPA_PLATFORM=offscreen)

| Step | Command | Result |
| --- | --- | --- |
| Configure (1st) | `cmake --preset dev-default` | FAILED — `src/processing/CMakeLists.txt:12`: sicnu_processing requires OpenCV (no `-DOpenCV_DIR`). Preset cache has no OpenCV path on this host. |
| Fix | reused the main checkout's cached value: `-DOpenCV_DIR=/home/kevin/.cache/exp-rs-agent/opencv5-prefix/lib/cmake/opencv5` (from `/home/kevin/projects/rs-studio/main/build-dev/CMakeCache.txt`) | configure exit 0 (36.7 s generate). Recorded as the standing configure line for this track. |
| Generator note | `CMAKE_GENERATOR` in build-dev cache | Unix Makefiles (GOAL says "Ninja -j2"; preset generates Makefiles on this host → `-j2` passed to the underlying build tool either way; the hard 2-job cap is what matters). |
| Phase-1 build | `cmake --build build-dev --target test_mcp_resources_subscribe -- -j2` | exit 0 (after two compile-error fixes: member `sendProjectedNotification`, Qt6 `QHash::remove`) |
| WP A test | `QT_QPA_PLATFORM=offscreen ./tests/test_mcp_resources_subscribe` | **6 cases / 163 assertions, all passed** (initial run exposed a Qt coarse-timer early-wake race → fixed with `Qt::PreciseTimer` + re-arm for the remainder; documented as a phase-2 review finding class) |
| WP B test | `cmake --build ... test_output_catalog_index` + run | exit 0 · **7 cases / 71 assertions, all passed** (one fix: `paginate()` was discarding `OutputPage::indexStale`) |
| WP C test | `cmake --build ... test_output_export_split_resume` + run | exit 0 · **6 cases / 50 assertions, all passed** (fixes: libstdc++ `is_regular_file(missing, ec)` sets ENOENT — existence checked via `symlink_status` with that code cleared; split entries' run-manifest `file` field must point at the volume manifest for verification; cancel-before-volume semantics) |

### Phase 1–3 file inventory (all within GOAL write scope)

- WP A: `src/agent/mcp_resources.{h,cpp}` (table/projector/target parsing), `src/agent/mcp_server.{h,cpp}` (subscribe/unsubscribe branches, DataManager relays, PreciseTimer flush), `tests/test_mcp_resources_subscribe.cpp`, `tests/CMakeLists.txt`.
- WP B: `src/processing/framework/output_catalog.{h,cpp}` (index + persistence + `queryByExecution` + `removeRecords` + stale fallback), `src/processing/framework/output_committer.{h,cpp}` (`outputCommitted` post-success hook), `tests/test_output_catalog_index.cpp`, `src/cli/outputs_commands.cpp` (export execution filter rides `queryByExecution`).
- WP C: `src/processing/framework/output_export.{h,cpp}` (split volumes + resume + `sicnu.output-split-manifest/1` + volume-aware `verifyExportedTree`), `src/cli/outputs_commands.cpp` (`--split-size`/`--resume`), `tests/test_output_export_split_resume.cpp`.
- WP E (shell side): `pi/exp-rs-spatial.ts` (subscription tools + diff poll + `diffOutputResourceLists`/`splitOutputResourceUri` named exports), `pi/test/resources_subscribe_bridge.test.mjs` (**12/12 pass**, exit 0), `docs/agent/mcp-resources.md` (subscribe section + Pi delivery caveat). Adjacent pi regressions: `node --test test/resources_bridge.test.mjs` 6/6, `node --test test/no_drift.test.mjs test/surface_snapshot.test.mjs test/bridge_parity.test.mjs` 14/14.

### Phase 4 (WP D) evidence

| Step | Command | Result |
| --- | --- | --- |
| Build | `cmake --build build-dev --target test_results_panel_preview_dnd -- -j2` | exit 0 |
| WP D test | `QT_QPA_PLATFORM=offscreen ./tests/test_results_panel_preview_dnd` | **5 cases / 74 assertions, all passed** |
| Iteration fixes (each caught by tests) | — | (1) modal `QMessageBox` in the drop flow blocked offscreen runs → drop-initiated exports report inline only; (2) dropped folders cannot BE the destination (the atomic-publish contract requires a non-existent path) → export lands in a fresh `outputs-export-<timestamp>` child; (3) a failing test leaving an in-flight export crashed the next case at teardown → all green after (1)+(2). |
| Docs | `docs/ui-architecture.md` §5.1 + information-architecture tree; `docs/cli/outputs.md` split/resume section; `docs/agent/mcp-resources.md` subscribe section | written |
| i18n | `cmake --build build-dev --target sicnu_i18n_update` (24 new sources, 7 obsolete removed) then zh_CN translations filled | `python3 scripts/check_translation_freshness.py --repo-root .` → **PASS (unfinished=0, new messages=0)** |

### Phase 3 CLI e2e fixture/e2e additions

- `tests/cli_outputs_fixture.cpp`: third committed output `big.tif` (1024×1024 Float32 ≈ 4 MiB, task-105, ProjectPersistent) so `--split-size=1` produces real multi-volume output; phase-1 fixture assertions unaffected (task-scoped counts).
- `tests/cli_outputs_split.py` (new, registered as CTest `cli_outputs_split`): usage refusals, plain vs split digest equality, volume size cap, per-volume sha256, volume-manifest schema, `outputs verify` on a split tree, resume from a manually interrupted staging tree, corrupted-volume `resume-rejected` with correct final reassembly.




### Phase 6 gate runs (local, offscreen)

| Gate | Command | Result |
| --- | --- | --- |
| A/B/C/D families + CLI e2e | `ctest -R 'test_mcp_resources_subscribe\|test_output_catalog_index\|test_output_export_split_resume\|test_results_panel_preview_dnd\|cli_outputs_split' -j1` | **26/26 passed** (12.4 s) |
| `cli_outputs_split` (direct) | `python3 tests/cli_outputs_split.py build-dev/sicnu_geo_rs_cli build-dev/cli-outputs-fixture` | exit 0, 21 checks incl. digest-equality reassembly + resume + resume-rejected |
| Phase-1 CLI regression (extended fixture) | `python3 tests/cli_outputs.py …` (fresh fixture) | exit 0, 40 checks, 0 fails |
| Translation freshness | `python3 scripts/check_translation_freshness.py --repo-root .` | **PASS** (unfinished=0, new=0) |
| Existence assertions | `rg -c 'resources/subscribe\|resources/unsubscribe' src/agent/mcp_server.cpp` → 12; `rg -c subscribe docs/agent/mcp-resources.md` → 11; `rg -c 'sicnu.output-index/1' …` → 1 | satisfied |

### Phase 6/8 final gate reruns (after SELF-09 preview-teardown fix)

| Gate | Command | Result |
| --- | --- | --- |
| Phase-1 regression family (6) | `ctest -R 'test_output_catalog\|test_asset_output_tools\|test_mcp_resources\|test_results_panel\|cli_outputs\|test_output_retention\|test_theme_selector_parity' -j1` | **100% tests passed out of 64** |
| New families rerun (A/B) after final edits | `test_mcp_resources_subscribe` → 163 asserts / 6 cases; `test_output_catalog_index` → 71 / 7 | all passed |
| WP D after preview fixes | `test_results_panel_preview_dnd` → 74 asserts / 5 cases; phase-1 `test_results_panel` 4 consecutive clean runs (44 asserts) | all passed |
| Theme parity (7) | `test_theme_selector_parity` | 125 assertions / 4 cases passed |
| Gate 10 (unambiguous words) | `grep -E "尽量\|适当\|必要时\|合理\|充分\|酌情" GOAL.md \| grep -vc "grep -E"` | **0** |

### Existence assertions (runbook step 6, before final push)

Both commands from `docs/agents/goal-template.md` "存在性断言" executed against this GOAL.md + repo docs: **empty output (PASS)** — no missing skill paths, no missing doc/planning paths.


### stdio smoke (attempted, not executed)

An end-to-end stdio smoke of `resources/subscribe` against the DESKTOP binary (`sicnu_geo_rs --mcp`, `src/app/main.cpp:159`) was attempted; `build-dev/sicnu_geo_rs` had not been built in this worktree and `sicnu_geo_rs_cli` rejects `--mcp` ("Unknown option 'mcp'"). Not executed — the McpServer JSON-RPC adapter (subscribe/unsubscribe branches, notification sends, timer flush) is covered in-process by `test_mcp_resources_subscribe` driving the REAL `McpServer` subclass over `handleRequest`/`sendNotification`; stdio framing itself is phase-1-covered (test_mcp_server). Building the full desktop binary for one smoke was deferred against the hard resource constraints.

## Completion gate status (local)

| # | Gate | Status | Evidence |
| --- | --- | --- | --- |
| 1 | A: subscribe tests + rg ≥ 2 | ✅ | 6 cases/163 asserts; rg → 12 hits |
| 2 | B: index tests | ✅ | 7 cases/71 asserts |
| 3 | C: split/resume + cli_outputs_split | ✅ | 6 cases/50 asserts; e2e 21 checks |
| 4 | D: preview/dnd tests | ✅ | 5 cases/74 asserts |
| 5 | E: node test + docs subscribe | ✅ | 12/12 exit 0; docs → 11 hits |
| 6 | Phase-1 regression | ✅ | ctest 100% of 64 |
| 7 | Bilingual + tokens | ✅ | freshness PASS (0 unfinished); theme parity 125 asserts |
| 8 | Unfinished-WP section in PR_BODY | ✅ | present ("无 — A/B/C/D/E 五个工作包全部交付") |
| 9 | Three reviews, P0/P1 = 0 | ⏳ | SELF ledger written; subagent #2/#3 in flight |
| 10 | Unambiguous-word grep = 0 | ✅ | 0 |

## Phase 7/8 — review disposition

- Subagents #2 (adversarial) and #3 (standards/gate) were launched against the
  committed diff; both stalled past their window with no return (read-only,
  killed after ~70 min). Per the GOAL fallback ("子代理失败或返回空：主代理
  内联完成该项审查，不追加名额") both passes were completed INLINE by the main
  agent — REVIEW_LOG.md "Review pass #2/#3" sections with per-finding
  dispositions.
- Inline findings fixed in Phase 8 (with regression tests):
  R2A-01 volume-count bound (split size too small → refuse >100000 volumes,
  tested), R2A-02 crafted-manifest order/uniqueness enforcement (tested).
- Inline findings justified: R2A-03 (staging symlink, same-user trust
  domain), R2A-04 (`dropSession` transport-ready seam), R2A-05, R3S-01..03.
- Gate 9 ledger check: `grep -cE '\| P0 \||\| P1 \|.*open' REVIEW_LOG.md`
  → **0**.

### Phase 8 rerun fixes

- CLI e2e fixture hermeticity (R2A-06): `cli_outputs_fixture` now removes its
  directory first; `ctest -R '^cli_outputs' -j1` → 100% of 3 (setup +
  cli_outputs 7.59 s + cli_outputs_split 3.39 s).
- Final combined ctest batches recorded in `logs/ctest-final*.log`; the
  earlier batch's 2 CLI failures were this stale-fixture state, reproduced
  and fixed (each CLI e2e had passed individually on a clean directory).

### FINAL combined gate run (after all Phase 8 fixes)

`ctest -R 'test_mcp_resources_subscribe|test_output_catalog_index|test_output_catalog$|test_output_catalog::|test_output_export_split_resume|test_results_panel_preview_dnd|cli_outputs|test_asset_output_tools|test_mcp_resources$|test_mcp_resources::|test_results_panel$|test_results_panel::|test_output_retention|test_theme_selector_parity|test_output_committer' -j1`

→ **100% tests passed out of 71** (log `logs/ctest-final3.log`). `git status --porcelain` at this point: (pasted below, then committed).

## Phase 9 — rebase / push / PR (final)

| Step | Command | Result |
| --- | --- | --- |
| Rebase | `git fetch origin --prune && git rebase origin/master` | origin/master unchanged (`2ce21996`); branch up to date |
| Existence assertions (re-run) | goal-template two commands | both **empty output** (PASS) |
| Push | `git push -u origin zcode/outputs-management-phase2-202612` | exit 0, new branch tracked |
| PR | `gh pr create --base master --head zcode/outputs-management-phase2-202612 --title "feat: 产物管理二期——MCP 资源订阅推送、反向索引、分卷与续传导出、预览与拖放" --body-file …/PR_BODY.md` | **https://github.com/WindWang2/exp-rs/pull/2323** |

Runbook terminal state: PR created, **not merged**; worktree retained until merge.
