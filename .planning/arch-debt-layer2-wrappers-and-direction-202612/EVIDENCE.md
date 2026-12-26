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
| residual wrapper refs | `git grep -n -E 'faultlab/util/sha256\|grader_sha256\|"lab/sha256' -- src tests scripts docs` | 0 (hits only) | only `docs/adr/0218` line 24 (historical record; ADR gets the WP D follow-up section) |
| residual legacy symbols | `git grep -n -E 'sicnu::(faultlab\|grader\|lab)::sha256Hex' -- src tests` | 1 (no hits) | clean |
| module builds | `python3 -I -B scripts/dev/build_module.py faultlab` / `grader` / `lab` / `teaching` | 0 / 0 / 0 / 0 | sequential, preset parallelism (-j2 family) |
| test-target build | `cmake --build --preset linux-dev --target <8 targets>` | 0 (after 2 fix-ups) | first pass failed twice: unqualified `sha256Hex` left at `test_grader_schema.cpp:129`; `test_grader_engine.cpp` lacked `platform/digest.h` (include added). Both fixed; rebuild clean |
| targeted suites | `ctest -R 'test_digest_unification\|test_faultlab\|test_grader_engine\|test_grader_schema\|test_r33_t04_verdict_stamp\|test_swarm_fix_tail\|test_teaching_foundation_e2e\|test_verify_chain_locale_matrix' -j1` | 0 | **55/56 passed**; the one failure is `test_faultlab_params_r8_NOT_BUILT` — a separate executable outside the build list; built separately and run at binary level: "All tests passed (85 assertions in 5 test cases)" → effective 56/56. Its ctest discovery registers no case names (pre-existing infra quirk, noted) |
| gate-1 glob (literal) | `git ls-files 'src/*/sha256.*' 'src/*/grader_sha256.*'` | 0 | output: `src/preflight/sha256.h` only — the out-of-scope wrapper kept per D-002 (glob also misses the two-level `src/faultlab/util/…` path by construction); PR_BODY carries the note |
| commits | WP A `a1125a06dd` → rebased; prep `d702bdcf55` (--direction gate + two new test files) → rebased onto `origin/master` (5 new upstream commits) | 0 | `git rebase origin/master` → "成功变基" 3/3, no conflicts |
| resource log | 60 s sampler → `/tmp/l2-rss.log` | — | 1-min load peaked ~6.2 (vs 16 cores; -j1 trigger of >24 never approached) → `-j2` kept throughout; RSS sampler under-counted short-lived ccache children — recorded as a measurement limitation, load trigger used instead |
| baseline-violation movement | `python3 -I -B scripts/dev/modules.py includes` | 0 | before: 3 violating pairs (faultlab/grader/repair_planner→platform); after WP A edits: faultlab→platform 1 (canonical_json.cpp), grader→platform 2, repair_planner 1; same-layer L0→L0 → direction-legal (D-008); deps burn-down remains informational and out of scope |

Files touched (17): src/faultlab/{faultlab.h, util/canonical_json.cpp}, src/grader/{grader_engine.cpp, grader_types.cpp}, src/lab/spec_runtime.cpp, src/teaching/{verdict_stamp.cpp, verdict_stamp.h (comment pin)}, tests/{test_digest_unification, test_faultlab, test_grader_engine, test_grader_schema, test_r33_t04_verdict_stamp, test_swarm_fix_tail, test_teaching_foundation_e2e, test_verify_chain_locale_matrix}.cpp; deleted: 3 wrapper headers. `git status --porcelain` snapshot at commit: see commit `a1125a06dd` (rebased) — 17 modified, 3 deleted.

## Phase 2 — WP B (2026-12-27)

| Claim | Command | Exit | Result |
| --- | --- | --- | --- |
| forwarding includes rewritten | python rewrite with per-file counts (`#include "verify/` → `#include "verification/`) | — | 61 lines / 17 test files (matches BASELINE §2 census exactly); residuals only in the new pin test's `__has_include` literals |
| src/verify deleted | `git rm -r src/verify` | 0 | 12 entries; `ls src/verify` → "没有那个文件或目录" |
| `sicnu_verifier` consumers retargeted | verify_adapters CMakeLists (PUBLIC link + guard + comments), tests/CMakeLists.txt 14 link tokens (regex-count asserted) + 4 comments, root CMakeLists `add_subdirectory(src/verify)` removed (D-010 mandatory reference fix), 13 stale comment mentions in touched test files | — | repo-wide `git grep sicnu_verifier` → only historical-narrative comments remain (root CMakeLists note, preflight "precedent", verification "moved from", lab_verify_composer.h, explain's forbidden-link string guard — string compare, target absence harmless per D-007) |
| registry | verification module `directory` → `src/verification`, public_headers `["*.h","src/verify_adapters/lab_verify_composer.h"]`, `sicnu_verifier` removed from excluded_targets | — | `modules.py check --no-text-links` → OK, `modules=51 layers=6 library_targets=81 link_edges=223` (one fewer target: the deleted alias) |
| configure (twice) | `cmake --preset linux-dev` | 1 → 0 | first run failed at root `CMakeLists.txt:873 add_subdirectory(src/verify)` (caught and fixed); second run green |
| module build | `build_module.py verification` | 0 | sicnu_verification + both adapters targets |
| test target build | 8 verifier lanes + 7 `_14` lanes + robustness_r4 + r16a_14 + the 10 rewritten-lane executables + `sicnu_agent` | 0 all | agent relink picks up adapters→verification link change |
| suites | `ctest -R '<verifier family>' -j1` (three passes; widened build list until nothing NOT_BUILT) | 0 | **100% passed out of 239** incl. the new `test_verify_forwarding_removed` |
| result_lattice ≥ baseline | `git grep -l -F result_lattice -- src \| wc -l` | 0 | 7 files ≥ baseline 6 (gate 2 third clause) |
| gate-2 tree check | `git ls-tree -r --name-only HEAD -- src/verify` → 0 entries | — | confirmed at commit time |

## Phase 3 — WP C (filled when done)

## Phase 4 — WP D (filled when done)

## Phase 5 — certification (filled when done)

## OUT_OF_SCOPE (findings recorded, not pursued)

- §6 leftovers carried from #2879 unchanged: qgis_core/qgis_gui monoliths, 58 forward references, tests compiling production sources, processing's 146-header public surface narrowing (recorded if it shrinks incidentally in WP C), planner/preflight/repair_planner digest wrappers (D-002), Qt as a second SHA-256 provider (layer1 D-023).
- `repair_planner → platform` undeclared dep (1 directive) — baseline red owned by #2879's wrapper pattern; out of write scope (D-002).
- `processing` framework files including `operators/runtime/nvml_inventory.h` (1 site) — pre-existing cross-module include not part of the operators→processing gate measure; left untouched.
