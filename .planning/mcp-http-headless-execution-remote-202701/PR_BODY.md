# feat(mcp): 远程产物通道端到端 —— 无头 HTTP 会话可执行算法、桥接侧远程端点、推送的真实一腿（ADR 0227）

> **P0 (out of scope) —— master 构建断裂的最小修复随本 PR 入轨**：`90181ed25c`（#3050 载荷）在 `raster_calculator.cpp` 与 `band_math_algorithm.cpp` 引入局部变量 `slots`，在未定义 `QT_NO_KEYWORDS` 的 TU 里被 Qt 空宏吞掉（声明坍缩为 `std::vector<BandSlot>;`），`rs_processing_providers_qgis` 不编译、主干产不出 `sicnu_geo_rs`。本 PR 以纯改名（`bandSlots`，语义零变化）修复，并用 build.ninja 的逐字节编译参数 `-fsyntax-only` 复现（修前 6 处 error，修后 exit 0）。两文件在本 track Write scope 之外，因"不修则全部工作包无法交付"入轨；`exp-rs-master-full-suite-certification-202701` 的收尾报告独立得出同一结论。
>
> **未使用 CI，验收全部来自本地命令**（`.planning/mcp-http-headless-execution-remote-202701/EVIDENCE.md`：每条能力声明 = 本地命令 + 退出码；不读取任何 workflow 运行或 PR 检查状态）。
>
> **诚实申报（E1 根因）**：#3037 申报的"无头 HTTP 模式下派发任务永不完成"**在修复后的主干上不复现**——同一 `rs:radiometric_calibration` 请求经 HTTP 与 stdio 两种形态均在约 2 秒内到达类型化 `completed`，载荷逐字段一致；类型化失败路径同样 2 秒内返回而非挂死。两种宿主形态逐项对照后仅 stdio 传输（StdinReader / `mApp`）不同，执行面零差异；该历史观察属于一棵从未被完整编译的树（`90181ed25c` 令树断裂直至本 PR 的构建修复），今日证据下无法重建其根因。本 track 不伪造根因：如实记录对照与复现结果（track BASELINE §3/§4），并以 `test_mcp_http_headless_execution`（5 用例）+ r50 真实进程腿**钉住**该执行面。
>
> **真实缺陷（E4，本 PR 修复）**：在证明推送腿时发现——`OutputCommitter::commitImpl` 先 `registerSource()`（同步发 `assetAdded`）后 `attachDerivationRecord()` 写派生记录，而 `McpServer::handleOutputAssetAdded` 在事件时刻查录需要派生记录的 task reference 才能构成 OutputRecord → 查录落空 → `notifications/resources/updated` 永不发出（实测：订阅会话收到 0 条通知，而 `resources/list` 稍后可见记录）。既有套件均直驱 `notifyOutputEvent`，从未经过真实顺序。修复：查录延后一个事件循环轮（QueuedConnection，context = 会话实例）；提交栈语义零改动、无新信号。

MCP Streamable HTTP 在 #3017（多会话 + Bearer）、#3024（作用域 / 轮换 / 上限 / Origin）、#3037（进程内 TLS + 通知推送）之后还缺三处，本 PR 补齐（ADR 0227）：**无头 HTTP 会话的执行面被测试钉住**（E1）、**`run_workflow` 文档化样例收敛**（E2）、**桥接侧接纳非回环 https 端点**（E3）、**推送的真实一腿有了端到端证据并修好了其中的缺陷**（E4）。**默认配置的行为逐字不变**：不给新配置时，stdio 形态逐字节不变，HTTP 形态的监听、鉴权、作用域、轮换、上限、节流、TLS 语义不变。

## 工作包与交付

