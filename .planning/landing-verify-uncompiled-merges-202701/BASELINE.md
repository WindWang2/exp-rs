# BASELINE — landing-verify-uncompiled-merges-202701

Captured: 2027-01-01 · worktree `../exp-rs-landing-verify-uncompiled-merges-202701` · branch `zcode/landing-verify-uncompiled-merges-202701`

## 0. origin/master movement since GOAL capture

GOAL 基线：`6d6d8ddb9`（2027-01-01）。Phase 0 实测：

```
$ git log --oneline 6d6d8ddb9..origin/master
5dcd616996 Merge pull request #3053 from WindWang2/track/ui-status-truth-20270101
ad507c5c9b fix(ui): stop success messages that fire before the work succeeds
0906310c7e Merge pull request #3052 from WindWang2/track/ocr-defect-pass-20270101
32ed557030 fix: close the Open Code Review defect pass
```

当前 origin/master = `5dcd616996`。本 track 的 worktree/分支基于 `5dcd616996`。集合 S 的基点不受影响：两条目标 PR 的合并提交分别为 `96a3e27ff`（#3050）与 `6d6d8ddb9`（#3051），合并前的主干 = `96a3e27ff^1`（`gh pr view` 的 baseRefOid 证实：#3050 base=`bf9990b1`，#3051 base=`96a3e27ff`）。

## 1. 开放 PR 与 OWNED_BY_OPEN_PR

`gh pr list --state open --limit 50` → `[]`（0 条）。同批的 `zcode/gate-self-bootstrap-and-suite-cert-202612` 未出现。OWNED_BY_OPEN_PR 表为空；L3 不让出。

## 2. 集合 S（Write scope 的候选源文件）

#3050（100 文件，mergeCommit `96a3e27ff`）与 #3051（4 文件，mergeCommit `6d6d8ddb9`），无重叠。目录聚合：

| 目录 | 数量 |
| --- | --- |
| src/app | 43 |
| src/operators | 14 |
| src/geospatial | 10 |
| src/data | 7（#3050 的 3 + #3051 的 governance 3 + tests 1 → 见下方逐文件清单） |
| docs | 6 |
| src/agent | 5 |
| src/analysis | 4 |
| .agents / .claude | 各 2 |
| data / scripts | 各 2 |
| AGENTS.md / agent.md / review / src/agent_ops / src/core / src/experiment / tests | 各 1 |

### 集合 S 逐文件清单（修复的唯一意图来源 = 各自 PR 正文）

#### #3050（100 文件）

- `.agents/skills/ocr-review/SKILL.md`
- `.agents/skills/open-code-review-delegate/SKILL.md`
- `.claude/skills/ocr-review/SKILL.md`
- `.claude/skills/open-code-review-delegate/SKILL.md`
- `AGENTS.md`
- `agent.md`
- `data/labs/lab10_hyperspectral_analysis.labspec.json`
- `data/labs/lab9_sar_processing.labspec.json`
- `docs/interoperability/product-matrix.md`
- `docs/superpowers/plans/2026-12-09-ci-gate-trust.md`
- `docs/superpowers/plans/2026-12-09-expression-validation-fail-open.md`
- `docs/superpowers/plans/2026-12-09-json-safe-parsing.md`
- `docs/superpowers/plans/2026-12-09-radiometric-contract-coverage.md`
- `docs/superpowers/specs/2026-12-09-land-then-harden-roadmap.md`
- `review/SKILL_MIRROR.md`
- `scripts/algorithm_meta/validate.py`
- `scripts/verify_lab_outputs.py`
- `src/agent/agent_copilot_dock_widget.cpp`
- `src/agent/agent_copilot_dock_widget.h`
- `src/agent/harness/context_checkpoint.cpp`
- `src/agent/harness/scientific_preflight.cpp`
- `src/agent/runtime/agent_tool_host.cpp`
- `src/agent_ops/task_center_executor.cpp`
- `src/analysis/classification/rs_pixel_rasterizer.cpp`
- `src/analysis/classification/rs_pixel_rasterizer.h`
- `src/analysis/segmentation/rs_segment_map.cpp`
- `src/analysis/segmentation/rs_segment_map.h`
- `src/app/classification/qgsclassificationmainwindow.cpp`
- `src/app/classification/qgsclassificationmainwindow.h`
- `src/app/classification/rs_roi_tool_sam_prompt.cpp`
- `src/app/classification/rs_spectral_curve_widget.cpp`
- `src/app/diagnostics_bundle.cpp`
- `src/app/dialogs/product_import_dialog.cpp`
- `src/app/dialogs/product_import_dialog.h`
- `src/app/dialogs/temporal_analysis_dialog.cpp`
- `src/app/dialogs/temporal_analysis_dialog.h`
- `src/app/editing/rs_sample_erase_tool.cpp`
- `src/app/editing/rs_sample_erase_tool.h`
- `src/app/georeferencer/qgsgcplistmodel.cpp`
- `src/app/georeferencer/rs_template_matcher.cpp`
- `src/app/main.cpp`
- `src/app/main_window.cpp`
- `src/app/main_window.h`
- `src/app/main_window_connections.cpp`
- `src/app/main_window_docks.cpp`
- `src/app/main_window_layers.cpp`
- `src/app/main_window_menus.cpp`
- `src/app/main_window_processing.cpp`
- `src/app/main_window_project.cpp`
- `src/app/map_tools/swipe_map_tool.cpp`
- `src/app/map_tools/swipe_map_tool.h`
- `src/app/obia/rs_obia_main_window.cpp`
- `src/app/obia/rs_obia_main_window.h`
- `src/app/obia/rs_segment_select_tool.cpp`
- `src/app/obia/rs_segment_select_tool.h`
- `src/app/panels/data_manager_panel.h`
- `src/app/qgis_app_facade.cpp`
- `src/app/shell/rs_job_panel.cpp`
- `src/app/shell/rs_job_panel.h`
- `src/app/shell/view_link_controller.cpp`
- `src/app/shell/view_link_controller.h`
- `src/app/shell/workbench_enum_provider.cpp`
- `src/app/shell/workflow_session_controller.cpp`
- `src/app/vertextool/qgslockedfeature.cpp`
- `src/app/vertextool/qgslockedfeature.h`
- `src/app/vertextool/qgsvertexeditor.cpp`
- `src/app/vertextool/qgsvertextool.cpp`
- `src/app/visualanalytics/va_workbench_panel.cpp`
- `src/app/widgets/roi_statistics_widget.cpp`
- `src/app/widgets/roi_statistics_widget.h`
- `src/core/qobjectuniqueptr.h`
- `src/data/data_asset.h`
- `src/data/data_manager.cpp`
- `src/data/data_manager.h`
- `src/data/providers/virtual_raster_source_provider.cpp`
- `src/experiment/experiment_store.cpp`
- `src/geospatial/cog/cog_remote.cpp`
- `src/geospatial/crs/crs_policy.cpp`
- `src/geospatial/crs/crs_policy.h`
- `src/geospatial/fabric/mirror.cpp`
- `src/geospatial/fabric/object_store.cpp`
- `src/geospatial/products/product_adapters.cpp`
- `src/geospatial/products/product_adapters.h`
- `src/geospatial/products/product_registry.cpp`
- `src/geospatial/products/product_registry.h`
- `src/geospatial/remote/range_cache.cpp`
- `src/operators/opencv/opencv_operator_base.cpp`
- `src/operators/opencv/opencv_utils.cpp`
- `src/operators/opencv/opencv_utils.h`
- `src/operators/rs/rs_change_streaming.cpp`
- `src/operators/rs/rs_feature_select_operator.cpp`
- `src/operators/rs/rs_grid_operators.cpp`
- `src/operators/rs/rs_majority_filter_operator.cpp`
- `src/operators/rs/rs_mosaic_operator.cpp`
- `src/operators/rs/rs_raster_spatial_operators.cpp`
- `src/operators/rs/rs_register_images_operator.cpp`
- `src/operators/rs/rs_sar_change_operator.cpp`
- `src/operators/rs/rs_sar_coregister_local_operator.cpp`
- `src/operators/rs/rs_sar_geocode_operator.cpp`
- `src/operators/rs/rs_sar_interferogram_operator.cpp`

