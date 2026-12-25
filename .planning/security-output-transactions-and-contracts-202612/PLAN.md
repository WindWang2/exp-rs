# PLAN — security-output-transactions-and-contracts-202612

执行顺序按 GOAL「Execution order」；每条 issue 的循环 = diagnosing-bugs（按正文复现，红）→ 最小修复（绿）→ 定向 ctest → 记录 EVIDENCE。

## Phase 1 — WP A 输出事务化（#2762 #2767 #2768 #2772 #2797）

统一模式（沿用 `atomic_fs` 既有命名，不新增 `sicnu::publish::stagedWrite()`）：
1. writer 自己创建文件 → `stagedPathFor` / 直接写
2. GDAL/warp 类拒绝已存在目标的 creator → `reservedStagedPathFor`
3. 成功：`fsyncFile` → `publishStagedFile`；失败/取消：`discardStaged`（staged-only，绝不触碰既有目标）
4. 回归断言：预置旧输出（已知字节）→ 触发失败/取消 → 旧文件 sha256 不变、无 `.partial`/staged 残留

| # | 文件 | 修复要点 |
|---|---|---|
| 2762 | `src/processing/algorithms/satellite_products.cpp` | 最终 `warpToCrs(…, absOut, …)` 改 warp 到 staged 路径，GDALClose 后 publish |
| 2767 | `…/raster/raster_resample.cpp` + `…/native/native_clip_raster.h` | 对照 `raster_clip.cpp` 的 staged 模式接入 |
| 2768 | `src/operators/otb/otb_operator_base.cpp` | 子进程输出参数指向 staged；committed 后 publish；cleanup 只删 staged |
| 2772 | `src/operators/rs/rs_spectral_unmixing_operator.cpp` | `setCloseFirst` 提前到第一次 `create()` 之前（对照 sparse 分支） |
| 2797 | `src/operators/rs/rs_continuum_removal_operator.cpp`（+同文件 normalize/stack 位点） | `createOutputTiff` 写 staged；成功 publish；失败只删 staged |

测试目标：`tests/test_processing_ocr_p1_<n>.cpp` 族或并入既有模块目标（按 CMake 注册成本定，Autonomy default #3）。

## Phase 2 — WP B 输入信任（#2763 #2769 #2798）

| # | 文件 | 修复要点 |
|---|---|---|
| 2763 | `src/processing/algorithms/satellite_products.cpp` | `FILE_NAME_BAND_*`：拒绝绝对路径/`..`/vsi 前缀；canonical 包含校验（scene root 内）；typed 拒绝沿用 ADR 0211 错误码 |
| 2769 | `src/operators/rs/rs_recode_operator.cpp` | pass 1 前读 band1 NoData（finite 才生效）；不参与映射与范围统计；输出 `setBandNoDataValue`（EVIDENCE 记录修复前后数值对照） |
| 2798 | `src/operators/rs/rs_obia_features_operator.cpp` | 复用 `compareGrids(gridFromDataset(ds), gridFromDataset(labelsDs))`，不一致 → typed refusal |

## Phase 3 — WP C 生命周期与宿主（#2782 #2799 #2783）

| # | 文件 | 修复要点 |
|---|---|---|
| 2782 | `src/sdk/exprs/plugin_registry.{h,cpp}` + 2 调用方 | `loaded()` 返回 `LoadedPlugin` 值（快照）或带锁复制所需字段；同步 `main_window.cpp:322`、`plugin_manager_dialog.cpp:162` |
| 2799 | `src/sdk/exprs/workflow_builder.{h,cpp}` | builder 存 `WorkflowBuilder*` + step index，每次操作重取 `steps[index]`；修头注释；同步 3 个测试文件 |
| 2783 | `src/plugins/host/plugin_host_session.cpp` + `plugin_host_process_runtime.cpp` | `GetFileAttributesA`→`W`、`GetModuleFileNameA`→`W` + UTF-8↔UTF-16 转换（`wideFromUtf8` 族）；Linux 下回归 = 转换助手/逻辑行为测试 + Windows 分支编译 |

## Phase 4 — WP D 证据诚实性（#2761 #2777 #2784 #2785 #2786 #2787 #2818 #2819）

| # | 文件 | 修复要点 |
|---|---|---|
| 2761 | `src/processing/algorithms/sar/sar_speckle.cpp` | 输出状态用 `effectiveBandRadiometricState(src, band)` 按所选 band 声明；混合产品无法单 token 描述时按 band-map 契约处理 |
| 2777 | `src/geospatial/products/cn_product_metadata.cpp` | `calibration.band = normalizeCnBandId( bandIt->second );` |
| 2784 | `src/dataset/dataset_store_samples.cpp` + `src/agent/data_platform_tools.cpp` | 查询 API 增 `DatasetVersionId` 参数并绑定 `a.dataset_version_id=?`；两个生产调用方同步 |
| 2785 | `src/experiment/benchmark_runner.cpp` | 缺失 prediction 的可评估 truth 计入 headline 分母（计为漏报/错误）；覆盖不足时 headline 判 Indeterminate 而非 Completed 100% |
| 2786 | `src/experiment/debugger/first_divergence.cpp` | identity shortcut 前要求共享步骤输出证据可比较且已相等；否则 incomplete + evidence gap |
| 2787 | 同上 + `tests/test_experiment_debugger.cpp` | `firstSubstantive < 0` 分支要求至少一条 verified-equal 输出；缺输出 → incomplete + gap；固化错误契约的既有测试同步修正 |
| 2818 | `src/app/obia/rs_obia_main_window.cpp` | `isBusy()` 纳入 rehydration watcher；`startRehydration()` 返回值检查；最小改动闭合契约（重设计部分记 wontfix-needs-design） |
| 2819 | 同上 | 任务输出写唯一 scratch；确认后才切换当前路径；拒绝时恢复旧路径/删除新产物 |

## Phase 5 — WP E 收尾

- #2773：`deferred-owned-by-2863`（已核对其 hunk 不修该点）；处置表记 deferred
- PR_BODY.md：21 行处置表（fixed / already-fixed / not-reproduced / deferred-owned-by-… / wontfix-needs-design，无 open）
- CHANGELOG、存在性断言、`git diff --name-only origin/master -- .github` = 空

## Phase 6 — 三只读子代理交叉复核

#1 基线审计复核、#2 对抗审查（staging 路径/清理、取消/发布竞态、symlink/穿越、锁/生命周期、数值结果变化）、#3 Standards/Spec 审查（AGENTS.md 四准则 + issue 验收 + Completion gate）。任一失败/空 → 主代理内联补审。

## Phase 7 — 复核修复 + rebase + PR

按 runbook 3–7 步执行。

## 测试命名（Autonomy default #3）

新增 `tests/test_<module>_ocr_p1_<issue#>.cpp`（CTest 同名）或并入同模块目标按 issue 号命名用例；以最小 CMake 改动为准（一个 issue 一目标 vs 并入：先看模块测试目标是否存在，存在则并入）。
