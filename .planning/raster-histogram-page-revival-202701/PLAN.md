# PLAN — raster-histogram-page-revival-202701

Worktree: `/home/kevin/projects/rs-studio/exp-rs-raster-histogram-page-revival-202701`
Branch: `zcode/raster-histogram-page-revival-202701` (off `origin/master` = `5dcd616996`)
Build: `.build/linux-dev` via `cmake --preset linux-dev` (Ninja `-j2`, ctest `-j1`, offscreen).

## Work package A — new widget

`src/gui/raster/rsrasterhistogramwidget.{h,cpp}`, class `RsRasterHistogramWidget : QWidget`, GUI_EXPORT.

- GUI-thread surface (mirrors the seam the properties dialog already uses, so the dialog call-sites keep their shape):
  - `explicit RsRasterHistogramWidget( QgsRasterLayer *layer, QWidget *parent = nullptr )`
  - `void setActive( bool active )` — page-shown hook → triggers first compute
  - `void setRendererWidget( const QString &name, QgsRasterRendererWidget *w )` — kept for dialog call-site symmetry; stores the name (no min/max writeback in this track)
  - `void apply()` — dialog apply hook (no-op beyond canceling pending work)
- UI: band combo (populated from layer bands), bin-count combo {16,32,64,128,256} default 64, custom `paintEvent` chart (axes + bars, QPainter, palette-role colors), stats table (最小值/最大值/均值/标准差/像元数), status label, cancel behavior implicit via watcher.
- Compute: `QtConcurrent::run` worker → per selected band: `provider->bandStatistics( band, Min|Max|Mean|StdDev, extent, 0, feedback )` then `provider->histogram( band, binCount, min, max, extent, 0, false, feedback )` (degenerate range → widen to [min-0.5, max+0.5]). Result lands in a `shared_ptr<JobState>` (atomic cancel flag + result struct); `QFutureWatcher` finished → queued to widget, discard if canceled. `QPointer<QgsRasterLayer> mLayer` on GUI thread; `willBeDeleted` → cancel.
- Worker cancellation: `QgsRasterBlockFeedback::cancel()` from GUI thread (atomic); provider loop checks per block.
- Registration: `src/gui/CMakeLists.txt` — add `raster/rsrasterhistogramwidget.cpp` to `QGIS_GUI_SRCS`, header to `QGIS_GUI_HDRS` (Phase 7 router sends `raster/*` → `rs_gui_raster_vector_dialogs` automatically).

Tests first (TDD): `tests/test_raster_histogram_page.cpp` — synthetic GeoTIFFs written via GDAL in-test (pattern from `test_p1_core_regressions.cpp`), Catch2 via `sicnu_add_test` with `TEST_PREFIX "test_raster_histogram_page::"`.

## Work package B — dialog rewire + dual-definition removal

1. `qgsrasterlayerproperties.h`: `QgsRasterHistogramWidget *mHistogramWidget` → `RsRasterHistogramWidget *` (forward decl).
2. `qgsrasterlayerproperties.cpp`: replace ANTIGRAVITY null+hide block with construction + `mHistogramStackedWidget->addWidget(...)`; keep the provider-Size capability guard (:332–338, sync() :809–814 delete path) as-is; :748 `setRendererWidget` and :1191–1200 `setActive` call-sites keep working via the new API.
3. Stub file: remove the `// --- QgsRasterHistogramWidget ---` block incl. the header include.
4. `src/gui/CMakeLists.txt`: drop `raster/qgsrasterhistogramwidget.cpp` from `QGIS_GUI_SRCS` **and** from the `antigravity_remove_checked` list (that call FATAL_ERRORs if the item is absent); drop header from `QGIS_GUI_HDRS`; add the new files.
5. `git rm src/gui/raster/qgsrasterhistogramwidget.{h,cpp}` (see DECISIONS D-3 for the manifest-vs-delete ruling).
6. `qgsrasterhistogramwidgetbase.ui` stays (globbed by `src/ui/CMakeLists.txt`, not in write scope; generated header becomes unused — harmless).

## Work package C — tests + i18n

- Cases (≥ 8, names under `test_raster_histogram_page::`): counts-sum==valid-pixels; NoData excluded; stats match provider bandStatistics; bin-count switch effective; float band binning; page visible/enabled via constructed dialog (findChild `mOptsPage_Histogram`); layer removed mid-compute safe; dialog destroyed mid-compute safe; zero-ms GUI timer keeps firing during compute; paint smoke-render.
- `resources/translations/sicnu_zh_CN.ts`: regenerate via `cmake --build --preset linux-dev --target update_translations` (lupdate over `src/gui` included), then fill the new zh_CN entries.

## Work package D — docs + certification

- `docs/USER_GUIDE.md` 栅格属性一节补"直方图"段; `docs/USER_GUIDE.en.md` matching English paragraph.
- `docs/development/master-residuals.md`: append `VD-07-F03` row (status fixed by this track).
- Certification runs: targeted ctest families, `phase_gates`, `module_registry`, `include_root_policy`, `test_theme_selector_parity`, `nm -C` Qwt-symbol sweep on `qgis_gui`, existence assertions, `bash scripts/local-gate.sh --fast`.

## Phase 5/6 — review + land

- 3 read-only subagents (#1 baseline audit, #2 adversarial, #3 standards/gate) → REVIEW_LOG.md; fix P0/P1, P2/P3 fixed-or-justified.
- Final rebase onto origin/master (conflict surfaces expected: tests/CMakeLists.txt, .gitignore, USER_GUIDE*, sicnu_zh_CN.ts, master-residuals.md — open PR #3054 touches these), rebuild, re-run new targets, push, `gh pr create`, stop (no merge, no CI reads).
