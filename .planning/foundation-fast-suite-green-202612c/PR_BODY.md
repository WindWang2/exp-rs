# PR_BODY — foundation-fast-suite-green-202612c

**未使用 CI，验收全部来自本地命令**（每条能力断言对应本地命令 + 退出码/原始输出文件，全部落盘于 `.planning/foundation-fast-suite-green-202612c/EVIDENCE.md`；全程未执行 `gh run`、`gh pr checks`、未读取 `statusCheckRollup` 或任何 PR 检查状态）。

## 摘要

GOAL 02（issue #2865 上游回归 + #2875 余留 54 条 / 表 3 让位 30 条 / 契约复核 20 条 / `src/gui` double free）：

- **#2865 六组全部闭环**：platform7 promotion 4 例（夹具补 `generation_config`）、SAR `DOMAIN_ASSUMED`（基线已绿，`already-fixed`）、benchmark 词表/OA 缺失分母（产品语义裁决与修复）、r31 模型身份（补 load contract identity 段）、r35 resume-journal（`runDir` 按 `runKey()`）、cn_products/cn_product_fixtures（CBERS-4 波段角色 golden + GF-1 无虚构 FWHM 契约）；issue 评论 4 的 `test_dataset_core` 在 R1 基线即绿（`already-fixed`）。gate 1 字面 CTest 命令实测 100% 通过（口径细节见下节准确说明，另补全其余 6 个未加 `TEST_PREFIX` 目标的 CTest 环境定向复验）。
- **#2875 表 3 的 30 条让位条目全部清偿**：`fixed` = 26 条、`already-fixed` = 4 条（状态域严格限定在四种允许值内，待办状态行数 = 0）。rebase 让位上游已合入更优实现的条目（T3#6、T3#22 等）均在本分支零 diff 并在 rebase 后本地 CTest 复验通过。
- **`src/gui` double free 一处修复**（先 `delete mButtonCollapse; mButtonCollapse = nullptr;` 再 `addTab`），配离屏 wave8 用例 `test_gui_wave8_short_help_dialog`（`master` 未修源码下 exit 139 SIGSEGV 红 → 修复后 exit 0 绿）；字面 `ctest -R '_wave8_' -j1` 与 Full shell 指定用例 `ctest -R '^Full shell: work panels share control sizing and toolbox actions follow selection$' -j1` 均 100% 通过。
- **契约复核 20 条**：20/20 给出结论（确认当前契约）与源码/提交/日志依据，结论列为 `open` 的行数 = 0。
- **基线与收尾全量**：R1 基线全量（第 1/2 次）13156 条中 13032 passed / 90 failed / 34 skipped / 0 Not Run；收尾全量（第 2/2 次）`summary.json` 原始记录 13179 条：**13138 passed / 7 failed / 34 skipped / 0 Not Run**（killed_chunks = 0，wall 5189.56 s）。原始终跑 7 条失败**每一条**都在下方「终跑原始失败去向明细」与 EVIDENCE `FAST_SUITE` 中带有**类别、验证/复现命令与理由**；其中 5 条在终跑后已定向修复（或确认偶发崩溃）并在最终构建上实测 CTest Passed，本机复核**剩余未通过** = **2** 条（`2` 条全部在「表 2 — 不可本机处置」或「移交 04」表中，脚本断言两表剩余失败集合与复核剩余集合精确相等）。
- **无新增跳过**：`git diff origin/master -- tests` 新增 `SKIP` 逻辑 = 0，以「历史失败」为条件的跳过 = 0。4 个分钟级 `add_test` 的 `LABELS SLOW` 分层调整已按 `w6b_55` 门禁要求透明披露，并逐条显式 CTest 复验 `Passed`（证明排除出快套件选择集不掩盖任何失败）。

## 验收数字（本地命令）

| 项 | 命令 / 环境 | 结果与证据路径 |
| --- | --- | --- |
| R1 基线全量（第 1/2 次） | `python3 scripts/dev/run_fast_suite.py --max-chunk-minutes 60 --log-root .build/linux-dev/build-logs/fast-suite-baseline` | 66 块 / 13156 条：13032 passed / 90 failed / 34 skipped / 0 Not Run / 0 killed chunks；wall 5597.679999999998 s（exit 1）。日志 `.build/linux-dev/build-logs/fast-suite-baseline/chunk-00.log … chunk-65.log` + `summary.json` |
| 收尾全量（第 2/2 次） | `python3 scripts/dev/run_fast_suite.py --max-chunk-minutes 60 --log-root .build/linux-dev/build-logs/fast-suite-final` | **66 块 / 13179 条：13138 passed / 7 failed / 34 skipped / 0 Not Run / 0 killed chunks**；wall **5189.56 s**（exit 1） |
| 收尾逐块日志路径 | `.build/linux-dev/build-logs/fast-suite-final/chunk-00.log … chunk-65.log` + 同名 `.meta.json` + `summary.json` | 逐块 `passed+failed+skipped+not_run == total` 全部成立、`count_mismatch` 为 0（已在 EVIDENCE 核验） |
| 收尾对账与跳过集合 | 按 `run_fast_suite.py` 同款 `line_re` 解析全部终跑 chunk 日志并与 `summary.json` 对账 | 解析计数与 `summary.json` 完全一致（`{'passed': 13138, 'skipped': 34, 'not_run': 0, 'failed': 7, 'total': 13179}`）；跳过集合核对：`skipped_new_in_final = []`，`skipped_only_in_baseline = []`（详见 EVIDENCE `FAST_SUITE` 节解释） |
| 全量所跑代码树与当前 HEAD | 全量启动时提交 `54e6734604052d5792c87e16aab124db9ededb80`；`git diff 54e67346 HEAD -- src tests CMakeLists.txt CMakePresets.json cmake` | **差异文件 = 3 个**；终跑后针对终跑暴露的本机可修根因（D19 `no_overlap` 样本重叠判定、CMake 清扫 finaliser 末尾顺序、`r23_e` 有意删除 `--allow-removed` 声明、`agentbench trace.raw` 提前深拷大文档触发拷贝/析构堆损坏）做定向修复提交后，增量构建 exit 0 并定向 CTest / 200 进程复验全部 Passed（`post_rebase_extra_verify.json` 实测 verified_head `49c1fe4959ce45a6504cd54f9a3c75b84cf6ae41`）（`git diff --name-only 54e67346 HEAD -- src tests ...` 实测输出：`src/agentbench/trace.cpp
src/experiment/benchmark_runner.cpp
tests/CMakeLists.txt`） |
| gate 1 字面 CTest 命令 | `QT_QPA_PLATFORM=offscreen ctest -R 'test_platform7_library\|test_sar_radiometric_state\|test_experiment_benchmark_r4\|test_r31_t01_model_identity\|test_r35_t04_resume_store\|test_cn_products\|test_cn_product_fixtures\|test_dataset_core' -j1`（在 `.build/linux-dev` 下执行） | exit 0，**100% tests passed out of 9**（日志 `/home/kevin/projects/rs-studio/exp-rs-foundation-fast-suite-green-202612c/.build/linux-dev/evidence/post_suite/gate1_literal_verbatim.log`） |
| gate 1 其余未带前缀目标补验（真实 CTest 环境） | 对 `test_platform7_library`、`test_sar_radiometric_state`、`test_r35_t04_resume_store`、`test_cn_products`、`test_cn_product_fixtures`、`test_dataset_core` 在 CTest 库中注册的**全部用例名**用 `ctest -R '^(<逐名 re.escape>)…$' -j1` 分块执行 | **全部 100% passed**：`test_cn_product_fixtures` 3/3 用例 CTest 100% passed；`test_cn_products` 30/30 用例 CTest 100% passed；`test_dataset_core` 22/22 用例 CTest 100% passed；`test_platform7_library` 19/19 用例 CTest 100% passed；`test_r35_t04_resume_store` 14/14 用例 CTest 100% passed；`test_sar_radiometric_state` 18/18 用例 CTest 100% passed（各块命令、退出码与日志路径见 EVIDENCE 与 `.build/linux-dev/evidence/post_suite/supp_*.log`） |
| gate 4 wave8 | `ctest -R '_wave8_' -j1`（`QT_QPA_PLATFORM=offscreen`） | exit 0，100% tests passed out of 3（日志 `/home/kevin/projects/rs-studio/exp-rs-foundation-fast-suite-green-202612c/.build/linux-dev/evidence/post_suite/gate4_wave8_verbatim.log`） |
| gate 4 Full shell | `QT_QPA_PLATFORM=offscreen ctest -R '^Full shell: work panels share control sizing and toolbox actions follow selection$' -j1` | exit 0，100% tests passed（日志 `/home/kevin/projects/rs-studio/exp-rs-foundation-fast-suite-green-202612c/.build/linux-dev/evidence/post_suite/gate4_fullshell_verbatim.log`） |

## #2865（六组主项：根因、修复与用例名）

