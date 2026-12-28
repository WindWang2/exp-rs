# SICNU GEO RS

Professional remote sensing analysis platform built on the QGIS engine. Pure C++ desktop app. Optional embedded Python console (`-DSICNU_EMBED_PYTHON=ON`).

## Features

- **Product Import:** Sentinel-2 / Landsat / MODIS product recognition with automatic sensor, band-role, wavelength, and calibration-metadata discovery (unified product importer)
- **Semantic Band Roles:** NDVI and friends resolve NIR/Red/SWIR by role (`SICNU_BAND_ROLE` metadata) instead of hard-coded band numbers; roles exposed to the Agent/MCP workspace
- **Radiometric Calibration:** DN → radiance / TOA reflectance / brightness temperature with automatic MTL/MTD metadata detection
- **QA / Cloud Masking:** `rs:qa_mask` (Landsat QA_PIXEL, Sentinel-2 SCL, generic bitmask) and `rs:apply_mask` (analysis-ready output with masked pixels set to NoData; same-CRS grids auto-align)
- **Atmospheric Correction:** DOS1, DOS2, QUAC with metadata-resolved coefficients
- **Geometric Processing:** Orthorectification (RPC/GCP + DEM), georeferencing with SIFT matching, reprojection with reference-grid alignment (`gdal:reproject` + `reference`)
- **Spectral Analysis:** NDVI, EVI, SAVI, NDWI, NDBI, MNDWI indices; spectral workbench — point/ROI mean spectra (wavelength-aware profile with FWHM), continuum-removal view, spectral library matching (SAM angle + SID with wavelength-aware resampling), spectrum export to library
- **Band Math:** Custom expression evaluation across raster bands
- **Change Detection:** Difference / ratio / normalized difference / CVA, Otsu / percentile / manual thresholds, morphological cleanup, area statistics, and post-classification comparison with a per-class transition matrix
- **Mosaic:** Raster mosaic with nodata handling
- **Image Enhancement:** Contrast stretch, spatial filtering, speckle filtering (SAR)
- **Image Fusion:** Brovey, IHS, PCA pan-sharpening
- **Terrain Analysis:** Slope, aspect, hillshade, roughness, TRI, TPI; hydrology (depression fill, flat resolution, D8/D∞ flow, accumulation, stream network with Strahler orders, watershed, outlets), viewshed/horizon (single & cumulative observers, curvature/refraction), solar terrain (shadow duration, hillshade series), landform (multiscale TPI, Weiss classes, geomorphons)
- **Classification:** NormalBayes, SVM, K-Means with cross-validation; held-out accuracy (kappa, confusion matrix), per-class metrics, class-imbalance warnings, model metadata sidecar
- **Hyperspectral:** MNF, PCA, SAM/SID classification, spectral unmixing, endmember extraction (PPI), RX anomaly detection, spectral resampling, continuum removal
- **OBIA:** Object-based image analysis with OTB MeanShift segmentation
- **Processing Toolbox:** 70+ algorithms (GDAL, OTB, QGIS native) over one shared Processing Registry — the same operators power the GUI, TaskCenter DAGs, CLI, and Agent/MCP
- **Temporal Workspace (ADR 0125):** temporal collections as first-class workspace records (`temporal:` agent tools + project persistence + workflow caching + provenance + remote COG data references) — streaming multi-temporal operators (`rs:temporal_summary`, `rs:temporal_composite`, `rs:temporal_index_series`, `rs:temporal_trend`, `rs:temporal_anomaly`, `rs:temporal_extract_series`) with a STAC ingestion seam and bounded `O(tile)` memory
- **EO Model Platform 10.0 (ADR 0148):** manifest `eo` truth layer (wavelength windows, enforced calibration preflight, CRS-family grid assumptions), canonical EO task vocabulary with task adapters `rs:classify` / `rs:change` / `rs:regress` (typed artifacts), manifest-driven morphology + probability calibration + preprocess offset, optional TensorRT / OpenVINO providers (default build unchanged), bounded cancellable detection NMS, and model-anchored provenance verification (`verifyProductAgainstModel`)
- **Model Runtime (ADR 0130):** one execution seam for raster AI models — manifest 4.0 identity (stable id, version, content digest), bounded session pool, deterministic cpu/cuda:N/auto devices, atomic tiled inference (labels/mask/confidence products, OOM ladder, 100k logical-extent bounds), detection decode to vector (NMS tile dedup, GPKG/GeoJSON/SHP), `rs:infer`/`rs:segment`/`rs:detect`/`rs:embedding` over the same path, failure-matrix tests, benchmark baseline
- **In-product Agent (vendored Pi):** the desktop copilot can run a packaged Node + locked Pi 1.5.2 sidecar; host tools are proxied through `AgentToolHost` (Task Center / approval / OutputCommitter). Native remains the default until the P5 visible Windows delivery. An optional stdio MCP server (`--mcp`) and the [Pi](https://pi.dev) CLI extension (`pi/exp-rs-spatial.ts`) remain available for external runtimes (ADR 0122) and must not be confused with the GUI host
- **Provenance:** derived-asset lineage in the Data Manager; every derived raster records source, operator, parameters, and time
- **Layer Properties:** Raster and vector layer dialogs with statistics
- **Measurement Tools:** Geodesic distance and area measurement
- **Identify Tool:** Click-to-query pixel/feature values
- **CRS Presets:** 39 common coordinate reference systems
- **Logging:** Unified logging with file output option

## Remote-Sensing Workflows

The desktop UI is task-centric: **导入产品 → 辐射定标 → QA 掩膜 → 大气校正 → 网格对齐/正射 → 应用掩膜 → 分析就绪 → 指数/分类/融合/变化检测 → 后分类比较 → 谱学分析 → 溯源**, with a reusable preprocessing DAG (`lab.preprocess.optical`: calibration → QA mask → atmospheric correction → apply mask → NDVI). The same operators run through the Processing Toolbox, TaskCenter workflows, the CLI, and the Agent/MCP interface.

## In-product Agent (Vendored Pi)

When the user selects Pi in the desktop copilot, a **vendored Pi**
runtime (`vendor/pi`, assembled by `pi/product-runtime`) runs the model
loop in a packaged Node process. Pi owns streaming, the tool
loop and conversation context. Qt owns credentials, i18n, workspace policy,
approval, Task Center execution, cancellation, verification and asset
delivery. Domain scientific sessions stay in
`src/agent_loop/scientific_agent_session.*` (ADR 0175). Current default
backend is still Native; Pi is an explicit dock choice until the P5
visible Windows package is accepted. Details:
`docs/development/pi-product-agent/`.

exp-rs also remains a spatial capability provider for *external* agent
runtimes ([ADR 0122](docs/adr/0122-pi-spatial-intelligence-layer.md)):

- **`pi/exp-rs-spatial.ts`** — a [Pi](https://pi.dev) CLI extension that
  spawns a **separate** `--mcp` process and bridges discovery, inspection,
  execution, workflows and models. That process is not the GUI tool host.
  See `pi/README.md`.
- **Spatial tools** (`spatial:raster_inspect`, `spatial:vector_inspect`,
  `spatial:list_models`) — fast read-only data understanding over one
  `SpatialTool` contract (`name/description/input_schema/execute/output_schema`).
- **Agent workflows** — the product host and the external MCP server both
  submit pipeline DAGs through a Task Center; only the product path uses
  the shared GUI instances.
- **Capability manifests** — `data/processing/algorithm_meta/*.json`
  (task/input/output/gpu/accuracy) and `models/*/model.json` (model runtime
  catalog; `rs:infer` accepts catalog names).

## Prerequisites

**一键安装所有依赖:**

```bash
sudo ./scripts/install_deps.sh
```

支持 Arch Linux, Ubuntu/Debian, Fedora, macOS (Homebrew)。

**已 Vendor 的依赖（无需安装）:**
- QGIS core/gui 源码 (32MB)
- ITK 5.4 (156MB)
- OTB 10 (97MB)
- nlohmann_json, spatialindex, poly2tri, lazperf, TinyXML
- Catch2 (测试框架，自动下载)

**需要系统安装的依赖:**

| 依赖 | 说明 |
|------|------|
| CMake 3.20+ | 构建系统 |
| Qt 6.8+ | GUI 框架 (Core, Gui, Widgets, Svg, Tools, Multimedia, Qml, QuickWidgets, 5Compat) |
| GDAL 3.4+ | 地理空间 I/O |
| PROJ 8+ | 坐标转换 |
| GEOS 3.10+ | 几何运算 |
| OpenCV 4.5+ | SIFT 匹配 + 分类 (可选) |
| SQLite3, ZLIB, LibZip, ZSTD | 标准系统库 |
| Protobuf, CURL, EXPAT, PCRE2 | 标准系统库 |
| QCA | Qt 加密架构 |
| BISON, FLEX | 构建工具 |
| Python 3 | 构建脚本；仅 `-DSICNU_EMBED_PYTHON=ON` 时链接运行时 |

## Build

X-DOC-01-F03: 仓库内严禁自建 `build` 目录；构建与测试统一走预设
（输出落在 `.build/<preset>`，并行上限 2 已内置于预设）：

```bash
cmake --preset linux-dev
cmake --build --preset linux-dev
ctest --preset linux-dev          # 可选：跑测试
./.build/linux-dev/sicnu_geo_rs
```

Windows 使用 `pwsh -File scripts/build.ps1 -Test`（见下）。

## Windows（离线机房部署）

Windows 是教学机房的一等目标：一键构建、一键实验、一键批改全班，全程可离线。

### Windows 先决条件

| 依赖 | 默认探测位置（`SICNU_*` 可覆盖） |
|------|--------------------------------|
| Visual Studio 2022（MSVC x64 工具集） | vswhere 自动定位 |
| CMake 3.20+ / Ninja | VS 自带 → `PATH` → `C:\Qt\Tools\Ninja` |
| Qt 6.8 (msvc2022_64) | `SICNU_QT_DIR`（默认 `C:\deps\Qt\6.8.0\msvc2022_64`） |
| vcpkg 依赖树（GDAL/QGIS/…） | `SICNU_VCPKG`、`SICNU_VCPKG_INSTALLED` |
| win_flex_bison | `SICNU_WINFLEXBISON` |
| QCA / Qt6Keychain | `SICNU_QCA_DIR`、`SICNU_KEYCHAIN_DIR` |

### Windows 一键构建与实验

```bat
scripts\windows\setup.cmd      rem 依赖检查 -> 配置 build-dev -> ninja -j2 构建
scripts\windows\run_lab.cmd    rem 离线跑实验1：生成示例 -> NDVI -> 自动批改
scripts\windows\grade_all.cmd D:\lab1_submissions ndvi_basics grades.csv
scripts\windows\check_mcp.cmd  rem `sicnu_geo_rs --mcp` stdio 发现握手自检
```

资源上限硬编码：`CMAKE_BUILD_PARALLEL_LEVEL=2`、`CTEST_PARALLEL_LEVEL=1`、
`ninja -j2`、`QT_QPA_PLATFORM=offscreen`。

### Windows 离线实验包（打包 / 校验 / 分发）

```bat
scripts\build_offline_bundle.cmd --build-dir build-dev
scripts\build_offline_bundle.cmd --verify dist\sicnu-lab-<version>
```

产出自包含的 `sicnu-lab-<version>\`（程序、确定性示例数据、批改规则、字体、
`RUN.cmd` / `GENERATE_SAMPLES.cmd` / `GRADE_ALL.cmd`、中文说明），带逐文件
SHA-256 清单与 250 MB 体积上限。离线运行时以 `--offline` / `SICNU_OFFLINE=1`
保证：任何远程请求都被类型化拒绝，不发出任何数据包；启动零网络调用。
详见 `docs/deployment/lab-offline.md` 与 `packaging/OFFLINE_BUNDLE.md`。

### With Tests

```bash
cmake --preset linux-dev        # ENABLE_TESTS=ON is the preset default
cmake --build --preset linux-dev
ctest --preset linux-dev        # preset pins -j1 and QT_QPA_PLATFORM=offscreen
```

**1,800+ Catch2 test cases** (see `ctest -N` for the live count) covering core algorithms, GDAL utilities, dialog UI, OBIA pipeline, TaskCenter DAG execution, the processing framework, and the spatial tool / MCP agent surface.
Headless CLI binary built at `sicnu_geo_rs_cli` with `--list` operator discovery and `--schema` inspection. The desktop binary doubles as a stdio MCP server (`sicnu_geo_rs --mcp`).

### Toolbox coverage gate

Processing Toolbox Phase 1 registers algorithms against a manifest-driven CI gate:

```bash
QT_QPA_PLATFORM=offscreen LD_LIBRARY_PATH=/usr/lib ctest -R test_toolbox_coverage --output-on-failure
```

Manifest: `data/processing/toolbox_manifest.json`. Generic CLI long-tail tools ship from `data/tools/custom/`.

### With Sanitizers (Debug)

```bash
cmake --preset sanitizer-debug   # ENABLE_TESTS=ON + ENABLE_SANITIZERS=ON, Debug
cmake --build --preset sanitizer-debug
ctest --preset sanitizer-debug
```

### Install

```bash
cmake --install . --prefix /usr/local
```

### Release archive

```sh
cmake --preset release-package
cmake --build --preset release-package
```

See [CPack release archives](packaging/CPACK.md) for output names, generator
selection, and runtime dependency requirements.

### With OTB (Vendored Segmentation & Classification)

```bash
./scripts/build_with_otb.sh .build/otb
# Or manually:
cmake -S . -B .build/otb -DENABLE_TESTS=ON -DSICNU_BUILD_OTB=ON -DCMAKE_BUILD_TYPE=Release
cmake --build .build/otb  # First build takes 30-45 minutes; preset cap is -j2, never -j$(nproc)
./scripts/bundle_otb_tools.sh "$PWD/.build/otb" "$PWD/.."   # stage tools/otb
```

ITK is built as static PIC libraries; OTB is built **shared** so composite CLI apps
(`TrainImagesClassifier`, etc.) share a single ApplicationEngine.

Point a normal (non-OTB) product build or CLI/tests at the bundle:

```bash
export SICNU_OTB_PATH="$PWD/.build/otb/tools/otb"
# optional if not using tools/otb/otbenv.profile:
export LD_LIBRARY_PATH="$PWD/.build/otb/lib:${LD_LIBRARY_PATH}"
source .build/otb/tools/otb/otbenv.profile   # sets OTB_APPLICATION_PATH, PATH, LD_LIBRARY_PATH
```

LibSVM / MuParserX are auto-vendored when missing from the system.

### AppImage

```bash
./packaging/build-appimage.sh
```

## Architecture

```
src/               Application + QGIS core/gui + processing
├── app/           Main window, dialogs, widgets
├── analysis/      Classification, georeferencing, segmentation
├── agent/         MCP server, LLM copilot, tool catalog, spatial tools
├── core/, gui/    QGIS libraries (vendored subset)
├── processing/    GDAL/OTB/QGIS providers + utilities + algorithm meta store
├── operators/     RSOperator framework + rs:/gdal:/otb:/opencv: operators + model catalog
└── …
pi/                Vendored in-product Pi runtime (`product-runtime/`) + external CLI MCP extension + knowledge base
models/            Model runtime catalog (models/*/model.json)
data/
├── processing/    Toolbox manifest + algorithm_meta/ capability sidecars (tracked)
├── tools/custom/  Generic CLI tool JSON (tracked)
└── samples/       Lab sample datasets
docs/              Design, architecture, ADRs (docs/adr/), labs, agent notes
refs/              Optional local refs: qgis/, boost/ (gitignored)
otb_ref/           Orfeo Toolbox v10 (CMake-coupled, stays at root)
itk_ref/           ITK 5.4 via git subtree (stays at root)
external/          Header-only / small vendored C++ deps
```

Full map: [docs/repo-layout.md](docs/repo-layout.md).

### Shared Utilities

- **MathUtils** (`src/processing/algorithms/math_utils.h`): Safe division, statistics computation, normalized difference — see [docs/math-utils.md](docs/math-utils.md)
- **GDAL I/O** (`src/processing/gdal/gdal_dataset_wrapper.h`): Dataset wrapper, GeoInfo extraction, batch output writing — see [docs/gdal-utils.md](docs/gdal-utils.md)
- **Dialog Base** (`src/app/dialogs/raster_processing_dialog_base.h`): Common UI for raster processing dialogs — see [docs/dialog-base-class.md](docs/dialog-base-class.md)
- **Cartography Design System** (`src/agent/mapspec`, `src/agent/cartography`): MapSpec 2.0 declarative map composition with design tokens, component/template libraries and compose → preflight → repair — see [docs/cartography/](docs/cartography/) (ADR 0130/0131)

### Vendored Libraries

| Directory | Source | Purpose |
|-----------|--------|---------|
| `src/core/`, `src/gui/` | QGIS (vendored subset) | Map engine, rendering |
| `otb_ref/` | OTB v10 | Segmentation, classification |
| `itk_ref/` | ITK v5.4 (git subtree) | Image processing foundation |
| `external/pdal_wrench/` | PDAL | LiDAR processing |

To upgrade ITK: `./scripts/update_itk.sh v5.4.1`

## License

GPL-2.0-or-later
