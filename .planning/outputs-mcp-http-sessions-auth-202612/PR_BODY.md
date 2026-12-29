# feat(mcp): HTTP 传输的多会话与令牌鉴权 —— 默认姿态不变，显式开启方可监听非回环地址

**未使用 CI，验收全部来自本地命令。** 本 track 不读取任何远端运行结果或 PR 检查状态；每条能力声明对应一条本地命令及其退出码，完整记录见 `.planning/outputs-mcp-http-sessions-auth-202612/EVIDENCE.md`，未执行的项显式标注 `not-executed`。

## 摘要

MCP Streamable HTTP 传输（ADR 0217）此前是"仅回环、单会话、无鉴权"的本机姿态，#3013 把"多会话与鉴权"列为后续项。本 PR 把它推进到"受控网络访问"：**每会话独立的 `McpServer` 实例 + 会话容量上限 + 空闲回收**、**可选 Bearer 令牌鉴权**、**非回环地址 ⇄ 令牌来源的启动期绑定守卫**、Pi 桥接侧携带令牌、ADR 0222 与网络安全边界登记。

**默认配置的安全姿态逐字不变**：只给 `--mcp-http <port>` 时，监听 `127.0.0.1`、无鉴权、单会话、不回收（僵尸会话仍由无头 initialize 替换兜底）——既有 `test_mcp_http_bridge` 10 个用例、`test_mcp_http_entry` 既有 2 用例、`pi/test/r45` 9 用例、`no_drift` 4 断言**零改动通过**。

| 工作包 | 交付 | 本地证据 |
| --- | --- | --- |
| A 鉴权核心 | `src/agent/mcp_http_auth.{h,cpp}`（Qt-free）：令牌文件契约（常规文件、≤ 4 KiB、POSIX 属主外零权限、≥ 16 字节、容忍一个结尾换行、无内部空白）、常量时间异或累加比较、RFC 7235 Bearer 解析；`mcp_http_limits.h` 上限常量；桥内统一 401 门（重复 `Authorization` 头即拒、`WWW-Authenticate: Bearer`、`Connection: close`、不区分失败原因） | `ctest -R test_mcp_http_auth` → 8/8 |
| B 多会话 | 会话表（id → 实例 + SSE 通道 + 活动时钟）、`maxSessions` 1..64、满员 initialize → 503（不驱逐）、多会话下空闲回收（默认 30 min，周期 clamp(idle/4, 50ms, 60s)，dispatch 中的会话不回收）、每会话一条 SSE、帧按发射实例路由；**每会话全新 `McpServer` 实例、终结即销毁**（不复用：rpc-id 键控的取消表会跨客户端泄漏）；`setServerSetup` 钩子为每个实例注入依赖 | `ctest -R test_mcp_http_sessions` → 5/5 |
| C 绑定守卫与入口 | `--mcp-http-host <addr>`（仅 IP 字面量，主机名不解析即拒）、`--mcp-http-token-file <path>`、`--mcp-http-max-sessions <n>`；`listen()` 单点强制"非回环 ⇔ 已载入令牌"，三类非法组合启动期拒绝并在 stderr 点名所缺项 | `ctest -R test_mcp_http_entry` → 9/9（7 新） |
| D 桥接、文档、ADR | `EXP_RS_MCP_HTTP_TOKEN_FILE`（`pi/mcp_bridge.ts` 仅 HTTP 分支；stdio 零改动）；ADR 0222；`docs/security/network-boundaries.md` 入口表第 16 行 + 残差 R4；`mcp-resources.md` / `headless/README.md` / `pi/README.md` | `node --test r47` → 5/5（含真入口）；r45 9/9；no_drift 4/4 |

### 关键设计取舍（全文见 `.planning/…/DECISIONS.md`、ADR 0222）

