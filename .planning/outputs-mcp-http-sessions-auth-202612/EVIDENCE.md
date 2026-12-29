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

## Phase 1 — WP A（鉴权核心）

| 声明 | 命令 | 结果 |
| --- | --- | --- |
| 鉴权单元契约 | `QT_QPA_PLATFORM=offscreen ctest --preset linux-dev -R test_mcp_http_auth -j1` | **100% tests passed (8/8)，exit 0**（`CTEST-EXIT:0`；总 265 s，其中全树 PRETEST 发现占绝大部分；计时分布用例 13.79 s） |
| 同一二进制直跑 | `timeout 60 ./tests/test_mcp_http_auth` | `All tests passed (186 assertions in 8 test cases)` |
| 门禁 1 子句 (a) 等长不同内容 = false | 用例 "tokenMatches: equal length different content is false at any mismatch position" | 首字节/中位/末字节单字节差异、64-hex 异文、前缀、扩展、空串均 false |
| 门禁 1 子句 (b) 耗时与首个不同字节位置无关 | 用例 "comparison timing does not depend on the mismatch position"（min-of-5 × 5 轮 × 300k 次，断言 max/min < 8）**+ 源码事实**：`tokenMatches` 单一循环、循环次数只由两操作数长度决定、无内容相关早退 | passed |
| 门禁 2 静态部分 | `grep -n -iE 'qDebug\|qWarning\|qCritical\|fprintf\|printf' src/agent/mcp_http_bridge.cpp src/agent/mcp_http_auth.cpp` | **0 命中**（两文件无任何日志/打印调用；`transportRejected` 仅携带固定措辞） |

构建事实：首次全量构建经 4 次修正后 `BUILD-EXIT:0`（4699/4699）——(1) `McpHttpAuth` 命名空间未限定（moc 编译期暴露）；(2) 匿名 ns 助手 `refuse` 的 `LoadResult` 需类作用域限定；(3) 新用例把 `QString` 直接喂给 Catch2 匹配器（改 `.toStdString()`）；(4) 上述 ccache 脏条目（环境事实节）。每轮 `-j2`，负载 4–6/16 核、构建 RSS 640–1536 MB，未触发降档。

## Phase 2 — WP B（多会话）

| 声明 | 命令 | 结果 |
| --- | --- | --- |
| 多会话契约 | `QT_QPA_PLATFORM=offscreen timeout 120 ./tests/test_mcp_http_sessions` | **All tests passed (62 assertions in 5 test cases)，exit 0**：两会话隔离（订阅/通知按会话路由，A 的通知不到 B 的流）、满员 503 + DELETE 后可建、多会话空闲回收 + 单会话默认不回收、鉴权失败不占容量、每会话一条 SSE（同会话第二条 503） |
| 默认姿态回归（门禁 5） | `QT_QPA_PLATFORM=offscreen timeout 180 ./tests/test_mcp_http_bridge` | **All tests passed (132 assertions in 12 test cases)，exit 0**——10 个既有用例零改动 + 2 个新 `[auth]` 用例 |

设计修订（见 DECISIONS D-1）：实测 `mcp_server.cpp:1471/1497/880-881` 的取消表生命周期后放弃"实例回收池"，改为每会话全新实例。一次测试笔误修正（把用作"泵事件循环"的 `waitUntil([]{return false;})` 误包进 `REQUIRE`）。ctest 官方数字见 Phase 5（rebase 后统一跑）。

## Phase 3 — WP C（绑定守卫与入口）

| 声明 | 命令 | 结果 |
| --- | --- | --- |
| 入口 e2e（门禁 4） | `QT_QPA_PLATFORM=offscreen SICNU_TEST_APP=$PWD/sicnu_geo_rs timeout 500 ./tests/test_mcp_http_entry` | **All tests passed (301 assertions in 9 test cases)，exit 0**；冷启动→端口公告 1206 ms。新 7 用例：max-sessions 越界 9 种记号（pre-QGIS 快速拒绝）；`10.0.0.5` / `0.0.0.0` / `::` / `192.168.1.2` 无令牌 → 拒绝且 stderr 含 "token source"；`localhost` / `example.invalid` / 空 → "literal IPv4/IPv6 only"（不解析）；令牌文件 0644 / 过短 / 缺失三种拒绝且 stderr 不含令牌及其 16 字节前缀；显式 `127.0.0.1` 无令牌照常服务；令牌门：无头 401 + `WWW-Authenticate: Bearer`、错令牌同 body、带令牌 200、后续请求仍需令牌、进程 stderr 不含令牌；`--mcp-http-max-sessions 2`：两个会话各自在独立接线实例上 tools/list 200、第三个 503、既有会话不被驱逐 |
| 默认参数行为不变 | 既有 2 用例（仅端口：公告→initialize→initialized→tools/list→SIGTERM→端口释放→同端口重启；8 种非法端口记号） | 零改动通过 |

