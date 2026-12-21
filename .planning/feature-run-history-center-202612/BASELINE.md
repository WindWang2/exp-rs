# BASELINE — feature-run-history-center-202612

## 1. Git 基线

- `git fetch origin --prune` → exit 0
- `origin/master` = `07758c42c74ca69b086eec7239b284142fd71fe4`（2026-12-18 merge）
- `git log --oneline 07758c42c..origin/master` → **空**（基线 SHA 即当前 origin/master，无漂移）
- 开放 PR：`gh pr list --state open` → `[]`（0 个）→ **无重叠文件需从写范围剔除**；无 PR 覆盖 Mission ≥50%
- `gh auth status` → exit 0（WindWang2，keyring）

## 2. 引用材料状态

| 材料 | 状态 | 处置 |
| --- | --- | --- |
| `review/swarm-ui-agent-2026-12-08/FINAL_REPORT.md` | **不存在**（本地 + `git ls-tree origin/master review/`） | UNDETERMINED → DECISIONS D-01；Dock 相关要求以仓库现行 Dock 模式为准（§5） |
| `review/swarm-full-2026-11-10/FINAL_REPORT.md` §3.5 #50/#51 | **不存在** | UNDETERMINED → D-01；被引要求（治理 DB 竞争安全、时间戳毫秒精度往返）内联进 Phase 6 审查清单与实现（JSON double 写入 / qint64 读回） |
| `docs/ui-architecture.md` | 已读 | §2 面板所有权、§4 执行 seam、§5 任务/结果 UX、§9 扩展规则、§17 统一处理历史 |
| `src/app/design_tokens.h` | 已读 | `SicnuUi::Tokens`（Light/Dark、status*、spacing、kFont*、kRadius）|
| `docs/agents/goal-template.md` | 已读 | "存在性断言"两命令（runbook 第 6 步）原文已提取 |
| `docs/adr/0211-cli-error-contract-…md` | 已读 | 退出码表见 §4 |
| `.planning/outputs-management-phase2-202612/PR_BODY.md` | 已读 | `sicnu.output-index/1`（executionId→assetIds[]、`queryByExecution` O(1)、原子写、stale 回退重建）；`OutputCommitter::outputCommitted` 成功钩子 |
| `docs/development/pi-product-agent/conversation-recovery.md` | 已读 | 检查点 1 MiB 限制、凭据 scrub（`CHECKPOINT_REDACTION_FAILED`）、恢复不重放、绑定校验——分支/导出一节在此文件追加 |
| ADR 编号 | `ls docs/adr` 复核 | 最大 0212 → **0213 空闲**，`docs/adr/0213-run-history-record.md` 按计划 |

## 3. 既有设施与先例（关键）

- **GOAL 02 通知中心已合入 master**（CHANGELOG [Unreleased] 首节）：
  - `src/app/notification_store.{h,cpp}`：Qt-free `sicnu.notification/1`（nlohmann json、raw sqlite3、mutex、`open()`/`memoryOnly()` 回退、additive 表 `sicnu_notification`、`busy_timeout=5000`、gov_meta schema_version 前向容忍、1000 条滚动剔除）→ **RunRecordStore 直接模板**
  - `src/app/dialogs/notification_center_dialog.{h,cpp}`：QWidget 薄壳、`setStorePathProvider`、`refreshForTests()`、showEvent/hideEvent 轮询 → **RunHistoryDialog 直接模板**
  - `src/app/main_window_docks.cpp:477-527`：NotificationCenterDock 注册（无 main_window.h 成员、objectName findChild 接窗口菜单、`addDockWidget(RightDockWidgetArea)` + `tabifyDockWidget(m_workflowDock, dock)` + `dock->hide()`）→ **RunHistoryDock 注册模板**
  - `tests/test_notification_store.cpp` / `test_notification_center_dialog.cpp`：Qt-free store 测试与 offscreen 对话框测试范式（`ensureApplication()`、`findChild` 驱动）→ **测试模板**
