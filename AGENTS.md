# SICNU GEO RS: Canonical Agent Guidelines

**This file is the single source of truth for agent-facing project rules.**
`CLAUDE.md` and `.agents/AGENTS.md` are reference shims that point here —
edit this file, not the shims. Pure C++ Remote Sensing analysis platform
built on the QGIS engine.

---

## 1. Build Discipline (binding on every agent)

1. **严禁在仓库内新建 `build`、`build-*` 或 `cmake-build-*` 目录**；所有构建与测试必须通过统一预设完成：
   * Linux: `cmake --preset linux-dev && cmake --build --preset linux-dev && ctest --preset linux-dev`
   * Windows: `pwsh -File scripts/build.ps1 -Test`
   * All output lands in `.build/<preset>` inside the worktree — never anywhere else.
2. **多分支并行开发必须使用 `git worktree`** 建在父目录下（`git worktree add ../<name> <branch>`），严禁重复 `git clone` 整个仓库。ccache shares hits across worktrees because paths stay relative-consistent under `$HOME/projects`.
3. **安全红线**：严禁在 worktree 内创建 Windows 目录联接（Junction），严禁自动执行 `git worktree remove --force` 或跨目录删除操作。
4. **新增第三方依赖必须使用项目既定的包管理清单**（`vcpkg.json` manifest mode），禁止随意使用 `FetchContent` 在构建目录内拉取编译大型外部库。(The pre-existing Catch2 fetch for tests is grandfathered; do not extend the pattern.)

## 2. Quick Commands

*   **Configure:** `cmake --preset linux-dev` (Windows: handled by `scripts/build.ps1`; presets require CMake ≥ 3.25 — schema v6)
*   **Build:** `cmake --build --preset linux-dev` — parallelism cap 2 is pinned in the preset (`CMAKE_BUILD_PARALLEL_LEVEL=2` semantics); `-j$(nproc)` is forbidden (shared 16-core / 62 GB host, parallel epics; drop to `-j1` when RSS > 70% or load > 1.5× cores)
*   **Launch:** `./.build/linux-dev/sicnu_geo_rs`
*   **Test (targeted first):** `ctest --preset linux-dev -R <family>` — the preset already pins `-j1` and `QT_QPA_PLATFORM=offscreen`; manual runs inside `.build/linux-dev` need `QT_QPA_PLATFORM=offscreen`
*   **Legacy resource-safe wrapper:** `scripts/build.sh` (selftest/doctor/configure/build/test/smoke) accepts `--build-dir`/`--preset` and keeps the failure-log discipline.

## 3. Behavioral Rules (Karpathy guidelines, binding)

> **Unattended mode** (`/goal` with `autonomy=full`): where a guideline below says to surface options or clarify, write the options and the taken default into `.planning/<slug>/DECISIONS.md` instead of asking the user.

### 3.1 Think Before Coding
- **Surface Assumptions & Tradeoffs**: State explicit assumptions before writing code. If multiple architectural options or interpretations exist, present them explicitly rather than choosing silently.
- **Push Back on Complexity**: If a simpler design exists, point it out. Name any ambiguities and clarify before modifying code.

### 3.2 Simplicity First (YAGNI)
- **Minimum Code**: Write the minimum amount of code necessary to solve the exact problem.
- **No Speculative Flexibility**: Do not add unrequested abstractions, extra parameters, extension points, or hypothetical error handling.
- **Conciseness Target**: If an implementation can be done cleanly in 50 lines, do not write 200 lines.

### 3.3 Surgical Changes
- **Local Isolation**: Touch only the lines directly required for the task.
- **No Unrelated Churn**: Do not "clean up", reformat, or refactor adjacent, unrelated code, comments, or headers.
- **Style Alignment**: Match existing project C++20 / Qt 6 coding conventions exactly (`CMAKE_CXX_STANDARD 20`, `CMakeLists.txt`).
- **Orphan Cleanup**: Only delete unused variables/headers/functions that *your* changes rendered obsolete.

### 3.4 Goal-Driven Execution & Verification
- **Verifiable Success Criteria**: Every change must be backed by reproducible verification steps (e.g., unit tests, build targets).
- **Verification Loop**: Never declare a task complete without running CMake build and Catch2 unit test verification suites to ensure 100% green builds.

