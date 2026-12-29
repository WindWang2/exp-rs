# BASELINE — outputs-mcp-http-sessions-auth-202612

Captured 2026-12-29 in worktree `../exp-rs-outputs-mcp-http-sessions-auth-202612`.
GOAL 基线声明 `origin/master = 535b0b2ba`（2026-12-28）；Phase 0 实测已前进。

> **更新（Phase 7 rebase 前，2026-12-29）**：`origin/master` 再前进到 `82513709457e01dbb54cbabab9c365244f2dc5fe`（#3002 合入，开放 PR 集合为空）。本 track 三个提交已 rebase 到其上（唯一冲突 `.gitignore` 尾部白名单 append-append，两块均保留）。§1 的 OWNED_BY_OPEN_PR 表自此仅作历史记录。

## 0. Origin / PR 状态（Phase 0 实测）

- `git fetch origin --prune` → `origin/master = dec0e3d243a055e074787a19a3b53e8682bbc58d`（"Merge pull request #3015"）。
- `git log --oneline 535b0b2ba..origin/master`：19 commits（#3015 componentize-phase8-processing-shell 全部 merge commit + phase8 planning/docs commits；另含 #3016 门禁修复的 merge）。**本 track Write scope 的文件没有一个被这条区间改动**：`git diff --name-only 535b0b2ba origin/master` 与 `src/agent/mcp_http_*`、`src/app/main.cpp`、`pi/mcp_bridge.ts`、`tests/test_mcp_http_*` 无交集（`mcp_http_bridge.{h,cpp}` 与两个既有测试文件的 blob SHA 在两个基点完全相同）。
- `gh auth status` → 登录（WindWang2，keyring），2026-12-29 实测直接成功（Linux 宿主，无需 APPDATA 变通）。
- `gh pr list --state open` → **仅 #3002**（`zcode/arch-debt-layer2-wrappers-and-direction-202612`，"refactor: 架构债务第二层…"，100 files，created 2026-12-27T15:24:35Z）。**#3015 已在 Phase 0 前合入**（GOAL 基线陈述的"open PRs 2"已过期）。
- PR 阅读仅限正文/标题/文件清单/diff，未读取任何 workflow 运行或检查状态。

## 1. OWNED_BY_OPEN_PR（#3002 的 100 文件 vs 本 track Write scope）

