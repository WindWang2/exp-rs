# PLAN — module-registry-completeness-202612

起点：`origin/master = dec0e3d243`（#3015 已合入，#3002 开放）。执行顺序按 GOAL 的 budget 表，但按 Phase 0 处置判定调整依赖：

## 已完成的调整

1. **处置判定**（BASELINE §1）：#3015 合入 → 基线=dec0e3d243；#3002 开放 → 5 个重叠文件推迟（`cmake/modules.json`、`docs/architecture/module-map.md`、`docs/repo-layout.md`、`scripts/dev/README.md`、`.gitignore`（例外见 D-002））。`tests/CMakeLists.txt` 不在 #3002 清单 → CTest 注册不被阻塞。

## 执行序

| 步 | 内容 | 依赖 | 状态 |
| --- | --- | --- | --- |
| S0 | Phase 0 基线审计 + GOAL/BASELINE 落盘 + `.gitignore` 白名单 + 首次 commit | — | done |
| S1 | WP A：108 行归属表（BASELINE §2；特例记 DECISIONS D-005） | — | done |
| S2 | WP C-1：脚本缺陷修正（七脚本逐一审查；唯一缺陷 = `check_domain_targets.py --repo` 默认 `"."`，已修并附复现） | — | done |
| S3 | WP C-2：`tests/test_phase_gates.py`（静态 + `--build` 双行汇总表；`--only`；退出码透传不吞失败；RV-2 后补 artifact 预检） | S2 | done |
| S4 | WP C-3：CTest `phase_gates` 注册（`tests/CMakeLists.txt`：add_test + TIMEOUT 300 + LABELS SLOW + sicnu_set_test_env，`--build ${CMAKE_BINARY_DIR}`） | S3 | done |
| S5 | commit + rebase + 轮询 #3002（`git fetch && gh pr view 3002 --json state`，仅 PR 状态） | S4 | done —— #3002 全程 OPEN（40 轮 / 约 2 小时监视器超时） |
| S6 | WP B：`cmake/modules.json` 追加 105 行登记 + 6 条 excluded（#3002 合入后；configure + ctest module_registry 验证；附录 A 脚本一键应用） | #3002 合入 | done（`277ff64b31`） |
| S7 | WP D：module-map 再生成、repo-layout Modules 节、README「常设门禁」节（#3002 合入后；附录 B 为两份文本草稿） | S6 | done（`72684c16ef`） |
| S8 | Phase 5：`bash scripts/local-gate.sh --fast`（translations 实测 PASS，`--skip` 预案未启用） | S4 (S7) | done（WP B 落地后需再跑一次 → 收尾时执行，见 EVIDENCE） |
| S9 | Phase 6：3 只读子代理交叉复核 → REVIEW_LOG.md | S8 | done |
| S10 | Phase 7：修复 + 存在性断言 + rebase + push + PR | S9 | done —— 内联复核见 REVIEW_LOG RV-4；最终门禁与断言见 EVIDENCE F-10…F-16；随后走 runbook 第 6–7 步 |

## WP B 的登记操作预案（#3002 合入后；D-016 修订版）

- 对 BASELINE §2 表逐行：**105 个**目标名追加到其所属模块的 `targets` 数组（JSON 文本编辑，保持字段顺序与缩进风格；模块划分 / `depends_on` / `layers` 不动）；**6 条** `excluded_targets` 追加（`sicnu_suitability_{core,criteria,adapters}` = foreach 变量名/解析器不可见；`sicnu_cli_{core,commands,io}` = 33 条未声明边，见 D-016/V-5）。预演产物 `/tmp/modules_wpB.json`（owner=204 / excluded=11 / validate_manifest clean）。
- 验证链：`python3 scripts/dev/modules.py check --no-text-links`（预期 0 problems）→ `cmake --preset linux-dev`（预期 exit 0；RV-2 已模拟 105 目标的 268 条跨模块边全部已声明；若仍出现 `undeclared link edge`，按 D-005/D-016 复核归属而不是改 depends_on）→ `ctest -R '^module_registry$' -j1`（预期 Passed）→ `ctest -R '^phase_gates$' -j1`（预期唯一红行 = 已登记的 module_includes 真实违规）。
- `modules.py graph --format markdown > docs/architecture/module-map.md` 再生成 + `docs/repo-layout.md` Modules 节 + `scripts/dev/README.md`「常设门禁」节。

## 风险与预案

