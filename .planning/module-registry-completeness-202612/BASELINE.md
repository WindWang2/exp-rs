# BASELINE — module-registry-completeness-202612

捕获时间：2026-12-28（本 track Phase 0）· worktree：`../exp-rs-module-registry-completeness-202612` · 宿主：Linux (CachyOS, kernel 6.18)

## 0. 基线更新（GOAL 捕获后 master 已前进）

- GOAL 捕获基线：`origin/master = 535b0b2ba`（2026-12-28，声明 78 个注册目标 / 108 个未登记）。
- 本 track 实际起点：`git fetch origin --prune` 后 `origin/master = dec0e3d243a055e074787a19a3b53e8682bbc58d`。
- `git log --oneline 535b0b2ba..origin/master`（19 个提交，全部来自 **#3015 的合入**及其分支内提交）：

```
dec0e3d243 Merge pull request #3015 from WindWang2/zcode/componentize-phase8-processing-shell-202612
f2ad78cd3f Merge master into componentize-phase8: .gitignore 两侧白名单均保留（吸收 #3016 门禁修复）
39af2a72d8 Merge master into componentize-phase8: .gitignore 两侧白名单均保留
d5d50aa668 docs(planning): phase8 — exit record (push + PR #3015)
ab51bd480c docs(planning): phase8 — final-commit local-gate record
0c5544ab2a docs(phase8): closing evidence
a4c523573d fix(build): phase8 — restore TU-environment parity for split sub-targets
4ec7703816 docs(planning): phase8 — D-16 wiring-drift oracle
aea8e99ff1 docs(planning): phase8 — local-gate as-is record, D-15
f7e45ce055 docs(planning): phase8 — WP D cropped-profile evidence, D-11/13/14
2decaf23b1 docs(planning): phase8 — RV-2 adversarial review + RV-3 standards review
513faf990b fix(build): phase8 RV-2 — SICNU_HAS_CLASSIFY/OBIA, SICNU_EMBED_PYTHON, gate guards
78dcc704eb docs(phase8): WP E — dev README gate row, module-map regen (13 domains), repo-layout
af54d51d97 docs(planning): phase8 — WP B evidence, RV-B1 orphan rule, D-10
8e8f63b33d refactor(build): phase8 WP C — split sicnu_geo_rs_shell (245 TU) into 11 OBJECT
100f891c98 docs(planning): phase8 — baseline audit corrections, RV-B1, WP A/B evidence
bf9679ae30 refactor(build): phase8 WP B — split sicnu_processing (260 TU) into 10 OBJECT
0ebf0fa513 test(gate): phase8 WP A — check_phase8_processing_shell.py + test_phase8_assembly
bf63488d88 chore(planning): phase8 track scaffolding
```

- 影响：注册表现声明 **99 个目标**（78 + #3015 自行登记的 21 个 Phase 8 子目标）、`excluded_targets` 仍 5 条；**未登记集合仍为 108 个**（复算见 §2，与 GOAL 基线逐项一致）。#3015 同时新增第 8 个门禁 `check_phase8_processing_shell.py`；经查（grep `tests/CMakeLists.txt`、`scripts/local-gate.sh`、`tests/components/CMakeLists.txt` 均 0 命中）它同样未被接入任何常设检查，但它不属于本 GOAL 点名的七个脚本——记入 EVIDENCE.md `OUT_OF_SCOPE`。

### 0.1 基线更新 2（#3002 合入，2026-12-29）

- #3002 于 `2026-12-29T02:28:39Z` 合入（`8251370945`，13 个提交）；本 track 在 `10:22 CST` 做收尾检查时它仍是 `OPEN`，6 分钟后合入。随后 rebase：16 个提交全部重放，唯一冲突在 `.gitignore`（两侧各追加一段 track 白名单）——两段均保留（D-002），两条 track 的 `git check-ignore` 均 exit 1。
- 合并对本 track 相关文件的改动：`cmake/modules.json`（+156/−… 以 `public_headers` 整理为主）、`tests/CMakeLists.txt`（59 行，与本 track 的改动区域不重叠）、`scripts/dev/check_includes.py`、`scripts/dev/README.md`、`docs/repo-layout.md`、`docs/architecture/module-map.md`，以及 `src/{cli,contracts,data,explain,processing,verification,verify,verify_adapters}/CMakeLists.txt`。
- 注册表层面的净变化（`dec0e3d243..8251370945`）：`targets` 集合不变（99，无增删、无改归属）；`excluded_targets` 5 → 4（`sicnu_verifier` 这条 INTERFACE 转发别名随转发层一起被删）；`depends_on`：`analysis` += `data`，`cli` += `contracts`；`verification.directory` `src/verify` → `src/verification`。
- 合并后复测（WP B 落地前）：未登记集合仍为 **108**（应用脚本漂移守卫 exit 0）；七脚本静态 7/7 exit 0（期望清单无一过期）；`sicnu_cli_*` 的链接块逐行未变（D-016 理由仍准确）；`ctest module_registry` exit 8（108 条）；**`ctest include_root_policy` exit 0**（#3002 把私有头包含清零）；`check_module_includes --build` 16 边 / 84 点位（见 §3.1）。

## 1. gh 登录态与 PR 处置判定

- `gh auth status`：已登录 `WindWang2`（exit 0，Linux 宿主无 APPDATA 问题）。
- `gh pr list --state open`（记录时点）：仅 **#3002** 开放（`zcode/arch-debt-layer2-wrappers-and-direction-202612`，100 文件）。**#3015 已合入**（merge commit `dec0e3d243`）。
- #3002 文件清单（100 文件）与本 track Write scope 的交集 = **5 个重叠文件**：

