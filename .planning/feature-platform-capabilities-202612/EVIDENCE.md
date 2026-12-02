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

## Phases 1–5 — implementation log (pre-test)

### WP A (doctor)
- `src/geospatial/doctor/data_doctor_batch.{h,cpp}` (new) + `data_doctor_internal.h`
  (new, internal DoctorRunControl seam) + 4 additive checkpoints in
  `data_doctor.cpp` (DOCTOR_CHECKPOINT macro at existing section boundaries;
  public runDoctor unchanged — delegates to runDoctorImpl with nullptr
  control; findings initialized as an array so partial reports stay
  well-formed).
- `tests/test_data_doctor_batch.cpp` (sicnu_add_io_test): first build RED
  (3/5 failed on the pre-fix predicate semantics — fixed by making the
  cancel predicate path-aware; recorded as the TDD loop for the kernel).
- `src/app/dialogs/data_doctor_dialog.{h,cpp}` + dock registration
  (`DataDoctorDock`) in main_window.h / main_window_docks.cpp (Window-menu
  toggle included) + `tests/test_data_doctor_dialog.cpp`
  (sicnu_add_dialog_test, EXTRA_LIBS sicnu_geospatial). Thin-client scan
  list extended with both new dialog sources.
- Threading pattern copied from `va_source.cpp` (QPointer re-derived marshal
  target + pool generation staleness), pool = RsScanPool (2 workers).

### WP B (prompts)
- `recipe_catalog.{h,cpp}`: `promptSummaries()` + `promptDocument()` (new
  read-only projection; slot-contract validation, verbatim argument echoes,
  no resolution).
- `mcp_server.{h,cpp}`: prompts/list replaced in place (numeric cursor
  typed refusal -32602, limit clamp [1,100] default 50, totals +
  nextCursor), prompts/get branch added (unknown prompt/argument/slot →
  -32602 via McpToolError; 64 KiB render cap → -32000 PROMPT_TOO_LARGE;
  shared credential redaction), initialize advertises `prompts`
  (D-005). Handlers declared in mcp_server.h per GOAL write scope.
- `pi/exp-rs-spatial.ts`: `registerPromptTools()` (exprs_list_prompts /
  exprs_get_prompt) wired after registerWaitTool(); claimed-names guard
  extended. `pi/test/prompts_bridge.test.mjs` (new, own inline fake
  prompts server — `pi/test/fake_mcp_server.mjs` untouched, not in write
  scope).
- **`node --test "pi/test/*.test.mjs"` → 93 tests, 88 pass, 5 skipped
  (host-canary spawns), 0 fail — exit 0.**
- `docs/agent/mcp-prompts.md` written.

### WP C (observability)
- `fault_registry.{h,cpp}`: additive `armedFaults()` read-only snapshot
  (mutex-guarded copy, empty-vector fast path honors the relaxed-load
  contract). No mutation APIs touched.
