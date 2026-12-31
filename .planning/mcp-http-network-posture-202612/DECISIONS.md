# DECISIONS — mcp-http-network-posture-202612

全 track unattended（autonomy=full）：每条列"选项 / 取舍 / 依据"。编号 D-1 起，Phase 内追加。

## D-1 基线漂移与编号确认（Phase 0）

- **事实**：`origin/master` 自 GOAL 捕获（`8ef6a2daa`）推进到 **`08653f39d8`**——GOAL 预记的开放 PR #3019 已合入（12 提交，全为测试/门禁/planning）；开放 PR 变为 #3020–#3023，与本 Write scope 的交集仅剩 `.gitignore`、`tests/CMakeLists.txt` 的共享行（各自只动自己的行）。
- **裁定**：worktree 以 `08653f39d8` 为基点（更新、且使 `tests/CMakeLists.txt` 的 #3019 冲突源消失）；`ls docs/adr` 最高号仍为 **0222** → ADR 文件名维持 GOAL 预写的 `0223-mcp-http-scopes-rotation-origins.md`；无 PR 覆盖本 Mission ≥ 50%，不触发停止条款。
- 依据：GOAL Phase 0 第 1/3/7 步；漂移表与 PR 表见 BASELINE.md §1/§2。

## D-2 Origin 允许清单的门禁分层：入口级"非回环 + 令牌"，桥级"令牌"

- **选项**：(a) 桥的 `listen()` 一并强制"清单非空 ⇔ 非回环 + 令牌"；(b) 入口参数层强制 GOAL 规则，桥层只强制"清单非空 ⇔ 令牌来源"。
- **取舍**：**(b)**。理由：GOAL 的"仅当绑定非回环地址且给出令牌来源时才被接受"是**入口参数**的启动期规则（main.cpp 在解析期就知道 host 字面量），completion gate 5 的拒绝用例也是入口级（回环 + 无令牌 + 清单 → 启动拒 + stderr 原因）。而桥的 wire 级 CORS 行为（ACAO/Vary/403/预检）需要真实监听验证，但本 track 硬规则"测试只连 loopback、不绑定任何可达地址"（#3017 D-16 先例）排除了绑定非回环地址的可能性；Linux 的 `127.0.0.0/8` 全段可绑定且仅本机可达，Qt `isLoopback()` 对全段为 true——若桥也强制"非回环"，则 wire 级 CORS 测试无任何合法落点，gate 5 的响应头断言将沦为 not-executed。桥级保留"清单 ⇔ 令牌"（无鉴权的 CORS 清单是无意义配置）→ 测试以 **127.0.0.2 连接、127.0.0.1 绑定 + 令牌 + 清单** 驱动全部 wire 断言，全程不暴露监听面。桥级 API 的放宽面仅对进程内宿主可见（CLI 契约仍被入口强制收口），且回环 + 令牌 + 清单本身是合法部署（本机浏览器客户端）。
- 依据：GOAL Autonomy defaults #2/#5；Completion gate 4/5；#3017 DECISIONS D-16（测试不绑定可达地址）；BASELINE §4（现状 Origin 检查先于鉴权、405 形状）。

## D-3 pre-auth 槽按来源限额的形状与 gate-4 句子的映射

- **选项**：(a) 每来源硬上限 = `maxConnections`（16）——每来源记账但不减少单一来源可占用的槽；(b) 每来源上限 = `kMaxConnectionsPerClient = 8`（16 的一半），超限与总溢出一律 503 + `Retry-After: 1` + close；(c) 只加 `Retry-After` 不限额。
- **取舍**：**(b)**。单一来源（未鉴权攻击者）在 (a)/(c) 下仍可占满全部 16 槽达 30 s——正是 F3 点名的 DoS 面；(b) 使单一来源最多占 8 槽，另 8 槽恒留给其它来源。两种拒绝（来源超限 / 总表满）统一 503 + `Retry-After: 1` + 既有 -32000 消息形状（总表满的既有用例断言 503 与消息文本，追加响应头不触碰其断言面）。**gate 4 第三句的映射**：字面"槽被同一来源占满时另一来源得到 503 与 Retry-After"在 (b) 下由两个用例共同兑现——来源超限者的下一个连接得到 503+RA（"槽[对该来源]满"），满表（8+8 两来源）后的第三来源得到 503+RA（"另一来源"）；单一来源独占满表在 (b) 下按设计不可达（这就是加固本身）。该解释已在 REVIEW_LOG 交给子代理 #2 复核。
- 依据：GOAL Mission F3、Work package C、Completion gate 4；BASELINE §4。

