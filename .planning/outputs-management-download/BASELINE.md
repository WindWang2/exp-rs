# BASELINE — outputs-management-download

Baseline captured: 2026-12-03 (GOAL header said 2026-12-02; actual fetch executed 2026-12-03).

## 1. origin/master

- `git fetch origin --prune` → exit 0
- `origin/master` = `c728cf9a8026d3f03070a6b755652cbc1a4e591e`（与 GOAL 声明的 `c728cf9a` 一致）
- `git log --oneline c728cf9a..origin/master` → **空**（无新提交；GOAL 基线仍为最新 master）
- 本地 master 分支头 = `7b7075a797`（领先 origin/master 的本地提交——只读，不使用）

## 2. 开放 PR 清单（gh auth ok · 12 个，含 GOAL 之外的 #2253）

| PR | title | head |与本 track 写范围的关系 |
| --- | --- | --- | --- |
| #2253 | feat: Data Doctor 面板、MCP 配方 prompts… | zcode/feature-platform-capabilities-202612 | 改 `mcp_server.cpp/.h`（`prompts/get` 分支，紧邻本 track resources 分支）、`exp-rs-spatial.ts`（hunk 722+，不触前缀行 124）、`docs/ui-architecture.md`、`sicnu_zh_CN.ts`、`tests/CMakeLists.txt`——语义无重叠，rebase 预计文本冲突 |
| #2252 | fix(cli): honor workflow dependencies… | codex/fix-cli-workflow-execution | 改 `cli_commands.cpp` hunk 在 `commandPipeline`(623-660)/`commandWorkflow`(817-870)，与本 track 命令注册分支不相交；`tests/CMakeLists.txt` 双方追加条目 |
| #2251 | fix(grader) | codex/fix-lab-grading-grid-alignment | 无交集 |
| #2250 | fix(operators) | codex/fix-affine-terrain-and-zonal-counts | 无交集 |
| #2249 | fix(workspace): preserve governance records | codex/fix-workspace-save-as | 改 `workspace_service.{h,cpp}`/`governance_store`——本 track 对其只读；本 track 新文件 `retention_records.*` 不重叠 |
| #2248 | fix(jobs) | fix/task-center-budget-heap | 无交集 |
| #2247 | merge: integrate five reviewed fixes | merge/reviewed-fixes-20261201 | 大 merge PR；与本 track 写范围交集仅 `tests/CMakeLists.txt` |
| #2245 | fix(app): process reaper | fix/study-reaper-bounded | 无交集（app/experiment_studio） |
| #2244 | fix(plugin-host) | fix/plugin-host-crash-code | 无交集 |
| #2243 | fix(qgis): WMS provider | fix/qgis-wms-provider | 无交集 |
| #2242 | fix(temporal) | fix/temporal-derived-input | 无交集 |
| #2241 | fix(agent_ops): trusted clock | fix/approval-trusted-clock | 无交集 |

**结论**：无 PR 覆盖本 Mission ≥ 50%（无一实现产物管理/下载/保留），不触发停止条件。重叠 hunk 明细见 DECISIONS.md D-002。

## 3. review 阅读

- `review/swarm-full-2026-11-10/FINAL_REPORT.md`：**不存在**（UNDETERMINED）。`review/` 实际内容：`COVERAGE_LEDGER.csv`、`DEDUPE.md`、`DEEP_REVIEW_R2.md`、`GOAL_MATRIX.csv`、`PROMPT_DEFECTS.md`、`SKILL_*`、`findings/`、`issues/`、`r6/`。全文检索（undo/裸指针/takeFirst/数据竞争/toInt）无同文替代来源。
- 四条实质教训（GOAL 正文已自带）作为硬规则执行：① discard/export 异步路径不捕获裸指针；② CLI 参数解析对空列表禁 `takeFirst()`；③ 治理记录跨线程访问加锁；④ epoch 毫秒用 toLongLong/toDouble，禁 toInt。
- `review/PROMPT_DEFECTS.md` D-026：CLI 可执行目标名是 **`sicnu_geo_rs_cli`**（`src/cli/CMakeLists.txt:9`），非 `sicnu_cli`。D-028：根目录 `build.cmd`/`configure_*.cmd` 携带陈旧绝对路径，不跟随。
- `docs/agents/goal-template.md` §存在性断言：两条命令已抄录（见 PLAN/EVIDENCE Phase 9）。

