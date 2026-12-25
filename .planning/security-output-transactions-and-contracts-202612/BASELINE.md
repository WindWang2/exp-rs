# BASELINE — security-output-transactions-and-contracts-202612

Captured: 2026-12-24 · worktree `../exp-rs-security-output-transactions-and-contracts-202612` · branch `zcode/security-output-transactions-and-contracts-202612`

## Phase 0 step 1 — master 状态

- `git fetch origin --prune` → exit 0
- `origin/master` = `8de0c23f442541b1599363d40c254c8ed5978e65`（与 GOAL 捕获一致，无新提交）
- `git log --oneline 8de0c23f4..origin/master` → 空（无输出，0 commits ahead）

## Phase 0 step 2 — gh 登录态

- `gh auth status` → Logged in to github.com account WindWang2 (keyring), Active account: true（Linux 宿主，无需 APPDATA workaround）
- GitHub API 偶发 TLS handshake timeout：`gh issue view 2772/2818` 首次失败，重试 1 次成功；`gh pr diff 2863` 首次失败 exit 1，重试 1 次成功（符合 GOAL"重试 2 次"预期）

## Phase 0 step 3 — 开放 PR 与认领核对

- `gh pr list --state open --limit 50` → 2 个：#2863（base `master`，head `zcode/p0-batch-202612`，56 files）、#2864（base `zcode/p0-batch-202612`，head `zcode/p1-batch2-202612`，15 files）
- #2863 正文认领：P0 全部 14（#2746–#2759 簇）+ P1 17（#2792 #2820 #2793 #2853 #2825 #2808 #2764 #2824 #2851 #2852 #2822 #2823 #2771 #2774 #2817 #2801 #2804 #2805）
- #2864 正文认领：P1 5（#2850 #2842 #2840 #2841 #2836）
- **本 track 21 条（#2761 #2762 #2763 #2767 #2768 #2769 #2772 #2773 #2777 #2782 #2783 #2784 #2785 #2786 #2787 #2796 #2797 #2798 #2799 #2818 #2819）逐条核对：全部 `OPEN`，均未被 #2863/#2864 认领，无重叠认领 → 全部保留在本 track**
- 开放 PR 未覆盖本 track Mission 的 ≥ 50%（#2863+#2864 的 25 个认领 issue 与本 track 21 个零交集）→ 不触发停止条款

### OWNED_BY_OPEN_PR 表（本 track Write scope ∩ 开放 PR 文件清单）

| 文件 | 开放 PR | PR 对该文件的 hunk | 本 track 认领 issue 的修复位点 | 裁决 |
|---|---|---|---|---|
| `src/geospatial/fabric/catalog_service.cpp` | #2863 | #2774 collection 过滤修复 | （#2775 不在本 track 认领清单内） | 不触碰；无 track 内 issue 依赖 |
| `src/operators/runtime/python_environment.cpp` | #2863 | #2759 parseBounded 迁移（`parseJson`） | #2773 位点 `QLockFile lock(env.directory + ".prepare.lock")`（:676 附近）——**PR hunk 不修 #2773** | #2773 → `deferred-owned-by-2863`（GOAL 明文指定），PR 合入后由后续 track 修复 |
| `src/geospatial/util/atomic_fs.cpp` | #2863 | #2759 parseBounded 迁移（`recoverFromJournalFile`，文件中部） | 本 track 仅**新增** staged-publish 助手/注释（文件尾部新增函数 + 头文件声明），与 hunk 函数不相交 | 保留在 Write scope；rebase 冲突风险极低 |
| `src/geospatial/products/sensor_profile.cpp` | #2863 | #2759 parseBounded 迁移（`familyJson`） | #2777 修复位点在 `cn_product_metadata.cpp`（`normalizeCnBandId` 应用点），预计不触碰 sensor_profile.cpp | 若实现确需改 sensor_profile.cpp → 重新核对 hunk 再定；当前裁决：不触碰 |
| `src/operators/rs/rs_recode_operator.cpp` | #2863 | #2759 parseBounded 迁移（`parseRecodeMap` 字符串分支） | #2769 修复位点在 recode 主循环/`toLabel`/输出创建（`NoData` 处理），与 `parseRecodeMap` 不相交 | 保留在 Write scope；rebase 冲突风险低 |
| `src/operators/rs/rs_obia_common.cpp` | #2863 | #2759 parseBounded 迁移（`objectParam`） | #2798 修复位点在 `rs_obia_features_operator.cpp`（网格校验，复用 `compareGrids` 只读调用） | 不触碰 rs_obia_common.cpp |

