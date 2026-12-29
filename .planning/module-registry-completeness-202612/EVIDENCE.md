# EVIDENCE — module-registry-completeness-202612

政策：每项能力声明对应一条本地命令 + 退出码；未执行的事项明确标注 not-executed。全程未读取任何 CI 运行结果或 PR 检查状态。

## Phase 0 — 基线审计（2026-12-28）

| # | 声明 | 命令 | 退出码 / 结果 |
| --- | --- | --- | --- |
| P0-1 | origin/master 前进到 #3015 合并点 | `git fetch origin --prune && git rev-parse origin/master` | 0 · `dec0e3d243a055e074787a19a3b53e8682bbc58d` |
| P0-2 | 增量提交 | `git log --oneline 535b0b2ba..origin/master \| wc -l` | 19（全部为 #3015 分支，见 BASELINE §0） |
| P0-3 | gh 登录态 | `gh auth status` | 0 · Logged in to github.com account WindWang2 |
| P0-4 | 开放 PR 清单 | `gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName` | 仅 #3002；#3015 已合入（`dec0e3d243`） |
| P0-5 | #3002 文件清单 100 文件，交集 5 | `gh pr view 3002 --json files --jq '.files[].path'` | `/tmp/pr3002_files.txt`；交集：`.gitignore`、`cmake/modules.json`、`docs/architecture/module-map.md`、`docs/repo-layout.md`、`scripts/dev/README.md` |
| P0-6 | worktree 建立 | `git worktree add ../exp-rs-module-registry-completeness-202612 -b zcode/module-registry-completeness-202612 origin/master` | 0 · HEAD=dec0e3d243 |
| P0-7 | configure（本 track 唯一一次记录） | `cmake --preset linux-dev`（worktree 内） | 0 · `SicnuModules: 51 modules, 683 cross-module link edges validated`；`is not registered in cmake/modules.json` 出现 0 次 |
| P0-8 | 未登记目标独立复算 | 文本提取 `add_library`（跳过 ALIAS/`$`/INTERFACE）对 `targets ∪ excluded_targets` 做差 | **108** 个、全部 OBJECT、35 个 CMakeLists.txt，目录分布与 GOAL 基线一致 |
| P0-9 | `modules.py check` 基线（无构建目录） | `python3 scripts/dev/modules.py check --no-text-links` | **1** · `library_targets=211`，`108 problem(s)`，全部 `is not in any module` |
| P0-10 | 七脚本静态基线 | `python3 scripts/dev/<script>.py` ×7 | 全部 **0**（摘录见 BASELINE §3） |
| P0-11 | 六脚本 `--build` 基线 | `python3 scripts/dev/<script>.py --build .build/linux-dev` ×6 | phase3/4/5/6/7 = **0**；`check_module_includes` = **1**（17 向上泄漏边 + SCC[24] + digest.cpp 重复 ×2 targets） |
| P0-12 | ctest 基线 | `QT_QPA_PLATFORM=offscreen ctest -R '^module_registry$' -j1` | **8（Failed）** · 108 problems |
| P0-13 | ctest 基线 | `QT_QPA_PLATFORM=offscreen ctest -R '^include_root_policy$' -j1` | **8（Failed）** · 私有头包含集 |
| P0-14 | phase8 门禁未常设确认 | `grep -n check_phase8_processing_shell tests/CMakeLists.txt scripts/local-gate.sh tests/components/CMakeLists.txt` | 0 命中（grep exit 1） |

### `check_module_includes.py --build` 完整违规输出（主干 @ dec0e3d243）

17 条向上跨层泄漏边（点位清单，BASELINE §3 为边级汇总）：