## D-4 401 节流的序列、时钟与等待机制

- **序列**：同一来源连续鉴权失败第 n 次（n 从 1 起）的应答延迟 = `min(2000, 100 · 2^(n-2))`（n=1 → 0 ms，n=2 → 100，…，n=7+ → 2000）——单调不减、上限 2000 ms，与 gate 4 断言逐字对齐；成功鉴权即清零该来源计数；n=1 立即应答 → 默认姿态与单次失败的 wire 行为逐字不变。
- **时钟**：延迟**计算**用注入的 `nowMs`（桥传 `m_clock.elapsed()`，单测传假值）——gate 4 的"假时钟断言"落在 Qt-free 节流核（`mcp_http_auth`）的单测上；**等待**用 `QTimer::singleShot(delay, socket, …)` 排队应答（不阻塞事件循环——同步 sleep 会把 DoS 放大为全服务器停摆；攻击者被延迟时，其它来源不受影响）。回调以 `m_connections.contains(connection)` 卫护（连接可能已断开销毁，#3017 close() 同款模式）。
- **状态界**：每来源计数表上限 1024 条，超限淘汰最旧（TCP 握手使 IPv4 伪造来源不可行；代理后端我们不解析 `X-Forwarded-For`，永远以 `socket->peerAddress()` 为准——伪造面留待子代理 #2 复核）。
- 依据：GOAL Autonomy defaults #2/#4、Completion gate 4；BASELINE §4（现状无节流）。

## D-5 只读越权错误码 = `-32003`（复核 #1 后由 -32001 修订）

- **选项**：复用 -32000（transport 杂项）/ -32002（MCP 惯例的 "Server not initialized"，`mcp_server.cpp:781` 已占）/ -32001 / -32003。
- **初裁（已修正）**：`-32001`——Phase 0 的 grep 只覆盖了 `mcp_server.cpp` 与 `mcp_http_bridge.cpp`，漏掉 `src/agent/mcp_resources.cpp` 的 9 处 "resource missing" 类型化错误，它们经 `McpServer::sendError(id, read.errorCode)`（mcp_server.cpp:2034）直达 MCP 线上——只读令牌的 resources/read 未命中与被拒的 tools/call 将同码不可分（仅消息可辨）。
- **复核 #1（P2-F1）后修订**：新常量 `kReadOnlyToolErrorCode = -32003`（`mcp_http_limits.h`；全仓 0 占用）。-32000 已承载 401/容量/溢出语义；-32002 是既有语义；-32001 归 mcp_resources。消息含工具名/方法名与 `read-only` 字样；带 id 的请求 → JSON-RPC 错误响应（HTTP 200 + 协议层错误，会话不断开）；通知（无 id）→ 静默丢弃（规范：通知不产生响应）。
- 依据：GOAL Autonomy default #2、Work package A；复核 #1 F1；BASELINE §4（修正后的错误码占用表）。

## D-6 轮换检测与宽限的形状

- **检测**：指纹 = (mtime, size)（stat，Qt-free）；检查由请求到达触发、**每来源至多 1 次/秒**（来源 → 上次检查时刻的小表；指纹变化才真正重读）——不引入后台定时器，重读全程在单线程事件循环内同步完成（读 ≤ 4 KiB + 解析 ≤ 64 行，微秒级），期间其它请求按既有 deferred 机制排队 → "重读期间并发请求无一失败"。
- **重读失败**（文件被截断/替换为非法内容/权限变宽）：沿用上一次合法令牌表 + `transportRejected` 告警（措辞不含令牌字节——与既有拒绝消息同一纪律）；下次请求再触发检查。
- **宽限**：重读后从表中消失的令牌移入撤销区（撤销时刻 + `graceMs`）；`graceMs` 来自 `--mcp-http-token-grace`（默认 300 s，0 = 立即失效）；撤销令牌在期内通过（按其原作用域）、期外 → 统一 401（不区分"从未见过/已过期"——与 401 不可区分失败原因的既定纪律一致）。新令牌当次请求即生效。内存来源（`SICNU_MCP_HTTP_TOKEN` / `Options::token`）无文件指纹，永不轮换（语义 = 进程生命周期令牌，#3017 逐字保留）。
- **入口参数**：digits-only（同 port/max-sessions 纪律），0..86400（>24 h 的宽限视为配置错误，typed 拒绝；上限为防呆非安全边界，DECISIONS 如实记录）。
- 依据：GOAL Mission F2、Autonomy defaults #1/#2/#4、Completion gate 3；BASELINE §4（现状 listen() 一次性读）。

