# BASELINE — componentize-phase8-processing-shell-202612

Captured: 2026-12-27 · worktree `exp-rs-componentize-phase8-processing-shell-202612` @ `origin/master`

## 0. Trunk state

- `git fetch origin --prune` → exit 0。
- `origin/master` = `12906c22f369301dbab64ea2630017aac7568027`（= GOAL 基线 `12906c22f`）。
- `git log --oneline 12906c22f..origin/master` → **空**（基线以来 0 个新提交）。
- 本地 `main` worktree 位于 `8de0c23f44`（落后 origin/master，仅作宿主；本 track 全部工作在 worktree 内）。
- `gh auth status` → Logged in (WindWang2, keyring)，exit 0（Linux 宿主，无需 APPDATA workaround）。

## 1. Open PRs（启动时复核，基线记录为 0，实际为 2）

| PR | Title | Base | Files | Overlap with Phase 8 write scope |
|---|---|---|---|---|
| #3003 | fix(build): master 红热修 —— qgis_gui moc 多重定义（Phase 7 孤儿规则）与插件宿主 RSOperator 不完整类型（Phase 0 解环） | master | 5：`src/gui/CMakeLists.txt`、`src/plugins/host/plugin_host_process_runtime.cpp`、`plugin_host_proxies.cpp`、`plugin_host_worker_main.cpp`、`tests/test_plugin_host_process.cpp` | **零重叠**。风险：标题表明 origin/master 当前可能构建红（qgis_gui moc 多重定义 + 插件宿主不完整类型）；基线构建结果见 EVIDENCE.md §P0 |
| #3002 | refactor: 架构债务第二层 —— 删除摘要薄包装与验证转发层、operators→processing 单向化、接缝归位 | master | 100（见 `/tmp` 取证，含 `cmake/modules.json`、`scripts/dev/check_includes.py`、`scripts/dev/README.md`、`docs/repo-layout.md`、`docs/architecture/module-map.md`、`.gitignore`、根 `CMakeLists.txt` 与大量 src/**） | **条件性重叠 5 文件**：`cmake/modules.json`、`scripts/dev/check_includes.py`（GOAL 允许的条件性小改）、`scripts/dev/README.md`（GOAL 明确预期，追加式）、`docs/repo-layout.md`、`docs/architecture/module-map.md`（再生成文档）。两个待拆 CMakeLists、`SicnuDomains.cmake`、`SicnuFeatureFlags.cmake`、`tests/components/**` **零重叠** |

- Mission ≥50% 覆盖检查：#3002 是包装层删除/单向化，不覆盖本 track Mission（拆 OBJECT 子目标 + 裁剪验证）；#3003 是热修。**均 <50%，继续。**
- 处置见 DECISIONS.md D-01。

## 2. `src/processing/CMakeLists.txt` 现状（origin/master）

目标清单：

| Target | Type | Lines | 直接 `.cpp` 数 |
|---|---|---|---:|
| `sicnu_processing` | SHARED | :19 | **260**（含 2 个外部 TU：`src/core/spatial_split.cpp`、`src/platform/digest.cpp`） |
| `sicnu_run_history_core` | STATIC（不动） | :391 | 3 |
| `sicnu_task_center` | STATIC（不动） | :426 | 13（12 个 framework/ + 外部 `src/workflow/workflow_run_coordinator.cpp`；子代理 #1 复算修正：`framework/execution_plane.cpp` 是常被漏数的第 12 个） |
| `sicnu_temporal_timeline` | STATIC via qt_add_library（不动） | :512 | 9（其中 5 个来自 `src/processing/algorithms/`：temporal_smoothing / phenology_metrics / breakpoint_detection / trend_analysis / spatiotemporal_filter——不属于 sicnu_processing 直接源） |

`sicnu_processing` 260 个直接 `.cpp` 按子目录分布（解析 add_library 块，注释剥离后）：

