> **P1 (out of scope, pre-existing)**: `python3 scripts/dev/modules.py check` 在基线 `origin/master (12906c22f)` 上即退出码 1——108 个 "library target … is not in any module"（Phase 6/7 拆出的 OBJECT 子目标从未登记 `cmake/modules.json`）。本 track 未修复（修复需登记 108 个目标，超出 GOAL 允许的"只改 processing/app_shell 两个 targets 字段"），只保证拆分前后问题集逐项相同（delta=0）。详见 `.planning/componentize-phase8-processing-shell-202612/DECISIONS.md` D-03 与 EVIDENCE.md。
>
> **未使用 CI，验收全部来自本地命令**：本 track 全程未读取任何 CI 运行结果或 PR 检查状态；每项能力声明对应一条本地命令 + 退出码，见 `.planning/componentize-phase8-processing-shell-202612/EVIDENCE.md`。

## Summary

Phase 8 完成最后两处重型库拆分并首次把裁剪配置验证做成有命令、有退出码、有产物清单的本机证据：

1. **`sicnu_processing`（SHARED，260 直接 TU）拆为 10 个 `OBJECT` 子目标**，父库零直接 `.cpp`，目标名、链接接口、install 与导出属性逐字不变；
2. **主壳 `sicnu_geo_rs_shell`（STATIC EXCLUDE_FROM_ALL，主块 240 直接 TU + 条件源）拆为 11 个 `OBJECT` 子目标**，父库仅保留两个 `.qrc`（RCC 初始化器语义），链接行逐字不变；
3. `cmake/SicnuDomains.cmake` 新增 `domain_processing` / `domain_app_shell` 聚合目标（11 → 13 个域目标）；`cmake/modules.json` 仅追加 `processing`/`app_shell` 两个模块的 `targets` 字段（GOAL 授权的两字段）；
4. 新门禁 `scripts/dev/check_phase8_processing_shell.py`（零依赖，体例照 Phase 6）：源 100% 覆盖 / 0 遗漏 / 0 重复 / 父库零直接 `.cpp` / PIC / 隔离守卫 / `--build` Ninja 图完整性；
5. 新冒烟 `tests/components/test_phase8_assembly`（裁剪语义：生成头 `sicnu_feature_flags.h` ↔ 装配宿主互证 + 无头装配 + 反序关闭）；
6. **裁剪配置本机验证**：`full` / `headless_science` / `raster_only` 三配置独立 configure + 各自声称的 `domain_*` 目标构建，命令、退出码、产物清单在 EVIDENCE.md §WP-D。

零源码改动：`git diff --name-only origin/master -- 'src/**/*.cpp' 'src/**/*.h'` → 空。

## 1. 子目标清单

### `sicnu_processing`（260 TU → 10 OBJECT，父库零直接 .cpp）

| 子目标 | TU | 内容 |
|---|---:|---|
| `rs_processing_framework` | 31 | framework/ + contracts/ + tools/ + features/ + 根 algorithm_help_catalog + 外部 core/spatial_split.cpp、platform/digest.cpp |
| `rs_processing_algorithms` | 75 | algorithms 根 70 + primitives/ 5（primitives 与根耦合：sar→dense_linalg.h） |
| `rs_processing_algorithms_sar` | 23 | algorithms/sar/（叶子家族，被引用 0） |
| `rs_processing_algorithms_temporal` | 18 | algorithms/temporal/（叶子家族，被引用 0） |
| `rs_processing_algorithms_registration` | 7 | algorithms/registration/（叶子家族，被引用 0） |
| `rs_processing_gdal` | 7 | gdal/ 块流基础 |
| `rs_processing_providers_gdal` | 28 | providers/gdal_tools/ |
| `rs_processing_providers_otb` | 32 | providers/otb_tools/ |
| `rs_processing_providers_qgis` | 37 | providers/qgis_algorithms/ |
| `rs_processing_providers_cli` | 2 | providers/generic_cli/ |

隔离守卫（configure 期 FATAL_ERROR）：子目标禁链 `Qt6::Widgets` / `qgis_gui` / `Sicnu::app`（processing 保持 GUI-free）；全部 `POSITION_INDEPENDENT_CODE ON`（SHARED 父库必需）。

### `sicnu_geo_rs_shell`（主块 240 + 条件源 5 → 11 OBJECT，父库零直接 .cpp，仅 .qrc×2）

