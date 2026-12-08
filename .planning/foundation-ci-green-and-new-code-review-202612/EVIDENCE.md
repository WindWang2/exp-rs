# EVIDENCE — foundation-ci-green-and-new-code-review-202612

规则：每条能力声明 → 本机命令 + 退出码；未执行的显式标 `not-executed`。线上 CI 日志只作失败线索（BASELINE §2），不作本 track 证据。

## Phase 0（2026-12-09）

| # | 命令 | exit | 结果摘要 |
| --- | --- | --- | --- |
| E0.1 | `git fetch origin --prune` | 1→0 | 首跑 TLS `unexpected eof`（瞬时），重试成功；`origin/master` = `2ce21996d416994d94479ea8ad93ab0e94719a1a`；`git log --oneline 2ce21996..origin/master` 空 |
| E0.2 | `gh auth status` | 0 | 登录 WindWang2（keyring）；Linux 无需 GOAL 中的 APPDATA 变通（DECISIONS D-001） |
| E0.3 | `gh pr list --state open --limit 50 --json number,title,headRefName` | 0 | 4 个开放 PR：#2262/#2263/#2264/#2265（#2265 基线后新增） |
| E0.4 | `gh pr view 226{2,3,4,5} --json files --jq '.files[].path'` | 0 | 275 路径 → `/tmp/pr_files_all.txt`；与本 track Write scope 交集 4 文件（BASELINE §3） |
| E0.5 | `gh run view 47751493057 --json jobs` | 0 | Tier 1 failure / Tier 2 cancelled / Windows subset skipped（BASELINE §2 表） |
| E0.6 | `gh run view --job 146405105620 --log-failed` | 0 | 134887 行 → 失败用例 **#3656**（`Subprocess aborted`，断言全过后 `malloc(): unaligned fastbin chunk detected`）；`Test #5807` 无命中 → DECISIONS D-002 |
| E0.7 | 12-04/12-05 运行 job log-failed 抽取 | 0 | 12-05（e1808321）7 项失败（Task Center 家族多例 aborted）；12-04 job 日志无 FAILED 段（未取到清单） |
| E0.8 | `cmake --preset dev-default` | **1** | OpenCV not found（首跑失败） |
| E0.9 | `cmake --preset dev-default -DOpenCV_DIR=/home/kevin/.cache/exp-rs-agent/opencv5-prefix/lib/cmake/opencv5` + `CMAKE_BUILD_PARALLEL_LEVEL=2` | （见下） | 第二次 configure 结果回填此处 |
| E0.10 | `git check-ignore -v .planning/foundation-ci-green-and-new-code-review-202612/GOAL.md` | （见下） | 期望 exit 1 / 无输出（runbook 第 2 步） |

资源监测：host 16 cores / 62 GB；构建期 CPU/RSS 每 60 s 采样记入对应轮次节。

## 轮次表（内循环）

| 轮 | 任务 | 复现/审查记录 | 失败用例 | 修复 | 验证 (ctest -R <family> -j1) | commit | 通过? |
| --- | --- | --- | --- | --- | --- | --- | --- |

## OUT_OF_SCOPE

（范围外发现记录于此；P0 级另标 PR_BODY 顶部。）
