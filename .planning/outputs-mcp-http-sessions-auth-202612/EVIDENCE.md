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
| #3002 main.cpp hunk 级核验 | `gh api repos/WindWang2/exp-rs/pulls/3002/files?per_page=100 --jq '…select(.filename=="src/app/main.cpp") | .patch'` | 恰 3 hunks（@@ -43,7 @@ / @@ -87,7 @@ / @@ -97,7 @@），全为 include 路径重写（行 43–100）；与本 track WP C 目标区（174–208、441–479）零相交 → D-6 裁定"直接落笔 + PR_BODY 声明" |
| 首次 commit | `git commit`（.gitignore + 7 规划文件） | exit 0 → `f8ea201f92`；runbook 第 4 步 rebase → "已经是最新" |
| gate 10 前置自检 | `grep -E "尽量\|适当\|必要时\|合理\|充分\|酌情" GOAL.md \| grep -vc "grep -E"` | 0（存档逐字） |
| TS 桥 WP D 冒烟 | `node --experimental-strip-types -e "await import('./pi/mcp_bridge.ts'); …"` | import ok；`HTTP_TOKEN_FILE_ENV` 导出存在；parseHttpEndpoint 行为不变 |

**首次 commit 前状态**：`git status --porcelain` 全文粘于本节末尾（Phase 0 commit 时）。

### 环境事实（Build resources 硬约束的触发器）

- Linux 宿主 `cachyos`（6.18.68-1-cachyos-lts x64）；RSS 用 `ps`/`free` 可测，load 用 `uptime` 可测 → 触发器**可测**，构建按 `-j2` 起步、RSS>70% 或 load>1.5×cores 时降 `-j1`（60 s 记录一次 CPU/RSS；实测负载 4–6/16 核、构建 RSS 640–1100 MB，全程远低于 70% 阈值，未触发降档）。
- 主开发 preset 名以 `cmake --list-presets` 实测为准：**`linux-dev`**（GOAL 文本写 `build-dev`——该 preset 不存在；AGENTS.md 与 CMakePresets.json 一致为 `linux-dev`，按 AGENTS.md 执行并记录此偏差）。`cmake --preset linux-dev` → **exit 0**（ Generating done，47.5s）。
- **ccache 脏条目事件（Phase 1）**：全量首建在 `qgscopcpointcloudindex.cpp` 失败：`error: 'if0'在此作用域中尚未声明`（行 321 源码为正常 `if ( !mStatistics )`）。二分定位：`touch` 后 `CCACHE_DISABLE=1 ninja <同TU>` → **干净通过** → 是跨 worktree 共享 ccache 缓存（`cmake/raise-compiler-stack.sh` 内建 CCACHE_BASEDIR 重写）中的脏/陈旧对象，**非 master 代码缺陷**（该 TU 属 vendored QGIS core，本 track 零接触）。处置：本 worktree 剩余构建统一 `CCACHE_DISABLE=1`（正确性优先，不 `ccache -C` 清公共缓存以免伤及其他 worktree）；首次 configure 退出码已记录（0），续跑构建退出码在 Phase 5 节如实记录。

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
