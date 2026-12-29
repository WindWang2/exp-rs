# BASELINE — local-gate-green-202612

Baseline captured: 2026-12-26 · worktree `../exp-rs-local-gate-green-202612` · branch `zcode/local-gate-green-202612` · off `origin/master`.

## 1 · Git state

- `git fetch origin --prune` → OK。
- `origin/master` = `8e5b6a3688e7c1130277ece256f0b22bb0d8bb0e`——与 GOAL 基线 `8e5b6a368` **一致，无新提交**。
- `git log --oneline 8e5b6a368..origin/master` → **空输出**（0 条）。
- `origin/master` 近端历史：`8e5b6a3688 Merge pull request #2880 from WindWang2/zcode/foundation-test-debt-p2p3-burn-202612b` · `caf408a7cd` · `6154b76719 Merge pull request #2879 …`。
- 本仓主检出（`rs-studio/main` 的本地 `master`）远旧于 `origin/master`（`scripts/local-gate.sh` 在该旧检出不存在的目击：Read 失败）；全部工作照 runbook 只在 worktree 内进行。

## 2 · gh 登录态与开放 PR

- `gh auth status` → Logged in to github.com account **WindWang2**（keyring，exit 0）。
- `gh pr list --state open --limit 50` → **2 个开放 PR**（GOAL 基线记 1 个，见 DECISIONS D-3）：
  - **#2882** `zcode/master-test-burndown-202612` → master「fix: master 测试烧平批次 1-2（27/94 失败处置）」
  - **#2883** `zcode/foundation-fast-suite-green-202612c` → master「test: 全量快速套件余留 54 条清零 + 上游回归与语义裁决（#2865）」（GOAL 基线之后新开）

### OWNED_BY_OPEN_PR（本 track 不触碰；翻译 defer 规则的适用清单 = #2882 部分）

| PR | 文件（`gh pr view --json files`） |
| --- | --- |
| #2882 (27) | `.gitignore` · `.planning/master-test-burndown-202612/TRIAGE.md` · `src/cli/cli_commands.cpp` · `src/cli/outputs_crypto_commands.cpp` · `src/cli/outputs_crypto_commands.h` · `src/experiment/benchmark_runner.cpp` · `src/experiment/debugger/first_divergence.cpp` · `src/processing/framework/output_export.cpp` · `src/providers/wms/qgswmsprovider.cpp` · `tests/CMakeLists.txt` · `tests/cli_outputs_crypto.py` · `tests/surface_diff_snapshot.json` · `tests/test_cn_products.cpp` · `tests/test_conversation_fork_export.cpp` · `tests/test_conversation_list.cpp` · `tests/test_experiment_debugger.cpp` · `tests/test_gdal_errors.cpp` · `tests/test_geospatial_swarm_p2_probe.cpp` · `tests/test_geospatial_swarm_w4_33.cpp` · `tests/test_io_remote_range.cpp` · `tests/test_mixed_swarm_w4_23.cpp` · `tests/test_mixed_swarm_w4_38.cpp` · `tests/test_platform7_library.cpp` · `tests/test_project_context_remote_probe.cpp` · `tests/test_r31_t01_model_identity.cpp` · `tests/test_r35_t04_resume_store.cpp` · `tests/test_rs_operators.cpp` · `tests/test_runtime_pool_recovery_r5.cpp` · `tests/test_scripts_ocr_p1_2796.cpp` |
| #2883 (54) | `.gitignore` · `.planning/foundation-fast-suite-green-202612c/*`（9 md）· `src/agent/agent_copilot_dock_widget.cpp` · `src/agent/spatial_tools/notifications_tool.cpp` · `src/agentbench/trace.cpp` · `src/cli/cli_commands.cpp` · `src/experiment/benchmark_runner.cpp` · `src/experiment/debugger/first_divergence.cpp` · `src/geospatial/remote/{http_fetch.cpp,offline_gate.cpp,offline_gate.h}` · `src/geospatial/util/atomic_fs.cpp` · `src/gui/processing/qgsprocessingalgorithmdialogbase.cpp` · `src/processing/framework/{output_export.cpp,run_record_store.cpp,run_record_store.h}` · `src/providers/wms/qgswmsprovider.cpp` · `tests/CMakeLists.txt` · `tests/cli_outputs_crypto.py` · `tests/data/georef/golden/synthetic_rpc_warp.sha256` · `tests/fixtures/cn_products/golden/cbers4_mux_inpe.json` · `tests/surface_diff_snapshot.json` · 27 个 `tests/test_*.cpp` |

