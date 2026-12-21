# fix: 主干 CI 转绿(GCC 编译与离线包守卫)+ #2739 回归验证 + 第四波遗留清偿 + 全量快速套件复跑

Track: `zcode/foundation-main-green-and-wave4-debt-202612` · base: `origin/master@07758c42c`(2026-12-18)· 证据:`.planning/foundation-main-green-and-wave4-debt-202612/EVIDENCE.md`(CI 仅用于定位原始失败,所有门禁均为本地构建/测试)

## P0 (out of scope)

- `src/app/workbench/inspector_host.cpp:42-44`(cd1e30a895 引入):`InspectorHost` 的 `m_sections` 成员先于 `QWidget` 基类析构,基类删除子 section 时 `destroyed` lambda 仍访问已销毁的 `m_sections`,gdb 捕获 `QList<InspectorSection*>::detach → qt_assert → SIGABRT`。该文件不在本 track 写范围;本 track 仅在 `tests/test_r14_D_vector_edit_honesty.cpp` 的 `ShellFixture` 析构中显式删除 sections,使测试到达真实 oracle。产品侧修复(析构时先断开/清空 section 连接)移交 workbench track。

## 摘要

1. **主干编译转绿(Linux GCC)**:`tests/test_obia_integration.cpp:44` 的 `const double geoTransform[6]` 传入 `GDALSetGeoTransform(double*)`(MSVC 放行、GCC 拒绝,CI run 50308062127 Tier 1/Tier 2 同一失败)→ 去 const;同类写法扫描器 `scripts/ci/compile_changed_guard.{sh,py}`(166 处 C API + 92 处 C++ 成员调用,24 处合法 const_cast)→ 扫描出并修复子代理审计发现的第二处盲区外违规 `tests/test_harness9_contracts.cpp:736`(`GDALDataset::SetGeoTransform` 成员形式)。R1 后 0 违规(变异验证红绿均过)。
2. **离线包守卫转绿(macOS CI 唯一失败腿)**:根因 = `49ef26440e`(W2b-07..33)把 `build_offline_bundle.sh --incremental` 语义从"overlay 不删"改为"保留通过 manifest 校验的 data/samples、清除其余条目"(manifest 由重扫 payload 生成,overlay 会把陈旧文件重新列进 manifest),`tests/test_r22_infra_bundle_guard.sh` 的 incremental 腿仍钉旧契约 → 平台无关假红。测试 oracle 同步新契约(复用断言 + 陈旧条目清除断言 + 删除越界断言),变异验证咬合。
3. **#2739 的 25 处修复逐一编译并回归验证**(此前 PR 正文自认"本地没有可编译工程,这批回归测试还没有跑过"):25 行验证表见下;#2739 自带回归全部执行;其中 4 处修复(#2723/#2724/#2725/#2732)在 #2739 中无任何测试 → wave5 补 11 条用例(源契约钉 + 行为级 + 对抗审查补的负向咬合例),全部通过。
4. **第四波 deferred 清偿**:#2652 的 9 条 `deferred-<scope>` 逐条处置(6 条已被后续波次治愈 → already-fixed;3 条仍在 → 实修:SP-04-F01 grader 序检查展开 acceptedAlternatives、SP-05-F06 lab_source 错误码遍历、SP-07-F02 broker 锁外 IO);15 条 `deferred-followup` 处置(1 条 already-fixed,14 条 wontfix-needs-design 逐条写明依据);#2646 的 4 条 justified P3 复核入表。
5. **W1b 悬挂根因**(基线既有,第四波 track 记 OUT_OF_SCOPE):`64f8a43629`(12-08 W4 sweep)给 `QgisApp::toggleEditing` 的保存路径新增模态 Save/Discard 确认框,而两个 W1b 用例直接在已修改层上调用 facade 却未武装本文件既有的 `armModalRecorder` → 模态 exec() 永久阻塞 → 300s 超时。自 12-08 起两用例必然悬挂(与宿主负载无关)。修复 = 测试侧武装记录器(产品行为正确)。
6. **全量快速套件分块复跑**:`ctest -LE "SLOW|LONG_RUN|tier=platform" -j1` 按 200-test 块执行 12813 条 FAST,最终 **12461 passed / 352 failed / 35 skipped / 0 Not Run**,总 wall time **6331.69 s**。首批 20 条失败已修并复跑;剩余 352 条按 fixture-path 87、source-root-env 36、python-env 32、host/perf 7、host-ui 5、product-baseline 185 分类,详见 EVIDENCE.md `FAST_SUITE`。全套件不是绿的,未把基线失败改写成通过。

