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

## Build resource log

Linux host: RSS via `ps`, load via `uptime` — both measurable; `-j2` cap applies.
(log lines appended below during builds)

## OUT_OF_SCOPE

- Building Qwt officially to revive the other Qwt-dependent vendored widgets
  (`qgshistogramwidget`, `qgscurveeditorwidget`, `qgsgradientcolorrampdialog`,
  `qgsgraduatedhistogramwidget`) — larger vendoring decision, not this track.
- Interactive stretch/picking on the histogram (app layer already owns
  `src/app/widgets/histogram_stretch_widget.*`; DECISIONS D-8).
- The old widget's "save histogram as image" feature (`histoSaveAsImage`) — had
  zero callers; new widget exposes no such action this track.

(sections below filled per work package)
