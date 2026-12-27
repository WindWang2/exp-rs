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
| R3 | `test_fixture_workbench_shell`（21 源 + 10 moc 头）+ `test_fixture_agent_tools`（4 源） | 48 个消费者（36 直链 + 4 gate-helper + 3 mission-helper + 3 d15 foreach + r33_paging + recipe→agent 夹具） | hits 164→139；974→769 | 前建 47/48 可跑；后建修复链：+Qt6::Xml（workbench/agent 夹具）、help_gui 档序（D-019）→ **exit 0** | 47/48 rc=0（`test_mission_runtime_parity` rc=42 = 基线红：5/6 过，source-pin 断言 `pi/exp-rs-spatial.ts` 工具清单——前后一致，归属 master 既有） | 46/48 rc=0：1 个基线红（`test_mission_runtime_parity` rc=42，前后一致）+ **1 个回归**（`test_mission_surface_parity` 前态 rc=0 → 后态 rc=42；R3 当时误记为基线红，R10 查明并修复，D-034，复验 rc=0 = 73 断言 / 8 用例）；用例集差集 0（48/48） | （本节下方） |
| R4 | `test_fixture_app_shell`（22 独占源 + 23 moc 输入；dialog-7 保持归属 test_fixture_dialog——D-022 成员互斥） | 112 个消费者（/tmp/tbd-r4-consumers.txt，112 行；另有 7 个幻影目标不计，/tmp/tbd-r4-phantoms.txt） | hits 139→111；769→447 | 后相修复链（每步实测）：configure moc 路径冲突（D-022 去重）→ qt6_wrap_cpp 目标顺序 → 老式 moc include 解析（D-023）→ 双夹具依赖序（D-019 扩充）→ **112 目标中 110 构建成功** | 前态（=master 配方；/tmp/tbd-run-<t>-r4before.txt 机械重算）：**51/112 构建失败**（基线坏构建，master 既有 AUTOMOC/链接缺陷；精确名单见下节）、另 2 个无二进制（`test_georef_session_adapters`、`test_m2_batch_a_dialogs`）、56 个通过、`surface_mcp_host` 可运行、2 基线红运行（surface_snapshot_gen rc=2、batch_processing_dialog 5/7） | **106/112 通过**（/tmp/tbd-run-<t>-r4after.txt 机械重算：前态无二进制 → 后态通过 50 个，其中 49 个属 51 名单，`test_histogram_widget` 留待后续轮修复）；2 个基线红运行（前后同码）；4 个无二进制——`test_obia_main_window`（基线坏）、`test_histogram_widget`、`test_georef_session_adapters`（前态亦无）、`surface_mcp_host`（**R4 引入的回归**：前态可运行。〔更正〕本格原记"108/112 rc=0 … 2×基线坏构建前后同为失败"，把回归记成了基线，见 D-037）；有效对比的 60 目标用例集差集 0 | （本节下方） |
| R5 | `test_fixture_workflow_narrow`（14 源 + moc pipeline_run_coordinator）+ `test_fixture_workflow_canvas`（5 源 + 4 moc） | 21 个 workflow 族消费者（/tmp/tbd-r5-consumers.txt） | hits 111→94；447→372 | 前建 exit 0；后建 exit 0（/tmp/tbd-r5-summary.txt） | 21 目标：20 rc=0 + `test_canonical_digest_parity` rc=127（基线红：master 配方下该二进制本就链接失败） | 21 目标：20 rc=0 + 同一目标 rc=127（前后同码）；用例集差集 0 | ✓ |
| R6 | `test_fixture_experiment_studio`（3 源 + 2 moc；链接面 +qgis_core/+qgis_gui/+sicnu_experiment_studio_live）+ `test_fixture_display_stretch`（5 源）；python_host 夹具撤回（D-024） | 8 个消费者（experiment_studio 5：dock / r28_t04_teardown / r29_t04 ×2 / r30_t07；display 3：display_stretch / histogram_stretch_widget / r26_workbench_roi_histogram） | hits 94→87；372→267 | 前建（R5 态）exit 0；后建迭代 3 次（qgsdockwidget.h → +qgis_gui；`live::*` 未定义 → +sicnu_experiment_studio_live；CMake generate 重复 moc 尾巴 → 清理）→ **exit 0，0 FAILED**（/tmp/tbd-build-r6e.log），`ninja -n` 无待办 | 8/8 rc=0（/tmp/tbd-run-*-r6before.txt） | 8/8 rc=0，用例集差集 0；experiment_studio 4 目标二进制 mtime 10:31、display 4 目标 04:26（输入未变、ninja 判定最新） | ✓ |
| R7 | `test_fixture_gdal_dataset_wrapper`（1 源；复刻 w4-44 的 `-ffunction-sections -fdata-sections` 编译面）+ `test_fixture_fault_registry`（1 源）+ `test_fixture_atomic_fs`（1 源）+ `test_fixture_algorithm_descriptor`（1 源）+ `test_fixture_app_pipeline`（6 源 + 4 moc）；d17 变量清单 `${D17_ENGINE_SOURCES}`/`${D17_CANVAS_SOURCES}`/`${SICNU_FAULT_REGISTRY_SOURCE}` 删除（成员已在 workflow_narrow / app_pipeline / fault_registry）；三目标 app_shell 覆盖恢复（D-027） | 30 个目标（/tmp/tbd-r7-consumers.txt）：gdal 12（含 w4_44 helper 体、m2 stress）、fault_registry 8、atomic_fs 4、algorithm_descriptor 2、d17 9（8 个去变量 + dag_analysis 补链）、app_pipeline 3；另 stress / batch_a / temporal_pages 恢复 app_shell 链接 | hits 87→75；267→211（真实非暂缓 66 / 172） | 前建（HEAD）exit 1：**test_m2_dialog_stress 链接失败**（R4 回归，D-027）其余 27 目标成功；后建迭代 2 次（w4_44 `shouldFail` 未定义 → 夹具 TU 复刻 section-GC 编译面）→ **exit 0，0 FAILED**（/tmp/tbd-build-r7-after2.log） | 27 目标：25 rc=0 + test_edit_roi_semantics rc=42（基线红）+ stress rc=127（HEAD 链接失败）；batch_a / temporal_pages HEAD 链接失败（/tmp/tbd-audit-6.log） | 30/30 构建成功：27 目标 rc 前后逐一相同、用例集差集 0；batch_a / temporal_pages 转绿 rc=0；stress rc=42 = **master 配方实测基线红**（stash → origin/master 配方构建 → rc=42，5 用例 4 过 1 败 `minimumWidth() >= 500`；R7 态同码、用例集一致，/tmp/tbd-stress-master-summary.txt） | ✓ |
| R8 | `test_fixture_dialog_forms`（35 源 + 34 moc：算法对话框形态 / 分类与地理配准对话框 / CRS 预设 / 异步 runner）；`test_fixture_app_shell` 声明对 `test_fixture_dialog` 的依赖（D-028） | 25 个消费者（/tmp/tbd-r8-consumers.txt）：m2 stress / batch_a / batch_b + 各对话框自有测试 + help / stac / async runner / classification 消费者 | hits 75→40；211→123（真实非暂缓 31 / 84） | 前建 exit 0（52 步）；后建迭代 3 次（19 处 `undefined reference`：dialog_forms 成员引用 app_shell / dialog 符号 → 夹具链接两档；batch_a 末尾 `app_shell` 成员引用 `RsScanPool` → app_shell 声明 dialog 依赖，发射尾部变为 `dialog_forms > app_shell > dialog`）→ **exit 0，0 FAILED**（/tmp/tbd-build-r8-after3.log） | 25 目标：23 rc=0 + batch_processing_dialog rc=42（基线红）+ stress rc=42（master 配方实测基线红） | 25/25 rc 前后逐一相同，用例集差集 0 | ✓ |
| R9 | `test_fixture_editing`（10 源 + 7 moc：会话/吸附/ROI 语义/标注/索引/有效性/持久化/采样笔刷与擦除）+ `test_fixture_teaching`（5 源 + 3 moc）+ `test_fixture_app_shell` 扩容（+16 源 + 16 moc：shell/面板/布局/地图工具/小部件簇）+ 单源夹具 `test_fixture_layer_tree_menu` / `test_fixture_mapspec` / `test_fixture_cli_history`；`test_fixture_display_stretch` 补收 `test_m2_batch_a_dialogs`；新辅助函数 `sicnu_test_fixture_moc`（D-029，11 处调用点） | 61 个目标（/tmp/tbd-r9b-consumers.txt）：R9 原集 54 + teaching 3（顶层输出目录目标）+ `benchmark_quality7` / `test_run_record_export` / `cli_history_export_fixture` / `test_m2_batch_a_dialogs`；另 `test_app_swarm_w4_18`（原经 `target_sources` 直接编译 6 个 editing 源）、`test_perf_observatory`（原经 `target_sources` 直接编译 workspace_browser_panel）改链夹具 | hits 40→7；123→31（唯一被直接编译源 120→81） | 前态（HEAD=R8）54 目标 exit 0；另 6 个新增入范围目标以 stash 取 HEAD 态基线（exit 0）。后态迭代 4 次（见明细）→ **exit 0，0 FAILED**，`ninja -n` 无待办（/tmp/tbd-build-r9b-after.log） | 54 目标：53 rc=0 + `test_edit_roi_semantics` rc=42（基线红）；6 个：smoke 0（43 用例）/ authority_r4 0（17）/ guided_lab_workspace_r8 0（3）/ benchmark_quality7 0 / run_record_export 0（23）/ cli_history_export_fixture rc=2（无参用法错误） | 61/61 rc 前后逐一相同、用例集差集 0；benchmark_quality7 自 worktree 根运行 rc=0、输出同为 `wrote benchmarks/quality7.json (9 measurements)`（运行后 `git checkout -- benchmarks/quality7.json` 还原） | ✓ |

