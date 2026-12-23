# EVIDENCE — foundation-test-portability-and-provenance-202612

证据政策：每条能力断言 = 一条本地命令 + 退出码，或显式 `not-executed`。

## Phase 0（2026-12-24）

| 命令 | 退出码 | 结果 |
| --- | --- | --- |
| `git fetch origin --prune` | 0 | origin/master = 8de0c23f442541b1599363d40c254c8ed5978e65 |
| `git log --oneline 8de0c23f4..origin/master` | 0 | 空（无新提交） |
| `gh auth status` | 0 | WindWang2 keyring 登录 |
| `gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName` | 0 | 3 个开放 PR：#2866（新增）、#2864、#2863 |
| `gh pr view 2863/2864/2866 --json files` | 0 | 文件清单见 BASELINE §3 |
| `gh issue view <n>` ×16（14 认领 + #2837 + #2849） | 0 | 全部 OPEN；#2800/2802/2803/2807/2809/2810/2811/2812/2813/2814/2815/2833/2834/2795 均未认领 |
| `git grep -l -E '#include <unistd\.h>' -- tests` | 0 | 79 文件（与 GOAL 基线一致） |
| `git grep -l -E '::?(getpid\|geteuid\|getuid\|setenv\|unsetenv\|fork\|kill)\(' -- tests` | 0 | 65 文件 |
| `git grep -l -E 'SIGINT\|SIGTERM\|SIGKILL' -- tests` | 0 | 19 文件 |
| POSIX 守卫分类（预处理栈分析） | 0 | would-fail 20 C++ 文件 + fixture 1 + quoting 1 + python 1；windows-gated 10；deferred-2863 2；already-guarded 63（BASELINE §5） |
| `git worktree add ../exp-rs-foundation-test-portability-and-provenance-202612 -b zcode/foundation-test-portability-and-provenance-202612 origin/master` | 0 | HEAD 8de0c23f44 |
| `git check-ignore .planning/foundation-test-portability-and-provenance-202612/GOAL.md` | 1 | 无输出 = 未被忽略（`-v` 形态输出的是 `!` 白名单模式本身；提交后复跑 `-v` exit 1，见下） |

### 首次 commit 前白名单自检（runbook 第 2 步）

- `git check-ignore -v .planning/foundation-test-portability-and-provenance-202612/GOAL.md`（提交前）：exit 0，输出 `.gitignore:983:!.planning/foundation-test-portability-and-provenance-202612/*.md` —— 匹配到的即白名单否定模式（未提交文件会显示否定匹配；对照既有 track `feature-session-resilience-202612/GOAL.md`（已提交）同命令 exit 1 无输出）。**实质判定用 plain 形态 exit 1（未被忽略）+ 提交后 `-v` exit 1 复核**。

## 预算节

| Phase | 结束时间 | 工具调用数（近似） | 触及文件数 | 包线 | 状态 |
| --- | --- | --- | --- | --- | --- |
| 0 | Phase 0 收盘时回填 | ~40 | 7（.gitignore + 6 planning） | 22M | 正常 |

## 子代理记录

| # | 职责 | 状态 | 产出 |
| --- | --- | --- | --- |
| 1 | Phase 0 基线审计（POSIX 分类独立复算 + PR 交集） | completed（316s，30 工具调用） | 21 unconditional / 7 partial / 63 guarded 独立复算 + CMake 门注记 + PR 交集表；其 `::` 前缀 grep 漏裸调用由主代理以 GOAL 原文模式修正（D-02）；完整报告存档于本文件末尾附录 |

## OUT_OF_SCOPE

（空 —— 发现即追加）

## 附录：子代理 #1 完整报告

（独立复算报告全文由主代理归纳进 BASELINE §5/§10；原始报告文本见会话记录。关键修正项：`test_chunk_resume_11.cpp` POSIX 段 already-guarded（#2802 仅引号问题）；8 个"无命中"点名文件中 4 个系裸调用漏检（#2812/#2814 修正），其余 4 个（#2803/#2807/#2815/#2833 目标）确无 POSIX 用法——其缺陷为逻辑/fixture/注册类。）
