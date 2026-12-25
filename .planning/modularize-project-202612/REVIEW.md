# REVIEW — 合并后整体架构 review（modularize-project-202612）

对象：`origin/master` = `c510955438`（12 条 PR 合并后）。三个只读子代理并行审查（A：CMake 库目标图；B：源码 include 耦合；C：构建/测试接线与文档），主代理复核并据此重新划分模块。数字均由脚本统计。

## 0. 关键数字

| 项 | 值 |
| --- | --- |
| `src/**` 库 target | 82（70 STATIC / 11 SHARED / 1 INTERFACE；含 2 个插件共享库 `layer_tree_plugin`、`processing_plugin`；`exprs_sdk` 为 INTERFACE） |
| `src/` 下可执行 | 6（`sicnu_geo_rs`、`sicnu_geo_rs_cli`、`sicnu_worker`、`contract_inventory`、`exprs_plugin_host_worker`、`sicnu_sample_foundry`（tools/）） |
| 库间链接边 | 254（主库 248 + 6），**无环**（79 个 SCC 全单点），最长链 13–14 节点 |
| 源码规模 | 3,518 cpp + 2,315 头文件，约 2.04M LOC；`qgis_core`（872k LOC）+ `qgis_gui`（480k LOC）= **66.4%** |
| 测试 | `tests/CMakeLists.txt` 24,725 行；1,669 个 Catch2 二进制 + 24 fixture；`sicnu_add_test` 固定链接 9 库重栈（376 个目标），451 个重栈二进制 + ~265 个直接编译生产 `.cpp` 的测试 |
| include 耦合 | 29,354 条引号 include；跨顶层目录 7,270 条 / 201 对；顶层目录粒度 39 个目录在一个 SCC；21 个直接 2-cycle |

## 1. CMake 库目标图（子代理 A）

- 目标与目录非 1:1：`src/core`→`qgis_core`+`sicnu_core`；`src/processing`→`sicnu_processing`+`sicnu_run_history_core`+`sicnu_task_center`+`sicnu_temporal_timeline`；`src/operators`→`sicnu_operators_core`+`sicnu_operators`；`src/app`→7 目标；`src/cli`→7 目标；`src/analysis`→`qgis_analysis`+`sicnu_spectral_analysis`；`src/sdk`→`sicnu_sdk`+`exprs_sdk`。
- 巨石：`qgis_core` 872,327 LOC / 1,055 cpp（979 目录内 + 76 外部 cpp + 4 生成/缺失）；`qgis_gui` 480,319 / 920（798 + 122 stubs/qwt）；`sicnu_geo_rs_shell` 111,121 / 257；`sicnu_agent` 102,187 / 133；`sicnu_operators` 83,237 / 183；`sicnu_processing` 75,132 / 259；`sicnu_geospatial` 37,523 / 63；`sicnu_data` 27,072 / 44。
- 枢纽（入度）：`sicnu_platform` 17、`sicnu_data` 14、`qgis_core` 13、`sicnu_processing` 13、`sicnu_runtime` 11、`sicnu_geospatial` 11、`sicnu_sdk` 10、`sicnu_workflow` 9、`sicnu_experiment` 9、`sicnu_task_center` 9、`sicnu_operators` 9。
- 可疑/反向边：`qgis_analysis → sicnu_processing`（`src/analysis/segmentation/CMakeLists.txt:23`）；`sicnu_core → sicnu_qgis_display/sicnu_python_isolated`（`src/core/CMakeLists.txt:2990`，`SICNU_EMBED_PYTHON` 守卫）；`sicnu_plugins_framework → sicnu_agent/processing/operators/sdk`（`src/plugins/framework/CMakeLists.txt:30`）；`sicnu_data/dataset/experiment → sicnu_runtime`（故障注入探针）；58 条前向引用边（root add_subdirectory 顺序依赖）。
- 跨目录源文件：`providers/wms` 5 cpp 编进 `qgis_core`（`src/core/CMakeLists.txt:2204-2215`）；`app/workbench/mission_*.cpp` 编进 `sicnu_agent`；`core/temporal_cube.cpp`、`app/widgets/timeline_scrubber_widget.cpp`、`app/workbench/temporal_timeline_widget.cpp`、`agent/spatial_tools/temporal_spatial_tools.cpp` 编进 `sicnu_temporal_timeline`；`workflow/workflow_run_coordinator.cpp` 编进 `sicnu_task_center`；`agent/mcp_server.cpp` 编进 `sicnu_geo_rs_shell`；`python/isolated` 编 `app/active_view_host.cpp`；`sha256.cpp` 被 3 个 target 重复编译（全仓 8 份 sha256 实现）；`dialog_help_catalog.cpp`/`dialog_utils.cpp` 被 3–4 个 target 重复编译。
- 测试：`sicnu_add_test` 9 库栈（qgis_core、qgis_gui、sicnu_data、sicnu_processing、sicnu_jobs、sicnu_task_center、sicnu_agent、sicnu_operators、sicnu_workflow_runtime）；顶层被链接最多：qgis_core 985（59%）、sicnu_processing 771、qgis_gui 681、sicnu_operators 642、sicnu_data 588、sicnu_task_center 550、sicnu_agent 472、sicnu_jobs 466、sicnu_workflow_runtime 415。

