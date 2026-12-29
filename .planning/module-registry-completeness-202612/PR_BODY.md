> **未使用 CI，验收全部来自本地命令**：全程未读取任何 CI 运行结果或 PR 检查状态；每项声明对应一条本地命令 + 退出码，存档于 `.planning/module-registry-completeness-202612/EVIDENCE.md`。
>
> **P1 (out of scope)**——以下均为合并后主干上的既有问题，本 PR 不修产品代码，只做登记与披露：
>
> 1. **`check_module_includes --build` 在登记完成的主干上报告 2 条向上跨层 `#include` 泄漏边 / 7 个点位**（`app_help → app_shell` 6 处、`processing → task_center` 1 处），以及 **`platform/digest.cpp` 被 9 个已登记目标重复编译**。两者都是 #2993（Phase 0）正文披露的遗留项。本 PR 把这道门禁接成常设检查（CTest `phase_gates`）并保持其红：`ctest -R '^phase_gates$'` 的 13 行汇总中 12 行绿，唯一红行就是它。
> 2. **`scripts/dev/check_phase8_processing_shell.py` 自 #3002 合入起在主干上失败**：`rs_processing_framework has 30 .cpp TUs (expected 31)`、`total split TUs=259 (expected 260)`。成因是 #3002 的 `0ea2d21528` 从该子目标删掉了 `contracts/scientific_contracts.cpp`，而 #3015 的门禁期望值没有同步。对 `origin/master` 的干净导出可复现，失败文本逐字相同，与本 PR 无关；它此前无人发现，正是因为它没有被接入任何常设检查。该脚本不在本 PR 范围内。修法是把两个期望常量改为 30 / 259，并建议把它一并接入 `phase_gates`。
> 3. **`sicnu_cli_{core,commands,io}` 无法登记进注册表**：它们的链接集引用 10 个未在 `cli.depends_on` 声明的模块，登记会使 configure 直接失败，而本 PR 不改 `depends_on`。三条以带理由的 `excluded_targets` 落地；`cli.depends_on` 的修正（补 10 个模块，全部层合法、无环）移交模块图修复 track。
> 4. **`sicnu_suitability_{core,criteria,adapters}` 经 `foreach` 变量名创建**，`modules.py check` 依赖的文本解析器看不见它们，无法进模块 `targets`；同样以带理由的 `excluded_targets` 落地（先例 `_sicnu_operators`）。

## Summary

1. **模块注册表补全**：组件化 Phase 2–7 拆出的 108 个 `OBJECT` 子目标此前从未登记进 `cmake/modules.json`，`module_registry`（FAST 门禁）在主干上一直是红的（108 条 "is not in any module"）。本 PR 把其中 **105 个登记进各自父库所在模块的 `targets`**（27 个模块），其余 6 个以带理由的 `excluded_targets` 落地（见 P1-3/4）。注册表从 99 个登记目标 / 4 条排除变为 **204 / 10**。只追加 `targets` 与 `excluded_targets`，模块划分、`depends_on`、`layers` 均未改动。
2. **阶段门禁常设化**：新增 `tests/test_phase_gates.py` 汇总驱动，七个门禁脚本（`check_phase3_assembly`、`check_phase4_domains`、`check_phase5_domains`、`check_phase6_heavy_domains`、`check_phase7_display_cli`、`check_domain_targets`、`check_module_includes`）各出一行静态结果，支持 `--build` 的再出一行构建图结果；任一行失败即退出码 1。注册为 CTest `phase_gates`（LABELS SLOW、TIMEOUT 300、`sicnu_set_test_env`，与 `include_root_policy` 同款）。
3. **脚本缺陷修正**：`check_domain_targets.py` 的 `--repo` 默认值由 `"."` 改为按脚本位置推导（表 2）。
4. **文档**：`docs/architecture/module-map.md` 由 `modules.py graph --format markdown` 再生成；`docs/repo-layout.md` Modules 段改述登记现状；`scripts/dev/README.md` 新增「Standing gates (常设门禁)」一节。
5. **一处订正**：本 track 早先记录的"17 条向上泄漏边 / 约 86 点位"是在子目标尚未登记的注册表上测得的——`check_module_includes.py` 在找不到伴生 TU 的归属时会退回目录投票，把大量头文件归到了错误的模块。登记完成后复测为 2 条边 / 7 个点位，与 #2993 披露的收尾状态逐项一致（逐例验证见 EVIDENCE R-16）。

