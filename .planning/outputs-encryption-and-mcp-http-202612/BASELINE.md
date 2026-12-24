# BASELINE — outputs-encryption-and-mcp-http-202612

Baseline captured 2026-12-25（GOAL 声明的 capture 日为 2026-12-24，本次为开工复验）。

## 0. master 状态与漂移

- `git fetch origin --prune` → exit 0（无输出 = 无新引用）。
- `git rev-parse origin/master` → `8de0c23f442541b1599363d40c254c8ed5978e65`（2026-12-22，与 GOAL 记录一致）。
- `git log --oneline 8de0c23f44..origin/master` → **空**（无漂移，基线即最新）。
- 本地 worktree：`../exp-rs-outputs-encryption-and-mcp-http-202612`，分支 `zcode/outputs-encryption-and-mcp-http-202612`，基于 `origin/master`。

## 1. gh 登录态

- `gh auth status` → Logged in to github.com account WindWang2 (keyring)，exit 0。无需 REST 回退，无 UNDETERMINED。

## 2. 开放 PR（读取正文/标题/文件清单，未读取任何检查状态）

`gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName,files` → exit 0，**8 条**：

| PR | branch | title（截断） | files |
| --- | --- | --- | --- |
| #2871 | zcode/security-output-transactions-and-contracts-202612 | fix: OCR 深审未认领 P1 —— 输出事务化、输入信任、生命周期与证据诚实性（21 条） | 62 |
| #2870 | zcode/p1-batch4-202612 | P1 批次 4 首批：资源上限/数据诚实 5 项 + #2773 误报甄别 | 100 |
| #2869 | zcode/p1-batch3-202612 | P1 批次 3：engine 数值/契约/数据丢失簇 18 issue | 34 |
| #2868 | zcode/pi-sdk-1-11-and-probe-readiness-202612 | feat(pi): SDK 1.10.0 → 1.11.0、Windows 发布探针脚本修复、原生运行时响应上限（#2847） | 46 |
| #2867 | zcode/foundation-test-portability-and-provenance-202612 | test: 测试可移植层与 Windows 构建解锁、测试诚实性修复、运行历史 provenance 与导出/验证契约 | 55 |
| #2866 | zcode/security-network-and-credentials-202612 | fix(security): 网络边界与凭据收口 —— SSRF 信任边界、响应接收上限、URL 脱敏 | 35 |
| #2864 | zcode/p1-batch2-202612 | fix: P1 批次 2 — 数据丢失事务化 + SSRF/凭据脱敏 | 15 |
| #2863 | zcode/p0-batch-202612 | fix: OCR 深审 P0 全部 14 项 + P1 首批 17 项 | 56 |

并集去重后 **335 个文件**。无任何 PR 覆盖本 GOAL Mission ≥ 50%（8 条均为 P0/P1 修复与 pi/foundation 线，无一交付导出加密或 MCP HTTP 传输）。

## 3. OWNED_BY_OPEN_PR（与本 track 相关的交集）

| 文件 | 持有 PR | 本 track 处置 |
| --- | --- | --- |
| `src/processing/framework/output_export.h` | #2867 | 只读（调 origin/master 公开接口） |
| `src/processing/framework/output_export.cpp` | #2867 | 只读 |
| `src/agent/mcp_server.cpp` | #2870, #2867 | 只读（不改；桥接走子类覆写 virtual seam） |
| `src/agent/mcp_resources.cpp` | #2870 | 只读 |
| `src/cli/outputs_commands.cpp` | #2870, #2867 | 只读 |
| `src/cli/cli_commands.cpp` | #2863 | 只读；`outputs pack/unpack` 分发接线 = **后续项** |
| `src/app/main.cpp` | #2870 | 只读；`--mcp-http` 入口接线 = **后续项** |
| `tests/CMakeLists.txt` | #2871, #2868, #2867, #2866 | **被持有，但 GOAL Write scope 显式包含其"注册行"**；Completion gate 1/2/4 要求新测试可运行 ⇒ 必须编辑。按 GOAL 优先级（Write scope 明文 > 交集规避）执行，仅追加注册块、不改既有行，记 DECISIONS.md D-4；gate 7 交集核验如实报告 |
| `CHANGELOG.md` | #2871, #2867, #2866（子代理 #3 复核补充） | **受裁例外 #2（自我裁定）**：不在 Write scope 明文清单，但逐 track 顶部 `## [Unreleased]` 段是仓库既定惯例。仅追加新段、不动既有行（Phase 7 审查 F-1 修正后 `git diff origin/master -- CHANGELOG.md` 为纯新增，0 删除行）；声明记 DECISIONS.md D-4 修订 |
| `.gitignore` | #2871（子代理 #3 复核补充） | **受裁例外 #3**：runbook 第 2 步明文要求的三行 `.planning/…` 白名单（GOAL runbook 自身授权）；仅追加行 |
| `src/app/main_window_docks.cpp` | **不在并集** | 可加唯一调用点（WP C） |
| `src/processing/CMakeLists.txt` / `src/agent/CMakeLists.txt` / `src/app/CMakeLists.txt` | **不在并集** | 可注册新文件 |
| `resources/translations/*.ts` | **不在并集** | 可改（单文件 `sicnu_zh_CN.ts`） |
| `docs/cli/outputs.md`、`docs/agent/mcp-resources.md` | **不在并集** | 可扩充（master 已存在，非新建） |