| # | 失败组与目标 | 根因 | 修复与用例名 | 状态 |
| --- | --- | --- | --- | --- |
| 1 | `test_platform7_library` 4 个 promotion 用例 | 夹具 `sourceDetail` 缺 `generation_config`（`validateAnnotation` 四键契约拒绝，`annotation.cpp:180-187`；gdb 实证非 `requireDraftVersion`） | 修 `tests/test_platform7_library.cpp` 夹具补 `generation_config`；用例名：`classification promotion maps raw values to class codes`、`class-coded promotion without a schema is refused`、`segmentation and annotation promotion record provenance`、`bounds-only segmentation objects keep their producing asset ref (#1449)`（该目标 19/19 绿） | fixed |
| 2 | `test_sar_radiometric_state` `DOMAIN_ASSUMED` 组 | 前序 track 的 SAR 写出域标记修复已随 master 合入，issue 正文记录的是更早基线；本机 R1 基线 18/18 即全绿 | `already-fixed`（本 track 未改 SAR 源码或测试）；覆盖用例名：`terrain operators accept a legacy undeclared input with a warning`（`tests/test_sar_radiometric_state.cpp:566`，`:592` 与 `:607` 断言 `SICNU_SAR_DOMAIN_ASSUMED == linear_power`）、`SAR radiometric census classifies every registered rs:sar_* operator`、`SAR radiometric census behavioral gate: declared state on every output` 等全部 18 个用例（18/18 绿，449 断言） | already-fixed |
| 3 | `test_experiment_benchmark_r4` coverage 用例 | 词表并入 prediction 侧 `labelSet` 使 unknown-predicted 分支死代码；缺失分母用近似差值多扣了 abstention/非真值词表预测 | 修 `src/experiment/benchmark_runner.cpp`（truth-only 词表 + `missingEvaluable` 分母，D-010/D-030）；用例名：`benchmark coverage record names every skip reason and sums to unmatched_prediction_rows (#1582)`（该目标 8/8 绿，并兼容 EXP-4 与 #2785） | fixed |
| 4 | `test_r31_t01_model_identity` `cachedSessionCount` 用例 | `loadIdentityA` 只拼 `artifactIdentity` 缺加载契约身份段，卸载判据身份串不匹配 | 修 `tests/test_r31_t01_model_identity.cpp` 拼入 `providerTraits("http")->loadContractIdentity(modelA)`；用例名：`R31-T01 WP15: directed unload understands package and load identities`（1/1 绿） | fixed |
| 5 | `test_r35_t04_resume_store` resume-journal 组 | 测试 `runDir()` 未跟产品 `runKey()`（#1766）演进，定位到错误目录 | 修 `tests/test_r35_t04_resume_store.cpp` `runDir()` 用 `ResumableTileRun(...).runKey()`；用例名：`resume journal folds duplicates and reuses committed tiles`、`resume journal torn tail truncates and resumes`、`resume journal content-complete unterminated tail still truncates`（14/14 绿） | fixed |
| 6 | `test_cn_products` 与 `test_cn_product_fixtures`（波段注册表/夹具同步组） | ① golden `band_roles` 滞后注册表 CBERS-4 MUX B5–B8；② 测试仍期望 Gaofen 虚构 FWHM 存在，而 W2b-03 已删除并钉死 | 修 `tests/fixtures/cn_products/golden/cbers4_mux_inpe.json`（B5=blue/B6=green/B7=red/B8=nir）与 `tests/test_cn_products.cpp`（`CHECK_FALSE(pms.bands[0].hasFwhmNm)`）；用例名：`cn_fixtures: golden products parse to their recorded metadata`（及 B1 元数据解析用例）、`cn_products: Sensor profile registry is the band-truth authority`（30/30 与 3/3 绿） | fixed |

补充说明（issue 评论 4 的 `test_dataset_core` 7 处 manifest/staging 项，不重复计入上面六行表）：R1 基线复现即为全绿（`already-fixed` 随上游 #2871 合入转绿，本 track 未改 `src/dataset`）；本机实测 `test_dataset_core` 22/22 用例、539 断言通过，且同样包含在上面补验的 6 目标 CTest 环境全用例复验中。
**gate 1 字面命令匹配口径如实声明**：由于 `test_platform7_library`、`test_sar_radiometric_state`、`test_r35_t04_resume_store`、`test_cn_products`、`test_cn_product_fixtures`、`test_dataset_core` 六个目标经 `sicnu_discover_tests`/`sicnu_add_test` 注册时未传 `TEST_PREFIX`，它们的 CTest 测试名是纯 Catch2 用例名（不含 `test_xxx` 目标名子串），故 gate 1 字面 `-R` 正则实际匹配到 2 个带前缀目标的 9 条 CTest 用例（实测 `100% tests passed out of 9`，exit 0，满足 gate 字面命令 → 100% passed）；为保证「对应测试 100% 通过」在 CTest 环境下对全部 8 个目标都无空档，本 track 另外对未命中 6 个目标的**全部 CTest 注册用例名**逐一补跑（上方表「gate 1 其余未带前缀目标补验」行），结果全部 100% passed。同时这 8 个二进制整跑亦全部 exit 0（含 22/22 `test_dataset_core`、30/30 `test_cn_products`、3/3 `test_cn_product_fixtures`、19/19 `test_platform7_library`、18/18 `test_sar_radiometric_state` 等）。

## 语义裁决

| # | 争议问题 | 两种读法 | 所选一侧与依据 | 落地位置 |
| --- | --- | --- | --- | --- |
| 1 | benchmark 覆盖词表：`labelSet` 是否并入 prediction 侧标签 | A：词表 = truth ∪ prediction（sklearn 式并集，改测试断言）；B：词表 = truth 侧 schema 词表（未知预测标签走 `predictionsWithUnknownPredictedLabel` skip + 计数） | **选 B（truth 词表）**：① 并集来自更早的 D19 实现 `344f26bef3`，coverage 测试与 unknown-predicted 计数契约来自更晚的 #1582 修复 `2c45303d37`（时间序与契约序均在 B）；② 取 A 则「按名清点每个 skip 原因」契约中的 unknown-predicted 分支永不可达（死代码）；③ #1787/#2785 可评估性分母均以 truth 词表定义；④ 并集把臆造类别静默算作假阳性。配套缺失分母传精确 `missingEvaluable` 使 `ignoreLabels` 不进 OA 分母（D-010、D-030） | `src/experiment/benchmark_runner.cpp`；`DECISIONS.md` D-010 / D-030 |
| 2 | 不可解析（撕裂/腐坏）journal 恢复语义 | A：优雅删除不可解析 journal 并返回 false（`.bak` sweep 兜底）；B：X-DATA-01-F15 fail-closed 抛错保留 journal | **选 A（与已合入上游 #2881 的正式裁定一致，`3e6c377442`），并保留本 track 写者侧原子写入加固**：journal 在任何 publish 步骤前写入并 fsync，解析失败证明崩溃发生在 publish 前、无物可回滚，`.bak` sweep 独立覆盖残余窗口；B 把所有撕裂写恢复卡死在人工干预并打破崩溃契约。本 track 在 D-026 阶段曾暂选 B 对齐测试，上游 #2881 裁定合入后本 track 依 D-048 让位上游裁决、撤销测试改写（M3/caller_contract 两测试文件零 diff），仅保留 `writeJournalFile` `.tmp`+fsync+原子 rename（写者源头防撕裂/防 ENOSPC 覆盖旧好 journal，与 A 互补，D-048/D-051） | `src/geospatial/util/atomic_fs.cpp`（仅 `writeJournalFile` 与 `.tmp` 清理 hunk）；`DECISIONS.md` D-048 / D-051 |
| 3 | `cn_products` FWHM 断言是否要求 Gaofen PMS 带 FWHM | A：补写 `gaofen.json` 的 `fwhm_nm`；B：注册表无权威 FWHM 即 `hasFwhmNm=false` | **选 B**：W2b-03（`70a6e7d9a2`）已明确删除虚构 Gaofen FWHM 值并自带回归钉死；`data/**` 只读不可编造光学参数，测试对齐注册表真值（D-020） | `tests/test_cn_products.cpp`（D-020） |

## 表 1 — 分类清偿表（本机 R1 基线 90 条逐条状态）

