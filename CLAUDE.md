# SICNU GEO RS: Developer Guidelines

Pure C++ Remote Sensing analysis platform built on the QGIS engine.

## Quick Commands

*   **Configure:** `cmake --preset dev-default` (presets in `CMakePresets.json`; build dir `build-dev/`; presets require CMake ≥ 3.21 — schema v3 — while the project itself declares 3.20, so on CMake 3.20 configure without presets via `cmake -S . -B build-dev`)
*   **Build:** `cmake --build build-dev -j2` — parallelism cap 2 (`CMAKE_BUILD_PARALLEL_LEVEL=2`); `-j$(nproc)` is forbidden (shared 16-core / 62 GB host, parallel epics; drop to `-j1` when RSS > 70% or load > 1.5× cores)
*   **Launch:** `./build-dev/sicnu_geo_rs`
*   **Test (targeted first):** `ctest -R <family> -j1` with `QT_QPA_PLATFORM=offscreen`, run inside the build dir

## Codebase Architecture

See [docs/repo-layout.md](docs/repo-layout.md) for the full directory map.

*   `src/app/main.cpp`: Pure C++ Qt6 desktop application (QgisDesktopWindow).
*   `src/core/`: QGIS core library — layers, rendering, CRS, geometry, providers, expressions.
*   `src/gui/`: QGIS GUI library — map canvas, map tools, layer tree, dialogs.
*   `src/analysis/`: Analysis libraries — classification, georeferencing, segmentation.
*   `src/agent/`: AI Agent infrastructure — MCP server, LLM copilot, unified Agent Tool Catalog (`tool_catalog/`), spatial tools (`spatial_tools/`, ADR 0122: `spatial:raster_inspect`, `spatial:vector_inspect`, `spatial:list_models`). STAC: canonical client lives in `src/geospatial/stac/` (ADR 0130, superseding ADR 0050's `src/app/` placement); the Qt browser-dialog client remains at `src/app/stac_client.*`.
*   `src/processing/`: Processing framework — algorithms, GDAL wrappers, providers, Tool Call Dispatcher, Task Center, algorithm capability sidecar store (`framework/algorithm_meta_store.*`). Toolbox coverage manifest: `data/processing/toolbox_manifest.json`; algorithm capability sidecars: `data/processing/algorithm_meta/*.json`; Generic CLI tools: `data/tools/custom/*.json`.
*   `src/operators/`: RSOperator framework (`framework/`, incl. the model runtime catalog `model_catalog.*`) + `rs:` / `gdal:` / `otb:` / `opencv:` operator families, plus `io:` (geospatial I/O operators), `python/` (pybind bindings) and `runtime/` (model inference: ONNX Runtime / OpenCV DNN / HTTP providers, tile inference).
*   `src/geospatial/`: Qt-free geospatial I/O foundation (ADR 0130/0134) — canonical metadata, CRS policy, reader/writer contracts, certified format registry (`formats/`), COG validation (`cog/`), product adapters (`products/`), data doctor (`doctor/`), STAC client (`stac/`), remote fetch + range cache (`remote/`, ADR 0139), URI/hash/fs helpers (`util/`).
*   `src/runtime/`: Execution runtime — chunked tile pipeline (`chunk/`), GPU plane (`gpu/`), telemetry + fault registry (`observability/`), worker protocol (`worker/`).
*   `src/dataset/`: Dataset foundation — SQLite store for datasets/versions/samples/splits, label schemas, fingerprints, leakage/fold audits (ADR 0134/0136).
*   `src/experiment/`: Experiment foundation — run identity/recording, metrics + evaluation, comparison, lineage + reproduction bundles, promotion (ADR 0137/0138/0143).
*   `src/sdk/`: Headless/plugin SDK (`exprs/`) — plugin discovery/loader/registry with manifests/permissions/quotas, safe external-process spawn, IPC framing, CLI exit-code contract, workflow schema/builder.
*   `src/plugins/`: Plugin platform (ADR 0182 plugin lifecycle) — lifecycle/adapter `framework/`, out-of-process `host/`, bundled `layer_tree/` + `processing/` plugins.
*   `pi/`: Pi agent-runtime adapter (ADR 0122) — `exp-rs-spatial.ts` spawns the binary with `--mcp` and bridges MCP tools as Pi tools; `pi/knowledge/` holds the agent algorithm-selection guide.
*   `models/`: Model runtime catalog manifests (`models/*/model.json`); `rs:infer` resolves catalog names to weight paths.
*   `src/native/`: Platform-native integration (Linux/macOS/Windows).
*   `src/ui/`: Qt Designer .ui form files.
*   `external/`: Vendored C++ dependencies (nlohmann_json, spatialindex, poly2tri, lazperf).
*   `data/samples/`: Lab / tutorial sample datasets.
*   `docs/`: Design, architecture, ADR ledger (`docs/adr/0001`–`0145`, lazily created by domain-modeling skills), labs, agent notes, specs/plans (`docs/superpowers/` holds historical design docs).
    *   **Superseding note (goal-01 foundation-hardening, 2026-12):** the ADR range above is stale. The ledger has been deduplicated — every number is unique again, the current top number is `0211`, and `docs/adr/README.md` records the old→new mapping for the 33 renumbered duplicates. Treat `ls docs/adr` (or that README) as the authority, not any index. New ADRs start at `0212`.
*   `refs/qgis/`, `refs/boost/`: Optional local reference trees (gitignored).
*   `itk_ref/`, `otb_ref/`: ITK / OTB source at repo root (CMake-coupled).
*   `src/app/`: Application shell — see [P0–P5 refactor spec](docs/superpowers/specs/2026-07-03-refactor-sprint-design.md) for module map:
    *   `main_window.cpp` — constructor, `setupUi`, `setupMapCanvas`
    *   `main_window_menus.cpp` — menu / toolbar / status bar
    *   `main_window_docks.cpp` — dock panels
    *   `main_window_connections.cpp` — signals, canvas state, layer tree events
    *   `main_window_view.cpp` — zoom, pan, measure, Georeferencer
    *   `main_window_vector.cpp` — vector editing
    *   `main_window_project.cpp` — project I/O, STAC browser
    *   `main_window_layers.cpp` — layers, identify results
    *   `main_window_misc.cpp` — preferences, help, panel layout
    *   `main_window_processing.cpp` — RS processing dialog slots
    *   `main_window_workbench.cpp` — Workbench shell wiring (WorkbenchHost / SelectionContext / CommandRegistry, ADR 0179 unified shell + ADR 0134 workbench command model)
    *   `dialogs/raster_processing_dialog_base.{h,cpp}` — shared async dialog lifecycle

## Language

Application and native algorithm modules use C++20. Optional Python SDK/plugin workers and managed agent script tasks execute in external Python processes; the GUI does not embed Python. Managed agent tasks use the fixed dependency profile, Task Center, ExternalProcess and transactional asset delivery described in `docs/python/agent-execution.md`. `pi/exp-rs-spatial.ts` is an external TypeScript Pi-extension adapter (ADR 0122), never compiled into or loaded by the C++ application.

## Coding Style & Standards

1.  Implement application and native algorithm modules in C++20. Python is allowed for SDK/plugins and optional managed external script tasks; keep scheduling, permissions and asset publication in the native host.
2.  Follow QGIS coding conventions for consistency with vendored QGIS source.
3.  Use Qt6 APIs (QMainWindow, QGraphicsView, QWidget, etc.).
4.  Thread safety: QGIS rendering uses background threads via QgsMapRendererJob.

## Skills

Project skills live under `.agents/skills/` (zcode reads this directory). `.claude/skills/` carries a byte-identical copy of those 37 plus vendor skills that exist only on the Claude Code side. Mirror state and the one-sidedness rules: `review/SKILL_MIRROR.md`. Prefer project skills for engineering workflows (`tdd`, `implement`, `to-spec`, `code-review`, …).

Behavioral rules for agents: `.agents/AGENTS.md` (zcode reads it; keep it consistent with this file).

Additional vendor skills (provenance = the upstream repos cited inline; no local vendor directory exists):

* **Qt AI skills** ([TheQtCompanyRnD/agent-skills](https://github.com/TheQtCompanyRnD/agent-skills)): `qt-cpp-review`, `qt-qml-review`, `qt-qml`, `qt-ui-design`, `qt-cmake-project`, `qt-cpp-docs`, `qt-qml-docs`, `qt-qml-test`, `qt-qml-test-run`, `qt-qml-profiler`, `qt-figma-token-extraction`, `qt-figma-component-generation`.
* **frontend-design** ([anthropics/claude-code](https://github.com/anthropics/claude-code) plugin): distinctive UI/visual design guidance.

## UI theme & desktop architecture (Canopy Lab)

* Light: `resources/styles.qss` (default, Fusion + QSS).
* Dark: `resources/styles-dark.qss` (Preferences → Theme, or `preferences/theme=dark`).
* Desktop information architecture, schema-form contract, task/result UX
  contract and extension rules: [docs/ui-architecture.md](docs/ui-architecture.md).
* C++ design tokens: `src/app/design_tokens.h` (`SicnuUi::Tokens`) — keep in
  sync with the QSS token headers (`test_theme_selector_parity` enforces it).

## Agent skills

### Issue tracker

GitHub Issues on `WindWang2/exp-rs` via `gh` CLI. See `docs/agents/issue-tracker.md`.

### Triage labels

Default vocabulary: `needs-triage`, `needs-info`, `ready-for-agent`, `ready-for-human`, `wontfix`. See `docs/agents/triage-labels.md`.

### Domain docs

Single-context layout: root `CONTEXT.md` + `docs/adr/` (created lazily by domain-modeling skills). See `docs/agents/domain.md`.
