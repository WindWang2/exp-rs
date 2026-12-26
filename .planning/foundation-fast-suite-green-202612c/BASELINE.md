# BASELINE — foundation-fast-suite-green-202612c

Baseline captured: 2026-12-25 · origin/master = `33dbcba45762ec9bece2c8a965f6bf9fa2946757`（= GOAL 快照 33dbcba45，**无新提交**：`git log --oneline 33dbcba45..origin/master` → 空，0 行）

## 0. Phase 0 复核事实

| 断言 | 命令 | 结果 |
| --- | --- | --- |
| gh 登录态 | `gh auth status` | Logged in to github.com account WindWang2 (keyring)，exit 0 |
| 开放 PR | `gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName` | `[]`（0 条，与 GOAL 快照一致，无让位对象） |
| #2865 状态 | `gh issue view 2865 --json state,comments` | OPEN、4 评论、无关联 PR（未认领） |
| origin/master | `git fetch origin --prune && git rev-parse origin/master` | `33dbcba45762ec9bece2c8a965f6bf9fa2946757`（= 33dbcba45，无前进） |
| 让位 PR 已合入 | 本地 master 树含 #2863/#2864/#2866–#2871/#2875 合并提交（origin/master 顶端历史） | worktree 即建于 origin/master，`git log --oneline -40` 可复核 |
| benchmark_runner 提交 | `git log --oneline -5 -- src/experiment/benchmark_runner.cpp` | 见 §5 |
| 前序 track 规划文件 | `.planning/foundation-fast-suite-green-202612b/{PR_BODY,EVIDENCE}.md` | 已随 #2875 在 origin/master，本 worktree 可读 |

## 1. #2865 issue 全文（正文 + 4 评论，逐字）

### 正文