## 4. Codebase Architecture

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
*   `docs/`: Design, architecture, ADR ledger, labs, agent notes, specs/plans (`docs/superpowers/` holds historical design docs). The ledger has been deduplicated twice — goal-01 (2026-12, 33 renumbered duplicates → 0179–0211) and the docs-adr-ledger-truth track (2026-12-27, the 0213 collision: session-resilience renumbered to 0219) — and `docs/adr/README.md` records the old→new mapping, the reserved-unused gaps (0215, 0216) and the complete index. As of that track the top number is 0221 and the next free number is 0222. Treat `ls docs/adr` (or that README) as the authority, not any index — X-DOC-01-F01: any hardcoded "current top number" in documentation goes stale the moment a new ADR lands, so before numbering a new ADR list the directory and take the next number after the highest file present. `python scripts/dev/check_adr_ledger.py` verifies numbering uniqueness, index completeness and link health in one command.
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

## 5. Language

Application and native algorithm modules use C++20. Optional Python SDK/plugin workers and managed agent script tasks execute in external Python processes; the GUI does not embed Python. Managed agent tasks use the fixed dependency profile, Task Center, ExternalProcess and transactional asset delivery described in `docs/python/agent-execution.md`. `pi/exp-rs-spatial.ts` is an external TypeScript Pi-extension adapter (ADR 0122), never compiled into or loaded by the C++ application.

## 6. Coding Style & Standards

1.  Implement application and native algorithm modules in C++20. Python is allowed for SDK/plugins and optional managed external script tasks; keep scheduling, permissions and asset publication in the native host.
2.  Follow QGIS coding conventions for consistency with vendored QGIS source.
3.  Use Qt6 APIs (QMainWindow, QGraphicsView, QWidget, etc.).
4.  Thread safety: QGIS rendering uses background threads via QgsMapRendererJob.

## 7. Skills

Project skills live under `.agents/skills/` (zcode reads this directory). `.claude/skills/` carries a byte-identical copy of those 39 plus vendor skills that exist only on the Claude Code side. Mirror state and the one-sidedness rules: `review/SKILL_MIRROR.md`. Prefer project skills for engineering workflows (`tdd`, `implement`, `to-spec`, `code-review`, `ocr-review`, …).

Additional vendor skills (provenance = the upstream repos cited inline; no local vendor directory exists):

* **Qt AI skills** ([TheQtCompanyRnD/agent-skills](https://github.com/TheQtCompanyRnD/agent-skills)): `qt-cpp-review`, `qt-qml-review`, `qt-qml`, `qt-ui-design`, `qt-cmake-project`, `qt-cpp-docs`, `qt-qml-docs`, `qt-qml-test`, `qt-qml-test-run`, `qt-qml-profiler`, `qt-figma-token-extraction`, `qt-figma-component-generation`.
* **frontend-design** ([anthropics/claude-code](https://github.com/anthropics/claude-code) plugin): distinctive UI/visual design guidance.
* **open-code-review-delegate** ([alibaba/open-code-review](https://github.com/alibaba/open-code-review), Apache-2.0, v1.14.9): delegation-mode review skill, mirrored on both sides. Requires the `ocr` CLI (`npm install -g @alibaba-group/open-code-review`); no separate LLM provider is needed — OCR selects files and resolves its ruleset, the host agent reviews with its own model. The native-mode sibling (`open-code-review`) is intentionally not vendored because it needs its own provider key.

## 8. UI theme & desktop architecture (Canopy Lab)

* Light: `resources/styles.qss` (default, Fusion + QSS).
* Dark: `resources/styles-dark.qss` (Preferences → Theme, or `preferences/theme=dark`).
* Desktop information architecture, schema-form contract, task/result UX
  contract and extension rules: [docs/ui-architecture.md](docs/ui-architecture.md).
* C++ design tokens: `src/app/design_tokens.h` (`SicnuUi::Tokens`) — keep in
  sync with the QSS token headers (`test_theme_selector_parity` enforces it).

## 9. Agent infrastructure

### Issue tracker

GitHub Issues on `WindWang2/exp-rs` via `gh` CLI. See [docs/agents/issue-tracker.md](docs/agents/issue-tracker.md).

### Triage labels

Default vocabulary: `needs-triage`, `needs-info`, `ready-for-agent`, `ready-for-human`, `wontfix`. See [docs/agents/triage-labels.md](docs/agents/triage-labels.md).

### Domain docs

Single-context layout: root `CONTEXT.md` + `docs/adr/` (created lazily by domain-modeling skills). See [docs/agents/domain.md](docs/agents/domain.md).