与 Write scope 的实质交集：**无**。共享注册面（两边都会追加行）：`.gitignore`、`tests/CMakeLists.txt`。停止条件（某开放 PR 覆盖 Mission ≥ 50%）不触发。

> **Phase 6 更新（D-17）**：#2882 清单其后缩至 11 文件（去掉 `tests/CMakeLists.txt`、`output_export.cpp` 等；新增 `rs_classifier_kmeans.cpp`、`output_crypto.cpp` 等）。以当前清单复核：17 条翻译源串文件仍零命中（defer 集为空）；本 track diff 的字面交集仅 `.gitignore`（不同区块）。上表保留为 Phase 0 时点快照。

## 3 · 门禁失败的本机复现（原始输出）

### 3a · 前置

- configure：`cmake --preset linux-dev` → **exit 0**（工作树 `.build/linux-dev`，53 s generating；`/tmp/lgg-configure.log`）。
- 宿主工具：node v24.21.0（`/home/kevin/.local/bin/node`）、python3 3.14.10、lupdate **在位**（`/usr/lib/qt6/bin/lupdate`）。

### 3b · `bash scripts/local-gate.sh --fast`（冷 worktree 全量构建后）

```
[gate] ── summary ──
[gate] configure      PASS
[gate] build          PASS
[gate] ctest          FAIL
[gate] node           FAIL
[gate] node           FAIL
[gate] translations   FAIL
[gate] words          PASS
[gate] github         PASS
[gate] failed steps: ctest node translations
[gate] exit=1 (0 all passed / 1 failures / 2 usage)
```

- configure/build/words/github 四步 PASS；失败步 **三个**：`ctest`、`node`、`translations`。
- **ctest 失败与 GOAL/前序 PR 记录不同**：前序 track 记录 ctest PASS，本机冷 worktree 上 ctest 也红——见 §7b 成因④。
- node 步：主套件 `151 tests / 136 pass / 0 fail / 15 skipped`（lifecycle FAIL 计入 node）；注意与 §4 的单独运行（133/18）有 3 条测试在 skip/pass 间翻转——门禁顺序里 ctest 先建了 fixture（`cli_history_export_fixture_setup` 等），部分探测型测试因夹具在位而由 skip 转为执行通过；两次均 0 fail。
- translations 步：exit 1、17 problem(s)（§5 清单）。
- 资源采样：`/tmp/lgg-resource-log.txt` 覆盖前 35 分钟（load 峰值 8.17，mem ≤22%，门禁内置 -j1 触发器未触发）；构建（ninja -j2，3907 目标步）冷启动共约 45 分钟——远超门禁注释的 ~20 分钟预期与 GOAL 的 ≤25 分钟预算，属一次性冷构建成本，如实记录（Autonomy default 4：超时记录，不重试冷构建本身，后续增量运行另计）。

### 3c · `bash scripts/local-gate.sh --fast --skip node,translations`

```
[gate] ── summary ──
[gate] configure      PASS
[gate] build          PASS
[gate] ctest          FAIL
[gate] node           SKIP
[gate] translations   SKIP
[gate] words          PASS
[gate] github         PASS
[gate] failed steps: ctest
[gate] exit=1 (0 all passed / 1 failures / 2 usage)
```

前序 track（#2878/#2877）记录的「`--skip node,translations` → 退出码 0」在**冷 worktree 上不再成立**：ctest 因成因④仍红。这与本 track 的"干净检出"口径一致——GOAL 基线时点的三个成因清单在真正的干净检出上不完整。

## 4 · 成因① lifecycle 测试

- `node --test pi/product-runtime/test/model-runtime-lifecycle.test.mjs`（无前置环境）→ **fail 1 / exit 1**：
  ```
  ✖ ModelRuntime create, dispose and credential-write durability on the pinned SDK (1.632598ms)
    AssertionError [ERR_ASSERTION]: Set SICNU_TEST_PI_NODE_MODULES to the locked node_modules root
      at TestContext.<anonymous> (file://…/pi/product-runtime/test/model-runtime-lifecycle.test.mjs:17:10)
  ```
- 读取的环境变量（测试 :16 + fixture :4-5）：**`SICNU_TEST_PI_NODE_MODULES`** = 锁定 node_modules 根的绝对路径；fixture 从中加载 `@earendil-works/pi-coding-agent/dist/index.js` 与 `@earendil-works/pi-ai/dist/index.js`。门禁脚本不供给、不探测该变量（`local-gate.sh:231-241`：文件存在即跑、失败即 `fail node`）。
- 主套件 `node --test --test-concurrency=1 pi/test/*.test.mjs` → **151 tests / 133 pass / 0 fail / 18 skipped / exit 0**（`/tmp/lgg-node-suite-baseline.log`）——与 #2878 记录一致，失败仅 lifecycle 一项。