### R4 基线坏构建清单（51 个，master 既有；夹具库修复 50 个）

证据：`/tmp/tbd-build-r4-before.log`（51 处 FAILED，R3 态 = master 配方；名单 = `grep '^FAILED' … | awk '{print $3}'`，/tmp/tbd-r4-before-failed.txt）：`test_app_swarm_w4_16`、`test_asset_catalog_index`、`test_asset_preview_service`、`test_catalog_pagination`、`test_classification_e2e`、`test_classification_task_center`、`test_classification_window`、`test_classify_workflow_controller`、`test_class_table_widget`、`test_comparison_widget`、`test_data_manager_panel`、`test_final_challenger_2_empirical`、`test_global_help_tips`、`test_grid_compat_dialog_utils`、`test_guided_workflow_widget`、`test_gui_job_adapter`、`test_histogram_stretch_widget`、`test_histogram_widget`、`test_m3_adversarial_challenge`、`test_m3_stress`、`test_obia_integration`、`test_obia_main_window`、`test_r26_workbench_classification_ux`、`test_r26_workbench_guided`、`test_r26_workbench_roi_histogram`、`test_r27_t04_async_bench`、`test_r27_t04_classification_orphan`、`test_r27_t04_cross_section_async`、`test_r27_t04_export_atomic`、`test_r27_t04_magicwand_async`、`test_r27_t04_recompute_async`、`test_r27_t04_stac_pagination`、`test_r28_t04_workflow_panel_consistency`、`test_r31_t03_desktop_delivery`、`test_r33_t06_preview_identity`、`test_raster_layer_combo`、`test_roi_statistics_teardown_r4`、`test_roi_statistics_widget`、`test_roi_tool_magicwand`、`test_roi_tool_polygon`、`test_scan_pool`、`test_schema_form_4`、`test_schema_form_builder_v2`、`test_spectral_curve`、`test_subsystem_stability`、`test_swarm_fix_app`、`test_view_link`、`test_visual_analytics`、`test_workbench_enum_provider`、`test_workflow_pipeline_ui`、`test_workflow_session_controller`（典型症状：`vtable for RsScanPool` / `GuiJobHandle` staticMetaObject 等 AUTOMOC 缺陷）。**〔更正〕本条初版曾把 mcp 家族（含 `surface_mcp_host`、`surface_snapshot_gen`）写进这份名单——不在其中；那是 R4 后态的失败，见下。〕** 修复证据：`/tmp/tbd-build-r4-after3.log`（2 处 FAILED 残留：`test_obia_main_window` 属本名单；`surface_mcp_host` 不属本名单，是 R4 引入的回归，见下）。终态复核：51 个中 50 个通过（/tmp/tbd-run-<t>-final.txt 的 Catch2 汇总），`test_obia_main_window` 仍无二进制。