### OWNED_BY_OPEN_PR

| 文件 | 拥有者 | 本 track 处置 |
| --- | --- | --- |
| `cmake/modules.json` | #3002 | 工作包 B（登记 108 目标）**推迟**至 #3002 合入/关闭后；rebase 时以合入后主干为底只追加登记行 |
| `docs/architecture/module-map.md` | #3002 | 工作包 D 再生成**推迟**（同上） |
| `docs/repo-layout.md` | #3002 | 工作包 D Modules 节**推迟**（同上） |
| `scripts/dev/README.md` | #3002 | 「常设门禁」一节**推迟**（同上） |
| `.gitignore` | #3002 | 见 DECISIONS.md D-002：track scaffolding 三行白名单按 runbook 第 2 步照常追加（append-only，与 #3002 的白名单行无语义交叠；冲突若发生按两侧行均保留机械解决） |

- **非重叠确认**：`tests/CMakeLists.txt` **不在** #3002 的 100 文件清单中 → 工作包 C 的 CTest 注册不被阻塞；`tests/test_phase_gates.py`（新文件）、七个门禁脚本、`scripts/dev/modules.py` 均不在 → 工作包 C 主体与 A 可立即执行。
- 覆盖度检查：#3002 的 Mission（包装层删除/包含方向/operators→processing 单向化）与本 track Mission（注册表补全/门禁常设化）无重叠 → 不触发"覆盖 ≥50% 停止"条款。

## 2. 未登记目标清单（工作包 A，108 行）

复算方法：对 `dec0e3d243` 的全部 `src/**/CMakeLists.txt` 提取非 ALIAS 的 `add_library(<name> ...)`（与 `scripts/dev/narrow_targets.py` 的判定对齐：跳过 `ALIAS` 与含 `$` 的名字），剔除 `INTERFACE`（既有排除惯例）后与 `modules.json` 的 `targets` ∪ `excluded_targets` 做差。结果：**108 个未登记、全部 `OBJECT`、分布在 35 个 CMakeLists.txt**，与 GOAL 基线逐项一致；归属按"父库所在模块"判定（父库对照 Phase 各 PR 正文的拆分表）。

模块分布（按父库所在模块；勘误 D-013：首版漏计 agentbench、误列 suitability）：qgis_gui 8、operators 8、agent 8（agent 2 + autonomy 3 + agentbench 3）、verification 7（verification 4 + verify_adapters 3）、experiment 7（experiment 4 + debugger 3）、geospatial 5、data 4、help 4、science_context 4、teaching_admin 4、analysis 3、app_classify 3、app_georef 3、cli 3、contracts 3、dataset 3、experiment_studio 3、faultlab 3、grader 3、planner 3、plugins 3（framework 2 + assembly 1）、preflight 3、recipes 3、repair_planner 3、study 2、explain 2、workflow 2、app_shell 1 —— 合计 108（下表为准）。

### 2.1 无法以 `targets` 登记的库目标（WP B 预演发现，D-012/D-016；excluded 共 6 条）

| 目标 | 定义处 | 类型 | 不能登记的原因 | 处置 |
| --- | --- | --- | --- | --- |
| `sicnu_suitability_core` | `src/suitability/CMakeLists.txt:66`（`foreach` + 变量名） | OBJECT | configure 期真实（build.ninja `^build sicnu_suitability_core:` 存在）；`narrow_targets` 文本解析不可见 → 登记会触发 `modules.py check` 的 `registered target … is not a library target under src/`（RV-2 复核其唯一注册边 Sicnu::data/Sicnu::dataset 均已在 `suitability.depends_on`，configure 侧安全） | `excluded_targets` 追加（先例 `_sicnu_operators`） |
| `sicnu_suitability_criteria` | `:67-68` | OBJECT | 同上 | 同上 |
| `sicnu_suitability_adapters` | `:69-70` | OBJECT | 同上 | 同上 |
| `sicnu_cli_core` | `src/cli/CMakeLists.txt`（`_sicnu_cli_configure_subtarget`，:140-178） | OBJECT | 登记后其 `target_link_libraries` 进入 configure 期跨模块边校验：10 个模块的边未在 `cli.depends_on` 声明（scientific_state、help、dataset、geospatial、display、task_center、jobs、workflow、workflow_runtime + 条件 qgis_gui）→ 33 条未声明边 → configure FATAL_ERROR（RV-2 P0，主代理直读 CMakeLists 复核确认）；修 `depends_on` 被本 GOAL Write scope 禁止 | `excluded_targets` 追加；depends_on 修正（+10 模块，全部 ≤L4 层合法）移交模块图修复 track（BASELINE §5 V-5） |
| `sicnu_cli_commands` | 同上 | OBJECT | 同上 | 同上 |
| `sicnu_cli_io` | 同上 | OBJECT | 同上 | 同上 |

**WP B 修订后形状**（D-016；已落地，提交 `cmake/modules.json` +156/−27，27 行"删除"全部为原行加尾逗号）：105 个目标登记进 27 个模块的 `targets` + 6 条 `excluded_targets`（主干原有 4 条 + 新增 6 条 = 10 条）；§2 表中 108 行的归属判定不变（cli 三兄弟的"所属模块 = cli"仍记录在表，只是以排除条目落地）。其余 105 个全部可登记（RV-2 独立模拟：105 目标的 268 条跨模块边全部已声明，50 个子目标无注册目标链接）。

