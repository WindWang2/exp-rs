# feat(mcp): 远程产物通道端到端 —— 无头 HTTP 会话可执行算法、桥接侧远程端点、推送的真实一腿（ADR 0227）

> **P0 (out of scope) — master 构建断裂，已在主干并行修复，本 PR 不携带该修复**：本 track 启动时 master `5dcd616996` 因 `90181ed25c`（#3050 载荷）在 `raster_calculator.cpp` 与 `band_math_algorithm.cpp` 引入的局部变量 `slots` 而不编译（未定义 `QT_NO_KEYWORDS` 的 TU 里被 Qt 空宏吞掉，`rs_processing_providers_qgis` 无法产出）；本 track 曾用 build.ninja 的逐字节编译参数 `-fsyntax-only` 独立复现（修前 6 处 error，改名后 exit 0）并以最小改名临时入轨。rebase 到 `origin/master 579f062b28` 时确认 #3054 的 `b8eb966d54` 已以**完全相同的改名**（`bandSlots`）修复主干，该提交按 master 版本解决并从本 PR 丢弃。**本 PR 不含 Write scope 之外的源码改动**（`src/` 仅 `src/agent/mcp_server.cpp` 的 `handleOutputAssetAdded` 与 `src/app/main.cpp` 的 `--mcp-http` 段退出触发接线——两者均在 GOAL Write scope 内）。复现记录保留在 track EVIDENCE 的 Phase 0 节。
>
> **未使用 CI，验收全部来自本地命令**（`.planning/mcp-http-headless-execution-remote-202701/EVIDENCE.md`：每条能力声明 = 本地命令 + 退出码；不读取任何 workflow 运行或 PR 检查状态）。
>
> **诚实申报（E1 根因未建立）**：#3037 申报的"无头 HTTP 模式下派发任务永不完成"**在修复后的主干上不复现**——同一 `rs:radiometric_calibration` 请求经 HTTP 与 stdio 两种形态均在约 2 秒内到达类型化 `completed`，状态载荷逐字段一致；类型化失败路径同样 2 秒内返回而非挂死。两种宿主形态的执行链（dispatcher → ExecutionPlane → TaskCenter → JobEngine worker → 主线程 commit）逐项对照一致；修复前的宿主差异在 stdio 传输本身（StdinReader/`mApp`）与退出触发器（HTTP 原先无进程内退出路径，见下节），均不解释"执行永不完成"。#3037 的观察落在主干因 `slots` 宏而从未被完整编译的窗口内——**这是推断，不是已重建的根因**；今日证据下 E1 挂死根因未建立（not established），本 track 不伪造根因。按 GOAL 的兜底条款交付：指到文件与函数的逐组件对照、stdio 不受影响的理由与复现脚本归档（BASELINE §3/§5/§4.1、`.planning/mcp-http-headless-execution-remote-202701/repro/`），并以 `test_mcp_http_headless_execution`（5 用例）+ r50 真实进程腿（10 用例）**钉住**该执行面。
>
> **真实缺陷（E4，本 PR 修复）**：在证明推送腿时发现——`OutputCommitter::commitImpl` 先 `registerSource()`（同步发 `assetAdded`）后 `attachDerivationRecord()` 写派生记录，而 `McpServer::handleOutputAssetAdded` 在事件时刻查录需要 provenance 的任务引用才能构成 OutputRecord → 查录落空 → `notifications/resources/updated` 永不发出（实测：订阅会话收到 0 条通知，而 `resources/list` 稍后可见记录）。既有套件均直驱 `notifyOutputEvent`，从未经过真实顺序。修复：查录延后一个事件循环轮（`Qt::QueuedConnection`，context 为本 server 实例；`DataManager` 的 `registerSource`/`attachDerivationRecord` 均拒绝跨线程调用且中间无事件循环自旋，故排队调用必在 provenance 写入之后执行）。提交栈语义零改动、无新信号；实测修复后订阅会话收到精确指向产物 uri、`kind:"created"` 的 `notifications/resources/updated` 及 `list_changed`。
>
> **上游 pre-existing 测试探针回归的恢复（仅 `overflowProbe` 辅助函数，所有 `TEST_CASE` 用例体逐字节不变）**：gate 1 六族在 rebase 后树上首跑为 78/79 passed，唯一失败 `test_mcp_http_network_posture::per-origin connection slots`（:728 `overflowProbe` 返回 false）经单独复跑稳定复现，并用**纯主干 worktree 已编好的同文件二进制**（HEAD `8161440462`，不含本 track 任何提交）在同机跑出**同一行失败**（`1 failed`）证实与 PR 无关。根因：#3050 载荷 `90181ed25c` 把辅助函数 `overflowProbe` 从 POSIX `recv` 改为 `QTcpSocket`（为 MSVC），却保留了用例体里"raw POSIX socket 无论事件顺序都保留字节"的契约注释；服务端对溢出连接回 503 并在有未读请求字节时关闭触发 RST，`QTcpSocket` 先丢读缓冲/落到 Unconnected 而读不到 503。修复：仅恢复该辅助函数的非 Windows 分支为原 POSIX 实现（`Q_OS_WIN` 保留 `QTcpSocket`），生产 `mcp_http_bridge.cpp` 零改动；用脚本断言 `tests/test_mcp_http_network_posture.cpp` **从第一个 `TEST_CASE(` 到文件末尾与 `origin/master` 逐字节一致**，其余五族文件整体与 master 逐字节一致（详见 track DECISIONS D-13 与 EVIDENCE Phase 5）。