### R4 残留 2 个构建失败（1 个基线坏构建 + 1 个 R4 引入的回归）

- `test_obia_main_window`：before = `gui_job_adapter.cpp` 的 `vtable for GuiJobHandle` 未定义（master 配方自身 AUTOMOC 缺陷，/tmp/tbd-build-r4-before.log:10177）；after = `libqgis_app_classify.a` 内 `qgsclassificationmainwindow.o` 引用 GuiJobHandle/RsScanPool 符号、档序在夹具之前（同一失败类，源为该目标 master 配方从未正确链接）
- `surface_mcp_host`：**〔更正〕不是基线坏构建。** before = 链接成功（/tmp/tbd-build-r4-before.log:9906 `[126/208] Linking CXX executable tests/surface_mcp_host`，51 处 FAILED 中无此目标）；after = `McpServer::McpServer/start/dtor` 未定义——R4 把夹具链接放进了 `if(TARGET jsoncpp)`（本机无该目标），根因与修复见 D-037。本条初版写作"前后均为…未定义（master 配方从未成功链接）"是未核对前态日志的误记；该误记随后进入 R10 的"同红 6"与 PR_BODY 基线红表，一并更正。
- gate 5 的 per-target rc 比对当时据此把 `surface_mcp_host` 记为"前后一致（127==127）"，不成立；修复后它构建并运行 rc=0（见 R10「本地门禁」一节）。

### R4 假绿事故与教训（DECISIONS D-022/D-023）

transformer v1 归因错串 → git revert 重做；configure 级 moc 路径冲突（双夹具重复 moc 同一头）导致 3 轮"构建"实际跑在陈旧二进制上（rc 全等是假证据）——**教训：任何前后对比前必须先确认本轮构建真实成功（FAILED 计数 + 目标 mtime）**。

### R3 证据明细

