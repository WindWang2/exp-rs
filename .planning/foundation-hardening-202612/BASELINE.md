# BASELINE — foundation-hardening-202612

基线捕获：2026-12-03 · `origin/master` = `c728cf9a`（与 GOAL 基线一致，`git log --oneline c728cf9a..origin/master` 输出为空，0 条新提交）。

## 0. git log c728cf9a..origin/master

（空 — origin/master 即 c728cf9a80 "Merge pull request #2240 from WindWang2/merge/batch-open-prs-20261130"）

**注意**：本地检出分支 `master`（用户工作树）领先 origin/master 5 个提交（`7b7075a797`、`c8acb64a2a`、`41839bb3cd`、`9567e7c260`、`483c88dc81`，内容对应开放 PR #2241/#2242/#2243），merge-base = `c728cf9a`。本 track 按 GOAL runbook 以 `origin/master` 为基线；上述 5 提交的对应文件已按 PR 重叠规则处理（见 DECISIONS.md D-2）。

## 1. 开放 PR 清单与写范围重叠判定（Phase 0.2）

| PR | 标题 | 与本 track 写范围重叠的文件 | 处置 |
| --- | --- | --- | --- |
| #2241 | fix(agent_ops): 审批可信宿主时钟 | src/agent_ops/*（本就超出写范围） | 无剔除 |
| #2242 | fix(temporal): 派生指数序列输入 | data/**（非写范围）；src/operators/rs/rs_temporal_* 需逐条核对 | 见 DECISIONS D-2 |
| #2243 | fix(qgis): WMS provider | src/app/display/qgis_display_manager.cpp、src/core/**、src/providers/**、tests/test_remote_map_*.cpp | 剔除上述文件 |
| #2244 | fix(plugin-host): 崩溃恢复 oracle | tests/fixtures/isolation_plugin/isolation_plugin.cpp、tests/test_plugin_host_process.cpp | 剔除 |
| #2245 | fix(app): studio worker reaper | src/app/experiment_studio/*、src/app/main.cpp、tests/CMakeLists.txt、tests/test_experiment_studio_dock.cpp 等 | 剔除对应文件；tests/CMakeLists.txt 仅限 append-only 追加 |
| #2247 | merge: 五修复整合 | 同 #2242/#2243/#2245 等的并集 | 同上 |
| #2248 | fix(jobs): 运行槽位保留 | src/jobs/*（非写范围）、tests/test_job_engine.cpp、tests/test_r27_t02_job_engine.cpp、tests/test_task_center.cpp | 剔除测试文件 |
| #2249 | fix(workspace): Save As 治理记录 | src/app/main_window_project.cpp、src/app/project_context.*、src/data/governance/*、tests/test_workbench_full_shell_lifecycle.cpp、tests/test_workspace_project_v3.cpp | 剔除 |
| #2250 | fix(operators): 地形梯度/NoData/分区计数 | src/operators/rs/rs_terrain_analysis_operator.cpp、rs_zonal_stats_operator.cpp、src/processing/algorithms/terrain_analysis.*、tests/test_raster_vector.cpp、tests/test_rs_operators.cpp | 剔除 |
| #2251 | fix(grader): 栅格放置校验 | src/agent/lab_grader_kernels.*、src/agent/output_verifier.cpp、tests/test_lab_grader_kernels.cpp | 剔除 |
| #2252 | fix(cli): 工作流依赖/恢复 | src/cli/*（非写范围）、tests/CMakeLists.txt、tests/cli_workflow_execution.py | tests/CMakeLists.txt 仅限 append-only；cli_workflow_execution.py 剔除 |

无任何开放 PR 覆盖本 GOAL Mission ≥ 50%（11 个 PR 均为定点 fix/merge，P2 清偿无一认领）→ 继续。

## 2. P2 条目总表（307 条，来源：五个 issue 的 gist 清单，解析自 HEAD `d9920efafe` 审查）

状态取值：`pending` / `fixed` / `already-fixed-or-moved` / `not-reproduced` / `wontfix-with-reason` / `deferred-owned-by-open-PR#N` / `deferred-owned-by-trackNN`。

