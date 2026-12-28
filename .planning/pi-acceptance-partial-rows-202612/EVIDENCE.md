# EVIDENCE — pi-acceptance-partial-rows-202612

All capability claims below map to local commands and exit codes. No CI run, PR check status, queue state, or workflow result is used. `not-executed` is used where the host lacks a prerequisite.

## Completion exceptions visible up front

1. `bash scripts/local-gate.sh --fast ...` is **not green** on this worktree because its translation-freshness step fails on four pre-existing master messages in `QgsAbstractContentCache` / `QgsProjectStoredObjectManagerModel`. Configure/build/ctest/node/words/github all pass. The failing sources and the translation/checker files are outside this track's write scope; no skip flag is substituted for the required full gate. See §8 and D12.
2. The completion-gate CTest regex `test_pi_p5_visible_rows|test_pi_p5_probe_schema|test_pi_p4_preflight|test_python_agent_gui_delivery` does not name the existing orchestrated registrations (`visible_rows::...`, `python_gui::...`) and `test_pi_p4_preflight.py` is a Python unittest, so running that regex literally selects only the probe-schema contract test. That vacuous regex result is not used as row evidence. The underlying harnesses were instead executed with their required orchestration through the row runner and direct unittest, and the probe-schema/active-refresh CTest registrations were run exactly. See §8.
3. Open PR #3003's master-red build hotfix is **not committed** in this branch. It existed as a local uncommitted overlay while compiling/running GUI evidence because master cannot otherwise link the required GUI tests. The final committed diff excludes those files. See §10 and D6.

## Phase 0 — baseline and build startup

| Claim | Command | Exit | Evidence |
| --- | --- | --- | --- |
| origin/master baseline captured | `git fetch origin --prune && git log -1 --format='%H %cI %s' origin/master` | 0 | `12906c22f369301dbab64ea2630017aac7568027 2026-12-27T20:58:14+08:00` |
| no commits after captured baseline | `git log --oneline 12906c22f..origin/master` | 0 | empty output |
| GitHub auth available | `gh auth status` | 0 | authenticated as WindWang2; token value not recorded |
| open PR overlap audit | `gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName,files` | 0 | #3002/#3003 at baseline, later #3012 observed; overlap dispositions in D1/D6/D9 |
| preflight baseline | `python scripts/pi_p4_acceptance.py --preflight --json` | 0 | full baseline in BASELINE.md §3 |
| credential presence | presence-only shell probe | 0 | all real-cloud credential roles unset; values never printed |
| development configure | `cmake --preset linux-dev` | 0 | `build-logs/pi-acceptance/configure-linux-dev.log`; `configure-exit-code.txt` says `CONFIGURE_EXIT=0` |
| final targeted build | `cmake --build --preset linux-dev --target ...` with the acceptance targets | 0 via local gate build step | `build-logs/pi-acceptance/local-gate-fast.log` has `[gate] build: PASS`; earlier first attempt exit 1 is retained in `build-targeted-acceptance.log` and was the malformed probe-schema string defect fixed before continuing |
| build resources | wrapper/preset plus `CMAKE_BUILD_PARALLEL_LEVEL=2` | n/a | monitor in `build-logs/pi-acceptance/resource-monitor.log`; no `-j$(nproc)` used |

## Acceptance matrix: baseline versus current partial-row state

Baseline counting rule is D5: a subitem counts as executed only when it has a fresh executable command/exit/evidence anchor, not inherited prose. The GOAL-level host/approval group is represented as two matrix row ids (D4).

| row | baseline verdict | current verdict | baseline unexecuted subitems | current unexecuted subitems | fresh evidence anchor |
| --- | --- | --- | --- | --- | --- |
| default_enforcement | partial | passed | 3 | 0 | `build-logs/pi-acceptance/rows/default_enforcement.json` |
| host_authority | partial | passed | 5 | 0 | `build-logs/pi-acceptance/rows/host_authority.json` |
| approval | partial | passed | 6 | 0 | `build-logs/pi-acceptance/rows/approval.json` |
| cancel_fault | partial | passed | 5 | 0 | `build-logs/pi-acceptance/rows/cancel_fault.json` |
| regression | partial | passed | 2 | 0 | `build-logs/pi-acceptance/rows/regression.json` |

Row commands and exits:

