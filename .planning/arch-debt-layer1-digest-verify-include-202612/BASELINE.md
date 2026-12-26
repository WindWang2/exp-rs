# BASELINE — arch-debt-layer1-digest-verify-include-202612

Captured: 2026-12-25 · worktree `../exp-rs-arch-debt-layer1-digest-verify-include-202612` · branch `zcode/arch-debt-layer1-digest-verify-include-202612`

## 0. Git / PR state (Phase 0 steps 1–3)

| Item | Value | Evidence (command → exit) |
| --- | --- | --- |
| `origin/master` | `33dbcba45762ec9bece2c8a965f6bf9fa2946757` | `git fetch origin --prune && git rev-parse origin/master` → 0 |
| New commits since GOAL baseline `33dbcba45` | none (`33dbcba45..origin/master` empty) | `git log --oneline 33dbcba45..origin/master` → 0 lines |
| `gh` auth | logged in as `WindWang2` (Linux host; no APPDATA workaround needed) | `gh auth status` → 0 |
| Open PRs | `[]` (0) — no overlap, no ≥50% Mission coverage | `gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName` → `[]`, exit 0 |
| ADR top number | `0217-export-vault-and-mcp-http.md`; **0218 free**; 0213 collision confirmed (`0213-run-history-record.md` + `0213-session-resilience.md`) | `ls docs/adr` |
| Dev preset | `linux-dev` exists in `CMakePresets.json`; preset name `build-dev` (named in GOAL "Build entry") **does not exist** → D-001 uses `linux-dev` | `[base, linux-dev, win-dev, dev-default, offline-lab, ci-fast, ci-full, sanitizer-debug, release-package]` |
| module_registry baseline | `modules=51 layers=6 library_targets=82 link_edges=0 edge_source=none` → OK (text mode, no configured tree yet) | `python3 scripts/dev/modules.py check --no-text-links` → 0 |
| include report baseline | `cross_module_includes=1126 violating_directives=0 violating_pairs=0` | `python3 scripts/dev/modules.py includes` → 0 |

## 1. SHA-256 implementation inventory (Phase 0 step 5)

`git grep -l -E '(class|struct|namespace) [A-Za-z_]*(Sha256|SHA256)|sha256\(' -- src` → 17 non-test files. Classified by K-table presence (`0x6a09e667` etc.) and include graph:

### 1a. Independent in-repo implementations (own compression function) — 10