## 4. ADR 0177 退出码表（`docs/headless/README.md:61-72`，stable contract）

| code | meaning |
|---|---|
| 0 | success |
| 1 | unclassified failure (legacy value preserved) |
| 2 | validation failure (schema/contract) |
| 3 | execution failure (operator/workflow step failed) |
| 4 | cancelled (SIGINT/SIGTERM or cooperative cancel) |
| 5 | missing dependency (unknown algorithm/model/plugin) |
| 6 | invalid input (malformed arguments/unreadable files) |
| 7 | runtime unavailable (core failed to initialize) |

Error format: text `[E-<exit>:<SYMBOL>] <reason>; expected: …; actual: …; hint: …`；JSON envelope `{"ok":bool,"command":…,"error":str?,"error_details":{code,expected?,actual?,hint?},"data":…,"api_version":"3.0"}`（additive only；four-tuple 与 api_version 3.0 不变——ADR 0177）。

## 5. 接口盘点

（由子代理 #1 只读审计 + 主代理实现核对共同填充，见下节。）

### 5.1 OutputCommitter（`src/processing/framework/output_committer.h`）

- `AlgorithmOutputRequest{ kind:AssetKind, tempPath, stablePath, persistence:PersistencePolicy(SessionTemporary 默认), autoLoad, derivation:DerivationRecord }`（tempPath 成功后被 move；stablePath 需与 tempPath 同文件系统以原子 rename）
- `CommitResult = Result<AssetId>`；`commit()` 事务性提交（验证→发布→注册资产→挂 DerivationRecord）；`reconcilePublished()` 幂等对账；`discardTemporary(tempPath)` 丢弃临时输出、不注册
- 信号 `displayRequested(AssetId)`（仅 autoLoad 时，一次性）
- `output_committer_task_center.h`：`commitTaskOutput(committer, taskCenter, taskId, kind, stablePath, persistence, autoLoad, derivation)` —— 要求 `task.status==Completed` 且 `task.outputLayerPath` 非空；`derivation.taskReference = QString::number(taskId)`
- GOAL 约束：`output_committer/**` 只接状态迁移钩子，不改事务语义

### 5.2 类型与数据面

- `sicnu::data::AssetId`（QUuid 包装，`generate()`/`fromString()`）；`AssetKind`（Raster 等）；`PersistencePolicy`（SessionTemporary 等）
- `DerivationRecord`（provenance；含 `taskReference`）；`DerivationInput{assetId, revision, bandReferences, valueDomain}`；`InputLineage{inputs, unresolvedPaths, collectionId, collectionRevision}`
- `resolveInputLineage(DataManager*, paths)` / 参数感知版本——血缘权威入口；被引用判定将经 DataManager 的 derivation 查询（详见 5.x 子代理盘点）

### 5.3 JSON / sha256 / Qt-free 依赖

- 框架层 Qt-free JSON：**jsoncpp** `<json/json.h>`（`src/processing/framework/algorithm_descriptor.h:3` 等已用）→ Qt-free seam 用 jsoncpp
- 代码库 sha256 现状：全部经 Qt `QCryptographicHash::Sha256`（`src/data/execution_fingerprint.cpp:119` 等）→ **Qt-free 层需自带 sha256 实现**（公开域实现，放 `output_export.cpp` 内部，无新第三方依赖）
- 文件系统：`std::filesystem`（C++17）

### 5.4 子代理 #1 审计（权威记录、工具范式、宿主分类、MCP、CLI、偏好、测试、Dock、桥接）

子代理 #1 完成（只读，101 工具调用）。要点（全文存 `logs/subagent1_inventory.md`）：

