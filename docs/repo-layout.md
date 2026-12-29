# Repository layout

Canonical map after the 2026-07-19 reorganization (Approach A).  
Design note: [superpowers/specs/2026-07-19-repo-layout-reorg-design.md](superpowers/specs/2026-07-19-repo-layout-reorg-design.md).

## Modules

The build is organized as **modules** declared in [`cmake/modules.json`](../cmake/modules.json)
(51 modules, 6 layers: platform → foundation → engine → services → application → shell).
Each module owns one or more CMake library targets; dependencies point to the same or a lower
layer and the module graph is acyclic. `cmake/SicnuModules.cmake` validates the registry and the
actual link graph at configure time and adds one aggregate target `module_<name>` per module;
`scripts/dev/build_module.py <module>` builds a single module (and optionally its declared deps);
`scripts/dev/modules.py check` validates the registry. Each module also declares its public header
surface (`public_headers`, ADR 0218): a module may `#include` another module's header only when that
module declared it public; `scripts/dev/check_includes.py` is that gate (ctest `include_root_policy`),
while `scripts/dev/modules.py includes` stays the include-direction burn-down report.
The componentization phases (2–8) split dozens of libraries into `OBJECT`
sub-targets inside their modules, with parents that list no direct `.cpp`;
126 of them are registered in the owning module's `targets` (204 owned registry
targets in total). Six sub-targets are declared in `excluded_targets` with their
reason: the three `sicnu_suitability_{core,criteria,adapters}` (created via a
`foreach` loop with a variable target name, invisible to the text wiring parser
that backs `modules.py check`) and the three `sicnu_cli_{core,commands,io}`
(whose link set names ten modules absent from `cli.depends_on`; registering
them is blocked until that declaration is amended). The phase 2–7 splits are
each gated by a dedicated script, wired into the standing CTest entry
`phase_gates` (`tests/test_phase_gates.py`, LABELS SLOW — see
`scripts/dev/README.md`, "Standing gates"); the Phase 8 split of the two
heaviest libraries is gated by
`scripts/dev/check_phase8_processing_shell.py` and exposed as `domain_processing`
/ `domain_app_shell` aggregate build targets. The full map,
layer table and dependency graph live in [architecture/module-map.md](architecture/module-map.md).

## Root (keep lean)

| Path | Role |
|------|------|
| `README.md`, `CLAUDE.md`, `CONTEXT.md` | Project entry docs (context = domain glossary + ADR index) |
| `CMakeLists.txt`, `cmake/`, `cmake_templates/` | Build system |
| `src/` | Application + libraries (all C++) |
| `tests/` | Catch2 unit / integration tests |
| `pi/` | Pi agent-runtime adapter (ADR 0122): `exp-rs-spatial.ts` MCP bridge + `knowledge/` |
| `models/` | Model runtime catalog manifests (`models/*/model.json`; weights never committed) |
| `external/` | Small vendored third-party sources |
| `resources/`, `images/` | App + QGIS icon/resource packs |
| `data/` | Config manifests, lab samples, local large rasters |
| `.planning/` | Per-track planning records (`<track>/{GOAL,PLAN,FINAL_REPORT,…}.md`); tracked per-track via `.gitignore` allow-list |
| `docs/` | All documentation |
| `scripts/`, `tools/`, `packaging/` | Build helpers, sample generators, AppImage |
| `itk_ref/`, `otb_ref/` | ITK / OTB source (CMake `add_subdirectory`; stay at root) |
| `refs/` | Optional local reference trees (gitignored) |
| `vendor/` | Optional GDAL/PROJ/GEOS/Boost header trees (source only) |
| `build*`, `cmake-build/` | Out-of-source builds (**never commit**) |

## `docs/`

