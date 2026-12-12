# PLAN — foundation-ci-green-and-new-code-review-202612

映射 GOAL 的 Execution order；本文件只记轮次到工作包的调度与当前状态，证据在 EVIDENCE.md，处置在 REVIEW_LOG.md / PR_BODY.md。

| 轮 | 工作包 | 内容 | 状态 |
| --- | --- | --- | --- |
| 0 | — | Phase 0 基线审计（BASELINE §1–§5）+ 首次 commit | done |
| 1 | A (R1) | #3656 根因（D-006）→ tests/** 排水修复（a95c62737b）→ repeat20 全绿（gate 1 双证据） | done |
| 2 | B (R2) | 子代理 #2 对抗审查完成：2×P1+3×P2+8×P3+1 suspect（REVIEW_LOG Review #1） | done |
| 3 | B (R3–R4) | P1×2 + P2(部分) + P3×5 + suspect 修复 + 回归用例；deferred-2265 / justified 记录 | done（编译验证待闭包） |
| 4 | C (R5–R6) | 基线 128 → 67（−61）；负向 oracle 保留已记录 | done（编译验证待闭包） |
| 5 | D (R7) | ADR 唯一 + README 完整索引(196) + CHANGELOG 覆盖(7 命中) + r6 链接 | done |
| 6 | E + 收口 | tier=platform 5/5 exit 0；存在性断言两条空输出 | done |
| 7 | 交叉复核 | 子代理 #3 Standards/gate 审查（11 发现）+ Phase 7 修复（3491a0841b） | done |
| 8 | PR | rebase（无冲突）→ push exit 0 → PR #2266 创建（不合并、不等 checks）→ 停止 | done |

子代理（≤3，只读，不派生）：#1 基线审计（Phase 0）/ #2 新代码对抗审查 + Phase 6 复审 / #3 Standards + gate 核验。失败或空返回 → 主代理内联完成并记 EVIDENCE.md。
