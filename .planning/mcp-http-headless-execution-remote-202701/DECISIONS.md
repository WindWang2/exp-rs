# DECISIONS — mcp-http-headless-execution-remote-202701

记录格式：每条 = 背景 / 选项 / 取舍（Autonomy default 引用）。GOAL 已预裁的项标注 [GOAL default]。

## D-1 复现基线的输入栅格生成方式 [GOAL default #4/#5 派生]

- **选项**：(a) 用 GDAL CLI 现生成；(b) 用 C++ 测试内生成；(c) 用仓库 `data/samples/` 现成小栅格。
- **取舍**：**(c) + (a) 兜底**。`data/samples/landsat_sample.tif` 已存在（`data/pipelines/README.md` 指明）；复现与 e2e 用例将其复制进临时 workspace；缺失时用 `gdal_translate`/CLI 生成最小栅格。测试仍以"用例内生成"为原则（r50 在 Node 侧构造最小 GeoTIFF 或调用仓库样例），不新增依赖。
- **实测落点**：未依赖 `data/samples` 文件——r50 用 `gdal_create` CLI 在临时 workspace 内生成 16×16（退出用例 2048²）GTiff 并写最小 `*_MTL.txt`；C++ 用例用 GDAL `GTiff` driver `Create` + `RasterIO` 写非均匀像元并写 MTL，全部用例内生成。

## D-2 E1 修复位置的根因归属路由 [GOAL default #2]

按 GOAL 预裁执行：宿主接线 → `src/app/main.cpp` `--mcp-http` 段；会话绑定 → 会话实例；引擎 → `task_center*` / `jobs/**`。根因定位结论记 BASELINE.md，修复位置随根因。

## D-3 E2 样例 vs 校验器 [GOAL default #2 派生]

- **选项**：(a) 改样例（steps 补 `id`）；(b) 放宽校验器（缺 id 自动生成）。
- **取舍**：**(a) 改样例**。`workflowDefinitionFromJson` 的 fail-closed（"step: missing 'id'"，src/workflow/workflow_definition.cpp）是有注释记录的设计决定：依赖引用按 id、checkpoint 恢复拒绝重复空 id。为样例放宽会削弱该防线；样例本就缺 id 字段（为 CLI `--pipeline` 面所写），补齐 id 是对齐而非妥协。校验器行为不变，`data/pipelines/README.md` 同步注明 run_workflow 需要的 id 字段。
- **追加（复现实测后）**：样例第 2 步输入改用工作流原生占位符 `$ndvi.output`（不再写字面中间路径）。实测依据：无依赖边时两步并发、第 2 步在 1 s 内因输入缺失失败；占位符经 `inferStepConnections` 自动建立 DAG 边并按上游产物替换，样例 1 s 双步收敛。输入/输出改 workspace 根相对路径——容器校验拒绝 /tmp 字面路径（#3037 期即如此），相对路径在无头会话与 CLI 两面均可直接运行，"按本机数据改路径"的 README 契约保持。

## D-4 E3 非回环接纳条件 [GOAL default #1]

