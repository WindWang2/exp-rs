# EVIDENCE — autosave-background-write-202701

Format: every capability claim = local command + exit code. No CI reads anywhere in this track.

## Phase 0 (2027-01-01)

| Claim | Command | Exit | Result |
| --- | --- | --- | --- |
| origin/master SHA | `git rev-parse origin/master` | 0 | `5dcd616996c4d7d0c1650299bb3af3906618c515` |
| commits since GOAL baseline | `git log --oneline 6d6d8ddb9..origin/master` | 0 | 4 commits (#3052, #3053 merges) |
| gh auth | `gh auth status` | 0 | WindWang2, keyring |
| open PRs | `gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName` | 0 | `[]` |
| open issues | `gh issue list --state open --limit 20 --json number,title` | 0 | only #2857 |
| PR 3050 Still-open | `gh pr view 3050 --json title,body` | 0 | quoted in GOAL/BASELINE |
| PR 3051 tail | `gh pr view 3051 --json body` | 0 | "UI3-02-F13 is not in this change…" |
| #2857 checker comment | `gh issue view 2857 --comments` | 0 | UI3-02-F13 remains |
| ADR 0224/0225 exist on origin | `git ls-tree origin/master docs/adr/` + `git cat-file -e` | 0 | both present |
| worktree created | `git worktree add ../exp-rs-autosave-background-write-202701 -b zcode/autosave-background-write-202701 origin/master` | 0 | HEAD=5dcd616996 |
| planning whitelist | `git check-ignore -v .planning/.../GOAL.md` | 0 | matches negation `!.planning/autosave-background-write-202701/*.md` (whitelisted); `git add` acceptance below |
| GOAL.md indeterminate words | `grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/autosave-background-write-202701/GOAL.md | grep -vc "grep -E"` | 1 (0 matches) | 0 ✓ (re-verified with the unescaped regex at certification: 0) |

### Build evidence

| Claim | Command | Exit | Result |
| --- | --- | --- | --- |
| configure | `cmake --preset linux-dev` (worktree) | 0 | 2027-01-01 23:47, worktree `.build/linux-dev` |
| full build attempt (abandoned) | `cmake --build --preset linux-dev` | killed | 600/29218 edges in ~10 min; sibling session's build on the same host (load ≈ 14, 6 cc1plus) + fresh-worktree ccache misses (110079 vs 109795 baseline) → switched to targeted closure per DECISIONS D-12 |
| targeted closure build | `cmake --build --preset linux-dev --target test_autosave_background test_autosave_store test_recovery_dialog test_session_window_wiring test_contract_rulings_w1_app test_atomic_fs_caller_contract` | 0 | **BUILD_EXIT=0**; `[2929/2929] Linking CXX executable tests/test_autosave_background`; first attempt failed on the two master-broken `slots` TUs (see OUT_OF_SCOPE), renamed, resumed green |
| ctest -N match counts (WP-A) | `ctest -N -R 'test_autosave_background::'` | 0 | **1** (measurement case) |
| ctest -N baseline table | `ctest -N -R 'test_session_window_wiring::\|test_contract_rulings_w1_app::\|test_autosave_store::\|test_recovery_dialog::'` | 0 | **22** |
| WP-A measurement run (PRE-change) | `ctest -R 'test_autosave_background::' -j1` then `-s` capture | 0 | 100% passed (3.08 s); **layers=3 → median 9 ms; layers=40 → median 70 ms** (sync GUI-thread path) |
| baseline targets run (WP-A) | `ctest -R 'test_session_window_wiring::\|test_contract_rulings_w1_app::\|test_autosave_store::\|test_recovery_dialog::' -j1` | 0 | **22/22 passed** (10.42 s) |

### Resource log (builds)

Resource monitor `/tmp/autosave-build-resource.log` (60 s cadence, load % of 16 cores + build-tree RSS MiB):
```
23:50:09 load=657% rss=2232MiB
23:51:09 load=1083% rss=3022MiB
23:52:09 load=1358% rss=2504MiB
23:53:09 load=936% rss=2483MiB
23:54:09 load=908% rss=3032MiB
23:57:09 load=1417% rss=3399MiB
23:59:10 load=1130% rss=4362MiB
```
(load includes the sibling session's build; RSS max 4.4 GiB ≪ 70% of 62 GiB; load peak 14.2 < 24 = 1.5× cores → -j2 kept, no -j1 fallback triggered.)

## First commit

`829886a808 chore(planning): autosave-background-write-202701 GOAL + Phase 0 baseline` — `.gitignore` whitelist + 7 planning files.

### `git status --porcelain` per work-package commit (runbook step 3)

Before **WP-A** (b8eb966d54), after staging the WP-A set:
```
 M .planning/autosave-background-write-202701/BASELINE.md
 M .planning/autosave-background-write-202701/DECISIONS.md
 M .planning/autosave-background-write-202701/EVIDENCE.md
 M .planning/autosave-background-write-202701/PR_BODY.md
 M docs/USER_GUIDE.en.md
 M docs/USER_GUIDE.md
 M docs/adr/0224-product-contract-rulings-2026-12.md
 M docs/development/master-residuals.md
 M docs/development/session-resilience.md
 M src/app/CMakeLists.txt
 M src/app/main_window.cpp
 M src/app/main_window.h
 M src/processing/providers/qgis_algorithms/algorithms/raster/raster_calculator.cpp
 M src/processing/providers/qgis_algorithms/algorithms/remote_sensing/band_math_algorithm.cpp
 M tests/CMakeLists.txt
?? docs/adr/0226-autosave-background-write.md
?? src/app/session/autosave_writer.cpp
?? src/app/session/autosave_writer.h
?? tests/test_autosave_background.cpp
```
(docs/ files were deliberately left for the WP-D commit; committed in WP-A: planning + src/app + tests + the two processing renames.)

**WP-B/WP-C** (6e1bf91042): committed `src/app/main_window.{h,cpp}`, `tests/test_autosave_background.cpp`, `tests/test_session_window_wiring.cpp`, `scripts/dev/check_phase8_processing_shell.py` — 5 files, +713/−143; working tree held only the WP-D docs (stashed across the rebase).

**WP-D** (cc35274464): committed the 9 files listed in its `git status --porcelain`:
```
 M .planning/autosave-background-write-202701/BASELINE.md
 M .planning/autosave-background-write-202701/EVIDENCE.md
 M docs/USER_GUIDE.en.md
 M docs/USER_GUIDE.md
 M docs/adr/0224-product-contract-rulings-2026-12.md
 M docs/development/master-residuals.md
 M docs/development/session-resilience.md
 M resources/translations/sicnu_zh_CN.ts
?? docs/adr/0226-autosave-background-write.md
```

## WP-A / WP-B / WP-C / WP-D evidence sections

### WP-A (commit b8eb966d54)

- Build green (see Build evidence above); measurement run recorded PRE-change medians 9 ms / 70 ms; baseline targets 22/22 passed.

### WP-B/WP-C (commit 6e1bf91042)

| Claim | Command | Exit | Result |
| --- | --- | --- | --- |
| incremental rebuild (async path + full tests) | `cmake --build --preset linux-dev --target test_autosave_background test_session_window_wiring test_contract_rulings_w1_app` | 0 | after fixing 2 compile errors (mutable-lambda capture; duplicated decl from the patch insert) + 4 test-compile errors (qualified static, writeEntry marker, QFile ternary, setProjectTitle absent in fork) |
| `ctest -N -R 'test_autosave_background::'` | 0 | **8** (≥ 8 ✓ gate 1 match) |
| gate run #1 | `ctest -R 'test_autosave_background::' -j1` | 1 | 4/8 — diagnosed: test-side issues (await-before-trigger; Absolute=false is the per-project norm; 250 ms notification merge window; clear's remove_all empties contents; docs carry no XML declaration) — NO production-code defects |
| gate run #2 (final) | `ctest -R 'test_autosave_background::' -j1` | 0 | **100% passed out of 8** (36.8 s) — measurement 8/70 ms; responsive 31 ms trigger-to-return + 48585 zero-ms fires under a 2 s delay; equivalence/merge/failure/flush all green |
| existing targets | `ctest -R 'test_contract_rulings_w1_app::\|test_autosave_store::\|test_recovery_dialog::' -j1` | 0 | 18/18 — **UI3-02-F13 source pins survive the async refactor** |
| wiring adaptation | `ctest -R 'test_session_window_wiring::' -j1` | 0 | 4/4 (bounded await added per D-4) |
| build-graph gates | `ctest -R '^phase_gates$\|^module_registry$'` | 0 | **both passed**; phase 8 TU gate updated per its own history-line convention (247→248, shell_core 20→21, autosave-background-write-202701/ADR 0226 noted) |
| POST-change measurement | `-s "[measurement]"` | 0 | layers=3 → 8 ms; layers=40 → 70 ms; (2 s delay case → 31 ms, 48585 fires) |

### WP-D

| Claim | Command | Exit | Result |
| --- | --- | --- | --- |
| lupdate regeneration | `cmake --build --preset linux-dev --target sicnu_i18n_update` | 0 | 24815 sources, **39 new** (2 this track + 37 pre-existing untranslated from the uncompiled batch) |
| translation fill | script (39 entries) | 0 | filled 39; unfinished remaining **0** |
| freshness gate | `python3 scripts/check_translation_freshness.py` | 0 | **PASS (unfinished=0, new=0)** |

### Certification (final rebase @ cc35274464, 2027-01-02)

| Claim | Command | Exit | Result |
| --- | --- | --- | --- |
| post-rebase build of all track targets | `cmake --build --preset linux-dev --target test_autosave_background test_autosave_store test_recovery_dialog test_session_window_wiring test_contract_rulings_w1_app test_atomic_fs_caller_contract` | 0 | **FINAL_BUILD_EXIT=0** |
| consolidated post-rebase run | `ctest -R 'test_autosave_background::\|test_session_window_wiring::\|test_contract_rulings_w1_app::\|test_autosave_store::\|test_recovery_dialog::\|^phase_gates$\|^module_registry$' -j1` | 0 | **32 tests (31 FAST + 1 SLOW), exit 0 — 100% passed** |
| existence assertion 1 (skills) | goal-template command 1 | 0 | empty output — pass |
| existence assertion 2 (docs paths) | goal-template command 2 | 0 | empty output — pass |
| scope guards | `git diff --name-only origin/master -- .github` / `-- src/core` | 0 | both EMPTY |
| evidence hygiene | `grep -c run_fast_suite EVIDENCE.md` | 1 (0 matches) | 0 |
| gate 9 spot | `grep -c 后台 docs/development/session-resilience.md` → 1; `test -s docs/adr/0226-...md` → 0 | ✓ | |
| gate 12 | indeterminate words in GOAL.md → 0 | ✓ | |
| evidence hygiene (exact string) | `grep -c 'run_fast_suite\.py' EVIDENCE.md` | 1 (0 matches) | gate-10 string absent ✓ (the bare-string row above is this row's own command quote) |
| local-gate (rerun with track ctest selection) | `bash scripts/local-gate.sh --fast --targets 'test_autosave_background test_session_window_wiring' --tests 'test_autosave_background::\|test_session_window_wiring::\|test_contract_rulings_w1_app::\|test_autosave_store::\|test_recovery_dialog::\|test_atomic_fs_caller_contract::\|^phase_gates$\|^module_registry$'` | 0 | **GATE_EXIT=0**; configure PASS / build PASS / ctest PASS (matched **50** test(s), all pass) / node PASS (148 pass, 0 fail, 25 skipped) / translations PASS / words PASS / github PASS. First attempt (exit 1): the default ctest selection includes `*_NOT_BUILT` sentinel tests (Not Run → ctest nonzero) because `--targets` only feeds the build step; `--tests` scopes ctest to this track's families, `--targets` still feeds the build. Full summary block in the run log, pasted verbatim: configure PASS · build PASS (parallelism 2) · ctest PASS · node PASS · translations PASS · words PASS · github PASS · exit=0 |

### R2 adversarial-review fixes + final re-verification (2027-01-02)

Review R2 (subagent #2) returned **P0=0, P1=0, P2=2, P3=9**; dispositions in REVIEW_LOG.md (R2 rows) and DECISIONS.md D-16. Code fixes: merge gate broadened to any in-flight job (R2-P2-1), marker-read abort before invalidation (R2-P3-5), joinFinishedWorker under the mutex (R2-P3-3), runJob try/catch (R2-P3-8), staged-attachments orphan removal (R2-P3-7), soft-bound docs (R2-P2-2), test delay-hook RAII guard (R2-P3-9), comment fixes (R2-P3-6/-P3-10).

| Claim | Command | Exit | Result |
| --- | --- | --- | --- |
| post-R2 rebuild of all track targets | `cmake --build --preset linux-dev --target test_autosave_background test_session_window_wiring test_contract_rulings_w1_app test_autosave_store test_recovery_dialog test_atomic_fs_caller_contract` | 0 | **R2_BUILD_EXIT=0** (31/31 edges incl. both changed app TUs + test TU) |
| `-N` counts after the fixes | `ctest -N -R 'test_autosave_background::'` / `…wiring\|rulings\|store\|recovery\|atomic-fs…` / `^phase_gates$` / `^module_registry$` / `UI3-02-F13` | 0 | **8** / **40** / **1** / **1** / **2** — unchanged (≥8 / gate 5 / gate 7 ✓) |
| consolidated run on the fixed tree | `ctest -R 'test_autosave_background::\|test_session_window_wiring::\|test_contract_rulings_w1_app::\|test_autosave_store::\|test_recovery_dialog::\|test_atomic_fs_caller_contract::\|^phase_gates$\|^module_registry$' -j1` | 0 | **R2_CTEST_EXIT=0 — 100% tests passed out of 50** |
| existence assertions (goal-template cmds 1+2) | skills-dir / docs-path loops | 0 | both EMPTY — pass |
| gate 11 grep | `grep -cE '\| P0 \|\|\| P1 \|.*open' REVIEW_LOG.md` (markdown-escaped form of the GOAL's literal `grep -cE '\| P0 \||\| P1 \|.*open' …`) | 0 matches | **0** ✓ (P0/P1 counts: R1 0+0, R2 0+0, R3 0+0) |
| gate 12 grep | unescaped indeterminate-words regex on GOAL.md | 0 matches | **0** ✓ |

### Final pre-push gate (review-fix tree, 2027-01-02)

| Claim | Command | Exit | Result |
| --- | --- | --- | --- |
| final local-gate on the complete tree (all R2 fixes + all docs) | `bash scripts/local-gate.sh --fast --targets 'test_autosave_background test_session_window_wiring' --tests 'test_autosave_background::\|test_session_window_wiring::\|test_contract_rulings_w1_app::\|test_autosave_store::\|test_recovery_dialog::\|test_atomic_fs_caller_contract::\|^phase_gates$\|^module_registry$'` | 0 | **FINAL_GATE_EXIT=0**; summary pasted verbatim: configure PASS · build PASS · ctest PASS (matched 50) · node PASS · translations PASS · words PASS · github PASS · exit=0 |
| final greps (post-gate re-check) | gate-11 grep / gate-12 grep as above | 0 / 0 | **0** / **0** ✓ |
| scope guards | `git diff --name-only origin/master -- .github` / `-- src/core` | 0 | both EMPTY |
| porcelain before the review-fix commit | `git status --porcelain` | 0 | `M` .planning/…/{BASELINE,DECISIONS,EVIDENCE,PLAN,PR_BODY,REVIEW_LOG}.md · `M` docs/USER_GUIDE{,.en}.md · `M` docs/adr/0226-autosave-background-write.md · `M` docs/adr/README.md · `M` docs/development/{master-residuals,session-resilience}.md · `M` src/app/main_window.cpp · `M` src/app/main_window.h · `M` src/app/session/autosave_writer.cpp · `M` src/app/session/autosave_writer.h · `M` tests/test_autosave_background.cpp (17 files, no untracked) |

## OUT_OF_SCOPE

- **P0 (out of scope) — master build blocker fixed minimally**: commit `90181ed25c` ("Land the 2027-01-01 performance, lab, and satellite-format work", inside the GOAL's captured baseline `6d6d8ddb9`) introduced `std::vector<BandSlot> slots;` in TWO processing files. `slots` is a Qt macro (empty when `QT_NO_KEYWORDS` is off, and the `rs_processing_providers_qgis` subtarget does not define it), so both TUs fail to compile on origin/master:
  - `src/processing/providers/qgis_algorithms/algorithms/raster/raster_calculator.cpp:162` ("error: 没有声明任何东西" at the declaration; cascading errors at :172/:190)
  - `src/processing/providers/qgis_algorithms/algorithms/remote_sensing/band_math_algorithm.cpp:148`
  Fix applied by this track (minimal, mechanical): rename `slots` → `bandSlots` (6 occurrences total). No behavior change. Evidence: `ninja` failure log in the targeted-closure build (exit masked by the tail pipe; `ninja: build stopped: subcommand failed`), re-run green afterwards. The files are outside this track's write scope — recorded here and at the top of PR_BODY per GOAL default 6.
- Thread-safe project snapshot design (would remove the serialize cost from the GUI thread too — ADR 0226 Follow-ups).
- Manual-save / Save-As backgrounding.
- Staging-file sweep after crashes (orphaned `sicnu-autosave-<pid>-*.qgs` in TempLocation left to OS temp hygiene).