| 风险 | 预案 |
| --- | --- |
| #3002 长期不合入 | D-011：非重叠部分照常出 PR，PR_BODY 顶部声明未完成项与阻塞 |
| 注册后 configure 报 `undeclared link edge` | RV-2 已预先模拟全部 105 个目标的边集（268 条全部已声明；cli 三兄弟的 33 条未声明边已按 D-016 走排除）；若仍出现，按 D-005 复核归属；属既有边浮出的记 BASELINE §5 并保持红，不在本 track 改 depends_on |
| `modules.py check` 的 `extra` 检查（registered-but-not-library）误报 | 108 个均为真实 `add_library` 目标，narrow_targets 能看见；若 `$<...>` 形式的条件目标出现则排除在登记外并记录 |
| rebase 冲突（公共文件） | 加载 `.agents/skills/resolving-merge-conflicts/SKILL.md`；`cmake/modules.json` 冲突以合入后主干为底只追加登记行（Autonomy default #2 末条） |

## 续跑步骤（#3002 合入或关闭后，在同一 worktree 内）

0. `git fetch origin --prune && git rebase origin/master`；`gh pr list --state open --limit 50 --json number,files` 复核**没有新的开放 PR 占用** `cmake/modules.json` / `docs/architecture/module-map.md` / `docs/repo-layout.md` / `scripts/dev/README.md`（有则继续等待，规则同 BASELINE §1）。
1. 附录 A 保存为 `wpB_apply.py`，在 worktree 根先干跑、后 `--write`。脚本以**当前树**重算未登记集合：若与方案不一致（rebase 后注册表发生过漂移）会以 exit 2 中止——此时先重做 BASELINE §2 的归属表。
2. `cmake --preset linux-dev`（预期 exit 0）。若出现 `undeclared link edge: …`：按 D-005/D-016 复核归属，不改 `depends_on`；属既有边浮出的记入 BASELINE §5 并把对应目标改走 `excluded_targets`（理由照 cli 三条）。
3. `ctest -R '^module_registry$' -j1`（预期 Passed）与 `ctest -R '^phase_gates$' -j1`（预期唯一红行 = `check_module_includes [build]`）。
4. `python3 scripts/dev/modules.py graph --format markdown > docs/architecture/module-map.md`；按附录 B 更新 `docs/repo-layout.md` Modules 节与 `scripts/dev/README.md`（核对 gate 6：`rg -n '常设门禁' scripts/dev/README.md` ≥ 1）。
5. 回到 runbook 第 3 步起：commit → rebase → 第 5 步存在性断言 + `local-gate --fast` → PR_BODY 换成完整版（去掉「部分交付声明」、Summary 第 1 条改为已完成、Verification 表填实测值）→ 第 6 步 push → 第 7 步建 PR。

## 附录 A · WP B 应用脚本（`wpB_apply.py`，干跑已在 `34bae07747` 上验证：owner=204 / excluded=11 / exit 0）