| row | Command | Exit | stdout summary |
| --- | --- | --- | --- |
| default_enforcement | `python3 scripts/pi_p4_acceptance.py --row default_enforcement` | 0 (`rows-review-fixes.log`) | passed 5/5, 0 failed, 0 not-executed |
| host_authority | `python3 scripts/pi_p4_acceptance.py --row host_authority` | 0 (`rows-review-fixes.log`) | passed 6/6, 0 failed, 0 not-executed |
| approval | `python3 scripts/pi_p4_acceptance.py --row approval` | 0 (`rows-review-fixes.log`) | passed 9/9, 0 failed, 0 not-executed |
| cancel_fault | `python3 scripts/pi_p4_acceptance.py --row cancel_fault` | 0 (`rows-review-fixes.log`) | passed 8/8, 0 failed, 0 not-executed |
| regression | `python3 scripts/pi_p4_acceptance.py --row regression` | 0 (`rows-review-fixes.log`) | passed 6/6, 0 failed, 0 not-executed |

`python3 scripts/pi_p4_acceptance.py --preflight --json` was rerun after the final row state and exited 0 (`preflight-review-fixes.log`). `build-logs/pi-acceptance/matrix.json` carries schema `sicnu.pi-acceptance/1` and `checks[]` for these rows. The five rows are `passed` and `runnable`, while `p4_real_stepfun` remains `not-executed` with five missing prerequisites. Stored row checks now carry input fingerprints; a driver/test/binary/stage-receipt change retires them to `not-executed` instead of letting inherited evidence promote a later matrix (unit-tested in `test_pi_p4_preflight.py`). A direct end-to-end mutation replaced one stored fingerprint with zeroes: preflight degraded that check to `not-executed` with a stale-evidence detail and the row to partial; after restoring the untouched artifact, preflight returned the check/row to passed (`freshness-mutation-check.out`, exit 0).

## Visible-row and process evidence

Visible suites are row-scoped so artifacts cannot be inherited across rows. The regression-row report is `build-logs/pi-acceptance/rows/visible-suite-regression/suite-result.json`, schema `sicnu.pi-visible-suite/1`; the host-authority one is `build-logs/pi-acceptance/rows/visible-suite-host_authority/suite-result.json`. The regression report contains four successful process phases:

| language | phase | exit | duration |
| --- | --- | --- | --- |
| en | deliver | 0 | 24.292 s |
| en | reopen | 0 | 3.111 s |
| zh_CN | deliver | 0 | 24.294 s |
| zh_CN | reopen | 0 | 3.115 s |

Oracle facts validated in the row reports include: both Python task rows present and not hidden in the real `RsJobPanel`; English titles `Run Python script` / `Python environment`; Chinese titles `运行 Python 脚本` / `Python 环境`; terminal status and 100% progress; detail projection containing input/output/profile facts; asset notification and result-card show-on-map path; project reopen asset registration and GDAL readability; language startup facts for both languages.

Process-tree oracle in the final regression suite: `main_mjs_seen=true`, `forbidden_mcp_count=0`, `orphan_count=0`; the recorded descendant set includes the owned product Node `main.mjs` and no private `--mcp` / `surface_mcp_host` child. Raw child process output is not persisted; only bounded, deidentified command projections are in the suite JSON.

Screenshot content oracle metrics in the same report: English job-titles 1040×146 with 612 colors; English error dialog 354×101 with 394 colors; Chinese job-titles 1040×144 with 714 colors; Chinese error dialog 269×102 with 441 colors. Canvas images are 640×480 with the intended four-color mask. The canvas show/reopen pair may be pixel-identical because both intentionally paint the same raster; equality is allowed only for that pair inside one language, while the separate reopen process exit and project assertions supply the reopen evidence. Blank, degenerate, wrong-size, alpha-only, and cross-purpose duplicate images fail validation.

## Negative experiments and screenshot binding

Batch artifact directory: `build-logs/pi-acceptance/negative/`. The post-review sweep reran every registered experiment (`negative-review-fixes.log`, `count=34 failures=0 status=0`). A final readback counted **34 row-check negative records plus 2 screenshot-mutation records, 36 sensitive, 0 insensitive, 0 missing `record_anchor`**; every row-check record has `observed_status: failed`, meaning the mutation/empty-evidence input was caught. Categories:

- copied Node/product or bridge trees with real production mutations (injected auth resolvers removed, default resource loading restored, endpoint validation removed, excluded tools re-enabled, bridge cancellation removed, surface family renamed);
- visible-facts and process-scan oracle mutations on copied evidence;
- same-binary or impossible-test-name empty-evidence mutations for native harnesses whose hostile input is already embedded in the test itself.

Two screenshot experiments are separate artifacts:

| experiment | control | mutation result | artifact |
| --- | --- | --- | --- |
| blank screenshot | `control_passed=true` | `mutated_passed=false`, problem `blank-or-degenerate screenshot visible-en-show-on-map.png` | `build-logs/pi-acceptance/negative/blank-visible-screenshot.json` |
| duplicate screenshot | `control_passed=true` | `mutated_passed=false`, problem `duplicate screenshot content: visible-en-error-dialog.png, visible-en-job-titles.png` | `build-logs/pi-acceptance/negative/duplicate-visible-screenshot.json` |

The negative CLI is executable per check: `python3 scripts/pi_p4_acceptance.py --negative <row>:<check>`; its exit 0 means “mutation caught”, not product success. The help epilog documents that contract. The all-negative sweep is intentionally not exposed as one CLI mode because mutation categories differ and must remain attributable.

## Four follow-up items

| item | verification | result |
| --- | --- | --- |
| `ActiveViewHost::displayAsset` first render | Before fix, direct binary log `active-view-refresh-red.log`: 1 test case failed, 12/13 assertions passed, first render not scheduled. After fix, `ctest -R test_active_view_host_refresh -j1` in `ctest-active-view-host-refresh.log`: 1/1 passed, 13/13 assertions in the direct green log. | passed |
| Python runtime bytecode inventory | `python3 -B tests/test_python_runtime_packaging.py`: 22/22 OK (`python-runtime-packaging-tests.log`); `python3 scripts/prepare_python_runtime.py --verify-stage build-managed/python-runtime`: exit 0, `Vendored Python stage integrity passed` (`python-runtime-verify.log`). Mutation tests show source tampering still fails while runtime bytecode is ignored. | passed |
| stale Pi README version | `rg -n 'r44 pins the current 1\.11\.0' pi/README.md` → no hits; `rg -n '1\.12\.0' pi/README.md` → multiple hits. | passed |
| adaptive release-build budget | static parity log `probe-budget-static.log`: both shell and PowerShell forms expose the same keys `budget_base_minutes`, `budget_extension_minutes`, `budget_minutes`, `build_dir`, `exit_code`, `host_cpu_count`, `host_load1`, `host_mem_available_mb`, `mode`; `missing_sh=[] missing_ps=[]`, `STATIC_BUDGET_EXIT 0`; `ctest -R test_pi_p5_probe_schema` 1/1 passed. Review hardening made the cap executable: Linux watchdog mutation with a fake hanging build exited 124 and left no survivor; Windows terminates the process tree with taskkill. | passed/static schema + watchdog mutation |

The product change remains confined to `ActiveViewHost::displayAsset`: after layer/extent setup succeeds, the display authority itself schedules the canvas refresh. Review hardening uses `QPointer` across `addLayer` so nested signal processing cannot turn the refresh into a dangling-canvas dereference. The caller-side workaround was removed from the visible harness.

## Windows one-command acceptance

Host fact: `pwsh=absent` on this Linux host, so the Windows lane was not executed and no Windows evidence is claimed. Static verification log `build-logs/pi-acceptance/windows-one-command-static.log` exited 0 and records all of the following true: three stage names, release-probe invocation, matrix JSON step, probe-exit propagation, schema anchors, root confinement, `-SelfTest`, budget enforcement anchor, and report-path deidentification anchor.

Recorded verification level: `verified-on: static`.

## P4-REAL

status: not-executed

Reason: the credential roles required by `scripts/pi_p4_acceptance.py::_TEST_ENV_NAMES` are unset on this host. Presence was probed without printing or persisting values. No local OpenAI-compatible service is substituted for real cloud evidence.

`--preflight` now reports each missing credential role with acquisition guidance (provider console API key, OpenAI-compatible base URL, approved model identifier) and points to the exact `_TEST_ENV_NAMES` lookup key without persisting credential variable names in scanned artifacts (D11). `acceptance-runbook.md` §1.1 lists the literal variable names for operators.

## default-flip

default-flip: not-executed