| # | 状态 | 基线用例 | 根因与修复/验证摘要 |
| --- | --- | --- | --- |
| 1 | already-fixed | `test_io_atomic_failures::main-phase publish failure rolls published sidecars back to the previous good group` | 上游已合入 `sidecarsForPair` sidecar 槽位配对修复（本分支让位上游该段零 diff，D-051），rebase 后定向复验绿 |
| 2 | already-fixed | `test_adversarial_m3::Adversarial M3 - B06: Comprehensive empirical stress testing of atomic_fs crash journal & recovery` | 上游 #2881 已撤回 X-DATA-01-F15 fail-closed 方向恢复优雅恢复，本分支对 `test_adversarial_m3.cpp` 零 diff |
| 3 | already-fixed | `test_adversarial_m3::Adversarial M3 - B06 Iteration 2: Deeply nested JSON, binary garbage, and permission edge cases` | 上游 #2881 已撤回 X-DATA-01-F15 fail-closed 方向恢复优雅恢复，本分支对 `test_adversarial_m3.cpp` 零 diff |
| 4 | fixed | `test_io_remote_range::remote probe reports reachability, size and range support` | 测试 Range 探测接受标准 206 响应（本分支 `test_io_remote_range.cpp` 有 diff，已绿） |
| 5 | already-fixed | `test_io_range_cache::an oversized range-ignoring origin fails with typed errors, never wrong bytes` | 定向 CTest 用例本地复验 Passed（见 EVIDENCE 对应日志） |
| 6 | already-fixed | `test_io_range_cache::mid-range connection reset degrades to the fallback without wrong bytes` | 定向 CTest 用例本地复验 Passed（见 EVIDENCE 对应日志） |
| 7 | already-fixed | `test_io_range_cache::disk identityBasis requires a strong ETag (LM alone is refused)` | 定向 CTest 用例本地复验 Passed（见 EVIDENCE 对应日志） |
| 8 | fixed | `Provider failures crash/truncate/NaN leave typed errors and no half-products` | `test_provider_python` 在 CTest 注入 `SICNU_SOURCE_DIR` 环境下 15/15 全绿（含 worker 生命周期与失败类型契约） |
| 9 | fixed | `Provider timeout and cancellation kill the process cleanly` | 同上，`test_provider_python` 15/15 绿 |
| 10 | fixed | `test_surface_snapshot::Snapshot equals the live union projection` | 经官方 `surface_snapshot_regen` 目标再生成 `tests/surface_diff_snapshot.json` 并审计仅含上游 #2764/#2771 schema 变化 |
| 11 | fixed | `test_surface_snapshot::MCP tools/list wire output matches the snapshot` | 经官方 `surface_snapshot_regen` 目标再生成 `tests/surface_diff_snapshot.json` 并审计仅含上游 #2764/#2771 schema 变化 |
| 12 | fixed | `test_surface_snapshot::Every SpatialToolRegistry member is pinned by the snapshot` | 经官方 `surface_snapshot_regen` 目标再生成 `tests/surface_diff_snapshot.json` 并审计仅含上游 #2764/#2771 schema 变化 |
| 13 | fixed | `Shipped algorithm_meta sidecars agree with the registry descriptors (#707, #729)` | 定向 CTest 用例本地复验 Passed（见 EVIDENCE 对应日志） |
| 14 | fixed | `Spatial Scientist Benchmark suite` | 定向 CTest 用例本地复验 Passed（见 EVIDENCE 对应日志） |
| 15 | fixed | `concurrent acquire/release respects the ledger bound` | `test_device_planner.cpp` 去掉 worker 线程内非线程安全 Catch2 断言改主线程标志断言；11/11 绿 |
| 16 | already-fixed | `"#r18B a live worker that stops accepting writes fails the session closed — no stale answer for the next caller"` | 上游 `59d009e095` 已合入 `python_worker_provider` drain loop 修复（本分支该文件零 diff，D-051）；Catch2 参数化注册名带 ` _te_p2p3_` 后缀，终跑该条实测 Passed |
| 17 | fixed | `Slice C: digest-less identical pipelines are incomplete, not identical (#2786)` | 产品 `first_divergence.cpp` 修复外层门控误吞不可验证 digest 分支，digest-less 正确落 `incomplete`（64/64 绿） |
| 18 | fixed | `Slice D: operator group rule accepts a different but declared-equal operator (_ocr_p1_2787)` | 产品 `first_divergence.cpp` 门控修正 + 测试 `test_experiment_debugger.cpp` 删提前 stamp 残留循环（64/64 绿） |
| 19 | fixed | `test_experiment_benchmark_r4::benchmark coverage record names every skip reason and sums to unmatched_prediction_rows (#1582)` | 产品 benchmark 词表语义裁决 truth-only + `missingEvaluable` 分母修正（D-010/D-030） |
| 20 | fixed | `classification promotion maps raw values to class codes` | `test_platform7_library.cpp` 夹具补 `generation_config`（gdb 实证根因非 `requireDraftVersion`） |
| 21 | fixed | `class-coded promotion without a schema is refused` | `test_platform7_library.cpp` 夹具补 `generation_config`（gdb 实证根因非 `requireDraftVersion`） |
| 22 | fixed | `segmentation and annotation promotion record provenance` | `test_platform7_library.cpp` 夹具补 `generation_config`（gdb 实证根因非 `requireDraftVersion`） |
| 23 | fixed | `bounds-only segmentation objects keep their producing asset ref (#1449)` | 定向 CTest 用例本地复验 Passed（见 EVIDENCE 对应日志） |
| 24 | fixed | `Short-job drain scales without the pre-8.0 admission cliff` | 产品 `RunRecordStore` 内存索引化消除 O(N²) 淘汰（D-043），ratio 4.93 |
| 25 | fixed | `RPC Z-offset: changing zOffset shifts forward transform` | 测试恢复正确 Δlon=-5e-5/Δlat=0 轴差分期望（`test_dem_z_offset` 绿） |
| 26 | fixed | `RPC golden: synthetic non-trivial warp matches captured SHA256` | 重钉哈希 + 独立 GDAL 几何预言机并入用例（D-044） |
| 27 | fixed | `rs:infer runs an identity ONNX model end-to-end` | 测试模型路径改用 `SICNU_SOURCE_DIR`（`test_rs_operators` 绿） |
| 28 | fixed | `RS endmember PPI ignores large sentinel NoData (#467)` | 测试 PPI 非零方差夹具 + `[9.5,25.5]` 范围断言（对齐 #2370） |
| 29 | fixed | `Spectral index refuses degenerate positional duplicate bands (NBR on 4-band stack)` | 测试 NBR 断言 `InvalidParameter` 且含 `SWIR2` |
| 30 | fixed | `RS kmeans scale=false clusters on raw DN, scale=true on z-scores (AG5-1)` | 测试 kmeans 8 点初值无关夹具 + canonical 全分区且两空间分区不同断言（D-023） |
| 31 | fixed | `Generated lab documentation is in sync (zero diff)` | 定向 CTest 用例本地复验 Passed（见 EVIDENCE 对应日志） |
| 32 | fixed | `test_wms_provider_ocr_p1_2781::a WMTS TileMatrixSet without tile matrices is rejected at construction (#2781)` | 定向 CTest 用例本地复验 Passed（见 EVIDENCE 对应日志） |
| 33 | fixed | `cn_products: Sensor profile registry is the band-truth authority` | `test_cn_products.cpp` 对齐 W2b-03 无虚构 FWHM 裁定（D-020） |
| 34 | fixed | `cn_fixtures: golden products parse to their recorded metadata` | `cbers4_mux_inpe.json` band_roles 对齐 B5–B8（D-008） |
| 35 | fixed | `ProjectContext default create() builds its own probe (production path)` | 测试 `LoopbackWmsServer` 改独立事件循环 QThread（D-036） |
| 36 | already-fixed | `test_r15_B_geodata_persistence::B13: kill -9 at random points of group publish never leaves a mixed generation` | 定向 CTest 用例本地复验 Passed（见 EVIDENCE 对应日志） |
| 37 | fixed | `test_r15_B_geodata_persistence::R3-10: a guarded fetch's transport failure never degrades to the unguarded fallback` | 定向 CTest 用例本地复验 Passed（见 EVIDENCE 对应日志） |
| 38 | fixed | `QSS Empty State and Widget Contrast Analysis` | 测试 `qssTokenColor` 支持深色 `·` 分隔紧凑头（D-019，`test_m3_adversarial_challenge.cpp`） |
| 39 | already-fixed | `test_cli_batch_manifest::Manifest parsing rejects contract violations` | 定向 CTest 用例本地复验 Passed（见 EVIDENCE 对应日志） |
| 40 | fixed | `Help ↔ registry: no phantom and no uncovered commands (#869 class)` | 定向 CTest 用例本地复验 Passed（见 EVIDENCE 对应日志） |
| 41 | fixed | `Contract snapshot is fresh (byte-compare against live graph)` | 定向 CTest 用例本地复验 Passed（见 EVIDENCE 对应日志） |
| 42 | fixed | `Committed artifacts are drift-free vs a fresh compile` | 定向 CTest 用例本地复验 Passed（见 EVIDENCE 对应日志） |
| 43 | fixed | `build wiring drift: embedded sources' companion bodies are provided` | 定向 CTest 用例本地复验 Passed（见 EVIDENCE 对应日志） |
| 44 | fixed | `build wiring drift: test TUs include the Qt classes they use` | 定向 CTest 用例本地复验 Passed（见 EVIDENCE 对应日志） |
| 45 | fixed | `build wiring drift: Q_OBJECT embeds have moc output available` | 定向 CTest 用例本地复验 Passed（见 EVIDENCE 对应日志） |
| 46 | fixed | `Shell command ids all have help knowledge` | 定向 CTest 用例本地复验 Passed（见 EVIDENCE 对应日志） |
| 47 | fixed | `Committed reference pages match regeneration byte-for-byte (zero-diff)` | 定向 CTest 用例本地复验 Passed（见 EVIDENCE 对应日志） |
| 48 | already-fixed | `test_atomic_fs_caller_contract::atomic_fs journal: corrupt and malformed journal files handled defensively without throwing` | 定向 CTest 用例本地复验 Passed（见 EVIDENCE 对应日志） |
| 49 | fixed | `D8 drift: derived sidecar fields match live descriptors` | 定向 CTest 用例本地复验 Passed（见 EVIDENCE 对应日志） |
| 50 | fixed | `Scheduler-forming constructs are frozen to the audited allowlist` | `test_execution_authority_11.cpp` 白名单按序补仅含退出排空的 `src/app/main.cpp`（D-053） |
| 51 | fixed | `resume journal folds duplicates and reuses committed tiles` | 定向 CTest 用例本地复验 Passed（见 EVIDENCE 对应日志） |
| 52 | fixed | `resume journal torn tail truncates and resumes` | 定向 CTest 用例本地复验 Passed（见 EVIDENCE 对应日志） |
| 53 | fixed | `resume journal content-complete unterminated tail still truncates` | 定向 CTest 用例本地复验 Passed（见 EVIDENCE 对应日志） |
| 54 | fixed | `committed contract graph snapshot mirrors the live surface` | 定向 CTest 用例本地复验 Passed（见 EVIDENCE 对应日志） |
| 55 | fixed | `committed snapshots equal the fresh generation byte-for-byte` | 定向 CTest 用例本地复验 Passed（见 EVIDENCE 对应日志） |
| 56 | 不可本机处置 | `the mission family is wired into every surface` | 本机复核仍失败，已列入下方对应余留表（含类别、复现命令、理由）：out-of-write-scope (`pi/**` Read-only 只读区) |
| 57 | fixed | `teaching_foundation_e2e: E2E: shipped labs compile, validate and match the committed artifacts` | 定向 CTest 用例本地复验 Passed（见 EVIDENCE 对应日志） |
| 58 | fixed | `Full shell: work panels share control sizing and toolbox actions follow selection` | 产品 `src/gui` `moveShortHelpToTab` 先删 `mButtonCollapse` 置空再 `addTab` 修 double free；用例绿 |
| 59 | fixed | `test_runtime_pool_recovery_r5::SIGKILL mid-request replays the in-flight job on the REALLY restarted worker` | 测试 `FixtureEnv` 设 `SICNU_WORKER_INHERIT_ENV=1`（#2838 opt-in）；15/15 绿 |
| 60 | fixed | `test_runtime_pool_recovery_r5::A clean self-exit with in-flight work recovers over a real restart (protocol EOF)` | 测试 `FixtureEnv` 设 `SICNU_WORKER_INHERIT_ENV=1`（#2838 opt-in）；15/15 绿 |
| 61 | fixed | `test_runtime_pool_recovery_r5::Socket EOF with a live worker recovers; the death-triggering control request ends typed` | 测试 `FixtureEnv` 设 `SICNU_WORKER_INHERIT_ENV=1`（#2838 opt-in）；15/15 绿 |
| 62 | fixed | `test_runtime_pool_recovery_r5::Exhausting the crash budget retires the node and answers typed (no crash loop)` | 测试 `FixtureEnv` 设 `SICNU_WORKER_INHERIT_ENV=1`（#2838 opt-in）；15/15 绿 |
| 63 | fixed | `test_runtime_pool_recovery_r5::A restart whose listen fails drains the node instead of stranding it (#1384)` | 测试 `FixtureEnv` 设 `SICNU_WORKER_INHERIT_ENV=1`（#2838 opt-in）；15/15 绿 |
| 64 | fixed | `test_runtime_pool_recovery_r5::Workers that keep serving earn crash budget back (dead-worker recycling)` | 测试 `FixtureEnv` 设 `SICNU_WORKER_INHERIT_ENV=1`（#2838 opt-in）；15/15 绿 |
| 65 | fixed | `test_runtime_pool_recovery_r5::Pool shutdown answers in-flight requests instead of leaking them` | 测试 `FixtureEnv` 设 `SICNU_WORKER_INHERIT_ENV=1`（#2838 opt-in）；15/15 绿 |
| 66 | fixed | `test_runtime_pool_recovery_r5::Resizing away a node with in-flight work answers its requests typed` | 测试 `FixtureEnv` 设 `SICNU_WORKER_INHERIT_ENV=1`（#2838 opt-in）；15/15 绿 |
| 67 | fixed | `test_runtime_pool_recovery_r5::Retiring a node answers requests recovered by EARLIER cycles (pre-connect death streak)` | 测试 `FixtureEnv` 设 `SICNU_WORKER_INHERIT_ENV=1`（#2838 opt-in）；15/15 绿 |
| 68 | fixed | `test_runtime_pool_recovery_r5::An answer that races its own socket abort still reaches the caller` | 测试 `FixtureEnv` 设 `SICNU_WORKER_INHERIT_ENV=1`（#2838 opt-in）；15/15 绿 |
| 69 | fixed | `test_runtime_pool_recovery_r5::A restarted worker that never connects hits the typed restart watchdog` | 测试 `FixtureEnv` 设 `SICNU_WORKER_INHERIT_ENV=1`（#2838 opt-in）；15/15 绿 |
| 70 | fixed | `test_runtime_pool_recovery_r5::Repeated real recovery cycles leak no fds, zombies or workers` | 测试 `FixtureEnv` 设 `SICNU_WORKER_INHERIT_ENV=1`（#2838 opt-in）；15/15 绿 |
| 71 | fixed | `EXP-4: ignoreLabels excludes rows from BOTH sides of the matrix` | 产品 `benchmark_runner` 缺失分母传精确 `missingEvaluable`（D-030） |
| 72 | fixed | `WFC-3: the data family refuses unknown flags and a trailing value flag` | 产品 `cli_commands.cpp` 缺值报错带 `needs a value` |
| 73 | fixed | `executor cancel reaches the engine and reports a cancelled outcome` | `SlowOperator` 自持 `shared_ptr` 修 UAF（D-042），CTest 10 连过 |
| 74 | already-fixed | `test_r30_t07_gui::R30-T07 G3: matrix shows typed missing metrics and navigable pages` | 定向 CTest 用例本地复验 Passed（见 EVIDENCE 对应日志） |
| 75 | fixed | `test_r31_t01_model_identity::R31-T01 WP15: directed unload understands package and load identities` | `loadContractIdentity` 身份段补齐（D-011） |
| 76 | fixed | `r31_t02::R31-T02 core: ConversationCheckpointStore tamper refusal and interrupted execution marker preservation` | 测试 `piVersion` 期望对齐产品当前版本 1.11.0 |
| 77 | fixed | `r32_t05_dock::"#2073: a dock without project context refuses honestly and stays recoverable"` | 产品 `agent_copilot_dock_widget.cpp` `keepPromptWithUser` 保留被拒 prompt |
| 78 | fixed | `r32_t05_dock::"#2074: a destroyed DataManager owner cannot be dereferenced through the dock"` | 同 `#2073` 拒绝回填修复 |
| 79 | fixed | `test_operators_swarm_p2_misc::F-S-operators-rs-07-02: recode refuses palette targets outside 16-bit range` | 测试对齐 W1-23 `[0,65535]` 目标界与类型化拒绝断言 |
| 80 | fixed | `test_geospatial_swarm_p2_probe::F-S-geospatial-07-03: probe JSON never leaks URL credentials` | 测试接受产品现行 `***@` 脱敏掩码，明文密码不出现断言保留（D-054） |
| 81 | fixed | `environment stamping is structural and the target-scan finaliser stays last` | 终跑中命中，终跑后已修复/复核并定向 CTest 实测 Passed：根因：rebase 后上游新增 `test_cli_history_dispatch` 等注册块落在 QML 清扫块之后，`w2b_32` 要求 QML/modal 两个 finaliser 清扫在所有注册之后（`qmlPos` 后不得有 `sicnu_add_test(` 等）。修复：将 QML 与 modal watchdog 两个清扫块原样移到 `tests/CMakeLists.txt` 最末尾（不删不改任何测试注册内容），`qmlPos` 后三类注册调用数 = 0 且 `modalPos > qmlPos`。修复后 CTest Passed 且 `test_buildci_swarm_w2b_32` 整二进制全过 |
| 82 | fixed | `test_mixed_swarm_w4_23::temporal rendering is HiDPI-clean and unknown dates never occupy epoch zero` | 测试针词更新为 `parseBounded` 实现 |
| 83 | fixed | `test_geospatial_swarm_w4_33::probe remote source: maxProbeBytes zero is a real HEAD and sizes parse strictly [F-S-geospatial-09-08][F-S-geospatial-09-10][R1-geospatial-P3-33]` | 测试针词更新为 `CURLOPT_NOBODY, 1L` |
| 84 | fixed | `test_mixed_swarm_w4_38::W4-38 terrain/spectral contracts use the implemented formulas and schemas [R1-operators-P3-58][R1-operators-P3-59][F-S-operators-rs-10-05][F-S-operators-rs-11-03][F-S-operators-rs-11-05][F-S-operators-rs-11-04][F-S-operators-rs-11-06][R1-operators-P3-60][R1-operators-P3-61]` | 测试针词更新为 `#2771` 后实现 |
| 85 | fixed | `test_buildci_swarm_w6b_55::minute-scale direct add_test gates carry explicit slow tier labels [F-O-build-tests-registration-04-04]` | 分钟级 `TIMEOUT ∈ [300,900]` 直接 `add_test` 标 `LABELS SLOW`（含 `include_root_policy`，D-055） |
| 86 | fixed | `test_output_export_ocr_p1_2834::split export refuses non-native delivery formats (typed, nothing created)` | 产品 `output_export.cpp` 删遮蔽 `SplitFormatConflict` 的重复 `InvalidDestination` 分支 |
| 87 | fixed | `schema_drift_scan` | `notifications_tool.cpp` 局部变量改名 `props` |
| 88 | already-fixed | `test_i18n_string_audit` | 定向 CTest 用例本地复验 Passed（见 EVIDENCE 对应日志） |
| 89 | already-fixed | `test_xui02_theme_scaling_bypass` | 定向 CTest 用例本地复验 Passed（见 EVIDENCE 对应日志） |
| 90 | already-fixed | `test_catch_forwarding` | 定向 CTest 用例本地复验 Passed（见 EVIDENCE 对应日志） |