## 默认姿态：不变项与两处显式申报的增量

**不变项**：HTTP 监听、鉴权、作用域、令牌轮换、会话/客户端上限、节流、TLS 语义全部不变（`mcp_http_bridge.*` / `mcp_http_auth.*` / `mcp_http_tls.*` 零改动）；`run_workflow` 校验器的 fail-closed `id` 契约不变；stdio 的工具应答内容、JSON-RPC 分帧、stdin/stdout 传输与准入不变。`test_mcp_http_*` 六族既有用例体零改写（diff 为空），`node --test` r45/r47/r48/r49 与 `no_drift` 结果见下与 EVIDENCE Phase 5。

**两处增量不藏在"逐字节不变"口号下，显式申报**：

1. **`--mcp-http` 的退出触发（新增，GOAL 退出排空要求）**：修复前 `--mcp-http` 分支无人调 `quit()`、无 SIGINT/SIGTERM 处理——真实进程收到 SIGTERM/SIGINT 走默认处置被杀，`app->exec()` 之后的共享排空链（取消全部在途任务 + 引擎有界 join 默认 5 s）根本走不到（基线审计 R1）。本 PR 在 `--mcp-http` 段（`src/app/main.cpp`，Write scope 内，`#ifdef Q_OS_UNIX`）加 self-pipe + `QSocketNotifier`：信号处理器只做 async-signal-safe 的管道写并恢复 `SIG_DFL`（第二次信号立即终止），主线程收到可读事件后 `app->quit()`，随后走与 stdio 完全相同的共享排空段并以退出码 0 退出。**stdio 分支不经过这段代码**。
2. **`handleOutputAssetAdded` 延后查录对 stdio 同样生效（共享 handler）**：该槽函数由 `McpServer` 基类实现，stdio 与 HTTP 的 `McpServer` 实例都连它（`assetAdded` 源 `data_manager.cpp` 全局广播）。原先同步查录必在 provenance 写入前执行、必然落空，因此**stdio 订阅者也从未收到过这条 `created` 通知**；修复后 stdio 订阅者同样会收到 `notifications/resources/updated`（`kind:"created"`，及随后合并的 `list_changed`）。这是**增量推送投递修复**：不改变 stdio 任何工具应答、帧格式或准入，只补上了原先丢掉的订阅推送。为共享 handler 额外加跑了既有 `test_mcp_server` 与 `test_mcp_resources_subscribe` 两个目标（结果见 EVIDENCE Phase 5）。

MCP Streamable HTTP 在 #3017（多会话 + Bearer）、#3024（作用域 / 轮换 / 上限 / Origin）、#3037（进程内 TLS + 通知推送）之后还缺三处，本 PR 补齐（ADR 0227）：**无头 HTTP 会话的执行面被测试钉住、退出排空在真实进程可达**（E1）、**`run_workflow` 文档化样例收敛**（E2）、**桥接侧接纳非回环 https 端点**（E3）、**推送的真实一腿有了端到端证据并修好了其中的缺陷**（E4）。

## 工作包与交付

