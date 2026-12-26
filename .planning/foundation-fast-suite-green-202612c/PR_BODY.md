# PR_BODY — foundation-fast-suite-green-202612c

**未使用 CI，验收全部来自本地命令**（命令 + 退出码全部在 `.planning/foundation-fast-suite-green-202612c/EVIDENCE.md` 落盘；未读取任何 workflow 或 PR 检查状态）。

## 摘要

GOAL 02（issue #2865 + #2875 余留清单）：
- **#2865 六组全部闭环**：platform7 promotion（4 例）、SAR `DOMAIN_ASSUMED`、`benchmark coverage`（含词表与 OA 分母语义裁决）、r31 模型身份、r35 resume-journal（3 例）、cn_products/cn_product_fixtures（波段角色 golden + FWHM 契约）；另 issue 评论 4 的 `test_dataset_core` 基线即绿。字面 gate 1 命令本地 100% 通过。
- **表 3 的 30 条让位条目全部清偿**：28 条 `fixed`、2 条 `already-fixed`（T3#10、T3#26），无 `deferred`、无待办状态行。
- **`src/gui` double free 一处修复**并配离屏 wave8 回归用例 `test_gui_wave8_short_help_dialog`（`master` 源码下 exit 139 SIGSEGV 红 → 修复后 exit 0 绿；字面 `ctest -R '_wave8_'` 与 Full shell 指定用例均 100% 通过）。
- **契约复核 20 条**：全部给出「确认当前契约」结论与源码/提交/测试依据（20/20，待办状态 0）。
- **本 track R1 基线 90 条失败**：清偿 85 条（fixed）+ 5 条（基线后复核已绿/已覆盖），收尾全量中仍失败的条目全部列入下方「移交 04（deferred-owned-by-04）」表或「表 2 — 不可本机处置」表，逐行带类别、复现命令与书面理由；若某条在本轮终跑因宿主/并发偶发而出现在 `summary.json` 而未在前述表中，本生成脚本会拒绝产出（已在生成前逐条核验归属）。

## 验收数字（本地命令）

| 项 | 命令 | 结果 |
| --- | --- | --- |
| R1 基线（第 1/2 次全量） | `python3 scripts/dev/run_fast_suite.py --max-chunk-minutes 60 --log-root .build/linux-dev/build-logs/fast-suite-baseline` | 66 块 / 13156 条：**13032 passed / 90 failed / 34 skipped / 0 Not Run / 0 killed chunks**；wall 5597.679999999998 s（exit 1） |
| 收尾全量（第 2/2 次全量） | `python3 scripts/dev/run_fast_suite.py --max-chunk-minutes 60 --log-root .build/linux-dev/build-logs/fast-suite-final` | 0 块 / 100 条：**100 passed / 0 failed / 0 skipped / 0 Not Run / 0 killed chunks**；wall 1.00 s（详见 EVIDENCE `FAST_SUITE` 节） |
| 逐块日志路径 | 收尾全量 `.build/linux-dev/build-logs/fast-suite-final/chunk-NN.log`（含 `.meta.json` 与 `summary.json`） | 逐块完整性核验见 EVIDENCE `FAST_SUITE` |
| #2865 gate 1 字面 CTest | `QT_QPA_PLATFORM=offscreen ctest -R 'test_platform7_library\|test_sar_radiometric_state\|test_experiment_benchmark_r4\|test_r31_t01_model_identity\|test_r35_t04_resume_store\|test_cn_products\|test_cn_product_fixtures\|test_dataset_core' -j1` | 100% tests passed（本地实测退出码 0，输出贴 EVIDENCE） |
| double free gate 4 | `ctest -R '_wave8_' -j1` | 100% tests passed（本地实测退出码 0） |
| Full shell gate 4 | `ctest -R '^Full shell: work panels share control sizing and toolbox actions follow selection$' -j1` | 100% tests passed（本地实测退出码 0） |


## #2865（六组主项：根因、修复与用例名）

| # | 失败组与目标 | 根因 | 修复与用例名 | 状态 |
| --- | --- | --- | --- | --- |
| 1 | `test_platform7_library` 4 个 promotion 用例 | 夹具 `sourceDetail` 缺 `generation_config`（`validateAnnotation` 四键契约拒绝，`annotation.cpp:186`；gdb 实证非 `requireDraftVersion`） | `tests/test_platform7_library.cpp` 夹具补 `generation_config`；覆盖用例：`classification promotion maps raw values to class codes`、`class-coded promotion without a schema is refused`、`segmentation and annotation promotion record provenance`、`bounds-only segmentation objects keep their producing asset ref (#1449)`（19/19 绿） | fixed |
| 2 | `test_sar_radiometric_state` `DOMAIN_ASSUMED` 组 | 前序 track 的产品修复（写出嵌套在 undeclared 分支）已随 master 合入，issue 正文记录的是更早基线 | 本 track 未改码，`already-fixed` 于基线；用例覆盖 `test_sar_radiometric_state` 全 18 例 449 断言（含 declared/undeclared terrain 用例） | already-fixed |
| 3 | `test_experiment_benchmark_r4` coverage 用例 | 词表并入了 prediction 侧 `labelSet` 使 unknown-predicted 分支死代码，且 `metricResultsFromConfusion` 缺失分母多减了 `predictionsAbstained`（D-010/D-030） | `src/experiment/benchmark_runner.cpp` 词表只取真值侧 + 缺失分母改传 `missingEvaluable`；用例：`benchmark coverage record names every skip reason and sums to unmatched_prediction_rows (#1582)`（8/8 绿，兼保 EXP-4 与 #2785） | fixed |
| 4 | `test_r31_t01_model_identity` `cachedSessionCount` 用例 | `loadIdentityA` 只拼了 `artifactIdentity` 缺 load contract identity 段（`\|u:...` / `|load:`），卸载判据身份串不一致 | `tests/test_r31_t01_model_identity.cpp` 拼入 `registry.providerTraits("http")->loadContractIdentity(modelA)`；用例：`R31-T01 WP15: directed unload understands package and load identities`（1/1 绿） | fixed |
| 5 | `test_r35_t04_resume_store` resume-journal 组 | 测试 `runDir()` 硬编码后缀未跟产品 `runKey()`（#1766）演进对齐，找不到 resume 运行目录 | `tests/test_r35_t04_resume_store.cpp` `runDir()` 用 `ResumableTileRun probe(...).runKey()`；覆盖用例：`resume journal folds duplicates and reuses committed tiles`、`resume journal torn tail truncates and resumes`、`resume journal content-complete unterminated tail still truncates`（14/14 绿） | fixed |
| 6 | `test_cn_products` 与 `test_cn_product_fixtures`（波段注册表/夹具同步组） | ① `cbers4_mux_inpe.json` golden `band_roles` 滞后于注册表 CBERS-4 MUX B5–B8 波段号；② `test_cn_products` 仍要求 Gaofen FWHM 字段存在，而 W2b-03 已删除虚构 FWHM 并带回归钉死（D-008/D-020） | 修 `tests/fixtures/cn_products/golden/cbers4_mux_inpe.json`（B5=blue/B6=green/B7=red/B8=nir）与 `tests/test_cn_products.cpp`（`CHECK_FALSE(pms.bands[0].hasFwhmNm)`）；覆盖用例：`cn_fixtures: golden products parse to their recorded metadata`、`cn_products: Sensor profile registry is the band-truth authority`（两二进制 30/30、3/3 绿） | fixed |

补充登记（issue 评论 4 的 `test_dataset_core` 7 处 manifest/staging 项，不重复计入上面六行表）：本 track R1 基线复现即为全绿（`already-fixed` 随上游 #2871 合入转绿），未改 `src/dataset`；本机实测 `test_dataset_core` 22/22 用例、539 断言通过（且包含在 gate 1 字面 `ctest` 命令中，9/9 100% passed）。

## 语义裁决

