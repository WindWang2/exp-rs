# PLAN — foundation-fast-suite-green-202612b

主计划 = GOAL 的 Phase/Work package 表（逐字见 GOAL.md）。本文件记录接续第六波后的具体执行序。

## 接续策略（D-002，2026-12-25 修订为 D-010 实施序）

```
Phase 0（完成）: worktree + configure + 首次 commit（8cd6ec3473）
接续（完成）:   cherry-pick 运行器 3 提交 + 清偿 11 提交（0 冲突，11 排除文件回退）
              + 未提交 34 文件采纳（3f3a56e582，D-011）+ wave7 两个测试文件与注册
构建 pass 2:    ninja 自动 reconfigure + 增量（运行中；与其它 track 并发构建竞争）
R1: 构建完成 → ctest -N + #2865 复现（红，捕获断言原文）+ --dry-run
    → 全量基线复跑（第 1/2 次，--max-chunk-minutes 60）→ 与 dispositions 对账
R2 (WP-B): SAR correction 分支嵌套修复（test 先红后绿）+ sample_promotion.h 契约注释同步
    + ctest '_wave7_' 绿 + owned sar 测试转绿；platform7 4 例记 deferred-owned-by-#2869
R3–R8: actionable ~30 条分轮（每轮一个模块簇；diagnosing-bugs + tdd 协议）：
    - rs 算子簇: kmeans/spectral_index/sparse_unmixing/quality_mosaic/band_ratio/temporal_smooth
    - processing 算法簇: hillshade/terrain_flow/phenology/mosaic_quality/endmember/image_fusion
    - sar_coregistration 簇 (2 条)
    - run_record regex SIGABRT + process_network_policy SIGSEGV
    - agentbench (2) + checkpoint-stamp + session-stop-reason + async-dialog F7
    - cartography-dock-gating + http-timeout-margin + context-budget + recipe-intent (3, 需契约裁定)
R9–R10: D-003 失守项定级（python_worker/benchmark_runner/notifications_tool 等回退导致的
    回归 → deferred-owned-by-#2870/#2869/#2867）+ needs-owner 三选一收尾
R11: 不可本机处置终审（data/** 写范围外 8 条、cmake/SicnuCatchAddTests 1 条、pi 1 条、
    #2863 占用 6 条、InspectorHost 7 条、wms/task_center/multimodal/recode/network_probe 等
    PR 占用项）→ PR_BODY 三张表定稿
R12: InspectorHost 复核（D-006）+ 收尾全量复跑（第 2/2 次）+ CHANGELOG + 存在性断言
Phase 6: 子代理 #2 对抗审查 + #3 Standards 审查 → REVIEW_LOG.md
Phase 7: 复核修复 + rebase + push + gh pr create
```

## 资源边界（ Phase 0 实测）

- PR 并集 335 文件（audit #1）；IN-UNION 关键产品文件：task_center.cpp、wms 系列、
  workflow_run_coordinator.*、rs_recode_operator.cpp、multimodal_matcher.cpp、
  run_record_store.cpp、network_probe.cpp → 对应失败项 deferred-owned-by-<PR#>。
- 可修簇文件实测 free：src/operators/rs/{kmeans,sparse_unmixing,spectral_index,quality_mosaic,
  band_ratio,temporal_smooth}_operator.cpp、src/processing/algorithms/{terrain_analysis,
  quality_mosaic,endmember_extraction,image_fusion}.cpp、temporal/temporal_fit.cpp、
  sar/sar_coregistration.cpp、src/geospatial/remote/process_network_policy.cpp、
  src/processing/framework/run_record.cpp、src/workflow/{workflow_run,workflow_checkpoint}.cpp、
  src/agentbench/**、src/teaching_admin/**、src/session/**。

## 每轮内循环协议（GOAL 逐字）

① 从 BASELINE.md 表取一个类别或模块 → ② 本机复现并归因 → ③ 写失败用例（产品缺陷）或确认 oracle 不变（测试修复）→ ④ 最小修复 → ⑤ 定向 `ctest -R <family> -j1` → ⑥ commit → ⑦ 更新 EVIDENCE.md 轮次表。

## 风险与对策

| 风险 | 对策 |
| --- | --- |
| cherry-pick 与 D-003 排除文件冲突 | 逐文件 `git checkout origin/master -- <file>` 后入 commit；`tests/CMakeLists.txt` 只保留追加行 |
| 复用提交弱化 oracle | 子代理 #2 对全部继承改动做对抗审查（重点：跳过条件、契约漂移项、断言强度） |
| 基线复跑与第六波 354 条不一致 | 以本机为准回填 BASELINE，差异逐条记 EVIDENCE.md |
| #2865 测试文件被 PR 占用 | 产品侧修复 + wave7 回归用例；既有测试依赖记 PR_BODY |

## 实际执行序（定稿，2026-12-25）

- Phase 0：worktree + configure + GOAL/BASELINE 落盘（8cd6ec3473）。
- 接续（D-002/D-010/D-011）：cherry-pick 第六波运行器 3 提交 + 清偿 11 提交（排除 11 个 PR 并集文件回退）+ 未提交 34 文件采纳（3f3a56e582）+ wave7 两个测试文件与注册。
- R1（第 1/2 次全量复跑）：65 块 / 12925 / 12799 通过 / 91 失败 / 35 跳过 / 6060 s；91 条逐条定级（D-020，BASELINE「R1 权威逐条表」）。
- R2–R11 实际压缩为 7 个补丁批次（全部落在单提交 `e4efd6c1c3`）：批次 1–6 = 产品修复 7 + 测试修复 + wave7 回归 + recipe 参考对齐；批次 7 = 整二进制验证暴露的 3 处尾差（quality mosaic nodata、R4-03 解除后重装缓存、coregister 夹具/oracle，D-021）。逐条归因与验证见 EVIDENCE「修复后整二进制验证（R2）」节。
- R12：InspectorHost 复核（D-006：`d714693bf2` 在 PR #2863，未碰 `inspector_host.*`；终跑暴露的 `test_explain_step_panel` 新失败走第六波 containment 先例，见 EVIDENCE 终跑节）+ 终跑（第 2/2 次）+ CHANGELOG + 存在性断言。
- Phase 6：子代理 #2/#3 均因提供方限额启动即失败 → 主代理内联完成（REVIEW_LOG #2/#3），P0/P1 = 0。
- Phase 7：PR_BODY 四表 + rebase 复核 + push + `gh pr create`（不合并、不读检查状态）。