```python
#!/usr/bin/env python3
"""WP B apply script — module-registry-completeness-202612.

Run from the worktree root AFTER open PR #3002 has merged (cmake/modules.json
owner) and the branch has been rebased. Recomputes the unregistered OBJECT
sub-target set from the CURRENT tree (so post-#3002 registry drift is picked
up), applies the track's attribution (BASELINE §2) plus the two exclusion
groups (BASELINE §2.1: suitability foreach trio, cli undeclared-edge trio),
validates, and only writes cmake/modules.json when --write is passed.

Dry-run (default) prints the plan and validates without touching the file.
Abort (exit 2) when the current tree's unregistered set differs from the plan
(i.e. the registry moved after a rebase): re-derive BASELINE section 2 first.
"""
from __future__ import annotations

import json
import re
import sys
from pathlib import Path

REPO = Path.cwd()
if not (REPO / 'cmake' / 'modules.json').is_file():
    print('refused: run from the worktree root (no cmake/modules.json here)')
    raise SystemExit(2)

ADD = {
 'qgis_gui': ['rs_gui_canvas_maptools','rs_gui_layertree_browser','rs_gui_symbology_styling','rs_gui_attributetable_forms','rs_gui_layout_elevation','rs_gui_processing_modeler','rs_gui_raster_vector_dialogs','rs_gui_core_widgets'],
 'operators': ['rs_operators_framework','rs_operators_io_gdal','rs_operators_preprocess','rs_operators_spectral_spatial','rs_operators_sar','rs_operators_temporal_change','rs_operators_classification','rs_operators_model_runtime'],
 'geospatial': ['rs_geospatial_foundation','rs_geospatial_raster_io','rs_geospatial_vector_io','rs_geospatial_cloud_fabric','rs_geospatial_multidim_doctor'],
 'data': ['sicnu_data_core','sicnu_data_governance','rs_data_raster_providers','rs_data_vector_remote_providers'],
 'help': ['sicnu_help_core','sicnu_help_diagnostics','sicnu_help_providers','sicnu_help_presenters'],
 'experiment': ['sicnu_experiment_core','sicnu_experiment_store','sicnu_experiment_replay','sicnu_experiment_benchmark','sicnu_exp_debugger_snapshots','sicnu_exp_debugger_analysis','sicnu_exp_debugger_projections'],
 'teaching_admin': ['sicnu_teaching_admin_authoring','sicnu_teaching_admin_rubric_packs','sicnu_teaching_admin_adapters','sicnu_teaching_admin_assessment'],
 'science_context': ['sicnu_science_context_core','sicnu_science_context_routing','sicnu_science_context_assets','sicnu_science_context_projections'],
 'verification': ['sicnu_verification_core','sicnu_verification_checks','sicnu_verification_packs','sicnu_verification_legacy_engine','sicnu_verify_adapters_io','sicnu_verify_adapters_views','sicnu_verify_adapters_gdal_probe'],
 'agent': ['sicnu_agent_core','sicnu_agent_ui','sicnu_autonomy_model','sicnu_autonomy_engine','sicnu_autonomy_observability','sicnu_agentbench_schema','sicnu_agentbench_eval','sicnu_agentbench_reporting'],
 'contracts': ['sicnu_contracts_scanners','sicnu_contracts_graph','sicnu_contracts_analysis'],
 'dataset': ['sicnu_dataset_core','sicnu_dataset_store','sicnu_dataset_qa'],
 'faultlab': ['sicnu_faultlab_core','sicnu_faultlab_transforms','sicnu_faultlab_runner'],
 'grader': ['sicnu_grader_model','sicnu_grader_engine','sicnu_grader_io'],
 'planner': ['sicnu_planner_model','sicnu_planner_engine','sicnu_planner_projections'],
 'preflight': ['sicnu_preflight_model','sicnu_preflight_rules','sicnu_preflight_engine'],
 'recipes': ['sicnu_recipes_model','sicnu_recipes_compiler','sicnu_recipes_registry'],
 'repair_planner': ['sicnu_repair_planner_model','sicnu_repair_planner_engine','sicnu_repair_planner_projections'],
 'analysis': ['rs_analysis_georef','rs_analysis_classification','rs_analysis_segmentation'],
 'app_classify': ['rs_classify_workflow','rs_classify_roi_tools','rs_classify_ui'],
 'app_georef': ['rs_georef_core','rs_georef_canvas_tools','rs_georef_ui'],
 'app_shell': ['sicnu_app_component_bootstrap'],
 'experiment_studio': ['sicnu_experiment_studio_core','sicnu_experiment_studio_projections','sicnu_experiment_studio_session'],
 'explain': ['sicnu_explain_core','sicnu_explain_render'],
 'plugins': ['sicnu_plugins_framework_core','sicnu_plugins_framework_ui','sicnu_domain_assembly'],
 'study': ['sicnu_study_core','sicnu_study_export'],
 'workflow': ['sicnu_workflow_core_obj','sicnu_workflow_ir2_obj'],
}
SUITABILITY_TRIO = ['sicnu_suitability_core','sicnu_suitability_criteria','sicnu_suitability_adapters']
CLI_TRIO = ['sicnu_cli_core','sicnu_cli_commands','sicnu_cli_io']
SUIT_REASON = ("Phase 3 suitability OBJECT sub-target created via foreach with a variable target name "
               "(src/suitability/CMakeLists.txt) - real at configure time but invisible to the text wiring "
               "parser (narrow_targets), so it cannot live in a module targets list; in substance part of "
               "module suitability (parent sicnu_suitability aggregates all three).")
CLI_REASON = ("Phase 7 OBJECT sub-target of the sicnu_geo_rs_cli executable (src/cli/CMakeLists.txt "
              "_sicnu_cli_configure_subtarget) - registering it would surface undeclared cross-module link "
              "edges at configure (it links targets of 10 modules absent from cli.depends_on: scientific_state, "
              "help, dataset, geospatial, display, task_center, jobs, workflow, workflow_runtime, and "
              "conditional qgis_gui); amending depends_on is out of scope for the registry track, owned by "
              "the module-graph repair follow-up.")

def main() -> int:
    write = '--write' in sys.argv
    reg = REPO / 'cmake' / 'modules.json'
    data = json.loads(reg.read_text(encoding='utf-8'))
    owner = {}
    for m in data['modules']:
        for t in m.get('targets', []):
            owner[t] = m['name']
    excluded = {e['target'] for e in data.get('excluded_targets', [])}

    # ground truth from the current tree
    addlib = re.compile(r'add_library\s*\(\s*([A-Za-z_][A-Za-z0-9_:-]*)([^)]*)\)', re.S)
    fs = {}
    for cl in sorted((REPO / 'src').rglob('CMakeLists.txt')):
        for m in addlib.finditer(cl.read_text(errors='replace')):
            n, rest = m.group(1), m.group(2).split()
            if 'ALIAS' in rest or '$' in n or 'INTERFACE' in rest:
                continue
            fs.setdefault(n, str(cl))

    known = set(owner) | excluded
    unreg = sorted(set(fs) - known)
    planned_reg = {t for v in ADD.values() for t in v} | set(CLI_TRIO) | set(SUITABILITY_TRIO)
    unexpected = [t for t in unreg if t not in planned_reg]
    # the foreach-created suitability trio is real (build.ninja) but invisible
    # to the text extraction — verified separately, not expected in `fs`
    missing = [t for t in planned_reg if t not in fs and t not in known
               and t not in SUITABILITY_TRIO]
    if unexpected or missing:
        print(f"ABORT: tree drift vs plan. unexpected_unregistered={unexpected} planned_but_absent={missing}")
        print("Re-derive the attribution from the post-#3002 tree before applying.")
        return 2

    for mn, ts in ADD.items():
        mods = {m['name']: m for m in data['modules']}
        if mn not in mods:
            print(f"ABORT: unknown module {mn}")
            return 2
        mods[mn]['targets'].extend(t for t in ts if t not in mods[mn]['targets'])
    new_excl = {e['target'] for e in data['excluded_targets']}
    for t in SUITABILITY_TRIO + CLI_TRIO:
        if t not in new_excl:
            data.setdefault('excluded_targets', []).append(
                {"target": t, "reason": SUIT_REASON if t.startswith('sicnu_suitability') else CLI_REASON})

    nowner, nexcl = set(), {e['target'] for e in data['excluded_targets']}
    for m in data['modules']:
        for t in m.get('targets', []):
            if t in nowner:
                print(f"ABORT: duplicate ownership {t}")
                return 2
            nowner.add(t)
    problems = []
    if nowner & nexcl:
        problems.append(f"overlap owner/excluded: {nowner & nexcl}")
    fs_missing = sorted(set(fs) - nowner - nexcl)
    fs_extra = sorted(nowner - set(fs))
    if fs_missing or fs_extra:
        problems.append(f"fs_missing={fs_missing} fs_extra={fs_extra}")
    sys.path.insert(0, str(REPO / 'scripts' / 'dev'))
    import modules as mp  # noqa: E402
    problems += mp.validate_manifest(data)
    if problems:
        print(f"ABORT: validation problems: {problems}")
        return 2
    print(f"plan OK: owner={len(nowner)} excluded={len(nexcl)} "
          f"targets_added={sum(len(v) for v in ADD.values())} excluded_added=6")
    if write:
        reg.write_text(json.dumps(data, indent=2, ensure_ascii=False) + '\n', encoding='utf-8')
        print(f"WROTE {reg}")
    else:
        print("dry-run only; pass --write to apply")
    return 0

if __name__ == '__main__':
    raise SystemExit(main())
```