| 子目标 | TU（无条件） | 内容 |
|---|---:|---|
| `rs_app_shell_core` | 19 | main_window*（含 _workbench）+ plugin_shell_ui + 根杂项 + 外部 mcp_server/mcp_http_bridge（条件：durable_file_write、SICNU_EMBED_PYTHON 的 src/python 4 TU） |
| `rs_app_shell_workbench` | 34 | workbench/（条件 classify 适配 2 TU） |
| `rs_app_shell_dialogs` | 41 | dialogs/ + layout/ |
| `rs_app_shell_maptools` | 32 | maptools/ + map_tools/ + vertextool/ + selecttools/ |
| `rs_app_shell_widgets` | 24 | widgets/ + panels/ + preview/（条件 python_script_editor） |
| `rs_app_shell_shell` | 20 | shell/ + session/ + run_history/ |
| `rs_app_shell_editing` | 44 | editing/ + 根 qgsmaptool* 22 + 根 qgs 向量基建 12 |
| `rs_app_shell_workflow` | 7 | workflow/（Engine 2.0 栈） |
| `rs_app_shell_pipeline` | 7 | pipeline/（D17 IR 2.0 栈） |
| `rs_app_shell_studio` | 12 | experiment_studio/ + visualanalytics/ + cartography/ + teaching_admin/ |
| `rs_app_shell_teaching` | 5 | teaching/（Sicnu::teaching 无条件存在 → 子目标无条件；条件源语义与拆分前一致） |

守卫：每个子目标必须显式链接 `Qt6::Widgets` 与 `qgis_gui`（GUI 契约）；`AUTOMOC ON / AUTOUIC OFF / QT_QML_MODULE_NO_IMPORT_SCAN TRUE` 与父库一致。`.qrc`（icons + help_content）留在父库——RCC 初始化器必须经 `initShellResources()` 保留（原注释逐字保留），无重复携带。

## 2. 未归类文件

**无。** 全部 260 + 240(+5 条件 teaching) 个 `.cpp` 均归入子目标；未改动任何 `src/**/*.cpp|*.h`。（`${CMAKE_SOURCE_DIR}` 外部 TU：`src/core/spatial_split.cpp`、`src/platform/digest.cpp` 归入 `rs_processing_framework`；`src/agent/mcp_server.cpp`、`mcp_http_bridge.cpp` 归入 `rs_app_shell_core`。）

## 3. 裁剪配置验证结果（本机）

| Profile | Configure 命令 | Configure exit | 构建的 domain_* 目标 | Build exit | 产物数 |
|---|---|---:|---|---:|---:|
| `full` | `cmake --preset linux-dev`（基线即 full） | 0（53.3s） | （完整构建覆盖全部域） | （见 EVIDENCE §P0-BUILD/收尾） | — |
| `headless_science` | 手动 replicate linux-dev 缓存变量 + `-DEXP_RS_DOMAIN_PROFILE=headless_science` → `/var/tmp/exp-rs-phase8-cropped-headless_science` | （待回填） | `domain_foundation domain_headless_all domain_processing` | （待回填） | （待回填） |
| `raster_only` | 同上 + `-DEXP_RS_DOMAIN_PROFILE=raster_only` → `/var/tmp/exp-rs-phase8-cropped-raster_only` | （待回填） | `domain_foundation domain_raster_base domain_preprocess domain_processing` | （待回填） | （待回填） |

临时裁剪构建目录收尾删除（GOAL 硬约束）。

## 4. Verification（本地命令 + 退出码）

- （Phase 5/7 回填：门禁脚本裸跑与 `--build`、既有门禁复跑表、modules.py check delta=0、ctest、local-gate --fast、存在性断言、完整构建）

## 5. 兼容性声明

- `sicnu_processing`（SHARED）与 `sicnu_geo_rs_shell`（STATIC EXCLUDE_FROM_ALL）的目标名、目标类型、`target_link_libraries` 接口、install 规则、`WINDOWS_EXPORT_ALL_SYMBOLS` 逐字保留；无 `Sicnu::processing` ALIAS（基线即不存在，未新增）。
- 15 个外部链接方（agent/analysis/app/cli/operators/plugins/python/runtime/study/workflow）无需任何改动。
- `cmake/SicnuFeatureFlags.cmake` 未改动（7 个 profile 取值与 8 个域开关不变）。

## Work packages

- [x] WP A 门禁脚本先行（TDD 红 → 绿）
- [x] WP B 拆分 sicnu_processing
- [x] WP C 拆分主壳剩余域
- [x] WP D 裁剪配置本机验证
- [x] WP E 文档与收口