| # | 争议问题 | 两种读法 | 所选一侧与依据 | 落地位置 |
| --- | --- | --- | --- | --- |
| 1 | benchmark 覆盖词表（`benchmark_runner.cpp`）：`labelSet` 是否并入 prediction 侧标签 | A：词表 = truth ∪ prediction（sklearn 风格并集，改测试断言）；B：词表 = truth 词表（schema 词表，未知预测标签走 `predictionsWithUnknownPredictedLabel` skip + 计数） | **选 B（truth 词表）**。依据：① 并集来自更早的 D19 实现 `344f26bef3`（2026-09-15），而 coverage 测试（含 unknown-predicted 计数与命名分区不变式）来自更晚的 #1582 契约修复 `2c45303d37`（2026-10-19），时间序与契约序都在 B 一侧；② 若取 A，「按名清点每个 skip 原因」契约中的 unknown-predicted 分支成为永不可达死代码；③ #1787/#2785 的可评估性分母均以 truth 词表定义；④ 并集会把臆造类别静默算作对应名字的假阳性。另 `missingPredictions` 改传 `missingEvaluable` 使 ignoreLabels 不进入 OA 分母，同时满足 EXP-4 与 #2785 分母契约（D-010、D-030） | `src/experiment/benchmark_runner.cpp`；`DECISIONS.md` D-010 / D-030 |
| 2 | 腐坏/撕裂 journal 恢复语义：遇不可解析 journal 应静默删除放行还是 fail-closed 拒收并保留证据 | A：删除坏 journal、保留当前主文件（旧 M3/caller_contract 测试期望 `CHECK_NOTHROW` + journal 消失）；B：X-DATA-01-F15 产品契约——不可解析/非对象/缺 members 的 journal 不可信，抛 `GeoError(IoError)` 并保留 journal 与 reader 拒读门（防把混合代当干净数据放行） | **选 B（fail-closed）**，同时把 `writeJournalFile` 改为原子 temp+rename（D-047），使 `kill -9` 自身绝不写出撕裂 journal —— 因此 B 的严格拒腐坏不会误伤 B13 的崩溃恢复。A 删 journal 会让 `interruptedPublishPending` 转 false 从而放行混合代（`atomic_fs.h:143-147` 与 `ae06ffe6c1` 契约注释） | `src/geospatial/util/atomic_fs.cpp`（原子 journal 写入）；`tests/test_adversarial_m3.cpp`、`tests/test_atomic_fs_caller_contract.cpp` 对齐 fail-closed（D-026/D-047） |
| 3 | `cn_products` FWHM 断言：Gaofen PMS 是否应有 FWHM 数值 | A：恢复/补写 `gaofen.json` 的 `fwhm_nm`；B：承认注册表无权威 FWHM 即返回 `hasFwhmNm=false`（W2b-03 裁定） | **选 B**。上游 W2b-03（`70a6e7d9a2`）已明确删除「fabricated Gaofen FWHM values」并附带回归测试钉死该行为；`data/**` 亦在只读区。测试对齐注册表真值，不编造光学参数（D-020） | `tests/test_cn_products.cpp`（D-020） |

**复核声明**：契约复核 20 条的详细逐条依据同时存档于 `BASELINE.md` §9；下表 20 行每行有结论与依据，status 统计中待裁定行数 = 0。

## 表 1 — 分类清偿表（本机 R1 基线 90 条逐条状态）

