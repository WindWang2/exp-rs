# 39 条位置核对输入（内嵌清单精简版）

核对基线：worktree HEAD = `08653f39d8`（origin/master 2026-12-29，含 #3019）。
对每条：① 文件存在；② 引用行处代码与摘要相符（贴 3–5 行上下文）；③ 不符则按符号名重定位并记新行号；④ 标注入口（MCP 工具 / 槽 / 公开 API）。

## A1 · Agent（12）

| # | 编号 | 位置 | 入口 |
|---|---|---|---|
| 1 | AG3-01-F05 | src/agent/harness/tool_shortlist.cpp:68（另 233-239） | harness:tool_shortlist 工具，tags:[42] / tags:[""] |
| 2 | AG3-01-F06 | src/agent/harness/context_checkpoint.cpp:460-468 | checkpoint JSON fromJson，fact_identities 异形 |
| 3 | AG3-02-F02 | src/agent_ops/task_center_executor.cpp:254-264 | 任务完成后 Clear Completed 与 poll() 竞态 |
| 4 | AG3-02-F03 | src/agent/spatial_tools/sample_tools.cpp:371-382 | spatial:sample_features，fields[] 非字符串元素 |
| 5 | AG3-02-F04 | src/agent/spatial_tools/spectral_spatial_tools.cpp:253-267 | WAVELENGTH 乱序/重复 [500,700,600] |
| 6 | AG3-02-F05 | src/agent/spatial_tools/spectral_spatial_tools.cpp:94-98 | WAVELENGTH_UNITS=um 被当 nm |
| 7 | AG3-02-F06 | src/agent/runtime/agent_tool_host.cpp:859-867 | Copilot 会话同步跑重 IO 工具（GUI 线程） |
| 8 | AG3-02-F07 | src/agent/widgets/download_center_widget.cpp:233-238 | loadHistory() 超大/损坏 JSON |
| 9 | AG3-02-F08 | src/agent/widgets/output_preview_widget.cpp:158-166 | thumbnail 未完成时面板销毁 |
| 10 | AG3-02-F09 | src/agent/widgets/output_preview_widget.cpp:94-103 | 首个下采样像素 NaN/Inf |
| 11 | AG3-02-F10 | src/agent_ops/repair_approval.cpp:243-255 | 确定性 random_device 工具链下 secret/nonce |
| 12 | AG3-02-F12 | src/agent/tool_catalog/agent_tool_catalog.cpp:569-608 | search_tools modalities:"optical,sar" |

## A2 · App（13）

| # | 编号 | 位置 | 入口 |
|---|---|---|---|
| 13 | UI3-02-F05 | src/app/shell/workflow_session_controller.cpp:963 | 末步 Completed 但 commitTaskOutput() 失败 |
| 14 | UI3-02-F06 | src/app/qgsclipboard.cpp:523-535 | 剪贴板跨 CRS 转换失败仍返回未转换要素 |
| 15 | UI3-02-F09 | src/app/obia/rs_obia_main_window.cpp:1101 | uncertainty.csv sidecar 表头缺失/截断/非数值 |
| 16 | UI3-02-F12 | src/app/main_window.cpp:502 | canWrite() 过但 sidecar 序列化写失败 |
| 17 | UI3-02-F13 | src/app/main_window.cpp:564 | autosave 在大/慢存储上阻塞 GUI |
| 18 | UI3-02-F15 | src/app/session/crash_record.cpp:309-317 | payload >32KiB 按字节截断破坏 JSON |
| 19 | UI3-02-F16 | src/app/session/recovery_dialog.cpp:220 | sidecar 删除失败（只读/占用） |
| 20 | UI3-02-F17 | src/app/qgis_app_facade.cpp:382 | Discard 后 rollBack()==false |
| 21 | UI3-03-F02 | src/app/widgets/roi_statistics_widget.cpp:260,361 | worker 运行中面板销毁 / epoch 递增竞态 |
| 22 | UI3-03-F03 | src/app/workbench/georef_dual_window.cpp:553-557 | 重载图层后 Swipe 的 QPointer 失效 |
| 23 | UI3-03-F04 | src/app/workbench/classification_studio_widget.cpp:49-107,225 | runMagicWandAt() 无生产调用方 |
| 24 | UI3-03-F05 | src/app/widgets/cross_section_widget.cpp:125 | ceil(length) 超 int 范围 |
| 25 | UI3-03-F06 | src/app/widgets/roi_statistics_widget.cpp:314-317 | ROI bbox 映射像素坐标超 int |

## A3 · Vendored（14）

| # | 编号 | 位置 | 入口 |
|---|---|---|---|
| 26 | VD-01-F01 | src/core/pal/feature.cpp:2593 | 公开 PAL API + 空 GEOS_POINT + extract() |
| 27 | VD-01-F02 | src/core/pal/geomfunction.cpp:294 | 公开 reorderPolygon() 全共线输入 |
| 28 | VD-02-F01 | src/core/plugin_host.cpp:251 | Python 插件名与 native 插件同名覆盖 |
| 29 | VD-02-F02 | src/core/proj/qgscoordinatereferencesystem.cpp:3272 | PROJ < 9.2 无 PJ_TYPE_DERIVED_PROJECTED_CRS |
| 30 | VD-02-F03 | src/core/proj/qgscoordinatereferencesystem.cpp:2753-2757,2990-2994 | PROJ code 查询失败被当空列表 |
| 31 | VD-04-F01 | src/core/qobjectuniqueptr.h:103-106,167-170 | reset() 自赋值 double delete |
| 32 | VD-04-F02 | src/core/qgis.h:6898-6908 | qgsDoubleToString 负 precision 溢出 |
| 33 | VD-05-F03 | src/gui/antigravity_codeeditor_stubs.cpp:704-705,715-720,744-749 | HTML frame 编辑重复刷新/嵌套事件循环 |
| 34 | VD-05-F04 | src/gui/antigravity_codeeditor_stubs.cpp:751-763,786-817 | 来源模式切换未同步 enabled |
| 35 | VD-07-F01 | src/gui/vector/qgsvectorlayerproperties.cpp:1065-1075 | Save Multiple Styles styleIndex==0 跳过碰撞检查 |
| 36 | VD-09-F04 | src/core/textrenderer/qgstextrenderer.cpp:1342-1354 | setFillSymbol(nullptr) 后绘制 shape 背景 |
| 37 | VD-09-F07 | src/core/vectortile/qgsvectortileutils.cpp:369-372 | styleUrl https + sprite "./sprite" 相对解析 |
| 38 | VD-09-F08 | src/gui/auth/qgsauthconfigedit.cpp:50-66 | auth disabled 分支读未初始化 buttonBox |
| 39 | VD-10-F05 | src/gui/qgsexpressionbuilderwidget.cpp:1221 | 导出表达式磁盘满/短写 |