```
task_center (L3) -> workflow_runtime (L4): 15 sites
  src/processing/framework/task_center.cpp:19 -> workflow/workflow_definition.h
  src/processing/framework/task_center.cpp:20 -> workflow/placeholder_grammar.h
  src/processing/framework/task_center.cpp:21 -> workflow/artifact_gc.h
  src/processing/framework/agent_workflow_executor.cpp:9 -> workflow/workflow_types.h
  src/processing/framework/agent_workflow_executor.cpp:10 -> workflow/workflow_definition.h
  src/processing/framework/agent_workflow_executor.cpp:11 -> workflow/placeholder_grammar.h
  src/processing/framework/task_center.h:38 -> workflow/placeholder_grammar.h
  src/processing/framework/fused_chain.cpp:11 -> workflow/workflow_definition.h
  src/processing/framework/fused_chain.cpp:12 -> workflow/workflow_types.h
  src/workflow/workflow_run_coordinator.cpp:6 -> workflow/artifact_gc.h
operators_core (L0) -> processing (L2): 10 sites
  src/operators/opencv/opencv_utils.h:8 -> processing/gdal/gdal_dataset_wrapper.h
  src/operators/framework/asset_index_pipeline.h:17 -> processing/framework/output_committer.h
  src/operators/rs/rs_cn_import_operator.h:18 -> processing/algorithms/satellite_products.h
  src/operators/rs/rs_temporal_output.h:9 -> processing/algorithms/temporal/temporal_collection.h
  src/operators/rs/rs_temporal_output.h:10 -> processing/gdal/gdal_dataset_wrapper.h
  src/operators/rs/rs_temporal_collection_input.h:22 -> processing/algorithms/temporal/temporal_collection.h
  src/operators/rs/rs_temporal_collection_input.h:23 -> processing/algorithms/temporal/temporal_preflight.h
  src/operators/rs/rs_change_streaming.h:27 -> processing/gdal/gdal_dataset_wrapper.h
  src/operators/rs/rs_spectral_reference_input.h:4 -> processing/algorithms/spectral_wavelength.h
  src/operators/rs/rs_spectral_reference_input.h:5 -> processing/gdal/gdal_dataset_wrapper.h
experiment (L3) -> workflow_runtime (L4): 9 sites
  src/experiment/bridge/{checkpoint_evidence,execution_event_conversion,lab_run_recorder,workflow_experiment_adapter}.cpp -> workflow/{workflow_checkpoint,workflow_run_lock,workflow_run,workflow_definition}.h
agent (L4) -> app_shell (L5): 8 sites
  src/agent_ops/{operations_coordinator,recovery_bridge,autonomy_ops_gate}.{cpp,h} -> agent/autonomy/{autonomy_holder,autonomy_policy,autonomy_capability,autonomy_decision}.h
operators_core (L0) -> runtime (L1): 8 sites
  src/operators/framework/{chunked_run,chunk_error_bridge}.h -> runtime/chunk/* + runtime/exec/execution_governor.h
app_help (L3) -> app_shell (L5): 6 sites（#2993 已披露遗留）
  src/app/help/{command_help_source,contextual_help_resolver,help_system_controller}.cpp + availability_facts_adapter.h -> app/workbench/{command_registry,selection_context}.h
cli (L4) -> app_shell (L5): 6 sites
  src/cli/{cli_batch_runner,lab_batch_runner,lab_self_check,cli_agent_ops_commands}.* -> agent/{tool_catalog/output_verifier/lab_data_pack/harness/tools}.*
operators_core (L0) -> data (L1): 4 sites
  src/operators/framework/{asset_index_pipeline,chunked_run}.h -> data/{asset_types,data_result,derivation_record}.h
explain (L3) -> workflow_runtime (L4): 3 sites
  src/explain/adapters/{workflow_projection,provenance_file_evidence}.cpp -> workflow/{workflow_ir_v2,workflow_types,workflow_provenance}.h
processing (L2) -> app_shell (L5): 3 sites
  src/agent/spatial_tools/{mission_value_types.h,spatial_tool_provider.h,mission_tools.h} -> app/workbench/* + agent/tool_catalog/tool_provider.h
teaching (L4) -> app_shell (L5): 3 sites
  src/teaching/autonomy_effective_display.cpp:3-5 -> agent/autonomy/{autonomy_decision,autonomy_policy,autonomy_projection}.h
operators_core (L0) -> analysis (L2): 2 sites
  src/operators/rs/rs_obia_common.h:12-13 -> analysis/classification/{rs_accuracy_assessment,rs_classifier_backend_factory}.h
plugins (L4) -> app_shell (L5): 2 sites
  src/plugins/framework/plugin_agent_tool_provider.h:11-12 -> agent/tool_catalog/{agent_tool,tool_provider}.h
experiment_studio (L4) -> app_shell (L5): 1 site
  src/experiment_studio/live/studio_live.cpp:28 -> agent/output_verifier.h
processing (L2) -> explain (L3): 1 site
  src/agent/spatial_tools/explain_step_tool.h:26 -> explain/guidance_store.h
processing (L2) -> task_center (L3): 1 site（#2993 已披露遗留）
  src/processing/framework/task_resource_budget2.h:15 -> processing/framework/task_resource_budget.h
workflow_runtime (L4) -> app_shell (L5): 1 site
  src/workflow/workflow_runtime.cpp:32 -> agent/output_verifier.h
Header SCC cycles (>1 module): 1 (sizes=[24])
Duplicate-compiled registered src/ files: 1
  - platform/digest.cpp: 2 targets ['rs_processing_framework', 'sicnu_platform']
```

## WP B 预演证据（D-012；应用窗口 = #3002 合入后）

| # | 声明 | 命令 | 退出码 / 结果 |
| --- | --- | --- | --- |
| B-P1 | suitability 三兄弟为循环创建（全 src 唯一一处变量名 add_library） | `grep -rn 'add_library(\${' src --include=CMakeLists.txt` | 仅 `src/suitability/CMakeLists.txt:66,68,70` 三行 |
| B-P2 | 三目标 configure 期真实存在 | `grep -c '^build sicnu_suitability_core:' .build/linux-dev/build.ninja`（criteria / adapters 同法） | 1 / 1 / 1 |
| B-P3 | 除 suitability 外无其他解析器不可见的库目标 | `ninja -t targets all`（过滤 phony 标识符）对账 `owner ∪ excluded ∪ add_executable ∪ INTERFACE`，剔除 `module_*`/`domain_*`/custom 工具目标 | src 域内未对账 = 108 子目标 + 3 suitability + custom/工具目标（`header_probe_*`、`sicnu_i18n`、`update_translations`、`sicnu_header_probes` 等）；tests/ 域夹具（`broken_plugin` 等）定义于 `tests/CMakeLists.txt`，src 域外 |
| B-P4 | 预演状态（D-016 修订版；/tmp 副本 `/tmp/modules_wpB.json`，未触碰 worktree 的 modules.json）：owner 99+105=204、excluded 5+6=11 | 预演脚本：追加 105 行至 27 个模块的 `targets` + 6 条 excluded（suitability 3 = foreach/解析器不可见；cli 3 = 33 条未声明边，理由含模块清单与归属 track）→ `fs_missing=[]`、`fs_extra=[]`、`mp.validate_manifest → clean` | 全部断言通过 |
| B-P5 | 预演的 module-map 再生成产物已备 | `mp.module_map_markdown(data)` → `/tmp/wpD_module_map.md`（按修订版再生成） | 待 #3002 合入后正式再生成 |
| B-P6 | RV-2 P0 独立复核：cli 子目标链接集含 10 个未声明模块 | 直读 `src/cli/CMakeLists.txt:140-178`（`_sicnu_cli_configure_subtarget` 的 `target_link_libraries` 列表）+ `cli.depends_on = [agent, data, experiment, operators, platform, plugins, processing, python, sdk]` 对照 | 确认：ScientificStateGdal/help/help_adapters/dataset/Geospatial/qgis_display/task_center/jobs/workflow/workflow_runtime (+条件 qgis_gui) 均未声明 |
| B-P7 | RV-2 佐证：105 个可登记目标的边集全部已声明 | RV-2 模拟（narrow_targets.Wiring + post-WP-B owner）：268 条跨模块边全部 ∈ depends_on；50 个子目标无注册目标链接；登记使校验覆盖面单调扩大（99→207 个 link 来源），无"登记遮蔽"效应 | REVIEW_LOG RV-2 (a) |
| B-P8 | RV-1 复测：私有头包含 290（非 285）+ unowned 25 | `python3 scripts/dev/check_includes.py --json` → `cross_module_private_includes=290 waived=0 stale_waivers=0` | D-017 勘误已落 4 处文档 |

