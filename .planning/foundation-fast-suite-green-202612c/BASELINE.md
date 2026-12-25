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

## 7. 本机基线全量复跑（R1）— 待 Phase 0 第 7 步后回填

（占位：命令、summary.json 计数、逐条对号表、#2865 六组断言原文、35 条跳过登记）

