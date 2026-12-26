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
| test-target build | `cmake --build --preset linux-dev --target test_digest_unification test_faultlab test_grader_engine test_grader_schema test_r33_t04_verdict_stamp test_swarm_fix_tail test_teaching_foundation_e2e test_verify_chain_locale_matrix` | (recorded on completion) | first-time worktree build of qgis_core/gui closure (3769 steps) |
| resource log | 60 s sampler → `/tmp/l2-rss.log` (worktree-external) | — | load sampled; RSS sampler under-counted (compilers short-lived under ccache) — load trigger never approached (max 1-min load 6.2 vs 16 cores; -j1 trigger is >24), `-j2` kept throughout |
| baseline-violation movement | `python3 -I -B scripts/dev/modules.py includes` | 0 | before: 3 violating pairs (faultlab/grader/repair_planner→platform); after WP A edits: faultlab→platform 1 (canonical_json.cpp), grader→platform 2, repair_planner 1; same-layer L0→L0 → direction-legal (D-008); deps burn-down remains informational and out of scope |

Files touched (17): src/faultlab/{faultlab.h, util/canonical_json.cpp}, src/grader/{grader_engine.cpp, grader_types.cpp}, src/lab/spec_runtime.cpp, src/teaching/{verdict_stamp.cpp, verdict_stamp.h (comment pin)}, tests/{test_digest_unification, test_faultlab, test_grader_engine, test_grader_schema, test_r33_t04_verdict_stamp, test_swarm_fix_tail, test_teaching_foundation_e2e, test_verify_chain_locale_matrix}.cpp; deleted: 3 wrapper headers. `git status --porcelain` snapshot appended below at commit time.

## Phase 2 — WP B (filled when done)

## Phase 3 — WP C (filled when done)

## Phase 4 — WP D (filled when done)

## Phase 5 — certification (filled when done)

## OUT_OF_SCOPE (findings recorded, not pursued)

- §6 leftovers carried from #2879 unchanged: qgis_core/qgis_gui monoliths, 58 forward references, tests compiling production sources, processing's 146-header public surface narrowing (recorded if it shrinks incidentally in WP C), planner/preflight/repair_planner digest wrappers (D-002), Qt as a second SHA-256 provider (layer1 D-023).
- `repair_planner → platform` undeclared dep (1 directive) — baseline red owned by #2879's wrapper pattern; out of write scope (D-002).
- `processing` framework files including `operators/runtime/nvml_inventory.h` (1 site) — pre-existing cross-module include not part of the operators→processing gate measure; left untouched.