- 前态：`git stash` → `ninja -j2 <48 目标>` exit 0 → 逐目标 `--list-tests` + 直跑（/tmp/tbd-r3-summary.txt：47/48 rc=0）
- 后态迭代：① mission_runtime_store.h 需 QDomDocument → 夹具 +Qt6::Xml；② agent 夹具同链 +Qt6::Xml；③ `test_help_coverage`/`test_ux_guidance_corpus` 链接失败（help_gui.a 档序，D-019）→ 夹具链接移至行尾 → 逐目标复验 rc=0
- 审计 R-02 后修复复验：run_history 夹具 +src/app 包含 → 3 目标重建 exit 0、3/3 rc=0、差集 0
- nm 抽查（gate 5 第 2 批）：`test_workbench_host` 内 `sicnu::app::WorkbenchHost` vtable 单一定义（夹具档拉取）；`test_mission_runtime_persistence` 内 `SelectionContext` 符号来自夹具档（略详 EVIDENCE 附录）
- 债务脚本（R3 后）：`python3 -I scripts/dev/test_build_debt.py` → `215 unique / 769 compilations / 139 hits`
- 基线红归属：`test_mission_runtime_parity` 的 1 条失败断言为 master 既有的 source-pin（`fileContains("pi/exp-rs-spatial.ts", "meta,spatial,...")`），夹具库前后结果一致，不计入本 track
- **更正（R10）**：`/tmp/tbd-r3-summary.txt` 第 27/90 行显示 `test_mission_surface_parity before_rc=0 / after_rc=42`，前态文件为 `All tests passed (73 assertions in 8 test cases)`。它是解析 CMake 字面清单的契约测试，不是基线红；处置见 D-034 与 R10 明细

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

### R10 证据明细（收口：全量重建 + 元测试 + 两处契约回归的发现与修复）