完备性证据：`grep -rn 'add_library(\${' src --include=CMakeLists.txt` 仅 suitability 一处；configure 期覆盖校验（STATIC/SHARED/MODULE/INTERFACE）当前绿 ⇒ 不存在其他"解析器不可见的非 OBJECT 库目标"；`ninja -t targets` 对账（src 域内未对账目标 = 108 子目标 + 3 suitability + custom/工具目标如 `header_probe_*`、`sicnu_i18n`、`update_translations`；tests/ 内的 `broken_plugin` 等夹具在 src 域外）。

| 目标 | 文件 | 类型 | 源目录 | 父库 | 所属模块 | Phase | 引入 PR |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `rs_analysis_classification` | `src/analysis/classification/CMakeLists.txt` | OBJECT | `src/analysis/classification` | `qgis_analysis` | `analysis` | 2 | #2995 |
| `rs_analysis_georef` | `src/analysis/CMakeLists.txt` | OBJECT | `src/analysis` | `qgis_analysis` | `analysis` | 2 | #2995 |
| `rs_analysis_segmentation` | `src/analysis/segmentation/CMakeLists.txt` | OBJECT | `src/analysis/segmentation` | `qgis_analysis` | `analysis` | 2 | #2995 |
| `rs_classify_roi_tools` | `src/app/classification/CMakeLists.txt` | OBJECT | `src/app/classification` | `qgis_app_classify` | `app_classify` | 6 | #3000 |
| `rs_classify_ui` | `src/app/classification/CMakeLists.txt` | OBJECT | `src/app/classification` | `qgis_app_classify` | `app_classify` | 6 | #3000 |
| `rs_classify_workflow` | `src/app/classification/CMakeLists.txt` | OBJECT | `src/app/classification` | `qgis_app_classify` | `app_classify` | 6 | #3000 |
| `rs_data_raster_providers` | `src/data/CMakeLists.txt` | OBJECT | `src/data` | `sicnu_data` | `data` | 2 | #2995 |
| `rs_data_vector_remote_providers` | `src/data/CMakeLists.txt` | OBJECT | `src/data` | `sicnu_data` | `data` | 2 | #2995 |
| `rs_georef_canvas_tools` | `src/app/georeferencer/CMakeLists.txt` | OBJECT | `src/app/georeferencer` | `qgis_app_georef` | `app_georef` | 6 | #3000 |
| `rs_georef_core` | `src/app/georeferencer/CMakeLists.txt` | OBJECT | `src/app/georeferencer` | `qgis_app_georef` | `app_georef` | 6 | #3000 |
| `rs_georef_ui` | `src/app/georeferencer/CMakeLists.txt` | OBJECT | `src/app/georeferencer` | `qgis_app_georef` | `app_georef` | 6 | #3000 |
| `rs_geospatial_cloud_fabric` | `src/geospatial/CMakeLists.txt` | OBJECT | `src/geospatial` | `sicnu_geospatial` | `geospatial` | 6 | #3000 |
| `rs_geospatial_foundation` | `src/geospatial/CMakeLists.txt` | OBJECT | `src/geospatial` | `sicnu_geospatial` | `geospatial` | 6 | #3000 |
| `rs_geospatial_multidim_doctor` | `src/geospatial/CMakeLists.txt` | OBJECT | `src/geospatial` | `sicnu_geospatial` | `geospatial` | 6 | #3000 |
| `rs_geospatial_raster_io` | `src/geospatial/CMakeLists.txt` | OBJECT | `src/geospatial` | `sicnu_geospatial` | `geospatial` | 6 | #3000 |
| `rs_geospatial_vector_io` | `src/geospatial/CMakeLists.txt` | OBJECT | `src/geospatial` | `sicnu_geospatial` | `geospatial` | 6 | #3000 |
| `rs_gui_attributetable_forms` | `src/gui/CMakeLists.txt` | OBJECT | `src/gui` | `qgis_gui` | `qgis_gui` | 7 | #3001 |
| `rs_gui_canvas_maptools` | `src/gui/CMakeLists.txt` | OBJECT | `src/gui` | `qgis_gui` | `qgis_gui` | 7 | #3001 |
| `rs_gui_core_widgets` | `src/gui/CMakeLists.txt` | OBJECT | `src/gui` | `qgis_gui` | `qgis_gui` | 7 | #3001 |
| `rs_gui_layertree_browser` | `src/gui/CMakeLists.txt` | OBJECT | `src/gui` | `qgis_gui` | `qgis_gui` | 7 | #3001 |
| `rs_gui_layout_elevation` | `src/gui/CMakeLists.txt` | OBJECT | `src/gui` | `qgis_gui` | `qgis_gui` | 7 | #3001 |
| `rs_gui_processing_modeler` | `src/gui/CMakeLists.txt` | OBJECT | `src/gui` | `qgis_gui` | `qgis_gui` | 7 | #3001 |
| `rs_gui_raster_vector_dialogs` | `src/gui/CMakeLists.txt` | OBJECT | `src/gui` | `qgis_gui` | `qgis_gui` | 7 | #3001 |
| `rs_gui_symbology_styling` | `src/gui/CMakeLists.txt` | OBJECT | `src/gui` | `qgis_gui` | `qgis_gui` | 7 | #3001 |
| `rs_operators_classification` | `src/operators/CMakeLists.txt` | OBJECT | `src/operators` | `sicnu_operators` | `operators` | 6 | #3000 |
| `rs_operators_framework` | `src/operators/CMakeLists.txt` | OBJECT | `src/operators` | `sicnu_operators` | `operators` | 6 | #3000 |
| `rs_operators_io_gdal` | `src/operators/CMakeLists.txt` | OBJECT | `src/operators` | `sicnu_operators` | `operators` | 6 | #3000 |
| `rs_operators_model_runtime` | `src/operators/CMakeLists.txt` | OBJECT | `src/operators` | `sicnu_operators` | `operators` | 6 | #3000 |
| `rs_operators_preprocess` | `src/operators/CMakeLists.txt` | OBJECT | `src/operators` | `sicnu_operators` | `operators` | 6 | #3000 |
| `rs_operators_sar` | `src/operators/CMakeLists.txt` | OBJECT | `src/operators` | `sicnu_operators` | `operators` | 6 | #3000 |
| `rs_operators_spectral_spatial` | `src/operators/CMakeLists.txt` | OBJECT | `src/operators` | `sicnu_operators` | `operators` | 6 | #3000 |
| `rs_operators_temporal_change` | `src/operators/CMakeLists.txt` | OBJECT | `src/operators` | `sicnu_operators` | `operators` | 6 | #3000 |
| `sicnu_agent_core` | `src/agent/CMakeLists.txt` | OBJECT | `src/agent` | `sicnu_agent` | `agent` | 2 | #2995 |
| `sicnu_agent_ui` | `src/agent/CMakeLists.txt` | OBJECT | `src/agent` | `sicnu_agent` | `agent` | 2 | #2995 |
| `sicnu_agentbench_eval` | `src/agentbench/CMakeLists.txt` | OBJECT | `src/agentbench` | `sicnu_agentbench` | `agent` | 5 | #2999 |
| `sicnu_agentbench_reporting` | `src/agentbench/CMakeLists.txt` | OBJECT | `src/agentbench` | `sicnu_agentbench` | `agent` | 5 | #2999 |
| `sicnu_agentbench_schema` | `src/agentbench/CMakeLists.txt` | OBJECT | `src/agentbench` | `sicnu_agentbench` | `agent` | 5 | #2999 |
| `sicnu_app_component_bootstrap` | `src/app/CMakeLists.txt` | OBJECT | `src/app` | `sicnu_geo_rs_shell` | `app_shell` | 6 | #3000 独立OBJECT |
| `sicnu_autonomy_engine` | `src/agent/autonomy/CMakeLists.txt` | OBJECT | `src/agent/autonomy` | `sicnu_autonomy` | `agent` | 5 | #2999 |
| `sicnu_autonomy_model` | `src/agent/autonomy/CMakeLists.txt` | OBJECT | `src/agent/autonomy` | `sicnu_autonomy` | `agent` | 5 | #2999 |
| `sicnu_autonomy_observability` | `src/agent/autonomy/CMakeLists.txt` | OBJECT | `src/agent/autonomy` | `sicnu_autonomy` | `agent` | 5 | #2999 |
| `sicnu_cli_commands` | `src/cli/CMakeLists.txt` | OBJECT | `src/cli` | `sicnu_geo_rs_cli (executable)` | `cli` | 7 | #3001 |
| `sicnu_cli_core` | `src/cli/CMakeLists.txt` | OBJECT | `src/cli` | `sicnu_geo_rs_cli (executable)` | `cli` | 7 | #3001 |
| `sicnu_cli_io` | `src/cli/CMakeLists.txt` | OBJECT | `src/cli` | `sicnu_geo_rs_cli (executable)` | `cli` | 7 | #3001 |
| `sicnu_contracts_analysis` | `src/contracts/CMakeLists.txt` | OBJECT | `src/contracts` | `sicnu_contracts` | `contracts` | 5 | #2999 |
| `sicnu_contracts_graph` | `src/contracts/CMakeLists.txt` | OBJECT | `src/contracts` | `sicnu_contracts` | `contracts` | 5 | #2999 |
| `sicnu_contracts_scanners` | `src/contracts/CMakeLists.txt` | OBJECT | `src/contracts` | `sicnu_contracts` | `contracts` | 5 | #2999 |
| `sicnu_data_core` | `src/data/CMakeLists.txt` | OBJECT | `src/data` | `sicnu_data` | `data` | 2 | #2995 |
| `sicnu_data_governance` | `src/data/CMakeLists.txt` | OBJECT | `src/data` | `sicnu_data` | `data` | 2 | #2995 |
| `sicnu_dataset_core` | `src/dataset/CMakeLists.txt` | OBJECT | `src/dataset` | `sicnu_dataset` | `dataset` | 3 | #2997 |
| `sicnu_dataset_qa` | `src/dataset/CMakeLists.txt` | OBJECT | `src/dataset` | `sicnu_dataset` | `dataset` | 3 | #2997 |
| `sicnu_dataset_store` | `src/dataset/CMakeLists.txt` | OBJECT | `src/dataset` | `sicnu_dataset` | `dataset` | 3 | #2997 |
| `sicnu_domain_assembly` | `src/plugins/assembly/CMakeLists.txt` | OBJECT | `src/plugins/assembly` | `sicnu_plugins_framework` | `plugins` | 3 | #2997 独立OBJECT |
| `sicnu_exp_debugger_analysis` | `src/experiment/debugger/CMakeLists.txt` | OBJECT | `src/experiment/debugger` | `sicnu_experiment_debugger` | `experiment` | 7 | #3001 |
| `sicnu_exp_debugger_projections` | `src/experiment/debugger/CMakeLists.txt` | OBJECT | `src/experiment/debugger` | `sicnu_experiment_debugger` | `experiment` | 7 | #3001 |
| `sicnu_exp_debugger_snapshots` | `src/experiment/debugger/CMakeLists.txt` | OBJECT | `src/experiment/debugger` | `sicnu_experiment_debugger` | `experiment` | 7 | #3001 |
| `sicnu_experiment_benchmark` | `src/experiment/CMakeLists.txt` | OBJECT | `src/experiment` | `sicnu_experiment` | `experiment` | 4 | #2998 |
| `sicnu_experiment_core` | `src/experiment/CMakeLists.txt` | OBJECT | `src/experiment` | `sicnu_experiment` | `experiment` | 4 | #2998 |
| `sicnu_experiment_replay` | `src/experiment/CMakeLists.txt` | OBJECT | `src/experiment` | `sicnu_experiment` | `experiment` | 4 | #2998 |
| `sicnu_experiment_store` | `src/experiment/CMakeLists.txt` | OBJECT | `src/experiment` | `sicnu_experiment` | `experiment` | 4 | #2998 |
| `sicnu_experiment_studio_core` | `src/experiment_studio/CMakeLists.txt` | OBJECT | `src/experiment_studio` | `sicnu_experiment_studio` | `experiment_studio` | 4 | #2998 |
| `sicnu_experiment_studio_projections` | `src/experiment_studio/CMakeLists.txt` | OBJECT | `src/experiment_studio` | `sicnu_experiment_studio` | `experiment_studio` | 4 | #2998 |
| `sicnu_experiment_studio_session` | `src/experiment_studio/CMakeLists.txt` | OBJECT | `src/experiment_studio` | `sicnu_experiment_studio` | `experiment_studio` | 4 | #2998 |
| `sicnu_explain_core` | `src/explain/CMakeLists.txt` | OBJECT | `src/explain` | `sicnu_explain` | `explain` | 7 | #3001 |
| `sicnu_explain_render` | `src/explain/CMakeLists.txt` | OBJECT | `src/explain` | `sicnu_explain` | `explain` | 7 | #3001 |
| `sicnu_faultlab_core` | `src/faultlab/CMakeLists.txt` | OBJECT | `src/faultlab` | `sicnu_faultlab` | `faultlab` | 4 | #2998 |
| `sicnu_faultlab_runner` | `src/faultlab/CMakeLists.txt` | OBJECT | `src/faultlab` | `sicnu_faultlab` | `faultlab` | 4 | #2998 |
| `sicnu_faultlab_transforms` | `src/faultlab/CMakeLists.txt` | OBJECT | `src/faultlab` | `sicnu_faultlab` | `faultlab` | 4 | #2998 |
| `sicnu_grader_engine` | `src/grader/CMakeLists.txt` | OBJECT | `src/grader` | `sicnu_grader` | `grader` | 5 | #2999 |
| `sicnu_grader_io` | `src/grader/CMakeLists.txt` | OBJECT | `src/grader` | `sicnu_grader` | `grader` | 5 | #2999 |
| `sicnu_grader_model` | `src/grader/CMakeLists.txt` | OBJECT | `src/grader` | `sicnu_grader` | `grader` | 5 | #2999 |
| `sicnu_help_core` | `src/help/CMakeLists.txt` | OBJECT | `src/help` | `sicnu_help` | `help` | 4 | #2998 |
| `sicnu_help_diagnostics` | `src/help/CMakeLists.txt` | OBJECT | `src/help` | `sicnu_help` | `help` | 4 | #2998 |
| `sicnu_help_presenters` | `src/help/CMakeLists.txt` | OBJECT | `src/help` | `sicnu_help` | `help` | 4 | #2998 |
| `sicnu_help_providers` | `src/help/CMakeLists.txt` | OBJECT | `src/help` | `sicnu_help` | `help` | 4 | #2998 |
| `sicnu_planner_engine` | `src/planner/CMakeLists.txt` | OBJECT | `src/planner` | `sicnu_planner` | `planner` | 5 | #2999 |
| `sicnu_planner_model` | `src/planner/CMakeLists.txt` | OBJECT | `src/planner` | `sicnu_planner` | `planner` | 5 | #2999 |
| `sicnu_planner_projections` | `src/planner/CMakeLists.txt` | OBJECT | `src/planner` | `sicnu_planner` | `planner` | 5 | #2999 |
| `sicnu_plugins_framework_core` | `src/plugins/framework/CMakeLists.txt` | OBJECT | `src/plugins/framework` | `sicnu_plugins_framework` | `plugins` | 3 | #2997 |
| `sicnu_plugins_framework_ui` | `src/plugins/framework/CMakeLists.txt` | OBJECT | `src/plugins/framework` | `sicnu_plugins_framework` | `plugins` | 3 | #2997 |
| `sicnu_preflight_engine` | `src/preflight/CMakeLists.txt` | OBJECT | `src/preflight` | `sicnu_preflight` | `preflight` | 5 | #2999 |
| `sicnu_preflight_model` | `src/preflight/CMakeLists.txt` | OBJECT | `src/preflight` | `sicnu_preflight` | `preflight` | 5 | #2999 |
| `sicnu_preflight_rules` | `src/preflight/CMakeLists.txt` | OBJECT | `src/preflight` | `sicnu_preflight` | `preflight` | 5 | #2999 |
| `sicnu_recipes_compiler` | `src/recipes/CMakeLists.txt` | OBJECT | `src/recipes` | `sicnu_recipes` | `recipes` | 5 | #2999 |
| `sicnu_recipes_model` | `src/recipes/CMakeLists.txt` | OBJECT | `src/recipes` | `sicnu_recipes` | `recipes` | 5 | #2999 |
| `sicnu_recipes_registry` | `src/recipes/CMakeLists.txt` | OBJECT | `src/recipes` | `sicnu_recipes` | `recipes` | 5 | #2999 |
| `sicnu_repair_planner_engine` | `src/repair_planner/CMakeLists.txt` | OBJECT | `src/repair_planner` | `sicnu_repair_planner` | `repair_planner` | 5 | #2999 |
| `sicnu_repair_planner_model` | `src/repair_planner/CMakeLists.txt` | OBJECT | `src/repair_planner` | `sicnu_repair_planner` | `repair_planner` | 5 | #2999 |
| `sicnu_repair_planner_projections` | `src/repair_planner/CMakeLists.txt` | OBJECT | `src/repair_planner` | `sicnu_repair_planner` | `repair_planner` | 5 | #2999 |
| `sicnu_science_context_assets` | `src/science_context/CMakeLists.txt` | OBJECT | `src/science_context` | `sicnu_science_context` | `science_context` | 4 | #2998 |
| `sicnu_science_context_core` | `src/science_context/CMakeLists.txt` | OBJECT | `src/science_context` | `sicnu_science_context` | `science_context` | 4 | #2998 |
| `sicnu_science_context_projections` | `src/science_context/CMakeLists.txt` | OBJECT | `src/science_context` | `sicnu_science_context` | `science_context` | 4 | #2998 |
| `sicnu_science_context_routing` | `src/science_context/CMakeLists.txt` | OBJECT | `src/science_context` | `sicnu_science_context` | `science_context` | 4 | #2998 |
| `sicnu_study_core` | `src/study/CMakeLists.txt` | OBJECT | `src/study` | `sicnu_study` | `study` | 7 | #3001 |
| `sicnu_study_export` | `src/study/CMakeLists.txt` | OBJECT | `src/study` | `sicnu_study` | `study` | 7 | #3001 |
| `sicnu_teaching_admin_adapters` | `src/teaching_admin/CMakeLists.txt` | OBJECT | `src/teaching_admin` | `sicnu_teaching_admin` | `teaching_admin` | 5 | #2999 |
| `sicnu_teaching_admin_assessment` | `src/teaching_admin/CMakeLists.txt` | OBJECT | `src/teaching_admin` | `sicnu_teaching_admin` | `teaching_admin` | 5 | #2999 |
| `sicnu_teaching_admin_authoring` | `src/teaching_admin/CMakeLists.txt` | OBJECT | `src/teaching_admin` | `sicnu_teaching_admin` | `teaching_admin` | 5 | #2999 |
| `sicnu_teaching_admin_rubric_packs` | `src/teaching_admin/CMakeLists.txt` | OBJECT | `src/teaching_admin` | `sicnu_teaching_admin` | `teaching_admin` | 5 | #2999 |
| `sicnu_verification_checks` | `src/verification/CMakeLists.txt` | OBJECT | `src/verification` | `sicnu_verification` | `verification` | 4 | #2998 |
| `sicnu_verification_core` | `src/verification/CMakeLists.txt` | OBJECT | `src/verification` | `sicnu_verification` | `verification` | 4 | #2998 |
| `sicnu_verification_legacy_engine` | `src/verification/CMakeLists.txt` | OBJECT | `src/verification` | `sicnu_verification` | `verification` | 4 | #2998 |
| `sicnu_verification_packs` | `src/verification/CMakeLists.txt` | OBJECT | `src/verification` | `sicnu_verification` | `verification` | 4 | #2998 |
| `sicnu_verify_adapters_gdal_probe` | `src/verify_adapters/CMakeLists.txt` | OBJECT | `src/verify_adapters` | `sicnu_verify_adapters_gdal` | `verification` | 7 | #3001 |
| `sicnu_verify_adapters_io` | `src/verify_adapters/CMakeLists.txt` | OBJECT | `src/verify_adapters` | `sicnu_verify_adapters` | `verification` | 7 | #3001 |
| `sicnu_verify_adapters_views` | `src/verify_adapters/CMakeLists.txt` | OBJECT | `src/verify_adapters` | `sicnu_verify_adapters` | `verification` | 7 | #3001 |
| `sicnu_workflow_core_obj` | `src/workflow/CMakeLists.txt` | OBJECT | `src/workflow` | `sicnu_workflow` | `workflow` | 3 | #2997 |
| `sicnu_workflow_ir2_obj` | `src/workflow/CMakeLists.txt` | OBJECT | `src/workflow` | `sicnu_workflow` | `workflow` | 3 | #2997 |
归属依据（每行：源目录对照模块 `directory`；同一父库拆出的子目标归入父库所在模块）已在表中给出父库列。跨多模块目录的特例：`sicnu_app_component_bootstrap`（源目录 `src/app` 为多模块目录）按父库 `sicnu_geo_rs_shell` 归入 `app_shell`；`sicnu_cli_*` 的父 `sicnu_geo_rs_cli` 是可执行目标（非库，不在注册表范围），按源目录 `src/cli` 归入 `cli`。详见 DECISIONS.md。

