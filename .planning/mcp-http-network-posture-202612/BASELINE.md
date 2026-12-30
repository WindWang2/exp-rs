# BASELINE — mcp-http-network-posture-202612

捕获时间：2026-12-30（Phase 0）。GOAL 原捕获基线为 `8ef6a2daa`（2026-12-29），实际 worktree 基点以本文为准。

## 1. master 漂移（GOAL 捕获 → 实际建 track）

`git fetch origin --prune` → `origin/master` = **`08653f39d8`**（`Merge pull request #3019 from WindWang2/zcode/foundation-fast-suite-last-mile-202612`）。

`git log --oneline 8ef6a2daa..origin/master`（12 条，全部来自已合入的 PR #3019——测试/门禁/planning 文件，**不含 `src/agent/**`、`src/app/main.cpp`、`pi/**`**）：

```
08653f39d8 Merge pull request #3019 from WindWang2/zcode/foundation-fast-suite-last-mile-202612
8da56f680d docs: R8–R10 — final fast suite (13259/13207/12/40, verified), second rebase to 8ef6a2daab, module_registry closed by #3018, local-gate --fast exit 0, PR body
6436eea7d2 docs: Phase 7 — review log (3 reviews, P0/P1 = 0), ledger status column for out-of-scope reds (D-13), forensic precision fixes from review #1
ca674b465e test: Phase 7 — close adversarial-review gaps in the new pins (P2×2) and harden fixtures (P3)
55bb8446fb docs(ledger): GOAL 02 residuals — 8-row disposition table (open=0) + out-of-scope registry; D-9..D-12; EVIDENCE R0–R6
b1cfc489c4 test(gate): R5 — ci_gate_scripts lifecycle expectation follows the gate's skip-vs-fail contract (#2917 review round)
3608a5bb75 fix(gate): R4 — X-UI-02 ratchet follows repaid debt (5 -> 2); find_lupdate() maps a dangling $LUPDATE to its exit-2 environment error
ddddedb08f test(gui): R3 — pin the real QgsExpressionBuilderWidget::parserError() (#2908) instead of the retired constant-true stub
b8c4765a23 test(agent): R2 — pin llm settings status colors as a two-sided token sync (#2993 moved the lookup into file-local helpers)
8c6e0b6bc1 test(gate): R1 — local-gate self-test sandbox gets a git repo (github step fail-closes since #2990); register as LABELS SLOW (TIMEOUT 600 is minute-scale, w6b_55 rule)
d2da6a2a3e docs(planning): baseline fast suite (attempt-2⊕3, 13258/17 failed) — forensics, triage, out-of-scope attribution
80b3e249d3 chore(planning): fast-suite-last-mile track scaffolding — GOAL/BASELINE/PLAN/DECISIONS/EVIDENCE + .gitignore whitelist
```

影响：GOAL 预记的开放 PR #3019 已合入，与本 track 的文件级交集消失；`tests/CMakeLists.txt`、`.gitignore` 的潜在 rebase 冲突源变为下节的新开放 PR。

## 2. `OWNED_BY_OPEN_PR` 表（Phase 0 第 3 步）

`gh auth status` → 已登录（WindWang2，keyring）。`gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName,files` → **4 个开放 PR**：

| PR | 标题（缩略） | head | 文件数 | 与本 track Write scope 的交集 |
| --- | --- | --- | --- | --- |
| #3023 | test: 全量快速套件最后九条 | `zcode/fast-suite-last-nine-202612` | 26 | `.gitignore`、`tests/CMakeLists.txt`、`scripts/local-gate.sh`（只读）；无 `src/agent/mcp_http_*`、无 `main.cpp`、无 `pi/**`、无 `pi_p4_acceptance.py` |
| #3022 | fix: OCR 深审 P2/P3（内嵌清单） | `zcode/p2p3-inline-a-agent-app-vendored-202612` | 26 | `.gitignore`、`tests/CMakeLists.txt`；`src/agent/**`（tool_shortlist/agent_tool_host/agent_tool_catalog——本 track 只读）；无 main.cpp |
| #3021 | build: 常设门禁转绿 | `zcode/standing-gates-green-202612` | 70 | `.gitignore`、`tests/CMakeLists.txt`；`cmake/modules.json`（本 track 只读）；无 `src/agent/**` |
| #3020 | fix: OCR 深审 P2/P3 wave 2 | `zcode/swarm-p2p3-wave2-202612` | 100 | `.gitignore`（其余为 `src/analysis|app|core|data|dataset|experiment|geospatial|...` 与本 track 无关；对 `tests/CMakeLists.txt`、`pi/`、`main.cpp` 全文过滤 0 命中） |

