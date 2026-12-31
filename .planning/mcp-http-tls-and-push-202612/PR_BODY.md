# feat(mcp): HTTP 传输的进程内 TLS 与通知推送网络化 —— 远程产物通道的闭环

> **未使用 CI，验收全部来自本地命令**（`.planning/mcp-http-tls-and-push-202612/EVIDENCE.md`：每条能力声明 = 本地命令 + 退出码；不读取任何 workflow 运行或 PR 检查状态）。
>
> **诚实申报（gate 5 子句部分未达成）**：真实进程的"产物提交 → `notifications/*` 送达"腿 **not-executed**——MCP 表面上可触达的提交路径（`rs:radiometric_calibration` / `rs:cn_product_import` / `run_workflow`）全部经 Task Center 异步执行，实测在无头 HTTP 模式下派发任务永不完成（平台缺口，属 Task Center/ExecutionPlane，不在本 track Write scope）。r49 真实进程用例改为覆盖全部客户端可达的真实环节（TLS 握手、initialize、tools/list、subscribe/unsubscribe、DELETE、二次 initialize——全部真实执行、未跳过）；通知投递腿由假服务器用例（客户端逻辑）+ C++ 套件（真实 `notifyOutputEvent` 服务端逻辑）双覆盖。其余 gates 全部达成（gate 1：ctest 70/70 + node r45/r47/r48/r49 29/29 + no_drift/resources 16/16；gate 2：tls 9/9；gate 3/4/6/7/8/9/10：见 EVIDENCE）。

MCP Streamable HTTP 传输在 #3017（多会话 + Bearer 鉴权）与 #3024（只读令牌、不重启轮换、每客户端上限与节流、远程 Origin 允许清单）之后，还差两件事——两条 PR 正文共同留下的「后续项」：**传输加密**（令牌与产物在链路上明文，非回环暴露仍需自备反向代理）与**通知推送网络化**（HTTP 会话订阅了 `resources/subscribe` 也收不到 `notifications/*`，只能靠轮询）。本 PR 兑现这两项（ADR 0225），**默认配置的行为逐字不变**：不给新参数时，监听、鉴权、会话与桥接侧行为与 `origin/master` 一致。

## 工作包与交付

| 工作包 | 交付 | 本地证据 |
| --- | --- | --- |
| A 进程内 TLS | `McpHttpTlsServer`（`src/agent/mcp_http_tls.{h,cpp}`，登记于 `src/agent/CMakeLists.txt`）：接入即升级 `QSslSocket`，握手完成才进 accept 队列——明文接入/坏握手/超时（10 s 常量）全部到不了 HTTP 解析层，逐连接 abort、监听不倒；`--mcp-http-tls-cert <pem>` / `--mcp-http-tls-key <pem>`（成对）；私钥文件与令牌同一 owner-only 契约（`mcp_http_tls.cpp` 内置探针逐字镜像令牌规则——auth 核心在另一链接闭包，跨库复用会让 `libsicnu_agent.so` 符号未解析）；过期证书、`QSslSocket::supportsSsl()` 为假 → listen 类型化拒绝；密钥/证书不匹配不做 listen 期预检（Qt 无私钥→公钥比对），由后端逐握手 typed 拒绝、监听不倒；`--mcp-http-allow-plaintext`：非回环明文绑定未给即拒（点名两种解除方式）、给了放行 + 入口 stderr 一句告警 | `ctest -R test_mcp_http_tls`（8 用例）+ `test_mcp_http_entry` +6（数值见 EVIDENCE Phase 1） |
| B 桥接侧 TLS 客户端 | 传输从全局 `fetch` 迁到 `node:http`/`node:https`（内置模块，接口形状不变；`agent: false` 每请求一连接）；`https://` 即 TLS（loopback 规则与 scheme 无关）；`EXP_RS_MCP_HTTP_CA_FILE` 构造期一次读取 + X509 校验——缺失/不可解析 → 类型化 `HTTP_CA_INVALID` 且**零请求发出**，绝不回退系统信任；主机名与链校验常开 | r49 gate-4 四用例 + r45/r47 回归 |
| C 通知推送网络化 | 桥接侧 initialize 后为每个 HTTP 会话开一条同端点 GET SSE 流，无 id 的 JSON-RPC 帧进 `onNotificationFrame`（与 stdio 完全同路）；服务端帧加每会话单调 `id:`（1 起），`Last-Event-ID` 原样接受（**无积压、不补发**——文档写明）；断流 250 ms×2、上限 30 s 退避重连并携带 `Last-Event-ID`；DELETE/404/stop/重新握手 → 关通道且零重连 | r49 gate-5/6 用例 + `test_mcp_http_bridge` 追加事件 id 用例（ADDITION-only） |
| D 矩阵、文档与 ADR | 验收矩阵新行 `mcp_http_tls_push`（`--row` 与 `--preflight --json` 双路径）；ADR 0225；network-boundaries 残差 R4 关闭（被 `--mcp-http-allow-plaintext` 显式残差取代）；headless/README、pi/README、mcp-resources、runbook、ledger | `--row mcp_http_tls_push` **passed（1/1；行报告 node exit=0 pass=9 fail=0 skipped=0）** + `--preflight --json` 含新行（报告 `build-logs/pi-acceptance/rows/mcp_http_tls_push.json`） |

