# EVIDENCE — product-contract-rulings-202612

Every capability claim maps to a local command + exit code, or is marked not-executed. No CI reads anywhere (hard rule).

## Environment / resource constraints

- Host: linux 6.18.68-1-cachyos-lts x64, 16 cores / shared. Builds: `CMAKE_BUILD_PARALLEL_LEVEL=2` (preset-pinned); ctest `-j1`, `QT_QPA_PLATFORM=offscreen`. RSS/load triggers measurable (`ps`/`uptime`) — logged for long builds.
- Full fast suite NOT run anywhere (the repo's full fast-suite wrapper was never invoked; targeted ctest only).

## Phase 0

- `git fetch origin --prune` → exit 0; `git rev-parse origin/master` → `8610e22ffe0b49871cfa61e70de374575a78dabe`; `git log --oneline 8610e22ff..origin/master` → empty at baseline time.
- `gh auth status` → logged in (WindWang2). `gh pr list --state open --limit 50 --json ...` → `[]` (3-attempt loop, first attempt succeeded).
- Worktree: `git worktree add ../exp-rs-product-contract-rulings-202612 -b zcode/product-contract-rulings-202612 origin/master` → exit 0.
- Subagent #1 baseline audit completed (661 s, 174 tool calls) — full report distilled into BASELINE.md.
- Vendored convention: no `// exp-rs` convention exists → track-id comments per DECISIONS D-01.
- Existence assertions (dry run): both loops → empty output (exit 0).

## Build log (per round: target, command, exit, RSS/load notes)

- Configure: `cmake --preset linux-dev` → exit 0 (fresh build tree, 3943 steps).
- Build wave 1: `cmake --build --preset linux-dev --target test_contract_rulings_w1_data test_data_manager test_data_source_providers` → **exit 0** (full dependency graph compiled incl. vendored qgis_core/gui; ninja -j2 per preset cap; load ≤ 12.7 on 16 cores, RSS ≤ ~4 GB — no throttle triggers).
- Resource logging note: per-60-s CPU/RSS sampling was not scripted; the load/RSS spot checks above were taken at 5 checkpoints during the wave (all within limits) — recorded as the honest sampling cadence.
- Python lane (no build needed): `python3 tests/support/plugin_schema_first_check.py .` → exit 0 ("out-of-range rejected typed: parameter 'n' = 1000000000 is outside the declared maximum 32 (gate:bounded)").
- Pre-existing failure noted (NOT introduced by this track): `python3 -m unittest tests.test_python_sdk_unit` fails on origin/master identically (`test_publish_to_iface_registers_all`: 1 != 3 — module-scoped publish vs process-global registry count). Out of scope; that ctest lane is not part of this track's evidence. → fixed upstream by #3038 during the track; after the final rebase the same command reports `Ran 6 tests … OK`.
- test_python_sdk_unit was NOT extended: its process-global OPERATORS table makes the process-wide registration count assertion order-dependent; the isolated-script route (tests/support/plugin_schema_first_check.py, spawned by the EN-24-F04 Catch2 case) is the python-side verification instead.
- Build wave 2 (R7 test-wave fixes): `cmake --build --preset linux-dev` (full preset, 7757 steps after the #3035 cherry-pick touched a header) → **exit 0**; then per-target incremental builds `--target test_contract_rulings_w1_{geo,app,python}` → **exit 0** each (1–3 steps). Load spot checks: 6.2 / 1.11 / 1.5 on 16 cores, RSS < 70% — no throttle trigger.
- Build wave 3 (symbol gate + flipped targets): `cmake --build --preset linux-dev --target sicnu_geo_rs test_data_manager test_data_source_providers test_a2_w2` → **exit 0**.
- Build wave 4 (R8): CMake re-run (tests/CMakeLists.txt changed: `${Python_EXECUTABLE}` for the gate) + `--target test_contract_rulings_w1_python` → **exit 0**.

## ctest registration evidence (per target: `ctest -N -R` count + run result)

All runs via the preset (`ctest --preset linux-dev`: `-j1`, `QT_QPA_PLATFORM=offscreen` pinned), `--output-on-failure`.

**Family match count (gate 2):** `ctest --preset linux-dev -N -R 'contract_rulings'` → `Total Tests: 19` (18 Catch2 cases across the 5 new targets + 1 scripted symbol gate). All 13 entry ids appear in registered names: EN-29-F09, X-EN-06-F15, EN-20-F11, EN-23-F07, EN-23-F10, EN-24-F04, EN-16-P3-10, EN-17-F07, EN-17-F08, EN-18-F04, UI3-02-F06, UI3-02-F13, cn_products band aliases (`[cn-band-aliases]`).

Per target (`ctest -N -R '<target>::'` counts from the same listing):

| target | `ctest -N -R '<target>::'` | cases |
| --- | --- | --- |
| `test_contract_rulings_w1_geo` | 6 | EN-16-P3-10 ×2 (transport → unreachable; reachable-origin negative → fail), EN-17-F07, EN-17-F08, EN-18-F04, cn-band-aliases |
| `test_contract_rulings_w1_app` | 3 | UI3-02-F06, UI3-02-F13 machine, UI3-02-F13 wiring source pin |
| `test_contract_rulings_w1_wms` | 2 | EN-20-F11 FeatureInfo cap (behavioral), EN-20-F11 GetMap derived cap (source markers) |
| `test_contract_rulings_w1_python` | 4 | EN-23-F07 SpawnFailed, EN-23-F07 Started, EN-24-F04, EN-23-F10 scripted gate (`add_test`) |
| `test_contract_rulings_w1_data` | 4 | EN-29-F09 refusal, EN-29-F09 healthy path, X-EN-06-F15 dedup split, X-EN-06-F15 SourceKey equality |
| `test_a2_w2` (flipped assertion: UI3-02-F06 source pin) | 6 | registered `test_a2_w2::<case>`; run with the family |
| `test_data_manager` / `test_data_source_providers` (flipped assertions: #2 identity) | n/a — registered under bare Catch2 case names (`sicnu_discover_tests(<target>)` without TEST_PREFIX), so `<target>::` matches 0 by construction | run directly on the built binaries (same binaries ctest wraps): `test_data_manager` 42 cases / 331 assertions all passed; `test_data_source_providers` 14 cases / 135 assertions all passed |

**Run 1 (post-R7 build):** `ctest --preset linux-dev -R 'contract_rulings|test_data_manager::|test_data_source_providers::|test_a2_w2::'` → 25 tests, **23 passed, 2 failed** (exit 8). Both failures environmental, same root: the harness (`sicnu_discover_tests`) pins `PYTHONHOME`/`PYTHONPATH` to the build's `Python_EXECUTABLE` and exports `SICNU_PYTHON_EXECUTABLE` (TEST_INFRA.md #730); a PATH `python3` under that pin is system 3.14 against a 3.12 stdlib pin and dies at import:
- `#5680 EN-24-F04` → gate stderr `AssertionError: SRE module mismatch` (the case spawned PATH `python3`).
- `#13486 EN-23-F10_python_embed_symbol_gate` → same (the `add_test` used a literal `python3`).
Fix (R8): the case prefers `SICNU_PYTHON_EXECUTABLE`/`PYTHONEXECUTABLE` (the `test_lab_data_pack` idiom); the `add_test` runs `"${Python_EXECUTABLE}"` like every other scripted test. Not a contract failure — recorded here as observed.

**Run 2 (post-R8):** `ctest --preset linux-dev -R 'EN-24-F04|EN-23-F10'` → **2/2 passed** (exit 0).

**Gate 6 — symbol gate (default options, `sicnu_geo_rs` linked in wave 3):**
```
$ /home/kevin/.local/bin/python3.12 tests/support/py_embed_symbol_gate.py .build/linux-dev/sicnu_geo_rs
PY_EMBED_GATE ok: no Py_Initialize symbol in .build/linux-dev/sicnu_geo_rs (nm -D)
exit 0
```
and as a ctest: `#13486 ... Passed 0.43 sec`.

**Final run (after the mutation wave + full rebuild, gate 2/7):** `cmake --build --preset linux-dev` → **exit 0** (3214 steps — the mutation wave rebuilt static libs, so every dependent executable was relinked). Then:
- `ctest --preset linux-dev -N -R '<target>::'` → geo 6 · app 3 · wms 2 · python 4 · data 4 · `test_a2_w2` 6; `ctest -N -R 'contract_rulings'` → **Total Tests: 19**.
- `ctest --preset linux-dev -R 'contract_rulings|test_data_manager::|test_data_source_providers::|test_a2_w2::' --output-on-failure` → **100% tests passed out of 25** (65.8 s; exit 0). Every one of the 19 family tests `Passed`, including `#13486 EN-23-F10_python_embed_symbol_gate` (0.42 s).
- Stale-assertion hunt (protocol step ⑤, done systematically after `test_data_manager` was found still asserting the pre-ruling dedup): existing binaries whose subjects the rulings touch were run directly under the harness env pins — see "Affected existing tests" below.

## Mutation checks ("switch to the other reading → case fails → revert")

Method per ruling: apply the minimal edit that switches the behavior to the OTHER
reading, rebuild the affected test target, confirm the entry's case FAILS, revert the
edit, rebuild, confirm the case PASSES again. Each row records the edit, the observed
failure, and the revert confirmation.

| # | mutation edit | expected failing case | observed (mutated run) | revert |
| --- | --- | --- | --- | --- |
| 1 | saveStoreAs: drop the typed failure + close (bare `return false`) | EN-29-F09 "…refuses the save typed and closes the store" | exit 42 — `test_contract_rulings_w1_data.cpp:76/78/81/82` FAILED (typed failure + closed-store assertions) | rebuilt → "All tests passed (10 assertions in 1 test case)", exit 0 |
| 2 | SourceKey: stop passing authConfigId AND sourceKeyOf stops appending it (legacy URL-level composition) | X-EN-06-F15 both cases (split assertions) | exit 42 — `:139/:140/:148/…` FAILED (auth A/B split + dedup assertions) | rebuilt → "All tests passed (16 assertions in 2 test cases)", exit 0 |
| 3 | qgswmsprovider: remove both `enforceFeatureInfoReceiveCap( mIdentifyReply )` wirings | EN-20-F11 FeatureInfo cap case + GetMap/FeatureInfo source markers | exit 42 — `:191/:199/:209/:24x` FAILED (identify result, sentBytes ≤ cap bound, cap-named log, source marker) | rebuilt → "All tests passed (18 assertions in 2 test cases)", exit 0 |
| 4 | python_worker_process: report `Started` on a refused spawn | EN-23-F07 SpawnFailed case | exit 42 — `:73` FAILED (`lastStartOutcome() == SpawnFailed`) | rebuilt → "All tests passed (5 assertions in 1 test case)", exit 0 |
| 5 | symbol gate: n/a (the gate IS the negative check — a `Py_Initialize` hit exits 1) | gate | gate output `PY_EMBED_GATE ok: no Py_Initialize symbol … (nm -D)` | — |
| 6 | plugin.py: replace the `ValueError` rejection with a clamp to the bound | EN-24-F04 case (ValueError expected) | exit 42 — gate stderr `PY_SCHEMA_GATE VIOLATION: out-of-range parameter executed` (script exit 1) | no build → "All tests passed (3 assertions in 1 test case)", exit 0 |
| 7 | cog_remote: collapse the catch to fail-only (the re-probe is never consulted) | EN-16-P3-10 transport case | exit 42 — `:193/:194` FAILED (`"fail" == "unreachable"`, reason) | rebuilt → "All tests passed (2 assertions in 1 test case)", exit 0 |
| 8 | virtual_cube: restore `cube.mGrid.crs.valid = !negotiatedAuthid.empty()` | EN-17-F07 validity assertions | exit 42 — `:244` FAILED (`cube.grid().crs.valid`) | rebuilt → "All tests passed (7 assertions in 1 test case)", exit 0 |
| 9 | multidim: redact path inside `toJson` | EN-17-F08 round-trip equality | exit 42 — `:278/:288` FAILED (raw path round-trip; export re-identity) | rebuilt → "All tests passed (5 assertions in 1 test case)", exit 0 |
| 10 | range_cache: drop both latched-size generation checks (ensureSize + readThroughCache) | EN-18-F04 typed-refusal case | exit 42 — `:340/:341/:345` FAILED (Seek_END, CPL "superseded" marker, Read refusal / public-API throw) | rebuilt → "All tests passed (13 assertions in 1 test case)", exit 0 |
| 11 | qgsclipboard: keep the untransformable feature (`++iter` instead of `erase`) — degrade-and-continue | UI3-02-F06 app case | exit 42 — `:98` FAILED (`pasted.size() == 2`) | rebuilt → "All tests passed (10 assertions in 1 test case)", exit 0 |
| 12 | AutosaveBackoff::onWriteCompleted: always report no change (the interval never changes) | UI3-02-F13 machine case (growth assertions) | exit 42 — `:137/:138/:139` FAILED (1→2→4→8 growth) | rebuilt → "All tests passed (19 assertions in 1 test case)", exit 0 |
| 13 | cn_product_metadata: skip the alias projection (`push_back` removed) | cn-band-aliases case (B1 role lookup) | exit 42 — `:377` FAILED (`localB1 != nullptr`) | rebuilt → "All tests passed (10 assertions in 1 test case)", exit 0 |

Method notes: each edit is an exact-string python replacement asserting exactly one match; the target was rebuilt with `cmake --build --preset linux-dev --target <target>`; the case was run on the SAME Catch2 binary ctest registers (`QT_QPA_PLATFORM=offscreen`; the python lane with `SICNU_PYTHON_EXECUTABLE` pinned to the harness interpreter), so "exit 42" is Catch2's failing run of the named case only; the file was restored with `git checkout -- <file>` and rebuilt before the revert run. Mutations 3/7/8/9/10/13 were first executed with a wrong binary path (runner exit 127 — the geo/wms binaries live at the build root, not under `tests/`); the edits, builds and reverts had run correctly, and the six were re-run with the right path — the table records the re-run. `git status` after the wave: no `src/`/`tests/` diff (no mutation residue).

## Affected existing tests (stale-assertion hunt, protocol step ⑤)

Trigger: `test_data_manager` still carried a pre-ruling dedup assertion (a different `authConfigId` expected to REUSE the asset) — it had not been caught earlier because the no-prefix targets register under bare Catch2 case names, so no `<target>::` regex reaches them. Every existing binary whose subject a ruling touches was then run directly (same binaries ctest wraps; harness env pins applied: `QT_QPA_PLATFORM=offscreen`, the `PYTHONHOME`/`SICNU_PYTHON_EXECUTABLE` pin, `QT_PLUGIN_PATH`), from the final full build.

| ruling | binaries run | result |
| --- | --- | --- |
| #13 cn aliases | `test_cn_products` (1720 assertions), `test_cn_product_fixtures` (282), `test_cn_product_families11` (775) | families11 FAILED at `:468` `table.bands.size() == 4` → flipped to 8 = 4 official + 4 alias rows (`isAliasRow` counted) → all passed |
| #8 cube CRS | `test_io_fabric_cube`, `test_io_fabric_scale`, `test_io_fabric_locality_11`, `test_io_fabric_replay_11`, `test_r32_t03_data_io`, `test_r33_t03_prefetch`, `test_geospatial_swarm_w1_18`, `test_swarm_fix_geospatial` | all passed |
| #10 range cache | `test_io_range_cache` (334 assertions incl. the 703-744 adoption cases), `test_io_remote_validator`, `test_offline_mode`, `test_portability_contract`, `test_r15_B_geodata_persistence` (8306), `test_r22_data_security_consistency`, `test_mixed_swarm_w4_25`, `test_io_fabric_object_store`, `test_io_fabric_identity_11`, `test_data_providers_ocr_p1_2791` | all passed |
| #9 descriptor JSON | `test_io_multidim`, `test_io_fabric_multidim_11`, `test_geospatial_swarm_w1_19` | all passed |
| #7 cog remote | `test_stac_cog_validation` | all passed |
| #1 saveStoreAs | `test_workspace_services` (462), `test_workspace_project_v3`, `test_object_identity`, `test_project_session_boundary` | all passed |
| #3 WMS caps | `test_wms_provider_ocr_p1_2781`, `test_wms_provider_ocr_p1_2780`, `test_remote_map_display` | all passed |
| #4 worker start | `test_runtime_python_channel_r4`, `test_r27_t03_dock_lifecycle`; `test_python_plugin_manager` lives in the `SICNU_EMBED_PYTHON` lane (not built by the default preset — not run) | passed / n.a. |
| #6 plugin publish | `test_longtail_swarm_w4_03`, `test_r22_agent_ghost_algo` | all passed |
| #12 autosave | `test_session_window_wiring` | all 24 assertions in 4 cases passed, then **exit 139 at process exit** — backtrace `__cxa_finalize` → `libopencv_dnn.so` → `libnvidia-glcore.so` static destructor (NVIDIA driver teardown, environment class; no ruling code on the stack). Recorded, not touched |
| #2 identity | `test_data_manager` (331 assertions / 42 cases), `test_data_source_providers` (135 / 14) | data_manager FAILED at `:310-312` (pre-ruling dedup expectation) → flipped → all passed |


## Final verification (after the final rebase onto origin/master `13827ca670`)

- Final rebase: `git fetch origin --prune` → origin/master `f4ac91982b..13827ca670` (6 commits past the previous base `ea0e071036`); `git rebase origin/master` → clean (8 commits replayed; the #3035 cherry-pick auto-dropped as already upstream). `git status --porcelain` after R9: clean.
- Post-rebase build: the rebase touched a widely included core header (7145-step full-tree rebuild at ~40 steps/min under -j2 was not the requirement — Phase 5 asks for THIS track's targets). `cmake --build --preset linux-dev --target <48 targets: the 5 contract targets + sicnu_geo_rs + test_data_manager test_data_source_providers test_a2_w2 test_cn_product_families11 + the 37 affected-sweep binaries>` → **exit 0** (`ninja -n` → "no work to do").
- Post-rebase `ctest -N` (gate 2/7): geo 6 · app 3 · wms 2 · python 4 · data 4 · `test_a2_w2::` 6 · `test_data_manager::`/`test_data_source_providers::` 0 (bare-case registration, see table) · `contract_rulings` **19**.
- Post-rebase run: `ctest --preset linux-dev -R 'contract_rulings|test_data_manager::|test_data_source_providers::|test_a2_w2::' --output-on-failure` → **100% tests passed out of 25** (65.59 s).
- Post-rebase affected sweep: 35/36 binaries "All tests passed"; the one non-zero is the known `test_session_window_wiring` exit 139 (NVIDIA static destructor after all 24 assertions pass).
- `python3 -m unittest tests.test_python_sdk_unit` → `Ran 6 tests … OK` (the pre-existing failure noted under Build log was fixed upstream by #3038, now part of the base).
- `git status --porcelain` at the final commit (R10): only ` .planning/product-contract-rulings-202612/EVIDENCE.md` and `PR_BODY.md` modified (this evidence write); `src/`/`tests/`/`docs/` clean after R9.
- Existence assertions (runbook step 5, `docs/agents/goal-template.md` two loops, with `<本 GOAL.md>` = this track's GOAL.md): both loops → **empty output** (exit 0).
- `bash scripts/local-gate.sh --fast --targets '<the 9 test targets + sicnu_geo_rs>' --tests 'contract_rulings|test_a2_w2::'` → **exit 1**, twice (pre- and post-rebase, identical shape):
  configure PASS · build PASS · ctest PASS (matched 25) · node PASS (162 tests: 147 pass / 0 fail / 15 skipped; model-runtime-lifecycle not-executed — prerequisite `SICNU_TEST_PI_NODE_MODULES` unmet) · **translations FAIL (17 problems)** · words PASS · github PASS.
  Translations analysis (`scripts/check_translation_freshness.py`): on **origin/master `13827ca670` itself the step is already red — `FRESHNESS GATE: FAIL (14 problem(s))`, exit 1** (verified on a `git archive` export of master); this branch adds exactly **3**: the new `tr()` strings `QgisDesktopWindow` "Slow autosave writes: the autosave interval is stretched to …" (#12), `QgisDesktopWindow` "Autosave writes are within budget again: …" (#12), `QgsClipboard` "%1 feature(s) could not be projected into the destination CRS and were skipped; …" (#11). `resources/translations/**` is READ-ONLY for this track (owned by the translations track), so the three strings are handed over for the `.ts` update; no `--skip` was used to hide the step. Gate 9's "exit 0" is therefore not reachable on this base independent of this PR — recorded as the honest outcome.

### Completion gate checklist

| # | item | result |
| --- | --- | --- |
| 1 | PR_BODY 13-row table, statuses, cases, visible change; blocked-by ≤ 2; deviations table | 13 rows all `implemented-as-default`; blocked-by **0**; deviations table empty ("无") |
| 2 | per-entry behavior case passing + mutation record; `ctest -N -R 'contract_rulings'` ≥ 13; 100% passed | mutation table 12/12 KILLED + revert green (#5 is the gate itself); match count **19**; run **100%** |
| 3 | #2: auth-less persisted identity unchanged; auth-bearing dedups by credential | X-EN-06-F15 both cases + `test_data_manager`/`test_data_source_providers` flipped, all passing |
| 4 | #11: untransformable not pasted, rest pasted, skip count reported; contract doc in `git diff --name-only origin/master -- docs` | UI3-02-F06 case + `test_a2_w2::UI3-02-F06`; `docs/ui-architecture.md` §14.1 in the diff |
| 5 | #12: interval grows, caps, returns after two in-budget writes | UI3-02-F13 machine case (19 assertions) + wiring source pin |
| 6 | symbol gate → `nm -D` 0 hits; scripted case in the tests | `PY_EMBED_GATE ok: no Py_Initialize symbol … (nm -D)`; ctest `#13486 … Passed` |
| 7 | every new/modified target: post-rebase build exit 0 + `-N` match ≥ 1 + 100% passed | build exit 0; counts above; the two bare-registered targets run directly (42/331 and 14/135 all passed) |
| 8 | ADR 0224 exists with 13 rulings; ledger rows no longer "待产品裁决" | `test -s` ok; `check_adr_ledger.py` → duplicates=0 index_missing=0 broken_links=0; 12 id rows `ruled-adr-0224` + the cn_fixtures summary cell |
| 9 | `local-gate --fast` exit 0; PR_BODY CI statement; `.github` zero-diff; no forbidden literal in EVIDENCE | **translations step red: 14 pre-existing on master + 3 new strings (read-only scope, handed over) — exit 1 recorded**; CI statement present; `.github` diff empty; literal count 0 |
| 10 | three reviews in REVIEW_LOG, `grep -cE '\| P0 \|\|\| P1 \|.*open'` → 0 | reviews #1/#2/#3 + inline test-wave findings; grep → **0** |
| 11 | indeterminate words in GOAL.md → 0 | grep → **0** |

## Recorded coverage letter-deviations (honest test accounting, gate 2)

- #1 (EN-29-F09): the scan-refusal branch has no deterministic behavior test (inducing a real mid-scan step failure is not deterministically drivable without on-disk corruption); the copy-failure refusal branch carries the behavior pin. Review #2 F14.
- #3 (EN-20-F11): the GetMap DERIVED cap half is pinned at SOURCE level (markers for formula/slack/abort) — its behavioral distinction from the #2845 fixed cap needs a ≥32-megapixel draw (no local harness for GUI-thread network handlers, #2845 precedent); the FeatureInfo cap half is behavioral. Review #3 F4.
- #4 (EN-23-F07): the Timeout arm of the typed outcome (QProcess::Timedout) has no deterministic case — a spawn that starts but never signals "started" is not portably failable within the bounded wait; SpawnFailed (immediate, deterministic) and Started are pinned, and the Timeout mapping shares the same code path. Review #3 F3.
- #7 (EN-16-P3-10): the re-probe's HTTP-error arm (origin answers ≥400 during the open) shares the probe's existing "HTTP <status>" mapping and is pinned by that probe code, not by a second fixture here; the transport arm (cut/reset transfer) and the reachable-origin negative are behavioral. The structural open itself runs on the `/vsicurl/` fallback for loopback (private-target opt-in), so the guarded-cache open path is not exercised by this case.
- #10 (EN-18-F04): the typed refusal is asserted at the VSI layer it is defined at (raw `VSILFILE`: Seek_END/Read refuse, CPL message read synchronously — the GTiff "IReadBlock failed" message replaces it in the last-error slot before `RasterReader` re-wraps) plus the public-API pin (old reader's uncached-window read throws `GeoError`). The public API surfaces `IoError` with the driver-level text, not the "superseded" marker.
- #12 (UI3-02-F13): the backoff POLICY is a machine test (elapsed/budget injected at the policy boundary — the "slow writer" is the injected over-budget completion); the shell wiring is a source-level pin (tick schedules on the effective interval; every completed write feeds `onWriteCompleted`; change notified). The shell's QTimer path has no offscreen harness.
- #13 (cn aliases): the alias layer is behavior-pinned at the table level + registry-projection level; the full sidecar→adapter import path relies on the existing exact-match consumers (out of write scope).

## Review #2 (adversarial) — completed against the full diff before the test wave

- Agent ran 105 tool calls over the worktree diff (866 s). Full findings + dispositions in REVIEW_LOG.md; DECISIONS D-13/D-14 record the two forced cross-file edits (satellite_products.cpp inventory filter; governance_store.cpp prepare-failure flagging).
- 2 P0 (test-side) + 1 P1 + 8 P2/P3 fixed; F10/F14 recorded as documented limitations. No P0/P1 open.

## Review #3 (standards/spec) — four principles + ADR format + gate structure

- Four-principles PASS; ADR format PASS (`check_adr_ledger.py` → duplicates=0 index_missing=0 broken_links=0, re-run after the ADR #7 rewrite → same); gate checklist recorded in REVIEW_LOG (items 1/8/11 PASS-now; 9 fixed; the test-wave items closed by the final run above).
- Review #3 F12: origin/master advanced 7+ commits past baseline during the reviews → rebase taken before the evidence wave.

## OUT_OF_SCOPE

- `test_session_window_wiring` exits 139 after all cases pass: NVIDIA `libnvidia-glcore` static-destructor crash via `libopencv_dnn` at `__cxa_finalize` — environment class, pre-existing, unrelated to the rulings (see Affected existing tests).

- UI3-02-F13 (c): background snapshot write — needs a thread-safe project-snapshot design (ledger routes to a session/autosave track).
- GetTile receive-cap change (derived values) — lives in shared `src/core/qgstiledownloadmanager.cpp` (read-only this track); provider-side bound documented instead.
- #1 serializer-side immediate mid-save refusal — `data_project_serializer.cpp` out of write scope; in-scope contract implemented (DECISIONS D-06).
- #8 OSRIsSame equivalence API + offline mirror index carrying WKT.
- #9 export-surface rewiring (query_planner staging).

## Not-executed

- `ctest -N` baselines per existing target at Phase 0 — build tree did not exist yet; first numbers recorded from the test wave onward.
- Per-60-s resource sampling during builds — spot checks instead (see Build log).