配置期链接边风险（RV-3 语义提示）：登记后 108 个 OBJECT 子目标的 `LINK_LIBRARIES` 将进入 configure 期跨模块边校验；应用 WP B 后必须立刻 configure 验证（预期存在少量未声明边 → 按 PLAN.md 风险表处置：复核归属/记主干真实违规，不改 depends_on）。

## Phase 5 — `local-gate --fast` 首次早跑（2026-12-29，WP B 应用前）

| # | 声明 | 命令 | 退出码 / 结果 |
| --- | --- | --- | --- |
| P5-1 | 七步全绿 | `bash scripts/local-gate.sh --fast`（worktree 内，后台运行，完整日志 `/tmp/localgate_fast1.log`） | **exit 0**：configure PASS（已配置复用）· build PASS（12 个固定目标，`-j2`）· ctest PASS（默认族 59 tests）· node PASS（153 tests：136 pass / 0 fail / 17 skipped，`model-runtime-lifecycle` 因 `SICNU_TEST_PI_NODE_MODULES` 未满足而 skip——reported not failed）· **translations PASS**（GOAL 预期的 4 条主干未翻译消息在当前 `dec0e3d243` 已不存在——#3015/#3016 之后的合并已修复；`--skip translations` 预案无需启用）· words PASS · github PASS |
| P5-2 | 资源采样（60 s × 65 样本，构建全程） | `while true; … load=$(cat /proc/loadavg) rss_pct=$(awk /proc/meminfo …); sleep 60` | 峰值 load **15.8 / 16 核**（< 1.5× cores 触发线 24；未触发降档）· 峰值 RSS **18%**（< 70% 触发线）——资源护栏未触发，`-j2` 全程 |

## 收尾验证（HEAD `d1463aafe3`，2026-12-29）

| # | 声明 | 命令 | 退出码 / 结果 |
| --- | --- | --- | --- |
| F-1 | `local-gate --fast` 终跑（最后代码提交后） | `bash scripts/local-gate.sh --fast`（日志 `/tmp/localgate_fast2.log`） | **exit 0**，七步全 PASS（configure/build/ctest/node/translations/words/github；node 153 tests：136 pass / 0 fail / 17 skipped） |
| F-2 | 存在性断言 1 | goal-template「存在性断言」第 1 条（skills 路径存在性） | exit 0，输出 **0 字节**（`/tmp/assert1.txt`） |
| F-3 | 存在性断言 2 | goal-template「存在性断言」第 2 条（docs/review/.planning 路径） | exit 0，输出 **0 字节**（`/tmp/assert2.txt`） |
| F-4 | 范围声明 | `git diff --name-only origin/master -- .github` 与 `-- src` | 均 **0 字节输出** |
| F-5 | gate 8 机械校验 | `grep -cE '\| P0 \||\| P1 \|.*open' REVIEW_LOG.md` | **0**（exit 1 = 无匹配） |
| F-6 | gate 9 机械校验 | `grep -E "尽量\|适当\|必要时\|合理\|充分\|酌情" GOAL.md \| grep -vc …` | **0** |

## 收尾报告（runbook 第 9 步 · 2026-12-29 10:22 CST · HEAD `34bae07747`）

### 触发条件与"失败步骤"原文

没有任何命令以非零退出码失败。收尾的触发条件是 GOAL 自身的前置约束：

> Phase 0 第 3 步："重叠文件在 #3002 与 #3015 都合入（或关闭）之后才修改。"
> runbook 第 9 步："#3002 与 #3015 长期不合入导致重叠文件无法修改 … 在 EVIDENCE.md 写收尾报告（已完成工作包、登记现状、失败步骤原文、退出码），向用户报告后停止。"

