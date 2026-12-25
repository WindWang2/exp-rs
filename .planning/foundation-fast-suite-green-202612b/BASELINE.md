# BASELINE — foundation-fast-suite-green-202612b

Baseline captured: 2026-12-25 · `origin/master` = `8de0c23f442541b1599363d40c254c8ed5978e65`（2026-12-22，自 12-22 未前进）

## Phase 0 事实（本机命令 + 输出）

| 断言 | 命令 | 结果 |
| --- | --- | --- |
| origin/master 未前进 | `git log --oneline 8de0c23f4..origin/master` | 空（0 新提交），与 GOAL 基线一致 |
| gh 登录态 | `gh auth status` | Logged in to github.com account WindWang2 (keyring)，exit 0 |
| 开放 PR 清单 | `gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName` | 8 条：#2863(master)、#2866(master)、#2867(master)、#2868(master)、#2871(master)、#2864(base `zcode/p0-batch-202612`)、#2869(base `zcode/p1-batch2-202612`)、#2870(base `zcode/p1-batch3-202612`)；后三条栈式 |
| 开放 PR 文件并集 | `gh pr view <n> --json files` × 8 → 并集 | **331 个文件**（#2863:56、#2864:15、#2866:33、#2867:53、#2868:45、#2869:34、#2870:98、#2871:60），其中 `tests/` 84、`src/` 182；公共文件仅 `tests/CMakeLists.txt`。**GOAL 记载 323/82 → 现为 331/84（PR 在 GOAL 快照后新增提交，差异记入 DECISIONS.md D-003）** |
| #2865 正文 | `gh issue view 2865` | platform7：`promoteClassification`/`promoteAnnotations` 4 用例 `REQUIRE(promoted.has_value())` false（疑 `requireDraftVersion` 拒绝）；SAR：declared sigma0 的 `SICNU_SAR_DOMAIN_ASSUMED` 读取为空，期望 `linear_power`（写路径 `rs_sar_terrain_flatten_operator.cpp:381` / `rs_sar_terrain_correction_operator.cpp:330`） |
| #2808 正文 | `gh issue view 2808` | **state: CLOSED**（修复随未合并的 PR #2863）；TE-11-F02 P1：`registerSection()` 的 destroyed lambda 访问已析构 `m_sections`；按 Autonomy default 2，#2863 合入前不改 `inspector_host.*` |
| #2861 / #2862 | `gh issue view` | 索引（P0 14 / P1 94 / P2 627 / P3 239）与 jsoncpp stackLimit 防御纵深跟进（P2，范围外） |
| 第六波本地分支 | `git log origin/master..zcode/foundation-fast-suite-green-202612` | **15 个未推送提交**（merge-base = `8de0c23f44` = 当前 origin/master），含 run_fast_suite.py、fixture 迁移、R5–R11c product-baseline 清偿；worktree 另有 38 文件未提交改动；远端无分支无 PR（与 GOAL 记载一致）→ 处置见 DECISIONS.md D-002 |
| worktree | `git worktree add ../exp-rs-foundation-fast-suite-green-202612b -b zcode/foundation-fast-suite-green-202612b origin/master` | exit 0，HEAD `8de0c23f44` |
| configure | `cmake --preset linux-dev -DFETCHCONTENT_SOURCE_DIR_PYBIND11=<main>/.build/linux-dev/_deps/pybind11-src -DFETCHCONTENT_SOURCE_DIR_CATCH2=<main>/.build/linux-dev/_deps/catch2-src` | **exit 0**（"Generating done (40.6s)"；离线 FetchContent 覆盖沿用第六波 D-005 经验，避免 github.com 克隆抖动） |
| 全量构建 | `cmake --build --preset linux-dev`（Ninja -j2，60 s 间隔资源采样 → `.build/build_resources.log`） | 结果回填于 EVIDENCE.md（构建进行中） |
| FAST 总数 | `ctest -N -LE "SLOW\|LONG_RUN\|tier=platform"` | 结果回填于 EVIDENCE.md（待构建完成） |
| #2865 定向复现 | `ctest -R 'test_platform7_library\|test_sar_radiometric_state' -j1` | 结果回填于 EVIDENCE.md（待构建完成） |

## #2743 全量快速套件基线（来源：`.planning/foundation-main-green-and-wave4-debt-202612/EVIDENCE.md` FAST_SUITE 节）

- 命令：`QT_QPA_PLATFORM=offscreen ctest -LE "SLOW|LONG_RUN|tier=platform" -j1 --timeout 120`，200 条一块共 65 块。
- 结果：**12813 total / 12461 passed / 352 failed / 35 skipped / 0 Not Run**，总 wall time 6331.69 s。
- 352 条分类（#2743 归因命名）：

| 类别 | 数量 | 一句话归因 |
| --- | ---: | --- |
| fixture-path（artifact-path） | 87 | 相对 `__FILE__` 使已提交的 `tests/data/test_infer_identity.onnx`、`py_worker_fake.py`、adversarial corpus 解析到 `.build/tests/data`（build 树） |
| source-root-env | 36 | `test_processing_swarm_w4_43/46` 等运行时 `getenv("SICNU_SOURCE_DIR")`，CTest workdir 下回退 `"."` 后 `in.good()` 失败 |
| python-env | 32 | 27 条 SRE 解释器错配（Python 3.12 vs 3.14）+ 5 条 Python packaging 解释器输出解析失败 |
| host/perf | 7 | GDAL 3.13 ballpark/SIGSEGV、RPC SHA 漂移、RSS 超预算（169.98 MiB > 64）、Qt layout 等 |
| host-ui | 5 | offscreen 字体/图标/预览渲染差异 |
| product-baseline | 185 | 未修改模块的契约漂移、崩溃或悬挂 |
| **合计** | **352** | — |

- #2743 逐条 chunk 日志（`/tmp/fast_suite_logs2/` 等）已不存在；其 EVIDENCE 留存逐条清单仅覆盖前 24 块（46 条 product-baseline）。**本机复跑（WP A 运行器首次运行）为本 track 逐条表的权威来源**（Autonomy default 1），差异记 EVIDENCE.md。

## #2865 失败断言原文（Phase 0 步骤 6，2026-12-25 09:14，构建树 = 接续树，产品码 == master）

`cd .build/linux-dev/tests && QT_QPA_PLATFORM=offscreen ./test_platform7_library` → exit 42：

```
../../tests/test_platform7_library.cpp:153: FAILED:
  REQUIRE( promoted.has_value() )
../../tests/test_platform7_library.cpp:240: FAILED:
  REQUIRE( promoted.has_value() )
../../tests/test_platform7_library.cpp:290: FAILED:
  REQUIRE( promoted.has_value() )
../../tests/test_platform7_library.cpp:355: FAILED:
  REQUIRE( promoted.has_value() )
test cases:  19 | 15 passed | 4 failed
assertions: 270 | 266 passed | 4 failed
```

`QT_QPA_PLATFORM=offscreen ./test_sar_radiometric_state` → exit 42：

```
../../tests/test_sar_radiometric_state.cpp:607: FAILED:
  REQUIRE( metaItem( declaredOut, "SICNU_SAR_DOMAIN_ASSUMED" ) == "linear_power" )
with expansion:
  "" == "linear_power"
test cases:  16 | 15 passed | 1 failed
assertions: 404 | 403 passed | 1 failed
```

归因（主代理与子代理 #1 独立定位一致）：
- platform7：产品契约正确。`src/dataset/annotation.cpp:150-188`（`validateAnnotation`）要求 ModelAssisted/Weak/Pseudo 注解的 `sourceDetail` 含非空 `generation_config`；master 的 `tests/test_platform7_library.cpp:105-119` `DraftFixture::source()` 只有 model_id/model_digest/threshold。`requireDraftVersion`（`sample_promotion.cpp:61-73`）无缺陷（4/19 的失败形态与"所有 draft 路径都会失败"不自洽）。测试文件归开放 PR #2869 → 修 fixture 这一步 `deferred-owned-by-#2869`；本 track 以 `tests/test_dataset_wave7_promotion.cpp` 从产品侧钉住契约。
- SAR：产品缺陷。`src/operators/rs/rs_sar_terrain_correction_operator.cpp:325-331` 把 `SICNU_SAR_DOMAIN_ASSUMED` 的写入嵌套在 `stateCheck == OkUndeclared` 分支内；declared-sigma0（无 domain）输入走 `Ok` 分支被跳过。`rs_sar_terrain_flatten_operator.cpp:374-381` 的写入在分支外（正确）。测试文件归开放 PR #2871（其补丁只在文件尾追加 #2761 用例，未触及本用例）→ 产品侧修复在本 track，回归用例 `tests/test_sar_wave7_domain_assumed.cpp`。

字面 gate 命令 `ctest -R 'test_platform7_library|test_sar_radiometric_state'` → `No tests were found!!!`（0 命中，见 D-012）。

## 第六波 track 的本机复跑参考表（2026-12-24，同宿主同基线 `8de0c23f44`）

- 第六波（`zcode/foundation-fast-suite-green-202612`，未推送）基线复跑：**12919 total / 12530 passed / 354 failed / 35 skipped / 0 not run**，总 wall 5433.5 s（65/65 块）。
- 总数差异 +106（vs #2743 的 12813）：#2743 计数产生于 `07758c42c` 时代，其后 master 合入 #2744 会话韧性等新测试目标。
- 失败差异 +2（354 vs 352）：12-23 新接入 NVIDIA GPU + #2744 后新增退出/契约漂移失败；fixture-path 实测 78（其中 2 条归因 python-env）、python-env 实测 29；3 条 host-ui（fontId）实证为 fixture-path。
- 其逐条 354 条分类表整体附于本文件末尾「354 条逐条参考表」，其 `.build/dispositions.json`（354 条、round/status/note/command 字段）为本 track 接续的清偿账目底册；本 track R1 复跑后以本机结果校正。

## 跳过条件登记表（Completion gate 5：以"历史失败"为条件的跳过数必须 = 0）

| 测试名 | 环境事实条件（如"无 GPU""无网络""非 Windows"） | 代码位置 |
| --- | --- | --- |
 | `test_r31_t02_core` · `R31-T02 core: ExternalProcess live Python GDAL/NumPy 4x3 GeoTIFF NDVI` | 两条解释器都实测探测失败：CTest 钉住的 `SICNU_PYTHON_EXECUTABLE` 跑 `-I -B -c "from osgeo import gdal; import numpy"` 非干净退出，且 `PATH` 上的宿主 `python3` 同一探测也失败 → 本机无任何带 GDAL Python 绑定的解释器（环境事实，非历史失败）。任一解释器可用则照常运行（宿主可用时改用宿主解释器）。随 cherry-pick `d698fd2c81` 进入（第六波 python-env 清偿） | `tests/test_r31_t02_core.cpp:650`（探测在同文件 `:635–649`） |
| — | **以"历史失败"为条件的跳过：0**（`git diff 8de0c23f44 HEAD -- tests cmake` 中新增的 `SKIP(`/`SUCCEED()`/`QSKIP` 仅上表 1 处，`grep -in "skip\|succeed()\|qskip"` 逐条核对，其余命中为 tile `tilesSkippedNoData` 计数与 bandRole `outcome == "skipped"` 断言，非跳过逻辑） | — |

## OWNED_BY_OPEN_PR（2026-12-25 实测，331 文件）

见文件末尾两表：`OWNED_BY_OPEN_PR.per-pr`（每 PR 文件数）与完整路径清单。

## 354 条逐条参考表（第六波 2026-12-24 本机复跑；本 track R1 复跑后校正处置列）

见文件末尾「354 条逐条参考表」。

### OWNED_BY_OPEN_PR 完整清单（按 PR）

| PR | base | 文件数 |
| --- | --- | ---: |
| #2863 | master | 56 |
| #2864 | zcode/p0-batch-202612 | 15 |
| #2866 | master | 33 |
| #2867 | master | 53 |
| #2868 | master | 45 |
| #2869 | zcode/p1-batch2-202612 | 34 |
| #2870 | zcode/p1-batch3-202612 | 98 |
| #2871 | master | 60 |


#### #2863 — OCR 深审 P0 全部 14 项 + P1 首批 17 项

- `src/agent/harness/jsonio.h`
- `src/agent/tools/geometric_tool.cpp`
- `src/analysis/classification/rs_roi_io.cpp`
- `src/app/data_project_serializer.cpp`
- `src/app/dialogs/data_doctor_dialog.cpp`
- `src/app/experiment_studio/experiment_studio_dock.cpp`
- `src/app/obia/rs_obia_operator_adapter.cpp`
- `src/app/session/autosave_store.cpp`
- `src/app/session/recovery_dialog.cpp`
- `src/app/shell/rs_job_panel.cpp`
- `src/app/shell/schema_form_builder.cpp`
- `src/app/vertextool/qgsvertextool.cpp`
- `src/app/workbench/inspector_host.cpp`
- `src/app/workbench/inspector_host.h`
- `src/cli/cli_commands.cpp`
- `src/cli/cli_project_ops.cpp`
- `src/geospatial/catalog/asset_query.cpp`
- `src/geospatial/doctor/env_doctor.cpp`
- `src/geospatial/fabric/catalog_service.cpp`
- `src/geospatial/fabric/mirror.cpp`
- `src/geospatial/io/finalize_manifest.cpp`
- `src/geospatial/io/stage_ledger.cpp`
- `src/geospatial/products/sensor_profile.cpp`
- `src/geospatial/stac/stac_mapper.cpp`
- `src/geospatial/util/atomic_fs.cpp`
- `src/operators/rs/rs_obia_common.cpp`
- `src/operators/rs/rs_recode_operator.cpp`
- `src/operators/rs/rs_spectral_detection_operators.cpp`
- `src/operators/rs/rs_temporal_extract_regions_operator.cpp`
- `src/operators/rs/rs_temporal_extract_series_operator.cpp`
- `src/operators/rs/rs_temporal_region_features_operator.cpp`
- `src/operators/rs/rs_terrain_landform_operator.cpp`
- `src/operators/rs/rs_terrain_solar_operator.cpp`
- `src/operators/rs/rs_topographic_correction_operator.cpp`
- `src/operators/runtime/provenance_verify.cpp`
- `src/operators/runtime/python_environment.cpp`
- `src/plugins/framework/plugin_agent_tool_provider.cpp`
- `src/processing/algorithms/registration/multimodal_matcher.cpp`
- `src/processing/algorithms/temporal/temporal_collection.cpp`
- `src/processing/algorithms/temporal/temporal_region_table.cpp`
- `src/processing/algorithms/temporal/temporal_workspace.cpp`
- `src/processing/algorithms/terrain_landform.cpp`
- `src/processing/features/feature_cube.cpp`
- `src/processing/framework/run_record_store.cpp`
- `src/processing/providers/generic_cli/provider.cpp`
- `src/providers/wms/qgswmscapabilities.cpp`
- `tests/test_autosave_store.cpp`
- `tests/test_env_doctor.cpp`
- `tests/test_generic_cli_manifest.cpp`
- `tests/test_model_manifest7.cpp`
- `tests/test_notification_store.cpp`
- `tests/test_r27_t04_project_downgrade.cpp`
- `tests/test_roi_io.cpp`
- `tests/test_temporal_algorithms.cpp`
- `tests/test_terrain_foundation5.cpp`
- `tests/test_topographic_correction.cpp`

#### #2864 — P1 批次 2 — 数据丢失事务化 + SSRF/凭据脱敏

- `src/analysis/classification/rs_classifier_labels_sidecar.h`
- `src/analysis/classification/rs_classifier_mlp.cpp`
- `src/analysis/classification/rs_classifier_normalbayes.cpp`
- `src/analysis/classification/rs_classifier_random_forest.cpp`
- `src/app/display/network_probe.cpp`
- `src/data/governance/repro_bundle.cpp`
- `src/geospatial/cog/cog_batch.cpp`
- `src/geospatial/cog/cog_remote.cpp`
- `src/geospatial/remote/offline_gate.cpp`
- `src/geospatial/remote/offline_gate.h`
- `src/study/bridge/CMakeLists.txt`
- `src/study/bridge/study_execution_plane.cpp`
- `tests/test_network_probe.cpp`
- `tests/test_stac_cog_batch.cpp`
- `tests/test_workspace_services.cpp`

#### #2866 — 网络边界与凭据收口

- `.planning/security-network-and-credentials-202612/BASELINE.md`
- `.planning/security-network-and-credentials-202612/DECISIONS.md`
- `.planning/security-network-and-credentials-202612/EVIDENCE.md`
- `.planning/security-network-and-credentials-202612/GOAL.md`
- `.planning/security-network-and-credentials-202612/PLAN.md`
- `.planning/security-network-and-credentials-202612/PR_BODY.md`
- `.planning/security-network-and-credentials-202612/REVIEW_LOG.md`
- `docs/security/network-boundaries.md`
- `src/agent_ops/operations_coordinator.cpp`
- `src/app/display/remote_map_capabilities_parser.cpp`
- `src/data/governance/repro_bundle.cpp`
- `src/data/governance/workspace_service.cpp`
- `src/data/providers/gdal_raster_source_provider.cpp`
- `src/geospatial/CMakeLists.txt`
- `src/geospatial/probe/probe.cpp`
- `src/geospatial/remote/http_fetch.cpp`
- `src/geospatial/util/url_redaction.cpp`
- `src/geospatial/util/url_redaction.h`
- `src/providers/wms/qgswmscapabilities.cpp`
- `src/providers/wms/qgswmscapabilities.h`
- `src/providers/wms/qgswmsprovider.cpp`
- `tests/CMakeLists.txt`
- `tests/test_agent_ops_ocr_p1_2760.cpp`
- `tests/test_data_providers_ocr_p1_2790.cpp`
- `tests/test_data_providers_ocr_p1_2791.cpp`
- `tests/test_geospatial_probe_ocr_p1_2776.cpp`
- `tests/test_governance_ocr_p1_2849.cpp`
- `tests/test_io_remote_ocr_p1_2778.cpp`
- `tests/test_remote_map_parser_ocr_p1_2846.cpp`
- `tests/test_wms_capabilities_ocr_p1_2779.cpp`
- `tests/test_wms_provider_ocr_p1_2780.cpp`
- `tests/test_wms_provider_ocr_p1_2781.cpp`
- `tests/test_wms_redirect_ocr_p1_2844.cpp`

#### #2867 — 测试可移植层与 Windows 构建解锁

- `.planning/foundation-test-portability-and-provenance-202612/BASELINE.md`
- `.planning/foundation-test-portability-and-provenance-202612/DECISIONS.md`
- `.planning/foundation-test-portability-and-provenance-202612/EVIDENCE.md`
- `.planning/foundation-test-portability-and-provenance-202612/GOAL.md`
- `.planning/foundation-test-portability-and-provenance-202612/PLAN.md`
- `.planning/foundation-test-portability-and-provenance-202612/PR_BODY.md`
- `.planning/foundation-test-portability-and-provenance-202612/REVIEW_LOG.md`
- `docs/adr/0213-run-history-record.md`
- `docs/agent/tool-contracts.md`
- `pi/knowledge/spatial-algorithm-guide.md`
- `scripts/dev/scan_posix_in_tests.py`
- `scripts/verification_ladder.py`
- `src/agent/mcp_server.cpp`
- `src/cli/outputs_commands.cpp`
- `src/cli/rs_pipeline_runner.cpp`
- `src/processing/framework/output_export.cpp`
- `src/processing/framework/output_export.h`
- `src/processing/framework/task_center.cpp`
- `src/workflow/workflow_run_coordinator.cpp`
- `src/workflow/workflow_run_coordinator.h`
- `src/workflow/workflow_types.h`
- `tests/CMakeLists.txt`
- `tests/cli_data_doctor.py`
- `tests/support/sicnu_test_portability.h`
- `tests/test_agent_ocr_p1_mcp_persist.cpp`
- `tests/test_buildci_ocr_p1_2795.cpp`
- `tests/test_challenger_m2_1_harness.cpp`
- `tests/test_chunk_resume_11.cpp`
- `tests/test_core_failure_injection_r4.cpp`
- `tests/test_crash_record.cpp`
- `tests/test_dem_z_offset.cpp`
- `tests/test_output_export_ocr_p1_2834.cpp`
- `tests/test_processing_ocr_p1_surface.cpp`
- `tests/test_provider_http.cpp`
- `tests/test_r18_e_batch_cli.cpp`
- `tests/test_r18_e_completion_ledger.cpp`
- `tests/test_r18_e_golden_loop.cpp`
- `tests/test_r18_e_teaching_state.cpp`
- `tests/test_r27_t04_export_atomic.cpp`
- `tests/test_r29_t02_published_claim.cpp`
- `tests/test_r31_t01_model_identity.cpp`
- `tests/test_r32_t05_ops_sdk.cpp`
- `tests/test_r35_t04_resume_store.cpp`
- `tests/test_recent_projects.cpp`
- `tests/test_recovery_dialog.cpp`
- `tests/test_run_record_store.cpp`
- `tests/test_safe_mode.cpp`
- `tests/test_spatial_notifications_tool.cpp`
- `tests/test_stac_cog_batch.cpp`
- `tests/test_stac_cog_validation.cpp`
- `tests/test_stac_object_details_dialog.cpp`
- `tests/test_start_page_dialog.cpp`
- `tests/test_support_portability.cpp`

#### #2868 — pi SDK 1.10.0 → 1.11.0

- `.planning/pi-sdk-1-11-and-probe-readiness-202612/BASELINE.md`
- `.planning/pi-sdk-1-11-and-probe-readiness-202612/DECISIONS.md`
- `.planning/pi-sdk-1-11-and-probe-readiness-202612/EVIDENCE.md`
- `.planning/pi-sdk-1-11-and-probe-readiness-202612/GOAL.md`
- `.planning/pi-sdk-1-11-and-probe-readiness-202612/PLAN.md`
- `.planning/pi-sdk-1-11-and-probe-readiness-202612/PR_BODY.md`
- `.planning/pi-sdk-1-11-and-probe-readiness-202612/REVIEW_LOG.md`
- `cmake/PiRecipe.cmake`
- `docs/development/pi-product-agent/implementation-ledger.md`
- `docs/development/pi-product-agent/model-validation.md`
- `docs/development/pi-product-agent/windows-packaging.md`
- `docs/research/2026-12-23-pi-1-11-upstream.md`
- `pi/product-runtime/README.md`
- `pi/product-runtime/test/breaking-changes-1-8.test.mjs`
- `pi/product-runtime/test/checkpoint-migrate.test.mjs`
- `pi/product-runtime/test/checkpoint-protocol.test.mjs`
- `pi/product-runtime/test/checkpoint-redaction.test.mjs`
- `pi/product-runtime/test/model-runtime-lifecycle-fixture.mjs`
- `pi/product-runtime/test/model-runtime-lifecycle.test.mjs`
- `pi/product-runtime/test/protocol.test.mjs`
- `pi/product-runtime/version.mjs`
- `scripts/pi_p5_release_probe.ps1`
- `scripts/prepare_pi_runtime.py`
- `src/agent/runtime/conversation_checkpoint_store.cpp`
- `src/agent/runtime/native_conversation_runtime.cpp`
- `src/agent/runtime/native_conversation_runtime.h`
- `src/agent/runtime/pi_conversation_runtime.cpp`
- `src/agent/runtime/pi_process.cpp`
- `tests/CMakeLists.txt`
- `tests/test_conversation_checkpoint_store.cpp`
- `tests/test_conversation_fork_export.cpp`
- `tests/test_conversation_list.cpp`
- `tests/test_native_conversation_runtime_limits.cpp`
- `tests/test_pi_conversation_runtime.cpp`
- `tests/test_pi_p5_probe_schema.cpp`
- `tests/test_pi_process.cpp`
- `tests/test_pi_runtime_packaging.py`
- `tests/test_r31_t02_gui.cpp`
- `vendor/pi/package-lock.json`
- `vendor/pi/package.json`
- `vendor/pi/patches/0001-model-runtime-auth-context.dist.patch`
- `vendor/pi/patches/0001-model-runtime-auth-context.source.patch`
- `vendor/pi/patches/manifest.json`
- `vendor/pi/pi-1.10.0-runtime.lock.json`
- `vendor/pi/pi-1.11.0-runtime.lock.json`

#### #2869 — P1 批次 3：engine 数值/契约/数据丢失簇

- `src/agent/data_platform_tools.cpp`
- `src/analysis/classification/rs_classification_pipeline.cpp`
- `src/analysis/classification/rs_classifier_svm.cpp`
- `src/app/dialogs/plugin_manager_dialog.cpp`
- `src/app/main_window.cpp`
- `src/dataset/dataset_store.h`
- `src/dataset/dataset_store_samples.cpp`
- `src/experiment/benchmark_runner.cpp`
- `src/experiment/benchmark_runner.h`
- `src/experiment/debugger/first_divergence.cpp`
- `src/geospatial/catalog/asset_query.cpp`
- `src/geospatial/catalog/asset_query.h`
- `src/geospatial/fabric/catalog_service.cpp`
- `src/geospatial/probe/probe.cpp`
- `src/operators/otb/otb_operator_base.cpp`
- `src/operators/rs/rs_continuum_removal_operator.cpp`
- `src/operators/rs/rs_feature_normalize_operator.cpp`
- `src/operators/rs/rs_feature_stack_operator.cpp`
- `src/operators/rs/rs_obia_features_operator.cpp`
- `src/operators/rs/rs_sar_speckle_operator.cpp`
- `src/operators/rs/rs_spectral_unmixing_operator.cpp`
- `src/processing/algorithms/sar/sar_speckle.cpp`
- `src/processing/algorithms/satellite_products.cpp`
- `src/processing/providers/qgis_algorithms/algorithms/native/native_clip_raster.h`
- `src/processing/providers/qgis_algorithms/algorithms/raster/raster_resample.cpp`
- `src/providers/wms/qgswmsprovider.cpp`
- `src/sdk/exprs/plugin_registry.cpp`
- `src/sdk/exprs/plugin_registry.h`
- `src/sdk/exprs/workflow_builder.cpp`
- `src/sdk/exprs/workflow_builder.h`
- `tests/test_data_swarm_w4_28.cpp`
- `tests/test_experiment_benchmark_r4.cpp`
- `tests/test_experiment_debugger.cpp`
- `tests/test_platform7_library.cpp`

#### #2870 — P1 批次 4 首批

- `.github/workflows/ci.yml`
- `.github/workflows/platform-tests-optin.yml`
- `docs/headless/README.md`
- `docs/plugins/permissions.md`
- `docs/python/agent-execution.md`
- `docs/repo-layout.md`
- `scripts/build_offline_bundle.cmd`
- `scripts/report_bundle_dependencies.py`
- `scripts/verification_ladder.py`
- `src/agent/agent_copilot_dock_widget.cpp`
- `src/agent/cartography/quality.cpp`
- `src/agent/harness/curriculum_catalog.cpp`
- `src/agent/harness/harness_verification.cpp`
- `src/agent/harness/jsonio.h`
- `src/agent/mcp_resources.cpp`
- `src/agent/mcp_server.cpp`
- `src/agent/runtime/native_conversation_runtime.cpp`
- `src/agent/runtime/native_conversation_runtime.h`
- `src/agent/runtime/pi_process.cpp`
- `src/agent/spatial_tools/governance_tools.cpp`
- `src/agent/spatial_tools/notifications_tool.cpp`
- `src/agent_ops/autonomy_ops_gate.cpp`
- `src/agent_ops/autonomy_ops_gate.h`
- `src/agent_ops/operations_coordinator.cpp`
- `src/agent_ops/operations_coordinator.h`
- `src/agent_ops/recovery_bridge.cpp`
- `src/agent_ops/recovery_bridge.h`
- `src/analysis/classification/rs_classification_pipeline.cpp`
- `src/analysis/classification/rs_classification_project.cpp`
- `src/analysis/classification/rs_feature_scaler.cpp`
- `src/analysis/segmentation/rs_otb_segmenter.cpp`
- `src/analysis/segmentation/rs_simple_segmenter.cpp`
- `src/app/diagnostics_bundle.cpp`
- `src/app/dialogs/notification_center_dialog.cpp`
- `src/app/display/network_probe.cpp`
- `src/app/main.cpp`
- `src/app/obia/rs_obia_main_window.cpp`
- `src/app/obia/rs_obia_main_window.h`
- `src/app/session/autosave_store.cpp`
- `src/app/session/crash_record.cpp`
- `src/app/session/recent_projects.cpp`
- `src/app/session/safe_mode.cpp`
- `src/app/widgets/spectral_profile_widget.cpp`
- `src/app/widgets/spectral_profile_widget.h`
- `src/cli/cli_batch_runner.cpp`
- `src/cli/data_doctor_commands.cpp`
- `src/cli/outputs_commands.cpp`
- `src/core/auth/qgsauthorizationsettings.cpp`
- `src/core/auth/qgsauthorizationsettings.h`
- `src/core/pointcloud/qgseptdecoder.cpp`
- `src/core/pointcloud/qgseptdecoder.h`
- `src/core/pointcloud/qgseptpointcloudindex.cpp`
- `src/core/qgstiledownloadmanager.cpp`
- `src/core/sicnu_url_redaction.h`
- `src/core/tiledscene/qgsgltfutils.cpp`
- `src/core/tiledscene/qgstiledscenelayerrenderer.cpp`
- `src/data/CMakeLists.txt`
- `src/data/execution_identity_bridge.cpp`
- `src/data/governance/governance_store.cpp`
- `src/data/governance/secret_locator_store.cpp`
- `src/data/governance/secret_locator_store.h`
- `src/data/governance/workspace_service.cpp`
- `src/data/providers/gdal_raster_source_provider.cpp`
- `src/data/providers/remote_source_cache.cpp`
- `src/data/workspace_catalog.cpp`
- `src/dataset/dataset_store.cpp`
- `src/dataset/split.cpp`
- `src/experiment/experiment_store.cpp`
- `src/experiment/reproduction_bundle.cpp`
- `src/experiment/reproduction_bundle_import.cpp`
- `src/faultlab/util/canonical_json.cpp`
- `src/geospatial/catalog/asset_query.cpp`
- `src/geospatial/cog/cog_batch.cpp`
- `src/geospatial/doctor/data_doctor_batch.cpp`
- `src/geospatial/fabric/mirror.cpp`
- `src/geospatial/products/cn_product_metadata.cpp`
- `src/geospatial/products/product_adapters.cpp`
- `src/geospatial/remote/http_fetch.cpp`
- `src/geospatial/remote/range_cache.cpp`
- `src/geospatial/remote/range_cache_disk.cpp`
- `src/geospatial/remote/range_cache_disk.h`
- `src/geospatial/stac/stac_client.cpp`
- `src/geospatial/stac/stac_mapper.cpp`
- `src/geospatial/stac/stac_mapper.h`
- `src/gui/antigravity_codeeditor_stubs.cpp`
- `src/gui/symbology/qgssvgselectorwidget.cpp`
- `src/gui/vector/qgsattributesformmodel.cpp`
- `src/operators/framework/rs_operation_logger.cpp`
- `src/operators/rs/rs_continuum_removal_operator.cpp`
- `src/operators/rs/rs_feature_select_operator.cpp`
- `src/operators/rs/rs_mnf_operator.cpp`
- `src/operators/rs/rs_recode_operator.cpp`
- `src/operators/rs/rs_spectral_resample_operator.cpp`
- `src/operators/rs/rs_temporal_extract_regions_operator.cpp`
- `src/operators/rs/rs_zonal_stats_operator.cpp`
- `src/operators/runtime/python_worker_provider.cpp`
- `src/plugins/framework/plugin_ui_schema_host.cpp`
- `src/plugins/host/plugin_host_process_runtime.cpp`

#### #2871 — OCR 深审未认领 P1 — 输出事务化/输入信任/生命周期

- `.planning/security-output-transactions-and-contracts-202612/BASELINE.md`
- `.planning/security-output-transactions-and-contracts-202612/DECISIONS.md`
- `.planning/security-output-transactions-and-contracts-202612/EVIDENCE.md`
- `.planning/security-output-transactions-and-contracts-202612/GOAL.md`
- `.planning/security-output-transactions-and-contracts-202612/PLAN.md`
- `.planning/security-output-transactions-and-contracts-202612/PR_BODY.md`
- `.planning/security-output-transactions-and-contracts-202612/REVIEW_LOG.md`
- `scripts/report_bundle_dependencies.py`
- `src/agent/data_platform_tools.cpp`
- `src/app/dialogs/plugin_manager_dialog.cpp`
- `src/app/main_window.cpp`
- `src/app/obia/rs_obia_main_window.cpp`
- `src/app/obia/rs_obia_main_window.h`
- `src/dataset/dataset_store.h`
- `src/dataset/dataset_store_samples.cpp`
- `src/experiment/benchmark_runner.cpp`
- `src/experiment/benchmark_runner.h`
- `src/experiment/debugger/first_divergence.cpp`
- `src/geospatial/products/cn_product_metadata.cpp`
- `src/geospatial/util/atomic_fs.cpp`
- `src/operators/otb/otb_operator_base.cpp`
- `src/operators/otb/otb_operator_base.h`
- `src/operators/rs/rs_continuum_removal_operator.cpp`
- `src/operators/rs/rs_feature_normalize_operator.cpp`
- `src/operators/rs/rs_feature_stack_operator.cpp`
- `src/operators/rs/rs_modis_georeference_operator.cpp`
- `src/operators/rs/rs_obia_features_operator.cpp`
- `src/operators/rs/rs_recode_operator.cpp`
- `src/operators/rs/rs_spectral_unmixing_operator.cpp`
- `src/plugins/host/plugin_host_process_runtime.cpp`
- `src/plugins/host/plugin_host_session.cpp`
- `src/processing/algorithms/sar/sar_speckle.cpp`
- `src/processing/algorithms/satellite_products.cpp`
- `src/processing/features/feature_cube.cpp`
- `src/processing/features/feature_cube.h`
- `src/processing/providers/qgis_algorithms/algorithms/native/native_clip_raster.h`
- `src/processing/providers/qgis_algorithms/algorithms/raster/raster_resample.cpp`
- `src/sdk/exprs/plugin_registry.cpp`
- `src/sdk/exprs/plugin_registry.h`
- `src/sdk/exprs/workflow_builder.cpp`
- `src/sdk/exprs/workflow_builder.h`
- `tests/CMakeLists.txt`
- `tests/test_cn_products.cpp`
- `tests/test_data_swarm_w1_15.cpp`
- `tests/test_experiment_benchmark_r4.cpp`
- `tests/test_experiment_debugger.cpp`
- `tests/test_exprs_plugin_loader.cpp`
- `tests/test_exprs_workflow_schema.cpp`
- `tests/test_known_answer_corpus_r4.cpp`
- `tests/test_obia_main_window.cpp`
- `tests/test_obia_operators.cpp`
- `tests/test_operators_swarm_w4_36.cpp`
- `tests/test_otb_operators.cpp`
- `tests/test_plugin_host_process.cpp`
- `tests/test_rs_operators.cpp`
- `tests/test_sar_radiometric_state.cpp`
- `tests/test_satellite_products.cpp`
- `tests/test_scripts_ocr_p1_2796.cpp`
- `tests/test_spectral_unmixing.cpp`
- `tests/test_swarm_fix_processing.cpp`

