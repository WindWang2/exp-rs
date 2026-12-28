> **Pre-existing on `origin/master 12906c22f` — 本 PR 未修复，只保证违规集 delta=0 并如实披露**（证据：`.planning/componentize-phase8-processing-shell-202612/EVIDENCE.md`；决策：`DECISIONS.md` D-03 / D-10 / D-11 / D-15 / D-16）：
>
> 1. **`scripts/dev/modules.py check` exit 1**（= ctest `module_registry`）：108 个 "library target … is not in any module"——Phase 6/7 拆出的 OBJECT 子目标从未登记 `cmake/modules.json`。本 PR 只登记了自己的 21 个子目标，问题集与基线逐项相同。
> 2. **`scripts/dev/check_includes.py` exit 1**（= ctest `include_root_policy`）：285 处跨模块私有头包含；违规集与基线逐项相同。
> 3. **`check_module_includes.py --build` 的重复编译项**：`platform/digest.cpp` 被 `sicnu_platform` 与 processing 同时编译（基线即如此，参与者由 `sicnu_processing` 改名为 `rs_processing_framework`）。
> 4. **master 完整构建红（墙 #1）**：`libqgis_gui.so` 链接失败（Phase 7 孤儿头 moc 双重定义，`QgsDockBrowserTreeView::qt_metacast` 等）。本机在未改动的基线上复现 4 次；修复在开放 PR #3003（与本 PR 零文件重叠）。
> 5. **`scripts/check_translation_freshness.py` exit 1**（`local-gate --fast` 的 translations 步骤）：4 条未翻译消息全在 QGIS 原生类；基线探针同样 4 条逐字相同。
> 6. **`test_build_wiring_drift`（既有结构 oracle）**：基线 exit 42（85 断言 / 81 通过 / 4 失败），本 PR 后数字完全相同。**本 PR 使其中规则 11 新增 51 条 offender**——12 个内嵌目标链接的是聚合父库 `sicnu_processing`，而 oracle 只认 `sources` 中逐字列出的 `.cpp`、不追踪 `$<TARGET_OBJECTS:>`；Phase 5/6/7 的拆分在基线上已以同一方式挂红。这 12 个目标实际均链接成功、其中 6 个可执行测试运行通过（见 Verification）。另规则 3 +1（`test_phase8_assembly` 按 `tests/components/` 目录惯例注册，与既有的 `test_shell_component_bootstrap`、`test_component_framework` 同类）。
> 7. **master 测试树的既有红（墙 #2）**：完整构建有 7 步无法完成，分属 4 个测试可执行文件——`test_exprs_plugin_loader`、`test_plugin_lifecycle_unload_order_r4`（不完全类型 `RSOperator`，Phase 0 解环遗留）、`test_mission_runtime_parity`（`objectKindToken` 未声明）、`test_obia_main_window`（静态归档顺序）；另有 `test_agent_catalog_locale`（`english_binding_save_failed`）与 2 条 swarm 断言失败。归属证据：这些 TU 的编译/链接命令与基线**逐字节相同**，被断言文件在本 PR 的 diff 为 0 行，`test_agent_catalog_locale` 在两个不含本拆分的构建上以相同方式失败。
>
> **未使用 CI，验收全部来自本地命令**：全程未读取任何 CI 运行结果或 PR 检查状态；每项声明对应一条本地命令 + 退出码。

## Summary

Phase 8 完成组件化最后两处、也是最大的两处拆分，并首次把裁剪配置验证做成有命令、有退出码、有产物清单的本机证据：

1. **`sicnu_processing`（SHARED，260 直接 TU）→ 10 个 `OBJECT` 子目标**，父库零直接 `.cpp`；目标名、链接接口、install 规则、`WINDOWS_EXPORT_ALL_SYMBOLS` 逐字不变；
2. **主壳 `sicnu_geo_rs_shell`（STATIC `EXCLUDE_FROM_ALL`，主块 240 TU + 条件源）→ 11 个 `OBJECT` 子目标**，父库仅保留两个 `.qrc`（RCC 初始化器经 `initShellResources()` 保留的语义不变）；
3. `cmake/SicnuDomains.cmake` 新增 `domain_processing` / `domain_app_shell`（11 → 13 个域目标）；`cmake/modules.json` 只追加 `processing` / `app_shell` 两个模块的 `targets` 字段；
4. 新门禁 `scripts/dev/check_phase8_processing_shell.py`（零依赖，体例照 Phase 6）：覆盖 / 去重 / 父库零直接源 / PIC / 隔离守卫 / **AUTOMOC 孤儿规则** / **TU 环境一致性守卫** / `--build` Ninja 图；
5. 新冒烟 `tests/components/test_phase8_assembly`（生成头 `sicnu_feature_flags.h` ↔ 装配宿主互证 + 无头装配 + 反序关闭）；
6. 三配置本机验证：`full` / `headless_science` / `raster_only`。