| # | File (lines) | Public API | Streaming | Raw 32B out | Qt-free | KAT/pin tests | Compiled into |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | `src/geospatial/util/sha256.{h,cpp}` (168) | `sicnu::geo::Sha256` class: `update(void*,len)` / `update(string)` / `finalize()→vector<uchar>` (resets); `sha256Bytes(void*,len)→vector`; `sha256Hex(string)→hex`; `toHex(vector)` | yes | yes | yes | `test_io_identity` (FIPS 180-4 KAT) | `sicnu_geospatial`, and compiled directly into `sicnu_verifier` + `sicnu_verification` |
| 2 | `src/faultlab/util/sha256.{h,cpp}` (188) | `sicnu::faultlab::sha256Hex(void*,len)`, `sha256Hex(string)` | no | no | yes | `test_faultlab` KAT + parity gate | `sicnu_faultlab` |
| 3 | `src/grader/grader_sha256.{h,cpp}` (141) | `sicnu::grader::Sha256` class: `update(const uchar*,len)` / `hexDigest()→hex`; `sha256Hex(string)` | yes | no | yes | `test_grader_schema` (RFC 6234/NIST) + parity gate | `sicnu_grader` |
| 4 | `src/lab/sha256.{h,cpp}` (156) | `sicnu::lab::sha256Hex(string_view)`; `LabSha256` class: `update(void*,len)` / `finalizeHex()→hex` | yes | no | yes | `test_lab_runtime` KAT | `sicnu_lab_runtime` |
| 5 | `src/planner/sha256_util.{h,cpp}` (97) | `sicnu::planner::sha256Hex(string)`; `fingerprint16(string)` (first 16 hex) | no | no | yes | `test_scientific_planner_vocab` | `sicnu_planner` |
| 6 | `src/preflight/sha256.{h,cpp}` (97) | `sicnu::preflight::sha256Hex(string)`; `shortDigest(string)` (16) | no | no | yes | `test_preflight_*` + parity gate | `sicnu_preflight` |
| 7 | `src/repair_planner/repair_sha256.{h,cpp}` (145) | `sicnu::repair::sha256Hex(string)` | no | no | yes | `test_repair_planner_schema` | `sicnu_repair_planner` |
| 8 | `src/processing/framework/output_crypto.cpp` (1673, impl inside) | `sicnu::outputs::sha256Bytes(const uchar*,len,out[32])`; `sha256FileBytes(path,out[32])` (64 KiB chunks); `HmacSha256` (ipad/opad midstate cache); `pbkdf2HmacSha256` (midstate cache, 600k iters) | yes | yes | yes | `test_output_crypto` (published vectors) | `sicnu_processing`; source-inlined into `test_output_crypto`, `test_export_archive` |
| 9 | `src/processing/framework/output_export.cpp` (1716, impl inside) | file-local `Sha256Context` + `sha256Init/Transform/Update/FinalHex`; helpers `sha256HexBytes(data,len)`, `sha256HexFile(path)` | yes (file) | no | yes | via `test_export_archive` roundtrip | `sicnu_processing`; source-inlined into `test_export_archive` |
| 10 | `src/sdk/exprs/plugin_package.cpp` (impl inside, `class Sha256` at :156) | file-local streaming class + `fileSha256Hex(path)` | yes | no | yes | via sdk package tests | `sicnu_sdk` |

### 1b. Qt-backed or local hybrid digest sites — 3

| # | File | API | Note |
| --- | --- | --- | --- |
| 11 | `src/operators/framework/artifact_digest.{h,cpp}` (45) | `sicnu::operators::artifactSha256Hex(path)` — **QCryptographicHash + QFile**, 1 MiB chunks; `isSha256Hex` | named in GOAL write scope → switches to `sicnu::digest` file streaming (D-004). Compiled into `sicnu_operators` (framework/ dir). Callers: `model_runtime.cpp`, `tile_inference_engine.cpp` |
| 12 | `src/agent_ops/repair_approval.cpp` (impl inside) | file-local `Sha256Core` + `sha256(data,len,out[32])` + file-local HMAC-SHA256 (FIPS 198-1) | independent local core (deliberate, comment-documented); switches internals to `sicnu::digest` (D-004). Compiled into `sicnu_agent_ops` (module `agent`) |
| 13 | `src/verify/verify_sha256.{h,cpp}` (19) | `sicnu::verify::sha256Hex(string)` + `sha256Hex(const uchar*,len)` — **wrapper, no own impl**; delegates to `sicnu::geo::sha256Hex` | re-points to `platform/digest.h` (D-005) |

### 1c. Qt `QCryptographicHash` callers (NOT repo SHA-256 implementations; out of unification scope — D-006, D-023)

**Corrected after review #1.** Phase 0 listed three files — the three that happened to sit next to inventoried implementations. The class is much larger: at the base commit **68 non-upstream files under `src/` use `QCryptographicHash`, 57 of them for SHA-256** (`git grep -l -E 'QCryptographicHash::(Sha256|Sha2_256)' 33dbcba457 -- src`). Among them nine repo-defined helper functions, all thin wrappers over Qt's implementation:

