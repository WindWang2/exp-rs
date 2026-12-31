# EVIDENCE — product-contract-rulings-202612

Every capability claim maps to a local command + exit code, or is marked not-executed. No CI reads anywhere (hard rule).

## Environment / resource constraints

- Host: linux 6.18.68-1-cachyos-lts x64, 16 cores / shared. Builds: `CMAKE_BUILD_PARALLEL_LEVEL=2` (preset-pinned); ctest `-j1`, `QT_QPA_PLATFORM=offscreen`. RSS/load triggers measurable (`ps`/`uptime`) — logged for long builds.
- Full fast suite NOT run anywhere (no `run_fast_suite.py` invocation; targeted ctest only).

## Phase 0

- `git fetch origin --prune` → exit 0; `git rev-parse origin/master` → `8610e22ffe0b49871cfa61e70de374575a78dabe`; `git log --oneline 8610e22ff..origin/master` → empty.
- `gh auth status` → logged in (WindWang2). `gh pr list --state open --limit 50 --json ...` → `[]` (3-attempt loop, first attempt succeeded).
- Worktree: `git worktree add ../exp-rs-product-contract-rulings-202612 -b zcode/product-contract-rulings-202612 origin/master` → exit 0.
- Subagent #1 baseline audit completed (661 s, 174 tool calls) — full report distilled into BASELINE.md.
- Vendored convention: no `// exp-rs` convention exists → track-id comments per DECISIONS D-01.

## Build log (per round: target, command, exit, RSS/load notes)

(pending — filled each round)

## ctest registration evidence (per target: `ctest -N -R` count + run result)

(pending — filled each round)

## Mutation checks ("switch to the other reading → case fails → revert")

(pending — one row per implemented ruling)

## Round ledger

| Round | Entries | Status | Commit |
| --- | --- | --- | --- |
| 0 | baseline | done | (first commit) |
| R1 | #1, #2 | pending | |
| R2 | #3, #4 | pending | |
| R3 | #5, #6, #7 | pending | |
| R4 | #8, #9, #10 | pending | |
| R5 | #11, #12, #13 | pending | |
| R6 | ADR/ledger/docs | pending | |

## OUT_OF_SCOPE

- UI3-02-F13 (c): background snapshot write — needs a thread-safe project-snapshot design (ledger routes to a session/autosave track).
- GetTile receive-cap change (derived values) — lives in shared `src/core/qgstiledownloadmanager.cpp` (read-only this track); provider-side bound documented instead.
- #1 serializer-side immediate mid-save refusal — `data_project_serializer.cpp` out of write scope; in-scope contract implemented (DECISIONS D-06).

## Not-executed

- `ctest -N` baselines per existing target at Phase 0 — build tree did not exist yet; first numbers recorded from R1 onward.
