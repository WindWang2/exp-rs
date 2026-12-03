# DECISIONS — outputs-management-download

记录本 track 每一个自主决策（autonomy=full：不提问，选默认并记录）。

## D-001 · Phase 0 review 文件路径缺失（2026-12-03）
GOAL Phase 0 第 4 步引用 `review/swarm-full-2026-11-10/FINAL_REPORT.md`（§3.1 #6 / §3.3 #10 / §3.5 #50/#51）。实测 `review/` 下无该子目录（实际内容：`COVERAGE_LEDGER.csv`、`DEEP_REVIEW_R2.md`、`PROMPT_DEFECTS.md`、`findings/`、`issues/`、`r6/` 等）。
**处置（默认）**：按 UNDETERMINED 记入 BASELINE.md；GOAL 正文已给出四条实质教训，直接作为本 track 硬规则执行——(a) discard/export 异步路径不捕获裸指针；(b) CLI 参数解析禁止对空列表 `takeFirst()`；(c) 治理记录跨线程访问加锁；(d) epoch 毫秒一律 toLongLong/toDouble，禁 toInt。已全文检索 `review/`（undo lambda / takeFirst / 数据竞争关键词）确认无同文替代来源。

## D-002 · 开放 PR 重叠处置（2026-12-03）
12 个开放 PR（#2241–#2253）逐一与 Write scope 比对：
- **#2252** 改 `src/cli/cli_commands.cpp`，hunk 位于 `commandPipeline`（~623-660）与 `commandWorkflow`（~817-870）；本 track 在命令注册/分发表加一个 `outputs` 分支，hunk 不相交。tests/CMakeLists.txt 双方都改（追加条目，rebase 可合）。
- **#2253** 改 `src/agent/mcp_server.cpp`（`prompts/get` 分支插入 ~804-874，紧邻本 track `resources/*` 分支插入点 ~789-801）、`mcp_server.h`、`pi/exp-rs-spatial.ts`（hunk 在 722+，不触默认前缀行 124）、`docs/ui-architecture.md`、`resources/translations/sicnu_zh_CN.ts`、`tests/CMakeLists.txt`。语义无重叠（prompts 归 02，resources 归本 track），rebase 时预计文本冲突，按 resolving-merge-conflicts 技能处理。
- **#2249** 改 `workspace_service.{h,cpp}`/`governance_store`——本 track 只读这两者，新文件 `retention_records.{h,cpp}` 不重叠。
- **#2245/#2247/#2248** 等（app/jobs/agent_ops/wms/operators）与本 track 写范围无交集。
**结论（默认）**：无任何 PR 覆盖本 Mission ≥ 50%（无一实现产物管理），不触发停止条件；继续。

## D-003 · check-ignore 断言口径（2026-12-03）
runbook 第 2 步要求 `git check-ignore -v` "无输出 (exit 1)"。实测白名单生效时 `-v` 输出的是**否定规则**（`!.planning/outputs-management-download/*.md`，exit 0）；`-q` 口径 exit 1（未被忽略），且 `git status` 显示 `?? .planning/outputs-management-download/`。**默认**：以 `-q` exit 1 + `git status` 可见为准，两者已粘 EVIDENCE.md。

## D-004 · Qt-free 依赖选型（待 Phase 0 盘点确认后回填）
`output_catalog` / `output_export` / `mcp_resources` / `output_retention` 保持 Qt-free；JSON 与 sha256 用框架既有依赖（jsoncpp / OpenSSL 或框架内实现），Phase 0 盘点后在此确认具体库。

## D-005 · zip 能力放 Qt 适配层（GOAL 默认 7）
`output_export` 只产出目录 + manifest（Qt-free）；zip 打包由 Qt 侧适配层（Dock/CLI/工具调用方）用 Qt 自带能力完成。不新增第三方依赖。

## D-006 · Configure 需要非系统 OpenCV 路径（2026-12-03）
首次 `cmake --preset dev-default` 失败（exit 1）：`src/processing/CMakeLists.txt:12` 要求 OpenCV。系统无 opencv4/opencv5 CMake 包；`main` 检出与兄弟 worktree 的既有 build-dev 缓存均使用 `-DOpenCV_DIR=/home/kevin/projects/rs-studio/main/.scratch/ui-build-deps/opencv/usr/lib/cmake/opencv5`。**默认**：沿用该路径重配置（exit 0）。该路径在 GOAL 的 Build entry 之外，属于主机环境事实，记入 BASELINE.md §6。

