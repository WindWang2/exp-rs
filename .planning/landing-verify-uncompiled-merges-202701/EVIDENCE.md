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
| R1-2 | 37 目标批构建启动 | `cmake --build --preset linux-dev --target <37> -- -j2 -k 0` | 运行中（/tmp/build-r1b.log；首条错误即修） |
| R1-3 | ccache 跨 worktree 不共享（环境事实） | `ccache -p`（base_dir 空）+ 20s hits delta | delta=0，全 miss；AGENTS.md 的共享预期在本 host 不成立（D-5） |
| R1-4 | 资源日志 | /tmp/reslog-r1.txt 每 60s | load 6.7–13.1（<24 阈值）、RSS 16–18%（<70% 阈值），-j2 未降级 |
| R1-5 | i18n 37 条翻译落地（L4 前半，提前完成） | lupdate（无 -no-obsolete）+ 37 条 zh_CN 填译 | checker **FRESHNESS GATE: PASS, exit 0**（unfinished=0, new=0）；diff = 167 插入 + 3 行 vanished 属性标注（译文文本逐字保留）；commit `7491ded9c5` |
| R1-6 | 门禁构建步自举（L3 主体，提前落地） | local-gate.sh 构建步改 DEFAULT_CONSUMERS ∪ 派生，fail-closed | 脚本缺席干跑 → build FAIL + 原因 + gate exit 1 |
| R1-7 | 门禁自测扩展（L3） | tests/test_local_gate_semantics.sh 新增 6a/6b/6c | **29 passed, 0 failed**（含 8 条新断言） |
| R1-8 | 基点工作树预建（D-8） | `git worktree add ../exp-rs-landing-base-96a3e27ff --detach bf9990b1` | 已建；configure exit 0，37 目标构建后台进行中 |
| R1-9 | affected_targets.py 落地（L3 主体） | `python3 -m unittest tests/test_affected_targets.py` | **12 tests OK, exit 0**（hermetic：临时 git 仓 + 假 ninja；补测 untracked 目录展开、deps 兜底显名、union 语义） |
| R1-10 | 真树冒烟（gate-6 路径） | `python3 scripts/dev/affected_targets.py --build .build/linux-dev --base origin/master` | 输出恰为 12 个 DEFAULT_CONSUMERS，stderr 空，exit 0，耗时 0.5 s |
| R1-11 | 拦截实验工作树预建 | `git worktree add ../exp-rs-gate-probe-572f5a5 --detach 572f5a5897`（分支双检出被 git 拒绝 → detached 方案，记 DECISIONS D-8 附注） | configure + 12 消费者闭包预构建后台进行中 |
| R1-12 | L3 脚本与单测提交 | commit `ebe40a106d`（含 D-9 形态） | 门禁壳 commit `572f5a5897` 此前已入 |

## 轮次表（内循环回填）

| 轮 | 工作包 | 批次/目标 | 结果 | 退出码 | 下一步 |
| --- | --- | --- | --- | --- | --- |
| R0 | Phase 0 | 基线审计 | GOAL/BASELINE/PLAN/DECISIONS/EVIDENCE 落盘；configure 进行中 | — | configure 完成 → L1 目标推导 |

## OUT_OF_SCOPE

（空 — 暂无范围外发现）
