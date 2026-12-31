# DECISIONS — mcp-http-tls-and-push-202612

全 track unattended（autonomy=full）：每条列"选项 / 取舍 / 依据"。编号 D-1 起，Phase 内追加。

## D-1 基线漂移与 ADR 编号（Phase 0）

- **事实**：`origin/master` 自 GOAL 捕获（`8610e22ff`）推进到 **`f4ac91982`**（10 提交，全为已合入 PR 的 master 线；仅 `tests/CMakeLists.txt` 他人行与 `src/app`/`src/python` 修复，与本 Write scope 无重叠——见 BASELINE §1）。开放 PR 0 条（BASELINE §2），无 Mission 覆盖。
- **裁定**：worktree 以 `f4ac91982` 为基点；`ls docs/adr` 最高号仍为 **0223**，0224 由同批 track 03 预占（GOAL 固定条款）→ 本 track ADR 文件名维持 **`0225-mcp-http-tls-and-push.md`**。
- 依据：GOAL Phase 0 第 1/3/7 步。

## D-2 证书与私钥约定（Phase 0 第 6 步，GOAL Autonomy defaults #1/#2 细化）

- **修订（Phase 1 实现期）**：私钥权限校验最初复用 `McpHttpAuth::checkSecretFile`（GOAL Write scope 的"仅复用其密钥文件的权限校验"）——实跑链接失败：`libsicnu_agent.so` 必须自包含，而 mcp_http_auth.cpp 编译进 app shell 与测试 fixture，不在 sicnu_agent_core 的链接闭包里；把 auth 核心再编一份进 .so 又违反仓库的 one-TU-one-symbol 纪律（`src/app/CMakeLists.txt` 明文注释禁止第二副本）。**裁定**：`mcp_http_tls.cpp` 内置同义探针 `tlsSecretFileContractOk`（POSIX owner-only + 常规文件 + 字节上限，拒绝措辞与 auth 探针逐字一致；Windows 同 auth 的存在/大小语义），`mcp_http_auth.{h,cpp}` 完全恢复 master 原样（diff 面更小、纪律不破）。

- **格式**：证书与私钥均为 **PEM 文件**（`QSslCertificate::fromPath`/`QSslKey` 的 PEM 解码；文件 ≤ 1 MiB 防误指——目录或巨型文件是配置错误的类型化拒绝）。
- **成对**：`--mcp-http-tls-cert` 与 `--mcp-http-tls-key` 必须同时给出；只给其一 → 入口参数期即拒绝并**指出所缺项**（与现有 usage-error 纪律一致：`sicnu_geo_rs: --mcp-http-tls-key is required when --mcp-http-tls-cert is given` 反之亦然）。
- **私钥文件权限**：与令牌文件同一规则（POSIX 属主外零权限；组/他人任一位置位即拒；Windows 仅查存在/大小，ACL 审计 not-executed——照 `McpHttpAuth::loadFromFile` 的既有语义，复用其校验函数，不重写规则）。
- **证书有效期**：`QSslCertificate::expiryDate()` 早于启动时刻（`listen()` 时）→ 类型化拒绝启动；不过期即接受（对"尚有 X 天到期"不做告警——YAGNI，Autonomy default #2 只写过期拒绝）。
- **修订（Phase 1 实现期）**："启动期校验证书与私钥匹配"不可实现——Qt 不提供 `QSslKey::toPublicKey`，而 `QSslKey::operator==` 拿公钥 DER 与私钥 DER 比对（恒不等，实测编译通过但运行必拒）。**裁定**：不设启动期匹配检查；不匹配的密钥对由 TLS 后端在每次握手上拒绝（失败即断、逐连接可观察），行为与 Autonomy default #2 的失败面一致。
- **TLS 版本下限**：`QSsl::TlsV1_2OrLater`；常量 `kTlsProtocolMinVersion` 放 `mcp_http_limits.h`（GOAL Autonomy default #1 指定常量落点）。
- **握手超时**：10 s 常量 `kTlsHandshakeTimeoutMs` 同放 `mcp_http_limits.h`；超时 → 立即 abort 该连接（不关监听）。
- **ALPN**：`QSslConfiguration::setAllowedNextProtocols({"http/1.1"})`——通告但不要求（明文 HTTP/1.1 路径不受影响；HTTP/2 列为范围外）。
- 依据：GOAL Phase 0 第 6 步、Autonomy defaults #1/#2/#3。

