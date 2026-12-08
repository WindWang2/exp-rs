# fix: 主干 CI 转绿（#3656 Task Center 堆损坏）+ 上一波新代码独立复审 + sleep 残余清偿 + 台账真相

Track: `zcode/foundation-ci-green-and-new-code-review-202612` · baseline `origin/master@2ce21996`（2026-12-07）· local evidence only（未等待/未触发任何远端 CI）。

## P0 (out of scope)

（无）

## Summary

主干最后一次全绿是 12-03（run 47032931463 @ 259ec4bf）。此后三次 master 运行全红，最新一次（47751493057 @ 2ce21996）Tier 1 唯一失败用例是 **#3656 `Classification Task Center keeps cancellation running until its worker exits`**：**5 条断言全部通过后**，进程以 `malloc(): unaligned fastbin chunk detected`（glibc 堆损坏）中止——注意：GOAL 原文写的失败用例是 `#5807 test_workflow_crash_recovery_r4`，但该 run 的日志中 `Test #5807` 无任何命中（唯一含 "5807" 的行是时间戳与构建序号）；按 GOAL Autonomy default #1「CI 失败以 Phase 0 抓取的断言原文为准」，本 track 的 R1 目标改判为 #3656，同时按 Completion gate 1 的原文在本机对 `test_workflow_crash_recovery_r4` 跑满 `--repeat until-fail:20`（见 EVIDENCE）。

本 PR：

1. **R1 CI 转绿**：#3656 根因 = 测试线程在 `getTaskInfo` 观测到 terminal 状态后立即退出进程，而 JobEngine worker 线程在 publish terminal **之后**仍要执行 `runOperatorJob` 尾部（TaskCenter `processJobRecord` 的 `flushPendingSignals` 等堆操作）——测试进程退出析构与该尾部并发 → 堆元数据损坏，exit 阶段 malloc 才探测到。JobEngine 自身的纪律（343a6ed920 引入）是 "callers releasing captured state must use the idle/shutdown helpers"，而 #3656/#3657 两个取消用例未遵守（不用 `waitUntilIdleForTests`，直接轮询 terminal 后退出）。修复（tests/**，属本 track write scope；`task_center.{cpp,h}` 属开放 PR #2263 → 剔除）：terminal 观测后增加 `JobEngine::instance().waitUntilIdleForTests()` 排水 + 把 `for+sleep(1ms)+REQUIRE` 起始等待换成 `sicnu_test::waitUntil`（条件等待 + 诊断）。生产侧加固随 #2263（PR_BODY 指向）。
2. **R2–R4 新代码独立复审**：12-03 波 23 个新增文件（output_catalog/export/retention、mcp_resources、results_panel_*、三组 dialog、cog_remote、doctor batch）+ conversation_checkpoint_store 由独立只读审查覆盖（上波五 track 各自的审查不算数）。2×P1 + 3×P2 + 8×P3 + 1 suspect，全部有处置（下表）。
3. **R5–R6 sleep 残余清偿**：`scan_sleep_assert.py` 基线 128 → **67**（净减 61 ≥ 60；换算成 gate 公式 `≤ 基线 − 60 = 68` 达成）。61 处正向 sleep-then-assert → `sicnu_test::waitUntil` 条件等待；负向 oracle（"窗口内无事发生"）与 deadline 循环按 #1751 既有约定保留并逐处记录。
4. **R7 台账真相**：CHANGELOG 补齐 #2255/#2254 两节 + 全部 wave 节标注 PR 号（`grep -cE '2253|…|2261'` = 7 ≥ 3）；`docs/adr/README.md` 补完整索引（196 文件，编号唯一复验）+ `review/r6` 四普查索引链接。

## R1 根因与判定（抖动 vs 回归）

（待构建后回填：本机 20 次重复复现记录 + 修复后 20 次全绿。）

## 复审处置表（Review #1 — 子代理 #2，独立全库视角）