## 4. 两项缺口（子代理 #1 复核，origin/master）

- `git grep -l -i -E 'encrypt|cipher|aes|ChaCha' origin/master -- src/processing/framework/output_export.cpp src/processing/framework/output_export.h src/cli/outputs_commands.cpp` → **0 文件**（exit 1）。
- `git grep -l -i -E 'streamable|--mcp-http|mcp_http|McpHttp|QHttpServer' origin/master -- src/agent src/cli` → **0 文件**（exit 1）。
- `git grep -l QTcpServer origin/master -- src` → **0 文件**（exit 1）。
- `output_export.{h,cpp}` 在 master 存在（缺口 = "文件存在但零加密内容"）。

## 5. 接口盘点（只读，origin/master 版本）

### 5.1 `src/processing/framework/output_export.h`（namespace `sicnu::outputs`，Qt-free：std::filesystem/std::string）

- 枚举：`ExportStatus { Success, Partial, TooLarge, InvalidDestination, IoError }` + `exportStatusToString`；`ExportFormat { Native, Cog, Pngw, Kmz }` + `exportFormatFromString/ToString`。
- 常量：`kMaxExportBytes = 2 GiB`、`kMaxExportFiles = 500`。
- 结构：`ExportOptions { maxTotalBytes, maxFiles, stagingRoot, shouldStop, splitSizeBytes, resume, archiveLedger, format }`；`ExportEntry { assetId, executionId, sourcePath, fileName, bytes, sha256, ok, status, error, fromArchive, format, derivedFrom, volumes, volumeManifest }`；`ExportResult { status, manifestPath, entries, copied/missing/failed/totalBytes, error, resumedParts, rejectedParts, notes }`；`SplitManifestPart/SplitManifest`（`sicnu.output-split-manifest/1`）。
- 自由函数（本 track 复用面）：
  - `ExportResult exportOutputsToDirectory(const std::vector<OutputRecord>&, const std::string &destDir, const ExportOptions&)` — 主入口（staging + 原子 rename + `manifest.json`，schema `sicnu.output-manifest/1`）。**不改它**；pack 只加密"已导出的目录"。
  - `std::optional<SplitManifest> parseSplitManifestJson(const std::string&)`、`std::optional<Manifest> parseManifestJson(const std::string&)`。
  - `std::string verifyExportedTree(const std::string &manifestPath)` — 逐条 size+sha256 校验（unpack 后复用，接回校验链）。
  - `std::string sha256HexBytes(const char*, size_t)`、`std::string sha256HexFile(const std::string&)` — 自实现 SHA-256（64 KiB 流式，无 Qt/第三方）。
- 内部实现（`output_export.cpp:243-380`）：`struct Sha256Context` + `sha256Init/sha256Transform/sha256Update/sha256FinalHex` —— 文件局部（未导出）；**本 track 在 output_crypto.cpp 内自带独立的标准 SHA-256/HMAC/PBKDF2 实现（见 DECISIONS D-1），不触碰该文件**。

### 5.2 `src/agent/mcp_server.h`（class `McpServer : QObject`）

