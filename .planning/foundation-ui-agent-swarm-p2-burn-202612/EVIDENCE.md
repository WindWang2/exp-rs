# EVIDENCE — foundation-ui-agent-swarm-p2-burn-202612

Every claim maps to a local command + exit code. No CI evidence used or cited anywhere.

## Phase 0 — baseline audit (2026-12-16)

| Claim | Command | Result |
|---|---|---|
| origin/master at track start | `git rev-parse origin/master` | `9af771a92533e711a5f28e1cb9066afe0f567cdd` |
| Drift since GOAL snapshot | `git log --oneline 239ce0303..origin/master \| wc -l` | 60 |
| gh authenticated | `gh auth status` | exit 0, account WindWang2 |
| Open PRs | `gh pr list --state open --limit 50 --json number,title,headRefName` | `[]` (0 PRs) |
| P2 universe | 5 gists downloaded (raw.githubusercontent.com), P2 rows parsed | #2310:53, #2311:10, #2312:58, #2313:12, #2314:25 = **158** (matches advertised) |
| #2354 already in base | `git merge-base --is-ancestor 7430d1fb6b 239ce0303; echo $?` | 0 (ancestor) |
| result_lattice refs today | `rg -l 'result_lattice' src/verification src/verify src/agent_loop src/agent/harness` | 3 files (result_lattice.h, verify_status.cpp, harness_verification.cpp) |
| X-AG-04-F01 fix present | `rg -n 'Do not silently skip the declared domain' src/agent/harness/harness_verification.cpp` | present (probe-overflow → Indeterminate check at :422-427) |
| X-AG-04-F02 fix present | `rg -n 'zero constraints and would pass vacuously' src/agent/lab_grader_kernels.cpp` | present (:401-402, :466) |
| sleep raw `--root .` | `scan_sleep_assert.py --root . --json` | sleep_sites=649, sleep_assert_sites=123 (refs/=38 of them) |
| sleep tests/ pool | `scan_sleep_assert.py --root tests --json` | sleep_assert_sites=**85**, 38 files |
| ACP sites | `rg -n 'toStdString' src/agent/spatial_tools/governance_tools.cpp src/cli/outputs_commands.cpp src/agent/mcp_resources.cpp` + previous-track EVIDENCE §41-42 | governance_tools.cpp:1066, outputs_commands.cpp:370, mcp_resources.cpp:297/356 (implicit `fs::path` construction) |
| stale configure-depends | `sed -n '294,301p' src/agent/CMakeLists.txt` | 7 vendor paths incl. `vendor/pi/runtime.lock.json`, `vendor/node/runtime.lock.json`; on-disk `vendor/pi/` lacks runtime.lock.json |
| ADR 0212 exists | `ls docs/adr/ \| grep 0212` | `0212-result-lattice-shared-algebra.md` (no collision; next free = 0213) |

Resource logging: single-threaded cmake/ctest commands below run with the preset-pinned parallelism (Ninja `-j2` semantics via `CMAKE_BUILD_PARALLEL_LEVEL=2`; ctest `-j1`). This Linux host exposes RSS via `ps`; load via `uptime` — spot checks recorded alongside builds.

## Configure (exit code once, per Operating envelope)

- Configure command: `cmake --preset linux-dev` in the worktree → **CONFIGURE_EXIT=0** (log `/tmp/goalloop-p0/configure.log`, captured 2026-12-16). Preset pins Ninja; parallelism via `CMAKE_BUILD_PARALLEL_LEVEL=2` semantics (no explicit -j passed; AGENTS.md discipline).
- Resource spot-check during first build (23:51 local): `uptime` → load 7.75 (1/5/15min) on a multi-core host; `ps` shows ninja + cc1plus at expected 2-job parallelism. Below the 1.5×cores trigger; `-j2` kept.

## Round ledger

| Round | Items | Commands | Exit | Status |
|---|---|---|---|---|
| R1 | #2319 adoption widening: status_lattice.cpp + session_seams.cpp + plan_tools.cpp + lab_grader_kernels.cpp empty-spec refusal; new tests/test_verification_wave4_lattice.cpp (12 cases) | see below | — | pending |
| R1-build | First full build of the worktree (test-target closure, 3730 units) | `cmake --build --preset linux-dev --target test_verification_wave4_lattice test_map_tools_measure_crs` | 1 → 0 after fixes (one transient GCC ICE in qgslayoutrendercontext.h on the shared host + one wrong-overload call in the new test; both fixed, ICE resolved on retry) | done |
| R1-R2-RED | RED run of the five families (before production patches) | `ctest -R 'test_verification_wave4_lattice\|test_map_tools_measure_crs\|test_app_swarm_w4_21\|test_visual_analytics\|test_r14_D_vector_edit_honesty' -j1` (offscreen) | exit 8; 10 failures = 8 designed REDs + measure tolerance tightening + UI-16-F04 OOB assert crash (Qt qFatal on `ys.at(i)` — direct-run evidence) | done |
| R1-R2-GREEN | Patches applied, rebuild, re-run | ctest + direct binaries | 5 families green after relink (see above) | done |
| R2-note | Honesty family W1b timeouts | 2 pre-existing-family cases (`Facade toggleEditing stop releases…`, `Facade saveEdits on a refused commit…`) timed out in the first RED pass on the loaded shared host; isolated re-run diagnostics in flight; not caused by track edits (APP-9A edit only) | — | investigating |