## 附录 B · WP D 文本草稿（#3002 合入后应用；落地前按当时主干复核数字）

### B.1 `scripts/dev/README.md` 追加节（置于「Tests」节之前）

## Standing gates (常设门禁)

The per-phase componentization gates are wired as a standing CTest entry:
`ctest -R '^phase_gates$' -j1` (LABELS SLOW, TIMEOUT 300) runs
`tests/test_phase_gates.py`, which executes each gate below once statically
(works on a clean checkout) and — where supported — once against the build
tree (`--build`; build.ninja / compile_commands.json exist right after
configure, no build needed). It prints one summary row per execution and
exits non-zero if any row fails; failures are never swallowed. A single gate
can be run alone:

```bash
python3 tests/test_phase_gates.py --only check_phase4_domains
python3 tests/test_phase_gates.py --build .build/linux-dev   # + build-graph rows
python3 tests/test_phase_gates.py --list                     # gate names
```

| Gate | Checks | On failure look at |
|---|---|---|
| `check_domain_targets.py` | Phase 2 split (agent / analysis / data): 100% TU coverage, 0 duplicates, `sicnu_agent_core` GUI/app include + link isolation, 9 `domain_*` targets | the `[<group>]` error list → split source lists in `src/<group>/CMakeLists.txt` |
| `check_phase3_assembly.py` | Phase 3 split (plugins_framework, suitability, dataset, workflow, assembly): 74 TUs, 0 duplicates, 0 GUI leaks in headless targets, 0 SQLite leaks in dataset core/qa, feature-flags manifest (`--build`) | the `[<lib>/<subtarget>] file:line` entries → flagged source or the CMake source variables |
| `check_phase4_domains.py` | Phase 4 split (verification, experiment, science_context, help, faultlab, experiment_studio): 22 OBJECT / 106 TUs, PIC + isolation guards, parent 0 direct `.cpp`, Ninja targets (`--build`) | script's `SPLITS` table vs `src/<lib>/CMakeLists.txt` |
| `check_phase5_domains.py` | Phase 5 split (teaching_admin, preflight, planner, contracts, recipes, agentbench, repair_planner, grader, autonomy): 28 OBJECT / 86 TUs + guards + Ninja (`--build`) | same pattern |
| `check_phase6_heavy_domains.py` | Phase 6 heavy splits (geospatial, operators, app/classification, app/georeferencer): 19 OBJECT / 301 TUs, `domain_*` targets, shell bootstrap wiring, Ninja (`--build`) | script's `SPLIT_SPECS` / `EXPECTED_DOMAIN_TARGETS` vs the CMake files |
| `check_phase7_display_cli.py` | Phase 7 (8 `rs_gui_*` + cli / study / explain / experiment debugger / verify_adapters): 21 OBJECT, AUTOMOC orphan-rule tokens, `domain_headless_all` purity, Ninja + object outputs (`--build`) | `src/gui/CMakeLists.txt` or the script's `CORE_CLI_SPLITS` table |
| `check_module_includes.py` | Upward cross-layer `#include` leaks + header-SCC report + duplicate-compiled registered sources (`--build` attributes TUs via compile_commands.json) | the leak list maps module pair → `file:line`; the static mode under-approximates (single-module directories only), treat the `--build` row as authoritative |