#### #3051（4 文件）

- `src/data/governance/governance_store.cpp`
- `src/data/governance/governance_store.h`
- `src/data/governance/workspace_service.cpp`
- `tests/test_workspace_services.cpp`

## 3. 两条 PR 正文声明的意图（修复依据）

- **#3050**（标题 "Performance, lab grading, and satellite package preflight"）：
  1. "UI and full-scene paths no longer keep whole rasters on the GUI thread."
  2. "Labs 9 (SAR) and 10 (hyperspectral) feed the grading pipeline."
  3. "Import preflight recognizes additional published satellite packages (Sentinel-3, DIMAP, VIIRS, Sentinel-5P/6, WorldView, Planet, Fengyun, and the rest of that set) and records them in `docs/interoperability/product-matrix.md`."
  4. "After Clear Completed, a successful agent outcome is rebuilt from the surviving `JobRecord::result` (`resultPayload` plus paths from `output`, `artifacts`, and `declaredOutputs`). Closes the remaining item on #2855."
  - Verification 原文："The session that wrote this did not compile it, and this commit was not built or tested locally before opening the PR."
- **#3051**（标题 "Roll back a failed document restore as one transaction"）：
  1. "`WorkspaceService::fromProjectJson` clears the document-owned governance tables and then upserts every section inside one write transaction (UI3-01-F02)."
  2. "Store write methods join that transaction with savepoints. Their own `BEGIN` / `COMMIT` no longer hits disk while the restore is open. The connection mutex is recursive so the restore can hold it across those calls on the same thread."
  3. "If the clear fails, any upsert fails, or the final commit fails, the whole restore rolls back and the previous governed rows stay. A regression test arms `governance_store.commit` and checks that `keep-me` is still the only dataset."
  - Verification 原文："No local build tree was available, so this was not compiled and the new test was not run."

## 4. 映射手段现状（Phase 0 步骤 6）