| Helper | File | Shape |
| --- | --- | --- |
| `sha256Hex(QByteArray)`, `sha256OfFile(QString, chunkBytes)`, `canonicalFileSha256(QString)` | `src/teaching_admin/json_util.h` | one-shot + 1 MiB chunked `QFile` |
| `sha256OfFile`, `sha256OfBytes`, `sha256OfPath` | `src/agent/cartography/{export,export_manifest,produce}.cpp` | one-shot + chunked file |
| `sha25616` | `src/agent/harness/workflow_ir.cpp` | one-shot, 16-hex truncation |
| `capsuleSha256Hex`, `hashFileSha256` | `src/experiment/capsule/capsule_document.cpp`, `src/experiment/reproduction_bundle.cpp` | one-shot + chunked file |
| `sha256(QByteArray)` | `src/agent/runtime/conversation_checkpoint_store.cpp`, `python_approval_snapshot.cpp`, `src/operators/runtime/python_environment.cpp` | one-shot (the three Phase 0 named) |

They are callers of a library primitive, not implementations of the algorithm, and stay (D-023). `src/operators/framework/artifact_digest.{h,cpp}` was the one Qt-backed site the GOAL's write scope named, and it was migrated.

### 1d. Upstream (untouched per GOAL)

- `src/core/auth/qgsauthcrypto.{h,cpp}` + any `src/core`/`src/gui` upstream crypto usage.

### 1e. Caller census per implementation header (`git grep -n '<header>' -- src tests`)

| Header | src callers (beyond own .cpp) | test callers |
| --- | --- | --- |
| `geospatial/util/sha256.h` | geospatial: fabric/mirror.cpp, fabric/object_store.cpp, identity/asset_identity.cpp, io/finalize_manifest.cpp, remote/range_cache_disk.cpp, remote/remote_identity_token.cpp, stac/stac_client.cpp; operators/rs/rs_product_import_plan.cpp; verification/digest.cpp; verify/verify_sha256.cpp | test_io_fabric_replay_11, test_io_finalize_manifest, test_io_identity, test_product_import_plan11, test_r32_t05_ops_sdk |
| `faultlab/util/sha256.h` | in-module only: faultlab.h (`util/sha256.h`), util/canonical_json.cpp (`sha256.h`) → used by fault_report.cpp, fault_runner.cpp via `canonical::sha256HexOf/trySha256HexOf` | test_faultlab, test_verify_chain_locale_matrix |
| `grader/grader_sha256.h` | grader_engine.cpp, grader_types.cpp, lab_pack/lab_pack.cpp (uses `grader::Sha256` streaming + `hexDigest()` at :93/:159) | test_grader_engine, test_grader_schema, test_verify_chain_locale_matrix |
| `lab/sha256.h` | in-module: spec_runtime.cpp (`sha256.h`); teaching/verdict_stamp.cpp (`LabSha256` :37 + `sha256Hex` :137) | test_r33_t04_verdict_stamp, test_swarm_fix_tail, test_teaching_foundation_e2e |
| `planner/sha256_util.h` | planner: live/capability_live.cpp, planner_core.cpp, planner_proposal.cpp, scientific_plan.cpp; science_context/planner_goal_projection.cpp (`fingerprint16`) | test_scientific_planner_vocab |
| `preflight/sha256.h` | preflight: engine.cpp, report.cpp | test_preflight_engine, test_preflight_render, test_preflight_report_schema, test_verify_chain_locale_matrix |
| `repair_planner/repair_sha256.h` | in-module: repair_planner.cpp, repair_schema.cpp, repair_state.cpp; agent_ops/repair_approval.cpp (only as comment anchor; carries its own local core) | test_repair_planner_schema |
| `operators/framework/artifact_digest.h` | operators/runtime/model_runtime.cpp, operators/runtime/tile_inference_engine.cpp | — |
| `verify/verify_sha256.h` | verify_adapters/fs_artifact_probe.cpp; in-module: verify_levels.cpp, verify_pack.cpp, verify_types.cpp (relative `verify_sha256.h`) | test_verifier_schema, test_verify_adapters, test_verify_adapters_grid, test_verify_chain_locale_matrix |
| `processing/framework/output_crypto.h` | processing/framework/export_archive.h | test_export_archive, test_output_crypto |

