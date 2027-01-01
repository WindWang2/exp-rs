# BASELINE — mcp-http-tls-and-push-202612

捕获时刻：2027-01-01（worktree 建立时）。

## §1 基线漂移

- GOAL 捕获基线：`8610e22ff`（2026-12-31）。
- Phase 0 实测 `origin/master`：**`f4ac91982`**（`git rev-parse origin/master`）。
- `git log --oneline 8610e22ff..origin/master`（10 提交，全部为已合入 PR 的 master 线）：

```
f4ac91982b fix(python): re-arm the stdout drain without UniqueConnection on a lambda (#3035)
73f9e7d489 fix(app): register the command palette before composing the help base (#3034)
ea0e071036 test(help): align the huge-fields oracle with the bounded-refusal contract (#3033)
615f0ed51b test(mixed): sync w4_50 oracle with the bounded-timeout contract (#3032)
4e0b55292f test(dataset): keep the 100k scale fixture's overlaps inside scenes (#3031)
722ecc9ccc test(mission): read the sunk selection_snapshot.h in the ContextRules gate (#3030)
c79fde0230 test(buildci): restore finaliser-last ordering; add missing QJsonValue include (#3029)
b33dcd64ea fix(agent): drop the superseded gain/bias limitation and regenerate pages (#3028)
9543aed230 test(runtime,otb): sync two stale oracles with audited production contracts (#3027)
b38a0c4774 test(io): let netcdf shared-library curl references resolve at runtime (#3026)
```

- 与本 track Write scope 的交集：仅 `c79fde0230`、`b38a0c4774` 触碰 `tests/CMakeLists.txt`（`git log --stat` 过滤确认），均为他人行；本 track 只追加自己的注册块。worktree 以 `f4ac91982` 为基点（runbook 第 1 步字面执行 `origin/master`）。

## §2 OWNED_BY_OPEN_PR

`gh pr list --state open --limit 50`（含 `files` 字段的 jq 展开）→ **0 条**。表为空。

| PR | 路径 | 与本 track 的重叠处置 |
| --- | --- | --- |
| （无） | — | — |

## §3 gh 登录态

`gh auth status` → 0：已登录 `WindWang2`（keyring，Linux 宿主直查，无 APPDATA 问题）。所有 PR 读取均走 `gh`；无 UNDETERMINED 项。

## §4 现状盘点（Phase 0 第 5 步，含独立审计 #1 的交叉确认）

### (a) 桥接侧 HTTP 客户端 = 全局 `fetch`

`pi/mcp_bridge.ts` 仅两行 import（`node:child_process`、`node:fs`，行 9–10）；HTTP 全部经全局 `fetch`，恰 3 个调用点：

- `httpPostMessage`（行 1301–1304）——所有 JSON-RPC POST（initialize + request）；
- `httpSendNotification`（行 1521）——fire-and-forget 通知 POST；
- `httpStop`（行 1545）——会话 DELETE。

全部经 `httpFetchInit`（行 1254–1264）强制 `redirect: "error"`。**无 GET、无流式响应**（`response.text()` 全量缓冲，行 1306）。⇒ 结论（Autonomy default #2 预案命中）：**运行时固定 CA 必须把传输迁移到 `node:http` / `node:https`**（内置模块，不新增第三方依赖）。

端点选择：`EXP_RS_MCP_HTTP`（`parseHttpEndpoint` 行 151–187）当前**硬拒 `https:`**（行 161–166）且仅接受 loopback host（`127.0.0.1`/`localhost`/`[::1]`/`::1`，行 128、167）、要求显式端口、根路径归一为 `/mcp`。令牌：`EXP_RS_MCP_HTTP_TOKEN_FILE`（行 112、457–475，一次性读取、单结尾换行裁剪、字节契约 ≥16 可见 ASCII）。`exp-rs-spatial.ts` 不透传环境变量——桥直接读 `process.env`，故 **`EXP_RS_MCP_HTTP_CA_FILE` 不需经 shell 改动**（Write scope 的 `pi/exp-rs-spatial.ts` 不触发）。

### (b) 服务端 SSE 语义（`src/agent/mcp_http_bridge.cpp`）

- 帧格式（`writeSseEvent` 行 717–743）：`event: message\r\ndata: <紧凑 JSON-RPC>\r\n\r\n`——**无 `id:` 行、无 `retry:` 行**；`kSseEventName = "message"`。
- 事件 id：不存在（无计数器）。⇒ 本 track 新增每会话单调递增 id（`id: N`，N 从 1 起）。
- 断线缓存：无。`writeSseEvent` 在 `session->sseChannel == nullptr` 时静默丢弃（行 719–724）；唯一缓冲是"派发期捕获"（`m_capturedNotifications`，行 1389–1390 / 1428–1429）——派发结束后立刻写 SSE，不跨连接存活。⇒ **`Last-Event-ID` 只记录不重放（文档写明"不保证补发"）**，Autonomy default #2 落点。
- 通道宿主：`Session::sseChannel`（行 278），`handleGetSse`（行 1164–1206）注册（GET `/mcp` + `Mcp-Session-Id`，404/400/404/503 各拒绝形状齐全；第二路流 → 503 "single-client transport"）。
- 背压：`bytesToWrite() > 4 MiB` → 断开（`kMaxSseBacklogBytes`，行 34、728–734）。空闲：`sseIdleSeconds`（默认 90 s）关闭，客户端按规范重连。
- `Last-Event-ID` 现仅出现于 CORS 预检允许头清单（行 987），从未解析。⇒ 服务端新增：GET 时读取该头（存在即接受；按会话记录，无重放）。
- 通知路由：`onServerNotification`（行 1467–1487）——派发期捕获到本会话列表；非派发期直接写**发出它的那个会话**的通道（按 server 实例定位）——会话隔离的既有保证；结束会话的通知帧被丢弃并记 `transportRejected`。

