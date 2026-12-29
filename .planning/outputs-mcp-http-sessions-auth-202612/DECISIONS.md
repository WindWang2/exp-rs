# DECISIONS — outputs-mcp-http-sessions-auth-202612

全 track 未aded（autonomy=full）：每条列"选项 / 取舍 / 依据"。编号 D-1 起，Phase 内追加。

## D-1 多会话模型：每会话一个 `McpServer` 实例（不共享）

- **选项**：(a) 全部会话共享一个 `HttpServer`（`McpServer` 子类）实例；(b) 每会话一个实例。
- **取舍**：**(b)**。BASELINE §2.2 的碰撞清单：`m_initialized` 单布尔（B 会话生来"已握手"）、`m_resourcesSessionId` 单槽（订阅键互抢）、`m_cancelledRequestTasks`/`m_cancelledRequestPipelines` 按裸 rpc id 键控（A 的 cancel 会命中 B 的任务）、agent-session 单槽执行器按实例互斥。`mcp_server.h:164-165` 注释自证多实例是预期形态。**内存代价**：每实例几个 QHash/QTimer + 惰性线程（仅 agent-session 工具被调用才创建）+ 与进程单例的一条信号接线，KB 量级，实例数 ≤ `maxSessions ≤ 64`。
- **实例生命周期（Phase 2 实测后修订：每会话全新实例，终结即销毁，无回收池）**：桥的构造函数仍预创建**主实例**（`server()` 语义不变、指针永不悬空）；每个会话取一个实例——首个会话用主实例，之后的会话**各建全新实例**；会话终结（DELETE / 空闲回收 / 替换）时 `dropResourcesSession`、断 SSE，非主实例 `deleteLater()`，主实例转为休眠（不再被 dispatch，仅为保持 `server()` 有效）。**不做回收复用的依据**：`mcp_server.cpp:1471/1497` 把 `rpc id → taskId / pipelineId` 写入 `m_cancelledRequestTasks/Pipelines`，仅在对应 `notifications/cancelled` 到达时移除（:880-881），且 `m_initialized` 置位后无复位 API（`McpServer` 对本 track 只读）——复用实例会让**前一个客户端的 cancel id 残留命中后一个客户端的任务**（跨会话干扰）。全新实例使内存只随**并发**会话数增长（≤ `maxSessions`），而非随历史上建立的会话数增长；代价是每次 initialize 构造/析构一个 `McpServer`（若干单例信号接线，毫秒级）。新建实例的依赖注入经 `setServerSetup(std::function<void(McpServer*)>)` 钩子（main.cpp 以同一钩子注入 `setDataManager`+`setAgentOpsDriver`；钩子在设置时立即作用于主实例）；钩子未设而需要新实例时不接 DataManager（与 stdio 未接线一致，fail-closed）。默认 `maxSessions=1` 下首个会话仍用主实例，wire 行为与基线逐字一致（实例复用语义的变化——孤儿替换后换新实例——只影响进程内状态，不影响任何可观察的 HTTP 行为，且消除了基线固有的 cancel 表残留）。
- 依据：GOAL Autonomy default #2；子代理 #1 审计（BASELINE §2.2）；`mcp_server.cpp` 取消表生命周期实测。

## D-2 令牌来源与令牌文件约定

- **两种来源（GOAL Phase 0 第 6 步）**：
  - **服务端**：`--mcp-http-token-file <path>`（唯一入口；不接受命令行明文令牌——Autonomy default #5）。
  - **客户端（pi 桥接）**：`EXP_RS_MCP_HTTP_TOKEN_FILE` 环境变量指向同一形态的令牌文件；客户端读文件、发 `Authorization: Bearer <token>`。
- **文件合法性（Qt-free `McpHttpAuth::loadFromFile`）**：必须是**常规文件**（非目录/ fifo / 设备）；大小 ≤ 4096 字节；内容去掉**一个**结尾换行（`\n` 或 `\r\n`）后为令牌本体；内部含任何空白字符 → 拒绝；令牌 < 16 字节 → 拒绝；**POSIX 权限：属主之外（group/other）任何位（rwx）非 0 → 拒绝**（默认 umask 022 建出的 0644 会被拒——这是有意的，强制 chmod 600）；错误消息含路径与原因、**绝不含令牌内容**。Windows：只校验存在 + 非空 + ≤ 4096（ACL 检查 not-executed，见 EVIDENCE）。
- **最小长度 16 字节**：64 hex（`openssl rand -hex 32`）为推荐形态；16 是可配置性（人类可管理的密语）与熵下限的折中。
- **热加载：不做**。令牌在 `listen()` 时载入一次；换令牌 = 重启进程。会话建立后不重读文件。
- 依据：GOAL Autonomy defaults #2/#5；Phase 0 第 6 步。