## #2739 验证表(25 行,问题号 · 命令 · 退出码)

以下命令均在 worktree 的 `.build/linux-dev` 下执行,`QT_QPA_PLATFORM=offscreen`、`-j1`;2726 使用该 PR 新增的精确用例名,避免同 target 的既有时相用例掩盖回归结论。

| 问题 | 命令 | 退出码 |
| --- | --- | --- |
| 2714 | `ctest -R test_gdal_tool_wrapper -j1` | 0 |
| 2715 | `ctest -R test_gdal_tool_wrapper -j1` | 0 |
| 2716 | `ctest -R test_r33_t04_spectral_claim_contract -j1` | 0 |
| 2717 | `ctest -R test_terrain_analytics_e2e -j1` | 0 |
| 2718 | `ctest -R test_operators_swarm_w4_35 -j1` | 0 |
| 2719 | `ctest -R test_mosaic_blend -j1` | 0 |
| 2720 | `ctest -R test_sift_matcher -j1` | 0 |
| 2721 | `ctest -R test_r31_t03_post_process_cancel -j1` | 0 |
| 2722 | `ctest -R 'test_r26_workbench_classification_ux|test_r27_t04_classification_orphan' -j1` | 0 |
| 2723 | `ctest -R test_app_wave5_review2739_pins -j1` | 0 |
| 2724 | `ctest -R test_app_wave5_review2739_pins -j1` | 0 |
| 2725 | `ctest -R 'test_app_wave5_review2739_pins|test_app_wave5_export_behavior' -j1` | 0 |
| 2726 | `ctest -R 'phenologyThreshold excludes day-of-year 0' -j1` | 0 |
| 2727 | `ctest -R test_io_uri -j1` | 0 |
| 2728 | `ctest -R test_split_leakage -j1` | 0 |
| 2729 | `ctest -R test_split_leakage -j1` | 0 |
| 2730 | `ctest -R test_geospatial_swarm_w4_31 -j1` | 0 |
| 2731 | `ctest -R test_io_grid_descriptor -j1` | 0 |
| 2732 | `ctest -R 'test_app_wave5_review2739_pins|test_obia_main_window' -j1` | 0 |
| 2733 | `ctest -R test_agent_swarm_p2_spatial_tools -j1` | 0 |
| 2734 | `ctest -R test_spectral_agent_tools -j1` | 0 |
| 2735 | `ctest -R test_object_hierarchy -j1` | 0 |
| 2736 | `ctest -R test_object_hierarchy -j1` | 0 |
| 2737 | `ctest -R test_object_hierarchy -j1` | 0 |
| 2738 | `ctest -R test_classifier_mlp -j1` | 0 |

## deferred 处置表(24 + 4 行,每行有且仅有一个状态)

### #2652 `deferred-<scope>` 9 行

| 状态 | 编号 | issue | 位置 | 处置说明 |
| --- | --- | --- | --- | --- |
| already-fixed | X-UI-06-F02 | #2311 | src/processing/framework/algorithm_engine.cpp:47 | 上游 #2630 已修:algorithm engine 与 outputs_commands.cpp:448 一致,显式以 GUI 身份(QSettings("SICNU","SICNU GEO RS"))读取;现场注释(:50-53)逐字吻合 gist 修复建议 |
| already-fixed | AG-13-F01 | #2314 | src/agent_ops/task_center_executor.cpp:244-255 | 上游 cd386aca0c(#2694)已修:行被 clearCompletedTasks 剪除后查 JobEngine 存活 job 快照终态;现场带 "#2312 AG-13-F01" 注释 |
| already-fixed | AG-13-F02 | #2314 | src/agent_ops/repair_approval.cpp:235-248 | #1733/AS-007 HMAC 重构 + 5cf0127d3f(constantTimeEqual/64-hex digest)+ issue #2312 评论区抽样人工复核确认修复;gist 最小选项(文档标注工具链支持)已落地(:244 "Linux: getrandom(2)/dev/urandom") |
| already-fixed | SP-02-F03 | #2313 | src/workflow/artifact_gc.cpp:235-246 | 上游 fa305efdbc 已修:主文件先 rename 隔离再清 sidecar,逐 artifact fail-closed staging;现场注释逐字吻合 gist 修复建议 |
| fixed | SP-04-F01 | #2313 | src/grader/grader_matcher.cpp:42-53 | 本 track 实修:satisfyingStageEvidence 按 rubric.dimensions[].criteria[] 展开 evidenceKey 匹配的 acceptedAlternatives 联合匹配(与 judgeStage 同语义),evidenceId 排序去重;回归 tests/test_grader_wave5_alternatives.cpp(2 用例,先红后绿) |
| fixed | SP-05-F06 | #2313 | src/recipes/lab_source.cpp:103-107 | 本 track 实修:filesWithSuffix 改 increment(ec) 错误码遍历(#1463 形状;provider_interfaces.cpp collectIds 一侧已被上游修复);扫描竞态降级为部分结果,不再抛 filesystem_error |
| fixed | SP-07-F02 | #2313 | src/science_context/broker.cpp:155 | 本 track 实修:synthesize 锁内一次元数据快照(liveAuthority/capFacts shared_ptr/catalogGeneration/recipe revision+digest/sourceInfo),resolver/recipe-router/cache/observability 均内部自锁对象在锁外执行;回归 tests/test_science_context_wave5_broker_lock.cpp(阻塞 resolver 期间独立请求必须完成) |
| already-fixed | SP-07-F03 | #2313 | src/science_context/agent_adapter.cpp:359-361 | 上游已修:RecipeRouterResult::totalMatches(:62)进管线(recipe_router.cpp:360),工具层 total 如实上报、truncated 按 hits<totalMatches 计算;与 exp.science_context.v1 TruncationMeta 契约一致 |
| already-fixed | UI-18-F03 | #2310 | src/teaching/lab_completion_ledger.cpp:359-362 | 上游 53412c86bf(R30-T07 #2061)已修:unscoped 投影按 labId 去重,跨课程重名经 entryKey(labId,courseId) 落位;现场注释吻合 gist 修复建议 |