| # | 观测 | 命令 | 退出码 / 结果 |
| --- | --- | --- | --- |
| Z-1 | #3002 在本 track 可观测的全程保持开放 | `gh pr view 3002 --json state,updatedAt` | 每次均为 `state=OPEN`；`updatedAt=2026-12-27T15:24:35Z` 未变（至收尾时约 35 小时无更新） |
| Z-2 | 后台监视器 40 轮 × 180 s（01:12–03:12 CST） | `for i in $(seq 1 40); do gh pr view 3002 --json state …; sleep 180; done` | 40/40 `OPEN`；末行 `WATCHER: timeout after 40 polls, still OPEN`；命令退出码 0（循环自然结束） |
| Z-3 | 收尾前再确认（间隔约 7 小时） | 同 Z-1 + `gh pr list --state open` + `git fetch origin --prune` | `OPEN`；开放 PR 仍只有 #3002；`origin/master=dec0e3d243` 未前进，`behind=0` |
| Z-4 | 分支状态 | `git status --porcelain`；`git rev-list --count origin/master..HEAD` | 工作树干净；领先 15 个提交（收尾提交后 16） |
| Z-5 | **未 push、未建 PR** | — | 按 D-019：`git push` / `gh pr create` 均未执行（not-executed，有意为之） |

### 已完成工作包

| 工作包 | 状态 | 证据 |
| --- | --- | --- |
| Phase 0 基线审计 | 完成 | P0-1…P0-14；BASELINE §0–§6 |
| WP A 未登记清单与归属判定（108 行） | 完成 | BASELINE §2 / §2.1；RV-1 逐行复核 CONFIRMED |
| WP C-1 脚本缺陷修正 | 完成 | C-1 / C-2（`check_domain_targets.py --repo` 默认值，附复现） |
| WP C-2 汇总驱动 `tests/test_phase_gates.py` | 完成 | C-3 / C-4 / C-5；RV-2 P2 修复后复测（静态 0 · 假构建目录 1 · 真实构建目录 1 · `--only` 0） |
| WP C-3 CTest `phase_gates`（SLOW / 300 s） | 完成 | C-6（执行 59.4 s，13 行汇总，唯一红行 = V-1/V-2） |
| Phase 5 `local-gate --fast` | 完成（3 次全绿） | P5-1、F-1、本节 Z-6 |
| Phase 6 三份独立审查 | 完成，P0/P1 全部处置 | REVIEW_LOG RV-1/RV-2/RV-3；gate-8 grep = 0 |
| WP B 注册表补全 | **未落地**（方案已验证） | 见下"登记现状" |
| WP D 文档 | **未落地**（草稿已固化） | PLAN 附录 B |
| Phase 7 push / PR | **未执行** | D-019 |

### 登记现状

- `cmake/modules.json` 在本分支上与 `origin/master` **逐字节相同**（未触碰）：99 个 `targets`、5 条 `excluded_targets`；108 个 OBJECT 子目标在主干与在本分支上同样未登记，`module_registry` 保持红（108 条）——本 track **不声称**修复它。
- 已验证的落地方案（D-016）：105 个登记进 27 个模块的 `targets` + 6 条带理由的 `excluded_targets` → owner 204 / excluded 11；`validate_manifest` clean、文件系统对账零差异（B-P4）。
- 应用材料：PLAN.md 附录 A（`wpB_apply.py`，从 PLAN.md 抽出后回环运行 = 与已验证脚本逐字节一致，干跑 exit 0：`plan OK: owner=204 excluded=11 targets_added=105 excluded_added=6`）；附录 B（README「常设门禁」节与 `docs/repo-layout.md` Modules 段的文本草稿）；"续跑步骤"7 点。

### Completion gate 终态

| Gate | 状态 | 说明 |
| --- | --- | --- |
| 1 注册表完整（`module_registry` 绿） | **未达成 · 被 #3002 阻塞** | modules.json 不得修改 |
| 2 归属可核查（108 行 + excluded 条目落地） | **未达成 · 被 #3002 阻塞** | 108 行归属表与 6 条理由已备（PR_BODY 表 1、BASELINE §2.1），条目本身未写入注册表 |
| 3 阶段门禁常设（`phase_gates` 被执行） | 达成 | C-6 |
| 4 汇总驱动不吞失败 | 达成 | C-5 + RV-2 P2 修复后复测 |
| 5 脚本修正有复现 | 达成 | C-1 / C-2；PR_BODY 表 2 |
| 6 文档（README 节 + module-map 再生成） | **未达成 · 被 #3002 阻塞** | 两个文件均在重叠集合内 |
| 7 门禁与声明 | 达成 | 本节 Z-6 / Z-7 |
| 8 三份审查、P0/P1 = 0 | 达成 | REVIEW_LOG；grep = 0 |
| 9 不可判定词 = 0 | 达成 | grep = 0 |

### 收尾实测（HEAD `34bae07747`）

| # | 声明 | 命令 | 退出码 / 结果 |
| --- | --- | --- | --- |
| Z-6 | `local-gate --fast` 第三次（最终代码树） | `bash scripts/local-gate.sh --fast`（日志 `/tmp/localgate_fast3.log`；60 s 采样 2 个样本） | **exit 0**，七步全 PASS；峰值 load 3.91、RSS 23%（远低于降档触发线） |
| Z-7 | 存在性断言 ×2 | goal-template 两条命令 | 输出均 **0 字节** |
| Z-8 | gate 8 / gate 9 | 两条 GOAL 规定的 grep | 均 **0** |
| Z-9 | 本 track 全部 planning 文档的不可判定词（补 `local-gate` step 6 的本意，见 OOS-7） | `grep -hE "尽量\|适当\|必要时\|合理\|充分\|酌情" .planning/<track>/*.md \| grep -vc "grep -E"` | **0** |
| Z-10 | 范围声明 | `git diff --name-only origin/master -- .github` / `-- src` | 均 **0 字节** |
| Z-11 | 分支的非 planning 改动面 | `git diff --stat origin/master..HEAD -- ':!.planning'` | 4 个文件 +179/−1：`.gitignore` +5（D-002）、`scripts/dev/check_domain_targets.py` 1 行、`tests/CMakeLists.txt` +18、`tests/test_phase_gates.py` +155（新） |

