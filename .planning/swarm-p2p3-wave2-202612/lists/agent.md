# exp-rs 2026-12-23 全项目深审 — Agent 核心 P2/P3 清单

共 26 条（P2 25 / P3 1）。完整描述见各分片/横切报告。

| 编号 | 级别 | 位置 | 问题摘要 |
|---|---|---|---|
| AG3-01-F01 | P2 | src/agent/harness/workflow_ir.cpp:702-706 | harness:compile_workflow 对 expectations 的 nested temporal 类型和 int64 范围校验不完整，合法 JSON 外层可触发分析期 Json::LogicError；异常在 MCP 边界被吞为未分类错误，破坏 INVALID_PLAN 契约但不终止进程。 |
| AG3-01-F02 | P2 | src/agent/harness/run_loop.cpp:477 | [P2][并发] src/agent/harness/run_loop.cpp:477,650 两个线程同时对同一 run_id 调用 harness:diagnose_run，都读到 attempts=4，都返回 actionable proposal 并写成 5；更多并发调用可都读到 0 并写成 1 |
| AG3-01-F03 | P2 | src/agent/harness/scientific_preflight.cpp:304-307 | [P2][Fail-open] src/agent/harness/scientific_preflight.cpp:304-307,1386-1387 harness:preflight 以 intent="dnbr" 传入一个有效光学输入和一个 band_roles:["qa"] 的 mask 输入。QA 被跳过，但 inputs.size()==2 通过 pair 检查，verdict 可为 ok |
| AG3-01-F04 | P2 | src/agent/harness/scientific_preflight.cpp:682-696 | [P2][Fail-open] src/agent/harness/scientific_preflight.cpp:682-696 intent="accuracy"，传入两个已解析但名称为 a、b 的输入；二者都不是 classified/reference，函数只发 warning，最终 verdict 为 ok |
| AG3-01-F05 | P2 | src/agent/harness/tool_shortlist.cpp:68 | [P2][契约] src/agent/harness/tool_shortlist.cpp:68,233-239 调用 harness:tool_shortlist 时传 tags:[42] 或 tags:[""]。boundedFilter 将元素变成空串，空串匹配每个 tool tag |
| AG3-01-F06 | P2 | src/agent/harness/context_checkpoint.cpp:460-468 | [P2][JSON] src/agent/harness/context_checkpoint.cpp:460-468 checkpoint JSON 的 fact_identities 含 {"primary":{"path":{}}} 或字符串型 revision。fromJson 只验证 fact_identities 是对象，staleness/resume 随后裸读嵌套字段 |
| AG3-01-F07 | P2 | src/agent/harness/recipe_tools.cpp:203-208 | [P2][错误传播] src/agent/harness/recipe_tools.cpp:203-208 已加载 recipe 经 instantiateRecipe 生成计划，但该计划被 readAgentPlan 拒绝（catalog 校验与 plan reader 校验未完全重合时） |
| AG3-01-F08 | P2 | pi/exp-rs-spatial.ts:68 | [P2][并发] pi/exp-rs-spatial.ts:68,562 同一 Node 进程先后加载两份 extension/session，各自 bridge respawn 到 generation 2；第二份 closure 复用第一份的模块级 comparedGeneration/changed/removed |
| AG3-01-F09 | P2 | src/agent/mcp_resources.cpp:431-441 | [P2][边界] src/agent/mcp_resources.cpp:431-441 large artifact 在第一次 file_size 与流式 sha256 之间增长 |
| AG3-01-F10 | P2 | src/agent/mcp_server.cpp:1796-1804 | [P2][并发] src/agent/mcp_server.cpp:1796-1804,1858 对 artifact 做同尺寸重写并保持/恢复 mtime（如 cp -p、原子替换后恢复时间戳），随后 artifact_read 命中旧 digest |
| AG3-01-F11 | P2 | src/agent/raster_display_service.cpp:836-951 | [P2][资源泄漏] src/agent/raster_display_service.cpp:836-951 大栅格统计未完成时连续调用 raster:set_band_composite 或 raster:reset_display |
| AG3-01-F12 | P2 | src/agent/mcp_resources.cpp:82 | [P2][路径编码] src/agent/mcp_resources.cpp:82,385,420 Windows 工作区或 archive cold dir 含中文，OutputRecord.path 为 Qt UTF-8 toStdString() |
| AG3-01-F13 | P2 | src/agent/harness/scientific_preflight.cpp:544 | [P2][JSON] src/agent/harness/scientific_preflight.cpp:544,616,1466-1469 harness:preflight 的 inputs 元素含对象型 name，或 temporal_facts.scene_count/max_gap_days 为对象/数组 |
| AG3-02-F02 | P2 | src/agent_ops/task_center_executor.cpp:254-264 | [P2][错误传播/契约] src/agent_ops/task_center_executor.cpp:254-264 agent 任务已进入 poll() 并至少观察到一次 TaskCenter row；任务完成，用户在轮询间隔内点击 Clear Completed；下一次 poll 找不到 row，但 JobEngine::snapshot(lastSeenJobId) 仍为 Succeeded，进入该 fallback |
| AG3-02-F03 | P2 | src/agent/spatial_tools/sample_tools.cpp:374-380 | spatial:sample_features 未逐项校验 fields[] 为字符串，object/array 元素会在 asString() 处抛 Json::LogicError；错误被 MCP 边界降级为无 INVALID_PARAMETER 语义的未分类错误，不构成进程崩溃。位置：src/agent/spatial_tools/sample_tools.cpp:371-382 |
| AG3-02-F04 | P2 | src/agent/spatial_tools/spectral_spatial_tools.cpp:253-267 | [P2][数值/科学正确性] src/agent/spatial_tools/spectral_spatial_tools.cpp:253-267 外部光谱栅格的 WAVELENGTH 全部为正，但内部乱序或重复，例如 [500, 700, 600]；back()>front() 仍成立，continuum_valid=true |
| AG3-02-F05 | P2 | src/agent/spatial_tools/spectral_spatial_tools.cpp:94-98 | [P2][单位/科学正确性] src/agent/spatial_tools/spectral_spatial_tools.cpp:94-98 ENVI/HDF-EOS 等外部产品声明 WAVELENGTH=0.66、WAVELENGTH_UNITS=um；工具把 0.66 当作 0.66 nm |
| AG3-02-F06 | P2 | src/agent/runtime/agent_tool_host.cpp:859-867 | [P2][生命周期/GUI 线程重 IO] src/agent/runtime/agent_tool_host.cpp:859-867 Copilot 会话调用 spatial:geometric_registration（inspect_misalignment/multimodal_register）、spatial:raster_inspect、spatial:vector_inspect 或 asset:export； |
| AG3-02-F07 | P2 | src/agent/widgets/download_center_widget.cpp:233-238 | [P2][资源上限/JSON] src/agent/widgets/download_center_widget.cpp:233-238 用户本地 download-history.json 被损坏、手工替换或通过 SICNU_DOWNLOAD_HISTORY 指向一个超大文件；构造 Download Center/dock 时进入 loadHistory() |
| AG3-02-F08 | P2 | src/agent/widgets/output_preview_widget.cpp:158-166 | [P2][资源上限/生命周期] src/agent/widgets/output_preview_widget.cpp:158-166 选中一个由慢速/远程 VRT 或卡死 GDAL driver 支撑的栅格产物，然后在 thumbnail 完成前关闭 Outputs panel 或退出应用 |
| AG3-02-F09 | P2 | src/agent/widgets/output_preview_widget.cpp:94-103 | [P2][数值/边界] src/agent/widgets/output_preview_widget.cpp:94-103 栅格第一个下采样像素是 NaN/Inf（常见于角落 NoData），后续像素正常 |
| AG3-02-F10 | P2 | src/agent_ops/repair_approval.cpp:243-255 | [P2][安全/熵源] src/agent_ops/repair_approval.cpp:243-255 在使用确定性 std::random_device 的 MinGW/libstdc++ 工具链上生成 repair approval secret/nonce；进程重启后 gInstanceCounter 回到 1，consumed ring 清空 |
| AG3-02-F11 | P2 | src/agent/runtime/agent_tool_host.cpp:784-808 | [P2][契约] src/agent/runtime/agent_tool_host.cpp:784-808 Copilot 调用 search_tools，传入 schema 允许的 modalities:"optical,sar" |
| AG3-02-F12 | P2 | src/agent/tool_catalog/agent_tool_catalog.cpp:569-608 | [P2][契约/逻辑] src/agent/tool_catalog/agent_tool_catalog.cpp:569-608 MCP 调用 search_tools，modalities:"optical,sar"，期望匹配任一 modality |
| AG3-02-F13 | P2 | src/agent/runtime/agent_tool_host.cpp:293-296 | [P2][数值/契约] src/agent/runtime/agent_tool_host.cpp:293-296 模型传入 cursor 或 limit 为 9223372036854775807 等大整数；JSON 中它是 int64/uint64，value.isIntegral() 为真，安全边界检查被短路跳过 |
| AG3-02-F14 | P3 | pi/test/r42_c_pending_namespace.test.mjs:83-98 | AG3-02-F14 / pi/test/r42_c_pending_namespace.test.mjs:83-98 / replacementRejected 声明后从未赋值，assert.equal(replacementRejected, false) 恒真，无法验证“被替换的 rejection 不可见”这一声称。 / 删除该无效断言，或观察 loader 的实际 rejection/eviction 行为。 / |