## 5 · 成因② 翻译新鲜度（逐条清单）

`python3 scripts/check_translation_freshness.py --repo-root .` → **exit 1，17 problem(s)**；tracked 24695 / regenerated 24711 messages。逐条（源串 → 所在文件 → 引入提交/所属 track）：

| # | context | source | 所在文件 | 引入提交 |
| --- | --- | --- | --- | --- |
| 1 | DataDoctorDialog | Data Doctor batch incomplete | src/app/dialogs/data_doctor_dialog.cpp | 999df09947 (#2817) |
| 2 | QObject | Clip cancelled | src/processing/providers/qgis_algorithms/algorithms/native/native_clip_raster.h | 9024c63928 |
| 3 | QObject | Could not publish resampled raster: %1 | src/processing/providers/qgis_algorithms/algorithms/raster/raster_resample.cpp | 9dac9b4a61 (#2767) |
| 4 | QObject | Could not stage resampled raster: %1 | 同上 | 9dac9b4a61 (#2767) |
| 5 | QObject | Failed to transform overlay feature %1 geometry — refusing to publish a partial …（全文以 .ts 为准） | src/processing/providers/qgis_algorithms/algorithms/native/native_clip.h | 309231de73 |
| 6 | QObject | Resample cancelled | src/processing/providers/qgis_algorithms/algorithms/raster/raster_resample.cpp | 9dac9b4a61 (#2767) |
| 7 | QObject | Skipping tool %1 in %2: %3 | src/processing/providers/generic_cli/provider.cpp | e70a8e7e1b (#2746) |
| 8 | QObject | Tool produced more than 1 MiB of output — run aborted (output flood protection). | src/processing/providers/gdal_tools/algorithms/gdaltransform.cpp（另见 otb_pixel_info.cpp、otb_read_image_info.cpp 同串） | 79cb150550 |
| 9 | RsObiaMainWindow | Could not start object-feature extraction on the segmentation labels. | src/app/obia/rs_obia_main_window.cpp | 1ef2696b26 (#2818 #2819) |
| 10 | RsObiaMainWindow | Rehydration for %1 did not start; result chain dropped. | src/app/obia/rs_obia_main_window.cpp | 1ef2696b26 (#2818 #2819) |
| 11 | SpectralProfileWidget | Cannot transform the clicked point into the layer CRS — no profile extracted | src/app/widgets/spectral_profile_widget.cpp | 309231de73 |
| 12 | sicnu::agent::runtime::NativeConversationRuntime | Native model response exceeded its aggregate size limit. | src/agent/runtime/native_conversation_runtime.cpp | 4a26947005 (#2847) |
| 13 | sicnu::agent::runtime::NativeConversationRuntime | Native model response exceeded its total time limit. | src/agent/runtime/native_conversation_runtime.cpp | 4a26947005 (#2847) |
| 14 | sicnu::app::session::RecoveryDialog | Cannot copy the autosave copy to:\n%1\n%2 | src/app/session/recovery_dialog.cpp | d52187a1af (#2820 #2822) |
| 15 | sicnu::app::session::RecoveryDialog | The autosave copy no longer exists:\n%1 | src/app/session/recovery_dialog.cpp | d52187a1af (#2820 #2822) |
| 16 | sicnu::app::session::RecoveryDialog | unreadable notification entry | src/app/session/recovery_dialog.cpp | d52187a1af (#2820 #2822) |
| 17 | sicnu::app::session::RecoveryDialog | unreadable task entry | src/app/session/recovery_dialog.cpp | d52187a1af (#2820 #2822) |
| 18* | QObject | CircularString has an even number of points. | src/core/geometry/qgscircularstring.cpp | de86f91679（#2884-#2900 swarm；*track 期间主干前进引入，Phase 7 复核轮补译，同 context 邻串惯例） |

- 过期条目（WARN，非致命）1 条：context=`RunHistoryDialog` source=`all projects`（再生成已不含；`-no-obsolete` 更新时移除）。
- **defer 判定（D-5）**：上表 10 个文件无一在 #2882/#2883 文件清单内 → deferred 集为空。
- 再生成入口：`cmake --build --preset linux-dev --target sicnu_i18n_update`（`CMakeLists.txt:1120`；`Qt6::lupdate -no-obsolete -locations none <14 dirs> -ts resources/translations/sicnu_zh_CN.ts`）。

## 6 · 成因③ 门禁脚本语义（代码定位）

- `scripts/local-gate.sh:25-28`（承诺）：`Exit codes: 0 = all executed checks passed · 1 = at least one check failed · 2 = usage error. A check whose tool is unavailable on this host prints "not-executed" as its own line and does NOT change the exit code — it is never silently dropped.`
- 违背点 1（lifecycle）：`:229-241` 文件存在即 `node --test`，测试因缺 `SICNU_TEST_PI_NODE_MODULES` 的 AssertionError 被当作 `fail node`——"前置未满足"与"断言失败"同罪。`notexec()`（:82）只在 `command -v node` 失败时使用（:214）。
- 违背点 2（translations）：`:245-258` 只在 python3 缺失时 notexec；`check_translation_freshness.py` 的 exit 2（lupdate 缺失/环境错误，`main()` :532-535、`gate()` :406-408）落到 `fail translations`——工具不可用被计为失败，同样违背 ：26-28 承诺。
- 相邻事实：words 步（:265）硬编码 `.planning/run-history-cross-project-and-bridge-sync-202612`（本 worktree 存在，0 命中 → PASS）。

## 7 · 相邻数据债：任务分类法词表（差集盘点）

- 现词表 `kKnownTaskFamilies`（`algorithm_descriptor_validator.cpp:12-18`，26 项）：classification, segmentation, change-detection, temporal, spectral, filter, geometry, index, indices, composite, summary, trend, anomaly, extraction, inference, fusion, correction, calibration, resample, io, statistics, analysis, vectorization, quality-masking, index-computation, rasterization。
- GOAL 提示的 grep 模式（`"taskFamily": *"`）在仓库命中 **0** 条——sidecar/算子的实际键是 `"task"`（D-4）。
- 算子字面量 `meta["task"] = "…"`（`src/operators/**`，51 处 / 29 种）：sar-insar(9) target-detection(6) radiometric-normalization(4) classification(3) sar-temporal(2) sar-geometry(2) raster-vector(2) change-detection(2) visibility vectorization unmixing temporal-monitoring solar_terrain segmentation sar-polarimetry sar-feature-engineering regression quality-masking python-execution landform_classification inference index-computation hydrology feature-engineering endmember-analysis embedding detection change_detection(1) anomaly-detection。
- sidecar `"task"` 值——**格式有两族**（`"task":` 与 `"task" :`，首版盘点只匹配了前者，宽容模式 `"task" *:` 修正）：
  - 顶层 `data/processing/algorithm_meta/*.json`（59 文件，drift 测试对照生成物的目录）：sar-insar(18) raster_cleanup(14) target-detection(12) radiometric-normalization(9) classification(9) conversion(6) change-detection(5) …（顶层多为算子背书描述符的导出物）；
  - `toolbox/`（30 文件）：conversion(6) inspection(4) geometry(3) classification(3) … raster-cleanup(1) change-detection(1)（QGIS/GDAL/OTB 工具族，连字符风格为主）；
  - `capability/`（158 文件中 27 个带 task 键）：与顶层同族（算子背书），计数不同。
  - README.md 的示例行（`"task": "inference"`）非 sidecar，盘点一律剔除。
- **运行时确证（构建后实测，2026-12-27）**：`./.build/linux-dev/sicnu_geo_rs_cli --export-catalog <tmp>` → **exit 6**（`exprs::ExitCode::InvalidInput`，`src/sdk/exprs/exit_codes.h:20`）；49 个描述符被拒，**未知族名 23 种**（运行时必须被接受的集合）：sar-insar(9) raster_cleanup(7) target-detection(6) radiometric-normalization(4) sar-temporal(2) sar-geometry(2) raster-vector(2) python-execution(2) visibility unmixing temporal-monitoring solar_terrain sar-polarimetry sar-feature-engineering regression landform_classification hydrology feature-engineering endmember-analysis embedding detection change_detection anomaly-detection。
- 命名统一（D-6/D-14，统一规则 = "仓库内实际 task 值出现次数多者为规范写法，少数派登记为校验器别名"）：
  - `change-detection` ×10（top 5 + toolbox 1 + capability 2 + 算子 2）vs `change_detection` ×4（top 2 + capability 1 + 算子 1）→ 规范 `change-detection`，别名 `change_detection`（`rs_model_task_operators.cpp:548`；`src/operators/` 不改）。
  - `raster_cleanup` ×28（top 14 + capability 7 + 运行时 7）vs `raster-cleanup` ×1（toolbox）→ 规范 `raster_cleanup`，别名 `raster-cleanup`。（raster 对是运行时确证新发现，GOAL 未点名；沿用同一规则。）
  - 无孪生体的 `solar_terrain`、`landform_classification` 照原样纳入（D-7）。
- 词表扩容清单（D-14/D-15）：新增成员 42（运行时未知 22 + sidecar-only 20：conversion inspection texture-analysis mosaic interpolation feature-extraction band-math tiling terrain-analysis reprojection raster-algebra pansharpening overview-building metadata-editing index-building filtering distance-analysis data-management coordinate-conversion atmospheric-correction）+ 别名 2（change_detection→change-detection、raster-cleanup→raster_cleanup）→ 词表 26 → 68 项。`data/**` 与 `src/operators/**` 一字不改。
- 背景发现（子代理 #1，不改代码）：`src/operators/framework/model_catalog.cpp:1558-1561` 另有第二份硬编码词表 `eoTaskVocabulary()`（8 项、下划线风格：segmentation/detection/classification/change_detection/regression/instance_segmentation/embedding/super_resolution）——模型目录命名空间，与 `kKnownTaskFamilies` 互不校验，不在本 track 范围；它解释了下划线风格的来源。

## 7b · 成因④（Phase 0 新发现）：门禁默认测试正则匹配到未构建的测试占位符

- ctest 失败原文：`Test #1698: test_cli_history_dispatch_NOT_BUILT ***Not Run`（54 个匹配测试中唯一未跑的）。
- 机制：`sicnu_discover_tests` 走 `catch_discover_tests(DISCOVERY_MODE PRE_TEST)`（`tests/CMakeLists.txt:186-193`）；二进制在测试运行时不存在 → CMake 注册 `<exe>_NOT_BUILT` 占位测试并记失败。
- 缺口：门禁默认测试正则（`DEFAULT_TESTS` 含 `cli_history`）匹配 `test_cli_history_dispatch`（`tests/CMakeLists.txt:24811` 注册，POSIX-only），但门禁默认构建目标列表（`TARGETS_OVERRIDE`，`scripts/local-gate.sh:127`）没有该目标。冷 worktree 上二进制从未构建 → 必红；前序 track 的构建目录是暖的（历史上全量构建过），所以从未暴露。
- 修复（D-13）：`TARGETS_OVERRIDE` 默认值追加 `test_cli_history_dispatch`（其依赖 `sicnu_geo_rs_cli`、`cli_history_export_fixture` 均已在列表内，增量构建成本极小）。

## 8 · 前序记录要点（Phase 0 第 4 步）

- #2878 PR_BODY「未达成/待裁」#3：门禁 5 子句未达成（node + translations 两步，均 Write scope 外）；`--skip node,translations` → 0。
- #2877 PR_BODY「范围外发现」：P1 词表（扩词表约 20 族 + change_detection 命名统一，或改描述符）；P2 翻译新鲜度（17+1）；P3 门禁脚本语义（"环境变量未设时打印 not-executed"）。
- #2879、#2878 均以 `--skip` 规避完成各自验证——本 track 移除这个必要性。

## 9 · Phase 0 期间的基线漂移（子代理 #1 复核 + 本机 fetch 确证）

- **#2883（`foundation-fast-suite-green-202612c`）已合入**：GitHub mergedAt 2026-12-26T16:03:10Z；`origin/master` 前进至 `9117f5d06d`（`8e5b6a3688..origin/master` 共 28 提交）。GOAL 基线的 `open PRs 1（#2882）` 恢复为真（Phase 0 执行时点一度为 2 个）。本 worktree 分支切出点仍为 `8e5b6a3688`（merge-base），按 runbook 第 4 步在首次提交后 rebase 到新 master。
- #2882 仍开放，文件清单见 §2（defer 映射按其清单执行，17 条无一命中）。
- 子代理 #1 独立复核结论：成因①②与其定位**完全一致**（其报告原文见 REVIEW_LOG.md）；成因③的词表数值与 fail-closed 路径一致；其"words 步在本 worktree 会 not-executed"的推断**不成立**（words 步硬编码目录在 master 树内存在且 0 命中 → PASS，实测见 §3b）。
- 子代理 #1 对"sidecar 59 文件"的质疑：drift 测试 `REQUIRE(expectedCatalog.size() == 59)` 的 59 指**顶层导出目录的文件数**（运行时 generateCatalog 产物），子代理实测的 51/50 是 grep 命中口径（含 README、不含格式变体）；两者口径不同、数值各自成立。首版盘点漏掉 `"task" :` 格式变体已用宽容模式修正（§7）。
