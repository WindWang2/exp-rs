# EVIDENCE — foundation-test-build-debt-202612

政策：每条能力断言 = 本地命令 + 退出码；未执行的明记 not-executed。不读取任何 CI 状态。

## Phase 0

### fetch 与 SHA
- `git fetch origin --prune` → exit 0
- `git rev-parse origin/master` → `c1025a7d6ba29b4c8fefe40f88209f73c651c626`（GOAL 基线 `8e5b6a368` 之后 30+ 提交，清单见 BASELINE §1）
- `gh auth status` → 已登录（keyring），exit 0

### 开放 PR 文件级比对（只读正文/标题/文件清单，零 CI 读取）
- `gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName` → 2 个：#2882、#2917
- `gh pr view 2882 --json files --jq '.files[].path'` → ~100 文件，含 24 个测试 `.cpp`、不含 `tests/CMakeLists.txt`；`gh pr view 2917 --json files` → 16 文件，含 `tests/CMakeLists.txt` 与 `tests/test_descriptor_outputs.cpp`
- `gh pr diff 2882`（读 `.planning/master-test-burndown-202612/TRIAGE.md`）→ 成功；关键经验句："实证树快速通道价值持续：test_rs_operators 大二进制构建 ~10min 一波"
- 两 PR 均不覆盖本 Mission ≥50% → 继续

### configure
- `cd worktree && CMAKE_BUILD_PARALLEL_LEVEL=2 cmake --preset linux-dev` → **exit 0**（日志 /tmp/tbd-configure.log）
- 构建目录：`.build/linux-dev`（D-001）

### 度量脚本（红）
- `python3 -I scripts/dev/test_build_debt.py` → exit 1
  - 输出（经审计子代理 #1 的 2 个 P0 修复 + prefix 回归修复后，与其独立复算逐项一致）：`production sources compiled directly by test targets: 250 (1193 target compilations)`；`sources compiled by >= 2 targets: 174`
  - 口径：消费方只计可执行目标（D-013）；`range_cache_disk.cpp` 仅被库目标编译 → 出列
  - 修复轨迹：初版 236/1115/168（union、无 include）→ 修正口径 235/1114 → 审计 F01/F02 修复过程中一度 205（prefix 回归）→ 终版 **250/1193/174**（与独立复算一致）
- `python3 -I scripts/dev/test_build_debt.py --json` → exit 0（快照 /tmp/tbd-baseline.json：unique=250, hits=174）
- 审计抽样复验：`--file src/processing/algorithms/temporal/temporal_time.cpp` → 1 目标（w4_44）✓；`--file src/processing/gdal/gdal_dataset_wrapper.cpp` → 12 ✓；`--file src/app/workbench/mission_run_authority.cpp` → 4 ✓；`--file src/app/dialogs/atmospheric_dialog.cpp` → 2 ✓

### 资源监控
- 监控循环已启动（每 60s load + RSS → /tmp/tbd-resources.log）；构建期间未触发降级阈值（RSS 阈值 ≈43GB、load 阈值 24；实测峰值 RSS ~7GB / load ~9）

### 闭包构建（R1 范围前置，兼干跑基线载体）
- `ninja -j2 -C .build/linux-dev <dialog 族 23 目标>` → 进行中，完成后回填 exit code 与干跑数字

## 轮次表