## 3. 阶段门禁基线运行（工作包 C 输入）

`python3 scripts/dev/<script>.py`（静态形式）与 `--build .build/linux-dev` 形式（configure 之后）：

| 脚本 | 静态 exit | `--build` exit | 输出头几行（静态） | 备注 |
| --- | --- | --- | --- | --- |
| `check_phase3_assembly.py` | 0 | 0 | `Phase 3 assembly gate PASS: 74 TUs verified across 11 OBJECT sub-targets (0 duplicates, 0 GUI leaks in headless targets, 0 SQLite leaks in dataset core/qa)` | 两形式均绿 |
| `check_phase4_domains.py` | 0 | 0 | `PHASE 4 DOMAIN GATE: PASS (6 libraries, 22 OBJECT sub-targets, 106 TUs, 0 duplicates)` | `--build` 追加 `build graph verified` |
| `check_phase5_domains.py` | 0 | 0 | `Phase 5 domain split gate: PASS (libraries=9, subtargets=28, tus=86, duplicates=0)` | 两形式均绿 |
| `check_phase6_heavy_domains.py` | 0 | 0 | `Phase 6 gate PASSED: 4 heavyweight libs / 19 OBJECT sub-targets / 301 TUs + 10 domain_* targets + sicnu_app_component_bootstrap` | 两形式均绿 |
| `check_phase7_display_cli.py` | 0 | 0 | `PASS: Phase 7 gate verified (8 rs_gui_* + 13 core/cli = 21 OBJECT sub-targets, 11 domain_* targets)` | 两形式均绿 |
| `check_domain_targets.py` | 0 | （无 `--build` 参数） | `PASS: 100% source coverage, 0 duplicates, 0 GUI/app leaks in sicnu_agent_core, 9 domain_* targets registered.` | **缺陷：`--repo` 默认值为 `.`（cwd 依赖）**，见工作包 C |
| `check_module_includes.py` | 0 | **1** | 静态：`Upward cross-layer #include leaks: 0` + `Header SCC cycles: 0`；`--build`：**17 条向上跨层泄漏边（约 86 点位）+ Header SCC 1 个（24 模块）+ 重复编译 1 项** | 见 §5 主干真实违规 |

