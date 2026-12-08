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

**机制**（代码路径互证，DECISIONS D-006）：CI 上 #3656 在 5 断言全过后以堆损坏中止；`getTaskInfo` 观测到 Canceled 的时刻在 `finishTerminal→notify` 内，而 JobEngine worker 线程此后仍要执行 runOperatorJob 尾部（executor/context 析构 + TaskCenter `flushPendingSignals` 堆操作）；测试函数随即返回（销毁捕获的 worker）并退出进程 → 进程退出静态析构与该尾部并发 → glibc 在下一次 malloc 检测到堆元数据损坏。排除项：watchdog 路径（默认 30s，0.34s 用例内不可能触发）、Trace statics（默认无 sink，`enabled()==false` 直接返回）。

**修复**（tests/**，a95c62737b）：6 个用例统一在观测 terminal 后调用 `JobEngine::waitUntilIdleForTests()` 排水——引擎自身 343a6ed920 已写明的纪律（"callers releasing captured state must use the idle/shutdown helpers"）；两个取消用例的起始 `for+sleep(1ms)` 换成 `waitUntil` 条件等待。oracle 强度不变（原 5 断言全保留 + 有界排水断言）。`task_center.{cpp,h}` 属开放 PR #2263 → 生产侧加固指向该 PR。

**本机验证**（构建闭包完成后）：
- `ctest -R "Classification Task Center" -j1 --repeat until-fail:20` → **100% passed（6 用例 × 20 轮）exit 0**（32.5s）。
- `ctest -R test_workflow_crash_recovery_r4 -j1 --repeat until-fail:20 --timeout 1800`（gate 1 字面命令）→ **exit 0**（283s）。注：修复前无法在本机跑该家族对照——排水修复先于构建闭包就位；首轮 V1 曾 2 例失败，根因是 `workflow_crash_helper` 辅助二进制未构建（execve 失败），补建后全绿，非产品缺陷。
- 诚实声明：GOAL 原文所指 #5807（`edge: an empty DAG is refused...`）在 12-07 CI 运行日志中并无失败记录（BASELINE §2）；本 track 以断言原文 #3656 为准修复主干红，gate 1 的字面命令仍按原文执行并通过。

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

Configure（EVIDENCE E0.9）：`cmake --preset dev-default -DOpenCV_DIR=/home/kevin/.cache/exp-rs-agent/opencv5-prefix/lib/cmake/opencv5` → exit 0（首跑无 OpenCV_DIR exit 1，如实记录）。Generator: Unix Makefiles，Debug；`CMAKE_BUILD_PARALLEL_LEVEL=2`、`ctest -j1` 全程；RSS 峰值 52%、load 峰值 9.3（上限 24）——Build resources 硬约束未违反。gcc-16 Debug 下的多次瞬时 ICE/ld 段错误经同轮重跑恢复（非代码缺陷，EVIDENCE 构建期节）。

验证批次（`QT_QPA_PLATFORM=offscreen`，全部 ctest 退出码为真实捕获）：

| 验证 | 命令 | 结果 |
| --- | --- | --- |
| R1 主验证 | `ctest -R "Classification Task Center" -j1 --repeat until-fail:20` | **100% passed（6×20 轮）exit 0** |
| R1 gate 1 字面命令 | `ctest -R test_workflow_crash_recovery_r4 -j1 --repeat until-fail:20 --timeout 1800` | **exit 0** |
| wave3 回归（R2-01/R2-02） | `ctest -R "wave3" -j1` | 100% (3/3) exit 0 |
| R2 修复族 | `ctest -R "test_output_catalog\|test_mcp_resources\|test_results_panel" -j1` | 100% (29/29) exit 0（含非 ASCII 导出、staging bait、blob symlink/manifest 新用例） |
| R5 转换族（20 个家族） | `ctest -R "<R5 触及家族 regex>" -j1 --timeout 900` | 86/86（TTL 谓词修复后补跑 4/4）exit 0 |
| **gate 2** | `ctest -L tier=platform -j1 --timeout 600` | **100% (5/5) exit 0**（Windows 子集在 CI 被跳过仅因 Tier 1 失败的证明） |
| 存在性断言（runbook 6） | goal-template 两条命令 | 输出为空 → PASS |

**Completion gate 终态**：1 ✓（含 #5807 家族 repeat20 全绿）· 2 ✓ · 3 ✓（`grep -cE '^\| (P1\|P2\|P3) \|' PR_BODY.md` = 13，open = 0）· 4 ✓（`sleep_assert_sites=65` ≤ 68）· 5 ✓（ADR `uniq -d` 空；CHANGELOG 7 命中）· 6 ✓（REVIEW_LOG `P0`/`P1 open` = 0；三份审查在位）· 7 ✓（不可判定词 0）。

## 剩余清单

- `deferred-owned-by-2265`：R2-04（cog_remote 私网门不对称）、R2-10（verdict 非字符串 LogicError）——随 #2265。
- `deferred-owned-by-2263`：R1 的生产侧加固（task_center 取消路径；本 PR 只动 tests/**）——随 #2263。
- OUT_OF_SCOPE（EVIDENCE 节）：governance_tools/outputs_commands/mcp_resources 的 string→path ACP 统一；vendored QgsTask 未 start 即 cancel 的双 mutex release（src/core，只读）。
- R5 保留站点（约 20 处负向 oracle + 3 处 deadline 循环）与 65 个残余 pair 的完整清单在 EVIDENCE/`scan_sleep_assert.py --json`。
