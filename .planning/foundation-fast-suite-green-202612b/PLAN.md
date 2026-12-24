# PLAN — foundation-fast-suite-green-202612b

主计划 = GOAL 的 Phase/Work package 表（逐字见 GOAL.md）。本文件记录接续第六波后的具体执行序。

## 接续策略（D-002）

```
Phase 0（本轮）: worktree + configure + 全量构建(master) + #2865 复现 + 首次 commit
R1: cherry-pick 3 个运行器提交(7cca517203,c3bd2b6e6e,a3cc58ac62) → --dry-run → 全量基线复跑(第 1/2 次)
    → 与第六波 354 条表/dispositions.json 对账 → BASELINE 权威表
R2: WP-B #2865：src/dataset/sample_promotion.* + 2 个 SAR terrain 算子修复
    + tests/test_dataset_wave7_promotion.cpp + tests/test_sar_wave7_domain_assumed.cpp（先红后绿）
R3: cherry-pick 迁移与清偿提交（777055e8a7 起共 11 个）→ 回退 D-003 的 11 个排除文件 →
    重建 → 第六波各轮定向复验（每轮表逐条抽验）→ 失守项记 deferred-owned-by-<PR#>
R4–R9: 剩余 product-baseline（第六波 dispositions 中 status != fixed 的 ~108 条 − D-003 失守项）
    按模块分轮逐条归因修复（diagnosing-bugs + tdd 协议）
R10: 第六波未提交 38 文件逐文件评估（D-008）
R11: 收口：InspectorHost 复核（D-006）+ 悬挂/环境项终审
Phase 5: 收尾全量复跑(第 2/2 次) + CHANGELOG + 存在性断言
Phase 6: 3 只读子代理审查 → REVIEW_LOG.md
Phase 7: 复核修复 + rebase + push + gh pr create
```

## 每轮内循环协议（GOAL 逐字）

① 从 BASELINE.md 表取一个类别或模块 → ② 本机复现并归因 → ③ 写失败用例（产品缺陷）或确认 oracle 不变（测试修复）→ ④ 最小修复 → ⑤ 定向 `ctest -R <family> -j1` → ⑥ commit → ⑦ 更新 EVIDENCE.md 轮次表。

## 风险与对策

| 风险 | 对策 |
| --- | --- |
| cherry-pick 与 D-003 排除文件冲突 | 逐文件 `git checkout origin/master -- <file>` 后入 commit；`tests/CMakeLists.txt` 只保留追加行 |
| 复用提交弱化 oracle | 子代理 #2 对全部继承改动做对抗审查（重点：跳过条件、契约漂移项、断言强度） |
| 基线复跑与第六波 354 条不一致 | 以本机为准回填 BASELINE，差异逐条记 EVIDENCE.md |
| #2865 测试文件被 PR 占用 | 产品侧修复 + wave7 回归用例；既有测试依赖记 PR_BODY |