## 表 1 · 登记表（108 行）

归属规则：子目标归入父库所在模块（父库-子目标对照各 Phase PR 的拆分表）；特例见 BASELINE §2 尾注与 DECISIONS D-005。`落地方式` 列为 `targets` 的 105 行已追加到对应模块；为 `excluded_targets` 的 6 行各带一条具体理由。同表存档于 `.planning/module-registry-completeness-202612/BASELINE.md` §2（程序生成，RV-1 逐行复核，RV-4 与落地结果程序比对一致）。

| 目标 | 文件 | 类型 | 源目录 | 父库 | 所属模块 | Phase | 引入 PR | 落地方式 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| `rs_analysis_classification` | `src/analysis/classification/CMakeLists.txt` | OBJECT | `src/analysis/classification` | `qgis_analysis` | `analysis` | 2 | #2995 | | targets |
| `rs_analysis_georef` | `src/analysis/CMakeLists.txt` | OBJECT | `src/analysis` | `qgis_analysis` | `analysis` | 2 | #2995 | | targets |
| `rs_analysis_segmentation` | `src/analysis/segmentation/CMakeLists.txt` | OBJECT | `src/analysis/segmentation` | `qgis_analysis` | `analysis` | 2 | #2995 | | targets |
| `rs_classify_roi_tools` | `src/app/classification/CMakeLists.txt` | OBJECT | `src/app/classification` | `qgis_app_classify` | `app_classify` | 6 | #3000 | | targets |
| `rs_classify_ui` | `src/app/classification/CMakeLists.txt` | OBJECT | `src/app/classification` | `qgis_app_classify` | `app_classify` | 6 | #3000 | | targets |
| `rs_classify_workflow` | `src/app/classification/CMakeLists.txt` | OBJECT | `src/app/classification` | `qgis_app_classify` | `app_classify` | 6 | #3000 | | targets |
| `rs_data_raster_providers` | `src/data/CMakeLists.txt` | OBJECT | `src/data` | `sicnu_data` | `data` | 2 | #2995 | | targets |
| `rs_data_vector_remote_providers` | `src/data/CMakeLists.txt` | OBJECT | `src/data` | `sicnu_data` | `data` | 2 | #2995 | | targets |
| `rs_georef_canvas_tools` | `src/app/georeferencer/CMakeLists.txt` | OBJECT | `src/app/georeferencer` | `qgis_app_georef` | `app_georef` | 6 | #3000 | | targets |
| `rs_georef_core` | `src/app/georeferencer/CMakeLists.txt` | OBJECT | `src/app/georeferencer` | `qgis_app_georef` | `app_georef` | 6 | #3000 | | targets |
| `rs_georef_ui` | `src/app/georeferencer/CMakeLists.txt` | OBJECT | `src/app/georeferencer` | `qgis_app_georef` | `app_georef` | 6 | #3000 | | targets |
| `rs_geospatial_cloud_fabric` | `src/geospatial/CMakeLists.txt` | OBJECT | `src/geospatial` | `sicnu_geospatial` | `geospatial` | 6 | #3000 | | targets |
| `rs_geospatial_foundation` | `src/geospatial/CMakeLists.txt` | OBJECT | `src/geospatial` | `sicnu_geospatial` | `geospatial` | 6 | #3000 | | targets |
| `rs_geospatial_multidim_doctor` | `src/geospatial/CMakeLists.txt` | OBJECT | `src/geospatial` | `sicnu_geospatial` | `geospatial` | 6 | #3000 | | targets |
| `rs_geospatial_raster_io` | `src/geospatial/CMakeLists.txt` | OBJECT | `src/geospatial` | `sicnu_geospatial` | `geospatial` | 6 | #3000 | | targets |
| `rs_geospatial_vector_io` | `src/geospatial/CMakeLists.txt` | OBJECT | `src/geospatial` | `sicnu_geospatial` | `geospatial` | 6 | #3000 | | targets |
| `rs_gui_attributetable_forms` | `src/gui/CMakeLists.txt` | OBJECT | `src/gui` | `qgis_gui` | `qgis_gui` | 7 | #3001 | | targets |
| `rs_gui_canvas_maptools` | `src/gui/CMakeLists.txt` | OBJECT | `src/gui` | `qgis_gui` | `qgis_gui` | 7 | #3001 | | targets |
| `rs_gui_core_widgets` | `src/gui/CMakeLists.txt` | OBJECT | `src/gui` | `qgis_gui` | `qgis_gui` | 7 | #3001 | | targets |
| `rs_gui_layertree_browser` | `src/gui/CMakeLists.txt` | OBJECT | `src/gui` | `qgis_gui` | `qgis_gui` | 7 | #3001 | | targets |
| `rs_gui_layout_elevation` | `src/gui/CMakeLists.txt` | OBJECT | `src/gui` | `qgis_gui` | `qgis_gui` | 7 | #3001 | | targets |
| `rs_gui_processing_modeler` | `src/gui/CMakeLists.txt` | OBJECT | `src/gui` | `qgis_gui` | `qgis_gui` | 7 | #3001 | | targets |
| `rs_gui_raster_vector_dialogs` | `src/gui/CMakeLists.txt` | OBJECT | `src/gui` | `qgis_gui` | `qgis_gui` | 7 | #3001 | | targets |
| `rs_gui_symbology_styling` | `src/gui/CMakeLists.txt` | OBJECT | `src/gui` | `qgis_gui` | `qgis_gui` | 7 | #3001 | | targets |
| `rs_operators_classification` | `src/operators/CMakeLists.txt` | OBJECT | `src/operators` | `sicnu_operators` | `operators` | 6 | #3000 | | targets |
| `rs_operators_framework` | `src/operators/CMakeLists.txt` | OBJECT | `src/operators` | `sicnu_operators` | `operators` | 6 | #3000 | | targets |
| `rs_operators_io_gdal` | `src/operators/CMakeLists.txt` | OBJECT | `src/operators` | `sicnu_operators` | `operators` | 6 | #3000 | | targets |
| `rs_operators_model_runtime` | `src/operators/CMakeLists.txt` | OBJECT | `src/operators` | `sicnu_operators` | `operators` | 6 | #3000 | | targets |
| `rs_operators_preprocess` | `src/operators/CMakeLists.txt` | OBJECT | `src/operators` | `sicnu_operators` | `operators` | 6 | #3000 | | targets |
| `rs_operators_sar` | `src/operators/CMakeLists.txt` | OBJECT | `src/operators` | `sicnu_operators` | `operators` | 6 | #3000 | | targets |
| `rs_operators_spectral_spatial` | `src/operators/CMakeLists.txt` | OBJECT | `src/operators` | `sicnu_operators` | `operators` | 6 | #3000 | | targets |
| `rs_operators_temporal_change` | `src/operators/CMakeLists.txt` | OBJECT | `src/operators` | `sicnu_operators` | `operators` | 6 | #3000 | | targets |
| `sicnu_agent_core` | `src/agent/CMakeLists.txt` | OBJECT | `src/agent` | `sicnu_agent` | `agent` | 2 | #2995 | | targets |
| `sicnu_agent_ui` | `src/agent/CMakeLists.txt` | OBJECT | `src/agent` | `sicnu_agent` | `agent` | 2 | #2995 | | targets |
| `sicnu_agentbench_eval` | `src/agentbench/CMakeLists.txt` | OBJECT | `src/agentbench` | `sicnu_agentbench` | `agent` | 5 | #2999 | | targets |
| `sicnu_agentbench_reporting` | `src/agentbench/CMakeLists.txt` | OBJECT | `src/agentbench` | `sicnu_agentbench` | `agent` | 5 | #2999 | | targets |
| `sicnu_agentbench_schema` | `src/agentbench/CMakeLists.txt` | OBJECT | `src/agentbench` | `sicnu_agentbench` | `agent` | 5 | #2999 | | targets |
| `sicnu_app_component_bootstrap` | `src/app/CMakeLists.txt` | OBJECT | `src/app` | `sicnu_geo_rs_shell` | `app_shell` | 6 | #3000 独立OBJECT | | targets |
| `sicnu_autonomy_engine` | `src/agent/autonomy/CMakeLists.txt` | OBJECT | `src/agent/autonomy` | `sicnu_autonomy` | `agent` | 5 | #2999 | | targets |
| `sicnu_autonomy_model` | `src/agent/autonomy/CMakeLists.txt` | OBJECT | `src/agent/autonomy` | `sicnu_autonomy` | `agent` | 5 | #2999 | | targets |
| `sicnu_autonomy_observability` | `src/agent/autonomy/CMakeLists.txt` | OBJECT | `src/agent/autonomy` | `sicnu_autonomy` | `agent` | 5 | #2999 | | targets |
| `sicnu_cli_commands` | `src/cli/CMakeLists.txt` | OBJECT | `src/cli` | `sicnu_geo_rs_cli (executable)` | `cli` | 7 | #3001 | | excluded_targets |
| `sicnu_cli_core` | `src/cli/CMakeLists.txt` | OBJECT | `src/cli` | `sicnu_geo_rs_cli (executable)` | `cli` | 7 | #3001 | | excluded_targets |
| `sicnu_cli_io` | `src/cli/CMakeLists.txt` | OBJECT | `src/cli` | `sicnu_geo_rs_cli (executable)` | `cli` | 7 | #3001 | | excluded_targets |
| `sicnu_contracts_analysis` | `src/contracts/CMakeLists.txt` | OBJECT | `src/contracts` | `sicnu_contracts` | `contracts` | 5 | #2999 | | targets |
| `sicnu_contracts_graph` | `src/contracts/CMakeLists.txt` | OBJECT | `src/contracts` | `sicnu_contracts` | `contracts` | 5 | #2999 | | targets |
| `sicnu_contracts_scanners` | `src/contracts/CMakeLists.txt` | OBJECT | `src/contracts` | `sicnu_contracts` | `contracts` | 5 | #2999 | | targets |
| `sicnu_data_core` | `src/data/CMakeLists.txt` | OBJECT | `src/data` | `sicnu_data` | `data` | 2 | #2995 | | targets |
| `sicnu_data_governance` | `src/data/CMakeLists.txt` | OBJECT | `src/data` | `sicnu_data` | `data` | 2 | #2995 | | targets |
| `sicnu_dataset_core` | `src/dataset/CMakeLists.txt` | OBJECT | `src/dataset` | `sicnu_dataset` | `dataset` | 3 | #2997 | | targets |
| `sicnu_dataset_qa` | `src/dataset/CMakeLists.txt` | OBJECT | `src/dataset` | `sicnu_dataset` | `dataset` | 3 | #2997 | | targets |
| `sicnu_dataset_store` | `src/dataset/CMakeLists.txt` | OBJECT | `src/dataset` | `sicnu_dataset` | `dataset` | 3 | #2997 | | targets |
| `sicnu_domain_assembly` | `src/plugins/assembly/CMakeLists.txt` | OBJECT | `src/plugins/assembly` | `sicnu_plugins_framework` | `plugins` | 3 | #2997 独立OBJECT | | targets |
| `sicnu_exp_debugger_analysis` | `src/experiment/debugger/CMakeLists.txt` | OBJECT | `src/experiment/debugger` | `sicnu_experiment_debugger` | `experiment` | 7 | #3001 | | targets |
| `sicnu_exp_debugger_projections` | `src/experiment/debugger/CMakeLists.txt` | OBJECT | `src/experiment/debugger` | `sicnu_experiment_debugger` | `experiment` | 7 | #3001 | | targets |
| `sicnu_exp_debugger_snapshots` | `src/experiment/debugger/CMakeLists.txt` | OBJECT | `src/experiment/debugger` | `sicnu_experiment_debugger` | `experiment` | 7 | #3001 | | targets |
| `sicnu_experiment_benchmark` | `src/experiment/CMakeLists.txt` | OBJECT | `src/experiment` | `sicnu_experiment` | `experiment` | 4 | #2998 | | targets |
| `sicnu_experiment_core` | `src/experiment/CMakeLists.txt` | OBJECT | `src/experiment` | `sicnu_experiment` | `experiment` | 4 | #2998 | | targets |
| `sicnu_experiment_replay` | `src/experiment/CMakeLists.txt` | OBJECT | `src/experiment` | `sicnu_experiment` | `experiment` | 4 | #2998 | | targets |
| `sicnu_experiment_store` | `src/experiment/CMakeLists.txt` | OBJECT | `src/experiment` | `sicnu_experiment` | `experiment` | 4 | #2998 | | targets |
| `sicnu_experiment_studio_core` | `src/experiment_studio/CMakeLists.txt` | OBJECT | `src/experiment_studio` | `sicnu_experiment_studio` | `experiment_studio` | 4 | #2998 | | targets |
| `sicnu_experiment_studio_projections` | `src/experiment_studio/CMakeLists.txt` | OBJECT | `src/experiment_studio` | `sicnu_experiment_studio` | `experiment_studio` | 4 | #2998 | | targets |
| `sicnu_experiment_studio_session` | `src/experiment_studio/CMakeLists.txt` | OBJECT | `src/experiment_studio` | `sicnu_experiment_studio` | `experiment_studio` | 4 | #2998 | | targets |
| `sicnu_explain_core` | `src/explain/CMakeLists.txt` | OBJECT | `src/explain` | `sicnu_explain` | `explain` | 7 | #3001 | | targets |
| `sicnu_explain_render` | `src/explain/CMakeLists.txt` | OBJECT | `src/explain` | `sicnu_explain` | `explain` | 7 | #3001 | | targets |
| `sicnu_faultlab_core` | `src/faultlab/CMakeLists.txt` | OBJECT | `src/faultlab` | `sicnu_faultlab` | `faultlab` | 4 | #2998 | | targets |
| `sicnu_faultlab_runner` | `src/faultlab/CMakeLists.txt` | OBJECT | `src/faultlab` | `sicnu_faultlab` | `faultlab` | 4 | #2998 | | targets |
| `sicnu_faultlab_transforms` | `src/faultlab/CMakeLists.txt` | OBJECT | `src/faultlab` | `sicnu_faultlab` | `faultlab` | 4 | #2998 | | targets |
| `sicnu_grader_engine` | `src/grader/CMakeLists.txt` | OBJECT | `src/grader` | `sicnu_grader` | `grader` | 5 | #2999 | | targets |
| `sicnu_grader_io` | `src/grader/CMakeLists.txt` | OBJECT | `src/grader` | `sicnu_grader` | `grader` | 5 | #2999 | | targets |
| `sicnu_grader_model` | `src/grader/CMakeLists.txt` | OBJECT | `src/grader` | `sicnu_grader` | `grader` | 5 | #2999 | | targets |
| `sicnu_help_core` | `src/help/CMakeLists.txt` | OBJECT | `src/help` | `sicnu_help` | `help` | 4 | #2998 | | targets |
| `sicnu_help_diagnostics` | `src/help/CMakeLists.txt` | OBJECT | `src/help` | `sicnu_help` | `help` | 4 | #2998 | | targets |
| `sicnu_help_presenters` | `src/help/CMakeLists.txt` | OBJECT | `src/help` | `sicnu_help` | `help` | 4 | #2998 | | targets |
| `sicnu_help_providers` | `src/help/CMakeLists.txt` | OBJECT | `src/help` | `sicnu_help` | `help` | 4 | #2998 | | targets |
| `sicnu_planner_engine` | `src/planner/CMakeLists.txt` | OBJECT | `src/planner` | `sicnu_planner` | `planner` | 5 | #2999 | | targets |
| `sicnu_planner_model` | `src/planner/CMakeLists.txt` | OBJECT | `src/planner` | `sicnu_planner` | `planner` | 5 | #2999 | | targets |
| `sicnu_planner_projections` | `src/planner/CMakeLists.txt` | OBJECT | `src/planner` | `sicnu_planner` | `planner` | 5 | #2999 | | targets |
| `sicnu_plugins_framework_core` | `src/plugins/framework/CMakeLists.txt` | OBJECT | `src/plugins/framework` | `sicnu_plugins_framework` | `plugins` | 3 | #2997 | | targets |
| `sicnu_plugins_framework_ui` | `src/plugins/framework/CMakeLists.txt` | OBJECT | `src/plugins/framework` | `sicnu_plugins_framework` | `plugins` | 3 | #2997 | | targets |
| `sicnu_preflight_engine` | `src/preflight/CMakeLists.txt` | OBJECT | `src/preflight` | `sicnu_preflight` | `preflight` | 5 | #2999 | | targets |
| `sicnu_preflight_model` | `src/preflight/CMakeLists.txt` | OBJECT | `src/preflight` | `sicnu_preflight` | `preflight` | 5 | #2999 | | targets |
| `sicnu_preflight_rules` | `src/preflight/CMakeLists.txt` | OBJECT | `src/preflight` | `sicnu_preflight` | `preflight` | 5 | #2999 | | targets |
| `sicnu_recipes_compiler` | `src/recipes/CMakeLists.txt` | OBJECT | `src/recipes` | `sicnu_recipes` | `recipes` | 5 | #2999 | | targets |
| `sicnu_recipes_model` | `src/recipes/CMakeLists.txt` | OBJECT | `src/recipes` | `sicnu_recipes` | `recipes` | 5 | #2999 | | targets |
| `sicnu_recipes_registry` | `src/recipes/CMakeLists.txt` | OBJECT | `src/recipes` | `sicnu_recipes` | `recipes` | 5 | #2999 | | targets |
| `sicnu_repair_planner_engine` | `src/repair_planner/CMakeLists.txt` | OBJECT | `src/repair_planner` | `sicnu_repair_planner` | `repair_planner` | 5 | #2999 | | targets |
| `sicnu_repair_planner_model` | `src/repair_planner/CMakeLists.txt` | OBJECT | `src/repair_planner` | `sicnu_repair_planner` | `repair_planner` | 5 | #2999 | | targets |
| `sicnu_repair_planner_projections` | `src/repair_planner/CMakeLists.txt` | OBJECT | `src/repair_planner` | `sicnu_repair_planner` | `repair_planner` | 5 | #2999 | | targets |
| `sicnu_science_context_assets` | `src/science_context/CMakeLists.txt` | OBJECT | `src/science_context` | `sicnu_science_context` | `science_context` | 4 | #2998 | | targets |
| `sicnu_science_context_core` | `src/science_context/CMakeLists.txt` | OBJECT | `src/science_context` | `sicnu_science_context` | `science_context` | 4 | #2998 | | targets |
| `sicnu_science_context_projections` | `src/science_context/CMakeLists.txt` | OBJECT | `src/science_context` | `sicnu_science_context` | `science_context` | 4 | #2998 | | targets |
| `sicnu_science_context_routing` | `src/science_context/CMakeLists.txt` | OBJECT | `src/science_context` | `sicnu_science_context` | `science_context` | 4 | #2998 | | targets |
| `sicnu_study_core` | `src/study/CMakeLists.txt` | OBJECT | `src/study` | `sicnu_study` | `study` | 7 | #3001 | | targets |
| `sicnu_study_export` | `src/study/CMakeLists.txt` | OBJECT | `src/study` | `sicnu_study` | `study` | 7 | #3001 | | targets |
| `sicnu_teaching_admin_adapters` | `src/teaching_admin/CMakeLists.txt` | OBJECT | `src/teaching_admin` | `sicnu_teaching_admin` | `teaching_admin` | 5 | #2999 | | targets |
| `sicnu_teaching_admin_assessment` | `src/teaching_admin/CMakeLists.txt` | OBJECT | `src/teaching_admin` | `sicnu_teaching_admin` | `teaching_admin` | 5 | #2999 | | targets |
| `sicnu_teaching_admin_authoring` | `src/teaching_admin/CMakeLists.txt` | OBJECT | `src/teaching_admin` | `sicnu_teaching_admin` | `teaching_admin` | 5 | #2999 | | targets |
| `sicnu_teaching_admin_rubric_packs` | `src/teaching_admin/CMakeLists.txt` | OBJECT | `src/teaching_admin` | `sicnu_teaching_admin` | `teaching_admin` | 5 | #2999 | | targets |
| `sicnu_verification_checks` | `src/verification/CMakeLists.txt` | OBJECT | `src/verification` | `sicnu_verification` | `verification` | 4 | #2998 | | targets |
| `sicnu_verification_core` | `src/verification/CMakeLists.txt` | OBJECT | `src/verification` | `sicnu_verification` | `verification` | 4 | #2998 | | targets |
| `sicnu_verification_legacy_engine` | `src/verification/CMakeLists.txt` | OBJECT | `src/verification` | `sicnu_verification` | `verification` | 4 | #2998 | | targets |
| `sicnu_verification_packs` | `src/verification/CMakeLists.txt` | OBJECT | `src/verification` | `sicnu_verification` | `verification` | 4 | #2998 | | targets |
| `sicnu_verify_adapters_gdal_probe` | `src/verify_adapters/CMakeLists.txt` | OBJECT | `src/verify_adapters` | `sicnu_verify_adapters_gdal` | `verification` | 7 | #3001 | | targets |
| `sicnu_verify_adapters_io` | `src/verify_adapters/CMakeLists.txt` | OBJECT | `src/verify_adapters` | `sicnu_verify_adapters` | `verification` | 7 | #3001 | | targets |
| `sicnu_verify_adapters_views` | `src/verify_adapters/CMakeLists.txt` | OBJECT | `src/verify_adapters` | `sicnu_verify_adapters` | `verification` | 7 | #3001 | | targets |
| `sicnu_workflow_core_obj` | `src/workflow/CMakeLists.txt` | OBJECT | `src/workflow` | `sicnu_workflow` | `workflow` | 3 | #2997 | | targets |
| `sicnu_workflow_ir2_obj` | `src/workflow/CMakeLists.txt` | OBJECT | `src/workflow` | `sicnu_workflow` | `workflow` | 3 | #2997 | | targets |