- **既有 `ProcessingHistoryModel`/`ProcessingHistoryPanel`**（`src/app/workbench/`，Workbench 7.0 §17）：TaskCenter+WorkflowRunCoordinator 的**内存投影**，cap 5000，无持久化/无 CLI/无固定/无产物链接/无漂移提示。与本 track 的持久化跨会话运行记录互补不冲突（DECISIONS D-04）。
- **执行身份**：`ExecutionId`（`src/processing/framework/execution_id.h`，header-only，QString wire 形式 `task-<taskId>` 字节冻结；`fromWire` 拒绝引擎 jobId `task-<id>-<uuid8>`）。RunRecord（Qt-free）以 std::string wire 形式存储。
- **CLI 错误契约**（ADR 0211 + `docs/headless/README.md:61-100`）：见 §4。

## 4. CLI 退出码表（粘自 `docs/headless/README.md`，stable 契约）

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

错误格式：text 模式一行 `[E-<exit>:<SYMBOL>] <reason>; expected: …; actual: …; hint: …`；`--json` 模式 envelope `{"ok":bool,"command":…,"error":str?,"data":…,"api_version":"3.0"}` + additive `error_details` 四元组 `{code, expected?, actual?, hint?}`。`history` 子命令缺参 → **E-6:INVALID_INPUT（exit 6）**（Completion gate 3）。

## 5. 接口盘点（子代理 #1 审计 + 主代理 worktree 复核）

> 审计代理读的是主 checkout（master @ `9b8018da1c`，已确认为 `07758c42c` 的祖先=旧树）。两树差异：`tool_call_dispatcher.cpp`/`task_center.cpp`/`conversation_checkpoint_store.h` **未变**（审计锚点直接有效）；`main_window_docks.cpp`(+64)/`agent_copilot_dock_widget.{h,cpp}`(+67/+6)/`cli_commands.cpp`(+10) 有差异 → 涉及这些文件的锚点已在 worktree 重新验证。旧树无通知中心/无 GOAL 02 → 审计的 "notification center 不存在" 结论对旧树成立、对 worktree 不成立（worktree 有 `NotificationStore`，见 §3）。

### 5.1 终态钩子位置表

| 项 | 位置（worktree 验证） |
| --- | --- |
| TaskCenter 终态 exactly-once 回调通道 | `TaskCompletionCallback = function<void(const AlgorithmTaskInfo&)>` task_center.h:289；`addTaskCompletionCallback` task_center.h:407/cpp:1191-1213（已终态则内联即发）；`fireTaskCompletionCallbacks(long)` task_center.cpp:1226-1249，调用点 :556/1560/2093/3395/3622/3757/3883/4119-4121/4180-4182/4217（全部终态迁移汇聚于此）→ **运行记录写入钩子的落点** |
| 终态迁移 | `markTaskCompleted` :3463-3630、`markTaskFailed` :3954-4122、`markTaskCanceled` :4124-4183；无专用 finished/failed/cancelled Qt 信号，终态载体为 `taskUpdated`（:1504 flush） |
| TaskCenter → 通知中心的失败告警 | dock 侧接线（main_window_docks.cpp:473-512，`NotificationCenterDialog::onTaskUpdated`），task_center.cpp 本体干净 → 本 track 的 ≤30 行钩子是 task_center.cpp 唯一改动 |
| Dispatcher 终态 payload | `buildTaskResultPayload(info, …)` tool_call_dispatcher.h:152-154/cpp:842-932（payload 键：algorithmId、taskId、status success/error、output、assetId、verification、errorMessage）；调用链 = TaskCenter completion callback → `tool_call_dispatcher_task_center.cpp:51-87` watcher bridge（`deliverOnAffinity` DataManager-owner 线程）→ **每 dispatcher 终态恰一次**（Phase 1 实施时复核调用次数，若非一次则 DECISIONS 记偏差，改为 TaskCenter 单点写） |
| Dispatcher 提交 | `submit` h:121-122/cpp:674-679；`submitParsed` cpp:681-737（inline interaction/canvas 路径 :697-716 sentinel 9000001 不进 TaskCenter → 不产生运行记录，正确）；`mSourceTag` 于 sink 注入 `request.source`（tool_call_dispatcher_task_center.cpp:48） |
| `dispatchAndAwait` 生产调用点 | 仅 mcp_server.cpp:2649（interaction 类）；算法调用走 submit（mcp_server.cpp:2664）。GUI 对话框/CLI **不经** dispatcher |
| surface 标签词表 | task_center.cpp:2725-2737（`latencyClassForSource`）：`gui/ui/dialog/toolbox/task_panel/module/guided_lab/app/agent/mcp/pi/cli/workflow/plane/dispatcher`；copilot host 设 `request.source="agent"`（agent_tool_host.cpp:409） |