**零源码改动**：`git diff --name-only origin/master -- 'src/**/*.cpp' 'src/**/*.h'` → 空；`-- .github` → 空。

### 拆分过程中由审查与自证发现并修掉的问题（都在构建图内）

| 发现 | 问题 | 修法 |
|---|---|---|
| 构建自证 | 聚合父库 `AUTOMOC ON` 会重新 moc 子目标已携带的每个 `Q_OBJECT` 头 → `libsicnu_processing.so` 链接时 `QgisAlgorithmsProvider::qt_metacast` 双重定义 | 两个父库显式 `AUTOMOC OFF`（moc 随源归属子目标）；与 #3003 修 `qgis_gui` 的是同一类问题 |
| 对抗审查 P0 | `SICNU_HAS_CLASSIFY/OBIA=1` 编译定义留在零源父库上，而消费它们的 `main_window_menus/view/workbench` 已迁入子目标 → OpenCV ml 可用时分类 / OBIA 接线被 `#ifdef` 静默编译掉 | 定义移到子目标 |
| 对抗审查 P1 | `SICNU_EMBED_PYTHON=1` 只到 core / widgets，但 `main_window.h` 有 5 个受该宏守卫的成员 → 开启时同一静态库内两种类布局（ODR） | 定义传播到全部子目标 |
| 收尾构建 P0 | `main_window_view.cpp` 找不到 `rs_obia_main_window.h`：子目标 helper 只复制了父库的**无条件**链接，条件链接（`qgis_app_obia` / `qgis_app_classify` / `Sicnu::teaching`）带来的 include 目录与宏没有随源迁移 | 单一子目标清单，四个条件块（teaching / classify / obia / python）对全部 11 个子目标生效 |
| 收尾构建 P1 | processing 子目标丢失 `sicnu_processing_EXPORTS`：`sicnu_processing_export.h` 据此区分 dllexport / dllimport。CMake 只为 SHARED 库自身的源定义它，OBJECT 子目标不带——**Linux 上宏为空、链接照常通过，Windows 上会把自身 API 编成 dllimport**（MSVC C2491） | processing helper 显式定义 `sicnu_processing_EXPORTS`，并把 OpenCV include 还原为 `SYSTEM` |

后两项的发现与验证方法是**逐 TU 对比 origin/master 的 `compile_commands.json`**（508 个 TU 的 `-D / -I / -isystem / -include / -std` 集合）：修复前找出全部 8 类差异，修复后真差异为 0，只剩两类良性项（各子目标自己的 autogen include 目录、`SICNU_SOURCE_DIR` 的工作树路径）。门禁脚本已把这组守卫固化。

## 1. 子目标清单

### `sicnu_processing`（260 TU → 10 OBJECT，父库零直接 `.cpp`）

| 子目标 | TU | 内容 |
|---|---:|---|
| `rs_processing_framework` | 31 | `framework/` + `contracts/` + `tools/` + `features/` + 根 `algorithm_help_catalog.cpp` + 外部 `src/core/spatial_split.cpp`、`src/platform/digest.cpp` |
| `rs_processing_algorithms` | 75 | `algorithms/` 根 70 + `primitives/` 5 |
| `rs_processing_algorithms_sar` | 23 | `algorithms/sar/` |
| `rs_processing_algorithms_temporal` | 18 | `algorithms/temporal/` |
| `rs_processing_algorithms_registration` | 7 | `algorithms/registration/` |
| `rs_processing_gdal` | 7 | `gdal/` |
| `rs_processing_providers_gdal` | 28 | `providers/gdal_tools/` |
| `rs_processing_providers_otb` | 32 | `providers/otb_tools/` |
| `rs_processing_providers_qgis` | 37 | `providers/qgis_algorithms/` |
| `rs_processing_providers_cli` | 2 | `providers/generic_cli/` |

划分依据（目录 + 依赖方向取证）：`providers → algorithms` 头文件包含 96 处、反向 0 处（单向，可独立成族）；`algorithms/{sar,temporal,registration}` 被根与兄弟目录引用的文件数均为 0（叶子家族）；`primitives` 被 `sar` 引用（`dense_linalg.h`），与根算法耦合故并入。
守卫：子目标全部 `POSITION_INDEPENDENT_CODE ON`；configure 期 FATAL_ERROR 禁链 `Qt6::Widgets` / `qgis_gui` / `Sicnu::app`。

### `sicnu_geo_rs_shell`（主块 240 TU → 11 OBJECT，父库零直接 `.cpp`，仅 `.qrc` ×2）