完整输出存档：关键摘录粘入 EVIDENCE.md。

### `check_module_includes.py --build` 的 17 条向上泄漏边（**登记前的测量，已被 §3.1 取代**；保留作对照）

```
task_center (L3) -> workflow_runtime (L4): 15 sites
operators_core (L0) -> processing (L2): 10 sites
experiment (L3) -> workflow_runtime (L4): 9 sites
agent (L4) -> app_shell (L5): 8 sites
operators_core (L0) -> runtime (L1): 8 sites
app_help (L3) -> app_shell (L5): 6 sites   ← #2993 Phase 0 收尾时已知（剩余 6 处工作台绑定）
cli (L4) -> app_shell (L5): 6 sites
operators_core (L0) -> data (L1): 4 sites
explain (L3) -> workflow_runtime (L4): 3 sites
processing (L2) -> app_shell (L5): 3 sites
teaching (L4) -> app_shell (L5): 3 sites
operators_core (L0) -> analysis (L2): 2 sites
plugins (L4) -> app_shell (L5): 2 sites
experiment_studio (L4) -> app_shell (L5): 1 sites
processing (L2) -> explain (L3): 1 sites
processing (L2) -> task_center (L3): 1 sites   ← #2993 已知（task_resource_budget2.h）
workflow_runtime (L4) -> app_shell (L5): 1 sites
```