## D-3 TLS 监听的实现形状：`McpHttpTlsServer : QTcpServer`（incomingConnection 升级）

- **选项**：(a) 用 Qt 的 `QSslServer`（Qt6 有该类）；(b) `QTcpServer` 子类 + `incomingConnection(qintptr)` 手工升级（`QSslSocket::setSocketDescriptor` + `startServerEncryption`，握手完成才 `addPendingConnection`）。
- **取舍**：**(b)**。理由：(a) 的握手失败/超时语义与信号形状随 Qt 小版本差异较大，且"接入即升级、握手成功才算 new connection"的桥侧不变式需要显式控制；(b) 是 Qt 文档化模式（secure fortune server 示例族），行为完全确定：握手未完成前 `nextPendingConnection()` 永不返回该 socket → 明文接入、坏握手、超时**全部到不了桥的 HTTP 解析层**（失败即断，无 HTTP 响应——gate 3 第一句的直接实现）。桥的 `m_listener` 保持 `QTcpServer*`，TLS 模式下实例化为 `McpHttpTlsServer`；TLS 关闭时实例化路径与今天逐字节相同（默认姿态不变）。
- **握手失败的资源纪律**：升级失败/超时的 socket 自行 `abort()+deleteLater()`，不进 `m_connections`（不占连接表、不触发 503 记账）；`encrypted()` 后 `addPendingConnection` → 既有 `onNewConnection` 无改动。
- 依据：GOAL Work package A（"接入即升级为 QSslSocket，握手超时、失败即断"）、Autonomy default #3（类名/文件名）、BASELINE §4(d)。

## D-4 新 TU 的 CMake 登记落点：`src/agent/CMakeLists.txt`（sicnu_agent_core）

- **事实**：GOAL Write scope 写"`src/agent/CMakeLists.txt` 的登记行"；实际运行时宿主是 `src/app/CMakeLists.txt` 的 `rs_app_shell_core`（BASELINE §8）——但 gate 8 限定 `git diff -- src` 只能含 `src/agent/mcp_http_*`、`src/agent/CMakeLists.txt`、`src/app/main.cpp`，**`src/app/CMakeLists.txt` 不可改**。
- **选项**：(a) 把 `mcp_http_tls.cpp` 登记进 `sicnu_agent_core`（`src/agent/CMakeLists.txt`）；(b) 改 `src/app/CMakeLists.txt`（violate gate 8）。
- **取舍**：**(a)**。`sicnu_agent_core` 已连 `Qt6::Network`；其对象并入 `sicnu_agent`（SHARED，默认可见性），可执行与全部相关测试目标都连 `sicnu_agent` → `McpHttpTlsServer` 符号在运行时与测试两个链接闭包里均可解析。`mcp_http_bridge.cpp`（`rs_app_shell_core`）引用该符号属跨库引用，与今天 main.cpp 引用 `sicnu_agent` 内 `McpServer`/driver 符号同一拓扑。首次构建后以 `nm -D` 抽查导出确认（EVIDENCE Phase 1）。
- 依据：GOAL Write scope 的字面落点 + gate 8 的白名单；BASELINE §4(d)/§8。

## D-5 明文非回环守卫的分层：桥 `listen()` 裁决，入口 stderr 告警

