# DECISIONS — mcp-http-headless-execution-remote-202701

记录格式：每条 = 背景 / 选项 / 取舍（Autonomy default 引用）。GOAL 已预裁的项标注 [GOAL default]。

## D-1 复现基线的输入栅格生成方式 [GOAL default #4/#5 派生]

- **选项**：(a) 用 GDAL CLI 现生成；(b) 用 C++ 测试内生成；(c) 用仓库 `data/samples/` 现成小栅格。
- **取舍**：**(c) + (a) 兜底**。`data/samples/landsat_sample.tif` 已存在（`data/pipelines/README.md` 指明）；复现与 e2e 用例将其复制进临时 workspace；缺失时用 `gdal_translate`/CLI 生成最小栅格。测试仍以"用例内生成"为原则（r50 在 Node 侧构造最小 GeoTIFF 或调用仓库样例），不新增依赖。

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

## D-7 E1 用例对 stdio 对照的断言方式

stdio 对照不在 C++ 用例里跑第二个进程形态（stdio 语义已有既有套件覆盖）；E1 用例只钉 HTTP 形态的行为 + "返回结构与 stdio 同"（同一段 `handleExecuteAlgorithm` 代码路径，结构等同由代码同一性保证 + r50 端到端复核）。

## D-8 acceptance 新行的 runner 形态

`mcp_http_headless_execution` 行 runner = `_node_bridge_runner(["pi/test/r50_headless_execution_e2e.test.mjs"], [用例名…])`，与 r48/r49 行同构；preflight yield 段同步加行；`missing` 判定用 `sicnu_geo_rs` 二进制存在性（与 r48/r49 一致）。

## D-9 master 构建断裂的最小修复入轨（Write scope 例外）

- **背景**：基线 `5dcd616996` 的 `rs_processing_providers_qgis` 目标不编译——`90181ed25c`（#3050 载荷）引入局部变量 `slots`，在未定义 `QT_NO_KEYWORDS` 的 TU 里被 Qt 空宏吞掉（`raster_calculator.cpp`、`band_math_algorithm.cpp` 各 3 处，`-fsyntax-only` 逐字节参数复现）。独立佐证：`exp-rs-master-full-suite-certification-202701` 收尾报告同结论并按启动条件停跑。
- **选项**：(a) 等 Batch-01 或认证 track 修复；(b) 本 track 修——最小改名入轨，PR_BODY 顶部申报。
- **取舍**：**(b)**。无在途 track 认领该修复（认证 track 已停跑，Batch-01 已合入收尾）；不修则本 track 全部工作包无法交付（构建是一切前置）；修复为纯改名（语义零变化），并在两处留注释说明为何不得叫 `slots`。范围外事实记 EVIDENCE OUT_OF_SCOPE / PR_BODY `P0 (out of scope)`。

## D-10 产物提交通知的延后查录（E4 缺陷修复，`src/agent/mcp_server.cpp`）

- **背景**：实测通知腿为 0——`OutputCommitter::commitImpl` 先 `registerSource`（同步发 `assetAdded`）后 `attachDerivationRecord` 写 provenance，而记录快照需要 provenance 才能构成 → 事件时刻查录落空。既有 C++/Node 用例均直驱 `notifyOutputEvent`，从未经过真实顺序。
- **选项**：(a) committer 内重排（先写 provenance 再 registerSource）——attachDerivationRecord 需要注册返回的 assetId，先有鸡还是先有蛋；(b) 让 assetAdded 的记录查询延后一个事件循环轮（QueuedConnection、context = 会话实例）；(c) 引入新信号。
- **取舍**：**(b)**。最小且确定：提交栈单线程完成 provenance 写入后才回到事件循环，队列调用必然晚于 provenance；不动 committer 的提交语义（选项 a 会改动注册/派生的原子边界与既有测试面）；不新增信号面（选项 c 超出本 track 需要）。回归 = C++ 第 5 用例（真实 commit → SSE 帧）+ r50 真实进程推送腿。