| 工作包 | 交付 | 本地证据（详见 EVIDENCE） |
| --- | --- | --- |
| A（E1）无头执行面与退出排空 | 两宿主逐项对照 + 复现基线与复现脚本归档（track BASELINE §3/§4、`repro/`）；`src/app/main.cpp` `--mcp-http` 段 SIGINT/SIGTERM→`quit()` 接线；新 `tests/test_mcp_http_headless_execution.cpp`（5 用例：①HTTP 会话内 `rs:radiometric_calibration` ≤60 s 类型化 completed 且产物落工作区；②双并发会话各自 SSE 只收到自己 `progressToken` 的 `notifications/progress`、不含对方 token，结果与产物各自对应；③只读令牌类型化 `-32003` 且 `TaskCenter::allTasks()` 数不变；④带 1.5 s 安全点取消延迟的在途任务退出排空 `1400 ≤ ms ≤ 5000`、状态 Canceled、`isTerminated()`；⑤真实 `OutputCommitter::commit` 后订阅会话收到 JSON-RPC `notifications/resources/updated`，uri/`kind:"created"`/`assetId` 断言） | `ctest -N -R 'test_mcp_http_headless_execution::'` 匹配 **5** 个；`ctest -R 'headless_execution' -j1` **100% passed（5/5）** |
| B（E2）样例收敛 | `data/pipelines/ndvi_smooth.json` 补 step id（`ndvi`/`smooth`）、改 workspace 相对路径、第 2 步以 `$ndvi.output` 占位符交接（自动建立 DAG 边）；`data/pipelines/README.md` 写明 id/占位符契约；`docs/headless/README.md` 指向样例 | r50 用例 `the documented run_workflow sample (ndvi_smooth.json) converges headless within 30 s` pass（**852.6 ms**，样例原文提交零改写）；旧样例拒绝原文复现入 BASELINE §4.2 |
| C（E3）桥接远程端点 | `pi/mcp_bridge.ts` `parseHttpEndpoint` scheme 感知：`http://` 维持 loopback-only；非回环 `https://` 仅在 `EXP_RS_MCP_HTTP_CA_FILE` 已设置时接纳（文件缺失/不可解析构造期类型化 `HTTP_CA_INVALID` 且零请求）；缺 CA 类型化拒绝且零请求；回环 https 无 CA 保持 ADR 0225 既有默认信任库行为（注释已更正） | r50 四个准入住例全 pass（非回环 https+CA 真实握手往返 **108.8 ms**、缺 CA `HTTP_ENDPOINT_INVALID` 且 <5 s 未拨号 **0.78 ms**、明文非回环拒绝 **0.30 ms**、坏 CA `HTTP_CA_INVALID` **0.63 ms**）；`docs/headless/README.md` 两句漂移删除（`grep -c` 匹配 0） |
| D（E4）端到端真实一腿 | `handleOutputAssetAdded` 延后查录（根因见上，两形态共享已申报）；新 `pi/test/r50_headless_execution_e2e.test.mjs`（10 用例）；验收矩阵新行 `mcp_http_headless_execution`（`required_tests` 与用例全名精确一致，实跑 `--row` 验证） | `node --test pi/test/r50_headless_execution_e2e.test.mjs` → pass **10** / fail **0** / skipped **0**（连续 5 套 50/50 全过）：回环 **975 ms**、远程形态（绑本机非回环 `192.168.31.130`，https+固定 CA）**939 ms**、SIGTERM 在途排空退出 **617 ms**、stdio 对照 **1271 ms** |
| E 文档与 ADR | ADR 0227（登记入 `docs/adr/README.md`）；ADR 0225 Decision 3 加前向指针；headless README / pi README / mcp-resources / network-boundaries；验收 runbook 与 implementation ledger | `test -s docs/adr/0227-mcp-http-headless-execution.md` exit 0；`python3 scripts/dev/check_adr_ledger.py` → `duplicates=0 index_missing=0 broken_links=0` |

## 默认姿态不变（门禁 1 验证口径）