**权威记录（产物→execution→assetId）**：三处联动——① DataManager 运行时权威（`registerSource` + `attachDerivationRecord`；`DerivationRecord.taskReference` 存 `QString::number(taskId)`，`derivation_record.h:94-143`）；② 治理镜像 `GovernanceStore`（`GovernedAsset` 行含 sizeBytes/mtimeMs/format/contentFingerprint，`governance_store.h:33-63`；`RunRecord.outputAssetIds`、`LineageEdge`）；③ TaskCenter `AlgorithmTaskInfo.resultPayload`（commit 后含 `output`/`assetId`/`assetKind`）。**无反向 task→assets 索引**（无 task_reference 列）——OutputCatalog 需自建（Qt-free 核心收快照记录 + 薄适配器从 DataManager/GovernanceStore 采集）。反向引用判定经 `WorkspaceService::lineageUpstream/Downstream`（`directEdges` SQL）。审计写入：`WorkspaceService::audit(actor,action,entityKind,entityId,detail)` → `GovernanceStore::appendAudit`（`AuditEntry{seq,tsMs,actor,action,entityKind,entityId,detail}`）。lineage 查询命令样例：`sicnu_geo_rs_cli project lineage --asset=<assetId> --direction=downstream|upstream --depth=25`（`cli_project_ops.cpp:285-310`）。

**钩子接入点**（GOAL"output_committer/** 状态迁移钩子"）：无 output_committer/ 目录（平铺两文件）。迁移信号在 `DataManager`：`assetAdded/assetChanged/assetAboutToUnload/assetRemoved`（`data_manager.h:315-324`）；`WorkspaceService` 已镜像（`workspace_service.cpp:369-389`）。commit 事务语义不动，catalog 采集走 DataManager 信号适配器。

**ExecutionId**：`execution_id.h` header-only byte-frozen——`ExecutionId::fromTaskId(long)`/`fromWire()`/`toWire()`（"task-<taskId>"）；禁止手拼 "task-" 字符串。CONTEXT.md :61-70 三词条已核对。

**工具范式**：`SpatialTool` 基类（`spatial_tool.h:82-106`）——虚 `name/displayName/description/tags/inputSchema/outputSchema/execute(Json::Value)→SpatialToolResult{success,output,error,errorCode,errorCategory,retryable}`；批量注册在 `registerGovernanceTools()`（`governance_tools.cpp:803-820`）。`asset:inspect` 按 **assetId** 寻址（不做路径准入）；路径准入经 `containment::pathOutsideWorkspace`（`workspace_containment.h:607-687`，weakly-canonical + fail-closed + `effectiveMcpWorkspaceRoot()`）。**无 per-tool approvalCategory 字段**——审批集中在 `AgentToolHost::needsApproval`（`agent_tool_host.cpp:662-671`）：`safeView`/`readDiscovery` 精确 ID 允许清单（:79-89/:91-104），未列工具**默认需审批**；审批经 `publishApproval`→`approvalRequested(runId,token,approvalPlan,envelope)`。`asset:list_outputs` 只读 → 入 `readDiscovery`；export/discard → 默认审批路径。taxonomy 行 `{toolId,domain,action}`（`tool_taxonomy.cpp:104-111`，`asset:relink` 是 `data/mutate` 范例）+ 前缀兜底 :167。MCP 允许前缀在 `tool_catalog/surface_registry.cpp` `surfaceIdAllowed`。

**MCP**：`resources/list` 空返回在 `mcp_server.cpp:799-804`；`tools/list` 分页范式 :811-881（limit/cursor 数字游标，非数字→-32602）；`handleArtifactRead` :1473-1640（kMaxArtifactChunk=256KiB、流式整文件 sha256、workspace 沙箱、`openFileWithinWorkspace` fd 验证）。错误码：-32700/-32600/-32002(未初始化)/-32602/-32601；**-32001 未被占用**（GOAL 指定 resource missing 用 -32001，落在实现自定义 -32000..-32099 区间，合法）。工具失败走 `isError:true` result（#620），不作为 JSON-RPC error。

**CLI**：两处注册——`dispatchCliCommandImpl`（`cli_commands.cpp:3231-3281`，一行 `if (command=="outputs") return …`）+ `isCliCommand()` 的 `kCommands`（:3159-3180）。`CliIO::finish` 签名 `cli_commands.h:82-104`；envelope api_version 3.0。CLI e2e 范式：`test_mlops9_cli_record.cpp`（Catch2+popen，`-DSICNU_TEST_CLI="$<TARGET_FILE:sicnu_geo_rs_cli>"`，`tests/CMakeLists.txt:4303-4328`）或 Python add_test（`${_sicnu_py}`）。**GOAL 引用的 `tests/cli_workflow_execution.py` 不存在于 master**（它来自开放 PR #2252）。

