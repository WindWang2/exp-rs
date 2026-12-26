# PLAN — foundation-test-build-debt-202612

任务分解与轮次映射（GOAL 的 Work packages A–E → R1–R10）。

## 阶段 0（已完成项见 EVIDENCE §phase0）
- [x] fetch + SHA + PR 文件级比对（#2882 实测清单 / #2917）
- [x] `scripts/dev/test_build_debt.py`（解析器口径，236/1115/168 基线）
- [x] 语义盘点 + 夹具库候选分组（BASELINE §4）
- [ ] 闭包构建完成 → 干跑基线回填 BASELINE §5
- [x] GOAL.md/BASELINE.md/DECISIONS.md/PLAN.md 落盘 + 首次 commit

## 内循环轮次（每轮协议：取分组 → 夹具库红 → 改消费目标 → 前后构建+运行 → 计数下降 → commit → EVIDENCE）

| 轮 | 分组 | 生产源 | 消费目标数 | 备注 |
| --- | --- | --- | --- | --- |
| R1 | `test_fixture_dialog` | helper 固定 7 源 | 23（24 − 暂缓 test_m2_dialog_stress） | helper 体内改造（D-009）；构建基线即闭包树 |
| R2 | `test_fixture_outputs_framework` + `test_fixture_run_history` | output×3、run_history×4 | 11 + 3 | |
| R3 | `test_fixture_workbench_a` | workbench_host、selection_context、command_registry、object_identity、mission_stage 等 | ~10 | |
| R4 | `test_fixture_agent_mcp` + `test_fixture_workflow_narrow` | mcp_server(+桩观察)、workflow_ir_v2、dag_analyzer、plan_optimizer | ~10 | mcp 组检查桩可见性 |
| R5 | `test_fixture_pipeline_workflow` + `pipeline_app` + `display_stretch` + `panels` | 5+5+3+3 | ~16 → 超 12 则拆 | |
| R6 | `test_fixture_experiment_studio` + `python_host` + `teaching` + `mission_runtime` | 3+3+3+3 | ~14 → 超 12 则拆 | |
| R7 | 中低频组批 1（5–6 次簇：rs_empty_state_widget、crs_selector、histogram_widget、asset_preview_service、schema_form_builder、fault_registry、active_view_host…） | ~10 | 按目标集聚类 | |
| R8 | 中低频组批 2（2–4 次簇收尾） | 剩余 | 每批 ≤12 目标 | |
| R9 | 暂缓与例外：#2882/#2917 暂缓目标清单定稿；`needs-source-seam` 逐条写接缝 | — | — | 若 #2882 已合入 → rebase 后处理其目标 |
| R10 | 收口：目标名集合差集、已构建集合 ctest -N 差集、干跑复测、`docs/development/test-build-layout.md`、PR_BODY | — | — | |

出口条件（GOAL）：清单空 / 剩余条目均有书面理由 / rounds≤10 / 包线用尽。

## 验证骨架（每轮必跑）
1. `/usr/bin/ninja -j2 -C .build/linux-dev <本轮目标>`（前）→ `QT_QPA_PLATFORM=offscreen ctest -R '<regex>' -j1`（前）
2. 改 CMake → 夹具库构建 + 目标重建（后）→ 同 regex ctest（后）
3. `python3 -I scripts/dev/test_build_debt.py` 计数下降确认
4. 通过/失败/跳过集合前后一致（基线红逐条归属标注）

## 风险与回退
- 夹具库后某测试从过变挂 → 回退该目标源列表（Autonomy default #2），记录。
- 链接期符号冲突（夹具库对象 vs 生产库同符号）→ nm 复核；改用更小组；仍冲突 → needs-source-seam。
- #2882/#2917 rebase 冲突 → resolving-merge-conflicts skill。