- 交集裁定：四个 PR 均不覆盖本 Mission 的任何部分（全部为测试套件/OCR 深审/门禁类 track）→ **不触发 ≥ 50% 停止条款**。
- 规则：`.gitignore` 与 `tests/CMakeLists.txt` 上本 track **只追加自己的行**（白名单条目 / `test_mcp_http_network_posture` 注册块），不触碰任何 PR 的行；rebase 冲突若发生按 `.agents/skills/resolving-merge-conflicts/SKILL.md` 处理。

## 3. 只读工具允许清单的依据表（Phase 0 第 5 步）

标注检索（worktree = `08653f39d8`）：`grep -r 'readOnlyHint|destructiveHint|idempotentHint' src/` → **0 命中**；`src/agent/tool_catalog/` 检索 `read_only|readOnly` → **0 文件**。工具目录没有任何机器可读的副作用标注，因此允许清单只能靠逐个读处理器建立书面依据（子代理 #1 将独立复核）：

| 工具 | 处理器 | 判定依据（不写任何状态） |
| --- | --- | --- |
| `spatial:raster_inspect` | `src/agent/spatial_tools/raster_inspect_tool.cpp` | 唯一的 dataset 入口 `GDALDataset::Open(…, GDAL_OF_RASTER \| GDAL_OF_READONLY)`（:216）；只读元数据项 `datasetMetadataItem`（:27/:297）；无 write/create/remove/save/commit 调用 |
| `spatial:vector_inspect` | `src/agent/spatial_tools/vector_inspect_tool.cpp` | `GDALDataset::Open(…, GDAL_OF_VECTOR \| GDAL_OF_READONLY)`（:331）；`ResetReading`（:89/:168，读游标复位，非写）；失败路径只构造错误结果（:333） |
| `spatial:list_models` | `src/agent/spatial_tools/model_catalog_tool.cpp` | 内存目录查找 + 命名未命中时 `ModelCatalog::reload()`（`model_catalog.cpp:2632`：目录枚举 + 只读打开 + 解析，无持久写；**【复核 #1 F4 修正】**非初版所述"纯目录查找"——重扫/重哈希为磁盘读与内存缓存变更，仍不落盘） |

**排除裁定**：任何执行算法、导出、显示、提交任务的工具一律不收。**【复核 #1 F2 修正】**初版"其余处理器至少调用 Task Center / DataManager / workspace 写路径"的措辞过强——实测 `explain:step`（读 GuidanceStore/provenance，无持久写）与 `workflow:preflight`（纯内存校验）也无持久写路径；不收它们是**保守欠包含**（安全侧），如需扩充须按同一依据表标准补充书面依据。**默认清单 = 上表 3 项，一个不加。**

## 4. 现状盘点（Phase 0 第 6 步）

