# EVIDENCE — security-output-transactions-and-contracts-202612

证据政策（GOAL envelope 明文「每条能力断言映射本地命令 + 退出码，或显式标注 not-executed」；原文误引不存在编号 D-024，Phase 7 更正）：每条能力断言映射到一条本地命令 + 退出码，或显式标注 `not-executed`。全程未引用任何 CI 运行结果。

## Phase 0 — 基线审计（2026-12-24）

| 断言 | 命令 | 结果 |
|---|---|---|
| master 无新提交 | `git fetch origin --prune && git rev-parse origin/master && git log --oneline 8de0c23f4..origin/master` | exit 0；`8de0c23f44…`；log 空 |
| gh 登录 | `gh auth status` | exit 0，WindWang2 active |
| 开放 PR = 2 | `gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName` | #2863 (master←zcode/p0-batch-202612)、#2864 (zcode/p0-batch-202612←zcode/p1-batch2-202612) |
| PR 文件清单 | `gh pr list --state open --json number,files` | #2863=56 files、#2864=15 files；存 `/tmp/pr_files.json` |
| PR #2863 diff | `gh pr diff 2863` | 首次 TLS timeout exit 1；重试 exit 0，111088 bytes → `/tmp/pr2863.diff` |
| 21 条 issue 全 OPEN 且未被认领 | `gh issue view <n> --json number,title,state,body` ×21 | 2772/2818 首次 TLS timeout，重试成功；全 OPEN，正文认领核对零交集（详 BASELINE） |
| worktree 建立 | `git worktree add ../exp-rs-security-output-transactions-and-contracts-202612 -b zcode/security-output-transactions-and-contracts-202612 origin/master` | exit 0，HEAD=8de0c23f44 |

### 配置（记录一次）

- `cmake --preset linux-dev` → 见下方 CONFIGURE_EXIT 行（后台执行）。

### 资源记录

- 主机：16 cores / 62 GB RAM；build 期间每 60 s 记录 CPU/RSS（`ps`/`uptime`）；RSS>70%（43.4 GB）或 load>24 时降 `-j1`。

## Phase 1 — WP A 输出事务化（#2762 #2767 #2768 #2772 #2797）

### 配置/构建（记录一次 + 本 Phase）

- `cmake --preset linux-dev`：首次 exit 1（pybind11 FetchContent git clone 3 次 HTTP2 framing 失败——网络抖动）；复用主检出已填充的 `_deps/pybind11-src`（清空带绝对路径缓存的 subbuild）后 exit 0 → **CONFIGURE_EXIT=0**（GOAL envelope 写 `build-dev`、仓库实际 preset 名为 `linux-dev`，见 DECISIONS D-010）。
- 全量冷构建：`cmake --build --preset linux-dev -j2 --target <5 个测试目标>` → exit 0（3206 targets； vendored qgis_core/qgis_gui + sicnu 库；ccache 生效）。资源：j2 全程，RSS 峰值 ~1.3 GB（`ps` 采样），load < 8（阈值 1.5×16=24 未触发，未降 j1）。60 s 间隔 CPU/RSS 采样：`ps aux | grep cc1plus` 合计 RSS 全程 < 2 GB。

### RED（修复前，`QT_QPA_PLATFORM=offscreen ctest -R '_ocr_p1_(2762|2767|2768|2772|2797)' -j1`）

- 6/7 failed（14% passed）：
  - `_ocr_p1_2762`：`tests/test_satellite_products.cpp:513 REQUIRE(afterBytes == beforeBytes)` 失败——旧产品被截断的 GTiff 头替换（取消的 warp 直接写目标）。测试夹具演进：24×24 太小（GDALWarp 不产生中途 progress tick）→ 600×600；progress ≥0.4 才抛（0.05 是 assign 阶段、0.2 是 georeferenceModis 直发 tick，二者不在 bridge 内）。附带观察：RED 运行在字节断言后出现一次 SIGABRT（GDAL 终止的 warp 清理路径）——仅存在于被修复的直写行为中。
  - `_ocr_p1_2767` 两条：失败于触发器不可达（初始 128×128 单 block：cancel 落在写完之后；截断 TIFF 经 QGIS provider 栈被容忍补零）→ 夹具改为 1024×1024 多 block + cancel；同时修复补齐 native clip 的 cancel 接线（镜像 resample，属 #2767"取消"契约本身）。RED 阶段两条均失败于 `REQUIRE(threw)/REQUIRE(!ok)`（写入流程未中止）。
  - `_ocr_p1_2768`：`CHECK_FALSE(QFile::exists(outputPath))` / 字节断言失败——未提交失败把旧产品改名 `.partial`（Section 1）或子进程覆写后旧产品丢失（Section 2）。
  - `_ocr_p1_2797` 两条：字节断言失败——取消的运行删除了目标路径旧产品。
- `_ocr_p1_2772` **passed（预期）**：缺陷是 Windows sharing violation（guard 删除时 abundance dataset 仍打开），Linux 上 unlink 不受句柄影响——Linux 无法观察到 RED；按 Autonomy default 2 记 **not-reproduced-on-linux**，修复为 guard/setCloseFirst 位次重排（零 Linux 行为变化），以契约测试钉住"失败运行无残留 + typed error"（原引 `D-012` 为悬空编号）。**Phase 7 更正（D-014 / R3-01）**：当时仅重排 guard、未 staged，旧目标仍被 guard 删除——预置旧目标后 Linux 同样可测 RED，Phase 7 已改为真 staged 发布并实测 RED→GREEN。

### GREEN（修复后）

- `QT_QPA_PLATFORM=offscreen ctest -R '_ocr_p1_(2762|2767|2768|2772|2797)' -j1` → **100% tests passed (7/7)**，4.05 s。
- 既有定向套件全绿（直接运行二进制，exit 0）：
  - `test_satellite_products` 533 assertions / 23 cases
  - `test_otb_operators` 157/157
  - `test_spectral_unmixing` 102 assertions / 14；`test_spectral_unmixing_fcls` 110/9
  - `test_continuum_removal` 72/7；`test_known_answer_corpus` 105/14；`test_known_answer_corpus_8` 194/6；`test_known_answer_corpus_r4` 327/11
  - `test_swarm_fix_processing` 745 assertions / 18 cases
- 修复文件：`satellite_products.cpp`（warp→staged+publish）、`raster_resample.cpp` + `native_clip_raster.h`（staged writer + clip 补 cancel 接线）、`otb_operator_base.{h,cpp}`（输出参数改写 staged、成功 publishStagedGroup、清理只动 staged、目标永远不被触碰）、`rs_spectral_unmixing_operator.cpp`（guard 提前注册）、`rs_continuum_removal_operator.cpp` + `rs_feature_stack_operator.cpp` + `rs_feature_normalize_operator.cpp`（staged create + sidecar/main 顺序 publish，失败只删 staged）。
- staging 目录命名与清理沿用 `atomic_fs` 既有约定（`reservedStagedPathFor`/`publishStagedFile`/`publishStagedGroup`/`discardStaged`）；未新增 `sicnu::publish::stagedWrite()`（D-004）。

