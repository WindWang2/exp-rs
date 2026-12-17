# fix: 12-08 UI/agent 专项审查 P2 清偿 + 共享 result_lattice（#2319）+ sleep/ACP/陈旧依赖收口

Track: `zcode/foundation-ui-agent-swarm-p2-burn-202612` · base: `origin/master@9af771a925`（rebase 至最新 master 见提交历史）· 证据: `.planning/foundation-ui-agent-swarm-p2-burn-202612/EVIDENCE.md`（本地构建/测试证据，全程未引用 CI）

## 摘要

1. **#2319 result_lattice 接入面 3 → 7 文件**：`status_lattice.cpp`（RS14-10 私有代数副本收敛委托）、`session_seams.cpp`（agent_loop 聚合委托）、`plan_tools.cpp`（declared-output 降级走格表达式）、`lab_grader_kernels.cpp`（零断言 vacuous-grade 类型化拒绝）。X-AG-04-F01/F02 已由上游 #2354 修复（存在性验证见 EVIDENCE）。回归：`tests/test_verification_wave4_lattice.cpp`（12 用例，含 RED 先行的空 spec 拒绝）。
2. **P2 清偿**：159 行完整处置（**deferred-agent-ops=2 · deferred-followup=15 · deferred-grader=1 · deferred-processing=1 · deferred-recipes=1 · deferred-science-context=2 · deferred-teaching=1 · deferred-workflow=1 · fixed=10 · fixed-upstream=125**）。10 条本 track 唯一实修（每条的失败→通过用例已记录：stash-RED / 编译-RED 证据在 EVIDENCE）；125 条 fixed-upstream —— 其中 116 条由子代理 #1 逐行核对确认已被上一修复波（#2315/#2316/#2317/#2339/#2354）清偿，9 条在本 track 开发期间与上游并发修复波（#2593/#2622/#2623/#2627/#2629/#2631/#2632/#2643/#2645）同点共修：rebase 后取上游实现，本 track 的重复改动/测试按冲突解决规则丢弃或适配（逐行注明）。
3. **sleep 正向 pair**：worktree 基线 59 → **53** 处原始站点（6 处替换为 `sicnu_test::waitUntil` 条件等待：honesty ×5 + workbench_full_shell ×1）；剩余 53 = 48 负向 oracle + 5 deadline 循环（#1751 既定裁决，逐处记录），**正向 pair 残余 0 ≤ 37**。对抗审查（Review 2 P1#4/#5）指出 4 处替换的谓词先验为真导致泵未运行——已回退为原文的有界排水窗并改记为负向 oracle（见 EVIDENCE）。
4. **ACP 统一**：`portable::toLocalPath` 单一助手；`mcp_resources.cpp` 5 处真实隐式转换改走助手；`governance_tools.cpp`/`outputs_commands.cpp` 的转换已由上游经 export seam（内部 pathFromUtf8）治愈，补边界注释锚定同一助手名。
5. **陈旧 configure-depends**：块迁至 `cmake/PiRecipe.cmake`（Pi 权威旁）；`vendor/pi/runtime.lock.json`（上游改名为 `pi-1.8.0-runtime.lock.json`）的死条目更正，保留真实摘要输入 `vendor/node/runtime.lock.json`（`runtime.load_locks()` 双锁读取），`src/agent/CMakeLists.txt` 中 `runtime.lock.json` 命中 = 0。

## P2 处置总表（159 行，每行有且仅有一个状态）