### 5.2 各来源面提交→终态路径（含覆盖结论）

| 来源面 | 提交 | 终态 | 记录覆盖方式 |
| --- | --- | --- | --- |
| GUI 对话框 | 直连 `TaskCenter::enqueueTask`（async_algorithm_runner.cpp:46、sicnu_algorithm_dialog.cpp:682、batch :558） | TaskCenter 终态 | task_center 钩子（source 映射 gui） |
| MCP | `mcp_server.cpp:2664 dispatcher.submit` → ExecutionPlane → TaskCenter | 同上 | dispatcher noted 写或 task_center 钩子（mcp） |
| Pi（内嵌） | PiProcess 协议 → PiConversationRuntime → AgentToolHost（`source="agent"`）→ dispatcher → TaskCenter | 同上 | 同上（agent/pi → pi） |
| Pi（外置桥） | `pi/mcp_bridge.ts:369` → `--mcp` → MCP server → dispatcher | 同上 | 同上（mcp） |
| CLI pipeline | `rs_pipeline_runner.cpp:626-635 submitPipeline` → TaskCenter | 同上 | task_center 钩子（machinery source → 映射限制见 DECISIONS） |
| CLI run | **直连 adapter->execute（cli_commands.cpp:547），不经 TaskCenter/dispatcher，无执行身份** | 直接返回 | **不产生运行记录**（无 executionId 可持久化；DECISIONS/ADR 记录该边界） |

### 5.3 治理 DB 与存储先例

| 项 | 内容 |
| --- | --- |
| WorkspaceService | `openStore(dbPath)` workspace_service.h:51/cpp:114；`storePath()`/`isStoreOpen()`；默认 `<project>.governance.db`（:71/cpp:215）；GovernanceStore schema 单块 DDL（governance_store.cpp:403-598，WAL+busy_timeout=5000），QReadWriteLock lifecycle + per-impl mutex |
| 既有 store 先例（直接模板） | `NotificationStore`（§3）：独立 sqlite3 连接 + additive 表 + gov_meta schema_version 前向容忍（>1 只读拒绝）+ memory 回退 + mutex + 滚动剔除；**本 track 照此新建 additive 表 `sicnu_run_record`，不动共享 GovernanceStore schema**（D-008 同理由） |
| 库归属 | 新建 Qt-free 静态库 `sicnu_run_history_core`（`run_record.*` + `run_record_store.*`，链接 SQLite::SQLite3 + jsoncpp，照 `sicnu_notification_core` 定义 src/app/CMakeLists.txt:11-35 的模式、置于 src/processing/CMakeLists.txt）；`sicnu_task_center` 链接之；adapter 函数（消费 `AlgorithmTaskInfo`）仅用 include-path 依赖，无库环 |
| OutputCatalog | `queryByExecution(executionId, limit, cursor)` output_catalog.h:135（impl :174，反向索引 O(1)，页上限 `kMaxPageSize=200` :91）；`find(executionId, assetId)` :138；OutputRecord 字段 :36-55；终态时 outputCount 从 resultPayload 已提交资产快照取（catalog 查询留面板/CLI 实时路径） |

### 5.4 检查点存储（WP D）