## 表 2 · 脚本修正表

| 脚本 | 原值 | 新值 | 依据 |
| --- | --- | --- | --- |
| `scripts/dev/check_domain_targets.py` | `ap.add_argument("--repo", default=".", help="Repository root")` | `default=str(Path(__file__).resolve().parents[2])` | 接入常设检查暴露的 cwd 依赖缺陷：CTest 的工作目录是构建目录，从那里裸跑会因找不到 `src/agent/CMakeLists.txt` 以未处理的 `FileNotFoundError` 崩溃（exit 1）。#2995 引入时以手工 cwd = 仓库根运行，未暴露。复现：EVIDENCE C-1（修复前崩溃）→ C-2（修复后 exit 0）。与其余六个脚本的 `parents[2]` 惯例一致 |

七个脚本的硬编码期望清单（子目标清单、TU 数、守卫 token）在合并后的主干上全部仍然成立（静态 7/7 exit 0），"期望清单已过期"类修正为零。驱动自身另有两处加固：子进程输出强制 utf-8/replace 解码；`check_module_includes` 的构建行在 `--build` 目录缺 `compile_commands.json` 时由驱动直接判失败（该脚本此时会静默退化为弱静态分析并返回 0）。

## 表 3 · 主干真实违规表（本 PR 不修，保持红并移交）

