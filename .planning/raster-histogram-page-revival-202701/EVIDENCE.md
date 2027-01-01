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
| configure | `cmake --preset linux-dev` | (pending) |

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