- `compile_commands.json` 存在（本 worktree 空构建树 configure 后生成；参考主仓库现存同 preset 树：7958 条记录）。单条记录字段：`file`（源文件绝对路径，含生成文件如 cmake_pch.hxx / *_autogen/*）、`output`（目标文件绝对路径）、`command`（编译命令）。
- **output → 目标名规则**：`output` 恒含 `…/CMakeFiles/<target>.dir/…`（对主仓库现存树的全部 7958 条记录逐一验证，无例外）；目标名 = 该段去 `.dir`。共 1742 个唯一目标。
- `ninja -t deps`（无参数）按输出文件逐块打印：`<构建产物路径>: #deps N, deps mtime …` + 每个依赖一行（相对/绝对路径）；这是头文件反向映射的来源（依赖路径 → 编译该头的 output 文件 → CMakeFiles 段 → 目标名）。`ninja -t deps alltargets` 在本机非注册用法（空输出）——反向映射须解析无参数全量输出。
- `scripts/dev/check_source_pin_impact.py` 取"改动过的文件"：`git status --porcelain` 的 `line[3:]`（XY 两字符状态后）∪ `git diff --name-only <ref>`；rename 取 ` -> ` 右侧并去引号（`changed_files()`，scripts/dev/check_source_pin_impact.py:105）。新脚本沿用同一取法。

## 5. 翻译门禁现状（Phase 0 步骤 7）

- `python3 scripts/check_translation_freshness.py --repo-root .`（worktree, master `5dcd616996`）→ **退出码 1，21 个问题**：
  - WARN 3 条 tracked 条目在再生成中消失（stale sources；`-no-obsolete` 会在下次更新时去除）：`QObject` "GDAL tool output exceeded the 1 MiB bounded diagnostic/stdout buffer…"、`QgisDesktopWindow` "Failed to create layer: %1"、`sicnu::app::TemporalWorkbenchPanel` "Page 1 / 1"。
  - FAIL 18 条新未翻译消息（`DataDoctorDialog`、`GeorefDualWindow`×4、`PreferencesDialog`×2、`ProductImportDialog`、`QObject`×2、`QgisDesktopWindow`×8 等上下文），完整逐条输出存 EVIDENCE.md。
- lupdate 定位：`find_lupdate()` 先 `$LUPDATE`（无存在性检查），再 `LUPDATE_CANDIDATES` 固定候选，再 `PATH`；环境性失败 = 退出码 2（scripts/check_translation_freshness.py:65）。本机已解析到 lupdate。
- 仓库更新 `.ts` 的既有命令：CMake 维护目标 `sicnu_i18n_update`（CMakeLists.txt:1130，`add_custom_target(update_translations DEPENDS sicnu_i18n_update)`）；近期 `.ts` 提交体例：`i18n(zh_CN): translate the 3 new tr() strings from the product-contract-rulings track`（0b03a3b837）、`i18n(zh_CN): fill the 14 foreign unfinished entries lupdate picked up`（563d6c28a3）、`i18n(zh_CN): translate the magic wand + background export strings (lupdate regeneration)`（92a042d671）。
- `.ts` 体量：24779 messages（tracked）→ 24813（regenerated），106443 行。

## 6. 分层标签现状（Phase 0 步骤 8）

口径（DECISIONS D-2）：违规 = **显式写出** `TIMEOUT ≥ 300` 且生效 LABELS 含 FAST（默认注入的 `TIMEOUT 300` 挂起止损不属"登记"——tests/CMakeLists.txt 内注释明示默认值只落在秒级 FAST 用例上）。普查脚本（python heredoc，解析 `sicnu_add_test` / `sicnu_discover_tests` / `set_tests_properties` 三类调用的平衡括号参数、应用 helper 默认值语义）：

- 命名登记 1283 个。
- **违规 184 个**（显式 TIMEOUT ≥ 300 且 LABELS ∈ {FAST 默认或显式}）：完整清单见 EVIDENCE.md（BASELINE 不重复粘贴）；分布：TIMEOUT=300 ×151、600 ×17、900 ×7、1100 ×2、1200 ×3、2400 ×1；`set_tests_properties` 块无一涉违规（后缀无 +stp）。
- 修复：给每条违规登记补 `LABELS SLOW`（显式 `LABELS FAST` 则改值），不改 TIMEOUT 数值、不动其它行。

## 7.5 集合 S → 编译目标映射（R1 初版，来自本 worktree 空构建树 compile_commands.json）

- 直接映射：86 个源文件（.cpp 及同名 .cpp 存在的 .h）→ **37 个目标**（ninja 依赖闭包 4510 步）。
- 多目标源文件 17 个（app shell 源 + 头，各被一个产品库与一个 test_fixture/test 目标编译）：
  - `src/app/dialogs/product_import_dialog.{cpp,h}` → rs_app_shell_dialogs + test_fixture_dialog_forms
  - `src/app/dialogs/temporal_analysis_dialog.{cpp,h}` → rs_app_shell_dialogs + test_fixture_app_shell
  - `src/app/editing/rs_sample_erase_tool.{cpp,h}` → rs_app_shell_editing + test_fixture_editing
  - `src/app/map_tools/swipe_map_tool.{cpp,h}` → rs_app_shell_maptools + test_fixture_app_shell
  - `src/app/obia/rs_segment_select_tool.{cpp,h}` → qgis_app_obia + test_swarm_fix_app
  - `src/app/panels/data_manager_panel.h` → rs_app_shell_widgets + test_fixture_app_shell
  - `src/app/shell/view_link_controller.{cpp,h}` → rs_app_shell_shell + test_view_link
  - `src/app/shell/workbench_enum_provider.cpp`、`src/app/shell/workflow_session_controller.cpp`、`src/app/widgets/roi_statistics_widget.{cpp,h}` → rs_app_shell_shell/widgets + test_fixture_app_shell
- 37 目标清单：qgis_app_obia rs_analysis_classification rs_analysis_segmentation rs_app_shell_core rs_app_shell_dialogs rs_app_shell_editing rs_app_shell_maptools rs_app_shell_shell rs_app_shell_studio rs_app_shell_widgets rs_classify_roi_tools rs_classify_ui rs_data_raster_providers rs_georef_core rs_geospatial_cloud_fabric rs_geospatial_foundation rs_geospatial_raster_io rs_operators_classification rs_operators_model_runtime rs_operators_preprocess rs_operators_sar rs_operators_spectral_spatial rs_operators_temporal_change sicnu_agent_core sicnu_agent_ops sicnu_agent_ui sicnu_data_core sicnu_data_governance sicnu_experiment_store sicnu_geo_rs sicnu_notification_core test_fixture_app_shell test_fixture_dialog_forms test_fixture_editing test_swarm_fix_app test_view_link test_workspace_services
- 无编译记录的 18 个文件（not-compiled 类目，D-6）：docs 6、.agents/.claude skills 4、AGENTS.md、agent.md、review/SKILL_MIRROR.md、data/labs 2 个 .labspec.json、scripts/algorithm_meta/validate.py、scripts/verify_lab_outputs.py（Python，非编译）、`src/core/qobjectuniqueptr.h`（头文件且无同名 .cpp——待首轮构建后以 `ninja -t deps` 反查消费者目标并并入）。
- 头文件反向映射（ninja deps）在首轮构建完成后复核：deps 日志由构建填充，届时并入 `qobjectuniqueptr.h` 的消费者目标，并抽查全部集合 S 头文件的 deps 命中。

## 7.6 资源触发器可测性

本 Linux 宿主：`free` 可用、`/proc/loadavg` 可读 → RSS/load 触发器可测（local-gate.sh 的降级逻辑可执行）；构建期 CPU/RSS 每 60 s 记录（EVIDENCE.md）。

## 8. 首次构建树

`.build/linux-dev` 在本 worktree 内从空树 configure（后台进行中，退出码落 EVIDENCE.md）。产物路径 `.build/linux-dev`，全部留在 worktree 内。


## 2b. 勘误（R1）：集合 S 以本地合并 diff 为准 —— GitHub files API 在 100 个文件处截断

`gh pr view 3050 --json files` 恰好返回 100 个文件，而 PR 正文自述 144 个受跟踪文件；本地合并 diff
`git diff --name-only 96a3e27ff^1 6d6d8ddb9` = **157 个文件**（#3050 真实 153 + #3051 的 4）。GitHub 的
files 字段对大 PR 截断，BASELINE §2 的 104 文件清单不完整——由此漏掉的 `src/processing` 等 53 个文件
同样是"未经编译即合入"的内容（首轮构建即在其 `raster_calculator.cpp` / `band_math_algorithm.cpp`
撞出 `slots` 变量名与 Qt `slots` 宏的冲突错误）。**本节清单取代 §2 为权威集合 S**；§2 保留作审计轨迹。

### 真集合 S 目录聚合（157 文件）

| 目录 | 数量 |
| --- | --- |
| src/app | 43 |
| src/operators | 28 |
| src/processing | 25 |
| tests | 13 |
| src/geospatial | 10 |
| src/data | 7 |
| docs | 6 |
| src/agent | 5 |
| src/analysis | 4 |
| .agents | 2 |
| .claude | 2 |
| data | 2 |
| scripts | 2 |
| AGENTS.md | 1 |
| agent.md | 1 |
| review | 1 |
| src/agent_ops | 1 |
| src/core | 1 |
| src/experiment | 1 |
| src/python | 1 |
| src/teaching | 1 |

### 真集合 S 逐文件清单（修复的唯一意图来源 = 两条 PR 正文）

- `.agents/skills/ocr-review/SKILL.md`
- `.agents/skills/open-code-review-delegate/SKILL.md`
- `.claude/skills/ocr-review/SKILL.md`
- `.claude/skills/open-code-review-delegate/SKILL.md`
- `AGENTS.md`
- `agent.md`
- `data/labs/lab10_hyperspectral_analysis.labspec.json`
- `data/labs/lab9_sar_processing.labspec.json`
- `docs/interoperability/product-matrix.md`
- `docs/superpowers/plans/2026-12-09-ci-gate-trust.md`
- `docs/superpowers/plans/2026-12-09-expression-validation-fail-open.md`
- `docs/superpowers/plans/2026-12-09-json-safe-parsing.md`
- `docs/superpowers/plans/2026-12-09-radiometric-contract-coverage.md`
- `docs/superpowers/specs/2026-12-09-land-then-harden-roadmap.md`
- `review/SKILL_MIRROR.md`
- `scripts/algorithm_meta/validate.py`
- `scripts/verify_lab_outputs.py`
- `src/agent/agent_copilot_dock_widget.cpp`
- `src/agent/agent_copilot_dock_widget.h`
- `src/agent/harness/context_checkpoint.cpp`
- `src/agent/harness/scientific_preflight.cpp`
- `src/agent/runtime/agent_tool_host.cpp`
- `src/agent_ops/task_center_executor.cpp`
- `src/analysis/classification/rs_pixel_rasterizer.cpp`
- `src/analysis/classification/rs_pixel_rasterizer.h`
- `src/analysis/segmentation/rs_segment_map.cpp`
- `src/analysis/segmentation/rs_segment_map.h`
- `src/app/classification/qgsclassificationmainwindow.cpp`
- `src/app/classification/qgsclassificationmainwindow.h`
- `src/app/classification/rs_roi_tool_sam_prompt.cpp`
- `src/app/classification/rs_spectral_curve_widget.cpp`
- `src/app/diagnostics_bundle.cpp`
- `src/app/dialogs/product_import_dialog.cpp`
- `src/app/dialogs/product_import_dialog.h`
- `src/app/dialogs/temporal_analysis_dialog.cpp`
- `src/app/dialogs/temporal_analysis_dialog.h`
- `src/app/editing/rs_sample_erase_tool.cpp`
- `src/app/editing/rs_sample_erase_tool.h`
- `src/app/georeferencer/qgsgcplistmodel.cpp`
- `src/app/georeferencer/rs_template_matcher.cpp`
- `src/app/main.cpp`
- `src/app/main_window.cpp`
- `src/app/main_window.h`
- `src/app/main_window_connections.cpp`
- `src/app/main_window_docks.cpp`
- `src/app/main_window_layers.cpp`
- `src/app/main_window_menus.cpp`
- `src/app/main_window_processing.cpp`
- `src/app/main_window_project.cpp`
- `src/app/map_tools/swipe_map_tool.cpp`
- `src/app/map_tools/swipe_map_tool.h`
- `src/app/obia/rs_obia_main_window.cpp`
- `src/app/obia/rs_obia_main_window.h`
- `src/app/obia/rs_segment_select_tool.cpp`
- `src/app/obia/rs_segment_select_tool.h`
- `src/app/panels/data_manager_panel.h`
- `src/app/qgis_app_facade.cpp`
- `src/app/shell/rs_job_panel.cpp`
- `src/app/shell/rs_job_panel.h`
- `src/app/shell/view_link_controller.cpp`
- `src/app/shell/view_link_controller.h`
- `src/app/shell/workbench_enum_provider.cpp`
- `src/app/shell/workflow_session_controller.cpp`
- `src/app/vertextool/qgslockedfeature.cpp`
- `src/app/vertextool/qgslockedfeature.h`
- `src/app/vertextool/qgsvertexeditor.cpp`
- `src/app/vertextool/qgsvertextool.cpp`
- `src/app/visualanalytics/va_workbench_panel.cpp`
- `src/app/widgets/roi_statistics_widget.cpp`
- `src/app/widgets/roi_statistics_widget.h`
- `src/core/qobjectuniqueptr.h`
- `src/data/data_asset.h`
- `src/data/data_manager.cpp`
- `src/data/data_manager.h`
- `src/data/governance/governance_store.cpp`
- `src/data/governance/governance_store.h`
- `src/data/governance/workspace_service.cpp`
- `src/data/providers/virtual_raster_source_provider.cpp`
- `src/experiment/experiment_store.cpp`
- `src/geospatial/cog/cog_remote.cpp`
- `src/geospatial/crs/crs_policy.cpp`
- `src/geospatial/crs/crs_policy.h`
- `src/geospatial/fabric/mirror.cpp`
- `src/geospatial/fabric/object_store.cpp`
- `src/geospatial/products/product_adapters.cpp`
- `src/geospatial/products/product_adapters.h`
- `src/geospatial/products/product_registry.cpp`
- `src/geospatial/products/product_registry.h`
- `src/geospatial/remote/range_cache.cpp`
- `src/operators/opencv/opencv_operator_base.cpp`
- `src/operators/opencv/opencv_utils.cpp`
- `src/operators/opencv/opencv_utils.h`
- `src/operators/rs/rs_change_streaming.cpp`
- `src/operators/rs/rs_feature_select_operator.cpp`
- `src/operators/rs/rs_grid_operators.cpp`
- `src/operators/rs/rs_majority_filter_operator.cpp`
- `src/operators/rs/rs_mosaic_operator.cpp`
- `src/operators/rs/rs_raster_spatial_operators.cpp`
- `src/operators/rs/rs_register_images_operator.cpp`
- `src/operators/rs/rs_sar_change_operator.cpp`
- `src/operators/rs/rs_sar_coregister_local_operator.cpp`
- `src/operators/rs/rs_sar_geocode_operator.cpp`
- `src/operators/rs/rs_sar_interferogram_operator.cpp`
- `src/operators/rs/rs_sar_pair_network_operator.cpp`
- `src/operators/rs/rs_sar_phase_filter_operator.cpp`
- `src/operators/rs/rs_sar_polsar_decompose_operator.cpp`
- `src/operators/rs/rs_spectral_index_operator.cpp`
- `src/operators/rs/rs_spectral_resample_operator.cpp`
- `src/operators/rs/rs_spectral_similarity_operator.cpp`
- `src/operators/rs/rs_stack_register_operator.cpp`
- `src/operators/rs/rs_temporal_region_features_operator.cpp`
- `src/operators/rs/rs_terrain_flow_operator.cpp`
- `src/operators/rs/rs_terrain_viewshed_operator.cpp`
- `src/operators/rs/rs_threshold_raster_operator.cpp`
- `src/operators/runtime/provenance_verify.cpp`
- `src/operators/runtime/tensorrt_provider.cpp`
- `src/operators/runtime/tile_inference_engine.cpp`
- `src/processing/algorithms/image_enhancement.cpp`
- `src/processing/algorithms/primitives/dense_linalg.cpp`
- `src/processing/algorithms/primitives/percentile.h`
- `src/processing/algorithms/radiometric_calibration.cpp`
- `src/processing/algorithms/radiometric_qa.cpp`
- `src/processing/algorithms/sar/sar_metadata.cpp`
- `src/processing/algorithms/spectral_local_rx.cpp`
- `src/processing/algorithms/spectral_resampling.cpp`
- `src/processing/algorithms/temporal/temporal_calendar.cpp`
- `src/processing/algorithms/temporal/temporal_collection.cpp`
- `src/processing/algorithms/temporal/temporal_fusion.cpp`
- `src/processing/algorithms/temporal/temporal_preflight.cpp`
- `src/processing/framework/output_export.cpp`
- `src/processing/framework/output_retention.cpp`
- `src/processing/framework/task_center.cpp`
- `src/processing/framework/worker_process_io.h`
- `src/processing/gdal/gdal_dataset_wrapper.cpp`
- `src/processing/gdal/gdal_multiband_block_stream.cpp`
- `src/processing/providers/generic_cli/provider.cpp`
- `src/processing/providers/qgis_algorithms/algorithms/native/native_hillshade.h`
- `src/processing/providers/qgis_algorithms/algorithms/raster/raster_calculator.cpp`
- `src/processing/providers/qgis_algorithms/algorithms/raster/raster_merge_bands.cpp`
- `src/processing/providers/qgis_algorithms/algorithms/raster/raster_ndvi.cpp`
- `src/processing/providers/qgis_algorithms/algorithms/remote_sensing/band_math_algorithm.cpp`
- `src/processing/providers/qgis_algorithms/algorithms/remote_sensing/spectral_index_algorithm.cpp`
- `src/python/scripts/worker_daemon.py`
- `src/teaching/lab_step_timeline.cpp`
- `tests/CMakeLists.txt`
- `tests/test_cli_commands_json.cpp`
- `tests/test_contract_rulings_w1_geo.cpp`
- `tests/test_diagnostics_bundle_redaction.cpp`
- `tests/test_io_product_registry.cpp`
- `tests/test_mcp_http_network_posture.cpp`
- `tests/test_output_crypto.cpp`
- `tests/test_r14_B_runtime_providers.cpp`
- `tests/test_r33_t02_wire_admission.cpp`
- `tests/test_run_history_cross_project.cpp`
- `tests/test_run_record_export.cpp`
- `tests/test_teaching_lab_cockpit.cpp`
- `tests/test_workspace_services.cpp`

### 受影响目标集合（更新）

135 个源/头文件 → **60 个目标**（37 目标的超集，新增 23：rs_processing_algorithms rs_processing_algorithms_sar
rs_processing_algorithms_temporal rs_processing_framework rs_processing_gdal rs_processing_providers_cli
rs_processing_providers_qgis sicnu_task_center sicnu_teaching test_cli_commands_json test_contract_rulings_w1_geo
test_diagnostics_bundle_redaction test_fixture_gdal_dataset_wrapper test_fixture_outputs_framework
test_io_product_registry test_mcp_http_network_posture test_output_crypto test_processing_swarm_w4_44
test_r14_B_runtime_providers test_r33_t02_wire_admission test_run_history_cross_project test_run_record_export
test_teaching_lab_cockpit）。22 个文件无编译记录（新增：`src/processing/algorithms/primitives/percentile.h`、
`src/processing/framework/worker_process_io.h` 两个无同名 .cpp 的头——待 ninja deps 反查；
`src/python/scripts/worker_daemon.py` Python 非编译；`tests/CMakeLists.txt` 构建配置非编译）。

## 7.7 集合 S → 编译目标逐文件映射（终版，R7 复核后重生成）

来源：`python3 scripts/dev/affected_targets.py --since 96a3e27ff^1 --build .build/linux-dev --explain`（退出码 0；**137 目标**、157/157 文件全覆盖、unresolved=0、unresolved_in_deps=0）。`--since 96a3e27ff^1` 的改动集 = 238 文件（集合 S 157 + 已合入 master 的 #3052/#3053 与本 track 自身改动），137 目标 = S 派生目标 ∪ 12 DEFAULT_CONSUMERS ∪ 由 S 外文件派生的目标（本 track 自身改动：门禁/脚本/规划/测试等）。注：`tests/test_mcp_http_network_posture.cpp` 在 R3-4 曾逐字还原至基点而短暂退出 `--since` 视图；R7 的 `#ifdef _WIN32` 双分支探针编辑后重新偏离基点、回到视图（本表即最终态）。

| 文件 | kind | 编译它的目标（≥1） | 归因 |
| --- | --- | --- | --- |
| `.agents/skills/ocr-review/SKILL.md` | nc | (none) | no-target |
| `.agents/skills/open-code-review-delegate/SKILL.md` | nc | (none) | no-target |
| `.claude/skills/ocr-review/SKILL.md` | nc | (none) | no-target |
| `.claude/skills/open-code-review-delegate/SKILL.md` | nc | (none) | no-target |
| `AGENTS.md` | nc | (none) | no-target |
| `agent.md` | nc | (none) | no-target |
| `data/labs/lab10_hyperspectral_analysis.labspec.json` | nc | (none) | no-target |
| `data/labs/lab9_sar_processing.labspec.json` | nc | (none) | no-target |
| `docs/interoperability/product-matrix.md` | nc | (none) | no-target |
| `docs/superpowers/plans/2026-12-09-ci-gate-trust.md` | nc | (none) | no-target |
| `docs/superpowers/plans/2026-12-09-expression-validation-fail-open.md` | nc | (none) | no-target |
| `docs/superpowers/plans/2026-12-09-json-safe-parsing.md` | nc | (none) | no-target |
| `docs/superpowers/plans/2026-12-09-radiometric-contract-coverage.md` | nc | (none) | no-target |
| `docs/superpowers/specs/2026-12-09-land-then-harden-roadmap.md` | nc | (none) | no-target |
| `review/SKILL_MIRROR.md` | nc | (none) | no-target |
| `scripts/algorithm_meta/validate.py` | nc | (none) | no-target |
| `scripts/verify_lab_outputs.py` | nc | (none) | no-target |
| `src/agent/agent_copilot_dock_widget.cpp` | source | sicnu_agent_ui | compile_commands |
| `src/agent/agent_copilot_dock_widget.h` | header | rs_app_shell_core sicnu_agent_ui | ninja-deps |
| `src/agent/harness/context_checkpoint.cpp` | source | sicnu_agent_core | compile_commands |
| `src/agent/harness/scientific_preflight.cpp` | source | sicnu_agent_core | compile_commands |
| `src/agent/runtime/agent_tool_host.cpp` | source | sicnu_agent_core | compile_commands |
| `src/agent_ops/task_center_executor.cpp` | source | sicnu_agent_ops | compile_commands |
| `src/analysis/classification/rs_pixel_rasterizer.cpp` | source | rs_analysis_classification | compile_commands |
| `src/analysis/classification/rs_pixel_rasterizer.h` | header | rs_analysis_classification rs_analysis_segmentation rs_app_shell_editing rs_classify_ui test_fixture_editing | ninja-deps |
| `src/analysis/segmentation/rs_segment_map.cpp` | source | rs_analysis_segmentation | compile_commands |
| `src/analysis/segmentation/rs_segment_map.h` | header | qgis_app_obia rs_analysis_segmentation rs_app_shell_core rs_operators_classification test_swarm_fix_app | ninja-deps |
| `src/app/classification/qgsclassificationmainwindow.cpp` | source | rs_classify_ui | compile_commands |
| `src/app/classification/qgsclassificationmainwindow.h` | header | rs_app_shell_core rs_app_shell_workbench rs_classify_ui | ninja-deps |
| `src/app/classification/rs_roi_tool_sam_prompt.cpp` | source | rs_classify_roi_tools | compile_commands |
| `src/app/classification/rs_spectral_curve_widget.cpp` | source | rs_classify_ui | compile_commands |
| `src/app/diagnostics_bundle.cpp` | source | sicnu_notification_core | compile_commands |
| `src/app/dialogs/product_import_dialog.cpp` | source | rs_app_shell_dialogs test_fixture_dialog_forms | compile_commands |
| `src/app/dialogs/product_import_dialog.h` | header | rs_app_shell_core rs_app_shell_dialogs test_fixture_dialog_forms test_m2_batch_b_dialogs test_product_import_dialog | ninja-deps |
| `src/app/dialogs/temporal_analysis_dialog.cpp` | source | rs_app_shell_dialogs test_fixture_app_shell | compile_commands |
| `src/app/dialogs/temporal_analysis_dialog.h` | header | rs_app_shell_core rs_app_shell_dialogs rs_app_shell_widgets test_fixture_app_shell | ninja-deps |
| `src/app/editing/rs_sample_erase_tool.cpp` | source | rs_app_shell_editing test_fixture_editing | compile_commands |
| `src/app/editing/rs_sample_erase_tool.h` | header | rs_app_shell_editing test_fixture_editing | ninja-deps |
| `src/app/georeferencer/qgsgcplistmodel.cpp` | source | rs_georef_core | compile_commands |
| `src/app/georeferencer/rs_template_matcher.cpp` | source | rs_georef_core | compile_commands |
| `src/app/main.cpp` | source | sicnu_geo_rs | compile_commands |
| `src/app/main_window.cpp` | source | rs_app_shell_core | compile_commands |
| `src/app/main_window.h` | header | rs_app_shell_core rs_app_shell_dialogs rs_app_shell_maptools rs_app_shell_shell rs_app_shell_workbench sicnu_geo_rs test_gui_wave8_short_help_dialog test_m2_batch_b_dialogs | ninja-deps |
| `src/app/main_window_connections.cpp` | source | rs_app_shell_core | compile_commands |
| `src/app/main_window_docks.cpp` | source | rs_app_shell_core | compile_commands |
| `src/app/main_window_layers.cpp` | source | rs_app_shell_core | compile_commands |
| `src/app/main_window_menus.cpp` | source | rs_app_shell_core | compile_commands |
| `src/app/main_window_processing.cpp` | source | rs_app_shell_core | compile_commands |
| `src/app/main_window_project.cpp` | source | rs_app_shell_core | compile_commands |
| `src/app/map_tools/swipe_map_tool.cpp` | source | rs_app_shell_maptools test_fixture_app_shell | compile_commands |
| `src/app/map_tools/swipe_map_tool.h` | header | rs_app_shell_core rs_app_shell_maptools rs_app_shell_workbench test_fixture_app_shell test_georef_dual_window_workbench | ninja-deps |
| `src/app/obia/rs_obia_main_window.cpp` | source | qgis_app_obia | compile_commands |
| `src/app/obia/rs_obia_main_window.h` | header | qgis_app_obia rs_app_shell_core | ninja-deps |
| `src/app/obia/rs_segment_select_tool.cpp` | source | qgis_app_obia test_swarm_fix_app | compile_commands |
| `src/app/obia/rs_segment_select_tool.h` | header | qgis_app_obia rs_app_shell_core test_swarm_fix_app | ninja-deps |
| `src/app/panels/data_manager_panel.h` | header | rs_app_shell_core rs_app_shell_widgets test_fixture_app_shell | ninja-deps |
| `src/app/qgis_app_facade.cpp` | source | rs_app_shell_core | compile_commands |
| `src/app/shell/rs_job_panel.cpp` | source | rs_app_shell_shell | compile_commands |
| `src/app/shell/rs_job_panel.h` | header | rs_app_shell_core rs_app_shell_shell | ninja-deps |
| `src/app/shell/view_link_controller.cpp` | source | rs_app_shell_shell test_view_link | compile_commands |
| `src/app/shell/view_link_controller.h` | header | rs_app_shell_core rs_app_shell_shell rs_app_shell_workbench test_view_link | ninja-deps |
| `src/app/shell/workbench_enum_provider.cpp` | source | rs_app_shell_shell test_fixture_app_shell | compile_commands |
| `src/app/shell/workflow_session_controller.cpp` | source | rs_app_shell_shell test_fixture_app_shell | compile_commands |
| `src/app/vertextool/qgslockedfeature.cpp` | source | rs_app_shell_maptools | compile_commands |
| `src/app/vertextool/qgslockedfeature.h` | header | rs_app_shell_maptools | ninja-deps |
| `src/app/vertextool/qgsvertexeditor.cpp` | source | rs_app_shell_maptools | compile_commands |
| `src/app/vertextool/qgsvertextool.cpp` | source | rs_app_shell_maptools | compile_commands |
| `src/app/visualanalytics/va_workbench_panel.cpp` | source | rs_app_shell_studio | compile_commands |
| `src/app/widgets/roi_statistics_widget.cpp` | source | rs_app_shell_widgets test_fixture_app_shell | compile_commands |
| `src/app/widgets/roi_statistics_widget.h` | header | rs_app_shell_widgets test_fixture_app_shell | ninja-deps |
| `src/core/qobjectuniqueptr.h` | header | rs_app_shell_core rs_app_shell_editing rs_app_shell_maptools rs_classify_ui rs_georef_canvas_tools rs_georef_ui rs_gui_attributetable_forms rs_gui_canvas_maptools rs_gui_core_widgets rs_gui_layertree_browser rs_gui_layout_elevation rs_gui_processing_modeler rs_gui_symbology_styling test_fixture_editing | ninja-deps |
| `src/data/data_asset.h` | header | qgis_app_obia rs_app_shell_core rs_app_shell_dialogs rs_app_shell_maptools rs_app_shell_shell rs_app_shell_studio rs_app_shell_teaching rs_app_shell_widgets rs_app_shell_workbench rs_classify_ui rs_data_raster_providers rs_data_vector_remote_providers rs_georef_ui rs_operators_classification rs_operators_framework rs_operators_preprocess rs_operators_sar rs_operators_spectral_spatial rs_operators_temporal_change rs_processing_algorithms rs_processing_algorithms_sar rs_processing_algorithms_temporal rs_processing_framework rs_processing_gdal rs_processing_providers_qgis sicnu_agent_core sicnu_agent_ops_ui sicnu_agent_ui sicnu_cli_commands sicnu_cli_core sicnu_cli_io sicnu_data_core sicnu_data_governance sicnu_dataset_core sicnu_dataset_qa sicnu_dataset_store sicnu_exp_debugger_snapshots sicnu_experiment_benchmark sicnu_experiment_bridge sicnu_experiment_capsule sicnu_experiment_core sicnu_experiment_replay sicnu_experiment_store sicnu_experiment_studio_core sicnu_experiment_studio_live sicnu_experiment_studio_projections sicnu_geo_rs sicnu_lab_report sicnu_python_isolated sicnu_qgis_display sicnu_session_map sicnu_study_core sicnu_study_export sicnu_suitability_adapters sicnu_suitability_core sicnu_suitability_criteria sicnu_task_center sicnu_workflow_runtime test_fixture_app_shell test_fixture_dialog test_fixture_dialog_forms test_fixture_workbench_shell test_gui_wave8_short_help_dialog test_m2_batch_b_dialogs test_processing_swarm_w4_44 test_product_import_dialog test_r28_t04_import_batch test_secondary_map_view_session test_view_link test_w2_r6 test_workspace_services | ninja-deps |
| `src/data/data_manager.cpp` | source | sicnu_data_core | compile_commands |
| `src/data/data_manager.h` | header | rs_app_shell_core rs_app_shell_dialogs rs_app_shell_maptools rs_app_shell_shell rs_app_shell_widgets rs_app_shell_workbench rs_classify_ui rs_data_raster_providers rs_operators_framework rs_operators_temporal_change rs_processing_algorithms_temporal rs_processing_framework sicnu_agent_core sicnu_agent_ui sicnu_cli_commands sicnu_cli_core sicnu_cli_io sicnu_data_core sicnu_data_governance sicnu_geo_rs sicnu_python_isolated sicnu_qgis_display sicnu_task_center sicnu_workflow_runtime test_fixture_app_shell test_fixture_dialog_forms test_fixture_workbench_shell test_gui_wave8_short_help_dialog test_m2_batch_b_dialogs test_product_import_dialog test_r28_t04_import_batch test_secondary_map_view_session test_view_link test_workspace_services | ninja-deps |
| `src/data/governance/governance_store.cpp` | source | sicnu_data_governance | compile_commands |
| `src/data/governance/governance_store.h` | header | rs_app_shell_core rs_app_shell_dialogs rs_app_shell_shell rs_app_shell_widgets rs_app_shell_workbench sicnu_agent_core sicnu_agent_ui sicnu_cli_commands sicnu_cli_io sicnu_data_governance sicnu_geo_rs sicnu_python_isolated sicnu_qgis_display test_fixture_app_shell test_fixture_cli_history test_fixture_run_history test_fixture_workbench_shell test_secondary_map_view_session test_workspace_services | ninja-deps |
| `src/data/governance/workspace_service.cpp` | source | sicnu_data_governance | compile_commands |
| `src/data/providers/virtual_raster_source_provider.cpp` | source | rs_data_raster_providers | compile_commands |
| `src/experiment/experiment_store.cpp` | source | sicnu_experiment_store | compile_commands |
| `src/geospatial/cog/cog_remote.cpp` | source | rs_geospatial_raster_io | compile_commands |
| `src/geospatial/crs/crs_policy.cpp` | source | rs_geospatial_foundation | compile_commands |
| `src/geospatial/crs/crs_policy.h` | header | rs_data_raster_providers rs_geospatial_cloud_fabric rs_geospatial_foundation rs_geospatial_multidim_doctor rs_geospatial_raster_io rs_geospatial_vector_io rs_operators_io_gdal rs_operators_model_runtime rs_operators_sar rs_operators_spectral_spatial sicnu_cli_core sicnu_experiment_studio_live test_contract_rulings_w1_geo test_geospatial_swarm_w4_32 test_io_product_registry test_r28_t04_import_batch test_w2_r6 | ninja-deps |
| `src/geospatial/fabric/mirror.cpp` | source | rs_geospatial_cloud_fabric | compile_commands |
| `src/geospatial/fabric/object_store.cpp` | source | rs_geospatial_cloud_fabric | compile_commands |
| `src/geospatial/products/product_adapters.cpp` | source | rs_geospatial_raster_io | compile_commands |
| `src/geospatial/products/product_adapters.h` | header | rs_app_shell_dialogs rs_geospatial_foundation rs_geospatial_raster_io rs_operators_preprocess rs_processing_algorithms sicnu_agent_core sicnu_cli_core sicnu_data_core test_contract_rulings_w1_geo test_fixture_dialog_forms test_geospatial_swarm_w4_32 test_io_product_registry test_product_import_dialog test_w2_r6 | ninja-deps |
| `src/geospatial/products/product_registry.cpp` | source | rs_geospatial_raster_io | compile_commands |
| `src/geospatial/products/product_registry.h` | header | rs_app_shell_dialogs rs_geospatial_raster_io rs_operators_preprocess sicnu_agent_core sicnu_cli_core sicnu_data_core test_fixture_dialog_forms test_io_product_registry test_product_import_dialog | ninja-deps |
| `src/geospatial/remote/range_cache.cpp` | source | rs_geospatial_cloud_fabric | compile_commands |
| `src/operators/opencv/opencv_operator_base.cpp` | source | rs_operators_model_runtime | compile_commands |
| `src/operators/opencv/opencv_utils.cpp` | source | rs_operators_model_runtime | compile_commands |
| `src/operators/opencv/opencv_utils.h` | header | rs_operators_model_runtime | ninja-deps |
| `src/operators/rs/rs_change_streaming.cpp` | source | rs_operators_temporal_change | compile_commands |
| `src/operators/rs/rs_feature_select_operator.cpp` | source | rs_operators_spectral_spatial | compile_commands |
| `src/operators/rs/rs_grid_operators.cpp` | source | rs_operators_spectral_spatial | compile_commands |
| `src/operators/rs/rs_majority_filter_operator.cpp` | source | rs_operators_classification | compile_commands |
| `src/operators/rs/rs_mosaic_operator.cpp` | source | rs_operators_preprocess | compile_commands |
| `src/operators/rs/rs_raster_spatial_operators.cpp` | source | rs_operators_spectral_spatial | compile_commands |
| `src/operators/rs/rs_register_images_operator.cpp` | source | rs_operators_preprocess | compile_commands |
| `src/operators/rs/rs_sar_change_operator.cpp` | source | rs_operators_sar | compile_commands |
| `src/operators/rs/rs_sar_coregister_local_operator.cpp` | source | rs_operators_sar | compile_commands |
| `src/operators/rs/rs_sar_geocode_operator.cpp` | source | rs_operators_sar | compile_commands |
| `src/operators/rs/rs_sar_interferogram_operator.cpp` | source | rs_operators_sar | compile_commands |
| `src/operators/rs/rs_sar_pair_network_operator.cpp` | source | rs_operators_sar | compile_commands |
| `src/operators/rs/rs_sar_phase_filter_operator.cpp` | source | rs_operators_sar | compile_commands |
| `src/operators/rs/rs_sar_polsar_decompose_operator.cpp` | source | rs_operators_sar | compile_commands |
| `src/operators/rs/rs_spectral_index_operator.cpp` | source | rs_operators_spectral_spatial | compile_commands |
| `src/operators/rs/rs_spectral_resample_operator.cpp` | source | rs_operators_spectral_spatial | compile_commands |
| `src/operators/rs/rs_spectral_similarity_operator.cpp` | source | rs_operators_spectral_spatial | compile_commands |
| `src/operators/rs/rs_stack_register_operator.cpp` | source | rs_operators_preprocess | compile_commands |
| `src/operators/rs/rs_temporal_region_features_operator.cpp` | source | rs_operators_temporal_change | compile_commands |
| `src/operators/rs/rs_terrain_flow_operator.cpp` | source | rs_operators_spectral_spatial | compile_commands |
| `src/operators/rs/rs_terrain_viewshed_operator.cpp` | source | rs_operators_spectral_spatial | compile_commands |
| `src/operators/rs/rs_threshold_raster_operator.cpp` | source | rs_operators_spectral_spatial | compile_commands |
| `src/operators/runtime/provenance_verify.cpp` | source | rs_operators_model_runtime | compile_commands |
| `src/operators/runtime/tensorrt_provider.cpp` | source | rs_operators_model_runtime | compile_commands |
| `src/operators/runtime/tile_inference_engine.cpp` | source | rs_operators_model_runtime | compile_commands |
| `src/processing/algorithms/image_enhancement.cpp` | source | rs_processing_algorithms | compile_commands |
| `src/processing/algorithms/primitives/dense_linalg.cpp` | source | rs_processing_algorithms | compile_commands |
| `src/processing/algorithms/primitives/percentile.h` | header | rs_processing_algorithms | ninja-deps |
| `src/processing/algorithms/radiometric_calibration.cpp` | source | rs_processing_algorithms | compile_commands |
| `src/processing/algorithms/radiometric_qa.cpp` | source | rs_processing_algorithms | compile_commands |
| `src/processing/algorithms/sar/sar_metadata.cpp` | source | rs_processing_algorithms_sar | compile_commands |
| `src/processing/algorithms/spectral_local_rx.cpp` | source | rs_processing_algorithms | compile_commands |
| `src/processing/algorithms/spectral_resampling.cpp` | source | rs_processing_algorithms | compile_commands |
| `src/processing/algorithms/temporal/temporal_calendar.cpp` | source | rs_processing_algorithms_temporal | compile_commands |
| `src/processing/algorithms/temporal/temporal_collection.cpp` | source | rs_processing_algorithms_temporal test_processing_swarm_w4_44 | compile_commands |
| `src/processing/algorithms/temporal/temporal_fusion.cpp` | source | rs_processing_algorithms_temporal | compile_commands |
| `src/processing/algorithms/temporal/temporal_preflight.cpp` | source | rs_processing_algorithms_temporal | compile_commands |
| `src/processing/framework/output_export.cpp` | source | rs_processing_framework test_fixture_outputs_framework | compile_commands |
| `src/processing/framework/output_retention.cpp` | source | rs_processing_framework test_fixture_outputs_framework | compile_commands |
| `src/processing/framework/task_center.cpp` | source | sicnu_task_center | compile_commands |
| `src/processing/framework/worker_process_io.h` | header | sicnu_task_center | ninja-deps |
| `src/processing/gdal/gdal_dataset_wrapper.cpp` | source | rs_processing_gdal test_fixture_gdal_dataset_wrapper | compile_commands |
| `src/processing/gdal/gdal_multiband_block_stream.cpp` | source | rs_processing_gdal | compile_commands |
| `src/processing/providers/generic_cli/provider.cpp` | source | rs_processing_providers_cli | compile_commands |
| `src/processing/providers/qgis_algorithms/algorithms/native/native_hillshade.h` | header | rs_processing_providers_qgis | ninja-deps |
| `src/processing/providers/qgis_algorithms/algorithms/raster/raster_calculator.cpp` | source | rs_processing_providers_qgis | compile_commands |
| `src/processing/providers/qgis_algorithms/algorithms/raster/raster_merge_bands.cpp` | source | rs_processing_providers_qgis | compile_commands |
| `src/processing/providers/qgis_algorithms/algorithms/raster/raster_ndvi.cpp` | source | rs_processing_providers_qgis | compile_commands |
| `src/processing/providers/qgis_algorithms/algorithms/remote_sensing/band_math_algorithm.cpp` | source | rs_processing_providers_qgis | compile_commands |
| `src/processing/providers/qgis_algorithms/algorithms/remote_sensing/spectral_index_algorithm.cpp` | source | rs_processing_providers_qgis | compile_commands |
| `src/python/scripts/worker_daemon.py` | nc | (none) | no-target |
| `src/teaching/lab_step_timeline.cpp` | source | sicnu_teaching | compile_commands |
| `tests/CMakeLists.txt` | nc | (none) | no-target |
| `tests/test_cli_commands_json.cpp` | source | test_cli_commands_json | compile_commands |
| `tests/test_contract_rulings_w1_geo.cpp` | source | test_contract_rulings_w1_geo | compile_commands |
| `tests/test_diagnostics_bundle_redaction.cpp` | source | test_diagnostics_bundle_redaction | compile_commands |
| `tests/test_io_product_registry.cpp` | source | test_io_product_registry | compile_commands |
| `tests/test_mcp_http_network_posture.cpp` | source | test_mcp_http_network_posture | compile_commands |
| `tests/test_output_crypto.cpp` | source | test_output_crypto | compile_commands |
| `tests/test_r14_B_runtime_providers.cpp` | source | test_r14_B_runtime_providers | compile_commands |
| `tests/test_r33_t02_wire_admission.cpp` | source | test_r33_t02_wire_admission | compile_commands |
| `tests/test_run_history_cross_project.cpp` | source | test_run_history_cross_project | compile_commands |
| `tests/test_run_record_export.cpp` | source | test_run_record_export | compile_commands |
| `tests/test_teaching_lab_cockpit.cpp` | source | test_teaching_lab_cockpit | compile_commands |
| `tests/test_workspace_services.cpp` | source | test_workspace_services | compile_commands |
