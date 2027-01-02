# DECISIONS — raster-histogram-page-revival-202701

Unattended track; every taken decision recorded here (GOAL autonomy duty).

## D-1 · Vendored-file marking convention

Phase 0 step 4 asked: does the repo have a convention for marking local modifications
to vendored QGIS files? **Yes** — `// ANTIGRAVITY: <reason>` line comments are used
consistently across `src/gui/CMakeLists.txt` (antigravity_remove_checked blocks,
Phase 7 split), `antigravity_codeeditor_stubs.cpp`, and
`qgsrasterlayerproperties.cpp` (the very block this track replaces). **Taken
default:** follow the existing `ANTIGRAVITY:` convention for edits in vendored
files; the GOAL's fallback `// exp-rs VD-07-F03:` markers are **not** introduced
(they would fork the convention). New first-party files (`rsrasterhistogramwidget.*`,
`tests/test_raster_histogram_page.cpp`) carry normal comments without either marker.

## D-2 · Old class removal — manifest removal AND file deletion

GOAL write scope allows "保留对外仍被使用的接口并转接到新实现，或在其不再被任何编译单元使用时从源清单移除".
After the dialog rewire, no compile unit uses `QgsRasterHistogramWidget` (users
inventory, BASELINE §a: only the properties dialog + the stub). Chosen branch:
remove from source manifest **and `git rm` both files**. Reason: Completion gate 3
requires `git grep -n 'qwt_' -- src/gui/raster/qgsrasterhistogramwidget.cpp ...` →
no output; the file remains git-tracked if merely left on disk, and its
`#include <qwt_plot.h>` block would hit. Manifest-only removal cannot satisfy the
gate; deletion is the honest end state of "两份定义不再并存".

## D-3 · antigravity_remove_checked interplay

`raster/qgsrasterhistogramwidget.cpp` appears twice in `src/gui/CMakeLists.txt`:
as a `QGIS_GUI_SRCS` entry (baseline line 22) and inside the
`antigravity_remove_checked(QGIS_GUI_SRCS ...)` call (baseline line 1941) which
strips Qwt-dependent sources at configure time. That function FATAL_ERRORs when an
item is no longer in the baseline list (drift guard). Both lines are therefore
removed together; the drift guard's remaining items are untouched.

## D-4 · Old .ui kept

`src/ui/qgsrasterhistogramwidgetbase.ui` is globbed by `src/ui/CMakeLists.txt`
(`file(GLOB QGIS_UIS ...)`) — `src/ui/**` is neither in this track's write scope
nor in its read-only list; the generated `ui_qgsrasterhistogramwidgetbase.h`
becomes unused but compiles standalone. Left in place; noted for the reviewer.

## D-5 · Compute path = provider interface, worker thread via QtConcurrent

No existing background-stats path exists in the raster properties dialog (BASELINE
§d: everything upstream of this track computes on the GUI thread; only
`qgspalettedrendererwidget` has a gatherer QThread). Autonomy default 2 applies:
QtConcurrent worker + cancel. Values come from
`QgsRasterDataProvider::bandStatistics` (Min|Max|Mean|StdDev) and
`QgsRasterInterface::histogram` — both cache through `QgsRasterInterface`
(`mStatistics`/`mHistograms` behind `mStatisticsMutex`), read block-by-block
(memory-bounded on huge rasters), and honor `QgsRasterBlockFeedback` cancellation
per block. NoData cells are excluded by the interface itself (NULL cells skipped,
`nonNullCount` counts non-NULL only).

**Refinement (first test run, 2027-01-02):** `QgsGdalProvider::bandStatistics`
(qgsgdalprovider.cpp:3275) hardcodes `elementCount = 0` ("not available via
gdal") on its GDAL fast path. The 有效像元数 therefore comes from the provider
histogram's `nonNullCount` (equally provider-derived, GOAL-compliant);
`stats.elementCount` remains only the fallback when no valid histogram comes
back. All other statistics (min/max/mean/stdDev) are the provider's
`bandStatistics` values unchanged.

## D-6 · Degenerate-range guard

`QgsRasterInterface::histogram` expands [min,max] by 0.1×bin-width and divides by
binSize; a constant band (min==max) yields binSize==0 → NaN bin index (UB). The
widget passes explicit bounds from `bandStatistics` and widens a non-finite or
empty range to `[min-0.5, max+0.5]` before calling `histogram`. Verified by the
constant-band test case.

## D-7 · Lifetimes without cross-thread QPointer

QPointer must only be dereferenced on its owning thread; the worker lambda cannot
safely read `QPointer<QgsRasterLayer>`. Pattern: GUI-side members use
`QPointer<QgsRasterLayer> mLayer` (dialog-thread only); the worker captures the raw
provider pointer plus a `std::shared_ptr<JobState>` whose `std::atomic_bool
canceled` is set from the GUI thread (widget dtor, `willBeDeleted`, layer-capability
loss). Widget dtor and `willBeDeleted` cancel + `waitForFinished()` (bounded: the
provider loop checks cancellation per block). Finished results are dropped when
`canceled` or when the layer pointer went null on the GUI thread. GOAL default's
"图层与对话框均以 QPointer 守卫" is honored on the GUI thread; the worker side uses
the atomic-flag pattern above (recorded as the local refinement).

## D-8 · No renderer min/max writeback from the histogram page

The old widget's `histoAction`/`applyHistoMin/Max` wrote picked min/max back into
the renderer widget; interactive stretch is explicitly out of scope (autonomy
default 6 — the app layer already owns `histogram_stretch_widget`). New
`setRendererWidget(name, widget)` keeps the dialog call-site shape and stores the
renderer name only; no writeback methods are provided.

## D-9 · Bin-count range and binning

Default 64 bins; combo offers {16, 32, 64, 128, 256} (GOAL: 16–256 switchable).
Binning is the provider interface's own (`QgsRasterInterface::histogram`): equal-width
bins over [min,max] for all band types (int and float alike), which satisfies the
GOAL's "浮点波段按最小值到最大值等宽分桶，整型波段按值分桶并在取值范围超过桶数上限时等宽合并"
— an integer band with more distinct values than bins merges adjacent values
equal-width; with fewer distinct values than bins, integer values land one-per-bin
(same equal-width formula, exact integer boundaries).

## D-10 · Theming

No new design tokens are introduced (therefore `test_theme_selector_parity` inputs
are untouched). The widget draws exclusively with `palette()` roles
(Window/Base/WindowText/ButtonText/Mid/Highlight) plus `font()`, per autonomy
default 1's "GUI 层部件读取样式表既有的角色" reading (`src/app/design_tokens.h`
belongs to the app layer, not includable from `src/gui`).

## D-11 · Naming/ADR

Class `RsRasterHistogramWidget` in `src/gui/raster/rsrasterhistogramwidget.{h,cpp}`;
test binary `tests/test_raster_histogram_page.cpp` registered with
`TEST_PREFIX "test_raster_histogram_page::"`; no new ADR (per autonomy default 3).
