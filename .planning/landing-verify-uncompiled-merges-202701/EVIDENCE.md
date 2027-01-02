# EVIDENCE — landing-verify-uncompiled-merges-202701

No CI: every claim below maps to a local command + exit code (or is marked not-executed).

## Phase 0（R0）

| # | Claim | Command | Exit / Result |
| --- | --- | --- | --- |
| P0-1 | origin/master 前进至 `5dcd616996` | `git fetch origin --prune`（首次 ref 锁冲突，重试一次成功）→ `git rev-parse origin/master` | `5dcd616996c4d7d0c1650299bb3af3906618c515` |
| P0-2 | 6d6d8ddb9..origin/master 共 2 条已合并 PR | `git log --oneline 6d6d8ddb9..origin/master` | 4 行：#3053/#3052 合并提交 + 各自 fix 提交（全文见 BASELINE §0） |
| P0-3 | gh 登录态正常 | `gh auth status` | Logged in to github.com account WindWang2 |
| P0-4 | 开放 PR = 0 | `gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName` | `[]` |
| P0-5 | 集合 S = #3050 100 文件 + #3051 4 文件，无重叠 | `gh pr view 3050/3051 --json files` | 100 + 4；目录聚合见 BASELINE §2；mergeCommit `96a3e27ff` / `6d6d8ddb9`，base `bf9990b1` / `96a3e27ff` |
| P0-6 | output→目标名规则对全部记录成立 | python 解析现存主仓库 `compile_commands.json`（7958 条） | 规则 `CMakeFiles/<t>.dir/` 命中 7958/7958，无例外；1742 个唯一目标 |
| P0-7 | ninja -t deps 输出形态 | 主仓库树 `ninja -t deps`（无参） | 每块 `<output>: #deps N, deps mtime …` + 依赖行；`alltargets` 非注册用法（空输出），反向映射须解析全量输出 |
| P0-8 | 翻译门禁主干即红 | worktree 内 `python3 scripts/check_translation_freshness.py --repo-root .` | **exit 1，21 问题**（WARN 3 stale + FAIL 18 新未翻译），完整输出见下方 P0-8 全文 |
| P0-9 | lupdate 定位方式 | `grep -n find_lupdate scripts/check_translation_freshness.py` | `$LUPDATE` → `LUPDATE_CANDIDATES` → PATH；环境错误 exit 2；本机已解析到 |
| P0-10 | .ts 更新体例 | `git log -5 --format='%h %s' -- resources/translations/sicnu_zh_CN.ts` | `i18n(zh_CN): …` lupdate 再生成后填译（0b03a3b837、563d6c28a3、92a042d671） |
| P0-11 | 标签普查（显式口径，D-2） | python heredoc 解析 tests/CMakeLists.txt（1283 命名登记） | **184 违规**；完整清单见 P0-11 全文 |
| P0-12 | 资源触发器可测 | `command -v free`、`/proc/loadavg` 可读 | 可测；构建期 60 s 资源日志照记 |
| P0-13 | PR 正文断言核实 | `gh pr view 3025/3020/3043/3023 --json body` | 与 GOAL「Current state & evidence」表逐条一致（3025: const double*→double* 崩主干；3043: translations 17 问题、14 基线即有；3023: check_source_pin_impact.py 先例） |
| P0-14 | .gitignore 白名单生效 | `git check-ignore .planning/landing-verify-uncompiled-merges-202701/GOAL.md`；`git check-ignore -v …` | exit 1（未被忽略）；-v 显示命中否定模式 `!.planning/landing-verify-uncompiled-merges-202701/*.md` |
| P0-15 | GOAL.md 不可判定词 = 0 | `grep -E "尽量\|适当\|必要时\|合理\|充分\|酌情" GOAL.md \| grep -v "grep -E" \| wc -l` | 0 |
| P0-16 | 规范已读 | review/PROMPT_DEFECTS.md Part II（L1 约定 1–4、L2 约定 5–10）；docs/agents/goal-template.md 存在性断言两条命令 | 内容已纳入 PLAN/DECISIONS |
| P0-17 | worktree 建立 | `git worktree add ../exp-rs-landing-verify-uncompiled-merges-202701 -b zcode/landing-verify-uncompiled-merges-202701 origin/master` | HEAD `5dcd616996`；分支已建 |
| P0-18 | 空构建树 configure | `cmake --preset linux-dev`（worktree 内，后台） | 进行中（退出码回填于下方 R0 小节） |

### P0-8 全文（翻译门禁，master 5dcd616996）

```
lupdate dirs (from CMakeLists sicnu_i18n_update): src/app src/gui src/core src/processing src/analysis src/agent src/agent_ops src/workflow src/experiment_studio src/teaching_admin src/teaching src/operators src/ui src/python
tracked .ts : 24779 messages
regenerated : 24813 messages (dirs: src/app src/gui src/core src/processing src/analysis src/agent src/agent_ops src/workflow src/experiment_studio src/teaching_admin src/teaching src/operators src/ui src/python)
WARN: 3 tracked entries not present in regeneration (stale sources; -no-obsolete will drop them on the next update). First few: context='QObject' source='GDAL tool output exceeded the 1 MiB bounded diagnostic/stdout buffer; refusing t'; context='QgisDesktopWindow' source='Failed to create layer: %1'; context='sicnu::app::TemporalWorkbenchPanel' source='Page 1 / 1'
FAIL: new untranslated message (missing from tracked .ts): context='DataDoctorDialog' source='Repair task failed: the scheduler rejected the submission'
FAIL: new untranslated message (missing from tracked .ts): context='GeorefDualWindow' source='Reference image failed to load: %1'
FAIL: new untranslated message (missing from tracked .ts): context='GeorefDualWindow' source='Reference image failed to load: %1 — %2'
FAIL: new untranslated message (missing from tracked .ts): context='GeorefDualWindow' source='Source image failed to load: %1'
FAIL: new untranslated message (missing from tracked .ts): context='GeorefDualWindow' source='Source image failed to load: %1 — %2'
FAIL: new untranslated message (missing from tracked .ts): context='PreferencesDialog' source='Invalid CRS'
FAIL: new untranslated message (missing from tracked .ts): context='PreferencesDialog' source='The default CRS "%1" is not valid. It was not saved.'
FAIL: new untranslated message (missing from tracked .ts): context='ProductImportDialog' source='Checking…'
FAIL: new untranslated message (missing from tracked .ts): context='QObject' source='GDAL tool diagnostic log exceeded the 1 MiB buffer and was truncated; keeping th'
FAIL: new untranslated message (missing from tracked .ts): context='QObject' source='Tool file %1 exceeds the %2 byte config cap'
FAIL: new untranslated message (missing from tracked .ts): context='QgisDesktopWindow' source='

The previous mission sidecar could not be restored:
%1'
FAIL: new untranslated message (missing from tracked .ts): context='QgisDesktopWindow' source='Autosave failed: the interval is stretched to %1 s (configured %2 s) until a wri'
FAIL: new untranslated message (missing from tracked .ts): context='QgisDesktopWindow' source='Cannot save to:
%1

The existing mission authority could not be read, so a faile'
FAIL: new untranslated message (missing from tracked .ts): context='QgisDesktopWindow' source='Failed to read the autosave marker before rewrite: %1'
FAIL: new untranslated message (missing from tracked .ts): context='QgisDesktopWindow' source='Failed to restore the previous autosave marker after a failed write'
FAIL: new untranslated message (missing from tracked .ts): context='QgisDesktopWindow' source='Failed to save project'
FAIL: new untranslated message (missing from tracked .ts): context='QgisDesktopWindow' source='Opened project: %1 — governance store unavailable: workspace state runs in memor'
FAIL: new untranslated message (missing from tracked .ts): context='QgisDesktopWindow' source='Safe Mode'
FAIL: new untranslated message (missing from tracked .ts): context='QgisDesktopWindow' source='Safe mode was NOT requested (the request marker could not be written).'
FAIL: new untranslated message (missing from tracked .ts): context='QgisDesktopWindow' source='Safe mode was NOT requested. The request marker could not be written.'
FAIL: ... and 17 more new messages
FRESHNESS GATE: FAIL (21 problem(s))
```