| Path | Role |
|------|------|
| `docs/adr/` | ADR ledger (one file per decision). The ledger has been deduplicated and renumbered since the early `0001`–`0145` era — `docs/adr/README.md` records the old→new mapping. `ls docs/adr` is the sole authority for the highest number in use; number new ADRs after it (X-DOC-01-F01: no hardcoded "highest" survives contact with the next ADR). |
| `docs/design/` | Product design (`DESIGN.md`), UI mockups (`ui/`) |
| `docs/architecture/` | QGIS/OTB implementation notes, phase reports |
| `docs/labs/` | Course / tutorial lab writeups |
| `docs/agent/` | Agent working memory (`task_plan`, `findings`, `progress`) |
| `docs/superpowers/` | Specs and implementation plans |
| `docs/*.md` | Shared utility docs (math-utils, gdal-utils, …) |

## `data/`

| Path | Tracked? | Role |
|------|----------|------|
| `data/processing/` | Yes | Toolbox coverage manifest + `algorithm_meta/` capability sidecars (ADR 0122) |
| `data/tools/custom/` | Yes | Generic CLI tool descriptors |
| `data/schemas/`, `data/pipelines/` | Prefer yes | Schemas / pipeline defs |
| `data/samples/` | Yes (small) | Lab rasters/vectors (was `samples_data/`) |
| Large ENVI/GF rasters under `data/` | No | Local-only; gitignored |

## `refs/` (local, gitignored)

| Path | Former name | Role |
|------|-------------|------|
| `refs/qgis/` | `qgis_ref/` | Full QGIS tree for reference / symbology XML |
| `refs/boost/` | `boost_ref/` | Optional Boost headers for OTB builds |

Runtime resolvers try `refs/qgis` first, then legacy `qgis_ref` and install `share/.../qgis_ref`.

## `src/` — data/display separation (Phase 1, ADR-0009)

| Path | Role |
|------|------|
| `src/data/` | `sicnu_data` — the project Data Manager: Data Asset identity, revision, leases, relocation, and GDAL/OGR source providers. Links `Qt6::Core` + `GDAL::GDAL` only; **no Qt Widgets / `qgis_gui`** (enforced by a CMake assertion). See `docs/superpowers/specs/2026-07-24-data-manager-architecture-spec.md`. Since arch-debt-layer2 it also holds the declarations lower layers share: the raster/GDAL I/O contract headers (`raster/`), the output-commit seam (`output_commit_seam.h`), the scientific numeric-domain vocabulary (`scientific_contracts.h`), the host↔module data-source probe seam (`providers/data_source_probe.h`), the raster value helpers shared by analysis, operators and processing (`raster/math_utils.h`, `raster/nodata_utils.h`), and the GDAL/OTB tool-path locator (`tool_path_manager.h`). |
| `src/app/display/` | `QgisDisplayManager` — owns Display Views and independent `QgsMapLayer`-backed Display Layers, one per presentation, each holding an Asset view lease. Built into `sicnu_qgis_display`. |
| `src/app/project_context.*` | `ProjectContext` — the per-project composition root owning one Data Manager + one Display Manager + the adoption safety net for legacy QGIS layers. |
| `src/app/data_project_serializer.*` | QGIS project (`.qgs/.qgz`) round trip: SICNU extension XML + standard-layer adoption. |
| `src/app/panels/data_manager_panel.*` | Data Manager asset-catalog dock, a read-only projection of asset snapshots, separate from the layer tree. |
| `src/app/active_view_host.*` | Active Display View host: open path / display asset on the active view (ex-LayerManager). |
| `src/agent/spatial_tools/` | Spatial Tool framework (ADR 0122): `SpatialTool` contract + registry + `spatial:` inspection/catalog tools; bridged into the Agent Tool Catalog by `SpatialToolProvider`. |
| `src/agent/mapspec/`, `src/agent/cartography/`, `data/cartography/` | MapSpec declarative cartography (ADR 0127/0130/0131): MapSpec 2.0 document model + compiler, design tokens, component/template registries, composition solver, preflight/repair quality gates; descriptors in `data/cartography/{tokens,components,templates}` (machine index `index.json`), docs in `docs/cartography/`. |
| `src/operators/framework/model_catalog.*` | Model runtime catalog (`ModelCatalog`) scanning `models/*/model.json`; `rs:infer` resolves catalog names. |
| `src/processing/framework/algorithm_meta_store.*` | Algorithm capability sidecar store (`AlgorithmMetaStore`) over `data/processing/algorithm_meta/*.json`. |