### git status --porcelain（Phase 1 commit 前）

```
 M .planning/security-output-transactions-and-contracts-202612/EVIDENCE.md
 M src/operators/otb/otb_operator_base.cpp
 M src/operators/otb/otb_operator_base.h
 M src/operators/rs/rs_continuum_removal_operator.cpp
 M src/operators/rs/rs_feature_normalize_operator.cpp
 M src/operators/rs/rs_feature_stack_operator.cpp
 M src/operators/rs/rs_spectral_unmixing_operator.cpp
 M src/processing/algorithms/satellite_products.cpp
 M src/processing/providers/qgis_algorithms/algorithms/native/native_clip_raster.h
 M src/processing/providers/qgis_algorithms/algorithms/raster/raster_resample.cpp
 M tests/test_known_answer_corpus_r4.cpp
 M tests/test_otb_operators.cpp
 M tests/test_satellite_products.cpp
 M tests/test_spectral_unmixing.cpp
 M tests/test_swarm_fix_processing.cpp
```

## Phase 2 — WP B 输入信任（#2763 #2769 #2798）

### RED（stash 修复后构建，`ctest -R '_ocr_p1_(2763|2769|2798)' -j1`）

- **3/3 failed（0% passed）**：
  - `_ocr_p1_2763`（tests/test_satellite_products.cpp:1262-1263）：`../` 逃逸与绝对路径的 `FILE_NAME_BAND_6` 被 `discoverLandsat` 解析为带外路径（containment 断言失败）。
  - `_ocr_p1_2769`（tests/test_rs_operators.cpp:4707 `REQUIRE(hasNd)`）：recode 输出无 NoData 声明。
  - `_ocr_p1_2798`（tests/test_obia_operators.cpp:932）：同尺寸异网格 labels 未被拒绝。
- RED 复验基线：stash 修复后整套 `test_rs_operators` = 4 failed（:3283 endmember zero-variance、:3995 NBR degenerate ratio、:4659 kmeans z-score **+** :4707 本 track RED）；恢复修复后 :4707 转绿、其余 3 条**不变** → 3 条为本分支基线（8de0c23f4）既有失败，归属 01 track（foundation-main-green），本 track 不修。

### GREEN

- `QT_QPA_PLATFORM=offscreen ctest -R '_ocr_p1_(2763|2769|2798)' -j1` → **100% tests passed (3/3)**。
- 既有定向套件：`test_satellite_products` exit 0（596 assertions / 24 cases）；`test_obia_operators` exit 0（183 / 19）；`test_rs_operators` 仅上述 3 条基线既有失败（18762/18765 passed），与 WP B 修复无关（归属 01）。
- 修复文件：`satellite_products.cpp`（FILE_NAME_BAND_* 拒绝绝对路径/`..`/vsi/`://`，canonical 符号链接包含校验；敌意条目落入既有 missingBands fail-closed 流）、`rs_recode_operator.cpp`（声明型有限 NoData 旁路映射与 dtype 范围统计、穿透输出并 `setBandNoDataValue` 重声明、dtype 保证 sentinel 可表示）、`rs_obia_features_operator.cpp`（compareGrids 共享服务校验 CRS/geotransform/网格，不兼容 typed refusal）。

### git status --porcelain（Phase 2 commit 前）

```
 M src/operators/rs/rs_obia_features_operator.cpp
 M src/operators/rs/rs_recode_operator.cpp
 M src/processing/algorithms/satellite_products.cpp
 M tests/test_obia_operators.cpp
 M tests/test_rs_operators.cpp
 M tests/test_satellite_products.cpp
```


## Phase 3 — WP C 生命周期与宿主（#2782 #2799 #2783）

### RED

- `_ocr_p1_2782`：快照行为用例以 `std::optional<LoadedPlugin>` 值语义书写 → 对旧 API **编译-RED**（旧签名 `const LoadedPlugin *loaded` 下无法编译）；契约钉（源码断言 `const LoadedPlugin *loaded(` 不再出现）stash-RED。另：Catch2 拒绝 `_` 开头的 tag（`Tag names starting with non alphanumeric characters are reserved`）——tag 拼写改为 `ocr_p1_*`，TEST_CASE 名保留 `_ocr_p1_*` 以满足 gate 正则。
- `_ocr_p1_2799`：stash-RED —— 保留 builder → 第二次 addStep → 旧实现 UAF（可选行为不稳定）；以"晚写落入 step a / step b 未被触碰"断言钉住 index 语义（旧实现下该写丢失/损坏 → 断言失败）。
- `_ocr_p1_2783`：POSIX 行为段 + 双 Windows 位点源码契约钉（GetModuleFileNameW/GetFileAttributesW + portable 转换助手；A-后缀 API 不得再现）。**Windows 分支编译在本 Linux 主机 not-executed** —— 分支为 W-API + 既有 `portable::wideFromUtf8/pathToUtf8` 助手的机械替换（助手已被其它 Windows 分支行使）；POSIX 分支行为测试全绿。
  - 途中修正：test_plugin_host_process 目标为 Qt-free（sicnu_add_sdk_test 不链接 Qt）→ 源码钉改用 std::ifstream；注释措辞含 A-后缀 token 触发负向钉 → 注释改写。

### GREEN

- `QT_QPA_PLATFORM=offscreen ctest -R '_ocr_p1_(2782|2799|2783)' -j1` → **100% tests passed (4/4)**。
- 既有套件全绿：`test_exprs_plugin_loader` 618 assertions / 40 cases；`test_exprs_workflow_schema` 27 / 6；`test_plugin_host_process` 418 / 36；`sicnu_geo_rs_shell`（含 main_window.cpp / plugin_manager_dialog.cpp 调用方）编译零错误。
- Completion gate 3 签名证据：`git grep -n 'vector<LoadedPlugin>' HEAD -- src/sdk/exprs/plugin_registry.h` → 仅命中内部存储 `mLoaded`（:332→:338，非接口）；新签名 `plugin_registry.h:144 std::optional<LoadedPlugin> loaded( const std::string &pluginId ) const;` —— 接口不再返回裸指针（快照值，锁内拷贝）。
- 修复文件：`plugin_registry.{h,cpp}` + 2 调用方（`main_window.cpp`、`plugin_manager_dialog.cpp`）；`workflow_builder.{h,cpp}`（owner + index 绑定，`stepAt` 重解析，头注释更正）；`plugin_host_process_runtime.cpp`（GetModuleFileNameW + `pathToUtf8`）、`plugin_host_session.cpp`（GetFileAttributesW + `wideFromUtf8`）。

### git status --porcelain（Phase 3 commit 前）

```
 M src/app/dialogs/plugin_manager_dialog.cpp
 M src/app/main_window.cpp
 M src/plugins/host/plugin_host_process_runtime.cpp
 M src/plugins/host/plugin_host_session.cpp
 M src/sdk/exprs/plugin_registry.cpp
 M src/sdk/exprs/plugin_registry.h
 M src/sdk/exprs/workflow_builder.cpp
 M src/sdk/exprs/workflow_builder.h
 M tests/test_exprs_plugin_loader.cpp
 M tests/test_exprs_workflow_schema.cpp
 M tests/test_plugin_host_process.cpp
```


