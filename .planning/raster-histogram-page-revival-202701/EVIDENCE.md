# EVIDENCE — raster-histogram-page-revival-202701

Every capability claim maps to a local command + exit code. No CI reads anywhere in this track.

## Phase 0

| Claim | Command | Exit / Result |
| --- | --- | --- |
| origin/master SHA after fetch | `git rev-parse origin/master` | 0 → `5dcd616996c4d7d0c1650299bb3af3906618c515` |
| commits since GOAL baseline | `git log --oneline 6d6d8ddb9..origin/master` | 4 commits (BASELINE.md) |
| gh auth | `gh auth status` | 0 → logged in (WindWang2) |
| open PRs | `gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName` | 1 → #3054 autosave (no Mission overlap) |
| worktree created | `git worktree add ../exp-rs-raster-histogram-page-revival-202701 -b zcode/raster-histogram-page-revival-202701 origin/master` | 0 → HEAD 5dcd616996 |
| configure | `cmake --preset linux-dev` | 0 → `-- Build files have been written to: .build/linux-dev` |
| planning whitelist not ignored | `git check-ignore .planning/raster-histogram-page-revival-202701/GOAL.md` | exit 1 (not ignored); `-v` shows the negating `!…*.md` pattern (exit 0 is documented git behavior for negation matches; plain form is authoritative) |
| first commit | `git commit -m "chore(planning): …"` | 0 → `0d7042c9ec` |

## Work package A

| Claim | Command | Exit / Result |
| --- | --- | --- |
| build target (first attempt) | `cmake --build --preset linux-dev --target test_raster_histogram_page` | compile error: `QPointer<QgsRasterLayer>::data()` inline on incomplete type + anonymous-namespace chart class vs header fwd-decl mismatch → fixed (layer() moved to cpp; chart at global scope) |
| build target | same command (pipefail) | 0 → `[112/112] Linking CXX executable tests/test_raster_histogram_page` |
| **evidence-prior match count** | `ctest -N -R 'test_raster_histogram_page::'` | **12** matches (≥ 8 required) |
| first suite run | `ctest -R 'test_raster_histogram_page::' -j1` (offscreen) | 7/12 passed, 4.15 s total; failures: 1698/1699/1702/1704 (fixture writer ignored `pattern.nodata`; plus GDAL `elementCount==0` finding, see DECISIONS D-5) + 1705 dialog case (expected red — properties dialog rewire is WP B) |
| lifecycle cases green on first run | same run | 1706 layer-deletion (0.66 s), 1707 widget-destruction (0.56 s), 1708 zero-ms timers (0.41 s), 1709 theme paint (0.25 s) — all Passed |
| run 2 after fixes (writers honor nodata; validCellCount = histogram nonNullCount) | `ctest -R 'test_raster_histogram_page::' -j1` | 10/12; new finding: GDAL band NoData is a value mask — 1699 redesigned with nodata 200 outside value range |
| run 3 (WP A final) | `ctest -R 'test_raster_histogram_page::' -j1 --timeout 120` | **11/12 passed** in 4.72 s; sole failure = 1705 properties-dialog case (expected red until WP B rewire) — all 11 widget-level cases green |
| WP A commit | `git status --porcelain` (pasted below) then commit | see WP A commit hash in git log |

## Work package B