| 子目标 | TU | 内容 |
|---|---:|---|
| `rs_app_shell_core` | 19（+`durable_file_write`；条件：`SICNU_EMBED_PYTHON` 的 4 个 `src/python` TU） | `main_window*` + 根杂项 + 外部 `mcp_server` / `mcp_http_bridge` |
| `rs_app_shell_workbench` | 34（条件：classify 适配 2） | `workbench/` |
| `rs_app_shell_dialogs` | 41 | `dialogs/` + `layout/` |
| `rs_app_shell_maptools` | 32 | `maptools/` + `map_tools/` + `vertextool/` + `selecttools/` |
| `rs_app_shell_widgets` | 24（条件：`python_script_editor`） | `widgets/` + `panels/` + `preview/` |
| `rs_app_shell_shell` | 20 | `shell/` + `session/` + `run_history/` |
| `rs_app_shell_editing` | 44 | `editing/` + 根 `qgsmaptool*` 22 + 根 QGIS 向量编辑基建 12 |
| `rs_app_shell_workflow` | 7 | `workflow/`（Engine 2.0 栈） |
| `rs_app_shell_pipeline` | 7 | `pipeline/`（D17 IR 2.0 栈；与 workflow 是两套独立节点编辑器，不合并） |
| `rs_app_shell_studio` | 12 | `experiment_studio/` + `visualanalytics/` + `cartography/` + `teaching_admin/` |
| `rs_app_shell_teaching` | 5 | `teaching/` |

守卫：每个子目标必须显式链接 `Qt6::Widgets` 与 `qgis_gui`；`AUTOMOC ON / AUTOUIC OFF` 随源迁入子目标 helper；父库 `AUTOMOC OFF`。父库原有的**条件**链接与宏（`Sicnu::teaching`、`qgis_app_classify` + `SICNU_HAS_CLASSIFY`、`qgis_app_obia` + `SICNU_HAS_OBIA`、`SICNU_EMBED_PYTHON`）经 `foreach(_sub IN LISTS SICNU_RS_APP_SHELL_SUBTARGETS)` 对全部 11 个子目标生效，与拆分前"每个 shell TU 都拥有"一致。

## 2. 未归类文件

**无。** 260 + 245 个 `.cpp` 全部归入子目标（`.qrc` ×2 按语义留在父库，未计入），未改动任何 `src/**/*.cpp|*.h`。

## 3. 裁剪配置验证结果（本机；各用独立构建目录，命令与产物数见 EVIDENCE §P4）

| Profile | Configure exit | 构建的域目标 | Build exit | 结果 |
|---|---:|---|---:|---|
| `full` | 0 | （完整构建覆盖，见下） | 见 Verification | `rs_processing_*` 的 260 个 .o 与下方两个裁剪配置逐一相同 |
| `headless_science` | 0 | `domain_foundation domain_headless_all domain_processing` | **0（2097 步，1987 产物）** | 声称的无头域全部构建通过；`libsicnu_processing.so` 在裁剪配置下链接成功 |
| `raster_only` | 0 | `domain_foundation domain_raster_base domain_processing` | **0（1988 步，1903 产物）** | `rs_processing_*` 的 260 个 .o 与 full / `headless_science` 逐一相同；`domain_preprocess` 的无 gui 成员另建 exit 0；其 4 个 GUI 成员与 `domain_display` 被披露 4 的墙阻断 → `pre-existing-cropped-break` |

## 4. Verification（本地命令 + 退出码）

| GOAL gate | 结果 | 证据 |
|---|---|---|
| 1 门禁脚本 | **PASS** | `python3 scripts/dev/check_phase8_processing_shell.py` → 0；`--build .build/linux-dev` → 0；`2 parents / 21 OBJECT sub-targets / tus=505 duplicates=0 missing=0 + 13 domain_*` |
| 2 processing 父库零直接源 | **PASS** | `git grep -c 'add_library(rs_processing_[a-z_]+ OBJECT'` → 10；父库块 `.cpp` = 0 |
| 3 主壳拆分 | **PASS** | `git grep -c 'add_library(rs_app_shell_[a-z_]+ OBJECT'` → 11；父库直接 `.cpp` **240 → 0** |
| 4 向后兼容 | **PASS（含披露）** | `libsicnu_processing.so` 在 full / `headless_science` / `raster_only` 下均链接成功，SHARED 消费者 `libsicnu_operators.so` 链接成功；本地合入 #3003 的完整构建 8040 步完成 8033 步，产品 exe 与链接真实 shell 归档的 33 个测试用例全部通过；`modules.py check` 基线即红、delta=0（披露 1） |
| 5 既有门禁 | **PASS（含披露）** | phase3 / 4 / 5 / 6 / 7、`check_domain_targets`、`check_module_includes`（裸跑）全部 exit 0；`scripts/dev` 单元测试 91 OK；`check_includes` 与 `check_module_includes --build` 基线即红、delta=0（披露 2、3） |
| 6 裁剪配置 | **PASS（含披露）** | 三配置 configure 均 0；无 gui 切片构建均 0；gui 切片 `pre-existing-cropped-break` |
| 7 装配冒烟 | **PASS** | `ctest -R 'test_phase8_assembly\|test_shell_component_bootstrap' -j1` → 2/2 |
| 8 local-gate 与声明 | **含披露** | `local-gate.sh --fast` 在 master 现状 exit 1（build 撞墙 + translations，披露 4、5）；本地合入 #3003 后复跑：build / ctest（58/58）/ node 转绿，仅 translations 为红；`.github` 与 `src/**/*.cpp\|*.h` diff 均为空；存在性断言两条命令输出为空 |
| 9 三份审查 | **PASS** | `REVIEW_LOG.md`：基线审计 / 对抗审查 / Standards 审查 + 收尾自证；P0、P1 全部 fixed 或 justified |
| 10 不可判定词 | **PASS** | 0 |

