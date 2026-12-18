# Subagent-1 baseline triage — 159 P2 rows (HEAD = track base 3c8eb8daca)

| id | status | evidence | seam |
|---|---|---|---|
| UI-01-F01 | fixed-upstream | active_view_host.cpp:533 `if ( !layer ) continue;` ("UI-01-F01: skip null elements") | yes |
| UI-02-F01 | fixed-upstream | qgsclipboard.cpp:514-523 try/catch QgsCsException, paste continues ("UI-02-F01 (#2316)") | yes |
| UI-03-F02 | still-present | main_window_vector.cpp:648 `tr("Failed to save edits for %1 — edits are still buffered")` — no `.arg` | no |
| UI-03-F03 | fixed-upstream | main_window_vector.cpp:700 `if ( !vlayer->startEditing() )` → rollbackEditLease + honest status | no |
| UI-03-F04 | fixed-upstream | qgsmaptooldeletering.cpp:108 `if ( !vlayer \|\| !vlayer->isEditable() ) return;` ("#2316 UI-03-F04"); mPressedFid=-1 :49 | yes |
| UI-03-F07 | fixed-upstream | qgsmaptoolsplitparts.cpp:116-118 non-Success → `destroyEditCommand()` | yes |
| UI-03-F08 | fixed-upstream | qgsmaptoolfeaturearray.cpp:200-208 spacing count > MAX_DERIVED_FEATURE_COUNT(10000) refused | yes |
| UI-03-F09 | fixed-upstream | qgsmaptoolfeatureaction.cpp:145-147 stack `QMenu featureMenu` ("UI-03-F09 (#2316)") | no |
| UI-04-F02 | fixed-upstream | inspector_host.cpp:80-84 comment now states cancel-only-for-unsupported policy (doc-fix option) | no |
| UI-05-F02 | fixed-upstream | classification_studio_widget.cpp:236-239 `planeSize` size_t; bands = samples/planeSize | yes |
| UI-05-F03 | fixed-upstream | mission_runtime_store.cpp:217-229 authority artifact undecodable → refuse (authorityCorrupt); D18 documented | yes |
| UI-06-F02 | fixed-upstream | sicnu_algorithm_dialog.h:105 `std::shared_ptr<QgsProcessingFeedback> mFeedback`; dtor "UI-06-F02 (#2339)" | no |
| UI-06-F03 | fixed-upstream | temporal_analysis_dialog.cpp: zero GDALOpen references remain in file | no |
| UI-06-F04 | fixed-upstream | image_enhancement_panel.cpp:162-169 kernel edit disabled + "Not supported yet — built-in Laplacian" | no |
| UI-07-F01 | fixed-upstream | stac_browser_dialog.cpp:353-378 generation-token marshal; `isStale(generation,...)` before writing | no |
| UI-07-F02 | still-present | stac_browser_dialog.cpp:465 `setOverrideCursor` held across worker fetch; no timeout/cancel path | no |
| UI-07-F03 | still-present | spectral_library_dialog.cpp:399-405 append then save; failure path has no `removeLast` | no |
| UI-08-F04 | fixed-upstream | qgsgeoref_shell_window.cpp:1209-1215 point carries `pair.destinationPointCrs()` | yes |
| UI-08-F05 | still-present | qgsgeoreftransform.cpp:234,260 per-call `QgsCoordinateTransform`; no session geotransform cache | yes |
| UI-08-F06 | fixed-upstream | qgsgeoreftransform.cpp:394 fit(context); session refit :322-323 passes project transformContext | yes |
| UI-08-F07 | fixed-upstream | qgsgeoreferencermainwindow.cpp:285-289 "UI-08-F07 (#2339)" makeThreadSafeQObject co-ownership | no |
| UI-08-F08 | fixed-upstream | qgsgeoref_shell_window.cpp:1836-1846 rsGeorefNormalizeGcpDestination refuse → GCP not added | yes |
| UI-09-F02 | fixed-upstream | rs_georeferencing_session.cpp:64-72 "UI-09-F02 (#2339)" shared_ptr task co-ownership | yes |
| UI-09-F03 | still-present | rs_georef_params_panel.cpp:542 setDestCrs persists lastDestCrs; RPC exit restores nothing | no |
| UI-10-F03 | still-present | ribbon_controller.cpp:306 `objectName().mid(4)` vs "cmdBtn_" 7-char prefix (:289) → lookup misses | no |
| UI-10-F04 | fixed-upstream | rs_job_panel.cpp:448-462 passesFilter(status enum)→isActiveStatus incl. Dispatching (:121) | yes |
| UI-10-F05 | still-present | schema_form_builder.cpp:2000-2006 Enum: empty currentData falls back to `currentText()` | yes |
| UI-11-F02 | still-present | qgsclassificationmainwindow.cpp:3007-3012 callback writes unconditionally; openSourceRaster :2563 lacks in-flight guard | no |
| UI-11-F03 | still-present | :4485-4492 paths restored before openSourceRaster call :4526; open clears them :2696 | no |
| UI-11-F04 | still-present | bandSelectionValid() (rs_classifier_setup_bar.h:45) has zero callers in main window run entries | no |
| UI-11-F05 | still-present | rs_classify_flowchart_widget.cpp:355,367 static "Unclassified"/"Accuracy not assessed"; no setter calls | no |
| UI-12-F03 | fixed-upstream | cross_section_widget.cpp:201,278 `std::isfinite` filters in draw paths | yes |
| UI-12-F04 | fixed-upstream | histogram_widget.cpp:312 `QPointer self` captured; RsScanPool + marshalTo | no |
| UI-12-F05 | still-present | band_role_combo.cpp:19-30 sync `ds.open` + qWarning only; no pool/isNetworkSource | no |
| UI-13-F01 | fixed-upstream | rs_roi_semantics.cpp:147-157 rasterize(&ok); `!ok → "roi rasterization failed"` | yes |
| UI-13-F04 | fixed-upstream | qgsvertextool.cpp:3233-3234 `if ( polyline.count() != 2 ) return false;` | yes |
| UI-13-F06 | still-present | qgsvertexeditor.cpp:298-303 segmentMidPoint failure falls through (no `return false`) | no |
| UI-14-F01 | fixed-upstream | qgsmaptoolshapecircle2tangentspoint.cpp:155-161 `currentDist = testDist` maintained | yes |
| UI-14-F02 | still-present | spectral_roi.cpp:338-354 pixels==0 → return true with NaN mean; tool :170-196 lacks pixelCount check | yes |
| UI-15-F02 | fixed-upstream | data_manager_panel.cpp:1982-1984 `kMaxDetailRows = 200` truncation | no |
| UI-16-F02 | fixed-upstream | agent_ops_control_center_dock.cpp:239-248 requestCancel only when hadRunningOrQueuedTask | no |
| UI-16-F03 | still-present | rs_obia_main_window.cpp:947-952 rehydrateHierarchy in GUI slot; readCsvLines sync (adapter :33) | no |
| UI-16-F04 | still-present | va_data.h:141-147 `ys.at(i)` unguarded in xs-bounded loop (groups/cols/rows guarded) | yes |
| UI-16-F05 | still-present | rs_obia_main_window.cpp:2069-2074 `choice.startsWith( tr(...) )` drives mode; default BottomUp | no |
| UI-17-F04 | still-present | teaching_admin_dock.cpp:151-156 `::kill` loop inside platform `#ifdef`; no Windows terminate path | no |
| UI-18-F02 | fixed-upstream | course_home_view_model.cpp:157-162 double-domain clamp ("static_cast<int>(1e300) is UB"); intOf :18-31 | yes |
| UI-18-F03 | still-present | lab_completion_ledger.cpp:361-363 duplicate labIds still keyed `entryKey(labId, courseId)` in progress doc | yes |
| UI-19-F01 | still-present | experiment_studio_dock.cpp invalidateDesignerDraft ends with unconditional `savePersistedSession()` | no |
| UI-19-F03 | still-present | experiment_studio_dock.cpp:1794-1800 spatial failure → empty `{}` summaries, success delivery, no diagnostic | no |
| UI-20-F02 | fixed-upstream | qgsstacsourceselect.cpp:441 `geom.equals( QgsGeometry::fromRect( bbox ) )` | yes |
| UI-20-F03 | fixed-upstream | :355-371 prefetch loop never re-searches; search() clears `mItemsModel` :480 | no |
| UI-20-F04 | still-present | qgsstacdataitemguiprovider.cpp:209-220 `d.setAuthcfg` still after all setContentFrom* | no |
| UI-20-F05 | fixed-upstream | qgsstacitemlistmodel.cpp:187-188 `nextItemIndex++` outside asset loop ("One model row per item") | yes |
| X-OLD-F016 | fixed-upstream | qgsmaptoolfillring.cpp:173-178 `std::unique_ptr<QgsAttributeDialog>` ("#1934") | no |
| X-UI-02-F02 | still-present | rs_classify_flowchart_widget.cpp:69 inline `setStyleSheet("...font-size: 11px;")` bypasses scaling | no |
| X-UI-02-F03 | still-present | main_window_menus.cpp:919 `bar->setFixedHeight(28)`; :940 `setMaximumHeight(22)` | no |
| X-UI-02-F04 | still-present | rs_jm_matrix_widget.cpp:38 `p.fillRect( rect(), Qt::white )`; no Tokens/palette | no |
| X-UI-03-F02 | still-present | teaching_admin_dock.cpp:157-176 GUI-thread join; kill is Unix-only, Windows unchanged | no |
| X-UI-03-F03 | still-present | agent_copilot_dock_widget.cpp:534-540 `processEvents(ExcludeUserInputEvents, 20)` poll loop | no |
| X-UI-03-F04 | still-present | python_script_editor.cpp:42 `m_runnerThread(new QThread(this))`; :174-176 initialize() on GUI thread | no |
| X-UI-04-F01 | still-present | stac_browser_dialog.cpp:469 `QThreadPool::globalInstance()->start` vs docs §12.6 "RsScanPool is the ONLY sanctioned pool" | no |
| X-UI-05-F01 | still-present | measure_tool.cpp:44-56 updateDistanceArea (crsChanged) only setSourceCrs — never `reset()`s mPoints | no |
| X-UI-06-F02 | still-present | algorithm_engine.cpp:48 default `QSettings toolSettings;` (not "SICNU"/"SICNU GEO RS") | yes |
| X-UI-06-F03 | still-present | georef_dual_window.cpp:250-252 setSyncMode has no caller/UI; crosshairPositionChanged unconnected | yes |
| AG-01-F01 | fixed-upstream | interaction_tool_registry.cpp:1052-1056 "#2315 AG-01-F01" isString guard | yes |
| AG-01-F02 | fixed-upstream | mcp_server.cpp:2803+ canonicalSource keys; :2854 shared `catalogSameSourcePath` helper | yes |
| AG-02-F02 | fixed-upstream | data_platform_tools.cpp:846-853 `toDouble(&ok)` + fail("must be a number") | yes |
| AG-02-F03 | still-present | data_platform_tools.cpp:658-695 keyset paging fixed O(n²) but loop still has no row cap | yes |
| AG-02-F04 | fixed-upstream | lab_validate_service.cpp rewritten (78 lines); GetExtent/verifyVector bForce path removed | yes |
| AG-03-F02 | still-present | raster_display_service.cpp:42 sync `provider->bandStatistics(..., 250000)`; no worker path | no |
| AG-03-F03 | fixed-upstream | workspace_state.cpp:141-160 persist() touches QgsProject with no mMutex held | yes |
| AG-03-F04 | fixed-upstream | spatial_contracts.cpp:589+ "#2315 AG-03-F04" isString guards, problems returned | yes |
| AG-04-F01 | fixed-upstream | recipe_catalog.cpp:160-170 "#2315 AG-04-F01" recipe_id isString → load problem | yes |
| AG-04-F02 | fixed-upstream | tool_shortlist.cpp:224-225 boundedFilter(families/tags) at entry; loops use bounded copies | yes |
| AG-04-F03 | fixed-upstream | tool_shortlist.cpp:402-405 `limit` isInt gate → typed failure | yes |
| AG-04-F04 | fixed-upstream | capability_graph.cpp:345+ "R1-agent-P2-07: gate every type read" | yes |
| AG-04-F05 | fixed-upstream | recipe_tools.cpp:200-206 failure path writes out["error"]/["error_code"] | yes |
| AG-04-F06 | fixed-upstream | capability_relations.cpp:575-581 place(fixer) consumes adjacency[fixer] indegrees | yes |
| AG-05-F02 | fixed-upstream | plan_tools.cpp:136-139 "#2315 AG-05-F02" wrong-typed id reads as absent | yes |
| AG-05-F03 | fixed-upstream | workflow_ir.cpp:143-151 nonString helpers; isString gates throughout readWorkflowIr | yes |
| AG-05-F04 | fixed-upstream | workflow_explain.cpp:220-222 "R1-agent-P2-14" compares appended count | yes |
| AG-05-F05 | fixed-upstream | workflow_facts.cpp:512-519 "R1-agent-P2-15" times is parallel by scene index | yes |
| AG-05-F06 | fixed-upstream | plan_tools.cpp:1752-1760 unmapped outputs → Verdict::Indeterminate (lattice #2319) | yes |
| AG-06-F01 | fixed-upstream | run_loop.cpp:498-507 "AG-06-F01 (#2317)" kTransientFailure + timeout markers | yes |
| AG-06-F03 | still-present | scientific_preflight.cpp:552 blocker requires `sceneCount > 0`; dates.size() fallback absent | yes |
| AG-06-F04 | fixed-upstream | scientific_preflight.cpp:37,796,809 uses facts::isGeographicAuthid | yes |
| AG-06-F05 | fixed-upstream | context_checkpoint.cpp:427-437 "#2315 AG-06-F05" jsonio::stringOr guards | yes |
| AG-06-F06 | fixed-upstream | evidence.cpp:270-292 8 MiB bound + parseBounded(128) + try/catch → Corrupt | yes |
| AG-07-F01 | fixed-upstream | curriculum_catalog.cpp:393-397 non-string prereq → index-based path issue | yes |
| AG-07-F02 | fixed-upstream | scientific_agent_session.cpp:458-460 `check.isString() ? ... : Json::writeString` | yes |
| AG-07-F03 | fixed-upstream | curriculum_progress.cpp:242-248 overall = recognizedDone(∩allLabs)/allLabs.size | yes |
| AG-07-F04 | fixed-upstream | curriculum_progress.cpp:99-103 markCompleted runs validateDoc first | yes |
| AG-07-F05 | fixed-upstream | lab_copilot.cpp:519-522 "R1-agent-P2-12" role isString → normalize | yes |
| AG-07-F06 | fixed-upstream | lab_diagnostics.cpp:63-67 "#2315 AG-07-F06" stringOr/numeric guards | yes |
| AG-07-F07 | fixed-upstream | evaluator.cpp:359-362 serialize-once table; :433-446 double-pass single serialize each | yes |
| AG-08-F02 | fixed-upstream | quality.cpp:731-736 "#2315 AG-08-F02" chart_id isString | yes |
| AG-08-F03 | fixed-upstream | typography.cpp:199-201 `*hitBudget = true` on hard-line drop; caller passes flag :390 | yes |
| AG-08-F04 | fixed-upstream | quality.cpp:1145-1147 rule same-page only; repair :2170 itemSheet honors item page | yes |
| AG-09-F03 | fixed-upstream | style_spec.cpp:175-176, 268-269, 1049-1053 resampling/blend_mode/kind isString | yes |
| AG-09-F04 | fixed-upstream | solution_registry.cpp:171-174, 462-468 kind/quality_grade/title/desc isString | yes |
| AG-09-F05 | fixed-upstream | cartography_tools.cpp:1008-1010 "#2315 AG-09-F05" stringOr description | yes |
| AG-09-F06 | fixed-upstream | produce.cpp:594 `out["problems"] = result.quality` in JSON projection | yes |
| AG-10-F01 | fixed-upstream | temporal_workspace_tools.cpp:637-642 "#2315 AG-10-F01" type-before-indexing | yes |
| AG-10-F02 | still-present | spatial_tool.h:62-70 failure toJson drops output; mcp_server.cpp:4692-4702 throws message only | yes |
| AG-10-F03 | fixed-upstream | capability_tools.cpp:146-147 `QgsCoordinateReferenceSystem( wkt ).authid()` | yes |
| AG-10-F04 | fixed-upstream | result_assessment_tool.cpp:222-226 isNumeric guards → typed INVALID_PARAMETER | yes |
| AG-10-F05 | fixed-upstream | temporal_workspace_tools.cpp:607-609 kMaxStacResultBytes 8 MiB refusal | yes |
| AG-11-F01 | fixed-upstream | layout_tools.cpp:150-156 "R1-agent-P2-18" gated optional reads | yes |
| AG-11-F02 | fixed-upstream | mapspec.cpp:1480-1483 "#2315 AG-11-F02" non-string kind skipped | yes |
| AG-11-F03 | fixed-upstream | mapspec.cpp:543-547 "#2315 AG-11-F03" id isString guard | yes |
| AG-12-F01 | fixed-upstream | agent_tool_catalog.cpp:484-501 "#2315 AG-12-F01" string-or-array type handling | yes |
| AG-12-F02 | fixed-upstream | agent_tool_catalog.cpp:60-71 openAiToolDefinitionOrFallback catch(std::exception) + fallback | yes |
| AG-12-F03 | still-present | agent_tool_host.cpp:858-864 discovery spatial tools `execute(args)` inline (GUI thread) | no |
| AG-13-F01 | still-present | task_center_executor.cpp:245-255 taskId<0 → kFailed/TASK_NOT_FOUND; isExecutionQuiescent unused | yes |
| AG-13-F02 | still-present | repair_approval.cpp:245 `static std::random_device source; // Linux: getrandom...` | yes |
| AG-14-F01 | fixed-upstream | exp-rs-spatial.ts:485-506 gateDispatch waits comparedGeneration==live generation (stale verdicts can't authorize) | yes |
| AG-15-F01 | fixed-upstream | rs-infer.json:110-116 bands `array:true, item_type:integer`; page says integer[] | yes |
| AG-15-F02 | fixed-upstream | pi/README.md:93 default categories end `...,mission,asset` | yes |
| AG-15-F03 | fixed-upstream | capability-classification.md:149-161 no seed param/failure mode; deterministic seeding documented | yes |
| AG-15-F04 | fixed-upstream | capability-optical.md:23 "mask-masking semantics are fixed... (no mask_value knob)" | yes |
| AG-15-F05 | fixed-upstream | capability-raster_spatial.md:60-61 remedy states "unconditionally fill... (no area threshold knob)" | yes |
| AG-15-F06 | fixed-upstream | capability-raster_spatial.md:356 "statistics set is fixed... no statistics-name parameter" | yes |
| X-AG-01-F01 | fixed-upstream | context_checkpoint.cpp:600-612 schema declares goal/intent/etc ("X-AG-01: ...the schema simply never said so") | yes |
| X-AG-01-F02 | fixed-upstream | data_platform_tools.cpp:1964 split_manifest_id declared in sample_query table | yes |
| X-AG-02-F02 | fixed-upstream | operations_coordinator.cpp:71-92 gateLaunchAutonomy shared by run+resume; wired :503-508 | yes |
| X-AG-03-F06 | fixed-upstream | evidence.cpp:278-283 parseBounded(128) in flow; whole inspect in try/catch :289-296 | yes |
| X-AG-04-F01 | fixed-upstream | harness_verification.cpp:395-413 type-confused class domain → honest failing check | yes |
| X-AG-04-F02 | fixed-upstream | lab_grader_kernels.cpp:397-401 zone_stats requires non-empty `bounds` | yes |
| X-AG-04-F03 | still-present | scientific_preflight.cpp:541-552 sceneCount<=0 && hasDates → neither warning nor blocker | yes |
| X-AG-05-F01 | fixed-upstream | run_loop.cpp:41-44 ledgerMutex(); all ledger access under lock_guard :118-174 | yes |
| X-AG-05-F02 | still-present | mcp_server.cpp:1326-1360 run/resume_workflow reach handlers without autonomy gate (decidePlanExecution only in plan_tools:1153) | no |
| X-AG-06-F02 | fixed-upstream | single isMaskRole: spatial_contracts.cpp:117 used by workflow_facts.cpp:729 + preflight :230 | yes |
| X-AG-06-F03 | fixed-upstream | workflow_facts.cpp:748 `band < 1 \|\| band > bandCount` (1-based) | yes |
| X-AG-06-F04 | fixed-upstream | workflow_ir_v2.cpp:143-153 v1Port reads pixel_size/band_count (real vocabulary) | yes |
| SP-01-F01 | fixed-upstream | pipeline_run_coordinator.cpp:820 `finished \|\| shuttingDown` guard; :842 Pending/Ready check | yes |
| SP-01-F02 | fixed-upstream | workflow_run_coordinator.cpp:938-955 terminal recheck under lock + TerminalHandoutGuard before releaseRunOwnership | yes |
| SP-02-F01 | fixed-upstream | workflow_repair_engine.cpp:162-166 `adapterOperatorSlug` ids (no ':') | yes |
| SP-02-F02 | fixed-upstream | workflow_ir_v2.cpp:493-505 "#2315 SP-02-F02" duplicate id → fail closed | yes |
| SP-02-F03 | still-present | artifact_gc.cpp:235-246 sidecars still removed before main file | yes |
| SP-02-F04 | fixed-upstream | ir2_registry_node_executor.cpp:274-289 preclean scans all string params (mask/reference protected) | yes |
| SP-02-F05 | fixed-upstream | workflow_ir_v2.cpp:445 non-object params → "V1 migration: ... params must be an object" | yes |
| SP-03-F01 | fixed-upstream | render_teaching.cpp:205-231 Indeterminate headline never claims trust; :505-527 budget/undecided reasons | yes |
| SP-03-F02 | fixed-upstream | packs_builtin.cpp:281-333 per-check declared-carrier docs; test_verifier_packs_14.cpp:320,348 pin | yes |
| SP-04-F01 | still-present | grader_matcher.cpp:47-52 exact `item->state == *expectation` vs criterion alternatives expansion :348 | yes |
| SP-05-F01 | fixed-upstream | lab_document.cpp:215-219 duration_minutes isInt gate, wrong type → absent | yes |
| SP-05-F03 | fixed-upstream | determinism_census.cpp:49-53 parseBounded(64, 4MiB) "#2282 ... never throws" | yes |
| SP-05-F04 | fixed-upstream | snapshot_diff.cpp:56-60 flattens all payload fields ("Comparing only `origin` would miss...") | yes |
| SP-05-F05 | fixed-upstream | graph_assembly.cpp:208,213 error-code sources routed through readSurface | yes |
| SP-05-F06 | still-present | lab_source.cpp:103-107 range-for + throwing `entry.is_regular_file()` (provider_interfaces.cpp:99-102 is fixed) | yes |
| SP-06-F01 | fixed-upstream | planner_proposal.cpp:103-117 recompute totalRamMb/costClass from steps | yes |
| SP-06-F02 | fixed-upstream | planner_proposal.cpp:~280 numeric_domain checked against asset actual domain | yes |
| SP-06-F03 | fixed-upstream | planner_core.cpp:~518-519 calibStep consumes `StepInput{ alignmentStepId, "", "input" }` | yes |
| SP-07-F01 | fixed-upstream | provenance_file_evidence.cpp:279-285 isfinite + [0, LLONG_MAX] guard | yes |
| SP-07-F02 | still-present | broker.cpp:155 lock_guard(mMutex) spans whole synthesize incl. mAssets.resolve disk IO :189 | yes |
| SP-07-F03 | still-present | agent_adapter.cpp:369-370 `total = hits.size()`; `truncated = false` | yes |
| SP-08-F02 | fixed-upstream | study_runner.cpp:157-205 recordSubmitRefusal → startRun+markFailed/abort; :265 break stops loop | yes |
| SP-08-F03 | fixed-upstream | teaching_view.cpp:91-93 `close + 2 >= claim.path.size() → return std::string()` | yes |
| SP-08-F04 | fixed-upstream | model_sidecar.cpp:32,98 kMaxSidecarEntries=4096 → InvalidField | yes |
| SP-09-F02 | fixed-upstream | fault_expectations.cpp:140-146 TruthIs on number → passed=false, "relation not defined for number observables" | yes |