Unmet conditions: (1) P4 real-cloud sampling is not accepted; (2) Windows offline/relocation release-probe evidence is not passed on this Linux host. No default-backend change is proposed.

## Regression and gate evidence

| gate item | Command | Exit / result | Evidence |
| --- | --- | --- | --- |
| fixture acceptance | `python3 scripts/pi_p4_acceptance.py --language en --runs 1` | 0; report status `passed`; 147 assertions in one test case | `build-logs/pi-acceptance/acceptance-fixture-en-final.log`; `build-logs/pi-p4-real/report-en.json` |
| product Node suite | staged pinned Node + `SICNU_TEST_PI_NODE_MODULES=<staged node_modules>` + `node --test --test-concurrency=1 pi/product-runtime/test/*.test.mjs` | 69 tests, 68 pass, 0 fail, 1 explicit prerequisite skip | `node-product-runtime-tests-final.log` |
| preflight unittest | `python3 -B tests/test_pi_p4_preflight.py` | 13/13 OK | `test-pi-p4-preflight-final.log` |
| Pi packaging unittest discovery | `python3 -I -B -m unittest discover -s tests -p 'test_pi_*packaging.py' -v` | 25/25 OK | `python-packaging-discovery.log` |
| Python runtime packaging unittest | `python3 -B tests/test_python_runtime_packaging.py` | 22/22 OK | `python-runtime-packaging-tests.log` |
| probe schema | `ctest -R test_pi_p5_probe_schema -j1` | 1/1 passed | `ctest-pi-p5-probe-schema.log` |
| active-view refresh | `ctest -R test_active_view_host_refresh -j1` | 1/1 passed | `ctest-active-view-host-refresh.log` |
| literal completion regex | `ctest -R 'test_pi_p5_visible_rows|test_pi_p5_probe_schema|test_pi_p4_preflight|test_python_agent_gui_delivery' -j1` | exit 0 but only 1 test selected | `ctest-completion-targeted.log`; **not used as acceptance evidence because it is vacuous for the other three names** |
| existence assertions | two commands from `docs/agents/goal-template.md` | both output files zero bytes | `existence-skills.out`, `existence-docs.out` |
| local gate | `bash scripts/local-gate.sh --fast --targets '<acceptance targets>' --tests 'test_active_view_host_refresh::\|test_pi_p5_probe_schema::'` | **exit 1**; configure/build/ctest/node/words/github PASS, translations FAIL | `local-gate-fast-final.log` |

Local-gate details: Node bridge suite in the gate was 153 tests / 140 pass / 0 fail / 13 skipped. Translation failure output names four new message identities in `QgsAbstractContentCache` and `QgsProjectStoredObjectManagerModel`. Those messages originate in master sources not touched by this branch; tracked translations already carry the runtime `...Base` contexts. Repairing either the catalog or checker is outside the write scope, so this is a declared completion exception (D12), not hidden evidence.

## Credential/endpoint/model-text scan

The scan pattern mandated by the GOAL was run with `rg` over this file and `build-logs/pi-acceptance/`; because this track produced no `build-logs/pi-p5-*` directory, the literal glob is absent and `rg` reports exit 2 if it is passed as a path. Final applicable scan over existing evidence paths: `credential-scan-raw-final.out` is zero bytes (`RC=1 COUNT=0`). The stricter credential-intent scan also has zero hits (`STRICT_RC=1 STRICT_COUNT=0`, `credential-scan-strict-final.out`). Row and negative JSON artifacts additionally have no `/home/...` paths (`rg` exit 1).

No credential value, endpoint value, model text, or authorization-token value is intentionally written to evidence. Screenshots are limited to task table, canvas mask, and error dialog surfaces by design.

## Commit and rebase record

Commits created in package order:

1. `fdb2d6e0cb test(pi): execute partial acceptance matrix rows`
2. `1a774bc80b fix(pi): close acceptance follow-up items`
3. `f2c02a8400 test(pi): add Windows one-command acceptance lane`
4. `36be0f6666 docs(pi): record acceptance closure evidence and operator lanes`
5. `4a000de83c fix(pi): close acceptance review findings`

A final evidence-record commit follows this file update; it contains only this commit/rebase record correction and no product code. Each package commit was followed by `git fetch origin && git rebase --autostash origin/master`; the rebases exited 0 with “current branch ... is up to date” semantics. `--autostash` was required because later packages and the #3003 overlay were present as uncommitted local work; no history rewrite or force push occurred. The post-review rebase log is `build-logs/pi-acceptance/rebase-after-review-commit.log` (exit 0, autostash reapplied).