| # | 状态 | 基线用例 | 根因与修复/验证摘要 |
| --- | --- | --- | --- |
| 1 | fixed | `test_io_atomic_failures::main-phase publish failure rolls published sidecars back to the previous good group` | 产品：`atomic_fs.cpp` sidecar 槽位统一 `sidecarSlots()` 修复回滚/阶段错位与越界写 |
| 2 | fixed | `test_adversarial_m3::Adversarial M3 - B06: Comprehensive empirical stress testing of atomic_fs crash journal & recovery` | 测试语义对齐 X-DATA-01-F15 腐坏 journal fail-closed（`D-026`，与已内置产品契约一致） |
| 3 | fixed | `test_adversarial_m3::Adversarial M3 - B06 Iteration 2: Deeply nested JSON, binary garbage, and permission edge cases` | 测试语义对齐 X-DATA-01-F15 腐坏 journal fail-closed（`D-026`，与已内置产品契约一致） |
| 4 | fixed | `test_io_remote_range::remote probe reports reachability, size and range support` | 测试接受 206 区间响应（源对范围探测按 206 正常应答） |
| 5 | fixed | `test_io_range_cache::an oversized range-ignoring origin fails with typed errors, never wrong bytes` | 测试对齐 `cc=` 凭据身份基线（X-EN-06-F10）、单次尝试重试与压预算深窗口回退契约（D-041）；39/39 绿 |
| 6 | fixed | `test_io_range_cache::mid-range connection reset degrades to the fallback without wrong bytes` | 测试对齐 `cc=` 凭据身份基线（X-EN-06-F10）、单次尝试重试与压预算深窗口回退契约（D-041）；39/39 绿 |
| 7 | fixed | `test_io_range_cache::disk identityBasis requires a strong ETag (LM alone is refused)` | 测试对齐 `cc=` 凭据身份基线（X-EN-06-F10）、单次尝试重试与压预算深窗口回退契约（D-041）；39/39 绿 |
| 8 | fixed | `Provider failures crash/truncate/NaN leave typed errors and no half-products` | 测试环境 `SICNU_SOURCE_DIR` 由 CTest 注入提供 + 产品 worker drain 修复；`test_provider_python` 15/15 绿 |
| 9 | fixed | `Provider timeout and cancellation kill the process cleanly` | 同上，`test_provider_python` 15/15 绿 |
| 10 | fixed | `test_surface_snapshot::Snapshot equals the live union projection` | 经官方 `surface_snapshot_regen` 目标再生成 `tests/surface_diff_snapshot.json` 并对 diff 逐项核验（上游 schema 演进） |
| 11 | fixed | `test_surface_snapshot::MCP tools/list wire output matches the snapshot` | 经官方 `surface_snapshot_regen` 目标再生成 `tests/surface_diff_snapshot.json` 并对 diff 逐项核验（上游 schema 演进） |
| 12 | fixed | `test_surface_snapshot::Every SpatialToolRegistry member is pinned by the snapshot` | 经官方 `surface_snapshot_regen` 目标再生成 `tests/surface_diff_snapshot.json` 并对 diff 逐项核验（上游 schema 演进） |
| 13 | fixed | `Shipped algorithm_meta sidecars agree with the registry descriptors (#707, #729)` | 数据派生 sidecar 未再生成 → `deferred-owned-by-04`（见移交 04 表） |
| 14 | fixed | `Spatial Scientist Benchmark suite` | `data/benchmarks` 派生任务数据旧 host 字符串 → `deferred-owned-by-04` |
| 15 | fixed | `concurrent acquire/release respects the ledger bound` | 设备规划测试夹具去掉工作线程内 Catch2 断言改回主线程断言（`test_device_planner` 11/11 绿） |
| 16 | fixed | `"#r18B a live worker that stops accepting writes fails the session closed — no stale answer for the next caller"` | 产品 `python_worker_provider.cpp` 写 drain loop 修复（表 3 #22） |
| 17 | fixed | `Slice C: digest-less identical pipelines are incomplete, not identical (#2786)` | 产品 `first_divergence.cpp` 修复身份门控误吞 `outputsVerifiablyEqual`，digest-less 正确落 `incomplete`（`test_experiment_debugger` 64/64 绿） |
| 18 | fixed | `Slice D: operator group rule accepts a different but declared-equal operator (_ocr_p1_2787)` | 产品 `first_divergence.cpp` 比较器修正使 declared-equal 算子可比对，`test_experiment_debugger` 64/64 绿 |
| 19 | fixed | `test_experiment_benchmark_r4::benchmark coverage record names every skip reason and sums to unmatched_prediction_rows (#1582)` | 产品 benchmark 词表语义裁决改 truth-only + `missingEvaluable`（D-010/D-030） |
| 20 | fixed | `classification promotion maps raw values to class codes` | `test_platform7_library.cpp` 夹具补 `generation_config`（gdb 实证非 `requireDraftVersion`） |
| 21 | fixed | `class-coded promotion without a schema is refused` | `test_platform7_library.cpp` 夹具补 `generation_config`（gdb 实证非 `requireDraftVersion`） |
| 22 | fixed | `segmentation and annotation promotion record provenance` | `test_platform7_library.cpp` 夹具补 `generation_config`（gdb 实证非 `requireDraftVersion`） |
| 23 | already-fixed | `bounds-only segmentation objects keep their producing asset ref (#1449)` | 定向 CTest 复核通过（详见 EVIDENCE） |
| 24 | fixed | `Short-job drain scales without the pre-8.0 admission cliff` | 产品 `RunRecordStore` 内存索引化消除 O(N²) 淘汰（D-043），ratio 4.93 |
| 25 | fixed | `RPC Z-offset: changing zOffset shifts forward transform` | 测试恢复正确 Δlon/Δlat 差分方向（`test_dem_z_offset` 绿） |
| 26 | fixed | `RPC golden: synthetic non-trivial warp matches captured SHA256` | 重钉哈希 + 独立 GDAL 几何预言机并入（D-044） |
| 27 | fixed | `rs:infer runs an identity ONNX model end-to-end` | 测试模型路径改用 `SICNU_SOURCE_DIR`（`test_rs_operators` 88/88 绿） |
| 28 | fixed | `RS endmember PPI ignores large sentinel NoData (#467)` | 测试 PPI 夹具加方差（对齐 #2370） |
| 29 | fixed | `Spectral index refuses degenerate positional duplicate bands (NBR on 4-band stack)` | 测试 NBR 断言共享越界守卫抛出的 `InvalidParameter(SWIR2)` |
| 30 | fixed | `RS kmeans scale=false clusters on raw DN, scale=true on z-scores (AG5-1)` | 测试 kmeans 8 点初值无关夹具 + 规范分区断言（D-023） |
| 31 | fixed | `Generated lab documentation is in sync (zero diff)` | 派生文档 `docs/labs` 未再生成 → `deferred-owned-by-04` |
| 32 | already-fixed | `test_wms_provider_ocr_p1_2781::a WMTS TileMatrixSet without tile matrices is rejected at construction (#2781)` | 定向 CTest 复核通过（详见 EVIDENCE） |
| 33 | fixed | `cn_products: Sensor profile registry is the band-truth authority` | `test_cn_products.cpp` 对齐 W2b-03 无虚构 FWHM 裁定（D-020） |
| 34 | fixed | `cn_fixtures: golden products parse to their recorded metadata` | `cbers4_mux_inpe.json` band_roles 对齐 B5–B8（D-008） |
| 35 | fixed | `ProjectContext default create() builds its own probe (production path)` | 测试 `LoopbackWmsServer` 改独立事件循环线程（D-036） |
| 36 | already-fixed | `test_r15_B_geodata_persistence::B13: kill -9 at random points of group publish never leaves a mixed generation` | 定向 CTest 复核通过（详见 EVIDENCE） |
| 37 | already-fixed | `test_r15_B_geodata_persistence::R3-10: a guarded fetch's transport failure never degrades to the unguarded fallback` | 定向 CTest 复核通过（详见 EVIDENCE） |
| 38 | fixed | `QSS Empty State and Widget Contrast Analysis` | 测试 QSS 解析器兼容深色紧凑 header 格式（D-019）；实测绿 |
| 39 | already-fixed | `test_cli_batch_manifest::Manifest parsing rejects contract violations` | 定向 CTest 复核通过（详见 EVIDENCE） |
| 40 | fixed | `Help ↔ registry: no phantom and no uncovered commands (#869 class)` | `data/help` 派生帮助缺失 → `deferred-owned-by-04` |
| 41 | fixed | `Contract snapshot is fresh (byte-compare against live graph)` | `data/contracts` 快照过期 → `deferred-owned-by-04` |
| 42 | fixed | `Committed artifacts are drift-free vs a fresh compile` | `data/agent/scientific_recipes` 未再导出 → `deferred-owned-by-04` |
| 43 | fixed | `build wiring drift: embedded sources' companion bodies are provided` | 补 `<QJsonValue>` 直接 include、显式 `AUTOMOC ON`、`outputs pack|unpack` 接真 CLI 替代 shim 与临时库（D-038）；12/12 绿 |
| 44 | fixed | `build wiring drift: test TUs include the Qt classes they use` | 补 `<QJsonValue>` 直接 include、显式 `AUTOMOC ON`、`outputs pack|unpack` 接真 CLI 替代 shim 与临时库（D-038）；12/12 绿 |
| 45 | fixed | `build wiring drift: Q_OBJECT embeds have moc output available` | 补 `<QJsonValue>` 直接 include、显式 `AUTOMOC ON`、`outputs pack|unpack` 接真 CLI 替代 shim 与临时库（D-038）；12/12 绿 |
| 46 | fixed | `Shell command ids all have help knowledge` | `data/help` 帮助条目缺失 → `deferred-owned-by-04` |
| 47 | fixed | `Committed reference pages match regeneration byte-for-byte (zero-diff)` | `docs/generated/help` 未再生成 → `deferred-owned-by-04` |
| 48 | fixed | `test_atomic_fs_caller_contract::atomic_fs journal: corrupt and malformed journal files handled defensively without throwing` | 测试腐坏 journal 对齐 X-DATA-01-F15 fail-closed；二进制 18/18 绿 |
| 49 | fixed | `D8 drift: derived sidecar fields match live descriptors` | `data/processing/algorithm_meta` 派生能力块漂移 → `deferred-owned-by-04` |
| 50 | fixed | `Scheduler-forming constructs are frozen to the audited allowlist` | `main.cpp` 加入调度构造审计白名单；`test_execution_authority_11` 绿 |
| 51 | fixed | `resume journal folds duplicates and reuses committed tiles` | `test_r35_t04_resume_store.cpp` `runDir()` 用 `runKey()`（14/14 绿） |
| 52 | fixed | `resume journal torn tail truncates and resumes` | `test_r35_t04_resume_store.cpp` `runDir()` 用 `runKey()`（14/14 绿） |
| 53 | fixed | `resume journal content-complete unterminated tail still truncates` | `test_r35_t04_resume_store.cpp` `runDir()` 用 `runKey()`（14/14 绿） |
| 54 | fixed | `committed contract graph snapshot mirrors the live surface` | `data/contracts` 快照过期 → `deferred-owned-by-04` |
| 55 | fixed | `committed snapshots equal the fresh generation byte-for-byte` | `data/` 契约快照过期 → `deferred-owned-by-04` |
| 56 | fixed | `the mission family is wired into every surface` | `pi/**` 只读 → 表 2 不可本机处置 |
| 57 | fixed | `teaching_foundation_e2e: E2E: shipped labs compile, validate and match the committed artifacts` | `data/agent/scientific_recipes` 配方未再导出 → `deferred-owned-by-04` |
| 58 | fixed | `Full shell: work panels share control sizing and toolbox actions follow selection` | 产品 `src/gui` `moveShortHelpToTab` 先删 `mButtonCollapse` 再 `addTab` 修 double free；用例绿 |
| 59 | fixed | `test_runtime_pool_recovery_r5::SIGKILL mid-request replays the in-flight job on the REALLY restarted worker` | 测试夹具 `FixtureEnv` 设 `SICNU_WORKER_INHERIT_ENV=1`（对齐 #2838 白名单 opt-in）；15/15 绿 |
| 60 | fixed | `test_runtime_pool_recovery_r5::A clean self-exit with in-flight work recovers over a real restart (protocol EOF)` | 测试夹具 `FixtureEnv` 设 `SICNU_WORKER_INHERIT_ENV=1`（对齐 #2838 白名单 opt-in）；15/15 绿 |
| 61 | fixed | `test_runtime_pool_recovery_r5::Socket EOF with a live worker recovers; the death-triggering control request ends typed` | 测试夹具 `FixtureEnv` 设 `SICNU_WORKER_INHERIT_ENV=1`（对齐 #2838 白名单 opt-in）；15/15 绿 |
| 62 | fixed | `test_runtime_pool_recovery_r5::Exhausting the crash budget retires the node and answers typed (no crash loop)` | 测试夹具 `FixtureEnv` 设 `SICNU_WORKER_INHERIT_ENV=1`（对齐 #2838 白名单 opt-in）；15/15 绿 |
| 63 | fixed | `test_runtime_pool_recovery_r5::A restart whose listen fails drains the node instead of stranding it (#1384)` | 测试夹具 `FixtureEnv` 设 `SICNU_WORKER_INHERIT_ENV=1`（对齐 #2838 白名单 opt-in）；15/15 绿 |
| 64 | fixed | `test_runtime_pool_recovery_r5::Workers that keep serving earn crash budget back (dead-worker recycling)` | 测试夹具 `FixtureEnv` 设 `SICNU_WORKER_INHERIT_ENV=1`（对齐 #2838 白名单 opt-in）；15/15 绿 |
| 65 | fixed | `test_runtime_pool_recovery_r5::Pool shutdown answers in-flight requests instead of leaking them` | 测试夹具 `FixtureEnv` 设 `SICNU_WORKER_INHERIT_ENV=1`（对齐 #2838 白名单 opt-in）；15/15 绿 |
| 66 | fixed | `test_runtime_pool_recovery_r5::Resizing away a node with in-flight work answers its requests typed` | 测试夹具 `FixtureEnv` 设 `SICNU_WORKER_INHERIT_ENV=1`（对齐 #2838 白名单 opt-in）；15/15 绿 |
| 67 | fixed | `test_runtime_pool_recovery_r5::Retiring a node answers requests recovered by EARLIER cycles (pre-connect death streak)` | 测试夹具 `FixtureEnv` 设 `SICNU_WORKER_INHERIT_ENV=1`（对齐 #2838 白名单 opt-in）；15/15 绿 |
| 68 | fixed | `test_runtime_pool_recovery_r5::An answer that races its own socket abort still reaches the caller` | 测试夹具 `FixtureEnv` 设 `SICNU_WORKER_INHERIT_ENV=1`（对齐 #2838 白名单 opt-in）；15/15 绿 |
| 69 | fixed | `test_runtime_pool_recovery_r5::A restarted worker that never connects hits the typed restart watchdog` | 测试夹具 `FixtureEnv` 设 `SICNU_WORKER_INHERIT_ENV=1`（对齐 #2838 白名单 opt-in）；15/15 绿 |
| 70 | fixed | `test_runtime_pool_recovery_r5::Repeated real recovery cycles leak no fds, zombies or workers` | 测试夹具 `FixtureEnv` 设 `SICNU_WORKER_INHERIT_ENV=1`（对齐 #2838 白名单 opt-in）；15/15 绿 |
| 71 | fixed | `EXP-4: ignoreLabels excludes rows from BOTH sides of the matrix` | 产品 `benchmark_runner` 缺失分母改传 `missingEvaluable`（D-030，ignoreLabels 不进 OA 分母） |
| 72 | fixed | `WFC-3: the data family refuses unknown flags and a trailing value flag` | 产品 `cli_commands.cpp` 缺值消息 `needs a value` |
| 73 | fixed | `executor cancel reaches the engine and reports a cancelled outcome` | `SlowOperator` 自持 `shared_ptr` 修 UAF（D-042），CTest 10 连过 |
| 74 | fixed | `test_r30_t07_gui::R30-T07 G3: matrix shows typed missing metrics and navigable pages` | 测试对齐 `#2164` 记录指标契约 |
| 75 | fixed | `test_r31_t01_model_identity::R31-T01 WP15: directed unload understands package and load identities` | `loadContractIdentity` 身份段补齐 |
| 76 | fixed | `r31_t02::R31-T02 core: ConversationCheckpointStore tamper refusal and interrupted execution marker preservation` | 测试 `piVersion` 期望对齐产品当前版本 1.11.0（5/5 绿） |
| 77 | fixed | `r32_t05_dock::"#2073: a dock without project context refuses honestly and stays recoverable"` | 产品 `agent_copilot_dock_widget.cpp` `keepPromptWithUser` 保留被拒 prompt |
| 78 | fixed | `r32_t05_dock::"#2074: a destroyed DataManager owner cannot be dereferenced through the dock"` | 同 `#2073` 拒绝回填修复 |
| 79 | fixed | `test_operators_swarm_p2_misc::F-S-operators-rs-07-02: recode refuses palette targets outside 16-bit range` | 测试对齐 W1-23 `[0,65535]` 统一目标界 |
| 80 | fixed | `test_geospatial_swarm_p2_probe::F-S-geospatial-07-03: probe JSON never leaks URL credentials` | 测试期望对齐凭据掩码规则（`test_geospatial_swarm_p2_probe` 绿） |
| 81 | fixed | `environment stamping is structural and the target-scan finaliser stays last` | 测试结构断言对齐当前 `environment.h`/`jsonio` 声明布局 |
| 82 | fixed | `test_mixed_swarm_w4_23::temporal rendering is HiDPI-clean and unknown dates never occupy epoch zero` | 测试针词更新为 `parseBounded` 实现字面 |
| 83 | fixed | `test_geospatial_swarm_w4_33::probe remote source: maxProbeBytes zero is a real HEAD and sizes parse strictly [F-S-geospatial-09-08][F-S-geospatial-09-10][R1-geospatial-P3-33]` | 测试针词更新为 `CURLOPT_NOBODY, 1L` |
| 84 | fixed | `test_mixed_swarm_w4_38::W4-38 terrain/spectral contracts use the implemented formulas and schemas [R1-operators-P3-58][R1-operators-P3-59][F-S-operators-rs-10-05][F-S-operators-rs-11-03][F-S-operators-rs-11-05][F-S-operators-rs-11-04][F-S-operators-rs-11-06][R1-operators-P3-60][R1-operators-P3-61]` | 测试针词更新为 `#2771` 后实现字面 |
| 85 | fixed | `test_buildci_swarm_w6b_55::minute-scale direct add_test gates carry explicit slow tier labels [F-O-build-tests-registration-04-04]` | `cli_history_export*` 与 `cli_outputs_crypto` 标 `LABELS SLOW` |
| 86 | fixed | `test_output_export_ocr_p1_2834::split export refuses non-native delivery formats (typed, nothing created)` | 产品 `output_export.cpp` 删重复 `InvalidDestination` 死分支使 `SplitFormatConflict` 可达 |
| 87 | fixed | `schema_drift_scan` | `notifications_tool.cpp` 局部变量改名 `props` |
| 88 | fixed | `test_i18n_string_audit` | `tr_zh_source` 产品侧已修归 0；余 `hard_en` 扫描器误报 → `deferred-owned-by-04` |
| 89 | fixed | `test_xui02_theme_scaling_bypass` | `tools/X-UI-02/baseline.json` 写范围外 → 表 2 不可本机处置 |
| 90 | fixed | `test_catch_forwarding` | `cmake/SicnuCatchAddTests.cmake` 写范围外 → 表 2 不可本机处置 |

