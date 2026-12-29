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

## D-9 提交分组与 D-6 的终结

- **D-6 终结**：#3002 于 2026-12-29T02:28:39Z 合入（本 track WP C 落笔之后、rebase 之前）。`main.cpp` 不再被开放 PR 持有；D-6 预置的"不相交 → 直接落笔 + PR_BODY 声明偏离"已无需启用偏离条款——落笔时 #3002 仍开放但 hunk 零相交（已核验），最终以 rebase 吸收。PR_BODY 不再需要"偏离声明"，改为如实记录时序。
- **提交分组**：GOAL runbook 第 3 步要求"每个工作包完成后 commit 一次"。WP A（鉴权门）与 WP B（会话表）在 `mcp_http_bridge.{h,cpp}` 的同一批函数内交错，`tests/CMakeLists.txt` 同时承载 A 与 B 的注册块；非交互式环境无法按 hunk 暂存（`git add -p` 不可用），按文件拆分会产生不可构建的中间提交。**取舍：以可构建单元分组**——`c5e19aad9d`（WP A/B/C 的 C++ 与测试）、`8bbb3a6450`（WP D）。每个提交独立可构建、测试全绿。
- 依据：GOAL runbook 第 3 步的字面偏离，记录于 EVIDENCE "Rebase #1"。

## Phase 6 审查修复裁定（子代理 #2 对抗审查、#3 Standards/Spec 审查；全文见 REVIEW_LOG）

## D-10 服务端第二个令牌来源：`SICNU_MCP_HTTP_TOKEN`（审查 #3 Spec-1，P2）

- **问题**：Mission "令牌来自运行时指定文件或环境变量"、Autonomy #2 "与环境变量两种来源"、#5 "从文件或环境变量读取"三处明文；首版只有文件来源。
- **裁定**：入口读 `SICNU_MCP_HTTP_TOKEN`，经 `McpHttpBridge::Options::token`（内存令牌）注入；桥在 `listen()` 用 `McpHttpAuth::installToken` 施加**与文件相同的字节契约**（≥ 16 字节、全部为可见 ASCII `0x21..0x7E`——空白/CR/LF/NUL/非 ASCII 一律拒绝，令牌因此永远无法伪造或破坏头部）。文件与 env **互斥**：两者同给、变量设置了但为空、`--mcp-http-token-file ""` 均为 pre-QGIS 用法错误（绝不悄悄变成"无鉴权"——与审查 #2 F4 同一原则）。env 来源更弱（`/proc/<pid>/environ` 同用户可读），为无法配置 0600 文件的部署保留，ADR §4 与 network-boundaries 章节写明。
- **字节契约收紧的附带理由**：审查 #2 F2 证明 Pi 桥把含内部换行的令牌交给 `fetch()` 会抛出带完整 `Bearer <secret>` 的 `TypeError`；服务端与客户端同时收紧为可见 ASCII 后该路径在源头关闭。`McpHttpAuth::setToken` 随之私有化（审查 #3 S4：无生产调用者的公开 API），公开面只剩 `loadFromFile` / `installToken` / `enabled` / `tokenMatches` / `parseBearer`。
- **诊断包核对**：`src/app/diagnostics_bundle.cpp` 不转储环境变量；其 `redactText` 的 `bearer-token` 与 `secret-assignment` 规则覆盖 `Authorization: Bearer …` 与 `…TOKEN=` 两种形状——`test_mcp_http_bridge` 新增用例以金丝雀实证（门禁 2 的"诊断包"子句）。

## D-11 跨会话重叠请求：延迟处理，不再中止连接（审查 #3 Spec-2，P2）

- **事实**：`src/processing/framework/tool_call_dispatcher.cpp:545` 在等待任务时 `QCoreApplication::processEvents( ExcludeUserInputEvents, 50 )`——A 会话的长工具调用期间，B 会话的 readyRead 会被投递进 `processBuffer`；基线的重入守卫直接 `abort()` B 的连接（B 得不到任何 HTTP 响应）。多会话下这是真实的跨会话干扰。
- **裁定**：`m_dispatching` 为真时把连接标记为 `deferred`（字节留在其缓冲区），dispatch 结束后经**排队**的 `flushDeferred()`（`QueuedConnection`，`m_flushScheduled` 去重）逐个再走 `processBuffer`。要点：(a) 刷新不在 dispatch 的栈帧内进行；(b) `flushDeferred` 若在嵌套 dispatch 内被重入则直接返回，由该 dispatch 结束时重新调度；(c) 遍历连接快照并在每个元素前复核成员资格（响应可能同步删连接）；(d) 异常退出路径同样调度。既有测试无一依赖中止行为（grep "reentrant" 零命中）。基线单会话姿态下同一连接的流水线字节也走此路径——由"中止"变为"随后应答"，属修正。
- **测试**：`test_mcp_http_sessions` 新增用例以字符串式 `SIGNAL(responseFrame(QByteArray))` 连接桥内私有实例，在 A 的 dispatch **内部**写入 B 的请求并泵事件，断言 B 的连接未被断开且随后收到完整 200。