判定：**主干真实违规**（脚本按设计工作，违规来自 Phase 2–8 拆分把 TU 迁移到不同模块的目标后无人复检——正是"门禁未常设"的代价实例）。静态形式报 0 是**脚本归属算法的弱近似**（无 compile_commands 时只映射单模块目录，多模块目录如 `src/app`、`src/processing`、`src/workflow` 的文件全部跳过），不是本期要修的缺陷；常设检查采用 `--build` 形式（干净检出上由 CTest 传入 `${CMAKE_BINARY_DIR}`，configure 后即存在 `compile_commands.json`）。

### 3.1 登记完成后的复测（WP B 落地后，2026-12-29）

上面 §3 的 17 条边是在 **108 个子目标尚未登记** 的注册表上测得的：`check_module_includes.py` 对每个头文件的首选归属路径是"编译其伴生 TU 的目标 → 该目标的模块"；子目标未登记时这条路径走不通，脚本退回目录投票，把大量头文件归到了错误的模块。WP B 登记完成后用同一构建树复测：

| 指标 | 合并后主干（登记前） | 登记后 |
| --- | --- | --- |
| 向上跨层泄漏边 | 16 条 / 84 点位 | **2 条 / 7 点位** |
| Header SCC（>1 模块） | 1 个（20 模块） | 2 个（5、2 模块） |
| 重复编译的已登记源文件 | `platform/digest.cpp` × 2 目标 | **`platform/digest.cpp` × 9 目标** |