自 `d1463aafe3`（第二次全绿门禁）起，非 `.planning` 文件零改动（`git diff --stat d1463aafe3..HEAD -- ':!.planning'` 为空）；Z-6 是在相同代码树上的直接复测，不依赖该推断。

### 资源与预算记录

- 构建：仅 `local-gate --fast` 的固定目标集（12 个目标，`-j2`），三次运行均未触发降档（峰值 load 15.8 / 16 核，首次冷构建时；RSS 峰值 23%）。本 track 未做完整构建（GOAL 明示不需要）。
- Token 用量：主代理无法在运行内部计量（not-executed）；子代理用量为宿主报告值：RV-1 ≈ 2.47M、RV-2 ≈ 2.93M、RV-3 ≈ 1.06M。
- 墙钟：2026-12-28 23:50 CST 起；主动工作至 2026-12-29 03:20 CST；监视器超时后约 7 小时无人值守；2026-12-29 10:22 CST 收尾。

### 向后续 track 的交接

#3002 合入（或关闭）后，在同一 worktree 按 PLAN.md「续跑步骤」执行：rebase → 复核无新的占用者 → `wpB_apply.py`（干跑后 `--write`）→ configure → `module_registry` 转绿 → 文档三处 → 门禁 → 完整版 PR。模块图修复 track 另有两项：`cli.depends_on` 补 10 个模块后可把 `sicnu_cli_*` 三条从 excluded 改回登记（V-5）；`check_phase8_processing_shell.py` 的常设化（OOS-4）。

## 续跑 · #3002 合入后（2026-12-29，基线 `8251370945`）

| # | 声明 | 命令 | 退出码 / 结果 |
| --- | --- | --- | --- |
| R-1 | #3002 已合入 | `gh pr view 3002 --json state,mergedAt` | `MERGED`，`2026-12-29T02:28:39Z`（收尾检查后 6 分钟） |
| R-2 | rebase 到合入后的主干 | `git rebase origin/master` → 解决 `.gitignore` 冲突 → `GIT_EDITOR=true git rebase --continue` | 首轮 exit 1（1 个冲突）；16/16 提交重放，续跑 exit 0；`HEAD=3b921f6e3a`、`behind=0`、`ahead=16`、工作树干净 |
| R-3 | 冲突解决检查（两条 track 的白名单都生效） | `git check-ignore -q --no-index <track>/GOAL.md` ×2 | 均 exit 1（未忽略） |
| R-4 | 注册表净变化 | 对 `git show <rev>:cmake/modules.json` 做集合差 | targets 99 → 99（无增删/改归属）；excluded 5 → 4（删 `sicnu_verifier`）；depends_on：`analysis`+`data`、`cli`+`contracts` |
| R-5 | 未登记集合无漂移（WP B 落地前） | `python3 wpB_apply.py`（干跑，内置漂移守卫） | exit 0 · `plan OK: owner=204 excluded=10 targets_added=105 excluded_added=6` |
| R-6 | 七脚本静态（合并后） | `python3 tests/test_phase_gates.py` | 7/7 行通过 |
| R-7 | cli 三兄弟的链接块未变 | `git diff dec0e3d243..origin/master -- src/cli/CMakeLists.txt` | 仅新增 `contract_inventory` 可执行目标；`:140-178` 链接块逐行相同（D-016 理由仍准确） |
| R-8 | 合并后基线 configure | `cmake --preset linux-dev` | exit 0 · `SicnuModules: 51 modules, 683 cross-module link edges validated` |
| R-9 | 合并后 ctest 基线 | `ctest -R '^module_registry$' -j1` / `ctest -R '^include_root_policy$' -j1` | exit 8（108 条）/ **exit 0**（`cross_module_private_includes=0`，#3002 已解决） |
| R-10 | 合并后、登记前的 `check_module_includes --build` | `python3 scripts/dev/check_module_includes.py --build .build/linux-dev` | exit 1 · 16 边 / 84 点位；SCC 1（20 模块）；`digest.cpp` × 2。相较登记前的旧基线：#3002 消掉 `operators_core → processing`（10 点位），`operators_core → data` 4 → 15 |
| R-11 | 回写保真（无操作回写逐字节一致） | `json.dumps(json.loads(raw), indent=2, ensure_ascii=False) + '\n' == raw` | True |
| R-12 | 应用 WP B | `python3 wpB_apply.py --write` | exit 0；`cmake/modules.json` +156/−27；27 行"删除"全部以"原行 + 尾逗号"重现（纯新增） |
| R-13 | 完整注册表下的 configure（权威链接边校验） | `cmake --preset linux-dev` | **exit 0** · `925 cross-module link edges validated`；`undeclared link edge` 0 行；`is not registered` 0 行 |
| R-14 | **Completion gate 1** | `QT_QPA_PLATFORM=offscreen ctest -R '^module_registry$' -j1` | **Passed，exit 0**；`"ok": true, "problems": []`，`library_targets=210`，`link_edges=925` |
| R-15 | 登记后的 `phase_gates` | `QT_QPA_PLATFORM=offscreen ctest -R '^phase_gates$' -j1` | 执行 69.4 s；Failed（exit 8）；12/13 行；唯一红行 `check_module_includes [build]`：**2 边 / 7 点位**、SCC 2（5、2 模块）、`digest.cpp` × 9 |
| R-16 | 归属变化的逐例验证 | `compile_commands.json`：谁的 `CMakeFiles/<target>.dir` 编译该伴生 TU | `autonomy_holder.h` ← `sicnu_autonomy_engine` → agent；`workflow_definition.h` ← `sicnu_workflow_core_obj` → workflow；`task_resource_budget.h` ← `sicnu_task_center` → task_center |
| R-17 | 完整 `modules.py check`（含构建图边） | `python3 scripts/dev/modules.py check --build-dir .build/linux-dev` | `OK`，exit 0 |

