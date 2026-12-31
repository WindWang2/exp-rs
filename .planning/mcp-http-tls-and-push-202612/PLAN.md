# PLAN — mcp-http-tls-and-push-202612

执行序 = GOAL Execution order。每 Phase 完成即 commit + `git fetch origin && git rebase origin/master`（runbook 第 3 步）。

## Phase 0 — 基线（本轮）
- [x] fetch / PR / ADR 编号 / 规范摘录 / 现状盘点（独立审计 #1 完成）
- [x] GOAL.md / BASELINE.md / DECISIONS.md / EVIDENCE.md / PLAN.md 落盘
- [ ] .gitignore 白名单 + 首次 commit

## Phase 1 — 工作包 A：进程内 TLS
1. `mcp_http_limits.h`：`kTlsHandshakeTimeoutMs = 10000`、`kTlsMaxFileBytes = 1 MiB`（D-2）。
2. `src/agent/mcp_http_tls.{h,cpp}` 新建：`McpHttpTlsServer : QTcpServer`——`setConfiguration(cert, key, QSsl::TlsV1_2OrLater, ALPN http/1.1)`；`incomingConnection` → `QSslSocket::setSocketDescriptor` + `startServerEncryption`；`encrypted()` → `addPendingConnection`；`errorOccurred`/`sslErrors`/超时定时器 → `abort()+deleteLater()`（D-3）。
3. `McpHttpBridge::Options` + `listen()`：`tlsCertPath/tlsKeyPath/allowPlaintextNonLoopback`；证书加载、过期检查、私钥权限（复用 `McpHttpAuth` 文件权限校验）、`QSslSocket::supportsSsl()` 检查、非回环明文守卫（D-5）。
4. `src/app/main.cpp`：三参数解析 + 成对检查 + allow-plaintext 的 stderr 告警（D-5）。
5. `src/agent/CMakeLists.txt` 登记（D-4）；`tests/CMakeLists.txt` 注册 `test_mcp_http_tls`。
6. `tests/test_mcp_http_tls.cpp`（≥6 用例，openssl 即时自签材料）：握手成功回环往返、明文接入被断（无 HTTP 响应）、握手超时（10 s 常量注入缩短为可测值→用例 ≤10 s）、过期证书拒绝、权限过宽私钥拒绝、默认姿态不变（无 TLS 参数行为与 master 一致）、非回环明文守卫（127.0.0.2 绑定拒绝/allow-plaintext 放行）。
7. 扩展 `tests/test_mcp_http_entry.cpp`（gate 3 的三条入口用例：TLS 起服、非回环明文拒/放行+告警——stderr 原文断言）。
8. `ctest -R 'test_mcp_http_tls' -j1` + gate 1 家族回归。

## Phase 2 — 工作包 B：桥接侧 TLS 客户端
1. `parseHttpEndpoint`：接受 `https:`（仍 loopback-only）。
2. `httpRequest` 包装（`node:http`/`node:https`）：`ca`/`rejectUnauthorized`/重定向视为错误/abort 映射；替换 3 个 fetch 调用点。
3. `EXP_RS_MCP_HTTP_CA_FILE`：构造期读取 + 类型化失败（缺失/不可解析）。
4. `pi/test/r49_http_tls_push.test.mjs` 前半：假 https 服务器（node 自签）——正确 CA 成功、CA 缺失类型化失败且零请求、错误 CA 失败（证无系统信任回退）、stdio 路径回归。
5. `node --test r45/r47/r48` 回归。

## Phase 3 — 工作包 C：通知推送网络化
1. 服务端：`writeSseEvent` 加 `id:`；`handleGetSse` 接受 `Last-Event-ID`（记录、不重放）；`test_mcp_http_bridge` 追加会话隔离用例（gate 6，D-10）。
2. 客户端：SSE GET 通道 + 帧解析 → `onNotificationFrame`；退避重连（250ms/×2/30s cap）+ `Last-Event-ID`；DELETE/stop/404 关闭。
3. r49 后半：假服务器推送/重连/Last-Event-ID/会话隔离/DELETE 关闭 + 真实进程 e2e（D-9：TLS + subscribe + io:product 触发 + 通知到 Pi）。
4. `node --test` 全目标回归。

## Phase 4 — 工作包 D + 认证
- 验收矩阵新行 `mcp_http_tls_push`（`scripts/pi_p4_acceptance.py`）。
- ADR 0225；`network-boundaries.md`（R4 关闭、入口行 16 更新、新残差 `--mcp-http-allow-plaintext`）；`docs/headless/README.md`、`docs/agent/mcp-resources.md`、`pi/README.md`、runbook/ledger 两份。
- 全部 gate 命令重跑；`bash scripts/local-gate.sh --fast`。

## Phase 5 — 交叉复核
- 子代理 #2（对抗审查清单）、#3（Standards/Spec + gate 核验）→ REVIEW_LOG.md；#1 已用于 Phase 0（名额 3 用满）。

## Phase 6 — 修复 + Rebase + PR
- P2/P3 修复；存在性断言；rebase；push；`gh pr create`（runbook 第 7 步逐字）。