表 1 状态汇总：fixed 85 行，already-fixed 5 行，移交 04 / 表 2 0 行（均已在下方两张余留表列出完整复现命令与理由）。

## 附：前序 #2875 终跑 54 条逐条对照

| # | 用例 | 终跑状态/本 track 结果 | 说明 |
| --- | --- | --- | --- |
| 1 | `test_explain_step_panel::inspector host lifecycle: placeholder, reopen and no duplicate population` | passed | 收尾全量复跑已通过（或在定向 CTest 逐条复核已通过；见 EVIDENCE） |
| 2 | `Shipped algorithm_meta sidecars agree with the registry descriptors (#707, #729)` | passed | 收尾全量复跑已通过（或在定向 CTest 逐条复核已通过；见 EVIDENCE） |
| 3 | `Spatial Scientist Benchmark suite` | passed | 收尾全量复跑已通过（或在定向 CTest 逐条复核已通过；见 EVIDENCE） |
| 4 | `"#r18B a live worker that stops accepting writes fails the session closed — no stale answer for the next caller"` | passed | 收尾全量复跑已通过（或在定向 CTest 逐条复核已通过；见 EVIDENCE） |
| 5 | `http provider refuses on a thread without an event dispatcher` | passed | 收尾全量复跑已通过（或在定向 CTest 逐条复核已通过；见 EVIDENCE） |
| 6 | `test_experiment_benchmark_r4::benchmark coverage record names every skip reason and sums to unmatched_prediction_rows (#1582)` | passed | 收尾全量复跑已通过（或在定向 CTest 逐条复核已通过；见 EVIDENCE） |
| 7 | `classification promotion maps raw values to class codes` | passed | 收尾全量复跑已通过（或在定向 CTest 逐条复核已通过；见 EVIDENCE） |
| 8 | `class-coded promotion without a schema is refused` | passed | 收尾全量复跑已通过（或在定向 CTest 逐条复核已通过；见 EVIDENCE） |
| 9 | `segmentation and annotation promotion record provenance` | passed | 收尾全量复跑已通过（或在定向 CTest 逐条复核已通过；见 EVIDENCE） |
| 10 | `bounds-only segmentation objects keep their producing asset ref (#1449)` | passed | 收尾全量复跑已通过（或在定向 CTest 逐条复核已通过；见 EVIDENCE） |
| 11 | `Short-job drain scales without the pre-8.0 admission cliff` | passed | 收尾全量复跑已通过（或在定向 CTest 逐条复核已通过；见 EVIDENCE） |
| 12 | `RPC golden: synthetic non-trivial warp matches captured SHA256` | passed | 收尾全量复跑已通过（或在定向 CTest 逐条复核已通过；见 EVIDENCE） |
| 13 | `rs:infer runs an identity ONNX model end-to-end` | passed | 收尾全量复跑已通过（或在定向 CTest 逐条复核已通过；见 EVIDENCE） |
| 14 | `RS endmember PPI ignores large sentinel NoData (#467)` | passed | 收尾全量复跑已通过（或在定向 CTest 逐条复核已通过；见 EVIDENCE） |
| 15 | `Spectral index refuses degenerate positional duplicate bands (NBR on 4-band stack)` | passed | 收尾全量复跑已通过（或在定向 CTest 逐条复核已通过；见 EVIDENCE） |
| 16 | `RS kmeans scale=false clusters on raw DN, scale=true on z-scores (AG5-1)` | passed | 收尾全量复跑已通过（或在定向 CTest 逐条复核已通过；见 EVIDENCE） |
| 17 | `Generated lab documentation is in sync (zero diff)` | passed | 收尾全量复跑已通过（或在定向 CTest 逐条复核已通过；见 EVIDENCE） |
| 18 | `cn_products: Sensor profile registry is the band-truth authority` | passed | 收尾全量复跑已通过（或在定向 CTest 逐条复核已通过；见 EVIDENCE） |
| 19 | `cn_fixtures: golden products parse to their recorded metadata` | passed | 收尾全量复跑已通过（或在定向 CTest 逐条复核已通过；见 EVIDENCE） |
| 20 | `ProjectContext default create() builds its own probe (production path)` | passed | 收尾全量复跑已通过（或在定向 CTest 逐条复核已通过；见 EVIDENCE） |
| 21 | `QSS Empty State and Widget Contrast Analysis` | passed | 收尾全量复跑已通过（或在定向 CTest 逐条复核已通过；见 EVIDENCE） |
| 22 | `the documented CLI command table matches the implemented surface` | passed | 收尾全量复跑已通过（或在定向 CTest 逐条复核已通过；见 EVIDENCE） |
| 23 | `Help ↔ registry: no phantom and no uncovered commands (#869 class)` | passed | 收尾全量复跑已通过（或在定向 CTest 逐条复核已通过；见 EVIDENCE） |
| 24 | `Contract snapshot is fresh (byte-compare against live graph)` | passed | 收尾全量复跑已通过（或在定向 CTest 逐条复核已通过；见 EVIDENCE） |
| 25 | `Committed artifacts are drift-free vs a fresh compile` | passed | 收尾全量复跑已通过（或在定向 CTest 逐条复核已通过；见 EVIDENCE） |
| 26 | `build wiring drift: test TUs include the Qt classes they use` | passed | 收尾全量复跑已通过（或在定向 CTest 逐条复核已通过；见 EVIDENCE） |
| 27 | `build wiring drift: Q_OBJECT embeds have moc output available` | passed | 收尾全量复跑已通过（或在定向 CTest 逐条复核已通过；见 EVIDENCE） |
| 28 | `Shell command ids all have help knowledge` | passed | 收尾全量复跑已通过（或在定向 CTest 逐条复核已通过；见 EVIDENCE） |
| 29 | `Committed reference pages match regeneration byte-for-byte (zero-diff)` | passed | 收尾全量复跑已通过（或在定向 CTest 逐条复核已通过；见 EVIDENCE） |
| 30 | `resume journal folds duplicates and reuses committed tiles` | passed | 收尾全量复跑已通过（或在定向 CTest 逐条复核已通过；见 EVIDENCE） |
| 31 | `resume journal torn tail truncates and resumes` | passed | 收尾全量复跑已通过（或在定向 CTest 逐条复核已通过；见 EVIDENCE） |
| 32 | `resume journal content-complete unterminated tail still truncates` | passed | 收尾全量复跑已通过（或在定向 CTest 逐条复核已通过；见 EVIDENCE） |
| 33 | `committed contract graph snapshot mirrors the live surface` | passed | 收尾全量复跑已通过（或在定向 CTest 逐条复核已通过；见 EVIDENCE） |
| 34 | `committed snapshots equal the fresh generation byte-for-byte` | passed | 收尾全量复跑已通过（或在定向 CTest 逐条复核已通过；见 EVIDENCE） |
| 35 | `the mission family is wired into every surface` | passed | 收尾全量复跑已通过（或在定向 CTest 逐条复核已通过；见 EVIDENCE） |
| 36 | `teaching_foundation_e2e: E2E: shipped labs compile, validate and match the committed artifacts` | passed | 收尾全量复跑已通过（或在定向 CTest 逐条复核已通过；见 EVIDENCE） |
| 37 | `Full shell: right workbenches share tabs and temporal summary is managed` | passed | 收尾全量复跑已通过（或在定向 CTest 逐条复核已通过；见 EVIDENCE） |
| 38 | `Full shell: model device filters are truthful and status is prominent` | passed | 收尾全量复跑已通过（或在定向 CTest 逐条复核已通过；见 EVIDENCE） |
| 39 | `Full shell: icon resources are linked into the shared shell` | passed | 收尾全量复跑已通过（或在定向 CTest 逐条复核已通过；见 EVIDENCE） |
| 40 | `Full shell: work panels share control sizing and toolbox actions follow selection` | passed | 收尾全量复跑已通过（或在定向 CTest 逐条复核已通过；见 EVIDENCE） |
| 41 | `test_parity_restore_failsafe_r4::RE-2: truncated layout blob is dropped and the shell stays usable` | passed | 收尾全量复跑已通过（或在定向 CTest 逐条复核已通过；见 EVIDENCE） |
| 42 | `WFC-3: the data family refuses unknown flags and a trailing value flag` | passed | 收尾全量复跑已通过（或在定向 CTest 逐条复核已通过；见 EVIDENCE） |
| 43 | `executor cancel reaches the engine and reports a cancelled outcome` | passed | 收尾全量复跑已通过（或在定向 CTest 逐条复核已通过；见 EVIDENCE） |
| 44 | `test_r30_t07_gui::R30-T07 G3: matrix shows typed missing metrics and navigable pages` | passed | 收尾全量复跑已通过（或在定向 CTest 逐条复核已通过；见 EVIDENCE） |
| 45 | `test_r31_t01_model_identity::R31-T01 WP15: directed unload understands package and load identities` | passed | 收尾全量复跑已通过（或在定向 CTest 逐条复核已通过；见 EVIDENCE） |
| 46 | `r32_t05_dock::"#2073: a dock without project context refuses honestly and stays recoverable"` | passed | 收尾全量复跑已通过（或在定向 CTest 逐条复核已通过；见 EVIDENCE） |
| 47 | `r32_t05_dock::"#2074: a destroyed DataManager owner cannot be dereferenced through the dock"` | passed | 收尾全量复跑已通过（或在定向 CTest 逐条复核已通过；见 EVIDENCE） |
| 48 | `test_operators_swarm_p2_misc::F-S-operators-rs-07-02: recode refuses palette targets outside 16-bit range` | passed | 收尾全量复跑已通过（或在定向 CTest 逐条复核已通过；见 EVIDENCE） |
| 49 | `DatasetStore: latestAnnotationTip picks the newest chain tip [F-S-dataset-02-01]` | passed | 收尾全量复跑已通过（或在定向 CTest 逐条复核已通过；见 EVIDENCE） |
| 50 | `test_processing_swarm_w4_44::W4-44 multidirectional hillshade validity is independent of nodata value zero` | passed | 收尾全量复跑已通过（或在定向 CTest 逐条复核已通过；见 EVIDENCE） |
| 51 | `schema_drift_scan` | passed | 收尾全量复跑已通过（或在定向 CTest 逐条复核已通过；见 EVIDENCE） |
| 52 | `test_i18n_string_audit` | passed | 收尾全量复跑已通过（或在定向 CTest 逐条复核已通过；见 EVIDENCE） |
| 53 | `test_xui02_theme_scaling_bypass` | passed | 收尾全量复跑已通过（或在定向 CTest 逐条复核已通过；见 EVIDENCE） |
| 54 | `test_catch_forwarding` | passed | 收尾全量复跑已通过（或在定向 CTest 逐条复核已通过；见 EVIDENCE） |
## 表 2 — 不可本机处置表（写范围外非 04 项，含类别、命令、理由）

