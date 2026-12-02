# PLAN — outputs-management-download

工作顺序（五包按序，预算见 GOAL）：

## Phase 0 — 基线（本文件所在 phase）
- fetch + PR 重叠核对 + review 阅读 → BASELINE.md / DECISIONS.md
- 接口盘点（子代理 #1 只读审计）→ BASELINE.md
- worktree + .gitignore 白名单 + GOAL.md/BASELINE.md 首次 commit

## Phase 1 — WP-A 核心 seam（Qt-free，`src/processing/framework/`）
1. TDD：`tests/test_output_catalog.cpp`（或 tests/ 下对应注册名 `test_output_catalog`）先写：
   - 按 executionId 过滤；按 conversation 过滤；按时间窗过滤；分页 limit ≤ 200
   - `output_export`：复制模式（目录 + manifest.json, sha256）；上限（>2GiB → EXPORT_TOO_LARGE；>500 文件 → EXPORT_TOO_LARGE）；单文件失败 → manifest 记 missing + 整体 EXPORT_PARTIAL；原子写入（临时目录 → rename）
2. 实现 `output_catalog.{h,cpp}`（Qt-free：std::string/std::filesystem/jsoncpp — 与框架既有依赖一致，Phase 0 盘点确认）、`output_export.{h,cpp}`
3. 数据源：OutputCommitter 提交记录（Phase 0 定位权威记录；无独立持久层时由 output_committer 状态迁移钩子写 catalog 索引——仅接钩子不改事务语义）
4. CMake 注册 + `ctest -R test_output_catalog` 全绿 → commit + rebase

## Phase 2 — WP-B 工具与 MCP
1. 三工具 `asset:list_outputs` / `asset:export` / `asset:discard`（`governance_tools.cpp`，范式照 `asset:inspect`）；审批类别 `asset-write`；discard 需 `confirm:true` 且被血缘引用 → 整体拒绝
2. taxonomy 条目 + `agent_tool_host.cpp` 准入分类
3. `mcp_resources.{h,cpp}`（Qt-free 核心）：URI 解析 `exp-rs://outputs/{executionId}/{assetId}` + `exp-rs://outputs/recent`；分页 ≤100；read ≤8MiB blob（base64）否则 manifest + 分块指引；越界 -32602、缺失 -32001
4. `mcp_server.cpp` 三个分支：`resources/templates/list` / `resources/list` / `resources/read`
5. `pi/exp-rs-spatial.ts`：默认前缀加 `asset`；resources 映射段 → `exprs_list_output_resources` / `exprs_read_output_resource`；`pi/test/resources_bridge.test.mjs`
6. 文档 `docs/agent/asset-output-tools.md`、`docs/agent/mcp-resources.md`
7. `ctest -R test_asset_output_tools test_mcp_resources` + `node --test` → commit + rebase

## Phase 3 — WP-C Dock 产物面板
1. `src/agent/widgets/results_panel_model.{h,cpp}` / `results_panel_widget.{h,cpp}`：按运行分组、筛选（execution/类型/时间）、五动作（上图 `showResultOnMapRequested`、打开文件夹、导出下载、复制路径、丢弃——被引用产物丢弃禁用）；工作线程 + 可取消；不捕获裸指针（QPointer/guard）
2. Dock 页签挂载 objectName `OutputsTab`；刷新由运行终态/资产提交事件触发
3. `ctest -R test_results_panel test_agent_copilot_ui` → commit + rebase

## Phase 4 — WP-D CLI outputs
1. `src/cli/outputs_commands.{h,cpp}`：`outputs list|export|verify|purge --temp [--dry-run]`；ADR 0177 四元组 + 退出码；`cli_commands.cpp` 仅加一个分发分支（≤15 行 diff）
2. `tests/cli_outputs.py`（子进程 e2e，照 `cli_workflow_execution.py` 范式）+ CTest `cli_outputs`
3. 文档 `docs/cli/outputs.md` → `ctest -R cli_outputs` → commit + rebase

## Phase 5 — WP-E 保留治理
1. `output_retention.{h,cpp}`（Qt-free）：`temp→committed→archived` 状态机 + orphaned；规则默认 7 天 / 配额 0=关闭；committed 永不自动删；被引用不删；dry-run 计划；评估 ≤5s / ≤10000 产物
2. `src/data/governance/retention_records.{h,cpp}`：审计 schema `sicnu.retention-record/1`，`evaluatedAt` epoch 毫秒（JSON double 写、qint64 读）
3. 偏好"产物"页（Phase 0 定位的偏好文件）：`preferences/outputs/defaultDownloadDir|retentionDays|quotaMB`
4. `ctest -R 'test_output_retention|test_preferences_outputs'` → commit + rebase

## Phase 6 — 文档/翻译/认证
- `docs/agent/output-retention.md`、`docs/ui-architecture.md` 面板条目、`resources/translations/*.ts`、CAPABILITY_MATRIX.md、EVIDENCE.md 汇总、预算对账

## Phase 7 — 交叉复核（3 只读子代理，#2 对抗 / #3 Standards）
## Phase 8 — 修复复核发现（P0/P1 必须清零）
## Phase 9 — rebase、存在性断言、push、`gh pr create`（不合并）