- **裁决规则**（桥 `listen()` 内，令牌守卫之后）：`!address.isLoopback() && !tlsEnabled && !options.allowPlaintextNonLoopback` → 类型化拒绝，措辞给出**两种解除方式**（给出 `--mcp-http-tls-cert/--mcp-http-tls-key` 启用 TLS，或显式传 `--mcp-http-allow-plaintext`）——gate 3 第二句逐字实现。`allowPlaintextNonLoopback=true` 时放行，并 `emit transportRejected("plaintext transport on a non-loopback bind (--mcp-http-allow-plaintext); credentials and payloads are visible on the wire")`。
- **修订（Phase 1 实测后）——守卫只作用在"真实可绑定"的地址上**：初版对一切非回环地址先行明文守卫，实测撞上既有 `test_mcp_http_bridge` 用例钉死的 ADR 0222 行为（"TEST-NET + 令牌 → 放行到 OS bind → `listen failed`"，且 gate 1 禁改既有用例体）。**裁定**：守卫条件改为 `bindWouldExpose(address)`——通配地址（AnyIPv4/AnyIPv6/Any）恒真；具体地址 = 本机已配置接口地址（`QNetworkInterface::allAddresses()`）才真；未配置的非本机地址（TEST-NET）保持历史 OS bind 拒绝，逐字不变。真实部署的可绑定 LAN 地址仍被拒（含两种解除方式措辞），gate 3 的三条演示全部落在可绑定地址上。**残差**：`net.ipv4.ip_nonlocal_bind=1` 的宿主上未配置地址可绑定——该形态绕过明文守卫（令牌守卫仍先行），作为 allow-plaintext 残差的邻接事实记入 EVIDENCE。
- **stderr 告警的书写者**：入口 `main.cpp`。理由：`transportRejected` 的现有接线只在 listen 失败时把最后一条拷进 `bindError` 打印，成功启动不打印任何 rejection；告警必须出现在**成功启动路径**的 stderr 上（gate 3 第三句）→ 入口在 `listen()` 前以同样条件自检并 `std::fputs` 一句告警。桥内 rejection 保留（进程内宿主可观察），入口告警面向 CLI。两层措辞一致。
- **顺序**：令牌守卫（既有）与明文守卫独立成立——非回环需要"令牌"与"（TLS 或显式允许明文）"两者。
- 依据：GOAL Mission、Autonomy default #2、Completion gate 3；BASELINE §4（入口 transportRejected 接线只覆盖失败路径）。

## D-6 桥接侧客户端：传输迁移到 `node:http`/`node:https`，接口形状不变

- **事实**：全局 `fetch` 无法在运行时注入自定义 CA（undici 的 dispatcher 需引第三方依赖，Autonomy default #7 禁止）→ Autonomy default #2 预案命中：传输改 `node:http`/`node:https`（BASELINE §4(a)）。
- **取舍**：
  - `parseHttpEndpoint` 接受 `http:` 与 `https:`（`https://` 前缀即 TLS——Autonomy default #1）；**两种 scheme 都保持 loopback-only**——非回环端点仍被拒（理由见 D-8）。
  - POST/DELETE/通知 POST 走一个小型 `httpRequest` 包装（`http.request`/`https.request`，`ca`、`rejectUnauthorized: true`、`servername` 由 URL host 提供 → 主机名校验由 TLS 层原生强制），返回 `{status, headers, text}`；`redirect: "error"` 的既有不变式以"跟随 3xx 视为传输错误"显式实现（node 默认不跟随重定向，等价成立，测试钉住）。
  - `EXP_RS_MCP_HTTP_CA_FILE`：构造时一次性读取（与令牌同一纪律）；文件缺失/不可解析 → `httpConfigError`（typed `HTTP_ENDPOINT_INVALID` 同类，构造后每个请求都失败，**不回退系统信任**）；未设 → https 用系统信任栈（node 默认），http 不读。
  - 帧响应语义（202/状态码/头）不变；`AbortSignal`/超时映射到 `req.destroy()`，`outcome.timedOut` 语义保留。
- 依据：GOAL Work package B、Autonomy defaults #1/#2/#7、Completion gate 4；BASELINE §4(a)。

## D-7 SSE 推送客户端与 `Last-Event-ID`