| 级别 | 编号 | issue | 位置 | 状态 | 证据 |
|---|---|---|---|---|---|
| P2 | UI-01-F01 | #2310 | active_view_host.cpp:533 | fixed-upstream | active_view_host.cpp:533 `if ( !layer ) continue;` ("UI-01-F01: skip null elements") |
| P2 | UI-02-F01 | #2310 | qgsclipboard.cpp:514-523 | fixed-upstream | qgsclipboard.cpp:514-523 try/catch QgsCsException, paste continues ("UI-02-F01 (#2316)") |
| P2 | UI-03-F02 | #2310 | main_window_vector.cpp:648 | fixed-upstream | fixed-upstream 9bdcbf1c8e — identical .arg fix (#2645); track honesty APP-9A assertion kept (RED→GREEN) |
| P2 | UI-03-F03 | #2310 | main_window_vector.cpp:700 | fixed-upstream | main_window_vector.cpp:700 `if ( !vlayer->startEditing() )` → rollbackEditLease + honest status |
| P2 | UI-03-F04 | #2310 | qgsmaptooldeletering.cpp:108 | fixed-upstream | qgsmaptooldeletering.cpp:108 `if ( !vlayer || !vlayer->isEditable() ) return;` ("#2316 UI-03-F04"); mPressedFid=-1 :49 |
| P2 | UI-03-F07 | #2310 | qgsmaptoolsplitparts.cpp:116-118 | fixed-upstream | qgsmaptoolsplitparts.cpp:116-118 non-Success → `destroyEditCommand()` |
| P2 | UI-03-F08 | #2310 | qgsmaptoolfeaturearray.cpp:200-208 | fixed-upstream | qgsmaptoolfeaturearray.cpp:200-208 spacing count > MAX_DERIVED_FEATURE_COUNT(10000) refused |
| P2 | UI-03-F09 | #2310 | qgsmaptoolfeatureaction.cpp:145-147 | fixed-upstream | qgsmaptoolfeatureaction.cpp:145-147 stack `QMenu featureMenu` ("UI-03-F09 (#2316)") |
| P2 | UI-04-F02 | #2310 | inspector_host.cpp:80-84 | fixed-upstream | inspector_host.cpp:80-84 comment now states cancel-only-for-unsupported policy (doc-fix option) |
| P2 | UI-05-F02 | #2310 | classification_studio_widget.cpp:236-239 | fixed-upstream | classification_studio_widget.cpp:236-239 `planeSize` size_t; bands = samples/planeSize |
| P2 | UI-05-F03 | #2310 | mission_runtime_store.cpp:217-229 | fixed-upstream | mission_runtime_store.cpp:217-229 authority artifact undecodable → refuse (authorityCorrupt); D18 documented |
| P2 | UI-06-F02 | #2310 | sicnu_algorithm_dialog.h:105 | fixed-upstream | sicnu_algorithm_dialog.h:105 `std::shared_ptr<QgsProcessingFeedback> mFeedback`; dtor "UI-06-F02 (#2339)" |
| P2 | UI-06-F03 | #2310 | temporal_analysis_dialog.cpp: | fixed-upstream | temporal_analysis_dialog.cpp: zero GDALOpen references remain in file |
| P2 | UI-06-F04 | #2310 | image_enhancement_panel.cpp:162-169 | fixed-upstream | image_enhancement_panel.cpp:162-169 kernel edit disabled + "Not supported yet — built-in Laplacian" |
| P2 | UI-07-F01 | #2310 | stac_browser_dialog.cpp:353-378 | fixed-upstream | stac_browser_dialog.cpp:353-378 generation-token marshal; `isStale(generation,...)` before writing |
| P2 | UI-07-F02 | #2310 | stac_browser_dialog.cpp:465 | deferred-followup | deferred-followup — worker-fetch cursor timeout/cancel needs an async STAC open redesign (network+UI lifecycle) |
| P2 | UI-07-F03 | #2310 | spectral_library_dialog.cpp:399-405 | fixed-upstream | upstream de9a2dc426 fix(ui): roll back failed spectral library saves (#2583) |
| P2 | UI-08-F04 | #2310 | qgsgeoref_shell_window.cpp:1209-1215 | fixed-upstream | qgsgeoref_shell_window.cpp:1209-1215 point carries `pair.destinationPointCrs()` |
| P2 | UI-08-F05 | #2310 | qgsgeoreftransform.cpp:234,260 | deferred-followup | deferred-followup — per-call QgsCoordinateTransform cache + worker offload is a perf refactor with no safe seam |
| P2 | UI-08-F06 | #2310 | qgsgeoreftransform.cpp:394 | fixed-upstream | qgsgeoreftransform.cpp:394 fit(context); session refit :322-323 passes project transformContext |
| P2 | UI-08-F07 | #2310 | qgsgeoreferencermainwindow.cpp:285-289 | fixed-upstream | qgsgeoreferencermainwindow.cpp:285-289 "UI-08-F07 (#2339)" makeThreadSafeQObject co-ownership |
| P2 | UI-08-F08 | #2310 | qgsgeoref_shell_window.cpp:1836-1846 | fixed-upstream | qgsgeoref_shell_window.cpp:1836-1846 rsGeorefNormalizeGcpDestination refuse → GCP not added |
| P2 | UI-09-F02 | #2310 | rs_georeferencing_session.cpp:64-72 | fixed-upstream | rs_georeferencing_session.cpp:64-72 "UI-09-F02 (#2339)" shared_ptr task co-ownership |
| P2 | UI-09-F03 | #2310 | rs_georef_params_panel.cpp:542 | fixed | fixed 8a067bc92b — leaving RPC mode restores the user dest CRS; test_georef_window_rpc_mode case (stash-RED→GREEN) |
| P2 | UI-10-F03 | #2310 | ribbon_controller.cpp:306 | fixed | fixed d00b380544 — ribbon sync captures commandId (mid(4) removed); w4-21 source-contract pin (RED→GREEN) |
| P2 | UI-10-F04 | #2310 | rs_job_panel.cpp:448-462 | fixed-upstream | rs_job_panel.cpp:448-462 passesFilter(status enum)→isActiveStatus incl. Dispatching (:121) |
| P2 | UI-10-F05 | #2310 | schema_form_builder.cpp:2000-2006 | fixed-upstream | upstream b5faeda3b1 fix(ui): keep enum truncation sentinels unsubmitted (#2585) |
| P2 | UI-11-F02 | #2310 | qgsclassificationmainwindow.cpp:3007-3012 | deferred-followup | deferred-followup — classification in-flight callback guard spans the open-image state machine (needs its own slice) |
| P2 | UI-11-F03 | #2310 | :4485-4492 | deferred-followup | deferred-followup — path-restore ordering depends on the same state-machine slice as UI-11-F02 |
| P2 | UI-11-F04 | #2310 | bandSelectionValid() | fixed | fixed b00e53f925 — five band-consumption sites guard bandSelectionValid(); w4-21 count pin (stash-RED→GREEN) |
| P2 | UI-11-F05 | #2310 | rs_classify_flowchart_widget.cpp:355,367 | deferred-followup | deferred-followup — flowchart setter wiring needs per-flow state plumbing across 5 result paths |
| P2 | UI-12-F03 | #2310 | cross_section_widget.cpp:201,278 | fixed-upstream | cross_section_widget.cpp:201,278 `std::isfinite` filters in draw paths |
| P2 | UI-12-F04 | #2310 | histogram_widget.cpp:312 | fixed-upstream | histogram_widget.cpp:312 `QPointer self` captured; RsScanPool + marshalTo |
| P2 | UI-12-F05 | #2310 | band_role_combo.cpp:19-30 | deferred-followup | deferred-followup — band_role_combo async populate changes the combo contract; needs its caller audit |
| P2 | UI-13-F01 | #2310 | rs_roi_semantics.cpp:147-157 | fixed-upstream | rs_roi_semantics.cpp:147-157 rasterize(&ok); `!ok → "roi rasterization failed"` |
| P2 | UI-13-F04 | #2310 | qgsvertextool.cpp:3233-3234 | fixed-upstream | qgsvertextool.cpp:3233-3234 `if ( polyline.count() != 2 ) return false;` |
| P2 | UI-13-F06 | #2310 | qgsvertexeditor.cpp:298-303 | fixed-upstream | fixed-upstream 7c9bf30110 — radius edit rejected without midpoint (#2622) |
| P2 | UI-14-F01 | #2310 | qgsmaptoolshapecircle2tangentspoint.cpp:155-161 | fixed-upstream | qgsmaptoolshapecircle2tangentspoint.cpp:155-161 `currentDist = testDist` maintained |
| P2 | UI-14-F02 | #2310 | spectral_roi.cpp:338-354 | fixed-upstream | upstream 1797bdcf19 fix(ui): reject empty ROI spectra (#2584); track pin in w4-21 (duplicate hunk removed 597bc0d6a0) |
| P2 | UI-15-F02 | #2310 | data_manager_panel.cpp:1982-1984 | fixed-upstream | data_manager_panel.cpp:1982-1984 `kMaxDetailRows = 200` truncation |
| P2 | UI-16-F02 | #2310 | agent_ops_control_center_dock.cpp:239-248 | fixed-upstream | agent_ops_control_center_dock.cpp:239-248 requestCancel only when hadRunningOrQueuedTask |
| P2 | UI-16-F03 | #2310 | rs_obia_main_window.cpp:947-952 | deferred-followup | deferred-followup — OBIA rehydrate worker offload redesign (GUI-thread IO) |
| P2 | UI-16-F04 | #2310 | va_data.h:141-147 | fixed-upstream | fixed-upstream b9eda67916 — loop bounded by min(xs, ys) (#2593); track test_visual_analytics case adapted (2/2) |
| P2 | UI-16-F05 | #2310 | rs_obia_main_window.cpp:2069-2074 | fixed | fixed 0e8ff4ad78 — OBIA consolidation resolves strategy by row index; w4-21 pin (stash-RED→GREEN) |
| P2 | UI-17-F04 | #2310 | teaching_admin_dock.cpp:151-156 | deferred-followup | deferred-followup — Windows batch-grader terminate path is platform-specific and untestable on this host |
| P2 | UI-18-F02 | #2310 | course_home_view_model.cpp:157-162 | fixed-upstream | course_home_view_model.cpp:157-162 double-domain clamp ("static_cast<int>(1e300) is UB"); intOf :18-31 |
| P2 | UI-18-F03 | #2310 | lab_completion_ledger.cpp:361-363 | deferred-teaching | deferred-teaching (src/teaching outside write scope) |
| P2 | UI-19-F01 | #2310 | experiment_studio_dock.cpp | fixed | fixed 0e8ff4ad78 — invalidateDesignerDraft persists only on state delta; w4-21 pin (stash-RED→GREEN) |
| P2 | UI-19-F03 | #2310 | experiment_studio_dock.cpp:1794-1800 | fixed-upstream | fixed-upstream 4f3ec2653a — spatial summary failure recorded in report issues (#2627); track dock hunk + pin dropped on rebase |
| P2 | UI-20-F02 | #2310 | qgsstacsourceselect.cpp:441 | fixed-upstream | qgsstacsourceselect.cpp:441 `geom.equals( QgsGeometry::fromRect( bbox ) )` |
| P2 | UI-20-F03 | #2310 | :355-371 | fixed-upstream | :355-371 prefetch loop never re-searches; search() clears `mItemsModel` :480 |
| P2 | UI-20-F04 | #2310 | qgsstacdataitemguiprovider.cpp:209-220 | fixed-upstream | fixed-upstream 5c3a995983 — authcfg applied before content setters (#2623) |
| P2 | UI-20-F05 | #2310 | qgsstacitemlistmodel.cpp:187-188 | fixed-upstream | qgsstacitemlistmodel.cpp:187-188 `nextItemIndex++` outside asset loop ("One model row per item") |
| P2 | X-OLD-F016 | #2310 | qgsmaptoolfillring.cpp:173-178 | fixed-upstream | qgsmaptoolfillring.cpp:173-178 `std::unique_ptr<QgsAttributeDialog>` ("#1934") |
| P2 | X-UI-02-F02 | #2311 | rs_classify_flowchart_widget.cpp:69 | deferred-followup | deferred-followup — inline setStyleSheet px scaling needs uiScale token conversion design |
| P2 | X-UI-02-F03 | #2311 | main_window_menus.cpp:919 | fixed-upstream | fixed-upstream e32ee1f46d — status bar heights derived from font metrics (#2632); track change + pin dropped on rebase |
| P2 | X-UI-02-F04 | #2311 | rs_jm_matrix_widget.cpp:38 | fixed | fixed 0e8ff4ad78 — JM matrix palette background/pen + scaled font; w4-21 pin (stash-RED→GREEN) |
| P2 | X-UI-03-F02 | #2311 | teaching_admin_dock.cpp:157-176 | deferred-followup | deferred-followup — same Windows-only GUI-join family as UI-17-F04 |
| P2 | X-UI-03-F03 | #2311 | agent_copilot_dock_widget.cpp:534-540 | deferred-followup | deferred-followup — copilot nested-processEvents loop is a state-machine redesign |
| P2 | X-UI-03-F04 | #2311 | python_script_editor.cpp:42 | deferred-followup | deferred-followup — python editor in-process QThread architecture drift (documented follow-up) |
| P2 | X-UI-04-F01 | #2311 | stac_browser_dialog.cpp:469 | fixed-upstream | fixed-upstream 6828b37e8d — COG open via RsScanPool at the same site (#2631); track change + pin dropped on rebase |
| P2 | X-UI-05-F01 | #2311 | measure_tool.cpp:44-56 | fixed-upstream | fixed-upstream 4d38701852 — measure abandons on canvas CRS change (#2629); track reproject impl + test dropped on rebase |
| P2 | X-UI-06-F02 | #2311 | algorithm_engine.cpp:48 | deferred-processing | deferred-processing (src/processing outside write scope) |
| P2 | X-UI-06-F03 | #2311 | georef_dual_window.cpp:250-252 | deferred-followup | deferred-followup — georef dual-window sync subsystem is production-unreachable; wiring is a product decision |
| P2 | AG-01-F01 | #2312 | interaction_tool_registry.cpp:1052-1056 | fixed-upstream | interaction_tool_registry.cpp:1052-1056 "#2315 AG-01-F01" isString guard |
| P2 | AG-01-F02 | #2312 | mcp_server.cpp:2803+ | fixed-upstream | mcp_server.cpp:2803+ canonicalSource keys; :2854 shared `catalogSameSourcePath` helper |
| P2 | AG-02-F02 | #2312 | data_platform_tools.cpp:846-853 | fixed-upstream | data_platform_tools.cpp:846-853 `toDouble(&ok)` + fail("must be a number") |
| P2 | AG-02-F03 | #2312 | data_platform_tools.cpp:658-695 | fixed-upstream | fixed-upstream 4a2defcafd — audit scan capped at kMaxAuditScan with scan_capped surfaced (#2643); track pin adapted |
| P2 | AG-02-F04 | #2312 | lab_validate_service.cpp | fixed-upstream | lab_validate_service.cpp rewritten (78 lines); GetExtent/verifyVector bForce path removed |
| P2 | AG-03-F02 | #2312 | raster_display_service.cpp:42 | deferred-followup | deferred-followup — raster display bandStatistics worker offload is a display-pipeline threading redesign |
| P2 | AG-03-F03 | #2312 | workspace_state.cpp:141-160 | fixed-upstream | workspace_state.cpp:141-160 persist() touches QgsProject with no mMutex held |
| P2 | AG-03-F04 | #2312 | spatial_contracts.cpp:589+ | fixed-upstream | spatial_contracts.cpp:589+ "#2315 AG-03-F04" isString guards, problems returned |
| P2 | AG-04-F01 | #2312 | recipe_catalog.cpp:160-170 | fixed-upstream | recipe_catalog.cpp:160-170 "#2315 AG-04-F01" recipe_id isString → load problem |
| P2 | AG-04-F02 | #2312 | tool_shortlist.cpp:224-225 | fixed-upstream | tool_shortlist.cpp:224-225 boundedFilter(families/tags) at entry; loops use bounded copies |
| P2 | AG-04-F03 | #2312 | tool_shortlist.cpp:402-405 | fixed-upstream | tool_shortlist.cpp:402-405 `limit` isInt gate → typed failure |
| P2 | AG-04-F04 | #2312 | capability_graph.cpp:345+ | fixed-upstream | capability_graph.cpp:345+ "R1-agent-P2-07: gate every type read" |
| P2 | AG-04-F05 | #2312 | recipe_tools.cpp:200-206 | fixed-upstream | recipe_tools.cpp:200-206 failure path writes out["error"]/["error_code"] |
| P2 | AG-04-F06 | #2312 | capability_relations.cpp:575-581 | fixed-upstream | capability_relations.cpp:575-581 place(fixer) consumes adjacency[fixer] indegrees |
| P2 | AG-05-F02 | #2312 | plan_tools.cpp:136-139 | fixed-upstream | plan_tools.cpp:136-139 "#2315 AG-05-F02" wrong-typed id reads as absent |
| P2 | AG-05-F03 | #2312 | workflow_ir.cpp:143-151 | fixed-upstream | workflow_ir.cpp:143-151 nonString helpers; isString gates throughout readWorkflowIr |
| P2 | AG-05-F04 | #2312 | workflow_explain.cpp:220-222 | fixed-upstream | workflow_explain.cpp:220-222 "R1-agent-P2-14" compares appended count |
| P2 | AG-05-F05 | #2312 | workflow_facts.cpp:512-519 | fixed-upstream | workflow_facts.cpp:512-519 "R1-agent-P2-15" times is parallel by scene index |
| P2 | AG-05-F06 | #2312 | plan_tools.cpp:1752-1760 | fixed-upstream | plan_tools.cpp:1752-1760 unmapped outputs → Verdict::Indeterminate (lattice #2319) |
| P2 | AG-06-F01 | #2312 | run_loop.cpp:498-507 | fixed-upstream | run_loop.cpp:498-507 "AG-06-F01 (#2317)" kTransientFailure + timeout markers |
| P2 | AG-06-F03 | #2312 | scientific_preflight.cpp:552 | fixed | fixed 7458047f10 — preflight derives scene count from dates array; harness9 temporal case (stash-RED→GREEN) |
| P2 | AG-06-F04 | #2312 | scientific_preflight.cpp:37,796,809 | fixed-upstream | scientific_preflight.cpp:37,796,809 uses facts::isGeographicAuthid |
| P2 | AG-06-F05 | #2312 | context_checkpoint.cpp:427-437 | fixed-upstream | context_checkpoint.cpp:427-437 "#2315 AG-06-F05" jsonio::stringOr guards |
| P2 | AG-06-F06 | #2312 | evidence.cpp:270-292 | fixed-upstream | evidence.cpp:270-292 8 MiB bound + parseBounded(128) + try/catch → Corrupt |
| P2 | AG-07-F01 | #2312 | curriculum_catalog.cpp:393-397 | fixed-upstream | curriculum_catalog.cpp:393-397 non-string prereq → index-based path issue |
| P2 | AG-07-F02 | #2312 | scientific_agent_session.cpp:458-460 | fixed-upstream | scientific_agent_session.cpp:458-460 `check.isString() ? ... : Json::writeString` |
| P2 | AG-07-F03 | #2312 | curriculum_progress.cpp:242-248 | fixed-upstream | curriculum_progress.cpp:242-248 overall = recognizedDone(∩allLabs)/allLabs.size |
| P2 | AG-07-F04 | #2312 | curriculum_progress.cpp:99-103 | fixed-upstream | curriculum_progress.cpp:99-103 markCompleted runs validateDoc first |
| P2 | AG-07-F05 | #2312 | lab_copilot.cpp:519-522 | fixed-upstream | lab_copilot.cpp:519-522 "R1-agent-P2-12" role isString → normalize |
| P2 | AG-07-F06 | #2312 | lab_diagnostics.cpp:63-67 | fixed-upstream | lab_diagnostics.cpp:63-67 "#2315 AG-07-F06" stringOr/numeric guards |
| P2 | AG-07-F07 | #2312 | evaluator.cpp:359-362 | fixed-upstream | evaluator.cpp:359-362 serialize-once table; :433-446 double-pass single serialize each |
| P2 | AG-08-F02 | #2312 | quality.cpp:731-736 | fixed-upstream | quality.cpp:731-736 "#2315 AG-08-F02" chart_id isString |
| P2 | AG-08-F03 | #2312 | typography.cpp:199-201 | fixed-upstream | typography.cpp:199-201 `*hitBudget = true` on hard-line drop; caller passes flag :390 |
| P2 | AG-08-F04 | #2312 | quality.cpp:1145-1147 | fixed-upstream | quality.cpp:1145-1147 rule same-page only; repair :2170 itemSheet honors item page |
| P2 | AG-09-F03 | #2312 | style_spec.cpp:175-176, | fixed-upstream | style_spec.cpp:175-176, 268-269, 1049-1053 resampling/blend_mode/kind isString |
| P2 | AG-09-F04 | #2312 | solution_registry.cpp:171-174, | fixed-upstream | solution_registry.cpp:171-174, 462-468 kind/quality_grade/title/desc isString |
| P2 | AG-09-F05 | #2312 | cartography_tools.cpp:1008-1010 | fixed-upstream | cartography_tools.cpp:1008-1010 "#2315 AG-09-F05" stringOr description |
| P2 | AG-09-F06 | #2312 | produce.cpp:594 | fixed-upstream | produce.cpp:594 `out["problems"] = result.quality` in JSON projection |
| P2 | AG-10-F01 | #2312 | temporal_workspace_tools.cpp:637-642 | fixed-upstream | temporal_workspace_tools.cpp:637-642 "#2315 AG-10-F01" type-before-indexing |
| P2 | AG-10-F02 | #2312 | spatial_tool.h:62-70 | fixed | fixed 7458047f10 — failure toJson keeps result; McpToolError.toolData → structuredContent; p2 spatial unit + w4-06 pin (RED→GREEN) |
| P2 | AG-10-F03 | #2312 | capability_tools.cpp:146-147 | fixed-upstream | capability_tools.cpp:146-147 `QgsCoordinateReferenceSystem( wkt ).authid()` |
| P2 | AG-10-F04 | #2312 | result_assessment_tool.cpp:222-226 | fixed-upstream | result_assessment_tool.cpp:222-226 isNumeric guards → typed INVALID_PARAMETER |
| P2 | AG-10-F05 | #2312 | temporal_workspace_tools.cpp:607-609 | fixed-upstream | temporal_workspace_tools.cpp:607-609 kMaxStacResultBytes 8 MiB refusal |
| P2 | AG-11-F01 | #2312 | layout_tools.cpp:150-156 | fixed-upstream | layout_tools.cpp:150-156 "R1-agent-P2-18" gated optional reads |
| P2 | AG-11-F02 | #2312 | mapspec.cpp:1480-1483 | fixed-upstream | mapspec.cpp:1480-1483 "#2315 AG-11-F02" non-string kind skipped |
| P2 | AG-11-F03 | #2312 | mapspec.cpp:543-547 | fixed-upstream | mapspec.cpp:543-547 "#2315 AG-11-F03" id isString guard |
| P2 | AG-12-F01 | #2312 | agent_tool_catalog.cpp:484-501 | fixed-upstream | agent_tool_catalog.cpp:484-501 "#2315 AG-12-F01" string-or-array type handling |
| P2 | AG-12-F02 | #2312 | agent_tool_catalog.cpp:60-71 | fixed-upstream | agent_tool_catalog.cpp:60-71 openAiToolDefinitionOrFallback catch(std::exception) + fallback |
| P2 | AG-12-F03 | #2312 | agent_tool_host.cpp:858-864 | deferred-followup | deferred-followup — agent_tool_host discovery execute offload needs the host worker pool contract |
| P2 | AG-13-F01 | #2314 | task_center_executor.cpp:245-255 | deferred-agent-ops | deferred-agent-ops (src/agent_ops outside write scope) |
| P2 | AG-13-F02 | #2314 | repair_approval.cpp:245 | deferred-agent-ops | deferred-agent-ops (src/agent_ops outside write scope) |
| P2 | AG-14-F01 | #2312 | exp-rs-spatial.ts:485-506 | fixed-upstream | exp-rs-spatial.ts:485-506 gateDispatch waits comparedGeneration==live generation (stale verdicts can't authorize) |
| P2 | AG-15-F01 | #2312 | rs-infer.json:110-116 | fixed-upstream | rs-infer.json:110-116 bands `array:true, item_type:integer`; page says integer[] |
| P2 | AG-15-F02 | #2312 | pi/README.md:93 | fixed-upstream | pi/README.md:93 default categories end `...,mission,asset` |
| P2 | AG-15-F03 | #2312 | capability-classification.md:149-161 | fixed-upstream | capability-classification.md:149-161 no seed param/failure mode; deterministic seeding documented |
| P2 | AG-15-F04 | #2312 | capability-optical.md:23 | fixed-upstream | capability-optical.md:23 "mask-masking semantics are fixed... (no mask_value knob)" |
| P2 | AG-15-F05 | #2312 | capability-raster_spatial.md:60-61 | fixed-upstream | capability-raster_spatial.md:60-61 remedy states "unconditionally fill... (no area threshold knob)" |
| P2 | AG-15-F06 | #2312 | capability-raster_spatial.md:356 | fixed-upstream | capability-raster_spatial.md:356 "statistics set is fixed... no statistics-name parameter" |
| P2 | X-AG-01-F01 | #2314 | context_checkpoint.cpp:600-612 | fixed-upstream | context_checkpoint.cpp:600-612 schema declares goal/intent/etc ("X-AG-01: ...the schema simply never said so") |
| P2 | X-AG-01-F02 | #2314 | data_platform_tools.cpp:1964 | fixed-upstream | data_platform_tools.cpp:1964 split_manifest_id declared in sample_query table |
| P2 | X-AG-02-F02 | #2314 | operations_coordinator.cpp:71-92 | fixed-upstream | operations_coordinator.cpp:71-92 gateLaunchAutonomy shared by run+resume; wired :503-508 |
| P2 | X-AG-03-F06 | #2314 | evidence.cpp:278-283 | fixed-upstream | evidence.cpp:278-283 parseBounded(128) in flow; whole inspect in try/catch :289-296 |
| P2 | X-AG-04-F01 | #2314 | harness_verification.cpp:395-413 | fixed-upstream | harness_verification.cpp:395-413 type-confused class domain → honest failing check |
| P2 | X-AG-04-F02 | #2314 | lab_grader_kernels.cpp:397-401 | fixed-upstream | lab_grader_kernels.cpp:397-401 zone_stats requires non-empty `bounds` |
| P2 | X-AG-04-F03 | #2314 | scientific_preflight.cpp:541-552 | fixed | fixed 7458047f10 — preflight warns on scene_count-without-dates; harness9 case (stash-RED→GREEN) |
| P2 | X-AG-05-F01 | #2314 | run_loop.cpp:41-44 | fixed-upstream | run_loop.cpp:41-44 ledgerMutex(); all ledger access under lock_guard :118-174 |
| P2 | X-AG-05-F02 | #2314 | mcp_server.cpp:1326-1360 | fixed | fixed b00e53f925 — decideToolExecution exported + manifest classifies runners kCreatesArtifact + mcp gate; autonomy test (compile-RED→GREEN) |
| P2 | X-AG-06-F02 | #2314 | single | fixed-upstream | single isMaskRole: spatial_contracts.cpp:117 used by workflow_facts.cpp:729 + preflight :230 |
| P2 | X-AG-06-F03 | #2314 | workflow_facts.cpp:748 | fixed-upstream | workflow_facts.cpp:748 `band < 1 || band > bandCount` (1-based) |
| P2 | X-AG-06-F04 | #2314 | workflow_ir_v2.cpp:143-153 | fixed-upstream | workflow_ir_v2.cpp:143-153 v1Port reads pixel_size/band_count (real vocabulary) |
| P2 | SP-01-F01 | #2313 | pipeline_run_coordinator.cpp:820 | fixed-upstream | pipeline_run_coordinator.cpp:820 `finished || shuttingDown` guard; :842 Pending/Ready check |
| P2 | SP-01-F02 | #2313 | workflow_run_coordinator.cpp:938-955 | fixed-upstream | workflow_run_coordinator.cpp:938-955 terminal recheck under lock + TerminalHandoutGuard before releaseRunOwnership |
| P2 | SP-02-F01 | #2313 | workflow_repair_engine.cpp:162-166 | fixed-upstream | workflow_repair_engine.cpp:162-166 `adapterOperatorSlug` ids (no ':') |
| P2 | SP-02-F02 | #2313 | workflow_ir_v2.cpp:493-505 | fixed-upstream | workflow_ir_v2.cpp:493-505 "#2315 SP-02-F02" duplicate id → fail closed |
| P2 | SP-02-F03 | #2313 | artifact_gc.cpp:235-246 | deferred-workflow | deferred-workflow (src/workflow outside write scope) |
| P2 | SP-02-F04 | #2313 | ir2_registry_node_executor.cpp:274-289 | fixed-upstream | ir2_registry_node_executor.cpp:274-289 preclean scans all string params (mask/reference protected) |
| P2 | SP-02-F05 | #2313 | workflow_ir_v2.cpp:445 | fixed-upstream | workflow_ir_v2.cpp:445 non-object params → "V1 migration: ... params must be an object" |
| P2 | SP-03-F01 | #2313 | render_teaching.cpp:205-231 | fixed-upstream | render_teaching.cpp:205-231 Indeterminate headline never claims trust; :505-527 budget/undecided reasons |
| P2 | SP-03-F02 | #2313 | packs_builtin.cpp:281-333 | fixed-upstream | packs_builtin.cpp:281-333 per-check declared-carrier docs; test_verifier_packs_14.cpp:320,348 pin |
| P2 | SP-04-F01 | #2313 | grader_matcher.cpp:47-52 | deferred-grader | deferred-grader (src/grader outside write scope) |
| P2 | SP-05-F01 | #2313 | lab_document.cpp:215-219 | fixed-upstream | lab_document.cpp:215-219 duration_minutes isInt gate, wrong type → absent |
| P2 | SP-05-F03 | #2313 | determinism_census.cpp:49-53 | fixed-upstream | determinism_census.cpp:49-53 parseBounded(64, 4MiB) "#2282 ... never throws" |
| P2 | SP-05-F04 | #2313 | snapshot_diff.cpp:56-60 | fixed-upstream | snapshot_diff.cpp:56-60 flattens all payload fields ("Comparing only `origin` would miss...") |
| P2 | SP-05-F05 | #2313 | graph_assembly.cpp:208,213 | fixed-upstream | graph_assembly.cpp:208,213 error-code sources routed through readSurface |
| P2 | SP-05-F06 | #2313 | lab_source.cpp:103-107 | deferred-recipes | deferred-recipes (src/recipes outside write scope) |
| P2 | SP-06-F01 | #2313 | planner_proposal.cpp:103-117 | fixed-upstream | planner_proposal.cpp:103-117 recompute totalRamMb/costClass from steps |
| P2 | SP-06-F02 | #2313 | planner_proposal.cpp:~280 | fixed-upstream | planner_proposal.cpp:~280 numeric_domain checked against asset actual domain |
| P2 | SP-06-F03 | #2313 | planner_core.cpp:~518-519 | fixed-upstream | planner_core.cpp:~518-519 calibStep consumes `StepInput{ alignmentStepId, "", "input" }` |
| P2 | SP-07-F01 | #2313 | provenance_file_evidence.cpp:279-285 | fixed-upstream | provenance_file_evidence.cpp:279-285 isfinite + [0, LLONG_MAX] guard |
| P2 | SP-07-F02 | #2313 | broker.cpp:155 | deferred-science-context | deferred-science-context (src/science_context outside write scope) |
| P2 | SP-07-F03 | #2313 | agent_adapter.cpp:369-370 | deferred-science-context | deferred-science-context (src/science_context outside write scope) |
| P2 | SP-08-F02 | #2313 | study_runner.cpp:157-205 | fixed-upstream | study_runner.cpp:157-205 recordSubmitRefusal → startRun+markFailed/abort; :265 break stops loop |
| P2 | SP-08-F03 | #2313 | teaching_view.cpp:91-93 | fixed-upstream | teaching_view.cpp:91-93 `close + 2 >= claim.path.size() → return std::string()` |
| P2 | SP-08-F04 | #2313 | model_sidecar.cpp:32,98 | fixed-upstream | model_sidecar.cpp:32,98 kMaxSidecarEntries=4096 → InvalidField |
| P2 | SP-09-F02 | #2313 | fault_expectations.cpp:140-146 | fixed-upstream | fault_expectations.cpp:140-146 TruthIs on number → passed=false, "relation not defined for number observables" |