## D-7 不新增源文件 → CMake 登记条款不触发

- **事实**：全部改动落在既有 `mcp_http_auth.{h,cpp}`（作用域/轮换/节流核）、`mcp_http_bridge.{h,cpp}`（解析与分派）、`mcp_http_limits.h`（常量）、`main.cpp`（参数段）。节流核与令牌表放 `mcp_http_auth`（Qt-free 鉴权核心，GOAL Skills 行的既定分层）而非新文件。
- **裁定**：不动 `src/agent/CMakeLists.txt`（GOAL 的"新增一个源文件时"条款不触发）；app 侧 TU 宿主实为 `src/app/CMakeLists.txt:328-332`（#3017 D-15 同款事实，无需变化）；`tests/CMakeLists.txt` 仅追加 `test_mcp_http_network_posture` 注册块（照 `test_mcp_http_sessions` 块形状，AUTOMOC ON，POSIX 门 + `sicnu_discover_tests TEST_PREFIX "test_mcp_http_network_posture::"`）。
- 依据：GOAL Write scope；#3017 DECISIONS D-15；BASELINE §4。

## D-8 验收矩阵行的落点（Phase 0 预研）

- `probe_host` 增加一条二进制探测 `sicnu_geo_rs`（`_first_executable([build_dir / "sicnu_geo_rs"])`）；`partial_row_check_definitions()` 新增 `mcp_http_network_posture` 行（runner = `_node_bridge_runner(["pi/test/r48_http_network_posture_e2e.test.mjs"], [用例名])`，负例 = `embedded-hostile` 空证据过滤器——node-test 已被 `run_harness_negative_experiment` 原生支持）；`preflight_rows.rows()` yield 该行（verdict 记录值 + `missing` 由二进制探测实时计算）。`--row mcp_http_network_posture` 与 `--preflight --json` 两条路径由此同时可用。
- 依据：GOAL Completion gate 6/7、Work package E；BASELINE §7（脚本结构盘点）。

## D-9 单行文件的回落语义（WP A 实现期裁定）

- **事实**：既有测试钉死了单行文件的两类拒绝措辞——`"fifteen bytes!!"`（15 B，含空格）→ `minimum token length`；`"abcdef ghijkl mnop"`（18 B，含空格）→ `whitespace`。两例同为"带空格的单行"，按 token/scope 拆分后一个败在长度、一个败在关键字，**任何单一解析顺序都无法同时命中旧措辞**。
- **裁定**：单行文件先按行文法严格解析 `<token> [full|read-only]`——**成功** → 安装该令牌与作用域（`token read-only` 单行由此合法）；**任何失败** → 整体回落 `installToken(整文件)`，旧拒绝措辞逐字保留（可接受的输入集不缩小，旧语义零漂移）。多行文件逐行走行文法；空行报 `contains an empty line (interior whitespace)`（兼容既有 `token\n\n` → `whitespace` 断言）。行内检查顺序：token 字节契约**先于** scope 关键字（`short-but-fine` → 长度错误优先）。
- 依据：GOAL Autonomy default #1"单行文件语义逐字不变"；既有 `test_mcp_http_auth` 全部 9 用例零改动通过（实测）。

## D-10 只读令牌的通知处置：静默丢弃（202），生命周期不受影响

- **事实**：`m_initialized` 由 `initialize` 请求本身置位（`mcp_server.cpp:816`）；`notifications/initialized` 只打日志（:886）；`notifications/cancelled` 写取消表（写状态）。MCP 规范禁止应答通知。
- **裁定**：只读会话中，清单外**通知**静默丢弃（202 无响应体 + 一条 `transportRejected` 备注）；清单外**请求**（带 id）→ HTTP 200 + JSON-RPC `kReadOnlyToolErrorCode`（id 回显）。丢弃 `notifications/initialized` 不影响任何后续请求（初始化门在 `-32002` 检查里放行 `notifications/*` 且 `m_initialized` 由 initialize 置位）；丢弃 `notifications/cancelled` 是有意 fail-closed（取消是写操作，只读客户端无任务可取消）。
- 依据：GOAL Autonomy default #2；MCP 规范（通知不产生响应）；BASELINE §3（工具/方法依据）。

