# BASELINE — p2p3-inline-a-agent-app-vendored-202612

- 分支基点：`origin/master` = `08653f39d803257be6532d899e4bdb99562511ed`（2026-12-29，含 #3019）。
- GOAL 快照基线 `8ef6a2daa` → 本基线的增量（`git log --oneline 8ef6a2daa..origin/master`，11 commits）：
  80b3e249d3, d2da6a2a3e, 8c6e0b6bc1, b8c4765a23, ddddedb08f, 3608a5bb75, b1cfc489c4, 55bb8446fb, ca674b465e, 6436eea7d2, 8da56f680d, 08653f39d8（#3019 merge）。
- 开放 PR：**0**（`gh pr list --state open --limit 50` → `[]`）。`OWNED_BY_OPEN_PR` 表：**空**。
- gh 登录态：WindWang2（keyring）。

## Vendored 本地修改约定（Phase 0 第 5 步）

`gh pr diff 3006`（vendored-w1 批次）：`src/core`、`src/gui` 修改**无** `exp-rs` 前缀或补丁清单标注；注释为普通解释性文字，个别文件沿既有 `ANTIGRAVITY: #<issue> hardening` 风格。**仓库无统一约定** → 按 autonomy defaults 第 2 条：本 track 每个 vendored 改动块上方加 `// exp-rs <清单编号>: <一句话原因>`（新增标注方式，记 DECISIONS.md D2）。

PR 3006 wontfix 条目（VD-07-F03）理由写法：指出引用块是既有的 QwtPlot 桩/vtable 规避、全部使用点已有空守卫、无可复现缺陷、恢复需超出本片范围 —— 沿用该粒度。

## 39 条定位核对表（子代理#1 独立核对，HEAD=08653f39d8）

图例：**已修** = 守卫/修复已在 HEAD（多为带注释回归守卫）→ 处置 `already-fixed`；**在案** = 缺陷仍在 → 真修 `fixed`；**存疑** = 复核后定。