## 默认姿态不变（验证口径）

- `ctest -N -R 'test_mcp_http_bridge|test_mcp_http_auth|test_mcp_http_sessions|test_mcp_http_entry|test_mcp_http_network_posture'` 匹配数 ≥ 基线，运行 100% passed；`tests/test_mcp_http_bridge.cpp` 仅追加用例（既有用例体零改动——`git diff origin/master --stat` 该文件只含新增行）。
- `node --test r45/r47/r48` 失败数 0（r45 的 `https://127.0.0.1:8765` 从 wrong-scheme 拒绝移为接受断言——WP-B 正是这个语义变更，行内注明）；`no_drift`、`resources_subscribe_bridge`、`bridge_parity`、`r43_push_forward`、`scientific_workflow_compiler_11` exit 0。
- `git diff --name-only origin/master -- .github` → 空；`git diff --name-only origin/master -- src` 仅 `src/agent/CMakeLists.txt`、`src/agent/mcp_http_*`、`src/app/main.cpp`。

## 安全要点

- 私钥/证书/CA/令牌文件全部走同一类合同：常规文件、字节上限、POSIX owner-only（Windows 仅存在/大小，ACL 审计如实 not-executed）；任何拒绝消息与日志不含密钥或令牌字节。
- 测试证书一律为测试内即时生成的自签材料（openssl CLI），随临时目录删除、不入库；依赖证书的用例在 openssl 缺失时类型化跳过（`not-executed`，不计为通过）。
- 全部网络测试只连接 loopback（r49 真实进程 e2e 与 C++ 套件均绑定 `127.0.0.1`；非回环守卫用 RFC 5737 TEST-NET 验证、永不绑定；`--mcp-http-allow-plaintext` 成功路径用 `0.0.0.0` 短暂监听 + 令牌，测试自身仍只连 127.0.0.1）。

## 后续项（不在本 PR）

- **OAuth / MCP 规范的 Resource Server 形态**（沿用 #3017/#3024 的登记）。
- **证书的自动轮换**：证书与私钥在 `listen()` 一次性加载，轮换需重启（桥内令牌文件轮换是特例，不外推）。
- **HTTP/2**：ALPN 只通告 `http/1.1`；h2 不支持、不协商。
- **桥接客户端的非回环端点**：`EXP_RS_MCP_HTTP` 仍只接受 loopback（http/https 同规则）；远程 Pi 客户端经 SSH 隧道/端口转发后仍表现为 loopback。
- **`Last-Event-ID` 的可靠补发**：服务端无事件积压，断线期间的事件不重放（头部是簿记而非保证）；可靠补发需要服务端事件缓冲层。

## 审查

三份独立只读审查（基线审计 / 对抗审查 / Standards-Spec）全文在 `.planning/mcp-http-tls-and-push-202612/REVIEW_LOG.md`：**P0 = 0，无任何开放 P1**；对抗审查与 Standards 审查的 P2/P3 发现（SSE 重连双调度抖动、守卫对 IPv4 映射形态的完备性、reaper 收割订阅会话、SSE 404 死会话重试、退避复位时机与 GET 响应头超时、材料读取的尺寸上限、入口告警位置、若干文档漂移）**全部在同一修复批落盘**，修复后全套件重跑全绿（ctest 70/70 + tls 9/9 + node 82/82 + 验收行 1/1），r49 为重连路径新增两个回归用例（非 200 → 恰好一次重连并恢复、404 → 会话重置零重试）。