#2864 的 15 文件与本 track Write scope 零交集（`rs_classifier_mlp/normalbayes/random_forest.cpp` 非 `rs_classifier_svm.cpp`；`network_probe.cpp` 本 track 只读）。

## Phase 0 step 4/5 — 依据文档（已读）

- `review/PROMPT_DEFECTS.md` Part II：24 track 事实标准归纳（L1 一次性 epic/终态 PR 不合并、master 只读+worktree 先行、无 CI 本地证据、子代理只读对抗审查、-j2 家族、FAIL-honesty、review gate P0/P1=0）
- `docs/agents/goal-template.md`：存在性断言两条命令（runbook 第 5 步）、不可判定词封闭清单
- OCR 深审索引 #2861 正文：P0 14 / P1 94 / P2 627 / P3 239（已粘入 issue 表）
- `.planning/foundation-ui-agent-swarm-p2-burn-202612/PR_BODY.md`「#2319 接入表」：判定体系接入方式 = 各模块保留自有 wire 拼写与枚举名，聚合走 `latticeCombine`；空证据 → Indeterminate；不新增判定词
- `CONTEXT.md` 词条：Operator（JSON 参数/结果 seam，kernel 不动）、Determinism Grade、Tool Call Dispatcher（OutputCommitter 事务化输出提交）、Execution Id（`task-<taskId>` wire 身份）
- `docs/adr/0211-cli-error-contract-vs-agent-envelope-adapter.md`：类型化拒绝沿用 `E-<n>:<SYMBOL>` + `error_details` 四元组（CLI 侧）/ `HarnessError` 符号码分类（agent 侧），两契约不合并、走 adapter
- `docs/adr/0214-output-publish-and-convert.md`：输出发布已有"staging dir + single rename"决策先例（0214 §5：staging 目录 + 原子改名、目标必须不存在、预算门）
- `ls docs/adr | tail`：`0213-run-history-record.md` + `0213-session-resilience.md`（0213 撞号确认）、`0214-output-publish-and-convert.md` 为当前最大号 → 本 track 若需新 ADR 从 **0215** 起；裁决：atomic_fs 既有约定已足够（ADR 0214 §5 + atomic_fs.h 契约头注释），**不新增 ADR**

## Phase 0 step 6 — 接口盘点

### atomic_fs.h staged-publish 入口（`src/geospatial/util/atomic_fs.h`，namespace `sicnu::geo::atomic_fs`）

| 入口 | 用途 | 本 track 接入点 |
|---|---|---|
| `stagedPathFor(target)` | 同目录唯一 staging 路径，O_EXCL 预创建 | writer 直接写文件的场景 |
| `reservedStagedPathFor(target)` | 只生成唯一 staging 名不创建（GDALCreate/GDALWarp 类拒绝已存在目标的 creator 用） | #2762 warp、#2797 continuum/normalize/stack、#2768 OTB 参数路径 |
| `fsyncFile(path)` | 内容+元数据落盘 | 发布前校验后 |
| `publishStagedFile(staged, target)` | POSIX rename(2) / Windows ReplaceFileW·MoveFileExW，fail-closed GeoError | 单文件发布 |
| `publishStagedGroup(stagedMain, targetMain)` | 多文件组 sidecar-first main-last | （本 track 单文件为主，备用） |
| `discardStaged(stagedMain)` | 删除 staged 文件及其 sidecar | 失败/取消清理 |
| `renameReplaceQuiet(from,to)` | best-effort 替换改名（GC/quarantine/soft 路径） | OTB `.partial` 清理语义参考 |
| `writeFileAtomic(target, writer)` | staged→fsync→publish 一体化，异常时 discard+rethrow | 文本/JSON 小文件（备用） |
| `removeFileQuiet(path)` | 静默删除 | 清理辅助 |

裁决（Autonomy default #3）：**沿用 `atomic_fs` 既有命名，不新增 `sicnu::publish::stagedWrite()`** —— 五个写入点全部可用 `reservedStagedPathFor` + `publishStagedFile` + `discardStaged` 表达；仅当出现五处共同的样板无法薄接入时才新增薄 helper（放 `atomic_fs` 命名空间内）。

### result_lattice 聚合接口（`src/verification/result_lattice.h`，namespace `sicnu::verification`）