- 第一轮收口（R9 态 + D-034）：`ninja -j2 -k 0 <253 个被切换目标 + 22 个夹具>` → 仅 `surface_mcp_host` / `test_obia_main_window` 链接失败（〔更正〕只有后者是 master 基线坏构建，前者是本 track 的回归，见 D-037）；`ninja -n` 仅余这 2 步。逐目标运行比对（/tmp/tbd-closure-verify.py，参照 = 各目标最近一次 after 运行）：**SAME 247 / CASEDIFF 0 / NOEXE 0 / DIFF 6**——6 个 DIFF 全是"参照当时无二进制（noexe）→ 现已构建并通过"：`test_canonical_digest_parity`（2 用例 7 断言）、`test_interactive_session_contract`（4/18）、`test_mcp_prompts`（5/224）、`test_mcp_prompts_schema`（4/554）、`test_python_agent_mvp`（9 用例 2 过 7 跳，135 断言全过）、`test_r14_C_mcp_workflow_cancel`（2/23）。
- **回归 #1（D-034）**：核对基线红归属时发现 `/tmp/tbd-r3-summary.txt`：`test_mission_surface_parity before_rc=0 / after_rc=42`，前态为 `All tests passed (73 assertions in 8 test cases)`。修复后（恢复被钉住的两处字面清单）：`ninja -j2 test_mission_surface_parity …` exit 0 → 运行 rc=0，`All tests passed (73 assertions in 8 test cases)`，与前态逐字一致（/tmp/tbd-run-test_mission_surface_parity-meta.txt）；mission 家族 5 目标（stage 741 断言 / scale_benchmark 33054 / timeline_surface 28 / r33_t05_mission_paging 2692）全部 rc=0。
- **读 CMake 文本的元测试（37 个，/tmp/tbd-meta.txt）**：`grep -l CMakeLists tests/*.cpp`；`ninja -j2 -k 0 <37 + mission 5>` → exit 0（164 步，0 FAILED，12:45:02–12:46:45，负载峰值 3.6）。从 worktree 根逐个运行：35 个 rc=0；`test_gdal_errors` rc=42 为运行目录假阳性（`invalidRasterPath()` = `QDir::current()/../../../CMakeLists.txt`，ctest 从 `.build/<preset>/tests` 运行才成立）；`test_build_wiring_drift` rc=42 见下。
- **回归 #2（D-035）`test_build_wiring_drift`**：同一二进制读 master 文本（临时换入 `origin/master:tests/CMakeLists.txt`，不触发 ninja，/tmp/tbd-run-test_build_wiring_drift-MASTERTEXT.txt）→ **rc=0，85 断言 / 12 用例全过**；读本 track 文本 → rc=42，2 用例失败：规则 11（伴生实现）对 5 个夹具报 14 条，规则 13（AUTOMOC）对 9 个带 moc 的夹具各报 1 条。
- 处置试错与反例：(d) 纯 `AUTOMOC ON` 捆绑 moc → 门禁 rc=0（85/12），但收口构建 **FAILED 3**：`test_r27_t04_async_bench` 链接失败，`multiple definition of RsClassifyWorkflowController::*`——链接行 `libqgis_app_classify.a`（自带捆绑）先于 `libtest_fixture_app_shell.a`，后者因消费者还需要另一个 moc 而被整体拉入；捆绑粒度不可行，回退为逐头 moc（终态处置 (θ)，见 D-035）。
- 终态夹具：`ninja -j2 <22 个夹具>` exit 0、0 FAILED；档级审计（/tmp/tbd-archive-audit.txt）：11 个 Qt 夹具、**107 个逐头 moc 对象与 `qt6_wrap_cpp` 清单逐一相符、捆绑对象均无 moc 符号**。期间发现 ninja 把 R1 首次 AUTOMOC ON 尝试遗留的 `test_fixture_dialog` 捆绑对象（02:41）视为最新（`ninja -n -d explain` → "no work to do"，档内同时存在旧捆绑与逐头对象）；删除其 `*_autogen` 产物后重建，捆绑对象为空。
- 债务脚本（终态）：`python3 scripts/dev/test_build_debt.py --json` exit 0；默认运行 exit 1：`production sources compiled directly by test targets: 90 (115 target compilations)`，`sources compiled by >= 2 targets: 8`（7 条嵌入 Python lane + `sicnu_algorithm_dialog.cpp` ×2）；`--min-count 2` 同为 8。
- 夹具清单（终态，/tmp/tbd-inventory.txt）：22 个夹具 / 169 个生产源 / 107 个 moc 输入 / 249 个真实消费目标；D-017 moc 审计无缺漏。
- 终态收口构建：`ninja -j2 -k 0 <290 个目标（253 被切换 + 37 读 CMake 文本的测试）+ 22 个夹具>` → **536 步，13:40:01–13:45:44，FAILED=2**（`surface_mcp_host`、`test_obia_main_window`）；`ninja -n` 对同一目标集无待办（除这 2 步）；构建期负载峰值 16.1、RSS 峰值 13.9 GB（/tmp/tbd-resources.log 每 60 s 采样）。**〔更正〕这 2 个 FAILED 里只有 `test_obia_main_window` 是 master 基线坏构建；`surface_mcp_host` 是本 track 引入的回归，修复后同集合重建 FAILED=1，见下方「本地门禁发现的回归与修复」。〕**
- 终态逐目标运行比对（/tmp/tbd-final-verify.py → /tmp/tbd-final-classify.py，/tmp/tbd-final-classify.txt；参照 = 该目标被切换那一轮的**前态**（master 配方）运行，无前态文件时取后态或首轮收口运行；运行目录与各轮一致 = `.build/linux-dev`，37 个读 CMake 文本的测试取 ctest 的工作目录 `.build/linux-dev/tests`）：**修复 D-037 之后 290 = 同绿 241 + 同红 5 + 转绿 40 + 输出等价 4；回归 0**。（修复前机械输出为 `RED_SAME 5 / REGRESSED 1`：REGRESSED 的那 1 个正是 `surface_mcp_host`——判对了，当时被人工以"master 配方下从不链接"为由改判为同红，理由不成立，见下节；它修复后重建、运行 rc=0，归入输出等价。）用例集合（`--list-tests`）实际比对 210 对（206 绿对 + 4 红对），差异 0。
  - 同红 5：基线红且前后同码同失败用例的 4 个——`test_m2_dialog_stress`（42，5 用例 4 过 1 败）、`test_batch_processing_dialog`（42，5/7）、`test_edit_roi_semantics`（42，4/5）、`test_mission_runtime_parity`（42，5/6）；前后均无二进制的 1 个——`test_obia_main_window`（master 配方自身从未链接：/tmp/tbd-build-r4-before.log:10177，`vtable for sicnu::app::GuiJobHandle`）。（注意：它的 /tmp/tbd-run-test_obia_main_window-final.txt 只有一行 `rc=0`，是验证脚本 noexe 分支写出的陈旧值，二进制并不存在——以收口构建日志的 FAILED 与 `ls` 为准。）
  - 转绿 40：36 个在 R4 前态（master 配方）下构建失败、现在通过的目标（`test_app_swarm_w4_16`、`test_scan_pool`、`test_visual_analytics` …）；`test_canonical_digest_parity`（R5 前态链接失败 → 2 用例 7 断言全过）；`test_python_agent_mvp`（9 用例 2 过 7 跳，135 断言全过，与首轮收口一致）；`test_build_wiring_drift`（rc=0，85/12）；`test_gdal_errors`（8 用例 15 断言全过——确认此前 rc=42 纯属运行目录）。
  - 输出等价 4：`benchmark_quality7`（rc=0，`wrote benchmarks/quality7.json (9 measurements)`）、`cli_history_export_fixture`（rc=2 用法提示）、`surface_snapshot_gen`（rc=2 用法提示），输出与参照逐字相同；`surface_mcp_host`（修复 D-037 后：rc=0，打印 `MCP workspace sandbox: …` 行后在 EOF 退出，与 R4 前态输出仅差 cwd 派生的路径）。
  - 回归 0。`test_processing_swarm_w4_43` / `_w4_46` 从 `tests/` 目录直接运行 rc=42，是因为它们靠 `SICNU_SOURCE_DIR` 或 `.` 读仓库文件；设 `SICNU_SOURCE_DIR=<worktree>` 后 85 断言 / 24 用例、65 断言 / 14 用例全过（/tmp/tbd-run-…-final-env.txt），与此前一致。