## `src/` — foundation & platform modules (8.x/9.0 tracks)

| Path | Role |
|------|------|
| `src/geospatial/` | `sicnu_geospatial` — Qt-free geospatial I/O foundation (ADR 0130/0134): canonical metadata, CRS policy, reader/writer contracts, certified format registry (`formats/`), COG validation (`cog/`), product adapters (`products/`), data doctor (`doctor/`), multidim semantics. |
| `src/geospatial/stac/` | Qt-free STAC client + item mapper (ADR 0130, superseding ADR 0050's `src/app/` placement; the Qt browser-dialog client remains `src/app/stac_client.*`). |
| `src/geospatial/remote/` | Remote I/O (ADR 0139): HTTP fetch, range cache (memory/disk), identity resolution + tokens, source validation. |
| `src/geospatial/util/` | Qt-free helpers: URI identity (`resource_uri`), time normalization, atomic FS writes. |
| `src/platform/` | `sicnu_platform` — Qt-free leaf: durable sidecar writes, `portable.h`, deterministic RNG helpers (`portable_random.h`), header-only `jsonio.h`. `digest.{h,cpp}` is the repository's single SHA-256 implementation (`sicnu::digest`, ADR 0218): compiled into each consuming target, never linked as a second implementation. |
| `src/operators/` | RSOperator framework: `framework/` (operator base, JSON params, operation logger, model catalog, atomic-provider seam) + `algorithms/` and `features/` (algorithm/feature contract declarations whose implementations live in processing) + `rs:` / `gdal:` / `otb:` / `opencv:` / `io:` operator families, `python/` (pybind bindings), `runtime/` (model inference: ONNX Runtime / OpenCV DNN / HTTP providers, tile inference). |
| `src/plugins/` | Plugin platform (ADR 0130 plugin lifecycle): lifecycle/adapter `framework/`, out-of-process `host/`, bundled `layer_tree/` + `processing/` plugins. |
| `src/runtime/` | Execution runtime: chunked tile pipeline (`chunk/`), GPU plane (`gpu/`), telemetry + fault registry (`observability/`), worker protocol (`worker/`). |
| `src/dataset/` | Dataset foundation (ADR 0134/0136): SQLite store for datasets/versions/samples/splits, label schemas, fingerprints, leakage/fold audits. |
| `src/experiment/` | Experiment foundation (ADR 0137/0138/0143): run identity/recording, metrics + evaluation, comparison, lineage + reproduction bundles, promotion. |
| `src/verification/` | Unified Scientific Verifier (ADR 0172): three-valued verdicts (`Pass`/`Fail`/`Indeterminate`) over declared expectations, so unavailable evidence never reads as success. Qt-free, QGIS-free, I/O-free; providers answer `Found`/`Missing`/`Refused`. Seven check families, closed 18-code table, content-addressed specs/reports, pack composition, teaching + agent renderers. Since ADR 0218 it is also the compiled home of the ADR 0172 experiment verifier (`sicnu::verify`: engine, spec/report serde, packs, levels) and of the shared verdict algebra `result_lattice`. |
| `src/sdk/` | Headless/plugin SDK (`exprs/`): plugin discovery/loader/registry with manifests/permissions/quotas, safe external-process spawn, IPC framing, CLI exit-code contract, workflow schema/builder. |

## Icons

The build reads `docs/design/ui/svg-icons/icons.qrc` alongside its SVGs, so icon
compilation works on Windows checkouts where `resources/icons` is a text link.

## What not to commit

- Any `build/`, `build-*`, `cmake-build/` tree
- `vendor/*-prefix/`, `vendor/src/`, `vendor/CMakeCache.txt`, linked binaries under `vendor/`
- Multi-GB `refs/`, root screenshots, `*.log`, `*.so`, `symbology-style.db`
