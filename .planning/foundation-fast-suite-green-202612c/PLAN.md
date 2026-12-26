
> **状态快照（R11 全量复跑启动后更新）**：Phase 0（基线审计/复现）已完成；R1 基线全量复跑已完成（13032/90/34/0，wall 5597.68 s）；R2–R10（#2865 六组、表 3 30 条、契约复核 20 条、wave8 double free 与原子配对回归、语法/构建/网络/journal 疑难项）已全部修复并本地复验转绿，rebase 到最新 `origin/master` 冲突已按技能解决并重建验证；R11 收尾全量复跑（第 2/2 次）已启动（2026-12-26 20:10:22）；R12 三份独立只读审查已完成（#1/#2/#3 报告已回，正在将结论与 P2/P3 处置汇总入 REVIEW_LOG.md，随后生成正式 PR_BODY 并执行 push/PR runbook）。

# PLAN — foundation-fast-suite-green-202612c

树：`zcode/foundation-fast-suite-green-202612c`（worktree `../exp-rs-foundation-fast-suite-green-202612c`，off `origin/master` = `33dbcba457`）。

## 阶段序（含本轮实际执行序，随进度回填）

| 阶段 | 内容 | 状态 |
| --- | --- | --- |
| Phase 0 | fetch/gh 复核、worktree、configure、GOAL/BASELINE 落盘、首次 commit、全量构建、基线全量复跑（第 1/2 次） | 进行中 |
| R1 | #2865 六组定向复现 + 断言原文粘入 BASELINE | 待 |
| R2–R4 | #2865 六组逐组：根因 → 失败用例/最小修复 → 定向 ctest → commit（含 benchmark 词表语义仲裁 → DECISIONS.md） | 待 |
| R5–R8 | 表 3 30 条逐条对号（already-fixed / fixed / deferred）；表 2 非数据类条目复核；src/gui double free 修复 + wave8 离屏用例 | 待 |
| R9–R10 | needs-contract-review 20 条逐条结论（确认契约 / 改回并修产品） | 待 |
| R11 | 收尾全量复跑（第 2/2 次）+ FAST_SUITE 回填 | 待 |
| R12 | PR_BODY 四表 + 语义裁决表 + 三份审查（REVIEW_LOG）+ CHANGELOG + 存在性断言 + rebase + push + PR | 待 |

## 内循环协议（每轮）

① 从 BASELINE 取一组 → ② 本机复现并归因（diagnosing-bugs）→ ③ 产品缺陷先写失败用例（tdd）/ 测试修复确认 oracle 不变 → ④ 最小修复 → ⑤ 定向 `QT_QPA_PLATFORM=offscreen ctest -R <family> -j1` → ⑥ commit → ⑦ EVIDENCE.md 轮次表回填。

出口：failed = 0（或余项均有书面理由）/ rounds≤12 用尽 / 预算包线用尽。

## 资源约束（硬）

- Ninja `-j2`（preset 钉定），RSS > 70% 或 load > 24 → `-j1`；60 s 采样进 `.build/build_resources*.log`。
- `QT_QPA_PLATFORM=offscreen`；`CTEST_PARALLEL_LEVEL=1`。
- 全量复跑仅 2 次（基线 / 收尾），经 `scripts/dev/run_fast_suite.py`；其余定向家族验证。

## 预算（360M tokens）

Phase 0: 22M · R1–R12: 276M（每轮 23M）· 收尾全量+文档: 32M · 交叉复核: 16M · 复核修复+PR: 14M。超 1.5× 包线 → EVIDENCE 记预算行并继续。
