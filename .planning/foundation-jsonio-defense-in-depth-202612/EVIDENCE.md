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
| 0 | 2026-12-25 session start | in progress |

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
| load / memory sampling during builds (GOAL build discipline) | background sampler, 60 s interval → `/tmp/build_load.log` (`load=<1/5/15 min> avail_MiB=`) | summary pasted in the R8 row; `CMAKE_BUILD_PARALLEL_LEVEL=2` preset cap kept throughout |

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

Subagent total: 3 agents (GOAL cap 3); no agent spawned another.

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

R2 build facts: first full build of the test closure (qgis_core + sicnu libs, -j2 preset-pinned); test registration needed explicit TEST_PREFIX (bare sicnu_add_test names do not contain the binary name — the R2/track-16 finding recorded in sicnu_add_sdk_test's comment); inventory `--out` writes the snapshot then exits 0/1 by findings (test accepts both); OutputCatalog index adoption requires the same record snapshot in the loading catalog.

R2 seams: cartography via registry singletons (`setDirectory`+`reload`+`loadProblems`, corpus docs as truth source); contracts via `ContractDescriptor::toJson`, `buildLiveGraph` on a synthetic root, and the `contract_inventory` binary in `--out`/`--check` mode (genex-injected path); geospatial via exported `rasterMetadataFromJsonText`; processing via `OutputCatalog` save/load round trip; operators via source contract (parse function is anonymous-namespace, input written by an external Python process — behavioral drive requires the managed Python environment probe, not available in linux-dev tests; recorded in DECISIONS D-012).

Reconciliation note (per-round ctest totals): each row's "out of N" is the literal output of the ctest invocation recorded in that round, taken against the build state at that moment. Catch2 `DISCOVERY_MODE=PRE_TEST` registers cases when a test binary is rebuilt, so cases added to a source file whose binary was not subsequently rebuilt stay invisible to `ctest -N` until the next rebuild. Proof for the one affected set: `test_recipes_jsonio_sites` binary mtime 02:41:26 vs source mtime 02:48:00 — the R6 `SidecarOperatorCatalog` ×2 cases were never built or run in R6/R7 (registered 63 vs 65 `TEST_CASE`s in source, `ctest -N` vs grep). The R8 full rebuild rebuilds that binary and refreshes discovery; the authoritative gate-3 count is therefore **65 registered cases** (all 16 `test_*_jsonio_sites` binaries), verified in the R8 row below.

## OUT_OF_SCOPE

| Finding | Where | Owner | Action |
| --- | --- | --- | --- |
| 3 deprecated `Json::Reader` construction sites (lines 73, 98, 126) | `src/processing/framework/run_record_store.cpp` | open PR #2863 (file-level owner; `tests/test_run_record_store.cpp` held by #2867) | listed per Autonomy default #6; not migrated in this track |
| `review/swarm-ui-agent-2026-12-08/FINAL_REPORT.md` missing from repo | review/ | — | UNDETERMINED, DECISIONS D-001 |

## Closing report

(n/a unless runbook step 9 triggers)