`https://` + `EXP_RS_MCP_HTTP_CA_FILE`（有效）→ 接纳任意 host；`http://` 仍 loopback-only；`https://` 无 CA 文件 → 非回环 host 类型化拒绝（错误信息指向 `EXP_RS_MCP_HTTP_CA_FILE`），回环 host 无 CA 仍接纳（既有行为不变）。证书主机名校验照 Node `https` 既有规则（`checkServerIdentity` 默认开启、不放宽）。主机名不做白名单 [GOAL default #2]。

## D-5 远程形态 e2e 的连接目标 [GOAL default #5]

服务端绑定本机非回环地址（`192.168.31.130` 等本机地址），客户端仍从本机发起连接——"只连接本机"约束满足，同时真实演练非回环端到端路径。

## D-6 测试目标的 C++ 侧落点 [GOAL default #3]

新建 `tests/test_mcp_http_headless_execution.cpp`（独立目标，TEST_PREFIX `test_mcp_http_headless_execution::`），不并入既有桥接/会话测试文件——用例需要真实 bridge + TaskCenter + 磁盘工作区，体量大；独立目标让 `ctest -R 'headless_execution'` 匹配明确。`tests/CMakeLists.txt` 只追加注册行。

## D-7 E1 用例对 stdio 对照的断言方式（审查 SP-4 后修订）

- **原取舍**：C++ 用例不跑第二个进程形态（stdio 语义由既有套件覆盖）；HTTP 形态由 C++ 套件钉住。
- **修订（审查 SP-4 指出原"r50 复核"名不副实——当时 r50 并无 stdio 腿）**：在 r50 增加已提交的真实进程用例 `stdio parity: the same request yields the same get_execution_status payload shape over stdio and HTTP`：两个独立临时 workspace（避免两个进程共享治理库）各跑 `rs:radiometric_calibration` 到 `completed`，断言两侧 `get_execution_status` 载荷的**键集合、`result` 键集合、`status`、`result.unit`、`asset_id` 存在性 `deepEqual`**，并断言两个进程各自干净退出（HTTP 经 SIGTERM 退出码 0，stdio 经 stdin EOF 退出码 0）。代码路径同一性（同一 `handleExecuteAlgorithm` / `dispatchToolCall` / `executionStatusResponse`）继续由 BASELINE §3/§5 记录。

## D-8 acceptance 新行的 runner 形态

`mcp_http_headless_execution` 行 runner = `_node_bridge_runner(["pi/test/r50_headless_execution_e2e.test.mjs"], [用例名…])`，与 r48/r49 行同构；preflight yield 段同步加行；`missing` 判定用 `sicnu_geo_rs` 二进制存在性（与 r48/r49 一致）。

## D-9 master 构建断裂的最小修复入轨（Write scope 例外）

- **背景**：基线 `5dcd616996` 的 `rs_processing_providers_qgis` 目标不编译——`90181ed25c`（#3050 载荷）引入局部变量 `slots`，在未定义 `QT_NO_KEYWORDS` 的 TU 里被 Qt 空宏吞掉（`raster_calculator.cpp`、`band_math_algorithm.cpp` 各 3 处，`-fsyntax-only` 逐字节参数复现）。独立佐证：`exp-rs-master-full-suite-certification-202701` 收尾报告同结论并按启动条件停跑。
- **选项**：(a) 等 Batch-01 或认证 track 修复；(b) 本 track 修——最小改名入轨，PR_BODY 顶部申报。
- **取舍**：**(b)**。无在途 track 认领该修复（认证 track 已停跑，Batch-01 已合入收尾）；不修则本 track 全部工作包无法交付（构建是一切前置）；修复为纯改名（语义零变化），并在两处留注释说明为何不得叫 `slots`。范围外事实记 EVIDENCE OUT_OF_SCOPE / PR_BODY `P0 (out of scope)`。
- **结果（rebase 时）**：主干已由 #3054 的 `b8eb966d54` 以完全相同的改名（`bandSlots`）修复；本 track 的 `e6493cc95b` 按 master 版本解决并丢弃，PR diff 不含 Write scope 外的源码改动。PR_BODY 顶部改为"P0 (out of scope)：已在主干并行修复，本 PR 不携带"。

## D-10 产物提交通知的延后查录（E4 缺陷修复，`src/agent/mcp_server.cpp`）

- **背景**：实测通知腿为 0——`OutputCommitter::commitImpl` 先 `registerSource`（同步发 `assetAdded`）后 `attachDerivationRecord` 写 provenance，而记录快照需要 provenance 才能构成 → 事件时刻查录落空。既有 C++/Node 用例均直驱 `notifyOutputEvent`，从未经过真实顺序。
- **选项**：(a) committer 内重排（先写 provenance 再 registerSource）——attachDerivationRecord 需要注册返回的 assetId，先有鸡还是先有蛋；(b) 让 assetAdded 的记录查询延后一个事件循环轮（QueuedConnection、context = 会话实例）；(c) 引入新信号。
- **取舍**：**(b)**。最小且确定：提交栈单线程完成 provenance 写入后才回到事件循环，队列调用必然晚于 provenance；不动 committer 的提交语义（选项 a 会改动注册/派生的原子边界与既有测试面）；不新增信号面（选项 c 超出本 track 需要）。回归 = C++ 第 5 用例（真实 commit → SSE 帧）+ r50 真实进程推送腿。

## D-11 `--mcp-http` 真实进程的优雅退出触发（审查 #1 R1 修复）

- **背景**：审查 #1 核实修复前 `--mcp-http` 分支只有 `app->exec()`，进程内无人调 `quit()`，`src/app` 无 SIGINT/SIGTERM handler——stdio 靠 stdin EOF（`QThread::finished → quit`）离开 `exec()`，HTTP 宿主在真实进程里被 SIGTERM/SIGINT 直接按默认处置杀死，`exec()` 之后的 `TaskCenter::shutdown()` / 引擎有界 join 排空链根本走不到。这正对 GOAL 第 70 行「退出时在途任务 → 排空（有上限，默认 5 秒），超时的任务被取消并记录」与 gate 2「进程正常退出」。
- **选项**：(a) `std::signal` handler 里直接调 `QCoreApplication::quit()`——`quit()` 非 async-signal-safe，信号可能落在主线程持 Qt 内部锁处造成死锁；(b) self-pipe：handler 只 `::write` 一个字节到管道写端并把两个信号恢复 `SIG_DFL`，主线程 `QSocketNotifier` 收到可读事件后 `app->quit()`；(c) `QUnixSignalNotifier`——本机 Qt 6.12.1 安装的头文件目录中没有该公开头（`find /usr/include -name 'qunixsignalnotifier*'` 为空），且项目 CMake 下限为 Qt 6.8，不能依赖未随发行版提供的头。
- **取舍**：**(b)**，放在 `src/app/main.cpp` 的 `--mcp-http` 分支内（Write scope 明确允许 `--mcp-http` 段宿主接线；`#ifdef Q_OS_UNIX` 保护，stdio 分支零改动）。`::write` 与 `std::signal` 均为 async-signal-safe；一次信号后恢复 `SIG_DFL` 使第二次 Ctrl-C/SIGTERM 在排空卡住时仍能立即终止进程；`QSocketNotifier` 父对象为 `app`，正常路径显式 `delete` 并 `close` 两端 fd。排空复用 `exec()` 之后既有的共享序列（不另造第二套排空权威）：`StudyThreadRegistry::drain(90s)` → `TaskCenter::shutdown()`（先 `cancelAllForShutdown` 再引擎 join，引擎默认 join 上限 `m_shutdownJoinTimeoutMs = 5000` ms）→ 引擎 shutdown → 正常 `return`（退出码 0）。
- **验证**：r50 新增真实进程用例（2048² 栅格使任务在收到 SIGTERM 时确为 `running`）断言 `exit.signal === null`、`exit.code === 0`、排空耗时 ≤ 10000 ms；r50 全部真实进程用例的收尾均断言退出码 0。r45/r48/r49 的清理同样发 SIGTERM——其既有断言不检查退出码（清理路径），gate 1 要求这些套件 100% 通过（见 EVIDENCE Phase 5）。

## D-12 审查后非空化修正与范围外项处置

- **退出卡死守卫（审查 #2 A-1 / A-2，P2）**：主干上 `TaskCenter::shutdown()` 已调用 `JobEngine::shutdown()` 并丢弃其卡死计数，引擎 sticky `m_terminated` 使 `main.cpp` 随后的 `JobEngine::shutdown() > 0` 守卫恒为假（`"MCP shutdown refused"` 死代码）。**不在本 track 改 `TaskCenter::shutdown()`**——改它会同时改变 stdio 与 GUI 的退出路径（超出"stdio 行为不变"边界）；记入 EVIDENCE OUT_OF_SCOPE 与 ADR 0227 Consequences。测试侧删去 `REQUIRE(JobEngine::shutdown() == 0)` 空断言，改为断言引擎状态 `isTerminated()`。
- **排空断言非空化（A-2）**：`SlowCancellableOperator` 新增参数 `cancel_delay_ms`——见到 cancel 标志后再运行指定时长才抛 `Cancelled`（模拟只能到安全点才能停的安全关键算子）。排空用例传 `1500` ms，断言 `1400 <= shutdownMs <= 5000` 且任务终态 `Canceled`、`liveCount == 0`：若排空不等待在途任务就会立即返回，下限断言失败。
- **会话隔离断言补齐（gate 6 / ST-8）**：C++ 第 2 用例改为 `two concurrent HTTP sessions receive only their own progress and results`——两个会话各开 SSE，提交时带各自 `_meta.progressToken`（随机生成），断言两侧都收到 `notifications/progress` 且各自 SSE 含自己 token、不含对方 token，结果声明路径与 `_committed.tif` 也各自对应（TaskCenter 任务 id 进程全局、互相可 poll 是既有设计，在注释写明）。
- **E3 用例 skip 与零请求语义（ST-1 / G-2）**：3 个端点拒绝用例在解析/准入阶段即失败、从不拨号——改用 RFC 5737 文档保留地址 `203.0.113.10`（不可路由文档地址；超时 <5 s 佐证未拨号），不再依赖本机是否有非回环地址，也不再需要 openssl 或假服务器；唯一需要绑非回环地址的假服务器握手用例把裸 `return` 改为 `skip:` 选项（node:test 里裸 `return` 会记为 PASS）。
- **推送与 MIME 断言精确化（G-1 / SP-6）**：r50 `runExecutionLeg` 同时服务回环与远程两形态，统一断言收到 `method === "notifications/resources/updated"` 且 `params.uri` 精确等于 `exp-rs://outputs/<executionId>/<assetId>` 的通知，`params.kind === "created"`、`params.assetId` 相符，`resources/subscribe` 返回对象，`resources/read` 的 `entry.mimeType === "image/tiff"` 且 blob 存在、sha256 与磁盘一致；C++ 第 5 用例把 SSE `data:` 行解析成 JSON 后按 `method` 取帧再断言 `params` 字段（不再做裸字节子串匹配）。提交结果未断言 `skip:` 条件外的通过——`not-executed` 永不计 PASS。
- **令牌临时材料（SP-3）**：r50 全部令牌改 `crypto.randomBytes(32).toString("hex")`，C++ 改 `QUuid::createUuid()` 去横线（≥ kMinTokenBytes=16）；令牌只在测试进程内存与 0600 临时文件里，不打印、不进证据。`mcp_bridge.ts` 构造器 CA 注释按实际行为更正（仅在设置了 CA 时不回退系统信任库；回环 https 无 CA 用默认信任库属 ADR 0225 既有行为，E-1）。
- **验收矩阵 `required_tests` 精确匹配修正（自审发现）**：`_node_bridge_runner` 在 `--row` 实跑时用 `name not in passed_names` 做**精确字符串匹配**（`_node_test_names` 解析 `✔ <name> (<ms>ms)` 与 `ℹ pass N`），而 `--preflight` 只探测 `sicnu_geo_rs` 二进制存在性、不跑 runner——原行里 4 个 `required_tests` 有 3 个与 r50 实际用例全名不相等（如 `serves the same leg` vs `serves the same execution leg`），一旦跑 `--row` 必报 `required test(s) not observed passing`。已全部改为 r50 当前 5 个核心用例的逐字全名，并纳入 `required_tests` 使行证据覆盖 SIGTERM 排空。
- **误报不采纳项（记录理由）**：审查 #3 (c) 要求 E1 根因"指到文件与函数"——E1 现象在本机不复现，不虚构根因；已在 BASELINE §3/§5 指到具体文件与函数做两形态对照、说明 stdio 为何不受影响（共享同一执行链）并交付复现与钉住用例（GOAL 第 140 行兜底）。ADR 0227 把"断裂窗口从未完整编译"明确标为推断而非已证根因。

## D-13 恢复 `overflowProbe` 的 POSIX 探针实现（上游 `90181ed25c` 引入的 pre-existing 测试回归）

- **背景（实测事实，非推测）**：rebase 后树上跑 gate 1 六族 `ctest` 得 79 匹配、78 passed / 1 failed——唯一失败是 `test_mcp_http_network_posture::per-origin connection slots` 的 `REQUIRE( overflowProbe( fixture.port(), 5000, ninthReply ) )`（:728，`overflowProbe` 返回 false，0.51 s）。单独 `ctest -R 'per-origin connection slots'` 复跑仍失败（非 flake）。
- **A/B 对照（纯主干、不含本 track 任何提交）**：取相邻 master 认证 worktree 已编好的二进制 `../exp-rs-master-full-suite-certification-202701/.build/linux-dev/tests/test_mcp_http_network_posture`（其 HEAD `8161440462`，纯 master）在同一台机器、同一时刻以过滤条件 `per-origin connection slots*` 运行——**同样 `FAILED` 于 `:728`，`assertions: 10 | 9 passed | 1 failed`**。本 track 的 `src/` 改动（`mcp_server.cpp` 通知查录、`main.cpp` `--mcp-http` 信号退出）也不链接进该测试的生产逻辑（`main.cpp` 属于可执行目标而非被链接库，`handleOutputAssetAdded` 在零资产注册用例中不触发）。结论：100% 上游既有失败，非本 PR 回归。
- **根因（commit + 代码证据）**：`git diff 90181ed25c~1 90181ed25c -- tests/test_mcp_http_network_posture.cpp` 显示 #3050 载荷把 `overflowProbe` 从 POSIX `::socket`/`::send`/`::recv(MSG_DONTWAIT)` 改成了 `QTcpSocket`（注释称为了 MSVC），却未删改 `TEST_CASE` 体内 :723-727 的原注释——该注释逐字写着 *"The overflow probe is a raw POSIX socket … A kernel-level socket keeps the bytes regardless of event ordering"*。服务端溢出路径（`mcp_http_bridge.cpp:896-920` `onNewConnection`）对第 9 个连接写 503 并 `disconnectFromHost()`，此时连接里还有未读的部分 POST 字节（`Content-Length: 99` 只收到 `{x`），内核在 FIN/数据后跟随 RST；Linux 上 POSIX `recv` 先交付已排队的 503 字节，`QTcpSocket` 则在套接字错误/关闭转移时先丢弃内部读缓冲或来不及进入 `ConnectedState` 就落到 `UnconnectedState` 返回 false。
- **选项**：(a) 不动测试，gate 1 六族维持 78/79 红（违反 gate 1「运行 100% passed」）；(b) 改生产 `mcp_http_bridge.cpp` 的 503 关闭行为（如先 drain 未读字节再关）——违反 GOAL 默认姿态「上限语义不变」与 `mcp_http_bridge.*` 非本接线用途的边界；(c) 只修 `tests/test_mcp_http_network_posture.cpp` 顶部的 `overflowProbe` 辅助函数（不是 `TEST_CASE` 用例体），`#ifndef Q_OS_WIN` 恢复原 POSIX 实现、`#ifdef Q_OS_WIN` 保留 `QTcpSocket` 以兼容 MSVC，并用脚本证明从第一个 `TEST_CASE(` 到文件末尾与 `origin/master` **逐字节一致**。
- **取舍**：**(c)**。Write scope 明确包含 `` `tests/**`（新增与修改的用例…）``，read-only 清单不含该文件；gate 1 禁止的是「既有**用例体**被改写」——所有 `TEST_CASE` 体（含全部断言与那条 POSIX 注释本身）逐字节不动、零放宽，恢复的是用例体自己所声明假设的探针机制。不碰生产桥接代码。同步在 PR_BODY 与 EVIDENCE 显式披露该测试文件的唯一 hunk 位置（全在第一个 `TEST_CASE` 之前）与 master 二进制 A/B 失败证据。同时把 local-gate `--fast` pin-impact 映射到的 22 个测试目标（`ndvi_smooth.json`、`docs/headless/README.md`、`mcp_bridge.ts`、`mcp_server.cpp`、`main.cpp`、`tests/CMakeLists.txt` 被既有测试以路径字符串钉住）与 local-gate 默认 12 个目标一并合进同一次 `cmake --build` 预构建，避免 local-gate 的 pin-impact 以 `<exe>_NOT_BUILT` 占位失败。

## D-14 r50 执行腿输入尺寸取 800×800 以消除 subscribe-after-submit 竞态

- **现象**：r50 整套连跑中 `stdio parity` 腿有一次在 10 s 推送窗口内未等到 `notifications/resources/updated`（断言打印 `got notifications` 的诊断已保留；同进程其余推送断言与同条件 `--row` 随即 10/10 通过，单独连跑 `stdio parity` 8/8 通过）。
- **根因（时序分析）**：测试顺序为 `execute_algorithm`（立即返回 `task-N`）→ `resources/subscribe`（uri 依赖返回的 `executionId`）→ 轮询。`OutputSubscriptionTable` 仅允许订阅 `{executionId}` 或 `{executionId}/{assetId}`（`recent` 与根集合均拒绝），因此订阅**无法**在拿到 `executionId` 之前发出。而 `execute_algorithm` 的 worker 在提交线程内联 `flushPendingLaunches` 后即开始执行，16×16 小栅格在校准算子上几十毫秒即可完成并 commit；若此时客户端为新 TCP 连接（bridge `agent: false`）发送 `resources/subscribe` 的耗时与服务端主线程排队超过任务完成时间，则推送发出时订阅尚未建立。按 ADR 0225 的「不补发（Last-Event-ID 是簿记非重放）」契约，错过即不重发——这是测试触发时序与订阅粒度的竞态，不是推送实现丢帧。
- **取舍**：把 `runExecutionLeg` 的输入改为 800×800（Float32 单波段落盘约 2.5 MB，远低于 `resources/read` 8 MiB blob 上限），使任务执行约 0.2–0.5 s（仍远小于 60 s 上限），而 `resources/subscribe` 在提交应答后毫秒级发出，订阅先于 commit 建立有充足余量。比"失败后重发订阅再触发一次任务"更诚实（重试式断言会掩盖真实丢帧）；推送精确断言本身（method、`params.uri`、`kind:"created"`、`assetId`）零放宽。
- **验证**：改动后 r50 整套连续跑 **5 次，全部 exit 0、pass 10 / fail 0 / skipped 0（50/50）**；验收行 `--row` 在最终 r50 上重跑 `passed (1/1 passed)`。

## D-15 gate 9 `local-gate.sh --fast` 在主干既有失败面前的诚实处置

- **实测**：逐字 `bash scripts/local-gate.sh --fast` 在 build3 之后单独串行运行，结果 `configure PASS`、`build PASS`（单 ninja 全量遍历成功，退出码 0）、`ctest FAIL`（匹配 292、通过 290、失败 2）、`node PASS`（183 用例 0 fail）、`translations FAIL`（4 条）、`words PASS`、`github PASS`，总退出码 **1**。定向 `--skip build --tests` 的 local-gate 中 **ctest 步 PASS（84/84 100%）**（仅 translations 同因 master 失败）。
- **三组失败的 A/B 归属（全部只读证明）**：两个 ctest 失败为 `Scheduler-forming`（5 个未授权线程构造文件来自 `b8eb966d54`/`d65f4cb4c8`，`src/app/session/**` 在 GOAL Read-only 内）与 `environment stamping`（`origin/master` 文本上 `qmlPos` 27175 行之后唯一的 `add_executable`/`sicnu_discover_tests` 是上游 #3055 的 `test_raster_histogram_page` 行 27211/27227；本 track 块在 4730 行、`tests/CMakeLists.txt` 零删除）；translations 4 个缺失串来自上游 `2e3a489f9e` 的 `src/app/classification/qgsclassificationmainwindow.cpp`（我们 `src/gui`/`src/ui`/`src/core` 与 `.ts` 对 master 零 diff、lupdate 抽取消息集与 master 完全相等）。
- **选项**：(a) 为凑 exit 0 去改 `src/app/session/**` 线程代码（违反 GOAL Read-only）、移动 `test_raster_histogram_page` 在 `tests/CMakeLists.txt` 的行（违反「只追加本 track 注册行」）或把别人 5 个文件塞进 `schedulerAllowlist`（篡改审计白名单）——**全部拒绝**；(b) 改 `scripts/local-gate.sh` 默认选择——Read-only，拒绝；(c) 原样如实记录 plain `--fast` 的 exit 1 与全部摘要，并附 A/B 归属证明与额外的非 master-pre-red 验证（定向 ctest PASS + `--skip` 三项后其余步全 PASS 的 exit 0）。
- **取舍**：**(c)**。诚实报告优先于凑字面绿；不伪造、不越权、不隐瞒。gate 9 的这一子句未满足已在 EVIDENCE、PR_BODY 与最终汇报中明确写明。
