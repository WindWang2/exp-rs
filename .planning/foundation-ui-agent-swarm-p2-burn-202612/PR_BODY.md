# fix: 12-08 UI/agent 专项审查 P2 清偿 + 共享 result_lattice（#2319）+ sleep/ACP/陈旧依赖收口

Track: `zcode/foundation-ui-agent-swarm-p2-burn-202612` · base: `origin/master@9af771a925` · evidence: `.planning/foundation-ui-agent-swarm-p2-burn-202612/EVIDENCE.md`（本地构建/测试证据，全程未引用 CI）

## 摘要

1. **#2319 result_lattice 接入面 3 → 7 文件**：`status_lattice.cpp`（RS14-10 私有代数副本收敛委托）、`session_seams.cpp`（agent_loop 聚合委托）、`plan_tools.cpp`（declared-output 降级走格表达式）、`lab_grader_kernels.cpp`（零断言 vacuous-grade 类型化拒绝）。X-AG-04-F01/F02 已由上游 #2354 修复（存在性验证见 EVIDENCE）。回归：`tests/test_verification_wave4_lattice.cpp`（12 用例，含 RED 先行的空 spec 拒绝）。
2. **P2 清偿**：159 行逐条处置（113 行 fixed-upstream，附 file:line 证据；38 行本 track 修复，每条配失败→通过用例；8 行 `deferred-<scope>`）。上游修复波 #2315/#2316/#2317/#2339/#2354 已在 12-16 快照后清偿 71% 的清单。
3. **sleep 正向 pair**：基线 59（worktree 实测，128→65→59 序列）；34 负向 oracle + 10 deadline 循环保留（#1751 既定裁决，逐处记录），15 处真阳性替换为 `sicnu_test::waitUntil`。
4. **ACP 统一**：`portable::toLocalPath` 单一助手；`mcp_resources.cpp` 5 处真实隐式转换改走助手；`governance_tools.cpp`/`outputs_commands.cpp` 的转换已由上游经 export seam（内部 pathFromUtf8）治愈，补边界注释锚定同一助手名。
5. **陈旧 configure-depends**：块迁至 `cmake/PiRecipe.cmake`（Pi 权威旁）；更正 `vendor/pi/runtime.lock.json` → `pi-1.8.0-runtime.lock.json`（上游改名），保留真实输入 `vendor/node/runtime.lock.json`（`runtime.load_locks()` 双锁读取）。

## P2 处置总表（每行有且仅有一个状态）

| 级别 | 编号 | issue | 位置 | 状态 | 证据 |
|---|---|---|---|---|---|
<!--P2_DISPOSITIONS-->

## #2319 接入表

| 判定体系 | 文件 | wire 拼写 | 接入方式 |
|---|---|---|---|
| verify::VerificationStatus | verify_status.cpp（#2354） | "pass"/"fail"/"indeterminate" | aggregateStatus → latticeCombine |
| harness::Verdict | harness_verification.cpp（#2354） | PASS/PASS_WITH_WARNINGS/FAIL/INDETERMINATE | verdictFromChecks/aggregateVerdict |
| status_lattice (RS14-10) | status_lattice.cpp（本 track） | pass/fail/indeterminate | combineStatus/combineAll 委托 latticeCombine |
| agent_loop::VerificationReport | session_seams.cpp（本 track） | PASS/PASS_WITH_WARNINGS/FAIL/INDETERMINATE | aggregate 经 latticeCombine，warning tier 旁路追踪 |
| harness plan 合约 | plan_tools.cpp（本 track） | PASS/…/INDETERMINATE | declared-output 降级 = latticeCombine(overall, Indeterminate) |
| lab::Verdict 评分内核 | lab_grader_kernels.cpp（本 track） | passed/message | 零断言 vacuous-grade 类型化拒绝（#2319 修法） |
| grader/dataset/experiment/replay | ADR 0212 | 各自词汇 | Kept, justified（relational/scheduling 语义，非证据聚合） |

## sleep 对照表

| 站点 | 类别 | 处置 |
|---|---|---|
<!--SLEEP_TABLE-->

计数：负向 oracle 34 · deadline 循环 10 · 真阳性替换 15 → 正向 pair 残余 0（gate ≤ 37）；`scan_sleep_assert.py --root .` 原始计数 59 → 44（全部为已记录的保留类）。

## 剩余清单（deferred）

- `deferred-processing`：X-UI-06-F02（algorithm_engine QSettings 身份）、UI-14-F02 核层根因（spectral_roi.cpp 在 src/processing，工具层已修）
- `deferred-grader`：SP-04-F01
- `deferred-workflow`：SP-02-F03
- `deferred-science-context`：SP-07-F02、SP-07-F03
- `deferred-agent-ops`：AG-13-F01、AG-13-F02
- `deferred-recipes`：SP-05-F06
- 其余见处置表逐行状态