| 项 | 现状（`08653f39d8`） | 锚点 |
| --- | --- | --- |
| pre-auth 连接槽 | `Options::maxConnections = 16`；header/body 空闲 `kRequestIdleSeconds = 30 s`；耗尽 → **503** + JSON-RPC -32000 `"too many concurrent loopback connections"` + close；溢出连接只写不读、无 idle timer。**无按来源记账**——单一来源可占满全部 16 槽 | `mcp_http_bridge.h:86`、`mcp_http_bridge.cpp:30,570-586` |
| 会话键 | `Mcp-Session-Id` → `Session{id, server, sseChannel, lastActivityMs, dispatching}`；**不记录来源地址**（peerAddress 从未被读取）；容量 `maxSessions`（默认 1，上限 64）按总量计，无每客户端维度 | `mcp_http_bridge.cpp:204-214` |
| Origin 允许清单 | 硬编码回环形状：`http://127.0.0.1:<port>` / `http://localhost:<port>`（端口取当前监听口）；其余一律 **403** `"origin not allowed"`；**无 CORS 头**；OPTIONS 落入 405（`only POST, GET and DELETE are supported`）；Origin 检查先于鉴权 | `mcp_http_bridge.cpp:733-746,754-778,846-873` |
| 令牌文件读取时机 | `listen()` 内一次性 `McpHttpAuth::loadFromFile`（成功后才提交 `m_auth`）；**无热加载**（再次 listen 拒绝且不重读，D-12）；`McpHttpAuth` 单令牌字符串 + 常量时间异或比较 | `mcp_http_bridge.cpp:312-341`、`mcp_http_auth.{h,cpp}` |
| 令牌文件契约 | 常规文件 ≤ 4096 B、POSIX 属主外零权限（Windows 只查存在/大小）、容忍恰好一个结尾换行、≥ 16 B、全可见 ASCII `0x21..0x7E` | `mcp_http_auth.cpp:47-108`、`mcp_http_limits.h:37-38` |
| 401 门 | 统一 401（缺头/重复头/格式错/令牌错不可区分）+ `WWW-Authenticate: Bearer` + `Connection: close`；**无节流**——连续失败不减速 | `mcp_http_bridge.cpp:754-778` |
| 桥接侧错误呈现 | `pi/mcp_bridge.ts`：HTTP 404 → 类型化 `CHILD_EXITED`（re-init）；其余非 200（**含 401/403/503**）→ `exp-rs MCP HTTP request failed (HTTP <status>)` + `CHILD_EXITED` retryable；JSON-RPC 错误原样透传（无重打类型）。**403/503 已有类型化呈现 → 本 track 不改 `pi/mcp_bridge.ts`**（Autonomy default #2） | `pi/mcp_bridge.ts:1470-1490` |
| 客户端绑定限制 | Pi 桥仅接受 loopback 端点（`HTTP_LOOPBACK_HOSTS`）→ r48 e2e 全部走 `127.0.0.1`；非回环行为的 wire 验证只能由 C++ 测试承担 | `pi/mcp_bridge.ts:128-129,167-170` |
| real entry 测试写法 | 二进制定位：`{repo}/.build/linux-dev/sicnu_geo_rs` → `build-dev` → `build` 候选链，**不经 `EXP_RS_MCP_BIN`**；缺失 → `skip: "sicnu_geo_rs binary missing — NOT_EXECUTED here"`；能力探针：initialize 裸探 200/401，旧行为 → `t.skip("binary predates …")`；`timeout: 120000`；spawn 环境 `QT_QPA_PLATFORM=offscreen` + 独立 HOME/XDG 四件套 + `SICNU_MCP_WORKSPACE` | `pi/test/r47_http_auth.test.mjs:55-64,340-470` |
| 现有用例数 | `test_mcp_http_bridge` 16、`test_mcp_http_auth` 9、`test_mcp_http_sessions` 6、`test_mcp_http_entry` 11（Catch2 注册名形如 `test_mcp_http_bridge::<case>`，TEST_PREFIX 由 `sicnu_discover_tests` 加） | `tests/CMakeLists.txt:4541-4646,26510` |
| mcp_http TU 的真实编译位置 | app 侧：`src/app/CMakeLists.txt:328-332`（`rs_app_shell_core` OBJECT 目标，与 `mcp_server.cpp` 同列）；测试侧 `test_fixture_app_shell` 内联（`tests/CMakeLists.txt:18173-18174,18210`）。**本 track 不新增源文件 → 无需任何 CMake 登记行变化**（GOAL 预写的 `src/agent/CMakeLists.txt` 登记条款不触发；#3017 D-15 同款偏差） | 同左 |
| 错误码占用 | `-32000`（transport/鉴权/容量）、`-32002`（Server not initialized）。**【复核 #1 F1 修正】**初版断言"-32001 空闲"基于不完整的 grep（只查了 mcp_server/mcp_http_bridge）——`src/agent/mcp_resources.cpp:282-423` 有 9 处既有的 "resource missing" 类型化错误码 `-32001`，且经 `McpServer::sendError(id, read.errorCode)`（mcp_server.cpp:2034-2038）直达 MCP 线上 → 只读越权码改取 **`-32003`**（全仓 0 占用） | `mcp_resources.cpp`、`mcp_server.cpp:2034` |
| 时钟 | `m_clock`（QElapsedTimer 单调钟）在 listen 成功时启动，现用于空闲记账——节流/轮换/宽限的"注入时钟"以它为默认，测试可注入假值 | `mcp_http_bridge.h:200-201` |