| 轮 | 分组 | 改动目标 | 计数前→后 | 构建 exit | 测试前 | 测试后 | commit |
| --- | --- | --- | --- | --- | --- | --- | --- |
| R1 | `test_fixture_dialog`（7 源；23 helper 调用 + 1 仿写 `test_parity_state_mirror_r4`） | 24 个对话框族目标 | 编译 1193→1027；`rs_scan_pool` 66→42；hits 174→174（其余为直接站点簇，后续轮处理） | 初版 AUTOMOC ON 失败（4 处 moc 双定义，见 D-006）→ `qt6_wrap_cpp` 逐头 moc 重建 **exit 0**（61 步） | 24/24 rc=0 | 24/24 rc=0，用例集差集 0 | （本节下方） |
| R2 | `test_fixture_outputs_framework`（5 源）+ `test_fixture_digest_crypto`（2 源） | 13 个 outputs/crypto 族目标 | hits 174→168；1027→986 | stash 前建（9848 步 exit 0）→ pop 后建 **exit 0** | 13/13 rc=0 | 13/13 rc=0，用例集差集 0 | ✓ |
| R2b | `test_fixture_run_history`（4 源） | 3 个 run-history 目标 | hits 168→164；986→974 | 链接面迭代 3 轮（+Qt6::Widgets、+qgis_core、+TaskCenter 全栈）后 **exit 0** | 3/3 rc=0 | 3/3 rc=0，用例集差集 0 | ✓ |
| R3 | `test_fixture_workbench_shell`（21 源 + 10 moc 头）+ `test_fixture_agent_tools`（4 源） | 48 个消费者（36 直链 + 4 gate-helper + 3 mission-helper + 3 d15 foreach + r33_paging + recipe→agent 夹具） | hits 164→139；974→769 | 前建 47/48 可跑；后建修复链：+Qt6::Xml（workbench/agent 夹具）、help_gui 档序（D-019）→ **exit 0** | 47/48 rc=0（`test_mission_runtime_parity` rc=42 = 基线红：5/6 过，source-pin 断言 `pi/exp-rs-spatial.ts` 工具清单——前后一致，归属 master 既有） | 46/48 rc=0，2 基线红前后一致；用例集差集 0（48/48） | （本节下方） |
| R4 | `test_fixture_app_shell`（22 独占源 + 23 moc 输入；dialog-7 保持归属 test_fixture_dialog——D-022 成员互斥） | 112 个消费者（121 候选 − 暂缓 stress − 7 幻影 − 2 基线坏构建豁免） | hits 139→111；769→447 | 后相修复链（每步实测）：configure moc 路径冲突（D-022 去重）→ qt6_wrap_cpp 目标顺序 → 老式 moc include 解析（D-023）→ 双夹具依赖序（D-019 扩充）→ **112 目标中 110 构建成功** | 前态（=master 配方）：**51/112 构建失败**（基线坏构建，master 既有 AUTOMOC/链接缺陷）、2 基线红运行（surface_snapshot_gen rc=2、batch_processing_dialog rc=42）、59 rc=0 | **108/112 rc=0**（含 50 个前态构建失败目标被夹具库修复转绿）；4 个非零中 2×基线红运行（前后同码）、2×基线坏构建（前后同为失败，错误细节见下）；有效对比的 60 目标用例集差集 0 | （本节下方） |
| R5 | `test_fixture_workflow_narrow`（14 源 + moc pipeline_run_coordinator）+ `test_fixture_workflow_canvas`（5 源 + 4 moc） | 21 个 workflow 族消费者（/tmp/tbd-r5-consumers.txt） | hits 111→94；447→372 | 前建 exit 0；后建 exit 0（/tmp/tbd-r5-summary.txt） | 21 目标：20 rc=0 + `test_canonical_digest_parity` rc=127（基线红：master 配方下该二进制本就链接失败） | 21 目标：20 rc=0 + 同一目标 rc=127（前后同码）；用例集差集 0 | ✓ |
| R6 | `test_fixture_experiment_studio`（3 源 + 2 moc；链接面 +qgis_core/+qgis_gui/+sicnu_experiment_studio_live）+ `test_fixture_display_stretch`（5 源）；python_host 夹具撤回（D-024） | 8 个消费者（experiment_studio 5：dock / r28_t04_teardown / r29_t04 ×2 / r30_t07；display 3：display_stretch / histogram_stretch_widget / r26_workbench_roi_histogram） | hits 94→87；372→267 | 前建（R5 态）exit 0；后建迭代 3 次（qgsdockwidget.h → +qgis_gui；`live::*` 未定义 → +sicnu_experiment_studio_live；CMake generate 重复 moc 尾巴 → 清理）→ **exit 0，0 FAILED**（/tmp/tbd-build-r6e.log），`ninja -n` 无待办 | 8/8 rc=0（/tmp/tbd-run-*-r6before.txt） | 8/8 rc=0，用例集差集 0；experiment_studio 4 目标二进制 mtime 10:31、display 4 目标 04:26（输入未变、ninja 判定最新） | ✓ |
| R7 | `test_fixture_gdal_dataset_wrapper`（1 源；复刻 w4-44 的 `-ffunction-sections -fdata-sections` 编译面）+ `test_fixture_fault_registry`（1 源）+ `test_fixture_atomic_fs`（1 源）+ `test_fixture_algorithm_descriptor`（1 源）+ `test_fixture_app_pipeline`（6 源 + 4 moc）；d17 变量清单 `${D17_ENGINE_SOURCES}`/`${D17_CANVAS_SOURCES}`/`${SICNU_FAULT_REGISTRY_SOURCE}` 删除（成员已在 workflow_narrow / app_pipeline / fault_registry）；三目标 app_shell 覆盖恢复（D-027） | 30 个目标（/tmp/tbd-r7-consumers.txt）：gdal 12（含 w4_44 helper 体、m2 stress）、fault_registry 8、atomic_fs 4、algorithm_descriptor 2、d17 9（8 个去变量 + dag_analysis 补链）、app_pipeline 3；另 stress / batch_a / temporal_pages 恢复 app_shell 链接 | hits 87→75；267→211（真实非暂缓 66 / 172） | 前建（HEAD）exit 1：**test_m2_dialog_stress 链接失败**（R4 回归，D-027）其余 27 目标成功；后建迭代 2 次（w4_44 `shouldFail` 未定义 → 夹具 TU 复刻 section-GC 编译面）→ **exit 0，0 FAILED**（/tmp/tbd-build-r7-after2.log） | 27 目标：25 rc=0 + test_edit_roi_semantics rc=42（基线红）+ stress rc=127（HEAD 链接失败）；batch_a / temporal_pages HEAD 链接失败（/tmp/tbd-audit-6.log） | 30/30 构建成功：27 目标 rc 前后逐一相同、用例集差集 0；batch_a / temporal_pages 转绿 rc=0；stress rc=42 = **master 配方实测基线红**（stash → origin/master 配方构建 → rc=42，5 用例 4 过 1 败 `minimumWidth() >= 500`；R7 态同码、用例集一致，/tmp/tbd-stress-master-summary.txt） | ✓ |
| R8 | `test_fixture_dialog_forms`（35 源 + 34 moc：算法对话框形态 / 分类与地理配准对话框 / CRS 预设 / 异步 runner）；`test_fixture_app_shell` 声明对 `test_fixture_dialog` 的依赖（D-028） | 25 个消费者（/tmp/tbd-r8-consumers.txt）：m2 stress / batch_a / batch_b + 各对话框自有测试 + help / stac / async runner / classification 消费者 | hits 75→40；211→123（真实非暂缓 31 / 84） | 前建 exit 0（52 步）；后建迭代 3 次（19 处 `undefined reference`：dialog_forms 成员引用 app_shell / dialog 符号 → 夹具链接两档；batch_a 末尾 `app_shell` 成员引用 `RsScanPool` → app_shell 声明 dialog 依赖，发射尾部变为 `dialog_forms > app_shell > dialog`）→ **exit 0，0 FAILED**（/tmp/tbd-build-r8-after3.log） | 25 目标：23 rc=0 + batch_processing_dialog rc=42（基线红）+ stress rc=42（master 配方实测基线红） | 25/25 rc 前后逐一相同，用例集差集 0 | ✓ |
| R9 | `test_fixture_editing`（10 源 + 7 moc：会话/吸附/ROI 语义/标注/索引/有效性/持久化/采样笔刷与擦除）+ `test_fixture_teaching`（5 源 + 3 moc）+ `test_fixture_app_shell` 扩容（+16 源 + 16 moc：shell/面板/布局/地图工具/小部件簇）+ 单源夹具 `test_fixture_layer_tree_menu` / `test_fixture_mapspec` / `test_fixture_cli_history`；`test_fixture_display_stretch` 补收 `test_m2_batch_a_dialogs`；新辅助函数 `sicnu_test_fixture_moc`（D-029，11 处调用点） | 61 个目标（/tmp/tbd-r9b-consumers.txt）：R9 原集 54 + teaching 3（顶层输出目录目标）+ `benchmark_quality7` / `test_run_record_export` / `cli_history_export_fixture` / `test_m2_batch_a_dialogs`；另 `test_app_swarm_w4_18`（原经 `target_sources` 直接编译 6 个 editing 源）、`test_perf_observatory`（原经 `target_sources` 直接编译 workspace_browser_panel）改链夹具 | hits 40→7；123→31（唯一被直接编译源 120→81） | 前态（HEAD=R8）54 目标 exit 0；另 6 个新增入范围目标以 stash 取 HEAD 态基线（exit 0）。后态迭代 4 次（见明细）→ **exit 0，0 FAILED**，`ninja -n` 无待办（/tmp/tbd-build-r9b-after.log） | 54 目标：53 rc=0 + `test_edit_roi_semantics` rc=42（基线红）；6 个：smoke 0（43 用例）/ authority_r4 0（17）/ guided_lab_workspace_r8 0（3）/ benchmark_quality7 0 / run_record_export 0（23）/ cli_history_export_fixture rc=2（无参用法错误） | 61/61 rc 前后逐一相同、用例集差集 0；benchmark_quality7 自 worktree 根运行 rc=0、输出同为 `wrote benchmarks/quality7.json (9 measurements)`（运行后 `git checkout -- benchmarks/quality7.json` 还原） | ✓ |

