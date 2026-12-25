# EVIDENCE — foundation-jsonio-defense-in-depth-202612

Evidence policy: every capability claim maps to a local command + exit code, pasted below. Claims without a command are marked not-executed. No CI/remote-run output is read at any point.

## Phase 0 (2026-12-25)

| Command | Result |
| --- | --- |
| `git fetch origin --prune` | exit 0 |
| `git rev-parse origin/master` | `8de0c23f442541b1599363d40c254c8ed5978e65` |
| `git log --oneline 8de0c23f4..origin/master` | empty (no new commits) |
| `gh auth status` | logged in as `WindWang2` |
| `gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName,files` | exit 0; 8 PRs; union 335 files |
| `git grep -l 'CharReaderBuilder' origin/master -- src` | 93 files |
| set-diff (LC_ALL=C comm) | track = 60 files, PR-owned = 33 files |
| `gh issue view 2862` / `gh issue view 2759` | read; content summarized in BASELINE.md §6 |
| `review/PROMPT_DEFECTS.md` Part II; `docs/agents/goal-template.md` §存在性断言 | read |
| `review/swarm-ui-agent-2026-12-08/FINAL_REPORT.md` | **not found** anywhere in repo → UNDETERMINED (DECISIONS D-001) |
| `git worktree add ../exp-rs-foundation-jsonio-defense-in-depth-202612 -b zcode/foundation-jsonio-defense-in-depth-202612 origin/master` | exit 0 |
| `git check-ignore .planning/.../GOAL.md` | no output, exit 1; `git add --dry-run` exit 0 (committable) |

Subagent #1 (baseline audit): launched 2026-12-25, report appended below on arrival.

## Budget ledger

| Phase | Started (clock) | Notes |
| --- | --- | --- |
| 0 | 2026-12-25 00:32 | worktree + planning baseline `c232a196c8`; scanner + re-scope `0d3f75c593` (00:48); subagent #1 audit 741 s |
| 1–4 (R2–R7, R9) | 00:48 → 03:11 | one commit per round; jsonio_sites suite 18 → 63 |
| — session pause | 03:26 → 09:09 | interrupted mid-build (context compaction); resumed |
| 6 reviews | 09:2x → 10:0x | #3 565 s · #2 round 1 625 s · #2 round 2 243 s (parallel with builds/regressions) |
| 7 review fixes | 09:09 → 10:45 | full build + regressions + fixes `09004e1ecb` |
| 4b byte-cap audit + D-017 | 10:45 → 12:3x | consumer regression, audit (305 s), fixes, closing verification (75 s), final regressions |
| Token budget (GOAL 300 000 000) | — | subagent tokens as reported by the harness: #2 4 153 965 + 1 957 902 + 2 942 010 + 1 857 697 = 10 911 574 · #3 3 356 357 · #1 not reported. Main-agent usage is not measurable from inside the session; wall clock ≈ 6 h active over a 12 h window. No 1.5× overrun signal is available for the token axis; the GOAL budget was not approached on any axis the session can observe |

## Build configure record

| Command | Result |
| --- | --- |
| `cmake --preset linux-dev` (worktree, 2026-12-25) | exit 0 (`-- Generating done (45.4s)`); preset name per DECISIONS D-010 |

## Scanner verification (R1)

| Command | Result |
| --- | --- |
| `python3 scripts/dev/scan_json_reader_sites.py --root src --exclude-owned-by-open-prs` (pre-fix) | exit 1; `unbounded_sites=61`, `excluded_unbounded_sites=41` — later found inflated by R1-F08 |
| synthetic self-test (pre-fix) | `bounded.cpp` sites misjudged unbounded → bug R1-F08 (literal-body masking hid `"stackLimit"` subscript) |
| fix | blank only `/` inside string/char literals; repo grep `"Json::Reader"|"Json::CharReaderBuilder"` in literals → exit 1 (clean) |
| synthetic self-test (post-fix) | comment-only header → 0 hits; pinned site → bounded; unpinned → unbounded. All correct |
| `python3 scripts/dev/scan_json_reader_sites.py --root src --exclude-owned-by-open-prs` (post-fix) | exit 1; `unbounded_sites=13`, `excluded_files=33`, `excluded_unbounded_sites=35`, `legacy_JsonReader_sites=3`, `files_scanned=6882` |
| cross-check vs subagent #1 audit | 13-site list matches the audit's "无 stackLimit" rows exactly |

## Scanner re-verification after hardening (Phase 7 fix for R2-F06)

Hardening: a pin must be a `["stackLimit"]` subscript (a bare identifier no longer bounds a site); `STALE-EXCLUDED` printed for `OPEN_PR_OWNED` entries whose file is gone or builder-free (exit code unchanged). Pre-hardening output captured first, then diffed.