| 编号 | 模块 | issue | 文件:行（审查时） | 一句话 | 状态 |
| --- | --- | --- | --- | --- | --- |
| F-S-agent-02-01 | agent | #2163 | `src/agent/data_platform_tools.cpp:1110-1120, 1175-1177, 1304-1306` | loadCatalogRows 把取页失败当成扫描结束，dataset:qa/sample_query 把部分目录当完整证据且 scan_capped=false | fixed |
| F-S-agent-02-02 | agent | #2163 | `src/agent/data_platform_tools.cpp:1250-1257` | dataset:sample_query 的逗号分隔过滤值被 Qt 转成单元素列表，class/sensor/region 等过滤恒返回 0 行 | fixed |
| F-S-agent-02-03 | agent | #2163 | `src/agent/data_platform_tools.cpp:1112-1144, 1258-1263, 1290` | dataset:sample_query 的 split_role 过滤与输出永远为空：loadCatalogRows 从不填 SampleCatalogRow::splitRole | fixed |
| F-S-agent-03-03 | agent | #2163 | `src/agent/lab_grader_kernels.cpp:57-66` | 自写 bandIsNoData 绕过 bandSentinelMatches，Float32 哨兵不窄化，NoData 被当作有效值计入全部 kernel | deferred-owned-by-open-PR#2251 |
| F-S-agent-03-09 | agent | #2163 | `src/agent/lab_grader_kernels.cpp:1922-1924` | file_check 的 needPayload 漏掉 preflight，仅声明 preflight 的合法规则读到空 payload，永远报“不是可解析 JSON” | deferred-owned-by-open-PR#2251 |
| F-S-agent-05-01 | agent | #2163 | `src/agent/output_verifier.cpp:2060-2064` | 未校验类型的 params 在 parseRules 保护外触发 jsoncpp 异常，gradeForTeaching 未捕获抛出 | deferred-owned-by-open-PR#2251 |
| F-S-agent-05-02 | agent | #2163 | `src/agent/output_verifier.cpp:891-899` | file 模式 rules 可携带 D4 值类断言，parseRules 漏检 artifact.kind 而 runFileCheck 空检查即通过，伪造 100 分 PASS | deferred-owned-by-open-PR#2251 |
| F-S-agent-autonomy-01-01 | agent | #2163 | `src/agent/autonomy/autonomy_holder.h:6-11,29-40` | 课程层自治策略只在 Lab Cockpit 里解析用于展示，从未装入 AutonomyPolicyHolder：学生看到的等级与 lab_ask/execute_plan 实际执行的策略是两套（后者恒为内置 L5/age | pending |
| F-S-agent-cartography-01-01 | agent | #2163 | `src/agent/cartography/cartography_operators.cpp:475` | ProduceOperator determinismGrade 返回 bit_exact，MCP schema stamp 抛异常，算子 schema 无法提供 | fixed |
| F-S-agent-cartography-02-01 | agent | #2163 | `src/agent/cartography/composition.cpp:1923-1931` | `page.width_mm` 非数值时 resolveComposition 抛 Json::LogicError，compose/preflight 报不出 MAPSPEC_INVALID | pending |
| F-S-agent-cartography-02-03 | agent | #2163 | `src/agent/cartography/chart_registry.cpp:107-116` | binding.data 的 value 缺失或非数值被静默当作 0 渲染，NaN/Inf 也不校验（pie 转 int 为 UB） | pending |
| F-S-agent-cartography-03-01 | agent | #2163 | `src/agent/cartography/produce.cpp:396-413,502-513,527-531,555-560` | 交付失败的回滚直接删除已发布路径，而这些路径可能装着上一次成功交付的同名文件——"回滚恢复目录原状"的承诺不成立，且会留下指向已删文件的旧清单 | pending |
| F-S-agent-cartography-05-02 | agent | #2163 | `src/agent/cartography/registry.cpp:445-452` | TemplateRegistry 丢弃模板文件的解析/结构错误且不记 loadProblems，cartography:lint_catalog 对损坏的模板目录仍报 clean | pending |
| F-S-agent-cartography-06-01 | agent | #2163 | `src/agent/cartography/typography.cpp:184-204, 391-404` | splitHardLines 超 64 段静默丢弃且不置 lineBudgetHit，fitTextIntoBox 误报 fits 抑制文本溢出警告 | pending |
| F-S-agent-cartography-06-02 | agent | #2163 | `src/agent/cartography/style_spec.cpp:1000` | validateStyleSpec 对非字符串 kind/resampling 直接 asString()，畸形样式文件使加载抛异常而非返回 problem | pending |
| F-S-agent-harness-01-01 | agent | #2163 | `src/agent/harness/capability_graph.cpp:326-340` | 可行性判据把 `band_count` 当作 `scene_count` 的回退值：单景多波段影像（如 13 波段的 Sentinel-2）会被判定满足 min_scenes=12 的时序能力，规划器据此推荐不可行的时序 | fixed |
| F-S-agent-harness-03-01 | agent | #2163 | `src/agent/harness/entity_resolver.cpp:189-256` | 实体解析的"精确显示名"分支命中第一个同名资产就 break：两个资产共享同一 displayName 时不会触发 ENTITY_AMBIGUOUS，而是静默选中 catalog 顺序里的第一个——直接违反"severa | pending |
| F-S-agent-harness-04-01 | agent | #2163 | `src/agent/harness/harness_tools.cpp:141-176` | harness:tool_manifest 先把工具列表按 offset 切一次，再把它交给 paginate() 按同一 offset 切第二次：任何 offset>0 的分页都返回空页，total 变成页长而不是清单 | fixed |
| F-S-agent-harness-05-01 | agent | #2163 | `src/agent/harness/plan_tools.cpp:1770-1805` | runResultDocument 的 Failed 分支无视 persistEvidence，harness:explain 观察失败运行时会改写 ContextLedger | pending |
| F-S-agent-harness-06-01 | agent | #2163 | `src/agent/harness/scientific_preflight.cpp:205-237` | bandRatioRules 对所有已解析输入做波段检查，绑定可选 qa 掩膜的 NDVI 计划被误判 blocked | pending |
| F-S-agent-harness-06-02 | agent | #2163 | `src/agent/harness/run_loop.cpp:493-494,511-512` | diagnose_run 把 Canceled/Interrupted 终态一律记为 status=completed，且不收集其步骤错误与恢复建议 | pending |
| F-S-agent-harness-06-03 | agent | #2163 | `src/agent/harness/tool_manifest.cpp:20-77,104-118` | 风险表漏掉 cartography:export/produce，写文件工具在 manifest 中显示 read_only、side_effects=false、idempotent=true | fixed |
| F-S-agent-harness-07-01 | agent | #2163 | `src/agent/harness/workflow_analysis.cpp:930-1048` | band_roles 契约按"主输入"定义，分析器却对每条输入边都套整套并集角色：ms+pan 融合等双输入算子的次级输入会被判 BAND_ROLE_UNRESOLVED 且不可修复，合法计划因此 blocked | pending |
| F-S-agent-harness-08-01 | agent | #2163 | `src/agent/harness/workflow_planner.cpp:787-832` | harness:compile_workflow 的 recipe 入口从不做实时 grounding：slotsDoc 只复制 slot 名而不带 ref，共享 grounding 循环对每条都 continue | pending |
| F-S-agent-mapspec-01-01 | agent | #2163 | `src/agent/mapspec/mapspec.cpp:1700-1755` | 隐藏 body 页时 page_if 清理把 layers/symbols/constraints 这些文档级集合也当成"page-0 项"删除：后续页面的声明图层与约束静默丢失，编译常以 unresolvable re | fixed |
| F-S-agent-ops-01-01 | agent | #2163 | `src/agent_ops/ops_driver.cpp:26-34,394-404,407-424,426-444` | OpsDriver 对非字符串 session_id 静默回退到最近会话，status/timeline/export 返回另一会话的数据 | deferred-owned-by-open-PR#2241 |
| F-S-agent-spatial-tools-01-01 | agent | #2163 | `src/agent/spatial_tools/governance_tools.cpp:119-129,312-316,251-261` | project:search 的 facetField 在服务端算完分面后被 pageToJson 整体丢弃：文档承诺的"Facet a field via facetField"永远返回不了任何分面 | deferred-owned-by-track05 |
| F-S-agent-spatial-tools-02-01 | agent | #2163 | `src/agent/spatial_tools/sample_tools.cpp:203-214` | spatial:sample_pixels 的 lon/lat 模式把 OGRErr 当 bool 取反：transformTo 成功返回 0 被当成失败，每个跨 CRS 点都报 "coordinate transfor | fixed |
| F-S-agent-spatial-tools-02-02 | agent | #2163 | `src/agent/spatial_tools/sample_tools.cpp:513-539,541-620` | spatial:compare_rasters 只按尺寸判 incomparable：CRS 与像素大小不同仍照常比较像素并给出 identical/different 结论 | fixed |
| F-S-agent-spatial-tools-03-01 | agent | #2163 | `src/agent/spatial_tools/workflow_preflight_tool.cpp:77-110,241-264` | workflow:preflight 不理解工作流的执行模型：把 output 路径当输入做存在性检查、把 {{step.output}} 占位符当字面路径、又要求 input 必须出现在 params——标准 DAG  | pending |
| F-S-agent-tool-catalog-01-01 | agent | #2163 | `src/agent/tool_catalog/surface_redaction.cpp:31-41` | 边界遮蔽的值字符类在第一个 `@ ! # 空格` 处截断：`password=P@ssw0rd!` 只遮住 `P`，几乎整段口令原样进入 MCP/CLI 输出 | fixed |
| F-S-agent-tools-01-01 | agent | #2163 | `src/agent/tools/classification_tool.cpp:81-104,254-287` | `spatial:classification_diagnosis` 声明的 `covs: number[][][]`（每类 dim×dim 行主序）无法被 `jsonToMatrix` 解析：每类协方差被解码成全 0  | fixed |
| F-S-agent-tools-01-02 | agent | #2163 | `src/agent/tools/agent_session_adapter.cpp:988-1068` | 证据环的 `HarnessVerifier` 只从输出文档取 kind/crs 并把 `requireProvenance` 硬置 false：绕过了 `harness:execute_plan` 的 `deriveEx | pending |
| F-S-agent-03-04 | agent | #2163 | `src/agent/lab_grader_kernels.cpp:1672-1681` | spectral_signature 不按 zones 栅格声明的 NoData 过滤，NoData 区域被当作真实 zone 参与 SAM 均值/最大值判据 | deferred-owned-by-open-PR#2251 |
| F-S-agent-03-05 | agent | #2163 | `src/agent/lab_grader_kernels.cpp:1922-1936` | file_check 用 readAll 无上限读取提交文件，规则未声明 max_bytes 时可被超大文件耗尽评分进程内存 | deferred-owned-by-open-PR#2251 |
| F-S-agent-04-01 | agent | #2163 | `src/agent/mcp_server.cpp:1529-1548` | artifact_read 每页重读并哈希整个文件：大文件分页退化为 O(n²) I/O，且同步阻塞 MCP 主循环 | pending |
| F-S-agent-04-02 | agent | #2163 | `src/agent/mcp_server.cpp:585-592` | installWorkspaceSandbox 在 chdir 失败时仅告警继续：相对路径按工作区校验、却按旧 CWD 打开，可越出沙箱 | pending |
| F-S-agent-05-03 | agent | #2163 | `src/agent/output_verifier.cpp:292-303` | verifyVector 把零宽/零高包围盒（单点或共线点/线图层）判为 extent 为空，合法矢量输出被标失败并令工具状态变 error | deferred-owned-by-open-PR#2251 |
| F-S-agent-cartography-01-02 | agent | #2163 | `src/agent/cartography/cartography_tools.cpp:1769-1772` | export 工具与算子静默丢弃非整型 pages 条目：pdf/svg 不拒绝而导出全部页，png 少导出页 | pending |
| F-S-agent-cartography-01-03 | agent | #2163 | `src/agent/cartography/cartography_tools.cpp:1537-1543, 1553-1561` | lint_catalog 的 token_registry 检查恒为空、recipe 检查为 no-op，仍报告 clean | pending |
| F-S-agent-cartography-02-02 | agent | #2163 | `src/agent/cartography/composition.cpp:883-895` | distribute 跨度不足时把 gap 钳到 0，中间项压到最后一项上却判定 Satisfied 并计入 constraints_solved | pending |
| F-S-agent-cartography-02-04 | agent | #2163 | `src/agent/cartography/chart_registry.cpp:1548-1562` | bindNativeChart 不校验 kind，table/matrix/metric 等 vector_expression 图表被静默绑定成柱状图 | pending |
| F-S-agent-cartography-06-03 | agent | #2163 | `src/agent/cartography/style_spec.cpp:305-335` | resolveTokensRecursive 无深度上限：容器型自引用 token 导致无限递归栈溢出 | pending |
| F-S-agent-harness-05-03 | agent | #2163 | `src/agent/harness/recipe_catalog.cpp:612-651` | 配方自动布线把首个 $outputs 提及者当生产者，显式 inputs 的消费者前置时会生成反向依赖环 | pending |
| F-S-agent-symbology-01-02 | agent | #2163 | `src/agent/symbology/symbology_tools.cpp:446-449,454-465,473-479` | symbology:apply_graduated 的分级范围只取前 20,000 个要素的极值，超出样本最大值的要素不属于任何区间而被 QGIS 直接不绘制，输出未披露这是采样 | pending |
| F-S-agentbench-01-01 | agent | #2163 | `src/agentbench/evaluator.cpp:159-194` | assessRecovery 对每个 FaultSpec 重算全部同类标记，同类多故障共用一次恢复，recovery_quality 虚高或虚低 | pending |
| F-S-agentbench-01-02 | agent | #2163 | `src/agentbench/trace.cpp:95-111` | pathInsideRoot 对退化根回退原始前缀比较，工作区根为 "." 时 "./../etc" 被判定在范围内 | pending |
| F-S-agent-01-05 | agent | #2163 | `src/agent/agent_copilot_dock_widget.cpp:1528-1535` | 工具失败但 errorMessage 为空时 m_lastError 仍为空，运行被判为 Completed 且写入 Pi checkpoint | deferred-owned-by-track05 |
| F-S-processing-02-01 | processing | #2160 | `src/processing/algorithms/registration/model_selector.cpp:122,161-183` | ModelSelector::select 对 options.folds 无上限：MCP select_model 传入超大 folds 时 7×folds×n 循环使工具调用挂起数小时 | fixed |
| F-S-processing-02-02 | processing | #2160 | `src/processing/algorithms/registration/model_selector.cpp:172-175,184-191` | ModelSelector 跳过训练点数不足的 CV 折而非判不可行，违反头文件契约：n=7 时 Polynomial2 仅凭 1 个留出点参与选型 | fixed |
| F-S-processing-03-03 | processing | #2160 | `src/operators/rs/rs_stack_register_operator.cpp:58-64` | rs:stack_register 与 agent 工具把缺失或非数值的 tx/ty/confidence 以默认值 0/0/1.0 入图，伪造出权重为 1 的"零平移"观测进入整体平差 | fixed |
| F-S-processing-04-01 | processing | #2160 | `src/processing/algorithms/sar/sar_metadata.cpp:252-263,432-444` | bandIsBackscatterState 将未识别的已声明状态视作未声明并放行，rs:sar_speckle/texture 不拒绝且输出丢失状态声明 | pending |
| F-S-processing-05-01 | processing | #2160 | `src/processing/algorithms/sar/sar_terrain.cpp:99-105,230-238` | sar_terrain.cpp 地形平化的掩膜只按 θi≥85° 判定，真实叠掩（坡面朝向雷达且 α>θ0）永不被标记，仍输出有效 gamma0 | pending |
| F-S-processing-05-03 | processing | #2160 | `src/processing/algorithms/sar/sar_texture.cpp:166-186,254-255` | sar_texture：displacement ≥ windowSize 时每个像元 pairs==0，整幅输出 NaN 却返回成功 | fixed |
| F-S-processing-08-03 | processing | #2160 | `src/processing/providers/gdal_tools/algorithms/gdal2xyz.cpp:74-80` | gdal2xyz SRCWIN、ogr2ogr SPAT、gdal_retile TILE_SIZE 格式不符时静默忽略并回落默认，整幅/全量结果被当成功返回 | fixed |
| F-S-processing-10-01 | processing | #2160 | `src/processing/providers/generic_cli/generic_cli_algorithm.cpp:426-431,445-448` | GenericCliAlgorithm 与 OtbToolWrapper 失败时用已被循环排空的 readAllStandardOutput() 组错误信息，异常里没有工具输出；#1569 只修了 gdal 包装 | pending |
| F-S-processing-10-02 | processing | #2160 | `src/processing/providers/generic_cli/generic_cli_algorithm.cpp:217-231` | 参数值或模板字面量里只要同时出现 "{" 和 "}"，整个参数就被当作未解析占位符丢弃，仅告警，工具照常运行 | fixed |
| F-S-processing-11-03 | processing | #2160 | `src/processing/providers/otb_tools/algorithms/otb_binary_morphological.cpp:33` | 四个 OTB 包装器（形态学×2、Haralick、LSMS）读取从未声明的 CHANNEL/MIN_REGION_SIZE，GUI 用户无法配置 | fixed |
| F-S-processing-11-04 | processing | #2160 | `src/processing/providers/otb_tools/algorithms/otb_multi_resolution_pyramid.cpp:15-17,32` | otb_multi_resolution_pyramid 声明的 METHOD（重采样方法）从未使用、选择被静默丢弃，-sfactor 却取自未声明的 SFACTOR | fixed |
| F-S-processing-11-06 | processing | #2160 | `src/processing/providers/otb_tools/algorithms/otb_concatenate_images.cpp:9` | otb_concatenate_images 把多影像输入声明成单图层 RasterLayer，GUI 只能选一张，输出等于原样复制却报成功 | fixed |
| F-S-processing-12-01 | processing | #2160 | `src/processing/providers/qgis_algorithms/algorithms/native/native_hillshade.h:168-176,194-202` | native_hillshade 输出栅格从不设置 NoData：NoData 像元被写成源 NoData 值（如 -9999/0），产品元数据错误 | pending |
| F-S-processing-12-02 | processing | #2160 | `src/processing/providers/qgis_algorithms/algorithms/native/native_hillshade.h:127-138` | native_hillshade 分块读取只判空指针：GDAL 读失败返回的无效块被当作高程（NoData 填充或 0），静默成功 | pending |
| F-S-processing-12-03 | processing | #2160 | `src/processing/providers/qgis_algorithms/algorithms/native/native_reproject_layer.h:54-59,78-88` | reprojectlayer 在源图层无 CRS 时变换短路：坐标未变而输出被标为目标 CRS，无任何诊断 | pending |
| F-S-processing-12-05 | processing | #2160 | `src/processing/providers/qgis_algorithms/algorithms/raster/raster_merge_bands.cpp:60-68,93` | raster_merge_bands 只比较宽高，不比较 CRS 与地理变换：同尺寸异网格的图层被静默堆叠为错位产品 | pending |
| F-S-processing-12-06 | processing | #2160 | `src/processing/providers/qgis_algorithms/algorithms/raster/raster_clip.cpp:47-63` | raster_clip/cliprasterbyextent/raster_resample/hillshade/大气校正直接写目标路径，失败时留下残缺文件并毁掉旧结果 | pending |
| F-S-processing-14-04 | processing | #2160 | `src/processing/providers/qgis_algorithms/algorithms/vector/vector_nearest_neighbor.cpp:28-29` | vector_nearest_neighbor 输出 sink 硬编码 Point 却写入参考要素原始几何：参考层为面/线时写出被拒，算法必然失败 | pending |
| F-S-processing-14-06 | processing | #2160 | `src/processing/providers/qgis_algorithms/algorithms/vector/vector_distance_matrix.cpp:61-62` | vector_distance_matrix 的 INPUT_FIELD/TARGET_FIELD 从不解析为字段索引：字段名写错时 ID 列整列为空且运行成功 | pending |
| F-S-processing-14-07 | processing | #2160 | `src/processing/providers/qgis_algorithms/algorithms/vector/vector_extract_by_location.cpp:29-39` | 三个按位置筛选算法的 PREDICATE 枚举顺序不一致：整数 1/2 在 extract 与 select/spatial_query 中语义相反 | pending |
| F-S-processing-algorithms-02-01 | processing | #2160 | `src/processing/algorithms/band_tools.cpp:231-239` | processExtractBandsFile 丢 WAVELENGTH_UNITS：μm 波长产品经 rs:extract_bands 后被下游按 nm 读取 | pending |
| F-S-processing-algorithms-02-02 | processing | #2160 | `src/processing/algorithms/band_tools.cpp:275-280` | processContrastStretchFile 把源 sentinel 声明为输出 NoData，sentinel=0 时拉伸到 0 的有效像元变成 NoData | pending |
| F-S-processing-algorithms-02-03 | processing | #2160 | `src/processing/algorithms/change_detection.cpp:957-965` | ChangeDetection::samChangeAngle 对全零光谱像元返回 0 或 π/2 而非 NaN，零填充区被记为无变化/最大变化 | pending |
| F-S-processing-algorithms-03-01 | processing | #2160 | `src/processing/algorithms/endmember_extraction.cpp:14-135` | pixelPurityIndex 未实现头文件承诺的零方差拒绝，常量影像返回 true 并输出重复的伪造端元 | pending |
| F-S-processing-algorithms-04-01 | processing | #2160 | `src/processing/algorithms/fusion_quality_report.cpp:96,175-179,238-242,263` | FusionQualityAccumulator 把无有效像素块的 tile 记为 Q=0 且各 tile 等权，含 NoData 影像的 qIndex 被拉低致门禁误判 | pending |
| F-S-processing-algorithms-05-01 | processing | #2160 | `src/processing/algorithms/image_enhancement_streaming.cpp:658-697` | PercentClipSelector 的 kRefineCap 只在收集完成后检查，稠密端点 bin 按像元数分配内存，违背 O(tile) 契约 | pending |
| F-S-processing-algorithms-05-02 | processing | #2160 | `src/processing/algorithms/image_enhancement_streaming.cpp:267-283` | 流式 Lee/Kuan/Gamma-MAP 未拒绝负 noiseVariance，权重>1 外推或输出 sqrt(pixel)，与全帧实现/参数面不一致 | fixed |
| F-S-processing-algorithms-06-01 | processing | #2160 | `src/processing/algorithms/image_fusion.cpp:901-920` | processNativeFusion异分辨率映射用floor(xOff*scaleX)忽略MS原点偏移，融合像素错位且无诊断 | pending |
| F-S-processing-algorithms-06-02 | processing | #2160 | `src/processing/algorithms/image_fusion.cpp:918-943` | readMsWindow仅按精确值清洗哨兵，双线性重采样把-9999混成有限数据写入融合产品 | pending |
| F-S-processing-algorithms-07-01 | processing | #2160 | `src/processing/algorithms/mosaic_seamline.cpp:169-181` | BinnedSeamCost 的 maxCells 无上限，cellsX*cellsY 累加器按约 40 B/格分配，用户 JSON 可触发数 GB 分配与 OOM | pending |
| F-S-processing-algorithms-12-01 | processing | #2160 | `src/processing/algorithms/terrain_landform.cpp:118-121` | tpiMultiscale 用户半径 r 无上界,x+r 有符号溢出使窗口下标越界读/崩溃 | already-fixed-or-moved |
| F-S-processing-features-01-01 | processing | #2160 | `src/processing/features/feature_cube.cpp:283-293` | readFeatureCubeMetadata 对栅格元数据里给出的 sidecar 路径做无上限 readAll()，被 crafted 栅格指向大文件或设备文件即无界分配 | pending |
| F-S-processing-framework-01-01 | processing | #2160 | `src/processing/framework/agent_workflow_executor.cpp:238-246, 347-362` | AgentWorkflowExecutor::executeAgentPlan 阻塞路径 60 分钟超时后把仍在运行的未完成流水线报告为 status="success" | pending |
| F-S-processing-framework-01-02 | processing | #2160 | `src/processing/framework/algorithm_preflight.cpp:102-115, 336-372, 511-528` | preflightAdapter 本地输入"存在但 GDAL 打不开"时不产生任何 blocker,valid=true 对不可读证据失败开放 | pending |
| F-S-processing-framework-04a-01 | processing | #2160 | `src/processing/framework/task_center.cpp:2947-2972` | `processNextQueuedTasks` 未解析占位符直接置 Failed，绕过 markTaskFailed：后代永不终止、完成回调丢失 | pending |
| F-S-processing-framework-04a-02 | processing | #2160 | `src/processing/framework/task_center.cpp:3003-3026` | `submitJob` 无 executor 路径用重建请求覆盖调用方 JobRequest，exclusive/title/timeoutMs 被丢弃 | pending |
| F-S-processing-framework-04b-03 | processing | #2160 | `src/processing/framework/task_center.cpp:4468-4481` | submitPipeline 缺锁内 shutdown 复检：shutdown 后仍插入 pipeline 任务，任务永久 Queued 且回调不再触发 | pending |
| F-S-processing-framework-04b-05 | processing | #2160 | `src/processing/framework/task_center.cpp:3657-3687, 3744-3798` | watchdog/dispatchPendingCancels 终结任务后不重跑准入，空出的 slot 不再调度、队列可无限期滞留 | pending |
| F-S-processing-framework-05-02 | processing | #2160 | `src/processing/framework/worker_process_io.h:95-96` | workerReadFrame 不复位 softTimedOut 出参，runInLocalWorker 在首次软超时后遇崩溃/硬超时会无限忙等 | pending |
| F-S-processing-02-03 | processing | #2160 | `src/processing/algorithms/registration/registration_quality.cpp:49-72,163-173` | RegistrationQuality 的"残差矢量场/平均残差"实为位移减中位位移而非拟合残差：旋转/缩放像对被报告为区域性偏差 | pending |
| F-S-processing-03-02 | processing | #2160 | `src/processing/algorithms/sar/sar_baseline.cpp:78-99` | buildPairTruth 在两景都声明绝对锚点时要求轨道绝对窗口重叠，而重复观测干涉对（相隔数天）的窗口必然不相交，合法输入被 ORBIT_EPOCH_MISMATCH 拒绝 | pending |
| F-S-processing-04-02 | processing | #2160 | `src/processing/algorithms/sar/sar_polsar.cpp:180-199` | PolSAR 体散射模型交叉极化项取 2/3 而累积的是单通道 C22，fv=1.5·C22 仅为随机偶极子模型一半，体散射被错分为地表/二次散射 | pending |
| F-S-processing-05-02 | processing | #2160 | `src/processing/algorithms/sar/sar_terrain.cpp:233-239,250-257` | terrainFlattenRaster 在 applyShadowMask=false 时连阴影像元的 NaN 化一并关闭，背向坡面以有限 gamma0 输出且无任何标记 | pending |
| F-S-processing-05-04 | processing | #2160 | `src/processing/algorithms/temporal/temporal_band_roles.cpp:34-39` | temporal 指数算子的位置回退可把两个角色解析到同一波段（swir2=min(6,bandCount)）且无重合守卫，指数恒为 0 | pending |
| F-S-processing-05-05 | processing | #2160 | `src/processing/algorithms/temporal/temporal_change.cpp:242-284` | fitSeasonalTrendBreaks 反向剪枝用 +inf 表示不可拟合，inf−inf=NaN 使比较失效，不可拟合的断点布局无法被剪掉 | pending |
| F-S-processing-07-01 | processing | #2160 | `src/processing/algorithms/temporal/temporal_workspace.cpp:215` | collectionFingerprintInputs 覆盖而非追加 out，带 collection 参数的时序步骤丢失其它栅格输入的缓存指纹，缓存可能误命中 | pending |
| F-S-processing-07-02 | processing | #2160 | `src/processing/algorithms/temporal/temporal_stac_adapter.cpp:40-59` | STAC 资产选择按资产键字母序取第一个 TIFF：Sentinel-2 L2A 条目会选到 aot 单波段而非反射率波段，且无告警 | pending |
| F-S-processing-08-04 | processing | #2160 | `src/processing/providers/gdal_tools/algorithms/gdal_warp.cpp:30-36` | gdal_warp/gdal_grid/gdal_rasterize 丢弃 EXTENT 字符串里的坐标系后缀，范围与栅格坐标系不同即得到错误裁剪区 | pending |
| F-S-processing-08-05 | processing | #2160 | `src/processing/providers/gdal_tools/algorithms/gdal_rasterize.cpp:55-84` | gdal_rasterize 模板分支从不传 -a_srs，模板与矢量坐标系不同时输出栅格坐标系错误 | pending |
| F-S-processing-08-06 | processing | #2160 | `src/processing/providers/gdal_tools/gdal_tool_wrapper.cpp:214-237` | 基类仅在目标不存在时才把 stdout 落盘，gdal_info/ogrinfo 输出到已存在文件时返回旧内容并报成功 | pending |
| F-S-processing-08-07 | processing | #2160 | `src/processing/providers/gdal_tools/algorithms/gdal_dem.cpp:9-15, 27-34` | gdaldem 包装未暴露 -s 比例因子，地理坐标系 DEM 的 slope/aspect/hillshade 按同尺度计算得到错误值 | pending |
| F-S-processing-11-01 | processing | #2160 | `src/processing/providers/otb_tools/algorithms/otb_segmentation.cpp:123-137` | otb_segmentation 同时给出矢量与栅格输出时，vector 模式下 -mode.raster.out 永不写出，整段分割跑完后才报“输出缺失” | pending |
| F-S-processing-11-02 | processing | #2160 | `src/processing/providers/otb_tools/algorithms/otb_radiometric_indices.cpp:38-47` | otb_radiometric_indices 读取未声明的 BLUE..MIR_CHANNEL，波段映射固定为 1..5，非 BGRN 顺序影像的指数会用错波段 | fixed |
| F-S-processing-11-05 | processing | #2160 | `src/processing/providers/otb_tools/algorithms/otb_extract_roi.cpp:24-49` | otb_extract_roi 不把范围从项目 CRS 变换到影像 CRS 就传给 OTB（unit=phy），范围带 CRS 的形式被丢弃，解析失败则输出整幅 | pending |
| F-S-processing-12-04 | processing | #2160 | `src/processing/providers/qgis_algorithms/algorithms/native/native_convex_hull.h:51-52,69-72` | convexhull 输出 sink 沿用输入图层几何类型：点/线图层的凸包多边形写入 Point/LineString 类型的图层 | fixed |
| F-S-processing-14-02 | processing | #2160 | `src/processing/providers/qgis_algorithms/algorithms/vector/vector_difference.cpp:50-56` | 8 个双图层算法的 needsTransform 要求两侧 CRS 均有效：一侧 CRS 缺失时静默不重投影，按混合坐标系做空间比较 | pending |
| F-S-processing-14-03 | processing | #2160 | `src/processing/providers/qgis_algorithms/algorithms/vector/vector_multipart_to_singlepart.h:42-43` | vector_multipart_to_singlepart 的 sink 沿用源图层 Multi* 类型：文件输出时单部件被 writer 重新包成多部件，图层类型未转换 | fixed |
| F-S-processing-14-05 | processing | #2160 | `src/processing/providers/qgis_algorithms/algorithms/vector/vector_field_calculator.cpp:99-100` | vector_field_calculator 不检查表达式求值错误：引用不存在的列等运行期失败时整列写入 NULL 且运行成功 | pending |
| F-S-processing-14-08 | processing | #2160 | `src/processing/providers/qgis_algorithms/algorithms/vector/vector_smooth_geometry.h:32-33` | vector_smooth_geometry 的 ITERATIONS(int) 传入 unsigned 形参：负数到达时循环约 42 亿次，内存指数增长直至耗尽 | pending |
| F-S-processing-14-09 | processing | #2160 | `src/processing/providers/qgis_algorithms/algorithms/vector/vector_merge.cpp:52-54` | vector_merge 输出字段只取第一个图层：其余图层独有的列被静默丢弃，同名异类型列不转换直接写入 | pending |
| F-S-processing-algorithms-01-01 | processing | #2160 | `src/processing/algorithms/band_math_ast.h:974-1001` | Parser::parseLogicOr/parseLogicAnd 的平坦 \|\|/&& 链缺少 #1910 深度护栏，超长合法表达式使 collectRefs/emitBytecode 递归栈溢出崩溃 | pending |
| F-S-processing-algorithms-01-02 | processing | #2160 | `src/processing/algorithms/band_math.cpp:154-161` | BandMath::processFile 直接在目标路径创建输出、未经 staged 原子发布（#617），失败/取消会摧毁该路径上已有的旧结果 | pending |
| F-S-processing-algorithms-02-04 | processing | #2160 | `src/operators/rs/rs_change_streaming.cpp:301-315` | writeMaskFromMagnitude 在幅度不变时取 threshold=min 且用 >= 判定，两幅相同影像经 otsu 得到 100% 变化 | pending |
| F-S-processing-algorithms-04-02 | processing | #2160 | `src/processing/algorithms/fusion_quality_report.cpp:26-35` | universalQIndex 以每个 tile 自身最大值作动态范围 L，Q 与门禁结论随 tile 尺寸变化，与 evaluateFusionQuality 不等价 | pending |
| F-S-processing-algorithms-04-03 | processing | #2160 | `src/processing/algorithms/fusion_quality_report.cpp:231,237,261,288-290` | finalize 的 RASE 用各波段 RMSE 的算术平均而非均方根，系统性低于已发表定义的 RASE | fixed |
| F-S-processing-algorithms-07-02 | processing | #2160 | `src/processing/algorithms/mosaic_quality.cpp:18-24,77-84` | QualityScorer 对 NaN 输入不做防护，score 变为 NaN；compositeOrder 比较器因此不满足严格弱序，paintOrder 未定义 | pending |
| F-S-processing-algorithms-08-02 | processing | #2160 | `src/processing/algorithms/radiometric_calibration.cpp:709-722` | processFile 无波段描述时合成 B<i> 名称，单波段/子集 Landsat 被套上错误波段系数，辐射值静默错误 | pending |
| F-S-processing-algorithms-09-01 | processing | #2160 | `src/processing/algorithms/satellite_products.cpp:694-699` | modisBandRole 把 MODIS b6(1640nm) 标为 SWIR2，按角色选带用 1.64µm 代替 2.1µm 计算 NBR | fixed |
| F-S-processing-algorithms-09-02 | processing | #2160 | `src/processing/algorithms/satellite_products.cpp:1903-1912` | stackToGeoTiff 只按产品级别盖 surface_reflectance，含 ST_B10 的混合堆栈被标成反射率，变化检测状态门放行 | pending |
| F-S-processing-algorithms-09-03 | processing | #2160 | `src/processing/algorithms/satellite_products.cpp:848-864` | assignModisSinusoidalGeoref 直写目标无 staging：失败留半成品并毁旧结果，输出==输入时截断输入 | pending |
| F-S-processing-algorithms-10-01 | processing | #2160 | `src/processing/algorithms/spectral_library.cpp:286-303` | Library::save 用 WriteOnly\|Truncate 先清空再写，写盘中途失败即毁掉既有库文件 | pending |
| F-S-processing-algorithms-11-02 | processing | #2160 | `src/processing/algorithms/spectral_unmixing.cpp:79-87` | unmix() 岭参数绝对下限 1e-9 在小幅值数据上远大于 Gram 对角，丰度被 Gram 混合后重归一化产生系统性偏差 | pending |
| F-S-processing-algorithms-11-03 | processing | #2160 | `src/processing/algorithms/spectral_roi.cpp:145-147,260-265` | meanSpectrum() 按 ROI bbox 一次性分配约 5 字节/像素且无上限，大 ROI 在 QtConcurrent 工作线程内 bad_alloc 终止进程 | pending |
| F-S-processing-algorithms-12-02 | processing | #2160 | `src/processing/algorithms/terrain_landform.cpp:277-320` | geomorphon 对 8 方向均无有效采样的像元输出 form=0 平坦,与"无信息"不可区分 | pending |
| F-S-processing-algorithms-12-03 | processing | #2160 | `src/processing/algorithms/terrain_analysis.cpp:588-604` | 3×3 tpi 在 8 邻域全缺失时令 mean=z 伪造 TPI 0,与 tpiMultiscale #2091 契约相反 | deferred-owned-by-open-PR#2250 |
| F-S-processing-algorithms-12-04 | processing | #2160 | `src/processing/algorithms/terrain_landform.cpp:237-241,269-294` | geomorphon searchRadiusCells 无上限,合法大半径使每方向扫到栅格边界,算子长时间不可取消 | fixed |
| F-S-processing-framework-02-01 | processing | #2160 | `src/processing/framework/fused_chain.cpp:64-96,347-381` | 融合链 NDVI 头部按原始 DN 计算，未减去波段声明的 numeric offset，与未融合算子结果不一致 | pending |
| F-S-processing-framework-02-02 | processing | #2160 | `src/processing/framework/local_worker_host.cpp:147-176` | runInLocalWorker 缺少 frameMatchesOpShape 类型门，畸形 worker 帧以 Json::LogicError 逃逸，破坏 std::runtime_error 契约 | pending |
| F-S-processing-framework-04b-04 | processing | #2160 | `src/processing/framework/task_center.cpp:3887-3906` | 自动重试清空 jobId 并回到 Queued，使同一 Failed 记录重复投递可二次重试或二次派发同一任务 | pending |
| F-S-processing-framework-04b-06 | processing | #2160 | `src/processing/framework/task_center.cpp:4917-4930` | 同一参数键的多个占位符生产者被 QMap 覆盖，链式指纹漏掉生产者且整键被排除输入扫描，缓存可返回旧结果 | pending |
| F-S-processing-framework-04b-07 | processing | #2160 | `src/processing/framework/task_center.cpp:4562-4577` | 融合链 head 的执行指纹不含 tail 参数，缓存命中会用旧阈值产物冒充新参数结果 | pending |
| F-S-processing-gdal-01-01 | processing | #2160 | `src/processing/gdal/gdal_dataset_wrapper.cpp:695-705` | createOutputTiff 在 GDALSetProjection/SetGeoTransform 失败后仍返回数据集句柄，调用方只判空，未定位输出被当作成功 | pending |
| F-S-processing-gdal-01-02 | processing | #2160 | `src/processing/gdal/gdal_cell_geometry.cpp:29-37` | cellSizesMetres 对投影 CRS 直接回传原始线性单位并当作米，英尺制 DEM 的坡度静默偏差 3.28 倍 | pending |
| F-S-processing-11-07 | processing | #2160 | `src/processing/providers/otb_tools/algorithms/otb_haralick_texture.cpp:23-28` | 多个 OTB 包装器的 CLI 键名未对照捆绑的 OTB 9.1.0 核验（Haralick 缺 -texture、mprofiles 键、-sfactor），疑似必然失败 | pending |
| F-S-operators-framework-01-02 | operators | #2159 | `src/operators/framework/chunked_run.cpp:276-283,435-455` | 流水线模式提交成功后不刷新 finalize manifest，而可恢复模式会刷新；同一提交路径在两种模式下对「清单声明的是别的字节」这一状态保护不一致 | pending |
| F-S-operators-framework-02-01 | operators | #2159 | `src/operators/framework/model_catalog.cpp:96-97` | parsePreprocessContract 把声明为非正数或错误类型的 preprocess.scale 静默改写为 1.0，未归一化输入直达模型且无任何诊断 | fixed |
| F-S-operators-framework-02-03 | operators | #2159 | `src/operators/framework/model_catalog.cpp:374-376` | eo.wavelengths_nm 窗口长度/类型错误时被 continue 静默丢弃，该波段的波长预检闸门无声失效——注释声称 "flagged by validateEo below" 但该检查不可能触发 | fixed |
| F-S-operators-framework-02-04 | operators | #2159 | `src/operators/framework/model_catalog.cpp:382-388` | eo.calibration.enforced/state 与 grid 写错类型时被 toBool(false)/toObject() 静默吞掉，强制定标校验闸门无声降级为仅告警的建议 | fixed |
| F-S-operators-gdal-01-01 | operators | #2159 | `src/operators/gdal/gdal_polygonize_operator.cpp:113-117,210-229` | gdal:polygonize 覆盖已有输出时先写进上下文工作目录再 rename 发布；POSIX 的 rename 不能跨文件系统，/tmp 为 tmpfs 或输出在别的挂载上时覆盖必然失败 | pending |
| F-S-operators-gdal-01-02 | operators | #2159 | `src/operators/gdal/gdal_operator_utils.h:38-43` | fmtDouble 用依赖 locale 的 snprintf("%.17g") 拼接 GDAL 选项值：逗号小数点 locale 下 -tr/-te/-srcnodata/-dstnodata 的小数部分被 GDAL  | fixed |
| F-S-operators-opencv-01-01 | operators | #2159 | `src/operators/opencv/opencv_utils.cpp:237-250` | writeMatsToRaster 忽略 GDALClose 的返回值，刷盘失败（磁盘满）时仍返回 true，截断的 GeoTIFF 被当成功交付 | pending |
| F-S-operators-rs-01-02 | operators | #2159 | `src/operators/rs/rs_apply_mask_operator.cpp:269-283, 455-462, 477-480` | rs:apply_mask 的 no_data 不按输出波段 dtype 校验：Byte/UInt16 波段的掩膜像素被 GDAL 钳位成有效值 0 且声明的 NoData（如 -9999）永不匹配，掩膜静默失效 | pending |
| F-S-operators-rs-04-01 | operators | #2159 | `src/operators/rs/rs_modis_import_operator.cpp:21-34` | rs:modis_import 的 parseBandList 静默丢弃非字符串波段项，整数波段数组被解释为空列表，实际叠全部非 QA 波段并返回成功 | fixed |
| F-S-operators-rs-04-02 | operators | #2159 | `src/analysis/classification/rs_post_process.cpp:279-337` | GUI 后处理众数面（RsPostProcess::majorityFilter）只排除 label 0，不排除声明的 NoData 哨兵，与 rs:majority_filter 的 #700 规则分叉，哨兵像素在 G | wontfix-with-reason |
| F-S-operators-rs-05-01 | operators | #2159 | `src/operators/rs/rs_obia_classify_operator.cpp:381,430-447` | rs:obia_classify 按最大标签号稠密分配累加数组，UInt32 标签 4294967295 造成堆越界写 | pending |
| F-S-operators-rs-05-03 | operators | #2159 | `src/operators/rs/rs_obia_hierarchy_operator.cpp:57-65` | rs:obia_hierarchy 的 writeParentCsv 截断写最终 CSV 且不查写错误，失败仍报告 outputParents | pending |
| F-S-operators-rs-06-01 | operators | #2159 | `src/operators/rs/rs_quality_mosaic_operator.cpp:274-299` | rs:quality_mosaic 把 overviews/balancing/provenance 等声明为 string，run() 只认 array/object/bool，参数被静默丢弃 | fixed |
| F-S-operators-rs-06-03 | operators | #2159 | `src/operators/rs/rs_post_classification_change_operator.cpp:328-336` | rs:post_classification_change 对无 CRS 输入假定每像元 30 m（900 m²）却仍标 projected_grid，面积输出凭空捏造 | pending |
| F-S-operators-rs-07-01 | operators | #2159 | `src/operators/rs/rs_sam_classify_operator.cpp:36` | rs:sam_classify schema 把 bands 声明为 integer，parseBands 只认数组，整数选择被静默忽略并全波段分类 | fixed |
| F-S-operators-rs-07-02 | operators | #2159 | `src/operators/rs/rs_recode_operator.cpp:60-80` | rs:recode 调色板重映射按最大目标类号无上限 resize，巨大/INT_MAX 目标导致 GB 级分配或整数溢出 | fixed |
| F-S-operators-rs-07-03 | operators | #2159 | `src/operators/rs/rs_raster_spatial_operators.cpp:315-337` | rs:proximity 未把输入 255 NoData 单元置为 NoData，NoData 区域被写入有限距离值 | pending |
| F-S-operators-rs-07-04 | operators | #2159 | `src/operators/rs/rs_register_images_operator.cpp:72,198-220,324-326` | rs:register_images 不校验参考栅格 geotransform/CRS，缺失时输出伪单位 geotransform 且无投影 | pending |
| F-S-operators-rs-07-06 | operators | #2159 | `src/operators/rs/rs_recode_operator.cpp:262-273` | rs:recode toLabel 只查有限/范围不查整数性，Float32 小数类标被截断后静默重编码 | pending |
| F-S-operators-rs-08-01 | operators | #2159 | `src/operators/rs/rs_sar_coregister_operator.cpp:60-63,141-142` | rs:sar_coregister 把 minPeakRatio 限制在 (0,1]，而内核按 best/second≥1 比较，信度门永不拒绝，去相干像对仍返回位移并写出结果 | pending |
| F-S-operators-rs-08-02 | operators | #2159 | `src/operators/rs/rs_sar_pair_network_operator.cpp:112-122` | rs:sar_pair_network 侧车发布条件短路：目标存在但删除失败时不抛错，仍报成功且遗留 .tmp~，旧侧车被当作新结果 | pending |
| F-S-operators-rs-09-01 | operators | #2159 | `src/operators/rs/rs_sar_speckle_operator.cpp:193-213,234-240` | sar_speckle band=0 绕过逐波段 geocode 状态校验，incidence/mask 波段被当强度滤波 | pending |
| F-S-operators-rs-09-02 | operators | #2159 | `src/operators/rs/rs_sar_polsar_decompose_operator.cpp:84-100` | sar_polsar_decompose 显式四通道映射忽略 assumeReciprocity，静默合并 HV/VH | pending |
| F-S-operators-rs-10-01 | operators | #2159 | `src/operators/rs/rs_sar_terrain_masks_operator.cpp:78-79,383-384,539-543` | rs:sar_terrain_masks 把缺省 35°/0° 几何盖成已声明元数据，下游 flatten 当作实测角度使用 | pending |
| F-S-operators-rs-12-01 | operators | #2159 | `src/operators/rs/rs_spectral_unmixing_operator.cpp:238-243,271,298-301` | rs:spectral_unmixing 在零有效像元时把 meanError 与 abundanceSumDeviation 报成 0.0，QA 伪装成完美重建 | pending |
| F-S-operators-rs-12-02 | operators | #2159 | `src/operators/rs/rs_stack_register_operator.cpp:51-65` | rs:stack_register 的 observations 缺 tx/ty 时静默默认 0，成功解出全零偏移且残差为 0 | fixed |
| F-S-operators-rs-13-02 | operators | #2159 | `src/operators/rs/rs_temporal_extract_regions_operator.cpp:259-283` | extract_regions 仅按单区域 4M 像素限流，区域内总几何内存随区域数累加，可被合法输入耗尽 | pending |
| F-S-operators-rs-14-01 | operators | #2159 | `src/operators/rs/rs_temporal_region_features_operator.cpp:572-578` | region_features 在拟合样本不足时仍把 break_count 写成 0，短序列区域被伪装成"无断点" | pending |
| F-S-operators-rs-15-03 | operators | #2159 | `src/operators/rs/rs_temporal_collection_input.cpp:161-165` | 显式 band 覆盖无法绕过 band_role 预检，角色元数据缺失时文档承诺的 band 优先被拒绝 | pending |
| F-S-operators-rs-16-01 | operators | #2159 | `src/operators/rs/rs_terrain_solar_operator.cpp:299-317` | 生成太阳轨迹时 step_hours 极小会在 1024 上限检查前无界 push_back，导致长时间挂死或 OOM | pending |
| F-S-operators-runtime-02-01 | operators | #2159 | `src/operators/runtime/model_ensemble.cpp:596-600` | runDetectionMember 直接采纳越界 conf/nms_iou 覆盖值——集成检测路径绕过单模型接缝的 [0,1]/(0,1] 校验，conf=2.5 静默发布空产品并报成功 | pending |
| F-S-operators-runtime-02-02 | operators | #2159 | `src/operators/runtime/model_ensemble.cpp:1373-1379, 1477-1481, 1649-1729, 1816-1821` | Labels+weighted_vote 集成产物 classPixelCounts 按 labelDomain(=0) 分配成 [0]——vote 分支从不累计计数，payload 发布伪数据且质量摘要误报"输出全为  | pending |
| F-S-operators-runtime-02-03 | operators | #2159 | `src/operators/runtime/inference_plan.cpp:143-156` | inspectInputRaster 的 dtype 检查遍历 bandSelection 的 [front,back] 区间而非逐个喂入波段——乱序选择完全跳过检查（plan Ready 而 run 拒绝），稀疏选择误 | pending |
| F-S-operators-runtime-03-01 | operators | #2159 | `src/operators/runtime/model_runtime.cpp:1294-1303` | FlightGuard 在持 registry 互斥量时遇异常会在析构中重入同一非递归 mutex 自死锁，同 key 等待者永久挂起 | pending |
| F-S-operators-runtime-05-01 | operators | #2159 | `src/operators/runtime/python_worker_provider.cpp:285-314` | inferNamed 重放阶段再次崩溃时既不 stopWorker 也不置 m_permanentlyDead，health 谎报可用且注册表继续下发僵尸会话 | pending |
| F-S-operators-runtime-06a-01 | operators | #2159 | `src/operators/runtime/tile_inference_engine.cpp:1961-1968` | feather 混合下 mask_threshold 逐块二值化后被加权平均，概率堆栈输出非 0/1 分数 | pending |
| F-S-operators-runtime-06a-02 | operators | #2159 | `src/operators/runtime/tile_inference_engine.cpp:390-398` | 形态学 pass 忽略 GDALClose 延迟刷盘失败，截断的标签产品可被改名发布为成功 | pending |
| F-S-operators-runtime-06a-03 | operators | #2159 | `src/operators/runtime/tile_inference_engine.cpp:1357-1368` | 单输入 run() 从不计算 feed fingerprint，computeFeedFingerprints 被忽略、侧车缺指纹 | pending |
| F-S-operators-runtime-06b-01 | operators | #2159 | `src/operators/runtime/tile_inference_engine.cpp:2790-2813` | classifyScene 把二维 HWC Mat 传给 infer()，违反 4-D NCHW 契约，默认后端上 rs:classify 必失败 | pending |
| F-S-operators-runtime-06b-02 | operators | #2159 | `src/operators/runtime/tile_inference_engine.cpp:3528-3552` | 质量掩膜只校验尺寸与 CRS、不校验 geotransform，错位掩膜会静默屏蔽错误像元 | pending |
| F-S-operators-runtime-06b-03 | operators | #2159 | `src/operators/runtime/tile_inference_engine.cpp:3585-3591,3605,4397` | 多输入通道忽略 inputs[].preprocess.pad（只用全局 pad），provenance 却记录该 pad 已执行 | pending |
| F-S-operators-runtime-06b-04 | operators | #2159 | `src/operators/runtime/tile_inference_engine.cpp:4686-4757` | headUncertainty 对所有类别平面再套 softmax；默认 probability 语义下 entropy/margin 系统性错误 | pending |
| F-S-operators-runtime-06b-05 | operators | #2159 | `src/operators/runtime/tile_inference_engine.cpp:2757-2789,2807-2917,2929-3002` | classifyScene 无全 NoData/覆盖度门禁，全无效窗口仍跑前向并发布有限分类结果 | pending |
| F-S-operators-framework-01-01 | operators | #2159 | `src/operators/framework/chunked_run.cpp:36-48,135-145` | 分块运行身份只含算子 id 与参数 JSON；rs:change_detection 没有像 rs:spectral_index 那样加入输入指纹，输入被原地替换后 marker 命中会把旧产物当本次结果返回 | pending |
| F-S-operators-framework-02-05 | operators | #2159 | `src/operators/framework/model_catalog.cpp:2601-2613` | rankModels/modelsByTask 用原始字符串比对 task，而执行层用 canonicalEoTask 归一化，别名或大小写不同的 manifest 被误判 incompatible 而不可见 | pending |
| F-S-operators-gdal-01-03 | operators | #2159 | `src/operators/gdal/gdal_clip_operator.cpp:152-155` | #1757 的"空洞必须声明、绝不静默零填充"契约只落在 gdal:reproject；gdal:clip 与 gdal:orthorectification 对未声明 NoData 的源仍产出未声明的 0 填充 | pending |
| F-S-operators-io-01-01 | operators | #2159 | `src/operators/io/io_operators.cpp:439-455` | io:reproject 对已带 CRS 的输入仍接受 srcCrsOverride 并静默重新标注像元；同一矛盾在 io:clip 里被类型化拒绝（#1001），这里漏改 | pending |
| F-S-operators-io-01-02 | operators | #2159 | `src/operators/io/io_fabric_operators.cpp:80-109,156-168,203-223,305-317` | 四个数据编织算子的 schema 只声明了实际消费参数的一小部分：collections/ids/sensors/query 等被读取却未声明，按 schema 校验的 agent 与界面无法传入 | fixed |
| F-S-operators-opencv-01-02 | operators | #2159 | `src/operators/opencv/opencv_filter_operators.cpp:347-361,396-410` | Sobel/Laplacian 把 NoData 像元替换成 0 后做卷积，核半径内的有效像元得到被 0 污染的梯度值，且不标记为 NoData | pending |
| F-S-operators-python-01-01 | operators | #2159 | `src/operators/python/pybind_sicnu_operators.cpp:110-127` | run_operator 直接调用 op->run()，绕过 RSOperator::execute()：既不进操作日志，也不做 schema 声明范围校验 | pending |
| F-S-operators-rs-05-02 | operators | #2159 | `src/operators/rs/rs_obia_label_operator.cpp:92-106` | rs:obia_label 未校验 labels 栅格与 input 栅格同网格，错配标签栅格静默产生错误多数票 | pending |
| F-S-operators-rs-06-02 | operators | #2159 | `src/operators/rs/rs_quality_mosaic_operator.cpp:1034-1052` | rs:quality_mosaic 忽略 GDALClose 的 CPLErr，flush 失败仍把 .part.tif 重命名为最终成果并报成功 | pending |
| F-S-operators-rs-06-04 | operators | #2159 | `src/operators/rs/rs_radiometric_calibration_operator.cpp:194-197` | rs:radiometric_calibration 在状态戳写入失败时只 logWarning，radiance 像素被留成 digital_number 仍报成功 | pending |
| F-S-operators-rs-07-05 | operators | #2159 | `src/operators/rs/rs_register_images_operator.cpp:289-290` | rs:register_images 降采样 geotransform 未缩放 gt[2]/gt[4]，旋转参考的输出地理参考错误 | pending |
| F-S-operators-rs-07-07 | operators | #2159 | `src/operators/rs/rs_rx_anomaly_operator.cpp:143-145,164-167` | rs:rx_anomaly 仅拒绝 count==0，单个有效像元时零协方差经 ridge 求逆并成功输出全 0 分数 | pending |
| F-S-operators-rs-10-02 | operators | #2159 | `src/operators/rs/rs_sar_terrain_masks_operator.cpp:396-399,513-518` | rs:sar_terrain_masks 旧别名 lookAzimuth/look_azimuth 不校验有限值，NaN 方位产生全 Normal 掩膜 | pending |
| F-S-operators-rs-10-03 | operators | #2159 | `src/operators/rs/rs_sar_terrain_flatten_operator.cpp:216-225,260-269` | rs:sar_terrain_flatten 的 headingDeg 未做有限性校验，NaN 航向使 gamma0 全 NaN 而有效掩膜仍为 1 | pending |
| F-S-operators-rs-10-06 | operators | #2159 | `src/operators/rs/rs_sparse_unmixing_operator.cpp:181-189,269-304` | rs:sparse_unmixing errorOut 创建或最终关闭失败时在输出路径留下零值丰度栅格 | pending |
| F-S-operators-rs-11-01 | operators | #2159 | `src/operators/rs/rs_spectral_detection_operators.cpp:462-469` | MF/ACE 背景协方差缺少最小样本下限，极少有效像素时岭化求逆仍成功并输出有限分数 | pending |
| F-S-operators-rs-11-02 | operators | #2159 | `src/operators/rs/rs_spectral_reference_input.cpp:481-533` | 内联光谱参考数组没有 kMaxCells 单元上限，文件路径有上限而内联路径可无限物化 | pending |
| F-S-operators-rs-12-03 | operators | #2159 | `src/operators/rs/rs_temporal_collection_input.cpp:233-237` | ProvenanceChannel 只校验宽高、不校验 CRS/仿射，却宣称强制网格一致，掩膜可按错位像素排除样本 | pending |
| F-S-operators-rs-13-01 | operators | #2159 | `src/operators/rs/rs_temporal_decompose_operator.cpp:381-400` | decompose/harmonic_fit/gap_fill 的 2 GiB OOM 守卫只计一份逐景缓冲，实际分配 2–3 份，守卫失效 | pending |
| F-S-operators-rs-15-01 | operators | #2159 | `src/operators/rs/rs_terrain_analysis_operator.cpp:137-176` | terrain_analysis 显式 cellSize 在经纬度 DEM 上按米解释，GUI 传入度值致坡度接近 90° | deferred-owned-by-open-PR#2250 |
| F-S-operators-rs-15-02 | operators | #2159 | `src/operators/rs/rs_temporal_seasonal_breaks_operator.cpp:405-423` | seasonal_breaks 在 robust+compute_ci 下置信区间统计量与 break_mag 点估计不是同一估计量 | pending |
| F-S-operators-rs-16-03 | operators | #2159 | `src/operators/rs/rs_topographic_correction_operator.cpp:89-109` | 地形校正的 DEM 晕环在内部瓦片边界也复制填充，Horn 梯度错误在每个 256px 网格线产生接缝 | pending |
| F-S-operators-runtime-01-02 | operators | #2159 | `src/operators/runtime/detection_tile_engine.cpp:728-741` | DetectionTileEngine::run 的 raw 检测累积上限（8×max_detections）在整个 tile 循环之后才检查，循环内 detections 无界增长，违背"never O(raster) | pending |
| F-S-operators-runtime-02-04 | operators | #2159 | `src/operators/runtime/inference_plan.cpp:460-468, 504-540` | plan gate 8 未镜像 runMultiInput 的喂入绑定/帧数拒绝——喂入数≠契约数、dynamic-T 少于 2 帧、超过 kMaxTemporalFrames 帧时 plan 误报 Ready | pending |
| F-S-operators-runtime-02-05 | operators | #2159 | `src/operators/runtime/model_ensemble.cpp` | 集成 manifest 自身的 eo 契约在运行路径完全未被强制（成员只查各自的 eo）——输入违反校准/波长契约时静默执行，而 plan gate 11 却按集成 eo 拒绝 | pending |
| F-S-operators-runtime-03-02 | operators | #2159 | `src/operators/runtime/model_publish.cpp:619-629` | Window B 孤儿恢复忽略 QFile::remove/rename 返回值：旧 sidecar 贴到未发布产品上，下一次发布删除最后一份已发布主文件 | pending |
| F-S-operators-runtime-04-01 | operators | #2159 | `src/operators/runtime/provenance_verify.cpp:102-119` | verifyProductAgainstModel 只校验 identity 与 digest，头文件承诺的 backend 校验缺失，错后端产物照样判 Ok | pending |
| F-S-operators-runtime-04-02 | operators | #2159 | `src/operators/runtime/openvino_provider.cpp:84-102` | OpenVINO 在 Intel GPU 插件上把设备名报成 cuda:N，无 CUDA 主机的产物 provenance 与注册表 CPU 裁决自相矛盾 | pending |
| F-S-operators-runtime-04-03 | operators | #2159 | `src/operators/runtime/opencv_dnn_runtime.cpp:136-212` | cv::dnn 多输入模型经默认 inferNamed 桥忽略 manifest 头选择与顺序，多 head 按图顺序静默堆叠或写出未声明的额外波段 | pending |
| F-S-operators-runtime-05-02 | operators | #2159 | `src/operators/runtime/tensorrt_provider.cpp:349-367` | TensorRT 工厂忽略 resolved 的 runtime.gpu/cpu 决策，请求 cpu 时仍固定落到 cuda:0 执行且绕过 VRAM 账本 | pending |
| F-S-operators-runtime-06a-04 | operators | #2159 | `src/operators/runtime/tile_inference_engine.cpp:1640-1642` | classesChannelMismatch 用平铺 output.classes 校验每个 head，异构多 head 模型被误拒 | pending |
| F-S-operators-runtime-06a-05 | operators | #2159 | `src/operators/runtime/tile_inference_engine.cpp:919-936` | FeatherAccumulator 内存为 slots×span×栅格宽且无上限，可远超声明的 O(batch·tile·bands) | pending |
| F-S-operators-runtime-06a-06 | operators | #2159 | `src/operators/runtime/tile_inference_engine.cpp:150-155` | readBipWindow 以 int 计算 winX+winW/winY+winH，近 INT_MAX 的稀疏栅格上溢出 UB 并静默丢边缘瓦片 | pending |
| F-S-operators-runtime-06a-07 | operators | #2159 | `src/operators/runtime/tile_inference_engine.cpp:2400-2408` | mean_std 归一化对 std<=0 的通道静默跳过除法，声明值未执行且无诊断 | pending |
| F-S-operators-runtime-06b-06 | operators | #2159 | `src/operators/runtime/tile_inference_engine.cpp:3410-3433,3488-3522,3554-3569` | 时间序列仅探测第一帧的 dtype/NoData 哨兵；后续帧类型或哨兵不同时被静默当有效数据 | pending |
| F-S-operators-runtime-05-03 | operators | #2159 | `src/operators/runtime/tensorrt_provider.cpp:96-126` | TensorRtRuntime::load 先反序列化引擎并建执行上下文、后 cudaSetDevice，多卡 cuda:N 场景把引擎落在错误设备 | pending |
| F-S-app-01-01 | app | #2164 | `src/app/data_project_serializer.cpp:340-352` | write() 把 stale 治理文档警告放进成功 Result，GUI 保存路径丢弃该诊断仍提示“已保存” | pending |
| F-S-app-04-01 | app | #2164 | `src/app/main_window_project.cpp:73` | 实验室记录器是文件级静态指针，项目边界/auto-record opt-out 只清窗口上下文不清它：在关闭自动记录的工程里导出 lab report，会导出上一个工程的实验库 | deferred-owned-by-open-PR#2249 |
| F-S-app-05-01 | app | #2164 | `src/app/qgis_app_facade.cpp:287-300` | 属性表删除/剪切经 QgisApp::deleteSelected 未包 edit command，删除不可撤销且失败被静默 | pending |
| F-S-app-07-01 | app | #2164 | `src/app/qgsmaptoolfillring.cpp:243-251` | fillRingUnderPoint 在没有活动命令时调用 destroyEditCommand，静默撤销上一次已提交的编辑 | pending |
| F-S-app-08-01 | app | #2164 | `src/app/qgsmergeattributesdialog.cpp:637-663` | 合并对话框把"表列索引"当"字段索引"用：有 Immutable 字段时统计量/唯一约束检查落到错误的属性上 | pending |
| F-S-app-classification-02-01 | app | #2164 | `src/app/classification/qgsclassificationmainwindow.cpp:4287-4307` | 加载工程时只还原OA/Kappa却伪造全零混淆矩阵与零P/U/F1，并把精度步骤标记完成 | pending |
| F-S-app-classification-02-02 | app | #2164 | `src/app/classification/qgsclassificationmainwindow.cpp:3521-3591` | 光谱曲线 worker 直接读原始DN不做NoData/忽略值过滤，类均值与σ被NoData哨兵污染 | pending |
| F-S-app-classification-03-01 | app | #2164 | `src/app/classification/rs_accuracy_panel.cpp:213-217` | 精度面板把缺失的混淆矩阵与分指标渲染为 0，重载工程/模型后可导出全零精度报告 | pending |
| F-S-app-dialogs-03-01 | app | #2164 | `src/app/dialogs/product_import_dialog.cpp:348-386` | Product Import 的 Import 提交的是"上次 probe 的预览"，而不是当前路径：探测 A 后把路径改成 B 再点导入，实际注册 A 的产品 | pending |
| F-S-app-display-01-02 | app | #2164 | `src/app/display/remote_map_capabilities_parser.cpp:78-97` | WMS 1.3.0 的 EX_GeographicBoundingBox 被当作文本节点解析，真实 Capabilities 用四个子元素：现代 WMS 的 extent 永远解析失败，夹具用非 schema 形态掩盖 | pending |
| F-S-app-display-01-03 | app | #2164 | `src/app/display/network_probe.cpp:42-63` | TMS 的 y 翻转没有任何实现：探测不处理 `{-y}`（QGIS/TMS 约定），显示 URI 也原样透传；TMS 源要么探测 Offline，要么显示上下翻转 | pending |
| F-S-app-editing-01-01 | app | #2164 | `src/app/editing/rs_roi_semantics.cpp:237-268` | bandStatsPreview 对"整带/整 ROI 全是 NoData"的波段返回 ok=true 与全 0 统计；每带有效像元数不可恢复，无法区分"真 0"与"没有数据" | pending |
| F-S-app-experiment-studio-01-01 | app | #2164 | `src/app/experiment_studio/experiment_studio_dock.cpp:528-537` | 高级 Spec 编辑器的文本改动不使已 Apply 的 spec 失效：Validate/Run 静默使用旧 spec，界面显示的是新文本 | deferred-owned-by-open-PR#2245 |
| F-S-app-experiment-studio-01-02 | app | #2164 | `src/app/experiment_studio/experiment_studio_dock.cpp:1942-1956` | 新 study 报告不清除旧的 first-divergence VM：导出 bundle 会把报告 B 与报告 A 的分歧证据绑在一起 | deferred-owned-by-open-PR#2245 |
| F-S-app-experiment-studio-01-03 | app | #2164 | `src/app/experiment_studio/experiment_studio_dock.cpp:962` | 矩阵表头与导出的 metric 投影取自可编辑的 Metric 输入框，而不是已记录报告的指标：改了字段后整列变 missing，导出标签也错 | deferred-owned-by-open-PR#2245 |
| F-S-app-georeferencer-01-01 | app | #2164 | `src/app/georeferencer/qgsgcplistmodel.cpp:121-134,339-350` | GCP 表的目标坐标编辑把"显示时变换到目标 CRS 的值"直接写回仍带旧 CRS 的点：per-point CRS 与当前目标 CRS 不同时（加载带 crs 列的 .points、会话中切换目标 CRS）目标坐标被存 | pending |
| F-S-app-georeferencer-02-01 | app | #2164 | `src/app/georeferencer/qgsgeoref_shell_window.cpp:1188-1194` | GCP 视图模型丢弃每点的 destinationPointCrs，统一用 REF canvas/panel CRS 重建：输出 CRS 与参考影像 CRS 不同时，REF 十字标与"定位目标点"被画在错误位置 | pending |
| F-S-app-georeferencer-03-01 | app | #2164 | `src/app/georeferencer/qgsgeoreferencermainwindow.cpp:227-230` | SIFT/模板匹配任务按提交时的栅格计算，结果入表却用完成时的当前 SRC 路径/当前 REF CRS：任务期间换图会把像素坐标映射到错误的栅格并贴上错误 CRS | pending |
| F-S-app-georeferencer-04-01 | app | #2164 | `src/app/georeferencer/rs_georeferencing_session.cpp:129` | 首次运行（无 QSettings）时 Sync Zoom 被默认恢复为 ON，与"默认 OFF、跨 CRS 联动会打乱拾取坐标"的显式安全默认相反 | fixed |
| F-S-app-georeferencer-05-01 | app | #2164 | `src/app/georeferencer/rs_template_matcher.cpp:344-368` | 常量模板/常量搜索窗让 TM_CCOEFF_NORMED 返回 NaN，而 `maxV < minScore` 对 NaN 恒为 false：均匀区域的种子被"接受"为搜索窗左上角的假 GCP | pending |
| F-S-app-maptools-01-01 | app | #2164 | `src/app/maptools/qgsavoidintersectionsoperation.cpp:91-100` | "Restore others 按钮调用的 QgisApp::pasteFeatures 为空实现，被裁剪地块无法恢复且残留未闭合 undo macro" | pending |
| F-S-app-obia-01-02 | app | #2164 | `src/app/obia/rs_obia_main_window.cpp:1987-2001` | Consolidate 只保留 classify level 的标签、丢弃其它层的合并结果：可见标签从不改变，却弹出"updated across hierarchy levels"的成功提示 | pending |
| F-S-app-panels-01-01 | app | #2164 | `src/app/panels/data_manager_panel.cpp:1944-2000` | 选中大集合时详情面板对全部子资产做快照查询并拼成一整页 HTML：懒加载/分页只保护了树，检查器重新物化 10 万子项 | pending |
| F-S-app-panels-01-02 | app | #2164 | `src/app/panels/data_manager_panel.cpp:1545-1575` | "Precheck Collection" 在 GUI 线程对集合内每个场景做 GDALOpen：大时序集合一按即长时间无响应，且无进度/取消 | pending |
| F-S-app-shell-02-01 | app | #2164 | `src/app/shell/schema_form_builder.cpp:2052-2066` | setValues 静默应用参数后不重算校验，预填/恢复后 Run 门禁与内联标记仍停留在 rebuild 时的状态 | pending |
| F-S-app-shell-03-01 | app | #2164 | `src/app/shell/workflow_session_controller.cpp:925-967` | TaskPanel/画布步骤的完成路径先发 success、再以硬编码 `AssetKind::Raster` 提交输出且**丢弃 CommitResult**：向量/CSV 输出会提交失败（或注册成错 kind），面板 | pending |
| F-S-app-vertextool-02-01 | app | #2164 | `src/app/vertextool/qgsvertextool.cpp:575-581` | 双击其它要素时 mNewVertexFromDoubleClick 未重置，locked feature 下每次 release 都被吞掉，工具卡死并可凭空插入顶点 | pending |
| F-S-app-visualanalytics-01-01 | app | #2164 | `src/app/visualanalytics/va_cursor_probe.cpp:182-204` | 游标探针把物理值（已套 scale/offset）与存储域 NoData 哨兵比较：带缩放的 ARD 产品里 NoData 像元被当作有效值上报；同时三张图用存储 DN、游标读数用物理值，同一像元出现两个数 | pending |
| F-S-app-visualanalytics-01-02 | app | #2164 | `src/app/visualanalytics/va_workbench_panel.cpp:399-419` | 剖面图为全 NoData 的波段伪造 mean=0：VaSeries 无有效性标记，图表把“没有数据”画成真实 0 均值 | pending |
| F-S-app-widgets-01-01 | app | #2164 | `src/app/widgets/histogram_widget.cpp:88-115` | HistogramWidget 绑定新图层时不清空旧 BandData：新图层名配旧图层直方图/范围，扫描失败时旧数据继续伪装成当前结果 | pending |
| F-S-app-widgets-02-01 | app | #2164 | `src/app/widgets/lab_spec_loader.cpp:220-225` | LabSpec v3 文档跳过全部 v2 结构化字段校验：`contractVersion == 2` 把 "v3 是 v2 严格超集" 的校验承诺整块关掉 | pending |
| F-S-app-widgets-02-02 | app | #2164 | `src/app/widgets/lab_spec_loader.cpp:473-480` | `operator_id`/`action` 未做字符串类型检查：数组或对象值让 jsoncpp 抛 LogicError，loader 以崩溃代替头文件承诺的 typed error | pending |
| F-S-app-widgets-02-03 | app | #2164 | `src/app/widgets/roi_statistics_widget.cpp:187-200` | ROI 统计不做 ROI 图层→栅格 CRS 重投影：跨 CRS 时窗口映射到错误区域，静默给出错误统计 | pending |
| F-S-app-widgets-02-04 | app | #2164 | `src/app/widgets/roi_statistics_widget.cpp:289-300` | 带 ROI 时完全关闭采样预算：窗口是 ROI 外接矩形的全分辨率，全场景 ROI 分配 10GB+ 缓冲并在线程池 lambda 内 std::terminate | pending |
| F-S-app-workbench-02-01 | app | #2164 | `src/app/workbench/mission_context.cpp:367-387` | Agent 上下文路径对大选择集无上限：`missionContextFromSelection` 用 O(n²) 线性去重处理任意长度的选择列表，`missionSummaryJson` 又不截断 selection  | pending |
| F-S-app-workbench-02-03 | app | #2164 | `src/app/workbench/dataset_experiment_panel.cpp:481-486` | 数据集面板丢弃 store 的 scanError：版本扫描失败显示成"该数据集没有版本"，样本计数失败显示成 0 | pending |
| F-S-app-workbench-04-01 | app | #2164 | `src/app/workbench/selection_context.cpp:524-530` | 治理实体选择把 Assets/Results/Runs/Datasets 四类 id 全部塞进 `selectedResultIds`：主对象/任务上下文把它们标成 Result，provenance 解析只查 asse | pending |
| F-S-app-workbench-04-02 | app | #2164 | `src/app/workbench/selection_context.cpp:449-453` | 批量移除图层时对每一层同步触发一次完整快照重算与 changed 广播：关闭/清空 N 层工程触发 N 次全量刷新（每次还复制整个图层表） | pending |
| F-S-app-workbench-05-01 | app | #2164 | `src/app/workbench/temporal_workbench_panel.cpp:108-117` | 只设开始日期（结束为 "Unlimited"）时，时间轴窗口把 `INT64_MAX` 当作结束时刻，`paintEvent` 把巨大的 double 强转成 int（UB）并做 int 减法（UB）：过滤带位置变成垃圾 | pending |
| F-S-app-workflow-01-01 | app | #2164 | `src/app/workflow/pipeline_editor_dock.cpp:356-426` | 编辑器"Check"把**未 lowering 的画布文档**直接喂给 `workflow:preflight`：`$step.port` 占位符被当成字面路径（WF_INPUT_NOT_FOUND）、连线提供的 inp | pending |
| F-S-app-03-01 | app | #2164 | `src/app/main_window_docks.cpp:855-879` | Copilot「在画布中查看计划」丢弃 workflowDefinitionFromJson 的 parseErr，非法计划点击后完全无反馈 | pending |
| F-S-app-05-02 | app | #2164 | `src/app/project_context.cpp:411-418` | clearProject 丢弃 GovernanceStore::clearAll 的 Result，清库失败时旧项目的治理索引被静默保留 | deferred-owned-by-open-PR#2249 |
| F-S-app-06-02 | app | #2164 | `src/app/qgsmaptoolfeaturearray.cpp:337-356` | 要素阵列用 长度/间距 计算拷贝数，INT_MAX 上限等于无上限，百万级预览与复制循环冻结 GUI | pending |
| F-S-app-07-02 | app | #2164 | `src/app/qgsmaptoolsimplify.cpp:303-320` | storeSimplified 用 currentVectorLayer() 写回选中要素，切换图层后把 A 层几何写入 B 层同 fid 要素 | pending |
| F-S-app-07-03 | app | #2164 | `src/app/qgsmaptooloffsetcurve.cpp:519-535` | offsetcurve prepareGeometry 对 centroid 匹配直接使用 vertexIndex(-1)，multiLine.at(-1) 越界读写 | pending |
| F-S-app-07-04 | app | #2164 | `src/app/qgsmaptooloffsetcurve.cpp:162-185` | offsetcurve 多段线单部件偏移结果为多线时 asPolyline 返回空，被修改部件几何被清空 | pending |
| F-S-app-dialogs-02-01 | app | #2164 | `src/app/dialogs/plugin_manager_dialog.cpp:148-171` | Plugin Manager 的 Enable 并不复刻启动路径：声明式 UI 插件只 load 不 describe/attach，也没有 registry 命令，启用后 UI 要重启才出现 | pending |
| F-S-app-vertextool-02-02 | app | #2164 | `src/app/vertextool/qgsvertextool.cpp:542-557` | locked feature 存在时 Ctrl/Shift+点选其它要素顶点仍进入 setHighlightedVertices，debug 断言崩溃、release 下编辑器选中错要素的错顶点 | pending |
| F-S-app-vertextool-02-03 | app | #2164 | `src/app/vertextool/qgsvertextool.cpp:2829-2835` | 图层从工程中移除后 mSelectedVertices/mLockedFeature 仍持有已析构 QgsVectorLayer*，下次操作触发 use-after-free | pending |
| F-S-app-workbench-03-01 | app | #2164 | `src/app/workbench/mission_runtime_store.cpp:190-233` | loadMissionRuntime 把未提供的 projectDocument 当成"无 XML 权威"：.qgz-only 工程点刷新后任务空间变空，下次保存把空 mission 写回两个通道 | pending |
| F-S-app-workbench-03-02 | app | #2164 | `src/app/workbench/mission_runtime_store.cpp:171-207` | sidecar 缺失时 last-good 无条件先于更权威的 XML 通道恢复，一次失败保存后重开会静默回滚一整代 mission | pending |
| F-S-app-workbench-03-03 | app | #2164 | `src/app/workbench/mission_stage.cpp:615-637` | MissionTimeline::fromJson 不校验 Running 任务必须有 run 引用，legacy 导入或篡改档可让 MCP/Pi 面报告假 Running | pending |
| F-S-geospatial-01-01 | geospatial | #2162 | `src/geospatial/gdal_guard.h:66-71` | GdalDatasetGuard::reset() 丢弃 GDALClose 的返回值；raster_convert 的三条转换路径用它关闭可写的 staged 数据集后直接 fsync 并发布，刷盘失败的截断文件被当作 | pending |
| F-S-geospatial-02-02 | geospatial | #2162 | `src/geospatial/cog/cog_presets.cpp:99-115` | Categorical COG 预设未固定 OVERVIEW_RESAMPLING=NEAREST，分类图金字塔层被 GDAL 默认 CUBIC 插值出伪类码 | deferred-owned-by-track02 |
| F-S-geospatial-02-03 | geospatial | #2162 | `src/geospatial/cog/cog_validator.cpp:157-170` | validateCog 把金字塔阈值写死 512 且用 \|\|：BLOCKSIZE≥1024 的合法 COG 被判不合格（io:make_cog 失败），细长影像又过宽 | deferred-owned-by-track02 |
| F-S-geospatial-02-09 | geospatial | #2162 | `src/geospatial/crs/grid_descriptor.cpp:224-243` | checkResamplingPolicy 被声明为「转换的策略闸门」却无任何调用方：translate/warp/overviews 内核对分类栅格放行插值重采样 | pending |
| F-S-geospatial-03-02 | geospatial | #2162 | `src/geospatial/fabric/catalog_service.cpp:688-692,770-771,1074-1076` | catalog 链接式 BFS 在 visited 上限处 break 却不置 walkTruncated，itemFiles 未满时 truncatedByCap=false、且链接分支完全不应用 localMaxDe | pending |
| F-S-geospatial-03-03 | geospatial | #2162 | `src/geospatial/fabric/chunk_plan.cpp:210-226` | EO 分块计划在空间切片完全落在 grid 右侧/下方时触发 std::clamp 前置条件违例，x/y dim size 变负并静默产出 0-chunk 计划（multidim 孪生则抛错） | pending |
| F-S-geospatial-03-05 | geospatial | #2162 | `src/geospatial/fabric/catalog_service.cpp:898,938,1023` | searchPage 把 query.limit 直接当页长，绕过 maxRecordsPerPage 声明的“分页内存硬上限” | pending |
| F-S-geospatial-04-01 | geospatial | #2162 | `src/geospatial/fabric/mirror.cpp:1060-1062` | mirrorChunksImpl 把损坏/不可读 manifest 当空对象覆盖，镜像清单静默丢失、prune 随后删除全部 chunk | pending |
| F-S-geospatial-04-02 | geospatial | #2162 | `src/geospatial/fabric/mirror.cpp:1359-1363` | 镜像 chunk 的 geotransform 用请求范围角点而非 clamp 后源窗口原点，边缘/未对齐块地理参考偏移 | pending |
| F-S-geospatial-04-03 | geospatial | #2162 | `src/geospatial/fabric/mirror.cpp:58,1100-1120,1409-1421` | manifest 写入端无上限而读取端硬限 64MiB：大镜像自我写入后永久不可读，且每 32 chunk 全量重写为 O(n²) | pending |
| F-S-geospatial-05-03 | geospatial | #2162 | `src/geospatial/fabric/query_planner.cpp:952-969` | executeWindow 预算与 bytesRead 只按输出 w*h*8 计，未计 origin 读取，多资产窗口可超预算数倍 | pending |
| F-S-geospatial-05-04 | geospatial | #2162 | `src/geospatial/fabric/virtual_cube.cpp:518-522` | readWindow 的 xOff+width 整数溢出(UB)，越界窗口不拒绝而返回全 NoData | pending |
| F-S-geospatial-05-10 | geospatial | #2162 | `src/geospatial/fabric/query_planner.cpp:575-578,611-622,683-691` | fabricIntentFromJson 静默忽略错误形状的 bounds/ids/collections/slice.extent，过滤退化为无过滤 | pending |
| F-S-geospatial-06-01 | geospatial | #2162 | `src/geospatial/io/cog_options.cpp:25-40` | planCogProduction 的 replaceOrAppend 按大小写敏感匹配键，GDAL 创建选项大小写不敏感，小写 extra 静默不生效且无警告 | pending |
| F-S-geospatial-06-02 | geospatial | #2162 | `src/geospatial/io/metadata_patch.cpp:352-381` | applyMetadataPatch 读回把 NaN/Inf 与颜色解释别名当文本比较，操作已生效却抛 WriteFailed 且清单不刷新 | pending |
| F-S-geospatial-06-03 | geospatial | #2162 | `src/geospatial/metadata/canonical_metadata.cpp:139-149` | inspectRaster/inspectAny 把含凭据的 path 与 SUBDATASETS 原始行写入结果 JSON 和错误详情，绕过 display() 脱敏契约 | pending |
| F-S-geospatial-06-04 | geospatial | #2162 | `src/geospatial/metadata/canonical_metadata.cpp:1055-1252` | inspectMultidim 从不填充 MultidimMetadata::crs 与 VariableInfo::attributes，多维数据的 CRS 与波段角色永远缺失 | pending |
| F-S-geospatial-07-03 | geospatial | #2162 | `src/geospatial/probe/probe.cpp:150-155` | ProbeResult::toJson 同时输出原始 path 与 display_path，带凭据的 URL 未脱敏即进入工具/CLI 输出 | fixed |
| F-S-geospatial-08-02 | geospatial | #2162 | `src/geospatial/products/product_registry.cpp:502-510,584-602` | Sentinel2Adapter 吞掉 MTD 解析异常仍可判 Complete，损坏的核心元数据不降低完整性判定 | pending |
| F-S-geospatial-08-03 | geospatial | #2162 | `src/geospatial/products/product_registry.cpp:687-697` | Sentinel1Adapter 对 manifest.safe 固定上跳两级，完整产品被误判 Invalid 并预检拒绝 | pending |
| F-S-geospatial-08-04 | geospatial | #2162 | `src/geospatial/products/product_registry.cpp:480-496,584-598` | Sentinel2Adapter 根目录最多上跳 4 层，L2A 的 IMG_DATA/R10m 波段文件输入被误判 Invalid | pending |
| F-S-geospatial-08-05 | geospatial | #2162 | `src/geospatial/products/product_registry.cpp:417-426` | Landsat 4-7 波段角色按 TM/ETM 表但波长仍取 OLI 表，B6 热红外被报告为 1610nm | fixed |
| F-S-geospatial-09-02 | geospatial | #2162 | `src/geospatial/remote/http_fetch.cpp:84-87,262-266` | CPL 传输把重定向中间响应的头先于最终响应入表且首次获胜，Content-Type/Content-Length 会取到 3xx 的值 | pending |
| F-S-geospatial-09-04 | geospatial | #2162 | `src/geospatial/remote/http_fetch.cpp:626-639` | 守卫拒绝错误把含 userinfo 的原始 hop URL 放进 details.hop_chain，凭据进入日志/报告 | pending |
| F-S-geospatial-11-02 | geospatial | #2162 | `src/geospatial/remote/safe_remote_open.cpp:116-124` | safeRemoteRasterPath 四条拒绝消息拼接原始 URL，泄露签名/userinfo 凭证，违反头文件 no secrets 契约 | pending |
| F-S-geospatial-12-01 | geospatial | #2162 | `src/geospatial/util/atomic_fs.cpp:770-789` | atomic_fs cleanup 在回滚失败时已先删除 journal，混合代组不再被读端拒绝且无重试机会 | pending |
| F-S-geospatial-03-01 | geospatial | #2162 | `src/geospatial/doctor/env_doctor.cpp:260-265,366,373-379,439,461` | env_doctor 在 Windows 上把 UTF-8 的 applicationDir 当 ACP 解码、又用 path::string() 输出路径，非 ASCII 安装目录会误报 proj.db/data 缺失 | deferred-owned-by-track02 |
| F-S-geospatial-03-04 | geospatial | #2162 | `src/geospatial/fabric/chunk_plan.cpp:404-421` | multidim 空间切片直接除以 geotransform 的 gt[1]/gt[5] 再转 int64，零/极小像元宽（旋转或退化 GT）导致浮点转整数 UB，EO 孪生有 fitsInt64 保护 | pending |
| F-S-geospatial-03-06 | geospatial | #2162 | `src/geospatial/fabric/catalog_service.cpp:615-617,802-807,1063-1066` | 本地 catalog 的 unreadableFiles/skippedFiles 从不进入任何输出，不存在或损坏的根目录返回空页成功，截断之外的数据丢失无任何信号 | pending |
| F-S-geospatial-05-02 | geospatial | #2162 | `src/geospatial/fabric/virtual_cube.cpp:372-385,453-477` | 网格协商跨 CRS：分辨率数值直接比较且 extent 并集混用度/米，产出错误网格或 INT_MAX 拒绝 | pending |
| F-S-geospatial-05-05 | geospatial | #2162 | `src/geospatial/fabric/virtual_cube.cpp:44-63,259-299,583-595` | 旋转栅格 gt[2]/gt[4]≠0 被当北向上：网格 extent 与像元映射错误且无 typed 拒绝 | fixed |
| F-S-geospatial-07-01 | geospatial | #2162 | `src/geospatial/probe/probe.cpp:275-290` | probe 远程回退分支用 nullptr 清除线程局部 HTTP 超时，stage-5 元数据重开不再受 httpTimeoutSeconds 约束 | pending |
| F-S-geospatial-07-02 | geospatial | #2162 | `src/geospatial/probe/probe.cpp:217-218` | probe 的 remoteResource 只认 VsiRemote/RemoteHttp，/vsizip//vsicurl 等嵌套远程 VSI 不受 #809 超时约束 | pending |
| F-S-geospatial-07-06 | geospatial | #2162 | `src/geospatial/multidim/multidim_view.cpp:381-399` | resolveCoordinateIndex 忽略 valuesBounded：截断轴上 Exact 误报 NotFound、Nearest 可能返回错误索引 | pending |
| F-S-geospatial-07-07 | geospatial | #2162 | `src/geospatial/products/cn_product_adapters.cpp:208-215` | CN 产品逐波段分支在缺少 TIFF 时仍发布 path 为空的 measurement 资产（兄弟分支均有空值保护） | pending |
| F-S-geospatial-07-08 | geospatial | #2162 | `src/geospatial/multidim/multidim_cube.cpp:51-65` | cfUnitEpoch 丢弃 CF 单位的数字倍数（"12 hours since"），解析出的 UTC 时刻按倍数偏移却标记为已解析 | pending |
| F-S-geospatial-07-10 | geospatial | #2162 | `src/geospatial/products/cn_product_metadata.cpp:1477-1486` | cnLocateSidecarXml/cnLocateImageTiff 对无目录部分的相对文件名拼出 /stem.xml，合法产品被判无 sidecar | pending |
| F-S-geospatial-09-03 | geospatial | #2162 | `src/geospatial/remote/offline_gate.cpp:726-775` | resolveForPinning 生成的 CURLOPT_RESOLVE 条目中 IPv6 地址未加方括号，libcurl 解析失败后静默放弃 DNS 固定 | pending |
| F-S-geospatial-09-05 | geospatial | #2162 | `src/geospatial/remote/offline_gate.cpp:778-791` | applyGdalNetworkDeny 用只放行哨兵扩展名的白名单实现离线拒绝，URL 以 .__offline_blocked__ 结尾即可联网 | pending |
| F-S-geospatial-09-06 | geospatial | #2162 | `src/geospatial/raster/raster_writer.cpp:299-334` | RasterWriter 整数保真门缺少 GDT_Int8 分支，Int8 波段的越界/NaN 双精度值被 GDAL 静默钳位 | pending |
| F-S-geospatial-11-01 | geospatial | #2162 | `src/geospatial/remote/remote_source_validator.cpp:540-555` | revalidate 在 2xx 无实体头应答中用存储 ETag 与自身比较，误判 Unchanged/etag_strong_equal 并宣称强校验新鲜 | pending |
| F-S-geospatial-11-03 | geospatial | #2162 | `src/geospatial/stac/stac_mapper.cpp:419-438` | canonicalToStacItem 把数据集 CRS 的米制范围直接写成 WGS84 bbox/geometry，生成坐标错误的 STAC Item | pending |
| F-S-geospatial-12-02 | geospatial | #2162 | `src/geospatial/util/atomic_fs.cpp:793-813` | publishStagedGroup 不删除新代缺失的目标 sidecar，旧 .prj/.aux.xml 残留并污染新数据集 | pending |
| F-S-geospatial-10-01 | geospatial | #2162 | `src/geospatial/remote/range_cache.cpp:504-519` | getOrCreateResource/VsiObject 刷新 identity 却不失效旧块，旧内容被当作新强 ETag 长期服务并可污染磁盘 basis | pending |
## 3. 旧 P1 判定表（工作包 C）

