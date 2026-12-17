# BASELINE — feature-notification-center-and-support-bundle

采集时间：2026-12-16 · Linux worktree · 子代理 #1 基线审计（只读，139 次工具调用）+ 主代理核读。

## 1. Git 基线

- GOAL 基线：`239ce0303`（2026-12-16 记录）
- 实际 `origin/master`：`9af771a92533e711a5f28e1cb9066afe0f567cdd`
- 新增提交：`git log --oneline 239ce0303..origin/master` = **60 个**（science/state/workflow/preflight/planner/verification 的 fix 族 + merge 提交）。`git diff --stat 239ce0303..origin/master -- <本 track 写范围>` → **空**，无一触碰写范围。
- 开放 PR：`gh pr list --state open --limit 50` → `[]`（0 个，重试后确认）→ 无重叠、无剔除。

### UNDETERMINED

- `review/swarm-ui-agent-2026-12-08/FINAL_REPORT.md` 不存在（review/ 现仅 findings/operators.md、findings/pi.md 等非 UI 文件）→ UI 缺陷规避改以 `docs/ui-architecture.md` §2（面板所有权）/§4（thin-client 法）/§5（任务结果契约）/§35/§36（同族面板先例）为依据。

## 2. 四类告警来源接口表

| # | 来源 | 接入点（file:line，基线 9af771a925） | 现有告警形态 | 本 track 调用方式 |
| --- | --- | --- | --- | --- |
| 1 | 可观测阈值 | `runtime_observability_dialog.cpp:419-457 evaluateAlerts()`；信号 `observabilityAlertRaised(QString code, QString message)`（.h:67，**现无消费者**）；状态栏 :450 | `ObservabilityAlert{code:"pool_usage"\|"fault_rate", message}`，1 s 轮询、边沿触发（m_lastAlertKey） | 对话框构造内 `connect(observabilityAlertRaised → NotificationStore::instance().append("observability", severity, title, detail))`；保留状态栏行为 |
| 2 | Data Doctor 批量 | `data_doctor_dialog.cpp:444-476 deliverResult()`（summary 已成形 :473；`examinationFinished` :475）；内部错误终态 :478-485 | `sicnu.doctor-report/1`（findings[].severity ok/info/warning/error）；`DoctorBatchItem{path,state,report}` | `deliverResult` 尾部按 findings 最高严重级聚合 1 条 append(source `data-doctor`)；`deliverExaminationInternalError` 也 append error 条 |
| 3 | 保留策略 dry-run | `output_retention.cpp:41-133 evaluateRetention(records, rule, nowMs, dryRun)`；`RetentionPlan{candidates, kept, toArchive, toPurge, markedOrphaned, totalBytes, quotaBytes, dryRun}`（.h:55-68）；**唯一调用方 = CLI `outputs purge --dry-run`**（`outputs_commands.cpp:530`，不在写范围；GUI 无 dry-run 面） | CLI envelope `dryRun/rule/candidates[]/kept/markedOrphaned` exit 0 | `output_retention.cpp` 增设可注入 sink（`setRetentionDryRunSink(std::function<void(const RetentionPlan&)>)`，setter 声明放 `notification_store.h` 的 `sicnu::outputs` 命名空间）；GUI 侧由 dock 装配处注册 → append(source `retention`)。CLI 进程未注册 sink → CLI dry-run 不产通知（诚实记录，见 DECISIONS） |
| 4 | Task Center 失败终态 | `task_center.h:359 markTaskFailed`；终态迁移 `taskUpdated(AlgorithmTaskInfo)`（:534-543，m_mutex 外发射）；单例 `TaskCenter::instance()`（:291）；GUI 接线先例 `main_window_connections.cpp:123-127` | `AlgorithmTaskInfo{taskId, algorithmId, algorithmName, status, errorMessage, cancelReason,…}`，终态谓词 `isTerminalStatus` | `NotificationCenterDialog` 构造内 `connect(&TaskCenter::instance(), &taskUpdated, queued)`：Failed 终态 → append(source `task-center`, severity error)；Canceled 不告警 |

## 3. 治理 DB 写入 API（通知落库的宿主）

- `GovernanceStore`（`src/data/governance/governance_store.h:68`，namespace `sicnu::workspace`）：`open(dbPath, errorOut)` → `sqlite3_open_v2(RW|CREATE)` + `PRAGMA busy_timeout=5000` + WAL；前向容忍（schema_version>1 → 只读）。线程契约（.h:15-19）：单连接 + mutex，thread-affine。
- 建表范式：单条 `BEGIN; CREATE TABLE IF NOT EXISTS …; COMMIT;` 字符串一次 exec（`governance_store.cpp:397-600`）；同范式先例：ExperimentStore（`experiment_store.cpp:138-260`）、ArtifactStore（`artifact_store.cpp:219-242`）。
- 通知表决策：**第二连接**打开同一治理 DB 文件（WAL 多连接安全），自建 `sicnu_notification` 表（`CREATE TABLE IF NOT EXISTS`，不动 `gov_meta.schema_version`）→ 不触碰 `governance_store.*`（不在写范围）且满足"历史持久化到治理 DB"。无 store 打开 → 内存模式 + 面板提示（先例：`main_window_project.cpp:405` "memory-only mode"）。
- 路径解析：GUI `ProjectContext::workspaceService().storePath()`（`project_context.h:63`；`defaultStorePathFor = <projectBase>.governance.db`）；MCP `$SICNU_MCP_WORKSPACE/.exp-rs-governance/mcp.governance.db`（`main.cpp:295-303`）。运行时表：governance 现有 20 表中**无任何 notifications 表**。