### (c) stdio 通知路径（→ Pi）

`pi/mcp_bridge.ts`：`onLine`（行 940–947，无 id 帧 → `onNotificationFrame`）→ 背压队列（`NOTIFICATION_QUEUE_CAP = 256`，drop-oldest 计数）→ `scheduleNotificationDrain`（setImmediate 批排空，逐帧异常遏制 + 计数）→ 构造注入的 `onNotification` 处理器。`exp-rs-spatial.ts` 接线 `handleServerNotification`（行 1349–1375）：`notifications/resources/updated` 校验 kind（created/updated/discarded/archived）→ `pi.sendMessage({customType:"exp-rs.outputs.updated"...}, {deliverAs:"followUp"})`；`notifications/resources/list_changed` → 一次 re-list + diff；respawn 后 `resubscribeAfterRespawn` 重新订阅。⇒ **HTTP SSE 帧解析后调用同一 `onNotificationFrame`**（Work package C 的"同一派发路径"落点）。

`pi/test/resources_subscribe_bridge.test.mjs`（157 行）覆盖：`splitOutputResourceUri`/`diffOutputResourceLists` 纯函数契约（6 用例）+ shell 源码级断言（订阅工具注册名/次序/claimed-before-bridged、轮询 fallback 形状 `if (!bridge.pushCapable) stopSubscriptionWatcher();`、`SUBSCRIPTION_POLL_INTERVAL_MS = 2000`、session_shutdown 停 watcher 与全部桥、`customType:"exp-rs.outputs.updated"`）。

`pi/test/no_drift.test.mjs` 对 `mcp_bridge.ts` 的源码位置锚点（改写传输时必须保持）：
1. `indexOf("MAX_LINE_BUFFER_BYTES) {")` 到 `indexOf("private onLine")` 片段须含 `failDesyncedStream(`（→ 标识符 `private onLine` 与溢出分支原样保留）；
2. `this.child.on("exit"` 到 `child.stdin!.on` 片段须含 `this.exited = true`；
3. `await Promise.race` 后第一个 `} finally {` 内须有 `cancelStartupDeadline();`。
另 `bridge_parity.test.mjs`（`failDesyncedStream(` 恰 2 次、`terminateChild` 体含 `child.kill()` 与 `kill("SIGKILL")`）、`r43_push_forward.test.mjs`（`notifications/resources` ≥1 命中、`onNotificationFrame`、`NOTIFICATION_QUEUE_CAP = 256`）、`scientific_workflow_compiler_11.test.mjs` 也解析源码文本。

### (d) Qt SSL 可用性

- `src/agent` 无任何 QSsl* 用法；QSslSocket 既有用法全部在 vendored QGIS：`src/core/auth/qgsauthconfig.{h,cpp}`（`#include <QSslSocket>`、PeerVerifyMode）、`qgsauthcertutils.cpp`（`QSslCertificate::fromData`、`QSslKey`）、`src/gui/auth/qgsauthsslimportdialog.cpp`（`new QSslSocket` + `encrypted`/`sslErrors` 接线，且在构建内）→ **本环境的 Qt 带 SSL 编译**。
- 链接面：`rs_app_shell_core`（编译 `mcp_http_bridge.cpp` 的宿主，`src/app/CMakeLists.txt:304–332`）经 `_sicnu_app_shell_configure_subtarget` 直连 `Qt6::Network`；`sicnu_geo_rs` 可执行连 `Qt6::Network`；`sicnu_agent_core`（OBJECT，`src/agent/CMakeLists.txt:21/261/265`）连 `Qt6::Network`；`sicnu_agent`（SHARED = sicnu_agent_core + sicnu_agent_ui 对象）PUBLIC 连 `Qt6::Network`；测试目标 `test_mcp_http_bridge` 连 `Qt6::Network`。⇒ TLS TU 落 `sicnu_agent_core`（登记行写进 **`src/agent/CMakeLists.txt`**——恰在 Write scope 内；`src/app/CMakeLists.txt` 保持零改动以满足 gate 8）。
- `QSslSocket::supportsSsl()` 全仓从未调用 → 本 track 在 `listen()` 路径引入该运行时检查（Autonomy default #2）。
- Qt 版本要求 `find_package(Qt6 6.8 REQUIRED ... Network ...)`（顶层 CMakeLists 行 122）；未设 FEATURE_ssl/OpenSSL_ROOT 类变量 → SSL 能力完全由宿主 Qt 决定，`supportsSsl()` 是唯一可信判据。

