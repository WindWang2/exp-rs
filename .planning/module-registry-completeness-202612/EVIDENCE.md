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

## OUT_OF_SCOPE（范围外发现）

| # | 发现 | 归属 |
| --- | --- | --- |
| OOS-1 | `include_root_policy` 的 285 处跨模块私有头包含（ctest 基线红） | #3002 与后续包含方向 track |
| OOS-2 | `platform/digest.cpp` 重复编译（`rs_processing_framework` + `sicnu_platform`） | #3002（#3015 披露 3 同项） |
| OOS-3 | `check_module_includes --build` 的 17 条向上跨层泄漏边 + 24 模块 Header SCC（BASELINE §5 V-1/V-4） | 包含方向 track（#3002 之后）；其中 2 条边为 #2993 已披露遗留 |
| OOS-4 | `check_phase8_processing_shell.py` 同样未接常设检查 | 下一条 track（D-010） |
| OOS-5 | configure 期覆盖校验不含 `OBJECT_LIBRARY` 类型（`SicnuModules.cmake:165`） | 记录于 D-003；扩展属语义变更，非本期 Write scope |
| OOS-6 | #3015 披露 7 的 master 测试树既有红（4 个测试可执行文件 + locale/swarm 断言） | 对应模块 track（非本 GOAL 范围） |

## 资源记录

- configure 时长：后台运行（日志 11041 行），远低于 10 分钟上限，未重试。
- 本 track 至今无构建（configure 后只做文本级校验）——`CMAKE_BUILD_PARALLEL_LEVEL`/RSS/负载触发器 not-executed（无构建可采样；后续若引入构建按 60 s 采样补记）。
- 七脚本静态 + `--build` 全量基线合计 < 2 分钟（远低于 10 分钟合计上限）。

## 工作包状态

- [x] Phase 0 基线审计（本节）
- [ ] WP A 归属判定表 → BASELINE §2（已完成落盘，commit 待首次提交）
- [ ] WP C-1 脚本缺陷修正
- [ ] WP C-2 `tests/test_phase_gates.py` 驱动
- [ ] WP C-3 CTest `phase_gates` 注册（`tests/CMakeLists.txt`）
- [ ] WP B 注册表补全（**被 #3002 阻塞**，D-011 轮询窗口）
- [ ] WP D 文档（module-map / repo-layout / README「常设门禁」，**被 #3002 阻塞**）
- [ ] Phase 5 `local-gate --fast`
- [ ] Phase 6 三份审查
- [ ] Phase 7 rebase + PR

（每个工作包 commit 后：`git status --porcelain` 完整输出粘入对应小节。）
