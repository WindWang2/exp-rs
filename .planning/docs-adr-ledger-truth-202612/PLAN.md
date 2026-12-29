# PLAN — docs-adr-ledger-truth-202612

工作包 → 阶段映射（编号分配见 BASELINE §5；处置裁决见 DECISIONS.md）。

| Phase | 工作包 | 内容 | 关键产物 | commit |
| --- | --- | --- | --- | --- |
| 0 | — | 基线审计 + 三项盘点 + 规划落盘 | `GOAL.md` `BASELINE.md` `DECISIONS.md` `EVIDENCE.md` `PLAN.md` `REVIEW_LOG.md`（骨架）+ `.gitignore` 白名单 | 1 |
| 1 | A | `scripts/dev/check_adr_ledger.py`（基线上运行：报 0213 重复 + 6 条索引缺项，退出码 1） | 检查脚本 | 2 |
| 2 | B | 0213 撞号处置：`git mv docs/adr/0213-session-resilience.md docs/adr/0219-session-resilience.md` + 标题行 `# ADR 0213` → `# ADR 0219` + 加 `renumbered from 0213` 行；README 映射行；`docs/development/session-resilience.md`、`docs/development/master-residuals.md`、`CHANGELOG.md` 引用更新 | 撞号消除 | 3 |
| 3 | C | `0220-benchmark-label-vocabulary.md`、`0221-atomic-journal-graceful-recovery.md` 新写；README「Complete index」补 0212–0221 全部行 + 导语重写 + 0215/0216 预留未用说明 | ADR 迁入 + 索引完整 | 4 |
| 4 | D | 根 `AGENTS.md` §4 ADR 句改写（最高号/下一号/ls 权威/34 组映射）；0218 让位 #3002（D-01，不动该文件） | 运行时文档一致 | 5 |
| 5 | — | 认证：检查脚本转绿（gate 1/2/5）、gate 3/4/6 命令断言、gate 9 不可判定词、存在性断言（goal-template 两条） | EVIDENCE 断言节 | 6 |
| 6 | — | 3 只读子代理：#1 基线复算、#2 对抗审查（断链/新 ADR 转述准确性/文档互一致性）、#3 Standards/Spec + gate 逐条；发现修复后复跑断言 | `REVIEW_LOG.md` | 7 |
| 7 | — | 最终 rebase + push + `gh pr create`（PR_BODY：新 ADR 清单 / 无需 ADR 表 / 待合入清单 / 让位声明） | PR URL | 8 |

## 每阶段后 rebase

Runbook 第 4 步：每个工作包 commit 后 `git fetch origin && git rebase origin/master`；冲突照 `.agents/skills/resolving-merge-conflicts/SKILL.md`。已知冲突点：`.gitignore`（#3002 也在追加白名单）——取两侧块共存。

## 验证口径

- 本 track 无编译单元改动：不 configure、不 build、不 ctest（runbook 第 5 步明示不跑 `local-gate.sh`）。
- 全部断言 = 本地命令 + 退出码 → `EVIDENCE.md`。
- Python 脚本自检：`python3 -m py_compile scripts/dev/check_adr_ledger.py`。
