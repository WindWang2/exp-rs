# PLAN — feature-platform-capabilities-phase2-202612

执行序与验收 = GOAL "Execution order" + "Completion gate",此处只记实现形态与验证命令。

## Phase 1 — WP A(Data Doctor 二期)

1. 内核(TDD,Qt-free,`src/geospatial/doctor/`):
   - `runBatchConcurrent(paths, options, cancelled, maxConcurrency=2)`(D-005):worker 拉取式分配、结果按输入序、path-aware 取消、每文件 30 s 相位预算;取消语义与 runBatch 逐字对齐。
   - inspect 相位检查点加密(R2-4):`data_doctor.cpp` 的 runDoctorImpl 在 inspect 循环内加 control 检查点(不改一期相位语义,只加密)。
   - `doctor_report_render.{h,cpp}`:`renderDoctorReportJson`(schema `sicnu.doctor-report/1`:inputs[]、findings[]、summary{total/completed/cancelled/timeout/errorCount/warningCount}、generatedAt=epoch ms)+ `renderDoctorReportHtml`(发现文本/路径全部 HTML 转义;固定模板,无内联脚本)。
   - `doctor_audit.{h,cpp}`:JSON-lines 追加(`appendDoctorAuditRecord(path, operatorId, source, epochMs)`)。
