# PLAN — mcp-http-network-posture-202612

执行序 = GOAL 的 Execution order（Phase 0..7）；每个工作包 = 失败用例先行（tdd）→ 实现 → 定向测试 → commit + rebase。资源硬约束照 GOAL（-j2、offscreen、targeted ctest -R -j1、单 ctest per tree）。

## 落点图（写侧全部在既有文件内；不新增源文件 → 不触发 CMake 登记行）

| 工作包 | 文件 | 内容 |
| --- | --- | --- |
| A | `mcp_http_auth.{h,cpp}`、`mcp_http_limits.h`、`tests/test_mcp_http_auth.cpp` | `Scope{Full,ReadOnly}`、多行令牌文件解析（≤64 行、每行 `<token>` / `<token> <scope>`、行内可见 ASCII）、令牌表（token→scope）、`authenticate(presented)->{ok,scope}`、`kReadOnlyTools`、`kReadOnlyToolErrorCode=-32001` |
| B | `mcp_http_auth.{h,cpp}`、`mcp_http_bridge.{h,cpp}`、`main.cpp`、`tests/test_mcp_http_network_posture.cpp` | 文件指纹（mtime+size）+ `maybeRecheck(peer, now)`（每来源 1/s）、重读失败沿用旧内容 + 无令牌字节告警、宽限 `--mcp-http-token-grace`（默认 300 s，0=无）、撤销令牌 grace 期满 → 401 |
| C | `mcp_http_auth.{h,cpp}`、`mcp_http_bridge.{h,cpp}`、`main.cpp`、`mcp_http_limits.h`、同上测试 | `--mcp-http-max-sessions-per-client`（默认=总会话上限）、Session 记录 peerAddress、每来源连接槽 `kMaxConnectionsPerClient=8`、槽满/总满 → 503+`Retry-After: 1`、401 节流（0,100,200,400,800,1600,2000…上限 2000 ms，注入时钟，QTimer 延迟应答，成功即清零） |
| D | `mcp_http_bridge.{h,cpp}`、`main.cpp`、同上测试 | `--mcp-http-allowed-origin`（可重复；入口校验 scheme://host[:port] 形状、非回环+令牌才接受）、桥内：清单配置后 Origin 精确字节匹配（RFC 6454 序列化）、允许 → `Access-Control-Allow-Origin` + `Vary: Origin`（SSE 头同样）、清单外 → 403、OPTIONS 预检 204（允许时，先于鉴权；永不发 `Access-Control-Allow-Credentials`）、无清单 → 既有回环形状逐字不变 |
| E | `pi/test/r48_http_network_posture_e2e.test.mjs`（新）、`scripts/pi_p4_acceptance.py`、runbook、ledger | 真进程 e2e（r47 模式；二进制缺失类型化跳过）：轮换+宽限、只读作用域、每客户端上限、Origin/CORS、矩阵行 `mcp_http_network_posture`（runner= `_node_bridge_runner`，负例 `embedded-hostile`）、runbook 行、台账小节 |
| F | `docs/adr/0223-…`（新）、`network-boundaries.md`、`docs/agent/mcp-resources.md`、`docs/headless/README.md`、`pi/README.md`、local-gate | ADR、入口行 16 更新 + 残差表、三份使用说明（`mcp-http-allowed-origin` ≥1 命中 each）、`bash scripts/local-gate.sh --fast` |
| 7 | 子代理 #1/#2/#3 只读复核 | 基线审计、对抗审查、Standards/Spec 审查 → REVIEW_LOG.md；修复 → rebase → push → PR |

## 默认姿态不变式的验证锚点

既有 42 用例（bridge 16 / auth 9 / sessions 6 / entry 11）+ r45 9 用例 + r47 6 用例 + no_drift 4 断言零改动通过；`test_mcp_http_bridge.cpp` 的 diff 只含新增用例。