### R4 基线坏构建清单（51 个，master 既有、前后同为失败或不适用；夹具库修复 49 个）

`test_adversarial_m5`（RsScanPool vtable 未定义）、`test_interactive_session_contract`（GuiJobHandle staticMetaObject 未定义）、mcp 家族（surface_mcp_host、surface_snapshot_gen、test_capability_surface_parity、test_mcp_prompts* 等，McpServer 符号）、classification 家族（test_classification_task_center/window/e2e、test_classify_workflow_controller、test_r26_workbench_classification_ux、test_obia_* 等）、widget/对话框家族（test_scan_pool、test_crs_selector、test_histogram_*、test_roi_*、test_r27_t04_* ×7、test_labspec、test_guided_*、test_batch_processing_dialog、test_preferences_dialog、test_product_import_dialog、test_stac_client、test_view_link、test_visual_analytics、test_workbench_enum_provider、test_workflow_* 等）。证据：`/tmp/tbd-build-r4-before.log`（51 处 FAILED，R3 态 = master 配方）；修复证据：`/tmp/tbd-build-r4-after3.log`（仅 2 处 FAILED 残留）。

### R4 残留 2 个构建失败（基线坏构建，前后同态）

- `test_obia_main_window`：before = `gui_job_adapter.cpp` 的 `vtable for GuiJobHandle` 未定义（master 配方自身 AUTOMOC 缺陷）；after = `libqgis_app_classify.a` 内 `qgsclassificationmainwindow.o` 引用 GuiJobHandle/RsScanPool 符号、档序在夹具之前（同一失败类，源为该目标 master 配方从未正确链接）
- `surface_mcp_host`：前后均为 `McpServer::McpServer/start/dtor` 未定义（其 master 配方引用 McpServer 但从未成功链接）
- 两者 per-target rc 前后一致（127==127，gate 5 满足）；PR_BODY 基线红表收录