## #2319 接入表

| 判定体系 | 文件 | wire 拼写 | 接入方式 |
|---|---|---|---|
| verify::VerificationStatus | verify_status.cpp（#2354） | "pass"/"fail"/"indeterminate" | aggregateStatus → latticeCombine |
| harness::Verdict | harness_verification.cpp（#2354） | PASS/PASS_WITH_WARNINGS/FAIL/INDETERMINATE | verdictFromChecks/aggregateVerdict |
| status_lattice (RS14-10) | status_lattice.cpp（本 track） | pass/fail/indeterminate | combineStatus/combineAll 委托 latticeCombine |
| agent_loop::VerificationReport | session_seams.cpp（本 track） | PASS/PASS_WITH_WARNINGS/FAIL/INDETERMINATE | aggregate 经 latticeCombine，warning tier 旁路追踪 |
| harness plan 合约 | plan_tools.cpp（本 track） | PASS/…/INDETERMINATE | declared-output 降级 = latticeCombine(overall, Indeterminate) |
| lab::Verdict 评分内核 | lab_grader_kernels.cpp（本 track） | passed/message | 零断言 vacuous-grade 类型化拒绝（#2319 修法；不引用头文件，故不计入 1b 的 6 文件） |
| grader/dataset/experiment/replay | ADR 0212 | 各自词汇 | Kept, justified（relational/scheduling 语义，非证据聚合） |