### P0-11 全文（184 条标签违规清单）

显式 TIMEOUT ≥ 300 且生效 LABELS 含 FAST（1283 命名登记中；完整 184 行如下，via 列为注册调用形态）：

```
test_a1_w2                                    TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_agent_backend_default                    TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_agent_ops_task_center_executor           TIMEOUT=300 LABELS=FAST via sicnu_discover_tests
test_analysis_w2_r7                           TIMEOUT=300 LABELS=FAST via sicnu_discover_tests
test_analysis_w2_r8                           TIMEOUT=300 LABELS=FAST via sicnu_discover_tests
test_asset_export_background                  TIMEOUT=300 LABELS=FAST via sicnu_discover_tests
test_asset_output_tools                       TIMEOUT=300 LABELS=FAST via sicnu_discover_tests
test_c1b_w3                                   TIMEOUT=300 LABELS=FAST via sicnu_discover_tests
test_c2_w3                                    TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_c3_w3                                    TIMEOUT=300 LABELS=FAST via sicnu_discover_tests
test_chunk_adoption_11                        TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_chunk_resume_11                          TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_chunked_fabric_e2e                       TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_chunked_operators_parity                 TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_classification_intelligence_e2e          TIMEOUT=300 LABELS=FAST via sicnu_discover_tests
test_classification_intelligence_scale        TIMEOUT=600 LABELS=FAST via sicnu_discover_tests
test_classifier_engine                        TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_concurrency_stress                       TIMEOUT=600 LABELS=FAST via sicnu_discover_tests
test_contract_fuzz_agent                      TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_contract_fuzz_ops                        TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_contract_rulings_w1_data                 TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_d15_classification_change_e2e            TIMEOUT=600 LABELS=FAST via sicnu_discover_tests
test_d19_dataset_foundry                      TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_data_governance_consistency              TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_data_platform_surface                    TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_data_scale                               TIMEOUT=600 LABELS=FAST via sicnu_discover_tests
test_data_swarm_w1_14                         TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_data_swarm_w1_15                         TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_data_w2_r2                               TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_dataset_w2_r7                            TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_dataset_wave7_promotion                  TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_download_center                          TIMEOUT=300 LABELS=FAST via sicnu_discover_tests
test_download_center_restore                  TIMEOUT=300 LABELS=FAST via sicnu_discover_tests
test_ensemble_detection                       TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_ensemble_parallel                        TIMEOUT=600 LABELS=FAST via sicnu_add_test
test_ensemble_scene                           TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_execution_authority_11                   TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_execution_plane_7                        TIMEOUT=1200 LABELS=FAST via sicnu_add_test
test_execution_plane_8                        TIMEOUT=1200 LABELS=FAST via sicnu_add_test
test_execution_plane_9                        TIMEOUT=2400 LABELS=FAST via sicnu_add_test
test_execution_scale_fault_11                 TIMEOUT=600 LABELS=FAST via sicnu_add_test
test_experiment_debugger                      TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_experiment_studio_dock                   TIMEOUT=300 LABELS=FAST via sicnu_discover_tests
test_experiment_w2_r8                         TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_experiment_w2_r9                         TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_fault_injection                          TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_fault_matrix                             TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_fused_chain                              TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_gc_retention_plan                        TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_governance_ocr_p1_2849                   TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_governance_store                         TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_governance_tools                         TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_harness_lab_injection                    TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_known_answer_corpus_r4                   TIMEOUT=300 LABELS=FAST via sicnu_discover_tests
test_lab_batch                                TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_lab_batch_classroom_safety               TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_lab_batch_v2                             TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_lab_data_pack                            TIMEOUT=300 LABELS=FAST via sicnu_discover_tests
test_lab_grader_kernels                       TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_lab_grading                              TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_lab_offline_e2e                          TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_lab_report                               TIMEOUT=600 LABELS=FAST via sicnu_discover_tests
test_lab_report_cli                           TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_lab_scale                                TIMEOUT=600 LABELS=FAST via sicnu_add_test
test_lab_self_check                           TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_mixed_swarm_w1_16                        TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_mixed_swarm_w1_17                        TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_mlops8_bridge                            TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_mlops8_e2e                               TIMEOUT=600 LABELS=FAST via sicnu_discover_tests
test_mlops8_scale                             TIMEOUT=900 LABELS=FAST via sicnu_add_test
test_mlops9_cli_record                        TIMEOUT=300 LABELS=FAST via sicnu_discover_tests
test_mlops9_evidence                          TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_operator_chain_tolerance                 TIMEOUT=300 LABELS=FAST via sicnu_discover_tests
test_operator_determinism_digest              TIMEOUT=600 LABELS=FAST via sicnu_discover_tests
test_operator_nodata_semantics                TIMEOUT=300 LABELS=FAST via sicnu_discover_tests
test_operator_preflight_refusals              TIMEOUT=300 LABELS=FAST via sicnu_discover_tests
test_parity_async_late_arrival_r4             TIMEOUT=300 LABELS=FAST via sicnu_discover_tests
test_parity_restore_failsafe_r4               TIMEOUT=300 LABELS=FAST via sicnu_discover_tests
test_parity_selection_authority_r4            TIMEOUT=300 LABELS=FAST via sicnu_discover_tests
test_parity_state_mirror_r4                   TIMEOUT=300 LABELS=FAST via sicnu_discover_tests
test_parity_stress_r4                         TIMEOUT=300 LABELS=FAST via sicnu_discover_tests
test_perf_observatory                         TIMEOUT=900 LABELS=FAST via sicnu_add_test
test_perf_operator_observatory                TIMEOUT=900 LABELS=FAST via sicnu_add_test
test_pi_conversation_runtime                  TIMEOUT=1100 LABELS=FAST via sicnu_add_test
test_pi_process                               TIMEOUT=1100 LABELS=FAST via sicnu_add_test
test_platform7_library                        TIMEOUT=600 LABELS=FAST via sicnu_add_test
test_preferences_outputs                      TIMEOUT=300 LABELS=FAST via sicnu_discover_tests
test_processing_swarm_w1_32                   TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_processing_swarm_w1_34                   TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_project_lifecycle_stress                 TIMEOUT=600 LABELS=FAST via sicnu_discover_tests
test_python_approval_snapshot                 TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_quality_mosaic_operator                  TIMEOUT=300 LABELS=FAST via sicnu_discover_tests
test_r21_b_end_to_end                         TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_r21_e_batch_stress                       TIMEOUT=600 LABELS=FAST via sicnu_add_test
test_r21_e_studio_verifier_hook               TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_r21_e_verifier_evidence                  TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_r22_data_security_consistency            TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_r23_d_ct6_lab_flow                       TIMEOUT=300 LABELS=FAST via sicnu_discover_tests
test_r24_b_dataset_txn_gate                   TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_r24_b_detection_nodata                   TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_r24_b_eo_preflight                       TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_r24_b_leakage_bucket                     TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_r24_b_lineage_reattach                   TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_r24_b_metamorphic                        TIMEOUT=600 LABELS=FAST via sicnu_add_test
test_r24_b_publish_fence                      TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_r25_a_perf_baseline                      TIMEOUT=900 LABELS=FAST via sicnu_discover_tests
test_r25_b_end_to_end                         TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_r25_b_inference_plan                     TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_r25_b_replay_deviation_v2                TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_r25_c_capability_honesty                 TIMEOUT=300 LABELS=FAST via sicnu_discover_tests
test_r25_c_workflow_resume_diagnostics        TIMEOUT=300 LABELS=FAST via sicnu_discover_tests
test_r25_d_e2e_display_cartography            TIMEOUT=300 LABELS=FAST via sicnu_discover_tests
test_r27_t02_job_engine                       TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_r27_t02_p3_hardening                     TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_r27_t02_resume_lock                      TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_r27_t02_tail_fault                       TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_r27_t02_worker_lease                     TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_r28_t02_geospatial_interop               TIMEOUT=300 LABELS=FAST via sicnu_discover_tests
test_r28_t02_import_session_runtime           TIMEOUT=300 LABELS=FAST via sicnu_discover_tests
test_r28_t02_infer_cpu_loop                   TIMEOUT=600 LABELS=FAST via sicnu_discover_tests
test_r28_t02_task_lifecycle_batch             TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_r28_t03_production_seams                 TIMEOUT=600 LABELS=FAST via sicnu_discover_tests
test_r28_t04_cartography_watchdog             TIMEOUT=300 LABELS=FAST via sicnu_discover_tests
test_r28_t04_experiment_teardown              TIMEOUT=900 LABELS=FAST via sicnu_discover_tests
test_r28_t04_import_batch                     TIMEOUT=300 LABELS=FAST via sicnu_discover_tests
test_r28_t04_layout_template_safety           TIMEOUT=300 LABELS=FAST via sicnu_discover_tests
test_r28_t04_workflow_panel_consistency       TIMEOUT=600 LABELS=FAST via sicnu_discover_tests
test_r29_t01_real_multi_infer                 TIMEOUT=600 LABELS=FAST via sicnu_discover_tests
test_r29_t02_published_claim                  TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_r29_t02_virtual_warp                     TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_r29_t04_completion_ledger_loop           TIMEOUT=300 LABELS=FAST via sicnu_discover_tests
test_r29_t04_studio_session_and_import        TIMEOUT=300 LABELS=FAST via sicnu_discover_tests
test_r29_t04_studio_spec_unification          TIMEOUT=300 LABELS=FAST via sicnu_discover_tests
test_r30_t02_real_e2e                         TIMEOUT=600 LABELS=FAST via sicnu_discover_tests
test_r30_t03_generations                      TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_r30_t03_import_selection                 TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_r30_t03_vrt_prepare_control              TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_r30_t03_warp_oracle                      TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_r30_t04_cache_delivery                   TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_r30_t04_wait_boundaries                  TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_r30_t04_workflow_resume_guards           TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_r30_t07_core                             TIMEOUT=300 LABELS=FAST via sicnu_discover_tests
test_r30_t07_gui                              TIMEOUT=300 LABELS=FAST via sicnu_discover_tests
test_r31_t01_output_recovery                  TIMEOUT=300 LABELS=FAST via sicnu_discover_tests
test_r31_t01_result_semantics                 TIMEOUT=300 LABELS=FAST via sicnu_discover_tests
test_r31_t01_sampling_admission               TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_r31_t01_vrt_nodata                       TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_r31_t01_vrt_reuse                        TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_r31_t01_workflow_resume                  TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_r31_t02_gui                              TIMEOUT=600 LABELS=FAST via sicnu_add_test
test_r31_t03_desktop_delivery                 TIMEOUT=300 LABELS=FAST via sicnu_discover_tests
test_r33_t04_job_deadline                     TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_r33_t04_retry_identity                   TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_r33_t04_spectral_claim_contract          TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_r33_t04_worker_admission                 TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_r35_t02_ensemble_acquire_cancel          TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_r5_nodata_contracts                      TIMEOUT=300 LABELS=FAST via sicnu_discover_tests
test_results_panel                            TIMEOUT=300 LABELS=FAST via sicnu_discover_tests
test_results_panel_preview_dnd                TIMEOUT=300 LABELS=FAST via sicnu_discover_tests
test_runtime_chunk_boundaries_r4              TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_runtime_pool_recovery_r5                 TIMEOUT=300 LABELS=FAST via sicnu_discover_tests
test_runtime_pool_stress_r4                   TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_runtime_w2_r2                            TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_science_context_concurrency              TIMEOUT=300 LABELS=FAST via sicnu_discover_tests
test_secret_locator_store                     TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_store_fault_injection                    TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_swarm_fix_agent_cartography              TIMEOUT=300 LABELS=FAST via sicnu_discover_tests
test_swarm_fix_agent_harness                  TIMEOUT=300 LABELS=FAST via sicnu_discover_tests
test_swarm_fix_app                            TIMEOUT=300 LABELS=FAST via sicnu_discover_tests
test_swarm_fix_core                           TIMEOUT=300 LABELS=FAST via sicnu_discover_tests
test_swarm_fix_experiment                     TIMEOUT=300 LABELS=FAST via sicnu_discover_tests
test_swarm_fix_ops_rs                         TIMEOUT=300 LABELS=FAST via sicnu_discover_tests
test_swarm_fix_ops_rt                         TIMEOUT=300 LABELS=FAST via sicnu_discover_tests
test_swarm_fix_processing                     TIMEOUT=300 LABELS=FAST via sicnu_discover_tests
test_swarm_fix_tail                           TIMEOUT=300 LABELS=FAST via sicnu_discover_tests
test_swarm_fix_vendored                       TIMEOUT=300 LABELS=FAST via sicnu_discover_tests
test_swarm_fix_workflow_cli                   TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_task_center_12                           TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_trace_chain_8                            TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_ui_scale_benchmark                       TIMEOUT=900 LABELS=FAST via sicnu_discover_tests
test_worker_host                              TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_workspace_catalog                        TIMEOUT=300 LABELS=FAST via sicnu_add_test
test_workspace_services                       TIMEOUT=600 LABELS=FAST via sicnu_add_test
test_workspace_stress                         TIMEOUT=900 LABELS=FAST via sicnu_add_test
```