| 目录 | `.cpp` 数 |
|---|---:|
| `algorithms/`（根，128 中扣除 5 个进 temporal_timeline，再扣 sar/temporal/registration/primitives 子目录） | 70 |
| `algorithms/primitives/` | 5 |
| `algorithms/sar/` | 23 |
| `algorithms/temporal/` | 18 |
| `algorithms/registration/` | 7 |
| `framework/` | 24 |
| `providers/gdal_tools/` | 28 |
| `providers/otb_tools/` | 32 |
| `providers/qgis_algorithms/` | 37 |
| `providers/generic_cli/` | 2 |
| `gdal/` | 7 |
| `tools/` | 2 |
| `contracts/` | 1 |
| `features/` | 1 |
| 根（`algorithm_help_catalog.cpp`） | 1 |
| 外部（`${CMAKE_SOURCE_DIR}/src/core/spatial_split.cpp`、`${CMAKE_SOURCE_DIR}/src/platform/digest.cpp`） | 2 |
| **合计** | **260** |

目录普查口径（GOAL 用语）：`src/processing` 全目录 `.cpp` = 278 =（260 − 2 外部）+ temporal_timeline 独占 5 + run_history_core 3 + task_center 12（子代理 #1 复算精确闭合：三目标清单 ⊆ 目录普查，无孤儿文件，无跨目标重叠）。PR #2998 的 "261 TU" 与 #2999 的 "289 TU" 为当时快照。

## 3. `src/app/CMakeLists.txt` 现状（origin/master）

目标清单：

| Target | Type | Lines | 说明 |
|---|---|---|---|
| `sicnu_ui_language` | STATIC | :1 | 不动 |
| `sicnu_notification_core` | STATIC（+ALIAS Sicnu::notification_core） | :11 | 不动 |
| `sicnu_session_core` | STATIC（+ALIAS） | :44 | 不动 |
| `sicnu_qgis_display` | STATIC（+ALIAS） | :70 | 不动 |
| `sicnu_session_map` | STATIC（+ALIAS） | :137 | 不动 |
| `sicnu_app_component_bootstrap` | OBJECT | :187 | 不动 |
| `sicnu_geo_rs_shell` | STATIC EXCLUDE_FROM_ALL | :222 | **拆分对象** |
| `sicnu_geo_rs` | executable | :553 | 不动（仅 main.cpp + .qrc，已有 split-drift guard） |

`sicnu_geo_rs_shell` 直接 `.cpp`：主 `add_library` 块 **240** 个，另有条件性 `target_sources`：

| 来源 | 条件 | `.cpp` 数 |
|---|---|---:|
| 主 add_library 块（:222–:551） | 无条件 | 240（含 2 个外部 TU：`src/agent/mcp_server.cpp`、`src/agent/mcp_http_bridge.cpp`；资源 `.qrc` ×2 不计入 cpp） |
| `teaching/` | `target_sources`（无条件块，:662） | 5 |
| `durable_file_write.cpp` | `target_sources`（无条件块，:680） | 1 |
| `workbench/session_adapters.cpp` + `workbench/interactive_session.cpp` | `if(TARGET qgis_app_classify)`（:783） | 2 |
| `src/python/*.cpp` ×4 + `widgets/python_script_editor.cpp` | `if(SICNU_EMBED_PYTHON)`（:763） | 5 |

主块 240 个按子目录/家族分布：