## D-11 每客户端会话上限：0 哨兵 = 跟随总会话上限（默认姿态零改动）

- **选项**：(a) Options 默认 `= maxSessions` 值拷贝（入口未传旗标时随全局）；(b) `0` 哨兵 = "跟随全局"，显式 `1..64` 才启用按来源检查。
- **取舍**：**(b)**。默认 `0` 下**跳过**按来源检查（全局容量检查保持原位置与原消息 `session capacity reached`——默认姿态逐字）；显式设置后，同一来源超限时 503 `session capacity reached for this origin`。若采用 (a)，默认下每来源检查与全局检查重复触发，语义等同但消息路径多一条，且 `Options` 拷贝时机引入耦合。
- **来源键**：`Session.peerAddress` 在 initialize 时由连接的 `socket->peerAddress().toString()` 记录；`0.0.0.0`/`::` 通配绑定时 peer 仍是各客户端的源地址，键不受绑定价影响。测试用 `127.0.0.1` vs `127.0.0.2` 模拟两个来源（Linux 全 127/8 本机可达，无暴露面）。
- 依据：GOAL Autonomy default #1（默认等于会话总上限）；Completion gate 4。

## D-12 节流的实现形状：排队 401，绝不阻塞事件循环

- **事实**：桥是单线程事件循环（工具处理器可能跑嵌套循环）。同步 sleep 会让被节流的攻击者把**整个服务器**拖住——节流本身成为 DoS 放大器。
- **裁定**：`McpHttpThrottle`（Qt-free，注入时钟，序列 0/100/200/400/800/1600/2000/2000…，上限 `kAuthThrottleMaxMs = 2000`）在鉴权失败时计算延迟；延迟 > 0 的 401 经 `QTimer::singleShot(delay, socket, …)` 排队应答（上下文绑定 socket → 连接死亡自动取消；回调内 `m_connections.contains` 卫护悬垂）。第一次失败延迟 0 → 与 #3017 wire 行为逐字相同。节流状态以 socket peer 地址为键（不解析 `X-Forwarded-For`；TCP 握手使源地址伪造不可行）；状态表 > 1024 来源时先淘汰空闲 > 60 s 的条目，仍超则清空（清空只是让节流序列重启，永不把合法用户永久锁在门外——对抗审查 #2 的"节流反噬"关注点）。
- 依据：GOAL Autonomy default #2（注入时钟、上限 2 秒）、Completion gate 4；BASELINE §4。

## D-13 WP-D 的门禁分层复核与 wire 落点（补充 D-2）

- 入口级（`main.cpp`）：旗标值校验（可见 ASCII、`scheme://host[:port]` 形状、无 path/query/userinfo/通配/非法端口、IPv6 须方括号）+ "非回环 host + 令牌来源"才接受（回环 + 无令牌 → gate 5 的启动拒绝；回环 + 令牌 → 同样拒绝——旗标面向远程客户端）。
- 桥级（`listen()`）：清单非空 ⇔ 令牌来源（无鉴权的 CORS 清单拒绝）。
- wire 级：清单配置后 Origin 按 **RFC 6454 序列化结果的精确字节比较**（大小写敏感、尾斜杠不匹配、缺省端口不折叠、`null` 不匹配）；匹配 → `Access-Control-Allow-Origin: <该 Origin>` + `Vary: Origin`（POST/GET-SSE/DELETE 响应统一追加）；不匹配 → 既有 403 形状（无 ACAO）；OPTIONS 预检仅在**清单已配置**时于鉴权**之前**应答（浏览器预检不带凭据），204 + Allow-Methods/Headers/Max-Age；**任何响应都不含 `Access-Control-Allow-Credentials`**。无清单时全部路径与 #3017 逐字相同（含 OPTIONS 405）。
- 依据：GOAL Autonomy defaults #1/#2、Completion gate 5；MCP 规范 Security Warning（BASELINE §5）。