- **服务端**：`writeSseEvent` 帧前加 `id: <N>`（每会话计数器，Session 持有，从 1 单调递增）；`handleGetSse` 读取 `Last-Event-ID` 头：存在即接受并**按会话记录**（可见于 transportRejected 计数类日志的口径之外——不打印值，防伪造值刷日志），**不重放**——BASELINE §4(b) 证实无缓存可重放，Autonomy default #2 指定"只原样回传、文档写明不保证补发"。
- **客户端**（`pi/mcp_bridge.ts`）：HTTP 会话 initialize 成功后打开一条 GET SSE（同端点、`Accept: text/event-stream`、会话头、令牌头）；解析 `id:`/`event:`/`data:` 帧；**无 id 的 JSON-RPC 帧（通知）→ `onNotificationFrame`**（与 stdio 同一派发路径，BASELINE §4(c)）；带 id 的帧（本构建服务端不发——既无 server→client 请求）计数忽略。断线按指数退避重连（250 ms 起、倍增、30 s 上限——Autonomy default #1），重连带 `Last-Event-ID: <最后收到的 id>`（没收到过 id 就不带）；会话 DELETE / stop() / 404 → 关闭通道且不再重连。响应流上的非 200 → 停通道（stderr 一句），不打断 POST 路径。
- **修订（Phase 5 审查后，终版行为）**：非 200 的终版实现是**退避重连**（除非会话已终结：DELETE/stop 后、或 404 会话不存在）——与 stdio 断流语义一致，比初稿"停通道"更符合 MCP GET 流语义；上句"停通道"为记录滞后（审查 #3 S-F7），以本条与代码注释为准。重连调度**单一化**：pending-timer 去重 + in-flight GET 守卫，杜绝非 200 分支与 `close` 事件的双重调度（审查 #3 S-F2）。
- **Pi 侧行为不变**：shell 的 push/fallback 轮询选择只看 `serverCapabilities` 与事件到达——桥把通知送达后，`resources_subscribe_bridge.test.mjs` 钉住的 shell 合同自然成立，shell 零改动。
- 依据：GOAL Work package C、Autonomy defaults #1/#2、Completion gates 5/6；MCP 规范摘录（BASELINE §5）。

## D-8 桥接客户端保持 loopback-only（`https://` 不放开非回环）

- **选项**：(a) `https://` 允许任意 host（配合 CA 固定 + 主机名校验，安全性成立）；(b) 两种 scheme 都保持 loopback 白名单。
- **取舍**：**(b)**。理由：(i) 上一 track 已把"Pi 桥客户端 loopback 限制"显式登记为范围外（`.planning/mcp-http-network-posture-202612/EVIDENCE.md` OUT_OF_SCOPE 节）；本 GOAL 的 gate 4 四条断言全部可在 loopback 上完成，未要求非回环客户端；(ii) 服务器侧测试硬规则"只连 loopback"（GOAL envelope）使非回环客户端路径在本 track 内不可验证；(iii) 远程 Pi 客户端经 SSH 隧道/端口转发后仍表现为 loopback——部署路径不断。放开非回环留作后续项（PR_BODY「后续项」登记）。
- 依据：Autonomy default #1（只说"https:// 前缀选择 TLS"）、GOAL Read-only/Tests 纪律、#3024 EVIDENCE 先例。

## D-9 r49 真实进程端到端的资源更新触发：`io:product` 导入