## 2. 源码 include 耦合（子代理 B）

- 解析 6,901 个 `.cpp/.h/.hpp`、29,354 条引号 include（26,080 条解析到 `src/` 下文件）。跨模块 7,270 条（27.9%），201 对目录，2,244 个包括文件，1,240 个目标头文件。
- 顶层目录粒度：39 个目录在一个 SCC；**21 个直接 2-cycle**，其中 10 个由低层模块 include `agent/harness/jsonio.h` 造成（geospatial/processing/operators/sdk/recipes/contracts/agentbench/scientific_state/lab_pack/preflight/runtime 等 14 个外部模块、63 个文件 include 它，且多数模块对它没有 link 路径）。其余：`operators ↔ processing`（141 文件 / 487 指令，双向 include）、`core ↔ providers`、`core ↔ python`、`core ↔ app`（`core/plugin_host.cpp` include `app/project_context.h`、`python/isolated/*`）、`app ↔ plugins/python`、`processing ↔ workflow`、`agent ↔ agent_ops/workflow/app/geospatial/…`。
- 私有头泄漏：`app → data/internal/network_probe.h`（经 `app/display/network_probe.h:9`）、`app → gui/annotations/..._impl.h`、`gui → core/labeling/rules/..._impl.h`、`core → app/python` 私有头、`python/plugins/cli/agent → app` 内部头。根因：几乎所有 target `PUBLIC include = ${CMAKE_SOURCE_DIR}/src`，头文件无公私边界。
- 隐藏耦合（include 但无直接 link 路径）：28 对无 link、20 对仅传递 link。典型：`geospatial → agent`（9 文件）、`processing → agent`（8）、`operators → agent`（8）、`geospatial → processing`（`stac_item_writer.cpp:12-13`）、`verify → verification`、`agent → verification`、`python → app`（3）、`plugins → app`（2）、`processing → operators`（`execution_resource_bridge.cpp:5` → `nvml_inventory.h`，经 `sicnu_workflow` 传递）。
- 头文件枢纽：`core/qgis_sip.h` 386 跨模块文件、`core/qgsapplication.h` 301、`core/vector/qgsvectorlayer.h` 202、`core/qgis.h` 182、`core/project/qgsproject.h` 151、`core/settings/qgssettings.h` 146、`core/qgslogger.h` 143、`processing/gdal/gdal_dataset_wrapper.h` 141、`platform/portable.h` 72（15 模块）、`agent/harness/jsonio.h` 63（14 模块）。
- 现有架构文档：`docs/repo-layout.md`（路径地图）、`docs/architecture/phase1_codebase_analysis_report.md`（2026-07 旧基线）、`docs/architecture/execution_convergence.md`（执行路径）、`docs/superpowers/specs/2026-07-24-data-manager-architecture-spec.md`（Data Manager 边界）、`docs/superpowers/specs/2026-05-24-qgis-core-framework-port-design.md`（13 层历史模型）；无模块边界 ADR，无模块清单。

## 3. 构建/测试接线与文档（子代理 C）

- 根 `CMakeLists.txt` 1,161 行：64 个 `add_subdirectory`（顺序即隐式依赖序）→ `sicnu_apply_shared_link_guard()` → 测试（Catch2 FetchContent）→ i18n → Python/Pi runtime → Bundle。
- 预设：`CMakePresets.json` schema 6，`linux-dev` Debug + `-g1` + tests ON + `jobs: 2`，binaryDir `.build/<preset>`；无模块相关选项/脚本；单 target 构建靠 `cmake --build --preset linux-dev --target <t>`；`scripts/dev/narrow_targets.py` 有可复用的 `Wiring` 解析器。
- 根作用域全局：`QT_VERSION_BASE`、`QGIS_*`、`LIBRARY_TYPE`、`JSONCPP_*`、`SICNU_HAS_OPENCV`、`WITH_*`、`COMPLETE_VERSION` 等；生成物 `qgsconfig.h`、`sicnu_feature_probes.h`、`qgsversion.h`、bison/flex、`ui` 头、`.qm`；174 处 `if(TARGET …)` 顺序敏感边。
- 测试：单文件 24,725 行，26 个注册 helper，`sicnu_add_test` 拖 9 库栈；无按模块测试分组。

## 4. 模块重新划分（主代理，基于三份报告）