GOAL 引用的 `review/swarm-full-2026-11-10/FINAL_REPORT.md` 在磁盘、`.workbuddy/`、全部 git 引用（`git log --all --diff-filter=ADR -- '*swarm-full*'`）中均不存在 → 按 Autonomy default #1 的重定位规则，以现存最早的本地 P1 台账重建 6 行判定表（来源：`.scratch/findings-audit.md` F-001..F-023 与 `review/DEEP_REVIEW_R2.md` F2-01..F2-05，选取其中 6 条 P1 级、位置最明确者；溯源裁决见 DECISIONS.md D-4）。

| # | 来源 ID | 一句话 | 判定位置（origin/master 重定位） | 判定 | 证据 |
| --- | --- | --- | --- | --- | --- |
| P1-1 | F-001 | 线性求解器接受近共线 GCP 无错误信号 | `src/analysis/georeferencing/qgsleastsquares.cpp:74`（`sumNormX < 1e-12` 相对/绝对奇异守卫 + SingularException） | 已修 | `rg 'sumNormX < 1e-12' src/analysis/georeferencing/qgsleastsquares.cpp` → :74；引入提交 `5133f93520`（`git log -S "sumNormX < 1e-12"`） |
| P1-2 | F-002 | 投影求解器静默接受秩亏设计矩阵 | `src/analysis/georeferencing/qgsleastsquares.cpp:372`（SVD 次小奇异值 `< 1e-6*s0` 即抛 SingularException） | 已修 | `rg 's_penultimate < 1e-6' src/analysis/georeferencing/qgsleastsquares.cpp` → :372；同一提交 `5133f93520` |
| P1-3 | F-004 | .points v2 在源栅格已配准时不做像素/地图坐标换算 | `src/app/georeferencer/qgsgcplist.cpp:27`（`rsSaveGcpPointsFile` 现接收 `sourceGeoTransform` 并在保存时换算 map↔pixel；CSV 头含 crs 列 :37） | 已修 | `rg 'sourceGeoTransform' src/app/georeferencer/qgsgcplist.cpp` → :27 |
| P1-4 | F-005 | 混合目标 CRS 的 GCP 列表静默产出错误拟合 | `src/app/georeferencer/qgsgcplist.h:41-56`（每点 crs 列 + `destCrs` 回退：`destCrs on load … otherwise destCrs is used for all loaded points`） | 已修 | `rg 'destCrs on load' src/app/georeferencer/qgsgcplist.h` → :41 |
| P1-5 | F2-02 | offline gate 全局开关是裸 bool（数据竞态） | `src/geospatial/remote/offline_gate.h:20`（"The flag is atomic … Thread-safe (atomic load)" — 已重构为独立模块 + 原子标志） | 已修 | `rg 'atomic' src/geospatial/remote/offline_gate.h` → :20 |
| P1-6 | F2-05 | io:reproject srcCrsOverride 死参数 | `src/operators/io/io_operators.cpp:454`（`options.sourceCrsOverride = params::getString(...)` — 参数已被 WarpOptions 功能性消费；文件自 runtime/ 移至 io/） | 已修 | `rg 'options.sourceCrsOverride' src/operators/io/io_operators.cpp` → :454；引入提交 `0f5743e4a0`（`git log -S "options.sourceCrsOverride"`） |