### R4 假绿事故与教训（DECISIONS D-022/D-023）

transformer v1 归因错串 → git revert 重做；configure 级 moc 路径冲突（双夹具重复 moc 同一头）导致 3 轮"构建"实际跑在陈旧二进制上（rc 全等是假证据）——**教训：任何前后对比前必须先确认本轮构建真实成功（FAILED 计数 + 目标 mtime）**。

### R3 证据明细

- 前态：`git stash` → `ninja -j2 <48 目标>` exit 0 → 逐目标 `--list-tests` + 直跑（/tmp/tbd-r3-summary.txt：47/48 rc=0）
- 后态迭代：① mission_runtime_store.h 需 QDomDocument → 夹具 +Qt6::Xml；② agent 夹具同链 +Qt6::Xml；③ `test_help_coverage`/`test_ux_guidance_corpus` 链接失败（help_gui.a 档序，D-019）→ 夹具链接移至行尾 → 逐目标复验 rc=0
- 审计 R-02 后修复复验：run_history 夹具 +src/app 包含 → 3 目标重建 exit 0、3/3 rc=0、差集 0
- nm 抽查（gate 5 第 2 批）：`test_workbench_host` 内 `sicnu::app::WorkbenchHost` vtable 单一定义（夹具档拉取）；`test_mission_runtime_persistence` 内 `SelectionContext` 符号来自夹具档（略详 EVIDENCE 附录）
- 债务脚本（R3 后）：`python3 -I scripts/dev/test_build_debt.py` → `215 unique / 769 compilations / 139 hits`
- 基线红归属：`test_mission_runtime_parity` 的 1 条失败断言为 master 既有的 source-pin（`fileContains("pi/exp-rs-spatial.ts", "meta,spatial,...")`），夹具库前后结果一致，不计入本 track