### #2652 `deferred-followup` 15 行

| 状态 | 编号 | issue | 位置 | 处置说明 |
| --- | --- | --- | --- | --- |
| wontfix-needs-design | UI-07-F02 | #2310 | src/app/dialogs/stac_browser_dialog.cpp:465 | worker-fetch cursor 的 timeout/cancel 需要 async STAC open 重设计(网络+UI 生命周期状态机);现场核实仍为同步 fetch 分支;属新增产品面决策 |
| wontfix-needs-design | UI-08-F05 | #2310 | src/app/georeferencer/qgsgeoreftransform.cpp:234,260 | per-call QgsCoordinateTransform cache + worker offload 是 perf 重构,现现场无安全 seam(每次 transform 现建对象已正确释放);现场核实未变 |
| wontfix-needs-design | UI-11-F02 | #2310 | src/app/classification/qgsclassificationmainwindow.cpp:3007-3012 | in-flight callback guard 跨 open-image 状态机,需独立 slice;现场核实未变 |
| wontfix-needs-design | UI-11-F03 | #2310 | src/app/classification/qgsclassificationmainwindow.cpp:4485-4492 | path-restore ordering 依赖与 UI-11-F02 同一状态机 slice;现场核实未变 |
| wontfix-needs-design | UI-11-F05 | #2310 | src/app/classification/rs_classify_flowchart_widget.cpp:355,367 | flowchart setter wiring 需跨 5 条 result path 的 per-flow state plumbing;现场核实未变 |
| wontfix-needs-design | UI-12-F05 | #2310 | src/app/widgets/band_role_combo.cpp:19-30 | async populate 改 combo 契约需 caller audit;现场核实仍为同步 open+warn 模式 |
| wontfix-needs-design | UI-16-F03 | #2310 | src/app/obia/rs_obia_main_window.cpp:947-952 | OBIA rehydrate worker offload(GUI 线程 IO 重设计);现场核实 rememberClassification 仍为同步持有;属线程模型重设计 |
| wontfix-needs-design | UI-17-F04 | #2310 | src/app/teaching_admin/teaching_admin_dock.cpp:151-156 | Windows batch-grader terminate 路径平台特定(#ifdef 隔离),本 Linux 宿主不可测;跨平台 kill 语义需设计 |
| wontfix-needs-design | X-UI-02-F02 | #2311 | src/app/classification/rs_classify_flowchart_widget.cpp:69 | inline setStyleSheet px scaling 需 uiScale token 转换设计;现场核实未变 |
| wontfix-needs-design | X-UI-03-F02 | #2311 | src/app/teaching_admin/teaching_admin_dock.cpp:157-176 | 与 UI-17-F04 同族 Windows-only GUI-join;同理由 |
| wontfix-needs-design | X-UI-03-F03 | #2311 | src/agent/agent_copilot_dock_widget.cpp:534-540 | copilot nested-processEvents 状态机重设计;**文件被本 track 写范围排除(→ 03/04/05 track)**,处置按"需重设计+移交"双依据 |
| wontfix-needs-design | X-UI-03-F04 | #2311 | src/app/widgets/python_script_editor.cpp:42 | python editor in-process QThread 架构漂移(既有 documented follow-up);现场核实 runner+QThread 结构未变 |
| wontfix-needs-design | X-UI-06-F03 | #2311 | src/app/workbench/georef_dual_window.cpp:250-252 | dual-window sync 子系统生产不可达,wiring 属产品决策;现场核实未变 |
| already-fixed | AG-03-F02 | #2312 | src/agent/raster_display_service.cpp:42 | 上游已修:bandStatistics 的 GUI 线程同步扫描已移出(现场 :44 带 "#2312 AG-03-F02" 注释记录旧形态) |
| wontfix-needs-design | AG-12-F03 | #2312 | src/agent/runtime/agent_tool_host.cpp:858-864 | discovery execute offload 需 host worker pool 契约;现场核实 spatial execute 仍同步;引入 offload 属运行时契约设计 |

