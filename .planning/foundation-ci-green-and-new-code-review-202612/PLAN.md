# PLAN — foundation-ci-green-and-new-code-review-202612

映射 GOAL 的 Execution order；本文件只记轮次到工作包的调度与当前状态，证据在 EVIDENCE.md，处置在 REVIEW_LOG.md / PR_BODY.md。

| 轮 | 工作包 | 内容 | 状态 |
| --- | --- | --- | --- |
| 0 | — | Phase 0 基线审计（BASELINE §1–§5）+ 首次 commit | done |
| 1 | A (R1) | #3656 Task Center 取消堆损坏：复现（目标重复 20 次）→ 根因（抖动/回归）→ 修复（tests/** 或 workflow_*.cpp ≤40 行；task_center.* 剔除 → D-003）+ 回归用例；附带 `test_workflow_crash_recovery_r4 --repeat until-fail:20` 复验 | pending |
| 2 | B (R2) | 复审范围生成（`git diff --name-only c728cf9a..origin/master` ∩ Write scope − 剔除表）；子代理 #2 对抗审查：output_catalog/export/retention、mcp_resources、results_panel_*、三组 dialog、doctor/**、cog/**（cog_remote 只读）、conversation_checkpoint_store | pending |
| 3 | B (R3–R4) | P1/P2 修复 + 回归用例（落开放 PR 文件的 → deferred） | pending |
| 4 | C (R5–R6) | `scan_sleep_assert.py` 基线 → 逐文件替换 sleep→条件等待（排除开放 PR 文件）→ 净减 ≥60 → 复扫对比 | pending |
| 5 | D (R7) | ADR 唯一性断言 + `docs/adr/README.md` 映射补全 + CHANGELOG 覆盖 #2253–#2261 + `review/r6` 索引链接 | pending |
| 6 | E + 收口 | `ctest -L tier=platform -j1 --timeout 600`；文档/认证；存在性断言 | pending |
| 7 | 交叉复核 | 子代理 #2 复审（Phase 6 复核）+ 子代理 #3 Standards/gate 核验 → 修复 P0/P1 | pending |
| 8 | PR | rebase origin/master → push → `gh pr create`（不合并）→ 报 URL 停止 | pending |

子代理（≤3，只读，不派生）：#1 基线审计（Phase 0）/ #2 新代码对抗审查 + Phase 6 复审 / #3 Standards + gate 核验。失败或空返回 → 主代理内联完成并记 EVIDENCE.md。