### (e) 宿主工具链

| 工具 | 版本 | 结论 |
| --- | --- | --- |
| openssl | OpenSSL 4.1.1 1 Dec 2026（`/usr/sbin/openssl`） | 测试内即时生成自签材料可用 |
| node | v24.21.0 | `node:https` ca 选项、`node --test` 可用 |
| python3 | 3.14.10 | 验收矩阵 preflight 可用 |

## §5 MCP 规范摘录（Streamable HTTP，2025-06-18 修订版）

> 客户端可以通过 GET 发起 Streamable HTTP 的 server→client 流：携带 `Accept: text/event-stream` 头（无 `MCP-Protocol-Version` 之外的扩展语义），服务端必须在响应头回 `Content-Type: text/event-stream`，并随后持续以 SSE `message` 事件投递其主动发送的 JSON-RPC 请求与通知（及响应，若它发起了请求）。服务端可以在任意时刻关闭该流。
>
> 客户端若流中断而会话仍存活，**应当**重新发起 GET 以重开流；若服务端支持续传（resumability），其 SSE 事件携带 `id:` 字段，客户端重连时以 `Last-Event-ID` 请求头携带最后收到的事件 id，服务端据此补发其后的事件；不支持续传的服务端可忽略该头（客户端此后按既有语义只收到实时事件）。
>
> 安全考虑（§"Authorizing".../Transport Security 与 session 管理）：服务器必须校验 `Origin` 防 DNS rebinding；跨网络运行时**必须**使用 TLS（运行在非加密传输上时凭据与会话 id 均暴露）；`Mcp-Session-Id` 由服务端在 initialize 响应头中铸造、客户端随后每一请求回传，服务端收到未知/已终止会话的请求应答 404，收到删除请求（DELETE 同一端点）后该会话 id 即刻失效。

本 track 的映射：TLS 必备 → 工作包 A/B；每会话一条流 + 服务端可随时关闭 → 既有 `sseChannel` 语义不变；`id:`/`Last-Event-ID` 为"服务端可支持续传"的可选机制 → 本 track 发 id、接受头、不承诺补发（Autonomy default #2），文档如实声明。

## §6 现有入口参数与目标参数

现有（`src/app/main.cpp` argv 循环，行 235–383）：`--mcp-http <port>`、`--mcp-http-host <ip>`、`--mcp-http-token-file <path>`、`--mcp-http-max-sessions <1..64>`、`--mcp-http-token-grace <0..86400 s>`、`--mcp-http-max-sessions-per-client <1..64>`、`--mcp-http-allowed-origin <scheme://host[:port]>`（重复）+ 环境源 `SICNU_MCP_HTTP_TOKEN`。

本 track 新增：`--mcp-http-tls-cert <pem>`、`--mcp-http-tls-key <pem>`（必须成对）、`--mcp-http-allow-plaintext`（无值开关）；桥接侧 `EXP_RS_MCP_HTTP_CA_FILE`。

## §7 既有测试面基线（gate 1/2 的匹配数在首次构建后回填）

| 家族 | 既有规模（源码级） | gate 相关 |
| --- | --- | --- |
| `test_mcp_http_bridge.cpp` | 16 个 TEST_CASE/SECTION（含 SSE 通知用例，`contains` 断言帧——`id:` 行新增不破坏） | gate 1 |
| `test_mcp_http_auth.cpp` | 9 用例（POSIX 门内） | gate 1 |
| `test_mcp_http_sessions.cpp` | 多用例（AUTOMOC、loopback） | gate 1 |
| `test_mcp_http_entry.cpp` | 5 条描述的子进程 e2e（POSIX-only，ScratchDir+ChildGuard） | gate 1、gate 3 扩展点 |
| `test_mcp_http_network_posture.cpp` | #3024 全套 | gate 1 |
| `test_mcp_http_tls.cpp` | **新建**（gate 2：≥6 用例） | gate 2 |

## §8 CMake 登记事实

- `mcp_http_*` TU 的运行时宿主 = `src/app/CMakeLists.txt` 的 `rs_app_shell_core`（OBJECT，行 304–332）；**gate 8 禁改 `src/app/CMakeLists.txt`** → 新 TU `mcp_http_tls.cpp` 的登记行落在 `src/agent/CMakeLists.txt` 的 `sicnu_agent_core`（OBJECT，对 `sicnu_agent` SHARED 供象；可执行与测试均连 `sicnu_agent`，符号经共享库导出解析——无 visibility hidden 设置，grep 证实）。
- 测试登记照 `test_mcp_http_bridge` 块形状（`tests/CMakeLists.txt:4556+`）：AUTOMOC ON、Catch2 + Qt6::Network + `test_fixture_app_shell`（其静态库直编 `mcp_http_bridge.cpp`/`mcp_server.cpp`，行 712–745 附近）+ `sicnu_agent`，`sicnu_discover_tests TEST_PREFIX "test_mcp_http_tls::"`。
- 配置：`cmake --preset linux-dev` → exit 0（2027-01-01，配置日志留本地）。
