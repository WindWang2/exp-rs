# BASELINE — foundation-ci-green-and-new-code-review-202612

Captured: 2026-12-09 (Phase 0, host: Linux x64, cachyos-lts, 16 cores / 62 GB RAM)

## §1 origin/master state

- `git fetch origin --prune`：第一次 TLS `unexpected eof`，重试后成功（exit 0）。
- `origin/master` = `2ce21996d416994d94479ea8ad93ab0e94719a1a`（与 GOAL 基线一致）。
- `git log --oneline 2ce21996..origin/master` → **空**（基线以来无新提交）。

## §2 CI 失败证据（run 47751493057，读取既有日志作为失败线索，不作为本 track 证据）

Job 结论（`gh run view 47751493057 --json jobs`）：

| Job | databaseId | conclusion |
| --- | --- | --- |
| Tier 1 - Fast Required (Linux GCC) | 146405105620 | **failure** |
| Tier 2 - Full Integration & Sanitizers | 146405105705 | cancelled |
| Windows - tier=platform bounded test subset | 146411851034 | skipped |
| Tier 3 - macOS Clang Configure & Build Seam | 146405105478 | success |
| AppImage Package & Manifest | 146405105669 | success |
| Tier 3 - Windows vcpkg Deps | 146405105765 | success |
| Tier 3 - Windows MSVC Build Verification | 146411849070 | success |

Tier 1 失败断言原文（`gh run view --job 146405105620 --log-failed`，134887 行，全文存 `/tmp/tier1_failed_log.txt`）：

```
99% tests passed, 1 tests failed out of 10781
...
The following tests FAILED:
	3656 - Classification Task Center keeps cancellation running until its worker exits (Subprocess aborted) FAST
Errors while running CTest
##[error]Process completed with exit code 8.
```

#3656 测试体输出（同日志 120229–120245 行）：

```
Start  3656: Classification Task Center keeps cancellation running until its worker exits
 3509/10781 Test  #3656: Classification Task Center keeps cancellation running until its worker exits ....Subprocess aborted***Exception:   0.34 sec
Filters: "Classification Task Center keeps cancellation running until its worker exits"
Randomness seeded to: 1378066563
===============================================================================
All tests passed (5 assertions in 1 test case)

malloc(): unaligned fastbin chunk detected
```

**形态**：5 条断言全部通过后进程在退出/析构阶段因 glibc 堆损坏（`malloc(): unaligned fastbin chunk detected`）中止 → 取消路径上的异步堆破坏（use-after-free / double-free 类），且该次运行中相邻用例 #3654/#3655/#3657/#3658/#3659 全部 Passed。

**与 GOAL 原文的差异**：GOAL 写失败用例为 `#5807 test_workflow_crash_recovery_r4::edge: an empty DAG is refused...`；本 run 日志中 `Test #5807` 无任何命中（唯一含 "5807" 的行皆为时间戳/构建序号）。按 Autonomy default #1「CI 失败以 Phase 0 抓取的断言原文为准」，**R1 的目标 = #3656（Task Center 取消堆损坏）**；`test_workflow_crash_recovery_r4` 仍按 Completion gate 1 在本机 `--repeat until-fail:20` 复验（它在 12-07 的 10781 用例中是 Passed 的）。

历史 master 运行（`gh run list --workflow 'SICNU GEO RS - Autonomous Platform CI' --branch master --limit 6`）：

| run | date | head | conclusion |
| --- | --- | --- | --- |
| 47751493057 | 2026-12-07 | 2ce21996 | failure（仅 #3656） |
| 47526294998 | 2026-12-05 | e1808321 | failure（7 项：756 AgentWorkflowExecutor aborted、1993/1994 surface_snapshot Failed、3657 Task Center cross-validation aborted、7305 trace TaskCenter aborted、7402 D8 drift Failed、10791 cli_outputs Failed） |
| 47278948986 | 2026-12-04 | 54460431 | failure（Tier 1 job 144859521035，log-failed 无 `The following tests FAILED` 段输出，未取到用例清单） |
| 47032931463 | 2026-12-03 | 259ec4bf | **success**（主干最后一次全绿） |
| 46431016500 | 2026-11-30 | c728cf9a | failure |
| 46356947424 | 2026-11-30 | 5004737e | failure |

12-05→12-07 间失败集收窄至 #3656：Task Center 家族（3654–3659、7305 trace、756 AgentWorkflowExecutor）多次出现 `Subprocess aborted`，指向同一取消/线程生命周期区域的堆破坏；12-05 的 Failed 类（surface_snapshot / D8 drift / cli_outputs）未在 12-07 复现。

## §3 开放 PR 清单与 OWNED_BY_OPEN_PR 表

`gh pr list --state open --limit 50`（2026-12-09）：

| PR | title | headRefName |
| --- | --- | --- |
| #2262 | fix: continue the swarm-review sweep (phase 2, 8 clusters + WIP handoff) | track/issues-all-20261207 |
| #2263 | fix: continue the W1 sweep (W1-01/02, 16, 17, 25, 32, 34 — 32 findings) | track/issues-w1-16-20261207 |
| #2264 | fix(geospatial): dispose cluster W1-18 (18 findings) | track/issues-w1-18-20261207 |
| #2265 | fix(security): OCR 委托审查出口门禁收敛（HTTP/STAC/COG/python） | fix/ocr-delegate-egress-20261208（**基线后新增**） |

文件清单全文：`/tmp/pr_files_all.txt`（275 行）。代码文件计数：#2262 = 49（src/ + tests/），#2263 = 36，#2264 = 0（纯 `.planning/issues-sweep-20261206/ledgers/*.jsonl` + `data/agent/{bench/cases/map-crs-refusal.json,capabilities/preprocess.json}`），#2265 = 5。