```
title:	上游回归：test_platform7_library（4 断言）与 test_sar_radiometric_state 的 DOMAIN_ASSUMED 用例在 master rebase 基线上失败
state:	OPEN
author:	WindWang2
labels:	
comments:	4
assignees:	
projects:	
milestone:	
issue-type:	
parent:	
sub-issues:	
sub-issues-completed:	
blocked-by:	
blocking:	
number:	2865
--
## 现象

在 zcode/p0-batch-202612 分支**应用任何批次改动之前**（即 batch-1/2 提交点 fd24e24c5e 的干净构建）：

1. `test_platform7_library`：19 用例中 4 失败 —— `promoteClassification`/`promoteAnnotations` 全部返回错误：
   - `classification promotion maps raw values to class codes`（line 153）
   - `class-coded promotion without a schema is refused`（line 240）
   - `segmentation and annotation promotion record provenance`（line 290）
   - `bounds-only segmentation objects keep their producing asset ref (#1449)`（line 355）
   均为 `REQUIRE(promoted.has_value())` 为 false（`SamplePromoter::promoteClassification`/`promoteAnnotations` 返回错误，疑为 `requireDraftVersion` 拒绝——draft fixture 与 version 可变性判定错位）。

2. `test_sar_radiometric_state`：`terrain operators accept a legacy undeclared input with a warning` 用例 line 607 —— **declared sigma0 输入**（无 domain 声明）的 `SICNU_SAR_DOMAIN_ASSUMED` 读取为空，期望 `linear_power`。undeclared 用例通过。写路径在 `rs_sar_terrain_flatten_operator.cpp:381` / `rs_sar_terrain_correction_operator.cpp:330`，条件 `readDomain(src).isEmpty()` 逻辑看起来正确，疑似fixture 写域元数据或读取归一化错位，需进一步定位。

## 归因证据

- 批次 1+2 的全部 diff（`git diff 8de0c23f44 fd24e24c5e`）**未触碰** `src/dataset/`、`src/operators/rs/` SAR 系列、`src/processing/algorithms/sar/`、GDAL 元数据写入路径。
- 批次 3 工作树暂存后重建测试，platform7 同样 4 失败 —— 与批次 3 无关。
- 结论：失败来自上游 rebase 基线本身（上游提交组合的语义错位），或更早已存在。

## 建议

- platform7：检查 `requireDraftVersion` 的 `isMutable()` 判定与测试 fixture 建库路径的版本状态是否在上游某次重构后错位；`promoteClassification` 的 diagnostics 打印出来即可定位。
- SAR：打印 declared 用例输入的实际元数据（fixture 是否意外写入 domain key），或检查 `datasetMeta` 对不存在键的返回值。

/label severity:P1
```

### 评论（`gh issue view 2865 --comments`）

```
author:	WindWang2
association:	owner
edited:	false
status:	none
--
补充第三例（同源：上游语义冲突，与批次工作无关）：

3. `test_experiment_benchmark_r4`：`benchmark coverage record names every skip reason` 用例 4 断言失败 —— `matched_samples` 2≠1、`predictions_with_unknown_predicted_label` 0≠1、accuracy 0.333≠0.5。

**根因分析**：上游 commit `831f8d6006`（同时引入了该测试）在构建 label vocabulary 时将 **prediction 侧标签并入** `labelSet`（benchmark_runner.cpp:380-386）。这导致 `forest` 之类不在 truth 词表中的预测类别获得矩阵索引，`predictionsWithUnknownPredictedLabel` 分支逻辑上永远无法触发（死代码），与同一 commit 内测试断言直接矛盾。两种语义必错其一：
- 若 vocabulary 应含 prediction 并集（sklearn 风格）：测试断言错误；
- 若 unknown-predicted-label 应 skip + 计数（测试固化的契约）：词汇并集逻辑错误。

倾向后者（schema 词表不应被模型的臆造类别稀释），但这是语义决策，需要上游仲裁。git blame 确认该并集逻辑非本批次引入。
--
author:	WindWang2
association:	owner
edited:	false
status:	none
--
Additional pre-existing failures surfaced during batch-4 verification: test_r31_t01_model_identity cachedSessionCount 2==1 (2 assertions) and test_r35_t04_resume_store resume-journal tilesReused/torn-tail (3 assertions). Attribution proof: zero changes to src/operators/runtime session-registry code or src/runtime/chunk anywhere in the PR chain master..HEAD; both binaries fail identically with the chain's test files at their master content.
--
author:	WindWang2
association:	owner
edited:	false
status:	none
--
追加预存失败归因（2026-12 xcut P2 战役期间发现，与本栈无关）：test_cn_products gf1_pms `hasFwhmNm`（gaofen.json 数据缺 fwhm_nm 字段，测试期望存在）与 test_cn_product_fixtures cbers4_mux_inpe.xml B1 band lookup nullptr。两者均属 band registry/fixture 数据不同步领域，不涉及任何本栈改动文件语义。
--
author:	WindWang2
association:	owner
edited:	false
status:	none
--
追加登记（xcut 战役期间发现）：test_dataset_core 7 处失败（manifest fromJson nullopt、stageVersion 失败、staleStagedDrafts）在 de17211a81 基线上稳定复现——stash 对照实验证实与当批改动无关。失败域为 dataset manifest/staging，疑与更早的原子写批次或上游状态相关，需专项归因。
--
```

## 2. #2875 表 2 抄录（不可本机处置 18 条）— 每行标注现状

归属 PR 全部已合入（2026-12-25），无让位对象；「现在可动」= 修复落在本 track 写范围内。

### 表 2 原文（out-of-write-scope 17 条 + deferred-qgis-vendored 1 条）

| # | 基线用例 | 类别 | 复现命令 | 理由 / 再生成指引 |
| --- | --- | --- | --- | --- |
| 1 | `Committed artifacts are drift-free vs a fresh compile` | out-of-write-scope | `QT_QPA_PLATFORM=offscreen ctest -R '^Committed artifacts are drift-free vs a fresh compile$' -j1` | data/agent/scientific_recipes/*.json carry pre-1c68d9ab11 intents; regeneration writes data/ |
| 2 | `Committed reference pages match regeneration byte-for-byte (zero-diff)` | out-of-write-scope | `QT_QPA_PLATFORM=offscreen ctest -R '^Committed reference pages match regeneration byte-for-byte \(zero-diff\)$' -j1` | docs/generated/help regeneration |
| 3 | `Contract snapshot is fresh (byte-compare against live graph)` | out-of-write-scope | `QT_QPA_PLATFORM=offscreen ctest -R '^Contract snapshot is fresh \(byte-compare against live graph\)$' -j1` | generated contract snapshot under data/ — verify |
| 4 | `Full shell: work panels share control sizing and toolbox actions follow selection` | deferred-qgis-vendored | `QT_QPA_PLATFORM=offscreen ctest -R '^Full shell: work panels share control sizing and toolbox actions follow selection$' -j1` | src/gui/processing/qgsprocessingalgorithmdialogbase.cpp:468 (QGIS GUI zone, read-only): moveShortHelpToTab deletes mButtonCollapse — a child of splitter->handle(1) — AFTER mTabWidget->addTab(textShortHelp) reparented the help browser out of the splitter and QSplitter destroyed that handle: double free in QObject::~QObject (SIGSEGV at buildParameterWidgets after 31/32 assertions). Introduced by sweep 6f82436040 (in master). Fix: QPointer<QToolButton> mButtonCollapse, or delete before addTab / deleteLater |
| 5 | `Generated lab documentation is in sync (zero diff)` | out-of-write-scope | `QT_QPA_PLATFORM=offscreen ctest -R '^Generated lab documentation is in sync \(zero diff\)$' -j1` | docs/labs regeneration |
| 6 | `Help ↔ registry: no phantom and no uncovered commands (#869 class)` | out-of-write-scope | `QT_QPA_PLATFORM=offscreen ctest -R '^Help ↔ registry: no phantom and no uncovered commands \(#869 class\)$' -j1` | help registry data — verify |
| 7 | `QSS Empty State and Widget Contrast Analysis` | out-of-write-scope | `QT_QPA_PLATFORM=offscreen ctest -R '^QSS Empty State and Widget Contrast Analysis$' -j1` | resources/*.qss (theme) — verify |
| 8 | `Shell command ids all have help knowledge` | out-of-write-scope | `QT_QPA_PLATFORM=offscreen ctest -R '^Shell command ids all have help knowledge$' -j1` | command.layer.relocate missing from data/help/commands.json |
| 9 | `Shipped algorithm_meta sidecars agree with the registry descriptors (#707, #729)` | out-of-write-scope | `QT_QPA_PLATFORM=offscreen ctest -R '^Shipped algorithm_meta sidecars agree with the registry descriptors \(#707, #729\)$' -j1` | data/processing/algorithm_meta/*.json regeneration |
| 10 | `Spatial Scientist Benchmark suite` | out-of-write-scope | `QT_QPA_PLATFORM=offscreen ctest -R '^Spatial Scientist Benchmark suite$' -j1` | data/benchmarks/spatial_scientist_tasks.json wf-001..008 carry "host": "TaskPanel" (string); #2314 typed host validation rejects it — fix is a data edit |
| 11 | `committed contract graph snapshot mirrors the live surface` | out-of-write-scope | `QT_QPA_PLATFORM=offscreen ctest -R '^committed contract graph snapshot mirrors the live surface$' -j1` | data/contracts snapshot |
| 12 | `committed snapshots equal the fresh generation byte-for-byte` | out-of-write-scope | `QT_QPA_PLATFORM=offscreen ctest -R '^committed snapshots equal the fresh generation byte-for-byte$' -j1` | data/ snapshot (command layer.relocate node) |
| 13 | `teaching_foundation_e2e: E2E: shipped labs compile, validate and match the committed artifacts` | out-of-write-scope | `QT_QPA_PLATFORM=offscreen ctest -R '^teaching_foundation_e2e: E2E: shipped labs compile, validate and match the committed artifacts$' -j1` | data/agent/scientific_recipes/*.json carry pre-1c68d9ab11 intents; regeneration writes data/ |
| 14 | `test_catch_forwarding` | out-of-write-scope | `QT_QPA_PLATFORM=offscreen ctest -R '^test_catch_forwarding$' -j1` | cmake/SicnuCatchAddTests.cmake discovery probe registers failure-cmake_DISCOVERY_FAILED |
| 15 | `test_i18n_string_audit` | out-of-write-scope | `QT_QPA_PLATFORM=offscreen ctest -R '^test_i18n_string_audit$' -j1` | hard_en=1: agent_copilot_dock_widget.cpp:688 findChild(..., QStringLiteral("outputsFilterEdit")) is an object-name lookup the scanner (scripts/audit_i18n_strings.py) counts as hard-coded English; came with 9d5bc3be8e on master — fix is a scanner whitelist (scripts/) or a reworded lookup in the #2870-owned file |
| 16 | `test_xui02_theme_scaling_bypass` | out-of-write-scope | `QT_QPA_PLATFORM=offscreen ctest -R '^test_xui02_theme_scaling_bypass$' -j1` | rs_classify_flowchart_widget.cpp stylesheet_font 5 -> 0: debt repaid, tools/X-UI-02/baseline.json must be updated in the same commit (tools/ is outside the write scope) |
| 17 | `the documented CLI command table matches the implemented surface` | out-of-write-scope | `QT_QPA_PLATFORM=offscreen ctest -R '^the documented CLI command table matches the implemented surface$' -j1` | docs — verify |
| 18 | `the mission family is wired into every surface` | out-of-write-scope | `QT_QPA_PLATFORM=offscreen ctest -R '^the mission family is wired into every surface$' -j1` | pi/exp-rs-spatial.ts tool-domain list lacks mission; pi/** is read-only |


| 行 | 现状标注 |
| --- | --- |
| 1 | 数据派生物 → deferred-owned-by-04（04 再生成 data/agent/scientific_recipes） |
| 2 | 数据派生物 → deferred-owned-by-04（docs/generated/help） |
| 3 | 数据派生物 → deferred-owned-by-04（data/contracts 快照） |
| 4 | **现在可动**：src/gui double free 是 GOAL 点名的一处修复（P1）+ wave8 离屏用例 |
| 5 | 数据派生物 → deferred-owned-by-04（docs/labs） |
| 6 | 数据派生物 → deferred-owned-by-04（data/help） |
| 7 | 非数据类：resources/*.qss 主题 —— 写范围外，复核后定档（预期 不可本机处置） |
| 8 | 数据派生物 → deferred-owned-by-04（data/help） |
| 9 | 数据派生物 → deferred-owned-by-04（data/processing/algorithm_meta） |
| 10 | 数据派生物 → deferred-owned-by-04（data/benchmarks） |
| 11 | 数据派生物 → deferred-owned-by-04（data/contracts） |
| 12 | 数据派生物 → deferred-owned-by-04（data/contracts） |
| 13 | 数据派生物 → deferred-owned-by-04（data/agent/scientific_recipes） |
| 14 | 非数据类：cmake/SicnuCatchAddTests.cmake —— 写范围外（仅 SicnuTestEnv.cmake 可写），复核探测失败是否环境性 |
| 15 | 非数据类：扫描器 scripts/audit_i18n_strings.py 写范围外；产品文件 agent_copilot_dock_widget.cpp（#2870 已合入）现在可动 —— 复核 src 侧改法可行性 |
| 16 | 非数据类：tools/X-UI-02/baseline.json 写范围外 → 不可本机处置 |
| 17 | 数据派生物 → deferred-owned-by-04（docs CLI 表） |
| 18 | 非数据类：pi/** 只读 → 不可本机处置 |

## 3. #2875 表 3 抄录（deferred-owned-by 30 条）— 归属 PR 已全部合入，现在可动

### 表 3 原文（30 条）

| # | 基线用例 | 归属 | 复现命令 | 理由 |
| --- | --- | --- | --- | --- |
| 1 | `RPC golden: synthetic non-trivial warp matches captured SHA256` | #2863 | `QT_QPA_PLATFORM=offscreen ctest -R '^RPC golden: synthetic non-trivial warp matches captured SHA256$' -j1` | src/processing/algorithms/registration/multimodal_matcher.cpp (also #2870) |
| 2 | `WFC-3: the data family refuses unknown flags and a trailing value flag` | #2863 | `QT_QPA_PLATFORM=offscreen ctest -R '^WFC-3: the data family refuses unknown flags and a trailing value flag$' -j1` | src/cli/cli_commands.cpp: '--bytes' missing-value message should say 'needs a value' like '--max-bytes' |
| 3 | `cn_fixtures: golden products parse to their recorded metadata` | #2863 | `QT_QPA_PLATFORM=offscreen ctest -R '^cn_fixtures: golden products parse to their recorded metadata$' -j1` | src/geospatial/products/sensor_profile.cpp |
| 4 | `cn_products: Sensor profile registry is the band-truth authority` | #2863 | `QT_QPA_PLATFORM=offscreen ctest -R '^cn_products: Sensor profile registry is the band-truth authority$' -j1` | src/geospatial/products/sensor_profile.cpp |
| 5 | `test_operators_swarm_p2_misc::F-S-operators-rs-07-02: recode refuses palette targets outside 16-bit range` | #2863 | `QT_QPA_PLATFORM=offscreen ctest -R '^test_operators_swarm_p2_misc::F-S-operators-rs-07-02: recode refuses palette targets outside 16-bit range$' -j1` | src/operators/rs/rs_recode_operator.cpp (also #2870, #2871) |
| 6 | `test_r30_t07_gui::R30-T07 G3: matrix shows typed missing metrics and navigable pages` | #2863 | `QT_QPA_PLATFORM=offscreen ctest -R '^test_r30_t07_gui::R30-T07 G3: matrix shows typed missing metrics and navigable pages$' -j1` | src/app/experiment_studio/experiment_studio_dock.cpp |
| 7 | `ProjectContext default create() builds its own probe (production path)` | #2864 | `QT_QPA_PLATFORM=offscreen ctest -R '^ProjectContext default create\(\) builds its own probe \(production path\)$' -j1` | src/app/display/network_probe.cpp (also #2870) |
| 8 | `Short-job drain scales without the pre-8.0 admission cliff` | #2867 | `QT_QPA_PLATFORM=offscreen ctest -R '^Short-job drain scales without the pre-8\.0 admission cliff$' -j1` | src/processing/framework/task_center.cpp (also #2870) |
| 9 | `executor cancel reaches the engine and reports a cancelled outcome` | #2867 | `QT_QPA_PLATFORM=offscreen ctest -R '^executor cancel reaches the engine and reports a cancelled outcome$' -j1` | src/workflow/workflow_run_coordinator.cpp |
| 10 | `http provider refuses on a thread without an event dispatcher` | #2867 | `QT_QPA_PLATFORM=offscreen ctest -R '^http provider refuses on a thread without an event dispatcher$' -j1` | tests/test_provider_http.cpp; fix = pump the main loop (sixth wave ef7ce5d345 hunk) |
| 11 | `resume journal content-complete unterminated tail still truncates` | #2867 | `QT_QPA_PLATFORM=offscreen ctest -R '^resume journal content-complete unterminated tail still truncates$' -j1` | tests/test_r35_t04_resume_store.cpp (sixth wave fixed it via product runKey(); file PR-owned) |
| 12 | `resume journal folds duplicates and reuses committed tiles` | #2867 | `QT_QPA_PLATFORM=offscreen ctest -R '^resume journal folds duplicates and reuses committed tiles$' -j1` | tests/test_r35_t04_resume_store.cpp (sixth wave fixed it via product runKey(); file PR-owned) |
| 13 | `resume journal torn tail truncates and resumes` | #2867 | `QT_QPA_PLATFORM=offscreen ctest -R '^resume journal torn tail truncates and resumes$' -j1` | tests/test_r35_t04_resume_store.cpp (sixth wave fixed it via product runKey(); file PR-owned) |
| 14 | `test_r31_t01_model_identity::R31-T01 WP15: directed unload understands package and load identities` | #2867 | `QT_QPA_PLATFORM=offscreen ctest -R '^test_r31_t01_model_identity::R31-T01 WP15: directed unload understands package and load identities$' -j1` | tests/test_r31_t01_model_identity.cpp |
| 15 | `build wiring drift: Q_OBJECT embeds have moc output available` | #2868 | `QT_QPA_PLATFORM=offscreen ctest -R '^build wiring drift: Q_OBJECT embeds have moc output available$' -j1` | tests/test_conversation_{fork_export,list}.cpp <QJsonValue> includes (sixth wave c357415ee6 hunk) |
| 16 | `build wiring drift: test TUs include the Qt classes they use` | #2868 | `QT_QPA_PLATFORM=offscreen ctest -R '^build wiring drift: test TUs include the Qt classes they use$' -j1` | tests/test_conversation_{fork_export,list}.cpp <QJsonValue> includes (sixth wave c357415ee6 hunk) |
| 17 | `bounds-only segmentation objects keep their producing asset ref (#1449)` | #2869 | `QT_QPA_PLATFORM=offscreen ctest -R '^bounds-only segmentation objects keep their producing asset ref \(#1449\)$' -j1` | same fixture (platform7) |
| 18 | `class-coded promotion without a schema is refused` | #2869 | `QT_QPA_PLATFORM=offscreen ctest -R '^class-coded promotion without a schema is refused$' -j1` | same fixture (platform7) |
| 19 | `classification promotion maps raw values to class codes` | #2869 | `QT_QPA_PLATFORM=offscreen ctest -R '^classification promotion maps raw values to class codes$' -j1` | tests/test_platform7_library.cpp fixture lacks generation_config (#2865); 2-line fix = sixth wave hunk in 9242e16009 |
| 20 | `segmentation and annotation promotion record provenance` | #2869 | `QT_QPA_PLATFORM=offscreen ctest -R '^segmentation and annotation promotion record provenance$' -j1` | same fixture (platform7) |
| 21 | `test_experiment_benchmark_r4::benchmark coverage record names every skip reason and sums to unmatched_prediction_rows (#1582)` | #2869 | `QT_QPA_PLATFORM=offscreen ctest -R '^test_experiment_benchmark_r4::benchmark coverage record names every skip reason and sums to unmatched_prediction_rows \(#1582\)$' -j1` | src/experiment/benchmark_runner.cpp (also #2871); fix = labels from the truth vocabulary only (sixth wave c357415ee6 hunk) |
| 22 | `"#r18B a live worker that stops accepting writes fails the session closed — no stale answer for the next caller"` | #2870 | `QT_QPA_PLATFORM=offscreen ctest -R '^"#r18B a live worker that stops accepting writes fails the session closed — no stale answer for the next caller"$' -j1` | src/operators/runtime/python_worker_provider.cpp; fix = drain loop (sixth wave 5bb68fd4cf hunk); #2870's patch does not include it |
| 23 | `r32_t05_dock::"#2073: a dock without project context refuses honestly and stays recoverable"` | #2870 | `QT_QPA_PLATFORM=offscreen ctest -R '^r32_t05_dock::"#2073: a dock without project context refuses honestly and stays recoverable"$' -j1` | fix lives in src/agent/agent_copilot_dock_widget.cpp (sixth-wave refused-prompt RAII WIP) |
| 24 | `r32_t05_dock::"#2074: a destroyed DataManager owner cannot be dereferenced through the dock"` | #2870 | `QT_QPA_PLATFORM=offscreen ctest -R '^r32_t05_dock::"#2074: a destroyed DataManager owner cannot be dereferenced through the dock"$' -j1` | fix lives in src/agent/agent_copilot_dock_widget.cpp (sixth-wave refused-prompt RAII WIP) |
| 25 | `schema_drift_scan` | #2870 | `QT_QPA_PLATFORM=offscreen ctest -R '^schema_drift_scan$' -j1` | src/agent/spatial_tools/notifications_tool.cpp (sixth wave ebd2470664 hunk) |
| 26 | `DatasetStore: latestAnnotationTip picks the newest chain tip [F-S-dataset-02-01]` | #2871 | `QT_QPA_PLATFORM=offscreen ctest -R '^DatasetStore: latestAnnotationTip picks the newest chain tip \[F-S-dataset-02-01\]$' -j1` | tests/test_data_swarm_w1_15.cpp (sixth-wave fixture fix) |
| 27 | `RS endmember PPI ignores large sentinel NoData (#467)` | #2871 | `QT_QPA_PLATFORM=offscreen ctest -R '^RS endmember PPI ignores large sentinel NoData \(#467\)$' -j1` | tests/test_rs_operators.cpp: zero-variance fixture refused since #2370 (f2c7f82382); fixture needs variance |
| 28 | `RS kmeans scale=false clusters on raw DN, scale=true on z-scores (AG5-1)` | #2871 | `QT_QPA_PLATFORM=offscreen ctest -R '^RS kmeans scale=false clusters on raw DN, scale=true on z-scores \(AG5-1\)$' -j1` | tests/test_rs_operators.cpp fixture is not init-independent (3 of 6 init pairs reach local optima) |
| 29 | `Spectral index refuses degenerate positional duplicate bands (NBR on 4-band stack)` | #2871 | `QT_QPA_PLATFORM=offscreen ctest -R '^Spectral index refuses degenerate positional duplicate bands \(NBR on 4-band stack\)$' -j1` | tests/test_rs_operators.cpp: the shared resolver refuses out-of-range positional bands before the degeneracy guard |
| 30 | `rs:infer runs an identity ONNX model end-to-end` | #2871 | `QT_QPA_PLATFORM=offscreen ctest -R '^rs:infer runs an identity ONNX model end-to-end$' -j1` | tests/test_rs_operators.cpp __FILE__ fixture path (sixth wave 777055e8a7 hunk) |


状态复核方式：本机基线全量复跑后逐条对号（已转绿 → `already-fixed`；仍红 → 本 track 修复）。

## 4. #2875 needs-contract-review 20 条抄录

## needs-contract-review

以下测试修复把断言对齐到「当前实现的契约」（右侧是否即设计意图需契约方确认），逐条带 `needs-contract-review` 标记：

| # | 用例 | 说明 |
| --- | --- | --- |
| 1 | `Adversarial M3 - B06 Iteration 2` | W6 sweep 7b38017431 asserted a 'refuse=false' semantic recoverDatasetGroup never had |
| 2 | `Compiled labs ≡ hand-authored reference recipes` | references predate the contract: no depends_on, empty preflight, lab-slug intent; three contract fields aligned, rest hand-authored |
| 3 | `Equivalence is asymmetric-proof: diffs are caught` | positive control needs the aligned reference (same drift as above) |
| 4 | `Happy path: lab02 compiles to a full ScientificRecipe` | intent is harness vocabulary since 1c68d9ab11 (pinned by test_mixed_swarm_w4_49); lab02 spectral_analysis -> ndvi |
| 5 | `ImageFusion Benchmark: Bounded Memory & Performance` | GDAL block cache (5 % of RAM) retains written blocks: 148 MiB growth; capped via GDALSetCacheMax64(32 MiB) -> all 12135 assertions pass, RSS flat across sizes |
| 6 | `OrthorectificationDialog rapid layer switches keep only the freshest verdict (F7)` | GTiff drops an incomplete RPC domain on close (GDAL 3.13.4 C-API experiment); complete 14-key domain persists (16 items on reopen) |
| 7 | `Quality: no dimensions provided -> neutral score` | neutral = 0.5 since 2eb3809a08 |
| 8 | `RsMultiresSegmenter: Compactness vs smoothness effect` | straight-bar fixture cannot separate the shape terms (3 == 3 by construction); L-shaped fixture 5 vs 3, stable for scale 8..12 (harness-measured) |
| 9 | `Spectral 11 chain: PPI table -> analysis -> sparse unmixing keeps provenance` | convergedFraction is a diagnostic fraction in [0,1]; sweep 7b38017431's 0.5 bar has no contract basis (measured 0.326 at documented defaults 2000 it / 1e-8) |
| 10 | `Tier 1 - #783: DEM flow accumulation preserves NoData sentinel` | flowDirections marks NoData cells with the (finite) sentinel; sweep asserted non-finite |
| 11 | `Tier 1 - #809: Remote GDALOpenEx HTTP timeout config` | bound below the probe's own declared composition: 2 request groups x (3x1 s + 1.0 s + 2.4 s backoff) = 12.83 s measured (deterministic); bound 12 s -> 30 s |
| 12 | `Tool catalog export stays within the context budget` | re-measured 297,193 B / 191 operators; raised 288→320 KiB with attribution (the test's own protocol) |
| 13 | `a scene without NIR blocks preflight and the session refuses to execute` | plan-stage refusal INVALID_PLAN is the long-standing contract (draft.valid=false before any preflight stage); sweep 53365ee384 pinned PREFLIGHT_BLOCKED unrun |
| 14 | `checkpoint publish fault point: crash between write and rename leaves no partial state (M6)` | W1-39 coverage contract (3c628c6404): fixture had no step plans for a 2-step definition |
| 15 | `export and produce gating follows draft/composed readiness` | gating derives from live facts since a1029d69d9 (layout must exist); handoff section now covers both the missing-layout block and the composed-layout enable |
| 16 | `oversized and unreadable candidates are typed skips` | unreadable root is a typed OpenFailed since 71f30a8d67 |
| 17 | `phenologyThreshold keeps metrics consistent across a year boundary (wrapped season)` | sweep 7b38017431 pinned los == 72 on a fixture whose t axis is not a day offset |
| 18 | `phenology_multi: double-cropping pixel reports two cycles` | harvest-year cycle ranking (temporal_fit.h PhenologyCycle): sweep 53365ee384 pinned 2 unrun; documented contract yields 3 distinct indices on this fixture |
| 19 | `rs:temporal_smooth E2E: dated stack to smoothed bands, reproducible` | operator declares NaN output NoData since Platform 3.0; sweep pinned -9999.0 |
| 20 | `stale reconciliation closes dead executions from checkpoint evidence` | W1-39 coverage contract: fixture plan named a step absent from the definition |


## 5. 前序终跑（#2875，树 `e4efd6c1c3`）54 条失败 → 本 track 预期处置

来源：`.build/linux-dev/build-logs/fast-suite-final/summary.json`（前序 worktree，2026-12-25 终跑：65 块 / 12925 条 = 12836 通过 / 54 失败 / 35 跳过 / 0 not_run / 0 killed / 5895.0 s）。**注意**：终跑后批次 8 又修复 6 条（W4-44、explain_step_panel、Full shell ×3、RE-2，已随 #2875 进 master）；`test_dataset_core` 的 7 条（#2865 评论 4）**不在**本清单中——预期已被 #2871（dataset_store 所有者）修复，待本机基线确认。

| # | chunk | 用例 | 预期处置 | 依据 |
| --- | --- | --- | --- | --- |
| 1 | 8 | `test_explain_step_panel::inspector host lifecycle: placeholder, reopen and no duplicate population` | expect-green | #2875 批次 8 containment 已随 master |
| 2 | 12 | `Shipped algorithm_meta sidecars agree with the registry descriptors (#707, #729)` | deferred-04 | data/processing/algorithm_meta 派生物再生成 |
| 3 | 12 | `Spatial Scientist Benchmark suite` | deferred-04 | data/benchmarks/spatial_scientist_tasks.json typed host |
| 4 | 14 | `"#r18B a live worker that stops accepting writes fails the session closed — no stale answer for the next caller"` | expect-green | #2870 已合入 |
| 5 | 14 | `http provider refuses on a thread without an event dispatcher` | expect-green | #2867 已合入 |
| 6 | 16 | `test_experiment_benchmark_r4::benchmark coverage record names every skip reason and sums to unmatched_prediction_rows (#1582)` | fix-here | #2865 语义仲裁：benchmark 词表 |
| 7 | 16 | `classification promotion maps raw values to class codes` | fix-here | #2865 platform7 夹具（generation_config） |
| 8 | 16 | `class-coded promotion without a schema is refused` | fix-here | #2865 platform7 夹具 |
| 9 | 16 | `segmentation and annotation promotion record provenance` | fix-here | #2865 platform7 夹具 |
| 10 | 16 | `bounds-only segmentation objects keep their producing asset ref (#1449)` | fix-here | #2865 platform7 夹具 |
| 11 | 17 | `Short-job drain scales without the pre-8.0 admission cliff` | expect-green | #2867 已合入（perf 用例，待本机确认） |
| 12 | 20 | `RPC golden: synthetic non-trivial warp matches captured SHA256` | expect-green | #2863 已合入 |
| 13 | 22 | `rs:infer runs an identity ONNX model end-to-end` | expect-green | #2871 已合入 |
| 14 | 22 | `RS endmember PPI ignores large sentinel NoData (#467)` | expect-green | #2871 已合入 |
| 15 | 22 | `Spectral index refuses degenerate positional duplicate bands (NBR on 4-band stack)` | expect-green | #2871 已合入 |
| 16 | 22 | `RS kmeans scale=false clusters on raw DN, scale=true on z-scores (AG5-1)` | expect-green | #2871 已合入 |
| 17 | 25 | `Generated lab documentation is in sync (zero diff)` | deferred-04 | docs/labs 再生成 |
| 18 | 28 | `cn_products: Sensor profile registry is the band-truth authority` | fix-here | #2865 cn 波段注册表/夹具同步 |
| 19 | 28 | `cn_fixtures: golden products parse to their recorded metadata` | fix-here | #2865 cn 波段注册表/夹具同步 |
| 20 | 30 | `ProjectContext default create() builds its own probe (production path)` | expect-green | #2864 已合入 |
| 21 | 31 | `QSS Empty State and Widget Contrast Analysis` | defer-scope | resources/*.qss 主题（写范围外） |
| 22 | 32 | `the documented CLI command table matches the implemented surface` | deferred-04 | docs CLI 文档表 |
| 23 | 34 | `Help ↔ registry: no phantom and no uncovered commands (#869 class)` | deferred-04 | data/help/commands.json |
| 24 | 34 | `Contract snapshot is fresh (byte-compare against live graph)` | deferred-04 | data/contracts 快照 |
| 25 | 36 | `Committed artifacts are drift-free vs a fresh compile` | deferred-04 | data/agent/scientific_recipes |
| 26 | 36 | `build wiring drift: test TUs include the Qt classes they use` | expect-green | #2868 已合入 |
| 27 | 36 | `build wiring drift: Q_OBJECT embeds have moc output available` | expect-green | #2868 已合入 |
| 28 | 38 | `Shell command ids all have help knowledge` | deferred-04 | data/help |
| 29 | 38 | `Committed reference pages match regeneration byte-for-byte (zero-diff)` | deferred-04 | docs/generated/help |
| 30 | 43 | `resume journal folds duplicates and reuses committed tiles` | fix-here | #2865 r35 resume-journal tilesReused |
| 31 | 43 | `resume journal torn tail truncates and resumes` | fix-here | #2865 r35 torn-tail |
| 32 | 43 | `resume journal content-complete unterminated tail still truncates` | fix-here | #2865 r35 unterminated-tail |
| 33 | 43 | `committed contract graph snapshot mirrors the live surface` | deferred-04 | data/contracts |
| 34 | 44 | `committed snapshots equal the fresh generation byte-for-byte` | deferred-04 | data/contracts |
| 35 | 44 | `the mission family is wired into every surface` | defer-scope | pi/** 只读 |
| 36 | 47 | `teaching_foundation_e2e: E2E: shipped labs compile, validate and match the committed artifacts` | deferred-04 | data/agent/scientific_recipes |
| 37 | 47 | `Full shell: right workbenches share tabs and temporal summary is managed` | expect-green | #2875 批次 8 containment |
| 38 | 47 | `Full shell: model device filters are truthful and status is prominent` | expect-green | #2875 批次 8 containment |
| 39 | 47 | `Full shell: icon resources are linked into the shared shell` | expect-green | #2875 批次 8 containment |
| 40 | 47 | `Full shell: work panels share control sizing and toolbox actions follow selection` | fix-here | src/gui double free（本 track 唯一 gui 修复 + wave8 用例） |
| 41 | 50 | `test_parity_restore_failsafe_r4::RE-2: truncated layout blob is dropped and the shell stays usable` | expect-green | #2875 批次 8 containment |
| 42 | 54 | `WFC-3: the data family refuses unknown flags and a trailing value flag` | expect-green | #2863 已合入 |
| 43 | 55 | `executor cancel reaches the engine and reports a cancelled outcome` | expect-green | #2867 已合入 |
| 44 | 55 | `test_r30_t07_gui::R30-T07 G3: matrix shows typed missing metrics and navigable pages` | expect-green | #2863 已合入 |
| 45 | 55 | `test_r31_t01_model_identity::R31-T01 WP15: directed unload understands package and load identities` | fix-here | #2865 r31 cachedSessionCount |
| 46 | 56 | `r32_t05_dock::"#2073: a dock without project context refuses honestly and stays recoverable"` | expect-green | #2870 已合入 |
| 47 | 56 | `r32_t05_dock::"#2074: a destroyed DataManager owner cannot be dereferenced through the dock"` | expect-green | #2870 已合入 |
| 48 | 56 | `test_operators_swarm_p2_misc::F-S-operators-rs-07-02: recode refuses palette targets outside 16-bit range` | expect-green | #2863 已合入 |
| 49 | 57 | `DatasetStore: latestAnnotationTip picks the newest chain tip [F-S-dataset-02-01]` | expect-green | #2871 已合入 |
| 50 | 60 | `test_processing_swarm_w4_44::W4-44 multidirectional hillshade validity is independent of nodata value zero` | expect-green | #2875 批次 8 产品修复 |
| 51 | 64 | `schema_drift_scan` | expect-green | #2870 已合入 |
| 52 | 64 | `test_i18n_string_audit` | defer-scope | scripts/audit_i18n_strings.py（写范围外；产品文件 #2870 已合入，可复核 src 侧改法） |
| 53 | 64 | `test_xui02_theme_scaling_bypass` | defer-scope | tools/X-UI-02/baseline.json（写范围外） |
| 54 | 64 | `test_catch_forwarding` | defer-scope | cmake/SicnuCatchAddTests.cmake discovery probe（写范围外，仅 SicnuTestEnv.cmake 可写） |

预期分布：defer-scope ×5、deferred-04 ×12、expect-green ×25、fix-here ×12（本机基线复跑为权威，预期仅为工作假设）

## 6. benchmark_runner 上游提交定位

```
ba376f60b7 Merge branch 'master' into zcode/security-output-transactions-and-contracts-202612
9024c63928 fix: Phase 6/7 review loop — close review findings across all five packages
42935bd71f fix(experiment): extend the benchmark accuracy denominator to evaluable-but-unpredicted truth rows (#2785)
153d3bc38b fix(experiment/sar/dataset/app): WP D 证据诚实性 — OCR P1 #2761 #2777 #2784 #2785 #2786 #2787 #2818 #2819
a1029d69d9 fix(sweep): dispose W4 second-wave production clusters (295 findings)
```

## 7. 本机基线全量复跑（R1）与 #2865 六组定向复现

### 7.1 全量基线（第 1/2 次全量复跑）

| 项 | 值 |
| --- | --- |
| 命令 | `python3 scripts/dev/run_fast_suite.py --max-chunk-minutes 60 --log-root .build/linux-dev/build-logs/fast-suite-baseline`（内部 ctest `-LE "SLOW\|LONG_RUN\|tier=platform" -j1 --timeout 600`） |
| 前置构建 | `cmake --build --preset linux-dev` → **`BUILD_EXIT=0 at=10:28:04`**（log `/tmp/build_c_pass2.log` 无 `FAILED:` / `error:`） |
| 结果 | **66 块 / 13156 条：13032 passed / 90 failed / 34 skipped / 0 Not Run / 0 killed**；墙钟 **5597.68 s**；`BASELINE_EXIT=1`（有失败，符合基线预期） |
| 与前序终跑（#2875，12925 条 / 54 失败）差异 | 总数 12925 → 13156（+231：合入的 7 条 PR 带来的新用例）；失败 54 → **90**：前序 54 中 **9 转绿**、**45 仍失败**；**新增 45 条**（不在前序 54 内，多为新合入代码自带用例在本机失败） |
| 跳过 | 35 → 34（合入 PR 调整了套件自带 opt-in/环境门） |
| 逐块日志 | `.build/linux-dev/build-logs/fast-suite-baseline/chunk-00.log … chunk-65.log` + `.meta.json` + `summary.json`；stdout `/tmp/baseline_c.stdout` |

前序 54 中**转绿的 9 条**（`already-fixed` 候选）：
1. `DatasetStore: latestAnnotationTip picks the newest chain tip [F-S-dataset-02-01]`（#2871）
2. `Full shell: icon resources are linked into the shared shell`
3. `Full shell: model device filters are truthful and status is prominent`
4. `Full shell: right workbenches share tabs and temporal summary is managed`
5. `http provider refuses on a thread without an event dispatcher`
6. `test_explain_step_panel::inspector host lifecycle: placeholder, reopen and no duplicate population`
7. `test_parity_restore_failsafe_r4::RE-2: truncated layout blob is dropped and the shell stays usable`
8. `test_processing_swarm_w4_44::W4-44 multidirectional hillshade validity is independent of nodata value zero`
9. `the documented CLI command table matches the implemented surface`（**表 2 #17 从 deferred 变为已转绿！**）

### 7.2 #2865 八目标定向复现（`QT_QPA_PLATFORM=offscreen ./<target>`，在 `.build/linux-dev/tests` 下）

| 目标 | exit | 汇总 | 结论 |
| --- | --- | --- | --- |
| `test_platform7_library` | 42 | 19 例中 15 passed / 4 failed（270 断言 4 failed） | 失败在 :153 :240 :290 :355，与 #2865 一致 |
| `test_sar_radiometric_state` | 0 | All tests passed | **已随 #2875 的产品修复在 master 转绿**（#2865 第 2 组 already-fixed） |
| `test_experiment_benchmark_r4` | 42 | 8 例中 7 passed / 1 failed | coverage 用例在 :269 :274 :279 :285 失败（D-010 语义仲裁） |
| `test_r31_t01_model_identity` | 42 | 1 例 0 passed / 1 failed | :192 `cachedSessionCount() == 1` 得 `2 == 1`；:195 `directedReloadA.get() != reloadA.get()` 失败（与 D-011 诊断一致） |
| `test_r35_t04_resume_store` | 42 | 14 例中 11 passed / 3 failed | :264 :278 :294 `tilesReused == 1` 得 `0`（D-009 诊断） |
| `test_cn_products` | 42 | 30 例中 29 passed / 1 failed | :1066 `pms.bands[0].hasFwhmNm` 得 false（D-020：W2b-03 裁定删除臆造 FWHM） |
| `test_cn_product_fixtures` | 42 | 3 例中 2 passed / 1 failed | :337 `band != nullptr` 得 nullptr，messages `fixture: cbers4_mux_inpe.xml` / `band: B1`（D-008） |
| `test_dataset_core` | 0 | All tests passed (539 assertions in 22 test cases) | **#2865 第 6 组 7 处失败在 master 已不复现**（`5df691737a` 等已带 `9242e16009` 的非占用文件修复） |

原始日志：`.build/evidence/r1/<target>_baseline.log`（8 份）。

### 7.3 断言原文（逐组）

### test_cn_product_fixtures — `test cases:   3 |   2 passed | 1 failed`

```
../../tests/test_cn_product_fixtures.cpp:190
...............................................................................
../../tests/test_cn_product_fixtures.cpp:337: FAILED:
  REQUIRE( band != nullptr )
with expansion:
  nullptr != nullptr
with messages:
  fixture: cbers4_mux_inpe.xml
  band: B1
===============================================================================
test cases:   3 |   2 passed | 1 failed
assertions: 275 | 274 passed | 1 failed
---
```

### test_cn_products — `test cases:   30 |   29 passed | 1 failed`

```
../../tests/test_cn_products.cpp:1046
...............................................................................
../../tests/test_cn_products.cpp:1066: FAILED:
  REQUIRE( pms.bands[0].hasFwhmNm )
with expansion:
  false
===============================================================================
test cases:   30 |   29 passed | 1 failed
assertions: 1697 | 1696 passed | 1 failed
---
```

### test_dataset_core — `All tests passed (539 assertions in 22 test cases)`

```
(no FAILED blocks)
```

### test_experiment_benchmark_r4 — `test cases:  8 |  7 passed | 1 failed`（原始日志逐字摘录，4 个 FAILED 块齐全，未手改宏包装）

原始日志 `.build/evidence/r1/test_experiment_benchmark_r4_baseline.log` 原文（含 :269、:274、:279、:285 四个失败断言，其中第 4 个 OA `0.3333... == Approx(0.5)` 在 R1 初稿摘录时曾漏贴，现已按原文补齐）：

```
-------------------------------------------------------------------------------
../../tests/test_experiment_benchmark_r4.cpp:222
...............................................................................

../../tests/test_experiment_benchmark_r4.cpp:269: FAILED:
  CHECK( coverage.value( (QString(QtPrivate::qMakeStringPrivate(u"" "matched_samples"))) ).toInteger() == 1 )
with expansion:
  2 == 1

../../tests/test_experiment_benchmark_r4.cpp:274: FAILED:
  CHECK( coverage.value( (QString(QtPrivate::qMakeStringPrivate(u"" "predictions_with_unknown_predicted_label"))) ) .toInteger() == 1 )
with expansion:
  0 == 1

../../tests/test_experiment_benchmark_r4.cpp:279: FAILED:
  CHECK( coverage.value( (QString(QtPrivate::qMakeStringPrivate(u"" "unmatched_truth_rows"))) ).toInteger() == 4 )
with expansion:
  3 == 4

../../tests/test_experiment_benchmark_r4.cpp:285: FAILED:
  CHECK( result->metrics().front().value == Catch::Approx( 0.5 ) )
with expansion:
  0.33333333333333331 == Approx( 0.5 )

```

### test_platform7_library — `test cases:  19 |  15 passed | 4 failed`

```
../../tests/test_platform7_library.cpp:126
...............................................................................
../../tests/test_platform7_library.cpp:153: FAILED:
  REQUIRE( promoted.has_value() )
with expansion:
  false
---
../../tests/test_platform7_library.cpp:218
...............................................................................
../../tests/test_platform7_library.cpp:240: FAILED:
  REQUIRE( first.has_value() )
with expansion:
  false
---
../../tests/test_platform7_library.cpp:275
...............................................................................
../../tests/test_platform7_library.cpp:290: FAILED:
  REQUIRE( promoted.has_value() )
with expansion:
  false
---
../../tests/test_platform7_library.cpp:335
...............................................................................
../../tests/test_platform7_library.cpp:355: FAILED:
  REQUIRE( promoted.has_value() )
with expansion:
  false
===============================================================================
test cases:  19 |  15 passed | 4 failed
assertions: 270 | 266 passed | 4 failed
---
```

### test_r31_t01_model_identity — `test cases:  1 |  0 passed | 1 failed`

```
../../tests/test_r31_t01_model_identity.cpp:148
...............................................................................
../../tests/test_r31_t01_model_identity.cpp:192: FAILED:
  CHECK( registry.cachedSessionCount() == 1 )
with expansion:
  2 == 1
../../tests/test_r31_t01_model_identity.cpp:195: FAILED:
  CHECK( directedReloadA.get() != reloadA.get() )
with expansion:
  0x000055f466a73b50 != 0x000055f466a73b50
===============================================================================
test cases:  1 |  0 passed | 1 failed
---
```

### test_r35_t04_resume_store — `test cases:  14 |  11 passed | 3 failed`

```
../../tests/test_r35_t04_resume_store.cpp:254
...............................................................................
../../tests/test_r35_t04_resume_store.cpp:264: FAILED:
  REQUIRE( out.result.tilesReused == 1 )
with expansion:
  0 == 1
---
../../tests/test_r35_t04_resume_store.cpp:270
...............................................................................
../../tests/test_r35_t04_resume_store.cpp:278: FAILED:
  REQUIRE( out.result.tilesReused == 1 )
with expansion:
  0 == 1
---
../../tests/test_r35_t04_resume_store.cpp:282
...............................................................................
../../tests/test_r35_t04_resume_store.cpp:294: FAILED:
  REQUIRE( out.result.tilesReused == 1 )
with expansion:
  0 == 1
===============================================================================
test cases:  14 |  11 passed | 3 failed
assertions: 312 | 309 passed | 3 failed
---
```

### test_sar_radiometric_state — `All tests passed (449 assertions in 18 test cases)`

```
(no FAILED blocks)
```

### 7.4 platform7 根因的 gdb 实证（否定 issue 正文的 `requireDraftVersion` 猜测）

- 命令：`cd .build/linux-dev/tests && QT_QPA_PLATFORM=offscreen gdb -batch -q -ex 'break annotation.cpp:185' -ex 'run "classification promotion maps raw values to class codes"' -ex 'bt 6' --args ./test_platform7_library`（日志 `.build/evidence/r1/platform7_gdb.log`）
- 断点命中栈：
  ```
  #0 sicnu::dataset::validateAnnotation() at ../../src/dataset/annotation.cpp:186
  #1 sicnu::dataset::DatasetStore::addAnnotation() at ../../src/dataset/dataset_store_samples.cpp:714
  #2 sicnu::dataset::SamplePromoter::promoteClassification() at ../../src/dataset/sample_promotion.cpp:283
  #3 CATCH2_INTERNAL_TEST_0() at ../../tests/test_platform7_library.cpp:152
  ```
- 结论：失败点在 `addAnnotation` 写库阶段的 `validateAnnotation`（`annotation.cpp:180-187`：`weak/pseudo/model-assisted annotations must record a non-empty generation_config`），**不在** `requireDraftVersion`（`isMutable()` 判定没拒绝草稿版本）。根因 = 夹具 `DraftFixture::source()` 的 `sourceDetail` 缺 `generation_config`（sweep `1c68d9ab11` 加严契约后夹具未跟进；修复已被前序 cherry-pick 时按 PR 归属剥掉）。
## 8. 构建等待期静态预判（只读；基线复跑为权威，本节只是工作假设）

每条给出"证据命令 → 预判"。`already-fixed` = 归属 PR 合入后树内已含修复；`fix-here` = 仍会红、落在本 track 写范围；`deferred-04` = 归 04。

| 条目 | 证据 | 预判 |
| --- | --- | --- |
| 表 2 归 04 或写范围外非本机可修的 16 条（含数据派生及扫描器/cmake/tools/pi 项）（#1 #2 #3 #5 #6 #8 #9 #10 #11 #12 #13 #14 #15 #16 #17 #18） | 04 worktree `GOAL.md` 写范围逐项点名；`git -C <04> status` 已在改 recipes / benchmarks / labs / 扫描器 / `SicnuCatchAddTests.cmake` / `tools/X-UI-02/baseline.json` | **deferred-owned-by-04**（D-017） |
| 表 2 #7 QSS 对比度 | `python3 -I /tmp/qss_contrast_c.py`：深色 13.45 / 7.30 / 6.46；深色头为紧凑格式（`04e997426a` 原设计），解析器为 sweep `53365ee384` 新写 | **fix-here**（测试解析器兼容两种头格式，D-019） |
| `cn_products: … band-truth authority` | sweep W2b-03 `70a6e7d9a2` 删 "fabricated Gaofen FWHM values"；`test_buildci_swarm_w2b_03.cpp:160` 钉 `CHECK_FALSE(contains("fwhm_nm"))` | **fix-here**（`test_cn_products.cpp:1066-1067` 测试对齐，D-020） |
| `cn_fixtures: golden products parse…` | `cbers.json` 为 B5–B8（W2b-03 同一裁定），golden 仍 B1–B4 | **fix-here**（golden `band_roles` 对齐，D-008） |
| T3#5 `F-S-operators-rs-07-02` recode | sweep W1-23 `d25e785fa7`（12-07）"bounds target ids"；`test_operators_swarm_w1_23.cpp:125` 对无调色板栅栏断言 70000 → `InvalidParameter`；`parseRecodeMap`（:231）先于调色板检查拒绝 | **fix-here**（`test_operators_swarm_p2_misc.cpp` 测试对齐到有界契约，待记 D-0xx） |
| T3#15 `build wiring drift: test TUs include…` | `grep -n "^#include <Q" tests/test_conversation_{fork_export,list}.cpp`：无 `<QJsonValue>`，而 :62 / :55 用 `QJsonValue::Null`；Rule 12（`test_build_wiring_drift.cpp:2882`）要求直接 include | **fix-here**（两文件各加一行） |
| T3#16 `… Q_OBJECT embeds have moc output available` | `check_embed_automoc`（:2969）逐目标判定，静态无法定论 | 待基线 INFO 列表 |
| T3#2 `WFC-3 … trailing value flag` | `src/cli/cli_commands.cpp:2647` 通用 `args[i] + " needs a value"` → `--bytes needs a value` | already-fixed（#2863）待基线确认 |
| T3#10 `http provider refuses on a thread without an event dispatcher` | `tests/test_provider_http.cpp:439` 已被 #2867 改写为 "http provider marshals worker threads onto the session dispatcher"（#2807 契约） | 旧用例名不复存在 → 待基线确认 |
| T3#30 `rs:infer runs an identity ONNX model end-to-end` | `tests/test_rs_operators.cpp:407` 仍用 `QFileInfo(__FILE__).absolutePath()`；第六波 `777055e8a7` 的迁移 hunk（→ `qEnvironmentVariable("SICNU_SOURCE_DIR") + "/tests"`）未进 master；master 的 `cmake/SicnuTestEnv.cmake:183-190` 已注入 `SICNU_SOURCE_DIR` | **fix-here**（套用该 hunk） |
| T3#27 `RS endmember PPI ignores large sentinel NoData (#467)` | 夹具有效像素恒为 (10,10,10,10)；产品 `endmember_extraction.cpp:85` 自 #2370 拒绝零方差输入 | **fix-here**（夹具给受控方差；oracle 改为"端元谱 ∈ 有效像素取值集合、绝不引用 0 号像素"，须实跑定稿） |
| T3#28 `RS kmeans scale=false…(AG5-1)` | 夹具只保证全局最优无平局，不保证初值无关（以 A、C 为初始中心会停在 {A,B}/{C,D} 局部最优） | **fix-here**（初值无关夹具或钉定 init；须实跑定稿） |
| T3#29 `Spectral index refuses degenerate positional duplicate bands` | 产品 `rs_spectral_index_operator.cpp:438-459` 的退化守卫要求两角色解析到同一波段；位置回退不再钳位后 swir2 解析为 0 → `validateBand`（:470-476）先以 "SWIR2 band 0 is out of range" 拒绝 | **fix-here**（测试对齐为 typed 拒绝且点名 SWIR2；"band 0" 泄漏内部哨兵 → OUT_OF_SCOPE P3） |
| T3#26 `DatasetStore: latestAnnotationTip picks the newest chain tip` | 当前树 `tests/test_data_swarm_w1_15.cpp:150-152` 已先 `addSamples` 再 `addAnnotation`（#2871 带入） | already-fixed 待基线确认 |
| T3#16 / #25 / #1 / #6 / #7 / #8 / #9 / #22 / #23 / #24 | 静态无法定论（GUI / perf / 退出期 SIGABRT / 扫描器） | 待基线复现后归因 |

## 9. 契约复核结论（R9–R10；20 条，逐条有据）

复核问题：#2875 把这 20 条测试的断言对齐到了"当前实现的契约"——当前实现是否即设计意图？每条给出结论（**确认当前契约** / 改回并修复产品侧）与依据。依据取自：产品源码中的契约注释、头文件的契约文档、引入该行为的提交及其自带的回归用例、测试自身对夹具变化的说明。

| # | 用例 | 结论 | 依据 |
| --- | --- | --- | --- |
| 1 | `Adversarial M3 - B06 Iteration 2` | 确认当前契约 | `src/geospatial/util/atomic_fs.h:143-147`：`recoverDatasetGroup` "Returns true if recovery was performed, false if no journal was present" —— 没有任何 refuse 语义；reader 侧闸门是另一函数 `throwIfInterruptedPublish`（R15-B B13，:124-129）。测试现断言 `recovered == true` 且 journal/备份清理（`test_adversarial_m3.cpp:369-374`）。sweep `7b38017431` 断言的是从未存在的语义 |
| 2 | `Compiled labs ≡ hand-authored reference recipes` | 确认当前契约 | 参考配方须带配方 schema 的契约字段：`tests/data/scientific_recipes/reference/lab.lab02_spectral_analysis.json` 的 `preflight.required_assets` / `required_operators` 已填充、intent 走 `goal_pattern` 词表；旧参考先于该契约（无 depends_on、空 preflight、lab-slug intent） |
| 3 | `Equivalence is asymmetric-proof: diffs are caught` | 确认当前契约 | 阳性对照需要与 #2 同样的对齐参考，否则对照比较的是参考文件的陈旧而非编译器差异 |
| 4 | `Happy path: lab02 compiles to a full ScientificRecipe` | 确认当前契约 | intent 是 harness 词表，自 `1c68d9ab11`（2026-12-09）起；由 `tests/test_mixed_swarm_w4_49.cpp:82`（`goal_pattern.intent = "ndvi"`）与 :142 "W4-49 compiler emits harness intent vocabulary" 钉定 |
| 5 | `ImageFusion Benchmark: Bounded Memory & Performance` | 确认当前契约 | 148 MiB 增长来自 GDAL 块缓存（默认 = 物理内存的 5%，随宿主内存变化）保留已写块，非产品泄漏；`tests/test_perf_fusion.cpp:123-127` 以 RAII 把缓存钉到 32 MiB 并在退出恢复。被测性质（算法自身 RSS 不随栅格尺寸增长）不变，且消除了对宿主内存的依赖 |
| 6 | `OrthorectificationDialog rapid layer switches keep only the freshest verdict (F7)` | 确认当前契约 | 夹具真实性：GTiff 只持久化能序列化进 RPCCoefficient 的完整 RPC 域，孤立键关闭即丢（`tests/test_orthorectification_dialog.cpp:377-380` 注释）；改为写完整 14 键域。"只保留最新裁定"的 oracle 不变 |
| 7 | `Quality: no dimensions provided -> neutral score` | 确认当前契约 | `src/processing/algorithms/mosaic_quality.cpp:52-54` 自 `2eb3809a08` 起明文 "No quality dimension provided: genuinely neutral 0.5, neither the best nor the worst quality evidence" |
| 8 | `RsMultiresSegmenter: Compactness vs smoothness effect` | 确认当前契约 | 直条夹具按构造无法分离两个形状项（3 == 3），原断言从未检验过它声称的性质；L 形夹具才是两项分歧的场景（`tests/test_obia_segmentation.cpp:251-258`）。oracle 增强 |
| 9 | `Spectral 11 chain: PPI table -> analysis -> sparse unmixing keeps provenance` | 确认当前契约 | `convergedFraction` 是 [0,1] 的诊断分数（`src/operators/rs/rs_sparse_unmixing_operator.h:28-29` 把它列在返回的诊断项里）；sweep `7b38017431` 的 0.5 门槛无契约依据（文档化默认 2000 it / 1e-8 下实测 0.326） |
| 10 | `Tier 1 - #783: DEM flow accumulation preserves NoData sentinel` | 确认当前契约 | `flowDirections` 以（有限）哨兵标记 NoData 元素，被遮蔽元素保持哨兵（`tests/test_e2e_open_issues.cpp:206-240` 注释 "masked cells keep the sentinel"）；sweep 断言非有限值与 #783 的议题（NoData 不得被当作山脊）无关 |
| 11 | `Tier 1 - #809: Remote GDALOpenEx HTTP timeout config` | 确认当前契约 | 上界 12 s → 30 s 的依据是探针自身声明的重试组成：2 个请求组 ×（3×1 s 连接超时 + 1.0 s + 退避）≈ 13 s 确定性（实测 12.83 s），见 `tests/test_e2e_open_issues.cpp:794-800` 注释。旧上界低于探针固有成本，任何代码健康状态下都不可能通过；30 s 仍远低于 #809 所针对的无界 TCP/GDAL 停滞 |
| 12 | `Tool catalog export stays within the context budget` | 确认当前契约 | `tests/test_catalog_size.cpp:196-206`：预算 288 → 320 KiB（约 +10%）并按同比上调下界 250 → 278 KiB；逐算子上限 6 KiB 不变（最大项 4,430 B），增长来自逐条校验描述（297,193 B / 191 算子）。回归主护栏（逐项上限 + 防缩水下界）保留 |
| 13 | `a scene without NIR blocks preflight and the session refuses to execute` | 确认当前契约 | 计划阶段拒绝 `INVALID_PLAN` 是长期契约：`draft.valid=false` 发生在任何 preflight 阶段之前（`tests/test_r28_t03_production_seams.cpp:252-300`，:43-49 注释）。sweep `53365ee384` 钉的 `PREFLIGHT_BLOCKED` 从未可达；现契约更早且更严 |
| 14 | `checkpoint publish fault point: crash between write and rename leaves no partial state (M6)` | 确认当前契约 | W1-39 覆盖契约（`3c628c6404`，2026-12-08）：检查点的 step plans 必须恰好覆盖定义；旧夹具对 2 步定义不带任何 step plan（`tests/test_execution_plane_9.cpp:1087-1089`） |
| 15 | `export and produce gating follows draft/composed readiness` | 确认当前契约 | 门控自 `a1029d69d9` 起取自活事实：导出需要已编译布局（`tests/test_r25_d_cartography_dock.cpp:84-87`：未布局时导出禁用且 tooltip 说明 "Compose"），布局后启用 |
| 16 | `oversized and unreadable candidates are typed skips` | 确认当前契约 | W1-18 加固（`71f30a8d67`，2026-12-07）起，不可读的**根**从 search 抛 typed `OpenFailed`，而不是回答一个静默的空目录；非根的不可读候选仍是跳过（`tests/test_r35_t03_data_io_catalog.cpp:286-299`）。标题里的 "typed skips" 对根目录一例已不准确（为 typed failure，更严），断言正确 |
| 17 | `phenologyThreshold keeps metrics consistent across a year boundary (wrapped season)` | 确认当前契约 | `src/processing/algorithms/temporal/temporal_fit.h:172-173`："a season that crosses the calendar-year boundary is one continuous range, not a wrapped doy window"；sweep `7b38017431` 钉的 `los == 72` 建立在一个 t 轴并非日偏移的夹具上 |
| 18 | `phenology_multi: double-cropping pixel reports two cycles` | 确认当前契约 | 收割年循环排名：`temporal_fit.h:174-179` `PhenologyCycle::seasonYear` = "harvest year = calendar year of the window END"。标题的 "two cycles" 指像素每年两熟（`c1Valid` / `c2Valid` == 1 已断言）；`cycle_count == 3` 是 2021-10 峰的窗口延伸到 2022-01-04 样本后被归入 2022 的边界产物（`tests/test_temporal_operators_ti11.cpp:399-405` 注释）。sweep `53365ee384` 钉的 2 从未可达 |
| 19 | `rs:temporal_smooth E2E: dated stack to smoothed bands, reproducible` | 确认当前契约 | 算子自 Platform 3.0（`bd96a42f01`，2026-09-05）起声明 NaN 输出 NoData：`src/operators/rs/rs_temporal_smooth_operator.cpp:395`，帮助文本 :99 / :218 "NaN gaps stay NaN"。sweep `7b38017431` 钉的 -9999.0 产品从未交付过 |
| 20 | `stale reconciliation closes dead executions from checkpoint evidence` | 确认当前契约 | 同 #14 的 W1-39 覆盖契约：旧夹具的 plan 指向定义中不存在的 step（`tests/test_mlops8_e2e.cpp:451-453`） |

汇总：**确认当前契约 20 / 改回并修复产品侧 0 / open 0**。

复核方法说明：以上依据均为静态取证（读源码/头文件/提交记录/测试自述）。其中 8 条的裁决方是后到的 sweep（`7b38017431` / `53365ee384`，2026-12-08/10 的 test-oracle 扫改）与更早或同批的产品契约之间的冲突 —— 一律以**有源码契约注释或自带回归用例的一方**为准。
### 8.1 §8 静态归因补充行（与 §8 表同 3 列结构，原稿误排到 §9 正文之后，现补表头独立成表）

| 条目 | 归因证据 | 静态判定 |
| --- | --- | --- |
| T3#23/#24 `r32_t05_dock::"#2073…"` / `"#2074…"` | 拒绝分支原有 `m_inputEdit->setPlainText( promptText )`（`a060fa3d2c`，与两条测试同提交）；sweep `64f8a43629`（2026-12-08，W4 production batch）删除该行并把 `onSendClicked` 改为"run 启动才清空"。UI 路径仍正确，程序化入口 `sendPrompt(text)` 被拒后文本无处可寻 | **fix-here**（产品侧 4 行：拒绝时若输入框为空则写回，待记 D-0xx） |
| T3#25 `schema_drift_scan` | 扫描器只认字面名为 `props` 的局部变量（`tools/schema_drift/scan_schema_drift.py:17,44`）；`notifications_tool.cpp:63` 用 `properties` → 零声明 | **fix-here**（套用第六波 `ebd2470664` 的纯改名 hunk） |
| T3#6 `test_r30_t07_gui::R30-T07 G3` | `#2164`（`512600f00a`，2026-12-17）起指标列取自已记录报告的曲线指标而非可编辑输入框（`experiment_studio_dock.cpp:1003-1019` 注释明言旧行为是缺陷）；G3 尾段仍断言旧行为（输入框改 `neverRecorded` → 整列 `missing_metric`） | **fix-here**（尾段对齐 #2164：已记录指标优先；typed-missing 改在无指标行上断言；须实跑定稿） |
| T3#1 `RPC golden: synthetic non-trivial warp matches captured SHA256` | golden `tests/data/georef/golden/synthetic_rpc_warp.sha256` 采于 `7574705dd3`（2026-08-11，CI）；其后 RPC 变换器有一串有意修复（`d9c59e5b82`、`bcf5bc5872`、`a570a04506`"RPC CRS guard, full-affine coords…atomic warp output"、`205cc3db60`、`dd4dfcce1f`、`0814523bd0`、sweep `64f8a43629`），golden 从未重采 | **fix-here（有界）**：基线后复现 → 用夹具的解析 RPC（`tests/warper_test_helpers.h:154-220`：`line = 128 + 128(P + 0.4H)`、`sample = 128 + 128(L + 0.3H)`、灰度 `(x+2y)&0xFF`）做与字节无关的几何 oracle（范围/尺寸/中心与角点像素）→ 成立则带归因重采并**把几何断言并入用例**（字节哈希不再是唯一 oracle）；不成立则是真回归，转产品归因 |
| T3#7 `ProjectContext default create() builds its own probe (production path)` | 前序 `chunk-30.log`：state 5（= `Offline`，`asset_types.h:75-87`）、`wmsServer.connections() >= 1` 失败（零连接）；`network_probe.cpp:126-152`（#2842，`c612e8dcf5`，2026-12-23）对私有/loopback 主机一律拒绝探测，除非 `SICNU_REMOTEMAP_ALLOW_PRIVATE` opt-in；测试末次改动 12-12，早于该守卫 | **fix-here**（测试侧按文档化开关 opt-in；守卫 `static const bool` 每进程只读一次 → 文件级静态初始化设置；本二进制无私有主机拒绝断言，无冲突） |
| T3#22 `"#r18B a live worker that stops accepting writes…"` | 前序 `chunk-14.log`：期望 "stopped accepting requests / write deadline"，实得 "python worker did not answer within 1500 ms (timed out)"；`QProcess::waitForBytesWritten` 只要有任意字节进管道即返回 true | **fix-here**（产品侧 drain loop：第六波 `6613ec7e51` 的 hunk；**不可整体 cherry-pick** —— 该 diff 另一半是删除 #2838 的环境白名单，只因第六波分支基于旧 master） |
| T3#9 `executor cancel reaches the engine and reports a cancelled outcome` | 前序 `chunk-55.log`："All tests passed (8 assertions)" 后退出期 `corrupted size vs. prev_size` SIGABRT，回溯 #11–17 在 `libsicnu_agent.so` 退出路径 | 待基线复现后有界定位（堆越界写，需工具；≤25 分钟） |
| T3#14 `test_r31_t01_model_identity…` | 前序 `chunk-55.log`：`cachedSessionCount() == 1` → `2 == 1`；`directedReloadA.get() != reloadA.get()` → 同一指针 | 与 D-011 诊断逐字吻合（**fix-here**） |
| T3#16 `build wiring drift: Q_OBJECT embeds have moc output available` | 前序 `chunk-36.log` 的 INFO 列表：`embedded rs_empty_state_widget.cpp touches a Q_OBJECT metaobject but test_log_panel / test_r22_workbench_log_tagfilter has AUTOMOC off`（**#2875 把它归到 #2868/QJsonValue 是误记**）。事实：`CMakeLists.txt:125` `qt_standard_project_setup(REQUIRES 6.8)` 使全项目默认 AUTOMOC ON（202612b 的 `build.ninja` 中 `test_log_panel_autogen` 21 处，二进制内含 `RsEmptyStateWidget::staticMetaObject`）；检查器（`test_build_wiring_drift.cpp:2969-2978`）把"未知"当"关闭"；触发词 `emit` 由 #2875 自身的采纳提交 `3f3a56e582` 写入该控件 TU | **fix-here**：两个目标显式 `set_target_properties(... PROPERTIES AUTOMOC ON)`（声明既有事实；不改检查器） |
| T3#15 `build wiring drift: test TUs include the Qt classes they use` | 前序 `chunk-36.log` 列表：`test_conversation_fork_export.cpp`、`test_conversation_list.cpp` 用 `QJsonValue` 而无直接 include（与静态预判一致） | **fix-here**（各加一行 `#include <QJsonValue>`） |