- **为什么每会话一个实例、且不复用**：`McpServer` 的 `m_initialized`（单布尔、无复位）、`m_resourcesSessionId`（单槽）、`m_cancelledRequestTasks/Pipelines`（按裸 rpc id 键控、仅在对应 cancel 到达时移除）在共享或复用时会跨会话串扰——一个客户端的 `notifications/cancelled` 可能取消另一个客户端的任务。全新实例使内存只随并发会话数增长。进程级权威（Task Center、DataManager、治理存储）**有意共享**——这正是多会话传输要提供的"同一执行权威"。
- **默认姿态下回收器关闭**：GOAL 默认值给 `idleTimeoutMs` 30 min，Mission 又要求默认行为逐字一致（今天的单会话永不因空闲终结）；字段默认按 GOAL，回收器仅在 `maxSessions > 1` 时启动。
- **主机名一律不解析**："解析到回环的主机名"这一攻击形状因不存在解析步骤而消除；`0.0.0.0` / `::` 是通配地址即非回环。

## Verification（local only，rebase 到 `origin/master` 8251370945 之后）

| Gate | 命令 | 结果 |
| --- | --- | --- |
| 1/2 鉴权 | `QT_QPA_PLATFORM=offscreen ctest --preset linux-dev -R test_mcp_http_auth -j1` | PHASE5_AUTH |
| 3 多会话 | `… -R test_mcp_http_sessions -j1` | PHASE5_SESSIONS |
| 4 绑定守卫 | `… -R test_mcp_http_entry -j1` | PHASE5_ENTRY |
| 5 默认姿态 | `… -R test_mcp_http_bridge -j1`；`node --test pi/test/r45_c_http_transport.test.mjs`；`node --test pi/test/no_drift.test.mjs` | PHASE5_BRIDGE |
| 6 桥接侧 | `node --test pi/test/r47_http_auth.test.mjs` | PHASE5_R47 |
| 7 文档/ADR | `grep -c '^| 16 | MCP HTTP listener' docs/security/network-boundaries.md`；`test -s docs/adr/0222-mcp-http-sessions-and-auth.md` | PHASE5_DOCS |
| 8 门禁 | `bash scripts/local-gate.sh --fast`；`git diff --name-only origin/master -- .github` | PHASE5_GATE |
| 9 审查 | `grep -cE '\| P0 \|\|\| P1 \|.*open' .planning/outputs-mcp-http-sessions-auth-202612/REVIEW_LOG.md` | PHASE6_REVIEW |
| 10 不可判定词 | `grep -E "尽量\|适当\|必要时\|合理\|充分\|酌情" .planning/outputs-mcp-http-sessions-auth-202612/GOAL.md \| grep -vc "grep -E"` | 0 |

构建：`cmake --preset linux-dev` exit 0；`CCACHE_DISABLE=1 cmake --build . --target … -j 2` exit 0（worktree 首建全量 4699 步；本宿主跨 worktree 共享的 ccache 含一条脏条目——`qgscopcpointcloudindex.cpp` 报 `'if0' 未声明`，`CCACHE_DISABLE=1` 直接重编即通过，属环境事实而非代码缺陷，EVIDENCE 有完整二分记录）。构建全程 `-j2`，负载 4–6/16 核。

## 既有墙与范围说明

- `local-gate.sh --fast` 的 `translations` / `node` 两步在主干上本就存在既有失败（wiring-debts PR_BODY Gate 5b 记录：4 条主干既有未翻译消息；`model-runtime-lifecycle` 环境前置）；本 PR 的结果如实记录于 EVIDENCE，归 02。
- 写范围偏离（如实声明）：`src/app/CMakeLists.txt` 与 `tests/CMakeLists.txt` 各追加本 track 文件的注册行（GOAL 允许"只追加自己的行"）；`src/agent/mcp_server.{h,cpp}`、`.github/**`、`cmake/**` 零触碰。
- Windows：令牌文件的 ACL 审计 `not-executed`（只校验存在与非空，ADR 0222 §4 写明）；`test_mcp_http_auth` 的权限矩阵为 POSIX-only 注册。

## 后续项（不在本 PR）

- **TLS 终止**：本 track 只提供明文 HTTP 之上的 Bearer 令牌鉴权，令牌在客户端与服务器之间的链路上可见；网络暴露仅限可信二层网段或经 TLS 终止的反向代理（ADR 0222 §7、network-boundaries 残差 R4）。
- **更完整的鉴权方案**（OAuth / MCP 规范的 Resource Server 形态、令牌轮换而不重启、每令牌的作用域）。
- **`resources/subscribe` 的网络化推送**（通知仍走既有 SSE 单通道语义，每会话一条流；桥接侧不开 SSE 通道）。

## P0 (out of scope)

无。
