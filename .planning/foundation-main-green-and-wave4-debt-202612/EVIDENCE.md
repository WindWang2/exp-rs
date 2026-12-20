# EVIDENCE — foundation-main-green-and-wave4-debt-202612

证据政策:每条能力断言映射到一条本地命令 + 退出码,或显式标注 `not-executed`。不使用"验证过/没问题"类无命令表述。

## Phase 0 — 基线(2026-12-20)

| 断言 | 命令 | 结果 |
| --- | --- | --- |
| origin/master 未前进 | `git log --oneline 07758c42c..origin/master` | 空,exit 0 |
| gh 登录态 | `gh auth status` | Logged in to github.com account WindWang2, exit 0 |
| 开放 PR = 0 | `gh pr list --state open --limit 50 --json number,title,headRefName,files` | `[]`, exit 0 |
| 开放 issue = 0 | `gh issue list --state open --limit 50` | `[]`, exit 0 |
| Tier1 失败步 | `gh run view 50308062127 --json jobs` | failure @ Compile Core & Test Targets |
| Tier2 失败步 | 同上 | failure @ Build Sanitizer Test Targets |
| macOS 失败步 | 同上 | failure @ Offline Bundle Guard Test (#1697) |
| Tier1 断言原文 | `gh run view --job 155254235623 --log-failed` | `tests/test_obia_integration.cpp:45:39: error: invalid conversion from 'const double*' to 'double*' [-fpermissive]` + `ninja: build stopped: subcommand failed.` |
| Tier2 断言原文 | `gh run view --job 155254236138 --log-failed` | 同文件同错误 |
| macOS 断言原文 | `gh api repos/WindWang2/exp-rs/actions/jobs/155254235741/logs --allow-escape-sequences` | `test_r22_infra_bundle_guard: FAIL: incremental: existing bundle content was deleted`(脚本行 `sh tests/test_r22_infra_bundle_guard.sh --repo-root .`,exit 1;前置 2 个 FAST ctest 全过) |
| #2739 清单 | `git show --stat 07758c42c^2` | 50 files, +2006/−236;25 行清单见 BASELINE.md §3 |
| configure | `cmake --preset linux-dev`(worktree 内) | **exit 0**,Configuring done 47.8 s,Generating done 37.1 s,binary `.build/linux-dev` |
| 全量构建(第 1 次) | `cmake --build --preset linux-dev` | **exit 1** @ [179/12122] `moc` on `src/core/layout/qgslayoutitemgroup.h` signal 11;非资源压力(load 3.3,RSS<1GB);重试进行中 |
| 资源监控 | `for i in $(seq 1 400); do …; sleep 60; done > /tmp/build_resources.log` | 每 60 s 采样 load + RSS(后台,400 上限) |

预算计量(Phase 0 @ 23:08–23:22):时间戳/工具调用次数/触及文件数 — 工具调用 22 次,触及文件:worktree 内 GOAL/BASELINE/PLAN/DECISIONS/EVIDENCE + .gitignore。

## 轮次表

| 轮 | 改动 | 验证 | 结果 | 下一步 |
| --- | --- | --- | --- | --- |
| (R1 待开) | | | | |

## `git status --porcelain` 存档

首次 commit 前(Phase 0):

```
?? .planning/foundation-main-green-and-wave4-debt-202612/
 M .gitignore
```

## OUT_OF_SCOPE

(暂无)

## 存在性断言

(Phase 8 执行,届时粘贴两条命令与输出)

## 不可判定词断言

(Phase 5 执行,届时粘贴)
