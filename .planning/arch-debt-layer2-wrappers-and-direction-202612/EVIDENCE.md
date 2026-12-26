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

## Phase 1 — WP A (filled when done)

## Phase 2 — WP B (filled when done)

## Phase 3 — WP C (filled when done)

## Phase 4 — WP D (filled when done)

## Phase 5 — certification (filled when done)

## OUT_OF_SCOPE (findings recorded, not pursued)

- §6 leftovers carried from #2879 unchanged: qgis_core/qgis_gui monoliths, 58 forward references, tests compiling production sources, processing's 146-header public surface narrowing (recorded if it shrinks incidentally in WP C), planner/preflight/repair_planner digest wrappers (D-002), Qt as a second SHA-256 provider (layer1 D-023).
- `repair_planner → platform` undeclared dep (1 directive) — baseline red owned by #2879's wrapper pattern; out of write scope (D-002).
- `processing` framework files including `operators/runtime/nvml_inventory.h` (1 site) — pre-existing cross-module include not part of the operators→processing gate measure; left untouched.