### R1 证据明细

- 夹具库前运行：`QT_QPA_PLATFORM=offscreen timeout 900 ./tests/<t>` ×24 → 全部 rc=0（/tmp/tbd-run-before-summary.txt，每个 1–5s）
- 夹具库前用例普查：`./tests/<t> --list-tests` ×24 → 24 份清单（/tmp/tbd-cases-<t>-before.txt）
- 重建：`/usr/bin/ninja -j2 <24 目标>` → R1b exit 0（/tmp/tbd-build-r1b.log，61 步，0 FAILED）
- 夹具库后运行：同命令 ×24 → 全部 rc=0（/tmp/tbd-run-after-summary.txt）
- 用例集合比对：24 组 before/after diff 全空（`grep -c CASE-DIFF` → 0）
- 干跑复测：`touch src/app/widgets/rs_scan_pool.cpp && ninja -n <族目标>` → **94 步 → 26 步**（1 对象 + 1 ar + 24 链接；基线为 23×4 步 + 2 噪声）
- nm 抽查（gate 5）：`nm --defined-only tests/libtest_fixture_dialog.a | grep -c _ZN5sicnu3app10RsScanPoolC1Ev` → **1**（夹具内恰一次定义）；`nm -C tests/test_data_doctor_dialog | grep "T sicnu::app::RsScanPool::RsScanPool"` → 单一定义（来自夹具档拉取）
- 债务脚本：`python3 -I scripts/dev/test_build_debt.py` → `250 (1027 target compilations)`、hits 174、`rs_scan_pool.cpp 42`

### R6 证据明细（含两次事故）

- python 簇：夹具建成后在 `SICNU_EMBED_PYTHON=OFF` 的 linux-dev 上编译失败（`Python.h` 缺失）；6 个消费者经 `ninja -t targets all` 交叉核对均为幻影。编译探针（`/tmp/tbd-probe.sh`：取 ninja 真实编译命令，追加 `-DSICNU_EMBED_PYTHON=1 -I/usr/include/python3.14`）：sicnu_app_interface / plugin_host / sicnu_python_api / sicnu_python_runner **rc=0**，qgis_python **rc=1**（`Qt::ConvertInvalidToNull` 不存在，master 既有）→ 整簇撤回（D-024）。
- 撤回脚本一次误删：`rfind('\n\n')` 起点落在 workflow_canvas 块的 `target_include_directories`，连带删除其尾部 → 从 HEAD 同段恢复；随后 CMake generate 报 `moc_pipeline_canvas_widget.cpp_parameters` 多命令生成 → 审计发现 display_stretch 块后残留一段重复的 workflow_canvas moc 尾巴 → 删除后 generate 通过。重复审计：`add_library(test_fixture_*)` 11 个、`qt6_wrap_cpp(TEST_FIXTURE_*)` 7 个，均无重复。
- 排版：变换器在消费者块内留下 128 个仅含空白的行 → 全部删除；对**仅新增行**恢复语句分隔空行（夹具块内 `)` 后、插入链接块前后），master 既有排版零触碰。
- 暂缓目标复核（`/tmp/tbd-deferred-audit.py`）：BASELINE §2 名单中 master 上存在的 21 个目标（含 batch_a / batch_b）调用块 + 后续链接语句与 master 归一化逐字一致。