### 收尾完整构建

master 现状下完整构建确定性停在 `libqgis_gui.so`（披露 4），挡住了 11 个 `rs_app_shell_*` 子目标的编译与 `sicnu_geo_rs_shell.a` / 产品 exe 的链接。为拿到这部分的实证，收尾完整构建在**本地 `--no-commit` 合入开放热修 #3003** 的状态下进行（`git merge --no-commit --no-ff`；HEAD 不动、不提交、不推送；构建与测试完成后 `git merge --abort`，以 `git rev-parse HEAD` 前后一致 + `git status --porcelain` 为空 + `MERGE_HEAD` 消失作为还原证据）。#3003 不属于本 PR。

| 里程碑 | 结果 |
|---|---|
| `libqgis_gui.so` | 链接成功（墙 #1 被 #3003 打通） |
| 11 个 `rs_app_shell_*` 首次真编译 | 248 个源对象零失败（core 20 · workbench 36 · dialogs 41 · maptools 32 · widgets 24 · shell 20 · editing 44 · workflow 7 · pipeline 7 · studio 12 · teaching 5），父库只有两个 AUTORCC 对象 |
| `libsicnu_geo_rs_shell.a` / `sicnu_geo_rs` | 151 MB / 118 MB，均链接成功 |
| 全部目标 | 8040 步完成 8033 步；余 7 步属披露 7 的 4 个既有缺陷测试可执行文件 |
| 链接真实 shell 的 9 个测试 | ctest 33/33；另 2 个二进制直接运行通过；`test_agent_catalog_locale` 1 条失败（披露 7） |
| oracle 规则 11 涉及的 12 个内嵌目标 | 11 个在本配置下已链接（exit 0），6 个可执行测试运行通过 |

构建全程 `-j2`，60s 采样 78 次：load 峰值 6.09、内存峰值 12 GB。构建次数：基线 1 次 + 收尾 1 次（收尾在同一构建目录分三次调用完成：默认模式在 D-17 缺陷处中断 → 修复后续跑至墙 #2 → `ninja -k 0` 完成）。

## 5. 兼容性声明

- `sicnu_processing`（SHARED）与 `sicnu_geo_rs_shell`（STATIC `EXCLUDE_FROM_ALL`）的目标名、类型、`target_link_libraries` 接口、include 目录、install 规则逐字保留（对抗审查做了程序化逐块 diff，全部 SAME）；13 个链接 `sicnu_processing` 的 CMakeLists 无需任何改动。
- 子目标 TU 的编译环境与拆分前逐项一致（508 个 TU 的编译命令 diff，真差异 0）。
- 基线即不存在 `Sicnu::processing` 别名，本 PR 未新增。
- `cmake/SicnuFeatureFlags.cmake` 未改动（7 个 profile 取值与 8 个域开关不变）。
- 新增的域目标 `domain_processing` / `domain_app_shell` 不进入 `domain_headless_all`（`sicnu_processing` PUBLIC 链接 `qgis_core`）。

## 改动文件

`src/processing/CMakeLists.txt` · `src/app/CMakeLists.txt` · `cmake/SicnuDomains.cmake` · `cmake/modules.json`（两个 `targets` 字段） · `scripts/dev/check_phase8_processing_shell.py`（新） · `scripts/dev/README.md`（一行） · `tests/components/CMakeLists.txt` · `tests/components/test_phase8_assembly.cpp`（新） · `docs/architecture/module-map.md`（再生成） · `docs/repo-layout.md` · `.gitignore`（三行白名单） · `.planning/componentize-phase8-processing-shell-202612/*.md`
