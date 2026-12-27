# DECISIONS — pi-acceptance-partial-rows-202612

## D1 — Open-PR overlap on `.gitignore` (2026-12-27)

- Fact: the GOAL baseline said open PRs = 0, but live `gh pr list` returned #3002 and #3003. #3002 touches `.gitignore`; this track is also required to append a `.gitignore` whitelist block.
- Options: (a) stop because of overlap; (b) omit the required whitelist; (c) append only the track-specific three-line block at the end and record the overlap.
- Taken: **c**. #3002 does not cover this Mission (architecture-debt PR) and the `.gitignore` hunk is disjoint by intent; merging either order is a trivial textual union. No other overlapping file is taken from #3002/#3003.

## D2 — Development preset name (2026-12-27)

- GOAL says development preset `build-dev`; this checkout has no such preset. `CMakePresets.json` carries `linux-dev` (canonical in AGENTS.md and prior Pi tracks).
- Taken: use `cmake --preset linux-dev` / `cmake --build --preset linux-dev` and record the mismatch rather than inventing or editing presets.

## D3 — `git check-ignore -v` whitelist behavior (2026-12-27)

- Runbook expects no output/exit 1 for GOAL.md after adding the three-line whitelist. On this host `git check-ignore .planning/.../GOAL.md` exits 1 with no output (not ignored), while `git check-ignore -v` exits 0 and prints the matching negation pattern because the file is not ignored due to `!.planning/<track>/*.md`.
- Taken: treat plain `git check-ignore` exit 1/no-output as the intended condition and record the verbose-mode behavior; do not contort `.gitignore` away from the mandated three-line pattern.

## D4 — Matrix row/count model (2026-12-27)

- GOAL groups “宿主权威 / 审批” as one of four partial rows, but the plan §9 and existing matrix JSON use separate `host_authority` and `approval` rows.
- Taken: implement checks for both row ids. For gate accounting, the four GOAL-level groups are default_enforcement, host_authority+approval, cancel_fault, regression; the JSON remains row-granular for backward compatibility.

## D5 — Baseline subitem counting (2026-12-27)

- “未执行子项数” is counted only when a subitem has an executable check with a fresh command/exit-code/evidence anchor in the current evidence chain. Static prose or inherited coverage without a fresh executable anchor counts as unexecuted.
- Baseline counts: default_enforcement 3; host_authority 5; approval 6; cancel_fault 5; regression 2. These are maxima chosen conservatively so final counts cannot be gamed by reclassifying already-covered items.