## R0 补充

| # | Claim | Command | Exit / Result |
| --- | --- | --- | --- |
| R0-19 | 空构建树 configure 成功 | `cmake --preset linux-dev`（worktree 内） | **CONFIGURE_EXIT=0**；compile_commands.json 7700 条 / 2026 目标 |
| R0-20 | 首次 commit | `git commit`（.gitignore 白名单 + GOAL/BASELINE/PLAN/DECISIONS/EVIDENCE） | `71af7c6e5b` |

## R1（L1 编译验证与修复，进行中）

| # | Claim | Command | Exit / Result |
| --- | --- | --- | --- |
| R1-1 | 集合 S → 目标映射 | python 解析 worktree compile_commands.json | 86 文件 → 37 目标；18 文件无编译记录（docs/skills/json/py + qobjectuniqueptr.h 待 deps 反查）；映射表入 BASELINE §7.5 |
| R1-2（终态见 R1-16/R1-17） | 37 目标批构建启动 | `cmake --build --preset linux-dev --target <37> -- -j2 -k 0` | 终态：exit 1，仅 2 个已修 TU 失败（R1-16） |
| R1-3 | ccache 跨 worktree 不共享（环境事实） | `ccache -p`（base_dir 空）+ 20s hits delta | delta=0，全 miss；AGENTS.md 的共享预期在本 host 不成立（D-5） |
| R1-4 | 资源日志 | /tmp/reslog-r1.txt 每 60s | load 6.7–13.1（<24 阈值）、RSS 16–18%（<70% 阈值），-j2 未降级 |
| R1-5（**已被 R3-6/D-7 推翻**——初版保留 vanished，后回归 canonical -no-obsolete） | i18n 37 条翻译落地（L4 前半，提前完成） | lupdate（无 -no-obsolete）+ 37 条 zh_CN 填译 | checker **FRESHNESS GATE: PASS, exit 0**（unfinished=0, new=0）；diff = 167 插入 + 3 行 vanished 属性标注（译文文本逐字保留）；commit `7491ded9c5` |
| R1-6 | 门禁构建步自举（L3 主体，提前落地） | local-gate.sh 构建步改 DEFAULT_CONSUMERS ∪ 派生，fail-closed | 脚本缺席干跑 → build FAIL + 原因 + gate exit 1 |
| R1-7 | 门禁自测扩展（L3） | tests/test_local_gate_semantics.sh 新增 6a/6b/6c | **29 passed, 0 failed**（含 8 条新断言） |
| R1-8 | 基点工作树预建（D-8） | `git worktree add ../exp-rs-landing-base-96a3e27ff --detach bf9990b1` | configure **exit 0**；37 目标闭包构建 **BUILD_BASE_EXIT=0**（4803 步）；133 目标扩展构建 **BUILD_BASE2_EXIT=0**（289 步）——合入前主干构建全绿 |
| R1-9（测试数随后增长至 19：R6 加 2、R7 复核加 3） | affected_targets.py 落地（L3 主体） | `python3 -m unittest tests/test_affected_targets.py` | **12 tests OK, exit 0**（hermetic：临时 git 仓 + 假 ninja；补测 untracked 目录展开、deps 兜底显名、union 语义） |
| R1-10 | 真树冒烟（gate-6 路径） | `python3 scripts/dev/affected_targets.py --build .build/linux-dev --base origin/master` | 输出恰为 12 个 DEFAULT_CONSUMERS，stderr 空，exit 0，耗时 0.5 s |
| R1-11 | 拦截实验工作树预建 | `git worktree add ../exp-rs-gate-probe-572f5a5 --detach 572f5a5897`（分支双检出被 git 拒绝 → detached 方案，记 DECISIONS D-8 附注） | configure + 12 消费者闭包预构建后台进行中 |
| R1-12 | L3 脚本与单测提交 | commit `ebe40a106d`（含 D-9 形态） | 门禁壳 commit `572f5a5897` 此前已入 |

