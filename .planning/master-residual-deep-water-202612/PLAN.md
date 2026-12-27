# PLAN — master-residual-deep-water-202612

> 原 8 阶段实现计划（Phase 1–7 预算分配见 GOAL）在 Phase 0 中途被 tripwire 终止；其后按用户指示改为 docs-only PR。本 PLAN 记录实际走的路径。

## 阶段一 · 停止路径（2026-12-26 → 12-27 凌晨）

**触发**：Phase 0 第 3 步的开放 PR 比对发现 **2 个**开放 PR（GOAL 基线快照只有 1 个）：#2882 已扩容到 29 文件；GOAL 断言"启动后无 PR"的 #2883 已建出 57 文件的 PR。hunk 级覆盖度审计 → **8/8 ≈ 100% ≥ 50%** → GOAL 明文路径："停止，写收尾报告，不建 PR"（DECISIONS D-003）。

1. ✅ Phase 0 必做步：基线情报、作战图落盘、#2865 记录、定位三件套、**8 项定向复现（A 时点 `8e5b6a3688`：8/8 红）**。
2. ✅ 源码级抽检（不只信 PR 自述）：R3 主线程 blocking 机制（并修正作战图对 `#2846` 的错归因）、R4 身份契约（非注册表回归）、ADR 目录实况。
3. ✅ R1 三子项独立复核（与 gate 同语义的 Rule-12 词法移植；gate 二进制输出逐字证实）。
4. ✅ 交付物改形：台账 + 规划全套；本地提交（未 push）。
5. ✅ 交叉复核：2 只读子代理（对抗审查覆盖度矩阵 + Standards 审查）→ REVIEW_LOG.md；发现全部整改。

## 阶段二 · 用户指示 docs-only PR（2026-12-27）

**触发**：用户回复"要把台账和证据推上去"（DECISIONS D-007）。此时 #2883 已合入 master，台账若原样推送即失真。

6. ✅ 现状复核：`origin/master` = `343362fdc4`（含 #2883）；#2882 已 rebase 到其上、对 master 零冲突、对 8 项仅余 4 处增量（D-006）。
7. ✅ rebase（`.gitignore` 冲突一处，白名单块移到文件中部）；与本 track 相关的两个方向 `merge-tree` 均零冲突。
8. ✅ 在新 master 重建 9 个目标（exit 0）并重验：**B 时点 8/8 绿**，逐家族用例名与 A 相同。
9. ✅ R5 判别实验：#2882 的 `attempts=10` 叠加 #2883 的 8 点夹具 → 仍绿；还原（D-009）。
10. ✅ 按实测重写台账 `docs/development/master-residuals.md`（两个时点、状态回到 GOAL 词表、逐项"文件:行"指针）；`REPRO_LOGS.md` 固化 A/B 两节原始输出摘录；更新 BASELINE / DECISIONS / EVIDENCE / REVIEW_LOG。
11. ✅ 第三只只读子代理复核重写后的台账：3 个 P1 / 4 个 P2 全部修正（REVIEW_LOG 审查 #4）；local-gate 原样 `exit 1`（node / translations 两步为 master 现状，与本分支无交集）、`--skip node,translations` `exit 0`；存在性断言通过。
12. ⏭ commit → push → `gh pr create`（不合并、不读检查状态）——发生在本行所在提交之后，结果以 PR 自身为证。

## 明确不做（及依据）

- **R1–R8 的修复实现**：已由 #2883 合入（8 项在 B 时点全绿）；余下 4 处增量由 #2882 承载。tripwire 条件仍由 #2882 满足。
- **R6 的 benchmark 词表 ADR**：用户选的是"推台账与证据"（而非"去做未覆盖的残余"）；其语义载体（#2883 的 truth-only 实现）现已合入，ADR 已无阻塞——列为台账「接手清单」第 1 条，作为独立后续。
- **R7 的别名解析层**：需 INPE 官方文档裁定（`needs-domain-ruling`）。
- **其余 14 个引用 kmeans 的测试二进制在 `attempts=10` 下的实测**：属 #2882 作者合并前的职责；本 track 只证明了 AG5-1 与 `test_classifier_kmeans` 兼容。
