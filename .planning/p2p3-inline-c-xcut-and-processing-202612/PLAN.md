# PLAN — p2p3-inline-c-xcut-and-processing-202612

## 内循环轮次计划（每轮 ≤5 条，处置后即 commit）

| Round | Work package | Items (predicted) |
|-------|--------------|-------------------|
| R1 | C1a 写入原子性 | X-DATA-01-F03 + X-EN-04-F12（同点一修）, X-DATA-01-F11 pin, X-DATA-01-F12 pin, X-EN-04-F14 pin, X-EN-04-F15 pin |
| R2 | C1a feature/atomic | X-EN-04-F19 pin, EN-05-F06 pin, X-EN-04-F21 (TBD 判定+处置), X-EN-04-F25 (TBD 判定+处置), X-EN-04-F19/EN-05-F05 邻接 |
| R3 | C1a 数值/契约/越界 | X-EN-02-F01/F05/F06 pins, X-EN-03-F10 (诊断+处置), X-IO-01-F05/F07 pins |
| R4 | C1b 生命周期 | X-EN-01-F01 (修), X-EN-05-F02 + X-UI-07-F04 (修), X-EN-05-F01 (诊断+处置) |
| R5 | C1b 并发/生命周期 pins | X-EN-05-F10/F12/F14/F15 pins, X-DOC-01-F05 pin, X-IO-02-F04/F05/F08 pins |
| R6 | C2 | EN-05-F02 (修 preflight), EN-05-F03 (修 fused), EN-05-F04/F05/F07 pins |
| R7 | C2 补齐 + 路径编码 pins | X-BUILD-01-F02 pin, X-EN-04-F02/F03/F10 pins, EN-05 残余 |
| R8 | C3 | EN-14-F02/F03/F05 (修), EN-14-F04/F06/F07 (处置+pin) |
| R9–R10 | 补跑 + 台账 | 两次超时条目补跑；docs/development/master-residuals.md 43 行；PR_BODY |

每轮： 复现/判定 → (fixed: 先失败用例) → 最小修复 → `ctest -N` 先验匹配数 →
定向 `ctest -R -j1` → commit（`fix(<c1|c2|c3>): …`）→ EVIDENCE 轮次表回填。
每两轮 `git fetch origin && git rebase origin/master`。

## 收口（Phase 5）

1. 最终 rebase 后从干净状态逐个 `cmake --build --preset linux-dev --target <新目标>` 并
   `ctest -N -R '<目标>::'`（≥1）+ 运行 100% passed（#3025 教训）。
2. BASELINE 测试落点表全部目标定向复跑，逐个记 EVIDENCE。
3. 存在性断言（docs/agents/goal-template.md）+ `bash scripts/local-gate.sh --fast` → exit 0。
4. master-residuals.md 追加 43 行处置台账。

## Phase 6 复核（3 只读子代理，名额 3/3）

#1 Phase-0 基线审计复核 · #2 内循环对抗审查+终审 · #3 Standards/Completion-gate 核验。
子代理失败/空返回 → 主代理内联补审，不追加名额。

## Phase 7

复核发现修复 → rebase → 存在性断言 → local-gate → push → `gh pr create`（不 merge，不读检查）。