| 级别 | ID | 文件:行 | 处置 |
| --- | --- | --- | --- |
| P1 | R2-01 | src/agent/widgets/results_panel_widget.cpp:266/:349 | **fixed** — 模态对话框前按值持有 record（:247 指针在嵌套事件循环 + 250ms 去抖 refresh 下悬垂）；回归 = `tests/test_results_panel_wave3_modal_refresh.cpp` |
| P1 | R2-02 | src/app/dialogs/data_doctor_dialog.cpp:296、stac_browser_dialog.cpp:299 | **fixed** — marshal 目标改 qApp，QPointer 只在 GUI 线程解引用（对齐 stac_browser:404 惯用法）；回归 = `tests/test_dialog_wave3_pool_marshal.cpp` |
| P2 | R2-03 | results_panel_widget.cpp:276（+governance_tools.cpp:1066、outputs_commands.cpp:370） | **fixed（in-scope）** — export 内部 string→fs::path 全部走 `portable::pathFromUtf8/pathToUtf8`；非 ASCII 导出回归用例入 test_output_catalog。governance_tools / outputs_commands 两点不在本 track write scope → **OUT_OF_SCOPE**（其路径经 export seam 者已随之修复；CLI 直构处留后续） |
| P2 | R2-04 | src/geospatial/cog/cog_remote.h:38 + .cpp:85 | **deferred-owned-by-2265**（#2265 即出口门禁收敛 PR，文件其所有） |
| P3 | R2-05 | output_export.cpp:652 | **fixed** — weakly_canonical ec 检查 + 失败落原文 |
| P3 | R2-06 | mcp_resources.cpp:299 | **fixed** — blob 读前补 symlink 复检（与 :327 同款） |
| P3 | R2-07 | mcp_resources.cpp:347 | **fixed** — manifest 分支 hash 后重取 file_size，size 与 digest 同快照 |
| P3 | R2-08 | output_export.cpp:107-108 | **justified** — assetId 为 UUID，attempt<100 碰撞实际不可达 |
| P3 | R2-09 | data_doctor_dialog.cpp:396-411 | **fixed** — 非 completed 项首行重复 state(+detail)（颜色取自原始 severity，Review #3 §6-2 修正）；注释漂移一并修 |
| P3 | R2-10 | cog_remote.cpp:37 | **deferred-owned-by-2265**（当前唯一生产者恒写字符串，潜伏项随 PR 修） |
| P3 | R2-11 | output_export.cpp:580→603 | **justified** — 同机同用户信任域内 TOCTOU，窗口已由 :580 有意收窄 |
| P3 | R2-12 | output_retention.cpp:111-121 | **fixed** — header 契约写明未知大小记录按 0 计额仍受罚 |
| P3 | R2-13 | output_export.cpp:531-539 | **fixed** — staging 叶用 `create_directory`（预置 symlink 即失败）+ 64 次换名重试；survivor 回归用例入 test_output_catalog |

上波 justified 复核（6 条）：S2-P2-11、S2-P2-12、S2-P3-21（outputs-mgmt）、R3-2、R3-3（feature-platform）、R2-2（pi-sdk-1-7）——全部**成立**，辩护细节见 REVIEW_LOG。

## sleep 替换对照表

（R5/R6：19 文件 61 处正向替换；保留站点逐处理由见 EVIDENCE.md。摘要表待最终验证后回填全部文件名。）

替换形态：`for(attempt… && !cond) sleep(k)` + `REQUIRE(cond)` → `REQUIRE(sicnu_test::waitUntil([…cond…], budget ≥ 原 attempt×k, []{ return "<诊断>"; }))`。oracle 强度不变（同一谓词、预算有界、失败时输出期望/实际/耗时）。

## OWNED_BY_OPEN_PR 交互

- `src/processing/framework/task_center.{cpp,h}` ← #2263：剔除出 write scope；R1 生产侧加固指向 #2263。
- `src/geospatial/cog/cog_remote.{cpp,h}` ← #2265：只读复审，R2-04/R2-10 → deferred-owned-by-2265。
- `.gitignore` ← #2262：本 track 首个 commit 追加 3 行白名单（追加式，rebase 可收敛）。
- 无开放 PR 覆盖本 Mission ≥ 50%。

## Test evidence（local only — no CI）

（待构建闭包后回填：configure/build/ctest 命令 + 退出码。）

## 剩余清单

（收口时回填。）