### #2646 justified P3 4 条

| 状态 | 编号 | 位置 | 处置说明 |
| --- | --- | --- | --- |
| wontfix-needs-design | R2-8 | src/processing/framework/output_retention.cpp(sink 注入点) | evaluateRetention 唯一调用方仍是 CLI 进程(outputs_commands.cpp:586);GUI dry-run 面属新增产品面(source-track D-012 决策保留),接口存在、sink 语义被 test_output_retention 锁定 |
| wontfix-needs-design | R2-15 残余 | src/app/dialogs/notification_center_dialog.cpp(重开探测) | WorkspaceService 无 store 生命周期信号(其头不在本 track 写范围),窗口级 file-identity 探测列为后续项;残余与 #2646 处置时一致 |
| wontfix-needs-design | R2-17 | src/app/diagnostics_bundle.cpp(home 大小写) | 产品目标 Linux,大小写不敏感 home 替换维持不做(代码内限界注释保留) |
| wontfix-needs-design | R3-8 | src/app/notification_store.h(beforeMs) | NotificationFilter::beforeMs 仅测试使用,头注释 Reserved 保留;SQL/内存双路径对称性所需(notification_store.cpp:406/448/464 现场核实) |

## 剩余清单 / 边界

1. **P0 产品 UAF(移交 workbench track)**:`InspectorHost` teardown;见 PR 顶部。测试侧 containment 不替代产品修复。
2. **全量快速套件不是绿的**:最终 12461 passed / 352 failed / 35 skipped / 0 Not Run,总 wall time 6331.69 s;首批 20 条已修并复跑。不会把解析失败或虚绿写成通过。
3. **fixture-path 87 条 + source-root-env 36 条**:相对 `__FILE__` 使已提交的 model/corpus fixture 解析到 `.build/tests/data`;W4-43/W4-46 源契约测试依赖缺失的 `SICNU_SOURCE_DIR`。属测试基础设施批量迁移,超出 R9 首批 20 条预算。
4. **python-env 32 条 + host/perf 7 条 + host-ui 5 条**:27 条 SRE 解释器错配、5 条 Python packaging 解析失败、GDAL/Qt/perf/offscreen 差异。保留日志;RSS 项需性能 owner 复测。
5. **product-baseline 185 条**:未修改模块的契约漂移、崩溃或悬挂,包括 preflight/golden output-port 误判、catalog/surface/meta 漂移、dataset/experiment/promotion 契约失败、runtime 崩溃等;逐条 target/断言见 EVIDENCE.md 与原始 chunk 日志。
6. **14 条 wontfix-needs-design**:见 #2652 follow-up 表;需要异步状态机、线程模型或跨 track 产品决策,不在本 PR 静默实施。
7. **not-executed**:SP-05-F06 的确定性 mid-scan 删除竞态注入;以 #1463 同型错误码遍历先例和既有 `test_lab_source` 行为回归覆盖,理由见 EVIDENCE.md。

## Review

三份独立只读审查已完成(基线清单 / 对抗审查 / Standards-Spec),详见 `REVIEW_LOG.md`:P0/P1 open = 0;R2-1 已随 wave5 11/11、honesty 24/24、定向 108/108 实跑关闭。R9 新增 fixture 修正由主代理按同一 AGENTS 准则复核,未扩大首批 20 条预算,未修改只读产品模块。最终构建、#2739 精确回归 62/62、lab_source 10/10、R9 IO 49/49、GdalErrorHandler 8/8、operator fixture 19/19、OBIA 3/3 全部通过。
