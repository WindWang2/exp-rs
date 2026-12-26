# PLAN — master-residual-deep-water-202612（停止路径版）

> 原 8 阶段实现计划（Phase 1–7 预算分配见 GOAL）在 Phase 0 中途被 tripwire 终止。本 PLAN 记录停止路径的实际执行计划与依据。

## 触发

Phase 0 第 3 步的开放 PR 比对发现 **2 个**开放 PR（GOAL 基线快照只有 1 个）：

- #2882：GOAL 已知，但已扩容 22 → 29 文件，新增覆盖 R1（shim 退役 + AUTOMOC + TU-include）、R3 opt-in、R4/R5 测试文件；
- #2883：GOAL 断言"启动后无 PR"的 `-202612c` track 已建 PR（57 文件），正文与 hunk 覆盖 R2/R3/R4/R5/R6/R7。

hunk 级覆盖度审计（BASELINE.md 覆盖度矩阵）→ **8/8 ≈ 100% ≥ 50%** → GOAL 明文路径："停止，写收尾报告，不建 PR"。

## 停止路径的执行计划（实际执行）

1. ✅ Phase 0 必做步全部完成：基线情报、TRIAGE 落盘、#2865 记录、定位三件套、**8 项定向复现（8/8 复现为真失败，无核销候选；断言原文回填 BASELINE「定向复现」表）**。
2. ✅ 源码级抽检（防"只信 PR 自述"）：R3 主线程 blocking 机制（`qgsblockingnetworkrequest.cpp:241-300`，并修正 TRIAGE 对 #2846 的错归因）、R4 身份契约（`http_provider.cpp:411` + 测试 :162/:190 的失配点）、ADR 台账实况（0218 顶、0213 撞号、0215/0216 空号）。
3. ✅ R1 三子项 offender 独立复核（与 gate 同语义的 Rule-12 词法移植；二进制 gate 输出为最终交叉验证）。
4. ✅ 交付物改形：台账 `docs/development/master-residuals.md`（8 项 × 归属 PR + 剩余缺口 + 接手清单）；规划全套（GOAL/BASELINE/DECISIONS/EVIDENCE/PLAN/REVIEW_LOG）；PR_BODY.md 不产出（无 PR）。
5. ⏳ 交叉复核：2 只读子代理（对抗审查覆盖度矩阵 + standards 审查 track 纪律）→ REVIEW_LOG.md；发现 P0/P1 则修正裁决或补做。
6. ⏳ 本地分支收尾 commit（.gitignore 白名单 + 规划 + 台账）；**不 push、不建 PR**；向用户报告。

## 明确不做（及依据）

- R1–R8 的修复实现：所有权已被两 PR 实质覆盖；第三方再落笔必然加重三方冲突（两 PR 已在相同点位各自独立修复，如 R1b 三处 include）。
- R6 ADR：其断言的语义载体尚在未合入 PR 中且两 PR 语义互斥——先行固化 ADR 会制造伪权威；移交清单已把 ADR 定为合并后的第一动作。
- push / PR：tripwire 路径无此授权；对外动作默认不做（DECISIONS.md D-004）。
