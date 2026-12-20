# EVIDENCE — outputs-phase4-publish-convert-202612

Local evidence only (GOAL: ci=none). Every claim = command + exit code.

## Phase 0 (2026-12-21)

| Step | Command | Result |
| --- | --- | --- |
| fetch | `git fetch origin --prune` | exit 0 |
| baseline | `git rev-parse origin/master` | `07758c42c74ca69b086eec7239b284142fd71fe4` |
| delta | `git log --oneline 07758c42c..origin/master` | empty (exit 0) |
| gh auth | `gh auth status` | logged in `WindWang2`, exit 0 |
| open PRs | `gh pr list --state open --limit 50 --json number,title,headRefName` | `[]` |
| worktree | `git worktree add ../exp-rs-outputs-phase4-publish-convert-202612 -b zcode/outputs-phase4-publish-convert-202612 origin/master` | exit 0 |
| STAC grep | `git grep -l -i -E 'stac.*(publish\|writeItem\|createItem)\|writeStacItem\|StacItemWriter' origin/master -- src` | 2 files: `src/core/stac/qgsstacdataitems.cpp`, `src/operators/runtime/model_ensemble.cpp` — no overlap (BASELINE §5.6) |
| lineage grep | `git grep -l -i -E 'lineage.*(graph\|view)\|LineageGraph\|lineageGraph' origin/master -- src/app src/agent` | 0 files (exit 1) |
| review report | `find /home/kevin/projects/rs-studio -name FINAL_REPORT.md` (+ siblings) | swarm-full-2026-11-10 file NOT present → UNDETERMINED (D-0-3) |
| presets | `python3 -c "import json…"` over CMakePresets.json | no `build-dev`; linux-dev = dev preset (D-0-1) |
| knowledge page | `node --test pi/test/scientific_workflow_compiler_11.test.mjs` | 5/5 pass, exit 0 (D-0-5) |
| host GDAL | `gdalinfo --version` / `gdalinfo --formats` | GDAL 3.13.4; GTiff rw+uvs, COG w+v, PNG rwv, JPEG rwv, KMLSUPEROVERLAY rwv; LIBKML absent (BASELINE §5.9) |
| gate-10 pre-check | `grep -E "尽量\|适当\|必要时\|合理\|充分\|酌情" .planning/…/GOAL.md \| grep -vc "grep -E"` | 0 |

Not-executed on this host: RSS/load trigger measurement for the build loop (no build ran
in Phase 0) — will be recorded with the first `cmake --build` invocation.

## Loop ledger (goal-loop)

| 轮 | 改动 | 验证 | 判定 |
| --- | --- | --- | --- |
| 1 | Phase 0 审计 + 7 个规划文件落盘 | gate-10 预检 0；BASELINE 全部命令 exit 0 | 通过，待首次 commit |

## Phase 1..8

(to be appended per phase; each phase ends with `git status --porcelain` pasted verbatim.)
