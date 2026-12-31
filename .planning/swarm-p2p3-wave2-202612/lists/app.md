# exp-rs 2026-12-23 全项目深审 — 应用层 P2/P3 清单

共 28 条（P2 28 / P3 0）。完整描述见各分片/横切报告。

| 编号 | 级别 | 位置 | 问题摘要 |
|---|---|---|---|
| UI3-01-F02 | P2 | src/app/data_project_serializer.cpp:740 | v3 workspace restore 先提交 clear、再逐项独立提交 upsert，任一后续写入失败会留下部分治理索引并仅告警；若用户随后保存，serializer 可能从该仍可写的部分索引重建项目文档，造成治理条目丢失 |
| UI3-01-F04 | P2 | src/app/dialogs/run_history_dialog.cpp:228-245 | [P2][生命周期] src/app/dialogs/run_history_dialog.cpp:228-245 workspace A 已打开历史；切换到 B（B 路径不可写/schema 过新）导致 open 失败，或关闭 workspace 使 provider 返回空 |
| UI3-01-F05 | P2 | src/app/dialogs/data_doctor_dialog.cpp:308-316 | [P2][原子写] src/app/dialogs/data_doctor_dialog.cpp:308-316 覆盖已有报告时写入/ flush 失败（磁盘满、配额、设备错误） |
| UI3-01-F06 | P2 | src/app/dialogs/runtime_observability_dialog.cpp:533-540 | [P2][原子写] src/app/dialogs/runtime_observability_dialog.cpp:533-540 覆盖已有 CSV/JSON 指标文件时 write 或 flush 失败 |
| UI3-01-F07 | P2 | src/app/dialogs/stac_browser_dialog.cpp:670-678 | [P2][错误传播] src/app/dialogs/stac_browser_dialog.cpp:670-678 导出 batch report 时磁盘满/短写/flush 失败 |
| UI3-01-F08 | P2 | src/app/diagnostics_bundle.cpp:529-530 | [P2][路径编码] src/app/diagnostics_bundle.cpp:529-530,748 Windows 用户名或用户选择的 zip 路径含中文/非 ASCII 字符 |
| UI3-01-F09 | P2 | src/app/diagnostics_bundle.cpp:392-421 | [P2][原子写] src/app/diagnostics_bundle.cpp:392-421 替换已有 bundle 时 remove 成功、rename 失败（权限变化、目标重新被占用、文件系统错误） |
| UI3-01-F10 | P2 | src/app/diagnostics_bundle.cpp:147-153 | [P2][资源上限] src/app/diagnostics_bundle.cpp:147-153,714-724 SICNU_TRACE 开启且活动/轮转 trace 日志很大（数 GB） |
| UI3-01-F11 | P2 | src/app/classification/rs_roi_tool_sam_prompt.cpp:398-409 | [P2][并发] src/app/classification/rs_roi_tool_sam_prompt.cpp:398-409 SAM 推理运行期间销毁/切换 map tool，worker 恰好完成并复制 mTarget |
| UI3-01-F12 | P2 | src/app/classification/qgsclassificationmainwindow.cpp:3989-3995 | [P2][科学正确性] src/app/classification/qgsclassificationmainwindow.cpp:3989-3995 类别至少一个 band 有有效样本，另一个 band 的 ROI 像素全为 NoData/ignored |
| UI3-01-F13 | P2 | src/app/georeferencer/qgsgcplistmodel.cpp:331-352 | [P2][数值] src/app/georeferencer/qgsgcplistmodel.cpp:331-352 在可编辑 GCP 坐标列输入 nan、inf 或 -inf（默认 delegate 是 QLineEdit） |
| UI3-01-F14 | P2 | src/app/georeferencer/rs_template_matcher.cpp:307-313 | [P2][数值] src/app/georeferencer/rs_template_matcher.cpp:307-313 极端 seed（如 2147483646）或极大 searchRadius 经现有 API 进入；halfT>0 时 sc + halfT signed overflow |
| UI3-01-F15 | P2 | src/app/georeferencer/rs_georeferencing_session.cpp:21-25 | [P2][设置] src/app/georeferencer/rs_georeferencing_session.cpp:21-25,93-128 从旧版本升级，已有 Georeferencer/geometry、lastPointsPath、lastDestCrs 等设置 |
| UI3-02-F05 | P2 | src/app/shell/workflow_session_controller.cpp:963 | [P2][状态机/错误传播] src/app/shell/workflow_session_controller.cpp:963 pipeline 最后一个步骤 Completed，但 commitTaskOutput() 因输出无效、只读或注册失败而返回失败 |
| UI3-02-F06 | P2 | src/app/qgsclipboard.cpp:523 | 剪贴板跨 CRS 转换失败仍返回未转换要素，粘贴调用方会把源 CRS 坐标写入目标图层，造成静默空间错位；位置 src/app/qgsclipboard.cpp:523-535 |
| UI3-02-F09 | P2 | src/app/obia/rs_obia_main_window.cpp:1101 | [P2][错误传播/证据] src/app/obia/rs_obia_main_window.cpp:1101 已有 uncertainty.csv sidecar，但表头缺失、行被截断或含非数值 |
| UI3-02-F10 | P2 | src/app/layout/qgslayoutdesignerdialog.cpp:145 | [P2][边界/契约] src/app/layout/qgslayoutdesignerdialog.cpp:145 自定义布局具有极端长宽比，使总估算字节数低于 4 GiB，但某一边超过 30,000 px；以 raster 导出 |
| UI3-02-F11 | P2 | src/app/main.cpp:296 | [P2][会话/错误状态] src/app/main.cpp:296 运行一次 CLI 工具查询，然后正常启动 GUI |
| UI3-02-F12 | P2 | src/app/main_window.cpp:502 | [P2][错误传播/持久化] src/app/main_window.cpp:502 canWrite() 预检通过，但实际 sidecar 序列化阶段 SICNU catalog 写入失败 |
| UI3-02-F13 | P2 | src/app/main_window.cpp:564 | [P2][线程/性能] src/app/main_window.cpp:564 大型或慢速存储上的脏项目达到 autosave 间隔 |
| UI3-02-F15 | P2 | src/app/session/crash_record.cpp:315 | crash payload 超过 32 KiB 时按字节截断可能破坏 JSON 结构，导致崩溃记录无法解析、最近通知/任务诊断丢失；位置 src/app/session/crash_record.cpp:309-317 |
| UI3-02-F16 | P2 | src/app/session/recovery_dialog.cpp:220 | [P2][错误传播] src/app/session/recovery_dialog.cpp:220 sidecar 目录只读、文件被占用或删除失败 |
| UI3-02-F17 | P2 | src/app/qgis_app_facade.cpp:382 | [P2][生命周期/错误传播] src/app/qgis_app_facade.cpp:382 Stop Editing 选择 Discard，provider 的 rollBack() 返回 false |
| UI3-03-F02 | P2 | src/app/widgets/roi_statistics_widget.cpp:260 | [P2][并发] src/app/widgets/roi_statistics_widget.cpp:260,361 启动整幅或大 ROI 统计→worker 通过 !self 检查后、读取 m_requestEpoch 前，GUI 线程销毁面板；或新请求在 band checkpoint 附近递增 epoch |
| UI3-03-F03 | P2 | src/app/workbench/georef_dual_window.cpp:553-557 | [P2][生命周期] src/app/workbench/georef_dual_window.cpp:553-557 Load Source/Reference→开启 Swipe→再次 Load Source 或 Reference→旧 layer 的 QPointer 被清空→关闭再打开 Swipe |
| UI3-03-F04 | P2 | src/app/workbench/classification_studio_widget.cpp:49-107 | [P2][性能][旧账仍在] src/app/workbench/classification_studio_widget.cpp:49-107,225 对大栅格调用 runMagicWandAt()；当前 git grep 显示生产代码没有该槽的调用方，只有 tests/test_classification_studio_widget.cpp 直接调用 |
| UI3-03-F05 | P2 | src/app/widgets/cross_section_widget.cpp:125 | [P2][数值] src/app/widgets/cross_section_widget.cpp:125 栅格像素对角长度超过 INT_MAX（例如超大 int 维度栅格），用户绘制跨整幅 transect；ceil(length) 超过 int 范围 |
| UI3-03-F06 | P2 | src/app/widgets/roi_statistics_widget.cpp:314-317 | [P2][数值] src/app/widgets/roi_statistics_widget.cpp:314-317 ROI 图层含远离栅格的超大但有限坐标，或栅格 geotransform 将 ROI bbox 映射到超出 int 范围的像素坐标 |