**与本文 Write scope 的交集（剔除表）**：

| 文件 | 属于 PR | 本 track 处置 |
| --- | --- | --- |
| `src/processing/framework/task_center.cpp` | #2263 | **剔除**（复审/修复 → `deferred-owned-by-2263`） |
| `src/processing/framework/task_center.h` | #2263 | **剔除**（同上） |
| `src/geospatial/cog/cog_remote.cpp` | #2265 | **剔除**（复审可读可报，修复 → `deferred-owned-by-2265`） |
| `src/geospatial/cog/cog_remote.h` | #2265 | **剔除**（同上） |
| `.gitignore` | #2262 | 本 track 首次 commit 需追加白名单 → rebase 冲突风险已知（追加式，可收敛） |

PR #2262 剩余代码文件（49 个）与本 track Write scope 逐一对撞后无其它交集（清单见 PR_BODY 附录）；其 src 触面集中在 `src/app/agent_ops|cartography|dialogs/*`、`src/dataset/*`、`src/experiment/*` 等本 track 不写不改的区域。R1 的疑似根因文件 `task_center.cpp` 落在 #2263 内 → 若本机复现证实根因在该文件，处置按 Autonomy default #2 记 `deferred-owned-by-2263`，并在 tests/** 内以确定性夹具/条件等待消除测试侧时序依赖（tests/** 属本 track）。无开放 PR 覆盖 Mission ≥ 50%（重叠文件 4 个，Mission 工作包 A–E 均不受阻）。

## §4 复审范围（R2–R4）

范围定义 = `git diff --name-status c728cf9a..HEAD -- src/ scripts/ pi/` ∩ Write scope（12-02/12-03 波新增），减去 §3 剔除表。子代理 #1 实测（2026-12-09）：

**新增（A）23 个文件（全部复审对象）**：

| 模块 | 文件 |
| --- | --- |
| outputs | `src/processing/framework/output_catalog.{cpp,h}`、`output_export.{cpp,h}`、`output_retention.{cpp,h}` |
| MCP resources | `src/agent/mcp_resources.{cpp,h}` |
| Dock 面板 | `src/agent/widgets/results_panel_model.{cpp,h}`、`results_panel_widget.{cpp,h}` |
| dialogs | `src/app/dialogs/data_doctor_dialog.{cpp,h}`、`runtime_observability_dialog.{cpp,h}`、`stac_browser_dialog.{cpp,h}` |
| cog | `src/geospatial/cog/cog_remote.{cpp,h}`（**只读**：#2265 所有，发现记 deferred-owned-by-2265） |
| doctor | `src/geospatial/doctor/data_doctor_batch.{cpp,h}`、`data_doctor_internal.h` |

**修改（M）且在 Write scope 内（复审对象，修复仅限"复审修复"）**：`src/agent/runtime/conversation_checkpoint_store.{cpp,h}`。`data_doctor.cpp`/`cog_validator.cpp`/`preferences_dialog.{cpp,h}` 为 M 且属 12-03 波改动——按 Write scope「仅 12-03 之后新增的 API」条款：其新增 API 在复审范围内，其余只读。

**复审起点（上波 justified 条目，不重复报告，验证其辩护是否仍成立）**：feature-platform R3-2/R3-3（cog_validator env seam；main_window.h +2 dock 指针）、outputs-mgmt S2-P2-11/S2-P2-12（mcp confirm 语义；retention 单写者仅文档化）、S2-P3-21/S3-P3-4、pi-sdk-1-7 R2-2/R2-3/R2-4/R2-10/R3-4/R3-6/R3-9。注：`foundation-hardening-202612/REVIEW_LOG.md` 逐条发现表标注「待填」（其 P1×6 已修但无明细）→ 复审时从其 DECISIONS.md/BASELINE.md 反查。

**12-03 普查遗留（review/r6，属台账真相/范围外处置的输入）**：census-operators：io 族 4 算子缺宏注册（io:catalog_search/cube_plan/cube_window/cache_prefetch）；census-vocabulary §4.1 src 漂移（workflow_orchestrator_tool 6 id 等）；census-models：2 磁盘独有 v1 模板 + 4 manifest 磁盘较新；census-bench-corpus §5 陈旧 id 清单。

**FINAL_REPORT 缺失**：`review/swarm-full-2026-11-10/` 在磁盘与全部 git 历史中均无（三条前序 track 已实测同一结论）。workflow-durability 替代台账 = `.scratch/findings-audit.md`（F-001..F-023）+ `review/DEEP_REVIEW_R2.md`（F2-01..F2-13）；§3.3 唯一残片引用 = outputs-management-download/GOAL.md 的「§3.3 #10 CLI takeFirst() 空列表 UB」（DECISIONS D-008）。

## §5 环境事实

- Host: Linux 6.18.65-1-cachyos-lts, x64, 16 cores, 62 GB RAM。
- `gh auth status`：登录 WindWang2（keyring）——GOAL 第 2 步的 APPDATA 变通是 Windows/PowerShell 专属，Linux 下直接可用（见 DECISIONS D-001）。
- Configure：`cmake --preset dev-default` 首跑 exit 1（OpenCV not found）；主 checkout `build-dev/CMakeCache.txt` 记录 `OpenCV_DIR=/home/kevin/.cache/exp-rs-agent/opencv5-prefix/lib/cmake/opencv5`；带 `-DOpenCV_DIR=...` 重跑（第二次 configure 的退出码记 EVIDENCE.md）。
- Generator：Unix Makefiles（preset 缺省），`CMAKE_BUILD_TYPE=Debug`。