| Command | Result |
| --- | --- |
| `python scripts/dev/scan_json_reader_sites.py --root src` → `/tmp/scan_before_strict.txt`, then again after the edit → `/tmp/scan_after_strict.txt`; `diff` | no difference (byte-identical): 35 `UNBOUNDED` lines, all inside the 33 PR-owned files; `unbounded_sites=35`; exit 1 both times |
| same with `--exclude-owned-by-open-prs` | no difference: `excluded_files=33`, `excluded_unbounded_sites=35`, `legacy_JsonReader_sites=3`, `files_scanned=6882`, `unbounded_sites=0`; exit 0 both times |
| synthetic self-test: 7 crafted files under `/tmp/jsonio_scan_selftest/src` (deleted afterwards) | comment-only header → no site · `builder[ "stackLimit" ] = 128;` → bounded · default-constructed builder → `UNBOUNDED` · bare `const int stackLimit = 0;` after the construction → `UNBOUNDED` (new: was false-bounded before) · `const char *kUrl = "http://x"; Json::CharReaderBuilder b2;` on one line → site still reported (no phantom comment from `//` inside the literal) · `OPEN_PR_OWNED` entry whose file has no builder → `STALE-EXCLUDED … no CharReaderBuilder left` · 31 entries with no file → `STALE-EXCLUDED … file is gone` · excluded unpinned builder → `EXCLUDED-UNBOUNDED src/workflow/workflow_run_coordinator.cpp:3` · counters `files_scanned=7 excluded_files=2 excluded_unbounded_sites=1 unbounded_sites=3`; exits strict 1 / exclude 1 |

## Process notes (builds, Phase 7)

| Event | Evidence | Disposition |
| --- | --- | --- |
| first full build reported "exit 0" by its wrapper while the build had failed | `/tmp/build_full.log`: `FAILED: [code=1] tests/CMakeFiles/test_recipes_jsonio_sites.dir/test_recipes_jsonio_sites.cpp.o` + `ninja: build stopped: subcommand failed.` — the wrapper was `… ; echo "FULL BUILD exit=$?"`, so the task exit code was the echo's | lesson applied: every later build command is the bare `cmake --build --preset linux-dev > log 2>&1` (task exit code == build exit code) and the log is grepped for `error:` / `FAILED:` regardless of the reported code. The compile error itself is R2-F01 (fixed) |
| resumed build interrupted | `/tmp/build_resume.log`: `ninja: build stopped: interrupted by user.` at `[316/1708]` | hypothesis "interrupted compile left a truncated .o" tested and **rejected**: `find .build/linux-dev -name '*.o' -newermt @<interrupt−5s> ! -newermt @<interrupt+1s>` → empty; `readelf -h` / `nm` on all three objects of the next failing link → exit 0 each |
| `ld` crashed once while linking `tests/test_processing_swarm_w1_31` | `/tmp/build_p7b`-predecessor log: `collect2: fatal error: ld 以信号 11 [段错误]，core dumped 退出`; kernel log `09:10:52 ld[1999622]: segfault at 10000008 … in libbfd-2.47.so`; `coredumpctl` SIGSEGV present | toolchain transient, not a source defect: the identical link command (extracted from the log) succeeded **3/3** on manual retry. binutils 2.47-2 / gcc 16.2.1. Build resumed with the same preset command |
| load / memory sampling during builds (GOAL build discipline) | background sampler, 60 s interval → `/tmp/build_load.log` (`load=<1/5/15 min> avail_MiB=`) | 76 samples 09:09–10:24 (later samples exist through the final runs): load1 avg 5.45, max 8.12 (threshold 24 = 1.5 × 16 cores); avail min 48 977 MiB (threshold ≈ 19 243 MiB = 30 % of 64 144); 0 samples over either threshold → `CMAKE_BUILD_PARALLEL_LEVEL=2` preset cap kept, never dropped to -j1. The host is shared with other sessions' builds and test runs (their load is included) |
| `ctest -N` returned a CMake parse error (`test_crs-…_tests.cmake:2`) while a build was relinking | read-during-write on Catch2's regenerated `*_tests.cmake` | transient, self-inflicted: no ctest in a build dir while ninja relinks there; re-run after `no work to do` |
| `ctest -N` on the full suite took > 5 min | CTest 4.5.2 runs every test executable with `--list-tests` for discovery (13 110 cases) | expected cost, not a hang; the enumeration result was reused for all later selections |
| gate 3 took 521 s once (per-test sum 15.7 s) | relinked executables cold in the page cache while two other sessions were linking on the same host | warm re-run 16.95 s; not a test defect |
| comparison-script defects found by cross-checking before any conclusion | (1) `WORKING_DIRECTORY` parsed from the wrong line; (2) ctest's two-space prefix made the environment replay a silent no-op; (3) a Catch2 name filter with a comma/brackets needs ctest's `\,` / `\[` escapes (unescaped → "No tests ran", exit 2); (4) `shlex` stripped those escapes | each fixed and the comparison re-run; recorded because an untested comparison harness can manufacture either verdict |

