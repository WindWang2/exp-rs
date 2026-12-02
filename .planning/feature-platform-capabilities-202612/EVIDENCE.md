# EVIDENCE — feature-platform-capabilities-202612

Local-only evidence log. Every capability claim maps to a command + exit code here, or is marked not-executed. No CI is triggered, waited on, or cited.

## Phase 0 — baseline

### Git baseline
- `git fetch origin --prune` → exit 0.
- `git rev-parse origin/master` → `c728cf9a8026d3f03070a6b755652cbc1a4e591e` (matches GOAL baseline `c728cf9a`).
- `git log --oneline c728cf9a..origin/master` → empty (exit 0; no commits since baseline capture).
- Worktree: `git worktree add ../exp-rs-feature-platform-capabilities-202612 -b zcode/feature-platform-capabilities-202612 origin/master` → exit 0, HEAD at `c728cf9a80`.
- Main checkout has 76 uncommitted files (in-flight content of open PRs #2242/#2243/#2245/#2248) — belongs to other tracks; untouched.

### Open PRs (gh authenticated as WindWang2)
`gh pr list --state open --limit 50` → 11 PRs:

| PR | headRefName | title (abbrev) |
| --- | --- | --- |
| 2252 | codex/fix-cli-workflow-execution | fix(cli): workflow dependencies, resume by run ID |
| 2251 | codex/fix-lab-grading-grid-alignment | fix(grader): raster placement before pixel compare |
| 2250 | codex/fix-affine-terrain-and-zonal-counts | fix(operators): terrain gradients, NoData, zonal counts |
| 2249 | codex/fix-workspace-save-as | fix(workspace): governance records on Save As |
| 2248 | fix/task-center-budget-heap | fix(jobs): running slots through worker teardown (#2246) |
| 2247 | merge/reviewed-fixes-20261201 | merge: five reviewed fixes |
| 2245 | fix/study-reaper-bounded | fix(app): studio worker teardown reaper |
| 2244 | fix/plugin-host-crash-code | fix(plugin-host): crash recovery oracle (#2234) |
| 2243 | fix/qgis-wms-provider | fix(qgis): WMS provider + RemoteMap 物化 (#2225 #2220) |
| 2242 | fix/temporal-derived-input | fix(temporal): 派生指数序列输入 + band_role 修复 (#2236) |
| 2241 | fix/approval-trusted-clock | fix(agent_ops): 审批可信宿主时钟 (#2215) |

File-level overlap vs Write scope (per `gh pr view <n> --json files`):
- #2242/#2247 → `data/processing/algorithm_meta/capability/rs-temporal-*.json` (20 files) + `data/agent/recipes/*.json` + `data/contracts/contract_graph.snap.json` → WP E exclusion, see DECISIONS.md D-002.
- #2245 → `src/app/CMakeLists.txt`, `tests/CMakeLists.txt` (kept, additive, D-002) + `src/app/experiment_studio/*`, `src/app/main.cpp` (not in scope).
- #2243 → does NOT touch `src/app/stac_client.*` (D unaffected).
- All others → zero overlap with Write scope. No PR covers ≥ 50% of any Mission item.

### Review docs (Phase 0 step 4)
- `review/swarm-full-2026-11-10/FINAL_REPORT.md` → ABSENT (UNDETERMINED, DECISIONS.md D-001). Applied principles directly.
- Read instead: `review/r6/DECISIONS.md` WP-F (STAC dual client: `src/geospatial/stac` = data/transport authority, `src/app/stac_client.*` = thin Qt adapter), `review/findings/operators.md`, `review/COVERAGE_LEDGER.csv` (lists `src/app/dialogs/stac_browser_dialog.*`, `src/app/stac_client.cpp`).
- Read: `docs/ui-architecture.md` (741 lines, Parts I–VI), `src/app/design_tokens.h`, `docs/agents/goal-template.md` (措辞 D-015 + 存在性断言 sections), `docs/adr/0139-remote-io-cache.md`, `docs/adr/0130-harness-4.md`.

### Build entry
- Presets: configure `dev-default` (binaryDir `build-dev`, Debug, ENABLE_TESTS=ON, ENABLE_LOCAL_BUILD_SHORTCUTS=ON); build preset `dev-default` (jobs 1 → overridden to 2 per Build resources hard constraint).
- Machine: Linux, 16 cores, 62 GB RAM. Existing main-checkout cache shows generator **Unix Makefiles** (presets do not pin Ninja) with system GDAL `/usr/lib/cmake/gdal` and Qt6 `/usr/lib/cmake/Qt6`, `SICNU_VENDOR_GDAL=OFF`.
- GOAL says "Ninja -j2"; on this host the preset generator resolves to Unix Makefiles → running `cmake --build --parallel 2` (parallel level 2, never nproc). Recorded here once.
- Configure attempt 1: `CMAKE_BUILD_PARALLEL_LEVEL=2 cmake --preset dev-default` → **exit 1** (`sicnu_processing requires OpenCV`; system OpenCV absent — main checkout resolves it via a staged prefix).
- Configure attempt 2 (final): `CMAKE_BUILD_PARALLEL_LEVEL=2 cmake --preset dev-default -DOpenCV_DIR=/home/kevin/projects/rs-studio/main/.scratch/ui-build-deps/opencv/usr/lib/cmake/opencv5` → **exit 0** ("Build files have been written to .../build-dev", generator Unix Makefiles per cache). This dependency prefix is a read-only reuse of the host-staged OpenCV 5.0.0; recorded as the canonical configure for this track.

### Resource telemetry during builds
- RSS measured with `ps`/`free` (Linux), load with `uptime` — measurable on this host; logging every 60 s during builds.

### Mission assertion re-verification (main checkout, pre-worktree)
- Pending: subagent #1 report (kernel inventory + assertion outputs) → BASELINE.md.