## Rounds R3–R10 (summary; commands live in the round log below)

| Round | Items | Result |
|---|---|---|
| R1-R2 GREEN | lattice adoption + 6 P2 fixes | 5 families green after relink (honesty APP-9A GREEN; W1b pair timeout = baseline hang, see OUT_OF_SCOPE); committed `b25cba4fb2` (R1), `d00b380544` (R2) |
| R3 | AG-06-F03, X-AG-04-F03, AG-02-F03, AG-10-F02 | stash-RED 4/4 (harness9 temporal pair via real GTiff fixture + seeded registry; spatial failure-envelope unit; 2 source-contract pins) → GREEN; committed `7458047f10` |
| dedup | UI-14-F02 duplicate guard | upstream #2584 landed the same guard after rebase → duplicate dropped (`597bc0d6a0`); UI-14-F02 = fixed-upstream |
| R4 | UI-19-F03, UI-19-F01, UI-16-F05, X-UI-02-F03, X-UI-02-F04 | stash-RED 5/5 on w4-21 pins → GREEN 48 cases/151 assertions; committed `0e8ff4ad78` |
| R5 | X-AG-05-F02, UI-11-F04 | autonomy test compile-RED (seam absent) → GREEN 18 cases/193 assertions; w4-21 count-pin RED→GREEN; committed `b00e53f925` |
| R6 | X-UI-04-F01 | stash-RED on w4-21 pin → GREEN 50 cases/157 assertions; committed `daea9e9bc5` |
| R7 | UI-09-F03 | stash-RED on test_georef_window_rpc_mode restore assertion → GREEN 4 cases/15 assertions; committed `8a067bc92b` |
| R10-A | ACP + configure-depends | apply_r10.py: portable::toLocalPath + 5 mcp_resources conversions + 2 boundary comments; cmake/PiRecipe.cmake created, src/agent/CMakeLists.txt block relocated; gates #4/#5 greps verified (0 hits runtime.lock.json; all hits = toLocalPath) |
| R10-B | sleep replacements | 59 → 49 scan_sleep_assert.py --root . sites: 10 replaced with sicnu_test::waitUntil (honesty ×5, render-settlement ×2, qgis_display_manager, workbench_full_shell, mixed_swarm_w1_28); 49 remaining = 44 negative-oracle + 5 deadline-loop (sleep_final.tsv, 0 positive pairs) |

## Baseline-hang OUT_OF_SCOPE (recorded, not caused by this track)

test_r14_D_vector_edit_honesty cases "Facade toggleEditing stop releases the DataManager Edit Lease (W1b)" and "Facade saveEdits on a refused commit keeps the lease and the buffer (W1b)" hang at their 300 s ctest timeout on this host BEFORE any track patch was applied (first RED pass). They are unrelated to the track's edits (only APP-9A's .arg line touches the tested path). Recorded as a pre-existing baseline hang; not fixed here.

## Scratch-dir incident

/tmp/goalloop-p0 was wiped mid-track by an external cleanup; all patch scripts/ledgers were rebuilt under ~/.cache/goalloop-p0 (symlinked back to /tmp/goalloop-p0). No production work was lost: all edits are committed; the triage ledger is committed in .planning/.../triage_subagent1.tsv.

## git status --porcelain snapshots

(first commit)

```text
(clean — all rounds committed; final `git status --porcelain` captured in EVIDENCE append at Phase 8)
```

## OUT_OF_SCOPE

- (to be appended during rounds)

## Final gate certification (local evidence; CI never used)