2. 面板(`data_doctor_dialog.{h,cpp}`):批量输入列表(已有多 path 能力)+ 导出 JSON/HTML 按钮(QFileDialog,写盘在 GUI 线程本地、≤10k 条)+ 审计钩子接线(repairTaskSubmitted 落审计);并发=2 走 runBatchConcurrent;取消沿用 generation token。
3. 测试(扩展 `tests/test_data_doctor_batch.cpp` + 面板套件):多输入并发完成、单输入坏文件不影响其它、取消(全队列 + 单文件)、HTML 转义(`<>&"'/` 样本)、JSON schema 形状、审计记录行。
   验收:`QT_QPA_PLATFORM=offscreen ctest -R test_data_doctor_batch -j1`(gate #1)。

## Phase 2 — WP B(CLI data-doctor)

- `src/cli/data_doctor_commands.{h,cpp}`:`commandDataDoctor(args, io)` 分发 `run <path…> [--json] [--timeout <s>]` 与 `report <in> --format html|json --out <path>`;缺参 → E-6 INVALID_INPUT + 四元组;`run` 逐 path 调 runBatchConcurrent(并发 2、120 s 进程预算内);`report` 读 doctor_batch/report JSON 渲染另一种格式(复用 Phase 1 渲染器)。
- `cli_commands.cpp`:仅加 `data-doctor` 分发分支 + isCliCommand 条目(gate #2:`git diff origin/master -- src/cli/cli_commands.cpp | grep -c '^+'` ≤ 15)。
- `src/cli/CMakeLists.txt`:加 data_doctor_commands.cpp(机械注册)。
- `tests/cli_data_doctor.py`(子进程范式,照 cli_outputs.py)+ CTest 注册 `cli_data_doctor`。
- `docs/cli/data-doctor.md`(新)。
   验收:`ctest -R cli_data_doctor -j1`(gate #2)。

## Phase 3 — WP C(可观测二期)

- `src/runtime/observability/observability_export.{h,cpp}`(Qt-free,D-007):
  - `exportMetricsCsv(sink 快照, limit)` / `exportMetricsJson(...)`(≤10,000 条,最近 N 条);
  - `evaluateThresholds(poolStats, fault 新增计数, ObservabilityThresholds{poolUsagePct=90, faultWindowSeconds=60, faultMinNew=5}) -> vector<ObservabilityAlert>`(纯函数)。
- 面板:导出按钮(QFileDialog + 写盘)、阈值评估接线(每轮 poll 后评估;告警 → `statusBar()->showMessage`,主窗口指针经构造注入或 signal 转发——取 signal,面板保持无主窗耦合;Dock 注册处连接到 statusBar)。偏好三项:`preferences/observability/poolUsagePercent`、`faultWindowSeconds`、`faultMinNewCount`(QSettings 读,缺省即默认值);导出路径记忆 `preferences/observability/lastExportDir`。
- 偏好页三项:检查 `preferences_dialog.*` 是否在写范围……**不在 GOAL 写范围**(`src/app/dialogs/runtime_observability_dialog.{h,cpp}` 才是)。**取**:阈值可配通过 QSettings 键生效,偏好 UI 不新建文件;面板内不加偏好编辑(面板只读约束)。持久化由读键+默认值构成,"可配"=QSettings 可写键。记 EVIDENCE。
- 测试 `tests/test_observability_export.cpp`(Catch2):CSV/JSON 导出 N 条、表头/转义、阈值触发/不触发各一、limit 上限。
   验收:`ctest -R test_observability_export -j1` + 面板无写子串扫描(gate #3)。

## Phase 4 — WP D(STAC 批量校验)

- `src/geospatial/cog/cog_batch.{h,cpp}`(仅新增,D-008):`validateCogBatch(urls, options)` 并发 ≤ 4、单资产 20 s(R2-3 欠账:队列层墙钟 + 超时→`unreachable`+detail)、进度回调、取消;`cogBatchReportToJson`。
- `stac_browser_dialog.{h,cpp}`(写范围 `src/app/dialogs/stac_*`):"校验本 Item"/"校验本页"动作按钮、进度与取消、结果 JSON 导出;徽标回填沿用现有列;不改动 #2265 关心的 `loadSelectedAsset`/单资产校验函数体语义(仅追加成员与动作)。
- `test_stac_cog_batch.cpp`:本地 loopback HTTP 夹具(照一期夹具;master 现状):整 Item 批量、取消、超时→unreachable、导出 JSON 形状。
   验收:`ctest -R test_stac_cog_batch -j1`(gate #4)。

## Phase 5 — WP E(prompts schema)

- `recipe_catalog.{h,cpp}`:`promptSummaries()` 增加 per-argument `schema` 与 prompt 级 `descriptionLocale{en,zh}`(D-009);新函数 `promptArgumentSchemas(recipeId)` 供 `prompts/get` 复用(投影单一来源)。
- `mcp_server.cpp`:`handlePromptsGet` 返回 `arguments[]` 带各自 `schema`;`handlePromptsList` 透传新字段。仅动 prompts 分支。
- `pi/exp-rs-spatial.ts`:两个 prompts 工具的 description 段追加 schema 字段说明。
- `tests/test_mcp_prompts_schema.cpp`:`arguments[].schema` 存在、与配方 slots(kind/required/description)一致、list 的 descriptionLocale 形状、get 端到端。
- `pi/test/prompts_bridge.test.mjs`:若其断言钉死工具 description 文本则同步更新(运行 `node --test`)。
   验收:`ctest -R test_mcp_prompts_schema -j1` + `node --test pi/test/prompts_bridge.test.mjs`(gate #5)。

## Phase 6 — 测试 + 文档 + 认证

- 回归:`ctest -R 'test_data_doctor|test_runtime_observability|test_stac_cog|test_mcp_prompts' -j1`(gate #6)。
- 翻译:`resources/translations/sicnu_zh_CN.ts` 手工追加新串(D-004)+ `python scripts/check_translation_freshness.py --repo-root .`(gate #7)。
- `ctest -R test_theme_selector_parity -j1`(gate #7)。
- `docs/ui-architecture.md` 增补:Data Doctor 批量/导出、可观测导出/告警、STAC 批量校验的小节;CHANGELOG 条目。
- 存在性断言两条(goal-template §存在性断言)。

## Phase 7 — 交叉复核

子代理 #2(对抗:并发取消/线程生命周期、HTML 注入、CLI 路径、阈值边界、schema 一致性)、#3(Standards:AGENTS 四准则、ui-architecture、ADR 0211、gate 逐条)。产出写 REVIEW_LOG.md。失败/空 → 主代理内联补审(EVIDENCE 记录)。

## Phase 8 — 修复复核发现(P0/P1=0,P2/P3 fixed or justified)。

## Phase 9 — Rebase + docs 同步 + push + `gh pr create`(runbook 逐字)。