- `enum class LatticeVerdict { Pass, Fail, Indeterminate }`
- `latticeCombine(first, last)` / `latticeCombine({...})`：空 → Indeterminate；any Fail → Fail；any Indeterminate → Indeterminate；else Pass
- `latticeFromCheck(passed, errorSeverity)`：passed→Pass；failed+error→Fail；failed+非 error→Indeterminate
- #2785/#2786/#2787 接入方式：映射到 lattice 聚合，空/不可比较证据 → Indeterminate（或各模块既有 incomplete/evidence-gap 拼写），不新增判定词

### 各认领 issue 的修复位点（以 issue 正文"位置"为准；行号为 8de0c23f4 基线）

| Issue | 位置（issue 正文） | 复现要点 | 函数/符号锚点 |
|---|---|---|---|
| #2761 | `src/processing/algorithms/sar/sar_speckle.cpp:389`（同段 :464） | geocode 五波段产品 band=2 (gamma0) → speckle → 输出仍写 dataset 级 sigma0 | `recognizedSarState(src)`；应改用 `effectiveBandRadiometricState(src, band)`；`kCalibrationKey`/`kRadiometricStateKey` 写入点 |
| #2762 | `src/processing/algorithms/satellite_products.cpp:974` | `dstCrs` 非空 + 目标已存在 → warp 直接覆盖 absOut，失败/取消毁旧成果 | `warpToCrs(sinuPath, absOut, dstCrs, …)`；对照同文件 `assignModisSinusoidalGeoref`/`stackToGeoTiff` 已有 `makeStagedRasterOutput` 模式 |
| #2763 | `src/processing/algorithms/satellite_products.cpp:1093` | MTL `FILE_NAME_BAND_1 = "../../confidential.tif"`（或绝对路径）→ GDAL 打开并复制进输出 | `const QString bandPath = rootDir.absoluteFilePath(p.second);` → 需拒绝绝对路径/`..`/vsi，canonical 包含校验 |
| #2767 | `src/processing/providers/qgis_algorithms/algorithms/raster/raster_resample.cpp:58-82`；`…/native/native_clip_raster.h:81-97` | resample/clip-by-extent 直接 `QgsRasterFileWriter writer(dest)` 写最终目标 | 对照 `raster_clip.cpp` 已有 staged 模式；统一 `makeStagedRasterOutput()` |
| #2768 | `src/operators/otb/otb_operator_base.cpp:259-265` | 未提交失败/取消/超时把既有目标改名 `.partial` 甚至删除 | `OutputCleanup`：`if (!path.isEmpty() && !committed && QFile::exists(path))` → 需只针对 staged 路径；参数构建器直接交最终路径给子进程（`otb_bundle_to_perfect_sensor_operator.cpp:28-33`） |
| #2769 | `src/operators/rs/rs_recode_operator.cpp:280` | Byte NoData=255 参与映射、dtype 范围统计，输出无 NoData | `toLabel` 只查 `std::isfinite`/int32 范围/整数性；输出创建处仅传 `gdt`，无 `setBandNoDataValue` |
| #2772 | `src/operators/rs/rs_spectral_unmixing_operator.cpp:169` | `errorOut` 创建失败时 `outDataset` 仍打开 → Windows remove sharing violation 留截断产物 | `partialGuard.setCloseFirst(...)` 注册过晚；对照同仓 sparse 分支（创建前注册） |
| #2773 | `src/operators/runtime/python_environment.cpp:674-686` | 冷环境 `env.directory` 未创建 → `QLockFile.tryLock(0)` 失败误报 `python.environment_busy` | **deferred-owned-by-2863**（文件在 #2863 清单） |
| #2777 | `src/geospatial/products/cn_product_metadata.cpp:839-868` | 数字 BandID `1` 只在 inventory 路径 normalize，calibration 路径漏掉 → `B1`/`1` 分裂 | `calibration.band = bandIt->second;` → 改 `normalizeCnBandId( bandIt->second )`；消费方 `evaluateCalibration()`（`rs_product_import_plan.cpp:410`）只读不需改 |
| #2782 | `src/sdk/exprs/plugin_registry.cpp:864-868` | `loaded()` 返回内部 vector 元素指针，锁外解引用与 unload/重分配竞争 | `const LoadedPlugin *loaded(const std::string&)`（plugin_registry.h:138）；调用方 `src/app/main_window.cpp:322`、`src/app/dialogs/plugin_manager_dialog.cpp:162` |
| #2783 | `src/plugins/host/plugin_host_session.cpp:134`；`src/plugins/host/plugin_host_process_runtime.cpp:33-36` | 非 ASCII 安装路径：`GetFileAttributesA`/`GetModuleFileNameA` ANSI API 失真 → worker 报 not found | 改 `GetFileAttributesW`/`GetModuleFileNameW` + `wideFromUtf8`/`QString::toStdWString`；内部路径保持 UTF-8 |
| #2784 | `src/dataset/dataset_store_samples.cpp:993-1042` | 同 SampleId 跨版本复用 → v2 标注混入 v1 QA/leakage 审计 | `annotationsOfSample(sample.sampleId())`（`src/agent/data_platform_tools.cpp:692`）、`latestAnnotationTip(sample.sampleId())`（同文件 :1228）；SQL 缺 `dataset_version_id` 条件；表主键 `(dataset_version_id, sample_id)` 允许版本化复用 |
| #2785 | `src/experiment/benchmark_runner.cpp:170-175` | 100 truth + 1 正确 prediction → Completed、accuracy 1.0 | `const qint64 denominator = scored + abstentions;`；缺失 prediction 的 truth 只进 `truthRowsWithoutMatrixCell`（:448-455） |
| #2786 | `src/experiment/debugger/first_divergence.cpp:278-288` | 空/unknown digest 的两执行经 identity shortcut 判 identical | shortcut 仅排除 Absent，未要求 output digest 可比较；同文件 :333-343 已有"空 digest 不能验证"规则 |
| #2787 | `src/experiment/debugger/first_divergence.cpp:752-768` | 全部输出证据缺失 + operator 差异被 profile 接受 → equivalent 且无 gap | `else if ( firstSubstantive < 0 ) { … "equivalent" }`；头文件 :15-17 要求 missing digest → UnknownNonComparable/gap；`tests/test_experiment_debugger.cpp:1011-1053` 固化了错误契约（需同步改测试） |
| #2796 | `scripts/report_bundle_dependencies.py:48-107`（:59） | 极大 `e_shentsize*e_shnum`/`sh_size` → 多 GB read 或 OverflowError/MemoryError | `raw = fh.read(e_shentsize * e_shnum)`、`fh.read(str_size)`、`fh.read(dyn[3])` 长度未与文件大小核对；异常白名单缺 OverflowError/MemoryError；`tests/test_scripts_swarm_w4_76.cpp` 只断言 dead branch |
| #2797 | `src/operators/rs/rs_continuum_removal_operator.cpp:225`（feature_normalize :420、feature_stack :328 同模式） | 失败/取消 `QFile::remove(path)` 删掉既有输出；input==output 时破坏源 | `createOutputTiff()` 直接 `GDALCreate` 最终路径 → `reservedStagedPathFor` + `publishStagedFile` |
| #2798 | `src/operators/rs/rs_obia_features_operator.cpp:115` | labels 同尺寸但 CRS/geotransform 不同 → 逐像素统计错位 | 只比较 `width()/height()`；应复用 `compareGrids(gridFromDataset(ds), gridFromDataset(labelsDs))` typed refusal |
| #2799 | `src/sdk/exprs/workflow_builder.cpp:104-106`（头 :22-24） | 保留 builder → `addStep` 第二次 append 重分配 → `first.withParam(...)` UAF | `steps.append(step); return WorkflowStepBuilder(&steps[steps.size()-1]);` → 改存 owner + index |
| #2818 | `src/app/obia/rs_obia_main_window.cpp:780`（头 :91） | TaskCenter Completed 但 rehydration 仍在跑 → isBusy() 放行新 Segment → 复用同一 seg_labels.tif | `if (m_rehydrateWatcher && m_rehydrateWatcher->isRunning()) return false;`；`isBusy()` 仅 `m_pendingTaskId >= 0` |
| #2819 | `src/app/obia/rs_obia_main_window.cpp:664,1199,1455` | 拒绝确认只回滚内存态，`m_segLabelsPath`/`m_hierarchyFinePath` 已指向新任务输出 → 混用新旧证据 | `m_segLabelsPath = scratchPath("seg_labels.tif")` 计算前覆写；`confirmTrainingLabelReset()`（:1199；hierarchy :1353/:1455）拒绝分支需恢复/清理路径 |