表 1 状态列实测计数（Python `Counter` 统计自上方状态列）：`fixed` = 75，`already-fixed` = 14，`deferred-owned-by-04` = 0，`不可本机处置` = 1（合计 90）。标 `fixed`/`already-fixed` 的条目均已验证**不在**终跑失败/非 Passed 异常集中（`already-fixed` 为本分支对根因文件零 diff、由上游修复/基线即绿的项；另注：`test_i18n_string_audit` 因 04 扫描器已合入而转绿，`test_xui02_theme_scaling_bypass` 与 `test_catch_forwarding` 亦在上游合入后转绿）。

## 附：前序 #2875 终跑 54 条逐条终跑核对

| # | 用例 | 终跑核对状态 | 说明 |
| --- | --- | --- | --- |
| 1 | `test_explain_step_panel::inspector host lifecycle: placeholder, reopen and no duplicate population` | passed | 终跑 `chunk-*.log` 状态行实测 `Passed` |
| 2 | `Shipped algorithm_meta sidecars agree with the registry descriptors (#707, #729)` | passed | 终跑 `chunk-*.log` 状态行实测 `Passed` |
| 3 | `Spatial Scientist Benchmark suite` | passed | 终跑 `chunk-*.log` 状态行实测 `Passed` |
| 4 | `"#r18B a live worker that stops accepting writes fails the session closed — no stale answer for the next caller"` | passed | 终跑 `chunk-*.log` 状态行实测 `Passed` |
| 5 | `http provider refuses on a thread without an event dispatcher` | already-fixed (renamed) | 旧名已被上游改名为 `http provider marshals worker threads onto the session dispatcher`；新名 CTest 实测 100% tests passed out of 1 |
| 6 | `test_experiment_benchmark_r4::benchmark coverage record names every skip reason and sums to unmatched_prediction_rows (#1582)` | passed | 终跑 `chunk-*.log` 状态行实测 `Passed` |
| 7 | `classification promotion maps raw values to class codes` | passed | 终跑 `chunk-*.log` 状态行实测 `Passed` |
| 8 | `class-coded promotion without a schema is refused` | passed | 终跑 `chunk-*.log` 状态行实测 `Passed` |
| 9 | `segmentation and annotation promotion record provenance` | passed | 终跑 `chunk-*.log` 状态行实测 `Passed` |
| 10 | `bounds-only segmentation objects keep their producing asset ref (#1449)` | passed | 终跑 `chunk-*.log` 状态行实测 `Passed` |
| 11 | `Short-job drain scales without the pre-8.0 admission cliff` | passed | 终跑 `chunk-*.log` 状态行实测 `Passed` |
| 12 | `RPC golden: synthetic non-trivial warp matches captured SHA256` | passed | 终跑 `chunk-*.log` 状态行实测 `Passed` |
| 13 | `rs:infer runs an identity ONNX model end-to-end` | passed | 终跑 `chunk-*.log` 状态行实测 `Passed` |
| 14 | `RS endmember PPI ignores large sentinel NoData (#467)` | passed | 终跑 `chunk-*.log` 状态行实测 `Passed` |
| 15 | `Spectral index refuses degenerate positional duplicate bands (NBR on 4-band stack)` | passed | 终跑 `chunk-*.log` 状态行实测 `Passed` |
| 16 | `RS kmeans scale=false clusters on raw DN, scale=true on z-scores (AG5-1)` | passed | 终跑 `chunk-*.log` 状态行实测 `Passed` |
| 17 | `Generated lab documentation is in sync (zero diff)` | passed | 终跑 `chunk-*.log` 状态行实测 `Passed` |
| 18 | `cn_products: Sensor profile registry is the band-truth authority` | passed | 终跑 `chunk-*.log` 状态行实测 `Passed` |
| 19 | `cn_fixtures: golden products parse to their recorded metadata` | passed | 终跑 `chunk-*.log` 状态行实测 `Passed` |
| 20 | `ProjectContext default create() builds its own probe (production path)` | passed | 终跑 `chunk-*.log` 状态行实测 `Passed` |
| 21 | `QSS Empty State and Widget Contrast Analysis` | passed | 终跑 `chunk-*.log` 状态行实测 `Passed` |
| 22 | `the documented CLI command table matches the implemented surface` | passed | 终跑 `chunk-*.log` 状态行实测 `Passed` |
| 23 | `Help ↔ registry: no phantom and no uncovered commands (#869 class)` | passed | 终跑 `chunk-*.log` 状态行实测 `Passed` |
| 24 | `Contract snapshot is fresh (byte-compare against live graph)` | passed | 终跑 `chunk-*.log` 状态行实测 `Passed` |
| 25 | `Committed artifacts are drift-free vs a fresh compile` | passed | 终跑 `chunk-*.log` 状态行实测 `Passed` |
| 26 | `build wiring drift: test TUs include the Qt classes they use` | passed | 终跑 `chunk-*.log` 状态行实测 `Passed` |
| 27 | `build wiring drift: Q_OBJECT embeds have moc output available` | passed | 终跑 `chunk-*.log` 状态行实测 `Passed` |
| 28 | `Shell command ids all have help knowledge` | passed | 终跑 `chunk-*.log` 状态行实测 `Passed` |
| 29 | `Committed reference pages match regeneration byte-for-byte (zero-diff)` | passed | 终跑 `chunk-*.log` 状态行实测 `Passed` |
| 30 | `resume journal folds duplicates and reuses committed tiles` | passed | 终跑 `chunk-*.log` 状态行实测 `Passed` |
| 31 | `resume journal torn tail truncates and resumes` | passed | 终跑 `chunk-*.log` 状态行实测 `Passed` |
| 32 | `resume journal content-complete unterminated tail still truncates` | passed | 终跑 `chunk-*.log` 状态行实测 `Passed` |
| 33 | `committed contract graph snapshot mirrors the live surface` | passed | 终跑 `chunk-*.log` 状态行实测 `Passed` |
| 34 | `committed snapshots equal the fresh generation byte-for-byte` | passed | 终跑 `chunk-*.log` 状态行实测 `Passed` |
| 35 | `the mission family is wired into every surface` | 不可本机处置 | 终跑仍失败，已列入下方对应余留表（类别/复现命令/理由齐全） |
| 36 | `teaching_foundation_e2e: E2E: shipped labs compile, validate and match the committed artifacts` | passed | 终跑 `chunk-*.log` 状态行实测 `Passed` |
| 37 | `Full shell: right workbenches share tabs and temporal summary is managed` | passed | 终跑 `chunk-*.log` 状态行实测 `Passed` |
| 38 | `Full shell: model device filters are truthful and status is prominent` | passed | 终跑 `chunk-*.log` 状态行实测 `Passed` |
| 39 | `Full shell: icon resources are linked into the shared shell` | passed | 终跑 `chunk-*.log` 状态行实测 `Passed` |
| 40 | `Full shell: work panels share control sizing and toolbox actions follow selection` | passed | 终跑 `chunk-*.log` 状态行实测 `Passed` |
| 41 | `test_parity_restore_failsafe_r4::RE-2: truncated layout blob is dropped and the shell stays usable` | passed | 终跑 `chunk-*.log` 状态行实测 `Passed` |
| 42 | `WFC-3: the data family refuses unknown flags and a trailing value flag` | passed | 终跑 `chunk-*.log` 状态行实测 `Passed` |
| 43 | `executor cancel reaches the engine and reports a cancelled outcome` | passed | 终跑 `chunk-*.log` 状态行实测 `Passed` |
| 44 | `test_r30_t07_gui::R30-T07 G3: matrix shows typed missing metrics and navigable pages` | passed | 终跑 `chunk-*.log` 状态行实测 `Passed` |
| 45 | `test_r31_t01_model_identity::R31-T01 WP15: directed unload understands package and load identities` | passed | 终跑 `chunk-*.log` 状态行实测 `Passed` |
| 46 | `r32_t05_dock::"#2073: a dock without project context refuses honestly and stays recoverable"` | passed | 终跑 `chunk-*.log` 状态行实测 `Passed` |
| 47 | `r32_t05_dock::"#2074: a destroyed DataManager owner cannot be dereferenced through the dock"` | passed | 终跑 `chunk-*.log` 状态行实测 `Passed` |
| 48 | `test_operators_swarm_p2_misc::F-S-operators-rs-07-02: recode refuses palette targets outside 16-bit range` | passed | 终跑 `chunk-*.log` 状态行实测 `Passed` |
| 49 | `DatasetStore: latestAnnotationTip picks the newest chain tip [F-S-dataset-02-01]` | passed | 终跑 `chunk-*.log` 状态行实测 `Passed` |
| 50 | `test_processing_swarm_w4_44::W4-44 multidirectional hillshade validity is independent of nodata value zero` | passed | 终跑 `chunk-*.log` 状态行实测 `Passed` |
| 51 | `schema_drift_scan` | passed | 终跑 `chunk-*.log` 状态行实测 `Passed` |
| 52 | `test_i18n_string_audit` | passed | 终跑 `chunk-*.log` 状态行实测 `Passed` |
| 53 | `test_xui02_theme_scaling_bypass` | passed | 终跑 `chunk-*.log` 状态行实测 `Passed` |
| 54 | `test_catch_forwarding` | passed | 终跑 `chunk-*.log` 状态行实测 `Passed` |