| Claim | Command | Exit / Result |
| --- | --- | --- |
| gate 2: ANTIGRAVITY dead-page comment gone | `git grep -n 'ANTIGRAVITY: creating QgsRasterHistogramWidget' -- src/gui/raster/qgsrasterlayerproperties.cpp` | exit 1 (no output) |
| gate 3: no qwt_ includes in histogram sources | `git grep -n 'qwt_' -- src/gui/raster/qgsrasterhistogramwidget.cpp src/gui/raster/rsrasterhistogramwidget.cpp` | exit 1 (no output; first file deleted from the repo) |
| gate 3: linked qgis_gui has no Qwt **dependency** | `readelf -d .build/linux-dev/src/gui/libqgis_gui.so \| grep -i NEEDED \| grep -ic qwt` | **0** |
| gate 3: no **undefined** Qwt symbols | `nm -C -D libqgis_gui.so \| awk undefined \| grep -ic qwt` | **0** |
| gate 3 residual (transparent count) | `nm -C -D libqgis_gui.so \| grep -iE qwt \| wc -l` | 24 locally-DEFINED (4 T + 20 W) stub-type symbols from pre-existing unrelated stub TUs (`QgsCurveEditorPlotEventFilter` etc. over the local stub `QwtPlot` QFrame type). Master@d7f61c31 same scan → 25; the one missing is `QgsRasterHistogramWidget::histoPickerSelectedQwt5(QPointF)` — the stub member this track deleted. No dependency-bearing Qwt symbol exists. |
| gate 5 registration | `grep -c 'RsRasterHistogramWidget' src/gui/CMakeLists.txt` | ≥ 1 (comment names the class above the source entry) |
| WP B suite | `ctest -R 'test_raster_histogram_page::' -j1` (offscreen, after rewire) | **100% passed, 12/12** in 4.69 s |
| prior counts | `ctest -N -R '^phase_gates$'`, `-R '^module_registry$'`, `-R '^include_root_policy$'`, `-R 'test_raster_histogram_page::'` | 1 / 1 / 1 / 12 |
| gate runs | `ctest -R '^phase_gates$\|^module_registry$\|^include_root_policy$' -j1` | phase_gates **Passed**, module_registry **Passed**, include_root_policy **Failed** — 3 sites, ALL pre-existing at origin/master (`src/agent/mcp_http_tls.cpp`→mcp_http_limits.h, `src/app/map_tools/rs_magic_wand_tool.cpp` + `src/app/workbench/classification_studio_widget.cpp`→rs_magic_wand.h; proven via `git show origin/master:<file> | grep -c <header>` → 1/1/1). My branch touches none of these files (`git diff origin/master --name-only` filter empty). Fix requires read-only-scope files → OUT_OF_SCOPE finding (see below), PR_BODY flagged. |
| dialog-related targets (baseline consistency) | `ctest -R 'vector_layer_properties\|theme_selector_parity' -j1` | **100% passed, 4/4** (test_vector_layer_properties_lazy has no TEST_PREFIX — its case names don't carry the target prefix; baseline = the same 4 cases green at master) |
| suite re-confirm after gate runs | `ctest -R 'test_raster_histogram_page::' -j1` | 12/12, 100% |
| WP B commit | `git status --porcelain` | pasted at commit time |

Diagnostic notes (removed afterwards): the page-switch compute chain was
verified live (ctor block → override → setActive(1) → refresh → worker done
bins=64 count=16384); the initial dialog-case failure was the test asserting
`page->isVisible()` on a never-shown dialog — fixed by driving the real
`mOptStackedWidget->setCurrentIndex()` (which fires the dialog's
`optionsStackedWidget_CurrentChanged` → `setActive` wiring) and judging
visibility with `isVisibleTo(&props)`.

## Build resource log

Linux host: RSS via `ps`, load via `uptime` — both measurable; `-j2` cap applies.
(log lines appended below during builds)

## OUT_OF_SCOPE

- **include_root_policy red on master (pre-existing)**: 3 cross-module private
  include sites (`src/agent/mcp_http_tls.cpp` → `mcp_http_limits.h`;
  `src/app/map_tools/rs_magic_wand_tool.cpp` and
  `src/app/workbench/classification_studio_widget.cpp` → `rs_magic_wand.h`)
  already present verbatim at origin/master = `5dcd616996`. All three files are
  in this track's read-only scope (owned by tracks 01/02/03/04 per the GOAL).
  Fixing them would violate the write scope; flagged in PR_BODY for the owning
  tracks. Evidence rows above.
- Building Qwt officially to revive the other Qwt-dependent vendored widgets
  (`qgshistogramwidget`, `qgscurveeditorwidget`, `qgsgradientcolorrampdialog`,
  `qgsgraduatedhistogramwidget`) — larger vendoring decision, not this track.
- Interactive stretch/picking on the histogram (app layer already owns
  `src/app/widgets/histogram_stretch_widget.*`; DECISIONS D-8).
- The old widget's "save histogram as image" feature (`histoSaveAsImage`) — had
  zero callers; new widget exposes no such action this track.

(sections below filled per work package)

## Work package C

| Claim | Command | Exit / Result |
| --- | --- | --- |
| i18n regeneration | `cmake --build --preset linux-dev --target update_translations` | 0 → "Found 24798 source text(s) (48 new and 24750 already existing)"; 29 obsolete removed |
| zh_CN strings translated | python scan of the `RsRasterHistogramWidget` .ts context | 11/11 translated (波段/桶数/统计项/值/最小值/最大值/均值/标准差/像元数/正在计算直方图…/选择波段后显示直方图。), 0 unfinished left in the context |
| lifecycle + theme + dialog cases | `ctest -R 'test_raster_histogram_page::' -j1` | 12/12 (folded into WP A/B commits; re-confirmed after every build) |

## Work package D

| Claim | Command | Exit / Result |
| --- | --- | --- |
| zh user guide | `grep -c '直方图' docs/USER_GUIDE.md` | 13 (new §3.6 图层属性对话框与直方图页, TOC entry added) |
| en user guide | `grep -c -i 'histogram' docs/USER_GUIDE.en.md` | 4 (new "Raster layer properties and the histogram page" subsection in §4) |
| residuals ledger | `grep -n 'VD-07-F03' docs/development/master-residuals.md` | row added (status fixed) |
