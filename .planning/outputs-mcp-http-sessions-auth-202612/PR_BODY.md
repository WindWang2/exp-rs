# feat(mcp): HTTP 传输的多会话与令牌鉴权 —— 默认姿态不变，显式开启方可监听非回环地址

**未使用 CI，验收全部来自本地命令。** 本 track 不读取任何远端运行结果或 PR 检查状态；每条能力声明对应一条本地命令及其退出码，完整记录见 `.planning/outputs-mcp-http-sessions-auth-202612/EVIDENCE.md`，未执行的项显式标注 `not-executed`。

## 摘要

MCP Streamable HTTP 传输（ADR 0217）此前是"仅回环、单会话、无鉴权"的本机姿态，#3013 把"多会话与鉴权"列为后续项。本 PR 把它推进到"受控网络访问"：**每会话独立的 `McpServer` 实例 + 会话容量上限 + 空闲回收**、**可选 Bearer 令牌鉴权（文件或环境变量两种来源）**、**非回环地址 ⇄ 令牌来源的启动期绑定守卫**、Pi 桥接侧携带令牌、ADR 0222 与网络安全边界登记（入口表第 16 行 + 独立章节）。

**默认配置的安全姿态逐字不变**：只给 `--mcp-http <port>` 且不导出 `SICNU_MCP_HTTP_TOKEN` 时，监听 `127.0.0.1`、无鉴权、单会话、不回收（僵尸会话仍由无头 initialize 替换兜底）——既有 `test_mcp_http_bridge` 10 个用例、`test_mcp_http_entry` 既有 2 用例、`pi/test/r45` 9 用例、`no_drift` 4 断言**零改动通过**。

| 工作包 | 交付 | 本地证据 |
| --- | --- | --- |
| A 鉴权核心 | `src/agent/mcp_http_auth.{h,cpp}`（Qt-free）：令牌文件契约（常规文件、≤ 4 KiB、POSIX 属主外零权限、容忍一个结尾换行）+ 统一**字节契约**（≥ 16 字节、全部可见 ASCII `0x21..0x7E`）、常量时间异或累加比较、RFC 7235 Bearer 解析；`mcp_http_limits.h` 上限常量；桥内统一 401 门（重复 `Authorization` 头即拒、`WWW-Authenticate: Bearer`、`Connection: close`、不区分失败原因） | `ctest -R test_mcp_http_auth` → 9/9 |
| B 多会话 | 会话表（id → 实例 + SSE 通道 + 活动时钟）、`maxSessions` 1..64、满员 initialize → 503（不驱逐）、多会话下空闲回收（默认 30 min，周期 clamp(idle/4, 50ms, 60s)，dispatch 中的会话不回收）、每会话一条 SSE、帧按发射实例路由、**跨会话重叠请求延迟处理**；**每会话全新 `McpServer` 实例、终结即销毁**（不复用：rpc-id 键控的取消表会跨客户端泄漏）；`setServerSetup` 钩子为每个实例注入依赖 | `ctest -R test_mcp_http_sessions` → 6/6 |
| C 绑定守卫与入口 | `--mcp-http-host <addr>`（仅 IP 字面量，主机名不解析即拒）、`--mcp-http-token-file <path>` 或 `SICNU_MCP_HTTP_TOKEN`（互斥；空路径 / set-but-empty / 双来源均为用法错误，绝不悄悄变成无鉴权）、`--mcp-http-max-sessions <n>`；`listen()` 单点强制"非回环 ⇔ 已载入令牌"且**拒绝路径零副作用**（再次 listen 不会重载或清除令牌） | `ctest -R test_mcp_http_entry` → 11/11（9 新） |
| D 桥接、文档、ADR | `EXP_RS_MCP_HTTP_TOKEN_FILE`（`pi/mcp_bridge.ts` 仅 HTTP 分支；读取时施加同一字节契约；stdio 零改动）；ADR 0222；`docs/security/network-boundaries.md` 入口表第 16 行 + "MCP HTTP transport"章节（威胁模型 / 默认姿态 / 开启网络访问必做项）+ 残差 R4；`mcp-resources.md` / `headless/README.md` / `pi/README.md` | `node --test r47` → 6/6（含真入口）；r45 9/9；no_drift 4/4 |