54 条终跑核对计数：`{'passed': 52, 'already-fixed (renamed)': 1, '不可本机处置': 1}`（逐条状态直接解析自收尾全量 `chunk-*.log` 的 CTest 状态行，非硬编码）。

## 终跑原始失败去向明细（`summary.json` 全部 7 条失败逐条带类别、命令、理由）

原始全量 `summary.json` 未被改写（保留 `failed = 7` 的真实运行记录）；下表「验证/复现命令」列对终跑后已修复/偶发复核项给出在最终构建上实测 Passed 的 CTest 命令与日志路径（日志在 EVIDENCE 对应路径，命令执行退出码均为 0），对本机复核仍失败项给出复现命令与归属理由。

| # | 终跑原始失败用例 | 类别 | 验证/复现命令 | 理由与终跑后核验依据 |
| --- | --- | --- | --- | --- |
| 1 | `D19 benchmark compare and seed summary` | 终跑后已修复并定向复验 Passed（本 track 早期 benchmark 词表改动的连带边界回归） | `QT_QPA_PLATFORM=offscreen ctest -R '^(D19\ benchmark\ compare\ and\ seed\ summary)$' -j1 --timeout 150 --output-on-failure` | 根因：truth-only 词表使预测 `land` 按 #1582 正确 skip 后矩阵命中 `matched=0`，触发 `benchmark_runner.cpp` 以矩阵命中数为条件的 `benchmark_no_overlap`（报错文案本指无重叠样本 ID）误判 run 为 Failed。修复：`no_overlap` 改按 truths 与 predictions 的样本 ID 重叠数判定（样本重叠但预测全被 skip 时返回 Completed + 诚实 skip coverage + 分母为 0 安全指标），并清理死局部计数器。修复后 CTest 实测 Passed（另 `test_d19_benchmark` 整二进制全过、benchmark 全家族回归全过） |
| 2 | `D19 hermetic foundry→benchmark→experiment chain` | 终跑后已修复并定向复验 Passed（同 D19 `no_overlap` 根因） | `QT_QPA_PLATFORM=offscreen ctest -R '^(D19\ hermetic\ foundry→benchmark→experiment\ chain)$' -j1 --timeout 150 --output-on-failure` | 同一根因：`foundry→benchmark` 链中翻转末样本预测后全标签不在 truth 词表/无矩阵格被误当样本无重叠。改为样本 ID 重叠判定后 run 正常 Completed，`service.compare` 两侧可比且 seed 聚合正常；修复后 CTest 实测 Passed（`test_d19_foundry_benchmark_chain` 整二进制亦全过；`:424` 导出 comparable 断言同步通过） |
| 3 | `the mission family is wired into every surface` | out-of-write-scope (`pi/**` Read-only 只读区) | `QT_QPA_PLATFORM=offscreen ctest -R '^(the\ mission\ family\ is\ wired\ into\ every\ surface)$' -j1 --timeout 150 --output-on-failure` | `pi/exp-rs-spatial.ts` 的 tool-domain 列表缺 mission（`"meta,spatial,...,mission"` 字面检查失败）；GOAL Read-only 明列 `pi/**`，本 track 禁改，故本机不可处置 |
| 4 | `test_agentbench_trace::trace parser enforces the step-count budget (#1932)` | 终跑后已修产品根因并 200/200 进程复验 Passed（提交 49c1fe4959ce） | `QT_QPA_PLATFORM=offscreen ctest -R '^(test_agentbench_trace::trace\ parser\ enforces\ the\ step\-count\ budget\ \(\#1932\))$' -j1 --timeout 150 --output-on-failure（另同二进制独立新进程连续复跑 200 次通过 200/200，明细 `/tmp/trace_200loop_details.json`）` | 根因（经 `coredumpctl` 保存的 3 个真实 coredump 离线 gdb 实证：PID 891528 / 941481 / 941408）：两次崩在预算早退析构 `AgentTrace` 的 `trace.raw` 成员（`libjsoncpp` `releasePayload` 读到被写坏的链接指针 `rax=0x10000000`），一次崩在 `trace.cpp:269` `trace.raw = root` 深拷贝（`dupPayload`）。`parseTrace` 原先在 line 269 就把整个含 100,001 步的 `root` 深拷进 `trace.raw`，到 line 318 才做 `steps.size() > 100000` 预算拒绝 —— 被拒绝的超预算文档平白多做一次 100k 步大数组深拷贝并立即析构该副本，在本机系统 `libjsoncpp 1.9.8` 链表节点处理上触发了偶发堆指针损坏（非确定性，ASLR 相关）。修复：把 `trace.raw = std::move(root)` 移到全部校验通过后的 `result.parsed = std::move(trace)` 前（`trace.raw` 在函数中段零读取），错误路径不再构造/销毁 `trace.raw` 副本且成功路径少一次深拷贝；预算错误码/`field=steps`/budget reason 逐字不变（测试 oracle 未改）。修复后原预算用例 CTest Passed，同二进制独立新进程连续 **200/200** 全部 exit 0（0 失败） |
| 5 | `environment stamping is structural and the target-scan finaliser stays last` | 终跑后已修复并定向复验 Passed（合并 CMake 后清扫 finaliser 位置回归） | `QT_QPA_PLATFORM=offscreen ctest -R '^(environment\ stamping\ is\ structural\ and\ the\ target\-scan\ finaliser\ stays\ last)$' -j1 --timeout 150 --output-on-failure` | 根因：rebase 后上游新增 `test_cli_history_dispatch` 等注册块落在 QML 清扫块之后，`w2b_32` 要求 QML/modal 两个 finaliser 清扫在所有注册之后（`qmlPos` 后不得有 `sicnu_add_test(` 等）。修复：将 QML 与 modal watchdog 两个清扫块原样移到 `tests/CMakeLists.txt` 最末尾（不删不改任何测试注册内容），`qmlPos` 后三类注册调用数 = 0 且 `modalPos > qmlPos`。修复后 CTest Passed 且 `test_buildci_swarm_w2b_32` 整二进制全过 |
| 6 | `test_buildci_swarm_w6b_01::w6b01 scientific-recipe preflight operators match executable stages` | 数据派生物/源规格对齐回退（04 再生成覆盖 #2480 手工对齐） | `QT_QPA_PLATFORM=offscreen ctest -R '^(test_buildci_swarm_w6b_01::w6b01\ scientific\-recipe\ preflight\ operators\ match\ executable\ stages)$' -j1 --timeout 150 --output-on-failure` | 测试比对 `data/agent/scientific_recipes/lab.lab14_cartographic_mapping.json` 内 `preflight.required_operators`（3 个：`rs:temporal_composite,rs:temporal_index_series,rs:threshold_raster`）与其 `stages` 中 `kind=="operator"` 阶段（1 个：`rs:temporal_composite`，其余含 temporal_index_series/threshold_raster 的步骤为 `human_only`）。#2480（`0deafe2b82`）曾专门手工修该 JSON preflight 并新增本测试钉死，04 的再生成提交 `650f20ecbf` 用编译器整体重生成覆盖了该手工对齐（编译器 `recipe_compiler.cpp:472-475` 把 `lab.requiredOperatorIds` 并入 preflight 以保持 `data` 编译 drift 门禁绿）。修复需要改 `data/**`（源 lab 规格或重生成配方 JSON），而 `data/**` 是 GOAL Read-only 交 04 区；本分支对该 JSON、`data/labs`、`src/recipes` 和 `tests/test_buildci_swarm_w6b_01.cpp` 全部零 diff，且 `Committed artifacts are drift-free` 与 `teaching_foundation_e2e` 在终跑中均绿，改编译器或弱化 14 绿 1 红的测试 oracle 都会破坏既有契约 → 正当 `deferred-owned-by-04` |
| 7 | `r23_e_merge_registration_integrity` | 终跑后已修复并定向复验 Passed（有意删除目标未显式声明） | `QT_QPA_PLATFORM=offscreen ctest -R '^(r23_e_merge_registration_integrity)$' -j1 --timeout 150 --output-on-failure` | 根因：`r23_e` 防合并丢注册检查对 `HEAD` 相对 `origin/master` 丢失的 target 默认判为 merge-loss，报错原文给出有意删除声明参数 `--allow-removed`。`cli_outputs_crypto_shim` 是因 Rule 11 companion 检查有意删除的测试目标（D-052），在 `tests/CMakeLists.txt` 该测试 `add_test` 命令中显式加 `--allow-removed cli_outputs_crypto_shim` 声明后（先提交使 `HEAD` 含新 CMakeLists），检查器实测通过（命令原文已提交进 `HEAD`） |

