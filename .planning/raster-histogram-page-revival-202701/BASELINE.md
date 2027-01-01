# BASELINE — raster-histogram-page-revival-202701

Captured: 2027-01-02, worktree off `origin/master` = `5dcd616996c4d7d0c1650299bb3af3906618c515`.
GOAL baseline was `6d6d8ddb9` (2027-01-01).

## Commits since GOAL baseline

```
$ git log --oneline 6d6d8ddb9..origin/master
5dcd616996 Merge pull request #3053 from WindWang2/track/ui-status-truth-20270101
ad507c5c9b fix(ui): stop success messages that fire before the work succeeds
0906310c7e Merge pull request #3052 from WindWang2/track/ocr-defect-pass-20270101
32ed557030 fix: close the Open Code Review defect pass
```

None touch `src/gui/raster/`, the stub file, or the histogram surface. Startup
condition satisfied: track 01 material already merged into master (master builds
green at merge heads per merged-PR flow; full build verified locally below).

## gh auth & open PRs

`gh auth status` → logged in as WindWang2 (keyring). Linux host — no APPDATA
workaround needed. Open PRs:

| PR | head | title | Mission overlap |
| --- | --- | --- | --- |
| #3054 | `zcode/autosave-background-write-202701` | feat(session): 自动保存不再占用界面线程…（ADR 0226） | none (autosave/session) |

### OWNED_BY_OPEN_PR (PR #3054 files)

`docs/adr/0224-product-contract-rulings-2026-12.md`, `docs/adr/0226-autosave-background-write.md`, `docs/adr/README.md`, `docs/development/master-residuals.md`, `docs/development/session-resilience.md`, `docs/USER_GUIDE.en.md`, `docs/USER_GUIDE.md`, `.gitignore`, `.planning/autosave-background-write-202701/**`, `resources/translations/sicnu_zh_CN.ts`, `scripts/dev/check_phase8_processing_shell.py`, `src/app/CMakeLists.txt`, `src/app/main_window.cpp`, `src/app/main_window.h`, `src/app/session/autosave_writer.cpp`, `src/app/session/autosave_writer.h`, `src/processing/providers/qgis_algorithms/algorithms/raster/raster_calculator.cpp`, `src/processing/providers/qgis_algorithms/algorithms/remote_sensing/band_math_algorithm.cpp`, `tests/CMakeLists.txt`, `tests/test_autosave_background.cpp`, `tests/test_session_window_wiring.cpp`

Shared-with-this-track paths (rebase-conflict candidates): `.gitignore`,
`tests/CMakeLists.txt`, `docs/USER_GUIDE.md`, `docs/USER_GUIDE.en.md`,
`docs/development/master-residuals.md`, `resources/translations/sicnu_zh_CN.ts`.
PR #3054 covers ≪ 50% of this track's Mission → proceed.

## (a) QgsRasterHistogramWidget users inventory

`git grep -n 'QgsRasterHistogramWidget\|mHistogramWidget' -- src tests` → 3 files, no test users:

| Site | Uses |
| --- | --- |
| `src/gui/raster/qgsrasterlayerproperties.h:237` | member decl `QgsRasterHistogramWidget *mHistogramWidget = nullptr;` |
| `src/gui/raster/qgsrasterlayerproperties.cpp:338` | capability guard disables page (provider lacks Size) |
| `…properties.cpp:427-431` | ANTIGRAVITY block: `mHistogramWidget = nullptr;` + hide/disable page |
| `…properties.cpp:600-601` | `helpPage` property on `mOptsPage_Histogram` |
| `…properties.cpp:748-751` | `mHistogramWidget->setRendererWidget( rendererName, mRendererWidget )` (sync after renderer switch) |
| `…properties.cpp:809-814` | `sync()`: provider lacks Size → delete page + widget |
| `…properties.cpp:1191-1200` | `optionsStackedWidget_CurrentChanged`: `setActive( true/false )` on page enter/leave |
| `src/gui/antigravity_codeeditor_stubs.cpp:978-1004` | stub definitions (see §b) |
| `src/gui/raster/qgsrasterhistogramwidget.{h,cpp}` | the real Qwt-based class itself |

Members actually called by users: **ctor, setRendererWidget, setActive** (+ delete
via parent). `apply()` is declared/overridden but never invoked for the raster
dialog; all other members (`histoSaveAsImage, computeHistogram, histoAction,
setSelectedBand, refreshHistogram, mSaveAsImageButton_clicked,
cboHistoBand_currentIndexChanged, applyHistoMin/Max, btnHistoMin/Max_toggled,
histoPickerSelected(Qwt5), histoActionTriggered, updateHistoMarkers,
btnHistoCompute_clicked`) have zero callers.