| # | 编号 | 状态 | HEAD 位置（新行号） | 入口 |
|---|---|---|---|---|
| 1 | AG3-01-F05 | **部分** | boundedFilter 66-74 挡非串；但 scoreCandidate tag/family 循环 108-115 无空串守卫，显式 `tags:[""]` 仍 `find("")` 全匹配 | harness:tool_shortlist |
| 2 | AG3-01-F06 | 已修 | stalenessReport 455-475（isObject+path isString+revision isIntegral） | checkpoint JSON fromJson/staleness/resume |
| 3 | AG3-02-F02 | 已修 | 252-265 fallback 带 `#2312 AG-13-F01` 注释：row 消失后 job snapshot 仲裁 Succeeded→kCompleted / Cancelled / Failed | TaskCenterExecutor poll 循环 |
| 4 | AG3-02-F03 | 已修 | 376-387 非字符串 → typed INVALID_PARAMETER | spatial:sample_features |
| 5 | AG3-02-F04 | 已修 | 262-269 `all_of>0`+`is_sorted`+`adjacent_find` 判重 | 光谱 continuum 校验 |
| 6 | AG3-02-F05 | 已修 | 94-104 读 WAVELENGTH_UNITS（um/µm/micrometers/microns ×1000，m ×1e9） | readSpectrum() |
| 7 | AG3-02-F06 | **在案** | 同步执行点 900-909 `( *spatial )->execute( args )`（readDiscovery 含 raster_inspect/vector_inspect：92-110）；对照 748/768 python 路径已走 QtConcurrent | AgentToolHost::execute()（GUI keeper 线程） |
| 8 | AG3-02-F07 | 已修 | loadHistoryFrom 105-127（16MiB 上限 + schema fail-closed + 条数截断） | DownloadCenterWidget::loadHistory() |
| 9 | AG3-02-F08 | 已修 | dtor 165-174 等待全部 QFutureWatcher（注释引 exit-139） | OutputPreviewWidget dtor |
| 10 | AG3-02-F09 | 已修 | 93-106 种子 ±inf，非有限跳过 | thumbnail 下采样拉伸 |
| 11 | AG3-02-F10 | 已修 | randomHex 138-156 用 getentropy（注释点名 MinGW random_device 确定性）；nonce 写入 201 | repair_approval issueApproval |
| 12 | AG3-02-F12 | **在案** | matcher 562-609 多 facet 间 AND（`allMatched`）；meta_protocol_tools.cpp:38/115 契约文本 = "ANY-of" → 语义矛盾。host 解析 797-811 收数组或逗号串 | MCP search_tools |
| 13 | UI3-02-F05 | 存疑→复核 | 963-973 失败分支（step→failed、panel setFailed、statusMessage、早退）——是否覆盖"末步 Completed 但 commit 失败"触发 | WorkflowSessionController::onTaskUpdated |
| 14 | UI3-02-F06 | **在案** | 517-532 转换失败 → 保留未转换几何继续粘贴（注释引 UI-02-F01/#2316） | QgsClipboard::transformedCopyOf |
| 15 | UI3-02-F09 | 已修 | 解析在 rs_obia_operator_adapter.cpp:447-505（坏表头 475-479/截断 486-490/非数值 498-502 均 typed error） | OBIA uncertainty.csv |
| 16 | UI3-02-F12 | **在案** | 505-518 catalog sidecar 嵌入失败仅 qWarning | QgisDesktopWindow::writeAutosaveSidecar |
| 17 | UI3-02-F13 | **在案** | 565-574 project->write 同步在 GUI 槽内 | autosaveTick |
| 18 | UI3-02-F15 | **在案** | 305-325, 329-344 仍字节截断（"honest clamp"） | CrashRecord live payload |
| 19 | UI3-02-F16 | **在案** | 212-224 publish 失败→219 `QFile::remove(staged)` 返回值未查 | RecoveryDialog::onRecover |
| 20 | UI3-02-F17 | 已修 | 378-388 `!rollBack()` → MessageBar Critical | facade stop-editing Discard |
| 21 | UI3-03-F02 | **在案** | 253-269, 356-370 worker 线程裸读 m_requestEpoch | RoiStatisticsWidget::computeStatistics |
| 22 | UI3-03-F03 | **在案** | 547-564 QPointer 失效重建但 base/compare 层仅创建时 set | GeorefDualWindow::onToggleSwipeComparison |
| 23 | UI3-03-F04 | **在案** | runMagicWandAt 全仓仅 tests 调用（定义 877-895；头 253；tests 109/125/133） | 死槽裁决 |
| 24 | UI3-03-F05 | **在案** | 121-129 `static_cast<int>(ceil(length))` 先窄化后 clamp | cross-section profile |
| 25 | UI3-03-F06 | **在案** | 312-317 floor/ceil→int→clamp，超范围 UB | ROI bbox 像素映射 |
| 26 | VD-01-F01 | **在案** | 2589-2598 GEOS_POINT 分支直访 x[0],y[0]；extractCoords 129-139 无空点守卫 | PAL FeaturePart::createCandidates |
| 27 | VD-01-F02 | 已修 | 291-310 `convexHull.size()<3 → return false` | GeomFunction::reorderPolygon |
| 28 | VD-02-F01 | 已修 | 246-255 同名即 reportPluginFailure+false | PluginHost::loadPythonPlugin |
| 29 | VD-02-F02 | 已修 | 3269-3285 `#if PROJ_VERSION >= 9.2` | CRS 类型校验 |
| 30 | VD-02-F03 | 已修 | 2988-3002 codesQueryFailed 判空跳过 authority | CRS 数据库同步 |
| 31 | VD-04-F01 | 已修 | reset 167-173 自赋值守卫（注释点名 double delete） | QObjectUniquePtr |
| 32 | VD-04-F02 | 已修 | 6893-6908 负 precision 界内才 cast；已有回归 tests/test_core_swarm_w5_01.cpp:122 | qgsDoubleToString |
| 33 | VD-05-F03 | 存疑→复核 | 704-763 各槽 beginCommand/endCommand 包裹；未见明显二次刷新/嵌套循环残留 | QgsLayoutHtmlWidget 槽群 |
| 34 | VD-05-F04 | 已修 | 774-805 Manual/Url radio 槽尾部同步 enabled | 来源模式切换 |
| 35 | VD-07-F01 | 已修 | 1060-1076 注释 "first style is not exempt" + 全样式 exists 避撞 | Save Multiple Styles |
| 36 | VD-09-F04 | 已修 | 1342-1354 fillSymbol 空→break | 文本渲染 shape 背景 |
| 37 | VD-09-F07 | 已修 | 364-377 `.` 前缀走 QUrl::resolved（RFC 3986） | sprite URL 解析 |
| 38 | VD-09-F08 | 已修 | 41-76 disabled 分支不调 setupUi；65-66 `if (buttonBox)` | QgsAuthConfigEdit 构造 |
| 39 | VD-10-F05 | 已修 | 1212-1230 打不开报错；1222-1228 短写 `!= payload.size()` 报错 | exportUserExpressions_pressed |

统计：已修 21 + 部分 1（#1）+ 在案 14（#7,12,14,16,17,18,19,21,22,23,24,25,26 + #33 存疑）+ 存疑 2（#13, #33）。复核轮内收敛 #13/#33；#1 补全。

## 测试落点表（源文件 → 测试目标）