## Phase 4 — WP D 证据诚实性（#2761 #2777 #2784 #2785 #2786 #2787 #2818 #2819）

### RED

- `_ocr_p1_2761`（tests/test_sar_radiometric_state.cpp:1348 基线行）：geocode gamma0 band → speckle → 输出仍声明 sigma0（dataset token）。
- `_ocr_p1_2777`（tests/test_cn_products.cpp:1770 基线行）：数字 BandID 的 per-band calibration 不与 B1 配对。
- `_ocr_p1_2784`：**编译-RED**（新 4 参 API 对旧签名无匹配；tests/test_data_swarm_w1_15.cpp:406-415）。
- `_ocr_p1_2785`（tests/test_experiment_benchmark_r4.cpp:258 起）：100 truth + 1 正确 prediction → accuracy 1.0（RED 于 0.01 断言）。
- `_ocr_p1_2786`+`_ocr_p1_2787`（tests/test_experiment_debugger.cpp:2521 起）：等 identity 文档 + 无 digest 证据 → 旧代码判 identical；修复后按正文契约 incomplete + gap。Slice D 固化错误契约的用例（原 :1011-1053）按新契约改写：无 digest → incomplete+gap；带相等 sha256hex digest 的同差异 → 仍 equivalent + 规则记录。
- `_ocr_p1_2818`+`_ocr_p1_2819`（tests/test_obia_main_window.cpp:466 起）：窗口 seam 契约钉（isBusy 含 rehydration watcher、pending 路径写入、refuse 删除 pending、apply 原子提升）+ 构造冒烟；stash-RED 于源码钉。全异步链行为测试当时未做（当时注记 wontfix-needs-design 记 D-011）。**Phase 7 更正（D-018）**：已通过 `JobEngine::registerExecutor` 模拟算子执行体驱动真实全链（无需 JobEngine 重设计），两条均为真行为测试并完整闭合为 `fixed`。
- 途中修正：Catch2 tag 不能以 `_` 开头（`Tag names starting with non alphanumeric characters are reserved`）→ tag 拼写 `ocr_p1_*`；`test_obia_main_window` 目标无 CMAKE_SOURCE_DIR define → CMake 补一行；OBIA 窗口测试缺 `ensureApp()` → SIGABRT（QWidget before QApplication）修正后通过。

### GREEN

- `QT_QPA_PLATFORM=offscreen ctest -R '_ocr_p1_(2761|2777|2784|2785|2786|2787|2818|2819)' -j1` → **100% tests passed (6/6)**（计数更正 R3-08：当时 2786/2787 各为 1 个合并 TEST_CASE、2818/2819 各为 1 个合并 TEST_CASE，6 个 CTest 用例覆盖 8 条 issue；Phase 7 已拆成独立用例）。
- 既有套件（直接运行二进制；失败行与"全 stash 基线"逐一比对后标注归属）：
  - `test_experiment_debugger` 全绿（556 assertions / 62 cases，含改写的 Slice D）
  - `test_obia_main_window` 全绿（94 / 13；途中发现并修复 #2819 与 hierarchy→features 链的交互：`startFeaturesTask(afterHierarchyBuild=true)` 改读 pending fine 路径——链在 apply 前消费本链产出）
  - `test_data_swarm_w4_28` 全绿（157 / 19，二进制在 .build 根）
  - `test_sar_radiometric_state` :607 1 失败 —— 基线同失败，**归属 01**
  - `test_cn_products` :1042 1 失败 —— 基线同失败，**归属 01**
  - `test_data_swarm_w1_15` :175 1 失败 —— 基线同失败，**归属 01**
  - `test_experiment_benchmark_r4` :226/231/236/242 4 失败 —— 基线同 4 失败（skip-reason 契约用例，标签词表漂移），**归属 01**；且我的分母修复使基线失败的 :285-286 转绿
  - `test_platform7_library` :153/:240/:290/:355 4 失败 —— 基线同 4 失败，**归属 01**
- 修复文件：`sar_speckle.cpp`（:389/:464 两处改 `effectiveBandRadiometricState(src, band)`）、`cn_product_metadata.cpp`（calibration.band 走 normalizeCnBandId）、`dataset_store.{h,cpp}` + `data_platform_tools.cpp`（annotation 查询加 datasetVersionId 绑定 + 两生产调用方）、`benchmark_runner.{h,cpp}`（headline 分母计入 missingPredictions）、`first_divergence.cpp`（shortcut 前要求逐步可验证相等输出；equal-identity+空 findings → incomplete+gap；equivalent 需至少一条 verified-equal 输出）、`rs_obia_main_window.{h,cpp}`（isBusy 纳入 rehydration、pending 路径族、refuse 删除/apply 原子提升、链读 pending、startRehydration 返回值检查）。
- 过程事故与恢复：一次合法基线复验的 stash（"wp-d-all"）未 pop 导致 8 个 src 文件被还原、后续两次定向运行运行了旧二进制；发现后从 stash@{0} checkout 恢复 9 个文件、obia cpp 重放全部 8 处编辑并 drop stash，全部 6 个目标重建后重跑本节全部命令（上表数字为恢复后的最终态）。

### git status --porcelain（Phase 4 commit 前）

```
M  src/agent/data_platform_tools.cpp
 M src/app/obia/rs_obia_main_window.cpp
M  src/app/obia/rs_obia_main_window.h
M  src/dataset/dataset_store.h
M  src/dataset/dataset_store_samples.cpp
M  src/experiment/benchmark_runner.cpp
M  src/experiment/benchmark_runner.h
M  src/experiment/debugger/first_divergence.cpp
M  src/geospatial/products/cn_product_metadata.cpp
M  src/processing/algorithms/sar/sar_speckle.cpp
 M tests/CMakeLists.txt
 M tests/test_cn_products.cpp
 M tests/test_data_swarm_w1_15.cpp
 M tests/test_experiment_benchmark_r4.cpp
 M tests/test_experiment_debugger.cpp
 M tests/test_obia_main_window.cpp
 M tests/test_sar_radiometric_state.cpp
```


## OUT_OF_SCOPE

（追加式）

## 预算节

（每 Phase 结束：时间戳 / 工具调用次数 / 触及文件数）