### OTB provider 失败清理入口

- `OutputCleanup`（`src/operators/otb/otb_operator_base.cpp:259-265`）：committed==false 时对每个输出路径 `QFile::rename(path, path+".partial")`，失败再 `QFile::remove(path)`。#2768 修复：把子进程输出指向 `reservedStagedPathFor(target)`，成功后 `publishStagedFile`；清理只针对 staged 路径，绝不触碰既有目标。

### rs:recode NoData 处理点

- `src/operators/rs/rs_recode_operator.cpp`：`toLabel`（:280 附近）值过滤；主循环 pass 1 dtype 有效范围统计；输出 dataset 创建（仅 `gdt` 参数）。#2769 修复：pass 1 前读 band 1 `GetNoDataValue`（finite 才生效），NoData 不参与映射与范围统计，输出 `setBandNoDataValue`。

### PluginRegistry::loaded() 调用点清单（全仓 grep）

1. `src/app/main_window.cpp:322` — `exprs::PluginRegistry::instance().loaded( pluginIdStd )`
2. `src/app/dialogs/plugin_manager_dialog.cpp:162` — `registry.loaded( id )`
3. 声明 `src/sdk/exprs/plugin_registry.h:138`；实现 `src/sdk/exprs/plugin_registry.cpp:864`；存储 `std::vector<LoadedPlugin> mLoaded`（plugin_registry.h:332）
（其余 `loaded()` 命中为 recipe_registry / cartography，非本接口）

