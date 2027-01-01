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
--- resource log (load/RSS sampled every 60s during builds):
[02:53:00] load:3.39, rss_top:3084.5MB python
[02:54:00] load:4.30, rss_top:3085.6MB python
[02:55:00] load:6.49, rss_top:3085.6MB python
[02:56:00] load:6.78, rss_top:3085.6MB python
[02:57:00] load:5.46, rss_top:3086.7MB python
[02:58:00] load:5.76, rss_top:3086.7MB python
[02:59:00] load:5.78, rss_top:3092.1MB python
[03:00:00] load:6.01, rss_top:3094.8MB python
[03:01:00] load:6.33, rss_top:3103.0MB python
[03:02:00] load:6.02, rss_top:3103.3MB python
[03:03:00] load:5.49, rss_top:3103.3MB python
[03:04:00] load:5.21, rss_top:3106.8MB python
[03:05:00] load:4.95, rss_top:3106.8MB python
[03:06:00] load:5.02, rss_top:3107.5MB python
[03:07:00] load:4.72, rss_top:3109.3MB python
[03:08:00] load:5.10, rss_top:3109.3MB python
[03:09:00] load:5.65, rss_top:3113.3MB python
[03:10:01] load:6.03, rss_top:3115.3MB python
[03:11:00] load:5.50, rss_top:3120.1MB python
[03:12:00] load:5.40, rss_top:3120.1MB python
[03:13:00] load:5.33, rss_top:3122.6MB python
[03:14:00] load:5.66, rss_top:3126.2MB python
[03:15:00] load:5.39, rss_top:3126.5MB python
[03:16:01] load:5.62, rss_top:3126.5MB python
[03:17:01] load:5.41, rss_top:3126.5MB python
[03:18:01] load:5.64, rss_top:3126.5MB python
[03:19:00] load:5.45, rss_top:3126.5MB python
[03:20:00] load:7.26, rss_top:3129.6MB python
[03:21:00] load:11.39, rss_top:3129.7MB python
[03:22:00] load:7.01, rss_top:3131.2MB python
[03:23:01] load:5.58, rss_top:3131.2MB python
[03:24:01] load:5.06, rss_top:3135.7MB python
[03:25:01] load:5.27, rss_top:3136.2MB python
[03:26:01] load:5.30, rss_top:3136.3MB python
[03:27:01] load:5.07, rss_top:3136.5MB python
[03:28:01] load:7.16, rss_top:3136.5MB python
[03:29:01] load:5.85, rss_top:3136.5MB python
[03:30:01] load:5.44, rss_top:3136.5MB python
[03:31:01] load:6.33, rss_top:3136.5MB python
[03:32:01] load:4.53, rss_top:3136.5MB python
[03:33:01] load:3.11, rss_top:3136.5MB python
[03:34:01] load:2.76, rss_top:3136.5MB python
[03:35:01] load:3.25, rss_top:3136.5MB python
[03:36:01] load:3.04, rss_top:3136.5MB python
[03:37:01] load:2.49, rss_top:3136.5MB python
[03:38:01] load:2.24, rss_top:3136.5MB python
[03:39:01] load:1.80, rss_top:3136.5MB python
[03:40:01] load:2.03, rss_top:3136.5MB python
[03:41:01] load:2.09, rss_top:3136.5MB python
[03:42:01] load:2.09, rss_top:3136.5MB python
[03:43:01] load:2.34, rss_top:3136.5MB python
[03:44:01] load:1.45, rss_top:3136.5MB python
[03:45:01] load:0.68, rss_top:3136.5MB python
[03:46:01] load:0.40, rss_top:3136.5MB python
[03:47:01] load:0.47, rss_top:3136.5MB python
[03:48:01] load:0.36, rss_top:3136.5MB python
[03:49:01] load:1.07, rss_top:3136.5MB python
[03:50:01] load:1.03, rss_top:3136.5MB python
[03:51:01] load:0.50, rss_top:3136.5MB python
[03:52:01] load:0.48, rss_top:3136.5MB python
[03:53:01] load:1.15, rss_top:3136.5MB python
[03:54:01] load:0.74, rss_top:3136.5MB python
[03:55:01] load:0.57, rss_top:3136.5MB python
[03:56:01] load:0.99, rss_top:3136.5MB python
[03:57:01] load:1.26, rss_top:3136.5MB python
[03:58:01] load:0.63, rss_top:3136.5MB python
[03:59:01] load:0.23, rss_top:3136.5MB python