| 目录/家族 | `.cpp` 数 |
|---|---:|
| 根 `main_window*.cpp`（11：主 + menus/docks/connections/vector/project/layers/view/misc/processing/workbench） | 11 |
| 根其他（plugin_shell_ui / layer_tree_menu / crs_presets / log_panel / qgis_app_facade / stac_client） | 6 |
| 外部（src/agent/mcp_server.cpp、mcp_http_bridge.cpp） | 2 |
| 向量编辑工具（qgsmaptooladdfeature…qgsmaptooltrimextendfeature 19 + qgsdisplayangle + qgspointmarkeritem + qgspointrotationitem） | 22 |
| 向量编辑基建（qgsfeatureaction / qgsguivectorlayertools / qgsclipboard / qgsundowidget / qgsmergeattributesdialog / qgsfixattributedialog / qgsattributetabledialog / qgssnappingwidget / qgssnappinglayertreemodel / qgsvariantdelegate / qgsdelattrdialog / qgsselectbyformdialog） | 12 |
| `workbench/` | 34 |
| `dialogs/` | 40（dialog_help_catalog、dialog_utils 已在 sicnu_session_map） |
| `shell/` | 14 |
| `session/` | 3 |
| `run_history/` | 3 |
| `maptools/` | 22（2 个注释掉的除外） |
| `map_tools/` | 4 |
| `vertextool/` | 3 |
| `selecttools/` | 3 |
| `widgets/` | 20（timeline_scrubber_widget 在 temporal_timeline） |
| `panels/` | 3 |
| `preview/` | 1 |
| `layout/` | 1 |
| `editing/` | 10 |
| `workflow/` | 7 |
| `pipeline/` | 7 |
| `visualanalytics/` | 6 |
| `experiment_studio/` | 3 |
| `cartography/` | 2 |
| `teaching_admin/` | 1 |
| **合计** | **240** |

`src/app` 全目录 `.cpp` 普查（353）= 上述 shell 直接源 240 + 条件源 13 + 既存独立目标（ui_language 1、notification_core 2、session_core 4、qgis_display 12、session_map 4、component_bootstrap 1、classification 25、georeferencer 32、obia 4、help 7、agent_ops 3、display 与根归属 qgis_display 的其余文件、temporal_timeline 拉走的 2 等）。

## 4. 外部链接面（backward-compat surface）

- `Sicnu::processing` **别名不存在**（`git grep "Sicnu::processing" -- src tests cmake` → 0 命中；子代理 #1 以 `git grep origin/master` 复核 → 0 次）；`sicnu_geo_rs_shell` 亦无 ALIAS。兼容性 = 保持目标名、目标类型（SHARED / STATIC EXCLUDE_FROM_ALL）与链接接口逐字不变。
- 链接 `sicnu_processing` 的外部 CMakeLists（提及 15 个，**实际链接 13 个文件 / 20 个 target**，子代理 #1 复算）：`src/agent`（sicnu_agent_core/ui/SHARED）、`src/analysis`（qgis_analysis）、`src/analysis/segmentation`、`src/app`（notification_core、shell、exe）、`src/app/classification`、`src/app/georeferencer`、`src/app/obia`、`src/cli`（3 个 exe）、`src/operators`、`src/plugins/framework`（2 target）、`src/plugins/processing`（processing_plugin）、`src/python/isolated`、`src/workflow`（sicnu_workflow_runtime）；`src/runtime`、`src/study/bridge`、根 CMakeLists 仅注释提及。tests/CMakeLists.txt 数百处链接（完整构建覆盖）。
- `sicnu_processing` 链接口（逐字保留）：PUBLIC `Qt6::Core Qt6::Gui Qt6::Xml qgis_core GDAL::GDAL sicnu_operators_core Sicnu::Platform`；PRIVATE `Sicnu::data sicnu_sdk sicnu_runtime Sicnu::Geospatial sicnu_run_history_core jsoncpp（或 JSONCPP fallback） OpenCV`；`WINDOWS_EXPORT_ALL_SYMBOLS ON`、`SICNU_SOURCE_DIR` define、install(TARGETS sicnu_processing …)。

## 5. 子域依赖方向取证（划分依据）

- `providers → algorithms` 头文件包含 96 处、`providers → framework` 1 处；`algorithms → providers` **0 处**（单向，providers 可安全独立成族）。
- `algorithms/{sar,temporal,registration}`：被根/sibling 算法文件引用的文件数 = **0/0/0**（独立叶子家族）；`algorithms/primitives` 被 sibling 引用 1 处（sar → primitives/dense_linalg.h），与根算法耦合 → primitives 并入 `rs_processing_algorithms`。
- `sar` 的 .cpp 包含根算法头（image_enhancement_streaming.h、nodata_utils.h）+ primitives + framework + gdal 头 → 方向 sar→根算法→{framework,gdal}，无环。
- `gdal/`、`tools/`、`contracts/`、`features/` 被目录外引用极少（0–6 处），随 framework 归组。