### 并集列表（331，排序去重）

- `.github/workflows/ci.yml`
- `.github/workflows/platform-tests-optin.yml`
- `.planning/foundation-test-portability-and-provenance-202612/BASELINE.md`
- `.planning/foundation-test-portability-and-provenance-202612/DECISIONS.md`
- `.planning/foundation-test-portability-and-provenance-202612/EVIDENCE.md`
- `.planning/foundation-test-portability-and-provenance-202612/GOAL.md`
- `.planning/foundation-test-portability-and-provenance-202612/PLAN.md`
- `.planning/foundation-test-portability-and-provenance-202612/PR_BODY.md`
- `.planning/foundation-test-portability-and-provenance-202612/REVIEW_LOG.md`
- `.planning/pi-sdk-1-11-and-probe-readiness-202612/BASELINE.md`
- `.planning/pi-sdk-1-11-and-probe-readiness-202612/DECISIONS.md`
- `.planning/pi-sdk-1-11-and-probe-readiness-202612/EVIDENCE.md`
- `.planning/pi-sdk-1-11-and-probe-readiness-202612/GOAL.md`
- `.planning/pi-sdk-1-11-and-probe-readiness-202612/PLAN.md`
- `.planning/pi-sdk-1-11-and-probe-readiness-202612/PR_BODY.md`
- `.planning/pi-sdk-1-11-and-probe-readiness-202612/REVIEW_LOG.md`
- `.planning/security-network-and-credentials-202612/BASELINE.md`
- `.planning/security-network-and-credentials-202612/DECISIONS.md`
- `.planning/security-network-and-credentials-202612/EVIDENCE.md`
- `.planning/security-network-and-credentials-202612/GOAL.md`
- `.planning/security-network-and-credentials-202612/PLAN.md`
- `.planning/security-network-and-credentials-202612/PR_BODY.md`
- `.planning/security-network-and-credentials-202612/REVIEW_LOG.md`
- `.planning/security-output-transactions-and-contracts-202612/BASELINE.md`
- `.planning/security-output-transactions-and-contracts-202612/DECISIONS.md`
- `.planning/security-output-transactions-and-contracts-202612/EVIDENCE.md`
- `.planning/security-output-transactions-and-contracts-202612/GOAL.md`
- `.planning/security-output-transactions-and-contracts-202612/PLAN.md`
- `.planning/security-output-transactions-and-contracts-202612/PR_BODY.md`
- `.planning/security-output-transactions-and-contracts-202612/REVIEW_LOG.md`
- `cmake/PiRecipe.cmake`
- `docs/adr/0213-run-history-record.md`
- `docs/agent/tool-contracts.md`
- `docs/development/pi-product-agent/implementation-ledger.md`
- `docs/development/pi-product-agent/model-validation.md`
- `docs/development/pi-product-agent/windows-packaging.md`
- `docs/headless/README.md`
- `docs/plugins/permissions.md`
- `docs/python/agent-execution.md`
- `docs/repo-layout.md`
- `docs/research/2026-12-23-pi-1-11-upstream.md`
- `docs/security/network-boundaries.md`
- `pi/knowledge/spatial-algorithm-guide.md`
- `pi/product-runtime/README.md`
- `pi/product-runtime/test/breaking-changes-1-8.test.mjs`
- `pi/product-runtime/test/checkpoint-migrate.test.mjs`
- `pi/product-runtime/test/checkpoint-protocol.test.mjs`
- `pi/product-runtime/test/checkpoint-redaction.test.mjs`
- `pi/product-runtime/test/model-runtime-lifecycle-fixture.mjs`
- `pi/product-runtime/test/model-runtime-lifecycle.test.mjs`
- `pi/product-runtime/test/protocol.test.mjs`
- `pi/product-runtime/version.mjs`
- `scripts/build_offline_bundle.cmd`
- `scripts/dev/scan_posix_in_tests.py`
- `scripts/pi_p5_release_probe.ps1`
- `scripts/prepare_pi_runtime.py`
- `scripts/report_bundle_dependencies.py`
- `scripts/verification_ladder.py`
- `src/agent/agent_copilot_dock_widget.cpp`
- `src/agent/cartography/quality.cpp`
- `src/agent/data_platform_tools.cpp`
- `src/agent/harness/curriculum_catalog.cpp`
- `src/agent/harness/harness_verification.cpp`
- `src/agent/harness/jsonio.h`
- `src/agent/mcp_resources.cpp`
- `src/agent/mcp_server.cpp`
- `src/agent/runtime/conversation_checkpoint_store.cpp`
- `src/agent/runtime/native_conversation_runtime.cpp`
- `src/agent/runtime/native_conversation_runtime.h`
- `src/agent/runtime/pi_conversation_runtime.cpp`
- `src/agent/runtime/pi_process.cpp`
- `src/agent/spatial_tools/governance_tools.cpp`
- `src/agent/spatial_tools/notifications_tool.cpp`
- `src/agent/tools/geometric_tool.cpp`
- `src/agent_ops/autonomy_ops_gate.cpp`
- `src/agent_ops/autonomy_ops_gate.h`
- `src/agent_ops/operations_coordinator.cpp`
- `src/agent_ops/operations_coordinator.h`
- `src/agent_ops/recovery_bridge.cpp`
- `src/agent_ops/recovery_bridge.h`
- `src/analysis/classification/rs_classification_pipeline.cpp`
- `src/analysis/classification/rs_classification_project.cpp`
- `src/analysis/classification/rs_classifier_labels_sidecar.h`
- `src/analysis/classification/rs_classifier_mlp.cpp`
- `src/analysis/classification/rs_classifier_normalbayes.cpp`
- `src/analysis/classification/rs_classifier_random_forest.cpp`
- `src/analysis/classification/rs_classifier_svm.cpp`
- `src/analysis/classification/rs_feature_scaler.cpp`
- `src/analysis/classification/rs_roi_io.cpp`
- `src/analysis/segmentation/rs_otb_segmenter.cpp`
- `src/analysis/segmentation/rs_simple_segmenter.cpp`
- `src/app/data_project_serializer.cpp`
- `src/app/diagnostics_bundle.cpp`
- `src/app/dialogs/data_doctor_dialog.cpp`
- `src/app/dialogs/notification_center_dialog.cpp`
- `src/app/dialogs/plugin_manager_dialog.cpp`
- `src/app/display/network_probe.cpp`
- `src/app/display/remote_map_capabilities_parser.cpp`
- `src/app/experiment_studio/experiment_studio_dock.cpp`
- `src/app/main.cpp`
- `src/app/main_window.cpp`
- `src/app/obia/rs_obia_main_window.cpp`
- `src/app/obia/rs_obia_main_window.h`
- `src/app/obia/rs_obia_operator_adapter.cpp`
- `src/app/session/autosave_store.cpp`
- `src/app/session/crash_record.cpp`
- `src/app/session/recent_projects.cpp`
- `src/app/session/recovery_dialog.cpp`
- `src/app/session/safe_mode.cpp`
- `src/app/shell/rs_job_panel.cpp`
- `src/app/shell/schema_form_builder.cpp`
- `src/app/vertextool/qgsvertextool.cpp`
- `src/app/widgets/spectral_profile_widget.cpp`
- `src/app/widgets/spectral_profile_widget.h`
- `src/app/workbench/inspector_host.cpp`
- `src/app/workbench/inspector_host.h`
- `src/cli/cli_batch_runner.cpp`
- `src/cli/cli_commands.cpp`
- `src/cli/cli_project_ops.cpp`
- `src/cli/data_doctor_commands.cpp`
- `src/cli/outputs_commands.cpp`
- `src/cli/rs_pipeline_runner.cpp`
- `src/core/auth/qgsauthorizationsettings.cpp`
- `src/core/auth/qgsauthorizationsettings.h`
- `src/core/pointcloud/qgseptdecoder.cpp`
- `src/core/pointcloud/qgseptdecoder.h`
- `src/core/pointcloud/qgseptpointcloudindex.cpp`
- `src/core/qgstiledownloadmanager.cpp`
- `src/core/sicnu_url_redaction.h`
- `src/core/tiledscene/qgsgltfutils.cpp`
- `src/core/tiledscene/qgstiledscenelayerrenderer.cpp`
- `src/data/CMakeLists.txt`
- `src/data/execution_identity_bridge.cpp`
- `src/data/governance/governance_store.cpp`
- `src/data/governance/repro_bundle.cpp`
- `src/data/governance/secret_locator_store.cpp`
- `src/data/governance/secret_locator_store.h`
- `src/data/governance/workspace_service.cpp`
- `src/data/providers/gdal_raster_source_provider.cpp`
- `src/data/providers/remote_source_cache.cpp`
- `src/data/workspace_catalog.cpp`
- `src/dataset/dataset_store.cpp`
- `src/dataset/dataset_store.h`
- `src/dataset/dataset_store_samples.cpp`
- `src/dataset/split.cpp`
- `src/experiment/benchmark_runner.cpp`
- `src/experiment/benchmark_runner.h`
- `src/experiment/debugger/first_divergence.cpp`
- `src/experiment/experiment_store.cpp`
- `src/experiment/reproduction_bundle.cpp`
- `src/experiment/reproduction_bundle_import.cpp`
- `src/faultlab/util/canonical_json.cpp`
- `src/geospatial/CMakeLists.txt`
- `src/geospatial/catalog/asset_query.cpp`
- `src/geospatial/catalog/asset_query.h`
- `src/geospatial/cog/cog_batch.cpp`
- `src/geospatial/cog/cog_remote.cpp`
- `src/geospatial/doctor/data_doctor_batch.cpp`
- `src/geospatial/doctor/env_doctor.cpp`
- `src/geospatial/fabric/catalog_service.cpp`
- `src/geospatial/fabric/mirror.cpp`
- `src/geospatial/io/finalize_manifest.cpp`
- `src/geospatial/io/stage_ledger.cpp`
- `src/geospatial/probe/probe.cpp`
- `src/geospatial/products/cn_product_metadata.cpp`
- `src/geospatial/products/product_adapters.cpp`
- `src/geospatial/products/sensor_profile.cpp`
- `src/geospatial/remote/http_fetch.cpp`
- `src/geospatial/remote/offline_gate.cpp`
- `src/geospatial/remote/offline_gate.h`
- `src/geospatial/remote/range_cache.cpp`
- `src/geospatial/remote/range_cache_disk.cpp`
- `src/geospatial/remote/range_cache_disk.h`
- `src/geospatial/stac/stac_client.cpp`
- `src/geospatial/stac/stac_mapper.cpp`
- `src/geospatial/stac/stac_mapper.h`
- `src/geospatial/util/atomic_fs.cpp`
- `src/geospatial/util/url_redaction.cpp`
- `src/geospatial/util/url_redaction.h`
- `src/gui/antigravity_codeeditor_stubs.cpp`
- `src/gui/symbology/qgssvgselectorwidget.cpp`
- `src/gui/vector/qgsattributesformmodel.cpp`
- `src/operators/framework/rs_operation_logger.cpp`
- `src/operators/otb/otb_operator_base.cpp`
- `src/operators/otb/otb_operator_base.h`
- `src/operators/rs/rs_continuum_removal_operator.cpp`
- `src/operators/rs/rs_feature_normalize_operator.cpp`
- `src/operators/rs/rs_feature_select_operator.cpp`
- `src/operators/rs/rs_feature_stack_operator.cpp`
- `src/operators/rs/rs_mnf_operator.cpp`
- `src/operators/rs/rs_modis_georeference_operator.cpp`
- `src/operators/rs/rs_obia_common.cpp`
- `src/operators/rs/rs_obia_features_operator.cpp`
- `src/operators/rs/rs_recode_operator.cpp`
- `src/operators/rs/rs_sar_speckle_operator.cpp`
- `src/operators/rs/rs_spectral_detection_operators.cpp`
- `src/operators/rs/rs_spectral_resample_operator.cpp`
- `src/operators/rs/rs_spectral_unmixing_operator.cpp`
- `src/operators/rs/rs_temporal_extract_regions_operator.cpp`
- `src/operators/rs/rs_temporal_extract_series_operator.cpp`
- `src/operators/rs/rs_temporal_region_features_operator.cpp`
- `src/operators/rs/rs_terrain_landform_operator.cpp`
- `src/operators/rs/rs_terrain_solar_operator.cpp`
- `src/operators/rs/rs_topographic_correction_operator.cpp`
- `src/operators/rs/rs_zonal_stats_operator.cpp`
- `src/operators/runtime/provenance_verify.cpp`
- `src/operators/runtime/python_environment.cpp`
- `src/operators/runtime/python_worker_provider.cpp`
- `src/plugins/framework/plugin_agent_tool_provider.cpp`
- `src/plugins/framework/plugin_ui_schema_host.cpp`
- `src/plugins/host/plugin_host_process_runtime.cpp`
- `src/plugins/host/plugin_host_session.cpp`
- `src/processing/algorithms/registration/multimodal_matcher.cpp`
- `src/processing/algorithms/sar/sar_speckle.cpp`
- `src/processing/algorithms/satellite_products.cpp`
- `src/processing/algorithms/temporal/temporal_collection.cpp`
- `src/processing/algorithms/temporal/temporal_region_table.cpp`
- `src/processing/algorithms/temporal/temporal_workspace.cpp`
- `src/processing/algorithms/terrain_landform.cpp`
- `src/processing/features/feature_cube.cpp`
- `src/processing/features/feature_cube.h`
- `src/processing/framework/output_export.cpp`
- `src/processing/framework/output_export.h`
- `src/processing/framework/run_record_store.cpp`
- `src/processing/framework/task_center.cpp`
- `src/processing/providers/generic_cli/provider.cpp`
- `src/processing/providers/qgis_algorithms/algorithms/native/native_clip_raster.h`
- `src/processing/providers/qgis_algorithms/algorithms/raster/raster_resample.cpp`
- `src/providers/wms/qgswmscapabilities.cpp`
- `src/providers/wms/qgswmscapabilities.h`
- `src/providers/wms/qgswmsprovider.cpp`
- `src/sdk/exprs/plugin_registry.cpp`
- `src/sdk/exprs/plugin_registry.h`
- `src/sdk/exprs/workflow_builder.cpp`
- `src/sdk/exprs/workflow_builder.h`
- `src/study/bridge/CMakeLists.txt`
- `src/study/bridge/study_execution_plane.cpp`
- `src/workflow/workflow_run_coordinator.cpp`
- `src/workflow/workflow_run_coordinator.h`
- `src/workflow/workflow_types.h`
- `tests/CMakeLists.txt`
- `tests/cli_data_doctor.py`
- `tests/support/sicnu_test_portability.h`
- `tests/test_agent_ocr_p1_mcp_persist.cpp`
- `tests/test_agent_ops_ocr_p1_2760.cpp`
- `tests/test_autosave_store.cpp`
- `tests/test_buildci_ocr_p1_2795.cpp`
- `tests/test_challenger_m2_1_harness.cpp`
- `tests/test_chunk_resume_11.cpp`
- `tests/test_cn_products.cpp`
- `tests/test_conversation_checkpoint_store.cpp`
- `tests/test_conversation_fork_export.cpp`
- `tests/test_conversation_list.cpp`
- `tests/test_core_failure_injection_r4.cpp`
- `tests/test_crash_record.cpp`
- `tests/test_data_providers_ocr_p1_2790.cpp`
- `tests/test_data_providers_ocr_p1_2791.cpp`
- `tests/test_data_swarm_w1_15.cpp`
- `tests/test_data_swarm_w4_28.cpp`
- `tests/test_dem_z_offset.cpp`
- `tests/test_env_doctor.cpp`
- `tests/test_experiment_benchmark_r4.cpp`
- `tests/test_experiment_debugger.cpp`
- `tests/test_exprs_plugin_loader.cpp`
- `tests/test_exprs_workflow_schema.cpp`
- `tests/test_generic_cli_manifest.cpp`
- `tests/test_geospatial_probe_ocr_p1_2776.cpp`
- `tests/test_governance_ocr_p1_2849.cpp`
- `tests/test_io_remote_ocr_p1_2778.cpp`
- `tests/test_known_answer_corpus_r4.cpp`
- `tests/test_model_manifest7.cpp`
- `tests/test_native_conversation_runtime_limits.cpp`
- `tests/test_network_probe.cpp`
- `tests/test_notification_store.cpp`
- `tests/test_obia_main_window.cpp`
- `tests/test_obia_operators.cpp`
- `tests/test_operators_swarm_w4_36.cpp`
- `tests/test_otb_operators.cpp`
- `tests/test_output_export_ocr_p1_2834.cpp`
- `tests/test_pi_conversation_runtime.cpp`
- `tests/test_pi_p5_probe_schema.cpp`
- `tests/test_pi_process.cpp`
- `tests/test_pi_runtime_packaging.py`
- `tests/test_platform7_library.cpp`
- `tests/test_plugin_host_process.cpp`
- `tests/test_processing_ocr_p1_surface.cpp`
- `tests/test_provider_http.cpp`
- `tests/test_r18_e_batch_cli.cpp`
- `tests/test_r18_e_completion_ledger.cpp`
- `tests/test_r18_e_golden_loop.cpp`
- `tests/test_r18_e_teaching_state.cpp`
- `tests/test_r27_t04_export_atomic.cpp`
- `tests/test_r27_t04_project_downgrade.cpp`
- `tests/test_r29_t02_published_claim.cpp`
- `tests/test_r31_t01_model_identity.cpp`
- `tests/test_r31_t02_gui.cpp`
- `tests/test_r32_t05_ops_sdk.cpp`
- `tests/test_r35_t04_resume_store.cpp`
- `tests/test_recent_projects.cpp`
- `tests/test_recovery_dialog.cpp`
- `tests/test_remote_map_parser_ocr_p1_2846.cpp`
- `tests/test_roi_io.cpp`
- `tests/test_rs_operators.cpp`
- `tests/test_run_record_store.cpp`
- `tests/test_safe_mode.cpp`
- `tests/test_sar_radiometric_state.cpp`
- `tests/test_satellite_products.cpp`
- `tests/test_scripts_ocr_p1_2796.cpp`
- `tests/test_spatial_notifications_tool.cpp`
- `tests/test_spectral_unmixing.cpp`
- `tests/test_stac_cog_batch.cpp`
- `tests/test_stac_cog_validation.cpp`
- `tests/test_stac_object_details_dialog.cpp`
- `tests/test_start_page_dialog.cpp`
- `tests/test_support_portability.cpp`
- `tests/test_swarm_fix_processing.cpp`
- `tests/test_temporal_algorithms.cpp`
- `tests/test_terrain_foundation5.cpp`
- `tests/test_topographic_correction.cpp`
- `tests/test_wms_capabilities_ocr_p1_2779.cpp`
- `tests/test_wms_provider_ocr_p1_2780.cpp`
- `tests/test_wms_provider_ocr_p1_2781.cpp`
- `tests/test_wms_redirect_ocr_p1_2844.cpp`
- `tests/test_workspace_services.cpp`
- `vendor/pi/package-lock.json`
- `vendor/pi/package.json`
- `vendor/pi/patches/0001-model-runtime-auth-context.dist.patch`
- `vendor/pi/patches/0001-model-runtime-auth-context.source.patch`
- `vendor/pi/patches/manifest.json`
- `vendor/pi/pi-1.10.0-runtime.lock.json`
- `vendor/pi/pi-1.11.0-runtime.lock.json`

## 354 条逐条参考表（第六波 2026-12-24 本机复跑；本 track R1 复跑后校正处置列）

> 来源：`zcode/foundation-fast-suite-green-202612` 的 `.planning/.../BASELINE.md`（未推送本地分支，merge-base = `8de0c23f44`）。列为：编号 · 类别 · CTest 名 · 归因 · 第六波处置。

共 354 行（第六波原表；解析以 `.build/dispositions.json` 为准）。

