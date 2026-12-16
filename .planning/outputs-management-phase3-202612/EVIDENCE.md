# EVIDENCE — outputs-management-phase3-202612

Local evidence only (GOAL: never block on, trigger, or cite online CI). Every claim maps to a command + exit code.

## Phase 0

Clock: 2026-12-17 (CST, Linux host `cachyos-lts`, 16 cores / 62 GB — see AGENTS.md resource caps).

| Check | Command | Result |
| --- | --- | --- |
| fetch | `git fetch origin --prune` | exit 0 |
| new baseline | `git rev-parse origin/master` | `1797bdcf19bb256782d8f9b4c62ffb7df89c5bc5` |
| delta | `git log --oneline 239ce0303..origin/master \| wc -l` | 140 |
| gh auth | `gh auth status` | exit 0 (WindWang2, keyring) |
| PR scan | `gh pr list --state open --limit 50 --json number,title,headRefName,files` | 2 open PRs (#2582, #2566); overlap analysis in BASELINE.md §2 + DECISIONS.md D-0-3 |
| bridge drop point | `rg -n 'notifications/resources' pi/mcp_bridge.ts` | 0 hits (pre-change) |
| whitelist | `git add -n .planning/outputs-management-phase3-202612/GOAL.md` | `add '.planning/...GOAL.md'` (addable ✓; `check-ignore -v` shows only the `!` negation rule for the untracked file) |
| GOAL verbatim gate | `grep -E "尽量\|适当\|必要时\|合理\|充分\|酌情" GOAL.md \| grep -vc "grep -E"` | 0 |

Worktree: `git worktree add ../exp-rs-outputs-management-phase3-202612 -b zcode/outputs-management-phase3-202612 origin/master` → HEAD `1797bdcf19`, clean checkout (17734 files).

Subagent #1 (baseline audit): launched read-only Explore agent; report lands in REVIEW_LOG.md §Phase 0 and BASELINE.md §6. (Result pending at first-commit time; appended below on arrival, or inline-audited per the GOAL failure rule.)

`git status --porcelain` (first commit content):

```
 M .gitignore
?? .planning/outputs-management-phase3-202612/
```

## Phase 1 — WP A: bridge real-time push

(appended during Phase 1)

## Phase 2 — WP B: session isolation

(appended during Phase 2)

## Phase 3 — WP C: archive & restore

(appended during Phase 3)

## Phase 4 — WP D: download center

(appended during Phase 4)

## Phase 5 — regression + docs + i18n

(appended during Phase 5)

## Phase 6 — cross-review

(appended during Phase 6)

## Phase 7 — fixes

(appended during Phase 7)

## Phase 8 — rebase + PR

(appended during Phase 8)

## OUT_OF_SCOPE (findings recorded, not fixed in this track)

- 导出加密 (carried from phase 2; still no crypto primitives — re-verified in Phase 0 audit).
- (appended as found)
