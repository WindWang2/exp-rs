# BASELINE — arch-debt-layer2-wrappers-and-direction-202612

Captured: 2026-12-27 · worktree `../exp-rs-arch-debt-layer2-wrappers-and-direction-202612` · branch `zcode/arch-debt-layer2-wrappers-and-direction-202612` · independently recounted by subagent #1 (numbers reconciled, zero divergence on counts)

## 0. Git / PR state (Phase 0 steps 1–3)

| Item | Value | Evidence (command → exit) |
| --- | --- | --- |
| `origin/master` at Phase 0 | `9117f5d06d866fbfa077532683ff7ba16239b147` | `git fetch origin --prune && git rev-parse origin/master` → 0 |
| Commits since GOAL baseline `8e5b6a368` | 28 (`git log --oneline 8e5b6a368..origin/master`), incl. merge of PR #2883 (`foundation-fast-suite-green-202612c`) | → 0 |
| `gh` auth | logged in as `WindWang2` (Linux host; no APPDATA workaround needed) | `gh auth status` → 0 |
| Open PRs | only **#2882** `fix: master 测试烧平批次 1-2（27/94 失败处置）` head `zcode/master-test-burndown-202612` — different mission (test burndown), no ≥50% Mission overlap → proceed | `gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName` → 0 |
| #2882 files (NOW 11, GOAL said 22 — the PR was rebased; `output_export.cpp` is **no longer** in it) | `.gitignore`, `.planning/master-test-burndown-202612/TRIAGE.md`, `src/analysis/classification/rs_classifier_kmeans.cpp`, `src/cli/outputs_crypto_commands.{cpp,h}`, `src/experiment/debugger/first_divergence.cpp`, `src/processing/framework/output_crypto.cpp`, `tests/fixtures/cn_products/cbers4_mux_inpe.xml`, `tests/fixtures/cn_products/golden/cbers4_mux_inpe.json`, `tests/test_gdal_errors.cpp`, `tests/test_runtime_pool_recovery_r5.cpp` | `gh pr list --state open --json number,files` → 0 |
| Dev preset | `linux-dev` exists in `CMakePresets.json`; preset name `build-dev` (named in GOAL "Build entry") **does not exist** → D-001 uses `linux-dev` (same finding as layer1 D-001) | `python3 -c "import json;print([p['name'] for p in json.load(open('CMakePresets.json'))['configurePresets']])"` |
| `modules.py includes` (text) | `cross_module_includes=1144 violating_directives=3 violating_pairs=3` — the 3 pairs are `faultlab→platform 1`, `grader→platform 1`, `repair_planner→platform 1` (**baseline red introduced by #2879's wrapper headers including `platform/digest.h` without declared deps**; WP A deletes the faultlab+grader wrappers → 2 of 3 disappear; repair_planner wrapper is out of this track's write scope → stays, attributed) | `python3 -I -B scripts/dev/modules.py includes` → 0 |
| `includes --json` shape | dict keys `['cross_module_includes','violating_directives','violating_pairs','pairs']`; `pairs` = list of `{'from','to','directives'}` | probed, rc 0 |
| module_registry | 51 modules / 6 layers | `cmake/modules.json` |

### OWNED_BY_OPEN_PR (files #2882 touches; this track yields them)

| File | This track's need | Disposition |
| --- | --- | --- |
| `.gitignore` | runbook step 2 requires appending the track whitelist | **Proceed** (D-003): append-only, different hunk region; conflict at rebase resolved by keeping both blocks. Record here per the yield rule; not an include-chain file. |
| `src/processing/framework/output_crypto.cpp` | none found — `git grep -n 'output_crypto\|output_export' -- src/operators` → 0 hits | No operators→processing chain touches it; no deferral triggered. |
| `src/processing/framework/output_export.cpp` | not in #2882 anymore (rebased away) | No deferral. |
| the other 8 files | not in this track's write scope | N/A |

Deferral table (chains touching open-PR files): **empty by construction** (D-004).

## 1. Thin-wrapper census (Phase 0 step 5, WP A scope)

Post-#2879 the three wrappers are **header-only** inline forwarders over `platform/digest.h` (their `.cpp` files no longer exist; `git ls-files 'src/faultlab/util/sha256*' 'src/grader/grader_sha256*' 'src/lab/sha256*'` → the 3 `.h` files, rc 0).

| Wrapper | Public surface (post-#2879) | Callers — src (qualified or relative include) | Callers — tests (qualified) | Distinct caller files |
| --- | --- | --- | --- | --- |
| `src/faultlab/util/sha256.h` | `sicnu::faultlab::sha256Hex(std::string)` (+ string_view) inline → `sicnu::digest::sha256Hex` | `src/faultlab/faultlab.h:19` (`"util/sha256.h"`), `src/faultlab/util/canonical_json.cpp:5` (`"sha256.h"` same dir) | `tests/test_digest_unification.cpp:22`, `tests/test_faultlab.cpp:19`, `tests/test_verify_chain_locale_matrix.cpp:25` | 5 |
| `src/grader/grader_sha256.h` | `sicnu::grader::sha256Hex` inline → `sicnu::digest::sha256Hex` | `src/grader/grader_engine.cpp:21`, `src/grader/grader_types.cpp:6` | `tests/test_digest_unification.cpp:23`, `tests/test_grader_engine.cpp:34`, `tests/test_grader_schema.cpp:14`, `tests/test_verify_chain_locale_matrix.cpp:27` | 6 |
| `src/lab/sha256.h` | `sicnu::lab::sha256Hex` inline → `sicnu::digest::sha256Hex` | `src/lab/spec_runtime.cpp:10` (`"sha256.h"` same dir), `src/teaching/verdict_stamp.cpp:3` | `tests/test_digest_unification.cpp:24`, `tests/test_r33_t04_verdict_stamp.cpp:10`, `tests/test_swarm_fix_tail.cpp:45`, `tests/test_teaching_foundation_e2e.cpp:22` | 6 |

GOAL's counts (3/6/8 = 17) were textual/qualified-include counts; the measured **distinct caller files = 17** (5+6+6) — the same total, different per-wrapper split (recorded here; the work is identical: point every caller at `sicnu::digest` and delete the three headers).

Textual comment pins that mention the wrappers (updated in WP A where the touched file is in write scope): `src/platform/digest.h:19` (comment), `src/teaching/verdict_stamp.h:12` (comment), `src/lab/sha256.h:2` (self, dies with the file).

**Out-of-scope wrappers that also exist** (post-#2879 header-only, each with live callers — NOT in this track's write scope, left in place): `src/planner/sha256_util.h` (5 src callers), `src/preflight/sha256.h` (2 src + 5 test callers), `src/repair_planner/repair_sha256.h` (3 src callers). See D-002 for the completion-gate glob implication.

## 2. Verification forwarding-layer inventory (Phase 0 step 5, WP B scope)

`src/verify` = **12 entries**: `CMakeLists.txt` + 11 headers, each a 1-line forwarder `#include "verification/<same-name>.h"` under an identical compat comment ("core moved to src/verification, target sicnu_verification; new code includes verification/… directly").

| Forwarder | Forwards to |
| --- | --- |
| projections.h, verify_context.h, verify_engine.h, verify_error_codes.h, verify_levels.h, verify_locale.h, verify_pack.h, verify_render.h, verify_sha256.h, verify_status.h, verify_types.h | `verification/<same>.h` (all 11 targets confirmed present in `src/verification/`) |

Callers (`git grep -n '"verify/' -- src tests`): **src = 0 lines; tests = 61 lines across 17 files** — test_digest_unification(1), test_evidence_seam(1), test_mixed_swarm_w4_52(3), test_r33_t04_verify_roundtrip(3), test_r35_t04_verifier_evidence(4), test_verifier_adversarial(5), test_verifier_engine(3), test_verifier_levels(4), test_verifier_numeric(3), test_verifier_packs(2), test_verifier_provenance(3), test_verifier_render(4), test_verifier_schema(4), test_verify_adapters(5), test_verify_adapters_grid(4), test_verify_chain_locale_matrix(5), test_verify_core_unification(7). Moved headers keep `namespace sicnu::verify` → include rewrite is purely mechanical.

`src/verify_adapters` = 13 entries (CMakeLists + 6 header/cpp pairs: bounded_io, checkpoint_state_view, fs_artifact_probe, gdal_grid_probe, lab_verify_composer, provenance_sidecar_view) — already includes `verification/…` authority headers; "归位" = its CMake link of the `sicnu_verifier` INTERFACE alias must retarget when the alias dies.

`src/verification` = 65 entries. `sicnu_verifier` (INTERFACE, defined in `src/verify/CMakeLists.txt:17-18`, links `sicnu_verification`) is referenced by: `src/explain/CMakeLists.txt:52` (link), `src/verify_adapters/CMakeLists.txt:38,47,51` (PUBLIC link + guard), `tests/CMakeLists.txt:13495,13506` (two verifier test lanes), `cmake/modules.json` verification module `excluded_targets` (line ~1319), and the `directory` field of the verification module is `src/verify` (must move to `src/verification` when the dir dies).

## 3. Include-direction inventory (Phase 0 step 6, WP C scope)

- `git grep -l -E '#include "processing/' -- src/operators | wc -l` → **141 files** (rc 0).
- `git grep -h -o -E '#include "(processing/[A-Za-z0-9_/]+\.h)"' -- src/operators | sort -u | wc -l` → **113 distinct headers**, ~446 directives.
- Top-25 by directive count: `gdal/gdal_dataset_wrapper.h` 118 · `gdal/gdal_multiband_block_stream.h` 45 · `framework/resource_estimation.h` 39 · `algorithms/sar/sar_metadata.h` 22 · `algorithms/temporal/temporal_stream.h` 21 · `gdal/gdal_grid_compat.h` 14 · `algorithms/satellite_products.h` 14 · `gdal/gdal_block_stream.h` 10 · `algorithms/nodata_utils.h` 10 · `gdal/gdal_cell_geometry.h` 8 · `algorithms/temporal/temporal_fit.h` 8 · `algorithms/spectral_wavelength.h` 7 · `algorithms/sar/sar_complex.h` 7 · `algorithms/math_utils.h` 6 · `features/feature_cube.h` 5 · `algorithms/temporal/temporal_stats.h` 5 · `algorithms/sar/sar_insar.h` 5 · `algorithms/spectral_table.h` 4 · `framework/output_committer.h` 3 · + long tail of ~85 headers with 1–3 directives each (dominated by 1:1 `rs:<algorithm>` operator ↔ `processing/algorithms/<family>/<algorithm>.h` pairs: spectral ×17, sar/* ×~20, temporal/* ×7, registration ×2, primitives ×5, mosaic ×5, band/atmo/brdf/change/endmember/qa/post-classification/resampler/topographic/radiometric/geometric/image_enhancement(+streaming) singles, output_committer, etc.).
- Reverse: `git grep -l -E '#include "operators/' -- src/processing | wc -l` → **9 files** (rc 0): `framework/{atomic_algorithm_adapter.{h,cpp}, execution_resource_bridge.cpp, fused_chain.{h,cpp}, provider_algorithm_adapter.cpp, python_algorithm_adapter.cpp, task_center.cpp, worker_execution_route.cpp}`. Their includes: `operators/framework/{rs_operator_context.h ×3, rs_operator_error.h ×3, rs_operator.h ×2, rs_operator_registry.h ×2, chunk_error_bridge.h ×1}` (= operators_core's declared SPI, processing→operators_core dep exists — **correct direction, untouched**) + `operators/runtime/nvml_inventory.h ×1` (operators module header; separately judged by the gate — left untouched, recorded as observation).
- Module facts driving the extraction home (from `cmake/modules.json`): `operators_core` L0 deps `[]` ("the leaf operators and processing both consume"), `operators` L2 deps `[analysis, data, geospatial, operators_core, processing, runtime, sdk]`, `processing` L2 deps `[data, geospatial, operators_core, platform, qgis_core, runtime, sdk]`. Common low modules of operators+processing: `data, geospatial, operators_core` (+ platform for processing only). `geospatial` is Qt-free → cannot host Qt-typed headers; `operators_core` already claims Qt-adjacent SPI headers (`framework/rs_operator_context.h`, `framework/rs_operator_error.h`) consumed by processing — the established landing pattern.

## 4. Seam inventory (Phase 0 step 7, WP D scope)

| Header | Namespace / content | Role | Callers |
| --- | --- | --- | --- |
| `src/data/internal/network_probe.h` | `sicnu::data::internal`: `struct ProbeOutcome`, abstract `class NetworkProbe`, `class NoNetworkProbe` (header-only, inline default) | module-side injectable I/O seam for remote-map providers (WMS/WMTS/TMS/XYZ); metadata + reachability only, never pixels; keeps src/data Qt-Network-free | `src/data/data_manager.cpp:25` (`"internal/network_probe.h"`), `src/data/providers/{remote_map_provider_common.h, tms_source_provider.h, wms_source_provider.h, wmts_source_provider.h, xyz_source_provider.h}` (`"../internal/network_probe.h"`), `src/app/display/network_probe.h:9` (`"data/internal/network_probe.h"`), `tests/test_project_context_remote_probe.cpp:40`, `tests/test_remote_map_display.cpp:28`, `cmake/modules.json:249` (explicit public line) |
| `src/app/display/network_probe.h` (+ `.cpp`) | `sicnu::display`: `struct CapabilitiesResponse`, abstract `class CapabilitiesFetcher`, `class QgisNetworkProbe final : public data::internal::NetworkProbe`, `makeProductionCapabilitiesFetcher()` | host-side Qt-Network implementation of the seam | `src/app/project_context.h:9` (`"display/network_probe.h"`), `src/app/CMakeLists.txt:76-77` (source list), `src/app/display/network_probe.cpp:1`, `tests/test_network_probe.cpp:15`, `tests/test_app_swarm_w1_09.cpp:48`, `tests/test_app_swarm_w4_17.cpp:187` (source-contract check — must read before move), `tests/CMakeLists.txt:12175-12186` |

Decision D-005: move to `src/data/providers/data_source_probe.h` (autonomy default #2's rename clause fires — same-basename collision with `src/app/display/network_probe.h` is precisely the named trigger; the GOAL's `providers/network_probe.h` path is its "如" example, the basename under it changes). The interface header's own relative includes (`../asset_types.h`, `../data_asset.h`) resolve identically from `providers/`.

## 5. Tooling / docs baselines (WP D)

- `scripts/dev/README.md` tools table (line 18: `modules.py` row) — no `check_includes.py` row (`grep -c check_includes` → 0).
- `docs/architecture/module-map.md` — generated; header says regenerate via `python3 scripts/dev/modules.py graph --format markdown > docs/architecture/module-map.md`.
- `docs/repo-layout.md` — `## Modules` at line 6 region; to be touched only as far as file moves change the layout facts.
- `docs/adr/0218-single-digest-and-verify-core.md` — append "后续：中间层移除" section (autonomy default #3; no new ADR).

## 6. Baseline-red items owned elsewhere (attribution, not this track's failures)

| Item | Owner |
| --- | --- |
| `repair_planner → platform` missing declared dep (1 directive) | #2879's wrapper-header pattern; wrapper out of this track's write scope (D-002) |
| `local-gate.sh --fast` `node` / `translations` steps | track 01 (not merged at Phase 0); GOAL Tests row pre-authorizes recording the failure + `--skip node,translations` rerun |