### 1f. CMakeLists compiling a sha256 TUs (baseline)

- `src/geospatial/CMakeLists.txt:22` — `util/sha256.cpp` (own)
- `src/faultlab/CMakeLists.txt:21` — `util/sha256.cpp` (own)
- `src/verify/CMakeLists.txt:17` — `${CMAKE_SOURCE_DIR}/src/geospatial/util/sha256.cpp` (direct compile)
- `src/verification/CMakeLists.txt:52` — `${CMAKE_SOURCE_DIR}/src/geospatial/util/sha256.cpp` (direct compile)
- `tests/CMakeLists.txt` — no direct sha256.cpp compiles (grep clean); `test_output_crypto`/`test_export_archive` source-inline `output_crypto.cpp`/`output_export.cpp`

## 2. Verification-core inventory (Phase 0 step 6)

### 2a. `src/verify` — ADR 0172 "Unified Scientific Verifier" (22 entries)

Target `sicnu_verifier` (STATIC, PIC). **Hard layer guard (CMakeLists FATAL_ERROR): links `jsoncpp` only** — "dependency-free leaf … must never grow a downstream link" (workflow_run_coordinator cycle precedent). Sources: verify_status, verify_locale, verify_error_codes, verify_sha256, `${CMAKE_SOURCE_DIR}/src/geospatial/util/sha256.cpp` (compiled in directly), verify_types, verify_engine, verify_pack, verify_levels, verify_render, projections. Provider seam: `verify_context.h` (adapters implement it).