### WP D 与内联复核的实测（HEAD `72684c16ef`）

| # | 声明 | 命令 | 退出码 / 结果 |
| --- | --- | --- | --- |
| D-1 | 模块映射再生成只含本 track 的登记 | `python3 scripts/dev/modules.py graph --format markdown > docs/architecture/module-map.md`；与 `origin/master` 的差异 | exit 0；+28/−28 = 27 个模块行的 Targets 列 + 1 句 Excluded 清单；生成前已确认生成器与主干已提交文件同步（仅差 `print` 的末尾换行） |
| D-2 | 映射与注册表一致 | 204 个登记目标、10 条排除逐一在映射中检索；生成器输出与文件逐字节比较 | missing = []；byte-identical = True |
| D-3 | Completion gate 6（文档） | `rg -n '常设门禁' scripts/dev/README.md` | 1 命中（`## Standing gates (常设门禁)`，纯新增 42 行） |
| D-4 | `docs/repo-layout.md` Modules 段的数字 | 程序计数 | owned 204、已登记子目标 126（105 + Phase 8 的 21）、excluded 10 —— 与行文一致 |
| D-5 | 105 个新增目标的归属 | 与 BASELINE §2 表程序比对（归一化反引号） | 105/105 在表内，模块不一致 = 无 |
| D-6 | 除追加外注册表零改动 | 深拷贝剥离追加后与 `origin/master` 版本 `==` | True（`depends_on` / `layers` / 模块定义 / `public_headers` 均未动）；`validate_manifest` clean |
| D-7 | 6 条排除条目 | 与登记集合求交、既有条目原文比对、理由长度 | 交集为空；既有 4 条原文保留；新增理由最短 334 字符 |
| D-8 | 聚合目标以 OBJECT 库为 `DEPENDS` 可解析 | `ninja -C .build/linux-dev -n module_{workflow,contracts,qgis_gui,app_shell,verification}` | 5/5 exit 0（干跑，未构建） |
| D-9 | 其他注册表消费者未受影响 | `ctest -R '^include_root_policy$' -j1`（登记后）；`build_module.py --list` 与 `workflow --with-deps --dry-run`；`python3 -m unittest discover -s scripts/dev/tests -t scripts/dev` | exit 0（`cross_module_private_includes=0`）；exit 0（51 模块）；91 tests OK |
| D-10 | **范围外发现**：`check_phase8_processing_shell.py` 在合并后主干上失败 | 本树静态与 `--build` 各一次；`git archive origin/master` 到 `/tmp` 的干净导出再跑一次 | 三次均 exit 1，失败文本逐字相同：`rs_processing_framework has 30 .cpp TUs (expected 31)`、`total split TUs=259 (expected 260)`。成因 = #3002 的 `0ea2d21528` 删掉 `contracts/scientific_contracts.cpp`，#3015 的门禁期望值未同步。该脚本不在本 track Write scope（D-010）→ OOS-8 |
| D-11 | 推送前的开放 PR 边界 | `gh pr list --state open` + 文件清单交集 | 新开放 #3017（`outputs-mcp-http-sessions-auth`）与本分支共有 `.gitignore`（双方都在文件末尾追加白名单，后合入者会遇到机械冲突）与 `tests/CMakeLists.txt`（#3017 改 4560/4590/18117 行附近，本分支改 26396 行，区域不重叠）；`src`/`.github` diff 均 0 字节 |

### WP B 提交前的 `git status --porcelain`

```
 M .planning/module-registry-completeness-202612/BASELINE.md
 M .planning/module-registry-completeness-202612/DECISIONS.md
 M .planning/module-registry-completeness-202612/EVIDENCE.md
 M cmake/modules.json
```

## 续跑收尾验证（最终代码树 `51b5b4caa8`，2026-12-29）

| # | 声明 | 命令 | 退出码 / 结果 |
| --- | --- | --- | --- |
| F-10 | 通读修正：驱动的 `--build` 相对路径与子进程同基准解析（此前预检相对驱动进程 cwd、子进程相对 REPO）；README 中 `module_registry` 校验时机由 "at configure time" 订正为"测试期运行 `modules.py check`，configure 期不覆盖 OBJECT 库" | 提交 `51b5b4caa8`；驱动六种调用方式 | 仓库根静态 0 · 仓库根相对 `--build` 1（已登记红行）· `/tmp` 下相对 `--build` 1 且拒绝行 0（修复目标场景）· 构建目录下 `--build .` 1 且拒绝行 0 · 不存在的 `--build` 1 且拒绝行 2 · `--only phase4 --build` 0 |
| F-11 | `local-gate --fast`（最终代码树） | `bash scripts/local-gate.sh --fast`（日志 `/tmp/localgate_final2.log`；60 s 采样 2 个样本） | **exit 0**，七步全 PASS；ctest 匹配 59 个测试；node 153 个测试（136 pass / 0 fail / 17 skipped）；峰值 load 3.54、RSS 19%，未触发降档 |
| F-12 | 存在性断言 ×2 | goal-template 两条命令 | 输出均 **0 字节** |
| F-13 | gate 8 / gate 9 / 本 track 目录不可判定词 | 三条 grep | 均 **0** |
| F-14 | 范围声明 | `git diff --name-only origin/master..HEAD -- .github` / `-- src` | 均 **0 字节** |
| F-15 | GOAL.md 逐字存档未变 | `git diff --quiet <首个提交>..HEAD -- GOAL.md` | 无差异 |
| F-16 | 推送前的开放 PR 边界 | `gh pr list --state open` | 唯一开放 #3017；共有文件 `.gitignore`（双方末尾追加）与 `tests/CMakeLists.txt`（区域不重叠），详见 D-11 |

