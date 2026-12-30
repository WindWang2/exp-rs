# PLAN — fast-suite-last-nine-202612

基点：`origin/master` = `08653f39d8`（#3019 已合入；见 BASELINE §0）。分支 `zcode/fast-suite-last-nine-202612`，worktree `../exp-rs-fast-suite-last-nine-202612`。

## 轮次计划（rounds ≤ 6，GOAL 分配为准）

| 轮 | 工作包 | 条目 | 关键动作 |
| --- | --- | --- | --- |
| R1 | A | 1、5 | 两条 `fixed-test`：needle → 新契约 + 突变检查（源码临时回退→测试失败→还原→通过）；定向 `ctest -R` 绿；commit |
| R2 | A | 6、7 | 同上；条 7 需先读 `1bc4588754` 后的 geometric_transform.cpp 全函数，选两字符串钉新契约 |
| R3 | B | 2、8 | 条 2 `fixed-test`（QUAC/DOS 断言改新 tile-streaming 契约）；条 8 棘轮（band_tools 3 条 `QObject::tr` 包装 + `check_translation_freshness.py` 复核）；commit |
| R4 | B+C | 3、4、9 | 条 3 运行复现后按实际失败断言裁决（fixed-test / fixed-fixture / fixed-source）；条 4 `fixed-derived`（生成器再生成）；条 9 偶发送证 + 共享状态消除（或 deferred-owned-by-obia，≤2 名额）；commit |
| R5 | I | I1、I2、I3 | I1 `file(LOCK)`+临时文件改名+并发回归脚本（`tests/test_catch_discovery_concurrency.sh`，LABELS SLOW）；I2 `PYTHONDONTWRITEBYTECODE=set:1` 入 SicnuTestEnv `_mods` + 定位写入者；I3 faultlab 登记 `TEST_PREFIX`；TDD：加锁前先复现并发损坏；commit |
| R6 | D + 认证 | — | `scripts/dev/check_source_pin_impact.py` + `tests/test_source_pin_impact.py` + `local-gate.sh` ctest 步并入 + 台账（master-residuals.md）+ 存在性断言 + `local-gate --fast` |
| Phase 6 | 复核 | — | 3 只读子代理：基线审计复核 / 对抗审查 / Standards；REVIEW_LOG |
| Phase 7 | 收尾 | — | 复核发现修复、rebase、push、`gh pr create`（不合并、不看检查） |

## 产品源文件候选集合（Write scope 白名单，BASELINE 裁决定稿后锁定）

Phase 0 静态归因结论：九条中暂无条目指向真实产品缺陷（四条源码钉住均"有意改动 + 新契约在提交正文声明"；条 2 同；条 3 待运行复现确认；条 4 为派生数据；条 8 为新增字符串的包装方式；条 9 为测试共享状态）。**预期产品源改动 = 空集**；若 R4 复现推翻此判断，改动文件在此登记并附"现象/根因/修改"三栏。

## Rebase 节奏

R2 后与 R4 后各一次 `git fetch origin && git rebase origin/master`；R5 后视情况；push 前必一次。`master-residuals.md` 已在 master（#3019 合入），R6 直接追加小节，冲突面小。

## 执行偏差（事后登记，以 DECISIONS / EVIDENCE 为准）

本节是计划与实际的对账；上表保留原样作为计划快照。

| 计划 | 实际 | 依据 |
| --- | --- | --- |
| 预期产品源改动 = 空集 | **非空**：`src/agent/widgets/download_center_widget.cpp`（条 3，`fixed-source`：`QFileInfo::dir()` 父目录语义是真实产品缺陷）与 `src/processing/algorithms/band_tools.cpp`（条 8，三条消息英文化） | D-9、D-4 |
| 条 8 用 `QObject::tr` 包装 | 改英文：`tr` 包装需改动写范围外的 `.ts`，且 `check_translation_freshness.py` 会对新 `tr()` 报未翻译；GOAL 自治默认 2 明文规定"把计数降到上限以下" | D-4；后续事项见 EVIDENCE §9 |
| R5 "加锁前先复现并发损坏" | 修复前红态**未复现**（首版 harness 3 轮无损坏；如实记 not-reproduced，既有损坏证据为 #3002/#3019 实测） | EVIDENCE §3、§8 |
| R1 只含 1、5 | R1 实际含 3a+3b（条 3 先于计划在 R1 裁决）；条 9 与 I1 的追修并入 R6/R7 | EVIDENCE §2 |
| Phase 6 三审查一次完成 | 审查 #2 做了两次增量（I1 自查修正后；`_sicnu_publish` 助手后）；审查 #1 的发现要求在终版 wrapper 上重取全部证据（R7） | REVIEW_LOG、EVIDENCE §2 R7 |
| 轮数 ≤ 6 | R1–R7（R7 为审查追修，不计新工作包） | EVIDENCE §2 |
