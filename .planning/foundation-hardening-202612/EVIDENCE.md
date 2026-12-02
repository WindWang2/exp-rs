# EVIDENCE — foundation-hardening-202612

证据政策：每条能力断言 → 一条本地命令 + 退出码，或显式 `not-executed`。

## Phase 0 · 基线审计（2026-12-03）

| 命令 | 输出摘要 | 退出码 |
| --- | --- | --- |
| `git fetch origin --prune` | 4 个新远端分支（codex/*） | 0 |
| `git rev-parse --short=8 origin/master` | `c728cf9a` | 0 |
| `git log --oneline c728cf9a..origin/master` | 空（0 条新提交） | 0 |
| `gh auth status` | Logged in to github.com account WindWang2 | 0 |
| `gh pr list --state open --limit 50` | 11 条：#2241–#2252（#2246 不在列表） | 0 |
| `gh pr view <n> --json files`（×11） | 重叠清单见 BASELINE.md §1 | 0 |
| gist 解析（python3，5 个 gist） | agent 48 / processing 84 / operators 79 / app 52 / geospatial 44 = **307 P2**，与 issue 标题声明一致 | 0 |
| `ls docs/adr \| cut -d- -f1 \| sort \| uniq -d` | 19 组重复（0130×8 … 0177×2） | 0 |
| `git ls-files build.cmd configure_wb7.cmd build_wb7.cmd` | 仅 `build.cmd` | 0 |
| `ls review/swarm-full-2026-11-10/FINAL_REPORT.md` | 不存在（磁盘/`.workbuddy`/git 全历史均无）→ DECISIONS D-4 | 2 |
| `git worktree add ../exp-rs-foundation-hardening-202612 -b zcode/foundation-hardening-202612 origin/master` | HEAD 现在位于 c728cf9a80 | 0 |

**主机事实**：linux 6.18 x64 · 16 cores · 62G RAM · ccache 510843 次缓存调用（98.38% 可缓存命中率）· zsh `ninja` alias `-j16`（非交互 shell 不生效，构建显式 `-j2`）。

**OUT_OF_SCOPE**（Autonomy default #6，随发现追加）：

- （待填）

## Phase R1 · 基础设施

（待填）

## 内循环轮次表（R2–R9）

| 轮 | 条目 ID | 状态 | 回归用例 | 定向 ctest | commit |
| --- | --- | --- | --- | --- | --- |
| （待填） | | | | | |

## 构建记录

（待填：configure 退出码一次记录 + 60s CPU/RSS 日志）

## Phase 5–8

（待填）
