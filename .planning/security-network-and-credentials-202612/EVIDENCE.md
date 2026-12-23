# EVIDENCE — security-network-and-credentials-202612

No CI. Every capability claim below maps to a local command + exit code.

## Phase 0 — baseline audit (2026-12-24)

| Step | Command | Result |
| --- | --- | --- |
| fetch | `git fetch origin --prune` | exit 0 |
| baseline SHA | `git rev-parse origin/master` | `8de0c23f442541b1599363d40c254c8ed5978e65`（与 GOAL 记录一致） |
| new commits since 8de0c23f4 | `git log --oneline 8de0c23f44..origin/master` | empty |
| gh auth | `gh auth status` | exit 0（WindWang2, keyring） |
| open PRs | `gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName` | exit 0 → #2863, #2864（#2864 base = #2863 head，栈式） |
| issue states ×12 | `gh issue view <n> --json number,state,title`（2790 2791 2760 2778 2779 2780 2781 2846 2776 2844 2849 2847） | 全部 OPEN；#2791/#2849/#2863 元数据遇 `TLS handshake timeout`/`unexpected EOF`，同命令重试 ≤3 次成功 |
| PR bodies/diffs | `gh pr view/diff` → `/tmp/pr_286{3,4}_*` | exit 0；只读正文/文件清单/diff，未读取任何 CI 状态 |
| worktree | `git worktree add ../exp-rs-security-network-and-credentials-202612 -b zcode/security-network-and-credentials-202612 origin/master` | exit 0 |

- 子代理 #1（read-only，Phase 0 基线审计）完成：12 条 issue 位置逐一实测核实（行号见 BASELINE.md §4）、开放 PR hunk 清单、重复性分析（12 条互不重复）。报告结论与主代理盘点一致；补充：#2844 的 tile retry 站点 `qgswmsprovider.cpp:5165`、#2849 的 SQLite 列站点（governance_store.cpp schema:411/upsert:1049、workspace_catalog.cpp:308-312）、`isPrivateHost` master 版为解析型且已剥嵌套 `/vsi*` 前缀（offline_gate.cpp:509-515）。

## Build / Test evidence

（按工作包追加：configure exit code、build 命令与结果、ctest -R 输出、CPU/RSS 日志。）

- Build entry: `cmake --preset linux-dev`（记录 configure exit code 一次）。并行度 `-j2`（preset 固定）；RSS/load 触发降 `-j1` 的测量：宿主 16 核，`ps`/`uptime` 可测（未触发则记录未触发）。
