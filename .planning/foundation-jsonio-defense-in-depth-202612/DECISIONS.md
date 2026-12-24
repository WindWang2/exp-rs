# DECISIONS — foundation-jsonio-defense-in-depth-202612

Log of decisions taken under `autonomy=full`. One entry per decision; options considered + taken default.

## D-001 · 2026-12-25 · `review/swarm-ui-agent-2026-12-08/FINAL_REPORT.md` missing

- Phase 0 step 4 requires reading it. It does not exist in the main checkout, the worktree, or anywhere under the repo (`find -name FINAL_REPORT.md` → empty; same UNDETERMINED outcome was recorded by prior tracks `feature-session-resilience-202612` D-003 and `feature-run-history-center-202612` D-01).
- Options: (a) treat as blocker; (b) UNDETERMINED + adopt the GOAL-quoted conclusion as a binding constraint.
- **Taken: (b)** — the GOAL itself quotes the operative finding ("一个手改坏的 JSON 文件就能让桌面应用启动即崩" — P0s AG-05-F01/AG-09-F01 were startup crashes from corrupted JSON). Constraint adopted: no parse site touched by this track may crash the process on malformed/deeply nested input; every failure is a typed error. Recorded in BASELINE.md §6.

## D-002 · 2026-12-25 · Open-PR union grew 323 → 335 files

- Live `gh pr list` union = 335 files vs 323 in the GOAL baseline snapshot. The CharReaderBuilder split is unchanged (60 track / 33 PR-owned = 93). Live result wins (GOAL Phase 0 step 3); no Write-scope overlap introduced.

## D-003 · 2026-12-25 · `git check-ignore -v` semantics vs runbook step 2

- Runbook step 2 expects "无输出（exit 1）" from `git check-ignore -v <GOAL.md>`. With the three-line whitelist pattern, `check-ignore -v` prints the negation pattern line (exit 0); plain `git check-ignore` prints nothing with exit 1, and `git add --dry-run` succeeds. Interpretation adopted: the intent is "GOAL.md is committable, not ignored" — verified via `git check-ignore` (no output, exit 1) + `git add --dry-run` (exit 0). Whitelist pattern copied verbatim from the `.planning/lab-spec-data-driven/` entry.

## D-004 · 2026-12-25 · New helper not needed → `jsonio_depth.h` stays empty-plan

- `parseBounded`/`readFileBounded` cover every identified migration need (per-site byte caps are parameters, not new APIs). Decision: do not create `src/agent/harness/jsonio_depth.h`; revisit only if a site genuinely needs a helper that `jsonio.h` lacks (then Autonomy default #2 applies). This avoids any conflict surface with #2870's `jsonio.h` changes.

## D-005 · 2026-12-25 · Test file granularity

- Autonomy default #3 fixes the naming scheme `tests/test_<module>_jsonio_sites.cpp` with CTest target names identical to the file stem. `<module>` = top-level src module group (agent, agentbench, app, cli, contracts, explain, geospatial, grader, help, lab, operators, processing, recipes, scientific_state, sdk, teaching, verify, workflow, runtime, preflight, faultlab, lab_pack, agent_loop, agent cartography folded into agent). One Catch2 TU per module keeps `tests/CMakeLists.txt` additions minimal (GOAL allows only appending registration lines). Final set driven by which modules actually contain migrated sites; pinned sites with no migration still get the deep-nesting rejection test where a parse entry point is testable.

## D-006 · 2026-12-25 · Byte-cap defaults

- Default 256 KiB (parseBounded default) for state/journal/manifest/protocol files; 16 MiB for parameter-grade payloads where existing code demonstrably handles large documents (each such site's evidence recorded in EVIDENCE.md when migrated). Sites whose existing code reads whole files with an explicit cap keep their cap value if ≥ these defaults (cap reconciliation recorded per site).