| R1-13 | **集合 S 勘误**：`gh pr view --json files` 在 100 文件处截断 | `git diff --name-only 96a3e27ff^1 6d6d8ddb9` | 真集合 S = **157 文件**（#3050 真实 153，非 API 的 100）；受影响目标 37 → **60**；BASELINE §2b 为权威 |
| R1-14 | 首批编译错误（#3050 引入，真集合 S 内） | 主构建日志（/tmp/build-r1b.log 行 1285–1345、1415–1422） | `raster_calculator.cpp:162` 与 `band_math_algorithm.cpp:148`：局部变量 `slots` 被 Qt `slots` 宏擦除 → `std::vector<BandSlot>;` "没有声明任何东西 [-fpermissive]" 级联 3 错误 ×2 TU |
| R1-15 | 修复 #1：变量重命名 | `slots` → `bandSlots`（两文件各 3 处，行为零变化） | 已 commit（`fix(processing): rename local 'slots' variables…`）；PR 正文意图锚点：#3050 的 import-preflight / labs-grading 管线 |

| R1-16 | 主构建 pass-1 收官（37 目标清单，-k 0） | `cmake --build --preset linux-dev --target <37> -- -j2 -k 0` → exit 1 | 3497/4510 步干净；**仅**已修复的 2 TU 失败（其下游链接中止）；其余集合 S TU（operators 全段、gui、data 段）零错误 |
| R1-17（终态见 R1-21） | pass-2：修复 + 60 目标全量 | `cmake --build --preset linux-dev --target <60> -- -j2 -k 0` | **BUILD_R1C_EXIT=0**（1164 步，零错误） |