### R7 证据明细

- 前态（HEAD = R6）构建 30 目标：`BEFORE_BUILD=1`，仅 `test_m2_dialog_stress` 链接失败（`AsyncRunnerBase::qt_metacast/qt_metacall/staticMetaObject` 未定义）。扩展审计（/tmp/tbd-audit-6.log）发现 `test_m2_batch_a_dialogs`（`BandRoleCombo::*` / `HistogramWidget::*`）与 `test_r22_workbench_temporal_pages`（`vtable for TemporalAnalysisDialog`）同为链接失败 → D-027。
- 注释感知审计（`/tmp/tbd-cmake-scan.py`）：master 解析器 vs HEAD 解析器，"丢了直接源的目标必须链接含该源的夹具" → 真实未覆盖 = 上述 3 个（其余 5 个为 foreach/EXTRA_LIBS 形态误报，均已构建通过）；6 个现暂缓目标的调用块与 master 逐字一致。
- 后态迭代 ①：`test_processing_swarm_w4_44` 链接失败 `sicnu::runtime::observability::fault::shouldFail` 未定义——w4-44 lane 按设计以 `-ffunction-sections + --gc-sections` 丢弃未引用兄弟函数（helper 注释原文），HEAD 上 `closeWithError`（含 SICNU_FAULT_POINT）被 GC；夹具 TU 整段 .text 保留它。nm 证实 HEAD 对象 155 个 .text 节 vs 夹具 107。修复：夹具 TU 复刻 `-ffunction-sections -fdata-sections`（`if(UNIX AND NOT APPLE)`），其余 11 个 gdal 消费者经 sicnu_runtime.so 解析该符号、语义不变。
- 后态 ②：`AFTER_BUILD=0`、0 FAILED；30 目标 `--list-tests` 用例集与运行 rc 逐一比对（/tmp/tbd-r7-after-summary2.txt）。
- stress 基线实证：`git stash` R7 改动 → `git checkout origin/master -- tests/CMakeLists.txt` → 构建 stress（exit 0）→ 运行 rc=42 → 恢复 → 重建 R7 态（exit 0）→ rc=42，用例集差集空。
- 债务脚本（R7 后）：`75 unique hits / 211 target compilations`（含幻影；真实非暂缓 66 / 172）。
- `rs_pipeline_runner.cpp` 不收敛（D-026）。

### R8 证据明细

- 消费者集由解析器（R7 后快照）对 35 个成员的归属取并集：25 个真实目标（含 m2 三目标）；m2 块中保留的 5 个 display 源与 2 个 rs_accuracy 对话框为单消费者源（D-010 不动）。
- 后态 ①：19 处链接失败，未定义符号全部来自 dialog（SicnuUi::* / SicnuDialogHelp / RasterLayerCombo / RsScanPool / GuiJobHandle）与 app_shell（BandRoleCombo / HistogramWidget / StacClient / AsyncRunnerBase / ComparisonDialog / CrsSelector）——dialog_forms 成员引用这两档的符号，而两档在链接行上位于其前（单遍扫描）。修复：dialog_forms 夹具链接 `test_fixture_app_shell` + `test_fixture_dialog`。
- 后态 ②：仅剩 batch_a：`app_shell.a(histogram_widget.cpp.o)` 引用 `RsScanPool::instance`。`ninja -t commands` 显示 CMake 发射的尾部恒为 `dialog_forms > dialog > app_shell`（与夹具链接列表顺序无关）→ 最后的 app_shell 成员找不到已扫过的 dialog 档。修复（D-028）：`test_fixture_app_shell` 自身链接 `test_fixture_dialog`（其成员本就引用 dialog-7 符号，D-022 事实），尾部变为 `dialog_forms > app_shell > dialog`。
- 后态 ③：`AFTER_BUILD=0`、0 FAILED；25 目标 `--list-tests` 与运行 rc 逐一比对（/tmp/tbd-r8-after-summary.txt）。
- 债务脚本（R8 后）：`40 hits / 123 target compilations`（含幻影；真实非暂缓 31 / 84）。