| 本 track 文件 | 在 #3002 中？ | 本 track 需要的改动 | 处置 |
| --- | --- | --- | --- |
| `src/agent/mcp_server.{h,cpp}` | cpp 在清单内（h 未确认） | 无（只读 seam） | 不触碰（本来就是只读） |
| `src/app/main.cpp` | **是** | `--mcp-http` 参数块扩展（host/token-file/max-sessions）+ MCP HTTP 分支接线（setOptions/setServerSetup） | WP C；GOAL 规则"在开放 PR 中则等其合入后再落笔"——本文件**按该规则执行**，WP C 排在最后，期间每个 rebase 点复查 PR 状态（仅元数据，不读检查）；详见 DECISIONS D-6 |
| `src/cli/main_cli.cpp` | **是** | 仅当需要同等参数透传——实测 **CLI 从未暴露任何 mcp 旗标**（`grep -ci mcp src/cli/main_cli.cpp` → 0） | **不需要动**，冲突消解 |
| `src/cli/cli_commands.cpp` | **否**（GOAL 预猜有误；实测不在 100 文件清单） | 无 | 不触碰 |
| `src/agent/CMakeLists.txt` | **否**（实测不在清单） | 追加 `mcp_http_auth.{h,cpp}`、`mcp_http_limits.h` 注册行 | WP A 直接落笔 |
| `tests/CMakeLists.txt` | **否**（实测不在清单） | 追加两个测试注册块 | WP A/B 直接落笔 |
| `pi/mcp_bridge.ts`、`pi/exp-rs-spatial.ts`、`pi/*`、docs/**、`.gitignore` | 否 | 正常 Write scope | 直接落笔 |

#3002 是否覆盖本 Mission ≥ 50%：**否**（它是架构债务 refactor：摘要薄包装删除、operators→processing 单向化，与本 Mission 无重叠）。

## 2. `McpServer` seam 盘点（子代理 #1 独立审计 + 主代理复核）

### 2.1 传输缝（桥正在用 / 将继续用，`mcp_server.h` 不改）

| Seam | 位置 | 性质 |
| --- | --- | --- |
| `sendResponse(id, result)` | `mcp_server.h:210` | `protected virtual`；基实现写 stdout（`mcp_server.cpp:1590+`）。桥的 `HttpServer` 覆写 → `responseFrame` 信号 |
| `sendError(id, code, message[, data])` | `mcp_server.h:211-212` | 同上（4 参覆写 + `using` 引入 2 参重载）→ `errorFrame` |
| `sendNotification(method, params)` | `mcp_server.h:213` | 同上 → `notificationFrame` |
| `handleRequest(QVariantMap)` | `mcp_server.h:200` | `protected` **非虚**；子类以 `dispatch()` 包装调用；同步完成（应答在返回前发完） |
| `wireOutputNotifications()` | 经 `HttpServer::activateTransport()` 公开化调用 | stdio `start()` 内的同款接线，HTTP 路径替代 `start()`（不建 StdinReader） |
| `dropResourcesSession()` / `setResourcesSessionId(id)` / `resourcesSessionId()` | `mcp_server.h:166-179` | public；订阅表键重绑（R2-11 drop-before-rebind） |
| `setDataManager(DataManager*)` / `setAgentOpsDriver(OpsDriver*)` | `mcp_server.h:138-150` | public 注入口；main.cpp 在 `listen()` 前注入（`main.cpp:449-450`） |
| `notifyOutputEvent(event)` | `mcp_server.h:159` | public；测试用它注入输出事件 |
| `installWorkspaceSandbox()` | `mcp_server.h:129` | static；进程级副作用（env + CWD），main.cpp 已调 |

### 2.2 实例状态清单（共享 vs 每会话一实例的判定依据）

| 状态 | `mcp_server.h` 行 | 两会话共享一个实例时的碰撞 |
| --- | --- | --- |
| `bool m_initialized` | 313 | **碰撞**：任一会话 initialize 即置位、永不复位 |
| `QString m_resourcesSessionId` | 364 | **碰撞（核心）**：单槽；桥每 initialize 重绑；两会话互相抢 |
| `QHash<QString,long> m_cancelledRequestTasks` | 339 | **碰撞**：按裸 rpc id 键控；A 的 `notifications/cancelled` 会取消 B 的任务 |
| `QHash<QString,long> m_cancelledRequestPipelines` | 346 | 同上 |
| agent-session 单槽执行器（`mAgentSessionWorker` 线程 + `mAgentSessionTask` 单槽 + 状态表） | 433-445 | **按设计单槽**：注释"Busy = the single-slot executor already holds a task"；跨会话互斥 |
| `OutputSubscriptionTable m_outputSubscriptions` | 360 | 表本身按会话键隔离（`kMaxSubscriptionsPerSession=64`、`dropSession` 定向），但键由 `m_resourcesSessionId` 决定 → 间接碰撞 |
| `ToolCallDispatcher mDispatcher`、`DataManager*`、`OpsDriver*` | 328, 331-332 | 共享执行权威（TaskCenter 本就进程级）；非数据损坏，但为 Mission 语义（同一执行权威） |
| `OutputNotificationProjector`、250 ms 合并定时器、`m_outputUnloadCapture`(≤256) | 365-372 | 共享时通知无会话路由 |
| `StdinReader*`、`mApp` | 326, 329 | HTTP 路径为 null，无碰撞 |
| 无 client-info / protocol-version 状态 | — | initialize 忽略请求的 `protocolVersion`（`mcp_server.cpp:814 Q_UNUSED`），固定自报 `2024-11-05`（:813），不存 clientInfo |

**判定（GOAL Autonomy default #2 前半支命中）**：共享不安全 → **每会话一个 `McpServer` 实例**。头文件注释本来就预告了这一点——`mcp_server.h:164-165`："Generated per instance at construction (`stdio-<pid>-<seq>`), so two server instances in one process never collide; a multi-session transport overrides it per connection via setResourcesSessionId()"；`mcp_server.cpp:539-541`："Unique per instance so a second server in the same process never addresses our subscriptions"。

**每会话一实例下仍跨会话持久的状态（进程级，设计使然 = "同一执行权威"）**：`TaskCenter::instance()` 信号接线（每实例各接一条，`Qt::UniqueConnection` 于 DataManager 中继）、`AgentServices::instance()`、`InteractionToolRegistry::instance()`、`WorkflowRunCoordinator::instance()`、`run_history` store path provider、`ProcessingJobAdapter::registerProcessingJobExecutor()`（static 守卫幂等）、workspace sandbox（env + CWD）、文件级 `outputResourceSessionSeq` 原子计数。**内存代价**：每实例为几个 QHash/QTimer + 惰性 agent-session 线程（仅用到才创建）+ 与进程单例的一条信号接线——KB 量级；实例数被 `maxSessions ≤ 64` 封顶。

### 2.3 桥的现有实现要点（改动的落点）

- 会话：`m_sessionId` 单值（`mcp_http_bridge.h:117`）；铸造 `mintSessionId()`（`getentropy`/`rand_s` 32B → 64 hex，熵失败 → 500 拒绝建会话）；校验点 POST 非 initialize / GET SSE / DELETE 三处（缺头 400、未知/终结 404）；initialize 期间：活跃 + 头匹配 → 400；**无头（或头不匹配）→ 替换孤儿会话**（僵尸恢复）。
- 帧：`m_dispatching` 重入守卫 + `m_capturedResponses/Notifications`（dispatch 开始 clear、期间 append、结束消费 `first()`）；请求-id 关联纯靠捕获顺序。
- SSE：单 `m_sseChannel`；`handleGetSse` 第二条流 503；空闲 90 s；积压 4 MiB 丢弃。
- 上限：`Options{maxBodyBytes=8MiB, sseIdleSeconds=90, maxConnections=16, endpointPath=/mcp}`；cpp 匿名 ns `kMaxHeaderBytes=16KiB`、`kRequestIdleSeconds=30`、`kMaxSseBacklogBytes=4MiB`。
- Origin 校验（`mcp_http_bridge.cpp:502-516`）：精确串相等 `http://127.0.0.1:<port>` / `http://localhost:<port>`；**空 Origin 通过**（非浏览器客户端没有 Origin 头）；值比较大小写敏感；不匹配 403。
- keep-alive：`version == "HTTP/1.1" && !Connection: close`（:528-529）；HTTP/1.0 → close；chunked → 400；重复冲突 Content-Length → 400；声明长度外多余字节 → 400。
- DELETE → `endSession()`：`dropResourcesSession()` → 清 id → 断 SSE → `sessionEnded` → 200 `{}`。
- 无任何日志调用输出 Authorization / 令牌（全文 `qDebug` 等命中为 0——`transportRejected` 只携带固定措辞）。

## 3. 既有测试覆盖面（子代理 #1 清点）

### tests/test_mcp_http_bridge.cpp（615 行，Catch2，进程内）
辅助：`ensureApp()` / `waitUntil`（processEvents 泵）/ `httpRequest`（真 QTcpSocket → 127.0.0.1）/ `postRequest`/`simplePost`/`parseJson`。全部用 `listen(0)` 随机回环端口。10 个 TEST_CASE：initialize+tools/list 往返；session 规则（400/404/二次 initialize 400）；DELETE 终结 + `sessionEnded` 信号；SSE 订阅通知（`notifyOutputEvent` 注入）+ 第二条流 503；8 MiB 413；非回环拒绝（`10.0.0.5`、`AnyIPv4`）；传输错误面（404/400/403/431/400 协议版本/chunked/错误 id 回显）；孤儿替换；连接上限 503；overflow 连接 close 回归（#2968）。

### tests/test_mcp_http_entry.cpp（454 行，fork/exec 真二进制）
辅助：`ScratchDir`/`ChildGuard`/`isolateHome`/`launchHttpEntry`（轮询 stdout `{"mcp_http_port":N}`）/ 阻塞 POSIX socket 客户端 / `portReleased`。2 个 TEST_CASE：默认参数全流程（公告→initialize→initialized 202→tools/list→SIGTERM→端口释放→同端口重启）；8 种非法端口记号退出码（`+80`、` 80`、`65536`、`-1`、`0x50`、`80abc`、空、缺参）。

### pi/test/r45_c_http_transport.test.mjs（500 行）与 no_drift（128 行）
r45：真实 `sicnu_geo_rs --mcp-http` 端到端 9 用例（经 `pi/mcp_bridge.ts` 的 HTTP 传输分支）。no_drift：传输实现只能有一份的漂移守卫（4 断言）。

### 未覆盖（本 track 补）
鉴权（零覆盖）；多会话（全单会话）；重复 Authorization / 大小写变体头；非回环 e2e（入口不收地址参）；IPv6 任意地址。

### tests/CMakeLists.txt 注册模式（照抄）
- `test_mcp_http_bridge`：`add_executable(...)` + `set_target_properties(... AUTOMOC ON)` + link `Catch2::Catch2WithMain Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Network qgis_core sicnu_agent …` + include `${CMAKE_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR}/src/app ${CMAKE_BINARY_DIR}` + `sicnu_discover_tests(... TEST_PREFIX "test_mcp_http_bridge::")`（:4541-4587）。
- `test_mcp_http_entry`：`sicnu_add_test(test_mcp_http_entry TEST_PREFIX "test_mcp_http_entry::")` + `SICNU_TEST_APP="$<TARGET_FILE:sicnu_geo_rs>"` + `add_dependencies(... sicnu_geo_rs)`，整体在 `if(NOT WIN32)` 内（:26411-26417）。

## 4. MCP 规范摘录（2025-06-18 Streamable HTTP，粘录）

**Security Warning**（规范原文）：
1. "Servers **MUST** validate the `Origin` header on all incoming connections to prevent DNS rebinding attacks"
2. "When running locally, servers **SHOULD** bind only to localhost (127.0.0.1) rather than all network interfaces (0.0.0.0)"
3. "Servers **SHOULD** implement proper authentication for all connections"
— "Without these protections, attackers could use DNS rebinding to interact with local MCP servers from remote websites."

**Session Management**：
- "The session ID **SHOULD** be globally unique and cryptographically secure (e.g., a securely generated UUID, a JWT, or a cryptographic hash). The session ID **MUST** only contain visible ASCII characters (ranging from 0x21 to 0x7E)."
- 客户端后续请求 MUST 带 `Mcp-Session-Id`；"Servers that require a session ID **SHOULD** respond to requests without an `Mcp-Session-Id` header (other than initialization) with HTTP 400 Bad Request."
- "The server **MAY** terminate the session at any time, after which it **MUST** respond to requests containing that session ID with HTTP 404 Not Found."
- 客户端收到 404 后 MUST 无会话头重新 initialize；不再需要的会话 SHOULD 发 DELETE 终结。
- Multiple Connections: "The server **MUST** send each of its JSON-RPC messages on only one of the connected streams; that is, it **MUST NOT** broadcast the same message across multiple streams."

**Protocol Version Header**：
- "the client **MUST** include the `MCP-Protocol-Version: <protocol-version>` HTTP header on all subsequent requests"；缺失时 server SHOULD 假定 `2025-03-26`；"If the server receives a request with an invalid or unsupported `MCP-Protocol-Version`, it **MUST** respond with `400 Bad Request`."

（既有桥实现与以上逐条对齐；本 track 新增面 = 鉴权、多会话、非回环守卫，规范对鉴权只有 SHOULD 级"proper authentication"，实现取 Bearer + 常量时间比较。）

## 5. 关键既有记录摘录

- **D-7**（outputs-encryption-and-mcp-http-202612）：不改 `mcp_server` 的理由——protected-virtual 发送面 + protected `handleRequest` 就是声明的传输缝；子类捕获帧、进程内驱动；HTTP 模式不调 `start()`；僵尸会话恢复 = 无头 initialize 替换。本 track 完整继承（仍不改 `mcp_server`）。
- **wiring-debts PR_BODY**（入口行为基线）：`--mcp-http <port>` → stdout 一行 `{"mcp_http_port":N}`；`tests/test_mcp_http_entry` 2 cases / 72 assertions；冷启动→公告 703 ms；r45 9/9。
- **phase5 PR_BODY「后续项」**："MCP HTTP 的多会话与鉴权" —— 即本 track。
- **network-boundaries.md**：15 条入口 × 策略 × 上限表 + 进程级层 + opt-in 开关表；本 track 增加第 16 行（MCP HTTP 监听入口，入站方向）。
- **ADR 0217 Decision 5**：loopback transport in front of the existing server; "Authentication and multi-client sessioning remain out of scope on purpose" —— 本 ADR 0222 是其显式后续。
- **local-gate 既有墙**（wiring PR_BODY Gate 5b/5c）：`node` 步挂 `model-runtime-lifecycle` 环境前置（主套件本身 142 pass）；`translations` 步 17 problems；`--skip node,translations` → exit 0。Phase 5 复核并如实记录。
- **存在性断言**（goal-template）：两条命令照抄于 runbook 第 5 步执行。