| 项 | 位置 |
| --- | --- |
| 保存/恢复 API | `saveCompleted(binding, checkpointJson)` h:90-91/cpp:375-398；`load(binding)` h:113/cpp:448-458；`markRunStarted` / `recordOwnedExecutions` / `acknowledgeInterruption` h:96-110 |
| 绑定身份 | `ConversationCheckpointBinding` h:14-21：projectId、conversationId、sdkReceiptSha256、toolRevision、systemPromptSha256；`validBinding` cpp:107-111；full restore 五元校验、history-only 仅 project+conversation（cpp:195-202） |
| 版本准入 | pinned 1.8.0→full；legacy 1.7.0→history-only；更新→`checkpoint-newer-than-runtime`；其他→`checkpoint-unsupported-version`（cpp:50-51/78-83/173-177） |
| 存储布局 | 每对 (projectId, conversationId) 一文件：`sha256([projectId, conversationId]) + ".conversation.json"`（cpp:218-222）；sidecar 原子写 + `QLockFile`；生产目录 `AppDataLocation/pi-conversations`（agent_copilot_dock_widget.cpp:620-626）；信封 schema `sicnu.pi-conversation-store/1`、检查点 schema `sicnu.pi-checkpoint/1` 精确键集（cpp:166-172）；限额 1 MiB/256 refs |
| 缺失能力（本 track 新增） | 列出（目录扫描信封）、按检查点派生新会话（fork）、导出——写范围明确允许（"仅新增"） |

### 5.5 副驾驶 dock 与会话（WP D）

| 项 | 位置（worktree） |
| --- | --- |
| Dock/页签 | `AgentCopilotDockWidget : QDockWidget` h:49；QTabWidget `agentCopilotTabs`（cpp:143-144）；tab1 Chat（:145-185）、tab2 Outputs（`ResultsPanelWidget` :191-192）；注册 main_window_docks.cpp:835-870 |
| 会话身份 | `refreshConversationIdentity` cpp:629-668（projectId=`"project-"+sha256(canonicalPath)`，conversationId per-project）；`messageHistory()` h:72；`pruneHistory`+kMaxHistoryMessages=60 h:78-79 |
| 检查点触发 | `markRunStarted` cpp:1120；`finishRunIfIdle`→`requestCheckpoint` cpp:1670-1692；`saveCompleted` cpp:1565；`onRestoreClicked` cpp:819-905 |
| 跳转机制 | 跨面板 = Qt signal/slot + dock raise（`showResultOnMapRequested` → main_window_docks.cpp:875-885 `displayAsset`）；产物页签在 copilot dock 内部 → 运行历史面板跳产物 = 触发 copilot dock `showAgentCopilot()`（:754-757）+ 选中对应 execution 分组（`ResultsPanelWidget` 刷新接线 :395-400，具体信号 Phase 2 细化） |

### 5.6 metrics / 构建布局 / CLI

| 项 | 内容 |
| --- | --- |
| metrics | `agent.run.metrics` TraceEvent（schema `sicnu.agent-metrics/1`，`ConversationMetrics::finish` conversation_metrics.cpp:128-166）→ `Trace`/`RingTraceSink::snapshot()`（trace.h:76-146）；记录内指标 = resultPayload 摘要（运行时查询走 trace，非记录职责） |
| 测试注册 | `sicnu_add_test(NAME)` tests/CMakeLists.txt:209-248 或最小 `add_executable` 模式（:1404-1418 test_tool_call_dispatcher：Catch2+Qt6::Core+sicnu_processing+sicnu_task_center+sicnu_workflow_runtime+sicnu_operators+jsoncpp）；cli e2e 范式 tests/CMakeLists.txt:10009-10062（fixture binary + FIXTURES_SETUP + python + `sicnu_set_test_env`） |
| CLI 分发 | `dispatchCliCommandImpl` 平铺 if 链（cli_commands.cpp:3326-3390），`outputs` 分支模式即 `history` 分支模式（≤15 行门槛）；`src/cli/CMakeLists.txt:8-25` 加 `history_commands.cpp` |
| 写范围文件近期提交重叠 | tool_call_dispatcher.cpp 近期 untrusted-JSON 加固（保持 `parseBounded` 用法）；cli_commands.cpp 近期 fuzz 修复 + jsonio 迁移 —— rebase 时注意 |