### 关键设计取舍（全文见 `.planning/…/DECISIONS.md`、ADR 0222）

- **为什么每会话一个实例、且不复用**：`McpServer` 的 `m_initialized`（单布尔、无复位）、`m_resourcesSessionId`（单槽）、`m_cancelledRequestTasks/Pipelines`（按裸 rpc id 键控、仅在对应 cancel 到达时移除）在共享或复用时会跨会话串扰——一个客户端的 `notifications/cancelled` 可能取消另一个客户端的任务。全新实例使内存只随并发会话数增长。进程级权威（Task Center、DataManager、治理存储）**有意共享**——这正是多会话传输要提供的"同一执行权威"。
- **默认姿态下回收器关闭**：GOAL 默认值给 `idleTimeoutMs` 30 min，Mission 又要求默认行为逐字一致（今天的单会话永不因空闲终结）；字段默认按 GOAL，回收器仅在 `maxSessions > 1` 时启动。
- **主机名一律不解析**："解析到回环的主机名"这一攻击形状因不存在解析步骤而消除；`0.0.0.0` / `::` 是通配地址即非回环。
- **跨会话重叠请求延迟而非中止**：`tool_call_dispatcher.cpp:545` 在等待任务时泵事件，另一会话的请求会在 dispatch 进行中到达；基线的重入守卫直接 abort 该连接（对方得不到任何 HTTP 响应），多会话下即跨会话干扰。现在字节留在连接缓冲、dispatch 结束后经排队刷新处理。
- **默认姿态唯一的 wire 可观察变化**：首个会话实例的 DataManager 输出中继此前从未接上（构造期 `activateTransport()` 早于 DataManager 注入，基线既有缺陷）；`setServerSetup` 末尾重跑后首个会话现在会收到本应存在的 `notifications/resources/updated`。既有测试全部零改动通过。

## Verification（local only，rebase 到 `origin/master` 8251370945 之后）

| Gate | 命令 | 结果 |
| --- | --- | --- |
| 1/2 鉴权 | `QT_QPA_PLATFORM=offscreen ctest --preset linux-dev -R test_mcp_http_auth -j1` | **9/9 passed**；门禁 2 静态 grep 两文件 **0 命中**；诊断包脱敏以 `redactText` 金丝雀实证 |
| 3 多会话 | `… -R test_mcp_http_sessions -j1` | **6/6 passed** |
| 4 绑定守卫 | `… -R test_mcp_http_entry -j1` | **11/11 passed**（`0.0.0.0` / `::` / `10.0.0.5` 无令牌拒绝；`localhost` 不解析即拒；默认参数回归由既有用例承担） |
| 5 默认姿态 | `… -R test_mcp_http_bridge -j1`；`node --test pi/test/r45_c_http_transport.test.mjs`；`node --test pi/test/no_drift.test.mjs` | 桥 **16/16**（10 既有零改动）；r45 **9/9 exit 0**；no_drift **4/4 exit 0** |
| 6 桥接侧 | `node --test pi/test/r47_http_auth.test.mjs` | **6/6 exit 0**（含真入口 e2e） |
| 7 文档/ADR | `grep -c '^| 16 | MCP HTTP listener' docs/security/network-boundaries.md`；`test -s docs/adr/0222-mcp-http-sessions-and-auth.md` | 1；exit 0 |
| 8 门禁 | 四家族单次调用 `ctest --preset linux-dev -R "test_mcp_http_(auth\|sessions\|bridge\|entry)" -j1` | **100% tests passed out of 42，exit 0** |
| 8 门禁 | `bash scripts/local-gate.sh --fast` | **exit 0——七步全 PASS**（configure / build / ctest 59 测试 / node / translations / words / github） |
| 8 声明 | `git diff --name-only origin/master -- .github` | 无输出 |
| 9 审查 | `grep -cE '\| P0 \|\|\| P1 \|.*open' .planning/outputs-mcp-http-sessions-auth-202612/REVIEW_LOG.md` | **0**（三份审查：#1 基线审计、#2 对抗、#3 Standards/Spec；P0/P1 = 0，P2 全部 fixed，P3 fixed or justified） |
| 10 不可判定词 | `grep -E "尽量\|适当\|必要时\|合理\|充分\|酌情" .planning/outputs-mcp-http-sessions-auth-202612/GOAL.md \| grep -vc "grep -E"` | **0** |