## D-12 `listen()` 的不变性与 API 收敛（审查 #2 F1 P2、#3 Spec-3 P3、S4、S5）

- **F1**：基线顺序在 "already listening" 拒绝之前就重置并重载 `m_auth`——活跃的非回环监听器在被再次 `listen()` 时可能失去令牌（文件被轮换脚本删/chmod）或被热替换。**新顺序**：容量校验 → `isListening` 拒绝 → 令牌载入**局部变量** → 非回环守卫 → bind → **成功后才**提交 `m_auth` 并启动单调时钟与回收器。任何拒绝路径零副作用。测试：删除令牌文件后再次 `listen()` → "already listening" 且门仍以原令牌强制。
- **S4**：删除 `listen(const QString&)` 重载；`listen( quint16 port = 0, QString *error = nullptr )` 解析 `Options::host`——绑定地址只剩一种表示，入口设置 `httpOptions.host`。
- **S5**：空闲记账改用 `QElapsedTimer`（墙钟跳变不会提前回收或永不回收）。

## D-13 首个会话实例的输出中继（审查 #2 F3，P2）

- **事实**：`McpHttpBridge` 构造期即 `activateTransport()`，而 `wireOutputNotifications()` 在没有 DataManager 时早退（`mcp_server.cpp:2237-2238`）——**基线就从未给 HTTP 传输接上 DataManager 驱动的输出通知**（既有 SSE 测试直接调 `notifyOutputEvent`，绕过了中继）。多会话下这变成会话 1 与会话 2..N 的能力不对称。
- **裁定**：`setServerSetup` 末尾对主实例重跑 `activateTransport()`（`wireOutputNotifications` 为纯 `UniqueConnection`，幂等）。这是对基线既有缺陷的修正，也是默认姿态在 wire 层面**唯一**的可观察变化：首个会话现在会收到本应存在的 `notifications/resources/updated`。门禁 5 的既有测试全部零改动通过。

## D-14 保留项：GET/DELETE 携带过期 id 且无活跃会话 → 400（审查 #3 Spec-4，P3）

- 基线判定 `m_sessionId.isEmpty() || !pendingHasSession → 400`；POST 路径对同样的请求答 404。为满足 Mission "默认配置下行为逐字一致"原样保留（含多会话下同一过期 id 因其他会话是否存在而答 400/404 的不一致）。规范 MUST 的 404 针对"已终结的 id"——该判定属既有偏差，改动会破坏逐字一致；记为 justified，后续如需对齐规范应在单独的 track 里三处同改。

## D-15 新文件的真实注册位置（审查 #3 S1，P3）

- GOAL 预设新文件注册到 `src/agent/CMakeLists.txt`，实测桥 TU 并不在那里编译：宿主是 `src/app/CMakeLists.txt:327-329`（`rs_app_shell_core` OBJECT 目标，`mcp_server.cpp` 同列），测试侧经 `test_fixture_app_shell`（`tests/CMakeLists.txt`）内联。三处均只追加本 track 的行。GOAL 基于此偏差在 Write scope 之外，但属同一"注册行"性质的改动，如实声明于 PR_BODY。

## D-16 记为 justified、不改动的审查项

- **S2 Windows 不注册 `test_mcp_http_auth`**：权限矩阵是套件核心且 POSIX-only；Windows 分支（存在/大小）本就标 `not-executed`（D-2），盲开未编译验证的平台测试风险大于收益。
- **S6 重复代码**：`writeTokenFile` 与 HTTP 辅助在两个测试文件各一份（仓库测试文件自包含的既有惯例；`tests/support/` 不在 Write scope）；TS 里 `Authorization` 展开两处（DELETE 不带 Content-Type/Accept 是 r45 桩断言的既有 wire 形状，共用 `httpJsonHeaders` 会改变它）。
- **S5 Windows ANSI 路径 API**：非 ASCII 路径在 Windows 失败属 `not-executed` 平台的已知限制，记录不改（Qt-free 核心不做无法验证的平台重写）；预处理器缩进已改为列首。
- **Spec-8 `server()` 直接注入的宿主在孤儿替换后得到未接线实例**：入口已改用钩子；该路径只有桥自身测试使用且头文件写明 fail-closed。
- **F5 无每客户端会话上限**：N 个崩溃的已鉴权客户端会占满表直至回收（≤ idleTimeout）；D-7 的设计后果，多会话需显式开启，记入 PR 后续项。
- **F6 非回环加固项**（pre-auth 连接槽 DoS、401 无节流）：属"开启网络访问"姿态的加固，记入 PR 后续项与 network-boundaries 章节。
- **测试面变化**：原"非回环 + 令牌可绑"用例真实绑定 `0.0.0.0`——在共享宿主上短暂暴露监听面，违背 GOAL "测试只在回环上活动"的精神；改为 RFC 5737/3849 文档地址（守卫放行后 bind 因地址非本机失败，消息可区分），全程不绑定任何可达地址。