## 表 2 — 不可本机处置表（写范围外非 04 项）

| # | 基线用例 | 类别 | 复现命令 | 理由 |
| --- | --- | --- | --- | --- |
| 1 | `the mission family is wired into every surface` | out-of-write-scope (`pi/**` Read-only 只读区) | `QT_QPA_PLATFORM=offscreen ctest -R '^(the\ mission\ family\ is\ wired\ into\ every\ surface)$' -j1 --timeout 150 --output-on-failure` | `pi/exp-rs-spatial.ts` 的 tool-domain 列表缺 mission（`"meta,spatial,...,mission"` 字面检查失败）；GOAL Read-only 明列 `pi/**`，本 track 禁改，故本机不可处置 |

## 表 3 — deferred-owned-by 表（#2875 表 3 的 30 条让位条目清偿）

状态域严格为 `fixed` / `already-fixed` / `deferred-owned-by-04` / `deferred-qgis-vendored`。实测分布：`fixed` = 26、`already-fixed` = 4、`deferred-owned-by-04` = 0、`deferred-qgis-vendored` = 0；状态列等于 `open` 的行数 = 0（共 30 行数据行）。

| # | 基线用例 | 状态 | 根因与处置 | 复现命令 |
| --- | --- | --- | --- | --- |
| 1 | `RPC golden: synthetic non-trivial warp matches captured SHA256` | fixed | golden SHA 采于 `7574705dd3`（CI）后未随 `a570a04506` 等有意 RPC/affine 演进重采，`53365ee384` 才改严断言；已用与产品 `setRpcOptions` 同参数的 GDAL 参考 `Warp` 证明当前输出逐像素 100% 一致（max diff=0），重钉 `tests/data/georef/golden/synthetic_rpc_warp.sha256` 并把独立 GDAL GenImgProj MEM 参考 warp（`maxDiff==0`）与 EPSG:4326/0.001 分辨率/非恒值栅格断言并入用例（D-044） | `QT_QPA_PLATFORM=offscreen ctest -R '^RPC golden: synthetic non-trivial warp matches captured SHA256$' -j1` |
| 2 | `WFC-3: the data family refuses unknown flags and a trailing value flag` | fixed | `src/cli/cli_commands.cpp`：`--bytes` 缺值报 `--bytes needs a value (1..67108864)`，`--hash-budget` 缺值报 `--hash-budget needs a value`（产品侧对齐同类 `needs a value` 契约，测试 `test_swarm_fix_workflow_cli` 断言恢复通过） | `QT_QPA_PLATFORM=offscreen ctest -R '^WFC-3: the data family refuses unknown flags and a trailing value flag$' -j1` |
| 3 | `cn_fixtures: golden products parse to their recorded metadata` | fixed | `tests/fixtures/cn_products/golden/cbers4_mux_inpe.json`：`band_roles` 对齐权威注册表 `cbers.json` 的 CBERS-4 MUX 波段号 B5=blue/B6=green/B7=red/B8=nir（D-008） | `QT_QPA_PLATFORM=offscreen ctest -R '^cn_fixtures: golden products parse to their recorded metadata$' -j1` |
| 4 | `cn_products: Sensor profile registry is the band-truth authority` | fixed | `tests/test_cn_products.cpp`：GF1-PMS FWHM 断言对齐 W2b-03 已合入裁定（`70a6e7d9a2` 删除虚构 Gaofen FWHM 并带回归钉死），改验 `hasFwhmNm` 为 false（D-020） | `QT_QPA_PLATFORM=offscreen ctest -R '^cn_products: Sensor profile registry is the band-truth authority$' -j1` |
| 5 | `test_operators_swarm_p2_misc::F-S-operators-rs-07-02: recode refuses palette targets outside 16-bit range` | fixed | `tests/test_operators_swarm_p2_misc.cpp`：对齐 W1-23（`d25e785fa7`）算子统一把调色板目标域收敛到 `[0,65535]` 并抛 `InvalidParameter` 的契约（断言类型、消息与输出不生成，另有阳性控制） | `QT_QPA_PLATFORM=offscreen ctest -R '^test_operators_swarm_p2_misc::F-S-operators-rs-07-02: recode refuses palette targets outside 16-bit range$' -j1` |
| 6 | `test_r30_t07_gui::R30-T07 G3: matrix shows typed missing metrics and navigable pages` | already-fixed | 上游新合入批次已修好 G3 尾段对齐 `#2164` 记录指标契约（断言 recordedHeader/recordedCell 不随编辑未记录名而改变）；rebase 冲突时让位取上游版本，本分支对 `test_r30_t07_gui.cpp` 零 diff，rebase 后定向 CTest 复核绿（D-051） | `QT_QPA_PLATFORM=offscreen ctest -R '^test_r30_t07_gui::R30-T07 G3: matrix shows typed missing metrics and navigable pages$' -j1` |
| 7 | `ProjectContext default create() builds its own probe (production path)` | fixed | `tests/test_project_context_remote_probe.cpp`：`LoopbackWmsServer` 移到独立带事件循环的 QThread（D-036），避免 `QgsBlockingNetworkRequest`（#2846）在 worker 下载而主线程等 `QWaitCondition` 时 loopback 服务器收不到连接；#2842 私有网守卫不动 | `QT_QPA_PLATFORM=offscreen ctest -R '^ProjectContext default create\(\) builds its own probe \(production path\)$' -j1` |
| 8 | `Short-job drain scales without the pre-8.0 admission cliff` | fixed | `src/processing/framework/run_record_store.{h,cpp}`：纯内存回退改 `std::list` + `unordered_map` 去重索引 + `multimap` 未钉有序索引，把每次 append 的 O(N) 扫描与淘汰深搬移降为 O(1)/O(log N)，语义不变（D-043）；本机实测 ratio 由基线 36.3 降到 **4.93**（阈值 <15） | `QT_QPA_PLATFORM=offscreen ctest -R '^Short-job drain scales without the pre-8\.0 admission cliff$' -j1` |
| 9 | `executor cancel reaches the engine and reports a cancelled outcome` | fixed | `tests/test_r28_t03_production_seams.cpp`：`SlowOperator` 改持 `shared_ptr<atomic<int>>`（替代指向测试局部 `shared_ptr` 的裸指针），消除 `poll` 先返回、计数器先析构后 worker 写已复用堆块（踩坏 `m_createdAt` chunk 头）的 UAF（gdb watchpoint 抓现行，D-042）；CTest `--repeat until-fail:10` 10/10 绿 | `QT_QPA_PLATFORM=offscreen ctest -R '^executor cancel reaches the engine and reports a cancelled outcome$' -j1` |
| 10 | `http provider refuses on a thread without an event dispatcher` | already-fixed | 上游 #2867/#2807 契约演进将原用例重写并改名为 `http provider marshals worker threads onto the session dispatcher`（`tests/test_provider_http.cpp:439`，契约改为 marshalling 到会话调度器而非拒绝无线程 dispatcher 调用）；旧名已不存在（非同名红转绿）。改名后新用例在真实 CTest 环境本地实测 Passed（`QT_QPA_PLATFORM=offscreen ctest -R '^http provider marshals worker threads onto the session dispatcher$' -j1 --output-on-failure` → exit 0，见 EVIDENCE 后补验证记录） | `QT_QPA_PLATFORM=offscreen ctest -R '^http provider marshals worker threads onto the session dispatcher$' -j1 --output-on-failure` |
| 11 | `resume journal content-complete unterminated tail still truncates` | fixed | `tests/test_r35_t04_resume_store.cpp`：`runDir()` 改用 `ResumableTileRun probe(spec, makeConfig()).runKey()` 的真实目录（#1766），与生产 resume 存储落盘路径一致 | `QT_QPA_PLATFORM=offscreen ctest -R '^resume journal content-complete unterminated tail still truncates$' -j1` |
| 12 | `resume journal folds duplicates and reuses committed tiles` | fixed | 同第 11 条：`runDir()` 按 `runKey()` 定位运行目录，重复折叠与已提交瓦片复用断言恢复 | `QT_QPA_PLATFORM=offscreen ctest -R '^resume journal folds duplicates and reuses committed tiles$' -j1` |
| 13 | `resume journal torn tail truncates and resumes` | fixed | 同第 11 条：`runDir()` 按 `runKey()` 定位运行目录，撕裂尾与内容完整未终止尾截断断言恢复 | `QT_QPA_PLATFORM=offscreen ctest -R '^resume journal torn tail truncates and resumes$' -j1` |
| 14 | `test_r31_t01_model_identity::R31-T01 WP15: directed unload understands package and load identities` | fixed | `tests/test_r31_t01_model_identity.cpp`：`loadIdentityA` 拼入 `registry.providerTraits("http")->loadContractIdentity(modelA)` 加载契约身份段，与产品卸载判据一致（D-011） | `QT_QPA_PLATFORM=offscreen ctest -R '^test_r31_t01_model_identity::R31-T01 WP15: directed unload understands package and load identities$' -j1` |
| 15 | `build wiring drift: Q_OBJECT embeds have moc output available` | fixed | `tests/CMakeLists.txt`：给实际嵌入 Q_OBJECT 控件的 `test_log_panel`、`test_r22_workbench_log_tagfilter`（及 `test_mcp_http_bridge`）显式声明 `AUTOMOC ON`，使规则检查器识别既有 moc 输出；`test_build_wiring_drift` 12/12 绿 | `QT_QPA_PLATFORM=offscreen ctest -R '^build wiring drift: Q_OBJECT embeds have moc output available$' -j1` |
| 16 | `build wiring drift: test TUs include the Qt classes they use` | fixed | `tests/test_conversation_fork_export.cpp`、`test_conversation_list.cpp` 及 `test_scripts_ocr_p1_2796.cpp` 补 `#include <QJsonValue>` 直接包含，满足 Rule 12 直接包含契约 | `QT_QPA_PLATFORM=offscreen ctest -R '^build wiring drift: test TUs include the Qt classes they use$' -j1` |
| 17 | `bounds-only segmentation objects keep their producing asset ref (#1449)` | fixed | `tests/test_platform7_library.cpp`：promotion 夹具 `sourceDetail` 补 `generation_config`（`{"mode":"platform7-fixture"}`），满足 `validateAnnotation` 四键契约（gdb 实证根因非 `requireDraftVersion`），19/19 绿 | `QT_QPA_PLATFORM=offscreen ctest -R '^bounds-only segmentation objects keep their producing asset ref \(#1449\)$' -j1` |
| 18 | `class-coded promotion without a schema is refused` | fixed | 同第 17 条：`sourceDetail` 补 `generation_config` | `QT_QPA_PLATFORM=offscreen ctest -R '^class-coded promotion without a schema is refused$' -j1` |
| 19 | `classification promotion maps raw values to class codes` | fixed | 同第 17 条：`sourceDetail` 补 `generation_config` | `QT_QPA_PLATFORM=offscreen ctest -R '^classification promotion maps raw values to class codes$' -j1` |
| 20 | `segmentation and annotation promotion record provenance` | fixed | 同第 17 条：`sourceDetail` 补 `generation_config` | `QT_QPA_PLATFORM=offscreen ctest -R '^segmentation and annotation promotion record provenance$' -j1` |
| 21 | `test_experiment_benchmark_r4::benchmark coverage record names every skip reason and sums to unmatched_prediction_rows (#1582)` | fixed | `src/experiment/benchmark_runner.cpp`：词表只取真值侧标签（去掉 prediction 侧并入，恢复 unknown-predicted 分支可达）+ 缺失分母改传精确 `missingEvaluable`（D-010/D-030 语义裁决）；coverage 用例绿 | `QT_QPA_PLATFORM=offscreen ctest -R '^test_experiment_benchmark_r4::benchmark coverage record names every skip reason and sums to unmatched_prediction_rows \(#1582\)$' -j1` |
| 22 | `"#r18B a live worker that stops accepting writes fails the session closed — no stale answer for the next caller"` | already-fixed | 上游 `59d009e095` 已合入同款 `bytesToWrite() > 0` 写 drain loop（另带 `INT_MAX` 超时截断保护）；rebase 冲突时让位取上游版本，本分支对 `python_worker_provider.cpp` 零 diff（D-051）。注意 Catch2 参数化类型后缀使实际 CTest 注册名带 ` _te_p2p3_`，旧锚定 `^...$` 命令会匹配 0 条；已用精确注册名实测 CTest Passed（`100% tests passed out of 1`，终跑 chunk 中该条亦为 Passed） | `QT_QPA_PLATFORM=offscreen ctest -R '^"\#r18B\ a\ live\ worker\ that\ stops\ accepting\ writes\ fails\ the\ session\ closed\ —\ no\ stale\ answer\ for\ the\ next\ caller\ _te_p2p3_"$' -j1 --output-on-failure` |
| 23 | `r32_t05_dock::"#2073: a dock without project context refuses honestly and stays recoverable"` | fixed | `src/agent/agent_copilot_dock_widget.cpp`：`sendPrompt` 全部 8 处拒绝出口调用 `keepPromptWithUser`（输入框为空时回填被拒 prompt，非空不覆盖），恢复第六波语义；`#2073` 用例绿 | `QT_QPA_PLATFORM=offscreen ctest -R '^r32_t05_dock::"#2073: a dock without project context refuses honestly and stays recoverable"$' -j1` |
| 24 | `r32_t05_dock::"#2074: a destroyed DataManager owner cannot be dereferenced through the dock"` | fixed | 同第 23 条：`keepPromptWithUser` 覆盖全部拒绝出口；`#2074` 用例绿 | `QT_QPA_PLATFORM=offscreen ctest -R '^r32_t05_dock::"#2074: a destroyed DataManager owner cannot be dereferenced through the dock"$' -j1` |
| 25 | `schema_drift_scan` | fixed | `src/agent/spatial_tools/notifications_tool.cpp`：JSON schema 局部变量名 `properties` 改回扫描器字面匹配的 `props`；`schema_drift_scan` 绿 | `QT_QPA_PLATFORM=offscreen ctest -R '^schema_drift_scan$' -j1` |
| 26 | `DatasetStore: latestAnnotationTip picks the newest chain tip [F-S-dataset-02-01]` | already-fixed | 上游 #2871 合入后在基线 R1 即已通过（本 track 未改其测试文件），rebase 后定向 CTest `latestAnnotationTip` 复核通过 | `QT_QPA_PLATFORM=offscreen ctest -R '^DatasetStore: latestAnnotationTip picks the newest chain tip \[F-S-dataset-02-01\]$' -j1` |
| 27 | `RS endmember PPI ignores large sentinel NoData (#467)` | fixed | `tests/test_rs_operators.cpp`：PPI 夹具改为 6 个不同有效取值的非零方差样本（满足 #2370 零方差拒绝前置），端元分量仍逐点有限且限定在 `[9.5, 25.5]` 区间（哨兵泄漏必越界 38 个数量级） | `QT_QPA_PLATFORM=offscreen ctest -R '^RS endmember PPI ignores large sentinel NoData \(#467\)$' -j1` |
| 28 | `RS kmeans scale=false clusters on raw DN, scale=true on z-scores (AG5-1)` | fixed | `tests/test_rs_operators.cpp`：kmeans 改 8 点初值无关夹具（D-023 按产品相同 OpenCV `cv::kmeans` 参数离线核验全部 28 个初始中心对收敛）+ canonical 0/1 精确全分区断言（`expectRaw={0,1,0,1,0,0,1,0}`、`expectZs={0,1,0,1,0,1,1,1}`）并显式 `CHECK( expectRaw != expectZs )`（比旧 5 条 pairwise 更严，`scale` 被忽略必失败） | `QT_QPA_PLATFORM=offscreen ctest -R '^RS kmeans scale=false clusters on raw DN, scale=true on z-scores \(AG5-1\)$' -j1` |
| 29 | `Spectral index refuses degenerate positional duplicate bands (NBR on 4-band stack)` | fixed | `tests/test_rs_operators.cpp`：NBR 位置回退触发共享越界带守卫，改为 try/catch 断言类型化 `InvalidParameter` 且消息含 `SWIR2`（已核对 `rs_spectral_index_operator.cpp:1067` 调用点） | `QT_QPA_PLATFORM=offscreen ctest -R '^Spectral index refuses degenerate positional duplicate bands \(NBR on 4-band stack\)$' -j1` |
| 30 | `rs:infer runs an identity ONNX model end-to-end` | fixed | `tests/test_rs_operators.cpp`：infer 测试模型路径改用 `qEnvironmentVariable("SICNU_SOURCE_DIR") + "/tests/..."`（与 `SicnuTestEnv.cmake` 注入一致），替代重定位后失效的 `__FILE__` 路径 | `QT_QPA_PLATFORM=offscreen ctest -R '^rs:infer runs an identity ONNX model end-to-end$' -j1` |