## 4. ADR 0211 退出码表（稳定契约，`docs/headless/README.md`）

| code | symbol | meaning |
| --- | --- | --- |
| 0 | OK | success |
| 1 | GENERIC_ERROR | unclassified failure |
| 2 | VALIDATION_FAILURE | validation failure (schema/contract) |
| 3 | EXECUTION_FAILURE | execution failure |
| 4 | CANCELLED | cancelled |
| 5 | MISSING_DEPENDENCY | missing dependency |
| 6 | INVALID_INPUT | invalid input (malformed arguments/unreadable files) |
| 7 | RUNTIME_UNAVAILABLE | runtime unavailable |

枚举：`exprs::ExitCode`（`src/sdk/exprs/exit_codes.h:12-22`）+ `exitCodeValue()`；符号 `exitCodeSymbol()`（`cli_commands.h:34-48`）；四元组 `CliErrorDetails`（`cli_commands.h:55-79`）；写出口 `CliIO::finish(ok, command, data, exitCode, diagnostics, errorMessage, errorDetails)`（`cli_commands.cpp:3205-3247`）。**`doctor bundle` 契约**：0 = 全部成员收齐；6 = 用法错（缺 `--out`/未知参数，照 `data_doctor_commands.cpp:37-45 usageError` 先例）；2 = 部分成功（有 missing[]/脱敏不确定项但 zip 已生成；GOAL autonomy default 2 "部分成功"码 = ValidationFailure，与 env-doctor 降级一致）；3 = zip 或 manifest 暂存写入失败；7 = 暂存目录不可创建（与已发布契约一致）。

## 5. 诊断包收集源事实

| 项 | API / 路径 | 备注 |
| --- | --- | --- |
| env-doctor | `runEnvironmentDoctor(EnvCheckOptions)` → `EnvDoctorReport.toJson()`（`env_doctor.h:39-91`，schema `exp.env.report.v1`） | 纯内存，无 IO |
| Data Doctor 摘要 | 面板批量报告不落盘；修复审计 JSONL 在 AppLocalDataLocation（`sicnu.doctor-audit/1`） | 摘要缺省 → manifest `missing[]`；面板侧经 provider 回调供给最近报告（DECISIONS） |
| receipts | `<installationPrefix>/share/sicnu-geo-rs/{pi-runtime,pi-product,python-runtime}.json`（`pi_process.cpp:68-69`；prepare_*.py 写入） | `sicnu.pi-receipt/1` **不存在**（GOAL 依据有偏差，如实按文件名收集）；node receipt 不存在 → missing[] |
| metrics | `Trace::sink()` → RingTraceSink `snapshot()` 过滤 `event=="agent.run.metrics"`；或 FileTraceSink `activeFilePath()` NDJSON 尾读（`trace.h:75-146`）；字段见 `conversation_metrics.cpp:131-156`（`sicnu.agent-metrics/1` 固定字段，无敏感值） | GUI 内存 sink 或文件 sink 二选一 |
| fault registry | `armedFaults() → ArmedFaultSnapshot{name,mode,remaining,calls,payload}`（`fault_registry.h:74-82`） | 只读快照；payload 可能含测试注入文本 → 一并脱敏 |
| 日志 | trace NDJSON（SICNU_TRACE=1 时 `installFileSinkFromEnv()` 返回活动路径 + .1/.2 轮转） | 尾部 ≤2,000 行/文件；无日志文件 → missing[] |
| 构建身份 | 平台=编译期宏；版本=工程 VERSION；git sha 运行时尽力读取（不可得 → "unknown" 如实记录） | |
| zip | `QgsZipUtils::zip(zipPath, files, overwrite)`（`src/core/qgsziputils.h:59`）+ 原子发布范式 `zipExportedDirectory`（`governance_tools.cpp:1354-1407`：临时 zip → rename） | 不新增依赖 |

## 6. 脱敏规则表（`sicnu.support-bundle/1` 的 `redaction[]` 名单）

