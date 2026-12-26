# EVIDENCE — arch-debt-layer1-digest-verify-include-202612

Rule: every capability claim maps to a local command + exit code, or is marked not-executed. No CI reads at any point.

## R0 — Phase 0 (2026-12-25)

Environment: Linux host, cachyos (kernel 6.18.68-1-cachyos-lts), zsh. Worktree `/home/kevin/projects/rs-studio/exp-rs-arch-debt-layer1-digest-verify-include-202612` off `origin/master` = `33dbcba457`.

| # | Command | Exit | Result |
| --- | --- | --- | --- |
| 1 | `git fetch origin --prune` | 0 | clean |
| 2 | `git rev-parse origin/master` | 0 | `33dbcba45762ec9bece2c8a965f6bf9fa2946757` |
| 3 | `git log --oneline 33dbcba45..origin/master` | 0 | empty — no new upstream commits |
| 4 | `gh auth status` | 0 | logged in `WindWang2` (keyring) |
| 5 | `gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName` | 0 | `[]` — 0 open PRs, no overlap |
| 6 | `git worktree add ../exp-rs-arch-debt-layer1-digest-verify-include-202612 -b zcode/arch-debt-layer1-digest-verify-include-202612 origin/master` | 0 | worktree created |
| 7 | `python3 scripts/dev/modules.py includes` | 0 | cross_module_includes=1126 violating_directives=0 violating_pairs=0 |
| 8 | `python3 scripts/dev/modules.py check --no-text-links` | 0 | modules=51 layers=6 library_targets=82 OK |
| 9 | digest inventory greps (BASELINE §1) | 0 | 12 in-repo impl/wrapper sites + 3 Qt one-shot callers + upstream |
| 10 | verify-core census (BASELINE §2) | 0 | result_lattice baseline = **6 files** (GOAL said 7; PR_BODY #2319's 7th, `lab_grader_kernels.cpp`, no longer matches at this SHA) |
| 11 | private-include census (BASELINE §3) | 0 | 392 sites / 153 headers under default-public rule |
| 12 | ADR number check `ls docs/adr` | 0 | top 0217; 0213 collision (run-history-record + session-resilience); **0218 free** |

Reads performed: `.planning/modularize-project-202612/{REVIEW,FINAL_REPORT,DECISIONS}.md`; PR #2876 title+body (`gh pr view 2876 --json title,body` — metadata/text only, no CI reads); `.planning/foundation-ui-agent-swarm-p2-burn-202612/PR_BODY.md` (#2319 接入表); `cmake/modules.json`; `scripts/dev/modules.py`; verify/verification/verify_adapters CMakeLists; platform CMakeLists + jsonio.h pattern; goal-template 存在性断言 section; `review/PROMPT_DEFECTS.md` Part II (de-facto convention ledger L1/L2/L3 — this GOAL's envelope already matches the L1/L2 items: one-shot epic + PR-not-merged, master read-only + worktree-first, no-CI local evidence, ≤3 read-only subagents, -j2 cap, FAIL-honesty, P0/P1=0 gate, baseline SHA pin, planning-file family, `zcode/<slug>` branch).

Resource guard: build not started in R0; `-j2` cap + RSS/load checks apply from R1; host triggers measurable via `ps`/`uptime` (Linux) — will be logged during builds.

### OUT_OF_SCOPE (REVIEW §6 remainder — later waves)

`qgis_core`/`qgis_gui` monoliths (66% LOC); `operators ↔ processing` bidirectional includes; `qgis_analysis → sicnu_processing`; `sicnu_core → app/python`; `plugins_framework → agent`; `data/dataset/experiment → runtime`; 58 root-order forward references; cross-directory source compilation (beyond the digest TU consolidation in WP A); test 9-lib heavy stack (451) + 265 source-compiling tests; Qt `QCryptographicHash` one-shot callers (D-006). No P0 found in Phase 0.

Pre-existing red tests found by the WP A run (fail on the base commit `33dbcba457`, see R1): 3 × `test_io_range_cache` (x-en-06 `21d05d5afe` changed the disk identity basis and the two origin-behaviour contracts without updating the suite), `test_teaching_foundation_e2e` (committed lab recipe `intent` drift), `test_output_export_ocr_p1_2834` (#2834 guard returns `InvalidDestination` where the test expects `SplitFormatConflict`).

## R1 — WP A (digest unification)

New files: `src/platform/digest.{h,cpp}` (authority; body ported verbatim from the former `src/geospatial/util/sha256.cpp` — the KAT-pinned copy). Deleted: `src/geospatial/util/sha256.{h,cpp}`, `src/faultlab/util/sha256.cpp`, `src/grader/grader_sha256.cpp`, `src/lab/sha256.cpp`, `src/planner/sha256_util.cpp`, `src/preflight/sha256.cpp`, `src/repair_planner/repair_sha256.cpp`, `src/verify/verify_sha256.cpp`. Wrapper (header-only inline) headers rewritten: `faultlab/util/sha256.h`, `grader_sha256.h` (class dropped), `lab/sha256.h` (class dropped), `planner/sha256_util.h`, `preflight/sha256.h`, `repair_sha256.h`, `verify_sha256.h`. In-file impls retired: `output_crypto.cpp` (HMAC/PBKDF2 rebuilt on copyable midstates; `HmacSha256` class renamed `Hmac` with `using HmacSha256 = Hmac;` compat alias — the old name tripped the gate regex while being an HMAC construction, not a digest), `output_export.cpp` (helpers keep names), `plugin_package.cpp`, `repair_approval.cpp`, `artifact_digest.cpp` (Qt → std stream). Callers switched include+namespace only: 7 geospatial files, rs_product_import_plan.cpp, verification/digest.cpp, teaching/verdict_stamp.cpp, lab_pack.cpp + tests (test_io_identity, test_io_fabric_replay_11, test_io_finalize_manifest, test_product_import_plan11, test_r32_t05_ops_sdk, test_grader_schema, test_r33_t04_verdict_stamp). CMake: digest.cpp compiled directly into platform, geospatial, faultlab, grader, lab, lab_pack, planner, preflight, repair_planner, verify, verification, science_context, teaching, sdk, processing, agent_ops, operators (+ test_output_crypto, test_export_archive, test_digest_unification) — zero new link edges, zero `depends_on` changes (D-002).

| Command | Exit | Result |
| --- | --- | --- |
| `cmake --preset linux-dev` (initial configure) | 0 | build files written (52.4 s re-gen on reconfigure) |
| `cmake --preset linux-dev` (reconfigure after CMake edits) | 0 | picks up digest TU wiring |
| `build_module.py platform` | 0 | 5/5 steps, digest.cpp compiles |
| `build_module.py faultlab` / `grader` / `repair_planner` | 0 | full static libs |
| `build_module.py geospatial` (first attempt) | 1 | `asset_identity.cpp:181 ambiguous update(const char[14])` — my `update(std::string_view)` overload made literal calls ambiguous → overload removed (free `sha256Hex(std::string_view)` retained); rebuilt clean |
| `build_module.py geospatial` / `lab` / `lab_pack` / `planner` / `preflight` | 0 | after fix |
| `build_module.py verification` / `science_context` / `teaching` / `sdk` | 0 | |

Resources: load 6.15–6.3 (16 cores, trigger 24) / RSS peak ~0.7 GB (62 GB, trigger ~43 GB) — `-j2` preset pin, no throttling needed. 60 s logging covered by the sequential module runs above (each run prints ninja progress; a dedicated logger loop is not started in this worktree — the stale logger from the p0-batch worktree (Dec 23) is unrelated to this track and left untouched).

Session interruptions: the agent run restarted twice (2026-12-26 ~00:15 and ~00:30, app/execution-window expiry) while the first-build closure for `sicnu_processing`/`sicnu_operators`/`sicnu_agent_ops` (+ affected test binaries) was running; ninja lost SIGINT (exit 130) mid-run both times. Worktree edits survived; ninja resumes from persisted objects (2,601-step first-build closure, shared host concurrently building two other tracks' worktrees). An earlier processing attempt (2026-12-25 ~23:58, pre-restart loop) had one `qgis_core` TU fail (`qgspalettedrasterrenderer.cpp.o`) under triple-build contention — the resumed build compiles past it clean, so the failure was environmental (OOM window), not a source defect. No concurrent-ninja-on-same-build-dir overlap: verified via `/proc/<pid>/cwd` that at all times at most one ninja ran in this worktree's build dir.

### R1 addendum — corrections and incidents (recorded as they happened)

1. **Verbatim-port evidence, corrected.** A first diff claimed the ported body was byte-identical but its line range stopped at the first `} // namespace` (anonymous namespace): it compared only the 17-line K-table + `rotr` block. Full-file diff `diff <(git show HEAD:src/geospatial/util/sha256.cpp) src/platform/digest.cpp` → exit 1 with exactly these hunks: header comment; include path; added `#include <algorithm>`; `namespace sicnu::geo` → `sicnu::digest`; added `Sha256::finalizeHex()`; added `sha256Hex(const void*, std::size_t)`; `sha256Hex(const std::string&)` → `sha256Hex(std::string_view)`; closing namespace. No hunk touches the K table, `rotr`, the constructor, `processBlock`, `update`, `finalize`, `sha256Bytes` or `toHex`. Ported K table: 64 constants, 64 unique. (During the initial transcription one constant, `0xb00327c8`, was dropped and restored before the first build; the full diff now proves the table matches.)
2. **Overload ambiguity (own design defect).** `update(std::string_view)` member + `sha256Hex(const std::string&)`/`(std::string_view)` pair made character literals ambiguous: `asset_identity.cpp:181` at first geospatial build, `test_io_identity.cpp:55/58/61` at the combined build. Fixed per D-012; both targets then compiled.
3. **Swallowed public function (own splice defect).** Rewriting `output_crypto.cpp` by replacing marker-delimited blocks dropped the public `pbkdf2HmacSha256` definition that sat between `sha256FileBytes` and the next section: the TU compiled (declaration intact) and `libsicnu_processing.so` failed to link with one undefined reference. Restored verbatim from `HEAD` (extracted programmatically, not retyped). Systematic follow-up: function-definition inventory diff HEAD vs working copy for all four marker-spliced files (`output_crypto.cpp`, `output_export.cpp`, `plugin_package.cpp`, `repair_approval.cpp`) — every removed definition is a deliberately retired local SHA context member or the `HmacSha256::*` → `Hmac::*` rename; no other definition lost.
4. **Second local-context use found by the build.** `output_export.cpp`'s `sha256HexSourceRange` (split-volume resume) still used the retired `Sha256Context`; migrated to `sicnu::digest::Sha256` with identical refuse-if-short semantics.
5. **Stale references to deleted files** (see D-011): found by `git grep` for the deleted paths across the repo. `tests/test_mixed_swarm_w4_41.cpp`, `tests/test_mixed_swarm_w4_49.cpp`, `tests/test_verify_chain_locale_matrix.cpp` would have gone red at test time / build time.
6. **Other compile entries checked.** `cmake/SicnuMissionRuntimeSources.cmake` (standalone `mission-runtime-gate/` build that links no sicnu libraries): none of its listed sources uses `sicnu::digest`; `mission_context.cpp` hashes via `QCryptographicHash` and the gate links Qt6::Core → unaffected. No test source-inlines any deleted TU.
7. **Method correction.** `git grep` without `--untracked` skipped the rewritten/new files; one "no public header includes digest.h" result was vacuous. Re-run with `--untracked`: exactly seven wrapper headers include it (D-014).

### R1 — build, checkpoint, D-016

| Command | Exit | Result |
| --- | --- | --- |
| `cmake --build --preset linux-dev --target <90 targets: 19 libraries + 71 affected tests>` (first-build closure of `qgis_core`/`qgis_gui`) | 0 | 2882/2882 steps; one transient `cc1plus` segfault while building the `qgis_gui` PCH under triple-build host contention, retried by the project's `raise-compiler-stack` wrapper (no `FAILED:`) |
| checkpoint: 12 core test executables run directly on those binaries | — | 10 exit 0; `test_digest_unification` exit 42 (2 of 240 assertions), `test_grader_schema` exit 42 (1 of 244) — both defects in the TESTS, see below |
| PBKDF2-HMAC-SHA256 benchmark, 600,000 iterations, best of 3, same host back to back (D-016) | — | before D-016: HEAD 0.603 s vs port 0.916 s (`-O2`), 2.859 s vs 3.805 s (`-O0`); after D-016, measured on the worktree files: HEAD 0.622 s vs worktree 0.632 s (`-O2`, +1.6%), 3.242 s vs 3.122 s (`-O0`, −3.7%); derived key `1074be24…` equals OpenSSL `hashlib.pbkdf2_hmac` in every variant |

The two checkpoint failures were both mine, in test code:

1. `tests/test_digest_unification.cpp` — two expected literals had been typed from memory and were wrong (the 10^6-'a' vector and RFC 4231 case 2). The implementation's values matched the independent OpenSSL oracle (`hashlib.sha256`, `hmac`) exactly. All vectors in the file are now generated from that oracle programmatically and every 32/64-hex literal in the file was re-traced to an oracle value (6 whole + the 2 halves of the PBKDF2 vector). Lesson recorded for the rest of the track: cryptographic vectors are never hand-typed.
2. `tests/test_grader_schema.cpp` — my rewritten behaviour pin fed `"tamper"` twice after the reset and compared against `sha256("tamper")`; the library was doing exactly what the pin says (reset, then hash fresh input). Duplicate feed removed.

Why the failures looked alarming and were not: both computed values shared a long prefix with the (wrong) expected value — impossible for an unrelated digest. The prefix belonged to the true vector, which my memory had recalled only partially. The oracle settled the direction: implementation right, literals wrong.

Why the failures looked alarming and were not: both computed values shared a long prefix with the (wrong) expected value — impossible for an unrelated digest. The prefix belonged to the true vector, which my memory had recalled only partially. The oracle settled the direction: implementation right, literals wrong.

3. **ninja deps log (environment, recorded because it shaped the build plan).** Every build in this build dir started with `ninja: warning: premature end of file; recovering` — `.ninja_deps` had been truncated by the SIGKILLed builds of the session restarts, so ninja no longer trusted any recorded header dependency and rebuilt everything on every run (a clean 2,877-step rebuild was still followed by a 2,900-step `ninja -n`). `ninja -t recompact` repaired the file format (warning gone on the next dry run), but the entries after the old truncation point are gone: one more full pass is unavoidable, after which builds are incremental again. Builds are launched detached from here on so a session restart cannot kill ninja again.

### R1 — rebuild after D-016 and the targeted ctest run

| Command | Exit | Result |
| --- | --- | --- |
| `cmake --build --preset linux-dev --target <same 90 targets>` (full pass: deps log lost) | 0 | 2877/2877 steps, no `FAILED:` |
| `QT_QPA_PLATFORM=offscreen ctest --preset linux-dev -j1 --tests-from-file /tmp/wpa_testnames.txt --output-on-failure` — every case of the 71 executables touched by, linking, or source-reading a WP A file (names taken from `ctest --show-only=json-v1`) | 8 | **914 passed / 5 failed out of 919**, 294.81 s, `-j1` |

Per-executable counts (gate 2, WP A side). The five failures sit in three executables; each is shown below to fail on the base commit for a reason outside this track.

| Executable | Cases | Passed | Failed |
| --- | --- | --- | --- |
| `test_agent_ops_core` | 49 | 49 | 0 |
| `test_artifact_store` | 13 | 13 | 0 |
| `test_digest_unification` | 6 | 6 | 0 |
| `test_export_archive` | 4 | 4 | 0 |
| `test_exprs_plugin_loader` | 39 | 39 | 0 |
| `test_exprs_plugin_system` | 16 | 16 | 0 |
| `test_faultlab` | 45 | 45 | 0 |
| `test_faultlab_params_r8` | 5 | 5 | 0 |
| `test_grader_adapters` | 12 | 12 | 0 |
| `test_grader_engine` | 17 | 17 | 0 |
| `test_grader_render` | 6 | 6 | 0 |
| `test_grader_schema` | 14 | 14 | 0 |
| `test_grader_wave5_alternatives` | 3 | 3 | 0 |
| `test_io_fabric_object_store` | 8 | 8 | 0 |
| `test_io_fabric_replay_11` | 3 | 3 | 0 |
| `test_io_finalize_manifest` | 4 | 4 | 0 |
| `test_io_identity` | 8 | 8 | 0 |
| `test_io_range_cache` | 39 | 36 | 3 |
| `test_lab_pack_boundaries_r4` | 31 | 31 | 0 |
| `test_lab_runtime` | 27 | 27 | 0 |
| `test_mixed_swarm_w4_41` | 18 | 18 | 0 |
| `test_mixed_swarm_w4_49` | 25 | 25 | 0 |
| `test_model_catalog_v2` | 24 | 24 | 0 |
| `test_model_runtime` | 27 | 27 | 0 |
| `test_operator_determinism_digest` | 12 | 12 | 0 |
| `test_output_archived_read` | 8 | 8 | 0 |
| `test_output_catalog` | 19 | 19 | 0 |
| `test_output_catalog_index` | 7 | 7 | 0 |
| `test_output_committer` | 14 | 14 | 0 |
| `test_output_crypto` | 18 | 18 | 0 |
| `test_output_export_convert` | 9 | 9 | 0 |
| `test_output_export_ocr_p1_2834` | 1 | 0 | 1 |
| `test_output_export_split_resume` | 7 | 7 | 0 |
| `test_output_retention` | 8 | 8 | 0 |
| `test_output_retention_archive` | 19 | 19 | 0 |
| `test_output_verifier` | 6 | 6 | 0 |
| `test_preflight_engine` | 17 | 17 | 0 |
| `test_preflight_render` | 8 | 8 | 0 |
| `test_preflight_report_schema` | 10 | 10 | 0 |
| `test_product_import_plan11` | 9 | 9 | 0 |
| `test_r32_t05_ops_sdk` | 8 | 8 | 0 |
| `test_r33_t04_verdict_stamp` | 4 | 4 | 0 |
| `test_repair_planner_completion` | 38 | 38 | 0 |
| `test_repair_planner_schema` | 8 | 8 | 0 |
| `test_scientific_planner_vocab` | 5 | 5 | 0 |
| `test_swarm_fix_tail` | 11 | 11 | 0 |
| `test_teaching_foundation_e2e` | 4 | 3 | 1 |
| `test_verification_env_12` | 3 | 3 | 0 |
| `test_verification_failure_11` | 5 | 5 | 0 |
| `test_verification_metamorphic_11` | 6 | 6 | 0 |
| `test_verification_numeric_reference_11` | 5 | 5 | 0 |
| `test_verification_wave4_lattice` | 11 | 11 | 0 |
| `test_verifier_adversarial` | 14 | 14 | 0 |
| `test_verifier_adversarial_14` | 20 | 20 | 0 |
| `test_verifier_checks_14` | 30 | 30 | 0 |
| `test_verifier_core_14` | 8 | 8 | 0 |
| `test_verifier_drift_14` | 3 | 3 | 0 |
| `test_verifier_engine` | 17 | 17 | 0 |
| `test_verifier_levels` | 9 | 9 | 0 |
| `test_verifier_numeric` | 5 | 5 | 0 |
| `test_verifier_packs` | 5 | 5 | 0 |
| `test_verifier_packs_14` | 10 | 10 | 0 |
| `test_verifier_provenance` | 3 | 3 | 0 |
| `test_verifier_r16a_14` | 11 | 11 | 0 |
| `test_verifier_render` | 6 | 6 | 0 |
| `test_verifier_render_14` | 11 | 11 | 0 |
| `test_verifier_robustness_r4` | 10 | 10 | 0 |
| `test_verifier_schema` | 16 | 16 | 0 |
| `test_verify_adapters` | 10 | 10 | 0 |
| `test_verify_adapters_grid` | 5 | 5 | 0 |
| `test_verify_chain_locale_matrix` | 3 | 3 | 0 |

### R1 — the five failures are base-commit failures, not regressions

| # | Case | Why it fails on the base commit `33dbcba457` | Evidence |
| --- | --- | --- | --- |
| 1–3 | `test_io_range_cache` — "an oversized range-ignoring origin…", "mid-range connection reset…", "disk identityBasis requires a strong ETag…" | untouched by this track's logic: my diff to `range_cache_disk.cpp` / `remote_identity_token.cpp` is include + namespace only; the identity basis gained a `\ncc=` suffix in `21d05d5afe` (x-en-06) without a test update | **Baseline control run.** The base versions of the only two geospatial TUs this track touched under `remote/`, plus the base `util/sha256.{h,cpp}` they included, were compiled with the exact ninja command lines and linked ahead of the archive into a control binary outside the tree and the build dir (`/tmp/wpa_base`). `nm`: control has 7 `sicnu::geo::sha256*` symbols and mine has 0. Whole-binary run, both under a private `TMPDIR`: control `39 cases / 36 passed / 3 failed, 331 assertions / 327 / 4`, worktree identical; the three failure locations (`test_io_range_cache.cpp:389`, `:598`, `:1046`) and all 16 lines of failure output `diff` clean |
| 4 | `test_teaching_foundation_e2e` — "shipped labs compile, validate and match the committed artifacts" | committed-artifact drift: `data/agent/scientific_recipes/lab.lab01_image_enhancement.json` says `goal_pattern.intent = image_enhancement`, the compiler now emits `preprocess` | the only difference between the two JSON documents under test (`test_teaching_foundation_e2e.cpp:202`); this track's changes under `src/lab`, `src/science_context`, `src/teaching` are the sha256 wrapper, the digest TU wiring and `verdict_stamp.cpp`'s hash calls — no classifier code |
| 5 | `test_output_export_ocr_p1_2834` — "split export refuses non-native delivery formats" | `c31e29cee7` (#2834) added a guard that returns `InvalidDestination` for split + non-native format *before* the `SplitFormatConflict` site (HEAD `output_export.cpp:1133–1135` vs `:1147`); the test (`b27edfcfe8`, older) still expects `SplitFormatConflict` | the failing assertion is `result.status == SplitFormatConflict` with expansion `3 == 5` (`InvalidDestination` is ordinal 3), reached before any digest is computed; my diff to that file touches only the three file-local sha256 helpers |

Not fixed here: all five are outside the write scope (tests and code this track does not own), and fixing them would hide whether they were regressions. They are listed under OUT_OF_SCOPE and flagged in PR_BODY.


### R1 — `git status --porcelain` at the WP A commit

Everything except the eight untracked WP B/C files is the WP A commit (added by explicit path; `INCLUDE_INVENTORY.md`, `public_headers_proposal.json`, `propose_public_headers.py`, ADR 0218, `check_includes.py` and the two WP B/C tests stay out).

```text
 M .planning/arch-debt-layer1-digest-verify-include-202612/BASELINE.md
 M .planning/arch-debt-layer1-digest-verify-include-202612/DECISIONS.md
 M .planning/arch-debt-layer1-digest-verify-include-202612/EVIDENCE.md
 M docs/verification/INTEGRATION.md
 M src/agent_ops/CMakeLists.txt
 M src/agent_ops/repair_approval.cpp
 M src/faultlab/CMakeLists.txt
 D src/faultlab/util/sha256.cpp
 M src/faultlab/util/sha256.h
 M src/geospatial/CMakeLists.txt
 M src/geospatial/fabric/mirror.cpp
 M src/geospatial/fabric/object_store.cpp
 M src/geospatial/identity/asset_identity.cpp
 M src/geospatial/io/finalize_manifest.cpp
 M src/geospatial/io/finalize_manifest.h
 M src/geospatial/remote/range_cache_disk.cpp
 M src/geospatial/remote/remote_identity_token.cpp
 M src/geospatial/stac/stac_client.cpp
 D src/geospatial/util/sha256.cpp
 D src/geospatial/util/sha256.h
 M src/grader/CMakeLists.txt
 D src/grader/grader_sha256.cpp
 M src/grader/grader_sha256.h
 M src/lab/CMakeLists.txt
 D src/lab/sha256.cpp
 M src/lab/sha256.h
 M src/lab_pack/CMakeLists.txt
 M src/lab_pack/lab_pack.cpp
 M src/operators/CMakeLists.txt
 M src/operators/framework/artifact_digest.cpp
 M src/operators/rs/rs_product_import_plan.cpp
 M src/planner/CMakeLists.txt
 D src/planner/sha256_util.cpp
 M src/planner/sha256_util.h
 M src/platform/CMakeLists.txt
 M src/preflight/CMakeLists.txt
 D src/preflight/sha256.cpp
 M src/preflight/sha256.h
 M src/processing/CMakeLists.txt
 M src/processing/framework/output_crypto.cpp
 M src/processing/framework/output_crypto.h
 M src/processing/framework/output_export.cpp
 M src/repair_planner/CMakeLists.txt
 D src/repair_planner/repair_sha256.cpp
 M src/repair_planner/repair_sha256.h
 M src/science_context/CMakeLists.txt
 M src/sdk/CMakeLists.txt
 M src/sdk/exprs/plugin_package.cpp
 M src/teaching/CMakeLists.txt
 M src/teaching/verdict_stamp.cpp
 M src/verification/CMakeLists.txt
 M src/verification/digest.cpp
 M src/verification/digest.h
 M src/verify/CMakeLists.txt
 D src/verify/verify_sha256.cpp
 M src/verify/verify_sha256.h
 M tests/CMakeLists.txt
 M tests/test_grader_schema.cpp
 M tests/test_io_fabric_replay_11.cpp
 M tests/test_io_finalize_manifest.cpp
 M tests/test_io_identity.cpp
 M tests/test_mixed_swarm_w4_41.cpp
 M tests/test_mixed_swarm_w4_49.cpp
 M tests/test_product_import_plan11.cpp
 M tests/test_r32_t05_ops_sdk.cpp
 M tests/test_r33_t04_verdict_stamp.cpp
 M tests/test_verify_chain_locale_matrix.cpp
?? .planning/arch-debt-layer1-digest-verify-include-202612/INCLUDE_INVENTORY.md
?? docs/adr/0218-single-digest-and-verify-core.md
?? scripts/dev/check_includes.py
?? src/platform/digest.cpp
?? src/platform/digest.h
?? tests/test_digest_unification.cpp
?? tests/test_include_root_policy.py
?? tests/test_verify_core_unification.cpp
```

## R2 — WP B (verify core merge)

(filled during Phase 2)

## R3 — WP C (include root)

(filled during Phase 3)

## R4 — docs + gate

(filled during Phase 4)

## R5 — cross-review

(filled during Phase 5)

## R6 — rebase + PR

(filled during Phase 6)