### Completion gate 终态（续跑后）

| Gate | 状态 | 证据 |
| --- | --- | --- |
| 1 注册表完整 | **达成** | R-13（configure 925 边、0 未声明）、R-14（`module_registry` Passed） |
| 2 归属可核查 | **达成** | PR_BODY 表 1（108 行 + 落地方式）；D-5 / D-6 / D-7；`excluded_targets` 新增 6 条，最短理由 334 字符 |
| 3 阶段门禁常设 | **达成** | R-15（`phase_gates` 被执行，13 行汇总，唯一红行 = V-1/V-2） |
| 4 汇总驱动不吞失败 | **达成** | C-5；F-10（不存在的 `--build` → exit 1） |
| 5 脚本修正有复现 | **达成** | C-1 / C-2；PR_BODY 表 2 |
| 6 文档 | **达成** | D-1 / D-2 / D-3（`rg -n '常设门禁'` 1 命中；`module-map.md` 与生成器逐字节一致） |
| 7 门禁与声明 | **达成** | F-11 / F-12 / F-14；PR_BODY 首行声明未使用 CI |
| 8 三份审查、P0/P1 = 0 | **达成** | REVIEW_LOG RV-1…RV-4；grep = 0 |
| 9 不可判定词 = 0 | **达成** | grep = 0 |

## 退出记录（runbook 第 6–7 步，2026-12-29）

| # | 声明 | 命令 | 退出码 / 结果 |
| --- | --- | --- | --- |
| X-1 | push | `git push -u origin zcode/module-registry-completeness-202612` | exit 0；`* [new branch]`（本地分支此前从未推送） |
| X-2 | 建 PR | `gh pr create --base master --head zcode/module-registry-completeness-202612 --title "build: 模块注册表补全（108 个未登记的 OBJECT 子目标）与 Phase 3–7 门禁的常设化" --body-file .planning/module-registry-completeness-202612/PR_BODY.md` | exit 0；https://github.com/WindWang2/exp-rs/pull/3018 。**未合并；未读取任何检查状态。** worktree 保留至合入 |

## OUT_OF_SCOPE（范围外发现）

| # | 发现 | 归属 |
| --- | --- | --- |
| OOS-1 | ~~`include_root_policy` 的 290 处跨模块私有头包含~~ —— **已由 #3002 解决**（R-9：exit 0） | 已关闭 |
| OOS-2 | `platform/digest.cpp` 被 **9 个**已登记目标重复编译（登记后可见全貌：`sicnu_platform` + `rs_processing_framework` + 7 个 Phase 4/5 子目标） | #2993 顺延项 3（补 `platform` 依赖后改链接 `Sicnu::Platform`） |
| OOS-3 | `check_module_includes --build` 的向上跨层泄漏：**2 条边 / 7 点位**（登记后复测，BASELINE §3.1/§5 V-1）+ Header SCC 2 个（5、2 模块） | 包含方向 track；2 条边均为 #2993 已披露遗留 |
| OOS-4 | `check_phase8_processing_shell.py` 同样未接常设检查 | 下一条 track（D-010） |
| OOS-5 | configure 期覆盖校验不含 `OBJECT_LIBRARY` 类型（`SicnuModules.cmake:165-168`） | 记录于 D-003；扩展属语义变更，非本期 Write scope |
| OOS-6 | #3015 披露 7 的 master 测试树既有红（4 个测试可执行文件 + locale/swarm 断言） | 对应模块 track（非本 GOAL 范围） |
| OOS-7 | `scripts/local-gate.sh:305-313` 的 step 6 `words` 把 `PLANNING_DIR` 硬编码为 `.planning/run-history-cross-project-and-bridge-sync-202612`——在其他 track 的 worktree 里该步校验的是别人的目录并空过（本 track 三次 `words: PASS` 均属此类）；其注释声明的本意是"over the track's own GOAL/PLAN/etc."。影响：含不可判定词的 track 会在本地门禁空过。 | `local-gate.sh` 维护方（不在本 track Write scope）；修法 = 按分支名推导 track 目录。本 track 已以 Z-9 手动补做等价检查 |
| OOS-8 | `scripts/dev/check_phase8_processing_shell.py` 自 #3002 合入起在主干上失败（期望 31/260，实为 30/259；#3002 删了 `contracts/scientific_contracts.cpp`）。它未被接入任何常设检查（OOS-4），所以无人发现——正是"阶段门禁未常设"的又一实例 | Phase 8 门禁的归属方：改两个期望常量，并建议把它接入 `phase_gates`（D-010 的范围纪律使其不在本 PR 内） |

## 资源记录

- configure 时长：后台运行（日志 11041 行），远低于 10 分钟上限，未重试。
- 构建：Phase 0–4 期间只有 configure、无构建（`--build` 形式的门禁脚本只读 `build.ninja` / `compile_commands.json`）。Phase 5 起由 `local-gate --fast` 构建其固定的 12 个目标（`-j2`），三次运行均按 60 s 采样（P5-2、收尾报告 Z-6）；资源降档触发器在三次运行中均未触发。完整构建：not-executed（GOAL 明示不需要）。
- 七脚本静态 + `--build` 全量基线合计 < 2 分钟（远低于 10 分钟合计上限）。