### WorkflowStepBuilder 使用方（全仓 grep）

- 定义：`src/sdk/exprs/workflow_builder.{h,cpp}`
- 测试：`tests/test_exprs_workflow_schema.cpp`（链式临时 builder 用法）、`tests/test_workflow_cache_e2e.cpp`、`tests/test_experiment_debugger.cpp`
- src 内无其它调用方 → 签名/语义修改影响面 = SDK 头 + 3 个测试文件

### 测试基线（受影响定向套件，8de0c23f4）

- `tests/test_satellite_products.cpp`（MODIS/Landsat：#2762 #2763）
- `tests/test_sar_radiometric_state.cpp`（#2761）
- `tests/test_otb_operators.cpp:410-562`（timeout/cancel/failure 用例均从"目标不存在"开始：#2768）
- `tests/test_rs_operators.cpp`（recode：#2769）
- `tests/test_spectral_unmixing.cpp`（#2772）
- `tests/test_cn_products.cpp:525`（#2777）
- `tests/test_exprs_plugin_loader.cpp`（#2782）
- `tests/test_data_swarm_w1_15.cpp:126-188`（#2784）
- `tests/test_experiment_benchmark_r4.cpp:134-177`（#2785）
- `tests/test_experiment_debugger.cpp:678-693,1011-1053,2223-2226`（#2786 #2787，1011-1053 固化错误契约需修）
- `tests/test_scripts_swarm_w4_76.cpp`（#2796）
- `tests/test_obia_operators.cpp:456`（#2798）
- `tests/test_app_swarm_w4_21.cpp:561`（#2818，仅源码字符串匹配）
- raster_resample / native_clip（#2767）：无既有行为测试（`git grep` 确认）

---

## 勘误与基线后外部变化（Phase 6 审查 #1 后追加；上方 Phase 0 快照原文保留）

1. **行 28 `catalog_service.cpp`**：#2863 在该文件的实际 hunk 是 #2759 `readJsonFile` 的 `parseBounded` 迁移（非「#2774 collection 过滤修复」，后者在 `src/geospatial/catalog/asset_query.cpp`）。本分支未修改该文件。（R1-03）
2. **行 19/22 计数笔误**：#2863 正文实际列 14 个 P0 编号 + 18 个不同 P1 编号；与本 track 21 条交集仍为 0。（R1-04）
3. **行 18/21-22 开放 PR 快照时效**：Phase 0（00:22–00:38）时只有 #2863/#2864，重叠为 0 属实。此后（按 UTC `createdAt` 换算本地 UTC+8）新出现 #2866（本地 `03:06`）/ #2867（本地 `04:54`）/ #2868（本地 `04:56`）与 **#2869**（`2026-12-24T01:56:41Z` = 本地 `09:56:41`，认领 21 条中的 13 条，base 为未合并的 `zcode/p1-batch2-202612`）——均晚于 Phase 0（本地 `00:22–00:38`）与当时 `gh pr list` 结果；#2869 甚至晚于本分支 20 条修复的全部提交（本地 `01:42`–`02:29`）。处置与冲突预案见 DECISIONS **D-012 / D-013** 及 PR_BODY 顶部披露。