- 生命周期：`void start(QCoreApplication*)`（装 StdinReader 线程 + `wireOutputNotifications()`；**HTTP 模式不调用 start**）、`static QString installWorkspaceSandbox()`、`void flushExperimentRecording()`。
- 依赖注入（start 前调用）：`setDataManager(sicnu::data::DataManager*)`（同时注入 mDispatcher）、`setAgentOpsDriver(sicnu::agent_ops::OpsDriver*)`。
- 会话/订阅 seam（phase-3 WP B 预留的"multi-session transport seam"）：`QString resourcesSessionId() const`（构造时 `stdio-<pid>-<seq>`）、`void setResourcesSessionId(const QString&)`（重绑前须 `dropResourcesSession()`，否则泄漏前连接订阅行 R2-11）、`void dropResourcesSession()`、`void notifyOutputEvent(const sicnu::agent::OutputResourceEvent&)`（public 注入口）。
- **传输扩展缝**：`protected void handleRequest(const QVariantMap&)` — 唯一分发入口（同步，返回时本请求的全部应答已发出）；`protected virtual sendResponse(const QVariant &id, const QVariantMap &result)` / `sendError(×2)` / `sendNotification(const QString &method, const QVariantMap &params)` — 基类实现为 stdout JSON 帧输出（`mcp_server.cpp:1574-1659`）。**virtual = 传输子类的覆写点；子类不改 mcp_server.{h,cpp}**（DECISIONS D-7）。
- 初始化门：`m_initialized` 在 `initialize` 处置中置位（`mcp_server.cpp:800`）；未初始化时非 initialize/ping/notifications 请求答 `-32002`（:762）。
- 协议版本：`initialize` 应答固定 `protocolVersion: "2024-11-05"`（:797）。
- 请求入口细节：`onLineRead`（JSON 解析、`__MCP_LINE_TOO_LONG__` 哨兵 = stdio 4 MiB 行上限）、`notifications/initialized`（:870）。
- 附属：`mcpStatusForTask()`、`insertBoundedKeepingNewest<Hash>()`、`struct SearchToolsFacets`。

### 5.3 `src/agent/mcp_resources.h`（namespace `sicnu::agent`，Qt-free）

`kOutputUriScheme="exp-rs://outputs"`、`kMaxResourceBlobBytes=8 MiB`、`kMaxResourcesPage=100`；`OutputResourceUri/parseOutputResourceUri`、`listOutputResources→OutputResourcePage`、`readOutputResource→OutputResourceRead`（≤8 MiB base64+sha256，更大回 manifest+chunked-read 提示）、`OutputSubscriptionTable`、`OutputNotificationProjector`。

### 5.4 仓库加密原语既有用法（子代理 #1 实测，修正 GOAL 表述）

- `QCryptographicHash` ~30+ 文件，**全部 Sha256**（个别 auth 遗留 Sha1）；代表：`src/agent/cartography/export_manifest.cpp:23-25`（`sha256OfBytes` = 一次性 hash → hex，锚定 RFC 8785 canonical JSON）、`src/agent/mcp_server.cpp:1831`（artifact_read 1 MiB 分块流式 hash）。
- `QMessageAuthenticationCode`：**仓库 0 用法**（本 track 将是首例）。GOAL 现状表中"`export_manifest.cpp` 等"指的是 QCryptographicHash 用法，非 HMAC。
- 仓库先例：**output_export.cpp 自实现了 FIPS 180-4 SHA-256**（上节）——"实现公开标准算法"在本仓库有明文先例。

### 5.5 Qt 与密码学可用性（本机实测）

- `qmake6 -query QT_VERSION` → **6.12.1**；headers 根 `/usr/include/qt6`。
- QtNetwork **`QPasswordDigestor` 存在**（`deriveKeyPbkdf2(algorithm, password, salt, iterations, dkLen)`）。
- QtCore `QCryptographicHash`/`QMessageAuthenticationCode` 存在。**QHttpServer 不存在**（`/usr/include/qt6` 无 QtHttpServer；cmake 包目录 0 命中）。
- 构建 Qt 组件表（CMakeLists.txt:122）：`Core Gui Widgets Concurrent Network Svg Xml Sql Multimedia MultimediaWidgets Qml QuickWidgets SvgWidgets UiTools Core5Compat Test LinguistTools` —— 无 HttpServer，**有 Network**。
- OpenSSL：项目 CMake/vcpkg.json **0 显式引用**；Qt 自身 `QT_FEATURE_openssl_linked=ON`（Qt 链了 OpenSSL 3+，但项目构建闭包不含它）；本机系统 OpenSSL 开发头 4.1.1 存在。⇒ 引入 `find_package(OpenSSL)` 属新增构建依赖（默认 7 禁止）。
- QCA 在闭包内（vendored qgis_core 认证专用，`WITH_AUTH`/`QCA_INCLUDE_DIR`）——与 auth 路径耦合，不复用（D-1）。