| # | 违规 | 证据 | 归属 |
| --- | --- | --- | --- |
| V-1 | `check_module_includes --build`：2 条向上跨层泄漏边 / 7 点位（`app_help → app_shell` 6、`processing → task_center` 1） | `python3 scripts/dev/check_module_includes.py --build .build/linux-dev` → exit 1 | 包含方向 track；均为 #2993 已披露的遗留 |
| V-2 | `platform/digest.cpp` 被 9 个已登记目标重复编译（`sicnu_platform`、`rs_processing_framework` 与 faultlab / grader / planner / preflight / repair_planner / science_context / verification 的 7 个子目标） | 同上 | #2993 顺延项 3 |
| V-4 | Header SCC 2 个（5、2 模块）；脚本的退出码不含此项，仅报告 | 同上 | 包含方向 track |
| V-5 | `sicnu_cli_{core,commands,io}` 链接集引用 10 个未声明模块，登记即 configure FATAL | `src/cli/CMakeLists.txt:140-178`；RV-2 发现，主代理复核 | 模块图修复 track（`cli.depends_on` 补 10 个模块） |
| V-6 | `check_phase8_processing_shell.py` 在主干上失败（期望 31/260，实为 30/259） | EVIDENCE D-10：本树与 `origin/master` 干净导出失败文本逐字相同 | Phase 8 门禁归属方（P1-2） |