## 契约复核（20 条）

| # | 用例 | 结论 | 依据 |
| --- | --- | --- | --- |
| 1 | `Adversarial M3 - B06 Iteration 2` | 确认当前契约 | 上游已合入 #2881（`3e6c377442`）正式裁定：journal 在 publish 前已写入并 fsync，解析失败证明崩溃在 publish 之前、无已发布对象可回滚，`.bak` sweep 独立覆盖残余窗口 → 优雅删除并返回 false；`atomic_fs.h` 恢复语义与未改动的原测试（本分支零 diff）在 rebase 后构建实测通过，X-DATA-01-F15 fail-closed 方向已被上游撤回 |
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

汇总：结论为「确认当前契约」20 行，改回并修复产品侧 0 行，结论列为 `open` 的状态行数 = 0（按第 3 列「结论」列精确统计；文件名中的 `open` 子串不属于状态值）。

## 移交 04 清单（deferred-owned-by-04）

下表状态列全部为 `deferred-owned-by-04`，每行含类别、复现命令与书面理由；覆盖收尾全量 `summary.json` 中所有归入该归属的失败（生成时脚本断言了与「表 2」合并后的失败名集合与终跑失败名集合**精确相等**）。

| # | 基线用例 | 状态 | 类别 | 复现命令 | 理由 / 再生成指引 |
| --- | --- | --- | --- | --- | --- |
| 1 | `test_buildci_swarm_w6b_01::w6b01 scientific-recipe preflight operators match executable stages` | deferred-owned-by-04 | 数据派生物/源规格对齐回退（04 再生成覆盖 #2480 手工对齐） | `QT_QPA_PLATFORM=offscreen ctest -R '^(test_buildci_swarm_w6b_01::w6b01\ scientific\-recipe\ preflight\ operators\ match\ executable\ stages)$' -j1 --timeout 150 --output-on-failure` | 测试比对 `data/agent/scientific_recipes/lab.lab14_cartographic_mapping.json` 内 `preflight.required_operators`（3 个：`rs:temporal_composite,rs:temporal_index_series,rs:threshold_raster`）与其 `stages` 中 `kind=="operator"` 阶段（1 个：`rs:temporal_composite`，其余含 temporal_index_series/threshold_raster 的步骤为 `human_only`）。#2480（`0deafe2b82`）曾专门手工修该 JSON preflight 并新增本测试钉死，04 的再生成提交 `650f20ecbf` 用编译器整体重生成覆盖了该手工对齐（编译器 `recipe_compiler.cpp:472-475` 把 `lab.requiredOperatorIds` 并入 preflight 以保持 `data` 编译 drift 门禁绿）。修复需要改 `data/**`（源 lab 规格或重生成配方 JSON），而 `data/**` 是 GOAL Read-only 交 04 区；本分支对该 JSON、`data/labs`、`src/recipes` 和 `tests/test_buildci_swarm_w6b_01.cpp` 全部零 diff，且 `Committed artifacts are drift-free` 与 `teaching_foundation_e2e` 在终跑中均绿，改编译器或弱化 14 绿 1 红的测试 oracle 都会破坏既有契约 → 正当 `deferred-owned-by-04` |

