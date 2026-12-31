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

- Linux host: RSS measurable (`free`/`ps`), load measurable (`uptime`) → both triggers active.
- 2027-01-01 00:06 首次 configure+build 采样：load 7.89 / 5.27 / 3.23（< 1.5×16=24）；
  RSS 13.3 GiB / 62 GiB（21% < 70%）→ 维持 `-j2`。
- 同宿主并行 epic 共 4 个 worktree 同时构建（p2p3-inline-c / mcp-http-network-posture /
  gate-self-bootstrap / run-history 类 track），各自 -j2 —— ccache 跨 worktree 共享命中。
- CPU/RSS 60 s 采样：构建期通过零散 `uptime`/`free` 抽样记录（均低于触发线，未降 -j1）。

## 轮次处置表（inner loop）

| Round | Items | Dispositions | Commit | ctest evidence |
|-------|-------|--------------|--------|----------------|
| R1 | X-DATA-01-F03, X-EN-04-F12, X-DATA-01-F11, X-DATA-01-F12, X-EN-04-F14, X-EN-04-F15 | F03+F12=fixed（reconcilePublishedImpl 先试 `<stable>.old` 自愈，失败才 reconcile_missing）；F11/F12/F14/F15=already-fixed+pin | `fix(c1): X-DATA-01-F03/X-EN-04-F12 …` | `ctest -N -R 'test_c1_w3::|test_c1a_w3::'` = 6；修复前 1684 红（`REQUIRE( healed )` ← reconcile_missing）→ 修复后 6/6 绿；`test_output_committer` 直跑 131 assertions/15 cases 全绿（无回归） |
| R2 | X-EN-04-F19, X-EN-04-F21, X-EN-04-F25, X-IO-01-F07 | 4×already-fixed + source pin | `fix(c1): X-EN-04-F19/F21/F25 + X-IO-01-F07 pins …` | `ctest -N -R 'test_c1a_w3::'` = 8；运行 8/8 绿 |

## OUT_OF_SCOPE

- `X-BUILD-01-F06` — location `.github/workflows/**` (No-CI hard rule; not in the 43-item inline list).
- engine 清单其余 190 条从未被提及条目（`EN-02`、`EN-21`、`EN-12`、`EN-11` 等）— 留待后续 wave。
- (P0 findings, if any, also flagged in PR_BODY.md)

## not-executed 声明

- (none yet)