- `ctest -N -R 'test_mcp_http_bridge|test_mcp_http_auth|test_mcp_http_sessions|test_mcp_http_entry|test_mcp_http_network_posture|test_mcp_http_tls'` 匹配 **79**（基线静态 79，不少于基线），`ctest` 运行结果 **100% passed（79/79，0 failed）**（EVIDENCE Phase 5）；**既有用例体零改写**（`bridge`/`auth`/`sessions`/`entry`/`tls` 五文件整体与 `origin/master` 逐字节一致；`network_posture` 的全部 `TEST_CASE` 用例体与 master 逐字节一致，仅恢复其上方辅助函数 `overflowProbe` 的 POSIX 实现，见顶部披露）。
- `node --test pi/test/r45_c_http_transport.test.mjs pi/test/r47_http_auth.test.mjs pi/test/r48_http_network_posture_e2e.test.mjs pi/test/r49_http_tls_push.test.mjs` → fail **0**（pass **29** / skipped **0**）；`node --test pi/test/no_drift.test.mjs` → exit **0**（pass **4**）。
- 共享 `McpServer` handler 回归加跑（既有目标，非新增）：`test_mcp_server` **34 用例 / 10391 断言全过**、`test_mcp_resources_subscribe` **6/6 100% passed**（`ctest -N` 与运行结果在 EVIDENCE Phase 5）。
- `python3 scripts/pi_p4_acceptance.py --row mcp_http_headless_execution` → **passed (1/1 passed)**（exit 0，`node exit=0 pass=10 fail=0 cancelled=0 skipped=0`）；`--preflight --json` 含 `mcp_http_headless_execution` 且 verdict 与 gate 5 一致。
- `bash scripts/local-gate.sh --fast`（逐字运行）→ **exit 1**（如实申报，gate 9 的该子句未按字面达成）：`configure PASS`、`build PASS`、`node PASS`（183 用例 0 fail / 15 skipped）、`words PASS`、`github PASS`；`ctest FAIL`（**290/292 通过**，2 个失败为 `Scheduler-forming` 与 `environment stamping`，均已证明在纯 `origin/master` 文本/文件上同样失败、源头文件属上游 #3054/ADR 0226/#3055 且 `src/app/session/**` 在本 GOAL Read-only）与 `translations FAIL`（4 条 `QgsClassificationMainWindow` 字符串，上游 `2e3a489f9e` 引入，lupdate 输入集与本树完全相等）。完整摘要与逐行归属证明见 EVIDENCE Phase 5「Runbook 第 5 步」。
  - 对照：local-gate 非 master-pre-red 步骤另跑（显式 `--skip build --skip ctest --skip translations`）→ **exit 0**；定向 `--skip build --tests '<本 track 六族 + headless>'` 的 local-gate **ctest 步 PASS（84/84 100% passed）**。本 track 门禁 1–8 的指定验证全部 exit 0 / 100% 通过。
- `git diff --name-only origin/master -- .github` → 无输出。

## 本 track 新增/修改的测试目标（gate 8）

- **新增 C++ 测试目标**：`test_mcp_http_headless_execution`（源 `tests/test_mcp_http_headless_execution.cpp`；`tests/CMakeLists.txt` 追加注册，`sicnu_discover_tests(test_mcp_http_headless_execution TEST_PREFIX "test_mcp_http_headless_execution::")`）。
- **新增 Node 测试套件**：`pi/test/r50_headless_execution_e2e.test.mjs`（10 个用例，由验收矩阵 `mcp_http_headless_execution` 行的 `_node_bridge_runner` 调用）。
- **既有目标零用例体改写**：`test_mcp_http_bridge` / `auth` / `sessions` / `entry` / `tls` 与 `test_mcp_server` / `test_mcp_resources_subscribe` 的文件/用例体均未改动；`test_mcp_http_network_posture` 的全部 `TEST_CASE` 用例体逐字节不变（仅恢复顶部 `overflowProbe` 辅助函数），作为回归运行。
- 对新增 C++ 目标，`EVIDENCE.md` 记录了"最终 rebase 之后：构建退出码 0"与"`ctest -N -R 'test_mcp_http_headless_execution::'` 匹配数 ≥ 1、运行 100% passed"（见 EVIDENCE Phase 5 汇总小节）。

## 安全要点