- Phase 0：2026-12-24 00:22–00:38（约 16 分钟 wall clock），~45 次工具调用，触及文件：.gitignore + .planning/*（6 个新文件）+ worktree 建立。

## Phase 4b — #2796 ELF 依赖报告脚本加固（2026-12-24）

### RED（修复前脚本 + 新测试）

`QT_QPA_PLATFORM=offscreen ctest -R '_ocr_p1_2796' -j1` → 3/3 断言组失败：

```
../../tests/test_scripts_ocr_p1_2796.cpp:115: FAILED:  (huge_table exitCode，旧解析器 uncaught OverflowError/MemoryError → 非零退出)
../../tests/test_scripts_ocr_p1_2796.cpp:151: FAILED:  (huge_section sawTyped=false)
../../tests/test_scripts_ocr_p1_2796.cpp:181: FAILED:  (control stdout "scanned files" 断言)
```

### 过程发现（控制组立功）

1. 控制组（真实 ELF = 测试二进制本身）暴露了第一版有界检查的**误报**：合法 ELF 的
   零大小 section 与 SHT_NOBITS（.bss，不占文件空间）被一刀切判为 "section out of
   bounds"。修复：`in_file` 允许 length==0；NOBITS/空 section 豁免逐 section 检查，
   但 .dynamic 与其字符串表的两次实际读取各自补了显式 `in_file` 复查（有界性不变）。
2. 测试 fixture 修正：huge_section 用例原先把 section header table 放在 64 字节文件
   的 EOF 之后（表级检查先触发），且 sh_size 写到了 sh_offset 的槽位（Elf64_Shdr+0x18
   是 sh_offset，sh_size 在 +0x20）。改为 128 字节文件 + 表真实存在 + 值写 64+0x20=96。
3. ctest 环境把 PYTHONHOME/PYTHONPATH 钉在 uv cpython-3.12 并导出
   SICNU_PYTHON_EXECUTABLE —— 裸 `python3` 会解释器失配启动即死（exit 1）。测试改为
   遵循套件既有约定：优先 SICNU_PYTHON_EXECUTABLE，缺省回落 python3。

### GREEN（修复后）

```
1/1 Test #1916: corrupt ELF bundles degrade to typed unparsed entries (_ocr_p1_2796) ...   Passed    0.10 sec
100% tests passed out of 1
```

手工复核（-I 隔离运行）：`--bundle /tmp/elfctl2` →
`dependencies: 1 scanned files, 0 shipped, 5 host, 0 unresolved`，退出码 0，
`bin/real_binary` 五个 DT_NEEDED 全部 typed host 条目（不再 unparsed）。

回归：同脚本的既有测试 `bundle dependencies: entries are sorted without a dead type branch [R1-scripts-P3-31]`（test_scripts_swarm_w4_76）→ Passed。

### git status --porcelain（Phase 4b commit 前）

```
 M scripts/report_bundle_dependencies.py
 M tests/CMakeLists.txt
?? tests/test_scripts_ocr_p1_2796.cpp
```

### 预算节

- Phase 4b：2026-12-24，约 25 分钟 wall clock，~18 次工具调用，触及文件 3 个
  （scripts/report_bundle_dependencies.py、tests/test_scripts_ocr_p1_2796.cpp 新建、
  tests/CMakeLists.txt）。

## Phase 5 — WP E 收尾（2026-12-24）

### Completion gate 定向复验（Phase 5 时点）

`QT_QPA_PLATFORM=offscreen`，`.build/linux-dev`，全部实测：

| Gate 命令 | 结果 |
|---|---|
| `ctest -R '_ocr_p1_(2762\|2767\|2768\|2772\|2797)' -j1` | **100% tests passed out of 7** |
| `ctest -R '_ocr_p1_(2763\|2769\|2798)' -j1` | **100% tests passed out of 3** |
| `ctest -R '_ocr_p1_(2782\|2799\|2783)' -j1` | **100% tests passed out of 4** |
| `ctest -R '_ocr_p1_(2761\|2777\|2784\|2785\|2786\|2787\|2818\|2819)' -j1` | **100% tests passed out of 6** |
| `ctest -R '_ocr_p1_2796' -j1` | **100% tests passed out of 1** |

21 个定向用例全绿（计数更正 R3-08：非延期 issue 为 20 条；当时 21 个 CTest 用例的构成是 2767/2782/2797 各 2 条、其余 14 条各 1 条合并或单条——实际合并两对少算 2 条；Phase 7 以最终实测清单为准）。同脚本既有测试
`bundle dependencies: entries are sorted without a dead type branch [R1-scripts-P3-31]`（test_scripts_swarm_w4_76，本 track 首次在本 worktree 构建该目标）→ Passed。

### 存在性断言（runbook 第 6 步实现，Phase 5 预执行）

```
断言 1（skills 路径）: 输出为空（无 MISSING），exit 0
断言 2（docs/review/planning 路径）: 输出为空（无 MISSING），exit 0
```

### 硬性自查

```
git diff --name-only origin/master -- .github   → 无输出（未触碰 workflows）
grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/.../GOAL.md | grep -vc "grep -E" → 0
grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/.../PR_BODY.md CHANGELOG.md → 无命中（exit 1）
```

### WP E 交付物

- `PR_BODY.md`：21 行处置表（20 × fixed，1 × deferred-owned-by-2863（#2773），
  `open` 状态行数 = 0），顶部声明「未使用 CI，验收全部来自本地命令」。
- `CHANGELOG.md`：顶部新增 `[Unreleased] - Output transactions, input trust &
  evidence honesty (zcode/security-output-transactions-and-contracts-202612)` 小节。
- #2773 处置：`deferred-owned-by-2863`（D-002，BASELINE OWNED_BY_OPEN_PR 表 +
  PR_BODY 处置表行 21），未触碰 `python_environment.cpp`（`git diff origin/master --
  src/operators/runtime/python_environment.cpp` → 空）。

### 预算节

- Phase 5：2026-12-24，约 40 分钟 wall clock，~25 次工具调用，触及文件：
  `.planning/.../PR_BODY.md`（新建）、`CHANGELOG.md`、`.planning/.../EVIDENCE.md`。

### Gate 5 广谱定向套件与 master 归因（2026-12-24，独立 master worktree 实证）

套件命令：`QT_QPA_PLATFORM=offscreen ctest -R 'operator|classification|benchmark|first_divergence|plugin|workflow_builder|obia' -j1`

- 第一轮发现 77 个 `*_NOT_BUILT` 目标（发现桩存在但本 worktree 从未构建二进制，ctest 报 `Not Run`）。分两批用 `cmake --build . --target <targets> -j2` 全部构建（BUILD_EXIT=0；构建期间实测 load 3.04/16 核、RSS 约 30%，未触发 -j1 降级）。
- 全部目标就位后完整跑（日志 `/tmp/broad_suite_phase5c.log`）：**252 个用例，245 passed，0 NOT_BUILT，7 Failed（97% passed）**，Total Test time 117.79 s，ctest exit 8。
- 其中 `otb base: command log redacts URI credentials [R1-operators-P3-19]` 起初在本分支失败、在 master 通过：根因 = #2768 的新契约对「OTB 退出码 0 但未写出声明的 `-out` 文件」fail-closed（这正是 #2768 要修的病态静默成功），而 `tests/test_operators_swarm_w4_36.cpp` 的假 CLI 桩脚本只 `exit 0` 不写输出。修复测试桩使其按真实 OTB 行为写出 `-out`（commit `da540baa2a`），重跑该用例与 timeout-alias 用例均 Passed，广谱套件中亦不再失败。
- 其余 **7 条失败在 origin/master（8de0c23f44）逐条复现且断言行号完全一致**。方法：在 `../exp-rs-master-baseline-202612` 建 detached worktree（HEAD = `8de0c23f44`），`cmake --preset linux-dev`（CONFIGURE_EXIT=0），独立构建对应测试目标（BUILD_EXIT=0）后运行：

| # | 用例名 | master 失败位置 | 本分支失败位置 | 归属 |
|---|---|---|---|---|
| 1 | `test_experiment_benchmark_r4::benchmark coverage record names every skip reason and sums to unmatched_prediction_rows (#1582)` | `test_experiment_benchmark_r4.cpp:226/231/236/242` | 同左（逐行相同） | master 既有红（track 01 簇；#2785 新口径未改 coverage 字段，Phase 4 全量 stash 实验同证） |
| 2 | `classification promotion maps raw values to class codes` | `test_platform7_library.cpp:153` | `test_platform7_library.cpp:153` | master 既有红（本 track 未触碰该文件/其被测模块） |
| 3 | `terrain operators accept a legacy undeclared input with a warning` | `test_sar_radiometric_state.cpp:607` | `test_sar_radiometric_state.cpp:607` | master 既有红（607 行号未因本 track 新增用例偏移） |
| 4 | `test_quality_mosaic_operator::QualityMosaic maps NaN-only bands back to the declared output NoData (#2103)` | `test_quality_mosaic_operator.cpp:430` | `test_quality_mosaic_operator.cpp:430` | master 既有红（本 track 未触碰 mosaic） |
| 5 | `concurrent infer on one shared plugin session is serialized` | `test_plugin_model_bridge.cpp:128`（`REQUIRE(session)` 展开为 0） | `test_plugin_model_bridge.cpp:128` | master 既有红（确定性复现，非 flake；本 track 未改模型桥） |
| 6 | `test_operators_swarm_p2_misc::F-S-operators-rs-07-02: recode refuses palette targets outside 16-bit range` | `test_operators_swarm_p2_misc.cpp:106`（抛 `recoded class ids must be in [0, 65535]`） | 同左 | master 既有红：`d25e785fa7`（已在 origin/master）加入 `[0,65535]` 目标上界，而 master 自带测试仍期望 INT_MAX 通过；与 #2769（NoData 旁路，本例输入无 NoData）无关 |
| 7 | `D19 hermetic foundry→benchmark→experiment chain` | `test_d19_foundry_benchmark_chain.cpp:156`（`addAnnotation` 返回 false） | `test_d19_foundry_benchmark_chain.cpp:156` | master 既有红（在 benchmark 运行前的 `addAnnotation` 即失败） |

### 预算节（Phase 5 追加）

- Phase 5 构建/归因部分追加：2026-12-24 02:20–03:05，~20 次工具调用，新增触及文件：
  `tests/test_operators_swarm_w4_36.cpp`（测试桩对齐 #2768 契约，已单独 commit `da540baa2a`）。
  临时 detached worktree `../exp-rs-master-baseline-202612` 用于 master 归因（按 AGENTS.md §1.3 不使用 `--force` 移除）。

### Completion gate 3 接口签名记录

- origin/master 旧签名（`src/sdk/exprs/plugin_registry.h:138` 声明 + `:864` 实现）：
  `const LoadedPlugin *loaded(const std::string&)`（`git grep -n 'vector<LoadedPlugin>' origin/master -- src/sdk/exprs/plugin_registry.h` → `:332 std::vector<LoadedPlugin> mLoaded;`，返回其内部元素裸指针）。
- 本 worktree 新签名（`src/sdk/exprs/plugin_registry.h:144`）：
  `std::optional<LoadedPlugin> loaded( const std::string &pluginId ) const;`
  不再以裸指针形式返回；返回锁内取的值快照。两个调用方已同步：
  `src/app/main_window.cpp`、`src/app/dialogs/plugin_manager_dialog.cpp`。

### WP E git status --porcelain（commit 前）

```
 M .planning/security-output-transactions-and-contracts-202612/EVIDENCE.md
 M .planning/security-output-transactions-and-contracts-202612/PR_BODY.md (新增)
 M CHANGELOG.md
```


## Phase 7 — 三份审查修复循环（红→绿）与最终本地验证（2026-12-24）

> 模板编号勘误（R3 审查附注）：上方「存在性断言（runbook 第 6 步实现）」小节的「第 6 步」沿用了 `docs/agents/goal-template.md` 的编号；在本 GOAL 的 PR runbook 中对应**第 5 步**（第 6 步是 push）。存在性断言在第 5 步实跑结果见本节末尾。

### 1. 审查发现汇总与处置

三份只读子代理审查（正文 + 发现表 + 处置记录）已全部写入 `REVIEW_LOG.md`：
- 审查 #1（基线复核）：4 项发现（1 P1、1 P2、2 P3）→ 全部 fixed（D-012/D-013 + BASELINE/DECISIONS 勘误 + PR_BODY 顶部 #2869 重叠披露）。
- 审查 #2（对抗审查）：0 P0；原报 8 P1、7 P2、3 P3（共 18 项）→ 全部处置（fixed 或 justified，见 REVIEW_LOG 表）。
- 审查 #3（Standards/Spec）：原报 8 P1、3 P2、4 P3（共 15 项）→ 全部处置（fixed 或 justified）。
- 主代理修复策略：先写/改回归测试并在未改源码状态下跑 **test-first RED**，再应用源码修复并跑 **GREEN**；两处首轮 RED 受测试夹具本身影响（SAR 夹具硬编码 64×64 而 `rs:sar_geocode` 实际输出非 64 宽；OBIA 测试清理重复注册时误删 features mock 且 mock CSV 缺必填列），已修正测试并用**单文件作用域 stash-RED（同一命令内立即 `git stash pop`，pop 后验证无残留 track stash）**补齐了干净的源码级 RED。

### 2. test-first RED（源码修复前，`NINJA_EXIT=0` 全量新鲜构建后运行）

命令：`QT_QPA_PLATFORM=offscreen ctest -R '_ocr_p1_(2761|2762|2763|2767|2768|2769|2772|2782|2785|2786|2787|2797|2799|2818|2819)' -j1`
结果：`40% tests passed, 15 tests failed out of 25`（退出码 8，无 SIGABRT 崩溃）。结果行（摘自 `/tmp/review_red_run2.log`）：

```
11/25 Test #1027: speckle of a geocode gamma0 band declares gamma0 (_ocr_p1_2761)  ... Passed    0.24 sec
12/25 Test #1028: multi-band speckle declares each band radiometric state without clobbering band 1 (_ocr_p1_2761)  ... Failed    0.25 sec
13/25 Test #1074: rs:spectral_unmixing: failing errorOut create leaves no abundance residue (_ocr_p1_2772)  ... Failed    0.23 sec
14/25 Test #1075: rs:spectral_unmixing: cancelled run preserves previous output and errorOut (_ocr_p1_2772)  ... Failed    0.48 sec
15/25 Test #1181: MODIS warp failure keeps the previous output intact (_ocr_p1_2762)  ... Failed    0.84 sec
16/25 Test #1195: Landsat MTL band names cannot escape the scene root (_ocr_p1_2763)  ... Failed    0.19 sec
17/25 Test #1405: registry loaded() returns a value snapshot that survives unload (_ocr_p1_2782)  ... Passed    0.27 sec
18/25 Test #1439: a kept step builder survives later appends (_ocr_p1_2799)  ... Passed    0.22 sec
19/25 Test #1440: a stale step builder never grows a reassigned steps array (_ocr_p1_2799)  ... Failed    0.23 sec
20/25 Test #2026: r4::known-answer: a cancelled continuum removal keeps the previous output (_ocr_p1_2797)  ... Passed    0.19 sec
21/25 Test #2027: r4::known-answer: a cancelled feature stack keeps the previous output (_ocr_p1_2797)  ... Passed    0.19 sec
22/25 Test #2028: r4::known-answer: a cancelled feature normalize keeps the previous output (_ocr_p1_2797)  ... Passed    0.20 sec
23/25 Test #2029: r4::known-answer: oversized sidecar stub names final sidecar and rolls back on publish failure (_ocr_p1_2797)  ... Failed    0.51 sec
24/25 Test #2218: a cancelled resample keeps the previous output intact (_ocr_p1_2767)  ... Failed    0.89 sec
25/25 Test #2219: a cancelled clip-by-extent keeps the previous output intact (_ocr_p1_2767)  ... Failed    0.83 sec
```

SAR 多带 band=0 用例的单文件 stash-RED（`git stash push -- src/processing/algorithms/sar/sar_speckle.cpp` → 重建 `test_sar_radiometric_state`（BUILD 成功）→ 运行 → `git stash pop` rc=0、无 track stash 残留；日志 `/tmp/sar_red_run.log`）：

```
../../tests/test_sar_radiometric_state.cpp:1444: FAILED:
../../tests/test_sar_radiometric_state.cpp:1445: FAILED:
../../tests/test_sar_radiometric_state.cpp:1446: FAILED:
0% tests passed, 1 tests failed out of 1
The following tests FAILED:
```
（数据级状态被最后一轮 gamma0 覆盖而断言期望 sigma0；两个输出带的 band 级 state 为空而期望 sigma0/gamma0 —— 精确复现 R2-14。）

OBIA 平面链/拒绝保留的 `.cpp` 单文件 stash-RED（`git stash push -- src/app/obia/rs_obia_main_window.cpp` 保留带 friend 的头 → 重建 `test_obia_main_window test_sar_radiometric_state` 成功 `BUILD_RC=0` → 运行 → `POP_RC=0`、`STASH_CLEAN`；日志 `/tmp/obia_red_run2.log`）：

```
../../tests/test_obia_main_window.cpp:673: FAILED:
75% tests passed, 1 tests failed out of 4
The following tests FAILED:
```
（`_ocr_p1_2819` 在第一轮真实分割链处失败：segmentCount 保持 0，即 R2-01 平面链静默不 apply；`_ocr_p1_2818` 的 isBusy-watcher 逻辑在分支初版已就位故在分支 RED 通过，其缺陷 RED 对应 master 基线语义；GREEN 阶段两者均真实执行通过。）

### 3. GREEN（源码修复后，`NINJA_EXIT=0`，app `sicnu_geo_rs` 亦链接成功）

修复脚本经原子化脚本应用（校验全部锚点后落盘，两次编译错误——`QFileInfo` 头缺失——补齐后 `cmake --build . --parallel 2 --target <目标集> sicnu_geo_rs -- -k 0` → **NINJA_EXIT=0**）。补修 OBIA 测试 modal 安全计时器与 `first_divergence` 容差兼容门槛后，最终复测：

| Gate 命令（`QT_QPA_PLATFORM=offscreen ctest -j1`） | 最终结果 |
|---|---|
| `-R '_ocr_p1_(2762\|2767\|2768\|2772\|2797)'` | **100% tests passed out of 12** |
| `-R '_ocr_p1_(2763\|2769\|2798)'` | **100% tests passed out of 3** |
| `-R '_ocr_p1_(2782\|2799\|2783)'` | **100% tests passed out of 4** |
| `-R '_ocr_p1_(2761\|2777\|2784\|2785\|2786\|2787\|2818\|2819)'` | **100% tests passed out of 10** |
| `-R '_ocr_p1_2796'` | **100% tests passed out of 1** |
| `-R '_ocr_p1_'`（全部合计） | **100% tests passed out of 30** |

20 个非延期 issue 均在 CTest 注册测试名（`ctest --show-only=json-v1` 解析）中包含精确字面 `(_ocr_p1_<n>)`（脚本检查缺失清单输出 `[]`）。

受影响模块与邻近既有套件（直接运行完整二进制，`QT_QPA_PLATFORM=offscreen`，逐个串行运行；rc=0 为全绿，rc=42 为 Catch2 失败计数，详见下方归属）：

```
test_satellite_products rc=0 :: ERROR 9: User terminated Randomness seeded to: 839284866 =============================================================================== All tests passed (681 assertions in 24 test cases) 
test_swarm_fix_processing rc=0 :: Randomness seeded to: 3752393192 =============================================================================== All tests passed (752 assertions in 18 test cases) 
test_otb_operators rc=0 ::  =============================================================================== test cases:  17 |  14 passed | 3 skipped assertions: 179 | 179 passed 
test_spectral_unmixing rc=0 :: ERROR 4: Attempt to create new tiff file `/tmp/test_spectral_unmixing-MwmXgW/input2772.tif/error.759393.3.14987389841066159162.tmp.tif' failed: /tmp/test_spectral_unmixing-MwmXgW/input2772.tif/error.759393.3.14987389841066159162.tmp.tif: 不是目录 Randomness seeded to: 507493738 =============================================================================== All tests passed (118 assertions in 15 test cases) 
test_known_answer_corpus_r4 rc=0 :: Randomness seeded to: 251241107 =============================================================================== All tests passed (365 assertions in 13 test cases) 
test_known_answer_corpus rc=0 :: Randomness seeded to: 4205949993 =============================================================================== All tests passed (105 assertions in 14 test cases) 
test_rs_operators rc=42 ::  =============================================================================== test cases:    87 |    83 passed | 4 failed assertions: 18754 | 18750 passed | 4 failed 
test_obia_operators rc=0 :: Warning 1: void_src.tif, band 2: Setting nodata to -9999 on band 2, but band 1 has nodata at -7777. The TIFFTAG_GDAL_NODATA only support one value per dataset. This value of -9999 will be used for all bands on re-opening Randomness seeded to: 2625969205 =============================================================================== All tests passed (183 assertions in 19 test cases) 
test_exprs_plugin_loader rc=0 :: Randomness seeded to: 1424484700 =============================================================================== All tests passed (615 assertions in 39 test cases) 
test_exprs_workflow_schema rc=0 :: Randomness seeded to: 3102481514 =============================================================================== All tests passed (29 assertions in 7 test cases) 
test_workflow_cache_e2e rc=0 :: Randomness seeded to: 2815159103 =============================================================================== All tests passed (286 assertions in 14 test cases) 
test_plugin_host_process rc=0 :: isolation_plugin: deliberate crash Randomness seeded to: 3472311746 =============================================================================== All tests passed (418 assertions in 36 test cases) 
test_sar_radiometric_state rc=42 :: Warning 1: assume_flat.tif, band 2: Setting nodata to 255 on band 2, but band 1 has nodata at nan. The TIFFTAG_GDAL_NODATA only support one value per dataset. This value of 255 will be used for all bands on re-opening =============================================================================== test cases:  18 |  17 passed | 1 failed assertions: 449 | 448 passed | 1 failed 
test_cn_products rc=42 ::  =============================================================================== test cases:   30 |   29 passed | 1 failed assertions: 1669 | 1668 passed | 1 failed 
test_data_swarm_w1_15 rc=42 ::  =============================================================================== test cases: 10 |  9 passed | 1 failed assertions: 60 | 59 passed | 1 failed 
test_experiment_benchmark_r4 rc=42 ::  =============================================================================== test cases:  7 |  6 passed | 1 failed assertions: 51 | 47 passed | 4 failed 
test_experiment_debugger rc=42 ::  =============================================================================== test cases:  62 |  60 passed | 2 failed assertions: 556 | 554 passed | 2 failed 
test_obia_main_window rc=42 :: [test modal warning] Segmentation complete using built-in segmenter: 4 segments =============================================================================== test cases:  14 |  13 passed | 1 failed assertions: 112 | 111 passed | 1 failed 
test_r27_t05_experiment_integrity rc=0 :: Randomness seeded to: 517070603 =============================================================================== All tests passed (34 assertions in 7 test cases) 
test_r12b_e2e_durability rc=0 :: Randomness seeded to: 443729574 =============================================================================== All tests passed (463 assertions in 66 test cases) 
test_operators_swarm_w4_36 rc=0 :: Randomness seeded to: 3678325427 =============================================================================== All tests passed (52 assertions in 5 test cases) 
test_continuum_removal rc=0 :: Randomness seeded to: 2613533842 =============================================================================== All tests passed (72 assertions in 7 test cases) 
test_scripts_swarm_w4_76 rc=0 :: Randomness seeded to: 1052052114 =============================================================================== All tests passed (4 assertions in 1 test case) 
```

其中在 R3 审查修复过程中曾短暂出现并已消除的两处**本 track 引起**的回归（记录以示诚实）：
- `test_experiment_debugger` 的 parameter-tolerance 两例（`:1146`/`:1769`）因初版 `allSharedStepsVerifiedEqual` 把容差规则接受的 `Verify::Different` 步骤也判 incomplete → 按 D-020 补充改为「全共享匹配步骤非 Unknown + 至少一个 Equal」，复测 **`All tests passed (562 assertions in 62 test cases)`**（62/62 全绿，#2787 与 R2-08 断言仍通过）。
- `test_obia_main_window` 既有 hierarchy dispatch 用例 `:342` 原先依赖取消后残留的 `m_pendingHierarchyFinePath`；R2-13 取消清 pending 契约下改为测试显式布置 post-rehydrate pending 路径，并修齐 `labels` 文件名前缀断言与 modal 计时器 → 复测 **`All tests passed (120 assertions in 14 test cases)`**（14/14 全绿，无跨测试模态泄漏）。
- 其余非绿行均为 **master 既有红**（`:607` test_sar_radiometric_state、`:1042` test_cn_products、`:175` test_data_swarm_w1_15、benchmark_r4 `:226/:231/:236/:242` 已实证；其中 benchmark_r4 `:242` 修复后 expansion 实测 **`0.33333333333333331 == Approx(0.5)`**，与 master 的 `1/3` 数值完全一致，不再被本 track 扭曲为 1/6）。`test_rs_operators` 的 4 条失败（`:411` ONNX 模型夹具缺失、`:3283` PPI 零方差、`:3995` 光谱指数波段校验顺序、`:4659` kmeans 尺度）全部在孤立单跑下同样失败，相关算子源码文件均不在本分支 diff 内（diff 仅 `test_rs_operators.cpp:4659` 后纯新增用例）；master worktree 二进制对照结果见下方专门小节（待构建完成后追加）。

### 4. Gate 5 广谱定向套件最终复跑

命令：`QT_QPA_PLATFORM=offscreen ctest -R 'operator|classification|benchmark|first_divergence|plugin|workflow_builder|obia' -j1`（目录 `.build/linux-dev`）

```
97% tests passed, 7 tests failed out of 253
Total Test time (real) = 131.01 sec
CTEST_EXIT=8
```
- NOT_BUILT 用例数：**0**。本次无任何未构建桩混入。
- 失败的 7 条（全部已在 `origin/master`（`8de0c23f44`）独立 worktree 实证过，见 Phase 5 表格，文件与断言行号逐行一致）：
```
 56/253 Test  #548: D19 hermetic foundry→benchmark→experiment chain .......................................................................................................................................................................................................................***Failed    0.23 sec
 62/253 Test  #557: test_experiment_benchmark_r4::benchmark coverage record names every skip reason and sums to unmatched_prediction_rows (#1582) .............................................................................................................................................***Failed    0.03 sec
 65/253 Test  #571: classification promotion maps raw values to class codes ...................................................................................................................................................................................................................***Failed    0.23 sec
141/253 Test #1014: terrain operators accept a legacy undeclared input with a warning .........................................................................................................................................................................................................***Failed    0.26 sec
204/253 Test #1858: test_quality_mosaic_operator::QualityMosaic maps NaN-only bands back to the declared output NoData (#2103) ................................................................................................................................................................***Failed    0.21 sec
205/253 Test #1981: concurrent infer on one shared plugin session is serialized (completion 13/15) ............................................................................................................................................................................................***Failed    0.99 sec
222/253 Test #2410: test_operators_swarm_p2_misc::F-S-operators-rs-07-02: recode refuses palette targets outside 16-bit range .................................................................................................................................................................***Failed    0.18 sec
```
- 同正则下审查后新修的测试（如 `test_obia_main_window` 的 `_ocr_p1_2818/2819` 名称含 obia 被正则选中，`test_experiment_debugger` 的 Slice D `_ocr_p1_2787` 等）**全部通过**；OTB 凭据脱敏用例在本轮也已通过。
- 归属结论：本 track 在 Gate 5 广谱套件中引入的新增失败 = **0**；7 条失败均为 master `8de0c23f44` 既有红（符合 GOAL Gate 5「排除 01 负责的既有失败，逐条在 EVIDENCE.md 说明归属」的排除条款，其中 D19/mosaic/plugin bridge/kmeans 等属主干或其他 track 簇，本 track 逐条给了 master 同位点证据）。

### 5. Runbook 第 5 步存在性断言与硬性 gate 实测

`git check-ignore -v` 与 gate 8 / gate 9 / PR_BODY 表格实测（原始终端输出）：

```
=== git check-ignore -v GOAL.md (expect empty output, exit 1)
CHECK_IGNORE_EXIT=1
=== .github diff (expect empty)
GITHUB_DIFF_EXIT=0
=== gate 8 grep
0
=== gate 9 GOAL wording grep
0
=== PR_BODY forbidden words (expect empty)
=== PR_BODY disposition status summary
21
      1 deferred-owned-by-2863
     20 fixed
=== PR_BODY rows containing 'open' (expect 0)
0
```

存在性断言两条命令（Phase 7 提交前在 worktree 根目录逐字实跑）：

命令 1：
```bash
for f in .planning/security-output-transactions-and-contracts-202612/GOAL.md docs/agents/goal-template.md docs/agents/loop-template.md docs/agents/command-vocabulary.md .agents/AGENTS.md CLAUDE.md; do
  grep -ohE '\.agents/skills/[a-z-]+/SKILL\.md' "$f"
done | tr -d '\r' | sort -u | while read p; do test -e "$p" || echo "MISSING: $p"; done
```
输出（原文，空）：
```
```
退出码：0

命令 2：
```bash
grep -ohE '`docs/agents/[a-z-]+\.md`|`review/[A-Z_]+\.(md|csv)`|`\.planning/[a-z0-9-]+/[A-Z_]+\.md`' \
  .planning/security-output-transactions-and-contracts-202612/GOAL.md docs/agents/*.md .agents/AGENTS.md CLAUDE.md \
  | tr -d '\r`' | sort -u | while read p; do test -e "$p" || echo "MISSING: $p"; done
```
输出（原文，空）：
```
```
退出码：0

`git status --porcelain`（Phase 7 review-fix commit 前完整输出）：

```
 M .planning/security-output-transactions-and-contracts-202612/DECISIONS.md
 M .planning/security-output-transactions-and-contracts-202612/EVIDENCE.md
 M .planning/security-output-transactions-and-contracts-202612/PR_BODY.md
 M .planning/security-output-transactions-and-contracts-202612/REVIEW_LOG.md
 M CHANGELOG.md
 M src/app/obia/rs_obia_main_window.cpp
 M src/app/obia/rs_obia_main_window.h
 M src/experiment/benchmark_runner.cpp
 M src/experiment/benchmark_runner.h
 M src/experiment/debugger/first_divergence.cpp
 M src/geospatial/util/atomic_fs.cpp
 M src/operators/otb/otb_operator_base.cpp
 M src/operators/rs/rs_feature_normalize_operator.cpp
 M src/operators/rs/rs_feature_stack_operator.cpp
 M src/operators/rs/rs_modis_georeference_operator.cpp
 M src/operators/rs/rs_recode_operator.cpp
 M src/operators/rs/rs_spectral_unmixing_operator.cpp
 M src/plugins/host/plugin_host_process_runtime.cpp
 M src/plugins/host/plugin_host_session.cpp
 M src/processing/algorithms/sar/sar_speckle.cpp
 M src/processing/algorithms/satellite_products.cpp
 M src/processing/features/feature_cube.cpp
 M src/processing/features/feature_cube.h
 M src/processing/providers/qgis_algorithms/algorithms/native/native_clip_raster.h
 M src/processing/providers/qgis_algorithms/algorithms/raster/raster_resample.cpp
 M src/sdk/exprs/workflow_builder.cpp
 M src/sdk/exprs/workflow_builder.h
 M tests/CMakeLists.txt
 M tests/test_experiment_benchmark_r4.cpp
 M tests/test_experiment_debugger.cpp
 M tests/test_exprs_plugin_loader.cpp
 M tests/test_exprs_workflow_schema.cpp
 M tests/test_known_answer_corpus_r4.cpp
 M tests/test_obia_main_window.cpp
 M tests/test_otb_operators.cpp
 M tests/test_plugin_host_process.cpp
 M tests/test_rs_operators.cpp
 M tests/test_sar_radiometric_state.cpp
 M tests/test_satellite_products.cpp
 M tests/test_spectral_unmixing.cpp
 M tests/test_swarm_fix_processing.cpp
```

`git fetch origin && git rebase origin/master`（按 runbook 第 4 步实跑）结果见下方 Phase 7 收尾补充。


### 6. 预算节（Phases 6–7）

- Phase 6（三份只读子代理审查与落盘）：2026-12-24 约 10:00–10:35（含构建与并行审查），子代理工具调用分别 24 / 117 / 62 次（子代理只读未改文件）；主代理同步完成 master 既有失败归因（2 次临时 master detached worktree）与 WP E 收尾，主代理工具调用约 35 次。
- Phase 7（审查修复红→绿循环与 runbook）：2026-12-24 10:10–11:30，主代理工具调用约 85 次；源码改动触及 24 个 `src` 文件 + `tests` 下 16 个测试文件与 `tests/CMakeLists.txt`（含三轮审查测试修正、sidecar/容差契约完善），规划文档更新 5 个。

### 7. Phase 7 收尾补充（master `test_rs_operators` 实证与分支二进制复原验证）

`test_rs_operators` 的 4 条非 Gate-5 正则内失败已在**同一次 `8de0c23f44` 源码（detached 临时切换、增量构建 `MASTER_INCR_BUILD_RC=0`）二进制**上实证：
- 方法：Phase 7 提交（`9024c63928`，工作区完全干净 `porcelain=0`）后，同一 shell 命令内 `git checkout --detach 8de0c23f44` → `cmake --build . --target test_rs_operators -j2`（rc=0）→ 运行完整 `test_rs_operators` → 立即 `git checkout zcode/security-output-transactions-and-contracts-202612`（`REATTACH_RC=0`）。结束后核验 `branch=zcode/security-output-transactions-and-contracts-202612`、`HEAD=9024c63928`、`porcelain=0`。
- master（`8de0c23f44`）完整运行结果（原始终端摘录）：
```
../../tests/test_rs_operators.cpp:411: FAILED:
../../tests/test_rs_operators.cpp:3283: FAILED:
../../tests/test_rs_operators.cpp:3995: FAILED:
../../tests/test_rs_operators.cpp:4659: FAILED:
test cases:    86 |    82 passed | 4 failed
assertions: 18728 | 18724 passed | 4 failed
```
- 对照：本分支完整运行为 `87 cases | 83 passed | 4 failed`（多出的 1 个 case 即新增的 `_ocr_p1_2769`，实测 PASS；4 条失败行号 `:411/:3283/:3995/:4659` 与 master **完全一致**）。
- 分支二进制复原验证：回到分支后重跑增量构建 `cmake --build . --parallel 2 --target <17 个测试目标> sicnu_geo_rs -- -k 0` → **`BRANCH_RESTORE_BUILD_RC=0`、编译 error 数 = 0**；随后实测五个 Gate 家族与全 `_ocr_p1_` 集合 → **12/3/4/10/1/30 全部 100% passed**（保证提交前磁盘上的二进制全部来自分支源码，不残留 master 产物）。

`git fetch origin && git rebase origin/master`（`9024c63928` 提交后按 runbook 第 4 步实跑）：fetch 无异常（exit 0）；rebase 输出「当前分支 zcode/security-output-transactions-and-contracts-202612 是最新的」（origin/master 仍为 `8de0c23f44`，无新提交），exit 0。