| # | 类别 | CTest 名 | 归因 | 第六波处置 |
|---:|---|---|---|---|
| 1 | product-baseline | test_io_crs_policy::transform between incompatible CRS declarations surfaces TransformFailed | test_io_crs_policy.cpp:206: FAILED: CHECK( transform.diagnostics().ballpark ) -> false test cases: 1 \ | 1 failed |
| 2 | product-baseline | test_adversarial_m3::Adversarial M3 - B06 Iteration 2: Deeply nested JSON, binary garbage, and permission edge cases | test_adversarial_m3.cpp:844: FAILED: CHECK_FALSE( recoverResult ) -> !true test cases:  1 \ | 0 passed \ |
| 3 | product-baseline | test_io_vector_interchange::io:convert_format routes vectors by capability (GeoParquet/CSV when writable) | test_io_vector_interchange.cpp:104: FAILED: due to a fatal error condition: csv usable=1 reason= SIGSEGV - Segmentation violation signal tes | 待 R5–R11 / R12 处置（逐轮更新） |
| 4 | product-baseline | test_r35_t03_data_io_catalog::oversized and unreadable candidates are typed skips, never parses or crashes | test_r35_t03_data_io_catalog.cpp:287: FAILED: CHECK( linkService.searchAll( {} ).records.empty() ) due to unexpected exception with message: | 待 R5–R11 / R12 处置（逐轮更新） |
| 5 | product-baseline | test_preflight::preflightAlgorithm validates a real raster pair | test_preflight.cpp:130: FAILED: REQUIRE( preflight["valid"].asBool() == true ) -> false == true test cases: 1 \ | 1 failed |
| 6 | product-baseline | Agent golden workflow: discover→schema→preflight→execute→compose→provenance | test_agent_golden_workflow.cpp:87: FAILED: REQUIRE( preflight["valid"].asBool() == true ) -> false == true test cases: 1 \ | 1 failed |
| 7 | product-baseline | Tool catalog export stays within the context budget | test_catalog_size.cpp:199: FAILED: REQUIRE( full.size() < budgetBytes ) -> 297193 (0x488e9) < 294912 (0x48000) with message: catalog size at | 待 R5–R11 / R12 处置（逐轮更新） |
| 8 | product-baseline | ImageFusion Benchmark: Bounded Memory & Performance | test_perf_fusion.cpp:211: FAILED: REQUIRE( rssGrowth < 64.0 ) -> 170.265625 < 64.0 test cases:     1 \ | 0 passed \ |
| 9 | product-baseline | Scale gates: catalog load, facet search and the solution pipeline stay bounded | test_platform5.cpp:848: FAILED: REQUIRE( QFile::copy( QString::fromStdString( ( sourceDir() / "data/test.tif" ).string() ), boundRaster ) ) | 待 R5–R11 / R12 处置（逐轮更新） |
| 10 | product-baseline | ContextRules: rs.* commands carry a deterministic raster reason | test_selection_context.cpp:363: FAILED: REQUIRE( ContextRules::unavailabilityReason( none, (QString(QtPrivate::qMakeStringPrivate(u"" "rs.ba | 待 R5–R11 / R12 处置（逐轮更新） |
| 11 | product-baseline | hillshadeMultidirectional keeps exact NoData and the 8-way mean (#2094) | test_r33_t01_hillshade_nodata.cpp:81: FAILED: REQUIRE( multi[i] == kSentinel ) -> -99999.890625f == -99999.8984375f test cases:  1 \ | 0 pass |
| 12 | product-baseline | Provider failures crash/truncate/NaN leave typed errors and no half-products | test_sar_unwrap_provider.cpp:184: FAILED: REQUIRE( result.unwrapped.empty() ) -> false test cases:  1 \ | 1 failed |
| 13 | product-baseline | rs:sar_coregister estimates and applies a synthetic global shift | test_sar_platform10.cpp:694: FAILED: REQUIRE_NOTHROW( result = runOperator( "rs:sar_coregister", params ) ) due to unexpected exception with | 待 R5–R11 / R12 处置（逐轮更新） |
| 14 | product-baseline | test_surface_snapshot::Snapshot equals the live union projection | test_surface_snapshot.cpp:261: FAILED: REQUIRE( snap.size() == projected.size() ) -> 376 (0x178) == 377 (0x179) test cases:    1 \ | 0 pass |
| 15 | product-baseline | test_surface_snapshot::MCP tools/list wire output matches the snapshot | test_surface_snapshot.cpp:286: FAILED: REQUIRE( listed.size() == static_cast<int>(snap.size()) ) -> 377 (0x179) == 376 (0x178) test cases: | 待 R5–R11 / R12 处置（逐轮更新） |
| 16 | product-baseline | test_surface_snapshot::Every SpatialToolRegistry member is pinned by the snapshot | test_surface_snapshot.cpp:325: FAILED: REQUIRE( canonicalJson(it->second.inputSchema) == canonicalJson(tool->inputSchema()) ) -> "{"properti | 待 R5–R11 / R12 处置（逐轮更新） |
| 17 | product-baseline | test_surface_protocol_r4::every projected inputSchema survives the jsoncpp <-> QJsonDocument round-trip | test_surface_protocol_r4.cpp:582: FAILED: REQUIRE( Json::writeString(builder, qtBack) == once ) -> "{"$schema":"http://json-schema.org/draft | 待 R5–R11 / R12 处置（逐轮更新） |
| 18 | product-baseline | Shipped algorithm_meta sidecars agree with the registry descriptors (#707, #729) | test_algorithm_meta_drift.cpp:95: FAILED: CHECK( lfOnly( diskContent ) == lfOnly( expectedContent ) ) -> "{ "gpu" : false, "id" : "rs:connec | 待 R5–R11 / R12 处置（逐轮更新） |
| 19 | product-baseline | ExecutionId accepts the lenient historical forms | test_execution_id.cpp:62: FAILED: REQUIRE( leadingSpace.has_value() ) -> false test cases: 1 \ | 1 failed |
| 20 | product-baseline | A zero-band raster yields a null band handle (AG-C-3/AG-C-4 precondition) | test_swarm_fix_agent_spatial.cpp:507: FAILED: CHECK( assessed.errorCode == "UNSUPPORTED" ) -> "NOT_FOUND" == "UNSUPPORTED" test_swarm_fix_ag | 待 R5–R11 / R12 处置（逐轮更新） |
| 21 | product-baseline | Spatial Scientist Benchmark suite | test_spatial_scientist_benchmark.cpp:521: FAILED: CHECK( score.first == score.second ) -> 0 == 8 with messages: benchmark model registry err | 待 R5–R11 / R12 处置（逐轮更新） |
| 22 | product-baseline | 7.0 fields survive the toJson projection | test_model_manifest7.cpp:34: FAILED: explicitly with message: registerManifestJson failed: manifest contract invalid: test://manifest7: runt | 待 R5–R11 / R12 处置（逐轮更新） |
| 23 | fixture-path | opencv dnn provider runs the identity fixture | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 24 | fixture-path | tile engine preserves identity across tiles with halo | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 25 | fixture-path | tile engine batches tiles per the manifest contract | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 26 | fixture-path | tile engine preserves GDAL band order for multi-band inputs (no R/B swap) | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 27 | fixture-path | tile engine propagates nodata and honours cancellation | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 28 | fixture-path | rs:infer resolves catalog names with manifest contracts | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 29 | product-baseline | tile engine skips the forward pass for all-nodata tiles | test_model_runtime.cpp:1014: FAILED: CHECK( stats.tilesSkippedNoData == 4 ) -> 3 == 4 test cases:  1 \ | 0 passed \ |
| 30 | fixture-path | rs:infer floors the model RAM term with the artifact size | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 31 | fixture-path | tile engine completes a non-divisible raster with batched edge tiles | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 32 | fixture-path | uncertainty band reports NoData as NaN, never zero confidence | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 33 | fixture-path | declared output.uncertainty refuses when no head has two channels | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 34 | fixture-path | tile engine completes trailing all-NoData edge tiles after a valid prefix | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 35 | fixture-path | weighted_mean combines member probability stacks with weights | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 36 | fixture-path | explicit weights shift the weighted mean | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 37 | fixture-path | weighted_vote resolves ties to the lowest class and honors weights | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 38 | fixture-path | weighted_vote writes the NoData sentinel into the agreement band | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 39 | fixture-path | ensemble surface exclusions refuse loudly | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 40 | product-baseline | combine pass handles multi-block and tail blocks with an identical product | test_model_ensemble.cpp:987: FAILED: CHECK( readPixel( output, 3, 2, 15, &ok ) == Catch::Approx( 0.5625f * varianceInput * varianceInput ).m | 待 R5–R11 / R12 处置（逐轮更新） |
| 41 | fixture-path | member NaN poisons the combined pixel across every band | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 42 | fixture-path | a successful ensemble run leaves no member residue behind | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 43 | fixture-path | all-zero-weight ensembles refuse before any member forward (hardening 15/20) | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 44 | fixture-path | ensemble member order is semantic: declaration order pairs weights and drives the provenance member array | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 45 | fixture-path | ensemble provenance member order is the declared order even when members execute concurrently | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 46 | fixture-path | ensemble derived collapse refuses non-class head contracts | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 47 | fixture-path | fallback acquisitions are reported in the payload and provenance | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 48 | fixture-path | pool stress: concurrent acquire/infer/release across devices keeps every invariant | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 49 | fixture-path | pool stress: eviction-while-held keeps evicted sessions fully usable | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 50 | fixture-path | identity model is semantically equivalent across batch and tile splits | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 51 | fixture-path | extreme manifest integers are bounded or refused — never overflow | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 52 | product-baseline | quality masks invalidate pixels and shrink the coverage gate | test_model_runtime_8.cpp:577: FAILED: CHECK( stats.tilesSkippedNoData == 1 ) -> 0 == 1 test_model_runtime_8.cpp:607: FAILED: REQUIRE_THROWS_ | 待 R5–R11 / R12 处置（逐轮更新） |
| 53 | fixture-path | a dynamic-T model refuses the single-input service path | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 54 | fixture-path | R32-T02 WP04: giant declared VRT grid is refused before any window read or forward | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 55 | fixture-path | R32-T02 WP04: streamed grid keeps small-raster tile admission and edge windows identical | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 56 | product-baseline | R32-T02 WP02: an all-NoData raster publishes NoData everywhere with honest counters | test_r32_t02_feather_rows.cpp:675: FAILED: CHECK( stats.tilesSkippedNoData == 2 ) -> 1 == 2 test cases:    1 \ | 0 passed \ |
| 57 | fixture-path | python worker known answer through the registry seam | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 58 | fixture-path | python worker errors surface the worker's own message | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 59 | fixture-path | worker death maps to ProviderCrash | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 60 | fixture-path | worker handshake capabilities override the provider defaults | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 61 | fixture-path | shared python worker session survives concurrent probes of its negotiation state (#1056) | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 62 | fixture-path | a manifest with no interpreter launches the harness-pinned one | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 63 | fixture-path | a malformed wire answer is output-invalid, never a phantom crash | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 64 | fixture-path | a garbage line followed by a crash is a crash-mid-line, not a forfeit (#1384) | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 65 | product-baseline | "#r18B a live worker that stops accepting writes fails the session closed — no stale answer for the next caller" | test_provider_python.cpp:698: FAILED: CHECK_THAT( firstError, Catch::Matchers::ContainsSubstring( "stopped accepting requests" ) ) -> "pytho | 待 R5–R11 / R12 处置（逐轮更新） |
| 66 | fixture-path | R35-T02 WP01: a trickling worker hits the absolute read deadline | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 67 | fixture-path | R35-T02 WP01: a legal slow segmented frame inside the deadline succeeds | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 68 | fixture-path | R35-T02 WP01: a fully silent worker fails at the deadline | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 69 | fixture-path | R35-T02 WP01: stderr chatter with silent stdout does not stall the deadline | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 70 | product-baseline | R35-T02 WP05: programmatic ModelInfo knobs are domain-checked at the provider entry | test_r35_t02_provider_manifest_typed.cpp:191: FAILED: CHECK_THAT( error, Catch::Matchers::ContainsSubstring( "runtime.provider.timeout_ms" ) | 待 R5–R11 / R12 处置（逐轮更新） |
| 71 | product-baseline | http provider refuses on a thread without an event dispatcher | test_provider_http.cpp:471: FAILED: CHECK( message.find( "event-dispatcher" ) != std::string::npos ) -> 18446744073709551615 (0xffffffffffff | 待 R5–R11 / R12 处置（逐轮更新） |
| 72 | fixture-path | removing the artifact invalidates the model at the registry gate | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 73 | fixture-path | the runtime contract surface: warmup, health, memory estimate | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 74 | fixture-path | "#r14B OpenCV inferMulti results survive a second forward" | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 75 | fixture-path | "#r14B OpenCV infer refuses non-float32 blobs with a typed error" | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 76 | fixture-path | "#r18B OpenCV infer detaches the output under the session lock" | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 77 | product-baseline | manifest serializes canonically and validates strictly | test_dataset_core.cpp:147: FAILED: REQUIRE( parsed.has_value() ) -> false test cases: 1 \ | 1 failed |
| 78 | product-baseline | version lifecycle: draft → stage → commit is atomic and immutable | test_dataset_core.cpp:232: FAILED: REQUIRE( staged.has_value() ) -> false test cases: 1 \ | 1 failed |
| 79 | product-baseline | committed versions are immutable but child drafts carry lineage | test_dataset_core.cpp:288: FAILED: REQUIRE( store.stageVersion( v1Id ).has_value() ) -> false test cases: 1 \ | 1 failed |
| 80 | product-baseline | interrupted staging is reported by staleStagedDrafts | test_dataset_core.cpp:540: FAILED: REQUIRE( store.stageVersion( stagedId ).has_value() ) -> false test cases: 1 \ | 1 failed |
| 81 | product-baseline | version tags pin committed content without touching fingerprints | test_dataset_core.cpp:649: FAILED: REQUIRE( store.stageVersion( v1 ).has_value() ) -> false test cases: 1 \ | 1 failed |
| 82 | product-baseline | fingerprint separates annotations from content across stores | test_dataset_core.cpp:758: FAILED: REQUIRE( storeA.stageVersion( sharedVersion ).has_value() ) -> false test cases: 1 \ | 1 failed |
| 83 | product-baseline | source asset dedup includes band references | test_dataset_core.cpp:1154: FAILED: {Unknown expression after the reported line} due to unexpected exception with message: bad optional acce | 待 R5–R11 / R12 处置（逐轮更新） |
| 84 | product-baseline | test_mlops9_evidence::evidence projector reports completeness honestly (M4) | test_mlops9_evidence.cpp:233: FAILED: CHECK( !dimensionCompleteness.value( (QString(QtPrivate::qMakeStringPrivate(u"" "complete"))) ).toBool | 待 R5–R11 / R12 处置（逐轮更新） |
| 85 | product-baseline | D19 hermetic foundry→benchmark→experiment chain | test_d19_foundry_benchmark_chain.cpp:156: FAILED: REQUIRE( datasetStore.addAnnotation( ann ).has_value() ) -> false test cases: 1 \ | 1 failed |
| 86 | product-baseline | D19 chain refuses pseudo labels on protected test via runner | test_d19_foundry_benchmark_chain.cpp:156: FAILED: REQUIRE( datasetStore.addAnnotation( ann ).has_value() ) -> false test cases: 1 \ | 1 failed |
| 87 | product-baseline | test_experiment_benchmark_r4::benchmark coverage record names every skip reason and sums to unmatched_prediction_rows (#1582) | test_experiment_benchmark_r4.cpp:226: FAILED: CHECK( coverage.value( (QString(QtPrivate::qMakeStringPrivate(u"" "matched_samples"))) ).toInt | 待 R5–R11 / R12 处置（逐轮更新） |
| 88 | product-baseline | classification promotion maps raw values to class codes | test_platform7_library.cpp:153: FAILED: REQUIRE( promoted.has_value() ) -> false test cases: 1 \ | 1 failed |
| 89 | product-baseline | class-coded promotion without a schema is refused | test_platform7_library.cpp:240: FAILED: REQUIRE( first.has_value() ) -> false test cases: 1 \ | 1 failed |
| 90 | product-baseline | segmentation and annotation promotion record provenance | test_platform7_library.cpp:290: FAILED: REQUIRE( promoted.has_value() ) -> false test cases: 1 \ | 1 failed |
| 91 | product-baseline | bounds-only segmentation objects keep their producing asset ref (#1449) | test_platform7_library.cpp:355: FAILED: REQUIRE( promoted.has_value() ) -> false test cases: 1 \ | 1 failed |
| 92 | product-baseline | stale reconciliation closes dead executions from checkpoint evidence | test_mlops8_e2e.cpp:500: FAILED: REQUIRE( monitor->reconcileStaleRuns().isEmpty() ) -> false test cases:  1 \ | 1 failed |
| 93 | product-baseline | lab_report: builds the complete sicnu.labreport.v1 document | test_lab_report.cpp:275: FAILED: CHECK( attribution.value( (QString(QtPrivate::qMakeStringPrivate(u"" "quality"))) ).toString() == QLatin1St | 待 R5–R11 / R12 处置（逐轮更新） |
| 94 | product-baseline | TaskCenter completes fused members with the tail payload | ::thread::_Invoker<std::tuple<sicnu::jobs::JobEngine::ensureWorkersLocked()::{lambda()#1}> > >::_M_run() /usr/include/c++/16/bits/std_thread | 待 R5–R11 / R12 处置（逐轮更新） |
| 95 | product-baseline | worker pool reports a typed failure for a broken worker program | test_worker_host.cpp:357: FAILED: REQUIRE( pool.start( config ) ) -> false test cases: 1 \ | 1 failed |
| 96 | product-baseline | Short-job drain scales without the pre-8.0 admission cliff |  | 待 R5–R11 / R12 处置（逐轮更新） |
| 97 | product-baseline | checkpoint publish fault point: crash between write and rename leaves no partial state (M6) | test_execution_plane_9.cpp:1123: FAILED: REQUIRE( checkpoints.loadCheckpoint( goodCheckpoint, &loadError ) != nullptr ) -> 0 != nullptr test | 待 R5–R11 / R12 处置（逐轮更新） |
| 98 | product-baseline | Data-defined dialogs tolerate selected rules without symbols | test_processing_toolbox_replacement.cpp:170: FAILED: {Unknown expression after the reported line} due to a fatal error condition: SIGSEGV - | 待 R5–R11 / R12 处置（逐轮更新） |
| 99 | product-baseline | RPC golden: synthetic non-trivial warp matches captured SHA256 | test_rpc_golden.cpp:105: FAILED: REQUIRE( outSha == goldSha ) -> { {?}, {?}, {?}, {?}, {?}, {?}, {?}, {?}, {?}, {?}, {?}, {?}, {?}, {?}, {?} | 待 R5–R11 / R12 处置（逐轮更新） |
| 100 | product-baseline | layout:align_items and distribute_items reposition items | test_layout_tools.cpp:315: FAILED: CHECK( anyMoved ) -> false test cases:  1 \ | 0 passed \ |
| 101 | product-baseline | RsMultiresSegmenter: Compactness vs smoothness effect | test_obia_segmentation.cpp:282: FAILED: CHECK( compMap.segmentCount() != smoothMap.segmentCount() ) -> 3 != 3 test cases: 1 \ | 1 failed |
| 102 | fixture-path | rs:infer runs an identity ONNX model end-to-end | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 103 | product-baseline | RS endmember PPI ignores large sentinel NoData (#467) | test_rs_operators.cpp:3283: FAILED: {Unknown expression after the reported line} due to unexpected exception with message: InvalidInputData: | 待 R5–R11 / R12 处置（逐轮更新） |
| 104 | product-baseline | Spectral index refuses degenerate positional duplicate bands (NBR on 4-band stack) | test_rs_operators.cpp:3995: FAILED: REQUIRE_THROWS_WITH( nbr->run(nbrParams, ctx), Catch::Matchers::ContainsSubstring("degenerate all-consta | 待 R5–R11 / R12 处置（逐轮更新） |
| 105 | product-baseline | RS kmeans scale=false clusters on raw DN, scale=true on z-scores (AG5-1) | test_rs_operators.cpp:4659: FAILED: REQUIRE( zs[1] == zs[3] ) -> 1.0f == 2.0f test cases:  1 \ | 0 passed \ |
| 106 | product-baseline | terrain operators accept a legacy undeclared input with a warning | test_sar_radiometric_state.cpp:607: FAILED: REQUIRE( metaItem( declaredOut, "SICNU_SAR_DOMAIN_ASSUMED" ) == "linear_power" ) -> "" == "linea | 待 R5–R11 / R12 处置（逐轮更新） |
| 107 | product-baseline | phenologyThreshold keeps metrics consistent across a year boundary (wrapped season) | test_temporal_irregular.cpp:558: FAILED: REQUIRE( m.los == Approx( 72.0 ).margin( 5.0 ) ) -> 45.33333323872277987 == Approx( 72.0 ) test cas | 待 R5–R11 / R12 处置（逐轮更新） |
| 108 | product-baseline | phenology_multi: double-cropping pixel reports two cycles, gapped pixel reports refusals | test_temporal_operators_ti11.cpp:396: FAILED: CHECK( counts[0] == 2.0f ) -> 3.0f == 2.0f with message: counts=3,0 refusals=0,1 | 待 R5–R11 / R12 处置（逐轮更新） |
| 109 | product-baseline | Spectral 11 chain: PPI table -> analysis -> sparse unmixing keeps provenance | test_spectral_pipeline_11.cpp:184: FAILED: CHECK( sparseResult["convergedFraction"].asDouble() > 0.5 ) -> 0.325625 > 0.5 test cases:    1 \ | 待 R5–R11 / R12 处置（逐轮更新） |
| 110 | product-baseline | HistogramStretchWidget resetStretch | test_histogram_stretch_widget.cpp:713: FAILED: REQUIRE( narrowed->minimumValue() == Catch::Approx(narrowedMin) ) -> 31.17999999999999972 == | 待 R5–R11 / R12 处置（逐轮更新） |
| 111 | product-baseline | Generated lab documentation is in sync (zero diff) | test_labspec.cpp:193: FAILED: REQUIRE( gen.exitCode() == 0 ) -> 1 == 0 with message: --- docs/labs/lab13_hyperspectral_analysis.md (committe | 待 R5–R11 / R12 处置（逐轮更新） |
| 112 | product-baseline | STAC URL construction | test_stac_client.cpp:53: FAILED: REQUIRE( url.toString().contains((QString(QtPrivate::qMakeStringPrivate(u"" "/search")))) ) -> false test c | 待 R5–R11 / R12 处置（逐轮更新） |
| 113 | product-baseline | WorkflowSessionController cancelActiveRun cancels in-flight pipeline run | test_workflow_session_controller.cpp:103: FAILED: CHECK_FALSE( controller.isRunInFlight() ) -> !true test_workflow_session_controller.cpp:13 | 待 R5–R11 / R12 处置（逐轮更新） |
| 114 | product-baseline | runFullWorkflow and runUpToNode refuse duplicate submission while in flight | test_workflow_session_controller.cpp:240: FAILED: REQUIRE_FALSE( controller.isRunInFlight() ) -> !true test cases: 1 \ | 1 failed |
| 115 | fixture-path | corpus SSE samples behave exactly as their recorded contract says | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 116 | product-baseline | cn_products: Sensor profile registry is the band-truth authority | test_cn_products.cpp:1042: FAILED: REQUIRE( pms.bands[0].hasFwhmNm ) -> false test cases:  1 \ | 0 passed \ |
| 117 | product-baseline | cn_fixtures: golden products parse to their recorded metadata | test_cn_product_fixtures.cpp:337: FAILED: REQUIRE( band != nullptr ) -> nullptr != nullptr with messages: fixture: cbers4_mux_inpe.xml band: | 待 R5–R11 / R12 处置（逐轮更新） |
| 118 | product-baseline | OrthorectificationDialog rapid layer switches keep only the freshest verdict (F7) | test_orthorectification_dialog.cpp:396: FAILED: CHECK( modelStatusLabelText( dialog ) .contains( (QString(QtPrivate::qMakeStringPrivate(u"" | 待 R5–R11 / R12 处置（逐轮更新） |
| 119 | fixture-path | Batch algorithm changes keep large Boolean captions usable in narrow windows | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 120 | fixture-path | Batch RS enum rebuilds tolerate long option captions without changing their values | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 121 | product-baseline | Vector preview renders through QGIS and refuses the cap | test_asset_preview_service.cpp:234: FAILED: REQUIRE( render.status == PreviewRender::Status::Ready ) -> 1 == 0 test cases: 1 \ | 1 failed |
| 122 | product-baseline | Bounded rendering: cap + truthful truncation sentinel | test_asset_catalog_index.cpp:236: FAILED: REQUIRE( panel.rowCount() == 3 ) -> 4 == 3 test cases:  1 \ | 0 passed \ |
| 123 | product-baseline | ProjectContext default create() builds its own probe (production path) | test_project_context_remote_probe.cpp:285: FAILED: CHECK( wmsSnapshot->state() == AssetState::Ready ) -> 5 == 2 test_project_context_remote_ | 待 R5–R11 / R12 处置（逐轮更新） |
| 124 | product-baseline | PresetCatalogWidget provides built-in remote sensing workflow recipes | test_workflow_pipeline_ui.cpp:447: FAILED: REQUIRE( p.definition.steps.size() == 4 ) -> 5 == 4 test cases: 1 \ | 1 failed |
| 125 | product-baseline | Tier 1 - OBIA: GLCM texture statistics extraction | test_e2e_phase2.cpp:352: FAILED: CHECK( stats[1].glcmEnergy[0] == Approx(0.5).margin(0.05) ) -> 0.25111111111111112 == Approx( 0.5 ) test ca | 待 R5–R11 / R12 处置（逐轮更新） |
| 126 | product-baseline | Tier 1 - #783: DEM flow accumulation preserves NoData sentinel | test_e2e_open_issues.cpp:236: FAILED: CHECK_FALSE( std::isfinite( dir[index] ) ) -> !true test_e2e_open_issues.cpp:236: FAILED: CHECK_FALSE( | 待 R5–R11 / R12 处置（逐轮更新） |
| 127 | product-baseline | Tier 1 - #809: Remote GDALOpenEx HTTP timeout config | test_e2e_open_issues.cpp:794: FAILED: CHECK( elapsedMs < 12000 ) -> 12830 (0x321e) < 12000 (0x2ee0) test cases: 1 \ | 1 failed |
| 128 | product-baseline | Tier 1 - #778: SelectionContext safe layer observation via QPointer | test_e2e_open_issues.cpp:852: FAILED: CHECK( withLayer.layerCount >= 1 ) -> 0 >= 1 test_e2e_open_issues.cpp:853: FAILED: CHECK( withLayer.ha | 待 R5–R11 / R12 处置（逐轮更新） |
| 129 | product-baseline | test_r15_B_geodata_persistence::R4-03: the engaged policy covers httpFetch, identity, /vsicurl/ and CPLHTTPFetch | test_r15_B_geodata_persistence.cpp:1195: FAILED: {Unknown expression after the reported line} due to a fatal error condition: fixture reques | 待 R5–R11 / R12 处置（逐轮更新） |
| 130 | product-baseline | QSS Empty State and Widget Contrast Analysis | test_m3_adversarial_challenge.cpp:104: FAILED: REQUIRE( tokenPos >= 0 ) -> -1 >= 0 test cases:  1 \ | 0 passed \ |
| 131 | product-baseline | RsEmptyStateWidget - Multi-Source Icon Resolving & Signal Handling | test_final_challenge.cpp:284: FAILED: REQUIRE_FALSE( expectedAliasPixmap.isNull() ) -> !true test cases: 1 \ | 1 failed |
| 132 | product-baseline | the documented CLI command table matches the implemented surface | test_cli_command_surface.cpp:226: FAILED: CHECK( undocumented.empty() ) -> false with messages: documented rows: 21 shipped command missing | 待 R5–R11 / R12 处置（逐轮更新） |
| 133 | product-baseline | cli parity 16: passport names its input, invalid input is 6 | test_surface_parity_r4.cpp:200: FAILED: REQUIRE( envelope.get( "error", "" ).asString().find( "sicnu-r4/passport.json" ) != std::string::npo | 待 R5–R11 / R12 处置（逐轮更新） |
| 134 | fixture-path | test_harness_adversarial_matrix::the adversarial corpus loads and satisfies its own schema | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 135 | fixture-path | test_harness_adversarial_matrix::corpus plan-reader samples behave exactly as their recorded contract says | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 136 | fixture-path | test_harness_adversarial_matrix::corpus plan-validator samples are rejected with the recorded summary semantics | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 137 | product-baseline | Eval: bounded plan repair fixes structure and stays advisory on science | test_harness_evals.cpp:1003: FAILED: REQUIRE( advisory.success ) -> false test cases: 1 \ | 1 failed |
| 138 | product-baseline | Eval: repair of a compiled plan supersedes its stale compiler provenance | test_harness_evals.cpp:1054: FAILED: REQUIRE( repaired.success ) -> false test cases: 1 \ | 1 failed |
| 139 | product-baseline | Live tree: implementation reads ⊆ schema declarations for every registered operator (allow-listed) | test_contract_projection_9.cpp:557: FAILED: CHECK( allowed( kAllowedUndeclaredReads, r.operatorId, key ) ) -> false with messages: operator: | 待 R5–R11 / R12 处置（逐轮更新） |
| 140 | product-baseline | Live tree: no dead schema parameters (allow-listed) | test_contract_projection_9.cpp:580: FAILED: CHECK( allowed( kAllowedDeadParams, r.operatorId, key ) ) -> false with messages: operator: cart | 待 R5–R11 / R12 处置（逐轮更新） |
| 141 | product-baseline | Live tree: every operator scan is complete (no silent skips) | test_contract_projection_9.cpp:612: FAILED: CHECK( ( r.unresolved.empty() \ | \ |
| 142 | product-baseline | Canonical output metadata survives serialization and replay | test_contract_projection_9.cpp:710: FAILED: REQUIRE( sicnu::contracts::ContractDescriptor::fromOperatorSchema( "rs:test_outputs", schema, or | 待 R5–R11 / R12 处置（逐轮更新） |
| 143 | product-baseline | Help ↔ registry: no phantom and no uncovered commands (#869 class) | test_command_contract_9.cpp:290: FAILED: CHECK( ( helpIds.count( id ) == 1 \ | \ |
| 144 | product-baseline | Contract snapshot is fresh (byte-compare against live graph) | test_contract_platform_9.cpp:169: FAILED: CHECK( committedGraph.nodes().size() == assembled.graph.nodes().size() ) -> 1384 (0x568) == 1385 ( | 待 R5–R11 / R12 处置（逐轮更新） |
| 145 | product-baseline | Happy path: lab02 compiles to a full ScientificRecipe | test_recipe_compiler.cpp:78: FAILED: REQUIRE( r["goal_pattern"]["intent"].asString() == "spectral_analysis" ) -> "ndvi" == "spectral_analysi | 待 R5–R11 / R12 处置（逐轮更新） |
| 146 | product-baseline | Compiled labs ≡ hand-authored reference recipes | test_recipe_equivalence.cpp:136: FAILED: REQUIRE( same ) -> false with messages: lab: lab01_image_enhancement diff := { "goal_pattern.intent | 待 R5–R11 / R12 处置（逐轮更新） |
| 147 | product-baseline | Committed artifacts are drift-free vs a fresh compile | test_recipe_equivalence.cpp:171: FAILED: REQUIRE( same ) -> false with messages: lab: lab01_image_enhancement diff := { "goal_pattern.intent | 待 R5–R11 / R12 处置（逐轮更新） |
| 148 | product-baseline | Equivalence is asymmetric-proof: diffs are caught | test_recipe_equivalence.cpp:210: FAILED: REQUIRE( recipesEquivalent( result.recipe, reference, &diff ) ) -> false test cases: 1 \ | 1 failed |
| 149 | product-baseline | build wiring drift gate | test_build_wiring_drift.cpp:198: FAILED: REQUIRE( violations.empty() ) -> false with message: wiring drift: test source not registered in te | 待 R5–R11 / R12 处置（逐轮更新） |
| 150 | product-baseline | build wiring drift: link closure |  | 待 R5–R11 / R12 处置（逐轮更新） |
| 151 | product-baseline | build wiring drift: embedded sources' companion bodies are provided |  | 待 R5–R11 / R12 处置（逐轮更新） |
| 152 | product-baseline | build wiring drift: test TUs include the Qt classes they use |  | 待 R5–R11 / R12 处置（逐轮更新） |
| 153 | product-baseline | build wiring drift: Q_OBJECT embeds have moc output available |  | 待 R5–R11 / R12 处置（逐轮更新） |
| 154 | product-baseline | Shell command ids all have help knowledge | test_help_coverage.cpp:172: FAILED: CHECK( globalHelpRegistry().find( (QString(QtPrivate::qMakeStringPrivate(u"" "command.%1"))).arg( id ) ) | 待 R5–R11 / R12 处置（逐轮更新） |
| 155 | product-baseline | Committed reference pages match regeneration byte-for-byte (zero-diff) | ?}, {?}, {?}, {?}, {?}, {?}, {?}, {?}, {?}, {?}, {?}, {?}, {?}, {?}, {?}, {?}, {?}, {?}, {?}, {?}, {?}, {?}, {?}, {?}, {?}, {?}, {?}, {?}, { | 待 R5–R11 / R12 处置（逐轮更新） |
| 156 | product-baseline | corpus: rs.spectralIndex disabled over empty workspace explains and suggests | test_ux_guidance_corpus.cpp:124: FAILED: CHECK_FALSE( g.available ) -> !true test_ux_guidance_corpus.cpp:125: FAILED: CHECK_FALSE( g.unavail | 待 R5–R11 / R12 处置（逐轮更新） |
| 157 | product-baseline | fault registry: payload is readable while armed | test_fault_registry.cpp:85: FAILED: REQUIRE( faultPayload( "seam.write" ).empty() ) -> false test cases: 1 \ | 1 failed |
| 158 | product-baseline | dataset manifest: valid baseline parses and tolerates unknown fields | test_contract_fuzz_data.cpp:66: FAILED: REQUIRE( result.has_value() ) -> false test cases: 1 \ | 1 failed |
| 159 | product-baseline | batch v2: HTML summary renders every row and escapes user text | test_lab_batch_v2.cpp:303: FAILED: REQUIRE( text.contains( QLatin1String( "<td>" ) + escapedName + QLatin1String( "</td>" ) ) ) -> false tes | 待 R5–R11 / R12 处置（逐轮更新） |
| 160 | product-baseline | lab --report exports json/md/html with runs and no secret leakage | test_lab_report_cli.cpp:138: FAILED: REQUIRE( envVars.value( QLatin1String( "SICNU_LAB_E2E_TOKEN" ) ).toString() == QLatin1String( "***" ) ) | 待 R5–R11 / R12 处置（逐轮更新） |
| 161 | product-baseline | favorite toggling writes settings a rebuilt panel reads back |  | 待 R5–R11 / R12 处置（逐轮更新） |
| 162 | fixture-path | The legacy sha256fl scheme keeps its documented fast-window semantics | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 163 | product-baseline | Scheduler-forming constructs are frozen to the audited allowlist | test_execution_authority_11.cpp:249: FAILED: REQUIRE( unlisted.empty() ) -> false with messages: NEW scheduler-forming construct outside the | 待 R5–R11 / R12 处置（逐轮更新） |
| 164 | product-baseline | M2-Challenge-1: Scratch tile sweeping and preservation matrix | test_chunk_adoption_11.cpp:1012: FAILED: CHECK( orphanedTiles == 0 ) -> 48 == 0 test cases:   1 \ | 0 passed \ |
| 165 | product-baseline | resume journal folds duplicates and reuses committed tiles | test_r35_t04_resume_store.cpp:265: FAILED: REQUIRE( out.result.tilesReused == 1 ) -> 0 == 1 test cases: 1 \ | 1 failed |
| 166 | product-baseline | resume journal torn tail truncates and resumes | test_r35_t04_resume_store.cpp:279: FAILED: REQUIRE( out.result.tilesReused == 1 ) -> 0 == 1 test cases: 1 \ | 1 failed |
| 167 | product-baseline | resume journal content-complete unterminated tail still truncates | test_r35_t04_resume_store.cpp:295: FAILED: REQUIRE( out.result.tilesReused == 1 ) -> 0 == 1 test cases: 1 \ | 1 failed |
| 168 | product-baseline | test_mosaic_quality::Quality: no dimensions provided -> neutral score | test_mosaic_quality.cpp:84: FAILED: CHECK( r.score == 1.0 ) -> 0.5 == 1.0 test cases: 1 \ | 1 failed |
| 169 | product-baseline | test_quality_mosaic_operator::QualityMosaic maps NaN-only bands back to the declared output NoData (#2103) | test_quality_mosaic_operator.cpp:430: FAILED: CHECK( band1[0] == Catch::Approx(-9999.0f) ) -> nanf == Approx( -9999.0 ) test cases:  1 \ | 0 |
| 170 | product-baseline | test_verification_failure_11::F3: out-of-range band index is a typed parameter refusal | test_verification_failure_11.cpp:160: FAILED: CHECK( ( code == "OutOfRange" \ | \ |
| 171 | product-baseline | committed contract graph snapshot mirrors the live surface | test_contract_cross_surface_11.cpp:420: FAILED: CHECK( expectedMissing.empty() ) -> false test cases:   1 \ | 0 passed \ |
| 172 | product-baseline | the drift classifier distinguishes payload moves from element changes | test_snapshot_drift_12.cpp:288: FAILED: CHECK( l.before == "src/a.cpp" ) -> ""src/a.cpp"" == "src/a.cpp" test_snapshot_drift_12.cpp:289: FAI | 待 R5–R11 / R12 处置（逐轮更新） |
| 173 | product-baseline | committed snapshots equal the fresh generation byte-for-byte | test_snapshot_gate_r4.cpp:121: FAILED: explicitly with messages: graph snapshot drift: snapshot schema: exp.contract.graph.v1 differences: 1 | 待 R5–R11 / R12 处置（逐轮更新） |
| 174 | product-baseline | plugin index fuzz: applyPins ignores hand-edited entries | test_contract_fuzz_payload.cpp:875: FAILED: CHECK( after == before ) -> { "id" : null } == | 待 R5–R11 / R12 处置（逐轮更新） |
| 175 | fixture-path | detection ensemble fuses member boxes into one WBF vector product | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 176 | fixture-path | detection ensemble refusals stay typed | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 177 | fixture-path | detection ensemble publishes an empty product when no member detects | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 178 | fixture-path | a sidecar failure restores the previous detection product intact | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 179 | fixture-path | a writer failure restores the previous detection product | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 180 | fixture-path | single-model detection runs stay behavior-compatible | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 181 | fixture-path | all-zero-weight detection ensembles refuse before any member forward (hardening 15/20) | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 182 | fixture-path | detection lane applies linear scale and offset exactly like the raster lane (hardening 15/20) | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 183 | product-baseline | scene ensemble combines member probabilities with weights | test_ensemble_scene.cpp:326: FAILED: REQUIRE_NOTHROW( result = sicnu::operators::runtime::runModelInference( request, context ) ) due to une | 待 R5–R11 / R12 处置（逐轮更新） |
| 184 | product-baseline | scene ensemble weighted_vote resolves ties to the lowest class | test_ensemble_scene.cpp:385: FAILED: REQUIRE_NOTHROW( sicnu::operators::runtime::runModelInference( request, context ) ) due to unexpected e | 待 R5–R11 / R12 处置（逐轮更新） |
| 185 | product-baseline | scene ensemble refusals stay typed | test_ensemble_scene.cpp:462: FAILED: REQUIRE_THROWS_WITH( sicnu::operators::runtime::runModelInference( requestFor( "rscene-dist", dir.fileP | 待 R5–R11 / R12 处置（逐轮更新） |
| 186 | fixture-path | ensemble derived output modes collapse the combined mean | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 187 | fixture-path | staging compression is byte-evidenced and value-preserving | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 188 | product-baseline | scene publish swap fault restores the previous artifact | test_ensemble_scene.cpp:997: FAILED: REQUIRE_NOTHROW( runScene() ) due to unexpected exception with message: InvalidInputData: ensemble mode | 待 R5–R11 / R12 处置（逐轮更新） |
| 189 | fixture-path | serial and bounded-parallel ensemble runs are bit-identical | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 190 | fixture-path | bounded admission proves the concurrency ceiling | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 191 | fixture-path | 8 concurrent ensemble runs conserve the VRAM ledger and leave no residue | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 192 | fixture-path | one member failure stops the run with zero residue | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 193 | fixture-path | mid-run cancellation leaves zero residue | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 194 | fixture-path | a sidecar failure restores the previous product instead of destroying it | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 195 | fixture-path | ensemble publish swap fault restores the parked pair and orphans are adopted | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 196 | fixture-path | R35-T02 WP18: parent cancellation exits ensemble member acquisition within a bound | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 197 | product-baseline | the mission family is wired into every surface | ../../mission-runtime-gate/tests/test_mission_runtime_parity.cpp:198: FAILED: CHECK( fileContains( (QString(QtPrivate::qMakeStringPrivate(u" | 待 R5–R11 / R12 处置（逐轮更新） |
| 198 | product-baseline | test_agentbench_corpus::the whole pack grades end-to-end with the pinned summary | test_agentbench_corpus.cpp:176: FAILED: CHECK( recovery["classification/ensemble-transient"] == 1.0 ) -> 0.0 == 1.0 with message: | 待 R5–R11 / R12 处置（逐轮更新） |
| 199 | product-baseline | test_agentbench_corpus::pack digests are stable across double runs and pinned | test_agentbench_corpus.cpp:190: FAILED: CHECK( fnv1a64( first.report->packDigest ) == 0x9428846e1d3f0771ull ) -> 11879804112917914214 (0xa4d | 待 R5–R11 / R12 处置（逐轮更新） |
| 200 | product-baseline | test_teaching_admin_script_adapters_r8::interpreter resolution skips an unusable first candidate | test_teaching_admin_script_adapters_r8.cpp:148: FAILED: REQUIRE( resolved != (QString(QtPrivate::qMakeStringPrivate(u"" "python3"))) ) -> { | 待 R5–R11 / R12 处置（逐轮更新） |
| 201 | product-baseline | teaching_foundation_e2e: E2E: shipped labs compile, validate and match the committed artifacts | ", "objective" : "掌握对比度拉伸与空间滤波两类基本增强方法：比较线性- 、百分比截断、标准差拉伸与直方图均衡化的效果差异，�- ��使用高斯平滑与 Sobel 算子体验平滑与锐化的作用。", "source_fingerprint" : "d4c9462c9f2 | 待 R5–R11 / R12 处置（逐轮更新） |
| 202 | product-baseline | Full shell: probe-refused open leaves the live session and its save target untouched | read_mutex_lock ??:? __cxa_finalize ??:? [test-crash] symbols for /usr/lib/libnvidia-glcore.so.620.85.02: _nv019glcore ??:? vk_optimusGetDev | 待 R5–R11 / R12 处置（逐轮更新） |
| 203 | product-baseline | Full shell: secondary view reopen keeps one engine view and a live sync | read_mutex_lock ??:? __cxa_finalize ??:? [test-crash] symbols for /usr/lib/libnvidia-glcore.so.620.85.02: _nv019glcore ??:? vk_optimusGetDev | 待 R5–R11 / R12 处置（逐轮更新） |
| 204 | product-baseline | Full shell: close honours the shutdown policy and the unsaved prompt | read_mutex_lock ??:? __cxa_finalize ??:? [test-crash] symbols for /usr/lib/libnvidia-glcore.so.620.85.02: _nv019glcore ??:? vk_optimusGetDev | 待 R5–R11 / R12 处置（逐轮更新） |
| 205 | product-baseline | Full shell: model device filters are truthful and status is prominent | read_mutex_lock ??:? __cxa_finalize ??:? [test-crash] symbols for /usr/lib/libnvidia-glcore.so.620.85.02: _nv019glcore ??:? vk_optimusGetDev | 待 R5–R11 / R12 处置（逐轮更新） |
| 206 | product-baseline | Dataset, experiment and run catalogs page beyond the first 500 rows | read_mutex_lock ??:? __cxa_finalize ??:? [test-crash] symbols for /usr/lib/libnvidia-glcore.so.620.85.02: _nv019glcore ??:? vk_optimusGetDev | 待 R5–R11 / R12 处置（逐轮更新） |
| 207 | product-baseline | Full shell: icon resources are linked into the shared shell | read_mutex_lock ??:? __cxa_finalize ??:? [test-crash] symbols for /usr/lib/libnvidia-glcore.so.620.85.02: _nv019glcore ??:? vk_optimusGetDev | 待 R5–R11 / R12 处置（逐轮更新） |
| 208 | product-baseline | Full shell: work panels share control sizing and toolbox actions follow selection | p:228 [test-crash] symbols for /usr/lib/libQt6Widgets.so.6.12.1: QFusionStyle::subControlRect(QStyle::ComplexControl, QStyleOptionComplex co | 待 R5–R11 / R12 处置（逐轮更新） |
| 209 | product-baseline | Full shell: UI scale drives ribbon and toolbar metrics | read_mutex_lock ??:? __cxa_finalize ??:? [test-crash] symbols for /usr/lib/libnvidia-glcore.so.620.85.02: _nv019glcore ??:? vk_optimusGetDev | 待 R5–R11 / R12 处置（逐轮更新） |
| 210 | product-baseline | concurrent infer on one shared plugin session is serialized (completion 13/15) | test_plugin_model_bridge.cpp:128: FAILED: REQUIRE( session ) -> 0 test cases: 1 \ | 1 failed |
| 211 | product-baseline | unload closes the barrier: a held bridge session refuses by generation, not by race (completion 13/15) | test_plugin_model_bridge.cpp:128: FAILED: REQUIRE( session ) -> 0 test cases: 1 \ | 1 failed |
| 212 | product-baseline | test_planner_handoff_e2e::Hostile proposals are rejected before any lowering can borrow authority | test_planner_handoff_e2e.cpp:313: FAILED: REQUIRE( outcome.accepted ) -> false test cases:  1 \ | 0 passed \ |
| 213 | product-baseline | test_preflight_golden::golden: safe run passes clean | test_preflight_golden.cpp:147: FAILED: REQUIRE( r.verdict == "ok" ) -> "requires_ack" == "ok" test cases:  1 \ | 0 passed \ |
| 214 | product-baseline | test_preflight_golden::golden: warn-list radiometric state is require_ack and ackable | test_preflight_golden.cpp:137: FAILED: REQUIRE( actual == expected ) -> { "SPF_QUALITY_UNKNOWN", "SPF_RADIOMETRIC_STATE_MISMATCH" } == { "SP | 待 R5–R11 / R12 处置（逐轮更新） |
| 215 | product-baseline | test_preflight_golden::golden: missing nir band is blocked | test_preflight_golden.cpp:137: FAILED: REQUIRE( actual == expected ) -> { "SPF_BAND_ROLE_MISSING", "SPF_QUALITY_UNKNOWN" } == { "SPF_BAND_RO | 待 R5–R11 / R12 处置（逐轮更新） |
| 216 | product-baseline | test_preflight_golden::golden: crs mismatch on a pair is blocked | test_preflight_golden.cpp:137: FAILED: REQUIRE( actual == expected ) -> { "SPF_CRS_MISMATCH", "SPF_QUALITY_UNKNOWN" } == { "SPF_CRS_MISMATCH | 待 R5–R11 / R12 处置（逐轮更新） |
| 217 | product-baseline | test_preflight_golden::golden: coarse resolution ratio is blocked | test_preflight_golden.cpp:137: FAILED: REQUIRE( actual == expected ) -> { "SPF_GRID_RESOLUTION_MISMATCH", "SPF_QUALITY_UNKNOWN" } == { "SPF_ | 待 R5–R11 / R12 处置（逐轮更新） |
| 218 | product-baseline | test_preflight_golden::golden: undeclared operator is require_ack | test_preflight_golden.cpp:137: FAILED: REQUIRE( actual == expected ) -> { "SPF_OPERATOR_UNKNOWN", "SPF_QUALITY_UNKNOWN" } == { "SPF_OPERATOR | 待 R5–R11 / R12 处置（逐轮更新） |
| 219 | product-baseline | test_preflight_golden::golden: temporal shortfall blocks | test_preflight_golden.cpp:137: FAILED: REQUIRE( actual == expected ) -> { "SPF_QUALITY_UNKNOWN", "SPF_TEMPORAL_SCENES_INSUFFICIENT" } == { " | 待 R5–R11 / R12 处置（逐轮更新） |
| 220 | product-baseline | test_runtime_python_channel_r4::Pool auto-heal replays an in-flight request onto the restarted worker | test_runtime_python_channel_r4.cpp:586: FAILED: {Unknown expression after the reported line} due to a fatal error condition: SIGSEGV - Segme | 待 R5–R11 / R12 处置（逐轮更新） |
| 221 | product-baseline | test_runtime_python_channel_r4::Pool replay answers recovered requests whose retry budget is exhausted | test_runtime_python_channel_r4.cpp:607: FAILED: {Unknown expression after the reported line} due to a fatal error condition: SIGSEGV - Segme | 待 R5–R11 / R12 处置（逐轮更新） |
| 222 | product-baseline | test_runtime_python_channel_r4::Recovery watchdog answers pending calls when the restarted worker never connects | test_runtime_python_channel_r4.cpp:624: FAILED: {Unknown expression after the reported line} due to a fatal error condition: SIGSEGV - Segme | 待 R5–R11 / R12 处置（逐轮更新） |
| 223 | product-baseline | test_runtime_python_channel_r4::acquireWorker is safe under concurrent worker loss and restart cycles (#1486) | test_runtime_python_channel_r4.cpp:667: FAILED: {Unknown expression after the reported line} due to a fatal error condition: SIGSEGV - Segme | 待 R5–R11 / R12 处置（逐轮更新） |
| 224 | product-baseline | test_parity_state_mirror_r4::SW-1: spectral panel renders the loaded table identity | test_parity_state_mirror_r4.cpp:331: FAILED: REQUIRE( loaded ) -> false with message: loader errorprovenance.createdAtMs: missing or not a n | 待 R5–R11 / R12 处置（逐轮更新） |
| 225 | product-baseline | test_parity_state_mirror_r4::SW-3: spectrum selection projects id and index | test_parity_state_mirror_r4.cpp:379: FAILED: REQUIRE( panel.setTablePath( tablePath ) ) -> false test cases: 1 \ | 1 failed |
| 226 | product-baseline | test_parity_state_mirror_r4::RS-2: clearing the summary empties every rendered block | test_parity_state_mirror_r4.cpp:441: FAILED: CHECK( status->text().isEmpty() ) -> false test cases:  1 \ | 0 passed \ |
| 227 | product-baseline | test_parity_state_mirror_r4::ES-0: empty state CTA honours visibility gating | test_parity_state_mirror_r4.cpp:627: FAILED: CHECK( spy.count() == 1 ) -> 2 == 1 test cases: 1 \ | 1 failed |
| 228 | product-baseline | test_parity_restore_failsafe_r4::TB-1: toolbar flow host mirrors visibility without touching actions | test_parity_restore_failsafe_r4.cpp:262: FAILED: CHECK( rightToggle->isChecked() ) -> false test_parity_restore_failsafe_r4.cpp:271: FAILED: | 待 R5–R11 / R12 处置（逐轮更新） |
| 229 | product-baseline | test_preflight_authority_invalidation::invalidateAsset: re-imported radiometric unit reaches preflight and the broker drops the stale bundle | test_preflight_authority_invalidation.cpp:312: FAILED: CHECK( radiometric->outcome == "finding" ) -> "insufficient_facts" == "finding" test_ | 待 R5–R11 / R12 处置（逐轮更新） |
| 230 | product-baseline | test_preflight_authority_invalidation::invalidateAllAssets: stale pass can never survive (pass pin dies with the passport) | test_preflight_authority_invalidation.cpp:504: FAILED: CHECK( before.verdict == "ok" ) -> "requires_ack" == "ok" test cases:  1 \ | 0 passed |
| 231 | product-baseline | test_preflight_authority_invalidation::notifyProjectSwitch: previous project's facts stop answering; new project's facts serve; no cross-project leakage | test_preflight_authority_invalidation.cpp:527: FAILED: REQUIRE( L.evaluate().verdict == "ok" ) -> "requires_ack" == "ok" test cases:  1 \ | 0 |
| 232 | product-baseline | test_preflight_authority_invalidation::notifyProjectSwitch A->B->A: returning to A serves the MUTATED passport, not the remembered original | test_preflight_authority_invalidation.cpp:562: FAILED: CHECK( hasCode( report, "SPF_RADIOMETRIC_STATE_MISMATCH" ) ) -> false test cases:  1 | 待 R5–R11 / R12 处置（逐轮更新） |
| 233 | product-baseline | test_preflight_authority_invalidation::setCapabilityFacts: operator removed by the new authority flips preflight to typed unknown — shared table, both consumers | test_preflight_authority_invalidation.cpp:602: FAILED: REQUIRE( L.evaluate().verdict == "ok" ) -> "requires_ack" == "ok" test cases:  1 \ | 0 |
| 234 | product-baseline | test_preflight_authority_invalidation::combined invalidation: asset seam + capability seam in one round move BOTH consumers (no partial staleness) | test_preflight_authority_invalidation.cpp:648: FAILED: REQUIRE( L.evaluate().verdict == "ok" ) -> "requires_ack" == "ok" test cases:  1 \ | 0 |
| 235 | product-baseline | test_preflight_authority_invalidation::broker and preflight project the SAME authority consistently | test_preflight_authority_invalidation.cpp:845: FAILED: REQUIRE( mismatches.size() == 1 ) -> 0 == 1 test cases:  1 \ | 0 passed \ |
| 236 | product-baseline | r5::sar_coregister output declares its NaN resampling voids | test_r5_nodata_contracts.cpp:373: FAILED: {Unknown expression after the reported line} due to unexpected exception with message: Computation | 待 R5–R11 / R12 处置（逐轮更新） |
| 237 | product-baseline | test_runtime_pool_recovery_r5::Socket EOF with a live worker recovers; the death-triggering control request ends typed | test_runtime_pool_recovery_r5.cpp:372: FAILED: {Unknown expression after the reported line} due to a fatal error condition: SIGSEGV - Segmen | 待 R5–R11 / R12 处置（逐轮更新） |
| 238 | product-baseline | test_runtime_pool_recovery_r5::Exhausting the crash budget retires the node and answers typed (no crash loop) | test_runtime_pool_recovery_r5.cpp:412: FAILED: {Unknown expression after the reported line} due to a fatal error condition: SIGSEGV - Segmen | 待 R5–R11 / R12 处置（逐轮更新） |
| 239 | product-baseline | test_runtime_pool_recovery_r5::Workers that keep serving earn crash budget back (dead-worker recycling) | test_runtime_pool_recovery_r5.cpp:536: FAILED: {Unknown expression after the reported line} due to a fatal error condition: SIGSEGV - Segmen | 待 R5–R11 / R12 处置（逐轮更新） |
| 240 | product-baseline | test_runtime_pool_recovery_r5::Retiring a node answers requests recovered by EARLIER cycles (pre-connect death streak) | test_runtime_pool_recovery_r5.cpp:660: FAILED: {Unknown expression after the reported line} due to a fatal error condition: SIGSEGV - Segmen | 待 R5–R11 / R12 处置（逐轮更新） |
| 241 | product-baseline | test_runtime_pool_recovery_r5::A restarted worker that never connects hits the typed restart watchdog | test_runtime_pool_recovery_r5.cpp:840: FAILED: {Unknown expression after the reported line} due to a fatal error condition: SIGSEGV - Segmen | 待 R5–R11 / R12 处置（逐轮更新） |
| 242 | product-baseline | test_runtime_pool_recovery_r5::Repeated real recovery cycles leak no fds, zombies or workers | test_runtime_pool_recovery_r5.cpp:870: FAILED: {Unknown expression after the reported line} due to a fatal error condition: SIGSEGV - Segmen | 待 R5–R11 / R12 处置（逐轮更新） |
| 243 | product-baseline | test_verifier_drift_14::verifier14 drift: the mirrored fact vocabulary still matches the harness table | test_verifier_drift_14.cpp:207: FAILED: REQUIRE( onlyInHarness.empty() ) -> false with messages: keys only in harness kFactKeys: source_kind | 待 R5–R11 / R12 处置（逐轮更新） |
| 244 | product-baseline | test_verifier_adversarial_14::adversarial G-8e: the evidence-byte budget distrusts an oversized record | test_verifier_adversarial_14.cpp:529: FAILED: REQUIRE( report.results[0].status == CheckStatus::Indeterminate ) -> 1 == 2 test cases: 1 \ | 1 |
| 245 | product-baseline | test_teaching_admin_checkpoint_stamp_r16_c_t06::checkpoint stamp rejects a middle-only content swap (fixed-stride interior sampling) | test_teaching_admin_checkpoint_stamp_r16_c_t06.cpp:397: FAILED: CHECK( second.resumed == 0 ) -> 1 == 0 test_teaching_admin_checkpoint_stamp_ | 待 R5–R11 / R12 处置（逐轮更新） |
| 246 | product-baseline | test_teaching_admin_rubric_weights_r16_c_t06::finite positive weights still validate (no over-rejection) | test_teaching_admin_rubric_weights_r16_c_t06.cpp:189: FAILED: CHECK( validateProcessRubric( processRubric( 10.0, 10.0, QJsonArray{ stageCrit | 待 R5–R11 / R12 处置（逐轮更新） |
| 247 | product-baseline | test_r15_E_batch_refusal_accounting::a non-batch JSON document is refused, never summarized as empty | test_r15_E_batch_refusal_accounting.cpp:296: FAILED: CHECK( error.contains( (QString(QtPrivate::qMakeStringPrivate(u"" "rows"))) ) ) -> fals | 待 R5–R11 / R12 处置（逐轮更新） |
| 248 | fixture-path | R21-B e2e: import → dataset → inference → run/lineage → bundle replay | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 249 | product-baseline | R21-B e2e: failed inference leaves no half product | test_r21_b_end_to_end.cpp:287: FAILED: REQUIRE_THROWS_AS( engine.run( inputPath.toStdString(), {}, refused.toStdString(), context ), sicnu:: | 待 R5–R11 / R12 处置（逐轮更新） |
| 250 | product-baseline | promotion reports a failed source-asset link instead of silent success (#1702) | test_r22_data_security_consistency.cpp:542: FAILED: REQUIRE( ok.has_value() ) -> false test cases: 1 \ | 1 failed |
| 251 | product-baseline | chatty jobs keep bounded logLines with drop accounting (#1705) | test_r22_agent_job_logs.cpp:81: FAILED: CHECK( snap->logLines.size() == 10'000 ) -> 9999 (0x270f) == 10000 (0x2710) test_r22_agent_job_logs. | 待 R5–R11 / R12 处置（逐轮更新） |
| 252 | product-baseline | a timed-out plugin load leaves no ghost py: algorithm (#1691) | test_r22_agent_ghost_algo.cpp:111: FAILED: CHECK( error.contains( (QString(QtPrivate::qMakeStringPrivate(u"" "initialization failed"))) ) ) | 待 R5–R11 / R12 处置（逐轮更新） |
| 253 | fixture-path | r24_b_detection_nodata::detection lane feeds declared NoData sentinels as zero, not raw (raster-lane parity, R24-B) | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 254 | fixture-path | r24_b_detection_nodata::detection lane leaves sentinel-free rasters untouched (control) | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 255 | product-baseline | r24_b_metamorphic::a valid tail batch survives trailing all-NoData tiles (R24-B, R1 tail-batch fix) | test_r24_b_metamorphic.cpp:200: FAILED: CHECK( classZero > 0 ) -> 0 > 0 test_r24_b_metamorphic.cpp:201: FAILED: CHECK( classOne > 0 ) | 待 R5–R11 / R12 处置（逐轮更新） |
| 256 | product-baseline | r24_b_metamorphic::classification labels are invariant under tile size, feathering and re-runs (R24-B metamorphic) | test_r24_b_metamorphic.cpp:305: FAILED: CHECK( std::find( reference.begin(), reference.end(), 2 ) != reference.end() ) -> {?} != {?} test ca | 待 R5–R11 / R12 处置（逐轮更新） |
| 257 | product-baseline | rs:temporal_smooth E2E: dated stack to smoothed bands, reproducible | test_r24_a_e2e_temporal.cpp:155: FAILED: CHECK( noData == Catch::Approx( -9999.0 ) ) -> nan == Approx( -9999.0 ) test cases:  1 \ | 0 passed |
| 258 | product-baseline | test_r25_b_import_preflight::import preflight does not refuse a directory product root | test_r25_b_import_preflight.cpp:388: FAILED: REQUIRE( report.completeness == (QString(QtPrivate::qMakeStringPrivate(u"" "complete"))) ) -> { | 待 R5–R11 / R12 处置（逐轮更新） |
| 259 | product-baseline | test_r25_d_cartography_dock::export and produce gating follows draft/composed readiness | test_r25_d_cartography_dock.cpp:97: FAILED: CHECK( exportBtn->isEnabled() ) -> false test cases:  1 \ | 0 passed \ |
| 260 | product-baseline | test_r27_t03_dock_lifecycle::r27/t03 dock: armRepairApproval is honest about garbage (#1760) | test_r27_t03_dock_lifecycle.cpp:190: FAILED: CHECK( dock.armRepairApproval(fatWindow, 1000) == "APPROVAL_TTL_EXCESSIVE" ) -> "APPROVAL_MALFO | 待 R5–R11 / R12 处置（逐轮更新） |
| 261 | product-baseline | test_r27_t03_secret_redaction::hyphen key spellings are redacted (#1762) | test_r27_t03_secret_redaction.cpp:31: FAILED: CHECK( isSecretKey( "tokenize" ) ) -> false test cases:  1 \ | 0 passed \ |
| 262 | product-baseline | test_r27_t05_grader_window::"#1744 loader rejects windows on the passing side or straddling the band" | test_r27_t05_grader_window.cpp:292: FAILED: CHECK( GradingRubric::fromJson( windowRubricJson( "equals", 0.85, 0.0, 0.60, 0.70 ), err ) .has_ | 待 R5–R11 / R12 处置（逐轮更新） |
| 263 | product-baseline | ROI spectrum re-invoke releases the abandoned tool deferred, exactly once (#1745) | read_mutex_lock ??:? __cxa_finalize ??:? [test-crash] symbols for /usr/lib/libnvidia-glcore.so.620.85.02: _nv019glcore ??:? vk_optimusGetDev | 待 R5–R11 / R12 处置（逐轮更新） |
| 264 | fixture-path | swarm OPS-RT-1: an ensemble member declaring a derived output contract is refused before any member forward | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 265 | fixture-path | swarm OPS-RT-4: a raster ensemble refuses a member class-vocabulary disagreement and honors a shared one | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | R2–R3 已清偿（CMake 注入 SICNU_SOURCE_DIR + 测试改读注入值；CTest 定向复跑绿） |
| 266 | product-baseline | AG-M-6: unknown colorbar ramp refuses; explicit stops still win | test_swarm_fix_agent_cartography.cpp:546: FAILED: REQUIRE( sicnu::agent::cartography::applyComponentDefaults( componentItem, &error ) ) -> f | 待 R5–R11 / R12 处置（逐轮更新） |
| 267 | product-baseline | APP-R-2: canvas Run syncs the canvas definition into the runtime session | test_swarm_fix_app.cpp:355: FAILED: CHECK( idleSteps.contains( (QString(QtPrivate::qMakeStringPrivate(u"" "step_a"))) ) ) -> false test case | 待 R5–R11 / R12 处置（逐轮更新） |
| 268 | product-baseline | APP-S-2: cancelActiveRun keeps the tracked ids armed for the terminal callback | test_swarm_fix_app.cpp:391: FAILED: CHECK_FALSE( controller.isRunInFlight() ) -> !true test cases: 1 \ | 1 failed |
| 269 | product-baseline | WFC-3: the data family refuses unknown flags and a trailing value flag | test_swarm_fix_workflow_cli.cpp:343: FAILED: CHECK( result.output.find( "--bytes needs a value" ) != std::string::npos ) -> 1844674407370955 | 待 R5–R11 / R12 处置（逐轮更新） |
| 270 | product-baseline | a scene without NIR blocks preflight and the session refuses to execute | test_r28_t03_production_seams.cpp:298: FAILED: REQUIRE( result.stopReason == stop_reasons::kPreflightBlocked ) -> "INVALID_PLAN" == "PREFLIG | 待 R5–R11 / R12 处置（逐轮更新） |
| 271 | product-baseline | executor cancel reaches the engine and reports a cancelled outcome |  | 待 R5–R11 / R12 处置（逐轮更新） |
| 272 | product-baseline | test_r30_t07_gui::R30-T07 G3: matrix shows typed missing metrics and navigable pages | test_r30_t07_gui.cpp:910: FAILED: CHECK( cell.value( (QString(QtPrivate::qMakeStringPrivate(u"" "kind"))) ).toString() == (QString(QtPrivate | 待 R5–R11 / R12 处置（逐轮更新） |
| 273 | product-baseline | test_r31_t01_model_identity::R31-T01 WP15: directed unload understands package and load identities | test_r31_t01_model_identity.cpp:190: FAILED: CHECK( registry.cachedSessionCount() == 1 ) -> 2 == 1 test_r31_t01_model_identity.cpp:193: FAIL | 待 R5–R11 / R12 处置（逐轮更新） |
| 274 | python-env | r31_t02::R31-T02 core: ExternalProcess live Python GDAL/NumPy 4x3 GeoTIFF NDVI | ExternalProcess 取 SICNU_PYTHON_EXECUTABLE(3.12 无 osgeo)，宿主 python3(3.14) 有 osgeo | R4 已清偿（探针失败回退宿主 python3；CTest 绿） |
| 275 | product-baseline | r32_t05_dock::"#2073: a dock without project context refuses honestly and stays recoverable" | test_r32_t05_agent_dock.cpp:182: FAILED: CHECK( input->toPlainText() == (QString(QtPrivate::qMakeStringPrivate(u"" "NDVI analysis"))) ) -> { | 待 R5–R11 / R12 处置（逐轮更新） |
| 276 | product-baseline | r32_t05_dock::"#2074: a destroyed DataManager owner cannot be dereferenced through the dock" | test_r32_t05_agent_dock.cpp:265: FAILED: CHECK( input->toPlainText() == (QString(QtPrivate::qMakeStringPrivate(u"" "after owner destruction" | 待 R5–R11 / R12 处置（逐轮更新） |
| 277 | product-baseline | test_operators_swarm_p2_misc::F-S-operators-rs-07-02: recode refuses palette targets outside 16-bit range | test_operators_swarm_p2_misc.cpp:106: FAILED: {Unknown expression after the reported line} due to unexpected exception with message: Invalid | 待 R5–R11 / R12 处置（逐轮更新） |
| 278 | product-baseline | GCP .points: unparseable row is skipped, not stored at the origin [R1-app-P2-07] | test_app_swarm_w1_10.cpp:88: FAILED: REQUIRE( rsLoadGcpPointsFile( path, QgsCoordinateReferenceSystem(), loaded ) ) -> false test cases: 1 \ | 待 R5–R11 / R12 处置（逐轮更新） |
| 279 | product-baseline | DatasetStore: latestAnnotationTip picks the newest chain tip [F-S-dataset-02-01] | test_data_swarm_w1_15.cpp:175: FAILED: REQUIRE( store.addAnnotation( older ).has_value() ) -> false test cases: 1 \ | 1 failed |
| 280 | product-baseline | environment stamping is structural and the target-scan finaliser stays last | test_buildci_swarm_w2b_32.cpp:60: FAILED: CHECK( text.indexOf( (QString(QtPrivate::qMakeStringPrivate(u"" "sicnu_add_test("))), qmlPos ) < 0 | 待 R5–R11 / R12 处置（逐轮更新） |
| 281 | python-env | check_braces: comments and character literals do not affect balance [R1-scripts-P3-07] | QProcess 起 PATH python3(3.14) 继承 3.12 PYTHONHOME/PYTHONPATH → SRE MAGIC mismatch | R4 已清偿（hostPythonEnvironment() 剥 PYTHONHOME/PYTHONPATH；CTest 绿） |
| 282 | python-env | spectral library check: single-entry families report a validation problem [R1-data-P3-01] | QProcess 起 PATH python3(3.14) 继承 3.12 PYTHONHOME/PYTHONPATH → SRE MAGIC mismatch | R4 已清偿（hostPythonEnvironment() 剥 PYTHONHOME/PYTHONPATH；CTest 绿） |
| 283 | python-env | spectral library generator emits schema-conformant root keys [F-O-data-misc-01-05] | QProcess 起 PATH python3(3.14) 继承 3.12 PYTHONHOME/PYTHONPATH → SRE MAGIC mismatch | R4 已清偿（hostPythonEnvironment() 剥 PYTHONHOME/PYTHONPATH；CTest 绿） |
| 284 | python-env | python operator demo: publication count reaches the message bar [R1-_longtail-P3-45] | QProcess 起 PATH python3(3.14) 继承 3.12 PYTHONHOME/PYTHONPATH → SRE MAGIC mismatch | R4 已清偿（hostPythonEnvironment() 剥 PYTHONHOME/PYTHONPATH；CTest 绿） |
| 285 | python-env | snapshot diff ref: wrongly typed schema members raise ValueError not AttributeError [R1-_longtail-P3-47] | QProcess 起 PATH python3(3.14) 继承 3.12 PYTHONHOME/PYTHONPATH → SRE MAGIC mismatch | R4 已清偿（hostPythonEnvironment() 剥 PYTHONHOME/PYTHONPATH；CTest 绿） |
| 286 | python-env | audit i18n strings: --auto without ripgrep fails clean, no dead regex, no leaked handle [R1-scripts-P3-10] | QProcess 起 PATH python3(3.14) 继承 3.12 PYTHONHOME/PYTHONPATH → SRE MAGIC mismatch | R4 已清偿（hostPythonEnvironment() 剥 PYTHONHOME/PYTHONPATH；CTest 绿） |
| 287 | python-env | perf observatory compare: missing wall_ms is no data, workload-less records are skipped [R1-scripts-P3-09] | QProcess 起 PATH python3(3.14) 继承 3.12 PYTHONHOME/PYTHONPATH → SRE MAGIC mismatch | R4 已清偿（hostPythonEnvironment() 剥 PYTHONHOME/PYTHONPATH；CTest 绿） |
| 288 | python-env | benchmark harness: cancelling polls are paced and the workdir is cleaned [R1-scripts-P3-08] | QProcess 起 PATH python3(3.14) 继承 3.12 PYTHONHOME/PYTHONPATH → SRE MAGIC mismatch | R4 已清偿（hostPythonEnvironment() 剥 PYTHONHOME/PYTHONPATH；CTest 绿） |
| 289 | python-env | lab registry gate: malformed steps are typed violations [F-O-data-labs-02-01] | QProcess 起 PATH python3(3.14) 继承 3.12 PYTHONHOME/PYTHONPATH → SRE MAGIC mismatch | R4 已清偿（hostPythonEnvironment() 剥 PYTHONHOME/PYTHONPATH；CTest 绿） |
| 290 | python-env | LabSpec schema makes steps conditional on the guided-walk version [F-O-data-labs-02-01] | QProcess 起 PATH python3(3.14) 继承 3.12 PYTHONHOME/PYTHONPATH → SRE MAGIC mismatch | R4 已清偿（hostPythonEnvironment() 剥 PYTHONHOME/PYTHONPATH；CTest 绿） |
| 291 | python-env | lab registry gate: corrupt lab JSON is a typed violation, not a traceback [R1-scripts-P3-13] | QProcess 起 PATH python3(3.14) 继承 3.12 PYTHONHOME/PYTHONPATH → SRE MAGIC mismatch | R4 已清偿（hostPythonEnvironment() 剥 PYTHONHOME/PYTHONPATH；CTest 绿） |
| 292 | python-env | mcp stdio check: failure path kills and reaps a SIGTERM-ignoring child [R1-scripts-P3-12] | QProcess 起 PATH python3(3.14) 继承 3.12 PYTHONHOME/PYTHONPATH → SRE MAGIC mismatch | R4 已清偿（hostPythonEnvironment() 剥 PYTHONHOME/PYTHONPATH；CTest 绿） |
| 293 | python-env | merge registration integrity: nested-paren one-line ifs keep correct depth attribution [R1-scripts-P3-14] | QProcess 起 PATH python3(3.14) 继承 3.12 PYTHONHOME/PYTHONPATH → SRE MAGIC mismatch | R4 已清偿（hostPythonEnvironment() 剥 PYTHONHOME/PYTHONPATH；CTest 绿） |
| 294 | python-env | translation freshness parser: quoted CMake arguments preserve the lupdate scope [R1-scripts-P3-15] | QProcess 起 PATH python3(3.14) 继承 3.12 PYTHONHOME/PYTHONPATH → SRE MAGIC mismatch | R4 已清偿（hostPythonEnvironment() 剥 PYTHONHOME/PYTHONPATH；CTest 绿） |
| 295 | python-env | merge loss audit: negative --max-merges is refused [R1-scripts-P3-20] | QProcess 起 PATH python3(3.14) 继承 3.12 PYTHONHOME/PYTHONPATH → SRE MAGIC mismatch | R4 已清偿（hostPythonEnvironment() 剥 PYTHONHOME/PYTHONPATH；CTest 绿） |
| 296 | python-env | narrow targets: ctest registration command names are unique [R1-scripts-P3-18] | QProcess 起 PATH python3(3.14) 继承 3.12 PYTHONHOME/PYTHONPATH → SRE MAGIC mismatch | R4 已清偿（hostPythonEnvironment() 剥 PYTHONHOME/PYTHONPATH；CTest 绿） |
| 297 | python-env | narrow targets: helper discovery binds the registered parameter [R1-scripts-P3-19] | QProcess 起 PATH python3(3.14) 继承 3.12 PYTHONHOME/PYTHONPATH → SRE MAGIC mismatch | R4 已清偿（hostPythonEnvironment() 剥 PYTHONHOME/PYTHONPATH；CTest 绿） |
| 298 | python-env | resource_guard: staged name collisions are not lock conflicts [R1-scripts-P3-21] | QProcess 起 PATH python3(3.14) 继承 3.12 PYTHONHOME/PYTHONPATH → SRE MAGIC mismatch | R4 已清偿（hostPythonEnvironment() 剥 PYTHONHOME/PYTHONPATH；CTest 绿） |
| 299 | python-env | review_pack: unused EXIT_FAILURE is not imported [R1-scripts-P3-22] | QProcess 起 PATH python3(3.14) 继承 3.12 PYTHONHOME/PYTHONPATH → SRE MAGIC mismatch | R4 已清偿（hostPythonEnvironment() 剥 PYTHONHOME/PYTHONPATH；CTest 绿） |
| 300 | python-env | mutation_checks: trailing --filter is a usage error [R1-scripts-P3-27] | QProcess 起 PATH python3(3.14) 继承 3.12 PYTHONHOME/PYTHONPATH → SRE MAGIC mismatch | R4 已清偿（hostPythonEnvironment() 剥 PYTHONHOME/PYTHONPATH；CTest 绿） |
| 301 | python-env | merge loss audit test: unused os import is gone [R1-scripts-P3-23] | QProcess 起 PATH python3(3.14) 继承 3.12 PYTHONHOME/PYTHONPATH → SRE MAGIC mismatch | R4 已清偿（hostPythonEnvironment() 剥 PYTHONHOME/PYTHONPATH；CTest 绿） |
| 302 | python-env | export lab map MCP: empty content and broken pipe are typed failures [R1-scripts-P3-28] | QProcess 起 PATH python3(3.14) 继承 3.12 PYTHONHOME/PYTHONPATH → SRE MAGIC mismatch | R4 已清偿（hostPythonEnvironment() 剥 PYTHONHOME/PYTHONPATH；CTest 绿） |
| 303 | python-env | exprs new plugin: native entrypoint suffix follows the platform [R1-scripts-P3-25] | QProcess 起 PATH python3(3.14) 继承 3.12 PYTHONHOME/PYTHONPATH → SRE MAGIC mismatch | R4 已清偿（hostPythonEnvironment() 剥 PYTHONHOME/PYTHONPATH；CTest 绿） |
| 304 | python-env | perf report: schema-matching record without workload is skipped [R1-scripts-P3-32] | QProcess 起 PATH python3(3.14) 继承 3.12 PYTHONHOME/PYTHONPATH → SRE MAGIC mismatch | R4 已清偿（hostPythonEnvironment() 剥 PYTHONHOME/PYTHONPATH；CTest 绿） |
| 305 | python-env | function template generator: operator variants survive list quoting [R1-scripts-P3-17] | QProcess 起 PATH python3(3.14) 继承 3.12 PYTHONHOME/PYTHONPATH → SRE MAGIC mismatch | R4 已清偿（hostPythonEnvironment() 剥 PYTHONHOME/PYTHONPATH；CTest 绿） |
| 306 | python-env | verification ladder: unknown lanes fail before --until filtering [R1-scripts-P3-29] | QProcess 起 PATH python3(3.14) 继承 3.12 PYTHONHOME/PYTHONPATH → SRE MAGIC mismatch | R4 已清偿（hostPythonEnvironment() 剥 PYTHONHOME/PYTHONPATH；CTest 绿） |
| 307 | product-baseline | decision record: empty selected object is rejected [F-S-agent-loop-01-04] | test_agent_swarm_w4_13.cpp:170: FAILED: CHECK_FALSE( sicnu::agent_loop::DecisionRecord::fromJson( doc, &error ).has_value() ) -> !true test_ | 待 R5–R11 / R12 处置（逐轮更新） |
| 308 | source-root-env | test_processing_swarm_w4_43::W4-43 radiometric QA guards flag indexing and null buffers | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | R2–R3 已清偿（SicnuTestEnv 注入 SICNU_SOURCE_DIR；36/36 绿） |
| 309 | source-root-env | test_processing_swarm_w4_43::W4-43 radiometric transition records the implemented generic TOA formula | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | R2–R3 已清偿（SicnuTestEnv 注入 SICNU_SOURCE_DIR；36/36 绿） |
| 310 | source-root-env | test_processing_swarm_w4_43::W4-43 matcher continues pyramid after unusable coarse levels | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | R2–R3 已清偿（SicnuTestEnv 注入 SICNU_SOURCE_DIR；36/36 绿） |
| 311 | source-root-env | test_processing_swarm_w4_43::W4-43 registration quality is honest for zero inliers and non-finite samples | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | R2–R3 已清偿（SicnuTestEnv 注入 SICNU_SOURCE_DIR；36/36 绿） |
| 312 | source-root-env | test_processing_swarm_w4_43::W4-43 RPC affine fit normalizes coordinate scale | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | R2–R3 已清偿（SicnuTestEnv 注入 SICNU_SOURCE_DIR；36/36 绿） |
| 313 | source-root-env | test_processing_swarm_w4_43::W4-43 SAR calibration writes the selected band and avoids misleading incidence metadata | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | R2–R3 已清偿（SicnuTestEnv 注入 SICNU_SOURCE_DIR；36/36 绿） |
| 314 | source-root-env | test_processing_swarm_w4_43::W4-43 SAR complex tile access is bounds asserted | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | R2–R3 已清偿（SicnuTestEnv 注入 SICNU_SOURCE_DIR；36/36 绿） |
| 315 | source-root-env | test_processing_swarm_w4_43::W4-43 geocoding RTC factor uses the acute incidence domain | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | R2–R3 已清偿（SicnuTestEnv 注入 SICNU_SOURCE_DIR；36/36 绿） |
| 316 | source-root-env | test_processing_swarm_w4_43::W4-43 InSAR coregistration reports an arithmetic mean peak ratio | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | R2–R3 已清偿（SicnuTestEnv 注入 SICNU_SOURCE_DIR；36/36 绿） |
| 317 | source-root-env | test_processing_swarm_w4_43::W4-43 SAR metadata trims whitespace-bearing declarations | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | R2–R3 已清偿（SicnuTestEnv 注入 SICNU_SOURCE_DIR；36/36 绿） |
| 318 | source-root-env | test_processing_swarm_w4_43::W4-43 SAR pair network documentation matches list-order pairing | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | R2–R3 已清偿（SicnuTestEnv 注入 SICNU_SOURCE_DIR；36/36 绿） |
| 319 | source-root-env | test_processing_swarm_w4_43::W4-43 SAR ratio rejects negative power samples | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | R2–R3 已清偿（SicnuTestEnv 注入 SICNU_SOURCE_DIR；36/36 绿） |
| 320 | source-root-env | test_processing_swarm_w4_43::W4-43 speckle method parser tolerates a null ok out-pointer | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | R2–R3 已清偿（SicnuTestEnv 注入 SICNU_SOURCE_DIR；36/36 绿） |
| 321 | source-root-env | test_processing_swarm_w4_43::W4-43 acquisition time parser rejects signed numeric fields | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | R2–R3 已清偿（SicnuTestEnv 注入 SICNU_SOURCE_DIR；36/36 绿） |
| 322 | source-root-env | test_processing_swarm_w4_43::W4-43 topographic phase owns one wrapping implementation and no dead stats struct | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | R2–R3 已清偿（SicnuTestEnv 注入 SICNU_SOURCE_DIR；36/36 绿） |
| 323 | source-root-env | test_processing_swarm_w4_43::W4-43 unwrap provider validates output size before allocation | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | R2–R3 已清偿（SicnuTestEnv 注入 SICNU_SOURCE_DIR；36/36 绿） |
| 324 | source-root-env | test_processing_swarm_w4_43::W4-43 Landsat role fallback documentation matches implementation | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | R2–R3 已清偿（SicnuTestEnv 注入 SICNU_SOURCE_DIR；36/36 绿） |
| 325 | source-root-env | test_processing_swarm_w4_43::W4-43 STARFM spatial decay is an effective exponent and speculative classes field is gone | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | R2–R3 已清偿（SicnuTestEnv 注入 SICNU_SOURCE_DIR；36/36 绿） |
| 326 | source-root-env | test_processing_swarm_w4_43::W4-43 spectral anomaly covariance finalization validates matrix shape | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | R2–R3 已清偿（SicnuTestEnv 注入 SICNU_SOURCE_DIR；36/36 绿） |
| 327 | source-root-env | test_processing_swarm_w4_43::W4-43 detection scratch honors reserve-capacity callers | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | R2–R3 已清偿（SicnuTestEnv 注入 SICNU_SOURCE_DIR；36/36 绿） |
| 328 | source-root-env | test_processing_swarm_w4_43::W4-43 hybrid similarity invalidates every metric together | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | R2–R3 已清偿（SicnuTestEnv 注入 SICNU_SOURCE_DIR；36/36 绿） |
| 329 | source-root-env | test_processing_swarm_w4_43::W4-43 spectral index sentinel comment no longer misstates normalizedDifference | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | R2–R3 已清偿（SicnuTestEnv 注入 SICNU_SOURCE_DIR；36/36 绿） |
| 330 | source-root-env | test_processing_swarm_w4_43::W4-43 sensor profiles reject non-finite wavelength and FWHM | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | R2–R3 已清偿（SicnuTestEnv 注入 SICNU_SOURCE_DIR；36/36 绿） |
| 331 | source-root-env | test_processing_swarm_w4_43::W4-43 local RX bounds outer windows and caps reserve size | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | R2–R3 已清偿（SicnuTestEnv 注入 SICNU_SOURCE_DIR；36/36 绿） |
| 332 | source-root-env | W4-46 markdown export uses variable-width code spans | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | R2–R3 已清偿（SicnuTestEnv 注入 SICNU_SOURCE_DIR；36/36 绿） |
| 333 | source-root-env | W4-46 descriptor normalization and tri-state metadata | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | R2–R3 已清偿（SicnuTestEnv 注入 SICNU_SOURCE_DIR；36/36 绿） |
| 334 | source-root-env | W4-46 validator accepts mixed-case temporal task family | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | R2–R3 已清偿（SicnuTestEnv 注入 SICNU_SOURCE_DIR；36/36 绿） |
| 335 | source-root-env | W4-46 meta catalog writes are staged and atomic | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | R2–R3 已清偿（SicnuTestEnv 注入 SICNU_SOURCE_DIR；36/36 绿） |
| 336 | source-root-env | W4-46 atomic adapter shares scalar and file-format interpretation | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | R2–R3 已清偿（SicnuTestEnv 注入 SICNU_SOURCE_DIR；36/36 绿） |
| 337 | source-root-env | W4-46 fused planner restarts at current step and does not stop at two | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | R2–R3 已清偿（SicnuTestEnv 注入 SICNU_SOURCE_DIR；36/36 绿） |
| 338 | source-root-env | W4-46 worker completion contracts honor cancellation and lifetime | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | R2–R3 已清偿（SicnuTestEnv 注入 SICNU_SOURCE_DIR；36/36 绿） |
| 339 | source-root-env | W4-46 provider cardinality and cancellation types are explicit | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | R2–R3 已清偿（SicnuTestEnv 注入 SICNU_SOURCE_DIR；36/36 绿） |
| 340 | source-root-env | W4-46 schema rejects malformed bounding boxes and non-finite numerics | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | R2–R3 已清偿（SicnuTestEnv 注入 SICNU_SOURCE_DIR；36/36 绿） |
| 341 | source-root-env | W4-46 task center ownership, staging, cancel reason, and fused autoload contracts | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | R2–R3 已清偿（SicnuTestEnv 注入 SICNU_SOURCE_DIR；36/36 绿） |
| 342 | source-root-env | W4-46 GDAL stream tiles are fully initialized and band contract is fail-closed | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | R2–R3 已清偿（SicnuTestEnv 注入 SICNU_SOURCE_DIR；36/36 绿） |
| 343 | source-root-env | W4-46 staged raster publication includes sidecars | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | R2–R3 已清偿（SicnuTestEnv 注入 SICNU_SOURCE_DIR；36/36 绿） |
| 344 | product-baseline | test_buildci_swarm_w6b_06::snapshot diff reference output pinned to the shared contract [F-O-tools-packaging-02-05] | test_buildci_swarm_w6b_06.cpp:138: FAILED: CHECK( actual == expected ) -> {  } == { 's', 'n', 'a', 'p', 's', 'h', 'o', 't', ' ', 's', 'c', ' | 待 R5–R11 / R12 处置（逐轮更新） |
| 345 | product-baseline | test_buildci_swarm_w6b_47::lab pack sensor truth matches generated SAR and hyperspectral fixtures [F-O-scripts-03-07] | test_buildci_swarm_w6b_47.cpp:36: FAILED: CHECK( script.contains( (QString(QtPrivate::qMakeStringPrivate(u"" "hyperspectral scene 128x128 wi | 待 R5–R11 / R12 处置（逐轮更新） |
| 346 | product-baseline | test_buildci_swarm_w6b_55::minute-scale direct add_test gates carry explicit slow tier labels [F-O-build-tests-registration-04-04] | test_buildci_swarm_w6b_55.cpp:300: FAILED: CHECK( missingLabels.isEmpty() ) -> false with message: test_i18n_string_audit | 待 R5–R11 / R12 处置（逐轮更新） |
| 347 | product-baseline | schema_drift_scan | analyzed 112 tool classes across 35 files DRIFT VIOLATIONS: src/agent/spatial_tools/notifications_tool.cpp::NotificationsTool reads undeclar | 待 R5–R11 / R12 处置（逐轮更新） |
| 348 | product-baseline | test_i18n_string_audit | i18n 脚本把无花括号 if 条件里的 objectName 与下一行 setText/addAction 合并误判 hard_en=3 | 已清偿（3 处 if 体补花括号，gate/baseline 未改，oracle 零弱化；CTest 绿） |
| 349 | product-baseline | test_xui01_icons_consistency | _unlink_all' has no constant kLinkUnlinkAll — regenerate sicnu_icons.h ✗ alias 'link_visibility' has no constant kLinkVisibility — regenerat | 待 R5–R11 / R12 处置（逐轮更新） |
| 350 | product-baseline | test_xui02_theme_scaling_bypass | X-UI-02 FAIL — 1 drift(s): ✗ src/app/classification/rs_classify_flowchart_widget.cpp: stylesheet_font shrank 5 -> 0 — debt repaid! update to | 待 R5–R11 / R12 处置（逐轮更新） |
| 351 | python-env | test_offline_bundle_libraries | shell 测试内 python3(3.14) 继承 PYTHONHOME(3.12) → SRE mismatch / hashlib 冲突 | R4 已清偿（tests/test_offline_bundle_libraries.sh 顶部 unset 三变量；CTest 绿） |
| 352 | product-baseline | test_r23_b_provider_stub_compile | :CudaFreeGuard::CudaFreeGuard(const sicnu::operators::runtime::{anonymous}::TensorRtRuntime::infer(const cv::Mat&)::CudaFreeGuard&)’ (delete | 待 R5–R11 / R12 处置（逐轮更新） |
| 353 | product-baseline | test_catch_forwarding | n-202612/tests/cmake/test_catch_forwarding.cmake:35 (catch_discover_tests_impl) CMake Error at /home/kevin/projects/rs-studio/exp-rs-foundat | 待 R5–R11 / R12 处置（逐轮更新） |
| 354 | python-env | test_python_runtime_packaging | PYTHONEXECUTABLE 被子进程继承，uv python 误定位 prefix 输出非 JSON 前缀行 | R4 已清偿（tests/test_python_runtime_packaging.py 清 PYTHON* pin；CTest 20/20 绿） |

## 354 条逐条参考表（第六波 worktree 最终版，2026-12-24 14:16；子代理#1 审计：与 dispositions.json 逐行零偏差）

> 来源：第六波 worktree（未提交版）`.planning/foundation-fast-suite-green-202612/BASELINE.md`。共 354 行；「处置」列=第六波状态，本 track 接续处置记入 EVIDENCE 轮次表。

| # | 类别 | CTest 名 | 归因 | 第六波处置 |
|---:|---|---|---|---|
| 1 | product-baseline | test_io_crs_policy::transform between incompatible CRS declarations surfaces TransformFailed | test_io_crs_policy.cpp:206: FAILED: CHECK( transform.diagnostics().ballpark ) -> false test cases: 1 \ | 1 failed |
| 2 | product-baseline | test_adversarial_m3::Adversarial M3 - B06 Iteration 2: Deeply nested JSON, binary garbage, and permission edge cases | test_adversarial_m3.cpp:844: FAILED: CHECK_FALSE( recoverResult ) -> !true test cases:  1 \ | 0 passed \ |
| 3 | product-baseline | test_io_vector_interchange::io:convert_format routes vectors by capability (GeoParquet/CSV when writable) | test_io_vector_interchange.cpp:104: FAILED: due to a fatal error condition: csv usable=1 reason= SIGSEGV - Segmentation violation signal tes | 已清偿（R6b）：产品修复 vector_writer：SetGeometryDirectly 失败已销毁几何导致二次释放 SIGSEGV，改拷贝 SetGeometry+单次释放；CSV 默认 G |
| 4 | product-baseline | test_r35_t03_data_io_catalog::oversized and unreadable candidates are typed skips, never parses or crashes | test_r35_t03_data_io_catalog.cpp:287: FAILED: CHECK( linkService.searchAll( {} ).records.empty() ) due to unexpected exception with message: | 未清偿 · deferred-owned-by-open-pr-2863：linkService.searchAll({}) 对不可读 catalog root 抛出 "catalog root is unreadable..."（:（命令与完整理由见 PR_BODY） |
| 5 | product-baseline | test_preflight::preflightAlgorithm validates a real raster pair | test_preflight.cpp:130: FAILED: REQUIRE( preflight["valid"].asBool() == true ) -> false == true test cases: 1 \ | 1 failed |
| 6 | product-baseline | Agent golden workflow: discover→schema→preflight→execute→compose→provenance | test_agent_golden_workflow.cpp:87: FAILED: REQUIRE( preflight["valid"].asBool() == true ) -> false == true test cases: 1 \ | 1 failed |
| 7 | product-baseline | Tool catalog export stays within the context budget | test_catalog_size.cpp:199: FAILED: REQUIRE( full.size() < budgetBytes ) -> 297193 (0x488e9) < 294912 (0x48000) with message: catalog size at | 未清偿 · needs-owner：工具目录导出体积 297,193 B 超出预算 294,912 B 2,281 B（191 个算子（命令与完整理由见 PR_BODY） |
| 8 | product-baseline | ImageFusion Benchmark: Bounded Memory & Performance | test_perf_fusion.cpp:211: FAILED: REQUIRE( rssGrowth < 64.0 ) -> 170.265625 < 64.0 test cases:     1 \ | 0 passed \ |
| 9 | product-baseline | Scale gates: catalog load, facet search and the solution pipeline stay bounded | test_platform5.cpp:848: FAILED: REQUIRE( QFile::copy( QString::fromStdString( ( sourceDir() / "data/test.tif" ).string() ), boundRaster ) ) | 已清偿（R5）：dataset fixture/preflight output-port/selection-context contract |
| 10 | product-baseline | ContextRules: rs.* commands carry a deterministic raster reason | test_selection_context.cpp:363: FAILED: REQUIRE( ContextRules::unavailabilityReason( none, (QString(QtPrivate::qMakeStringPrivate(u"" "rs.ba | 已清偿（R5）：dataset fixture/preflight output-port/selection-context contract |
| 11 | product-baseline | hillshadeMultidirectional keeps exact NoData and the 8-way mean (#2094) | test_r33_t01_hillshade_nodata.cpp:81: FAILED: REQUIRE( multi[i] == kSentinel ) -> -99999.890625f == -99999.8984375f test cases:  1 \ | 0 pass |
| 12 | product-baseline | Provider failures crash/truncate/NaN leave typed errors and no half-products | test_sar_unwrap_provider.cpp:184: FAILED: REQUIRE( result.unwrapped.empty() ) -> false test cases:  1 \ | 1 failed |
| 13 | product-baseline | rs:sar_coregister estimates and applies a synthetic global shift | test_sar_platform10.cpp:694: FAILED: REQUIRE_NOTHROW( result = runOperator( "rs:sar_coregister", params ) ) due to unexpected exception with | 未清偿 · deferred-owned-by-02：rs:sar_coregister 抛 ComputationError: COREGISTRATION_FAILED（fewer than 3 confide（命令与完整理由见 PR_BODY） |
| 14 | product-baseline | test_surface_snapshot::Snapshot equals the live union projection | test_surface_snapshot.cpp:261: FAILED: REQUIRE( snap.size() == projected.size() ) -> 376 (0x178) == 377 (0x179) test cases:    1 \ | 0 pass |
| 15 | product-baseline | test_surface_snapshot::MCP tools/list wire output matches the snapshot | test_surface_snapshot.cpp:286: FAILED: REQUIRE( listed.size() == static_cast<int>(snap.size()) ) -> 377 (0x179) == 376 (0x178) test cases: | 已清偿（R9）（needs-contract-review）：同上：surface_snapshot_regen 重生成快照，与线上 MCP tools/list 一致 |
| 16 | product-baseline | test_surface_snapshot::Every SpatialToolRegistry member is pinned by the snapshot | test_surface_snapshot.cpp:325: FAILED: REQUIRE( canonicalJson(it->second.inputSchema) == canonicalJson(tool->inputSchema()) ) -> "{"properti | 已清偿（R9）（needs-contract-review）：同上：surface_snapshot_regen 重生成快照 |
| 17 | product-baseline | test_surface_protocol_r4::every projected inputSchema survives the jsoncpp <-> QJsonDocument round-trip | test_surface_protocol_r4.cpp:582: FAILED: REQUIRE( Json::writeString(builder, qtBack) == once ) -> "{"$schema":"http://json-schema.org/draft | 已清偿（R9）：Qt 6.12 QJsonDocument 把整数 0 序列化为 0.0 导致词法比较不等；改用递归语义 JSON 相等比较（结构/类型/数值全比，只容词法 0 vs 0.0） |
| 18 | product-baseline | Shipped algorithm_meta sidecars agree with the registry descriptors (#707, #729) | test_algorithm_meta_drift.cpp:95: FAILED: CHECK( lfOnly( diskContent ) == lfOnly( expectedContent ) ) -> "{ "gpu" : false, "id" : "rs:connec | 未清偿 · needs-owner-out-of-scope：data/processing/algorithm_meta/*.json sidecar 与注册表生成结果不一致并缺 rs-sar-temporal-stat（命令与完整理由见 PR_BODY） |
| 19 | product-baseline | ExecutionId accepts the lenient historical forms | test_execution_id.cpp:62: FAILED: REQUIRE( leadingSpace.has_value() ) -> false test cases: 1 \ | 1 failed |
| 20 | product-baseline | A zero-band raster yields a null band handle (AG-C-3/AG-C-4 precondition) | test_swarm_fix_agent_spatial.cpp:507: FAILED: CHECK( assessed.errorCode == "UNSUPPORTED" ) -> "NOT_FOUND" == "UNSUPPORTED" test_swarm_fix_ag | 已清偿（R11c）：测试用例漏调 SpatialToolRegistry::registerBuiltinTools()（callTool 直接报 tool not registered / NOT_ |
| 21 | product-baseline | Spatial Scientist Benchmark suite | test_spatial_scientist_benchmark.cpp:521: FAILED: CHECK( score.first == score.second ) -> 0 == 8 with messages: benchmark model registry err | 未清偿 · needs-owner-out-of-scope：data/benchmarks/spatial_scientist_tasks.json 的 wf-001..008 在 workflow.host 传字符串 （命令与完整理由见 PR_BODY） |
| 22 | product-baseline | 7.0 fields survive the toJson projection | test_model_manifest7.cpp:34: FAILED: explicitly with message: registerManifestJson failed: manifest contract invalid: test://manifest7: runt | 已清偿（R7）：tests/CMakeLists.txt 经 sicnu_add_test 对该测试 target 设 CTest ENVIRONMENT SICNU_HTTP_ALLOW_PRI |
| 23 | fixture-path | opencv dnn provider runs the identity fixture | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 24 | fixture-path | tile engine preserves identity across tiles with halo | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 25 | fixture-path | tile engine batches tiles per the manifest contract | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 26 | fixture-path | tile engine preserves GDAL band order for multi-band inputs (no R/B swap) | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 27 | fixture-path | tile engine propagates nodata and honours cancellation | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 28 | fixture-path | rs:infer resolves catalog names with manifest contracts | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 29 | product-baseline | tile engine skips the forward pass for all-nodata tiles | test_model_runtime.cpp:1014: FAILED: CHECK( stats.tilesSkippedNoData == 4 ) -> 3 == 4 test cases:  1 \ | 0 passed \ |
| 30 | fixture-path | rs:infer floors the model RAM term with the artifact size | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 31 | fixture-path | tile engine completes a non-divisible raster with batched edge tiles | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 32 | fixture-path | uncertainty band reports NoData as NaN, never zero confidence | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 33 | fixture-path | declared output.uncertainty refuses when no head has two channels | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 34 | fixture-path | tile engine completes trailing all-NoData edge tiles after a valid prefix | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 35 | fixture-path | weighted_mean combines member probability stacks with weights | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 36 | fixture-path | explicit weights shift the weighted mean | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 37 | fixture-path | weighted_vote resolves ties to the lowest class and honors weights | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 38 | fixture-path | weighted_vote writes the NoData sentinel into the agreement band | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 39 | fixture-path | ensemble surface exclusions refuse loudly | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 40 | product-baseline | combine pass handles multi-block and tail blocks with an identical product | test_model_ensemble.cpp:987: FAILED: CHECK( readPixel( output, 3, 2, 15, &ok ) == Catch::Approx( 0.5625f * varianceInput * varianceInput ).m | 已清偿（R7）（needs-contract-review）：契约同步：方差带为跨通道方差均值（自 0cc3ed0d79 既定契约）→ 期望公式改双通道方差均值，同时依赖两通道对块偏移更敏感（needs-contract-review） |
| 41 | fixture-path | member NaN poisons the combined pixel across every band | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 42 | fixture-path | a successful ensemble run leaves no member residue behind | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 43 | fixture-path | all-zero-weight ensembles refuse before any member forward (hardening 15/20) | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 44 | fixture-path | ensemble member order is semantic: declaration order pairs weights and drives the provenance member array | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 45 | fixture-path | ensemble provenance member order is the declared order even when members execute concurrently | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 46 | fixture-path | ensemble derived collapse refuses non-class head contracts | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 47 | fixture-path | fallback acquisitions are reported in the payload and provenance | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 48 | fixture-path | pool stress: concurrent acquire/infer/release across devices keeps every invariant | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 49 | fixture-path | pool stress: eviction-while-held keeps evicted sessions fully usable | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 50 | fixture-path | identity model is semantically equivalent across batch and tile splits | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 51 | fixture-path | extreme manifest integers are bounded or refused — never overflow | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 52 | product-baseline | quality masks invalidate pixels and shrink the coverage gate | test_model_runtime_8.cpp:577: FAILED: CHECK( stats.tilesSkippedNoData == 1 ) -> 0 == 1 test_model_runtime_8.cpp:607: FAILED: REQUIRE_THROWS_ | 已清偿（R7）（needs-contract-review）：skip 计数 0（单 tile 走探针）+ otherCrsMask 去掉与 primary 不同的 GT 覆盖以真正触发 CRS 检查 |
| 53 | fixture-path | a dynamic-T model refuses the single-input service path | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 54 | fixture-path | R32-T02 WP04: giant declared VRT grid is refused before any window read or forward | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 55 | fixture-path | R32-T02 WP04: streamed grid keeps small-raster tile admission and edge windows identical | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 56 | product-baseline | R32-T02 WP02: an all-NoData raster publishes NoData everywhere with honest counters | test_r32_t02_feather_rows.cpp:675: FAILED: CHECK( stats.tilesSkippedNoData == 2 ) -> 1 == 2 test cases:    1 \ | 0 passed \ |
| 57 | fixture-path | python worker known answer through the registry seam | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 58 | fixture-path | python worker errors surface the worker's own message | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 59 | fixture-path | worker death maps to ProviderCrash | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 60 | fixture-path | worker handshake capabilities override the provider defaults | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 61 | fixture-path | shared python worker session survives concurrent probes of its negotiation state (#1056) | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 62 | fixture-path | a manifest with no interpreter launches the harness-pinned one | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 63 | fixture-path | a malformed wire answer is output-invalid, never a phantom crash | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 64 | fixture-path | a garbage line followed by a crash is a crash-mid-line, not a forfeit (#1384) | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 65 | product-baseline | "#r18B a live worker that stops accepting writes fails the session closed — no stale answer for the next caller" | test_provider_python.cpp:698: FAILED: CHECK_THAT( firstError, Catch::Matchers::ContainsSubstring( "stopped accepting requests" ) ) -> "pytho | 已清偿（R7）：产品修复 python_worker_provider：waitForBytesWritten 单次返回仅说明部分字节入管，改在 timeoutMs 预算内循环排空 bytesTo |
| 66 | fixture-path | R35-T02 WP01: a trickling worker hits the absolute read deadline | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 67 | fixture-path | R35-T02 WP01: a legal slow segmented frame inside the deadline succeeds | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 68 | fixture-path | R35-T02 WP01: a fully silent worker fails at the deadline | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 69 | fixture-path | R35-T02 WP01: stderr chatter with silent stdout does not stall the deadline | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 70 | product-baseline | R35-T02 WP05: programmatic ModelInfo knobs are domain-checked at the provider entry | test_r35_t02_provider_manifest_typed.cpp:191: FAILED: CHECK_THAT( error, Catch::Matchers::ContainsSubstring( "runtime.provider.timeout_ms" ) | 已清偿（R7）：测试设 SICNU_MCP_WORKSPACE 指向源树使脚本路径围栏通过，进入真正被测的 timeout_ms/max_body_mb 域检查（不改产品安全门顺序） |
| 71 | product-baseline | http provider refuses on a thread without an event dispatcher | test_provider_http.cpp:471: FAILED: CHECK( message.find( "event-dispatcher" ) != std::string::npos ) -> 18446744073709551615 (0xffffffffffff | 已清偿（R9）（needs-contract-review）：契约同步（OCR #2807 + http_provider.cpp:105-129 BlockingQueuedConnection 封送）：改为泵送主线程事件循环（原 work |
| 72 | fixture-path | removing the artifact invalidates the model at the registry gate | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 73 | fixture-path | the runtime contract surface: warmup, health, memory estimate | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 74 | fixture-path | "#r14B OpenCV inferMulti results survive a second forward" | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 75 | fixture-path | "#r14B OpenCV infer refuses non-float32 blobs with a typed error" | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 76 | fixture-path | "#r18B OpenCV infer detaches the output under the session lock" | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 77 | product-baseline | manifest serializes canonically and validates strictly | test_dataset_core.cpp:147: FAILED: REQUIRE( parsed.has_value() ) -> false test cases: 1 \ | 1 failed |
| 78 | product-baseline | version lifecycle: draft → stage → commit is atomic and immutable | test_dataset_core.cpp:232: FAILED: REQUIRE( staged.has_value() ) -> false test cases: 1 \ | 1 failed |
| 79 | product-baseline | committed versions are immutable but child drafts carry lineage | test_dataset_core.cpp:288: FAILED: REQUIRE( store.stageVersion( v1Id ).has_value() ) -> false test cases: 1 \ | 1 failed |
| 80 | product-baseline | interrupted staging is reported by staleStagedDrafts | test_dataset_core.cpp:540: FAILED: REQUIRE( store.stageVersion( stagedId ).has_value() ) -> false test cases: 1 \ | 1 failed |
| 81 | product-baseline | version tags pin committed content without touching fingerprints | test_dataset_core.cpp:649: FAILED: REQUIRE( store.stageVersion( v1 ).has_value() ) -> false test cases: 1 \ | 1 failed |
| 82 | product-baseline | fingerprint separates annotations from content across stores | test_dataset_core.cpp:758: FAILED: REQUIRE( storeA.stageVersion( sharedVersion ).has_value() ) -> false test cases: 1 \ | 1 failed |
| 83 | product-baseline | source asset dedup includes band references | test_dataset_core.cpp:1154: FAILED: {Unknown expression after the reported line} due to unexpected exception with message: bad optional acce | 已清偿（R5）：dataset fixture/preflight output-port/selection-context contract |
| 84 | product-baseline | test_mlops9_evidence::evidence projector reports completeness honestly (M4) | test_mlops9_evidence.cpp:233: FAILED: CHECK( !dimensionCompleteness.value( (QString(QtPrivate::qMakeStringPrivate(u"" "complete"))) ).toBool | 已清偿（R9）：产品修复 evidence.cpp hasEnvironment：RunEnvironment::toJson() 恒含 fields/env_variables 两键导致外层 i |
| 85 | product-baseline | D19 hermetic foundry→benchmark→experiment chain | test_d19_foundry_benchmark_chain.cpp:156: FAILED: REQUIRE( datasetStore.addAnnotation( ann ).has_value() ) -> false test cases: 1 \ | 1 failed |
| 86 | product-baseline | D19 chain refuses pseudo labels on protected test via runner | test_d19_foundry_benchmark_chain.cpp:156: FAILED: REQUIRE( datasetStore.addAnnotation( ann ).has_value() ) -> false test cases: 1 \ | 1 failed |
| 87 | product-baseline | test_experiment_benchmark_r4::benchmark coverage record names every skip reason and sums to unmatched_prediction_rows (#1582) | test_experiment_benchmark_r4.cpp:226: FAILED: CHECK( coverage.value( (QString(QtPrivate::qMakeStringPrivate(u"" "matched_samples"))) ).toInt | 已清偿（R10）：产品修复 benchmark_runner：labels 只取真值词表（原先并入预测类导致 p<0 unknown_predicted 分支永不可达、死计数器恒 0），复活后测试与 |
| 88 | product-baseline | classification promotion maps raw values to class codes | test_platform7_library.cpp:153: FAILED: REQUIRE( promoted.has_value() ) -> false test cases: 1 \ | 1 failed |
| 89 | product-baseline | class-coded promotion without a schema is refused | test_platform7_library.cpp:240: FAILED: REQUIRE( first.has_value() ) -> false test cases: 1 \ | 1 failed |
| 90 | product-baseline | segmentation and annotation promotion record provenance | test_platform7_library.cpp:290: FAILED: REQUIRE( promoted.has_value() ) -> false test cases: 1 \ | 1 failed |
| 91 | product-baseline | bounds-only segmentation objects keep their producing asset ref (#1449) | test_platform7_library.cpp:355: FAILED: REQUIRE( promoted.has_value() ) -> false test cases: 1 \ | 1 failed |
| 92 | product-baseline | stale reconciliation closes dead executions from checkpoint evidence | test_mlops8_e2e.cpp:500: FAILED: REQUIRE( monitor->reconcileStaleRuns().isEmpty() ) -> false test cases:  1 \ | 1 failed |
| 93 | product-baseline | lab_report: builds the complete sicnu.labreport.v1 document | test_lab_report.cpp:275: FAILED: CHECK( attribution.value( (QString(QtPrivate::qMakeStringPrivate(u"" "quality"))) ).toString() == QLatin1St | 已清偿（R9）：夹具 run parameters 补 steps[].operator 证据（lab_report 契约：只有 operator 证据正向匹配才判 exact，否则诚实降级 ti |
| 94 | product-baseline | TaskCenter completes fused members with the tail payload | ::thread::_Invoker<std::tuple<sicnu::jobs::JobEngine::ensureWorkersLocked()::{lambda()#1}> > >::_M_run() /usr/include/c++/16/bits/std_thread | 未清偿 · deferred-owned-by-05：工作线程在 sicnu::run_history::scrubSecretText → std::regex_replace 处触发 libstdc++ reg（命令与完整理由见 PR_BODY） |
| 95 | product-baseline | worker pool reports a typed failure for a broken worker program | test_worker_host.cpp:357: FAILED: REQUIRE( pool.start( config ) ) -> false test cases: 1 \ | 1 failed |
| 96 | product-baseline | Short-job drain scales without the pre-8.0 admission cliff |  | 未清偿 · needs-owner：测试计时窗口已修正到 waitUntilIdleForTests 返回处（剔除测试侧 allTasks() 轮询污染）后，2,000→10,000 任务实测仍 （命令与完整理由见 PR_BODY） |
| 97 | product-baseline | checkpoint publish fault point: crash between write and rename leaves no partial state (M6) | test_execution_plane_9.cpp:1123: FAILED: REQUIRE( checkpoints.loadCheckpoint( goodCheckpoint, &loadError ) != nullptr ) -> 0 != nullptr test | 未清偿 · deferred-owned-by-05：注入第二次发布 rename 故障后幸存首代 checkpoint 字节与发布前逐字节一致、无 *.tmp 残留（均过），但 WorkflowCheckpoin（命令与完整理由见 PR_BODY） |
| 98 | product-baseline | Data-defined dialogs tolerate selected rules without symbols | test_processing_toolbox_replacement.cpp:170: FAILED: {Unknown expression after the reported line} due to a fatal error condition: SIGSEGV - | 已清偿（R11b）：测试误把 QList<QgsSymbol*> 构造参数写成 {nullptr, marker.get()} 2 元素列表（含空指针导致 setDataDefined(nullptr |
| 99 | product-baseline | RPC golden: synthetic non-trivial warp matches captured SHA256 | test_rpc_golden.cpp:105: FAILED: REQUIRE( outSha == goldSha ) -> { {?}, {?}, {?}, {?}, {?}, {?}, {?}, {?}, {?}, {?}, {?}, {?}, {?}, {?}, {?} | 未清偿 · deferred-owned-by-02：RPC 合成扭曲输出 SHA256 与 golden 不符（089b4c53... vs 1865558c...，Warp error message 为空，:（命令与完整理由见 PR_BODY） |
| 100 | product-baseline | layout:align_items and distribute_items reposition items | test_layout_tools.cpp:315: FAILED: CHECK( anyMoved ) -> false test cases:  1 \ | 0 passed \ |
| 101 | product-baseline | RsMultiresSegmenter: Compactness vs smoothness effect | test_obia_segmentation.cpp:282: FAILED: CHECK( compMap.segmentCount() != smoothMap.segmentCount() ) -> 3 != 3 test cases: 1 \ | 1 failed |
| 102 | fixture-path | rs:infer runs an identity ONNX model end-to-end | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 103 | product-baseline | RS endmember PPI ignores large sentinel NoData (#467) | test_rs_operators.cpp:3283: FAILED: {Unknown expression after the reported line} due to unexpected exception with message: InvalidInputData: | 未清偿 · deferred-owned-by-02：PPI 端元提取对大哨兵 NoData 输入抛 InvalidInputData: Zero-variance input（:3283）（命令与完整理由见 PR_BODY） |
| 104 | product-baseline | Spectral index refuses degenerate positional duplicate bands (NBR on 4-band stack) | test_rs_operators.cpp:3995: FAILED: REQUIRE_THROWS_WITH( nbr->run(nbrParams, ctx), Catch::Matchers::ContainsSubstring("degenerate all-consta | 未清偿 · deferred-owned-by-02：NBR 退化重复波段抛错消息为 "InvalidParameter: SWIR2 band..." 而非期望 "degenerate all-constant （命令与完整理由见 PR_BODY） |
| 105 | product-baseline | RS kmeans scale=false clusters on raw DN, scale=true on z-scores (AG5-1) | test_rs_operators.cpp:4659: FAILED: REQUIRE( zs[1] == zs[3] ) -> 1.0f == 2.0f test cases:  1 \ | 0 passed \ |
| 106 | product-baseline | terrain operators accept a legacy undeclared input with a warning | test_sar_radiometric_state.cpp:607: FAILED: REQUIRE( metaItem( declaredOut, "SICNU_SAR_DOMAIN_ASSUMED" ) == "linear_power" ) -> "" == "linea | 未清偿 · deferred-owned-by-02：legacy 未声明输入用例期望元数据 SICNU_SAR_DOMAIN_ASSUMED=="linear_power" 实际为空（:607）（命令与完整理由见 PR_BODY） |
| 107 | product-baseline | phenologyThreshold keeps metrics consistent across a year boundary (wrapped season) | test_temporal_irregular.cpp:558: FAILED: REQUIRE( m.los == Approx( 72.0 ).margin( 5.0 ) ) -> 45.33333323872277987 == Approx( 72.0 ) test cas | 未清偿 · deferred-owned-by-02：跨年包裹季节 LOS 实测 45.33 不在 Approx(72).margin(5)（:558）（命令与完整理由见 PR_BODY） |
| 108 | product-baseline | phenology_multi: double-cropping pixel reports two cycles, gapped pixel reports refusals | test_temporal_operators_ti11.cpp:396: FAILED: CHECK( counts[0] == 2.0f ) -> 3.0f == 2.0f with message: counts=3,0 refusals=0,1 | 未清偿 · deferred-owned-by-02：双季稻像元报 3 个周期而非 2（counts[0]=3.0，:396）（命令与完整理由见 PR_BODY） |
| 109 | product-baseline | Spectral 11 chain: PPI table -> analysis -> sparse unmixing keeps provenance | test_spectral_pipeline_11.cpp:184: FAILED: CHECK( sparseResult["convergedFraction"].asDouble() > 0.5 ) -> 0.325625 > 0.5 test cases:    1 \ | 未清偿 · deferred-owned-by-02：稀疏解混 convergedFraction 0.325625 未 >0.5（:184）（命令与完整理由见 PR_BODY） |
| 110 | product-baseline | HistogramStretchWidget resetStretch | test_histogram_stretch_widget.cpp:713: FAILED: REQUIRE( narrowed->minimumValue() == Catch::Approx(narrowedMin) ) -> 31.17999999999999972 == | 已清偿（R11c）：spin decimals=2 舍入后值写入 renderer（31.18），测试改为比较 minSpin->value()/maxSpin->value()（widget→ren |
| 111 | product-baseline | Generated lab documentation is in sync (zero diff) | test_labspec.cpp:193: FAILED: REQUIRE( gen.exitCode() == 0 ) -> 1 == 0 with message: --- docs/labs/lab13_hyperspectral_analysis.md (committe | 未清偿 · needs-owner-out-of-scope：docs/labs/lab13_hyperspectral_analysis.md 再生成与提交版存在 diff（gen.exitCode()==1，:193）（命令与完整理由见 PR_BODY） |
| 112 | product-baseline | STAC URL construction | test_stac_client.cpp:53: FAILED: REQUIRE( url.toString().contains((QString(QtPrivate::qMakeStringPrivate(u"" "/search")))) ) -> false test c | 已清偿（R8）：夹具 datetime 改完整 RFC3339 ISO 端点（StacSearchQuery::validate 拒绝裸日期），5 条 URL 断言原样通过 |
| 113 | product-baseline | WorkflowSessionController cancelActiveRun cancels in-flight pipeline run | test_workflow_session_controller.cpp:103: FAILED: CHECK_FALSE( controller.isRunInFlight() ) -> !true test_workflow_session_controller.cpp:13 | 已清偿（R11a）：契约对齐 #2295（cancel 仅请求取消、m_runInFlight 保持至终态回调清以防中途重跑）：立即断言仍 in-flight + ids 仍 armed + 泵事件后 |
| 114 | product-baseline | runFullWorkflow and runUpToNode refuse duplicate submission while in flight | test_workflow_session_controller.cpp:240: FAILED: REQUIRE_FALSE( controller.isRunInFlight() ) -> !true test cases: 1 \ | 1 failed |
| 115 | fixture-path | corpus SSE samples behave exactly as their recorded contract says | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 116 | product-baseline | cn_products: Sensor profile registry is the band-truth authority | test_cn_products.cpp:1042: FAILED: REQUIRE( pms.bands[0].hasFwhmNm ) -> false test cases:  1 \ | 0 passed \ |
| 117 | product-baseline | cn_fixtures: golden products parse to their recorded metadata | test_cn_product_fixtures.cpp:337: FAILED: REQUIRE( band != nullptr ) -> nullptr != nullptr with messages: fixture: cbers4_mux_inpe.xml band: | 未清偿 · deferred-owned-by-open-pr-2863：cbers4_mux_inpe.xml 元数据的 bandId 在 profile table.bands 中不存在（:337 band==nullptr）（命令与完整理由见 PR_BODY） |
| 118 | product-baseline | OrthorectificationDialog rapid layer switches keep only the freshest verdict (F7) | test_orthorectification_dialog.cpp:396: FAILED: CHECK( modelStatusLabelText( dialog ) .contains( (QString(QtPrivate::qMakeStringPrivate(u"" | 未清偿 · needs-owner：标签文案本身含 "The input carries RPC metadata"（orthorectification_dialog.cpp:194），但 F7（命令与完整理由见 PR_BODY） |
| 119 | fixture-path | Batch algorithm changes keep large Boolean captions usable in narrow windows | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 120 | fixture-path | Batch RS enum rebuilds tolerate long option captions without changing their values | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 121 | product-baseline | Vector preview renders through QGIS and refuses the cap | test_asset_preview_service.cpp:234: FAILED: REQUIRE( render.status == PreviewRender::Status::Ready ) -> 1 == 0 test cases: 1 \ | 1 failed |
| 122 | product-baseline | Bounded rendering: cap + truthful truncation sentinel | test_asset_catalog_index.cpp:236: FAILED: REQUIRE( panel.rowCount() == 3 ) -> 4 == 3 test cases:  1 \ | 0 passed \ |
| 123 | product-baseline | ProjectContext default create() builds its own probe (production path) | test_project_context_remote_probe.cpp:285: FAILED: CHECK( wmsSnapshot->state() == AssetState::Ready ) -> 5 == 2 test_project_context_remote_ | 未清偿 · deferred-owned-by-03：loopback WMS 注册后 state=5 非 AssetState::Ready（:285），要求 default create() 内部 QgisNe（命令与完整理由见 PR_BODY） |
| 124 | product-baseline | PresetCatalogWidget provides built-in remote sensing workflow recipes | test_workflow_pipeline_ui.cpp:447: FAILED: REQUIRE( p.definition.steps.size() == 4 ) -> 5 == 4 test cases: 1 \ | 1 failed |
| 125 | product-baseline | Tier 1 - OBIA: GLCM texture statistics extraction | test_e2e_phase2.cpp:352: FAILED: CHECK( stats[1].glcmEnergy[0] == Approx(0.5).margin(0.05) ) -> 0.25111111111111112 == Approx( 0.5 ) test ca | 已清偿（R11d）：R11d 批次2定向修复并通过 CTest -j1 验证（含 23 个测试二进制内全部基线失败项复验 27/27 绿） |
| 126 | product-baseline | Tier 1 - #783: DEM flow accumulation preserves NoData sentinel | test_e2e_open_issues.cpp:236: FAILED: CHECK_FALSE( std::isfinite( dir[index] ) ) -> !true test_e2e_open_issues.cpp:236: FAILED: CHECK_FALSE( | 未清偿 · deferred-owned-by-02：DEM flow accumulation 在 NoData 处输出有限方向值（:236 CHECK_FALSE(isfinite(dir[index])) 失（命令与完整理由见 PR_BODY） |
| 127 | product-baseline | Tier 1 - #809: Remote GDALOpenEx HTTP timeout config | test_e2e_open_issues.cpp:794: FAILED: CHECK( elapsedMs < 12000 ) -> 12830 (0x321e) < 12000 (0x2ee0) test cases: 1 \ | 1 failed |
| 128 | product-baseline | Tier 1 - #778: SelectionContext safe layer observation via QPointer | test_e2e_open_issues.cpp:852: FAILED: CHECK( withLayer.layerCount >= 1 ) -> 0 >= 1 test_e2e_open_issues.cpp:853: FAILED: CHECK( withLayer.ha | 已清偿（R11d-part3）：测试接线：通过公开 attachCanvas 挂载真实 QgsMapCanvas 并在加入/移除项目图层时同步 canvas layers，使真实图层进入 SelectionCon |
| 129 | product-baseline | test_r15_B_geodata_persistence::R4-03: the engaged policy covers httpFetch, identity, /vsicurl/ and CPLHTTPFetch | test_r15_B_geodata_persistence.cpp:1195: FAILED: {Unknown expression after the reported line} due to a fatal error condition: fixture reques | 未清偿 · deferred-owned-by-03：R4-03 网络策略覆盖用例发生 SIGSEGV（fixture requests=0 lookups=2），早前 gdb 定位在 src/geospatial（命令与完整理由见 PR_BODY） |
| 130 | product-baseline | QSS Empty State and Widget Contrast Analysis | test_m3_adversarial_challenge.cpp:104: FAILED: REQUIRE( tokenPos >= 0 ) -> -1 >= 0 test cases:  1 \ | 0 passed \ |
| 131 | product-baseline | RsEmptyStateWidget - Multi-Source Icon Resolving & Signal Handling | test_final_challenge.cpp:284: FAILED: REQUIRE_FALSE( expectedAliasPixmap.isNull() ) -> !true test cases: 1 \ | 1 failed |
| 132 | product-baseline | the documented CLI command table matches the implemented surface | test_cli_command_surface.cpp:226: FAILED: CHECK( undocumented.empty() ) -> false with messages: documented rows: 21 shipped command missing | 未清偿 · needs-owner-out-of-scope：docs/headless/README.md 命令表漏记已实现命令（documented rows=21，缺 data-doctor、history，undo（命令与完整理由见 PR_BODY） |
| 133 | product-baseline | cli parity 16: passport names its input, invalid input is 6 | test_surface_parity_r4.cpp:200: FAILED: REQUIRE( envelope.get( "error", "" ).asString().find( "sicnu-r4/passport.json" ) != std::string::npo | 已清偿（R11d）：R11d 批次2定向修复并通过 CTest -j1 验证（含 23 个测试二进制内全部基线失败项复验 27/27 绿） |
| 134 | fixture-path | test_harness_adversarial_matrix::the adversarial corpus loads and satisfies its own schema | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 135 | fixture-path | test_harness_adversarial_matrix::corpus plan-reader samples behave exactly as their recorded contract says | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 136 | fixture-path | test_harness_adversarial_matrix::corpus plan-validator samples are rejected with the recorded summary semantics | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 137 | product-baseline | Eval: bounded plan repair fixes structure and stays advisory on science | test_harness_evals.cpp:1003: FAILED: REQUIRE( advisory.success ) -> false test cases: 1 \ | 1 failed |
| 138 | product-baseline | Eval: repair of a compiled plan supersedes its stale compiler provenance | test_harness_evals.cpp:1054: FAILED: REQUIRE( repaired.success ) -> false test cases: 1 \ | 1 failed |
| 139 | product-baseline | Live tree: implementation reads ⊆ schema declarations for every registered operator (allow-listed) | test_contract_projection_9.cpp:557: FAILED: CHECK( allowed( kAllowedUndeclaredReads, r.operatorId, key ) ) -> false with messages: operator: | 已清偿（R11a）：cartography MapSpec 子对象键/result 文档下标入 kAllowedUndeclaredReads（逐对代码核实），删除 18 条预先失效的 rs:chan |
| 140 | product-baseline | Live tree: no dead schema parameters (allow-listed) | test_contract_projection_9.cpp:580: FAILED: CHECK( allowed( kAllowedDeadParams, r.operatorId, key ) ) -> false with messages: operator: cart | 已清偿（R11a）：cartography:export directory/format/layout 经 requireString(key) lambda 读取（params[key] 动态下标 |
| 141 | product-baseline | Live tree: every operator scan is complete (no silent skips) | test_contract_projection_9.cpp:612: FAILED: CHECK( ( r.unresolved.empty() \ | \ |
| 142 | product-baseline | Canonical output metadata survives serialization and replay | test_contract_projection_9.cpp:710: FAILED: REQUIRE( sicnu::contracts::ContractDescriptor::fromOperatorSchema( "rs:test_outputs", schema, or | 已清偿（R10）：产品补全 contract_descriptor.cpp 支持数值类型 enum（JSON Schema 数值枚举经 jsonToString 存入 vector<string>） |
| 143 | product-baseline | Help ↔ registry: no phantom and no uncovered commands (#869 class) | test_command_contract_9.cpp:290: FAILED: CHECK( ( helpIds.count( id ) == 1 \ | \ |
| 144 | product-baseline | Contract snapshot is fresh (byte-compare against live graph) | test_contract_platform_9.cpp:169: FAILED: CHECK( committedGraph.nodes().size() == assembled.graph.nodes().size() ) -> 1384 (0x568) == 1385 ( | 未清偿 · needs-owner-out-of-scope：committed 契约图节点数 1,384 vs 实时 1,385（差 command layer.relocate，:169）（命令与完整理由见 PR_BODY） |
| 145 | product-baseline | Happy path: lab02 compiles to a full ScientificRecipe | test_recipe_compiler.cpp:78: FAILED: REQUIRE( r["goal_pattern"]["intent"].asString() == "spectral_analysis" ) -> "ndvi" == "spectral_analysi | 未清偿 · needs-owner：recipe_compiler.cpp:201 canonicalHarnessIntent 将 spectral_analysis 映射为 harness 意（命令与完整理由见 PR_BODY） |
| 146 | product-baseline | Compiled labs ≡ hand-authored reference recipes | test_recipe_equivalence.cpp:136: FAILED: REQUIRE( same ) -> false with messages: lab: lab01_image_enhancement diff := { "goal_pattern.intent | 未清偿 · needs-owner：新鲜编译与手作者参考 tests/data/scientific_recipes/reference 差异含 goal_pattern.intent 与 sta（命令与完整理由见 PR_BODY） |
| 147 | product-baseline | Committed artifacts are drift-free vs a fresh compile | test_recipe_equivalence.cpp:171: FAILED: REQUIRE( same ) -> false with messages: lab: lab01_image_enhancement diff := { "goal_pattern.intent | 未清偿 · needs-owner-out-of-scope：新鲜编译与 committed data/agent/scientific_recipes 差异仅 goal_pattern.intent（:171，编译器 c（命令与完整理由见 PR_BODY） |
| 148 | product-baseline | Equivalence is asymmetric-proof: diffs are caught | test_recipe_equivalence.cpp:210: FAILED: REQUIRE( recipesEquivalent( result.recipe, reference, &diff ) ) -> false test cases: 1 \ | 1 failed |
| 149 | product-baseline | build wiring drift gate | test_build_wiring_drift.cpp:198: FAILED: REQUIRE( violations.empty() ) -> false with message: wiring drift: test source not registered in te | 已清偿（R10）：w6b 注册循环改字面 IN ITEMS（if(EXISTS) 保留，行为等价）使 contains_word 检查通过（CTest Passed 3.61s） |
| 150 | product-baseline | build wiring drift: link closure |  | 已清偿（R10）：修正 check_link_closure 把 target_link_libraries 首参数（目标名）误当库的解析器 bug，跳过 argIdx==0（CTest Passe |
| 151 | product-baseline | build wiring drift: embedded sources' companion bodies are provided |  | 已清偿（R10）：tests/CMakeLists.txt 给 test_algorithm_meta_primary_kind 补链 sicnu_geospatial、test_recipe_ou |
| 152 | product-baseline | build wiring drift: test TUs include the Qt classes they use |  | 已清偿（R10）：补齐 16 个测试 TU 缺失的 QJson* 头文件（含 R5 自添的 d19 <QJsonObject>）（CTest Passed 49.02s） |
| 153 | product-baseline | build wiring drift: Q_OBJECT embeds have moc output available |  | 已清偿（R10）：tests/CMakeLists.txt 给 test_mcp_resources_sessions/subscribe 设 AUTOMOC ON（CTest Passed 43. |
| 154 | product-baseline | Shell command ids all have help knowledge | test_help_coverage.cpp:172: FAILED: CHECK( globalHelpRegistry().find( (QString(QtPrivate::qMakeStringPrivate(u"" "command.%1"))).arg( id ) ) | 未清偿 · needs-owner-out-of-scope：command.layer.relocate 在 data/help/commands.json 无 help 条目（find("command.layer.r（命令与完整理由见 PR_BODY） |
| 155 | product-baseline | Committed reference pages match regeneration byte-for-byte (zero-diff) | ?}, {?}, {?}, {?}, {?}, {?}, {?}, {?}, {?}, {?}, {?}, {?}, {?}, {?}, {?}, {?}, {?}, {?}, {?}, {?}, {?}, {?}, {?}, {?}, {?}, {?}, {?}, {?}, { | 未清偿 · needs-owner-out-of-scope：docs/generated/help/*.md（含 index.md）与 help 再生成非零 diff（命令与完整理由见 PR_BODY） |
| 156 | product-baseline | corpus: rs.spectralIndex disabled over empty workspace explains and suggests | test_ux_guidance_corpus.cpp:124: FAILED: CHECK_FALSE( g.available ) -> !true test_ux_guidance_corpus.cpp:125: FAILED: CHECK_FALSE( g.unavail | 已清偿（R5）：契约漂移：改用 rs.contrastStretch（重命名为 corpus: rs.contrastStretch disabled over empty workspace e |
| 157 | product-baseline | fault registry: payload is readable while armed | test_fault_registry.cpp:85: FAILED: REQUIRE( faultPayload( "seam.write" ).empty() ) -> false test cases: 1 \ | 1 failed |
| 158 | product-baseline | dataset manifest: valid baseline parses and tolerates unknown fields | test_contract_fuzz_data.cpp:66: FAILED: REQUIRE( result.has_value() ) -> false test cases: 1 \ | 1 failed |
| 159 | product-baseline | batch v2: HTML summary renders every row and escapes user text | test_lab_batch_v2.cpp:303: FAILED: REQUIRE( text.contains( QLatin1String( "<td>" ) + escapedName + QLatin1String( "</td>" ) ) ) -> false tes | 已清偿（R11d-part1）：测试修正：row.studentId 为 completeBaseName 去扩展名干名，HTML 中转义干名 + 全名出现于 artifactPath 列 + 原始危险名全文不出 |
| 160 | product-baseline | lab --report exports json/md/html with runs and no secret leakage | test_lab_report_cli.cpp:138: FAILED: REQUIRE( envVars.value( QLatin1String( "SICNU_LAB_E2E_TOKEN" ) ).toString() == QLatin1String( "***" ) ) | 已清偿（R11d-part1）（needs-contract-review）：契约漂移：RunEnvironment::filterSecrets (#1188) 按 fail-closed 拒绝列表剔除敏感名变量而非 "***" 掩码；测试断言敏感键被剔除 |
| 161 | product-baseline | favorite toggling writes settings a rebuilt panel reads back |  | 已清偿（R11d）：R11d 批次2定向修复并通过 CTest -j1 验证（含 23 个测试二进制内全部基线失败项复验 27/27 绿） |
| 162 | fixture-path | The legacy sha256fl scheme keeps its documented fast-window semantics | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 163 | product-baseline | Scheduler-forming constructs are frozen to the audited allowlist | test_execution_authority_11.cpp:249: FAILED: REQUIRE( unlisted.empty() ) -> false with messages: NEW scheduler-forming construct outside the | 已清偿（R11d）：R11d 批次2定向修复并通过 CTest -j1 验证（含 23 个测试二进制内全部基线失败项复验 27/27 绿） |
| 164 | product-baseline | M2-Challenge-1: Scratch tile sweeping and preservation matrix | test_chunk_adoption_11.cpp:1012: FAILED: CHECK( orphanedTiles == 0 ) -> 48 == 0 test cases:   1 \ | 0 passed \ |
| 165 | product-baseline | resume journal folds duplicates and reuses committed tiles | test_r35_t04_resume_store.cpp:265: FAILED: REQUIRE( out.result.tilesReused == 1 ) -> 0 == 1 test cases: 1 \ | 1 failed |
| 166 | product-baseline | resume journal torn tail truncates and resumes | test_r35_t04_resume_store.cpp:279: FAILED: REQUIRE( out.result.tilesReused == 1 ) -> 0 == 1 test cases: 1 \ | 1 failed |
| 167 | product-baseline | resume journal content-complete unterminated tail still truncates | test_r35_t04_resume_store.cpp:295: FAILED: REQUIRE( out.result.tilesReused == 1 ) -> 0 == 1 test cases: 1 \ | 1 failed |
| 168 | product-baseline | test_mosaic_quality::Quality: no dimensions provided -> neutral score | test_mosaic_quality.cpp:84: FAILED: CHECK( r.score == 1.0 ) -> 0.5 == 1.0 test cases: 1 \ | 1 failed |
| 169 | product-baseline | test_quality_mosaic_operator::QualityMosaic maps NaN-only bands back to the declared output NoData (#2103) | test_quality_mosaic_operator.cpp:430: FAILED: CHECK( band1[0] == Catch::Approx(-9999.0f) ) -> nanf == Approx( -9999.0 ) test cases:  1 \ | 0 |
| 170 | product-baseline | test_verification_failure_11::F3: out-of-range band index is a typed parameter refusal | test_verification_failure_11.cpp:160: FAILED: CHECK( ( code == "OutOfRange" \ | \ |
| 171 | product-baseline | committed contract graph snapshot mirrors the live surface | test_contract_cross_surface_11.cpp:420: FAILED: CHECK( expectedMissing.empty() ) -> false test cases:   1 \ | 0 passed \ |
| 172 | product-baseline | the drift classifier distinguishes payload moves from element changes | test_snapshot_drift_12.cpp:288: FAILED: CHECK( l.before == "src/a.cpp" ) -> ""src/a.cpp"" == "src/a.cpp" test_snapshot_drift_12.cpp:289: FAI | 已清偿（R8）：契约同步 canonical JSON 标量含引号（snapshot_diff / w6b_06 既定契约）→ before/after 断言 "src/a.cpp" 带引号 |
| 173 | product-baseline | committed snapshots equal the fresh generation byte-for-byte | test_snapshot_gate_r4.cpp:121: FAILED: explicitly with messages: graph snapshot drift: snapshot schema: exp.contract.graph.v1 differences: 1 | 未清偿 · needs-owner-out-of-scope：契约图快照字节比对差 +1 -0 ~0（command layer.relocate 新节点，:121）（命令与完整理由见 PR_BODY） |
| 174 | product-baseline | plugin index fuzz: applyPins ignores hand-edited entries | test_contract_fuzz_payload.cpp:875: FAILED: CHECK( after == before ) -> { "id" : null } == | 已清偿（R8）：产品 bug 实修 plugin_index.cpp：非 const operator[] 判类型时插入 "id":null 污染手写条目，改非 mutating get() 且对 |
| 175 | fixture-path | detection ensemble fuses member boxes into one WBF vector product | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 176 | fixture-path | detection ensemble refusals stay typed | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 177 | fixture-path | detection ensemble publishes an empty product when no member detects | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 178 | fixture-path | a sidecar failure restores the previous detection product intact | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 179 | fixture-path | a writer failure restores the previous detection product | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 180 | fixture-path | single-model detection runs stay behavior-compatible | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 181 | fixture-path | all-zero-weight detection ensembles refuse before any member forward (hardening 15/20) | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 182 | fixture-path | detection lane applies linear scale and offset exactly like the raster lane (hardening 15/20) | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 183 | product-baseline | scene ensemble combines member probabilities with weights | test_ensemble_scene.cpp:326: FAILED: REQUIRE_NOTHROW( result = sicnu::operators::runtime::runModelInference( request, context ) ) due to une | 已清偿（R7）：ensemble 清单补 output.classes（与成员共享词表一致） |
| 184 | product-baseline | scene ensemble weighted_vote resolves ties to the lowest class | test_ensemble_scene.cpp:385: FAILED: REQUIRE_NOTHROW( sicnu::operators::runtime::runModelInference( request, context ) ) due to unexpected e | 已清偿（R7）：ensemble 清单补 output.classes |
| 185 | product-baseline | scene ensemble refusals stay typed | test_ensemble_scene.cpp:462: FAILED: REQUIRE_THROWS_WITH( sicnu::operators::runtime::runModelInference( requestFor( "rscene-dist", dir.fileP | 已清偿（R7）：registerEnsemble 补 output.classes；成员级负向拒绝（缺类/词表不一致）仍在成员级 gate 原样触发 |
| 186 | fixture-path | ensemble derived output modes collapse the combined mean | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 187 | fixture-path | staging compression is byte-evidenced and value-preserving | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 188 | product-baseline | scene publish swap fault restores the previous artifact | test_ensemble_scene.cpp:997: FAILED: REQUIRE_NOTHROW( runScene() ) due to unexpected exception with message: InvalidInputData: ensemble mode | 已清偿（R7）：ensemble 清单补 output.classes |
| 189 | fixture-path | serial and bounded-parallel ensemble runs are bit-identical | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 190 | fixture-path | bounded admission proves the concurrency ceiling | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 191 | fixture-path | 8 concurrent ensemble runs conserve the VRAM ledger and leave no residue | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 192 | fixture-path | one member failure stops the run with zero residue | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 193 | fixture-path | mid-run cancellation leaves zero residue | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 194 | fixture-path | a sidecar failure restores the previous product instead of destroying it | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 195 | fixture-path | ensemble publish swap fault restores the parked pair and orphans are adopted | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 196 | fixture-path | R35-T02 WP18: parent cancellation exits ensemble member acquisition within a bound | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 197 | product-baseline | the mission family is wired into every surface | ../../mission-runtime-gate/tests/test_mission_runtime_parity.cpp:198: FAILED: CHECK( fileContains( (QString(QtPrivate::qMakeStringPrivate(u" | 未清偿 · needs-owner-out-of-scope：mission 域未在 pi/exp-rs-spatial.ts 工具域列表（:198）（命令与完整理由见 PR_BODY） |
| 198 | product-baseline | test_agentbench_corpus::the whole pack grades end-to-end with the pinned summary | test_agentbench_corpus.cpp:176: FAILED: CHECK( recovery["classification/ensemble-transient"] == 1.0 ) -> 0.0 == 1.0 with message: | 未清偿 · needs-owner：pack 评分中 classification/ensemble-transient 恢复率实测 0.0（:176 期望 1.0），其余 21/22 断言过（命令与完整理由见 PR_BODY） |
| 199 | product-baseline | test_agentbench_corpus::pack digests are stable across double runs and pinned | test_agentbench_corpus.cpp:190: FAILED: CHECK( fnv1a64( first.report->packDigest ) == 0x9428846e1d3f0771ull ) -> 11879804112917914214 (0xa4d | 未清偿 · needs-owner：packDigest 实测 0xa4dd8ae617b26266 与钉住值 0x9428846e1d3f0771 不一致（:190（命令与完整理由见 PR_BODY） |
| 200 | product-baseline | test_teaching_admin_script_adapters_r8::interpreter resolution skips an unusable first candidate | test_teaching_admin_script_adapters_r8.cpp:148: FAILED: REQUIRE( resolved != (QString(QtPrivate::qMakeStringPrivate(u"" "python3"))) ) -> { | 已清偿（R11b）：产品修复 script_adapters.cpp interpreterStarts：探针 QProcess 剥 PYTHONHOME/PYTHONPATH/PYTHONEXECU |
| 201 | product-baseline | teaching_foundation_e2e: E2E: shipped labs compile, validate and match the committed artifacts | ", "objective" : "掌握对比度拉伸与空间滤波两类基本增强方法：比较线性- 、百分比截断、标准差拉伸与直方图均衡化的效果差异，�- ��使用高斯平滑与 Sobel 算子体验平滑与锐化的作用。", "source_fingerprint" : "d4c9462c9f2 | 未清偿 · needs-owner-out-of-scope：shipped labs 新鲜编译序列化与 committed 产物不一致（:202）（命令与完整理由见 PR_BODY） |
| 202 | product-baseline | Full shell: probe-refused open leaves the live session and its save target untouched | read_mutex_lock ??:? __cxa_finalize ??:? [test-crash] symbols for /usr/lib/libnvidia-glcore.so.620.85.02: _nv019glcore ??:? vk_optimusGetDev | 未清偿 · deferred-owned-by-open-pr-2863：#2808 InspectorHost 析构 UAF：sections 以 host 为父对象，在 QObject 基类析构阶段销毁时 m_sections 等（命令与完整理由见 PR_BODY） |
| 203 | product-baseline | Full shell: secondary view reopen keeps one engine view and a live sync | read_mutex_lock ??:? __cxa_finalize ??:? [test-crash] symbols for /usr/lib/libnvidia-glcore.so.620.85.02: _nv019glcore ??:? vk_optimusGetDev | 未清偿 · deferred-owned-by-open-pr-2863：#2808 InspectorHost 析构 UAF：sections 以 host 为父对象，在 QObject 基类析构阶段销毁时 m_sections 等（命令与完整理由见 PR_BODY） |
| 204 | product-baseline | Full shell: close honours the shutdown policy and the unsaved prompt | read_mutex_lock ??:? __cxa_finalize ??:? [test-crash] symbols for /usr/lib/libnvidia-glcore.so.620.85.02: _nv019glcore ??:? vk_optimusGetDev | 未清偿 · deferred-owned-by-open-pr-2863：#2808 InspectorHost 析构 UAF：sections 以 host 为父对象，在 QObject 基类析构阶段销毁时 m_sections 等（命令与完整理由见 PR_BODY） |
| 205 | product-baseline | Full shell: model device filters are truthful and status is prominent | read_mutex_lock ??:? __cxa_finalize ??:? [test-crash] symbols for /usr/lib/libnvidia-glcore.so.620.85.02: _nv019glcore ??:? vk_optimusGetDev | 未清偿 · deferred-owned-by-open-pr-2863：#2808 InspectorHost 析构 UAF：sections 以 host 为父对象，在 QObject 基类析构阶段销毁时 m_sections 等（命令与完整理由见 PR_BODY） |
| 206 | product-baseline | Dataset, experiment and run catalogs page beyond the first 500 rows | read_mutex_lock ??:? __cxa_finalize ??:? [test-crash] symbols for /usr/lib/libnvidia-glcore.so.620.85.02: _nv019glcore ??:? vk_optimusGetDev | 已清偿（R11d-recheck）：串行复测复绿（R2–R11 修复协同清偿或原偶发）；最终全量复跑复核 |
| 207 | product-baseline | Full shell: icon resources are linked into the shared shell | read_mutex_lock ??:? __cxa_finalize ??:? [test-crash] symbols for /usr/lib/libnvidia-glcore.so.620.85.02: _nv019glcore ??:? vk_optimusGetDev | 未清偿 · deferred-owned-by-open-pr-2863：#2808 InspectorHost 析构 UAF：sections 以 host 为父对象，在 QObject 基类析构阶段销毁时 m_sections 等（命令与完整理由见 PR_BODY） |
| 208 | product-baseline | Full shell: work panels share control sizing and toolbox actions follow selection | p:228 [test-crash] symbols for /usr/lib/libQt6Widgets.so.6.12.1: QFusionStyle::subControlRect(QStyle::ComplexControl, QStyleOptionComplex co | 未清偿 · deferred-owned-by-open-pr-2863：#2808 InspectorHost 析构 UAF：sections 以 host 为父对象，在 QObject 基类析构阶段销毁时 m_sections 等（命令与完整理由见 PR_BODY） |
| 209 | product-baseline | Full shell: UI scale drives ribbon and toolbar metrics | read_mutex_lock ??:? __cxa_finalize ??:? [test-crash] symbols for /usr/lib/libnvidia-glcore.so.620.85.02: _nv019glcore ??:? vk_optimusGetDev | 未清偿 · deferred-owned-by-open-pr-2863：#2808 InspectorHost 析构 UAF：sections 以 host 为父对象，在 QObject 基类析构阶段销毁时 m_sections 等（命令与完整理由见 PR_BODY） |
| 210 | product-baseline | concurrent infer on one shared plugin session is serialized (completion 13/15) | test_plugin_model_bridge.cpp:128: FAILED: REQUIRE( session ) -> 0 test cases: 1 \ | 1 failed |
| 211 | product-baseline | unload closes the barrier: a held bridge session refuses by generation, not by race (completion 13/15) | test_plugin_model_bridge.cpp:128: FAILED: REQUIRE( session ) -> 0 test cases: 1 \ | 1 failed |
| 212 | product-baseline | test_planner_handoff_e2e::Hostile proposals are rejected before any lowering can borrow authority | test_planner_handoff_e2e.cpp:313: FAILED: REQUIRE( outcome.accepted ) -> false test cases:  1 \ | 0 passed \ |
| 213 | product-baseline | test_preflight_golden::golden: safe run passes clean | test_preflight_golden.cpp:147: FAILED: REQUIRE( r.verdict == "ok" ) -> "requires_ack" == "ok" test cases:  1 \ | 0 passed \ |
| 214 | product-baseline | test_preflight_golden::golden: warn-list radiometric state is require_ack and ackable | test_preflight_golden.cpp:137: FAILED: REQUIRE( actual == expected ) -> { "SPF_QUALITY_UNKNOWN", "SPF_RADIOMETRIC_STATE_MISMATCH" } == { "SP | 已清偿（R6）：夹具对齐质量掩膜 rev2 云量事实与 claims(kind=known) 契约；combined 反泄漏断言改断 skipped |
| 215 | product-baseline | test_preflight_golden::golden: missing nir band is blocked | test_preflight_golden.cpp:137: FAILED: REQUIRE( actual == expected ) -> { "SPF_BAND_ROLE_MISSING", "SPF_QUALITY_UNKNOWN" } == { "SPF_BAND_RO | 已清偿（R6）：夹具对齐质量掩膜 rev2 云量事实与 claims(kind=known) 契约；combined 反泄漏断言改断 skipped |
| 216 | product-baseline | test_preflight_golden::golden: crs mismatch on a pair is blocked | test_preflight_golden.cpp:137: FAILED: REQUIRE( actual == expected ) -> { "SPF_CRS_MISMATCH", "SPF_QUALITY_UNKNOWN" } == { "SPF_CRS_MISMATCH | 已清偿（R6）：夹具对齐质量掩膜 rev2 云量事实与 claims(kind=known) 契约；combined 反泄漏断言改断 skipped |
| 217 | product-baseline | test_preflight_golden::golden: coarse resolution ratio is blocked | test_preflight_golden.cpp:137: FAILED: REQUIRE( actual == expected ) -> { "SPF_GRID_RESOLUTION_MISMATCH", "SPF_QUALITY_UNKNOWN" } == { "SPF_ | 已清偿（R6）：夹具对齐质量掩膜 rev2 云量事实与 claims(kind=known) 契约；combined 反泄漏断言改断 skipped |
| 218 | product-baseline | test_preflight_golden::golden: undeclared operator is require_ack | test_preflight_golden.cpp:137: FAILED: REQUIRE( actual == expected ) -> { "SPF_OPERATOR_UNKNOWN", "SPF_QUALITY_UNKNOWN" } == { "SPF_OPERATOR | 已清偿（R6）：夹具对齐质量掩膜 rev2 云量事实与 claims(kind=known) 契约；combined 反泄漏断言改断 skipped |
| 219 | product-baseline | test_preflight_golden::golden: temporal shortfall blocks | test_preflight_golden.cpp:137: FAILED: REQUIRE( actual == expected ) -> { "SPF_QUALITY_UNKNOWN", "SPF_TEMPORAL_SCENES_INSUFFICIENT" } == { " | 已清偿（R6）：夹具对齐质量掩膜 rev2 云量事实与 claims(kind=known) 契约；combined 反泄漏断言改断 skipped |
| 220 | product-baseline | test_runtime_python_channel_r4::Pool auto-heal replays an in-flight request onto the restarted worker | test_runtime_python_channel_r4.cpp:586: FAILED: {Unknown expression after the reported line} due to a fatal error condition: SIGSEGV - Segme | 已清偿（R6b）：测试基建修复 modal_watchdog：QCoreApplication 下 qApp 宏非空导致对非 GUI app 调 activeModalWidget SIGSEGV， |
| 221 | product-baseline | test_runtime_python_channel_r4::Pool replay answers recovered requests whose retry budget is exhausted | test_runtime_python_channel_r4.cpp:607: FAILED: {Unknown expression after the reported line} due to a fatal error condition: SIGSEGV - Segme | 已清偿（R6b）：测试基建修复 modal_watchdog：QCoreApplication 下 qApp 宏非空导致对非 GUI app 调 activeModalWidget SIGSEGV， |
| 222 | product-baseline | test_runtime_python_channel_r4::Recovery watchdog answers pending calls when the restarted worker never connects | test_runtime_python_channel_r4.cpp:624: FAILED: {Unknown expression after the reported line} due to a fatal error condition: SIGSEGV - Segme | 已清偿（R6b）：测试基建修复 modal_watchdog：QCoreApplication 下 qApp 宏非空导致对非 GUI app 调 activeModalWidget SIGSEGV， |
| 223 | product-baseline | test_runtime_python_channel_r4::acquireWorker is safe under concurrent worker loss and restart cycles (#1486) | test_runtime_python_channel_r4.cpp:667: FAILED: {Unknown expression after the reported line} due to a fatal error condition: SIGSEGV - Segme | 已清偿（R6b）：测试基建修复 modal_watchdog：QCoreApplication 下 qApp 宏非空导致对非 GUI app 调 activeModalWidget SIGSEGV， |
| 224 | product-baseline | test_parity_state_mirror_r4::SW-1: spectral panel renders the loaded table identity | test_parity_state_mirror_r4.cpp:331: FAILED: REQUIRE( loaded ) -> false with message: loader errorprovenance.createdAtMs: missing or not a n | 已清偿（R11d）：R11d 批次2定向修复并通过 CTest -j1 验证（含 23 个测试二进制内全部基线失败项复验 27/27 绿） |
| 225 | product-baseline | test_parity_state_mirror_r4::SW-3: spectrum selection projects id and index | test_parity_state_mirror_r4.cpp:379: FAILED: REQUIRE( panel.setTablePath( tablePath ) ) -> false test cases: 1 \ | 1 failed |
| 226 | product-baseline | test_parity_state_mirror_r4::RS-2: clearing the summary empties every rendered block | test_parity_state_mirror_r4.cpp:441: FAILED: CHECK( status->text().isEmpty() ) -> false test cases:  1 \ | 0 passed \ |
| 227 | product-baseline | test_parity_state_mirror_r4::ES-0: empty state CTA honours visibility gating | test_parity_state_mirror_r4.cpp:627: FAILED: CHECK( spy.count() == 1 ) -> 2 == 1 test cases: 1 \ | 1 failed |
| 228 | product-baseline | test_parity_restore_failsafe_r4::TB-1: toolbar flow host mirrors visibility without touching actions | test_parity_restore_failsafe_r4.cpp:262: FAILED: CHECK( rightToggle->isChecked() ) -> false test_parity_restore_failsafe_r4.cpp:271: FAILED: | 已清偿（R11d）：R11d 批次2定向修复并通过 CTest -j1 验证（含 23 个测试二进制内全部基线失败项复验 27/27 绿） |
| 229 | product-baseline | test_preflight_authority_invalidation::invalidateAsset: re-imported radiometric unit reaches preflight and the broker drops the stale bundle | test_preflight_authority_invalidation.cpp:312: FAILED: CHECK( radiometric->outcome == "finding" ) -> "insufficient_facts" == "finding" test_ | 已清偿（R6）：夹具对齐质量掩膜 rev2 云量事实与 claims(kind=known) 契约；combined 反泄漏断言改断 skipped |
| 230 | product-baseline | test_preflight_authority_invalidation::invalidateAllAssets: stale pass can never survive (pass pin dies with the passport) | test_preflight_authority_invalidation.cpp:504: FAILED: CHECK( before.verdict == "ok" ) -> "requires_ack" == "ok" test cases:  1 \ | 0 passed |
| 231 | product-baseline | test_preflight_authority_invalidation::notifyProjectSwitch: previous project's facts stop answering; new project's facts serve; no cross-project leakage | test_preflight_authority_invalidation.cpp:527: FAILED: REQUIRE( L.evaluate().verdict == "ok" ) -> "requires_ack" == "ok" test cases:  1 \ | 0 |
| 232 | product-baseline | test_preflight_authority_invalidation::notifyProjectSwitch A->B->A: returning to A serves the MUTATED passport, not the remembered original | test_preflight_authority_invalidation.cpp:562: FAILED: CHECK( hasCode( report, "SPF_RADIOMETRIC_STATE_MISMATCH" ) ) -> false test cases:  1 | 已清偿（R6）：夹具对齐质量掩膜 rev2 云量事实与 claims(kind=known) 契约；combined 反泄漏断言改断 skipped |
| 233 | product-baseline | test_preflight_authority_invalidation::setCapabilityFacts: operator removed by the new authority flips preflight to typed unknown — shared table, both consumers | test_preflight_authority_invalidation.cpp:602: FAILED: REQUIRE( L.evaluate().verdict == "ok" ) -> "requires_ack" == "ok" test cases:  1 \ | 0 |
| 234 | product-baseline | test_preflight_authority_invalidation::combined invalidation: asset seam + capability seam in one round move BOTH consumers (no partial staleness) | test_preflight_authority_invalidation.cpp:648: FAILED: REQUIRE( L.evaluate().verdict == "ok" ) -> "requires_ack" == "ok" test cases:  1 \ | 0 |
| 235 | product-baseline | test_preflight_authority_invalidation::broker and preflight project the SAME authority consistently | test_preflight_authority_invalidation.cpp:845: FAILED: REQUIRE( mismatches.size() == 1 ) -> 0 == 1 test cases:  1 \ | 0 passed \ |
| 236 | product-baseline | r5::sar_coregister output declares its NaN resampling voids | test_r5_nodata_contracts.cpp:373: FAILED: {Unknown expression after the reported line} due to unexpected exception with message: Computation | 未清偿 · deferred-owned-by-02：r5::sar_coregister 配准抛 ComputationError: COREGISTRATION_FAILED: fewer than 3 con（命令与完整理由见 PR_BODY） |
| 237 | product-baseline | test_runtime_pool_recovery_r5::Socket EOF with a live worker recovers; the death-triggering control request ends typed | test_runtime_pool_recovery_r5.cpp:372: FAILED: {Unknown expression after the reported line} due to a fatal error condition: SIGSEGV - Segmen | 已清偿（R6b）：测试基建修复 modal_watchdog：QCoreApplication 下 qApp 宏非空导致对非 GUI app 调 activeModalWidget SIGSEGV， |
| 238 | product-baseline | test_runtime_pool_recovery_r5::Exhausting the crash budget retires the node and answers typed (no crash loop) | test_runtime_pool_recovery_r5.cpp:412: FAILED: {Unknown expression after the reported line} due to a fatal error condition: SIGSEGV - Segmen | 已清偿（R6b）：测试基建修复 modal_watchdog：QCoreApplication 下 qApp 宏非空导致对非 GUI app 调 activeModalWidget SIGSEGV， |
| 239 | product-baseline | test_runtime_pool_recovery_r5::Workers that keep serving earn crash budget back (dead-worker recycling) | test_runtime_pool_recovery_r5.cpp:536: FAILED: {Unknown expression after the reported line} due to a fatal error condition: SIGSEGV - Segmen | 已清偿（R6b）：测试基建修复 modal_watchdog：QCoreApplication 下 qApp 宏非空导致对非 GUI app 调 activeModalWidget SIGSEGV， |
| 240 | product-baseline | test_runtime_pool_recovery_r5::Retiring a node answers requests recovered by EARLIER cycles (pre-connect death streak) | test_runtime_pool_recovery_r5.cpp:660: FAILED: {Unknown expression after the reported line} due to a fatal error condition: SIGSEGV - Segmen | 已清偿（R6b）：测试基建修复 modal_watchdog：QCoreApplication 下 qApp 宏非空导致对非 GUI app 调 activeModalWidget SIGSEGV， |
| 241 | product-baseline | test_runtime_pool_recovery_r5::A restarted worker that never connects hits the typed restart watchdog | test_runtime_pool_recovery_r5.cpp:840: FAILED: {Unknown expression after the reported line} due to a fatal error condition: SIGSEGV - Segmen | 已清偿（R6b）：测试基建修复 modal_watchdog：QCoreApplication 下 qApp 宏非空导致对非 GUI app 调 activeModalWidget SIGSEGV， |
| 242 | product-baseline | test_runtime_pool_recovery_r5::Repeated real recovery cycles leak no fds, zombies or workers | test_runtime_pool_recovery_r5.cpp:870: FAILED: {Unknown expression after the reported line} due to a fatal error condition: SIGSEGV - Segmen | 已清偿（R6b）：测试基建修复 modal_watchdog：QCoreApplication 下 qApp 宏非空导致对非 GUI app 调 activeModalWidget SIGSEGV， |
| 243 | product-baseline | test_verifier_drift_14::verifier14 drift: the mirrored fact vocabulary still matches the harness table | test_verifier_drift_14.cpp:207: FAILED: REQUIRE( onlyInHarness.empty() ) -> false with messages: keys only in harness kFactKeys: source_kind | 已清偿（R11c）：产品/镜像同步 checks_artifact.cpp mirroredFactKeys 补 source_kind（kFactKeys 末尾对应项） |
| 244 | product-baseline | test_verifier_adversarial_14::adversarial G-8e: the evidence-byte budget distrusts an oversized record | test_verifier_adversarial_14.cpp:529: FAILED: REQUIRE( report.results[0].status == CheckStatus::Indeterminate ) -> 1 == 2 test cases: 1 \ | 1 |
| 245 | product-baseline | test_teaching_admin_checkpoint_stamp_r16_c_t06::checkpoint stamp rejects a middle-only content swap (fixed-stride interior sampling) | test_teaching_admin_checkpoint_stamp_r16_c_t06.cpp:397: FAILED: CHECK( second.resumed == 0 ) -> 1 == 0 test_teaching_admin_checkpoint_stamp_ | 未清偿 · needs-owner：中间区段内容交换后 second.resumed=1（期望 0）、regrades=0（期望 1）（:397-398），固定步长内部抽样漏检交换区段（命令与完整理由见 PR_BODY） |
| 246 | product-baseline | test_teaching_admin_rubric_weights_r16_c_t06::finite positive weights still validate (no over-rejection) | test_teaching_admin_rubric_weights_r16_c_t06.cpp:189: FAILED: CHECK( validateProcessRubric( processRubric( 10.0, 10.0, QJsonArray{ stageCrit | 已清偿（R11d）：R11d 批次2定向修复并通过 CTest -j1 验证（含 23 个测试二进制内全部基线失败项复验 27/27 绿） |
| 247 | product-baseline | test_r15_E_batch_refusal_accounting::a non-batch JSON document is refused, never summarized as empty | test_r15_E_batch_refusal_accounting.cpp:296: FAILED: CHECK( error.contains( (QString(QtPrivate::qMakeStringPrivate(u"" "rows"))) ) ) -> fals | 已清偿（R11d-part1）（needs-contract-review）：契约漂移：batch_assessment schema-first 守卫先报 schema 错误而非 rows；测试断言 error 含 schema |
| 248 | fixture-path | R21-B e2e: import → dataset → inference → run/lineage → bundle replay | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 249 | product-baseline | R21-B e2e: failed inference leaves no half product | test_r21_b_end_to_end.cpp:287: FAILED: REQUIRE_THROWS_AS( engine.run( inputPath.toStdString(), {}, refused.toStdString(), context ), sicnu:: | 已清偿（R11d-part3）：产品修复：src/operators/runtime/model_publish.cpp ProductPublishGuard 在泊车(park)前拒绝已存在的目录目标（QFil |
| 250 | product-baseline | promotion reports a failed source-asset link instead of silent success (#1702) | test_r22_data_security_consistency.cpp:542: FAILED: REQUIRE( ok.has_value() ) -> false test cases: 1 \ | 1 failed |
| 251 | product-baseline | chatty jobs keep bounded logLines with drop accounting (#1705) | test_r22_agent_job_logs.cpp:81: FAILED: CHECK( snap->logLines.size() == 10'000 ) -> 9999 (0x270f) == 10000 (0x2710) test_r22_agent_job_logs. | 已清偿（R11b）（needs-contract-review）：契约对齐 job_engine.h 块驱逐迟滞窗口 [kJobLogKeepLines=5000, kMaxJobLogLines=10000]，断言窗口范围与 dropped 守 |
| 252 | product-baseline | a timed-out plugin load leaves no ghost py: algorithm (#1691) | test_r22_agent_ghost_algo.cpp:111: FAILED: CHECK( error.contains( (QString(QtPrivate::qMakeStringPrivate(u"" "initialization failed"))) ) ) | 已清偿（R11d-sibling）：产品修复 python_plugin_host.cpp ensurePool 候选列表 prepend SICNU_SOURCE_DIR/src/python/scripts/wo |
| 253 | fixture-path | r24_b_detection_nodata::detection lane feeds declared NoData sentinels as zero, not raw (raster-lane parity, R24-B) | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 254 | fixture-path | r24_b_detection_nodata::detection lane leaves sentinel-free rasters untouched (control) | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 255 | product-baseline | r24_b_metamorphic::a valid tail batch survives trailing all-NoData tiles (R24-B, R1 tail-batch fix) | test_r24_b_metamorphic.cpp:200: FAILED: CHECK( classZero > 0 ) -> 0 > 0 test_r24_b_metamorphic.cpp:201: FAILED: CHECK( classOne > 0 ) | 未清偿 · deferred-owned-by-02：分类尾批次在有效尾带（x=64..95）class 0 与 class 1 计数均为 0（:200-201），分类标签非预期 argmax 类（命令与完整理由见 PR_BODY） |
| 256 | product-baseline | r24_b_metamorphic::classification labels are invariant under tile size, feathering and re-runs (R24-B metamorphic) | test_r24_b_metamorphic.cpp:305: FAILED: CHECK( std::find( reference.begin(), reference.end(), 2 ) != reference.end() ) -> {?} != {?} test ca | 未清偿 · deferred-owned-by-02：metamorphic 参考标签中缺少类别 2（:305 find(...,2)==end），与上一条尾批次标签异常同属分类算子输出分布问题（track 02 （命令与完整理由见 PR_BODY） |
| 257 | product-baseline | rs:temporal_smooth E2E: dated stack to smoothed bands, reproducible | test_r24_a_e2e_temporal.cpp:155: FAILED: CHECK( noData == Catch::Approx( -9999.0 ) ) -> nan == Approx( -9999.0 ) test cases:  1 \ | 0 passed |
| 258 | product-baseline | test_r25_b_import_preflight::import preflight does not refuse a directory product root | test_r25_b_import_preflight.cpp:388: FAILED: REQUIRE( report.completeness == (QString(QtPrivate::qMakeStringPrivate(u"" "complete"))) ) -> { | 已清偿（R11d）：R11d 批次2定向修复并通过 CTest -j1 验证（含 23 个测试二进制内全部基线失败项复验 27/27 绿） |
| 259 | product-baseline | test_r25_d_cartography_dock::export and produce gating follows draft/composed readiness | test_r25_d_cartography_dock.cpp:97: FAILED: CHECK( exportBtn->isEnabled() ) -> false test cases:  1 \ | 0 passed \ |
| 260 | product-baseline | test_r27_t03_dock_lifecycle::r27/t03 dock: armRepairApproval is honest about garbage (#1760) | test_r27_t03_dock_lifecycle.cpp:190: FAILED: CHECK( dock.armRepairApproval(fatWindow, 1000) == "APPROVAL_TTL_EXCESSIVE" ) -> "APPROVAL_MALFO | 已清偿（R11d）：R11d 批次2定向修复并通过 CTest -j1 验证（含 23 个测试二进制内全部基线失败项复验 27/27 绿） |
| 261 | product-baseline | test_r27_t03_secret_redaction::hyphen key spellings are redacted (#1762) | test_r27_t03_secret_redaction.cpp:31: FAILED: CHECK( isSecretKey( "tokenize" ) ) -> false test cases:  1 \ | 0 passed \ |
| 262 | product-baseline | test_r27_t05_grader_window::"#1744 loader rejects windows on the passing side or straddling the band" | test_r27_t05_grader_window.cpp:292: FAILED: CHECK( GradingRubric::fromJson( windowRubricJson( "equals", 0.85, 0.0, 0.60, 0.70 ), err ) .has_ | 已清偿（R11d）（needs-contract-review）：契约漂移：80ee411448 拒绝 equals/range 上的 linearWindow；测试改为 CHECK_FALSE 并补无 window 的 equals 正例 |
| 263 | product-baseline | ROI spectrum re-invoke releases the abandoned tool deferred, exactly once (#1745) | read_mutex_lock ??:? __cxa_finalize ??:? [test-crash] symbols for /usr/lib/libnvidia-glcore.so.620.85.02: _nv019glcore ??:? vk_optimusGetDev | 已清偿（R11d-recheck）：无代码改动；基线 OpenCV Vulkan 宿主环境偶发失败，干净串行 CTest 复测通过 |
| 264 | fixture-path | swarm OPS-RT-1: an ensemble member declaring a derived output contract is refused before any member forward | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 265 | fixture-path | swarm OPS-RT-4: a raster ensemble refuses a member class-vocabulary disagreement and honors a shared one | 相对 __FILE__ 将 tests/data 夹具解析到 build 树（CTest workdir 为 .build/linux-dev/tests） | 已清偿（R2-R3）：CMake 注入 SICNU_SOURCE_DIR；测试改读注入值 |
| 266 | product-baseline | AG-M-6: unknown colorbar ramp refuses; explicit stops still win | test_swarm_fix_agent_cartography.cpp:546: FAILED: REQUIRE( sicnu::agent::cartography::applyComponentDefaults( componentItem, &error ) ) -> f | 已清偿（R11d）：R11d 批次2定向修复并通过 CTest -j1 验证（含 23 个测试二进制内全部基线失败项复验 27/27 绿） |
| 267 | product-baseline | APP-R-2: canvas Run syncs the canvas definition into the runtime session | test_swarm_fix_app.cpp:355: FAILED: CHECK( idleSteps.contains( (QString(QtPrivate::qMakeStringPrivate(u"" "step_a"))) ) ) -> false test case | 已清偿（R11a）：取消后泵事件循环至终态再重跑画布（避免被 already-in-flight 门正当拒绝），删节点后画布真值断言原样保留 |
| 268 | product-baseline | APP-S-2: cancelActiveRun keeps the tracked ids armed for the terminal callback | test_swarm_fix_app.cpp:391: FAILED: CHECK_FALSE( controller.isRunInFlight() ) -> !true test cases: 1 \ | 1 failed |
| 269 | product-baseline | WFC-3: the data family refuses unknown flags and a trailing value flag | test_swarm_fix_workflow_cli.cpp:343: FAILED: CHECK( result.output.find( "--bytes needs a value" ) != std::string::npos ) -> 1844674407370955 | 未清偿 · deferred-owned-by-open-pr-2863：尾部缺值 --bytes 在 src/cli/cli_commands.cpp:3035-3038 分支返回 "--bytes requires 1..6710（命令与完整理由见 PR_BODY） |
| 270 | product-baseline | a scene without NIR blocks preflight and the session refuses to execute | test_r28_t03_production_seams.cpp:298: FAILED: REQUIRE( result.stopReason == stop_reasons::kPreflightBlocked ) -> "INVALID_PLAN" == "PREFLIG | 未清偿 · needs-owner：缺 NIR 在计划/编译阶段即 fail-closed 拒绝（HarnessPlanner::plan draft.valid=false → scientif（命令与完整理由见 PR_BODY） |
| 271 | product-baseline | executor cancel reaches the engine and reports a cancelled outcome |  | 未清偿 · needs-owner：跨线程 cancel 与 poll/join 并发时挂起（串行复测中超 3.5 分钟未返回被终止（命令与完整理由见 PR_BODY） |
| 272 | product-baseline | test_r30_t07_gui::R30-T07 G3: matrix shows typed missing metrics and navigable pages | test_r30_t07_gui.cpp:910: FAILED: CHECK( cell.value( (QString(QtPrivate::qMakeStringPrivate(u"" "kind"))) ).toString() == (QString(QtPrivate | 未清偿 · deferred-owned-by-open-pr-2863：ExperimentStudioDock 矩阵单元 kind 非期望 "missing_metric"（:910）（命令与完整理由见 PR_BODY） |
| 273 | product-baseline | test_r31_t01_model_identity::R31-T01 WP15: directed unload understands package and load identities | test_r31_t01_model_identity.cpp:190: FAILED: CHECK( registry.cachedSessionCount() == 1 ) -> 2 == 1 test_r31_t01_model_identity.cpp:193: FAIL | 已清偿（R11d）（needs-contract-review）：R11d 批次2定向修复并通过 CTest -j1 验证（含 23 个测试二进制内全部基线失败项复验 27/27 绿） |
| 274 | python-env | r31_t02::R31-T02 core: ExternalProcess live Python GDAL/NumPy 4x3 GeoTIFF NDVI | ExternalProcess 取 SICNU_PYTHON_EXECUTABLE(3.12 无 osgeo)，宿主 python3(3.14) 有 osgeo | 已清偿（R4）：外部 python3 子进程剥 PYTHON* pin / 回退宿主带 osgeo 解释器 |
| 275 | product-baseline | r32_t05_dock::"#2073: a dock without project context refuses honestly and stays recoverable" | test_r32_t05_agent_dock.cpp:182: FAILED: CHECK( input->toPlainText() == (QString(QtPrivate::qMakeStringPrivate(u"" "NDVI analysis"))) ) -> { | 已清偿（R11d）：R11d 批次2定向修复并通过 CTest -j1 验证（含 23 个测试二进制内全部基线失败项复验 27/27 绿） |
| 276 | product-baseline | r32_t05_dock::"#2074: a destroyed DataManager owner cannot be dereferenced through the dock" | test_r32_t05_agent_dock.cpp:265: FAILED: CHECK( input->toPlainText() == (QString(QtPrivate::qMakeStringPrivate(u"" "after owner destruction" | 已清偿（R11d）：R11d 批次2定向修复并通过 CTest -j1 验证（含 23 个测试二进制内全部基线失败项复验 27/27 绿） |
| 277 | product-baseline | test_operators_swarm_p2_misc::F-S-operators-rs-07-02: recode refuses palette targets outside 16-bit range | test_operators_swarm_p2_misc.cpp:106: FAILED: {Unknown expression after the reported line} due to unexpected exception with message: Invalid | 未清偿 · deferred-owned-by-02：recode 越界目标抛 InvalidParameter: recode mapping '1' targets class id 2147483647（:1（命令与完整理由见 PR_BODY） |
| 278 | product-baseline | GCP .points: unparseable row is skipped, not stored at the origin [R1-app-P2-07] | test_app_swarm_w1_10.cpp:88: FAILED: REQUIRE( rsLoadGcpPointsFile( path, QgsCoordinateReferenceSystem(), loaded ) ) -> false test cases: 1 \ | 已清偿（R8）：契约同步 qgsgcplist.cpp 防静默丢控制点的 fail-closed（损坏行返回 false 且清空输出），加正控干净文件 2 点全断言（needs-contract- |
| 279 | product-baseline | DatasetStore: latestAnnotationTip picks the newest chain tip [F-S-dataset-02-01] | test_data_swarm_w1_15.cpp:175: FAILED: REQUIRE( store.addAnnotation( older ).has_value() ) -> false test cases: 1 \ | 1 failed |
| 280 | product-baseline | environment stamping is structural and the target-scan finaliser stays last | test_buildci_swarm_w2b_32.cpp:60: FAILED: CHECK( text.indexOf( (QString(QtPrivate::qMakeStringPrivate(u"" "sicnu_add_test("))), qmlPos ) < 0 | 已清偿（R11a）：tests/CMakeLists.txt 把漏在 finaliser 后的 test_verification_wave4_lattice 注册块移到 QML finaliser |
| 281 | python-env | check_braces: comments and character literals do not affect balance [R1-scripts-P3-07] | QProcess 起 PATH python3(3.14) 继承 3.12 PYTHONHOME/PYTHONPATH → SRE MAGIC mismatch | 已清偿（R4）：外部 python3 子进程剥 PYTHON* pin / 回退宿主带 osgeo 解释器 |
| 282 | python-env | spectral library check: single-entry families report a validation problem [R1-data-P3-01] | QProcess 起 PATH python3(3.14) 继承 3.12 PYTHONHOME/PYTHONPATH → SRE MAGIC mismatch | 已清偿（R4）：外部 python3 子进程剥 PYTHON* pin / 回退宿主带 osgeo 解释器 |
| 283 | python-env | spectral library generator emits schema-conformant root keys [F-O-data-misc-01-05] | QProcess 起 PATH python3(3.14) 继承 3.12 PYTHONHOME/PYTHONPATH → SRE MAGIC mismatch | 已清偿（R4）：外部 python3 子进程剥 PYTHON* pin / 回退宿主带 osgeo 解释器 |
| 284 | python-env | python operator demo: publication count reaches the message bar [R1-_longtail-P3-45] | QProcess 起 PATH python3(3.14) 继承 3.12 PYTHONHOME/PYTHONPATH → SRE MAGIC mismatch | 已清偿（R4）：外部 python3 子进程剥 PYTHON* pin / 回退宿主带 osgeo 解释器 |
| 285 | python-env | snapshot diff ref: wrongly typed schema members raise ValueError not AttributeError [R1-_longtail-P3-47] | QProcess 起 PATH python3(3.14) 继承 3.12 PYTHONHOME/PYTHONPATH → SRE MAGIC mismatch | 已清偿（R4）：外部 python3 子进程剥 PYTHON* pin / 回退宿主带 osgeo 解释器 |
| 286 | python-env | audit i18n strings: --auto without ripgrep fails clean, no dead regex, no leaked handle [R1-scripts-P3-10] | QProcess 起 PATH python3(3.14) 继承 3.12 PYTHONHOME/PYTHONPATH → SRE MAGIC mismatch | 已清偿（R4）：外部 python3 子进程剥 PYTHON* pin / 回退宿主带 osgeo 解释器 |
| 287 | python-env | perf observatory compare: missing wall_ms is no data, workload-less records are skipped [R1-scripts-P3-09] | QProcess 起 PATH python3(3.14) 继承 3.12 PYTHONHOME/PYTHONPATH → SRE MAGIC mismatch | 已清偿（R4）：外部 python3 子进程剥 PYTHON* pin / 回退宿主带 osgeo 解释器 |
| 288 | python-env | benchmark harness: cancelling polls are paced and the workdir is cleaned [R1-scripts-P3-08] | QProcess 起 PATH python3(3.14) 继承 3.12 PYTHONHOME/PYTHONPATH → SRE MAGIC mismatch | 已清偿（R4）：外部 python3 子进程剥 PYTHON* pin / 回退宿主带 osgeo 解释器 |
| 289 | python-env | lab registry gate: malformed steps are typed violations [F-O-data-labs-02-01] | QProcess 起 PATH python3(3.14) 继承 3.12 PYTHONHOME/PYTHONPATH → SRE MAGIC mismatch | 已清偿（R4）：外部 python3 子进程剥 PYTHON* pin / 回退宿主带 osgeo 解释器 |
| 290 | python-env | LabSpec schema makes steps conditional on the guided-walk version [F-O-data-labs-02-01] | QProcess 起 PATH python3(3.14) 继承 3.12 PYTHONHOME/PYTHONPATH → SRE MAGIC mismatch | 已清偿（R4）：外部 python3 子进程剥 PYTHON* pin / 回退宿主带 osgeo 解释器 |
| 291 | python-env | lab registry gate: corrupt lab JSON is a typed violation, not a traceback [R1-scripts-P3-13] | QProcess 起 PATH python3(3.14) 继承 3.12 PYTHONHOME/PYTHONPATH → SRE MAGIC mismatch | 已清偿（R4）：外部 python3 子进程剥 PYTHON* pin / 回退宿主带 osgeo 解释器 |
| 292 | python-env | mcp stdio check: failure path kills and reaps a SIGTERM-ignoring child [R1-scripts-P3-12] | QProcess 起 PATH python3(3.14) 继承 3.12 PYTHONHOME/PYTHONPATH → SRE MAGIC mismatch | 已清偿（R4）：外部 python3 子进程剥 PYTHON* pin / 回退宿主带 osgeo 解释器 |
| 293 | python-env | merge registration integrity: nested-paren one-line ifs keep correct depth attribution [R1-scripts-P3-14] | QProcess 起 PATH python3(3.14) 继承 3.12 PYTHONHOME/PYTHONPATH → SRE MAGIC mismatch | 已清偿（R4）：外部 python3 子进程剥 PYTHON* pin / 回退宿主带 osgeo 解释器 |
| 294 | python-env | translation freshness parser: quoted CMake arguments preserve the lupdate scope [R1-scripts-P3-15] | QProcess 起 PATH python3(3.14) 继承 3.12 PYTHONHOME/PYTHONPATH → SRE MAGIC mismatch | 已清偿（R4）：外部 python3 子进程剥 PYTHON* pin / 回退宿主带 osgeo 解释器 |
| 295 | python-env | merge loss audit: negative --max-merges is refused [R1-scripts-P3-20] | QProcess 起 PATH python3(3.14) 继承 3.12 PYTHONHOME/PYTHONPATH → SRE MAGIC mismatch | 已清偿（R4）：外部 python3 子进程剥 PYTHON* pin / 回退宿主带 osgeo 解释器 |
| 296 | python-env | narrow targets: ctest registration command names are unique [R1-scripts-P3-18] | QProcess 起 PATH python3(3.14) 继承 3.12 PYTHONHOME/PYTHONPATH → SRE MAGIC mismatch | 已清偿（R4）：外部 python3 子进程剥 PYTHON* pin / 回退宿主带 osgeo 解释器 |
| 297 | python-env | narrow targets: helper discovery binds the registered parameter [R1-scripts-P3-19] | QProcess 起 PATH python3(3.14) 继承 3.12 PYTHONHOME/PYTHONPATH → SRE MAGIC mismatch | 已清偿（R4）：外部 python3 子进程剥 PYTHON* pin / 回退宿主带 osgeo 解释器 |
| 298 | python-env | resource_guard: staged name collisions are not lock conflicts [R1-scripts-P3-21] | QProcess 起 PATH python3(3.14) 继承 3.12 PYTHONHOME/PYTHONPATH → SRE MAGIC mismatch | 已清偿（R4）：外部 python3 子进程剥 PYTHON* pin / 回退宿主带 osgeo 解释器 |
| 299 | python-env | review_pack: unused EXIT_FAILURE is not imported [R1-scripts-P3-22] | QProcess 起 PATH python3(3.14) 继承 3.12 PYTHONHOME/PYTHONPATH → SRE MAGIC mismatch | 已清偿（R4）：外部 python3 子进程剥 PYTHON* pin / 回退宿主带 osgeo 解释器 |
| 300 | python-env | mutation_checks: trailing --filter is a usage error [R1-scripts-P3-27] | QProcess 起 PATH python3(3.14) 继承 3.12 PYTHONHOME/PYTHONPATH → SRE MAGIC mismatch | 已清偿（R4）：外部 python3 子进程剥 PYTHON* pin / 回退宿主带 osgeo 解释器 |
| 301 | python-env | merge loss audit test: unused os import is gone [R1-scripts-P3-23] | QProcess 起 PATH python3(3.14) 继承 3.12 PYTHONHOME/PYTHONPATH → SRE MAGIC mismatch | 已清偿（R4）：外部 python3 子进程剥 PYTHON* pin / 回退宿主带 osgeo 解释器 |
| 302 | python-env | export lab map MCP: empty content and broken pipe are typed failures [R1-scripts-P3-28] | QProcess 起 PATH python3(3.14) 继承 3.12 PYTHONHOME/PYTHONPATH → SRE MAGIC mismatch | 已清偿（R4）：外部 python3 子进程剥 PYTHON* pin / 回退宿主带 osgeo 解释器 |
| 303 | python-env | exprs new plugin: native entrypoint suffix follows the platform [R1-scripts-P3-25] | QProcess 起 PATH python3(3.14) 继承 3.12 PYTHONHOME/PYTHONPATH → SRE MAGIC mismatch | 已清偿（R4）：外部 python3 子进程剥 PYTHON* pin / 回退宿主带 osgeo 解释器 |
| 304 | python-env | perf report: schema-matching record without workload is skipped [R1-scripts-P3-32] | QProcess 起 PATH python3(3.14) 继承 3.12 PYTHONHOME/PYTHONPATH → SRE MAGIC mismatch | 已清偿（R4）：外部 python3 子进程剥 PYTHON* pin / 回退宿主带 osgeo 解释器 |
| 305 | python-env | function template generator: operator variants survive list quoting [R1-scripts-P3-17] | QProcess 起 PATH python3(3.14) 继承 3.12 PYTHONHOME/PYTHONPATH → SRE MAGIC mismatch | 已清偿（R4）：外部 python3 子进程剥 PYTHON* pin / 回退宿主带 osgeo 解释器 |
| 306 | python-env | verification ladder: unknown lanes fail before --until filtering [R1-scripts-P3-29] | QProcess 起 PATH python3(3.14) 继承 3.12 PYTHONHOME/PYTHONPATH → SRE MAGIC mismatch | 已清偿（R4）：外部 python3 子进程剥 PYTHON* pin / 回退宿主带 osgeo 解释器 |
| 307 | product-baseline | decision record: empty selected object is rejected [F-S-agent-loop-01-04] | test_agent_swarm_w4_13.cpp:170: FAILED: CHECK_FALSE( sicnu::agent_loop::DecisionRecord::fromJson( doc, &error ).has_value() ) -> !true test_ | 已清偿（R11d）（needs-contract-review）：契约漂移：2fcb6c2ab1 刻意兼容 legacy 空 selected 对象；测试改为空对象接受、非对象/缺失拒绝（保留 fail-closed 覆盖） |
| 308 | source-root-env | test_processing_swarm_w4_43::W4-43 radiometric QA guards flag indexing and null buffers | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | 已清偿（R2-R3）：SicnuTestEnv 注入 SICNU_SOURCE_DIR 环境变量 |
| 309 | source-root-env | test_processing_swarm_w4_43::W4-43 radiometric transition records the implemented generic TOA formula | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | 已清偿（R2-R3）：SicnuTestEnv 注入 SICNU_SOURCE_DIR 环境变量 |
| 310 | source-root-env | test_processing_swarm_w4_43::W4-43 matcher continues pyramid after unusable coarse levels | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | 已清偿（R2-R3）：SicnuTestEnv 注入 SICNU_SOURCE_DIR 环境变量 |
| 311 | source-root-env | test_processing_swarm_w4_43::W4-43 registration quality is honest for zero inliers and non-finite samples | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | 已清偿（R2-R3）：SicnuTestEnv 注入 SICNU_SOURCE_DIR 环境变量 |
| 312 | source-root-env | test_processing_swarm_w4_43::W4-43 RPC affine fit normalizes coordinate scale | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | 已清偿（R2-R3）：SicnuTestEnv 注入 SICNU_SOURCE_DIR 环境变量 |
| 313 | source-root-env | test_processing_swarm_w4_43::W4-43 SAR calibration writes the selected band and avoids misleading incidence metadata | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | 已清偿（R2-R3）：SicnuTestEnv 注入 SICNU_SOURCE_DIR 环境变量 |
| 314 | source-root-env | test_processing_swarm_w4_43::W4-43 SAR complex tile access is bounds asserted | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | 已清偿（R2-R3）：SicnuTestEnv 注入 SICNU_SOURCE_DIR 环境变量 |
| 315 | source-root-env | test_processing_swarm_w4_43::W4-43 geocoding RTC factor uses the acute incidence domain | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | 已清偿（R2-R3）：SicnuTestEnv 注入 SICNU_SOURCE_DIR 环境变量 |
| 316 | source-root-env | test_processing_swarm_w4_43::W4-43 InSAR coregistration reports an arithmetic mean peak ratio | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | 已清偿（R2-R3）：SicnuTestEnv 注入 SICNU_SOURCE_DIR 环境变量 |
| 317 | source-root-env | test_processing_swarm_w4_43::W4-43 SAR metadata trims whitespace-bearing declarations | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | 已清偿（R2-R3）：SicnuTestEnv 注入 SICNU_SOURCE_DIR 环境变量 |
| 318 | source-root-env | test_processing_swarm_w4_43::W4-43 SAR pair network documentation matches list-order pairing | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | 已清偿（R2-R3）：SicnuTestEnv 注入 SICNU_SOURCE_DIR 环境变量 |
| 319 | source-root-env | test_processing_swarm_w4_43::W4-43 SAR ratio rejects negative power samples | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | 已清偿（R2-R3）：SicnuTestEnv 注入 SICNU_SOURCE_DIR 环境变量 |
| 320 | source-root-env | test_processing_swarm_w4_43::W4-43 speckle method parser tolerates a null ok out-pointer | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | 已清偿（R2-R3）：SicnuTestEnv 注入 SICNU_SOURCE_DIR 环境变量 |
| 321 | source-root-env | test_processing_swarm_w4_43::W4-43 acquisition time parser rejects signed numeric fields | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | 已清偿（R2-R3）：SicnuTestEnv 注入 SICNU_SOURCE_DIR 环境变量 |
| 322 | source-root-env | test_processing_swarm_w4_43::W4-43 topographic phase owns one wrapping implementation and no dead stats struct | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | 已清偿（R2-R3）：SicnuTestEnv 注入 SICNU_SOURCE_DIR 环境变量 |
| 323 | source-root-env | test_processing_swarm_w4_43::W4-43 unwrap provider validates output size before allocation | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | 已清偿（R2-R3）：SicnuTestEnv 注入 SICNU_SOURCE_DIR 环境变量 |
| 324 | source-root-env | test_processing_swarm_w4_43::W4-43 Landsat role fallback documentation matches implementation | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | 已清偿（R2-R3）：SicnuTestEnv 注入 SICNU_SOURCE_DIR 环境变量 |
| 325 | source-root-env | test_processing_swarm_w4_43::W4-43 STARFM spatial decay is an effective exponent and speculative classes field is gone | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | 已清偿（R2-R3）：SicnuTestEnv 注入 SICNU_SOURCE_DIR 环境变量 |
| 326 | source-root-env | test_processing_swarm_w4_43::W4-43 spectral anomaly covariance finalization validates matrix shape | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | 已清偿（R2-R3）：SicnuTestEnv 注入 SICNU_SOURCE_DIR 环境变量 |
| 327 | source-root-env | test_processing_swarm_w4_43::W4-43 detection scratch honors reserve-capacity callers | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | 已清偿（R2-R3）：SicnuTestEnv 注入 SICNU_SOURCE_DIR 环境变量 |
| 328 | source-root-env | test_processing_swarm_w4_43::W4-43 hybrid similarity invalidates every metric together | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | 已清偿（R2-R3）：SicnuTestEnv 注入 SICNU_SOURCE_DIR 环境变量 |
| 329 | source-root-env | test_processing_swarm_w4_43::W4-43 spectral index sentinel comment no longer misstates normalizedDifference | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | 已清偿（R2-R3）：SicnuTestEnv 注入 SICNU_SOURCE_DIR 环境变量 |
| 330 | source-root-env | test_processing_swarm_w4_43::W4-43 sensor profiles reject non-finite wavelength and FWHM | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | 已清偿（R2-R3）：SicnuTestEnv 注入 SICNU_SOURCE_DIR 环境变量 |
| 331 | source-root-env | test_processing_swarm_w4_43::W4-43 local RX bounds outer windows and caps reserve size | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | 已清偿（R2-R3）：SicnuTestEnv 注入 SICNU_SOURCE_DIR 环境变量 |
| 332 | source-root-env | W4-46 markdown export uses variable-width code spans | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | 已清偿（R2-R3）：SicnuTestEnv 注入 SICNU_SOURCE_DIR 环境变量 |
| 333 | source-root-env | W4-46 descriptor normalization and tri-state metadata | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | 已清偿（R2-R3）：SicnuTestEnv 注入 SICNU_SOURCE_DIR 环境变量 |
| 334 | source-root-env | W4-46 validator accepts mixed-case temporal task family | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | 已清偿（R2-R3）：SicnuTestEnv 注入 SICNU_SOURCE_DIR 环境变量 |
| 335 | source-root-env | W4-46 meta catalog writes are staged and atomic | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | 已清偿（R2-R3）：SicnuTestEnv 注入 SICNU_SOURCE_DIR 环境变量 |
| 336 | source-root-env | W4-46 atomic adapter shares scalar and file-format interpretation | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | 已清偿（R2-R3）：SicnuTestEnv 注入 SICNU_SOURCE_DIR 环境变量 |
| 337 | source-root-env | W4-46 fused planner restarts at current step and does not stop at two | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | 已清偿（R2-R3）：SicnuTestEnv 注入 SICNU_SOURCE_DIR 环境变量 |
| 338 | source-root-env | W4-46 worker completion contracts honor cancellation and lifetime | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | 已清偿（R2-R3）：SicnuTestEnv 注入 SICNU_SOURCE_DIR 环境变量 |
| 339 | source-root-env | W4-46 provider cardinality and cancellation types are explicit | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | 已清偿（R2-R3）：SicnuTestEnv 注入 SICNU_SOURCE_DIR 环境变量 |
| 340 | source-root-env | W4-46 schema rejects malformed bounding boxes and non-finite numerics | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | 已清偿（R2-R3）：SicnuTestEnv 注入 SICNU_SOURCE_DIR 环境变量 |
| 341 | source-root-env | W4-46 task center ownership, staging, cancel reason, and fused autoload contracts | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | 已清偿（R2-R3）：SicnuTestEnv 注入 SICNU_SOURCE_DIR 环境变量 |
| 342 | source-root-env | W4-46 GDAL stream tiles are fully initialized and band contract is fail-closed | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | 已清偿（R2-R3）：SicnuTestEnv 注入 SICNU_SOURCE_DIR 环境变量 |
| 343 | source-root-env | W4-46 staged raster publication includes sidecars | getenv("SICNU_SOURCE_DIR") 未注入回退 "." → ifstream in.good()=false | 已清偿（R2-R3）：SicnuTestEnv 注入 SICNU_SOURCE_DIR 环境变量 |
| 344 | product-baseline | test_buildci_swarm_w6b_06::snapshot diff reference output pinned to the shared contract [F-O-tools-packaging-02-05] | test_buildci_swarm_w6b_06.cpp:138: FAILED: CHECK( actual == expected ) -> {  } == { 's', 'n', 'a', 'p', 's', 'h', 'o', 't', ' ', 's', 'c', ' | 已清偿（R8）：python3 子进程补 hostPythonEnvironment() 剥 PYTHONHOME 等 pin（SRE mismatch 导致空 stdout 被吞） |
| 345 | product-baseline | test_buildci_swarm_w6b_47::lab pack sensor truth matches generated SAR and hyperspectral fixtures [F-O-scripts-03-07] | test_buildci_swarm_w6b_47.cpp:36: FAILED: CHECK( script.contains( (QString(QtPrivate::qMakeStringPrivate(u"" "hyperspectral scene 128x128 wi | 未清偿 · needs-owner-out-of-scope：scripts/gen_lab_packs.py 文案不含测试 :36 期望子串 "hyperspectral scene 128x128 with 10 ba（命令与完整理由见 PR_BODY） |
| 346 | product-baseline | test_buildci_swarm_w6b_55::minute-scale direct add_test gates carry explicit slow tier labels [F-O-build-tests-registration-04-04] | test_buildci_swarm_w6b_55.cpp:300: FAILED: CHECK( missingLabels.isEmpty() ) -> false with message: test_i18n_string_audit | 已清偿（R5）：dataset fixture/preflight output-port/selection-context contract |
| 347 | product-baseline | schema_drift_scan | analyzed 112 tool classes across 35 files DRIFT VIOLATIONS: src/agent/spatial_tools/notifications_tool.cpp::NotificationsTool reads undeclar | 已清偿（R6）：NotificationsTool::inputSchema 局部变量 props 对齐扫描器声明约定 |
| 348 | product-baseline | test_i18n_string_audit | i18n 脚本把无花括号 if 条件里的 objectName 与下一行 setText/addAction 合并误判 hard_en=3 | 已清偿（R2-R4）：if 体补花括号消除 i18n 脚本误判；TIMEOUT 120 保持 FAST 层 |
| 349 | product-baseline | test_xui01_icons_consistency | _unlink_all' has no constant kLinkUnlinkAll — regenerate sicnu_icons.h ✗ alias 'link_visibility' has no constant kLinkVisibility — regenerat | 已清偿（R6）：重新生成 src/app/sicnu_icons.h（217 常量），check_icons_consistency PASS |
| 350 | product-baseline | test_xui02_theme_scaling_bypass | X-UI-02 FAIL — 1 drift(s): ✗ src/app/classification/rs_classify_flowchart_widget.cpp: stylesheet_font shrank 5 -> 0 — debt repaid! update to | 未清偿 · needs-owner-out-of-scope：X-UI-02 报 stylesheet_font 由 5 降至 0（正向清偿债务）要求同步更新 tools/X-UI-02/baseline.json（命令与完整理由见 PR_BODY） |
| 351 | python-env | test_offline_bundle_libraries | shell 测试内 python3(3.14) 继承 PYTHONHOME(3.12) → SRE mismatch / hashlib 冲突 | 已清偿（R4）：外部 python3 子进程剥 PYTHON* pin / 回退宿主带 osgeo 解释器 |
| 352 | product-baseline | test_r23_b_provider_stub_compile | :CudaFreeGuard::CudaFreeGuard(const sicnu::operators::runtime::{anonymous}::TensorRtRuntime::infer(const cv::Mat&)::CudaFreeGuard&)’ (delete | 已清偿（R11d-part1）：产品修复：src/operators/runtime/tensorrt_provider.cpp CudaFreeGuard 补 CudaFreeGuard() = default |
| 353 | product-baseline | test_catch_forwarding | n-202612/tests/cmake/test_catch_forwarding.cmake:35 (catch_discover_tests_impl) CMake Error at /home/kevin/projects/rs-studio/exp-rs-foundat | 未清偿 · needs-owner-out-of-scope：Catch2 转发发现占位脚本用 set(_placeholder_script ...) 拼接多行使第 2 行以 ";" 开头，cmake -P 报 unqu（命令与完整理由见 PR_BODY） |
| 354 | python-env | test_python_runtime_packaging | PYTHONEXECUTABLE 被子进程继承，uv python 误定位 prefix 输出非 JSON 前缀行 | 已清偿（R4）：外部 python3 子进程剥 PYTHON* pin / 回退宿主带 osgeo 解释器 |


## R1 权威逐条表（2026-12-25 本机全量复跑，91 条；由 chunk meta × 处置台账生成，`matched=91 / unmatched=0`；批次 1–8 定稿版）
### fixed-product (8)

| # | 基线用例 | 处置 | 备注 |
| --- | --- | --- | --- |
| 1 | hillshadeMultidirectional keeps exact NoData and the 8-way mean (#2094) | batch 1 · B3 | per-direction evidence tracking (PROC-A2-4 sentinel accumulated /8 → 1-ULP drift) |
| 2 | Provider failures crash/truncate/NaN leave typed errors and no half-products | batch 1 · B4 | NaN-hole refusal left result.unwrapped populated (half-product) |
| 3 | terrain operators accept a legacy undeclared input with a warning | batch 1 · B1 | #2865: DOMAIN_ASSUMED write nested in the undeclared branch of rs_sar_terrain_correction |
| 4 | test_r15_B_geodata_persistence::R4-03: the engaged policy covers httpFetch, identity, /vsicurl/ and CPLHTTPFetch | batch 4 | use-after-free: GDAL >= 3.13 destroys the handler InstallHandler replaces (/vsicurl/ and /vsicurl? share one object); wrapper forwarded to it on disengage and in the pure forwards; on GDAL >= 3.13 the hooks read through the range cache in both policy states, so the cache guard now follows the policy (relaxed on disengage, guarded again on engage) |
| 5 | test_quality_mosaic_operator::QualityMosaic maps NaN-only bands back to the declared output NoData (#2103) | batch 7 | GeoTIFF keeps ONE NoData per dataset: the provenance band's per-band 0 replaced the data bands' NaN declaration on re-open (NaN gaps undeclared, zero-valued pixels read as NoData) — the override is gone; the test also aligns the pixel oracle to the NaN contract (3a66cd7338) |
| 6 | test_verification_failure_11::F3: out-of-range band index is a typed parameter refusal | batch 1 · B5 | rs:band_ratio typed out-of-range bands as ComputationError |
| 7 | test_teaching_admin_checkpoint_stamp_r16_c_t06::checkpoint stamp rejects a middle-only content swap (fixed-stride interior sampling) | batch 6 | first interior sample sat at head + interior/7, leaving [64 KiB, head + stride) unfingerprinted; a same-stat swap there was adopted as graded — middle windows now start at the head window's edge |
| 8 | test_r25_c_workflow_resume_diagnostics::pipeline_id status carries the resumable advisory for live tracked runs | batch 5 | recordTerminalRun -> scrubSecretText used function-local static regexes destroyed at exit while a worker thread still scrubbed (SIGABRT in _M_node); patterns now outlive the threads |

### fixed-test (33)

| # | 基线用例 | 处置 | 备注 |
| --- | --- | --- | --- |
| 1 | test_adversarial_m3::Adversarial M3 - B06 Iteration 2: Deeply nested JSON, binary garbage, and permission edge cases | batch 1 · needs-contract-review · A3 | W6 sweep 7b38017431 asserted a 'refuse=false' semantic recoverDatasetGroup never had |
| 2 | test_r35_t03_data_io_catalog::oversized and unreadable candidates are typed skips, never parses or crashes | batch 1 · needs-contract-review · A4 | unreadable root is a typed OpenFailed since 71f30a8d67 |
| 3 | Tool catalog export stays within the context budget | batch 1 · needs-contract-review · A5 | re-measured 297,193 B / 191 operators; raised 288→320 KiB with attribution (the test's own protocol) |
| 4 | ImageFusion Benchmark: Bounded Memory & Performance | batch 3 · needs-contract-review | GDAL block cache (5 % of RAM) retains written blocks: 148 MiB growth; capped via GDALSetCacheMax64(32 MiB) -> all 12135 assertions pass, RSS flat across sizes |
| 5 | rs:sar_coregister estimates and applies a synthetic global shift | batch 7 | uncentred magnitude NCC cannot discriminate the LCG white-noise amplitude the W6 sweep pinned (#2159 peak gate); fixture moved into the kernel's documented sparse-scatterer domain: 13 px grid (an 8 px grid aliased at shift -6 inside the +/-6 search) on a zero background, which keeps the sub-pixel refinement idle (dx/dy exactly 2/-1); oracle compares complex samples because arg() is undefined at zero amplitude (D-021) |
| 6 | stale reconciliation closes dead executions from checkpoint evidence | batch 2 · needs-contract-review | W1-39 coverage contract: fixture plan named a step absent from the definition |
| 7 | TaskCenter completes fused members with the tail payload | batch 2 | missing teardown: worker threads outlived the case's process exit (static regex UAF) |
| 8 | checkpoint publish fault point: crash between write and rename leaves no partial state (M6) | batch 2 · needs-contract-review | W1-39 coverage contract (3c628c6404): fixture had no step plans for a 2-step definition |
| 9 | RsMultiresSegmenter: Compactness vs smoothness effect | batch 3 · needs-contract-review | straight-bar fixture cannot separate the shape terms (3 == 3 by construction); L-shaped fixture 5 vs 3, stable for scale 8..12 (harness-measured) |
| 10 | phenologyThreshold keeps metrics consistent across a year boundary (wrapped season) | batch 4 · needs-contract-review | sweep 7b38017431 pinned los == 72 on a fixture whose t axis is not a day offset |
| 11 | phenology_multi: double-cropping pixel reports two cycles, gapped pixel reports refusals | batch 3 · needs-contract-review | harvest-year cycle ranking (temporal_fit.h PhenologyCycle): sweep 53365ee384 pinned 2 unrun; documented contract yields 3 distinct indices on this fixture |
| 12 | Spectral 11 chain: PPI table -> analysis -> sparse unmixing keeps provenance | batch 4 · needs-contract-review | convergedFraction is a diagnostic fraction in [0,1]; sweep 7b38017431's 0.5 bar has no contract basis (measured 0.326 at documented defaults 2000 it / 1e-8) |
| 13 | OrthorectificationDialog rapid layer switches keep only the freshest verdict (F7) | batch 3 · needs-contract-review | GTiff drops an incomplete RPC domain on close (GDAL 3.13.4 C-API experiment); complete 14-key domain persists (16 items on reopen) |
| 14 | Tier 1 - #783: DEM flow accumulation preserves NoData sentinel | batch 2 · needs-contract-review | flowDirections marks NoData cells with the (finite) sentinel; sweep asserted non-finite |
| 15 | Tier 1 - #809: Remote GDALOpenEx HTTP timeout config | batch 3 · needs-contract-review | bound below the probe's own declared composition: 2 request groups x (3x1 s + 1.0 s + 2.4 s backoff) = 12.83 s measured (deterministic); bound 12 s -> 30 s |
| 16 | Happy path: lab02 compiles to a full ScientificRecipe | batch 4 · needs-contract-review | intent is harness vocabulary since 1c68d9ab11 (pinned by test_mixed_swarm_w4_49); lab02 spectral_analysis -> ndvi |
| 17 | Compiled labs ≡ hand-authored reference recipes | batch 4 · needs-contract-review | references predate the contract: no depends_on, empty preflight, lab-slug intent; three contract fields aligned, rest hand-authored |
| 18 | Equivalence is asymmetric-proof: diffs are caught | batch 4 · needs-contract-review | positive control needs the aligned reference (same drift as above) |
| 19 | auto-resume of a transient failure is bounded by the repair ledger (#2320) | batch 4 | poll race: the resumed pipeline re-fails on a worker; the next poll saw it Running and the policy correctly stayed silent (passes 5/5 in isolation) |
| 20 | test_mosaic_quality::Quality: no dimensions provided -> neutral score | batch 2 · needs-contract-review | neutral = 0.5 since 2eb3809a08 |
| 21 | test_agentbench_corpus::the whole pack grades end-to-end with the pinned summary | batch 5 | #2432 renamed the scenario to classification/transient; stale key |
| 22 | test_agentbench_corpus::pack digests are stable across double runs and pinned | batch 5 | #2432 changed the pack; digest re-pinned 0xa4dd8ae617b26266 (stability check unchanged) |
| 23 | Full shell: saved layout state that cannot be restored is dropped, not retried forever | batch 8 | #2808 InspectorHost teardown UAF (fix d714693bf2 rides PR #2863, which owns inspector_host.*): test-side containment — the full-shell fixture deletes the host's sections while the host is alive (sixth-wave precedent; tests/test_workbench_full_shell_lifecycle.cpp) |
| 24 | Dataset, experiment and run catalogs page beyond the first 500 rows | batch 8 | #2808 InspectorHost teardown UAF (fix d714693bf2 rides PR #2863, which owns inspector_host.*): test-side containment — the full-shell fixture deletes the host's sections while the host is alive (sixth-wave precedent; tests/test_workbench_full_shell_lifecycle.cpp) |
| 25 | test_parity_async_late_arrival_r4::AS-5: layer auto-load announced before Save As does not land after it | batch 8 | #2808 InspectorHost teardown UAF (fix d714693bf2 rides PR #2863): test-side containment in the ShellFixture destructor (sixth-wave precedent; tests/test_parity_async_late_arrival_r4.cpp) |
| 26 | test_parity_restore_failsafe_r4::RE-2: truncated layout blob is dropped and the shell stays usable | batch 8 | #2808 InspectorHost teardown UAF (fix d714693bf2 rides PR #2863): test-side containment in the ShellFixture destructor (sixth-wave precedent; tests/test_parity_restore_failsafe_r4.cpp) |
| 27 | r5::sar_coregister output declares its NaN resampling voids | batch 6+7 | same fixture as the platform10 E2E (no confident patch after #2159); sparse scatterers on a 13 px grid, zero background (D-021); the NaN-void declaration oracle is unchanged |
| 28 | r24_b_metamorphic::a valid tail batch survives trailing all-NoData tiles (R24-B, R1 tail-batch fix) | batch 5 | sweep 7b38017431 added an x>=48 override that makes the checked strip class 2 while the assertions (and comment) expect classes 0 and 1 there |
| 29 | r24_b_metamorphic::classification labels are invariant under tile size, feathering and re-runs (R24-B metamorphic) | batch 5 | sweep 7b38017431 required three classes from a two-class formula; fixture made the three-class scene its comment describes |
| 30 | rs:temporal_smooth E2E: dated stack to smoothed bands, reproducible | batch 1 · needs-contract-review · A6 | operator declares NaN output NoData since Platform 3.0; sweep pinned -9999.0 |
| 31 | test_r25_d_cartography_dock::export and produce gating follows draft/composed readiness | batch 5 · needs-contract-review | gating derives from live facts since a1029d69d9 (layout must exist); handoff section now covers both the missing-layout block and the composed-layout enable |
| 32 | a scene without NIR blocks preflight and the session refuses to execute | batch 5 · needs-contract-review | plan-stage refusal INVALID_PLAN is the long-standing contract (draft.valid=false before any preflight stage); sweep 53365ee384 pinned PREFLIGHT_BLOCKED unrun |
| 33 | test_buildci_swarm_w6b_47::lab pack sensor truth matches generated SAR and hyperspectral fixtures [F-O-scripts-03-07] | batch 6 | #2460 aligned the generator (256x256 hyperspectral scene); test pinned the pre-fix phrase |

### wave7 (2)

| # | 基线用例 | 处置 | 备注 |
| --- | --- | --- | --- |
| 1 | model-assisted promotion without generation_config is refused with a typed diagnostic (#2865) |  | own wave7 case 2 fixture bug (single rule, two raw regions); fixed with the case |
| 2 | terrain operators persist the linear-power assumption for a declared-sigma0 input (#2865) | batch 1 · B1 | red→green with B1 |

### deferred-owned-by-2863 (6)

| # | 基线用例 | 处置 | 备注 |
| --- | --- | --- | --- |
| 1 | RPC golden: synthetic non-trivial warp matches captured SHA256 |  | src/processing/algorithms/registration/multimodal_matcher.cpp (also #2870) |
| 2 | cn_products: Sensor profile registry is the band-truth authority |  | src/geospatial/products/sensor_profile.cpp |
| 3 | cn_fixtures: golden products parse to their recorded metadata |  | src/geospatial/products/sensor_profile.cpp |
| 4 | WFC-3: the data family refuses unknown flags and a trailing value flag |  | src/cli/cli_commands.cpp: '--bytes' missing-value message should say 'needs a value' like '--max-bytes' |
| 5 | test_r30_t07_gui::R30-T07 G3: matrix shows typed missing metrics and navigable pages |  | src/app/experiment_studio/experiment_studio_dock.cpp |
| 6 | test_operators_swarm_p2_misc::F-S-operators-rs-07-02: recode refuses palette targets outside 16-bit range |  | src/operators/rs/rs_recode_operator.cpp (also #2870, #2871) |

### deferred-owned-by-2864 (1)

| # | 基线用例 | 处置 | 备注 |
| --- | --- | --- | --- |
| 1 | ProjectContext default create() builds its own probe (production path) |  | src/app/display/network_probe.cpp (also #2870) |

### deferred-owned-by-2867 (7)

| # | 基线用例 | 处置 | 备注 |
| --- | --- | --- | --- |
| 1 | http provider refuses on a thread without an event dispatcher |  | tests/test_provider_http.cpp; fix = pump the main loop (sixth wave ef7ce5d345 hunk) |
| 2 | Short-job drain scales without the pre-8.0 admission cliff |  | src/processing/framework/task_center.cpp (also #2870) |
| 3 | resume journal folds duplicates and reuses committed tiles |  | tests/test_r35_t04_resume_store.cpp (sixth wave fixed it via product runKey(); file PR-owned) |
| 4 | resume journal torn tail truncates and resumes |  | tests/test_r35_t04_resume_store.cpp (sixth wave fixed it via product runKey(); file PR-owned) |
| 5 | resume journal content-complete unterminated tail still truncates |  | tests/test_r35_t04_resume_store.cpp (sixth wave fixed it via product runKey(); file PR-owned) |
| 6 | executor cancel reaches the engine and reports a cancelled outcome |  | src/workflow/workflow_run_coordinator.cpp |
| 7 | test_r31_t01_model_identity::R31-T01 WP15: directed unload understands package and load identities |  | tests/test_r31_t01_model_identity.cpp |

### deferred-owned-by-2868 (2)

| # | 基线用例 | 处置 | 备注 |
| --- | --- | --- | --- |
| 1 | build wiring drift: test TUs include the Qt classes they use |  | tests/test_conversation_{fork_export,list}.cpp <QJsonValue> includes (sixth wave c357415ee6 hunk) |
| 2 | build wiring drift: Q_OBJECT embeds have moc output available |  | tests/test_conversation_{fork_export,list}.cpp <QJsonValue> includes (sixth wave c357415ee6 hunk) |

### deferred-owned-by-2869 (5)

| # | 基线用例 | 处置 | 备注 |
| --- | --- | --- | --- |
| 1 | test_experiment_benchmark_r4::benchmark coverage record names every skip reason and sums to unmatched_prediction_rows (#1582) |  | src/experiment/benchmark_runner.cpp (also #2871); fix = labels from the truth vocabulary only (sixth wave c357415ee6 hunk) |
| 2 | classification promotion maps raw values to class codes |  | tests/test_platform7_library.cpp fixture lacks generation_config (#2865); 2-line fix = sixth wave hunk in 9242e16009 |
| 3 | class-coded promotion without a schema is refused |  | same fixture (platform7) |
| 4 | segmentation and annotation promotion record provenance |  | same fixture (platform7) |
| 5 | bounds-only segmentation objects keep their producing asset ref (#1449) |  | same fixture (platform7) |

### deferred-owned-by-2870 (4)

| # | 基线用例 | 处置 | 备注 |
| --- | --- | --- | --- |
| 1 | "#r18B a live worker that stops accepting writes fails the session closed — no stale answer for the next caller" |  | src/operators/runtime/python_worker_provider.cpp; fix = drain loop (sixth wave 5bb68fd4cf hunk); #2870's patch does not include it |
| 2 | r32_t05_dock::"#2073: a dock without project context refuses honestly and stays recoverable" |  | fix lives in src/agent/agent_copilot_dock_widget.cpp (sixth-wave refused-prompt RAII WIP) |
| 3 | r32_t05_dock::"#2074: a destroyed DataManager owner cannot be dereferenced through the dock" |  | fix lives in src/agent/agent_copilot_dock_widget.cpp (sixth-wave refused-prompt RAII WIP) |
| 4 | schema_drift_scan |  | src/agent/spatial_tools/notifications_tool.cpp (sixth wave ebd2470664 hunk) |

### deferred-owned-by-2871 (5)

| # | 基线用例 | 处置 | 备注 |
| --- | --- | --- | --- |
| 1 | rs:infer runs an identity ONNX model end-to-end |  | tests/test_rs_operators.cpp __FILE__ fixture path (sixth wave 777055e8a7 hunk) |
| 2 | RS endmember PPI ignores large sentinel NoData (#467) |  | tests/test_rs_operators.cpp: zero-variance fixture refused since #2370 (f2c7f82382); fixture needs variance |
| 3 | Spectral index refuses degenerate positional duplicate bands (NBR on 4-band stack) |  | tests/test_rs_operators.cpp: the shared resolver refuses out-of-range positional bands before the degeneracy guard |
| 4 | RS kmeans scale=false clusters on raw DN, scale=true on z-scores (AG5-1) |  | tests/test_rs_operators.cpp fixture is not init-independent (3 of 6 init pairs reach local optima) |
| 5 | DatasetStore: latestAnnotationTip picks the newest chain tip [F-S-dataset-02-01] |  | tests/test_data_swarm_w1_15.cpp (sixth-wave fixture fix) |

### out-of-write-scope (17)

| # | 基线用例 | 处置 | 备注 |
| --- | --- | --- | --- |
| 1 | Shipped algorithm_meta sidecars agree with the registry descriptors (#707, #729) |  | data/processing/algorithm_meta/*.json regeneration |
| 2 | Spatial Scientist Benchmark suite |  | data/benchmarks/spatial_scientist_tasks.json wf-001..008 carry "host": "TaskPanel" (string); #2314 typed host validation rejects it — fix is a data edit |
| 3 | Generated lab documentation is in sync (zero diff) |  | docs/labs regeneration |
| 4 | QSS Empty State and Widget Contrast Analysis |  | resources/*.qss (theme) — verify |
| 5 | the documented CLI command table matches the implemented surface |  | docs — verify |
| 6 | Help ↔ registry: no phantom and no uncovered commands (#869 class) |  | help registry data — verify |
| 7 | Contract snapshot is fresh (byte-compare against live graph) |  | generated contract snapshot under data/ — verify |
| 8 | Committed artifacts are drift-free vs a fresh compile |  | data/agent/scientific_recipes/*.json carry pre-1c68d9ab11 intents; regeneration writes data/ |
| 9 | Shell command ids all have help knowledge |  | command.layer.relocate missing from data/help/commands.json |
| 10 | Committed reference pages match regeneration byte-for-byte (zero-diff) |  | docs/generated/help regeneration |
| 11 | committed contract graph snapshot mirrors the live surface |  | data/contracts snapshot |
| 12 | committed snapshots equal the fresh generation byte-for-byte |  | data/ snapshot (command layer.relocate node) |
| 13 | the mission family is wired into every surface |  | pi/exp-rs-spatial.ts tool-domain list lacks mission; pi/** is read-only |
| 14 | teaching_foundation_e2e: E2E: shipped labs compile, validate and match the committed artifacts |  | data/agent/scientific_recipes/*.json carry pre-1c68d9ab11 intents; regeneration writes data/ |
| 15 | test_i18n_string_audit |  | hard_en=1: agent_copilot_dock_widget.cpp:688 findChild(..., QStringLiteral("outputsFilterEdit")) is an object-name lookup the scanner (scripts/audit_i18n_strings.py) counts as hard-coded English; came with 9d5bc3be8e on master — fix is a scanner whitelist (scripts/) or a reworded lookup in the #2870-owned file |
| 16 | test_xui02_theme_scaling_bypass |  | rs_classify_flowchart_widget.cpp stylesheet_font 5 -> 0: debt repaid, tools/X-UI-02/baseline.json must be updated in the same commit (tools/ is outside the write scope) |
| 17 | test_catch_forwarding |  | cmake/SicnuCatchAddTests.cmake discovery probe registers failure-cmake_DISCOVERY_FAILED |

### deferred-qgis-vendored (1)

| # | 基线用例 | 处置 | 备注 |
| --- | --- | --- | --- |
| 1 | Full shell: work panels share control sizing and toolbox actions follow selection | batch 8 | src/gui/processing/qgsprocessingalgorithmdialogbase.cpp:468 (QGIS GUI zone, read-only): moveShortHelpToTab deletes mButtonCollapse — a child of splitter->handle(1) — AFTER mTabWidget->addTab(textShortHelp) reparented the help browser out of the splitter and QSplitter destroyed that handle: double free in QObject::~QObject (SIGSEGV at buildParameterWidgets after 31/32 assertions). Introduced by sweep 6f82436040 (in master). Fix: QPointer<QToolButton> mButtonCollapse, or delete before addTab / deleteLater |