## Phase 4 — WP D（桥接客户端、文档、ADR）

| 声明 | 命令 | 结果 |
| --- | --- | --- |
| 门禁 6 | `node --test pi/test/r47_http_auth.test.mjs` | **5/5 pass，exit 0**（缺令牌文件 typed 报错；Authorization 精确字节随 initialize/请求/DELETE；错令牌 → `RESTART_FAILED` + "HTTP 401"；stdio 忽略令牌环境变量；**真入口 e2e 实跑未跳过**：`--mcp-http 0 --mcp-http-token-file` + 无令牌探测 401 + 带令牌 tools/list + 无令牌 401） |
| 门禁 5 | `node --test pi/test/r45_c_http_transport.test.mjs` | **9/9 pass，exit 0**（含真入口） |
| 门禁 5 | `node --test pi/test/no_drift.test.mjs` | **4/4 pass，exit 0** |
| 门禁 7 | `test -s docs/adr/0222-mcp-http-sessions-and-auth.md` | Phase 5 统一记录（文件已提交于 8bbb3a6450） |
| 门禁 10 | `grep -E "尽量\|适当\|必要时\|合理\|充分\|酌情" GOAL.md \| grep -vc "grep -E"` | 0 |

## Rebase #1（runbook 第 4 步，2026-12-29）

- `git fetch origin --prune` → `origin/master = 82513709457e01dbb54cbabab9c365244f2dc5fe`（**#3002 已合入**，`gh pr view 3002 --json state,mergedAt` → `MERGED 2026-12-29T02:28:39Z`；开放 PR 集合清空）。
- 提交分组：WP A/B/C 的改动在 `mcp_http_bridge.{h,cpp}` 内交错（鉴权门与会话表触及同一批函数），非交互式环境无法按 hunk 拆分 → 以**可构建单元**分组：`c5e19aad9d`（C++ 全量 A/B/C + 测试）、`8bbb3a6450`（WP D：pi 桥接 + r47 + 文档 + ADR + 规划文件）。偏离 GOAL "每工作包一次 commit"的字面要求，记录于此（DECISIONS D-9）。
- `git rebase origin/master`：首个提交在 `.gitignore` 冲突（#3002 同样在文件尾追加白名单块，纯 append-append）。加载 `resolving-merge-conflicts` 技能；双方意图相容 → 两块都保留（#3002 块在前、本 track 块在后），`git add` 后 `--continue` → "成功变基"（3/3）。冲突前后两块均经 `git check-ignore -q` 语义验证（HEAD 块为 #3002 既有内容；本 track 块见 Phase 0 验证）。
- Rebase 后基线变更 → 全部验证在 Phase 5 重跑（本节以上数字为 rebase 前的首次验证）。

## Phase 5 — 收口（rebase 后统一跑，待填）

## Phase 6 — 复核（待填）

## Phase 7 — Rebase/PR（待填）

## 预算行（GOAL Operating envelope）

token 用量本宿主不向代理暴露（不可测 → `not-executed`）；以时钟时间与命令数代替记录：Phase 0 ≈ 45 min（含子代理 #1 审计 4 min）；Phase 1–4 的实现与首轮验证 ≈ 3 h 40 min，其中全量冷构建 ≈ 1 h 50 min（worktree 首建 4089 步 + 续跑，`-j2`）。按工作包计：WP A 构建/修正 5 轮、WP B 2 轮、WP C 2 轮；触及文件见两次 commit 的 `--stat`。

## OUT_OF_SCOPE（Autonomy default #6）

- **TLS 终止**：本 track 只提供明文 HTTP 之上的 Bearer 令牌鉴权；传输加密留给反向代理或后续 track（文档与 ADR 写明边界）。
- **OAuth / 更完整的鉴权方案**（规范 Resource Server 形态）：不实现。
- **`resources/subscribe` 的网络化推送**：通知仍走既有 SSE 单通道语义（每会话一条）。
- （发现于 Phase 0，属于 GOAL 文本与现实的偏差，非代码缺陷）GOAL「Current state」表中 `--mcp-http` 行号 178-201 与基线 SHA、#3015 开放状态、"open PRs 2" 均已过期——以 BASELINE §0 实测为准。