### R9 证据明细（含 MOC_SKIP 根因与真实目标口径修正）

- 真实目标口径修正（D-030）：`ninja -t targets all | grep ": CXX_EXECUTABLE_LINKER"` 枚举全部 1,721 个可执行文件（tests/ 1,475、构建目录顶层 245、其它 1），此前只取 `tests/test_*` 漏掉 `RUNTIME_OUTPUT_DIRECTORY=${CMAKE_BINARY_DIR}` 的 234 个目标与 `benchmark_quality7` / `cli_history_export_fixture`。修正口径后的审计（/tmp/tbd-audit2.py）：丢源未覆盖 = 0（7 个为 foreach / helper 体 / EXTRA_LIBS 形态误报，链接行实证均含正确夹具）；夹具成员仍被直接编译 → 逐一清零。
- 后态 ①（R9 初稿）：5 FAILED——editing 夹具 `rs_roi_semantics.cpp` 缺 `qgis_analysis` 包含面、`moc_rs_sample_brush_tool.cpp` 类型不完整；`test_app_swarm_w4_18` / `test_r22_workbench_view_tree` / `test_r30_t06_group_zoom` 链接失败。
- 根因 A（D-029）：`qt6_wrap_cpp(TARGET)` 对输入设 `SKIP_AUTOMOC ON`（目录作用域）。`AutogenInfo.json` 实证：w4_18 的 `MOC_SKIP` 含 6 个 editing 头与对应 moc，`mocs_compilation.cpp` 为空。最小探针 /tmp/mocskip-probe：变体 A（wrap_cpp）另一目标失去自带 moc 并链接失败；变体 C（wrap_cpp 后复位 OFF）恢复自带 moc、构建 exit 0、无 multiple definition。处置：`sicnu_test_fixture_moc()` 包裹并复位，11 处调用点改名。
- 根因 B（D-032）：`layer_tree_menu.cpp` 引用 workbench_shell 档的 `CommandRegistry::*`，档序 `workbench_shell > app_shell > dialog` → 独立单源夹具，发射序实测 `layer_tree_menu > app_shell > dialog > workbench_shell`。
- 后态 ②：2 FAILED——`test_edit_sample_tools` 捆绑 moc TU 类型不完整（D-031：erase tool 并入夹具，两 moc TU 设 `-include rs_edit_session.h`）；`benchmark_quality7` 夹具链接被变换器插进 jsoncpp 的 `else()` 分支 → 移至 `endif()` 之后。
- 后态 ③：CMake configure 错误（辅助函数定义晚于首次调用）→ 上移。后态 ④：**exit 0、0 FAILED**；`ninja -n <61 目标 + 7 夹具>` → `no work to do`；逐目标 `--list-tests` 与 rc 比对（/tmp/tbd-r9b-after-summary.txt）。
- HEAD 态基线（stash 本轮改动 → 构建 6 个新增入范围目标 → 运行 → pop）：`/tmp/tbd-r9b-before-summary.txt`。
- 债务脚本（R9 后）：`7 hits / 31 target compilations / 81 unique`；7 个剩余全部属嵌入 Python lane（D-024/D-026/D-033）。`src/cli/rs_pipeline_runner.cpp` 含 4 处 `SICNU_EMBED_PYTHON` 条件编译（其头 1 处）——D-026 的"行为随 lane 私有宏分叉"据此坐实。
- 本轮 commit 前 `git status --porcelain`：见下方粘贴。

## 挂起噪声说明

干净树上有恒定 3 步挂起（`libsicnu_contracts.a` → `libsicnu_agent.so` → `test_parity_state_mirror_r4` 链接）——出现在所有干跑测量两侧，非本 track 改动引入；已从对比中双侧扣除叙述。

## OUT_OF_SCOPE（发现即记，不在本 track 处理）

- （待记录）