- gate 3（/tmp/tbd-gate3-final.txt）：master 普查 `ctest -N --show-only=json-v1` 1,752 名 = 94 `add_test` + 1,658 个 `<exe>_NOT_BUILT` 占位符；track 3,641 条（3,640 个唯一名，1 个重名）= 94 `add_test` + 1,382 占位符 + 2,164 个发现用例。**94 个 `add_test` 名集合一致；track 独有名字全部是已构建可执行文件的发现用例（0 条无法解释）；master 占位符在 track 中消失的 276 个 = 发现文件数（276）；新增占位符 0。**
- gate 5 nm（/tmp/tbd-nm-spot-final.txt，/tmp/tbd-nm-spot2.py）：9 个可判定目标的关键符号在二进制内恰定义一次——7 个唯一提供者是夹具档（`test_workbench_host` / `test_experiment_studio_dock` / `test_run_history_dialog` / `test_export_archive` / `test_teaching_cockpit_smoke` / `test_r22_workbench_view_tree` / `test_pipeline_canvas_widget`），2 个同时被生产共享库导出（`test_workflow_composition`：`libsicnu_workflow.so`；`test_mission_tools`：`libsicnu_agent.so`），与 master 的直接编译状态相同；另 3 个（`test_data_doctor_dialog` / `test_edit_session` / `test_band_role_combo`）二进制内恰定义一次。
- gate 6 干跑（/tmp/tbd-dryrun-final.txt，源文件 mtime 运行后还原）：`touch src/app/widgets/rs_scan_pool.cpp` → `ninja -n` 同一组 23 个对话框族目标 **27 步**（基线 94 步）：2 次 CXX 编译（成员 + 空 `mocs_compilation` TU）+ 1 次 autogen 扫描 + 1 次归档 + 23 次链接；149 个已构建的 `test_fixture_dialog` 消费者 152 步（基线每目标各自重编）；对照 `test_mission_stage` 0 步。
- gate 7：`git diff --name-only origin/master -- src` → 无输出；`git diff --name-only origin/master -- .github` → 无输出（命令输出见下方粘贴）。
- gate 4（ctest）：先试 `ctest --preset linux-dev -R "<2,161 个用例名的正则>" -j1` → `/usr/sbin/ctest: 参数列表过长`（正则 159,523 字节 > `MAX_ARG_STRLEN` 128 KiB）；改用同一份清单 `ctest --preset linux-dev --tests-from-file /tmp/tbd-closure-cases.txt -j1 --output-on-failure`（/tmp/tbd-ctest-gate4.sh，日志 /tmp/tbd-ctest-gate4.log） → 14:05:27–14:30:04，`99% tests passed, 3 tests failed out of 2161`，`Total Test time (real) = 1476.15 sec`。3 个失败逐条核对输出：
  - `M2 Batch B Dialogs Structure and Reset Verification`（二进制 `test_m2_dialog_stress`）：`test_m2_dialog_stress.cpp:550: FAILED: REQUIRE( dlg.minimumWidth() >= 500 )` → `0 >= 500`——基线红（R7：stash 后以 origin/master 配方构建同码同用例）。
  - `test_edit_roi_semantics`（整二进制用例）——基线红（R9 前态同码）。
  - `the mission family is wired into every surface`（`test_mission_runtime_parity`）——基线红（R3 前态同码；`pi/**` 只读）。
  其余 2,158 个用例通过（含 `test_batch_processing_dialog` 的 2 个用例：整二进制运行时因用例间状态失败，单用例运行通过，前后一致）。
- gate 8：`grep -cE '\| P0 \||\| P1 \|.*open' REVIEW_LOG.md` → 0（R-04 = 子代理 #3 Standards/Spec 审查：F30–F36，P0=0、P1=1 已修复，见 REVIEW_LOG）。gate 9：`grep -E "尽量|适当|必要时|合理|充分|酌情" GOAL.md | grep -vc "grep -E"` → 0。
- 存在性断言（runbook 第 6 步，两条命令输出原样粘贴）：
  - 断言 1（`.agents/skills/*/SKILL.md` 引用）：输出为空。
  - 断言 2（`docs/agents/*.md`、`review/*`、`.planning/*/[A-Z_]*.md` 引用）：输出 `MISSING: .planning/master-test-burndown-202612/TRIAGE.md`——该文件属开放 PR #2882（`gh pr view 2882 --json files` 的文件清单含它；`git ls-tree origin/master` 无此目录），GOAL 第 28/73 行本就注明"经 `gh pr diff 2882`"读取；不在本 track 写范围内，无法也无需在此创建。其余引用全部存在。