逐例验证（`compile_commands.json`，谁的 `CMakeFiles/<target>.dir` 编译该伴生 TU）：

- `agent/autonomy/autonomy_holder.h` ← `sicnu_autonomy_engine` → 模块 `agent`（L4）。登记前该目标未登记，头文件被目录投票归到别处，于是凭空出现 "agent (L4) → app_shell (L5)" 等 8 条"边"。
- `workflow/workflow_definition.h` ← `sicnu_workflow_core_obj` → 模块 `workflow`（L3）。`task_center`（L3）引用它是同层，不是泄漏；登记前被归到 `workflow_runtime`（L4）才算成向上边（15 点位）。
- `processing/framework/task_resource_budget.h` ← `sicnu_task_center` → 模块 `task_center`（L3）；被 `rs_processing_framework`（processing，L2）包含——**真实**向上泄漏，#2993 披露的遗留项。

剩下的 2 条边与 `digest.cpp` 的 9 个消费者，与 #2993（Phase 0）正文报告的收尾状态（"2 边（7 点位）"、"`platform/digest.cpp` … 剩余 8 个消费库"）逐项一致。结论：§3 的 17/16 条边里只有这 2 条是真实违规；其余是注册表不完整时的测量假象。§5 的 V-1/V-2/V-4 已据此改写。