- **事实**：真实进程里 `notifications/resources/*` 只能经 `McpServer::notifyOutputEvent` 产生（`mcp_server.cpp:2158`），其触发源是 `DataManager::assetAdded/Changed`（`wireOutputNotifications`，行 2235+）；MCP 表面能触到 `registerSource` → `assetAdded` 的唯一低成本路径是 `io:product`（`src/agent/spatial_tools/io_tools.cpp:139`，产品导入工具，导入即经产品导入管线注册资产）。算法执行路径（OutputCommitter）参数面大、执行慢，不适合 ≤180 s 的 e2e。
- **修订（Phase 3 实测后，最终裁定）**：`exp-rs://outputs/recent` 不可订阅（mcp-resources 既有限制）；`io:product` 是只读描述器（不注册资产）；唯一客户端可达的提交路径（`rs:radiometric_calibration` / `rs:cn_product_import` / `run_workflow`）全部经 Task Center 异步执行，且实测在无头 HTTP 模式下**永不完成**（平台缺口，Task Center/ExecutionPlane 不在本 track Write scope）。**最终裁定**：真实进程用例覆盖全部客户端可达的真实环节（TLS 握手 / initialize / tools/list / subscribe / unsubscribe / DELETE / 二次 initialize——全部真实执行未跳过）；"产物提交 → 通知"腿 not-executed，依据 Autonomy default #5 的诚实纪律记入 EVIDENCE 与 PR_BODY（同 gate 2 的未达成申报先例），不虚报。订阅先于触发的顺序由 C++ 套件的真实 `notifyOutputEvent` 路径与 r49 假服务器用例共同钉住。
- **取舍**：r49 真实进程用例：TLS 起服务 → 桥经 `https://` + CA 初始化 → `resources/subscribe`（`exp-rs://outputs/recent`）→ `tools/call io:product`（导入测试自置的小样本文件，workspace 沙箱内）→ 断言 SSE/TLS 通道送达 `notifications/resources/*` → 主动断 SSE 验证退避重连 → DELETE 后通道关闭（后续连接被拒/无事件）。若 `io:product` 的导入语义在实测中不产出 outputs 记录（`findRecordByAssetId` 未命中），备选：`spatial:workspace_*` 写族或经 workspace 服务的导入工具——实现期实测后择一，不满足则以 gate 5 的诚实措辞记录（不虚报）。
- 依据：GOAL Completion gate 5、Autonomy default #4；BASELINE §4(b)(c)。

## D-10 会话隔离用例的落点（gate 6）

- **取舍**：C++ 扩展（`test_mcp_http_bridge.cpp` 追加用例，不改既有用例体）+ r49 假服务器用例双覆盖：两个并发会话各自开 SSE、各自触发本会话 server 的通知，断言"对方通道的字节流不含本会话的 uri"。服务端既有路由（`onServerNotification` 按 server 实例定位，BASELINE §4(b)）是该保证的机制，用例把它钉住。
- 依据：GOAL Completion gate 6（"用例断言在 C 或 r49 中"）。

## D-11 r45 既有用例的两处改动与 gate-1 ADDITION-only 之 letter 偏离（审查 #3 S-F1 补记）

- **事实**：GOAL 的 Tests 条款写"既有用例体未被改写（diff 只含新增）"并把 `pi/test/` 下的许可文件只列为 `r49*`；`pi/test/r45_c_http_transport.test.mjs`（−2/+13）是 Write scope 字面之外唯一的既有文件改动，含两处：(a) **WP-B 语义**——`https://127.0.0.1:8765` 从 wrong-scheme 拒绝断言移为 https 接受断言（ADR 0225 §5 已记录）；(b) **WP-C 语义**——fake-server 的 method log 期望从 `["POST /mcp","DELETE /mcp"]` 改为 `["POST /mcp","GET /mcp","DELETE /mcp"]`（桥现在为每个 HTTP 会话开 GET SSE 流，旧期望必然失配）。审查 #3 指出 (b) 未记录、ledger "仅按 WP-B 语义"措辞不准。
- **裁定**：改动保留、偏离如实申报。理由：r45 的严格桩是 WP-B/WP-C 之前的线行为快照，而这两处 wire 行为变化**正是**本 track 的交付本身；不改 r45 则套件永久红（虚报"没破坏"）。两处改动均为期望值随交付语义同步，非放宽断言；C++ 侧既有用例体仍严格 ADDITION-only（gate-1 对 `tests/test_mcp_http_*.cpp` 的 letter 保持满足）。ledger 措辞改为"两处"。
- 依据：Autonomy default #5（诚实申报先例）、审查 #3 S-F1。