## D-007 · sha256 Qt-free 实现（2026-12-03）
代码库现有 sha256 全部经 Qt `QCryptographicHash`（Qt 依赖）。Qt-free `output_export` 需要 manifest sha256：**在 `output_export.cpp` 内实现标准 SHA-256（FIPS 180-4，公开域算法，无新第三方依赖）**，Qt 侧调用方可用 QCryptographicHash 校验一致性（同一算法，互通）。

## D-008 · Dock"产物页签"落法（2026-12-03，依据子代理 #1 审计）
copilot dock 现无页签（QDockWidget+聊天卡片栈+RunInspector）。gate#4 要求 `rg -n 'OutputsTab' src/agent/agent_copilot_dock_widget.cpp` ≥1，且写范围不含 main_window_*.cpp。**默认**：dock 内容重构为 QTabWidget——tab 0 = 既有聊天内容（整体迁入容器，objectName 不变，test_agent_copilot_ui 经 objectName findChild 不受影响），tab 1 = `ResultsPanelWidget`（objectName `OutputsTab`）。动作槽在 dock 新增（上图沿用 `showResultOnMapRequested`）。

## D-009 · MCP resource missing 错误码（2026-12-03）
GOAL 默认 2 指定文件缺失 → `-32001 resource missing`。现有 mcp_server.cpp 未占用 -32001（-32002 已被"server not initialized"占用）。MCP 规范把 -32000..-32099 留给实现自定义。**默认**：按 GOAL 用 -32001。

## D-010 · OutputCatalog 数据源与索引（2026-12-03）
无反向 task→assets 索引。**默认**：Qt-free `OutputCatalog` 核心持有/过滤 `OutputRecord` 快照（executionId/assetId/path/kind/size/mtime/state/completedAtMs/referenced…），由薄适配器从 DataManager provenance + GovernanceStore 镜像采集；catalog 不自带持久层（权威仍是 DataManager/治理库），分页/过滤/导出逻辑在 Qt-free 核心。conversation 过滤由适配器把 conversation→taskIds 解析后转成 executionId 过滤。

## D-011 · CLI e2e 范式（2026-12-03）
GOAL 引用的 `tests/cli_workflow_execution.py` 在 master 不存在（属开放 PR #2252）。**默认**：`tests/cli_outputs.py` 用 Python subprocess 驱动真实 `sicnu_geo_rs_cli`（`$<TARGET_FILE:sicnu_geo_rs_cli>` 编入），`add_test(NAME cli_outputs COMMAND ${Python_EXECUTABLE} …)` 注册——与 #2252 落地后形态兼容，避免 C++ popen 重复造轮子。

## D-012 · Dock 宿主准入扩展（2026-12-03）
`agent_tool_host.cpp` 的 copilot 目录原先只收录 `readDiscovery` 命中的 spatial 工具（:172-173），执行路由同样（:841）。**默认**：新增 `spatialOutputsWrite(id)` 精确集 {asset:export, asset:discard}，目录过滤与执行路由改为 `readDiscovery || spatialOutputsWrite`；审批保持默认拒绝路径（不在 safeView/readDiscovery → needsApproval=true），approvalPlan 为两工具打 `category: asset-write`。`asset:list_outputs` 进 readDiscovery（只读免审批）。

## D-013 · WP-D purge 语义（2026-12-03）
`outputs purge --temp` 按记录逐条 reap（每条事务性：unloaded 先行，删除失败降级为警告继续）——满足"中途失败无半删、failed[] 列出并继续"；每次应用写一条 `RetentionRecord`（schema sicnu.retention-record/1）进 workspace 审计。`--dry-run` 纯计划不审计。仅序列化 ProjectPersistent 资产 → 重载后 temp 候选为空是产品语义，CLI e2e 对 purge 断言 exit 0 与 dryRun 标记，实际 temp 清理在 `test_data_manager_reap.cpp`（既有）API 级覆盖。

## D-014 · 导出目标"不进工程资产树"的判定（2026-12-03）
无"工程资产根"概念可查（治理层无单一 root）。**默认**：工具级规则 = 目标目录不得与任一选中产物的源目录重叠（双向 contains 判定，canonical 路径，任一路径无法 canonical 则拒绝关闭）；MCP 面的 SICNU_MCP_WORKSPACE 包含性由既有 `validateWorkspacePaths` 参数扫描承担。