- `runtime_observability_dialog.{h,cpp}` (new) + dock
  (`RuntimeObservabilityDock`) + test (offscreen; includes the completion
  gate's source-scan as an in-repo assertion). No-write scan on the dialog
  source: exit 1 (clean).
- `agent.run.metrics` located: `ConversationMetrics` publishes
  `sicnu.agent-metrics/1` snapshots as TraceEvents (event =
  "agent.run.metrics"); panel reads them from the installed RingTraceSink.

### WP D (STAC COG)
- `src/geospatial/cog/cog_remote.{h,cpp}` (new): probe_remote (typed
  bounds, 20 s budget) → media-type gate → /vsicurl/ structural validation
  → honest states pass/fail/not-applicable/unreachable + the no-range
  origin case fails with the whole-file-download reason (ADR 0139).
- `stac_browser_dialog.{h,cpp}`: COG badge column (checking → terminal
  states; per-row RsScanPool job, one generation per page, hide() marks
  the generation stale — workers stop at the kernel's phase boundaries
  and the landing lands as a terminal "—"; per-request transport
  timeouts bound reads already in flight; in-flight bookkeeping
  GUI-thread-only).
- `tests/test_stac_cog_validation.cpp` (sicnu_add_dialog_test +
  http_range_server fixture): five badge states asserted (pass, fail
  structural, fail no-range, unreachable, not-applicable ×2 paths) +
  stale-landing drop after hide + inline one-shot JSON responder for the
  kernel content-type branch.

### WP E (sidecars)
- Denominator corrected: `categories ∪ handcrafted_required` = **50** unique
  ids (42 in categories; 8 handcrafted-only) — the Phase-0 audit's "50"
  restored after an intermediate 42-only reading.
- `scripts/algorithm_meta/coverage.py` + `validate.py` (stdlib only).
- 50 sidecars authored in 5 batches (≤12/batch) into
  `data/processing/algorithm_meta/toolbox/` from the provider sources;
  18 handcrafted ids carry `"authoring": "handcrafted"`; no
  `coverage:"partial"` needed (every parameter definition located in-repo).
- **`coverage.py --json` → total 50-present, `"missing": []`, exit 0;
  `validate.py --require-handcrafted` → exit 0.**
- `tests/processing/test_algorithm_meta_coverage.cpp` (plain light target,
  C++ mirror of the gates + 59-file top-level tripwire).
- `pi/knowledge/capability-index.md`: regenerated via
  `capability_knowledge_tool gen-pages --check` — pending build target
  (rs: registry untouched → zero diff expected).

### Build / resources
- Sibling track discovered mid-Phase-1 (`exp-rs-foundation-hardening-202612`
  also building). Configure switched to the same ccache launcher
  (`-DCMAKE_C(XX)_COMPILER_LAUNCHER=ccache`) to share the warm cache —
  recorded once; `-j2` hard cap kept throughout, load/RSS sampled via
  /proc/loadavg + ps (all builds).

## Phase 6 — completion-gate run (2026-12-03)

All runs offscreen (`QT_QPA_PLATFORM=offscreen`), `ctest -j1`, from
`build-dev`. Gate → command → result:

| Gate | Command | Result |
| --- | --- | --- |
| A kernel+panel | `ctest -R "test_data_doctor" -j1` | **100% passed, 9/9** (batch 5 + dialog 4), exit 0 |
| B server | `ctest -R test_mcp_prompts -j1` | **100% passed, 5/5**, exit 0 |
| B bridge | `node --test pi/test/prompts_bridge.test.mjs` | 3 pass / 0 fail, exit 0 |
| B full pi | `node --test "pi/test/*.test.mjs"` | 93 tests: 88 pass, 5 skip, **0 fail**, exit 0 |
| C panel | `ctest -R test_runtime_observability_dialog -j1` | **100% passed, 4/4** (incl. the no-write source scan), exit 0 |
| D badges | `ctest -R test_stac_cog_validation -j1` | **100% passed, 7/7** (five badge states each asserted; kernel pass case asserts `rangedResponses>0` + byte accounting), exit 0 |
| E coverage | `python3 -I scripts/algorithm_meta/coverage.py --root . --json` | `"missing": []`, denominator 50, exit 0 |
| E schema | `python3 -I scripts/algorithm_meta/validate.py --root . --require-handcrafted` | `validated: OK`, exit 0 |
| E suite | `ctest -R test_algorithm_meta_coverage -j1` | **100% passed, 4/4**, exit 0 |
| i18n freshness | `ctest -R test_r16_E_i18n_translation_freshness -j1` + `python3 -I scripts/check_translation_freshness.py` | PASS (`unfinished=0`, new=0), exit 0 |
| theme parity | `ctest -R "Theme:" -j1` | **100% passed, 4/4**, exit 0 |
| knowledge pages | `build-dev/tests/capability_knowledge_tool gen-pages . --check` | `gen-pages: zero diff`, exit 0 |

Test-registration note (gate literalism): `sicnu_add_io_test` registers cases
as `test_<target>::…`, but dialog tests register under bare Catch2 names
unless TEST_PREFIX is passed (added for the three track dialog tests,
D-012). `test_theme_selector_parity` is an upstream target registering as
`Theme: …` cases — the gate's intent (the parity suite) runs via
`ctest -R "Theme:"` (same 4 cases the target discovers).

TDD fixes landed during the gate run (each RED → fix → GREEN):
- Data Doctor: canceled-generation landing dropped by the stale check →
  generation-equality acceptance (D-011); advice pane selection now drives
  the table's current row through the single signal path.
- STAC badges: per-row generation superseded sibling landings → one
  generation per page (D-011); double `/vsicurl/` prefix (selectCogHref
  returns the load path; validator takes the plain origin URL); hide-drop
  test needed show() first (a never-shown dialog skips hideEvent) and
  `ServerBehavior::Slow` for determinism.
- Kernel: `validateCog` gained `SICNU_COG_ALLOW_PRIVATE` (D-010).
- MCP prompts: tests drive the initialize handshake (-32002 gate);
  pagination asserts page mechanics, not a catalog snapshot (D-014);
  `RecipeCatalog::directory()` accessor defined (declared upstream,
  never defined — first caller was the test's CatalogGuard).
- Build fixes recorded in the worktree history: out-of-line
  `~DataDoctorDialog` (incomplete-type members), `slots`→`declaredSlots`
  (Qt keyword macro), trace namespace qualifications, Catch2 `||`
  parenthesization, `QtTest` include, `ownerKey` capture idiom.

Worktree file count at gate completion: `git status --porcelain` → 44
entries (see Phase 7 commits for the per-WP split).

## Phases 7–8 — cross-review + fixes (2026-12-03)

Reviewer #2 (adversarial, read-only subagent): P0=0 P1=2 P2=3 P3=7.
Reviewer #3 (standards, read-only subagent): P0=0 P1=1 P2=3 P3=5.
Third review = main-agent inline verification of both reports against the
committed code (every P0/P1/P2 claim re-read at file:line before fixing).
Full disposition: REVIEW_LOG.md. Highlights fixed in Phase 8:

- R2-1 (P1): `CogRemoteOptions::cancelled` cooperative hook — validateCogRemote
  polls at entry / post-probe / pre-structural and returns state "cancelled"
  (kernel-only terminal, never a badge); the dialog wires isStale so a hidden
  or superseded page frees its worker at the next boundary.
- R2-2 (P1): a stale landing now writes the terminal "—" badge — no row can
  sit at "checking" forever after a supersede or hide.
- R2-3/4 (P2): budget semantics stated honestly at both call sites (probe 20 s;
  structural/inspect phases ride per-request transport timeouts; doctor
  checkpoints fire at phase boundaries — data_doctor_batch.h discloses this).
- R2-5/8/9 (sidecar overclaims): raster_statistics per-band only (zonal tag
  dropped), otb_segmentation real mode enum (meanshift/watershed/mprofiles/cc),
  gdalwarp TARGET_CRS/EXTENT/EXTRA surface — all three corrected against the
  provider sources; coverage/validate gates re-run green.
- R2-7: promptDocument collapses newlines in recipe-authored prose (section-
  header forging); argument echoes stay verbatim (D-007).
- R2-10: doctor severity column carries the item's real state ("timeout" vs
  "cancelled"); R2-11: prompts/list got the same typed exception mapping as
  prompts/get; R2-12: schedule accounting made deterministic (in-flight == 3
  asserted) with the honest bound stated (pool workers 2 ≤ GOAL cap 4).

Post-fix gate rerun (all offscreen, -j1): `ctest -R "test_data_doctor|test_mcp_prompts|
test_stac_cog_validation|test_runtime_observability_dialog|test_algorithm_meta_coverage"`
→ **100% passed, 29/29**; i18n freshness + `Theme:` parity → 5/5;
`node --test "pi/test/*.test.mjs"` → 93 tests / 0 fail;
coverage.py missing=[]; validate.py --require-handcrafted → 0.