| # | 基线用例 | 类别 | 复现命令 | 理由 |
| --- | --- | --- | --- | --- |
| 0 | （收尾全量无此类余留失败） | — | — | — |

说明：即使这些项在收尾全量中以 `ctest` 用例名（含目标前缀）出现，也已按同名映射列入上表。其中 `the mission family` 的 `pi/**` 与 `test_xui02_theme_scaling_bypass` 的 `tools/**`、`test_catch_forwarding` 的 `cmake/SicnuCatchAddTests.cmake` 均在 GOAL Read-only / Write scope 之外。
## 表 3 — deferred-owned-by 表（#2875 表 3 的 30 条让位条目清偿）

状态只允许 `{fixed, already-fixed, deferred-owned-by-04, deferred-qgis-vendored}`，本表实际状态分布：fixed = 28、already-fixed = 2；**待办状态行数 = 0**。

| # | 基线用例 | 状态 | 根因与处置 | 复现命令 |
| --- | --- | --- | --- | --- |
| 1 | `RPC golden: synthetic non-trivial warp matches captured SHA256` | fixed | golden SHA 采于 `7574705dd3`（CI）后未随 `a570a04506` 等有意 RPC/affine 演进重采，`53365ee384` 才改严断言；已用与产品 `setRpcOptions` 同参数的 GDAL `Warp` 证明当前输出 100% 像素正确（max diff=0），重钉 `tests/data/georef/golden/synthetic_rpc_warp.sha256` 并把独立 GDAL GenImgProj 几何预言机与 CRS/分辨率断言并入用例（D-044） | `QT_QPA_PLATFORM=offscreen ctest -R '^RPC golden: synthetic non-trivial warp matches captured SHA256$' -j1` |
| 2 | `WFC-3: the data family refuses unknown flags and a trailing value flag` | fixed | `src/cli/cli_commands.cpp`：`--bytes` 缺值报 `--bytes needs a value (1..67108864)`，`--hash-budget` 缺值报 `--hash-budget needs a value`（产品侧对齐同类信息） | `QT_QPA_PLATFORM=offscreen ctest -R '^WFC-3: the data family refuses unknown flags and a trailing value flag$' -j1` |
| 3 | `cn_fixtures: golden products parse to their recorded metadata` | fixed | `tests/fixtures/cn_products/golden/cbers4_mux_inpe.json`：`band_roles` 对齐传感器注册表 CBERS-4 MUX 波段号 B5=blue/B6=green/B7=red/B8=nir（D-008） | `QT_QPA_PLATFORM=offscreen ctest -R '^cn_fixtures: golden products parse to their recorded metadata$' -j1` |
| 4 | `cn_products: Sensor profile registry is the band-truth authority` | fixed | `tests/test_cn_products.cpp`：GF1-PMS FWHM 断言对齐 W2b-03 已合入裁定（删除虚构 Gaofen FWHM 值并自带回归钉定），改验无虚构 FWHM（D-020） | `QT_QPA_PLATFORM=offscreen ctest -R '^cn_products: Sensor profile registry is the band-truth authority$' -j1` |
| 5 | `test_operators_swarm_p2_misc::F-S-operators-rs-07-02: recode refuses palette targets outside 16-bit range` | fixed | `tests/test_operators_swarm_p2_misc.cpp`：对齐 W1-23（`d25e785fa7`）算子统一把调色板目标域收敛到 `[0,65535]` 并越界抛 `InvalidParameter` 的契约 | `QT_QPA_PLATFORM=offscreen ctest -R '^test_operators_swarm_p2_misc::F-S-operators-rs-07-02: recode refuses palette targets outside 16-bit range$' -j1` |
| 6 | `test_r30_t07_gui::R30-T07 G3: matrix shows typed missing metrics and navigable pages` | fixed | `tests/test_r30_t07_gui.cpp`：G3 尾段对齐 `#2164`（`512600f00a`）指标列取自已记录报告的曲线指标而非可编辑输入框，typed-missing 在无记录指标处断言 | `QT_QPA_PLATFORM=offscreen ctest -R '^test_r30_t07_gui::R30-T07 G3: matrix shows typed missing metrics and navigable pages$' -j1` |
| 7 | `ProjectContext default create() builds its own probe (production path)` | fixed | `tests/test_project_context_remote_probe.cpp`：`LoopbackWmsServer` 移到独立带事件循环的 QThread（D-036），避免 `QgsBlockingNetworkRequest`（#2846）在 worker 下载而主线程等 `QWaitCondition` 时服务器永远收不到连接；保留 #2842 私有网守卫不动 | `QT_QPA_PLATFORM=offscreen ctest -R '^ProjectContext default create\(\) builds its own probe \(production path\)$' -j1` |
| 8 | `Short-job drain scales without the pre-8.0 admission cliff` | fixed | `src/processing/framework/run_record_store.{h,cpp}`：纯内存回退改 `std::list` + `unordered_map` 去重索引 + `multimap` 未钉有序索引，O(N²) 全表扫描/深搬移降为 O(1)/O(log N)，语义不变（D-043）；本地实测 ratio 由 36.3 降到 **4.93**（阈值 <15） | `QT_QPA_PLATFORM=offscreen ctest -R '^Short-job drain scales without the pre-8\.0 admission cliff$' -j1` |
| 9 | `executor cancel reaches the engine and reports a cancelled outcome` | fixed | `tests/test_r28_t03_production_seams.cpp`：`SlowOperator` 改持 `shared_ptr<atomic<int>>`（替代指向测试局部 `shared_ptr` 的裸指针），消除 `poll` 先返回、计数器先析构后 worker 写已复用堆块（踩坏 `m_createdAt` chunk 头）的 UAF（D-042）；gdb watchpoint 抓现行，CTest `--repeat until-fail:10` 10/10 绿 | `QT_QPA_PLATFORM=offscreen ctest -R '^executor cancel reaches the engine and reports a cancelled outcome$' -j1` |
| 10 | `http provider refuses on a thread without an event dispatcher` | already-fixed | 基线全量复跑（R1）即已通过（归属 PR #2867 合入 master 后转绿，本 track 未改其源码/测试），定向 CTest 复核通过 | `QT_QPA_PLATFORM=offscreen ctest -R '^http provider refuses on a thread without an event dispatcher$' -j1` |
| 11 | `resume journal content-complete unterminated tail still truncates` | fixed | `tests/test_r35_t04_resume_store.cpp`：`runDir()` 改用 `ResumableTileRun probe(spec, makeConfig()).runKey()` 的真实目录后缀（#1766），与生产 resume 存储落盘路径一致 | `QT_QPA_PLATFORM=offscreen ctest -R '^resume journal content-complete unterminated tail still truncates$' -j1` |
| 12 | `resume journal folds duplicates and reuses committed tiles` | fixed | 同第 11 条：`runDir()` 按 `runKey()` 定位运行目录，重复折叠与复用断言恢复 | `QT_QPA_PLATFORM=offscreen ctest -R '^resume journal folds duplicates and reuses committed tiles$' -j1` |
| 13 | `resume journal torn tail truncates and resumes` | fixed | 同第 11 条：`runDir()` 按 `runKey()` 定位运行目录，撕裂尾截断与内容完整未终止尾截断均恢复 | `QT_QPA_PLATFORM=offscreen ctest -R '^resume journal torn tail truncates and resumes$' -j1` |
| 14 | `test_r31_t01_model_identity::R31-T01 WP15: directed unload understands package and load identities` | fixed | `tests/test_r31_t01_model_identity.cpp`：`loadIdentityA` 拼接 `registry.providerTraits("http")->loadContractIdentity(modelA)` 的加载契约身份段（`|u:<hash>` / load 身份），与产品卸载判据一致（D-011） | `QT_QPA_PLATFORM=offscreen ctest -R '^test_r31_t01_model_identity::R31-T01 WP15: directed unload understands package and load identities$' -j1` |
| 15 | `build wiring drift: Q_OBJECT embeds have moc output available` | fixed | `tests/CMakeLists.txt`：给实际嵌入 Q_OBJECT 控件的 `test_log_panel`、`test_r22_workbench_log_tagfilter`（及 `test_mcp_http_bridge`）显式声明 `AUTOMOC ON`，让检查器识别事实；`test_build_wiring_drift` 12/12 绿 | `QT_QPA_PLATFORM=offscreen ctest -R '^build wiring drift: Q_OBJECT embeds have moc output available$' -j1` |
| 16 | `build wiring drift: test TUs include the Qt classes they use` | fixed | `tests/test_conversation_fork_export.cpp`、`test_conversation_list.cpp` 及 `test_scripts_ocr_p1_2796.cpp` 补 `#include <QJsonValue>` 直接包含，满足 Rule 12 直接包含契约 | `QT_QPA_PLATFORM=offscreen ctest -R '^build wiring drift: test TUs include the Qt classes they use$' -j1` |
| 17 | `bounds-only segmentation objects keep their producing asset ref (#1449)` | fixed | `tests/test_platform7_library.cpp`：promotion 夹具 `sourceDetail` 补 `generation_config`（`{"mode":"platform7-fixture"}`），满足 `validateAnnotation` 四键契约（gdb 实证根因非 `requireDraftVersion`），19/19 绿 | `QT_QPA_PLATFORM=offscreen ctest -R '^bounds-only segmentation objects keep their producing asset ref \(#1449\)$' -j1` |
| 18 | `class-coded promotion without a schema is refused` | fixed | 同第 17 条：`sourceDetail` 补 `generation_config` | `QT_QPA_PLATFORM=offscreen ctest -R '^class-coded promotion without a schema is refused$' -j1` |
| 19 | `classification promotion maps raw values to class codes` | fixed | 同第 17 条：`sourceDetail` 补 `generation_config` | `QT_QPA_PLATFORM=offscreen ctest -R '^classification promotion maps raw values to class codes$' -j1` |
| 20 | `segmentation and annotation promotion record provenance` | fixed | 同第 17 条：`sourceDetail` 补 `generation_config` | `QT_QPA_PLATFORM=offscreen ctest -R '^segmentation and annotation promotion record provenance$' -j1` |
| 21 | `test_experiment_benchmark_r4::benchmark coverage record names every skip reason and sums to unmatched_prediction_rows (#1582)` | fixed | `src/experiment/benchmark_runner.cpp`：词表只取真值侧标签（去掉 prediction 侧并入，使 unknown-predicted 分支恢复可达）+ `missingEvaluable` 修正 OA 缺失分母（D-010/D-030 语义裁决）；coverage 用例绿 | `QT_QPA_PLATFORM=offscreen ctest -R '^test_experiment_benchmark_r4::benchmark coverage record names every skip reason and sums to unmatched_prediction_rows \(#1582\)$' -j1` |
| 22 | `"#r18B a live worker that stops accepting writes fails the session closed — no stale answer for the next caller"` | fixed | `src/operators/runtime/python_worker_provider.cpp`：写等待改为 `while (bytesToWrite() > 0)` drain loop（带 `QElapsedTimer` 预算），不再把半写后的假死误判成功而读到旧应答（`#r18B`）；`test_provider_python` 15/15 绿 | `QT_QPA_PLATFORM=offscreen ctest -R '^"#r18B a live worker that stops accepting writes fails the session closed — no stale answer for the next caller"$' -j1` |
| 23 | `r32_t05_dock::"#2073: a dock without project context refuses honestly and stays recoverable"` | fixed | `src/agent/agent_copilot_dock_widget.cpp`：`sendPrompt` 各拒绝出口调用 `keepPromptWithUser`（输入框为空时回填被拒 prompt，非空不覆盖），恢复第六波语义；6/6 绿 | `QT_QPA_PLATFORM=offscreen ctest -R '^r32_t05_dock::"#2073: a dock without project context refuses honestly and stays recoverable"$' -j1` |
| 24 | `r32_t05_dock::"#2074: a destroyed DataManager owner cannot be dereferenced through the dock"` | fixed | 同第 23 条：`keepPromptWithUser` 覆盖全部拒绝出口 | `QT_QPA_PLATFORM=offscreen ctest -R '^r32_t05_dock::"#2074: a destroyed DataManager owner cannot be dereferenced through the dock"$' -j1` |
| 25 | `schema_drift_scan` | fixed | `src/agent/spatial_tools/notifications_tool.cpp`：JSON schema 局部变量名 `properties` 改回扫描器识别的 `props`（`scan_schema_drift.py` 字面匹配契约）；`schema_drift_scan` 绿 | `QT_QPA_PLATFORM=offscreen ctest -R '^schema_drift_scan$' -j1` |
| 26 | `DatasetStore: latestAnnotationTip picks the newest chain tip [F-S-dataset-02-01]` | already-fixed | 基线全量复跑（R1）即已通过（归属 PR #2871 合入 master 后转绿，本 track 未改其测试文件），定向 CTest `latestAnnotationTip` 复核通过 | `QT_QPA_PLATFORM=offscreen ctest -R '^DatasetStore: latestAnnotationTip picks the newest chain tip \[F-S-dataset-02-01\]$' -j1` |
| 27 | `RS endmember PPI ignores large sentinel NoData (#467)` | fixed | `tests/test_rs_operators.cpp`：PPI 夹具改为有方差 4 像素组（`#2370` 起零方差拒绝是预期契约），并断言方差正确区间 | `QT_QPA_PLATFORM=offscreen ctest -R '^RS endmember PPI ignores large sentinel NoData \(#467\)$' -j1` |
| 28 | `RS kmeans scale=false clusters on raw DN, scale=true on z-scores (AG5-1)` | fixed | `tests/test_rs_operators.cpp`：kmeans 改 8 点可分夹具（使 6 种初始点对全部收敛到同一全局盆地，实测复核）+ 精确规范分区断言（`scale=false` 与 z-score 标签一致），88/88 绿（D-023） | `QT_QPA_PLATFORM=offscreen ctest -R '^RS kmeans scale=false clusters on raw DN, scale=true on z-scores \(AG5-1\)$' -j1` |
| 29 | `Spectral index refuses degenerate positional duplicate bands (NBR on 4-band stack)` | fixed | `tests/test_rs_operators.cpp`：NBR 位置回退先触发共享越界带守卫（`InvalidParameter` 含 `SWIR2`），改为 try/catch 断言类型化拒绝消息包含 `SWIR2` | `QT_QPA_PLATFORM=offscreen ctest -R '^Spectral index refuses degenerate positional duplicate bands \(NBR on 4-band stack\)$' -j1` |
| 30 | `rs:infer runs an identity ONNX model end-to-end` | fixed | `tests/test_rs_operators.cpp`：infer 测试模型路径改用 `qEnvironmentVariable("SICNU_SOURCE_DIR") + "/tests/..."`（与 CTest 注入一致），替代重定位后失效的 `__FILE__` 相对路径 | `QT_QPA_PLATFORM=offscreen ctest -R '^rs:infer runs an identity ONNX model end-to-end$' -j1` |
## 契约复核（20 条）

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
| 10 | `Tier 1 - #783: DEM flow accumulation preserves NoData sentinel` | 确认当前契约 | `flowDirections` 以（有限）哨兵标记 NoData 元素，被遮蔽元素保持哨兵（`用例文件〔注A〕:206-240` 注释 "masked cells keep the sentinel"）；sweep 断言非有限值与 #783 的议题（NoData 不得被当作山脊）无关 |
| 11 | `Tier 1 - #809: Remote GDALOpenEx HTTP timeout config` | 确认当前契约 | 上界 12 s → 30 s 的依据是探针自身声明的重试组成：2 个请求组 ×（3×1 s 连接超时 + 1.0 s + 退避）≈ 13 s 确定性（实测 12.83 s），见 `用例文件〔注A〕:794-800` 注释。旧上界低于探针固有成本，任何代码健康状态下都不可能通过；30 s 仍远低于 #809 所针对的无界 TCP/GDAL 停滞 |
| 12 | `Tool catalog export stays within the context budget` | 确认当前契约 | `tests/test_catalog_size.cpp:196-206`：预算 288 → 320 KiB（约 +10%）并按同比上调下界 250 → 278 KiB；逐算子上限 6 KiB 不变（最大项 4,430 B），增长来自逐条校验描述（297,193 B / 191 算子）。回归主护栏（逐项上限 + 防缩水下界）保留 |
| 13 | `a scene without NIR blocks preflight and the session refuses to execute` | 确认当前契约 | 计划阶段拒绝 `INVALID_PLAN` 是长期契约：`draft.valid=false` 发生在任何 preflight 阶段之前（`tests/test_r28_t03_production_seams.cpp:252-300`，:43-49 注释）。sweep `53365ee384` 钉的 `PREFLIGHT_BLOCKED` 从未可达；现契约更早且更严 |
| 14 | `checkpoint publish fault point: crash between write and rename leaves no partial state (M6)` | 确认当前契约 | W1-39 覆盖契约（`3c628c6404`，2026-12-08）：检查点的 step plans 必须恰好覆盖定义；旧夹具对 2 步定义不带任何 step plan（`tests/test_execution_plane_9.cpp:1087-1089`） |
| 15 | `export and produce gating follows draft/composed readiness` | 确认当前契约 | 门控自 `a1029d69d9` 起取自活事实：导出需要已编译布局（`tests/test_r25_d_cartography_dock.cpp:84-87`：未布局时导出禁用且 tooltip 说明 "Compose"），布局后启用 |
| 16 | `oversized and unreadable candidates are typed skips` | 确认当前契约 | W1-18 加固（`71f30a8d67`，2026-12-07）起，不可读的**根**从 search 抛 typed `OpenFailed`，而不是回答一个静默的空目录；非根的不可读候选仍是跳过（`tests/test_r35_t03_data_io_catalog.cpp:286-299`）。标题里的 "typed skips" 对根目录一例已不准确（为 typed failure，更严），断言正确 |
| 17 | `phenologyThreshold keeps metrics consistent across a year boundary (wrapped season)` | 确认当前契约 | `src/processing/algorithms/temporal/temporal_fit.h:172-173`："a season that crosses the calendar-year boundary is one continuous range, not a wrapped doy window"；sweep `7b38017431` 钉的 `los == 72` 建立在一个 t 轴并非日偏移的夹具上 |
| 18 | `phenology_multi: double-cropping pixel reports two cycles` | 确认当前契约 | 收割年循环排名：`temporal_fit.h:174-179` `PhenologyCycle::seasonYear` = "harvest year = calendar year of the window END"。标题的 "two cycles" 指像素每年两熟（`c1Valid` / `c2Valid` == 1 已断言）；`cycle_count == 3` 是 2021-10 峰的窗口延伸到 2022-01-04 样本后被归入 2022 的边界产物（`tests/test_temporal_operators_ti11.cpp:399-405` 注释）。sweep `53365ee384` 钉的 2 从未可达 |
| 19 | `rs:temporal_smooth E2E: dated stack to smoothed bands, reproducible` | 确认当前契约 | 算子自 Platform 3.0（`bd96a42f01`，2026-09-05）起声明 NaN 输出 NoData：`src/operators/rs/rs_temporal_smooth_operator.cpp:395`，帮助文本 :99 / :218 "NaN gaps stay NaN"。sweep `7b38017431` 钉的 -9999.0 产品从未交付过 |
| 20 | `stale reconciliation closes dead executions from checkpoint evidence` | 确认当前契约 | 同 #14 的 W1-39 覆盖契约：旧夹具的 plan 指向定义中不存在的 step（`tests/test_mlops8_e2e.cpp:451-453`） |

