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
| R1-R2-RED | RED run of the five families (before production patches) | `ctest -R 'test_verification_wave4_lattice\|test_map_tools_measure_crs\|test_app_swarm_w4_21\|test_visual_analytics\|test_r14_D_vector_edit_honesty' -j1` (offscreen) | exit 8; **10 failures = 8 designed REDs + measure tolerance tightening + UI-16-F04 OOB assert crash (Qt qFatal on `ys.at(i)` — direct run evidence, `/tmp/goalloop-p0` logs)** | done |
| R1-R2-GREEN | Patches applied (R1 4-file adoption + R2 6 fixes), rebuild, re-run | `ctest -R 'test_verification_wave4_lattice\|test_map_tools_measure_crs\|test_app_swarm_w4_21\|test_visual_analytics' -j1` | (pending) | pending |
| R2-note | Honesty family W1b timeouts | 2 pre-existing-family cases (`Facade toggleEditing stop releases…`, `Facade saveEdits on a refused commit…`) timed out in the first RED pass on the loaded shared host; isolated re-run diagnostics in flight; not caused by track edits (APP-9A edit only) | — | investigating |

## git status --porcelain snapshots

(first commit)

```text
(to be filled by the commit step)
```

## OUT_OF_SCOPE

- (to be appended during rounds)

## Final gate certification

- (filled in Phase 5)