**偏好**：裸 `QSettings`，键惯例 `"preferences/<key>"`；对话框 `src/app/dialogs/preferences_dialog.{h,cpp}`（QTabWidget，`setupXxxTab()` + `addTab(scrollablePage(tab), tr(...))`，:228/:259/:287；测试钩子=每控件 objectName；Apply→saveSettings）。

**测试**：Qt-free 单测范式 `sicnu_add_io_test(NAME)`（只链 Catch2+Sicnu::Geospatial，无 Qt/QGIS，`tests/CMakeLists.txt:176-199`）；`test_theme_selector_parity` 手滚 `add_executable+Catch2+Qt6::Core`（:1073-1087）；`test_r16_E_i18n_translation_freshness`（:17031-17040，跑 `scripts/check_translation_freshness.py`，**新未翻译消息即 fail**）；注册完整性守卫 `scripts/check_test_registration.py`（:16807）。

**Dock**：copilot dock **无页签**——QDockWidget + 聊天卡片栈 + RunInspector QFrame；`showResultOnMapRequested(assetId)`（h:83）由 `main_window_docks.cpp:843-853` 接 `displayAsset`；`m_hideRunDelivery`（h:191）门控运行交付；运行分组数据：`m_currentRunId`+`m_submittedTaskIds`/`m_submittedPipelineIds`（`toolHost->taskIds(run)`）。刷新事件源：`AgentToolHost::toolUpdated/toolCompleted/runIdle`；资产提交事件：`DataManager::assetAdded` / `WorkspaceService::entityChanged`。GOAL"产物页签"落法：copilot dock 内容重构为 QTabWidget（聊天/产物）——见 DECISIONS D-008。

**Pi 桥接**：默认前缀串在 `exp-rs-spatial.ts:119-129`（`"meta,spatial,data,temporal,cartography,symbology,workflow,workspace,layout,harness,mission"`，无 `asset`）；命名惯例 `exprs_` + 非法字符→`_`（`mcp_bridge.ts:98`）；桥接自有扩展（`exprs_status`/`exprs_wait_for_execution`）在 `exp-rs-spatial.ts:725` 范式；Node 测试在 `pi/test/*.test.mjs`（fake_mcp_server.mjs fixture）。

**UI 文档/令牌**：`docs/ui-architecture.md` §1 信息架构行 + §9 扩展规则（新面板→own 单一 backend service、objectName+持久化契约）；`design_tokens.h` `SicnuUi::Tokens::{Light,Dark}` 色板 + `spacing(step)`(4-base) + 图标/字号常量。

**翻译**：单对 `sicnu_zh_CN.ts`（tracked）+ .qm（build-tree）；`sicnu_i18n_update` 显式目标跑 lupdate（普通构建不重写 .ts）；新 UI 串必须补 zh_CN 翻译否则 freshness test fail。

**CMake**：全部显式源列表（无 file(GLOB)）；新文件手工登记——`src/processing/CMakeLists.txt`（sicnu_processing :19 起；task-center 相关在独立静态目标 :365+，因 sicnu_processing 不得依赖 TaskCenter/JobEngine）、`src/agent/CMakeLists.txt`（:30-31 dock、:164-165 meta、:172-173 governance）、`src/data/CMakeLists.txt`（:29-34 governance）、`src/cli/CMakeLists.txt`（exe :9-25 + 静态库切片范式 :39-53）、`tests/CMakeLists.txt`。

## 6. 构建基线

- Configure: `cmake --preset dev-default -DCMAKE_BUILD_PARALLEL_LEVEL=2 -DOpenCV_DIR=/home/kevin/projects/rs-studio/main/.scratch/ui-build-deps/opencv/usr/lib/cmake/opencv5` → **exit 0**（37.9s；OpenCV 非系统包，位于 main 检出的 `.scratch/ui-build-deps/`，与兄弟 worktree 相同用法——记 DECISIONS）
- 生成器：Unix Makefiles（preset 未固定 generator；GOAL 的 Ninja 约束以 `cmake --build --parallel 2` 等价执行）
- 工具链：cmake 4.5.1, g++, 16 cores, Linux