### 5.6 CLI 范式（origin/master）

- 命令族头文件模式（`outputs_commands.h`）：`namespace sicnu::cli { int commandOutputs(const QString &sub, QStringList args, const CliIO &io); }` — sub 为 `list|export|verify|purge|archive|restore`。
- 分发（`cli_commands.cpp:3384`，被 #2863 持有）：`if (command == "outputs") { const QString sub = args.isEmpty() ? QString() : args.takeFirst(); return sicnu::cli::commandOutputs(sub, std::move(args), io); }`；顶层白名单 `kCommands`（:3273）。
- 退出码：`src/sdk/exprs/exit_codes.h` `namespace exprs { Ok=0, GenericError=1, ValidationFailure=2, ExecutionFailure=3, Cancelled=4, MissingDependency=5, InvalidInput=6, RuntimeUnavailable=7 }` + `exitCodeValue()`；经 `io.finish(ok, "outputs", data, exitCode, diagnostics, error, &details)` 输出 envelope，四元组 `CliErrorDetails{exitCode, expected, actual, hint}` + `codeToken() = "E-n:SYMBOL"`。
- `CliIO`（cli_commands.h:82-104）：纯数据 struct（json/jsonLines/quiet/progressJson）+ `reportProgress/reportLog/finish`（实现位于被持有的 cli_commands.cpp —— **shim 不得链接该 TU**，见 D-5）。
- 全局旗标：`extractGlobalFlags`（--json/--json-lines/--quiet/--progress-json，header inline）。

### 5.7 ADR 0211 退出码契约（pin 自 docs/headless/README.md "Exit codes (stable contract)"）

| code | meaning |
| --- | --- |
| 0 | success |
| 1 | unclassified failure (legacy value preserved) |
| 2 | validation failure (schema/contract) |
| 3 | execution failure (operator/workflow step failed) |
| 4 | cancelled (SIGINT/SIGTERM or cooperative cancel) |
| 5 | missing dependency (unknown algorithm/model/plugin) |
| 6 | invalid input (malformed arguments/unreadable files) |
| 7 | runtime unavailable (core failed to initialize) |

ADR 0211 另决定：CLI 与 agent/MCP 两套 error contract 不收敛，双向走 adapter；`api_version` 3.0 形状永不变。

### 5.8 MCP Streamable HTTP 传输规范摘录（spec 2025-06-18 basic/transports，粘入备查）

- 服务器 **MUST** 提供单一 MCP endpoint（同时支持 POST 与 GET）。
- 安全（**本 track 直接相关**）：1) 服务器 **MUST** 校验进站连接的 `Origin` 头（防 DNS rebinding）；2) 本地运行时 **SHOULD** 只绑定 `127.0.0.1`；3) **SHOULD** 实现鉴权（本 track 以"仅回环 + 单客户端会话"替代，见 GOAL Mission 与 DECISIONS D-7）。
- POST：每个 JSON-RPC 消息 **MUST** 是一个新 POST；`Accept` **MUST** 同时列 `application/json` 与 `text/event-stream`；body **MUST** 是单个 JSON-RPC request/notification/response。
  - 输入为 response/notification：接受 ⇒ **MUST** 返回 `202 Accepted` 无 body；不接受 ⇒ HTTP 错误码（如 400），body **MAY** 为无 id 的 JSON-RPC error。
  - 输入为 request：**MUST** 返回 `Content-Type: application/json`（单个 JSON 对象）或 `Content-Type: text/event-stream`（SSE 流，含该请求的 response 后 **SHOULD** 关流）。客户端 **MUST** 支持两种。