## (b) Why two definitions coexist; which one links

- `src/gui/CMakeLists.txt:22` — `raster/qgsrasterhistogramwidget.cpp` sits in the
  upstream `QGIS_GUI_SRCS` baseline list.
- `src/gui/CMakeLists.txt:1929-1937` — `antigravity_remove_checked(QGIS_GUI_SRCS …
  raster/qgsrasterhistogramwidget.cpp)` removes it from compilation (fail-fast
  drift guard: FATAL_ERROR if the baseline list no longer contains the item).
- `src/gui/CMakeLists.txt:2005` — `list(APPEND QGIS_GUI_SRCS
  antigravity_codeeditor_stubs.cpp)` adds the stub TU, which defines **empty
  bodies** for the ctor + all ~19 members of `QgsRasterHistogramWidget`
  (`src/gui/antigravity_codeeditor_stubs.cpp:978-1004`).
- The header `raster/qgsrasterhistogramwidget.h` (in `QGIS_GUI_HDRS`, line 1579)
  compiles without Qwt because **stub Qwt headers** live in `src/stubs/qwt/`
  (`qwt_plot.h` declares `QwtPlot : QFrame` with empty methods,
  `plotLayout() { return nullptr; }`; `QwtDoublePoint` = `QPointF` typedef), and
  tests/`src/gui` include dirs carry `${CMAKE_SOURCE_DIR}/src/stubs`.