| 工作包 | 交付 | 本地证据 |
| --- | --- | --- |
| A（E1）无头执行面 | 两宿主形态逐项对照 + 复现基线（track BASELINE §3/§4）；新 `tests/test_mcp_http_headless_execution.cpp`（5 用例：HTTP 会话内 `rs:radiometric_calibration` ≤60 s 类型化 completed 且产物落工作区、双会话各自结果不串、只读令牌类型化 `-32003` 且零任务、在途任务退出排空有界、真实 commit → SSE 帧） | `ctest -N -R 'headless_execution'` 匹配 5、运行 100% passed（数值见 EVIDENCE Phase 1） |
| B（E2）样例收敛 | `data/pipelines/ndvi_smooth.json` 补 step id、改 workspace 相对路径、第 2 步以 `$ndvi.output` 占位符交接（建立 DAG 边）；README 写明 id 契约 | r50 用例"文档化样例 ≤30 s 收敛"pass（约 1 s，样例零改写提交）；旧样例拒绝原文复现入 BASELINE §4.2 |
| C（E3）桥接远程端点 | `pi/mcp_bridge.ts` `parseHttpEndpoint` scheme 感知：`http://` 维持 loopback-only；非回环 `https://` 仅在 `EXP_RS_MCP_HTTP_CA_FILE` 已设置时接纳；缺 CA 类型化拒绝且零请求 | r50 四用例（非回环 https+CA 真实握手往返、缺 CA 拒绝零请求、坏 CA `HTTP_CA_INVALID` 零请求、明文非回环拒绝）；`docs/headless/README.md` 漂移句删除 |
| D（E4）端到端真实一腿 | `handleOutputAssetAdded` 延后查录（根因见上）；新 `pi/test/r50_headless_execution_e2e.test.mjs`；验收矩阵新行 `mcp_http_headless_execution` | `node --test pi/test/r50_headless_execution_e2e.test.mjs` → **pass 8 / fail 0 / skipped 0**：回环形态 842 ms、远程形态（绑本机 `192.168.31.130`，https + 固定 CA）10.8 s，均未跳过 |
| E 文档与 ADR | ADR 0227；headless README / pi README / mcp-resources / network-boundaries；验收 runbook 与台账 | `test -s docs/adr/0227-mcp-http-headless-execution.md` exit 0 |

## 默认姿态不变（验证口径）

- `ctest -N -R 'test_mcp_http_bridge|test_mcp_http_auth|test_mcp_http_sessions|test_mcp_http_entry|test_mcp_http_network_posture|test_mcp_http_tls'` 匹配数不少于基线，运行 100% passed，既有用例体未被改写（见 EVIDENCE Phase 5）。
- `node --test r45/r47/r48/r49` → pass 29 / fail 0 / skipped 0；`node --test pi/test/no_drift.test.mjs` → exit 0（pass 4）。
- `git diff --name-only origin/master -- .github` → 无输出。

## 本 track 新增/修改的测试目标

- 新增 `test_mcp_http_headless_execution`（`tests/CMakeLists.txt` 追加注册，`TEST_PREFIX "test_mcp_http_headless_execution::"`）。
- 新增 `pi/test/r50_headless_execution_e2e.test.mjs`。
- 修改：`test_mcp_http_bridge` 等既有套件零改写（`handleOutputAssetAdded` 的延后不改变直驱 `notifyOutputEvent` 的用例）。

## 安全要点

- 桥接侧非回环端点：必须 TLS + 必须固定 CA；主机名/链校验照 node:https 默认规则，无白名单、无绕过开关；缺 CA 的非回环 https 在任何请求离开进程前类型化拒绝；明文非回环维持拒绝。
- 会话隔离与权限不回退：只读令牌提交算法得类型化越权错误且任务未被创建（C++ 用例断言 `allTasks()` 计数不变；r50 断言会话保持）。
- 测试令牌与证书全部为测试内即时生成的临时材料，随临时目录删除；日志与证据文件不含令牌字节；全部连接只指向本机（回环与本机非回环地址）。

## 后续项（不在本 PR）

- OAuth / MCP 规范的 Resource Server 形态（沿用 #3017/#3024/#3037 的登记）。
- 证书的自动轮换（`listen()` 一次性加载，轮换需重启）。
- HTTP/2（ALPN 只通告 `http/1.1`）。
- 服务端事件缓冲与可靠补发（`Last-Event-ID` 仍是簿记而非保证）。
- Pi 默认后端切换。
- `handleOutputAssetChanged` 保持原样（同步查录）：本 track 的证据只覆盖 `assetAdded` 路径的丢失（提交顺序所致），**未实测** `assetChanged` 路径——同一资产上的变更发生在派生记录已存在之后，按代码路径不会触发同样的丢失，但该推断没有测试背书；若后续观察到 `updated` 通知缺失，同一延后模式适用。

## 审查

三份独立只读审查（基线审计 / 对抗审查 / Standards-Spec）全文在 `.planning/mcp-http-headless-execution-remote-202701/REVIEW_LOG.md`（Phase 6 填写）。