## D-3 鉴权行为契约

- **头**：`Authorization: Bearer <token>`；scheme 大小写不敏感（`bearer`/`BEARER` 合法，RFC 7235 语义）；scheme 后 1*SP；**重复 Authorization 头 → 401**（与冲突 Content-Length 同类的走私形状，不做"取第一个"）。
- **失败统一 401** + `WWW-Authenticate: Bearer`，JSON-RPC error body 固定措辞（不区分"缺头/格式错/令牌错"）；响应 `Connection: close`；无会话细节泄漏（鉴权先于会话查找，401 与 404 不会互相揭示）。≤ 10 ms 天然满足（比较是 O(len) 异或循环）。
- **常量时间比较**：自写按字节异或累加（`diff |= a[i] ^ b[i]` 循环 `max(len_a,len_b)` 次，长度差混入 `diff`）——单一直线路径，与"首个不同字节的位置"无关；不用 `QMessageAuthenticationCode`（Qt-free 目标 + 无密钥派生需求）；**不自创加密原语**（比较不是加密）。
- **校验顺序**：Origin（既有 403）→ 鉴权（新 401）→ MCP-Protocol-Version → 会话/方法路由。默认（无令牌来源）下鉴权检查整体短路，逐字保持现有顺序与状态码。
- 依据：GOAL Autonomy defaults #4/#7；Completion gate 1/2。

## D-4 绑定守卫与默认姿态

- **合法组合**：默认（只给端口）= `127.0.0.1` + 无鉴权 + `maxSessions=1`（与现状逐字一致）；`--mcp-http-host 127.0.0.1` 显式回环 = 同上；`--mcp-http-host <非回环 IP>` **必须**同时给出 `--mcp-http-token-file`。
- **拒绝（启动期、stderr 给所缺项、退出非零）**：非回环 + 无令牌来源；`0.0.0.0` / `::`（wildcard 即非回环，`QHostAddress::isLoopback()==false`，无别名通道）；主机名一律拒绝——**不做解析**（"解析到回环的主机名"攻击形状因不存在解析步骤而消除；错误消息明示只收 IP 字面量）；`--mcp-http-max-sessions` 非 1..64；令牌文件非法。
- **守卫落点**：`McpHttpBridge::listen(const QHostAddress&, quint16, QString*)` 单点强制（API 层，无旁路绑定路径——继承 ADR 0217 的"refuse in the API itself"原则）；main.cpp 把解析出的地址/选项传给桥，listen 失败 → stderr + `EXIT_FAILURE`。
- **空闲回收的默认姿态裁定**：GOAL Autonomy default #4 说"单会话空闲超时默认 30 分钟"，Mission 又要求默认行为"逐字一致"（今天单会话永不因空闲终结，僵尸由无头 initialize 替换兜底）。**取舍：`idleTimeoutMs` 字段默认 30 分钟，回收器仅在 `maxSessions > 1` 时启用**——字段默认值按 GOAL，默认运行姿态按 Mission（单会话今天不被回收，多会话显式开启后才生效）。两条文本各自的落点在 DECISIONS 与 ADR 写明。
- 依据：Mission；GOAL Autonomy defaults #1/#2/#4。

## D-5 命名 / 常量 / 测试分布