| R1-18 | **L3 拦截实验 fail-leg 达成** | 探针（detached @ track HEAD）加入编不过的 `tests/test_gate_probe_broken.cpp` + `sicnu_add_test` 注册 → `bash scripts/local-gate.sh --fast`（**无 --targets**） | 派生行含 `test_gate_probe_broken`；`build FAIL`（`this_function_does_not_exist` 未声明，`FAILED: …/test_gate_probe_broken.cpp.o`）；**gate exit=1**（完整摘要 /tmp/gate-probe-fail.log，粘入 Phase 5 小节） |
| R1-19 | deps 反向映射 bug（自审发现） | 交叉核对：`qobjectuniqueptr.h` 在 deps 日志中存在但 owners==0 | `load_dep_map` 记录了空块集而非 output——键对值空，所有头文件静默降级同名兜底；修复为 `add(output)`（commit `08d5754fd8`） |
| R1-20 | 修复后权威推导（gate-1 形态） | `python3 scripts/dev/affected_targets.py --since 96a3e27ff^1 --build .build/linux-dev` | **133 目标，零 unresolved，exit 0，4.4 s**；单测 14/14 OK |
| R1-21（终态） | 133 目标闭包构建（R7 后终版为 137 目标，见 P7） | `cmake --build --preset linux-dev --target <133> -- -j2 -k 0` | **BUILD_R1D_EXIT=0**（141 步，零错误） |
| R1-22（终态见 R6 终表 pass-leg） | 拦截实验 pass-leg | 移除断点目标后同一命令 | **exit=0**（7/7 PASS，295 tests） |

## R3（L2 测试运行与裁决，进行中）

| # | Claim | Command | Exit / Result |
| --- | --- | --- | --- |
| R3-1 | 受影响测试目标登记表 | `ctest -N --show-only=json-v1`（主树）→ 按二进制分组 | 32 个受影响测试目标 + pin-impact 契约补入 4 个（test_i18n / test_i18n_migrated_translations / test_processing_swarm_w4_47 / test_processing_w2_r11——我的 slots 修复与 .ts 改动被钉） |
| R3-2 | L2 pass-1（13 个目标实际运行） | 驱动脚本逐目标 `ctest -N` 计数 + 定向运行（-j1 / offscreen / 每二进制 900s） | 11 通过；2 个真实失败（io_product_registry、mcp_http_network_posture）；21 行空选择 = 与 cmake 再生成撞车（环境假象，pass-2 重跑） |
| R3-3 | 裁决 1：`test_io_product_registry`（fixed） | 归因：用例为 #3050 新增（API 清单截断漏报的第 12 个测试文件），断言即正文意图（"Import preflight recognizes Sentinel-3, DIMAP, VIIRS…"） | 产品侧一行修复：`Sentinel3Adapter::enumerate` 把 manifest 路径改为包根传给 readSentinel3（名字字段在 manifest 文件名中不存在）；修复后 **11/11 100% passed**（SENTINEL-3A/OLCI/L1） |
| R3-4 | 裁决 2：`test_mcp_http_network_posture`（fixed，还原） | 归因：三点半分（bf9990b1 通过 3/3 → 96a3e27ff+slots-fix 失败 3/3 → 6d6d8ddb9 失败 3/3）→ #3050 引入；#3050 把 overflowProbe 从内核级 POSIX socket 改写为 QTcpSocket，重新引入该测试注释明示规避的事件序竞态；此改动不在 #3050 正文任何一条意图内 | 还原该文件至 96a3e27ff^1 逐字版本；修复后 **11/11 100% passed**（3 连跑通过） |
| R3-5 | 裁决 3：`test_processing_swarm_w4_47`（assertion-updated） | `grep -c loadedBands` = 0 @ HEAD；#3050 用 BandSlot 向量替换计数器而未更新 #3023 的源码钉 | 旧 needle `loadedBands`/omit `(void)loadedBands` → 新 needle `loaded.insert( bandIndex )` + `allReferencedPresent` / omit `(void)allReferencedPresent`（同一契约的新家：引用带必须载入且缺失即失败）；修复后 **16/16 100% passed** |
| R3-6 | 裁决 4：`test_i18n` 完备性用例（fixed，D-7 作废） | `CHECK(unfinished == 0)` 计任何 `type=` 属性（含 vanished）→ D-7 的"保留 vanished"使 oracle 必红（探针实测） | 回到 canonical `-no-obsolete` 流程：3 条死源条目随流程清除；checker PASS（unfinished=0, new=0）；`test_i18n` **6 用例 100% passed**（全量选择器复跑，R7 复核补跑全部 6 例）；.ts diff 现含 3 处死源删除 + 37 处新增（PR_BODY 如实声明） |
| R3-7 | **集合 S 第三次勘误**：#3050 实际改动 12 个测试源文件（+255 行），与其正文"没有新增或修改任何测试"矛盾 | `git diff --name-only 96a3e27ff^1 6d6d8ddb9 -- tests/` | tests/CMakeLists.txt + 11 个 .cpp；这批测试自身也是"未经编译/未经运行即合入"的内容 |

## R6（L3 补充证据）

| # | Claim | Command | Exit / Result |
| --- | --- | --- | --- |
| R6-1 | 拦截实验 fail-leg（最终形态） | 探针树加 `test_gate_probe_broken`（未声明符号）+ `sicnu_add_test` 注册，无参数 `--fast` | 派生行含该目标（cmake-text 兜底）；build FAIL；**exit=1**；摘要存档 /tmp/gate-probe-fail.log |
| R6-2 | 拦截实验 pass-leg（构建步） | 移除后同一命令 | build **PASS**（派生 13 目标）；ctest 首跑红于 i18n/W4-47（正是 R3-5/R3-6 两裁决，当时修复未入探针）→ 快进探针后重跑（进行中） |
| R6-3 | compile_commands 不可读实验 | 改名 → `bash scripts/local-gate.sh --fast --skip configure,ctest,node,translations,words,github` | build **FAIL**（exit 1）+ 原因逐字："compile_commands.json not found at … (build tree configured?)"；还原后派生 exit 0；完整输出 /tmp/gate-cc-unreadable.log |
| R6-4 | 派生脚本盲区修复 | compile_commands 只见已 configure 源 → 新注册测试目标不可见（#3025/#3050 事故形态） | CMake 文本兜底（sicnu_add_test/discover_tests NAME + add_executable 体），未注册 tests/*.cpp → fail-closed；14 单测全绿 |