## 6. 裁剪配置现状（cmake/SicnuFeatureFlags.cmake）

`EXP_RS_DOMAIN_PROFILE`（CACHE STRING，STRINGS 属性 7 个取值，不新增）：

| Profile | foundation | display | raster_base | vector_base | preprocess | classification | spatial_analysis | extensions |
|---|---|---|---|---|---|---|---|---|
| `full`（默认） | ON | ON | ON | ON | ON | ON | ON | ON |
| `headless_science` | ON | **OFF** | ON | ON | ON | ON | ON | ON |
| `raster_only` | ON | ON | ON | **OFF** | ON | **OFF** | **OFF** | **OFF** |
| `vector_only` | ON | ON | **OFF** | ON | **OFF** | **OFF** | ON | **OFF** |
| `classification_focus` | ON | ON | ON | **OFF** | ON | ON | **OFF** | **OFF** |
| `spatial_focus` | ON | ON | ON | ON | **OFF** | **OFF** | ON | **OFF** |
| `minimal_foundation` | ON | **OFF** | **OFF** | **OFF** | **OFF** | **OFF** | **OFF** | **OFF** |

- 选项仅通过 (a) 可选插件 `EXCLUDE_FROM_ALL`（layer_tree_plugin / processing_plugin）与 (b) 生成 `${CMAKE_BINARY_DIR}/generated/sicnu_feature_flags.h` + `sicnu-feature-flags.json`（装配宿主运行期/编译期开关）生效；全部 CMake 目标在任何 profile 下都定义（SicnuModules 覆盖检查保持 100%）。
- 配置期不变式：FOUNDATION 恒 ON；PREPROCESS/CLASSIFICATION ⇒ RASTER_BASE；SPATIAL_ANALYSIS ⇒ RASTER_BASE 或 VECTOR_BASE。
- 构建入口：`linux-dev` preset（`CMakePresets.json`，binaryDir `.build/linux-dev`，Ninja，build preset 钉 `-j 2`，Debug -g1，ENABLE_TESTS=ON）。无 profile 专用 preset。
- 配置不变式检查（`cmake/SicnuDomains.cmake`）：11 个 `domain_*` 聚合目标（foundation/display/gui_all/raster_base/vector_base/preprocess/classification/spatial_analysis/extension/agent_headless/headless_all）；`domain_headless_all` 禁含 Qt6::Widgets/qgis_gui/qgis_core 目标（check_phase7 门禁）。

## 7. 基线构建（full profile）

- Configure：`cmake --preset linux-dev` → **exit 0**，`Generating done (53.3s)`；2 个既有 author warning（`src/cli/CMakeLists.txt:140`）；`sicnu-module-graph.json` 已生成。
- Full build：`flock /tmp/exp-rs-phase8-build.lock cmake --build --preset linux-dev`（Ninja -j2）→ 结果/耗时/步骤数见 EVIDENCE.md §P0-BUILD。

## 8. 既有门禁基线快照（拆分前）

| 脚本 | 基线退出码 | 备注 |
|---|---|---|
| `python3 scripts/dev/check_domain_targets.py` | **0**（PASS，"226 TUs across 9 OBJECT sub-targets in sicnu_agent_core, 9 domain_* targets"） | 拆分后必须仍 0 |
| `python3 scripts/dev/modules.py check` | **1（基线即红）**，108 个问题，全部为 "library target '…' is not in any module"（Phase 6/7 的 19+8 个 OBJECT 子目标及更早的 sicnu_agent_* 等未登记 modules.json） | **pre-existing**；本 track 只保持问题集不新增（delta=0），见 DECISIONS.md D-03 |
| `check_phase3/4/5/6/7` | 待逐个复跑（EVIDENCE.md §P5） | phase7 断言 domain_headless_all 无禁链 + `src/app/CMakeLists.txt` 的 bootstrap OBJECT 守卫存在——拆分时保持逐字不破坏 |