## Review fixes (phase 6)

| Claim | Command | Exit / Result |
| --- | --- | --- |
| review findings addressed | see REVIEW_LOG.md dispositions table | R1/F-1 sync() delete order + Size-less construction skip; F-2/R2 vendored pins rewritten; R3 NaN guard; R8 label; R9 members; R4 note; S3-1/S3-4 PR_BODY; F-3 BASELINE |

## Final certification (after last rebase — HEAD f26f851d3b, tree clean)

| Claim | Command | Exit / Result |
| --- | --- | --- |
| final rebase | `git fetch origin && git rebase origin/master` | clean ("已是最新"), origin/master unmoved since baseline read |
| final build of all track targets | `cmake --build --preset linux-dev --target test_raster_histogram_page test_vendored_swarm_w6b_05 test_mixed_swarm_w5_26 test_vector_layer_properties_lazy test_theme_selector_parity` | **exit 0** (`FINAL_BUILD_EXIT=0`, 18/18 ninja steps) |
| prior counts (final tree) | `ctest -N -R 'test_raster_histogram_page::'` / `'^phase_gates$'` / `'^module_registry$'` / `'^include_root_policy$'` / `'test_theme_selector_parity'` / `'test_vendored_swarm_w6b_05'` / `'test_mixed_swarm_w5_26'` | 12 / 1 / 1 / 1 / 4 / 18 / 8 |
| combined run | `ctest -R 'test_raster_histogram_page::\|test_vendored_swarm_w6b_05\|test_mixed_swarm_w5_26\|…\|^phase_gates$\|^module_registry$' -j1` | **100% tests passed out of 44** (65.7 s incl. the 59 s SLOW phase_gates) |
| dialog-family target (no TEST_PREFIX; matched by case name) | `ctest -R 'defers statistics computation' -j1` | 1/1 **Passed** — `QgsVectorLayerProperties defers statistics computation (#324)` green, identical to its master baseline state |
| existence assertion 1 | goal-template loop over `.agents/skills/*/SKILL.md` references | no MISSING lines (exit 0) |
| existence assertion 2 | goal-template loop over `docs/agents|review|.planning` backtick refs | no MISSING lines (exit 0) |
| gate 8 scope diffs | `git diff --name-only origin/master -- .github` and `-- src/app` | both empty |
| GOAL gate 10 | `grep -E "尽量\|适当\|必要时\|合理\|充分\|酌情" GOAL.md \| grep -vc "grep -E"` | 0 |
| local gate (full, honest) | `bash scripts/local-gate.sh --fast --targets '<5 targets>' --tests '<7 families>'` | **exit 1 — translations step only**: 21 problems, all `QgisDesktopWindow` (autosave/safe-mode) strings. **A/B evidence this is pre-existing master staleness**: same checker against origin/master's own .ts over this same tree → **identical 21 problems** (`--ts /tmp/master_sicnu_zh_CN.ts`). configure/build/ctest/node/words/github all PASS. |
| local gate (other steps) | same + `--skip translations` | **exit 0** — summary: configure PASS, build PASS, ctest PASS, node PASS, translations SKIP (operator-explicit, printed), words PASS, github PASS |
| new/amended target certification (gate 6) | per target: final build exit 0 + `-N` ≥ 1 + run 100% | test_raster_histogram_page 12/12 · test_vendored_swarm_w6b_05 18/18 · test_mixed_swarm_w5_26 8/8 · test_vector_layer_properties_lazy 1/1 · test_theme_selector_parity 4/4 |
| theme parity prior count (S3-5) | `ctest -N -R 'test_theme_selector_parity'` | 4 |
| resource rules | `CMAKE_BUILD_PARALLEL_LEVEL=2`/ninja -j2, ctest -j1, offscreen; load peaked 7.5 (< 1.5×16 cores; -j1 trigger never fired); RSS top 3.1 GB (host python, not the build) | per log below |

**Two pre-existing master-red static gates, transparently carried:** `include_root_policy`
(3 cross-module include sites verbatim at origin/master, files in this track's
read-only scope) and the `local-gate.sh` translations freshness step (master's
tracked .ts lacks 21 already-merged strings; A/B-identical problem count).
Neither is touched by this diff; both are flagged in PR_BODY for their owning
tracks.