## D-015 · Phase 提交粒度（2026-12-03）
WP-B 文件与 WP-A 共享 tests/CMakeLists.txt 等注册文件；为保持每个 commit 可构建，Phase 1 与 Phase 2 合并为一次 commit（各自 gate 证据独立留在 EVIDENCE.md）。后续 Phase 3–5 同理按"可构建"边界提交。

## D-016 · purge 接线 evaluateRetention（Phase 8，取代 D-013 的"逐条直删"）（2026-12-03）
审查 #2 P1-3：purge --temp 无视文档承诺的保留规则（evaluateRetention 无生产调用方）。**默认**：purge --temp 改为 `evaluateRetention` 的显式"立即评估"面——规则读自应用偏好（CLI 显式以 app 的 org/app 构造 QSettings，因 CLI 自身身份不同）、先盖 lineageReferenced（逐记录有界查询）、评估后仅对 temp 态 purge 候选执行逐条事务性 reap（archived 候选仅报 `archivedPurgeCandidates` 不动）、`--dry-run` 输出真实计划（rule/带 reason 的候选/kept/markedOrphaned）且不审计。output_retention.cpp 并入 sicnu_processing 库（此前仅测试直编）。e2e 断言计划形态（重载只见 committed 资产是序列化产品语义——D-013 不变），删除语义由 test_output_retention + test_data_manager_reap API 级覆盖。

## D-017 · 重叠拒绝下沉到 output_export 核心（Phase 8，取代 D-014 的"仅工具级"）（2026-12-03）
审查 #2 P1-1 + #3 P2-1：`pathWithin` 用 `canonicalFilePath/absoluteFilePath` 是 containment 权威明令禁止的漂移副本——词法折叠 `link/..`，符号链接目标可绕过重叠拒绝。**默认**：双向 contains 判定下沉进 Qt-free `exportOutputsToDirectory`（`fs::weakly_canonical` = 最深存在祖先规范化 + dest 悬空符号链接组件显式拒绝 + 无法解析拒绝关闭），CLI/工具两个面自动继承；agent 工具侧保留 `pathsOverlap` 三态判定（Overlap::Yes/No/Unknown——Unknown 拒绝关闭）用于点名违规记录与自定义 zipPath 单向检查（zip 是文件，不得落入治理目录内；默认 `<dest>.zip` 与 dest 同级继承其许可）。

## D-018 · asset:discard 在 MCP 面仅 confirm 门（Phase 8，justified）（2026-12-03）
审查 #2 P2-11：standalone MCP 面 discard 无 copilot 审批，confirm:true 是同一请求内的字段。**评估后维持 GOAL 原文**：GOAL 默认 3 明确 discard 审批形态即 `confirm: true`（copilot 面另有 approvalRequested+asset-write 双门）；MCP server 是 stdio 本机同用户进程（无网络暴露）；discard 只能按 id 作用于已加载工程的治理资产（非任意路径）。后续硬化选项（会话级使能开关，如 SICNU_MCP_TRUST_CUSTOM_TOOLS 模式）记为 follow-up，不阻塞本 track。

## D-019 · 跨进程租约不可见（Phase 8，justified + 文档化）（2026-12-03）
审查 #2 P2-12：CLI purge 与桌面会话分属进程，租约/强依赖保护是进程内状态。**默认**：修复成本（跨进程建议锁/会话标记协议）超出本 track 范围；在 docs/cli/outputs.md 与 docs/agent/output-retention.md 写明"applied purge 请在工程未被他处打开时执行"的单写者约束，审计 failed[] 继续语义不变。

## D-020 · 面板刷新合并（Phase 8）（2026-12-03）
审查 #2 P2-13：assetAdded+assetChanged 每次提交各触发一次全量采集（GUI 线程 O(assets)）。**默认**：新增 `scheduleRefresh()`（250ms 单发 QTimer 合并，事件源专用），Refresh 按钮与 runIdle 终态仍直连 `refresh()`（显式意图立即生效）；移除从未实现的 `m_refreshGeneration` 字段与"协作取消"头注释（P3-19，诚实契约）。GUI 线程外移采集记为 follow-up。
