# EVIDENCE — arch-debt-layer1-digest-verify-include-202612

Rule: every capability claim maps to a local command + exit code, or is marked not-executed. No CI reads at any point.

## R0 — Phase 0 (2026-12-25)

Environment: Linux host, cachyos (kernel 6.18.68-1-cachyos-lts), zsh. Worktree `/home/kevin/projects/rs-studio/exp-rs-arch-debt-layer1-digest-verify-include-202612` off `origin/master` = `33dbcba457`.

| # | Command | Exit | Result |
| --- | --- | --- | --- |
| 1 | `git fetch origin --prune` | 0 | clean |
| 2 | `git rev-parse origin/master` | 0 | `33dbcba45762ec9bece2c8a965f6bf9fa2946757` |
| 3 | `git log --oneline 33dbcba45..origin/master` | 0 | empty — no new upstream commits |
| 4 | `gh auth status` | 0 | logged in `WindWang2` (keyring) |
| 5 | `gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName` | 0 | `[]` — 0 open PRs, no overlap |
| 6 | `git worktree add ../exp-rs-arch-debt-layer1-digest-verify-include-202612 -b zcode/arch-debt-layer1-digest-verify-include-202612 origin/master` | 0 | worktree created |
| 7 | `python3 scripts/dev/modules.py includes` | 0 | cross_module_includes=1126 violating_directives=0 violating_pairs=0 |
| 8 | `python3 scripts/dev/modules.py check --no-text-links` | 0 | modules=51 layers=6 library_targets=82 OK |
| 9 | digest inventory greps (BASELINE §1) | 0 | 12 in-repo impl/wrapper sites + 3 Qt one-shot callers + upstream |
| 10 | verify-core census (BASELINE §2) | 0 | result_lattice baseline = **6 files** (GOAL said 7; PR_BODY #2319's 7th, `lab_grader_kernels.cpp`, no longer matches at this SHA) |
| 11 | private-include census (BASELINE §3) | 0 | 392 sites / 153 headers under default-public rule |
| 12 | ADR number check `ls docs/adr` | 0 | top 0217; 0213 collision (run-history-record + session-resilience); **0218 free** |

Reads performed: `.planning/modularize-project-202612/{REVIEW,FINAL_REPORT,DECISIONS}.md`; PR #2876 title+body (`gh pr view 2876 --json title,body` — metadata/text only, no CI reads); `.planning/foundation-ui-agent-swarm-p2-burn-202612/PR_BODY.md` (#2319 接入表); `cmake/modules.json`; `scripts/dev/modules.py`; verify/verification/verify_adapters CMakeLists; platform CMakeLists + jsonio.h pattern; goal-template 存在性断言 section; `review/PROMPT_DEFECTS.md` Part II (de-facto convention ledger L1/L2/L3 — this GOAL's envelope already matches the L1/L2 items: one-shot epic + PR-not-merged, master read-only + worktree-first, no-CI local evidence, ≤3 read-only subagents, -j2 cap, FAIL-honesty, P0/P1=0 gate, baseline SHA pin, planning-file family, `zcode/<slug>` branch).

Resource guard: build not started in R0; `-j2` cap + RSS/load checks apply from R1; host triggers measurable via `ps`/`uptime` (Linux) — will be logged during builds.

### OUT_OF_SCOPE (REVIEW §6 remainder — later waves)

`qgis_core`/`qgis_gui` monoliths (66% LOC); `operators ↔ processing` bidirectional includes; `qgis_analysis → sicnu_processing`; `sicnu_core → app/python`; `plugins_framework → agent`; `data/dataset/experiment → runtime`; 58 root-order forward references; cross-directory source compilation (beyond the digest TU consolidation in WP A); test 9-lib heavy stack (451) + 265 source-compiling tests; Qt `QCryptographicHash` one-shot callers (D-006). No P0 found in Phase 0.

## R1 — WP A (digest unification)

(filled during Phase 1)

## R2 — WP B (verify core merge)

(filled during Phase 2)

## R3 — WP C (include root)

(filled during Phase 3)

## R4 — docs + gate

(filled during Phase 4)

## R5 — cross-review

(filled during Phase 5)

## R6 — rebase + PR

(filled during Phase 6)