| 源文件 | 测试目标 | 备注 |
|---|---|---|
| agent/harness/tool_shortlist.cpp | test_tool_shortlist (:13881) | 一行式宏 |
| agent/harness/context_checkpoint.cpp | test_context_checkpoint (:13879) | 一行式宏 |
| agent_ops/task_center_executor.cpp | test_agent_ops_task_center_executor (:14056) | TEST_PREFIX |
| agent/spatial_tools/sample_tools.cpp | test_edit_sample_tools (:16940) | |
| agent/spatial_tools/spectral_spatial_tools.cpp | test_spectral_agent_tools (:16817) | |
| agent/runtime/agent_tool_host.cpp | test_agent_tool_host (:11241) | |
| agent/widgets/download_center_widget.cpp | test_download_center (:2743), test_download_center_restore (:2768) | |
| agent/widgets/output_preview_widget.cpp | test_results_panel_preview_dnd (:26314), test_execution_authority_11 (:16499) | |
| agent_ops/repair_approval.cpp | test_agent_ops_core (:14039), test_cli_agent_ops (:14090), test_r27_t03_approval_gate (:22560) 等 | |
| agent/tool_catalog/agent_tool_catalog.cpp | test_agent_tool_catalog (:5240) | |
| app/shell/workflow_session_controller.cpp | test_workflow_session_controller (:10859) | |
| app/qgsclipboard.cpp | test_r14_D_vector_edit_honesty (:20538) | |
| app/obia/rs_obia_main_window.cpp | test_obia_main_window (:9366) | adapter 另见 test_app_swarm_w1_08 |
| app/main_window.cpp | **无测试目标编译该 TU**（:17882 仅注释） | 相关：test_autosave_store, test_recovery_dialog |
| app/session/crash_record.cpp | test_crash_record (:2129) | |
| app/session/recovery_dialog.cpp | test_recovery_dialog (:2161) | |
| app/qgis_app_facade.cpp | test_app_swarm_w1_08, test_maptool_layer_guard (:5270), test_r14_D_vector_edit_honesty | |
| app/widgets/roi_statistics_widget.cpp | test_roi_statistics_widget (:6994) | TU 亦在 fixture app_shell |
| app/workbench/georef_dual_window.cpp | test_georef_dual_window (:7647), test_georef_dual_window_workbench (:15788) | |
| app/workbench/classification_studio_widget.cpp | test_classification_studio_widget（D15 foreach :16205；fixture :17575 直编 TU） | tests/test_classification_studio_widget.cpp 有 3 处调用 |
| app/widgets/cross_section_widget.cpp | 无专项目标（fixture app_shell :18187） | test_r27_t04_cross_section_async 不编该 TU |
| core/pal/feature.cpp + geomfunction.cpp | test_core_swarm_w5_09（W5 foreach :25836，qgis_core_contract 车道） | |
| core/plugin_host.cpp | test_plugin_host (:11063) 等 5 个 | |
| core/proj/qgscoordinatereferencesystem.cpp | test_crs (:656) 等 40+ | |
| core/qobjectuniqueptr.h | test_core_swarm_w5_04 (:25855 追加 sicnu_core) | |
| core/qgis.h | test_core_swarm_w5_01（负 precision 回归已在 :122） | |
| gui/antigravity_codeeditor_stubs.cpp | test_codeeditor_stubs (:1681) | |
| gui/vector/qgsvectorlayerproperties.cpp | test_vector_properties (:7197) 等 | |
| core/textrenderer/qgstextrenderer.cpp | test_core_swarm_w2_14 (:1578), test_core_swarm_w5_14 | |
| core/vectortile/qgsvectortileutils.cpp | test_core_swarm_w5_15（source_contract 车道） | |
| gui/auth/qgsauthconfigedit.cpp | **无测试引用（缺口）** | |
| gui/qgsexpressionbuilderwidget.cpp | test_gui_swarm_w5_16（gui_contract 车道）, test_codeeditor_stubs | |

## 新增测试注册决策（D4 定稿）

- `test_a1_w2`：显式 `qt_add_executable` 块（模板 = test_agent_swarm_p2_spatial_tools :25092）+ `Catch2::Catch2WithMain Qt6::Core Qt6::Gui Qt6::Widgets sicnu_agent GDAL::GDAL` + `sicnu_link_jsoncpp` + include src/tests/binary dir + `CMAKE_SOURCE_DIR` define（F02 源契约断言需要）+ `sicnu_discover_tests(TEST_PREFIX "test_a1_w2::" TIMEOUT 300)`。
- `test_a2_w2`：同模板 + app TU 直编需要时仿 D15 Package G（:16205）。
- `test_a3_w2`：模板 = test_swarm_fix_vendored (:23449)，链 `qgis_core qgis_gui`；vendored 纯契约条目优先 `sicnu_add_qgis_core_contract_test` / `sicnu_add_qgis_gui_contract_test` 车道（:350/:390）。
- 分钟级用例：`sicnu_add_test(... LABELS SLOW)` 一行式或 `set_tests_properties(... PROPERTIES LABELS SLOW)`；默认注入 FAST（:103-140）。

## 基线定向运行

（构建完成后回填：每个上表相关目标的 `ctest -N -R` 匹配数 + 首次定向运行结果）