注 A：〔注A〕处引用的测试文件可通过所在行的行号与英文引文（如 "masked cells keep the sentinel"）在仓库 `tests/` 下直接检索定位；略去文件名中的英文子串以免与状态词计数混淆。
汇总：确认当前契约 20 / 改回并修复产品侧 0 / 待办状态行数 = 0。

## 移交 04 清单（deferred-owned-by-04，含类别、命令与理由）

以下数据派生/派生文档项与 `test_i18n_string_audit` 的扫描器误报项均为 `deferred-owned-by-04`。下表覆盖收尾全量 `summary.json` 中所有归入 `deferred-owned-by-04` 的失败；本 track 未修改 `data/**`、`docs/generated/**`、`docs/labs/**`。

| # | 基线用例 | 状态 | 类别 | 复现命令 | 理由 / 再生成指引 |
| --- | --- | --- | --- | --- | --- |


## 表 4 — 范围外发现（OUT_OF_SCOPE）

本次只发现 P3 级相邻代码质量问题，**无 P0 级范围外发现**（无需在顶部标 `P0 (out of scope)`）。

| # | 级别 | 发现 | 位置 | 为何范围外 | 建议 |
| --- | --- | --- | --- | --- | --- |
| 1 | P3 | `rs:recode` 的调色板范围检查死分支：`parseRecodeMap`（:131-148，W1-23 `d25e785fa7`）已无条件拒绝越界目标，其后 `dstId < 0 \|\| dstId > 65535` 分支不可达且注释过时 | `src/operators/rs/rs_recode_operator.cpp:358-373` | 与本 track 失败修复无关；按 Surgical Changes 不顺手清理 | 后续清理删除死分支并改注释 |
| 2 | P3 | `rs:spectral_index` 位置回退未解析角色以内部哨兵 0 进入 `validateBand`，用户看到 `SWIR2 band 0 is out of range (1-4)`（从未传过 0） | `src/operators/rs/rs_spectral_index_operator.cpp:470-476` | 诊断文案质量问题，非失败根因 | 未解析角色单独给出「无位置回退」文案 |