原则：① 模块 = 一组同目录/同领域的库 target（保持 CMake 目录与模块名可对应）；② 模块依赖图必须**无环**且依赖只指向**同层或更低层**；③ 按依赖图重新分组时，把造成环的两个"混合职责"目标拆出为独立模块（这就是"重新划分"的核心动作）：

- **`task_center`** 从 `processing` 拆出（`sicnu_task_center`）：它与 `workflow`/`jobs`/`agent` 双向耦合，是 `processing ↔ jobs ↔ operators` 环的成因；
- **`workflow_runtime`** 从 `workflow` 拆出（`sicnu_workflow_runtime`）：它依赖 `agent`/`processing`/`task_center`，是 `workflow ↔ processing ↔ agent` 环的成因。

结果：**51 个模块、6 层**（`cmake/modules.json`）：

| 层 | 名称 | 模块 |
| --- | --- | --- |
| 0 | platform | contracts, faultlab, geospatial, grader, operators_core, platform, qgis_core, qgis_native, recipes, repair_planner, ui |
| 1 | foundation | data, lab, lab_pack, qgis_gui, runtime, sdk, verification |
| 2 | engine | analysis, dataset, operators, planner, preflight, processing, python, scientific_state, suitability, teaching_admin |
| 3 | services | app_help, display, explain, experiment, help, jobs, python, science_context, study, task_center, workflow |
| 4 | application | agent, app_agent_ops, cli, core_bridge, experiment_studio, plugins, session, teaching, workflow_runtime |
| 5 | shell | app_classify, app_georef, app_obia, app_shell |

- 覆盖：51 模块拥有 79 个库 target；`exprs_sdk`（INTERFACE）、`layer_tree_plugin`/`processing_plugin`（dlopen 插件）列 `excluded_targets` 并写明理由。
- 模块级链接边 223 条（configure 期实际 `LINK_LIBRARIES` 解析；文本解析 226 条），无环、全部指向同层或更低层。
- `python` 初始在 L2；因它 include L3 的 `display`/`jobs` 头且反向依赖只有 L4 `core_bridge`/L5 `app_shell`，按 D-007 移到 L3（`engine` 少 1、`services` 多 1）。
- 与目录 1:1 的模块保留目录名；`qgis_core`/`qgis_native`/`qgis_gui` 为上游代码（只做边界声明，不改源码）。

## 5. 本轮落地的模块化机制

1. `cmake/modules.json` — 单一事实来源（模块、层、目录、targets、depends_on、excluded_targets）。
2. `cmake/SicnuModules.cmake` — configure 期校验（覆盖、声明图无环/层序、实际 `LINK_LIBRARIES` 边 ⊆ 声明边）+ `SICNU_MODULE` 属性 + 每模块聚合目标 `module_<name>` + 写 `<build>/sicnu-module-graph.json`；漂移直接 `FATAL_ERROR`。
3. `scripts/dev/modules.py` — `check/list/show/closure/graph`（stdlib，0/1/2 退出码，`--json`）。
4. `scripts/dev/build_module.py <module> [--with-deps] [--dry-run] [--list] [--configure]` — 按模块编译（`cmake --build --preset <preset> --target …`）。
5. 文档：`docs/architecture/module-map.md`（层/模块/依赖图/用法）、`docs/repo-layout.md` 与 `scripts/dev/README.md` 同步。
6. 测试：`module_registry` ctest 门（`scripts/dev/modules.py check --build-dir <build>`）。

## 6. 边界修复与遗留债务

本轮修复：① 模块系统与按模块构建（上节）；② `agent/harness/jsonio.h` → `src/platform/jsonio.h`（Qt-free 叶子；71 个文件 include，原属最高层 `agent`，是 10 个直接 include 2-cycle 的根因；迁移后这些环消失，共更新 96 个文件/文档/扫描脚本）；③ 合并后 master 的 8 处编译断点（R2/R4）；④ include 方向违规从 77 条（19 对）降到 **0**：`platform` 头文件依赖按 D-003 在 `geospatial/recipes/contracts/lab_pack` 声明，`cli → plugins/python` 声明，`python` 移到 L3 并声明 `display/jobs`（D-007）。

记录在案、未在本轮修复的架构债务（后续按模块推进）：`qgis_core`/`qgis_gui` 巨石与 66% LOC；`operators ↔ processing` 141 文件双向 include；`qgis_analysis → sicnu_processing`；`sicnu_core → app/python`；`plugins_framework → agent`；`data/dataset/experiment → runtime`；58 条前向引用（root 顺序）；跨目录源文件编译与 8 份 sha256 重复实现；`src/verify` 与 `src/verification` 双验证核心；测试 9 库重栈 451 个 + 265 个直接编译生产源码的测试；include 隐私无强制（`${CMAKE_SOURCE_DIR}/src` 全局 include 根）。