## 工作包状态

- [x] Phase 0 基线审计（本节）
- [x] WP A 归属判定表 → BASELINE §2（首次 commit `da8d8f3b34`）
- [x] WP C-1 脚本缺陷修正（commit `e342219971`）
- [x] WP C-2 `tests/test_phase_gates.py` 驱动（同上）
- [x] WP C-3 CTest `phase_gates` 注册（同上）
- [x] WP B 注册表补全（#3002 合入后落地：105 登记 + 6 排除；R-12…R-17；`module_registry` 转绿）
- [x] WP D 文档（#3002 合入后落地：module-map 再生成 + repo-layout + README「常设门禁」；提交 `72684c16ef`；D-1…D-4）
- [x] Phase 5 `local-gate --fast`（首次早跑全绿，见 P5 节；最终记录在收尾重跑）
- [x] Phase 6 三份审查 → REVIEW_LOG.md（RV-1/RV-2/RV-3 全部完成；P0/P1 均已处置，无 open 项；gate-8 grep = 0、gate-9 grep = 0 实测通过）
- [x] Phase 7 push + PR —— #3002 合入后恢复执行（D-020）；最终门禁 F-11 全绿后走 runbook 第 6–7 步

## WP C — 阶段门禁常设化证据（commit `e342219971`）

| # | 声明 | 命令 | 退出码 / 结果 |
| --- | --- | --- | --- |
| C-1 | CWD 缺陷复现（修复前） | 在 `.build/linux-dev` 内裸跑 `python3 <abs>/scripts/dev/check_domain_targets.py`（无 `--repo`） | 1 · `FileNotFoundError … src/agent/CMakeLists.txt` 未处理崩溃（CTest 的 cwd 即构建目录 → 常设检查必踩） |
| C-2 | CWD 缺陷修复验证 | 同上命令（修复后） + repo 根裸跑 | 均 **0**；输出 `PASS: 100% source coverage … 9 domain_* targets registered.` |
| C-3 | 驱动静态模式 | `python3 tests/test_phase_gates.py` | **0** · 7/7 行通过（汇总表见本文件下方摘录） |
| C-4 | 驱动 `--build` 模式 | `python3 tests/test_phase_gates.py --build .build/linux-dev` | **1** · 12/13 行通过；唯一红行 `check_module_includes [build]`（17 向上泄漏 + digest.cpp 重复 = BASELINE §5 登记的主干真实违规） |
| C-5 | 不吞失败实验（Completion gate 4） | `python3 tests/test_phase_gates.py --build /tmp/nonexistent-build-dir-xyz` | **1** · `FAILED: 8/13 rows passed`（phase3/4/5/6/7 的 build 行全部报缺 build.ninja / feature-flags；随后还原——实验仅在临时参数下进行，未改动任何文件） |
| C-6 | CTest 注册生效 | `cmake --preset linux-dev`（增量）→ exit 0；`QT_QPA_PLATFORM=offscreen ctest -R '^phase_gates$' -j1` | 执行 59.4 s（非 Not Run），**Failed**——预期：唯一红行=登记的主干真实违规（ctest 输出含完整汇总表，除该行外 12 行全 0） |
| C-7 | scripts/dev 单元测试无回归 | `python3 -m unittest discover -s scripts/dev/tests -t scripts/dev` | **OK** · 91 tests |
| C-8 | 七脚本总时长预算 | C-3 + C-4 + C-6 合计 | 静态 ~2 s；`--build` 全量 ~57–60 s ≪ 10 分钟上限 ✓ |

### CTest `phase_gates` 汇总表（LastTest.log 摘录，2026-12-29）

```
  script                         mode    exit   ok     sec
  check_phase3_assembly          static     0  yes
  check_phase3_assembly          build      0  yes
  check_phase4_domains           static     0  yes
  check_phase4_domains           build      0  yes   22.38
  check_phase5_domains           static     0  yes
  check_phase5_domains           build      0  yes    1.28
  check_phase6_heavy_domains     static     0  yes
  check_phase6_heavy_domains     build      0  yes    0.91
  check_phase7_display_cli       static     0  yes
  check_phase7_display_cli       build      0  yes   21.71
  check_domain_targets           static     0  yes
  check_module_includes          static     0  yes
  check_module_includes          build      1   NO   11.37   ← BASELINE §5 V-1/V-2（主干真实违规，归包含方向 track）
FAILED: 12/13 rows passed
```

### commit `e342219971` 的 `git status --porcelain`（提交前）

```
 M scripts/dev/check_domain_targets.py
 M tests/CMakeLists.txt
?? tests/test_phase_gates.py
```

### 脚本修正表（PR_BODY 表 2 的数据源）

| 脚本 | 原值 | 新值 | 依据 |
| --- | --- | --- | --- |
| `check_domain_targets.py` | `ap.add_argument("--repo", default=".", …)` | `default=str(Path(__file__).resolve().parents[2])` | 接入常设检查暴露的 cwd 依赖（CTest cwd=构建目录；#2995 引入时以手工 cwd=repo 根运行，未暴露）；与其余六个脚本（phase4/5/7、module_includes 用 `parents[2]`，phase3/6 用模块常量）一致化 |

（每个工作包 commit 后：`git status --porcelain` 完整输出粘入对应小节。）