## 4. CTest 基线

在 `.build/linux-dev` 内，`QT_QPA_PLATFORM=offscreen ctest -R <name> -j1`：

```
ctest -R '^module_registry$' -j1      → exit 8, Failed (2.18 s)
  0% tests passed, 1 tests failed out of 1   [LABELS FAST]
  失败内容：modules.py check --build-dir <build> --json → 108 个 "library target ... is not in any module"

ctest -R '^include_root_policy$' -j1  → exit 8, Failed (7.54 s)
  0% tests passed, 1 tests failed out of 1   [LABELS SLOW]
  失败内容：290 处跨模块私有头包含 + 25 个 unowned 头（RV-1 复测勘误 D-017：GOAL 沿用的 285 来自 #3015 正文未复测；→ #3002 范围）
```

注：`check_phase8_processing_shell.py`（#3015 新增）经查同样未注册进 `tests/CMakeLists.txt`（grep 0 次）。它不属于本 GOAL 点名的七个脚本；本 track 的驱动只覆盖 GOAL 点名的七个，phase8 门禁的常设化留给其归属 track（记入 EVIDENCE.md OUT_OF_SCOPE）。

## 5. 主干真实违规登记表（本 track 不修产品代码，保持红并移交）

| # | 违规 | 证据 | 归属 |
| --- | --- | --- | --- |
| V-1 | `check_module_includes --build`：**2 条**向上跨层泄漏边 / 7 点位——`app_help (L3) → app_shell (L5)` 6 处、`processing (L2) → task_center (L3)` 1 处（均为 #2993 披露的遗留） | 本文件 §3.1；`python3 scripts/dev/check_module_includes.py --build .build/linux-dev` → exit 1。〔首版记为 17 条 / 约 86 点位，系子目标未登记时的测量假象，见 §3.1〕 | 包含方向 track（#3002 之后） |
| V-2 | `platform/digest.cpp` 被 **9 个**已登记目标重复编译：`sicnu_platform` + `rs_processing_framework` + `sicnu_{faultlab_core,grader_model,planner_model,preflight_engine,repair_planner_model,science_context_core,verification_core}` | 同上输出 `Duplicate-compiled registered src/ files: 1`。〔首版记为 2 个目标：另外 7 个消费者是当时未登记的 OBJECT 子目标，被脚本的已登记过滤掉了〕 | #2993 顺延项 3（为 7 个消费库补 `platform` 依赖后改链接 `Sicnu::Platform`）；#3015 披露 3 同项 |
| V-3 | ~~`include_root_policy`：290 处跨模块私有头包含~~ **已由 #3002 解决** | 合并后 `ctest -R '^include_root_policy$'` exit 0；`cross_module_private_includes=0` | — |
| V-4 | Header SCC 2 个（5、2 模块） | 本文件 §3.1（登记后复测；#3002 的单向化使 SCC 由 24 → 20 → 登记后 5+2） | 包含方向 track（脚本退出码不含 SCC 项，仅报告） |
| V-5 | `sicnu_cli_{core,commands,io}` 的链接集引用 10 个未在 `cli.depends_on` 声明的模块（33 条未声明边，含条件 qgis_gui）——登记即 configure FATAL | RV-2 P0 + 主代理直读 `src/cli/CMakeLists.txt:140-178` 复核；模拟详情见 REVIEW_LOG RV-2 | 模块图修复 track（`cli.depends_on` += 10 模块，全部 ≤L4 层合法、无环；本 GOAL Write scope 禁止改 depends_on） |

## 6. 资源与环境

- configure：`cmake --preset linux-dev` → exit 0（后台运行，日志 `/tmp/configure_p0.log`，11041 行；`SicnuModules: 51 modules, 683 cross-module link edges validated`）；configure 输出中 `is not registered in cmake/modules.json` 出现 **0 次**——configure 期校验的类型过滤不含 `OBJECT_LIBRARY`（`cmake/SicnuModules.cmake:165-168` 只匹配 `STATIC|SHARED|MODULE|INTERFACE`）；`module_registry` 的红完全来自 `modules.py check` 的文本解析路径，后者把 OBJECT 归为 library kind。GOAL Autonomy default #2 中"modules.py check 不把 OBJECT 算作 library target"的前提**不成立**，已实测否定——见 DECISIONS.md D-003。
- 本 track 无完整构建需求（`--build` 形式脚本只读 `build.ninja` / `compile_commands.json`，configure 后即可运行；`check_phase3/4/5/6/7 --build` 在本机构建树上全部 exit 0 佐证）。
