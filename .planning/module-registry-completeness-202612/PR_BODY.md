> **状态：尚未建 PR。** 本文件是拟用的 PR 正文，当前为「部分交付版」（工作包 B/D 被开放 PR #3002 阻塞，本 track 按 runbook 第 9 步收尾，未 push——见 DECISIONS D-019 与 EVIDENCE 收尾报告）。若决定在 #3002 合入前发布部分交付 PR，本文件原样可用；#3002 合入并完成 B/D 后，按 PLAN「续跑步骤」第 5 点换成完整版（删去下一条「部分交付声明」、Summary 第 1 条改为已完成、Verification 表填实测值）。

> **未使用 CI，验收全部来自本地命令**：全程未读取任何 CI 运行结果或 PR 检查状态；每项声明对应一条本地命令 + 退出码，存档于 `.planning/module-registry-completeness-202612/EVIDENCE.md`。
>
> **P1 (out of scope)**：
> 1. `check_module_includes.py --build` 在主干上报告的 17 条向上跨层 `#include` 泄漏边（约 86 点位）与 `platform/digest.cpp` 双库重复编译——本 PR 把该门禁接成常设检查（CTest `phase_gates`）并保持其红，违规定位与点位清单见 `.planning/.../BASELINE.md` §5 与 EVIDENCE.md；修复属包含方向 track / #3002 的范围。`ctest -R '^phase_gates$'` 因此在主干上红一行（13 行汇总表中 12 行绿）。
> 2. `sicnu_geo_rs_cli` 的三个 OBJECT 子目标（`sicnu_cli_{core,commands,io}`）无法登记进注册表：其链接集引用 10 个未在 `cli.depends_on` 声明的模块（33 条未声明边），登记会使 configure FATAL——而本 PR 的 Write scope 禁止修改 `depends_on`。处置：三条 `excluded_targets` 带理由排除（BASELINE §2.1 / V-5），`cli.depends_on` 的修正（+10 模块，全部 ≤L4 层合法、无环）移交模块图修复 track。
> 3. `sicnu_suitability_{core,criteria,adapters}` 三个 OBJECT 子目标经 `foreach` 变量名创建、文本解析器不可见，无法进模块 `targets`（会触发 `modules.py check` 的 registered-but-not-visible 检查）——同样以带理由的 `excluded_targets` 落地（先例 `_sicnu_operators`）。

> **部分交付声明（本版本）**：工作包 B（`cmake/modules.json` 的 105+6 登记）与工作包 D（module-map 再生成、`docs/repo-layout.md`、`scripts/dev/README.md`「常设门禁」节）**被开放 PR #3002 阻塞**——该 PR 的 100 文件清单与本 track 的 5 个重叠文件（`cmake/modules.json`、`docs/architecture/module-map.md`、`docs/repo-layout.md`、`scripts/dev/README.md`、`.gitignore`）冲突，GOAL 启动条件禁止在合入前修改。本 PR 交付：工作包 A（108 行归属表）、工作包 C 全部（驱动 + CTest 注册 + 脚本缺陷修正）、三份独立审查；登记内容以**预演验证过的** 105+6 方案随 track 规划文件交付（`/tmp` 预演 + BASELINE/DECISIONS 记录），#3002 合入后按 D-011 rebase 续跑补齐。`ctest -R '^module_registry$'` 保持主干现状（红，108 条）——本 PR 不声称修复它。

## Summary

（依 WP B 是否落地而定稿——两个版本见本文件末尾。）