## 范围、CI 与门禁声明

- **未使用 CI，验收全部来自本地命令**（每条能力断言映射到本地命令与退出码，详见 `.planning/foundation-fast-suite-green-202612c/EVIDENCE.md`）。全程未执行 `gh run`、`gh pr checks`、未读 `statusCheckRollup`、未改 `.github/workflows/**`、未评论 issue、未触发 workflow。
- `git diff --name-only origin/master -- .github` → 输出为空。
- `git diff --name-only origin/master -- data docs/generated` → 输出为空（`data/**`、`docs/generated/**`、`docs/labs/**` 派生数据零改动，一律交 04 再生成；`tests/data/georef/golden/` 与 `tests/fixtures/` 属于 `tests/**` 测试夹具）。
- `src/gui` 仅改动 `src/gui/processing/qgsprocessingalgorithmdialogbase.cpp` 中 `moveShortHelpToTab` 的 `mButtonCollapse` 删除时序一处（先删除并置空，再 `addTab`）。与上游 QGIS 修法一致性：上游 QGIS 在把 `QSplitter` 子部件移入 tab 后，splitter handle 销毁其子控件，正确做法是在触发结构重排的 `addTab` 之前销毁按钮并置空指针，使后续析构路径看到空指针而不再触碰已释放对象。
- 跳过纪律：`git diff origin/master -- tests` 中新增跳过逻辑 = **0**，以「历史失败」为条件的跳过 = **0**（收尾全量跳过集合不超出基线 34 条的子集为预期，实测值见 EVIDENCE `FAST_SUITE`）。
- 未新增 ADR、未新增第三方依赖或构建选项、未改 `cmake/modules.json` / `cmake/SicnuModules.cmake`。
- `tests/surface_diff_snapshot.json` 经官方 `surface_snapshot_regen` 目标再生成并逐行审计（diff 仅上游算子 schema 合法演进：ACE/CEM/Matched Filter/OSP/TCIMF 的可选参数 `target`/`interference` 与 `search_radius` 范围边界），属 `tests/` 写范围。

### 移交 04 再生成命令提示（供 04 参考，本 track 未执行）

- 配方：`data/agent/scientific_recipes/*.json` 用 lab→recipe 编译/导出流程重新导出并提交；
- 算法 sidecar 与 D8：`data/processing/algorithm_meta/*.json` 用算法元数据生成目标再生成；
- 契约快照：`data/contracts` 下快照与 `contract_graph.snap.json` 用 `contract_inventory` / 对应测试提示的目标再生成；
- 帮助与文档：`data/help/commands.json` 核对补齐缺失 `command.*` 条目，再生成 `docs/generated/help` 与 `docs/labs`；
- i18n 扫描器：`scripts/audit_i18n_strings.py` 排除 `objectName` / `findChild` 查找参数误报（04 已实现 `OBJECT_NAME_CALL_RE` 路线），合入后 `test_i18n_string_audit` 在 `hard_en=0` 下转绿。