| Gate | Command | Result |
|---|---|---|
| 1a | `test -f src/verification/result_lattice.h` | exit 0 |
| 1b | `rg -l 'result_lattice' src/verification src/verify src/agent_loop src/agent/harness src/agent/lab_grader_kernels.cpp` | 6 files: harness_verification.cpp, session_seams.cpp, verify_status.cpp, plan_tools.cpp, result_lattice.h, status_lattice.cpp (≥6 ✓) |
| 1c | `ctest -R 'lattice\|harness_verification\|lab_grader' -j1` (offscreen) | 100% tests passed out of 28 |
| 2a | `grep -cE '^\| P2 \|' .planning/.../PR_BODY.md` | 159 (≥70 ✓) |
| 2b | `grep -cE '^\| P2 \|.*\| open \|' .../PR_BODY.md` | 0 |
| 3 | `scan_sleep_assert.py --root . --json` | 53 raw sites = 48 negative-oracle + 5 deadline-loop (ledger sleep_final.tsv), positive pairs 0 ≤ 37 (6 replacements kept; 4 reverted per Review 2 P1#4/#5 and reclassified negative-oracle) |
| 4a | `rg -n 'runtime.lock.json' src/agent/CMakeLists.txt` | 0 hits (exit 1) |
| 4b | `cmake --preset dev-default` | exit 0 (first attempt failed on a GitHub TLS fetch of pybind11 in the fresh build dir; plain retry succeeded — DECISIONS D-8) |
| 5 | `rg -n 'toLocalPath\|toNativePath\|ACP' governance_tools.cpp outputs_commands.cpp mcp_resources.cpp` | every hit line names `toLocalPath` (0 lines without the helper) |
| 7 | `grep -E "尽量\|适当\|必要时\|合理\|充分\|酌情" GOAL.md \| grep -vc "grep -E"` | 0 |
| runbook-6 | existence assertions (goal-template two commands) | both empty output (pass) |
| final suites | wave4 lattice + measure + harness9 + visual_analytics + georef_rpc + lab_grader (ctest 29 tests, 100%); w4-21 157/50, p2 spatial 39/4, w4_06 68/11, autonomy_gate 193/18; render_settlement 683/9, qdm 6490/25, w1_28 31/8, wfsl close 14/1, honesty excl-W1b 382/17 | all green |
| 6 | three reviews in REVIEW_LOG.md | DONE — Review 1 (baseline audit), Review 2 (adversarial: 5 P1 disposed, 0 P0), Review 3 (standards/gates: all mechanical gates PASS, procedural gaps fixed) |



## Rebase onto 8d14392c7 (concurrent upstream wave)

`git fetch origin && git rebase origin/master` (17 commits, conflicts resolved):
- `.gitignore` (both whitelist blocks kept), R2 files (qgsvertexeditor/va_data/qgsstacdataitemguiprovider → upstream versions; w4-21 merged: upstream + unique track pins), R3 `data_platform_tools.cpp` (upstream #2643), R4 `experiment_studio_dock.cpp` (upstream + UI-19-F01 re-applied) & `main_window_menus.cpp` (#2632), R6 `stac_browser_dialog.cpp` (#2631), CHANGELOG (both Unreleased sections kept).
- Upstream co-landed 9 of the 19 track findings (#2593/#2622/#2623/#2627/#2629/#2631/#2632/#2643/#2645): upstream code taken, duplicate track hunks/tests dropped or adapted (test_visual_analytics UI-16-F04 case → min-bound semantics; w4-06 audit pin → kMaxAuditScan/scan_capped; measure reproject impl+test removed).
- Final disposition: fixed 10 · fixed-upstream 125 · deferred-scope 9 · deferred-followup 15 = 159.

## Phase 7 verification (post-rebase, post-fix)

- Rebuilt targets: test_autonomy_gate (gate call + dispatch pin), test_agent_swarm_w4_06 (adapted pin + MCP-leg pin), test_visual_analytics (adapted case), test_app_swarm_w4_21 (unique pins), test_render_job_settlement_r6 / test_qgis_display_manager / test_mixed_swarm_w1_28 (reverted drains).
- Final results (rebased tree, post Phase 7):
  - ctest -R 'lattice|lab_grader|test_harness9_contracts|test_visual_analytics|test_georef_window_rpc_mode' -j1 → **100% tests passed out of 30**
  - test_app_swarm_w4_21: 164 assertions / 52 cases green (stale X-UI-04-F01 pin removed after upstream #2631 takeover)
  - test_agent_swarm_p2_spatial_tools: 39/4 · test_agent_swarm_w4_06: 68/11 · test_autonomy_gate: 196/19 (new dispatch pin passes)
  - test_render_job_settlement_r6: 683/9 · test_qgis_display_manager: 6492/26 · test_mixed_swarm_w1_28: 31/8 (original drain windows restored)
  - honesty (excl. baseline-hang W1b): 382/17 · wfsl close case 14/1


## Final git status --porcelain snapshot (pre-push, runbook step 3)

```text
(only this EVIDENCE.md edit pending at snapshot time; everything else clean)
```

## PR

PR created: https://github.com/WindWang2/exp-rs/pull/2652 (base master, head zcode/foundation-ui-agent-swarm-p2-burn-202612, pushed at base bf2a4226f). Not merged.