已解决：`include_root_policy`（原 290 处跨模块私有头包含）由 #3002 清零，合并后 exit 0，登记后复测仍为 exit 0。

## Verification

| 检查 | 命令 | 结果 |
| --- | --- | --- |
| 基线 | `git fetch origin --prune` | `origin/master = 8251370945`（#3002 已合入）；rebase 后领先 18 个提交 |
| 完整注册表下的 configure | `cmake --preset linux-dev` | exit 0；`51 modules, 925 cross-module link edges validated`（登记前 683）；`undeclared link edge` 0 条 |
| Completion gate 1 | `QT_QPA_PLATFORM=offscreen ctest -R '^module_registry$' -j1` | **Passed，exit 0**；`"ok": true, "problems": []`（登记前 exit 8，108 条） |
| Completion gate 3 | `QT_QPA_PLATFORM=offscreen ctest -R '^phase_gates$' -j1` | 被执行（69.4 s）；13 行汇总；12 行绿，唯一红行 = `check_module_includes [build]`（V-1 / V-2） |
| Completion gate 4 | `python3 tests/test_phase_gates.py --build /tmp/nonexistent-build-dir-xyz` | exit 1（失败不被吞） |
| 完整 `modules.py check` | `python3 scripts/dev/modules.py check --build-dir .build/linux-dev` | `OK`，exit 0；`library_targets=210`，`link_edges=925` |
| 既有门禁未回归 | `ctest -R '^include_root_policy$' -j1`；`python -m unittest discover -s scripts/dev/tests -t scripts/dev` | exit 0；91 tests OK |
| 聚合目标可解析 | `ninja -C .build/linux-dev -n module_{workflow,contracts,qgis_gui,app_shell,verification}` | 5/5 exit 0（干跑） |
| Completion gate 6 | `rg -n '常设门禁' scripts/dev/README.md` | 1 命中；`module-map.md` 与生成器输出逐字节一致 |
| Completion gate 8 / 9 | GOAL 规定的两条 grep | 均 0 |
| 存在性断言 | `docs/agents/goal-template.md`「存在性断言」两条命令 | 输出均 0 字节 |
| `local-gate --fast` | `bash scripts/local-gate.sh --fast` | exit 0，七步全 PASS（configure / build / ctest 59 个测试 / node 153 个测试：136 pass、0 fail、17 skipped / translations / words / github）；最终代码树 `51b5b4caa8` 上运行，60 s 采样 2 个样本，峰值 load 3.54、RSS 19%，未触发降档 |
| 范围声明 | `git diff --name-only origin/master -- .github` / `-- src` | 均无输出 |

## 改动文件

`cmake/modules.json`（+156/−27，纯追加）· `tests/test_phase_gates.py`（新）· `tests/CMakeLists.txt`（+18）· `scripts/dev/check_domain_targets.py`（1 行）· `docs/architecture/module-map.md`（再生成）· `docs/repo-layout.md` · `scripts/dev/README.md` · `.gitignore`（track 白名单）· `.planning/module-registry-completeness-202612/*.md`

## 与开放 PR 的边界

推送时唯一的开放 PR 是 #3017，与本分支共有两个文件：`tests/CMakeLists.txt`（它改 4560 / 4590 / 18117 行附近，本分支改 26396 行，区域不重叠）与 `.gitignore`（双方都在文件末尾追加 track 白名单，后合入者会遇到一个"两段都保留"即可的机械冲突）。