Note: `check_module_includes.py` reports header SCC cycles as information only —
they never affect its exit code (upward leaks and duplicate-compiled sources do).

Exit codes across the gates: `0` pass, `1` violations, `2` refused. A row
that is red on a given master is a pre-existing violation, not a driver bug:
it is inventoried (with owner) in the corresponding track's
`.planning/<track>/BASELINE.md` "主干真实违规" table, and the gate stays red
until the owning track lands. `module_registry` (LABELS FAST) complements
these gates by validating `cmake/modules.json` coverage of src/** library
targets at configure time; `include_root_policy` (SLOW) checks per-module
public-header declarations.

### B.2 `docs/repo-layout.md` Modules 节 —— 替换自 "Since the" 起至该段末尾（"...live in [architecture/module-map.md](architecture/module-map.md)."）

The componentization phases (2–8) split dozens of libraries into `OBJECT`
sub-targets inside their modules; the text-visible sub-targets of phases 2–7
are registered in the owning module's `targets` (204 owned registry targets in
total) with zero-source aggregate parents. Six sub-targets are declared in
`excluded_targets` with their reason: the three `sicnu_suitability_{core,criteria,adapters}` (created via a `foreach` loop with a variable target name,
invisible to the text wiring parser that backs `modules.py check`) and the
three `sicnu_cli_{core,commands,io}` (whose link set names ten modules absent
from `cli.depends_on`; registering them is blocked until that declaration is
amended). Each split is gated by a dedicated script wired into the standing
CTest entry `phase_gates` (`tests/test_phase_gates.py`, LABELS SLOW — see
`scripts/dev/README.md`, "Standing gates"). The heavy `processing` (10
`rs_processing_*`) and `app_shell` (11 `rs_app_shell_*`) splits additionally
expose `domain_processing` / `domain_app_shell` aggregate build targets. The
full map, layer table and dependency graph live in
[architecture/module-map.md](architecture/module-map.md).