## 5. MCP 规范摘录（2025-06-18 Streamable HTTP；Phase 0 第 4 步）

> **Security Warning** — When implementing Streamable HTTP transport:
> 1. Servers **MUST** validate the `Origin` header on all incoming connections to prevent DNS rebinding attacks
> 2. When running locally, servers **SHOULD** bind only to localhost (127.0.0.1) rather than all network interfaces (0.0.0.0)
> 3. Servers **SHOULD** implement proper authentication for all connections
>
> Without these protections, attackers could use DNS rebinding to interact with local MCP servers from remote websites.

> Session Management — 1. A server using the Streamable HTTP transport **MAY** assign a session ID at initialization time … The session ID **MUST** only contain visible ASCII characters (ranging from 0x21 to 0x7E). … 3. The server **MAY** terminate the session at any time, after which it **MUST** respond to requests containing that session ID with HTTP 404 Not Found. … 5. Clients that no longer need a particular session … **SHOULD** send an HTTP DELETE …

规范**未定义** CORS 预检/OPTIONS 行为与 `Access-Control-Allow-*` 头——按 web 平台惯例（fetch 预检：OPTIONS 无凭据、成功响应需 `Access-Control-Allow-Origin` 精确回显或 `*`，带凭据时禁止 `*`）与本 GOAL 的 Autonomy defaults 实现的设计空间。CORS 语义要点：`Access-Control-Allow-Credentials: true` 会把响应暴露给带凭据的跨源脚本——本清单**永不发送**该头。

## 6. ADR 编号复核（Phase 0 第 7 步）

`ls docs/adr | sort` 最高号 = **`0222-mcp-http-sessions-and-auth.md`** → 本 track ADR = **`docs/adr/0223-mcp-http-scopes-rotation-origins.md`**（与 GOAL 预写一致）。

## 7. 规范与记录已读清单（Phase 0 第 4 步）

- `review/PROMPT_DEFECTS.md` Part II（L1/L2 事实标准：一次性 epic 终态 PR、master 只读 + worktree 先行、无 CI 本地证据、-j2 家族、FAIL-honesty、P0/P1=0 gate、基线钉定、`.planning` 白名单自检 D-005）
- `docs/agents/goal-template.md`（runbook 10 步 + "存在性断言"两条命令，全文粘于该文件 ：246-258）
- `src/agent/mcp_http_bridge.{h,cpp}`、`mcp_http_auth.{h,cpp}`、`mcp_http_limits.h` 全文
- `docs/adr/0222-mcp-http-sessions-and-auth.md` 全文（§7 No TLS = 残差 R4；默认姿态条款 §1）
- `.planning/outputs-mcp-http-sessions-auth-202612/DECISIONS.md`（D-1..D-16）与 `PR_BODY.md`（后续项原文）
- `docs/security/network-boundaries.md`（入口表第 16 行、MCP HTTP 章节、残差 R1-R4）
- `docs/development/pi-product-agent/acceptance-runbook.md`（行→命令→判读→证据落点格式）与 `implementation-ledger.md`（追加式台账格式）
- `scripts/pi_p4_acceptance.py`（`probe_host` 二进制探测、`partial_row_check_definitions` 行检查模型、`preflight_rows` 行表、`_node_bridge_runner`、`run_acceptance_row`、`embedded-hostile` 负例=空证据过滤器）
- `pi/test/r45_c_http_transport.test.mjs`、`r47_http_auth.test.mjs`（real-entry 模式）、`pi/mcp_bridge.ts` 错误词汇表
- `tests/test_mcp_http_{auth,sessions}.cpp` 全文 + `test_mcp_http_{bridge,entry}.cpp` 用例清单（夹具：真 TCP 回环随机口、`httpRequest`/`postRequest`/`initializeSession` 辅助、`writeTokenFile` 0600）

## 8. Phase 0 基线审计（子代理 #1 独立核对）——待 Phase 7 并行复核

按 GOAL：子代理 #1 在 Phase 7 前对上表逐项独立复核；其发现记入 REVIEW_LOG.md。