## R3 终表（L2 收官：36 个受影响测试目标全部裁决）

| 测试目标 | ctest -N 匹配数 | 结果 | 处置 |
| --- | --- | --- | --- |
| test_cli_commands_json | 12 | pass 100% | — |
| test_cli_history_dispatch | 3 | pass 100% | — |
| test_contract_rulings_w1_geo | 6 | pass 100% | — |
| test_diagnostics_bundle_redaction | 9 | pass 100% | — |
| test_explain_step_panel | 16 | pass 100% | — |
| test_georef_dual_window_workbench | 7 | pass 100% | — |
| test_gui_wave8_short_help_dialog | 1 | pass 100% | — |
| test_i18n（6 用例，全量选择器；审查 #1 P1-3 后补齐） | 6 | pass 100% | R3-6（.ts 回归 canonical 流程；6/6 复跑输出见 R7 复核） |
| test_i18n_migrated_translations | 1 | pass 100% | — |
| test_io_product_registry | 11 | pass 100% | **fixed**（R3-3，产品侧一行） |
| test_m2_batch_b_dialogs | 19 | pass 100% | — |
| test_magic_wand_map_tool | 5 | pass 100% | — |
| test_mcp_http_network_posture | 11 | pass 100% | **fixed**（R3-4，探针还原） |
| test_output_crypto | 19 | pass 100% | — |
| test_processing_swarm_w4_44 | 11 | pass 100% | — |
| test_processing_swarm_w4_47 | 16 | pass 100% | **assertion-updated**（R3-5，needle 随 #3050 新符号） |
| test_processing_w2_r11 | 2 | pass 100% | — |
| test_product_import_dialog | 7 | pass 100% | — |
| test_r14_B_runtime_providers | 5 | pass 100% | — |
| test_r28_t04_import_batch | 7 | pass 100% | — |
| test_r33_t02_wire_admission | 9 | pass 100% | — |
| test_recovery_dialog | 9 | pass 100% | — |
| test_roi_spectrum_tool | 4 | pass 100% | — |
| test_run_history_cross_project | 8 | pass 100% | — |
| test_run_history_dialog | 4 | pass 100% | — |
| test_run_record | 9 | pass 100% | — |
| test_run_record_export | 13 | pass 100% | — |
| test_run_record_store | 11 | pass 100% | — |
| test_run_rerun | 4 | pass 100% | — |
| test_secondary_map_view_session | 6 | pass 100% | — |
| test_swarm_fix_app | 8 | pass 100% | — |
| test_teaching_lab_cockpit | 26 | pass 100% | — |
| test_theme_selector_parity | 4 | pass 100% | — |
| test_view_link | 16 | pass 100% | — |
| test_visual_analytics | 14 | pass 100% | — |
| **test_workspace_services** | 28 | **pass 100%** | **gate-4：keep-me 用例 "a failed document restore keeps the previous governed rows" Passed（0.25 s）** |

**汇总：0 baseline-red · 0 timeout · 2 fixed · 1 assertion-updated · 33 pass。**

Gate-4 偏差声明：字面选择器 `ctest -N -R 'test_workspace_services::'` 匹配 **0**——该既有家族注册时无 TEST_PREFIX（GOAL 的 `::` 约定仅约束"新增测试目标登记"）。等价证据命令 `ctest -N -R "failed document restore keeps the previous governed rows"` 匹配 1，定向运行 28/28 全绿且含该用例。


## R3 补充（pin-impact 契约目标，13 + 8 全部裁决）

主树 pin-impact 枚举（`check_source_pin_impact.py --diff <merge-base> --tests`，exit 0）：我的改动集（.ts / tests/CMakeLists.txt / product_registry.cpp / band_math_algorithm.cpp）钉住 38 个用例，其中 13 个二进制不在 133 闭包内 → 按检查器自身的补救命令补建（`cmake --build --target <13> sicnu_i18n` → exit 0，52 步）并逐个运行：

| 目标 | 匹配 | 结果 |
| --- | --- | --- |
| test_app_swarm_w4_21 | 111 | pass 100% |
| test_build_wiring_drift | 12 | pass 100% |
| test_buildci_swarm_w2b_09 | 4 | pass 100% |
| test_buildci_swarm_w2b_21 / _22 / _27 / _32 | 1/1/1/5 | pass 100% |
| test_buildci_swarm_w6b_55 | 10 | **assertion-updated → pass 100%**（needle 钉整行原文；184 标签纠偏按其自家 w6b_55 规则给该行追加了 LABELS SLOW） |
| test_buildcitests_swarm_w6b_17 | 2 | pass 100% |
| test_geospatial_swarm_w4_32 | 35 | pass 100% |
| test_mission_surface_parity | 8 | pass 100% |
| test_tests_swarm_w3_23 | 1 | pass 100% |
| test_w2_r6 | 19 | pass 100%（product_registry 修复未破坏 EN-18-F03 针） |

**L2 大结局：49 个测试目标全部裁决全绿（36 闭包内 + 13 pin 契约），处置 2 fixed + 2 assertion-updated + 45 pass，0 baseline-red，0 timeout。**


## Phase 5（认证，进行中）

| # | Claim | Command | Exit / Result |
| --- | --- | --- | --- |
| P5-1 | 存在性断言 1（skills 路径存在性） | goal-template「存在性断言」第 1 条，GOAL.md + 5 规范文件 | 无输出（通过） |
| P5-2 | 存在性断言 2（docs/review/planning 路径存在性） | 第 2 条命令 | 无输出（通过） |
| P5-3 | 133 目标终验构建 | `cmake --build --preset linux-dev --target <133> -- -j2` | exit 0（68 步 relink 后全绿） |
| P5-4 | rebase 状态 | `git fetch origin` + `git log HEAD..origin/master` | 空输出——origin/master 未动，当前 HEAD 即最终 rebase 态；开放 PR 仍 0 |


## R6 终表（L3 拦截实验：两条腿均达成）

**fail-leg**（临时工作树 `../exp-rs-gate-probe-572f5a5`，detached @ track HEAD；加入编不过的 `tests/test_gate_probe_broken.cpp` + `sicnu_add_test` 注册；**不传 --targets**；以下为脚本逐字行摘录，审查 #2 R2-10 后按原文重录）：