## sleep 对照表（剩余 53 处保留站点）

| 站点 | 类别 | 处置 |
|---|---|---|
| `tests/test_execution_governor_11.cpp:315` | negative-oracle | kept — documented oracle (#1751 ruling) |
| `tests/test_execution_governor_11.cpp:413` | negative-oracle | kept — documented oracle (#1751 ruling) |
| `tests/test_execution_governor_11.cpp:418` | negative-oracle | kept — documented oracle (#1751 ruling) |
| `tests/test_execution_governor_11.cpp:446` | negative-oracle | kept — documented oracle (#1751 ruling) |
| `tests/test_execution_governor_11.cpp:516` | negative-oracle | kept — documented oracle (#1751 ruling) |
| `tests/test_execution_governor_11.cpp:614` | negative-oracle | kept — documented oracle (#1751 ruling) |
| `tests/test_maptool_layer_guard.cpp:242` | negative-oracle | kept — documented oracle (#1751 ruling) |
| `tests/test_maptool_layer_guard.cpp:271` | negative-oracle | kept — documented oracle (#1751 ruling) |
| `tests/test_maptool_layer_guard.cpp:307` | negative-oracle | kept — documented oracle (#1751 ruling) |
| `tests/test_maptool_layer_guard.cpp:349` | negative-oracle | kept — documented oracle (#1751 ruling) |
| `tests/test_maptool_layer_guard.cpp:389` | negative-oracle | kept — documented oracle (#1751 ruling) |
| `tests/test_maptool_layer_guard.cpp:424` | negative-oracle | kept — documented oracle (#1751 ruling) |
| `tests/test_canvas_teardown_r4.cpp:60` | negative-oracle | kept — documented oracle (#1751 ruling) |
| `tests/test_canvas_teardown_r4.cpp:78` | negative-oracle | kept — documented oracle (#1751 ruling) |
| `tests/test_canvas_teardown_r4.cpp:97` | negative-oracle | kept — documented oracle (#1751 ruling) |
| `tests/test_canvas_teardown_r4.cpp:119` | negative-oracle | kept — documented oracle (#1751 ruling) |
| `tests/test_canvas_teardown_r4.cpp:142` | negative-oracle | kept — documented oracle (#1751 ruling) |
| `tests/test_dual_viewport_teardown_r4.cpp:75` | negative-oracle | kept — documented oracle (#1751 ruling) |
| `tests/test_dual_viewport_teardown_r4.cpp:96` | negative-oracle | kept — documented oracle (#1751 ruling) |
| `tests/test_dual_viewport_teardown_r4.cpp:117` | negative-oracle | kept — documented oracle (#1751 ruling) |
| `tests/test_dual_viewport_teardown_r4.cpp:134` | negative-oracle | kept — documented oracle (#1751 ruling) |
| `tests/test_maptool_teardown_r4.cpp:65` | negative-oracle | kept — documented oracle (#1751 ruling) |
| `tests/test_maptool_teardown_r4.cpp:89` | negative-oracle | kept — documented oracle (#1751 ruling) |
| `tests/test_maptool_teardown_r4.cpp:110` | negative-oracle | kept — documented oracle (#1751 ruling) |
| `tests/test_r14_D_vector_edit_honesty.cpp:412` | negative-oracle | kept — documented oracle (#1751 ruling) |
| `tests/test_r14_D_vector_edit_honesty.cpp:440` | negative-oracle | kept — documented oracle (#1751 ruling) |
| `tests/test_r14_D_vector_edit_honesty.cpp:867` | negative-oracle | kept — documented oracle (#1751 ruling) |
| `tests/test_timeline_scrubber_teardown_r4.cpp:73` | negative-oracle | kept — documented oracle (#1751 ruling) |
| `tests/test_timeline_scrubber_teardown_r4.cpp:93` | negative-oracle | kept — documented oracle (#1751 ruling) |
| `tests/test_timeline_scrubber_teardown_r4.cpp:115` | negative-oracle | kept — documented oracle (#1751 ruling) |
| `tests/test_execution_plane_8.cpp:586` | negative-oracle | kept — documented oracle (#1751 ruling) |
| `tests/test_execution_plane_8.cpp:875` | negative-oracle | kept — documented oracle (#1751 ruling) |
| `tests/test_plugin_host_process.cpp:393` | negative-oracle | kept — documented oracle (#1751 ruling) |
| `tests/test_plugin_host_process.cpp:686` | negative-oracle | kept — documented oracle (#1751 ruling) |
| `tests/test_progress_dialog.cpp:181` | deadline-loop | kept — documented oracle (#1751 ruling) |
| `tests/test_progress_dialog.cpp:200` | deadline-loop | kept — documented oracle (#1751 ruling) |
| `tests/test_render_job_settlement_r6.cpp:244` | negative-oracle | kept — documented oracle (#1751 ruling) |
| `tests/test_render_job_settlement_r6.cpp:395` | negative-oracle | kept — documented oracle (#1751 ruling) |
| `tests/test_chunk_graph.cpp:142` | negative-oracle | kept — documented oracle (#1751 ruling) |
| `tests/test_job_engine.cpp:1549` | negative-oracle | kept — documented oracle (#1751 ruling) |
| `tests/test_lab_self_check.cpp:119` | deadline-loop | kept — documented oracle (#1751 ruling) |
| `tests/test_layout_designer_lifecycle.cpp:88` | negative-oracle | kept — documented oracle (#1751 ruling) |
| `tests/test_mixed_swarm_w1_28.cpp:280` | negative-oracle | kept — documented oracle (#1751 ruling) |
| `tests/test_model_failure_matrix.cpp:1043` | negative-oracle | kept — documented oracle (#1751 ruling) |
| `tests/test_qgis_display_manager.cpp:1232` | negative-oracle | kept — documented oracle (#1751 ruling) |
| `tests/test_r18_c_rpc_cancel_id_namespace.cpp:271` | deadline-loop | kept — documented oracle (#1751 ruling) |
| `tests/test_r30_t02_cancel_isolation.cpp:432` | negative-oracle | kept — documented oracle (#1751 ruling) |
| `tests/test_r32_t05_agent_dock.cpp:236` | negative-oracle | kept — documented oracle (#1751 ruling) |
| `tests/test_remote_source_cache.cpp:138` | negative-oracle | kept — documented oracle (#1751 ruling) |
| `tests/test_schema_form_4.cpp:543` | deadline-loop | kept — documented oracle (#1751 ruling) |
| `tests/test_selection_context.cpp:199` | negative-oracle | kept — documented oracle (#1751 ruling) |
| `tests/test_shortcut_hosting.cpp:235` | negative-oracle | kept — documented oracle (#1751 ruling) |
| `tests/test_twincanvas_sync.cpp:69` | negative-oracle | kept — documented oracle (#1751 ruling) |

替换的 6 处：`test_r14_D_vector_edit_honesty.cpp` ×5（canvas current-layer 条件等待）、`test_workbench_full_shell_lifecycle.cpp` ×1（取消后窗口可见条件）。审查回退的 4 处（原 `test_render_job_settlement_r6.cpp` ×2、`test_qgis_display_manager.cpp`、`test_mixed_swarm_w1_28.cpp`）：谓词在排水窗前已为真、替换后丢掉了延迟回调/恶意载荷线程的有界生存窗 —— 恢复原风格并归入负向 oracle。

## 剩余清单 / 边界

- `deferred-<scope>`（9 行，写范围外）：`deferred-processing` X-UI-06-F02、`deferred-agent-ops` AG-13-F01/F02、`deferred-workflow` SP-02-F03、`deferred-grader` SP-04-F01、`deferred-recipes` SP-05-F06、`deferred-science-context` SP-07-F02/F03、`deferred-teaching` UI-18-F03。
- `deferred-followup`（15 行，设计/线程类，已在处置表逐行注明理由）：网络/线程重设计、platform-specific 路径、uiScale 设计项等。
- **基线既有悬挂（非本 track 引入）**：`test_r14_D_vector_edit_honesty` 的 2 个 W1b 用例（toggleEditing stop / saveEdits refused commit）在本 track 首个 RED 轮（未打任何补丁）即以 300s 超时悬挂 — 记 OUT_OF_SCOPE，见 EVIDENCE。
- **Phase 6/7**：三项独立审查（基线审计 / 对抗代码审查 / 规范门禁核验）全部写入 REVIEW_LOG.md；Review 2 的 5 个 P1 已逐条处置（1 修复+新增 dispatch pin、2 随上游接管消失、2 回退），P0 = 0。
- **环境注记**：/tmp scratch 曾遭外部清理，台账迁移至 ~/.cache/goalloop-p0；无工作丢失。