构建：`cmake --preset linux-dev` exit 0；`CCACHE_DISABLE=1 cmake --build . --target … -j 2` exit 0（worktree 首建全量 4699 步）。本宿主跨 worktree 共享的 ccache 含一条脏条目——`qgscopcpointcloudindex.cpp` 报 `'if0' 未声明`，`CCACHE_DISABLE=1` 直接重编即通过，属环境事实而非代码缺陷（EVIDENCE 有完整二分记录）。构建全程 `-j2`，负载峰值 ≈ 6/16 核。

## 审查发现与处置（摘要）

| 来源 | 发现 | 处置 |
| --- | --- | --- |
| #3 Spec | 服务端缺环境变量令牌来源（Mission 明文"文件或环境变量"） | 新增 `SICNU_MCP_HTTP_TOKEN`，与文件互斥、同一字节契约 |
| #3 Spec | 跨会话重叠请求被中止 | 延迟处理 + 嵌套事件循环下的实证用例 |
| #2 对抗 | `listen()` 重入在拒绝前清空令牌——活跃非回环监听器可变为无鉴权 | 拒绝路径零副作用；令牌只在 bind 成功后提交 |
| #2 对抗 | Pi 桥不校验令牌：含换行的令牌让 `fetch` 抛出带完整 `Bearer <secret>` 的错误 | 客户端施加同一字节契约；r47 坏令牌文件用例 |
| #2 对抗 | 首个会话实例的输出中继从未接上（基线既有） | `setServerSetup` 末尾重跑 `activateTransport()` |
| #2 对抗 | `--mcp-http-token-file ""` 静默关闭鉴权 | 空路径 / set-but-empty / 双来源均为用法错误 |

## 既有墙与范围说明

- `local-gate.sh --fast` 的 `translations` / `node` 两步在主干上曾有既有失败（wiring-debts PR_BODY Gate 5b 记录）；在本 PR 的基线上**七步全部 PASS**，未需 `--skip`。
- 写范围偏离（如实声明）：GOAL 预设新文件注册到 `src/agent/CMakeLists.txt`，实测桥 TU 的宿主是 `src/app/CMakeLists.txt`（`rs_app_shell_core`）与 `tests/CMakeLists.txt` 的 `test_fixture_app_shell`——三处均只追加本 track 的行（DECISIONS D-15）；`src/agent/mcp_server.{h,cpp}`、`.github/**`、`cmake/**`、`src/cli` 零触碰。
- 提交分组：WP A/B/C 的改动在 `mcp_http_bridge.{h,cpp}` 内交错，无法非交互式按 hunk 拆分，以**可构建单元**分为两个功能提交 + 一个审查修复提交（DECISIONS D-9）。
- Windows：令牌文件的 ACL 审计 `not-executed`（只校验存在与非空，ADR 0222 §4 写明）；`test_mcp_http_auth` 的权限矩阵为 POSIX-only 注册。
- 测试面：没有任何测试绑定可达的非回环地址——守卫在 RFC 5737/3849 文档地址上验证（守卫放行后 bind 因地址非本机失败，消息可区分）。

## 后续项（不在本 PR）

- **TLS 终止**：本 track 只提供明文 HTTP 之上的 Bearer 令牌鉴权，令牌在客户端与服务器之间的链路上可见；网络暴露仅限可信二层网段或经 TLS 终止的反向代理（ADR 0222 §7、network-boundaries 残差 R4）。
- **更完整的鉴权方案**（OAuth / MCP 规范的 Resource Server 形态、令牌轮换而不重启、每令牌的作用域、401 节流）。
- **`resources/subscribe` 的网络化推送**（通知仍走既有 SSE 单通道语义，每会话一条流；桥接侧不开 SSE 通道）。
- **非回环姿态的加固**：pre-auth 连接槽（16 / 30 s）的 DoS 面、每客户端会话上限（N 个崩溃的已鉴权客户端会占满表直至空闲回收）、远程浏览器客户端的 Origin/CORS 形态（当前 allow-list 仍为回环形状，远程浏览器带合法令牌也会被 403——fail-closed 的既定限制）。

## P0 (out of scope)

无。