- **本地门禁（runbook 第 7 步）与一处被它抓到的回归（D-037）**。门禁按 git diff 推导"受影响目标"（`test_run_history_cross_project test_run_record_export cli_history_export_fixture test_run_history_dialog test_run_rerun test_run_record test_run_record_store cli_history_fixture test_theme_selector_parity sicnu_geo_rs_cli surface_mcp`），ctest 正则含 `cli_history`。五次运行，日志均在 /tmp：
  - (A) `bash scripts/local-gate.sh --fast`（/tmp/tbd-local-gate-fast.log）→ exit=1，failed steps `build ctest node translations`。build：`FAILED: [code=1] tests/surface_mcp_host` / `collect2: error: ld 返回 1`；ctest 因构建失败被跳过；node：套件 151 tests / 133 pass / 0 fail / 18 skipped，`model-runtime-lifecycle` FAIL（需要 `SICNU_TEST_PI_NODE_MODULES`，本机未设）；translations：`FRESHNESS GATE: FAIL (21 problem(s))`——同一检查在纯 master 普查 worktree（`exp-rs-master-census-202612`，分离 @343362fdc4）上同样报 21 个问题，逐条相同，属基线。
  - (B) `--fast --skip node,translations`（/tmp/tbd-local-gate-skip.log）→ exit=1，failed steps `build ctest`（同一 `surface_mcp_host`）。runbook 要求"记录并改跑 --skip"到此已满足；但 build 失败**不是**基线：
  - **归属核对**：R4 前态（master 配方）构建日志 `/tmp/tbd-build-r4-before.log:9906` `[126/208] Linking CXX executable tests/surface_mcp_host`，无 FAILED——master 能链接；R4 后态运行记录 `/tmp/tbd-run-surface_mcp_host-r4after.txt` 已是 `timeout: … surface_mcp_host: 没有那个文件或目录`（R4 后态构建清单不含该目标）；R10 收口构建 `/tmp/tbd-closure-build2.log:349` FAILED。此前"master 配方自身从未正确链接"的记录是把 `test_obia_main_window` 的归属（`tbd-build-r4-before.log:10177`，`vtable for sicnu::app::GuiJobHandle`，该目标确为基线坏）错套过来的。根因见 D-037：夹具链接落在 `if(TARGET jsoncpp)` 内，而本机无 `jsoncpp` 目标（CMakeCache `jsoncpp_DIR-NOTFOUND`，顶层 CMake 走 find_path/find_library 回退）。
  - 修复（四处链接移出无关守卫：`surface_mcp_host`、`surface_snapshot_gen`、`test_perf_observatory`、`test_app_swarm_w4_16`）后的验证：`ninja -j2 surface_mcp_host surface_snapshot_gen test_perf_observatory test_app_swarm_w4_16 test_surface_protocol test_surface_e2e` rc=0（/tmp/tbd-guard-build.log；含一次 Re-running CMake）；运行——`surface_mcp_host` rc=0（sandbox 行，EOF 退出，/tmp/tbd-run-surface_mcp_host-final.txt）、`test_surface_protocol` `All tests passed (103 assertions in 10 test cases)`、`test_surface_e2e`（实际拉起该 stdio 宿主）`All tests passed (4771 assertions in 1 test case)`、`surface_snapshot_gen` rc=2 用法提示（与 R4 前态输出逐字相同）、`test_perf_observatory` `All tests passed (13294 assertions in 9 test cases)`、`test_app_swarm_w4_16` `All tests passed (30 assertions in 6 test cases)`；读 CMake 文本的两道门禁复跑 rc=0（85/12、73/8）；收口全量重建 `/tmp/tbd-closure-build3.log`：`CLOSURE_BUILD=1 14:50:23–14:50:30 FAILED=1`（仅 `test_obia_main_window`），`ninja -n` 同集合仅剩 `[1/1] Linking CXX executable tests/test_obia_main_window`；债务脚本 `--json` exit 0 / 默认 exit 1（8 / 115 / 90）、夹具清单（22 / 169 / 107 / 249）、gate 3（PASS：94 个 `add_test` 名一致；track 独有名 2,191 个全部是发现用例；master 占位符消失 281 = 发现文件 281；新增占位符 0）均不变。
  - 结构扫描（防同类）：328 条含夹具的 `target_link_libraries` 调用中 22 条位于 `if()` 之下；修复前有 2 条的守卫不包含目标定义处的守卫（`surface_snapshot_gen`：`TARGET jsoncpp`；`test_perf_observatory`：`TARGET Sicnu::session_map`）外加已 FAILED 的 `surface_mcp_host` 与内嵌在 `if(TARGET test_app_swarm_w4_16)` 里的 `test_app_swarm_w4_16`（`TARGET qgis_app_classify`）；修复后每一条要么与目标定义同守卫（嵌入 Python lane、`if(TARGET qgis_app_classify)` 块等），要么以目标自身存在为条件，"守卫不含定义处守卫"的为 0。
  - (C) `--fast --skip node,translations --targets "<默认清单去掉 surface_mcp_host>"`（修复前跑的；日志被 (D) 同名覆盖，结果取自当时终端输出）→ build PASS，ctest 53/54，唯一失败 `3566 - test_cli_history_dispatch_NOT_BUILT (Not Run)`：该二进制在本构建目录从未构建（目标不在被切换集合、CMake 块与 master 逐字相同），门禁正则 `cli_history` 命中其占位符。复现（把二进制挪开再 `ctest -N -R cli_history`）：`Test #3566: test_cli_history_dispatch_NOT_BUILT`、`Total Tests: 5`；还原后 `Total Tests: 7`。
  - (D) `ninja -j2 test_cli_history_dispatch`（4 步）后重跑 (C) 的命令 → exit=0，`matched 56 test(s)`（/tmp/tbd-local-gate-D-targets-pass.log）。
  - (E) 修复后的**默认目标集** `bash scripts/local-gate.sh --fast --skip node,translations` → configure / build / ctest（`matched 56`）/ words / github 全 PASS，node / translations SKIP，**exit=0**（/tmp/tbd-local-gate-E-default.log）。门禁输出末行的 `(0 all passed / 1 failures / 2 usage)` 是脚本对状态文件的固定汇总文案，在 exit=0 与 exit=1 的运行中相同。node / translations 两项的失败归属见 (A)，均为本机环境/基线，不属本 track。
