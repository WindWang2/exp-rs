# EVIDENCE — security-output-transactions-and-contracts-202612

证据政策（D-024）：每条能力断言映射到一条本地命令 + 退出码，或显式标注 `not-executed`。全程未引用任何 CI 运行结果。

## Phase 0 — 基线审计（2026-12-24）

| 断言 | 命令 | 结果 |
|---|---|---|
| master 无新提交 | `git fetch origin --prune && git rev-parse origin/master && git log --oneline 8de0c23f4..origin/master` | exit 0；`8de0c23f44…`；log 空 |
| gh 登录 | `gh auth status` | exit 0，WindWang2 active |
| 开放 PR = 2 | `gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName` | #2863 (master←zcode/p0-batch-202612)、#2864 (zcode/p0-batch-202612←zcode/p1-batch2-202612) |
| PR 文件清单 | `gh pr list --state open --json number,files` | #2863=56 files、#2864=15 files；存 `/tmp/pr_files.json` |
| PR #2863 diff | `gh pr diff 2863` | 首次 TLS timeout exit 1；重试 exit 0，111088 bytes → `/tmp/pr2863.diff` |
| 21 条 issue 全 OPEN 且未被认领 | `gh issue view <n> --json number,title,state,body` ×21 | 2772/2818 首次 TLS timeout，重试成功；全 OPEN，正文认领核对零交集（详 BASELINE） |
| worktree 建立 | `git worktree add ../exp-rs-security-output-transactions-and-contracts-202612 -b zcode/security-output-transactions-and-contracts-202612 origin/master` | exit 0，HEAD=8de0c23f44 |

### 配置（记录一次）

- `cmake --preset linux-dev` → 见下方 CONFIGURE_EXIT 行（后台执行）。

### 资源记录

- 主机：16 cores / 62 GB RAM；build 期间每 60 s 记录 CPU/RSS（`ps`/`uptime`）；RSS>70%（43.4 GB）或 load>24 时降 `-j1`。

## OUT_OF_SCOPE

（追加式）

## 预算节

（每 Phase 结束：时间戳 / 工具调用次数 / 触及文件数）