- `McpHttpAuth`（`src/agent/mcp_http_auth.{h,cpp}`，Qt-free：`std::string` + `<sys/stat.h>`/`_stat`；不用 Qt 类型）；`mcp_http_limits.h`（Qt-free inline constexpr）：`kMaxSessionsDefault=1`、`kMaxSessionsCeiling=64`、`kSessionIdleTimeoutMs=30*60*1000`、`kMaxBodyBytes=8MiB`（Options 默认改引此常量）、`kMaxHeaderBytes=16KiB`（从 bridge cpp 匿名 ns 迁入，SSE 积压/请求空闲两常量**不迁**——GOAL 点名的四类之外，避免无谓 churn）、`kMinTokenBytes=16`、`kMaxTokenFileBytes=4096`。
- `McpHttpBridge::Options` 新增：`host`（默认 `"127.0.0.1"`，`listen(port)` 便利重载用它）、`tokenSource`（文件路径；空 = 无鉴权）、`maxSessions`（默认 1）、`idleTimeoutMs`（默认 30 min）。
- CTest：`test_mcp_http_auth`（纯 Catch2 单元）、`test_mcp_http_sessions`（进程内，复用 bridge 测试的辅助模式）。鉴权 e2e（401/200）加进 `test_mcp_http_bridge`；绑定守卫 e2e 加进 `test_mcp_http_entry`（真二进制 fork/exec）。
- SSE 第二条流的 503 消息保持既有字符串（"single-client transport: a stream is already open"）——多会话下语义按"每会话一条流"理解，字符串不改以保逐字回归。
- 依据：GOAL Autonomy default #3；"Surgical Changes"。

## D-6 开放 PR #3002 与 `src/app/main.cpp` 的落笔时序

- **事实**：Phase 0 实测开放 PR 仅 #3002（#3015 已合入）；#3002 恰 100 文件，与本 Write scope 实际重叠 = `src/app/main.cpp`、`src/cli/main_cli.cpp`（+只读的 `mcp_server.cpp`）；GOAL 预猜的 `cli_commands.cpp`、`src/agent/CMakeLists.txt`、`tests/CMakeLists.txt` 均不在清单内。CLI 从未暴露 mcp 旗标 → `main_cli.cpp` 无需动。
- **规则应用（Phase 1 期间完成 hunk 级核验，裁定提前）**：`gh api repos/WindWang2/exp-rs/pulls/3002/files` 取得 `src/app/main.cpp` 的完整 patch —— **恰 3 个 hunk，全部落在 include 块（行 43–100：`processing/gdal/gdal_dataset_wrapper.h`→`data/raster/…` 等 3 条 include 路径重写）**。本 track 的 WP C 目标区（参数块 ~174–208、MCP HTTP 分支 ~441–479）与之**文本零相交、语义零关联**（include 路径重构 vs 参数解析/接线）。按本决策预置的裁定规则：不相交 → **直接落笔**，PR_BODY 顶部声明该偏离及上述依据；此后每个 rebase 点仍复查 #3002 状态（若其合入则 rebase 吸收）。
- 依据：GOAL Phase 0 第 3 步；Autonomy default #6（范围外发现进 EVIDENCE/PR_BODY）。

## D-7 上限拒绝的形状

- `maxSessions` 到顶时的 initialize → **503** Service Unavailable + JSON-RPC -32000 "session capacity reached"（与既有连接上限 503 同形）；`Connection: close`。多会话下**无头 initialize 在满员时一律 503**（不做"替换最旧"——选牺牲品会造成跨客户端干扰；单会话默认值保留今天的孤儿替换语义）。
- 空闲回收：周期清扫定时器（`listen()` 成功后启动、`close()` 停止；周期 = `idleTimeoutMs / 4`，夹在 [50 ms, 60 s]——默认 30 min ⇒ 60 s），`now - lastActivity > idleTimeoutMs` 的会话按 DELETE 同路径终结（先 drop 订阅、断 SSE、发 `sessionEnded`）；每个带活跃会话 id 的已鉴权请求（POST/GET/DELETE 同等）刷新 `lastActivity`；**正在 dispatch 的会话不被回收**（工具处理器可能跑嵌套事件循环，否则回收器会在其中途终结会话——`Session::dispatching` 标记）。回收日志措辞不携带会话 id。
- 依据：GOAL Autonomy defaults #2/#4；对抗审查关注点"会话表被撑满"（鉴权在会话建立之前，错误令牌永远进不了会话表）。

## D-8 ADR 编号

- Phase 0 复核：worktree（= origin/master `dec0e3d243`）`ls docs/adr` 最高 `0221-atomic-journal-graceful-recovery.md` → 本 track ADR = **`docs/adr/0222-mcp-http-sessions-and-auth.md`**（与 GOAL 预写编号一致，无需改号）。
- 依据：GOAL Phase 0 第 7 步 / Autonomy default #3。
