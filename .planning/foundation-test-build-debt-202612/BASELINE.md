# BASELINE — foundation-test-build-debt-202612

捕获日期：2026-12-27（Linux 宿主，16C/62GB，ccache 已热）

## 1. 基线锚点

| 项 | 值 |
| --- | --- |
| GOAL 撰写时的 `origin/master` | `8e5b6a368`（2026-12-26） |
| 本 track 实际起点 `origin/master` | `c1025a7d6b`（2026-12-27，PR #2916 合入） |
| worktree / branch | `../exp-rs-foundation-test-build-debt-202612` / `zcode/foundation-test-build-debt-202612`（off `origin/master`） |
| `tests/CMakeLists.txt` 行数（起点） | 24,858 |
| `git log --oneline 8e5b6a368..origin/master` | 30+ 提交，尾部若干：`c1025a7d6b` (#2916 swarm 2884-2915)、`8434433ca0`、`632f50d087` (#2905-2912 GUI fixes)、`c20e038146` (core/mesh)、`de86f91679` (core bugs #2884-2900)、`9117f5d06d` (#2883 fast-suite-green-202612c 合入)、`03d14188ea`、`2413abce62`、`49c1fe4959`、`a8ad28c17e`、`54e6734604`、`55dcdd1e36`、`15278743bc`、`2ec2d14680`、`1b2eb89694`、`977714c49a`、`7cbbd7bbae`、`271fa2feb0`、`b05b60cb88`、`465176c6b2`、`06162f8778`、`95df636d33`、`cab6dd4f9f`、`9f62ba1a90`、`fa244b0e1d`、`9059a3574c`、`8d1f38dcb2`、`fc0a11d872`、`158044aad0`、`cba34a61fd` |

## 2. gh 登录态与开放 PR（Phase 0 步骤 2–3）

- `gh auth status` → 已登录 `WindWang2`（keyring），exit 0。
- `gh pr list --state open --limit 50` → **2 个开放 PR**：

| PR | 标题 | head | 与本 track 的关系 |
| --- | --- | --- | --- |
| #2882 | fix: master 测试烧平批次 1-2（27/94 失败处置） | `zcode/master-test-burndown-202612` | 文件清单已增长至 ~100 个（GOAL 撰写时为 22）。含 24 个测试 `.cpp` 与大量 `src/**`。**不改 `tests/CMakeLists.txt`**（实测文件清单核对）。其 24 个测试目标列入「暂缓」表。不覆盖本 Mission ≥50%。 |
| #2917 | fix(dev): 本地门禁转绿 —— lifecycle 前置如实跳过、翻译新鲜度清零、任务分类法词表对齐 | `zcode/local-gate-green-202612` | **触及 `tests/CMakeLists.txt` 与 `tests/test_descriptor_outputs.cpp`**。其 Mission（本地门禁）与本 Mission（夹具库收敛）无重叠；但其 `tests/CMakeLists.txt` 改动会与本 track 的同文件改动在 rebase 时冲突 → 冲突按 runbook 第 3 步处理。`test_descriptor_outputs` 目标谨慎起见一并暂缓。不覆盖本 Mission ≥50%。 |

### OWNED_BY_OPEN_PR（其 .cpp 不改、其测试目标暂缓）

#2882 测试文件 → 暂缓目标（24）：
`test_analysis_swarm_w1_07`、`test_cartography_templates`、`test_cartography_visual`、`test_classifier_mlp`、`test_gdal_errors`、`test_geospatial_swarm_w1_19`、`test_io_fabric_multidim_11`、`test_io_gdal_matrix`、`test_io_multidim`、`test_io_operators`、`test_io_paths`、`test_io_roundtrip_matrix`、`test_io_subdataset_inventory`、`test_io_vector_interop`、`test_m2_dialog_stress`、`test_obia_operators`、`test_onnxruntime_provider`、`test_plugin_manifest`、`test_processing_error_paths`、`test_r21_e_verifier_evidence`、`test_runtime_pool_recovery_r5`、`test_swarm_fix_geospatial`、`test_task_center`。

#2917 → 暂缓目标（1）：`test_descriptor_outputs`。

## 3. 债务清单（权威口径：`scripts/dev/test_build_debt.py`，经子代理 #1 独立复算确认）

Phase 0 脚本输出（对起点 `origin/master` 的 `tests/CMakeLists.txt`；消费方只计**测试可执行目标**，`add_library`（夹具/支撑库）不算——D-013）：

- 被测试目标直接编译的**唯一**生产 `.cpp`：**250**（目标级编译总次数 **1,193**）
- 其中被 **≥ 2** 个测试目标编译（= 工作清单）：**174**
- 仅被 1 个测试目标编译：75（单次编译无收敛收益 → 不动，见语义盘点）
- `src/geospatial/remote/range_cache_disk.cpp` 仅被库目标（非可执行）编译 → 出列

独立复核（审计子代理 #1，自写第二解释器，见 REVIEW_LOG R-01）：250/1193/174 逐项一致；初版脚本的 2 个 P0（bare 变量操作数未解引用 → 漏 w4_44 的 11 源；`include(SicnuMissionRuntimeSources.cmake)` 未处理 → 漏 mission-runtime 门禁族 4×17 编译）已修复并复验。

### 3.1 与 GOAL 撰写时 raw-grep 口径（249）的差异

GOAL 的数字来自 `git grep -o 'src/...cpp' | sort -u`——**文本出现**口径。代表性对账（解析器修正后）：

| 源 | GOAL raw-grep | 解析器（真实目标数） | 说明 |
| --- | --- | --- | --- |
| `src/app/widgets/rs_scan_pool.cpp` | 44 次文本出现 | **66 个目标** | 24 目标经 helper/仿写（23 helper 调用 + 1 个手工仿写目标 `test_parity_state_mirror_r4`）+ 42 个直接站点；文本出现 44 = helper 定义体 1 + 直接站点 43 |
| `src/app/shell/gui_job_adapter.cpp` | 31 | **54** | 同上放大机制 |
| `src/app/shell/processing_job_adapter.cpp` | 23/35 | **57** | 同上 |
| `src/app/workbench/workbench_host.cpp` | 29 | **33** | raw-grep 漏掉 mission-runtime 门禁族 4 目标（经 `include` + 变量列表） |
| `src/app/workbench/selection_context.cpp` | 27 | **31** | 同上 |
| `src/processing/gdal/gdal_dataset_wrapper.cpp` | 12 | **12** | 巧合相等：11 直接 + 1 经 w4_44 helper（定义体 1 次 + 12 站点 = 13 文本出现） |
| `src/agent/spatial_tools/mission_tools.cpp` 等 17 个 | 不在 GOAL 清单 | 各 4 目标 | GOAL 的 grep 抓不到 include 文件里的列表 |
| 唯一文件总数 | 249（文本口径） | **250**（目标口径） | 大体一致但构成不同：grep 计入注释/定义体提及、漏掉 include 列表 |

### 3.2 债务清单（次数 ≥ 2，降序；Top 30）

```
 66  src/app/widgets/rs_scan_pool.cpp
 57  src/app/shell/processing_job_adapter.cpp
 54  src/app/shell/gui_job_adapter.cpp
 49  src/app/dialogs/dialog_utils.cpp
 43  src/app/dialogs/dialog_help_catalog.cpp
 33  src/app/workbench/workbench_host.cpp
 31  src/app/workbench/selection_context.cpp
 30  src/app/dialogs/raster_processing_dialog_base.cpp
 27  src/app/widgets/raster_layer_combo.cpp
 25  src/agent/mcp_server.cpp
 15  src/app/shell/operator_preflight.cpp
 14  src/app/workbench/mission_stage.cpp
 13  src/app/workbench/object_identity.cpp
 13  src/workflow/workflow_ir_v2.cpp
 12  src/app/widgets/rs_empty_state_widget.cpp
 12  src/processing/gdal/gdal_dataset_wrapper.cpp
 11  src/app/widgets/crs_selector.cpp
 11  src/app/workbench/command_registry.cpp
 11  src/processing/framework/output_catalog.cpp
 11  src/processing/framework/output_export.cpp
 11  src/processing/framework/output_retention.cpp
 10  src/app/workbench/mission_context.cpp
 10  src/workflow/workflow_dag_analyzer.cpp
  9  src/app/workbench/mission_context_store.cpp
  9  src/app/workbench/mission_projection.cpp
  9  src/app/workbench/mission_timeline_model.cpp
  8  src/app/active_view_host.cpp
  8  src/runtime/observability/fault_registry.cpp
  7  src/app/preview/asset_preview_service.cpp
  7  src/app/shell/schema_form_builder.cpp
  …（复现：python3 -I scripts/dev/test_build_debt.py）
```

复现命令与退出码：`python3 -I scripts/dev/test_build_debt.py` → exit 1（命中 > 0，红）；`--json` → exit 0，全量 dump。

## 4. 语义盘点与夹具库分组（Phase 0 步骤 6）

### 4.1 为什么这些源被直接编译（前 20 项逐一归因）

| 源（次数） | 为什么被直接编译 | 桩/隔离需求 |
| --- | --- | --- |
| `rs_scan_pool.cpp` (66) | ① 24 目标经 `sicnu_add_dialog_test` 固定列表或其手工仿写（`test_parity_state_mirror_r4`，tests/CMakeLists.txt:18448 手列同 7 源）；② 42 个直接站点（classification/ROI/workbench 家族）。无桩。`tests/CMakeLists.txt:7620` 注释明言"Follow-up: extract a shared OBJECT/static lib (e.g. sicnu_app_shell)" | 无 |
| `processing_job_adapter.cpp` (57) | 同上双路径（helper 固定列表 + 直接站点）；异步对话框经它与 TaskCenter 通信 | 无 |
| `gui_job_adapter.cpp` (54) | 同上 | 无 |
| `dialog_utils.cpp` (49) | 同上 | 无 |
| `dialog_help_catalog.cpp` (43) | 同上 | 无 |
| `raster_processing_dialog_base.cpp` (30) | helper 固定列表 + 自身专项测试 | 无 |
| `workbench_host.cpp` (33) | workbench 命令族测试直接罗列 + mission-runtime 门禁族 4 目标（经 `include(SicnuMissionRuntimeSources.cmake)` 的 `SICNU_MISSION_RUNTIME_SOURCES_FULL` 17 源列表） | 无 |
| `raster_layer_combo.cpp` (27) | helper 固定列表 | 无 |
| `selection_context.cpp` (31) | workbench 族直接罗列 + 门禁族 4 | 无 |
| `mcp_server.cpp` (25) | agent 族测试（interaction/tools/http_bridge）直接罗列 | 部分目标带 `tests/support` 桩（如 interaction 假工具）——夹具库须含同组桩 |
| `operator_preflight.cpp` (15) | shell 族直接罗列 | 无 |
| `mission_stage.cpp` (14) / `object_identity.cpp` (13) / `mission_context*.cpp` (10/9) / `mission_projection.cpp` (9) | mission 族直接罗列 + 门禁族 4（同一 include 列表） | 无 |
| `workflow_ir_v2.cpp` (13) | workflow 族窄链接车道，刻意不链 `sicnu_workflow_runtime` 全库 | 无 |
| `rs_empty_state_widget.cpp` (12) | widget 族 | 无 |
| `gdal_dataset_wrapper.cpp` (12) | `sicnu_add_w4_44_algorithm_test` 窄车道固定列表（1 目标）+ 11 个直接站点 | 车道带 `-ffunction-sections -fdata-sections` + gc-sections |
| `crs_selector.cpp` (11) / `command_registry.cpp` (11) | 对话框/workbench 族直接站点 | 无 |
| `output_{catalog,export,retention}.cpp` (11×3) | outputs 三件套总是一起出现，11 个 outputs 族测试直接罗列 | 无 |

结论：前 20 项**全部是无桩的纯 GUI/shell/框架源**，被直接编译的主因是"目标可执行文件（`sicnu_geo_rs`）不可链接 + helper 固定列表的历史惯例"，不是刻意的符号隔离。`mcp_server.cpp` 是唯一带桩配套的（夹具库分组时桩随组）。

### 4.2 夹具库候选分组（按"总是一起出现"，解析器目标集聚类）

| 组名（`test_fixture_<group>`） | 成员源 | 消费目标（共性） |
| --- | --- | --- |
| `dialog`（R1） | helper 固定 7 源：`raster_layer_combo`、`raster_processing_dialog_base`、`processing_job_adapter`、`gui_job_adapter`、`dialog_help_catalog`、`dialog_utils`、`rs_scan_pool` | 24 个目标 = 23 个 `sicnu_add_dialog_test` 调用 + 1 个手工仿写（`test_parity_state_mirror_r4`） |
| `outputs_framework` | `output_catalog`、`output_export`、`output_retention` | 11 个 outputs 族（Qt-free 车道，AUTOMOC OFF） |
| `mission_runtime_gate` | `SICNU_MISSION_RUNTIME_SOURCES_FULL` 17 源（经 include 列表） | 4 个门禁目标（`sicnu_add_mission_runtime_test`） |
| `run_history` | `run_history_dialog` + `run_history_{model,delegate,aggregate_model}` | 3 个 run-history 目标 |
| `workflow_narrow` | `workflow_ir_v2`、`workflow_dag_analyzer`、`plan_optimizer`、`workflow_checkpoint/definition/run` 等 | workflow 窄车道族 |
| `workbench_shell` | `workbench_host`、`selection_context`、`command_registry`、`object_identity`、`mission_*` 簇（多源一库按需拉取） | workbench/r26/mission 族（目标集互有差异，STATIC 按需拉对象语义保持逐目标链接集不变） |
| `agent_mcp` | `mcp_server` + 同组桩观察 | interaction/tools/http 族 |
| `pipeline_workflow` | `src/app/workflow/pipeline_{scene,canvas_widget,connection_item,node_item,port_item}` | 5 个 workflow 画布目标 |
| `pipeline_app` | `src/app/pipeline/pipeline_{…同名 5 件}` | 2 个 pipeline 画布目标 |
| `experiment_studio` | `experiment_studio_dock`、`sensitivity_chart_widget`、`study_thread_registry` | 5 个目标 |
| `python_host` | `qgis_python`、`sicnu_python_api`、`sicnu_python_runner` | 5 个目标 |
| `display_stretch` | `display_stretch_{apply,resolve,types}` | 4 个目标 |
| `panels` | `asset_catalog_index`、`data_manager_panel`、`temporal_analysis_dialog` | 5 个目标 |
| `teaching` | `course_home_page`、`lab_cockpit_dock`、`lab_validate_service` | 2 个目标 |
| 其余中低频组 | 按解析器目标集聚类逐轮处理（118 个目标集等价类 → 合并为 ~40 个夹具组） | 各 2–9 个目标 |

分组实现策略（DECISIONS D-005，经 R1 实测修订为 D-006/D-017）：夹具库 = `add_library(test_fixture_<group> STATIC <sources>)`，Qt 组一律 `AUTOMOC OFF` + `qt6_wrap_cpp` 逐头 moc（AUTOMOC ON 的单一 mocs_compilation.o 会在档拉取时与消费者自产 moc 冲突）；消费目标改 `target_link_libraries(<t> PRIVATE test_fixture_<group>)` 并从源列表删除对应 `.cpp`（链接行必须排在消费方自有静态档**之后**——D-019）。STATIC 只按需拉对象，跨组不膨胀二进制。（终态见 DECISIONS D-035：Qt 夹具 AUTOMOC ON + 逐头 moc；此处因果归因已由 D-006 更正）

## 5. 本机干跑基线（Phase 0 步骤 7，实测）

- 构建树：`.build/linux-dev`（preset `linux-dev`；GOAL 中的 `build-dev` 在本仓库不存在该预设名，实际映射见 DECISIONS D-001）。configure exit 0。
- 闭包构建：`ninja -j2`（bash 后台包装器，23 目标 + test_m2_dialog_stress 补建）→ **4101 步，exit 0**。
- **基线干跑**（rs_scan_pool.cpp 被 24 个对话框族二进制直接编译时的"改一处要重编多少"）：

```bash
touch src/app/widgets/rs_scan_pool.cpp
/usr/bin/ninja -n -C .build/linux-dev <23 个族目标，空格分隔>   # 干跑，不实际编译
# → 94 步 = 23×(rs_scan_pool.o 编译 + AUTOMOC 重扫 + mocs_compilation.o 重编) + 23×链接
#          + 2 步既有挂起噪声（libsicnu_contracts.a / libsicnu_agent.so）
git restore src/app/widgets/rs_scan_pool.cpp
```

| 指标 | 基线（直接编译） | 夹具库后（预期） |
| --- | --- | --- |
| CXX object 编译步 | 46（23 源对象 + 23 mocs） | 2（夹具 1 对象 + 1 mocs） |
| 归档/链接步 | 23 可执行链接 | 1 ar + 23 可执行链接 |
| 总步数（含 2 噪声） | **94** | ≈ 29 |

- **对照组**：`touch src/app/widgets/annotation_widget.cpp`（未被测试直接编译、不在本闭包图内）→ 同命令干跑 = 3 步（与干净树相同的挂起噪声，0 与本组相关）→ 证明干跑口径只反映本组依赖。注意：`git restore` 会刷新 mtime，对照前需 `touch -d` 把源 mtime 拨回旧值。
- 工具链注意：本机前台 shell 为 zsh（变量不自动分词，需 `${=VAR}`）；后台任务包装器为 bash。`ninja` 一律用 `/usr/bin/ninja` 显式 `-j2`（交互别名 `ninja -j16` 禁用）。

## 6. 用例集合普查方法（gate 3 的可执行口径）

`catch_discover_tests` 为 `DISCOVERY_MODE PRE_TEST`：用例清单在 ctest 运行时执行各测试二进制产出，**未构建的二进制无法枚举用例**。GOAL 又明确"不要求全量构建全部测试目标"。因此 gate 3 的落地口径（详见 DECISIONS D-003）：

1. **可执行目标集合**（必然可比）：configure 后由构建图（`ninja -t targets`）枚举全部测试可执行目标名集合，Phase 0 vs 收尾做差 → 差集必须为空。
2. **用例集合**（按已构建集合）：Phase 0 与收尾各跑一次 `ctest -N --show-only=json-v1`；两次的"已构建二进制集合"必须一致（由 1 保证 + 逐轮构建记录），名称集合做差 → 差集为空。未构建二进制在两侧同样表现为 `<exe>_DISCOVERY_FAILED` 占位，相互抵消。
3. 每轮对改动目标：夹具库前后各一次 `ctest -N` + 实际运行，用例集合与通过/失败/跳过集合逐一比对（gate 4/5 的逐目标口径）。

## 7. 资源基线

- 并行度：`-j2`（硬约束）；`ninja` 用 `/usr/bin/ninja`（交互 shell 有 `ninja -j16` 别名，必须显式路径 + 显式 `-j2`）。
- 资源日志：`/tmp/tbd-resources.log`（每 60s：load + RSS 汇总），构建期间持续记录。
- 触发阈值：RSS > 70%（62GB × 70% ≈ 43GB）或 load > 24（1.5×16）→ 降 `-j1`；本 Phase 0 构建期间 load 峰值 ~9、RSS 峰值 ~7GB，未触发。
