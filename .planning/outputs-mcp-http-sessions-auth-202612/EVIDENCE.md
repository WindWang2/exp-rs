# EVIDENCE — outputs-mcp-http-sessions-auth-202612

政策：每条能力声明对应一条本地命令 + 退出码；未执行的项显式标 `not-executed`。不读取任何 CI / PR 检查状态。

## Phase 0 — 基线（2026-12-29）

| 声明 | 命令 | 结果 |
| --- | --- | --- |
| origin/master 已前进 | `git fetch origin --prune && git rev-parse origin/master` | exit 0 → `dec0e3d243a055e074787a19a3b53e8682bbc58d`（#3015 已合入；GOAL 基线 535b0b2ba 与现 HEAD 之间 19 commits，均属 #3015/#3016，与 Write scope 零交集） |
| gh 登录态 | `gh auth status` | exit 0，WindWang2 @ github.com（keyring）；无 APPDATA 变通需要（Linux 宿主） |
| 开放 PR 清单 | `gh pr list --state open --limit 50 --json number,title,headRefName` | exit 0 → 仅 #3002（100 files，arch-debt-layer2）；`gh pr view 3002 --json state,createdAt,updatedAt` → OPEN 2026-12-27T15:24:35Z |
| #3002 文件清单落盘 | `gh pr diff 3002 > /tmp/pr3002.diff`（diff 全文）+ `--json files` 100 路径 | 与 Write scope 交集 = `src/app/main.cpp`、`src/cli/main_cli.cpp`（+只读 `src/agent/mcp_server.cpp`）；`cli_commands.cpp`、`src/agent/CMakeLists.txt`、`tests/CMakeLists.txt` **不在**清单 |
| CLI 无 mcp 旗标 | `grep -ci mcp src/cli/main_cli.cpp` | 0（→ main_cli.cpp 无需透传，D-6/BASELINE §1） |
| worktree 建立 | `git worktree add ../exp-rs-outputs-mcp-http-sessions-auth-202612 -b zcode/outputs-mcp-http-sessions-auth-202612 origin/master` | exit 0，HEAD = dec0e3d243 |
| 白名单生效 | `git check-ignore -q .planning/outputs-mcp-http-sessions-auth-202612/GOAL.md; echo $?` | exit 1（不被忽略 ✓；`-v` 形式命中的是否定模式 `!.planning/outputs-mcp-http-sessions-auth-202612/*.md` 本身，runbook 预期的"无输出 exit 1"以 `-q` 形式核验）；对照组 `rogue.log` → exit 0 被忽略，实验文件已删 |
| ADR 编号复核 | `ls docs/adr | grep -E "^02" | sort | tail -4` | 最高 `0221-atomic-journal-graceful-recovery.md` → 本 track 取 **0222**（DECISIONS D-8） |
| 子代理 #1 审计 | 只读子代理（Explore）独立核对 seam/状态/测试/PR 交集 | 报告全文并入 BASELINE §2/§3；结论：共享 `McpServer` 不安全 → 每会话一实例（D-1） |
| 规范摘录 | modelcontextprotocol.io 2025-06-18 transports 页全文 | 粘入 BASELINE §4 |

**首次 commit 前状态**：`git status --porcelain` 全文粘于本节末尾（Phase 0 commit 时）。

### 环境事实（Build resources 硬约束的触发器）

- Linux 宿主 `cachyos`（6.18.68-1-cachyos-lts x64）；RSS 用 `ps`/`free` 可测，load 用 `uptime` 可测 → 触发器**可测**，构建按 `-j2` 起步、RSS>70% 或 load>1.5×cores 时降 `-j1`（60 s 记录一次 CPU/RSS）。
- 主开发 preset 名以 `cmake --list-presets` 实测为准（GOAL 文本写 `build-dev`，AGENTS.md 写 `linux-dev`——Phase 1 首次 configure 时实测并在此记录两者中实际存在者；冲突按 GOAL 优先但以真实存在的 preset 执行）。

## Phase 1 — WP A（待填）

## Phase 2 — WP B（待填）

## Phase 3 — WP C（待填）

## Phase 4 — WP D（待填）

## Phase 5 — 收口（待填）

## Phase 6 — 复核（待填）

## Phase 7 — Rebase/PR（待填）

## OUT_OF_SCOPE（Autonomy default #6）

- **TLS 终止**：本 track 只提供明文 HTTP 之上的 Bearer 令牌鉴权；传输加密留给反向代理或后续 track（文档与 ADR 写明边界）。
- **OAuth / 更完整的鉴权方案**（规范 Resource Server 形态）：不实现。
- **`resources/subscribe` 的网络化推送**：通知仍走既有 SSE 单通道语义（每会话一条）。
- （发现于 Phase 0，属于 GOAL 文本与现实的偏差，非代码缺陷）GOAL「Current state」表中 `--mcp-http` 行号 178-201 与基线 SHA、#3015 开放状态、"open PRs 2" 均已过期——以 BASELINE §0 实测为准。