判定汇总：6/6 已修（F-001/F-002/F2-05 修复含在 `5133f93520`、`0f5743e4a0` 等提交中），无"仍在"项 → 无需优先修复；`src/analysis/**` 两条位于写范围外但判定为已修，不产生越权改动。判定于 origin/master `c728cf9a` 执行。

## 4. Workflow 盘点（Phase 0.5）

| Workflow | Job | ENABLE_TESTS | timeout | 备注 |
| --- | --- | --- | --- | --- |
| ci.yml | tier1-fast-required | ON（Linux） | 360 | 快速必需层，ccache |
| ci.yml | tier2-full-integration | ON（Linux, sanitizer 独立 job 内 ON） | 360 | 全量集成 |
| ci.yml | tier3-windows-deps | —（依赖构建） | 300 | vcpkg 依赖栈 |
| ci.yml | tier3-platform-windows | OFF→ON（L522 附近） | 360 | 仅编译+烟测，无 ctest |
| ci.yml | tier3-platform-macos | OFF→ON（L638 附近） | 360 | 仅编译，无 ctest |
| ci.yml | appimage-package | — | 360 | 打包 |
| platform-tests-optin.yml | macos-tests | ON（opt-in，workflow_dispatch） | 360 | #1682 的 macOS opt-in 车道（已有）；Windows 无车道（注释声明：依赖栈仅在 ci.yml 内） |
| python-runtime.yml | package | — | — | Python 运行时 |
| pi-runtime.yml | package | — | — | Pi 运行时 |

→ 本 track R1 增补：`windows-test-tier` / `macos-test-tier` 两个有界测试 job（有界 = 仅构建 tier=platform 标签选中的测试目标并运行），不新增 workflow 文件、不新增 CI action（Autonomy default #7）。

## 5. ADR 盘点（Phase 0.5）

实测重复组（`ls docs/adr | sed 's/-.*//' | uniq -d`）：0130×8、0131×2、0134×3、0135×2、0136×2、0137×2、0138×2、0142×2、0143×2、0144×3、0147×2、0148×4、0159×2、0163×4、0165×2、0166×4、0172×2、0174×2、0177×2 —— 共 19 组、46 个文件卷入（GOAL 开题仅列 6 组，实测更多；重编号细则见 DECISIONS.md D-5）。最高编号：待 R10 实测（GOAL 称 0178）。

## 6. 根目录陈旧脚本盘点

`git ls-files build.cmd configure_wb7.cmd build_wb7.cmd` → 仅 `build.cmd`（configure_wb7.cmd / build_wb7.cmd 不存在于工作树也不存在于 origin/master）。`build.cmd` 内容含陈旧绝对路径（D-028）→ R10 移出根目录。
