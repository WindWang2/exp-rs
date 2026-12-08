# PLAN — foundation-ci-green-and-new-code-review-202612

映射 GOAL 的 Execution order；本文件只记轮次到工作包的调度与当前状态，证据在 EVIDENCE.md，处置在 REVIEW_LOG.md / PR_BODY.md。

| 轮 | 工作包 | 内容 | 状态 |
| --- | --- | --- | --- |
| 0 | — | Phase 0 基线审计（BASELINE §1–§5）+ 首次 commit | done |
| 1 | A (R1) | #3656 Task Center 取消堆损坏：复现 → 根因 → 修复（tests/** 排水+waitUntil；task_center.* 剔除 → D-003）+ 回归用例；附带 crash_recovery_r4 复验 | in_progress（等构建闭包） |
| 2 | B (R2) | 子代理 #2 对抗审查完成：2×P1+3×P2+8×P3+1 suspect（REVIEW_LOG Review #1） | done |
| 3 | B (R3–R4) | P1×2 + P2(部分) + P3×5 + suspect 修复 + 回归用例；deferred-2265 / justified 记录 | done（编译验证待闭包） |
| 4 | C (R5–R6) | 基线 128 → 67（−61）；负向 oracle 保留已记录 | done（编译验证待闭包） |
| 5 | D (R7) | ADR 唯一 + README 完整索引(196) + CHANGELOG 覆盖(7 命中) + r6 链接 | done |
| 6 | E + 收口 | `ctest -L tier=platform -j1 --timeout 600`；文档/认证；存在性断言 | pending |
| 7 | 交叉复核 | 子代理 #2 复审（Phase 6 复核）+ 子代理 #3 Standards/gate 核验 → 修复 P0/P1 | pending |
| 8 | PR | rebase origin/master → push → `gh pr create`（不合并）→ 报 URL 停止 | pending |

子代理（≤3，只读，不派生）：#1 基线审计（Phase 0）/ #2 新代码对抗审查 + Phase 6 复审 / #3 Standards + gate 核验。失败或空返回 → 主代理内联完成并记 EVIDENCE.md。