| 规则名 | 匹配 | 替换 |
| --- | --- | --- |
| `secret-assignment` | `(?i)(api[_-]?key\|token\|secret\|password\|passwd\|pwd\|authorization\|credential)["']?\s*[:=]\s*\S+`（kv 与 JSON 双形态） | 值 → `<redacted>` |
| `bearer-token` | `(?i)bearer\s+[A-Za-z0-9._~+/=-]{8,}` | `Bearer <redacted>` |
| `home-path` | 运行时实际用户主目录（`getenv("HOME")` / `USERPROFILE`，不硬编码） | `<home>` |
| `endpoint-host` | `https?://host[:port]`、`tcp://host[:port]` 的 host 部分 | `<endpoint>`（保留 scheme） |
| `query-secret` | URL query 中 `(?i)(key\|token\|sig\|signature\|access_token)=值` | 值 → `<redacted>` |
| `email` | RFC 风格邮箱 | `<email>` |

原则：命中不确定 → 一律脱（GOAL default 2）；manifest `redaction[]` 记录应用的规则名；金丝雀测试：合成密钥/令牌/用户路径/endpoint 注入各成员源 → 断言 zip 任一成员字节流不含明文。

## 7. 面板 / UI 先例

- Dock 创建范式：`main_window_docks.cpp:443-451`（DataDoctorDock：objectName、tabify、`dock->hide()`）+ 菜单 toggle :469-496。本 track 不加 `main_window.h` 成员（不在写范围）——dock 以 `findChild` 按 objectName 可达，toggleViewAction 直接入窗口菜单。
- 状态栏瞬时消息范式：`statusBar()->showMessage(msg, timeout)`。
- 令牌：`SicnuUi::Tokens`（design_tokens.h；severity 色 `statusOk/Warn/Error(dark)`、间距 `spacing()`、字号 `kFontBody/Hint/Micro`）。QSS 无 `#…Dock` ID 选择器 → 面板用默认 dock 样式 + 代码内 Tokens。
- 面板所有权（ui-architecture §2）：面板永不触碰其他面板控件；跨面板经 owning service。

## 8. 工具注册面（spatial:notifications）

- taxonomy：`tool_taxonomy.cpp:23-41` `Override{toolId,domain,action}` 闭集（domain `context`、action `read` 先例 `spatial:workspace_summary` :47）→ 新增 `{"spatial:notifications","context","read"}`。
- 只读准入：`agent_tool_host.cpp:91-106 readDiscovery()` QSet 加入 `spatial:notifications`（准入 :680-689 needsApproval、:185-188 目录准入、:829-866 同步执行路由全自动生效）。
- 工具形态：`SpatialTool` 纯虚 6 方法 + `execute(Json::Value) → SpatialToolResult`（`spatial_tool.h:22-118`，jsoncpp）；注册进 `SpatialToolRegistry::registerBuiltinTools()`（`spatial_tool.cpp:66-92`）；MCP 前缀 `spatial:` 已在默认桥接/表面表（`surface_registry.cpp:64`），`mcp_server.cpp` 零改动。
- 文件落点修正：`src/agent/spatial_tools/CMakeLists.txt` **不存在**（agent 库直接列文件于 `src/agent/CMakeLists.txt:183-218`）→ 新工具 TU 列入 `src/agent/CMakeLists.txt`。GOAL 写范围写的是 `src/agent/spatial_tools/CMakeLists.txt`，实际权威文件为 `src/agent/CMakeLists.txt`（同一库目标，等价编辑点，记 DECISIONS）。

## 9. 测试与 i18n 基建

- 全部 Catch2；注册范式：Qt-free `add_executable + sicnu_discover_tests`（`tests/CMakeLists.txt:1735-1751` test_output_retention 范式）；对话框测试 `sicnu_add_dialog_test(...)`（:479-530，:634-646 用例）。`tests/CMakeLists.txt` 现约 15.7k 行，`tests/**` 在写范围。
- Python CLI 子进程范式：`tests/cli_outputs.py`、`tests/cli_data_doctor.py`。
- i18n：`resources/translations/sicnu_zh_CN.ts`；`sicnu_i18n_update`（lupdate -no-obsolete，root CMakeLists:1113-1117）仅为维护目标；门禁 `scripts/check_translation_freshness.py`（新身份必须填译，否则 exit 1）。
- 构建预设：`linux-dev`（`build-dev` 不存在）。

## 10. zip / 库拓扑约束（实现前提）

- `src/cli/CMakeLists.txt` **不在写范围**；CLI 已链接 `Sicnu::qgis_display`（src/app 静态库）→ Qt-free 核心（notification_store + diagnostics_bundle）编入新静态库 `sicnu_notification_core`（定义于 src/app/CMakeLists.txt），由 `sicnu_qgis_display` PUBLIC 链接 → GUI 与 CLI 双向可达，零 CLI CMake 改动。
- `output_retention.h` 不在写范围 → retention sink setter 定义在 `output_retention.cpp`、声明放 `notification_store.h`（`sicnu::outputs` 命名空间前置声明 + `output_retention.h` 仅作类型头包含）。
