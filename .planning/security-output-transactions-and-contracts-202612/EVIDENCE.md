# EVIDENCE — security-output-transactions-and-contracts-202612

证据政策（D-024）：每条能力断言映射到一条本地命令 + 退出码，或显式标注 `not-executed`。全程未引用任何 CI 运行结果。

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
- `_ocr_p1_2772` **passed（预期）**：缺陷是 Windows sharing violation（guard 删除时 abundance dataset 仍打开），Linux 上 unlink 不受句柄影响——Linux 无法观察到 RED；按 Autonomy default 2 记 **not-reproduced-on-linux**，修复为 guard/setCloseFirst 位次重排（零 Linux 行为变化），以契约测试钉住"失败运行无残留 + typed error"，Windows 行为由代码重排保证（详 DECISIONS D-012）。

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
- `_ocr_p1_2818`+`_ocr_p1_2819`（tests/test_obia_main_window.cpp:466 起）：窗口 seam 契约钉（isBusy 含 rehydration watcher、pending 路径写入、refuse 删除 pending、apply 原子提升）+ 构造冒烟；stash-RED 于源码钉。全异步链行为测试需真实 JobEngine 运行 → 未做（wontfix-needs-design 已记 DECISIONS D-011）。
- 途中修正：Catch2 tag 不能以 `_` 开头（`Tag names starting with non alphanumeric characters are reserved`）→ tag 拼写 `ocr_p1_*`；`test_obia_main_window` 目标无 CMAKE_SOURCE_DIR define → CMake 补一行；OBIA 窗口测试缺 `ensureApp()` → SIGABRT（QWidget before QApplication）修正后通过。

### GREEN

- `QT_QPA_PLATFORM=offscreen ctest -R '_ocr_p1_(2761|2777|2784|2785|2786|2787|2818|2819)' -j1` → **100% tests passed (6/6)**（2786/2787 与 2818/2819 各共用一个用例文件内两个 TEST_CASE 计 2 项）。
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

21 个定向用例（每条 issue 一个）全绿。同脚本既有测试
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
