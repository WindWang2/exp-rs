# PLAN — outputs-mcp-http-sessions-auth-202612

执行序 = GOAL 的 phase 0→7。本文件记录每个工作包的落点与验证命令；证据进 EVIDENCE.md。

## WP A（Phase 1）鉴权核心

| 落点 | 内容 |
| --- | --- |
| `src/agent/mcp_http_limits.h`（新） | `kMaxSessionsDefault=1`、`kMaxSessionsCeiling=64`、`kSessionIdleTimeoutMs=30*60*1000`、`kMaxBodyBytes=8MiB`、`kMaxHeaderBytes=16KiB`（自 bridge 迁入）、`kMinTokenBytes=16`、`kMaxTokenFileBytes=4096` |
| `src/agent/mcp_http_auth.{h,cpp}`（新） | `McpHttpAuth`：`loadFromFile`（常规文件/≤4KiB/属主外零权限/去结尾换行/≥16B/无内部空白，错误含路径不含令牌）、`setToken`、`enabled()`、`tokenMatches`（常量时间异或累加单路径）、`parseBearer`（scheme 大小写不敏感、1*SP、重复头由桥判） |
| `src/agent/CMakeLists.txt` | 只追加以上三文件的注册行 |
| `tests/test_mcp_http_auth.cpp`（新）+ `tests/CMakeLists.txt` 注册 | 正确/错误令牌；等长不同内容 = false；前缀/超长/短尾 = false；比较与位置无关（计时分布 + 单路径实现说明）；文件权限矩阵（600/644/660/666、目录、fifo、>4KiB、空、短、内部空白、结尾 \n/\r\n 容忍）；parseBearer 矩阵；错误消息不含金丝雀令牌 |
| `src/agent/mcp_http_bridge.{h,cpp}`（WP A 只做接线面） | `Options` 增 `host/tokenSource/maxSessions/idleTimeoutMs`；成员 `McpHttpAuth m_auth`；`listen()` 载入令牌 + 组合校验（非回环⇒令牌，D-4）；`processBuffer` 头解析后插鉴权检查（Origin 后）：重复 Authorization/parseBearer/tokenMatches → 401 + `WWW-Authenticate: Bearer` + close |

验证：`QT_QPA_PLATFORM=offscreen ctest -R test_mcp_http_auth -j1` → 100%；`ctest -R test_mcp_http_bridge -j1` 回归 → 100%。

## WP B（Phase 2）多会话

| 落点 | 内容 |
| --- | --- |
| `mcp_http_bridge.{h,cpp}` | `struct Session{id, server, sseChannel, lastActivityMs, dispatching}` + `QHash<QString,Session*>` + `setServerSetup` 钩子（设置时作用于主实例，之后每个新实例）+ `wireServer`；**每会话全新 `HttpServer` 实例、终结即销毁（无回收池——D-1 修订：取消表残留会跨客户端误杀任务）**；帧路由按发射实例（dispatch 期只捕获当前 dispatching 实例的帧，其余会话实例的通知走其自身 SSE）；DELETE/替换/回收按会话定向；清扫定时器 = clamp(idleTimeoutMs/4, 50ms, 60s)，仅 `maxSessions>1` 启用（D-4）；dispatch 中的会话不回收；满员 initialize → 503（D-7）；SSE 按会话一通道；默认姿态控制流逐字保留（含 GET/DELETE 在无活跃会话时带过期头仍 400 的既有判定） |
| `tests/test_mcp_http_sessions.cpp`（新）+ 注册 | 两会话交错互不串扰（含订阅通知路由 A/B 定向）；满员 503 + 释放后可建；空闲回收（小超时）；DELETE 隔离；错误令牌不占会话表；每会话一条 SSE、第二条 503 |

验证：`ctest -R test_mcp_http_sessions -j1` → 100%；`ctest -R test_mcp_http_bridge -j1` → 100%（默认姿态回归）。

## WP C（Phase 3）绑定守卫与入口接线（排在最后；#3002 时序见 D-6）

| 落点 | 内容 |
| --- | --- |
| `src/app/main.cpp` | 参数块加 `--mcp-http-host/--mcp-http-token-file/--mcp-http-max-sessions`（数字/字面量校验风格随既有端口解析）；MCP HTTP 分支改用 `Options` + `setServerSetup` 钩子注入两依赖；listen 失败 stderr + EXIT_FAILURE（既有形状） |
| `tests/test_mcp_http_entry.cpp` | 新 case：非回环+无令牌拒绝（`10.0.0.5`、`0.0.0.0`、`::`——IPv6 主机不可用时条件跳过）；`localhost` 主机名拒绝；max-sessions 越界拒绝；显式 127.0.0.1 无令牌照常工作；令牌文件 + 401/200 e2e；默认参数回归由既有 case 承担 |
| `tests/test_mcp_http_bridge.cpp` | 鉴权 e2e 补充 case（401 矩阵、金丝雀不出现、非回环+令牌可绑 AnyIPv4/AnyIPv6（v6 条件跳过）） |

验证：`ctest -R test_mcp_http_entry -j1` → 100%；gate 4/5 达成。

## WP D（Phase 4）桥接客户端、文档、ADR

| 落点 | 内容 |
| --- | --- |
| `pi/mcp_bridge.ts` | `EXP_RS_MCP_HTTP_TOKEN_FILE` 读取 + 校验（存在/非空），HTTP 请求带 `Authorization: Bearer <token>`；stdio 路径零改动 |
| `pi/exp-rs-spatial.ts` | 仅 HTTP 分支透传（如 r45 同款接法） |
| `pi/test/r47_http_auth.test.mjs`（新） | 真二进制 + 令牌文件：带令牌成功、错令牌 401、无文件 typed 报错；stdio 路径不受影响 |
| `pi/README.md` | HTTP 传输一节增令牌说明 |
| `docs/security/network-boundaries.md` | 入口表加第 16 行（MCP HTTP 监听：默认回环 / 非回环⇒Bearer 令牌 / 上限）+ "Known residuals" 增明文 HTTP 无 TLS 条目 |
| `docs/agent/mcp-resources.md`、`docs/headless/README.md` | `--mcp-http-host/token-file/max-sessions`、多会话、令牌约定 |
| `docs/adr/0222-mcp-http-sessions-and-auth.md`（新） | 默认姿态、开启条件、不含 TLS 边界、D-1/D-4 的取舍 |

验证：`node --test pi/test/r45_c_http_transport.test.mjs pi/test/r47_http_auth.test.mjs` → 0；`node --test pi/test/no_drift.test.mjs` → 0。

## Phase 5 收口

全量 targeted ctest 四家族 + node 三件套 + 存在性断言两条 + `bash scripts/local-gate.sh --fast`（既有墙如实记录；必要时 `--skip translations` 复跑——GOAL gate 8 条款）。

## Phase 6 交叉复核

子代理 #2 对抗审查（题目单见 GOAL）；子代理 #3 Standards/Spec 审查；#1 已于 Phase 0 完成。全部只读；结论入 REVIEW_LOG.md。

## Phase 7 修复 + Rebase + PR

P2/P3 修复 → rebase `origin/master`（含 #3002 状态复查）→ 存在性断言 + local-gate → push → `gh pr create`（title 见 runbook 7）→ **do not merge，不读检查状态**。