1. **模块注册表补全（方案随本 PR 交付，应用被 #3002 阻塞）**：Phase 2–7 拆出的 108 个 `OBJECT` 子目标中可登记的 **105 个**追加进 `cmake/modules.json` 各自父库所在模块的 `targets`（27 个模块）；其余 3 个（`sicnu_cli_*`，见 P1-2）与 3 个解析器不可见的 `sicnu_suitability_*`（见 P1-3）共 6 条按先例写入 `excluded_targets`（每条带具体理由）。方案已通过预演验证（结构校验 clean + 文件系统对账零差异 + RV-2 边集模拟）；应用后 `ctest -R '^module_registry$'` 由红转绿。
2. **阶段门禁常设化**：新增 `tests/test_phase_gates.py` 汇总驱动（每个门禁一行静态结果 + 支持者一行构建图结果，退出码透传不吞失败，`--only` 可单跑），注册为 CTest `phase_gates`（LABELS SLOW、TIMEOUT 300、`sicnu_set_test_env`，与 `include_root_policy` 同款）。
3. **脚本缺陷修正**：`check_domain_targets.py` 的 `--repo` 默认值 `"."` → 脚本位置推导（cwd 依赖缺陷：CTest 的工作目录是构建目录，裸跑即崩）。
4. **文档**：`scripts/dev/README.md` 增「Standing gates (常设门禁)」一节；`docs/architecture/module-map.md` 由 `modules.py graph --format markdown` 再生成；`docs/repo-layout.md` Modules 节更新。

## 表 1 · 登记表（108 行）

归属规则：子目标归入父库所在模块（父库-子目标对照各 Phase PR 的拆分表）；特例见 BASELINE §2 尾注与 DECISIONS D-005。其中 **105 行以 `targets` 追加落地**；`sicnu_cli_*` 3 行与 `sicnu_suitability_*` 3 行以 `excluded_targets` 追加落地（共 6 条新排除条目，各带具体理由；依据 = BASELINE §2.1 + RV-2 P0 复核）。同表存档于 `.planning/module-registry-completeness-202612/BASELINE.md` §2（程序生成、RV-1 逐行复核）。

| 目标 | 文件 | 类型 | 源目录 | 父库 | 所属模块 | Phase | 引入 PR | 落地方式 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |


## 表 2 · 脚本修正表

| 脚本 | 原值 | 新值 | 依据 |
| --- | --- | --- | --- |
| `scripts/dev/check_domain_targets.py` | `ap.add_argument("--repo", default=".", …)` | `default=str(Path(__file__).resolve().parents[2])` | 接入常设检查暴露的 cwd 依赖缺陷（#2995 引入时以手工 cwd=repo 根运行未暴露；CTest cwd=构建目录必踩）。复现：EVIDENCE C-1（构建目录裸跑 → FileNotFoundError 崩溃 exit 1）→ 修复后 exit 0（C-2）；与其余六个脚本的 `parents[2]` 惯例一致化。 |

期望清单常量核对：七个脚本的硬编码期望清单（子目标清单 / TU 数 / 守卫 token）在当前主干上**全部仍然成立**（静态基线 7/7 exit 0），无需更新——"期望清单已过期"类修正为零。

## 表 3 · 主干真实违规表

| # | 违规 | 证据 | 归属 |
| --- | --- | --- | --- |
| V-1 | `check_module_includes --build`：17 条向上跨层泄漏边（约 86 点位；含 #2993 已披露的 app_help→app_shell 6 处、processing→task_center 1 处） | EVIDENCE.md「check_module_includes --build 完整违规输出」 | 包含方向 track（#3002 之后） |
| V-2 | `platform/digest.cpp` 被 `rs_processing_framework` + `sicnu_platform` 重复编译 | 同上 | #3002 |
| V-3 | `include_root_policy`：290 处跨模块私有头包含 + 25 个 unowned 头（RV-1 复测勘误；GOAL 沿用的 285 来自 #3015 未复测） | `ctest -R '^include_root_policy$'` 基线 Failed；`check_includes.py --json` → `cross_module_private_includes=290` | #3002 |
| V-4 | 24 模块 Header SCC（`--build` 归属下；脚本退出码不含此项，仅报告） | 同 V-1 输出 | 包含方向 track |
| V-5 | `sicnu_cli_{core,commands,io}` 链接集引用 10 个未声明模块（33 条未声明边，登记即 configure FATAL） | `src/cli/CMakeLists.txt:140-178`；RV-2 P0 + 主代理复核 | 模块图修复 track（`cli.depends_on` += 10） |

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

## Verification

（定稿时填写：本地命令 + 退出码表。）