- R10 commit 前 `git status --porcelain`（本文件自身也在其中，先粘贴后提交）：

  ```
   M .planning/foundation-test-build-debt-202612/BASELINE.md
   M .planning/foundation-test-build-debt-202612/DECISIONS.md
   M .planning/foundation-test-build-debt-202612/EVIDENCE.md
   M .planning/foundation-test-build-debt-202612/PR_BODY.md
   M .planning/foundation-test-build-debt-202612/REVIEW_LOG.md
   M docs/development/test-build-layout.md
   M tests/CMakeLists.txt
  ```

## 挂起噪声说明

干净树上有恒定 3 步挂起（`libsicnu_contracts.a` → `libsicnu_agent.so` → `test_parity_state_mirror_r4` 链接）——出现在所有干跑测量两侧，非本 track 改动引入；已从对比中双侧扣除叙述。

## OUT_OF_SCOPE（发现即记，不在本 track 处理）

- **P1** `src/python/qgis_python.cpp:827`：`QTextCodec::ConverterState state( Qt::ConvertInvalidToNull )` 使用 Qt4 时代的 `Qt::ConvertInvalidToNull`（Qt6 仅有 `QStringConverterBase::ConvertInvalidToNull`），`SICNU_EMBED_PYTHON=ON` lane 上所有编译该 TU 的目标在 Qt6 下无法编译（真实编译命令探针 rc=1，同组其余 4 个 TU rc=0）。
- **P1** `tests/test_build_wiring_drift.cpp` 规则 11 的标识符归属：TU 自身覆写与无关头中的同名声明（`SicnuAlgorithmDialog::closeEvent` vs `main_window.h` 声明的 `QgisDesktopWindow::closeEvent`）会被判为"使用了该头"，而 helper 调用点的位置参数不在其绑定范围内——同一个 TU 直接写在 `add_executable`/`add_library` 里会被报、经 helper 位置参数嵌入则不报。本 track 按"不改测试源码"处理（D-035）；给门禁补 `qt6_wrap_cpp`/显式 moc 的识别与位置参数绑定是后续工作。
- **P1** `scripts/dev/test_build_debt.py` 在 8 条已登记剩余存在时恒 exit 1，作为回归报警需要"已登记豁免"机制（如 `--allowlist`）才能重新可用。
- **P2** master 漂移：`src/execution/execution_id.h`（经 `mcp_resources.cpp` 引入）include `<QString>` 却不自带 Qt 包含路径，`test_fixture_outputs_framework` 因此需链接 `Qt6::Core`（编译器实证：`QString` not found）。
- **P2** `tests/test_gdal_errors.cpp` 的 `invalidRasterPath()` 以 `QDir::current()/../../../CMakeLists.txt` 取路径，只在 ctest 的工作目录下成立；从仓库根直接运行二进制时 5/8 用例失败（handler 未收到错误）。建议改用 `CMAKE_SOURCE_DIR` 编译定义。
- **P2** master 上 `sicnu_add_dialog_test(test_change_detection_dialog …)` 的调用点把 helper 固定清单里的同一个 TU（`raster_layer_combo.cpp`）又传了一次。CMake 对目标内重复源去重，master 上无害；但 helper 改链接夹具后它就成了该目标对夹具成员的直接编译——R1 捆绑 moc 冲突的真实来源（D-006 归因据此更正，见 D-035）。本 track 的源列表替换已顺带去掉这类重复。
- 说明：`test_mission_runtime_parity` 的 rc=42 是 master 既有的 source-pin 失败（`pi/exp-rs-spatial.ts` 工具清单），属 `pi/**`（本 track 只读），不计入。