```
$ bash scripts/local-gate.sh --fast      # exit 1
[gate]   affected targets (derived): cli_history_export_fixture cli_history_fixture rs_processing_providers_qgis sicnu_geo_rs_cli surface_mcp_host test_cli_history_dispatch test_gate_probe_broken test_run_history_cross_project test_run_history_dialog test_run_record test_run_record_export test_run_record_store test_run_rerun test_theme_selector_parity
[gate] build: FAIL
[gate]     FAILED: [code=1] tests/CMakeFiles/test_gate_probe_broken.dir/test_gate_probe_broken.cpp.o
[gate]     ../../tests/test_gate_probe_broken.cpp:3:23: error: ‘this_function_does_not_exist’在此作用域中尚未声明
[gate] ctest: FAIL
[gate] configure PASS / build FAIL / ctest FAIL / node PASS / translations PASS / words PASS / github PASS
[gate] exit=1
```

**pass-leg**（移除断点目标 + 按 pin-impact 自身补救命令补建 13 个被钉目标与 sicnu_i18n 后，同一命令）：

```
$ bash scripts/local-gate.sh --fast      # exit 0
[gate]   matched 295 test(s)
[gate] configure PASS / build PASS / ctest PASS / node PASS / translations PASS / words PASS / github PASS
[gate] exit=0 (0 all passed / 1 failures / 2 usage)
```

（探针迭代 4 轮的失败链全部由门禁自身的补救契约解决：pin-impact NOT_BUILT 占位 → 按检查器列出的目标补建；i18n/W4-47 红 → 主树修复提交后快进探针——每条都在本 EVIDENCE 的前序小节有原始记录。）


| P5-5 | **主树权威门禁 `--fast`** | `bash scripts/local-gate.sh --fast` | **exit 0**；七步：configure PASS / build PASS（派生 = 12 消费者 ∪ 5 派生：rs_geospatial_raster_io rs_processing_providers_qgis test_buildci_swarm_w6b_55 test_mcp_http_network_posture test_processing_swarm_w4_47）/ ctest PASS（matched 295）/ node PASS / translations PASS / words PASS / github PASS |
| P5-6 | .github 零 diff | `git diff --name-only origin/master -- .github` | 空（gate github 步 PASS） |


**words 步口径说明（审查 #2 R2-09）**：`local-gate.sh` 的 words 步检查的是 `.planning/run-history-cross-project-and-bridge-sync-202612`（脚本硬编码的既有目录，本 track 不改其语义）。本 track 规划目录同命令过滤后命中 0（两处字面命中均位于检查命令自身行）。


## R7（Phase 6 复核轮：三份审查发现 → 逐条修复）

| # | 审查发现 | 处置 | 证据 |
| --- | --- | --- | --- |
| R7-1 | 审查 #3 P1-1：2 条登记（helper 转发 `sicnu_add_io_test(test_w2_r6 TIMEOUT 300)`、参数化循环 `sicnu_add_test(${_sicnu_w4_production_test} TIMEOUT 300)` ×23）落默认 FAST | **fixed**（`99860ca9e7`） | 两行补 `LABELS SLOW` |
| R7-2 | 自查续挖（同型）：`set_tests_properties(platform_tier_${NAME} … LABELS "FAST;tier=platform" TIMEOUT 600)` ×5 别名 | **fixed**（`a32c32865e`） | 改 `"SLOW;tier=platform"`（tier=platform lane 选取不受影响） |
| R7-3 | 标签最终审计（三形态合并）：行级显式 `TIMEOUT ≥ 300` 全扫 | `tests/CMakeLists.txt` 非注释行 252 处显式 TIMEOUT≥300 | **残留 0**（10 候选逐一核：9 处 LABELS 在前一行属窗口假阳性、1 处 platform_tier 已修）。累计纠偏 **187**（184 字面 + 2 helper/参数化 + 1 set_tests_properties 别名）。注：ctest 注册表 JSON 的生效值普查含默认注入的 300（D-2 已否决该口径，不作判据） |
| R7-4 | 审查 #1/#2 P1：`test_affected_targets` 注册行未提交 | **fixed**（`99860ca9e7`） | `git show HEAD:tests/CMakeLists.txt \| grep -c test_affected_targets` = 3 |
| R7-5 | 审查 #2 P1 R2-02：非 tests 存活未知源静默丢弃 | **fixed**（`7d395468ca`） | 存活无编译记录源 → fail-closed 列名 exit 1；已删源 → 跳过留痕；wrapper（sicnu_add_*test*）入 stem map；单测 16→**19 tests OK**（新增 3：存活 fail-closed / 删除跳过 / wrapper 映射） |
| R7-6 | 审查 #2 P2 R2-04：mcp 探针还原使 MSVC 编不过 | **fixed**（`7d395468ca`） | `#ifdef _WIN32` 双分支（POSIX 内核 socket / MSVC QTcpSocket 保留 #3050 意图）；Linux 重建后 **11/11 passed** |
| R7-7 | 审查 #3 P3-1/P2 R2-11e：usage 截断、stderr head -3 | **fixed**（`7d395468ca`） | `--help` 现含 Budget 段；head -10 |
| R7-8 | 审查 #1 P2-2：deps 块规则 Windows 盘符 | **fixed**（`7d395468ca`） | `^(.+): #deps \d+` + 空格反转义；新增单测（盘符块解析） |
| R7-9 | 审查 #1 P3-1：stem_map 函数定义伪条目 | **fixed**（`7d395468ca`） | 跳过 `function(`/`macro(` 定义；新增单测 |
| R7-10 | 审查 #1 P1-3：test_i18n 用例数 3→6 | **fixed** | 全量选择器 6 匹配，**6/6 passed**（含此前未跑的 audited modules / QT_TRANSLATE_NOOP / SicnuDialogHelp 三例） |
| R7-11 | 审查 #1 P1-1：BASELINE §7.7 过期（133→137；9 头文件行少列） | **fixed** | §7.7 于最终 HEAD 重生成：137 目标、157/157 文件、unresolved=0（mcp 双分支编辑后重新偏离基点、回到 --since 视图） |
| R7-12 | 审查 #1 P2-1 / #3 P2-2/P2-5：数字与分类不一致 | **fixed** | 49 目标终表：45 pass（含 test_i18n 经 .ts 修复转绿）/ 2 fixed / 2 assertion-updated；136→137 全部文档同步 |
| R7-13 | 审查 #2 R2-05/R2-06/R2-07/R2-08：PR_BODY 引用错配 | **fixed** | slots 行依据改 "UI and full-scene paths no longer keep whole rasters on the GUI thread."；mcp 行如实声明无正文依据；W4-47 行按 R1-processing-P3-146 进度计数史实改写；"Page 1 / 1" 注明仅注释命中 |
| R7-14 | 审查 #2 R2-10：R6 摘要压缩改写 | **fixed** | 摘要按脚本逐字行重录；DERIVATION_FAILED 完整输出见 R6-3 小节（/tmp/gate-cc-unreadable.log 原文摘录） |
| R7-15 | 审查 #2 R2-12：REVIEW_LOG.md 缺失 | **fixed** | 见 REVIEW_LOG.md（三份审查全文 + 处置表） |