- 桥接侧非回环端点：必须 `https://` 且必须设置 `EXP_RS_MCP_HTTP_CA_FILE`（固定 CA 是命名主机可信的唯一依据）；主机名/链校验照 node:https 默认规则（`rejectUnauthorized: true`、默认 `checkServerIdentity`），`agent: false`、不跟随重定向、无白名单、无绕过开关；缺 CA 的非回环 https 在任何请求/拨号离开进程前类型化拒绝（错误只含 hostname 与 env 名，不含密钥）；明文非回环维持拒绝。
- 会话隔离与权限不回退：只读令牌提交 `execute_algorithm` 在 bridge scope 门禁处得 `-32003`（不进入 handler、不建任务，`allTasks()` 计数不变；r50 断言会话保持可读）；并发会话的进度按本实例 `m_progressSubscriptions`（progressToken）投影并经本实例通道推送，取消按本实例 rpc-id 映射解析，输出通知按本实例 `m_outputSubscriptions` 投影。
- 生命周期：会话 `DELETE` 关闭会话并丢弃订阅/连接/在途 HTTP 请求（无 UAF），但**不取消**其已提交到进程级 TaskCenter 的任务（ADR 0227 Consequences 写明）。
- 测试令牌与证书全部为测试内即时生成的临时材料（令牌：`crypto.randomBytes(32)` / `QUuid::createUuid()`；证书：`openssl` 现场自签进临时目录），文件权限 0600，随临时目录删除；令牌字节不出现在日志、错误响应、测试断言文本或证据文件中。全部连接只指向本机（`127.0.0.1` 与本机非回环地址）；解析期拒绝用例使用 RFC 5737 文档保留地址 `203.0.113.10`（从不拨号）。

## 后续项（不在本 PR）

- OAuth / MCP 规范的 Resource Server 形态（沿用 #3017/#3024/#3037 的登记）。
- 证书的自动轮换（`listen()` 一次性加载，轮换需重启）。
- HTTP/2（ALPN 只通告 `http/1.1`）。
- 服务端事件缓冲与可靠补发（`Last-Event-ID` 仍是簿记而非保证）。
- Pi 默认后端切换。
- `handleOutputAssetChanged` 保持原样（同步查录）：本 track 的证据只覆盖 `assetAdded` 路径的丢失（提交顺序所致）；同一资产上的后续变更发生在派生记录已存在之后，且本 track 未实测 `assetChanged` 路径——若后续观察到 `updated` 通知缺失，同一延后模式适用。
- （主干既有，审查 A-1）`TaskCenter::shutdown()` 内部已调用 `JobEngine::shutdown()` 并丢弃卡死计数、置 sticky terminated，导致 `main.cpp`（HTTP 与 stdio 共用）随后的 `JobEngine::shutdown() > 0` 卡死拒绝守卫不可达。修正它需保留引擎卡死计数并改动共享退出路径（影响 stdio 与 GUI），建议单独 track 处理并配非合作 worker 退出用例。
- （推断性，未证实）若 worker 线程直接发起 `OutputCommitter::commit`（当前未发现有此生产者——生产 commit 均在主线程），主线程 `QueuedConnection` 查录与 worker 的 `attachDerivationRecord` 之间将无严格先后保证；DataManager 的线程亲和拒绝（`registerSource` 跨线程即失败）使该路径在生产中本就不成立。
- 构建基础设施（范围外，归构建 track）：本机构建树每次 `ninja` 调用都重建全部 PCH `.gch` 并重编其使用者 TU（单次全量遍历约 30–40 分钟），判脏的上游输入未定位（详见 EVIDENCE「构建环境事实」与 OUT_OF_SCOPE）。

## 审查

三份独立只读审查（#1 Phase 0 基线审计 / #2 对抗审查 + 终审 / #3 Standards-Spec）全文要点与逐条处置在 `.planning/mcp-http-headless-execution-remote-202701/REVIEW_LOG.md`：

- 原始级别统计：P0 = 0（三份一致）；P1 = 1（#1 R1：HTTP 宿主无进程内退出触发器，排空链在真实进程不可达）→ **已修复**（`--mcp-http` 信号 self-pipe → `quit()` + r50 真实进程 SIGTERM 在途排空退出码 0 用例）。
- 审查后自审补充发现：验收矩阵 `required_tests` 原字符串与 r50 用例全名不精确相等（preflight 不执行 runner 故未暴露）→ 已改为 5 个精确全名并实跑 `--row`；测试硬编码令牌 → 全改运行时随机生成。
- 处置后：P0 = 0、P1 = 0（全部 fixed）；P2/P3 全部 `fixed` 或有据 `justified`（如 A-1 主干既有卡死守卫死代码不改共享 `TaskCenter`、E1 根因不虚构）；门禁 10 的 grep 实测为 `0`。
