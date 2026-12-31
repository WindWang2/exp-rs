# EVIDENCE — p2p3-inline-c-xcut-and-processing-202612

## Phase 0（2026-12-31）

| Step | Command | Result |
|------|---------|--------|
| fetch+SHA | `git fetch origin --prune; git rev-parse origin/master` | `8610e22ffe0b…dabe`; `git log --oneline 8610e22ff..origin/master` → 0 lines |
| gh auth | `gh auth status` | logged in (WindWang2, keyring) |
| open PRs | `gh pr list --state open --limit 50 --json …` | `[]` → OWNED_BY_OPEN_PR empty; no deferrals |
| prior PRs | `gh pr view 3020 / 3022 / 3025` (body only) | read; lessons recorded in GOAL Current-state table |
| site check | per-item `sed -n` context extraction on worktree (= origin/master 8610e22ffe) | BASELINE.md 43-row table: AF 27 / STAY 10 / TBD 5 (initial; recounts at round close) |
| runbook §2 | `git add -n .planning/.../GOAL.md` → `add '.planning/…GOAL.md'`; `git check-ignore -q …` exit=1 (not ignored) | whitelist effective (three-line lab-spec pattern appended to .gitignore) |

## 构建资源记录（硬约束）

- Linux host: RSS measurable (`ps`), load measurable (`uptime`) → both triggers active.
- Builds run `-j2` (preset cap); ctest `-j1`; drop to `-j1` if RSS > 70% or load > 1.5×16.
- CPU/RSS log: per-build 60 s sampling appended below when a build exceeds ~2 min.

## 轮次处置表（inner loop）

| Round | Items | Dispositions | Commit | ctest evidence |
|-------|-------|--------------|--------|----------------|
| (pending R1) | | | | |

## OUT_OF_SCOPE

- `X-BUILD-01-F06` — location `.github/workflows/**` (No-CI hard rule; not in the 43-item inline list).
- engine 清单其余 190 条从未被提及条目（`EN-02`、`EN-21`、`EN-12`、`EN-11` 等）— 留待后续 wave。
- (P0 findings, if any, also flagged in PR_BODY.md)

## not-executed 声明

- (none yet)
