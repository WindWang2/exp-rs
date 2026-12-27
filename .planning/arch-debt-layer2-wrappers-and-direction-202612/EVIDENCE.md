# EVIDENCE — arch-debt-layer2-wrappers-and-direction-202612

Policy: every capability claim maps to a local command + exit code, or is marked not-executed. No CI results are read at any point (GOAL hard rule).

## Phase 0 (2026-12-27)

| Claim | Command | Exit | Result |
| --- | --- | --- | --- |
| origin baseline | `git fetch origin --prune && git rev-parse origin/master` | 0 | `9117f5d06d866fbfa077532683ff7ba16239b147`; 28 commits since `8e5b6a368` (incl. #2883 merge) |
| gh auth | `gh auth status` | 0 | logged in as `WindWang2` (Linux host) |
| open PRs | `gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName` | 0 | only #2882 (test-burndown; no Mission overlap) |
| #2882 files | `gh pr list --state open --json number,files` | 0 | 11 files; `output_export.cpp` absent; `output_crypto.cpp` + `.gitignore` present |
| worktree | `git worktree add ../exp-rs-arch-debt-layer2-wrappers-and-direction-202612 -b zcode/arch-debt-layer2-wrappers-and-direction-202612 origin/master` | 0 | HEAD `9117f5d06d` |
| wrapper census | `git ls-files 'src/faultlab/util/sha256*' 'src/grader/grader_sha256*' 'src/lab/sha256*'`; `git grep -n -E '...' -- src tests` | 0 | see BASELINE §1 (17 distinct caller files) |
| forwarding census | `git ls-tree -r --name-only HEAD -- src/verify` (12 entries); `git grep -n '"verify/' -- src tests` | 0 | 61 lines / 17 test files; src = 0 |
| direction census | `git grep -l -E '#include "processing/' -- src/operators \| wc -l`; reverse; `python3 -I -B scripts/dev/modules.py includes` | 0 | 141 files / 113 headers / ~446 directives; reverse 9; violating_pairs=3 (#2879 wrapper deps) |
| seam census | `git ls-files '*network_probe*'`; `git grep -n 'network_probe' -- src tests cmake` | 0 | see BASELINE §4 |
| subagent #1 independent recount | background Explore agent, read-only, HEAD-identical worktree | — | four sections returned; counts identical to main-agent inventory (reconciled, zero divergence) |
| not-executed this phase | configure/build (no code change yet), RSS/load logging (no build yet) | — | — |

## Phase 1 — WP A (2026-12-27)

| Claim | Command | Exit | Result |
| --- | --- | --- | --- |
| configure (once for the track) | `cmake --preset linux-dev` | 0 | "Generating done (42.1s)"; build dir `.build/linux-dev` (D-001 preset note) |
| wrapper deletion | `git rm src/faultlab/util/sha256.h src/grader/grader_sha256.h src/lab/sha256.h` | 0 | 3 files deleted |
| residual wrapper refs | `git grep -n -E 'faultlab/util/sha256\|grader_sha256\|"lab/sha256' -- src tests scripts docs` | 0 (hits only) | only `docs/adr/0218` line 24 (historical record; ADR gets the WP D follow-up section). **Corrected in Phase 6 (review #3 F-002):** this pattern required a leading quote, so it missed `src/platform/digest.h:19` — a comment naming `lab/sha256.h`. That file is read-only for this track (D-020); the comment is listed in PR_BODY §6 |
| residual legacy symbols | `git grep -n -E 'sicnu::(faultlab\|grader\|lab)::sha256Hex' -- src tests` | 1 (no hits) | clean |
| module builds | `python3 -I -B scripts/dev/build_module.py faultlab` / `grader` / `lab` / `teaching` | 0 / 0 / 0 / 0 | sequential, preset parallelism (-j2 family) |
| test-target build | `cmake --build --preset linux-dev --target <8 targets>` | 0 (after 2 fix-ups) | first pass failed twice: unqualified `sha256Hex` left at `test_grader_schema.cpp:129`; `test_grader_engine.cpp` lacked `platform/digest.h` (include added). Both fixed; rebuild clean |
| targeted suites | `ctest -R 'test_digest_unification\|test_faultlab\|test_grader_engine\|test_grader_schema\|test_r33_t04_verdict_stamp\|test_swarm_fix_tail\|test_teaching_foundation_e2e\|test_verify_chain_locale_matrix' -j1` | **8** | **55/56 passed**; the one failure is `test_faultlab_params_r8_NOT_BUILT` — a separate executable outside the build list. (Exit code restated in Phase 6, review #3 F-003: a run with a `_NOT_BUILT` case cannot exit 0; the row first recorded 0.) |
| recovery for that one case | `cmake --build --preset linux-dev --target test_faultlab_params_r8` then `.build/linux-dev/tests/test_faultlab_params_r8` | 0 / 0 | binary run: "All tests passed (85 assertions in 5 test cases)" → the family is effectively 56/56. Its ctest discovery registers no case names (pre-existing infra quirk, noted) |
| gate-1 glob (literal) | `git ls-files 'src/*/sha256.*' 'src/*/grader_sha256.*'` | 0 | output: `src/preflight/sha256.h` only — the out-of-scope wrapper kept per D-002. (Corrected in Phase 6, review #2 F-2: a pathspec `*` crosses `/`, so on master this glob matched four files including the two-level `src/faultlab/util/sha256.h`; `planner/sha256_util.h` and `repair_planner/repair_sha256.h` do not match it.) |
| commits | WP A `a1125a06dd` → rebased; prep `d702bdcf55` (--direction gate + two new test files) → rebased onto `origin/master` (5 new upstream commits) | 0 | `git rebase origin/master` → "成功变基" 3/3, no conflicts |
| resource log | 60 s sampler → `/tmp/l2-rss.log` | — | 1-min load peaked ~6.2 (vs 16 cores; -j1 trigger of >24 never approached) → `-j2` kept throughout; RSS sampler under-counted short-lived ccache children — recorded as a measurement limitation, load trigger used instead |
| baseline-violation movement | `python3 -I -B scripts/dev/modules.py includes` | 0 | before: 3 violating pairs (faultlab/grader/repair_planner→platform); after WP A edits: faultlab→platform 1 (canonical_json.cpp), grader→platform 2, repair_planner 1; same-layer L0→L0 → direction-legal (D-008); deps burn-down remains informational and out of scope |

Files touched (17): src/faultlab/{faultlab.h, util/canonical_json.cpp}, src/grader/{grader_engine.cpp, grader_types.cpp}, src/lab/spec_runtime.cpp, src/teaching/{verdict_stamp.cpp, verdict_stamp.h (comment pin)}, tests/{test_digest_unification, test_faultlab, test_grader_engine, test_grader_schema, test_r33_t04_verdict_stamp, test_swarm_fix_tail, test_teaching_foundation_e2e, test_verify_chain_locale_matrix}.cpp; deleted: 3 wrapper headers. `git status --porcelain` snapshot at commit: see commit `a1125a06dd` (rebased) — 17 modified, 3 deleted.

## Phase 2 — WP B (2026-12-27)

| Claim | Command | Exit | Result |
| --- | --- | --- | --- |
| forwarding includes rewritten | python rewrite with per-file counts (`#include "verify/` → `#include "verification/`) | — | 61 lines / 17 test files (matches BASELINE §2 census exactly); residuals only in the new pin test's `__has_include` literals |
| src/verify deleted | `git rm -r src/verify` | 0 | 12 entries; `ls src/verify` → "没有那个文件或目录" |
| `sicnu_verifier` consumers retargeted | verify_adapters CMakeLists (PUBLIC link + guard + comments), tests/CMakeLists.txt 14 link tokens (regex-count asserted) + 4 comments, root CMakeLists `add_subdirectory(src/verify)` removed (D-010 mandatory reference fix), 13 stale comment mentions in touched test files | — | repo-wide `git grep sicnu_verifier` → only historical-narrative comments remain (root CMakeLists note, preflight "precedent", verification "moved from", lab_verify_composer.h, explain's forbidden-link guard list, which named the deleted target and so had gone vacuous — retargeted to `sicnu_verification` in Phase 6) |
| registry | verification module `directory` → `src/verification`, public_headers `["*.h","src/verify_adapters/lab_verify_composer.h"]`, `sicnu_verifier` removed from excluded_targets | — | `modules.py check --no-text-links` → OK, `modules=51 layers=6 library_targets=81 link_edges=223` (one fewer target: the deleted alias) |
| configure (twice) | `cmake --preset linux-dev` | 1 → 0 | first run failed at root `CMakeLists.txt:873 add_subdirectory(src/verify)` (caught and fixed); second run green |
| module build | `build_module.py verification` | 0 | sicnu_verification + both adapters targets |
| test target build | 8 verifier lanes + 7 `_14` lanes + robustness_r4 + r16a_14 + the 10 rewritten-lane executables + `sicnu_agent` | 0 all | agent relink picks up adapters→verification link change |
| suites | `ctest -R '<verifier family>' -j1` (three passes; widened build list until nothing NOT_BUILT) | 0 | **100% passed out of 239** incl. the new `test_verify_forwarding_removed` |
| result_lattice ≥ baseline | `git grep -l -F result_lattice -- src \| wc -l` | 0 | 7 files = baseline 7 (`git grep -l -F result_lattice origin/master -- src \| wc -l` → 7; the row first said "baseline 6" — review #3 F-008) |
| gate-2 tree check | `git ls-tree -r --name-only HEAD -- src/verify` → 0 entries | — | confirmed at commit time |

## Phase 3 — WP C (2026-12-27)

| Claim | Command | Exit | Result |
| --- | --- | --- | --- |
| C1 gdal/raster family | `git mv` ×7 → `src/data/raster/` + resolver-based include rewrite | — | 359 files rewritten; consumers all declare `data` (measured) |
| family bulk move | 110 headers (`processing/algorithms/**`, `features/`, `framework/{resource_estimation,runtime_paths}.h`, `tools/tool_path_manager.h`) → `src/operators/algorithms/**` / `src/operators/framework/` (four of them moved on to `data` / `platform` in Phase 6, D-018) | — | 457 files rewritten; family dirs are no-source → headers unmapped → D-020 claimed-surface rule governs; operators claims added (`algorithms/*.h` + 4 family globs + `features/*.h` + 3 framework singles) |
| mis-move correction | bulk script's else-branch doubled `framework/` for 7 headers; 4 reverted to processing (atomic_algorithm_registry, json_params_converter, output_committer, scientific_contracts), 3 re-placed; 167+1 include texts fixed (quoted+angled) | — | `git grep 'framework/framework\|framework/contracts\|framework/tools'` → 0 |
| vestigial includes deleted | rs_spectral_index_operator.cpp (json_params_converter + scientific_contracts), rs_temporal_index_operator.cpp (scientific_contracts) | — | zero symbol usage measured before deletion |
| C2b output-commit seam | new `src/data/output_commit_seam.h`; `OutputCommitter : QObject, OutputCommitSeam` (+override); operators sites switch to `OutputCommitSeam&` | — | chunked_run.h member + asset_index_pipeline signature changed; injection sites unchanged (derived→base implicit) |
| atomic provider seam | new `src/operators/framework/rs_atomic_provider.h`; registry implements `sicnu::operators::setAtomicAlgorithmProvider` (wraps in RsOperatorAdapter, same timing/locks); `rs_operators_init.cpp` names no processing type | — | `git grep setRsOperatorProvider` → 0 |
| operators→processing includes | `git grep -E '#include .processing/' -- src/operators` | 1 (no match) | **zero**; `modules.py includes --json` operators→processing pairs `[]` |
| privacy gate | `check_includes.py --json` | — | `cross_module_private_includes=0` (after claim migration; intermediate 93→9→0 measured) |
| direction gate | `check_includes.py --json --direction --deferred cmake/include-deferred.json` | 0 | upward 0 / bidirectional 0 / waived 2 (D-013) |
| D-011 fixes | design_tokens→display (27 rewrites + claim + test path + `docs/ui-architecture.md`); radiometric_state→data/raster (14 consumers); contract_inventory→cli (target+3 docs+script+test path; new edge `cli→contracts`); stac ledger seam (`archive_ledger.h` in geospatial) + local streamed digest on `std::ifstream`+`pathFromUtf8`; sdk fwd-declares RSOperator (rs_operator/logger source move REVERTED — logger is Qt-bound, see D-011 amendment); complete-type includes added at 3 plugin-host TUs + 16 test TUs (20 include lines — review #3 F-007) | — | direction pairs eliminated except the 2 waived |
| direction unittest | `python3 -I -B tests/test_operators_processing_direction.py -v` and `python3 -B -m unittest tests/test_operators_processing_direction.py -v` | 0 / 0 | OK (2 tests); the GOAL's literal `-m unittest`+`-I` form is structurally impossible on Python ≥3.11 (-I implies -P: cwd absent from sys.path for ANY tests/ file) — recorded as host deviation, both equivalent forms green; ctest lane `operators_processing_direction` registered (direct script run under -I) |
| registry | claims: processing −110 moved +7 staying restored; operators +13; operators_core unchanged-final; data `raster/*.h`; display `display/design_tokens.h`; geospatial `stac/publish/archive_ledger.h`; edges: `cli→contracts` only | — | `modules.py check` OK (51/6/81/223) |
| configure | `cmake --preset linux-dev` (×4 across the phase) | 0 final | first run caught root `add_subdirectory(src/verify)`; later runs validated link edges after source moves |
| full build — convergence | `cmake --build --preset linux-dev`, 20 passes (logs `/tmp/l2-full-build{,2..20}.log`) | first green at pass 20 | each pass stopped at the first real defect; every failure is listed in "WP C build convergence" below with its fix — none waived |
| full build — WP C final state | `cmake --build --preset linux-dev` after the path-reference fixes (54 self-path comments, 19 test pins) | **0** | `[1967/1967]`, 0 FAILED; every test executable linked (no `_NOT_BUILT` left to build) |
| resource log | 60 s load sampler → `/tmp/l2-rss5.log` | — | 1-min load peak 6.42 on 16 cores (-j1 trigger is > 24) → `-j2` throughout |
| gates at WP C state | `check_includes.py --json --deferred cmake/include-deferred.json --direction`; `modules.py check`; `modules.py includes --json` | 0 / 0 / 0 | privacy 0 · direction ok (2 waived, D-013) · registry OK 51/6/81/223 · operators→processing pairs `[]` |
| existence assertions (dry run) | goal-template "存在性断言" two commands | — | both outputs empty (pass); `git diff --name-only origin/master -- .github` → 0 lines |

### WP C test evidence (single sequential ctest process throughout)

| Suite | Command | Result | Attributable to this track |
| --- | --- | --- | --- |
| FAST label | `QT_QPA_PLATFORM=offscreen ctest -L FAST -j1 --output-on-failure` (13160 tests) | 13156 passed, 4 failed | **1** — fixed, see below |
| after the fix | same binary rerun of the 4 affected/gate tests | 4/4 passed | — |
| SLOW label | `ctest -L SLOW -j1 --output-on-failure` (115 tests) | 106 passed, 9 failed | **0** |
| whole tree | `ctest -N` | 13306 tests, `_NOT_BUILT` placeholders **0** | — |
| gates via ctest | `ctest -R 'harness-pinned Python\|operators_processing_direction\|^include_root_policy$\|^module_registry$'` | 4/4 passed (incl. `module_registry` and `include_root_policy` with the deferred file wired in) | — |

**FAST failure that was mine (fixed):** `tests use the harness-pinned Python interpreter` (`test_buildci_swarm_w2b_32.cpp:78-79`) — my first registration of the direction lane called `find_package(Python3 …)` and `${Python3_EXECUTABLE}` in `tests/CMakeLists.txt`, which that test forbids. The lane moved next to `include_root_policy` and uses the harness-pinned `${_sicnu_py_module_registry}` + `sicnu_set_test_env`. Rerun green.

**Baseline-red (test source AND every file the test reads are byte-identical to `origin/master`; the pinned fact already fails there):**

| Test | Evidence of attribution |
| --- | --- |
| FAST `the mission family is wired into every surface` | pins a string in `pi/exp-rs-spatial.ts` (read-only for this track, untouched); `git show origin/master:pi/exp-rs-spatial.ts \| grep -c` → 0 |
| FAST `test_mixed_swarm_w4_34::expression line edits validate for real…` | pins `"parserError() const { return true; }"` in `src/gui/antigravity_codeeditor_stubs.cpp`; replaced upstream by `632f50d087` (#2908); 0 occurrences on `origin/master` |
| FAST `test_buildci_swarm_w6b_01::… scientific-recipe preflight operators match executable stages` | reads `data/agent/scientific_recipes/lab.lab14_cartographic_mapping.json` (0 diff); on `origin/master` required = 3 operators, executable = 1 (last changed upstream by `650f20ecbf`) |

**SLOW failures, each reproduced on a master-equivalent build** (`exp-rs-foundation-fast-suite-green-202612c`, HEAD `03d14188ea` — an ancestor of `origin/master`, 0 dirty files; its existing test binaries run directly, nothing built or written there) or matched to an upstream record:

| Test | Attribution |
| --- | --- |
| `ebench dag multi-step cache hit` | upstream D-060 (`foundation-fast-suite-green-202612c/DECISIONS.md:68`): oracle/cache-materialization mismatch on master. This branch's diff to `src/processing/framework/task_center.cpp` is 2 include lines; the `cache="hit"`-only write is intact; no execution-cache/fingerprint source changed |
| `test_dataset_quality_scale` "100k metadata catalog…" | baseline run fails at the same `:340 REQUIRE( report.has_value() )`, 710/711 |
| `test_agent_catalog_locale` "Fresh English and Chinese desktop hosts…" | baseline run fails the same child-exit REQUIRE |
| `test_challenger_m1_2_harness` | baseline run fails Suite 8 at the same `:683` assertion |
| `test_edit_roi_semantics` | baseline run fails `:209`/`:213` with the same values (30 vs 12, 255 vs 169) |
| `test_r16_E_help_parsing_robustness` "huge fields and huge field names…" | upstream record `foundation-derived-data-resync-202612/PR_BODY.md:73` (host Qt 6.12.1 JSON key-length limit on synthetic input); this branch has 0 changes under `src/help`, `src/platform`, and the test source |
| `python_bindings_smoke` | host: `ModuleNotFoundError: No module named 'numpy'` |
| `launcher_parity_conformance` | host: `AssertionError: SRE module mismatch` (interpreter/stdlib mismatch) |
| `test_r16_E_i18n_translation_freshness` | the translations debt the GOAL's Tests row pre-authorizes recording; every listed message belongs to upstream features |

**Operational incident (mine):** see "Operational note" above — two concurrent ctest processes corrupted PRE_TEST discovery caches; cleaned and rerun sequentially.

### WP C build convergence (every non-green pass and its fix)

| Pass | First failing TU | Cause | Fix |
| --- | --- | --- | --- |
| 1 | `stac_item_writer.cpp` | `ArchiveLedgerEntry`/`findArchiveEntry`/`ColdCopyStatus` were real uses, not vestigial includes | ledger contract carved into `geospatial/stac/publish/archive_ledger.h` (D-011.2) |
| 2 | `rs_operation_logger.cpp` | `<QFile>` — cannot live in the Qt-free `operators_core` leaf | source move reverted; `plugin_interface.h` forward-declares `RSOperator` (D-011.4) |
| 3 | `stac_item_writer.cpp` | local digest helper used VSI without the GDAL VSI header | rewritten on `std::ifstream` + `portable::pathFromUtf8` |
| 4 | `plugin_host_process_runtime.cpp` | `unique_ptr<RSOperator>` needs the complete type | host TUs include `operators/framework/rs_operator.h` |
| 5 | `glcm_texture.cpp` | same-directory `"nodata_utils.h"` no longer resolves | resolver sweep for unresolvable same-dir / include-root-relative forms (177 lines) |
| 6–7 | — | sweep wrote a leading `/` into 177 paths (my `[3:]` slice bug) | stripped; residual scan 0 |
| 8 | `cli_tool_discovery.cpp` | `"framework/runtime_paths.h"` resolved via `src/processing` include dir | generalized sweep (rule: basename of a moved header that resolves nowhere) |
| 9 | `spectral_tcimf.cpp` | `RM` porcelain state not parsed by the sweep | parser fixed (all `R*` states) |
| 10–11 | `atomic_algorithm_registry.cpp` | my text replacement swallowed three closing `}`; two namespace-internal names unqualified | braces restored; `sicnu::processing::` qualification added |
| 12 | `asset_index_pipeline.{h,cpp}` | seam type spelled `sicnu::data::OutputCommitSeam`, declared in `sicnu` | call sites use `sicnu::OutputCommitSeam` |
| 13 | `rs_spectral_index_operator.cpp` | `sicnu::processing::contracts::*` and `jsonValueFromQJson` are real uses | `scientific_contracts.{h,cpp}` → `src/data` (Qt-typed; contracts module is Qt-free), namespace `sicnu::contracts`; `json_params_converter.h` → `operators/framework/` (D-014) |
| 14–15 | AUTOMOGEN / 2 processing TUs | moved header still in `src/processing/CMakeLists.txt`; bare `"json_params_converter.h"` | listing removed; includes rewritten |
| 16–17 | `rs_spectral_index_operator.cpp` | the include I had deleted as "vestigial" was load-bearing | restored |
| 18 | `test_toolbar_flow_host` | include dir lacked `src/` after `design_tokens.h` moved | target include dir widened |
| 19 | `test_plugin_host_process.cpp` + 19 test TUs | complete `RSOperator` type needed | explicit includes (D-014) |
| 20 | — | — | **green** (3473/3473) |

Lesson recorded: two headers were classified "vestigial" from too narrow a usage grep (`jsonParams|convertParams|ScientificContract`) while the real spellings were `jsonValueFromQJson` and `processing::contracts::`. From pass 13 on, "unused" was only concluded from a failed build or a symbol-exact grep.

## Phase 3 → 4 bridge — rebase onto `343362fdc4`, WP D, and the re-verification

| Claim | Command | Exit | Result |
| --- | --- | --- | --- |
| rebase | `git fetch origin && git rebase origin/master` (5 new upstream commits, 186 files) | 0 | one conflict, `src/operators/framework/chunked_run.cpp` include block (upstream #2938 added `platform/portable.h`; this track replaced the committer include with the seam) — resolved keeping both; first 3 commits applied clean |
| static audit after rebase | operators→processing includes; deleted-file references; old-path includes/string pins in the 186 upstream-touched files; both gates; `modules.py check` | — | 0 / narrative comments only / 0 / privacy 0 · direction ok (2 waived) / OK |
| WP D seam move | `git mv src/data/internal/network_probe.h src/data/providers/data_source_probe.h` + 9 include lines + 1 registry line (D-015) | — | `git grep internal/network_probe` → 0 |
| registry correction | removed the `core_bridge → data` edge added during C1 and shown unnecessary (D-017) | — | only added edge vs `origin/master`: `cli → contracts` |
| full build, rebased tree + WP D | `cmake --preset linux-dev` + `cmake --build --preset linux-dev` | 0 / 0 | `[4635/4635]`, 0 FAILED |
| incremental build after the registry/header-comment edits made during that build | `cmake --build --preset linux-dev` | 0 | `[1056/1056]`, 0 FAILED |
| module map | `python3 -I -B scripts/dev/modules.py graph --format markdown > docs/architecture/module-map.md` | 0 | 385 lines; `modules.py check` → OK (51 / 6 / 81 / 223) |
| **discarded run** | a script that invoked `ctest` from the worktree root instead of `.build/linux-dev` | 0 | "Total Tests: 0" and exit 0 for both labels — **an empty run, not a pass**; discarded, rerun below |
| FAST / SLOW, final tree | `ctest -N` then `ctest -L FAST -j1` then `ctest -L SLOW -j1`, all from `.build/linux-dev`, one process at a time | 8 / 8 | `ctest -N`: 13306 tests, `_NOT_BUILT` 0, FAST 13160, SLOW 115. **FAST 13156 passed, 4 failed** (`/tmp/l2-final-ctest-fast.log`); **SLOW 106 passed, 9 failed** (`/tmp/l2-final-ctest-slow.log`). Every failure is attributed below; none to this track |

**Final-tree FAST failures (4) — all baseline-red:**

| Test | Attribution |
| --- | --- |
| `the mission family is wired into every surface` | unchanged from the pre-rebase run (see the Phase 3 table) |
| `test_mixed_swarm_w4_34::expression line edits validate for real…` | unchanged |
| `test_buildci_swarm_w6b_01::… scientific-recipe preflight operators match executable stages` | unchanged |
| `M2 Batch B Dialogs Structure and Reset Verification` (`ProductImportDialog`, `REQUIRE( dlg.minimumWidth() >= 500 )` → 0) | **arrived with the rebase**: upstream `8e6efac529` (R2-T1, #2925-#2928) removed `setMinimumWidth( 560 )` from `src/app/dialogs/product_import_dialog.cpp`; `tests/test_m2_dialog_stress.cpp` and the dialog sources are identical to `origin/master` on this branch (`git diff --stat origin/master -- <dialog files> <test>` → empty) |

The fourth pre-rebase FAST failure (`tests use the harness-pinned Python interpreter`) passes on the final tree.

**Final-tree SLOW failures (9):** the same nine tests as the Phase 3 run, with the same output; attribution unchanged (five reproduced on the master-equivalent build, one upstream record, one upstream D-060, two host interpreter).

## Phase 4 — WP D (2026-12-27)

| Claim | Command | Exit | Result |
| --- | --- | --- | --- |
| seam header moved | `git mv src/data/internal/network_probe.h src/data/providers/data_source_probe.h` | 0 | gate 5: `ls src/data/internal/network_probe.h` → "没有那个文件或目录" |
| callers | 9 include lines (display host header, `data_manager.cpp`, 5 providers, 2 tests) + registry line `data: providers/data_source_probe.h` | — | `git grep internal/network_probe` → 0 |
| gates | `check_includes.py --json --deferred cmake/include-deferred.json --direction` | 0 | privacy 0 · `unmapped_target_includes` 0 (`unmapped_files` 160 = headers in no-source family directories, which the claimed-surface rule judges — review #2 F-6) · direction ok (2 waived) · stale 0 |
| README | `grep -c check_includes scripts/dev/README.md` | 0 | 1 row in the tools table |
| module map | regenerated after the final configure (see the bridge table) | 0 | 385 lines; registry check OK |
| build + tests | covered by the rebased-tree full build and the final FAST/SLOW runs above (WP D's changes are one file move and nine include lines) | 0 / 8 | see above |
| behaviour pins for the seam | `ctest -R 'network_probe\|remote_map\|xyz_source\|wms\|project_context_remote'` within the FAST suite | — | all FAST-labelled cases in those families passed (none among the 4 failures) |

## Operational note — never run two ctest invocations concurrently in this repo

`sicnu_discover_tests` registers Catch2 discovery with `DISCOVERY_MODE PRE_TEST` (`tests/CMakeLists.txt:189`), so test discovery runs **inside ctest** and writes `<test>-<hash>_tests.cmake` into the build tree. During Phase 3 I launched a `ctest -N` counting loop and `ctest -L FAST` at the same time; both regenerated the stale caches of the ~700 test executables relinked by the last build, raced on the same files, and left `test_e2e_open_issues-b12d07c_tests.cmake` truncated at 39132 bytes (`ctest` exit 8, "unterminated bracket"). ctest reuses a cache newer than its binary, so the corruption persisted until the 715 caches written in the overlap window were deleted. Every later ctest run in this track was a single sequential process. My error, not a product defect; the hazard (no locking around PRE_TEST discovery output) is pre-existing and listed under OUT_OF_SCOPE.

## Phase 5 — certification (2026-12-27)

| Claim | Command | Exit | Result |
| --- | --- | --- | --- |
| local-gate, as specified | `bash scripts/local-gate.sh --fast` (`/tmp/l2-local-gate-fast.log`) | **1** | configure PASS · build PASS · ctest PASS (56 matched, run-history + token-parity families) · **node FAIL** · **translations FAIL** · words PASS · github PASS; "failed steps: node translations" |
| why node fails | the `pi/test/*.test.mjs` suite itself passes (151 tests: 138 pass, 0 fail, 13 skipped); the step then runs `pi/product-runtime/test/model-runtime-lifecycle.test.mjs`, which FAILs. The file is tracked on `origin/master` (upstream `50cedd7b15`); this branch's diff under `pi/` is 0 files. The GOAL's Tests row pre-authorizes recording this as the "01 not merged" failure | — | not this track's |
| why translations fails | `scripts/check_translation_freshness.py` reports 21 new untranslated messages, all from upstream features (NativeConversationRuntime, RecoveryDialog, DataDoctorDialog, OBIA…). This branch's diff under `resources/` is 0 files and adds 0 `tr()`/`translate()` lines under `src/` | — | not this track's |
| what "words PASS" covers | the script's words step hardcodes `PLANNING_DIR=.planning/run-history-cross-project-and-bridge-sync-202612` (another track's tracked planning directory, present in every worktree). It therefore did NOT scan this track's planning files. This track's seven planning files were checked separately: `grep -E "尽量\|适当\|必要时\|合理\|充分\|酌情" <file> \| grep -vc "grep -E"` → 0 for GOAL/PLAN/BASELINE/DECISIONS/EVIDENCE/REVIEW_LOG/PR_BODY (gate 9 for GOAL.md; the others by the same discipline) | 0 | — |
| local-gate with the two anticipated steps skipped | `bash scripts/local-gate.sh --fast --skip node,translations` (`/tmp/l2-local-gate-skip.log`) | **0** | configure PASS · build PASS · ctest PASS · node SKIP · translations SKIP · words PASS · github PASS |
| existence assertions (final) | goal-template "存在性断言" two commands, run before the final commit | 0 | both outputs empty — re-run on the Phase 6 tree, see the Phase 6 table |

## Phase 6 — cross-review and fixes (2026-12-27)

| Claim | Command | Exit | Result |
| --- | --- | --- | --- |
| reviewers stayed read-only | `git rev-parse HEAD`; `git rev-parse 'HEAD^{tree}'`; `git status --porcelain`, taken after both reviews returned | 0 | HEAD `0324b80b61` and tree `d239d18870bf` unchanged; the one dirty file was the main agent's own uncommitted EVIDENCE draft |
| review #2 (adversarial) and #3 (standards/spec) | one read-only subagent each, neither spawned subagents | — | REVIEW_LOG rows #2/#3: 0/1/1/5 and 0/0/4/7 (P0/P1/P2/P3) |
| F-1 re-measured before any fix | gate with claimed-header attribution, tree unchanged (`/tmp/l2_dir_pre.json`) | 1 | 33 bidirectional directives = exactly one pair, `analysis ↔ operators` (8 + 25); upward 0 — no other pair was hiding among the 288 claimed-header directives |
| gate fix | `scripts/dev/check_includes.py`: `surface_claimants`, claimed-header attribution for direction, dead `pair_dirs` removed; standing waiver file loaded by default (D-019); 3 unit tests in `tests/test_include_root_policy.py` | — | `python3 -I -B tests/test_include_root_policy.py` → 27 tests OK, repository gate OK |
| header relocation (D-018) | `git mv` ×4 (`math_utils.h`, `nodata_utils.h` → `src/data/raster/`; `tool_path_manager.h` → `src/data/`; `portable_random.h` → `src/platform/`); 98 files' include lines and path tokens; registry: operators drops `framework/tool_path_manager.h`, `analysis` declares `data` | — | `analysis → operators` 0 files (was 8 directives), `analysis → processing` 0 (master: 5 files), `analysis → data` 4 files, `operators → analysis` 6 files / 25 directives (unchanged) |
| gates after the fix | `python3 -I -B scripts/dev/check_includes.py --json --direction` (the GOAL's literal form, no `--deferred`); `modules.py check --no-text-links`; `modules.py includes --json`; `python3 -I -B tests/test_operators_processing_direction.py` | 0 / 0 / 0 / 0 | privacy 0 · upward 0 · bidirectional 0 · waived 2 · stale 0 · `deferred_file: cmake/include-deferred.json`; OK (51/6/81/223); operators→processing pairs `[]` (cross 1524, violating 6 = the 3 baseline pairs); OK (2 tests) |
| include direction, before / after | include scan over `git ls-files` on this tree vs `git ls-tree origin/master` (`/tmp/l2_direction.py`) | 0 | operators→processing 141 files / 487 directives → **0**; processing→operators 9 files / 12 → 131 files / 187 (same-layer, one-way); operators→analysis 6 / 25 unchanged |
| full build after the relocation | `cmake --build --preset linux-dev` (`/tmp/l2_build_r2.log`), then an incremental build (`/tmp/l2_build_r3.log`), then a no-op | 0 / 0 / 0 | 0 FAILED; incremental `[49/50]`; "ninja: no work to do". Resource log (`/tmp/l2_build_monitor.log`, 24 samples at 60 s): load peak 4.70 on 16 cores, memory peak 13 of 62 GiB → `-j2` kept |
| test inventory | `ctest -N` from `.build/linux-dev` | 0 | 13306 tests, `_NOT_BUILT` 0 |
| FAST / SLOW after the relocation | `QT_QPA_PLATFORM=offscreen ctest -L FAST -j1 --output-on-failure`, then `ctest -L SLOW -j1 --output-on-failure`, one process at a time (`/tmp/l2-r2-ctest-{fast,slow}.log`) | 8 / 8 | FAST **13156 passed, 4 failed** of 13160 (4920 s); SLOW **106 passed, 9 failed** of 115 — the same 4 + 9 tests, failing at the same assertions, as the previous final-tree run; `git diff --stat origin/master -- <the four FAST tests and the files they pin>` → empty |
| `test_faultlab_params_r8` (the Phase 1 recovery row, re-run on the final tree) | `cmake --build --preset linux-dev --target test_faultlab_params_r8`; `QT_QPA_PLATFORM=offscreen .build/linux-dev/tests/test_faultlab_params_r8` | 0 / 0 | "ninja: no work to do"; binary: "All tests passed (85 assertions in 5 test cases)" |
| module map | `python3 -I -B scripts/dev/modules.py graph --format markdown > docs/architecture/module-map.md` | 0 | 386 lines; the only difference to the committed map is the `analysis --> data` edge; `modules.py check` OK |
| local-gate, as specified, after the fixes | `bash scripts/local-gate.sh --fast` (`/tmp/l2-r2-local-gate-fast.log`) | **1** | configure PASS · build PASS · ctest PASS (56 matched) · node FAIL · translations FAIL · words PASS · github PASS; "failed steps: node translations" — the two steps the GOAL's Tests row anticipates. Attribution unchanged: the node step's own suite passes (151 tests: 138 pass, 0 fail, 13 skipped) and then `pi/product-runtime/test/model-runtime-lifecycle.test.mjs` fails (`git diff --name-only origin/master -- pi resources` → 0 lines); translations lists 21 upstream messages (`git diff origin/master -- src \| grep -cE '^\+.*\b(tr\|translate)\('` → 0) |
| local-gate with those two steps skipped | `bash scripts/local-gate.sh --fast --skip node,translations` (`/tmp/l2-r2-local-gate-skip.log`) | **0** | configure PASS · build PASS · ctest PASS · node SKIP · translations SKIP · words PASS · github PASS |
| existence assertions (final tree) | goal-template "存在性断言" two commands | 0 | both outputs empty; `git diff --name-only origin/master -- .github` → 0 lines |
| other review fixes | `src/explain` guard token → `sicnu_verification`; dated "Superseded" blocks in `docs/verification/{README,INTEGRATION}.md`; `src/operators/CMakeLists.txt` restored to master; `src/data/CMakeLists.txt` list format; `stac_item_writer.cpp` helper below the includes; unittest docstring; waiver #1 reason; EVIDENCE / DECISIONS / PLAN text | — | REVIEW_LOG lists each with its disposition |

## Phase 7 — rebase onto `17f3f48436` and the re-verification (2026-12-27)

`origin/master` had moved by eight commits during Phase 5–6 (#2993–#3001, "Phase 0–7 domain splits": 102 files, +10030 / −1817). Three verification states are kept apart below: the rebased tree as committed, and the rebased tree with three local, uncommitted shims that exist only to get past master's own build breaks (D-023); the pre-rebase green runs stand in the earlier tables.

| Claim | Command | Exit | Result |
| --- | --- | --- | --- |
| rebase | `git fetch origin --prune && git rebase origin/master` | 0 after two stops | stopped at WP B (`src/verify_adapters/CMakeLists.txt`: upstream split it into three OBJECT sub-targets behind a configure function — upstream structure kept, link and guard tokens retargeted) and at WP C (11 files); every hunk resolved per D-021; WP D and the two later commits applied clean; 8 commits on `17f3f48436` |
| the gate on upstream master itself | detached checkout `../exp-rs-master-gatecheck` at `17f3f48436`: `check_includes.py --json`; `modules.py check --no-text-links` | 1 / 1 | 229 private sites and 488 unmapped files; 108 "library target … is not in any module" — both registry lanes are red on master since the splits (D-022). The checkout was removed afterwards (`git worktree remove`, clean) |
| gate on the rebased tree, before the tool fix | `check_includes.py --json --direction` | 1 | 233 private sites · 95 upward · 1 stale waiver — the same cause as on master |
| after `composed_objects` (composition rule) | same | 1 | 11 private sites · upward 0 · bidirectional 0 · 1 stale waiver |
| after the 7 registry claims and the removal of the now-empty waiver file | `check_includes.py --json --direction` (the GOAL's literal form; no waiver file exists) | 0 | privacy 0 · upward 0 · bidirectional 0 · waived 0 · stale 0 · `unmapped_files` 166 · `unmapped_includer_directives` 66 |
| gate lane | `python3 -I -B tests/test_include_root_policy.py` | 0 | 30 unit tests OK (24 + 3 claimed-header + 3 composition), repository gate OK |
| direction unittest | `python3 -I -B tests/test_operators_processing_direction.py` | 0 | OK (2 tests) |
| include direction, rebased tree vs master | `/tmp/l2_direction.py` (include scan over `git ls-files` / `git ls-tree origin/master`) | 0 | operators→processing 141 files / 487 directives → **0**; processing→operators 9 / 12 → 131 / 187; operators→analysis 6 / 25 unchanged; analysis→operators 0; analysis→processing 5 / 7 → 0; analysis→data 4 / 5 |
| upstream's own include gate on this tree | `python3 -I -B scripts/dev/check_module_includes.py --report-only` | 0 | upward cross-layer leaks 0; header SCC cycles 0 |
| `modules.py check --no-text-links` on the rebased tree | same command as above | **1** | the identical 108 "library target … is not in any module" as on master and nothing else (`modules=51 layers=6 library_targets=189 link_edges=227`). Completion gate 4's registry clause is **not met on the rebased tree**; the pre-rebase green run (51 / 6 / 81 / 223, OK) stands in the Phase 4 table. Owner: the splits epic (D-022) |
| `modules.py includes --json` | master checkout, then the rebased tree | 0 / 0 | `cross_module_includes` 1018 → 1173; `violating_directives` 5 → 6 (the 3 baseline pairs: faultlab→platform 3, grader→platform 1 → 2, repair_planner→platform 1) |
| includes broken by the moves | resolver over `src/` + `tests/`, filtered to includes that resolved on master | 0 | exactly 1: upstream's new `src/app/help/help_guide_locale.h` included `processing/framework/runtime_paths.h` → rewritten to `operators/framework/runtime_paths.h` |
| stale path strings | string literals `src/…` naming a file that exists on master | 0 | 0 |
| superseded moves leave no trace | `test -e` on the four withdrawn paths; registry grep | 0 | `src/app/display/design_tokens.h`, `src/data/raster/radiometric_state.h`, `src/geospatial/stac/publish/archive_ledger.h`, `cmake/include-deferred.json` all absent; no registry claim names them |
| registry, semantic diff vs master | set comparison per module (script) | 0 | 51 modules, layers equal; claims: agent +1, data +2 −1, display +1, operators +10, processing −111, plugins +2, runtime +2, session +1, verification −1 (covered by `*.h`); edges `analysis → data`, `cli → contracts`; `sicnu_verifier` gone from `excluded_targets` |
| change surface vs `17f3f48436` | `git diff --cached -M --shortstat origin/master` | 0 | 874 files, +3348 / −2173 (renamed 117 · added 11 · deleted 15 · modified 731) |
| full build, rebased tree | `cmake --preset linux-dev` + `cmake --build --preset linux-dev` | 1 → 1 → 1 → 0 | as committed: stops at `src/gui/libqgis_gui.so.1.0.0` (step 1547 of 8959; `multiple definition of QgsBrowserLayerProperties::…` / `QgsFeatureFilterWidget::…` — upstream #3001, D-023); `-- -k 0`: that link plus its dependency cone (≈3900 steps) blocked, everything outside it builds — this pass also caught this track's own 17-file `design_tokens.h` spelling slip (fixed). With shim 1 (`-Wl,--allow-multiple-definition` on `qgis_gui`): stops at `mission-runtime-gate/tests/test_mission_runtime_parity.cpp` (upstream #2993; shim 2 = two includes). With shims 1+2 and `-- -k 0`: four test links fail (`test_active_view_host_data_context`, `_viewport`, `test_r22_workbench_view_tree`, `test_r30_t06_group_zoom` — upstream #3000; shim 3 = the same link option on those four). With all three shims: **exit 0**, `[1769/1770]`, 0 FAILED. Resource logs (`/tmp/l2_build_monitor_r{4..8}.log`, 60 s samples): load peak 7.72 on 16 cores, memory peak 13 of 62 GiB → `-j2` kept throughout. All three shims reverted before the commit; `src/gui/CMakeLists.txt` and the parity test are byte-identical to master, `git grep 'LOCAL VERIFICATION HACK'` → 0 |
| module map | `python3 -I -B scripts/dev/modules.py graph --format markdown > docs/architecture/module-map.md` | 0 | 386 lines; the only differences to master's map are this track's: verification directory, `analysis --> data`, `cli --> contracts`, `sicnu_verifier` gone from the excluded list |
| test inventory | `ctest -N` from `.build/linux-dev` | 0 | 13308 tests (upstream added two), `_NOT_BUILT` 0 |
| FAST / SLOW, rebased tree | `QT_QPA_PLATFORM=offscreen ctest -L FAST -j1 --output-on-failure`, then `ctest -L SLOW -j1 --output-on-failure`, one process at a time (`/tmp/l2-r4-ctest-{fast,slow}.log`) | 8 / 8 | with the three shims in place: **FAST 13149 passed, 11 failed** of 13160 (4994 s); **SLOW 106 passed, 9 failed** of 115 — the same nine as before. The eleven FAST failures: the four carried baseline-red ones, plus seven that are upstream's or flaky (table below). None touches a file this track changes |
| local-gate, rebased tree | `bash scripts/local-gate.sh --fast`; `--fast --skip node,translations` (`/tmp/l2-r4-local-gate-{fast,skip}.log`) | **1** / **0** | with the shims in place: as specified → configure PASS · build PASS · ctest PASS (56 matched) · node FAIL · translations FAIL · words PASS · github PASS, "failed steps: node translations" (the two steps the GOAL's Tests row anticipates; `pi/` and `resources/` differ from master by 0 files); `--skip node,translations` → exit 0 |
| existence assertions (final, rebased tree) | goal-template "存在性断言" two commands; `git diff --name-only origin/master -- .github` | 0 | both outputs empty; `git diff --name-only origin/master -- .github` → 0 lines. Gate literals on the committed tree: glob → `src/preflight/sha256.h` only; `src/verify` 0 entries; `check_includes.py --json --direction` exit 0; `test_include_root_policy.py` 30 tests OK; direction unittest OK; README 1 hit; `src/data/internal/network_probe.h` absent |

### Second rebase before the push: `bcdc18da23` (D-024)

`origin/master` had moved by 57 commits (#2882 — the open PR this track yielded to — #2988, #2991, swarm-fix merges). The D-023 verification was repeated on the new base; the three local shims were applied again for the build and test runs and reverted before the commit.

| Claim | Command | Exit | Result |
| --- | --- | --- | --- |
| rebase | `git fetch origin --prune && git rebase origin/master` | 0 after three stops | `.gitignore` (two track whitelists), `tests/CMakeLists.txt` (`ci_gate_scripts` lane + this track's direction lane), `tests/test_include_root_policy.py` (`SameDirectoryIncludes` + `ClaimedHeadersWithoutOwner`) — additive on both sides, both kept |
| upstream's tightened gate | `check_includes.py --json --direction` | 1 → 0 | upstream removed the blanket same-directory exemption; 29 sites appeared, all `src/app/dialogs/*.cpp` (app_shell) → `dialogs/dialog_utils.h` (compiled into `sicnu_session_map` by the splits, never declared). Declared under `session` (eighth claim of the D-022 kind): privacy 0 · upward 0 · bidirectional 0 · exit 0 |
| new upstream test, old path | include resolver (includes that resolved on the base) | 0 | 1: `tests/test_pi_p5_visible_rows.cpp` (#2988) → `processing/gdal/gdal_dataset_wrapper.h`; rewritten to `data/raster/…` |
| lanes and gates | `test_include_root_policy.py`; direction unittest; `check_module_includes.py --report-only`; `modules.py check --no-text-links` | 0 / 0 / 0 / **1** | 32 unit tests OK + repository gate OK; OK (2 tests); upward leaks 0; the same 108 "not in any module" as master (`link_edges` 228) |
| `modules.py includes --json` | base checkout vs this tree | 0 | `cross_module_includes` 1028 → 1183; `violating_directives` 5 → 6 (the 3 baseline pairs) |
| build, three shims in place | `cmake --preset linux-dev` + `cmake --build --preset linux-dev` | 0 / 0 | `[5170/5170]`, 0 FAILED; load peak 3.56 on 16 cores, memory ≤ 13 GiB (`/tmp/l2_build_monitor_r9.log`) |
| inventory | `ctest -N` from `.build/linux-dev` | 0 | 13327 tests, `_NOT_BUILT` 0 |
| FAST / SLOW | `QT_QPA_PLATFORM=offscreen ctest -L FAST -j1 --output-on-failure`, then `ctest -L SLOW -j1 --output-on-failure`, one process at a time (`/tmp/l2-r5-ctest-{fast,slow}.log`) | 8 / 8 | FAST **13167 passed, 11 failed** of 13178 (5086 s); SLOW **105 passed, 10 failed** of 115 — see the table below |
| local-gate | `bash scripts/local-gate.sh --fast`; `--fast --skip node,translations` (`/tmp/l2-r5-local-gate-{fast,skip}.log`) | **1** / **1** | as specified: configure PASS · build PASS · **ctest FAIL** · node PASS · translations FAIL · words PASS · github PASS — "failed steps: ctest translations"; with the two steps skipped: **ctest FAIL** → exit 1. The gate's ctest step runs the run-history family, and `cli_history_export` (below) is upstream-red on this base |
| shims reverted | `git checkout -- <three files>`; `git grep 'LOCAL VERIFICATION HACK'` | 0 | 0 markers; `src/gui/CMakeLists.txt` and the parity test byte-identical to master; `tests/CMakeLists.txt` differs from the base by this track's changes only (57 lines) |
| change surface vs `bcdc18da23` | `git diff --cached -M --shortstat bcdc18da23` | 0 | 875 files, +3391 / −2173 (renamed 117 · added 11 · deleted 15 · modified 732); 39 files under `src` + `tests` with changes beyond include / comment / path tokens |
| master at push time | `git fetch origin; git rev-list --count HEAD..origin/master`; file overlap | 0 | `origin/master` = `12906c22f3`, 25 commits ahead (#2917, #2996); overlapping files: `.gitignore`, `tests/CMakeLists.txt` (additive regions); the three build breaks are unchanged there. Not rebased a third time (D-024) |

**The FAST failures that are new on the rebased trees (all with their inputs byte-identical to the base):**

| Test | Attribution |
| --- | --- |
| `module_registry` | upstream: the 108 unregistered OBJECT sub-targets — identical output on master (D-022) |
| `build wiring drift gate` | upstream's new gate against upstream's own tree: "test source not registered in tests/CMakeLists.txt: test_shell_component_bootstrap / test_component_framework" |
| `build wiring drift: embedded sources' named dependencies are linked` | upstream: `sicnu_range_cache_disk_pid_guard` embeds `range_cache_disk.cpp` (needs jsoncpp) |
| `build wiring drift: embedded sources' companion bodies are provided` | upstream: `cli_history_export_fixture` / `surface_mcp_host` embed sources whose bodies now live in the new sub-targets |
| `build wiring drift: Q_OBJECT embeds have moc output available` | upstream: `gui_job_adapter.cpp` embedded by `test_interactive_session_contract` (AUTOMOC off) |
| `test_app_swarm_w4_21::x-ag-01-p3-5: llm settings status colors come from design tokens` | upstream #2993 replaced the design tokens in `src/app/llm_settings_dialog.cpp` with local palettes; the test is unchanged |
| `agent_ops UI dock: rapid restart cancels prior worker and preserves running flag` | flaky: `ctest -R 'rapid restart cancels prior worker'` rerun → 3/3 passed; sources identical to master; passed again on the second rebased tree |
| `build wiring drift: test TUs include the Qt classes they use` (second rebase only) | upstream's newest gate against upstream's own `tests/test_analysis_swarm_w1_07.cpp` (uses `QJsonArray` / `QJsonDocument` without including them); file identical to master |
| `cli_history_export` (SLOW, second rebase only; also the local-gate ctest step) | "prune apply deletes the old unpinned candidate" fails with `candidate_count: 0`; isolated rerun 3/3 failed; passed on the previous base with this branch applied; upstream commits between the two bases touched the run-history / persistence path and this test; the test, its fixture and `src/app/run_history/**` are identical to master, and this branch's changes under `src/cli` are include lines plus the `contract_inventory` target. Not reproduced on a master build (master does not build) |

## OUT_OF_SCOPE (findings recorded, not pursued)

- **`master` does not build after #2993–#3001 (three independent breaks, none in a file this track touches):** `libqgis_gui` cannot link (duplicate mocs between the aggregate and its OBJECT sub-targets — `src/gui/CMakeLists.txt`'s orphan-header loop takes a `.cpp` from `QGIS_GUI_PRIVATE_HDRS` and the aggregate's AUTOMOC also mocs headers owned by sub-targets); `mission-runtime-gate/tests/test_mission_runtime_parity.cpp` does not compile (lost transitive includes after #2993); four test executables cannot link (`active_view_host.cpp` both embedded and in `sicnu_qgis_display` since #3000). Diagnosis and fix directions are in PR_BODY; nothing was changed under those files (D-023).
- §6 leftovers carried from #2879 unchanged: qgis_core/qgis_gui monoliths, 58 forward references, tests compiling production sources, processing's 146-header public surface narrowing (recorded if it shrinks incidentally in WP C), planner/preflight/repair_planner digest wrappers (D-002), Qt as a second SHA-256 provider (layer1 D-023).
- `repair_planner → platform` undeclared dep (1 directive) — baseline red owned by #2879's wrapper pattern; out of write scope (D-002).
- `processing` framework files including `operators/runtime/nvml_inventory.h` (1 site) — pre-existing cross-module include not part of the operators→processing gate measure; left untouched.
- **Link-level upward dependency the include gate cannot see:** `src/geospatial/stac/publish/stac_item_writer.cpp` (L0) resolves `sicnu::outputs::findArchiveEntry` / `verifyColdCopy` from `sicnu_processing` (L2). Pre-existing on master (same two symbols plus `sha256HexFile`); this track removed the include and the third symbol, not the dependency. Resolving it means moving the cold-manifest verification machinery down or injecting it — an outputs-management decision (D-016).
- **Windows DLL-boundary behaviour of the two seam relocations is not exercisable on this Linux host** (D-016): `setAtomicAlgorithmProvider` follows the processing DLL's `WINDOWS_EXPORT_ALL_SYMBOLS` idiom; `sicnu_contracts` functions moved into a static archive. Marked not-executed.
- `sicnu_discover_tests` PRE_TEST discovery writes shared `_tests.cmake` files without a lock: two concurrent ctest processes (any two agents sharing one build tree) corrupt each other. Fixing it (a per-process output name or a lock) belongs to the test-infrastructure owner.
- `sicnu::data::internal` remains the namespace of the public probe seam after WP D moves the header out of `internal/`: the namespace is shared with `source_provider.h` / `catalog_record_store.h`, which genuinely stay internal, so a probe-only rename would split one namespace across two meanings.
- The three depends_on-closure pairs in `modules.py includes` (faultlab/grader/repair_planner → platform; header-only digest include, `digest.cpp` compiled in, no link edge) persist from baseline. WP A moved grader's include from its wrapper header into two TUs, so its directive count reads 1 → 2; the pair itself is unchanged. Declaring `platform` in those modules' `depends_on` is outside this track's registry write scope ("file moves and target adjustments only").
- A FAST-labelled test runs `data/spectral/tools/generate_library.py` through the interpreter without `-B`, so the suite leaves `data/spectral/tools/__pycache__/` in the source tree (untracked, not ignored). Removed before committing; not this track's file.
- `tests/test_faultlab_params_r8` registers no case names under ctest discovery (the binary lists 5 cases); it can only be run directly. Pre-existing.