- Net effect: exactly one compiled definition exists per member — the **stub**
  (`antigravity_codeeditor_stubs.cpp.o`). The real `.cpp` never compiles. Creating
  the widget yields an empty `QgsMapLayerConfigWidget` shell (the "corrupted
  object" of the ANTIGRAVITY comment) because the entire drawing/logic body is
  absent.
- "两份定义" in the GOAL therefore means: real implementation (source present,
  never compiled) **and** stub (compiled, linked) both present in the tree.

## (c) Histogram page creation & links in the properties dialog

- Page content (`src/ui/qgsrasterlayerpropertiesbase.ui:1001-1061`):
  `mOptsPage_Histogram` → `scrollArea_6` → `mHistogramGrpBx` → **`mHistogramStackedWidget`**
  (empty QStackedWidget — the widget gets `addWidget`-ed here in upstream QGIS).
- Upstream construction site is today's ANTIGRAVTY block (:423-431); capability
  guard at :332-338 keeps the page disabled when the provider has no Size;
  `sync()` (:809-814) deletes the page when Size is lost; page-switch
  `optionsStackedWidget_CurrentChanged` (:1191-1200) drives `setActive`.
- `.ui` files are **globbed** in `src/ui/CMakeLists.txt` (`file(GLOB QGIS_UIS …)`),
  so `src/ui/qgsrasterhistogramwidgetbase.ui` keeps generating its header even
  after the class is gone — unused, harmless (DECISIONS D-4).

## (d) Existing stats retrieval

- No background computation exists for the raster properties dialog: everything
  (metadata, style-page min/max via `QgsRasterMinMaxWidget`, `qgsmultibandcolorrendererwidget`)
  runs synchronously on the GUI thread. The only threaded pattern in
  `src/gui/raster` is `QgsPalettedRendererClassGatherer : QThread`
  (`qgspalettedrendererwidget.h:43`) with a `QgsRasterBlockFeedback` member and
  `stop() → cancel() + wait()` semantics.
- Provider interfaces to use (autonomy default 1): `QgsRasterInterface::bandStatistics`
  (`src/core/raster/qgsrasterinterface.h:358`, chunked block loop, cached in
  `mStatistics` behind `mStatisticsMutex`, `QgsRasterBandStats` = elementCount /
  minimumValue / maximumValue / mean / stdDev) and `QgsRasterInterface::histogram`
  (`qgsrasterinterface.h:393`, cached `mHistograms`, `QgsRasterHistogram` =
  histogramVector / nonNullCount / minimum / maximum / binCount / valid;
  NULL/NoData cells skipped; per-block `feedback->isCanceled()` checks; min/max
  widened by 0.1×binWidth to keep rounding out of the bin edges).

## (e) QPainter histogram references

- **App layer** `src/app/widgets/histogram_widget.{h,cpp}` (965 lines;
  `HistogramWidget`, read-only reference — `src/gui` must not include `src/app`):
  `paintEvent` → `drawChart/drawAxes/drawBars/drawHandles/drawPiecewiseCurve/drawStats`,
  dedicated bounded `QThreadPool` (analysisThreadPool), Photoshop-style cutoff
  handles + piecewise stretch. Take: paintEvent decomposition + axes/bars drawing
  style; leave stretch machinery out (out of scope, DECISIONS D-8).
- **GUI layer** `src/gui/qgshistogramwidget.{h,cpp}` (`QgsHistogramWidget`,
  vector-only; its Qwt `.cpp` is also on the antigravity_remove_checked list):
  settings entries, layer/field/exp source, `refreshValues`→`refresh` flow.
  Take: widget-level API shape (setLayer/refresh pattern), not its Qwt plot body.

## Build constraints (Phase 7 OBJECT split)

- New `raster/*` sources are routed by the first-match foreach in
  `src/gui/CMakeLists.txt` (~line 2044): `^(raster|vector|ogr|mesh|pointcloud|tiledscene|vectortile)/`
  → `RS_GUI_RASTER_VECTOR_DIALOGS_SRCS` → OBJECT target `rs_gui_raster_vector_dialogs`.
  Registering `raster/rsrasterhistogramwidget.cpp` in `QGIS_GUI_SRCS` and the
  header in `QGIS_GUI_HDRS` is sufficient; the sub-target assignment and the
  completeness/non-empty guards are computed.
- Orphan-header logic: a `QGIS_GUI_HDRS` entry without a matching `.cpp` in
  `QGIS_GUI_SRCS` is mocc'd once by `qgis_gui_autogen`. Removing the old header
  from `QGIS_GUI_HDRS` (with the files) avoids leaving a moc for a class with no
  implementation.
- `scripts/dev/check_phase7_display_cli.py`: static verifier over
  `src/gui/CMakeLists.txt` — the 8 sub-targets, guards, `qgis_gui` aggregate of
  `$<TARGET_OBJECTS:rs_gui_*>` with 0 direct `.cpp` sources, orphan-header dedup.
  It does not enumerate individual source paths for `raster/*`, so the edits here
  (list add/remove) don't trip it.
- `scripts/dev/check_includes.py` (ADR 0218): include-direction/visibility gate
  from `cmake/modules.json`. `src/gui` including `src/core` + Qt is the declared
  direction; the new widget includes only core/gui/Qt headers → clean.
- Qwt stub headers (`src/stubs/qwt/`) stay — other stubbed classes
  (`qgshistogramwidget.h`, `qgscurveeditorwidget.h`, `qgsgradientcolorrampdialog.h`,
  `qgsgraduatedhistogramwidget.h`) still reference Qwt types from their vendored
  headers. Gate 3's `nm` sweep must show **no Qwt-dependent symbols** in the
  linked `qgis_gui` (stub headers define no Qwt functions except
  `qwt_plot_renderer.cpp` — which compiles only if someone registers it; it is
  not in any source list: `grep -rn 'qwt_plot_renderer' --include=CMakeLists.txt` → none).

## Test landing points

- No existing test target references `qgsrasterlayerproperties` /
  `RasterHistogram` / `raster_layer_properties` (grep over `tests/CMakeLists.txt`
  → 0 hits). Nearest dialog-pattern target: `test_vector_layer_properties_lazy`
  (constructs `QgsVectorLayerProperties` offscreen with `QgsMapCanvas` +
  `QgsMessageBar`; `sicnu_discover_tests` without TEST_PREFIX).
- Raster synthesis pattern: `tests/test_p1_core_regressions.cpp:190-215` writes
  GeoTIFFs directly via GDAL (`GDALCreate` + `GDALRasterIO`) into `QTemporaryDir`.
- Registration convention: `sicnu_add_test(NAME … TEST_PREFIX …)` helper
  (tests/CMakeLists.txt:102-258) forwards `TEST_PREFIX` to `catch_discover_tests`
  — required here so `ctest -N -R 'test_raster_histogram_page::'` selects cases
  (GOAL evidence rule).
- Baseline counts/runs (offscreen) — filled after configure:

| Target | `ctest -N -R` pattern | Matches | Baseline run |
| --- | --- | --- | --- |
| test_vector_layer_properties_lazy | `test_vector_layer_properties_lazy::` | (TBD) | (TBD) |
| test_theme_selector_parity | `test_theme_selector_parity` | (TBD) | (TBD) |
| phase_gates | `^phase_gates$` | (TBD) | (TBD) |
| module_registry | `^module_registry$` | (TBD) | (TBD) |
| include_root_policy | `^include_root_policy$` | (TBD) | (TBD) |

## Existence assertions (runbook step 5 commands)

Recorded in EVIDENCE.md at certification time.