## Subagent #1 (baseline audit): completed 2026-12-25, 741 s, 36 tool calls

Report: REVIEW_LOG.md "Review 1" (findings R1-F01…R1-F09 + authoritative disposition table). Trust classification adopted with main-agent adjudication (GOAL Autonomy default #1).

## Phase 6 — three read-only reviews (2026-12-25)

All reviewers read-only, no spawning, no CI/PR-check state read. Findings and dispositions: REVIEW_LOG.md.

| Review | Reviewer | Wall clock | Tool calls | Tokens (harness-reported) | P0 / P1 / P2 / P3 | Outcome |
| --- | --- | --- | --- | --- | --- | --- |
| 1 — baseline audit | subagent #1 | 741 s | 36 | — | 0 / 2 / 5 / 3 | all fixed or recorded; R1-F05 stays OUT_OF_SCOPE (not in this track's write scope) |
| 2 — adversarial, round 1 | subagent #2 | 625 s | 64 | 4,153,965 | 0 / 2 / 1 / 5 | both P1 fixed (R2-F01 compile error, R2-F02 Windows path regression) |
| 3 — standards/spec | subagent #3 | 565 s | 53 | 3,356,357 | 0 / 1 / 1 / 5 | the P1 (evidence ahead of tree) is closed by the R8/R10 rows below |
| 2 — adversarial, round 2 (fix re-review) | subagent #2, resumed | 243 s | 19 | 1,957,902 | 0 / 0 / 1 / 3 | no P0/P1; the 3 P3 fixed in place (stream-state guard, no-op assertions, temp-dir hygiene) |
| 2 — byte-cap equivalence audit (third pass) | subagent #2, resumed | 305 s | 25 | 2,942,010 | 0 / 3 / 7 / 5 | 39 sites vs master: 12 same · 26 stricter · 0 looser; the 3 P1 (BC-1/2/3) and 7 P2 fixed by D-017 |
| 2 — closing verification of the D-017 diff | subagent #2, resumed | 75 s | 9 | 1,857,697 | 0 / 0 / 0 / 2 | P0 = 0, P1 = 0 for the corrected diff; 2 P3 fixed (value pin, doc note) |

Subagent total: 3 agents (GOAL cap 3); no agent spawned another. Passes: #1 ×1, #2 ×4, #3 ×1.

## Round table

| Round | Sites | Tests | ctest result | Commit |
| --- | --- | --- | --- | --- |
| R1 | 0 code sites; scanner + baseline re-scope | scanner self-test (synthetic) | n/a (no code change yet) | 0d3f75c593 |
| R3 | 7: vector_inspect_tool:208 + temporal_workspace_tools:602 (ingest) + stac_client:167 (migrate ×3); explain_step_tool:386 + mission_tools:41 + main_window_workbench:749 + workflow_projection:32 (pin ×4) | +6 cases: vector_inspect equivalence ×1, temporal ingest deep/parse-success ×2 (needs `setWorkspaceCatalog` wiring + `TemporalIngestStacTool`), stac_client equivalence/pin-boundary/nesting-bomb ×3 (deep sibling noise — QJsonObject COW bottom-up) | `ctest -R '_jsonio_sites' -j1` → 100% passed out of 24. Touched-module regression: test_spatial_tools / test_explain_view_model / test_temporal_agent_tools exit 0; test_stac_client 1/2 case fails — **pre-existing** (reproduced with master's stac_client.cpp; buildSearchUrl case, unrelated to the parse site) | d2ab6c9fba |
| R4 | 8: agentbench case_schema:298 + fake_agent:71 + suite:76 + trace:235, lab_operator_launch:22/:146, cli parseRefs:48, copilot_tool_gate.h:200 (migrate ×8) | +11 cases: agentbench corpus equivalence/deep ×4 (parseCase/parseScript/parseSuite/parseTrace), cli --refs deep/valid ×2 (commandAgentSession harness), lab_operator_launch deep/valid/prefill ×3, copilot gate decode/fallback ×2 | `ctest -R '_jsonio_sites' -j1` → 100% passed out of 33. Regression: test_agentbench_{core,case,suite,trace,fake} exit 0 (trace budget case initially failed via the 256 KiB cap → D-013 64 MiB fix → green), test_cli_agent_ops exit 0, test_agent_tool_host exit 0 | d1ff423ccd |
| R5 | 8: session_store:87, asset_state_json:1067, model_sidecar:49, lab_pack:243, capability_mirror:24, lab_document:338, lab_source:163, scientific_recipe:40 (migrate ×8) | +13 cases across 6 new TUs: lab session round-trip/tamper ×2, scientific_state round-trip/bomb/sidecar ×3, recipes lab01-doc/recipe/registry-degrade ×3, lab_pack parse/bomb/non-JSON ×3, preflight capability-mirror corpus/bomb ×2 | `ctest -R '_jsonio_sites' -j1` → 100% passed out of 46. Regression: test_lab_runtime, test_lab_session_store_r16_c_t05, test_preflight_check_tool, test_science_context_goal_projection, test_lab_pack_boundaries_r4 all exit 0 | 670cc829b2 |
| R6 | 8: provider_interfaces:109, worker_protocol.h:165, ipc_envelope:292, plugin_discovery:141, plugin_package:527, plugin_snapshot:482, temporal_workbench_panel:45, pipeline_editor_dock:266 (migrate ×8) | +9 cases: sdk ×5 (envelope round-trip/E6002 ×2, snapshot marker valid/bomb ×2, discovery cache-bomb equivalence ×1), runtime parseFrame ×3 (round-trip/deep/malformed), recipes SidecarOperatorCatalog ×2; +3 source contracts (temporal_workbench_panel, pipeline_editor_dock, plugin_package — D-014) | `ctest -R '_jsonio_sites' -j1` → 100% passed out of 53. Regression: test_exprs_ipc, test_jsonio, test_lab_runtime exit 0; test_recipe_equivalence 3/33 failures — **pre-existing** (reproduced with master's recipes files; compiled-vs-reference diffs) | 8864110ac1 |
| R7 | 2 migrate (autonomy_policy:197 keep-depth-64, lab_cockpit_dock:353 keep-256) + 2 byte caps (help_content_store, terminology_provider — R1-F06; builders kept: failIfExtra/rejectDupKeys stronger than parseBounded) | +5 cases: autonomy minimal-doc/bomb ×2 (parseAutonomyPolicyJson), help corpus-load/oversize-refusal ×2 (loadFromDirectory + loadFromFile), cockpit source contract ×1 (D-014 pattern) | `ctest -R '_jsonio_sites' -j1` → 100% passed out of 63. Found+fixed R1-F10 (vexing parse in the R4 copilot case — vacuous pass in R4–R6). Scanner after R7: unbounded_sites=0 | 0771e692b5 |
| R2 | 8: python_script_operator:163 (pin+catch), solution_registry:71, style_spec:75, contract_descriptor:104, graph_assembly:43, contract_inventory_main:64, canonical_metadata:478, output_catalog:361 (migrate ×7) | tests/test_agent_jsonio_sites.cpp (4), test_contracts_jsonio_sites.cpp (6), test_geospatial_jsonio_sites.cpp (3), test_processing_jsonio_sites.cpp (3), test_operators_jsonio_sites.cpp (2, source contract) = 18 cases | RED (pre-migration): 9 failed / 9 passed — every depth-bomb/contract case failed via escaping Json::Exception or terminate; every equivalence case passed. GREEN (post-migration): `ctest -R '_jsonio_sites' -j1` → **100% passed out of 18**. Regression: `ctest -R 'test_io_canonical_metadata|test_output_catalog' -j1` → 100% passed out of 31. Scanner: unbounded_sites 13 → 5 | 704aec8230 |
| R9 | 0 code sites; deliverable docs | `docs/development/json-io-boundaries.md` (trust levels, byte-cap table, add-a-site flow, scanner usage incl. `--exclude-owned-by-open-prs`, 33-file post-merge recheck list); PR_BODY per-file disposition table (60 rows, 62 construction points, statuses migrated-parseBounded ×35 / pin ×4 / pin+catch ×1 / keep+read-cap ×2 / keep ×17 / no-change ×1 — cross-checked against `git diff origin/master`); REVIEW_LOG audit-table re-dispositions (verify×2 locale keep, cli token-file keep, trace 64 MiB, final counts line); EVIDENCE R5 arithmetic fix + PRE_TEST reconciliation note (registered 63 vs 65 source TEST_CASEs) | n/a (docs only) | 578671e2c8 |
| P7 | review fixes (no new site dispositions): D-015 UTF-8 path opens restored at 2 call sites + pre-slurp size check + post-`seekg` stream guard; 6 new cases (4 both-sides byte-cap, 2 non-ASCII path); scanner hardening (D-016); docs/decision corrections from Reviews 2/3 | `ctest -R '_jsonio_sites' -j1` → **100% tests passed, 0 tests failed out of 71** (the 6 new cases and the 2 R6 SidecarOperatorCatalog cases ran for the first time) | 09004e1ecb |
| R8 | 0 code sites; verification after the review fixes | — | Build: `cmake --build --preset linux-dev` three passes → 1587/1587 steps, then 1103 steps (4 files edited during the pass), then `ninja: no work to do.` — `error:` 0, `FAILED:` 0. Enumerate: `ctest -N` → `Total Tests: 13110`; family regex → 1722; `-R '_jsonio_sites'` → 71. **Gate 3**: `QT_QPA_PLATFORM=offscreen ctest -R '_jsonio_sites' -j1` → `100% tests passed, 0 tests failed out of 71` (14.67 s). **Gate 4**: `QT_QPA_PLATFORM=offscreen ctest -R '<family regex>' -j1 --output-on-failure` → `98% tests passed, 38 tests failed out of 1722` (1675 passed · 36 failed · 2 subprocess-exception · 9 skipped; 435 s; ctest exit 8). All 38 classified pre-existing/environmental by same-invocation comparison against a near-master build — table below. Load/memory: 76 samples 09:09–10:24, load1 avg 5.45 max 8.12 (threshold 24), avail min 48 977 MiB (threshold ≈ 19 243) → never dropped to -j1 | 09004e1ecb (code); evidence in the `refactor(jsonio): byte caps match master's effective bounds (D-017)` commit |
| P8 | byte-cap corrections (D-017) after the consumer regression: 14 source files — caps at 12 sites aligned with master's effective bound or the parameter-grade class, `kMaxFrameBytes` named, `ipc_envelope` decoder cap removed; 6 regression-lock cases + 1 value pin (R5-N1) | `ctest -R '_jsonio_sites' -j1` → **100% tests passed out of 77** (15.48 s); `ctest -R '^platform_tier_test_plugin_host_process$' -j1` → `100% tests passed out of 1`, the regression string occurs 0×; build → `ninja: no work to do.` | `refactor(jsonio): byte caps match master's effective bounds (D-017)` |
| R10 | 0 code sites; final verification on the final tree | consumer regression (505) → `96% tests passed, 20 tests failed out of 505`, every failure inside the previously classified set; family regression (1725) → `98% tests passed, 36 tests failed out of 1725`, every failure inside the previously classified set (2 fewer than R8: the two nondeterministic tests did not crash this time) | 8/8 completion gates — table below | final evidence commit |

R2 build facts: first full build of the test closure (qgis_core + sicnu libs, -j2 preset-pinned); test registration needed explicit TEST_PREFIX (bare sicnu_add_test names do not contain the binary name — the R2/track-16 finding recorded in sicnu_add_sdk_test's comment); inventory `--out` writes the snapshot then exits 0/1 by findings (test accepts both); OutputCatalog index adoption requires the same record snapshot in the loading catalog.

R2 seams: cartography via registry singletons (`setDirectory`+`reload`+`loadProblems`, corpus docs as truth source); contracts via `ContractDescriptor::toJson`, `buildLiveGraph` on a synthetic root, and the `contract_inventory` binary in `--out`/`--check` mode (genex-injected path); geospatial via exported `rasterMetadataFromJsonText`; processing via `OutputCatalog` save/load round trip; operators via source contract (parse function is anonymous-namespace, input written by an external Python process — behavioral drive requires the managed Python environment probe, not available in linux-dev tests; recorded in DECISIONS D-012).

Reconciliation note (per-round ctest totals): each row's "out of N" is the literal output of the ctest invocation recorded in that round, taken against the build state at that moment. CTest 4.5.2 registers Catch2 cases through PRE_TEST discovery when a test binary is rebuilt, so cases added to a source file whose binary was not subsequently rebuilt stay invisible to `ctest -N` until the next rebuild. Proof for the one affected set: `test_recipes_jsonio_sites` binary mtime 02:41:26 vs source mtime 02:48:00 — the R6 `SidecarOperatorCatalog` ×2 cases were never built or run in R6/R7 (registered 63 vs 65 `TEST_CASE`s in source, `ctest -N` vs grep). Worse, that source did not compile at all (R2-F01: a stray `SidecarOperatorCatalog catalog;` default-construction) — the full rebuild surfaced it. After the review fixes the authoritative gate-3 count is **77 registered cases** (65 from R2–R7 + 6 with the review fixes + 6 with D-017; 16 binaries), verified on the final tree: `ctest -R '_jsonio_sites' -j1` → `100% tests passed out of 77` (R10; it was 71 at R8).

## Gate 4 — family regression classification (R8, 2026-12-25)

Command: `QT_QPA_PLATFORM=offscreen ctest -R 'agent|harness|agentbench|recipes|teaching|lab|verify|sdk|workflow|contracts|grader|scientific_state|explain' -j1 --output-on-failure` → `98% tests passed, 38 tests failed out of 1722`, `Total Test time (real) = 435.45 sec`, ctest exit 8.

Per-family buckets (keyword membership overlaps — a test can count in several rows; "not passed" = failed + subprocess exception):

| keyword | selected | passed | not passed | skipped |
| --- | --- | --- | --- | --- |
| agent | 416 | 406 | 3 | 7 |
| harness | 113 | 106 | 7 | 0 |
| agentbench | 95 | 93 | 2 | 0 |
| recipes | 17 | 15 | 2 | 0 |
| teaching | 213 | 208 | 4 | 1 |
| lab | 565 | 549 | 15 | 1 |
| verify | 68 | 68 | 0 | 0 |
| sdk | 15 | 15 | 0 | 0 |
| workflow | 135 | 132 | 3 | 0 |
| contracts | 145 | 141 | 4 | 0 |
| grader | 115 | 113 | 1 | 1 |
| scientific_state | 9 | 9 | 0 | 0 |
| explain | 113 | 111 | 2 | 0 |

Comparison baseline: worktree `../exp-rs-foundation-test-debt-p2p3-burn-202612` @ `6fae242901` — `git diff --name-only origin/master -- src` = `src/sdk/exprs/plugin_index.cpp` only (no file of this track); binaries built 2026-12-25 09:44–10:08. The `main` checkout's master build was not usable (`libprotobuf-lite.so.36.2.0: cannot open shared object file` — host library drift).

Method: for every non-passing ctest entry, take ctest's own invocation (binary, args, `WORKING_DIRECTORY`, `ENVIRONMENT_MODIFICATION` / `ENVIRONMENT`) from `tests/*_tests.cmake` and `ctest -V`, run it identically in both build trees, compare exit code and Catch2 assertion signature. Scripts `/tmp/compare_failures.py`, `/tmp/replay_env.py`, `/tmp/parse_ctest.py` (not part of the repo). Two script defects were found and fixed by cross-checking before any conclusion was drawn: (1) `WORKING_DIRECTORY` lives on the `set_tests_properties` line, not the `add_test` line — the first pass ran from the build root; (2) directory-level Python environment variables are printed with two spaces after the ctest prefix — the first replay silently applied no environment at all. A Catch2 name filter containing a comma/brackets must carry ctest's `\,` / `\[` escapes, otherwise Catch2 runs nothing (exit 2).

| Class | n | Tests | Evidence |
| --- | --- | --- | --- |
| Same failure in both builds | 34 | Agent golden workflow · rs:infer resolves catalog names · ensemble derived collapse · a manifest with no interpreter · D19 chain · lab_report (document) · lab --report (CLI) · Generated lab documentation in sync · PresetCatalogWidget recipes · test_harness_adversarial_matrix ×3 · Happy path: lab02 compiles · Compiled labs ≡ reference recipes · build wiring drift · corpus: rs.spectralIndex disabled · test_agentbench_corpus ×2 · teaching_foundation_e2e · test_verifier_drift_14 · checkpoint stamp content swap · rubric weights · r24_b_metamorphic · grader window · decision record: empty selected object · test_buildci_swarm_w6b_47 / _55 · test_challenger_m1_2_harness | identical exit code + assertion signature: 28 via the comparison script (e.g. `test_agent_golden_workflow.cpp:87` `false == true` in both; `test_lab_report.cpp:275` in both; `ensemble derived collapse` 3 failed assertions in both, line numbers shifted by 16 because the comparison track edited that test file), 6 Python-script tests via exact-environment replay with identical assertion counts (`5|4|1`, `7|5|2`, `4|2|2`, `4|2|2`, `6|3|3`, `12|5|7`). Root causes visible in the output are unrelated to parse depth: missing `.onnx` artifacts; `input_not_found` on the output port (already recorded by `.planning/foundation-main-green-and-wave4-debt-202612/DECISIONS.md` D-009); committed-doc/recipe content drift; automoc drift for two unrelated targets; host Python `SRE module mismatch` (configure-time `PYTHONHOME` ≠ `python3.12`) |
| Nondeterministic at master | 2 | test_explain_step_panel::inspector host lifecycle · test_r25_c_workflow_resume_diagnostics::pipeline_id status | 12 interleaved repeats per build: explain panel crashes **6/12 in both** builds (SIGABRT; both forms — `corrupted double-linked list` at exit and in-test assertion failure + SIGABRT — occur in both builds: 2+4 mine, 3+3 near-master of 6 captured crashes each); r25 workflow: mine 0/12, near-master 2/12 |
| Master test-registration debt, fixed by another track | 2 | W4-46 worker completion contracts · W4-46 task center contracts | `test_processing_swarm_w4_46.cpp:23` `REQUIRE( in.good() )`: the test resolves repo files against `SICNU_SOURCE_DIR`, which the registration never sets (falls back to `.`), so every case fails on master. Track `foundation-test-debt-p2p3-burn-202612` (#2859) fixed it (TE-10-F02, fallback to `CMAKE_SOURCE_DIR`) — which is why it passes in the comparison build and shows as DIFF there |
| Skipped in both builds (environment-conditional, not failures) | (9) | test_python_agent_mvp ×7 · gradeViaCli · mosaic panel dispatch | Catch2 skip, exit 4 in both |

Result: **0 of the 38 are attributable to this track** — no test passes on master's code and fails on this branch under an identical invocation.

## Consumer regression outside the gate-4 family (R8b, 2026-12-25) — and the regression it found

Why: the gate-4 family regex does not select every test that links the changed code (shared libraries changed). Selection: names from `ctest -N` matching `stac|exprs|plugin|spatial_tools|temporal_agent|canonical_metadata|output_catalog|preflight_check|cli_agent|python_script|cartograph|snapshot|sidecar|copilot|autonomy|guidance|fault_scenario|jsonio|ipc|worker_protocol|session_store|output_retention|model_runtime|model_ensemble|model_catalog` and not matching the family regex → 502 tests.

First run (tree @ `09004e1ecb`, before D-017): `96% tests passed, 21 tests failed out of 502` (272.84 s, ctest exit 8). Same-invocation comparison against the near-master build: 15 fail identically in both (13 SAME-FAIL + 2 SAME-FAIL~: `weighted_mean…` and `committed contract graph snapshot mirrors the live surface`, 3 failed assertions each in both, line numbers shifted because the comparison track edited those test files); 3 pass standalone in both; 3 differ:

| Test | Why it differs | Disposition |
| --- | --- | --- |
| `W4-46 staged raster publication includes sidecars` | `test_processing_swarm_w4_46.cpp:23` — the registration debt above | pre-existing |
| `plugin index fuzz: applyPins ignores hand-edited entries` | the comparison track's only source change is an uncommitted fix to `PluginIndex::applyPins` in `src/sdk/exprs/plugin_index.cpp` ("the non-const operator[] inserts a null member, which turned 'leave untouched' into {"id":null}") — exactly what this test checks. This branch carries master's `plugin_index.cpp` untouched | pre-existing at master; fixed by the other track |
| `platform_tier_test_plugin_host_process` (`test_plugin_host_process.cpp:1279`, "protocol 1.2 directional caps survive the negotiated path end-to-end") | **Regression of this track.** `flooded["success"]` false with `E6002 … frame payload is not valid JSON: JSON exceeds the 1048576-byte bound`. Master's `decodeEnvelopePayload` had `stackLimit 128` + catch and **no** byte cap; the migration's 1 MiB cap refused the ~1 MiB plugin response that the test sends under a negotiated 4 MiB quota | fixed — D-017 |

The regression was invisible to the required gate: `test_plugin_host_process` is not selected by the family regex. Reviewer #2's byte-cap audit of all 39 migrated sites followed (12 identical to master · 26 stricter · 0 looser; 3 refused inputs master admitted — the envelope above, `lab_document.cpp`, `scientific_recipe.cpp`): REVIEW_LOG Review 4, DECISIONS D-017, D-011.

Fix verification: after D-017, `ctest -R '^platform_tier_test_plugin_host_process$' -j1` → `100% tests passed out of 1` (49.98 s), zero occurrences of `1048576-byte bound`; `ctest -R '_jsonio_sites' -j1` → `100% tests passed out of 77` (16.95 s warm; the first post-build run took 521 s because the relinked executables were cold in the page cache while two other sessions were linking on the same host — per-test times summed to 15.7 s).

Final run on the corrected tree: `96% tests passed, 20 tests failed out of 505` (292.35 s; 505 = the 502 + 3 new `_jsonio_sites` cases the selection also matches). `platform_tier_test_plugin_host_process` is no longer among the failures; the 20 remaining are exactly the previously classified 20 (15 same failure in both builds · 3 pass standalone in both · W4-46 registration debt · `plugin index fuzz`, fixed only in the comparison track's uncommitted `plugin_index.cpp`). Set check: every failing name of both final logs is a member of the union of the earlier classification output (`comm -23` of the failing names against the classified names → empty).

## Final verification (R10, 2026-12-25) — the eight completion gates, executed literally on the final tree

Tree: branch `zcode/foundation-jsonio-defense-in-depth-202612`, base `origin/master` = `8de0c23f44` (no new master commits at the last fetch), build `ninja: no work to do.`

| Gate | Command | Literal result |
| --- | --- | --- |
| 1 scanner zero | `python scripts/dev/scan_json_reader_sites.py --root src --exclude-owned-by-open-prs` | exit 0 · `files_scanned=6882 excluded_files=33 excluded_unbounded_sites=35 legacy_JsonReader_sites=3 unbounded_sites=0` · `STALE-EXCLUDED` lines 0 |
| 1 (strict form) | `python scripts/dev/scan_json_reader_sites.py --root src` | exit 1 with 35 `UNBOUNDED` sites, **0 of them outside the 33 PR-owned files** |
| 2 disposition table | `grep -cE '^\| [0-9]+ \| src/' PR_BODY.md` · `grep -cE '\| open \|' PR_BODY.md` | 60 file rows · 0 open · statuses migrated-parseBounded 35 / stackLimit-pinned 24 / no-change 1 (the last is `model_sidecar.h`, a comment-only mention with no construction site — the one row outside the gate's status vocabulary, D-007) |
| 3 per-site cases | `QT_QPA_PLATFORM=offscreen ctest -R '_jsonio_sites' -j1` | `100% tests passed out of 77` |
| 4 success path unchanged | family `ctest -R 'agent\|harness\|…\|explain' -j1` on the final tree · consumer regression outside the family | `98% tests passed, 36 tests failed out of 1725` — all 36 pre-classified, 0 attributable (tables above) · `96% tests passed, 20 tests failed out of 505` — all 20 pre-classified |
| 5 document | `test -s docs/development/json-io-boundaries.md` | exit 0 · 3 trust-level rows · cap rules present |
| 6 no CI | phrase in PR_BODY · `git diff --name-only origin/master -- .github` | `未使用 CI，验收全部来自本地命令` present · no output |
| 7 reviews | `grep -cE '\| P0 \|\|\| P1 \|.*open' REVIEW_LOG.md` | 0 |
| 8 undecidable words | `grep -E "尽量\|适当\|必要时\|合理\|充分\|酌情" GOAL.md \| grep -vc "grep -E"` | 0 |

Raw transcript of the gate commands as executed:

```
$ echo GATE 1 (strict)
exit=1 unbounded_sites=35 | UNBOUNDED lines: 35 | of which outside the 33 PR-owned files: 0
$ echo GATE 1 (exclude PR-owned)
exit=0
files_scanned=6882 excluded_files=33 excluded_unbounded_sites=35 legacy_JsonReader_sites=3 unbounded_sites=0 
STALE lines: 0
$ echo GATE 2
file rows=60 open rows=0
$ echo GATE 3
100% tests passed out of 77
$ echo GATE 5
test -s exit=0
trust-level rows=3 cap-rule lines=5
$ echo GATE 6
no-CI phrase in PR_BODY: 1
github diff lines: []
$ echo GATE 7
0
$ echo GATE 8
0
```

Existence assertions (goal-template §存在性断言, runbook step 6; both outputs empty):

```
$ for f in .planning/foundation-jsonio-defense-in-depth-202612/GOAL.md docs/agents/goal-template.md docs/agents/loop-template.md docs/agents/command-vocabulary.md .agents/AGENTS.md CLAUDE.md; do
    grep -ohE '\.agents/skills/[a-z-]+/SKILL\.md' "$f"; done | tr -d '\r' | sort -u | while read p; do test -e "$p" || echo "MISSING: $p"; done
(no output)
$ grep -ohE '`docs/agents/[a-z-]+\.md`|`review/[A-Z_]+\.(md|csv)`|`\.planning/[a-z0-9-]+/[A-Z_]+\.md`' \
    .planning/foundation-jsonio-defense-in-depth-202612/GOAL.md docs/agents/*.md .agents/AGENTS.md CLAUDE.md \
    | tr -d '\r`' | sort -u | while read p; do test -e "$p" || echo "MISSING: $p"; done
(no output)
```

Load and memory during the final builds and test runs (60 s sampler, `/tmp/build_load.log`): see the process-notes row.

## OUT_OF_SCOPE

| Finding | Where | Owner | Action |
| --- | --- | --- | --- |
| 3 deprecated `Json::Reader` construction sites (lines 73, 98, 126) | `src/processing/framework/run_record_store.cpp` | open PR #2863 (file-level owner; `tests/test_run_record_store.cpp` held by #2867) | listed per Autonomy default #6; not migrated in this track |
| `review/swarm-ui-agent-2026-12-08/FINAL_REPORT.md` missing from repo | review/ | — | UNDETERMINED, DECISIONS D-001 |

## Closing report

(n/a unless runbook step 9 triggers)