- GET（服务器→客户端独立流）：`Accept: text/event-stream`；服务器 **MUST** 回 SSE 或 `405`。SSE 流上 **MUST NOT** 发 response（除非 resumability 重放）；**MAY** 发 request/notification；任一方 **MAY** 关流。多连接时 **MUST NOT** 跨流广播同一消息。
- 会话：`Mcp-Session-Id` **MAY** 在 initialize 应答头中分配；ID **SHOULD** 全局唯一且密码学安全、**MUST** 仅含可见 ASCII（0x21–0x7E）；客户端此后 **MUST** 携带；要求会话的服务器对缺失头的请求 **SHOULD** 回 `400`；会话终止后含该 id 的请求 **MUST** 答 `404`；客户端结束会话 **SHOULD** 发 `HTTP DELETE`（服务器 **MAY** 答 405 表示不允许——本 track 允许，答 200）。
- `MCP-Protocol-Version` 头：后续请求 **MUST** 携带；缺失时服务器 **SHOULD** 视为 `2025-03-26`；无效/不支持的版本 **MUST** 答 `400`。
- 通知（如 `notifications/initialized`）经 POST 上行 ⇒ 202；服务器通知经 GET SSE 下行。

### 5.9 测试注册范式（tests/CMakeLists.txt）

- Qt-free framework 测试（`test_mcp_resources`/`test_output_archived_read`/`test_output_export_convert`/`test_stac_publish`，:2058-2129）：`add_executable` + **源内联框架 TU**（output_catalog/output_export/output_retention.cpp）+ `Catch2::Catch2WithMain + Qt6::Core + jsoncpp + Sicnu::Geospatial` + `sicnu_discover_tests(TEST_PREFIX "<name>::")`。**本 track 的 test_output_crypto / test_export_archive 照此**。
- MCP 测试（`test_mcp_server`，:3969）：`add_executable(test_mcp_server test_mcp_server.cpp ../src/agent/mcp_server.cpp ../src/app/shell/processing_job_adapter.cpp)` + 链 `sicnu_agent sicnu_processing sicnu_task_center sicnu_data Sicnu::experiment Sicnu::experiment_bridge GDAL::GDAL Sicnu::agent_ops (+sicnu_operators, jsoncpp)`。**test_mcp_http_bridge 照此并源内联新增 mcp_http_bridge.cpp + 链 Qt6::Network**。
- CLI e2e（`cli_outputs`，:10499-10545）：`cli_outputs_fixture` 构建受管项目（FIXTURES_SETUP）→ `add_test(NAME cli_outputs COMMAND python3 cli_outputs.py $<TARGET_FILE:sicnu_geo_rs_cli> <fixture-dir>)`。**cli_outputs_crypto 照此范式，但驱动 shim（D-5），无 QGIS fixture 需求**。
- `sicnu_add_test(NAME)` 为重装 Catch2 目标（链全库族）——本 track 不用（新测试均可轻链接）。

### 5.10 其余落点盘点

- `docs/cli/outputs.md`（存在）、`docs/agent/mcp-resources.md`（存在）→ 扩充；`docs/security/` **不存在** → 首次创建；`docs/adr/` master 最高 **0214**（0213 两篇撞号为已知既成），**0215/0216/0217 在 master、8 条 PR、全部本地分支均未出现**；按 GOAL default 3 取 **0217**（0215/0216 视为前两波预留，D-3）。
- `src/app/dialogs/`：82 文件（41 对），命名 snake_case 文件 + PascalCase 类；注册为 `src/app/CMakeLists.txt` 平铺源列表逐行追加（:304-306 例）。
- `resources/translations/`：仅 `sicnu_zh_CN.ts`（+ 编译产物 .qm）；`scripts/check_translation_freshness.py` 以 lupdate 重生成比对做门禁（exit 0=fresh / 1=fail / 2=无 lupdate）。
- 宿主并行度/资源：16 核共享主机；`cmake --list-presets` → `linux-dev`（无 `build-dev`，D-8）。

## 6. 既有回归面（gate 6 家族）

`test_output_catalog`、`test_output_export`（`test_output_export_convert` 等同族）、`cli_outputs`。本 track 不触碰 output_export/output_catalog ⇒ 预期绿；如有 master 预先存在的红，逐条标注归属。