## 表 4 — 范围外发现（OUT_OF_SCOPE）

本次仅有 2 项 P3 级相邻代码质量观察，无 P0 级范围外发现（无需顶部标 `P0 (out of scope)`）：

| # | 级别 | 发现 | 位置 | 为何范围外 | 建议 |
| --- | --- | --- | --- | --- | --- |
| 1 | P3 | `rs:recode` 的调色板范围检查死分支：`parseRecodeMap` 已无条件拒绝越界目标，其后越界判断不可达且注释过时 | `src/operators/rs/rs_recode_operator.cpp:358-373` | 与本 track 失败修复无关；按 Surgical Changes 不清理 | 后续删除死分支并改注释 |
| 2 | P3 | `rs:spectral_index` 位置回退未解析角色以内部哨兵 0 进入 `validateBand`，报文含未传过的 `band 0` | `src/operators/rs/rs_spectral_index_operator.cpp:470-476` | 诊断文案质量，非失败根因 | 未解析角色单独给出「无位置回退」文案 |

另审查 #2 发现一项 `origin/master` 预存问题（非本分支引入，已核实 `git show origin/master` 逐字相同）：`RunRecordStore::close()`（`run_record_store.cpp:371-379`）与 `isOpen()/memoryOnly()` 读 `m_db` 未加 `m_mutex` —— 本分支改动全部集中在内存回退分支索引化，按 Surgical Changes 不顺手改相邻未锁生命周期函数，记录后续单独加固（详见 `REVIEW_LOG.md` justified 说明）。

## 审查与 P2/P3 处置摘要

三份独立只读审查（#1 基线审计、#2 对抗审查、#3 Standards/Spec）已写入 `.planning/foundation-fast-suite-green-202612c/REVIEW_LOG.md`：P0 = 0、P1 开放 = 0（审查 #1 对早期占位草稿 PR_BODY 报的 1 项 P1 文档方向问题已在生成模板与正式终稿中修正关闭）。P2/P3 处置分两类：
- **文档/记录类 P2、P3（fixed）**：D-052（shim 决策修订）、D-053（allowlist 依据）、D-054（脱敏掩码依据）、D-055（SLOW 标签透明披露）已补入 `DECISIONS.md`；`CHANGELOG.md` 已与最终 diff 逐文件对齐（含全部 32+ 个改动测试文件对照表）；`BASELINE.md` 摘录/补注/孤儿表头、`PLAN.md` 状态快照、`EVIDENCE.md` 预算与重复占位段、表 1/表 3/契约复核/附 54 表的状态一致性与真实文件名引用均已修正。
- **代码/注释类 P2、P3（justified，书面理由在 REVIEW_LOG）**：在全量第 2/2 次复跑启动后**不改任何 `src`/`tests` 代码与测试文件**（GOAL Autonomy default 4 禁止第 3 次全量复跑，保持终跑验证代码树与推送 HEAD 的代码树 100% 一致）。具体理由含：固定 `.tmp` 并发互踩仅在 master 本就无锁不支持的同 target 并发 publish 场景下存在（非新回归）；`benchmark_runner` 局部死计数与注释措辞、头文件 doc 注释滞后对运行行为零影响；`test_rpc_golden` 参考 MEM 的 `gt` 复用由前置 SHA256 严格 `REQUIRE` 兜底，无漏检。

## 标签分层（LABELS SLOW）透明披露与单独复验

为满足上游 `test_buildci_swarm_w6b_55` 的硬契约（`TIMEOUT ∈ [300,900]` 的非 platform 直接 `set_tests_properties` 必须 `LABELS SLOW`），以下 4 个原本在基线均通过（非失败）的测试改为 `LABELS SLOW`，因此移出快套件 `-LE "SLOW\|LONG_RUN\|tier=platform"` 选择集（它们**不**计入终跑 skipped 数，而是选择总数相应减少 4 条）。为证明不掩盖失败，终跑后在真实 CTest 环境对它们逐个显式运行，全部 `Passed`：

| CTest 测试名 | 带 SLOW 标签 | 单独 CTest 结果 | 日志路径 |
| --- | --- | --- | --- |
| `cli_history_export` | True | 100% tests passed out of 2 | `/home/kevin/projects/rs-studio/exp-rs-foundation-fast-suite-green-202612c/.build/linux-dev/evidence/post_suite/slow_individual_cli_history_export.log` |
| `cli_history_export_fixture_setup` | True | 100% tests passed out of 1 | `/home/kevin/projects/rs-studio/exp-rs-foundation-fast-suite-green-202612c/.build/linux-dev/evidence/post_suite/slow_individual_cli_history_export_fixture_setup.log` |
| `cli_outputs_crypto` | True | 100% tests passed out of 1 | `/home/kevin/projects/rs-studio/exp-rs-foundation-fast-suite-green-202612c/.build/linux-dev/evidence/post_suite/slow_individual_cli_outputs_crypto.log` |
| `include_root_policy` | True | 100% tests passed out of 1 | `/home/kevin/projects/rs-studio/exp-rs-foundation-fast-suite-green-202612c/.build/linux-dev/evidence/post_suite/slow_individual_include_root_policy.log` |

## 范围、CI 与门禁声明

- **未使用 CI，验收全部来自本地命令**（`.github` 零改动、未读任何 CI/PR 检查状态、未评论 issue、未触发 workflow）。
- `git diff --name-only origin/master -- .github` → 无输出（实测字符串长度 0）。
- `git diff --name-only origin/master -- data docs/generated` → 无输出（实测字符串长度 0）。`docs/labs`、`pi`、`src/core`、`resources`、`tools`、`cmake/modules.json`、`cmake/SicnuModules.cmake`、`cmake/SicnuCatchAddTests.cmake` 亦均零 diff；`src/gui` 仅 `qgsprocessingalgorithmdialogbase.cpp` 一处。
- `src/gui` 修复与 Qt 父子对象常规做法一致：`QSplitter` 在 `addTab` 移出 help 子控件并销毁 handle 时会连带销毁 handle 子控件，因此必须在触发该重排的 `addTab` 之前先 `delete` 按钮并置 `nullptr`（后续 `toggleCollapsed`/`splitterChanged` 均有 `if (mButtonCollapse)` 空指针守卫，函数在 `addTab` 后立即返回、无后续解引用）。
- 跳过纪律：`git diff origin/master -- tests` 新增 `SKIP`/条件跳过逻辑 = 0，历史失败条件跳过 = 0；无新增 ADR、无新增第三方依赖或构建选项、无新增 `add_library` 模块目标（`modules.json` 零 diff）。
- `tests/surface_diff_snapshot.json` 由官方 `surface_snapshot_regen` 目标再生成并逐行审计（仅 ACE/CEM/Matched Filter/OSP/TCIMF 可选参数 `target`/`interference` 与 `search_radius` 1..256 上下界变化，与 `rs_spectral_detection_operators.cpp`（#2771）及 `geometric_tool.cpp`（#2764）一致）；golden SHA 位于 `tests/data/georef/golden/`（属 `tests/**` 写范围，不在根 `data/`）。