**R7 最终复验（全部修复后）**：见「Phase 5 终验」小节。


## Phase 7（最终 rebase 与终态认证）

| # | Claim | Command | Exit / Result |
| --- | --- | --- | --- |
| P7-1 | origin/master 在收尾前前进 | `git fetch origin`；`git log 5dcd616996..origin/master` | 新合入 3 PR：#3054 autosave-background-write、#3055 raster-histogram-page-revival、#3056 deep-review-fixes（57 文件） |
| P7-2 | 最终 rebase | `git rebase origin/master`（27 提交） | 成功；冲突 2 处：`.gitignore`（双方 track 白名单块 → 保留两侧）、`resources/translations/sicnu_zh_CN.ts`（取上游 + lupdate 补 17 条 RsRasterHistogramWidget/后处理新串 + 填译；checker exit 0）；`tests/CMakeLists.txt` 自动合并成功 |
| P7-3 | rebase 后的上游同解 | `git diff origin/master HEAD -- src/processing/.../raster_calculator.cpp band_math_algorithm.cpp` | 空——**#3055 已独立合入同款 slots→bandSlots 重命名**；本分支该提交 rebase 后仅余 BASELINE 勘误 |
| P7-4 | rebase 后构建树需刷新 | `python3 scripts/dev/affected_targets.py --since 96a3e27ff^1 --build .build/linux-dev`（regen 前） | **exit 1**——R2-02 fail-closed 正确触发：新 master 的 `autosave_writer.cpp` 等新源不在旧 compile_commands → 列名拒绝（非静默） |
| P7-5 | rebase 后 regen | `cmake --preset linux-dev` | **REGEN_EXIT=0**；重派生 `--since 96a3e27ff^1` → **144 目标** exit 0（含新 master 改动；两新头文件走同名兜底并 stderr 列名） |
| P7-6 | 终态 144 目标构建 | `cmake --build --preset linux-dev --target <144> -- -j2 -k 0` | **BUILD_POSTREBASE_EXIT=0**（204 步增量，零错误） |
| P7-11 | 终态门禁 pass-1 | `bash scripts/local-gate.sh --fast` | **exit 1**——ctest 红于 `test_buildci_swarm_w2b_32::environment stamping is structural…`（#3055 晚注册；origin/master 自身即红 → OUT_OF_SCOPE P0，见该节） |
| P7-12 | out-of-scope 修复 | `tests/CMakeLists.txt` 注册块前移 + pin 复跑 | pin Passed；`test_raster_histogram_page` 注册语义不变 |
| P7-13 | **终态门禁 pass-2（权威）** | `bash scripts/local-gate.sh --fast` | **FINAL_GATE_EXIT=0**；七步全 PASS（configure/build（派生 16 = 12 消费者 ∪ rs_geospatial_raster_io test_buildci_swarm_w6b_55 test_mcp_http_network_posture test_processing_swarm_w4_47）/ ctest **matched 277** / node / translations / words / github） |
| P7-7 | 临时工作树清理 | `git worktree remove ../exp-rs-landing-base-96a3e27ff`；`git worktree remove ../exp-rs-gate-probe-572f5a5` | 两者 exit 0（未用 --force；base 先 `checkout -- .` 丢弃 bisect 补丁）；`git worktree list` 无残留 |
| P7-8 | 存在性断言终验 | goal-template 两条命令（rebase 后重跑） | 无输出（通过） |
| P7-9 | 工作树状态 | `git status --porcelain` | 空（干净） |
| P7-10 | .github 零 diff | `git diff --name-only origin/master -- .github` | 空 |


#
| P7-14 | rebase 后修复所涉测试目标全批复跑 | 22 族批跑（/tmp/postrebase-tests.txt + /tmp/postrebase-tests2.txt） | **全绿**：io_product_registry 11、mcp_http_network_posture 11、w4_47 16、w6b_55 10、test_i18n 6、i18n_migrated 1、workspace_services **28**（含 keep-me）、w2_r11 2、w2_r6 19、geospatial_w4_32 35、affected_targets 1、local_gate_semantics 1、app_w4_21 111、build_wiring_drift 12、buildci_w2b_09/21/22/27/32 4/1/1/1/5、buildcitests_w6b_17 2、mission_surface_parity 8、tests_w3_23 1——0 失败 0 空选择 |

## OUT_OF_SCOPE（范围外发现）

| 项 | 级别 | 事实 | 处置 |
| --- | --- | --- | --- |
| #3055 的 `test_raster_histogram_page` 注册在最终化器之后 | **P0 (out of scope)** | origin/master（579f062b28）自身红：`test_buildci_swarm_w2b_32::environment stamping is structural and the target-scan finaliser stays last`（注册 27211/27227 位于 qml sweep 27175 之后；#2361 族——晚注册逃逸 env 时间戳/QML 扫描） | 本 PR 最小修复：注册块原样前移至 sweeps 之前（`tests/CMakeLists.txt`）；pin 复跑 Passed；PR_BODY 顶部标注 + 重叠表 |
| #3055 独立合入同款 slots→bandSlots | 信息 | 与 #3050 无关的巧合同解；本 track 该提交 rebase 后仅余 BASELINE 勘误 | 记录于 PR_BODY「Rebase 注记」 |

## 轮次表（内循环回填）

| 轮 | 工作包 | 批次/目标 | 结果 | 退出码 | 下一步 |
| --- | --- | --- | --- | --- | --- |
| R0 | Phase 0 | 基线审计 | GOAL/BASELINE/PLAN/DECISIONS/EVIDENCE 落盘；configure 进行中 | — | configure 完成 → L1 目标推导 |


| P7-14 | rebase 后修复所涉测试目标全批复跑 | 22 族批跑（/tmp/postrebase-tests.txt + /tmp/postrebase-tests2.txt） | **全绿**：io_product_registry 11、mcp_http_network_posture 11、w4_47 16、w6b_55 10、test_i18n 6、i18n_migrated 1、workspace_services **28**（含 keep-me）、w2_r11 2、w2_r6 19、geospatial_w4_32 35、affected_targets 1、local_gate_semantics 1、app_w4_21 111、build_wiring_drift 12、buildci_w2b_09/21/22/27/32 4/1/1/1/5、buildcitests_w6b_17 2、mission_surface_parity 8、tests_w3_23 1——0 失败 0 空选择 |

## OUT_OF_SCOPE

（空 — 暂无范围外发现）

---

**Exit**：PR #3057 已创建（`https://github.com/WindWang2/exp-rs/pull/3057`），未合并；本 track 工作树保留至合并后清除。全程未读取任何 CI 运行结果或 PR 检查状态。
