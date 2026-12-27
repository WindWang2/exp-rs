# PLAN — arch-debt-layer2-wrappers-and-direction-202612

Phases run in order; a work package is committed whole or listed unfinished (no half-packages in the PR unless the budget dies mid-package, in which case the package is listed unfinished).

## Phase 1 — WP A: delete the three digest thin wrappers

1. Per caller (17 files): replace the wrapper include with `platform/digest.h`; adjust call sites only where the namespace spelling changes (`sicnu::faultlab::sha256Hex` → `sicnu::digest::sha256Hex` etc.). In-module relative includes (`faultlab.h`, `util/canonical_json.cpp`, `lab/spec_runtime.cpp`) point at `platform/digest.h` directly.
2. Update the two comment pins that name the wrappers from files already touched per WP A needs: `src/platform/digest.h:19`, `src/teaching/verdict_stamp.h:12`.
3. Delete `src/faultlab/util/sha256.h`, `src/grader/grader_sha256.h`, `src/lab/sha256.h`.
4. Build: `python3 scripts/dev/build_module.py` for faultlab, grader, lab, teaching, platform (comment only); tests: `ctest -R 'test_digest_unification|test_faultlab|test_grader_engine|test_grader_schema|test_r33_t04_verdict_stamp|test_swarm_fix_tail|test_teaching_foundation_e2e|test_verify_chain_locale_matrix' -j1`.
5. Expect the baseline red pair count to drop 3 → 1 (`repair_planner→platform` stays, D-002).

## Phase 2 — WP B: delete the verification forwarding layer

1. Rewrite 61 `#include "verify/X.h"` lines in 17 test files → `#include "verification/X.h"` (namespaces unchanged: headers declare `sicnu::verify`).
2. Retarget the `sicnu_verifier` INTERFACE alias consumers: `src/verify_adapters/CMakeLists.txt` (PUBLIC link → `sicnu_verification`, guard list updated), `src/explain/CMakeLists.txt` (link → `sicnu_verification`), `tests/CMakeLists.txt` two verifier lanes (→ `sicnu_verification`).
3. Delete `src/verify/` (11 headers + CMakeLists.txt). Registry: verification module `directory` → `src/verification`; remove `sicnu_verifier` from `excluded_targets`; public_headers `*.h` now matches `src/verification` top level (keep the absolute `src/verify_adapters/lab_verify_composer.h` line); drop the now-redundant `src/verification/result_lattice.h` absolute line in favor of the same-directory `*.h` glob.
4. New `tests/test_verify_forwarding_removed.cpp`: `__has_include` static assertions that no `verify/<name>.h` forwarding header resolves; registered in `tests/CMakeLists.txt`.
5. Build verification module + explain; tests: `ctest -R 'test_verify_forwarding_removed|test_verify_core_unification|test_verifier|test_verify_adapters|test_verify_chain_locale_matrix|test_evidence_seam|test_mixed_swarm_w4_52|test_r33_t04_verify_roundtrip|test_r35_t04_verifier_evidence|test_digest_unification' -j1`.
6. `result_lattice` touchpoints ≥ baseline 6 (`git grep -l -F result_lattice -- src`).

## Phase 3 — WP C: operators → processing unidirectional

Chains (grouped by included-header family; per-chain budget ≤ 60 min):

| Chain | Headers (directives) | Move |
| --- | --- | --- |
| C1 gdal runtime | gdal_dataset_wrapper 118, gdal_multiband_block_stream 45, gdal_grid_compat 14, gdal_block_stream 10, gdal_cell_geometry 8 | declarations → `src/operators/framework/gdal/<name>.h` (operators_core claim), impl .cpp stays in `src/processing/gdal/` |
| C2 framework SPI | resource_estimation 39, output_committer 3 | → `src/operators/framework/` |
| C3 sar | sar_metadata 22, sar_complex 7, + ~20 singles | → `src/operators/framework/algorithms/sar/` |
| C4 temporal | temporal_stream 21, temporal_fit 8, temporal_stats 5, + 4 singles | → `src/operators/framework/algorithms/temporal/` |
| C5 misc utils | satellite_products 14, nodata_utils 10, spectral_wavelength 7, math_utils 6, feature_cube 5, spectral_table 4, + singles | → `src/operators/framework/algorithms/` |

Per chain: `git mv` header(s); rewrite includes everywhere (`src/operators`, `src/processing` internals, any other module that includes the moved header — must re-check per header); moved headers must not themselves include `processing/…` (cascade resolved within the chain); impl `.cpp` includes the new path; registry `public_headers` updated (processing loses the moved entries, operators_core gains the claims); module builds + targeted tests per chain; `modules.py includes` re-run.

Then: `--direction` check in `scripts/dev/check_includes.py` (new flag, default-on; same-layer bidirectional = violation per autonomy default #1); new `tests/test_operators_processing_direction.py` asserting `modules.py includes --json` has no `operators→processing` pair; registered in `tests/CMakeLists.txt`.

Deferred-chain rule: any chain whose rewrite set intersects the #2882 file list → deferred (Phase 0 found none; table stays empty unless a chain unexpectedly touches one).

## Phase 4 — WP D: seam + docs

1. `git mv src/data/internal/network_probe.h src/data/providers/data_source_probe.h`; rewrite the 8 caller sites + registry line; verify the source-contract check in `tests/test_app_swarm_w4_17.cpp:187` before touching.
2. `scripts/dev/README.md`: add `check_includes.py` row to the tools table.
3. Regenerate `docs/architecture/module-map.md` via `modules.py graph --format markdown`.
4. `docs/repo-layout.md` Modules section: reflect moved files (verify/ gone, network_probe renamed).
5. ADR 0218: append "后续：中间层移除" section.

## Phase 5 — certification

`bash scripts/local-gate.sh --fast` (+ `--skip node,translations` recording per GOAL), existence assertions (goal-template), full targeted ctest sweep of touched modules.

## Phase 6 — three read-only reviews (#2 adversarial, #3 standards) → REVIEW_LOG.md

## Phase 7 — fix findings, rebase onto origin/master, push, `gh pr create` (do not merge)

## Amendments after the Phase 6 reviews (DECISIONS.md is the authority)

- WP A step 2 promised updating the `src/platform/digest.h:19` comment pin. D-020 keeps that read-only file byte-identical to master; the stale comment is listed in PR_BODY §6 instead.
- WP B step 6: the `result_lattice` baseline on `origin/master` is 7 files, not 6 (review #3 F-008); the gate holds as 7 = 7.
- WP C: the four utility headers `analysis` consumes (`math_utils`, `nodata_utils`, `portable_random`, `tool_path_manager`) first landed under `src/operators/`, which created a same-layer bidirectional pair with `operators → analysis`; they moved on to `data` / `platform` and `analysis` declares `data` (D-018). The direction gate attributes claimed-but-unowned headers to their claiming module (D-018) and loads the standing waiver file by default (D-019).