`git status --porcelain` snapshots required by the runbook are stored verbatim in `build-logs/pi-acceptance/git-status-after-{wp-a,wp-b,wp-c,review-commit}.txt`. Their complete outputs are:

after `fdb2d6e0cb`:

```text
 M .planning/pi-acceptance-partial-rows-202612/DECISIONS.md
 M pi/README.md
 M scripts/pi_p5_release_probe.ps1
 M scripts/pi_p5_release_probe.sh
 M scripts/prepare_python_runtime.py
 M src/app/active_view_host.cpp
 M src/gui/CMakeLists.txt
 M src/plugins/host/plugin_host_process_runtime.cpp
 M src/plugins/host/plugin_host_proxies.cpp
 M src/plugins/host/plugin_host_worker_main.cpp
 M tests/CMakeLists.txt
 M tests/test_pi_p5_probe_schema.cpp
 M tests/test_plugin_host_process.cpp
 M tests/test_python_runtime_packaging.py
?? scripts/dev/run_pi_windows_acceptance.ps1
?? tests/test_active_view_host_refresh.cpp
```

after `1a774bc80b`:

```text
 M .planning/pi-acceptance-partial-rows-202612/DECISIONS.md
 M src/gui/CMakeLists.txt
 M src/plugins/host/plugin_host_process_runtime.cpp
 M src/plugins/host/plugin_host_proxies.cpp
 M src/plugins/host/plugin_host_worker_main.cpp
 M tests/test_plugin_host_process.cpp
?? scripts/dev/run_pi_windows_acceptance.ps1
```

after `f2c02a8400`:

```text
 M .planning/pi-acceptance-partial-rows-202612/DECISIONS.md
 M src/gui/CMakeLists.txt
 M src/plugins/host/plugin_host_process_runtime.cpp
 M src/plugins/host/plugin_host_proxies.cpp
 M src/plugins/host/plugin_host_worker_main.cpp
 M tests/test_plugin_host_process.cpp
```

after `4a000de83c`:

```text
 M src/gui/CMakeLists.txt
 M src/plugins/host/plugin_host_process_runtime.cpp
 M src/plugins/host/plugin_host_proxies.cpp
 M src/plugins/host/plugin_host_worker_main.cpp
 M tests/test_plugin_host_process.cpp
```

## OUT_OF_SCOPE

- Open PR #3003 supplies the master-red hotfix in `src/gui/CMakeLists.txt` and plugin-host files. Those files remain uncommitted local overlay only; they are not part of this branch's diff. The overlay was necessary to compile GUI-linked acceptance binaries on the captured master. This limits the evidence's standalone reproducibility until #3003 merges or an equivalent master fix exists.
- The translation freshness failure described above is a master/toolchain/catalog mismatch outside the write scope.
- No real-cloud endpoint was contacted; no Windows machine was available; no default-backend switch was made.

## Phase 6/7 review closure

Three independent reviews are recorded in `REVIEW_LOG.md`: Phase 0 baseline audit, Phase 6 adversarial review, and Phase 6 standards/spec review. The review-driven implementation fixes were:

- release-build budget enforcement in both probe forms, with a direct fake-hanging-build watchdog mutation on Linux exiting 124;
- probe report path deidentification for ZIP/screenshot/visible-evidence fields;
- freshness-bound stored row evidence plus row-scoped visible artifacts;
- `QPointer` hardening around the new canvas refresh;
- dynamic row visibility projection in visible facts;
- single-write `record_anchor` negative records and removal of the duplicate native-test probe key.

Post-review verification: rows rerun green (`rows-review-fixes.log`, final exit 0); all 34 negative experiments rerun sensitive (`negative-review-fixes.log`); `test_pi_p4_preflight.py` 13/13 OK; `test_pi_p5_probe_schema` and `test_active_view_host_refresh` 1/1 each; final preflight exit 0 with all five former partial rows passed/runnable. Review-log gate command prints count 0 (`grep` exit 1 because there are no matching lines).

## Closure status

Work packages A–E are implemented and locally evidenced except for the two explicitly declared completion exceptions at the top. Real cloud and Windows execution remain honestly `not-executed`; default-flip remains `not-executed`.