**Production consumers**: `src/verify_adapters/**` only (bounded_io.cpp, fs_artifact_probe.{h,cpp}, checkpoint_state_view.h, provenance_sidecar_view.h, gdal_grid_probe.h, lab_verify_composer.cpp ×3). `src/explain` LINKS `sicnu_verifier` but includes **no** verify headers (grep: 0 hits) — the link is vestigial, kept untouched (D-007). *(Corrected after review #1: Phase 0 also named `src/preflight`; it does not link the verifier — `sicnu_verifier` appears in `src/preflight/` only in a CMake comment, and its links are jsoncpp and `sicnu_data`.)*

### 2b. `src/verification` — three-valued scientific checks + shared verdict algebra (45 entries)

Target `sicnu_verification` (STATIC). Links: `sicnu_contracts` (PRIVATE; packs_builtin derives from contract registry) + jsoncpp. Compiles `src/geospatial/util/sha256.cpp` directly ("does not grow another digest implementation or a downstream library dependency"). Groups: core semantics (status_lattice, failure_codes, canonical_json, verification_types, availability, evidence, spec, digest), runners (check_runner, report), check families (state/artifact/numeric/relational/provenance/reproducibility/cross_output), composition+presentation (pack, packs_builtin, render_teaching, render_agent), `result_lattice.h` (header-only shared verdict algebra, ADR 0212 / #2319; "empty → Indeterminate" semantics).

**Production consumers**: `src/agent/harness/harness_verification.cpp`, `src/agent/harness/plan_tools.cpp`, `src/agent_loop/session_seams.cpp` — **all via `verification/result_lattice.h` only**; plus `src/verify/verify_status.cpp` (via `verification/result_lattice.h`; no link edge needed — header-only). CLI/experiment/repro_bundle callers not found in src include census beyond these.

**`result_lattice` baseline (gate 3 anchor)**: `git grep -l -F result_lattice -- src` → **6 files today** (harness_verification.cpp, plan_tools.cpp, session_seams.cpp, result_lattice.h, status_lattice.cpp, verify/verify_status.cpp). GOAL text said 7 (PR_BODY #2319 counts `lab_grader_kernels.cpp`, no longer matching at this SHA — refactored upstream since). Recorded baseline = 6; gate applied as "no reduction vs measured baseline".

### 2c. `src/verify_adapters` — ADR 0172 provider adapters (13 entries)

`sicnu_verify_adapters` (bounded_io, fs_artifact_probe, provenance_sidecar_view, checkpoint_state_view; links `sicnu_verifier` PUBLIC, guard: jsoncpp+verifier only) + `sicnu_verify_adapters_gdal` (gdal_grid_probe, lab_verify_composer; links adapters + `Sicnu::Geospatial`, guard: those only). "Adapt existing authorities onto the verifier's provider interfaces … must never become a second verifier." Production path: `lab_verify_composer` → linked into `libsicnu_agent.so` (PIC).

### 2d. Overlapping-function pairs (same job on both sides)

| Concept | src/verify side | src/verification side |
| --- | --- | --- |
| verdict/status algebra | verify_status.{h,cpp} (delegates to result_lattice since #2319) | status_lattice.cpp + result_lattice.h (authority) |
| types/serde | verify_types.{h,cpp} (spec/report documents, sha256-sealed) | verification_types.{h,cpp} + spec.cpp + report.cpp |
| digest | verify_sha256.{h,cpp} → geo sha256Hex | digest.{h,cpp} → canonicalJson + geo sha256Hex |
| error codes | verify_error_codes.{h,cpp} | failure_codes.{h,cpp} |
| pack | verify_pack.{h,cpp} (bundle manifest verification) | pack.cpp/packs_builtin.{h,cpp} (check-pack composition) |
| rendering | verify_render.{h,cpp}, projections.{h,cpp} | render_teaching.{h,cpp}, render_agent.{h,cpp} |

Both sides are three-valued (`sicnu::verify::VerificationStatus` and `sicnu::verification::LatticeVerdict` are each Pass / Fail / Indeterminate); what differs is API shape, namespace and wire formats, not the lattice. Convergence already happened at the algebra level via `result_lattice` (#2319 — `verify_status.cpp` delegates to it). Feature tests must pin BOTH sides' verdicts on the shared algebra boundary. [Corrected 2026-12-26: an earlier draft of this line called the verify engine "two-valued", which was wrong.]

## 3. Include-root status (Phase 0 step 7)

- `python3 scripts/dev/modules.py includes` → `cross_module_includes=1126 violating_directives=0 violating_pairs=0`.
- Provisional private-header census (default public rule = top-level `*.h` of the target module's declared directory; upstream modules qgis_core/qgis_gui/qgis_native treated as all-public; files with ambiguous module mapping skipped, same as `modules.py include_report`):

  **392 private-include sites / 153 unique target headers** (incl. 3 sites on `geospatial/util/sha256.h` — resolved by WP A).

  By target module: geospatial 159, agent 47, runtime 45, data 35, analysis 23, processing 21, experiment 18, session 11, plugins 9, explain 6, sdk 5, help 3, python 3, study 2, scientific_state 2, planner 1, experiment_studio 1, display 1.
  By source module: app_shell 98, operators 88, cli 57, agent 27, data 27, processing 20, task_center 15, experiment_studio 10, display 9, analysis 7, python 4, verification 4, workflow 4, dataset 3, experiment 3, plugins 3, teaching 3, core_bridge 2, +8 modules with 1 each.

  Top private headers: `geospatial/util/atomic_fs.h` (52), `runtime/observability/fault_point.h` (18), `data/governance/workspace_service.h` (13), `processing/framework/json_params_converter.h` (11), `runtime/observability/trace.h` (11), `geospatial/raster/raster_reader.h` (8), `geospatial/remote/offline_gate.h` (7), `geospatial/crs/crs_policy.h` (7).

  Interpretation (drives WP C): the bulk are de-facto module interfaces (subdirectory headers consumed across modules) → declared public via `public_headers` globs; genuinely private surface (`internal/`, `*_impl.h`, app/python internals per REVIEW §2) is a small residue → fixed in place or deferred with reasons.

### 3a. Outcome (WP C)

The provisional census above under-counted: it skipped every file in an ambiguous directory. The gate as built derives ownership from target source lists first (then stem pairing, directory consensus, an unambiguous declared directory), so on the undeclared tree it sees **2361 cross-module `#include` directives and 1542 private sites** — 1492 on owned headers plus 50 on headers no module's surface covered. (Quoted includes only: 2325 and 1537; the gate was extended to angled `#include <…>` after review #2 found them invisible — D-022.) By target module before the declarations: processing 620, operators_core 329, geospatial 163, operators 78, agent 63, task_center 52, unowned 50, runtime 48. Largest module pairs: `operators → processing` 446, `operators → operators_core` 290, `app_shell → processing` 64.

Top private headers before the declarations — **corrected after review #1**: the Phase 0 ranking above (`atomic_fs.h` 52, `fault_point.h` 18, …) missed the largest ones because they sit in directories the provisional census skipped. Real ranking (final gate, 1542 sites / 327 headers): `operators/framework/rs_operator_error.h` 172, `operators/framework/rs_operator_context.h` 157, `processing/gdal/gdal_dataset_wrapper.h` 141, `geospatial/util/atomic_fs.h` 53, `processing/gdal/gdal_multiband_block_stream.h` 46, `processing/framework/resource_estimation.h` 39, `processing/framework/task_center.h` 33, `operators/framework/rs_operator_registry.h` 31, `processing/algorithms/sar/sar_metadata.h` 22.

After the declarations (378 lines, 51 modules): `cross_module_private_includes=0`, `unmapped_target_includes=0`.

**Deferred table (`--deferred` waivers): empty.** No site is waived. The one private-by-name site, `src/app/display/network_probe.h → src/data/internal/network_probe.h`, is a documented host/module seam and is declared as an explicit registry line under `data` instead (D-021).

| Site | Header | Reason | Follow-up |
| --- | --- | --- | --- |
| — | — | no waived sites | — |

Waiver format, should a later track need one: `[{"site": "<including file>", "header": "<included header>", "reason": "..."}]`; a waiver whose site no longer exists fails the gate.

What the gate does not see, so nobody mistakes it for more than it is: `tests/` is not scanned (only `src/**`); angle includes and same-directory relative includes are skipped; 59 directives are written from the 55 files no registered target compiles (`unmapped_includer_directives`, counted, not attributed); headers in directories several modules declare have no owner and are judged by the family/claim rule (D-020) — 57 in-family includes and 112 covered by a declared surface today.

## 4. Module registry facts

- `cmake/modules.json` schema `sicnu.modules/1`: 51 modules / 6 layers; `verification` module (L1) already owns all four verify targets (`sicnu_verifier`, `sicnu_verify_adapters`, `sicnu_verify_adapters_gdal`, `sicnu_verification`), directory `src/verify` — so WP B is intra-module consolidation (no registry merge needed).
- Multi-module directories: `src/app` (ui, display, session, app_shell), `src/core` (qgis_core, core_bridge), `src/operators` (operators_core, operators), `src/workflow` (workflow, workflow_runtime), `src/processing` (processing, task_center) — WP C file→module mapping must disambiguate. *(Corrected after review #1: Phase 0 also put `app_help` and `app_agent_ops` under `src/app`; they declare `src/app/help` and `src/app/agent_ops`, each the sole module of its directory.)* The mapping as built uses target source lists first, then stem pairing, directory consensus, an unambiguous declared directory — never a longest-prefix guess (D-020).
- `platform` module: `sicnu_platform` STATIC, PIC, install-exported; header-only precedent `src/platform/jsonio.h` ("No Qt and no extra link edge") is the pattern for `src/platform/digest.h`.
- Established leaf-library convention: compile a shared digest TU directly into the leaf target instead of adding a link edge (`sha256.cpp` compiled into 3 targets today; sicnu_verifier/sicnu_verification CMakeLists comments say so explicitly). WP A follows this convention (D-002) — zero new link edges, zero `depends_on` changes.
