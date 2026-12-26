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

Decisions left to the owner (D-023): Qt remains a second provider of SHA-256 — 68 non-upstream files call `QCryptographicHash` at the base commit (57 for SHA-256), among them nine repo-defined helper functions (`teaching_admin/json_util.h` ×3, `agent/cartography` ×3, `agent/harness/workflow_ir.cpp`, `experiment` ×2); converging them means a sweep of four modules outside this track's write scope, all-or-nothing rather than piecemeal. `tools/sha256.{h,cpp}` (sample foundry) is a separate copy outside `src/`. `scripts/dev/README.md` has no row for `check_includes.py` (file outside the write scope).

Additional pre-existing failures surfaced by the WP B run (proven against a base-commit control, see R2): 3 × `build wiring drift` — `cli_outputs_crypto_shim` embeds `outputs_crypto_commands.cpp` without `cli_commands.cpp`; three OCR/conversation test TUs use `QJsonValue` without the include; three test targets embed `Q_OBJECT` classes with AUTOMOC off. Structural follow-up from this track: `src/data/internal/network_probe.h` is a documented cross-module seam that should move to a public name (D-021); shared declared directories (`src/app`, `src/operators`, `src/processing`, `src/workflow`) leave unpaired headers without an owner.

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

**Environment note — ninja deps log (recorded because it shaped the build plan).** Every build in this build dir started with `ninja: warning: premature end of file; recovering` — `.ninja_deps` had been truncated by the SIGKILLed builds of the session restarts, so ninja no longer trusted any recorded header dependency and rebuilt everything on every run (a clean 2,877-step rebuild was still followed by a 2,900-step `ninja -n`). `ninja -t recompact` repaired the file format (warning gone on the next dry run), but the entries after the old truncation point are gone: one more full pass is unavoidable, after which builds are incremental again. Builds are launched detached from here on so a session restart cannot kill ninja again.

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

What moved: nine translation units (`projections`, `verify_engine`, `verify_error_codes`, `verify_levels`, `verify_locale`, `verify_pack`, `verify_render`, `verify_status`, `verify_types`) and eleven headers from `src/verify/` to `src/verification/` with `git mv`, content unchanged; eleven one-line forwarding headers written at the old paths; `src/verify/CMakeLists.txt` rewritten to `add_library( sicnu_verifier INTERFACE )` + link to `sicnu_verification`; `sicnu_verification` gains the nine sources and `POSITION_INDEPENDENT_CODE ON`; registry: `sicnu_verifier` leaves `verification.targets` and is listed in `excluded_targets`; the nine production `#include "verify/..."` lines in `src/verify_adapters` now name `verification/...`; `tests/test_verify_core_unification` registered after `test_verifier_schema`; comments the move falsified updated (`faultlab/util/canonical_json.cpp`, `verify_adapters/CMakeLists.txt`, `lab_verify_composer.h`). Design rationale: D-008, D-019.

| Command | Exit | Result |
| --- | --- | --- |
| `python3 /tmp/wpb_apply.py` (validate-then-apply patcher: every anchor asserted before the first edit) | 0 | phase 1 "all anchors and preconditions valid", then 20 renames, 11 forwarding headers, 13 patched files |
| `cmake --preset linux-dev` (reconfigure) | 0 | `SicnuModules: 51 modules, 223 cross-module link edges validated` — identical count to the WP A configure; the INTERFACE alias is accepted under `excluded_targets` |
| `ninja -n <92 targets>` (dry run) | 0 | 2940 steps planned: the ninja deps log still had no entries for the objects of the previous pass, so every target in the set recompiles once |
| probe: `ninja -j 2 test_digest_unification` (122 steps), then `ninja -n test_digest_unification` | 0 / — | after one real pass `ninja: no work to do` — the deps log is written again (1.56 MB → 1.71 MB); the previous pass had left no entries behind |
| `setsid nohup env CMAKE_BUILD_PARALLEL_LEVEL=2 cmake --build --preset linux-dev --target <92 targets>` (5 libraries + 86 test executables; detached so a session restart cannot kill it) | 0 | 2795/2795 steps, 0 `FAILED`, no `premature end of file` warning; `.ninja_deps` 7.0 MB written 11:20:26; the build survived a session restart during the run |
| `ninja -n <the same 92 targets>` (after the pass) | 0 | `ninja: no work to do` — incremental builds are back for this closure (`ninja -n` over `all` still lists 8380 never-rebuilt steps outside it, as expected) |

Gate 2, per registry module touched by this track (`CMAKE_BUILD_PARALLEL_LEVEL=2`; every module is up to date, so each run is a no-op that ends in exit 0):

| Command | Exit | Result |
| --- | --- | --- |
| `build_module.py platform` | 0 | built module platform: sicnu_platform (exit 0) |
| `build_module.py geospatial` | 0 | built module geospatial: sicnu_geospatial (exit 0) |
| `build_module.py faultlab` | 0 | built module faultlab: sicnu_faultlab (exit 0) |
| `build_module.py grader` | 0 | built module grader: sicnu_grader (exit 0) |
| `build_module.py lab` | 0 | built module lab: sicnu_lab_runtime (exit 0) |
| `build_module.py lab_pack` | 0 | built module lab_pack: sicnu_lab_pack (exit 0) |
| `build_module.py planner` | 0 | built module planner: sicnu_planner, sicnu_planner_live (exit 0) |
| `build_module.py preflight` | 0 | built module preflight: sicnu_preflight, sicnu_preflight_state_adapter (exit 0) |
| `build_module.py repair_planner` | 0 | built module repair_planner: sicnu_repair_planner (exit 0) |
| `build_module.py verification` | 0 | built module verification: sicnu_verify_adapters, sicnu_verify_adapters_gdal, sicnu_verification (exit 0) |
| `build_module.py science_context` | 0 | built module science_context: sicnu_science_context (exit 0) |
| `build_module.py teaching` | 0 | built module teaching: sicnu_teaching (exit 0) |
| `build_module.py sdk` | 0 | built module sdk: sicnu_sdk (exit 0) |
| `build_module.py processing` | 0 | built module processing: sicnu_processing, sicnu_run_history_core, sicnu_temporal_timeline (exit 0) |
| `build_module.py operators` | 0 | built module operators: sicnu_operators (exit 0) |
| `build_module.py agent` | 0 | built module agent: sicnu_agent, sicnu_autonomy, sicnu_agent_loop, sicnu_agent_ops, sicnu_agentbench (exit 0) |

`src/verify` and `src/verify_adapters` belong to the registry module `verification`; `src/agent_ops` to `agent` — they have no module names of their own (the two `unknown module` refusals in the raw log are that naming mistake, not build failures).

### R2 — WP B tests

| Command | Exit | Result |
| --- | --- | --- |
| `QT_QPA_PLATFORM=offscreen ctest --preset linux-dev -j1 --tests-from-file /tmp/wpb_testnames.txt --output-on-failure` — every case of the 73 rebuilt executables (the verifier lanes, the adapters, `test_build_wiring_drift`, the new pin, plus the WP A set relinked against the changed libraries) | 8 | **929 passed / 8 failed out of 937**, 882.15 s (the wiring-drift oracle alone is 11 cases × ~60 s) |
| `QT_QPA_PLATFORM=offscreen ctest --preset linux-dev -j1 -R 'verify\|verification\|lattice\|repro_bundle'` (gate 3, verbatim) | 0 | **100% passed out of 81** |
| `ctest -R test_verify_core_unification -j1` (subset of the run above) | — | 6 / 6 passed |
| `cmake --build --preset linux-dev --target <the 11 `local-gate.sh --fast` targets>` | 0 | 158/158 steps, 0 `FAILED` |

The gate-3 command needed one correction on my side before it could mean anything: its first run came back 77 passed / 4 "Not Run" — `test_r32_t02_provenance_verify`, `test_science_verification_10`, `test_r33_t04_verify_roundtrip` and `test_r28_t03_verification_matrix` reported as `<name>_NOT_BUILT`. That suffix is CTest's name for "this test's executable does not exist in the build dir": the four targets are real, match the regex, and one of them (`test_r33_t04_verify_roundtrip`) includes three `verify/` headers — they had simply never been built in this build dir since the deps-log loss, and my "header-including tests" list had missed them (their ctest command ends in `_NOT_BUILT`, so the executable-name join dropped them). Built (16 steps, exit 0) and re-run: 81/81. A test that was never going to run is not a pass; recording the first run here so the 81 is not mistaken for a first attempt.

`result_lattice` touchpoints — not reduced: at base 7 files reference it (agent harness ×2, agent_loop session seams, the header itself, `status_lattice.cpp`, `src/verify/verify_status.cpp`, `tests/test_verification_wave4_lattice.cpp`); now the same seven — `verify_status.cpp` counts from `src/verification/` — plus the new pin test and the `src/verification/CMakeLists.txt` comment. Inside `src/verification`: 2 files → 4.

### R2 — the eight failures

Five are the R1 failures (three `test_io_range_cache`, `teaching_foundation_e2e`, `test_output_export_ocr_p1_2834`) — same cases, same messages, proven there against the base commit. The other three are new to this run only because `test_build_wiring_drift` was not in the WP A target set:

| Case | Why it fails on the base commit | Evidence |
| --- | --- | --- |
| `build wiring drift: embedded sources' companion bodies are provided` | `cli_outputs_crypto_shim` embeds `outputs_crypto_commands.cpp`, which uses `cli_commands.h` whose body `cli_commands.cpp` is neither embedded nor linked | **Baseline control run.** The oracle bakes `CMAKE_SOURCE_DIR` in at compile time, so the identical test source (unmodified by this track: `git diff 33dbcba457 -- tests/test_build_wiring_drift.cpp` is empty) was compiled against a `git archive 33dbcba457` export of the base commit (18,055 files under `/tmp`, outside the tree and the build dir) and linked with the already-built Catch2 libraries. Whole-binary runs: base **12 cases / 9 passed / 3 failed, 85 assertions / 82 / 3**; current tree identical totals. The failure sections, with paths unwrapped and both roots normalised, differ only in the order of two entries inside the second message (directory iteration order) |
| `… test TUs include the Qt classes they use` | `tests/test_scripts_ocr_p1_2796.cpp`, `test_conversation_fork_export.cpp`, `test_conversation_list.cpp` use `QJsonValue` without including `<QJsonValue>` | same control run |
| `… Q_OBJECT embeds have moc output available` | `test_log_panel`, `test_mcp_http_bridge`, `test_r22_workbench_log_tagfilter` embed `Q_OBJECT` classes with AUTOMOC off | same control run |

None of the cited files is in this track's diff. Not fixed (D-017); listed under OUT_OF_SCOPE.

Per-executable counts for the 937-case run:

| Executable | Cases | Passed | Failed |
| --- | --- | --- | --- |
| `test_agent_ops_core` | 49 | 49 | 0 |
| `test_artifact_store` | 13 | 13 | 0 |
| `test_build_wiring_drift` | 12 | 9 | 3 |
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
| `test_verify_core_unification` | 6 | 6 | 0 |

### R2 — `git status --porcelain` at the WP B commit

The WP B commit is every line except six: `docs/repo-layout.md`, ADR 0218, `scripts/dev/check_includes.py`, `tests/test_include_root_policy.py` and `INCLUDE_INVENTORY.md` belong to WP C and follow in the next commit. The eleven `??` forwarding headers under `src/verify/` are the new one-line files at the moved headers' old paths.

```text
 M .planning/arch-debt-layer1-digest-verify-include-202612/DECISIONS.md
 M .planning/arch-debt-layer1-digest-verify-include-202612/EVIDENCE.md
 M cmake/modules.json
 M docs/repo-layout.md
 M src/faultlab/util/canonical_json.cpp
 M src/verification/CMakeLists.txt
R  src/verify/projections.cpp -> src/verification/projections.cpp
R  src/verify/projections.h -> src/verification/projections.h
R  src/verify/verify_context.h -> src/verification/verify_context.h
R  src/verify/verify_engine.cpp -> src/verification/verify_engine.cpp
R  src/verify/verify_engine.h -> src/verification/verify_engine.h
R  src/verify/verify_error_codes.cpp -> src/verification/verify_error_codes.cpp
R  src/verify/verify_error_codes.h -> src/verification/verify_error_codes.h
R  src/verify/verify_levels.cpp -> src/verification/verify_levels.cpp
R  src/verify/verify_levels.h -> src/verification/verify_levels.h
R  src/verify/verify_locale.cpp -> src/verification/verify_locale.cpp
R  src/verify/verify_locale.h -> src/verification/verify_locale.h
R  src/verify/verify_pack.cpp -> src/verification/verify_pack.cpp
R  src/verify/verify_pack.h -> src/verification/verify_pack.h
R  src/verify/verify_render.cpp -> src/verification/verify_render.cpp
R  src/verify/verify_render.h -> src/verification/verify_render.h
R  src/verify/verify_sha256.h -> src/verification/verify_sha256.h
R  src/verify/verify_status.cpp -> src/verification/verify_status.cpp
R  src/verify/verify_status.h -> src/verification/verify_status.h
R  src/verify/verify_types.cpp -> src/verification/verify_types.cpp
R  src/verify/verify_types.h -> src/verification/verify_types.h
 M src/verify/CMakeLists.txt
 M src/verify_adapters/CMakeLists.txt
 M src/verify_adapters/bounded_io.cpp
 M src/verify_adapters/checkpoint_state_view.h
 M src/verify_adapters/fs_artifact_probe.cpp
 M src/verify_adapters/fs_artifact_probe.h
 M src/verify_adapters/gdal_grid_probe.h
 M src/verify_adapters/lab_verify_composer.cpp
 M src/verify_adapters/lab_verify_composer.h
 M src/verify_adapters/provenance_sidecar_view.h
 M tests/CMakeLists.txt
?? .planning/arch-debt-layer1-digest-verify-include-202612/INCLUDE_INVENTORY.md
?? docs/adr/0218-single-digest-and-verify-core.md
?? scripts/dev/check_includes.py
?? src/verify/projections.h
?? src/verify/verify_context.h
?? src/verify/verify_engine.h
?? src/verify/verify_error_codes.h
?? src/verify/verify_levels.h
?? src/verify/verify_locale.h
?? src/verify/verify_pack.h
?? src/verify/verify_render.h
?? src/verify/verify_sha256.h
?? src/verify/verify_status.h
?? src/verify/verify_types.h
?? tests/test_include_root_policy.py
?? tests/test_verify_core_unification.cpp
```


## R3 — WP C (include root)

What was built: `scripts/dev/check_includes.py` (the gate), `tests/test_include_root_policy.py` (its unit tests + the repository run, registered as ctest `include_root_policy`), a `public_headers` list in every one of the 51 registry modules, and the rule itself in ADR 0218 D3. Policy decisions: D-009, D-020, D-021.

The gate was tightened once during the work, before anything was declared: the first version reported includes of headers with no derivable owner as an informational counter. That left a hole exactly where the registry is weakest — four declared directories are shared by two or more modules (`src/app`, `src/operators`, `src/processing`, `src/workflow`), so an unpaired header there had no owner and would have been free for anyone to include. The final rule (D-020) judges them: in-family includes are internal, anything else needs a declared surface. The numbers below are from the final rule.

| Command | Exit | Result |
| --- | --- | --- |
| `python3 scripts/dev/check_includes.py --json` — before any declaration (tree after WP B) | 1 | `cross_module_private_includes=1537` (1487 owned + 50 unowned-uncovered), `cross_module_includes=2325`, `unmapped_files=55`, `unowned_family_internal=57`, `unmapped_target_public=62`, `unmapped_includer_directives=59` |
| proposal: `propose_public_headers.py` (reads the tree through the checker; one exact line per nested header another module already includes; prints private-by-name and unowned headers for an explicit decision) | 0 | 373 lines across 51 modules, 24 with nested lines; one private-by-name site (`data/internal/network_probe.h`) and eleven unowned cross-included headers listed for decision |
| rehearsal of the registry edit on a copy of `cmake/modules.json` | 0 | +480 lines / 0 removed; parsed copy minus `public_headers` equals the original object |
| `python3 scripts/dev/check_includes.py --json` — after the declarations | 0 | **`cross_module_private_includes=0`**, `unmapped_target_includes=0`, `waived_sites=0`, `stale_waivers=0`; `cross_module_includes=2325`, `unowned_family_internal=57`, `unmapped_target_public=112` |
| audit of the declaration (ad hoc, checker internals) | — | 327 nested lines: 0 match no file, 0 are unused by every cross-module include — no stale glob, no dead public surface |
| `cmake --preset linux-dev` | 0 | `SicnuModules: 51 modules, 223 cross-module link edges validated` — `SicnuModules.cmake` and `modules.py` read the keys they know and tolerate the new one; neither was edited |
| `python3 scripts/dev/modules.py check` | 0 | `modules=51 layers=6 library_targets=82 link_edges=223` — OK |
| `QT_QPA_PLATFORM=offscreen ctest --preset linux-dev -j1 -R '^module_registry$'` | 0 | 100% passed out of 1 |
| `QT_QPA_PLATFORM=offscreen ctest --preset linux-dev -j1 -R '^include_root_policy$'` | 0 | 100% passed out of 1 — 21 unit tests (glob semantics, default vs explicit publicity, private-by-name, unowned-header family/claim rules, malformed declaration refusal, waivers) then the repository gate |
| `python3 scripts/dev/modules.py graph --format markdown > docs/architecture/module-map.md` | 0 | 2 lines change (`verification` targets; `sicnu_verifier` in the excluded list); regenerating again and diffing against the file is clean |

Gate 8 of the GOAL's completion list asks for the regex hit set of `git grep -l -E '(class|struct|namespace) [A-Za-z_]*(Sha256|SHA256)' -- src`: `src/platform/digest.h` only (checked on the working tree with `--untracked` before the WP A commit and again on the committed tree).

### R3 — `git status --porcelain` at the WP C commit

The WP C commit is this status in full: the registry, the two new files, the ctest registration, the regenerated module map, `docs/repo-layout.md` (Modules paragraph, `src/platform/` row, `src/geospatial/util/` row without `sha256`, `src/verification/` and `src/verify/` rows), ADR 0218, the 300-row include inventory and the three planning files.

```text
 M .planning/arch-debt-layer1-digest-verify-include-202612/BASELINE.md
 M cmake/modules.json
 M docs/architecture/module-map.md
 M docs/repo-layout.md
 M tests/CMakeLists.txt
?? .planning/arch-debt-layer1-digest-verify-include-202612/INCLUDE_INVENTORY.md
?? docs/adr/0218-single-digest-and-verify-core.md
?? scripts/dev/check_includes.py
?? tests/test_include_root_policy.py
```


## R4 — docs + gate

| Command | Exit | Result |
| --- | --- | --- |
| existence assertion 1 (`docs/agents/goal-template.md`): every `.agents/skills/*/SKILL.md` named in GOAL.md, the agent docs, `.agents/AGENTS.md`, `CLAUDE.md` exists | — | no `MISSING:` line |
| existence assertion 2: every `docs/agents/*.md`, `review/*`, `.planning/<track>/*.md` named in the same files exists | — | no `MISSING:` line |
| `test -s docs/adr/0218-single-digest-and-verify-core.md` | 0 | ADR 0218 written (62 lines), reconciled with what was actually built: the `finalize` signature and the single `string_view` overload, the measured — not asserted — performance parity, the INTERFACE alias in `excluded_targets`, PIC on `sicnu_verification`, and the final WP C rules |
| `python3 scripts/dev/modules.py graph --format markdown \| diff -q - docs/architecture/module-map.md` | 0 | the committed module map equals the generator's output |
| gate 9: `grep -E "尽量\|适当\|必要时\|合理\|充分\|酌情" GOAL.md \| grep -vc "grep -E"` | — | 0; the same grep over every planning file of this track: 0 |
| gate 7: `git diff --name-only origin/master -- .github` and `git status --porcelain -- .github` | — | both empty |
| `bash scripts/local-gate.sh --fast` (runbook step 5, on the final tree of WP C) | **1** | configure PASS · build PASS (11 affected targets, no-op) · ctest PASS (53 tests) · **node FAIL** · **translations FAIL** · words PASS · github PASS |
| `bash scripts/local-gate.sh --fast` (rerun after the review fixes, on the tree of the last commit) | **1** | identical: configure · build · ctest (53) · words · github PASS; `node` FAIL (lifecycle test, environment variable unset) and `translations` FAIL (17 untranslated), the same two steps as below |

### R4 — the two failing gate steps are not this track's

Completion gate 5 asks for `local-gate.sh --fast` → exit 0. It does not reach 0 on this host, and it would not on the untouched base commit either. Both failing steps are recorded here as they are; neither was skipped, patched or worked around.

| Step | What failed | Why it is not this track's | Evidence |
| --- | --- | --- | --- |
| `node` | `pi/product-runtime/test/model-runtime-lifecycle.test.mjs`: `AssertionError: Set SICNU_TEST_PI_NODE_MODULES to the locked node_modules root`. The rest of the node suite passed: 142 tests, 128 pass, 0 fail, 14 skipped | a host precondition, not a code result: the test asserts an environment variable naming a staged pi SDK (`scripts/prepare_pi_runtime.py`, a network fetch). None is staged on this host (`build-managed/`, `/tmp/pi-installed-*`: absent). `local-gate.sh` runs the file whenever it exists (its comment: "arrives with open PR #2868 — run it when present") and has no not-executed branch for "SDK not staged" | `git diff --stat 33dbcba457 HEAD -- pi scripts/local-gate.sh` is empty; the test and its fixture exist at the base commit; the gate script at the base commit has the same run-when-present logic |
| `translations` | `scripts/check_translation_freshness.py`: 17 new untranslated messages (`DataDoctorDialog`, `QObject` clip/resample strings, `RsObiaMainWindow`, `SpectralProfileWidget`, `NativeConversationRuntime`, `RecoveryDialog`) | strings of other features; this track adds no user-visible string and touches no `.ts` | **Control:** the same script run with `--repo-root` on the `git archive 33dbcba457` export → `FRESHNESS GATE: FAIL (17 problem(s))`; the sorted `FAIL:` lines are identical to the worktree run |

Staging the pi SDK is a build operation on a read-only tree for this track, and translating other features' strings is not this track's to do; both are left as found and flagged in PR_BODY. What a reader can take from the gate run: every step that observes this track's changes (configure, build, ctest) is green, and the full-gate exit code is 1 for reasons outside the diff.

Raw gate output:

```text
[gate] configure: PASS
[gate]   already configured (/home/kevin/projects/rs-studio/exp-rs-arch-debt-layer1-digest-verify-include-202612/.build/linux-dev)
[gate]   affected targets: test_run_history_cross_project test_run_record_export cli_history_export_fixture test_run_history_dialog test_run_rerun test_run_record test_run_record_store cli_history_fixture test_theme_selector_parity sicnu_geo_rs_cli surface_mcp_host
[gate] build: cmake --build --preset linux-dev (parallelism 2)
[gate] build: PASS
[gate] ctest: QT_QPA_PLATFORM=offscreen ctest --preset linux-dev -j1 -R 'test_run_record|test_run_record_store|test_run_history|test_run_rerun|test_run_history_cross_project|test_run_record_export|cli_history_export|cli_history|test_theme_selector_parity'
[gate]   matched 53 test(s)
[gate] ctest: PASS
[gate] node: node --test --test-concurrency=1 pi/test/*.test.mjs
[gate] node: PASS
[gate]   node suite: ℹ tests 142 ℹ pass 128 ℹ fail 0 ℹ skipped 14 
[gate] node: FAIL
[gate]   model-runtime-lifecycle: FAIL
[gate] translations: python scripts/check_translation_freshness.py --repo-root .
[gate] translations: FAIL
[gate]     FAIL: new untranslated message (missing from tracked .ts): context='sicnu::agent::runtime::NativeConversationRuntime' source='Native model response exceeded its aggregate size limit.'
[gate]     FAIL: new untranslated message (missing from tracked .ts): context='sicnu::agent::runtime::NativeConversationRuntime' source='Native model response exceeded its total time limit.'
[gate]     FAIL: new untranslated message (missing from tracked .ts): context='sicnu::app::session::RecoveryDialog' source='Cannot copy the autosave copy to:
[gate]     %1
[gate]     %2'
[gate]     FAIL: new untranslated message (missing from tracked .ts): context='sicnu::app::session::RecoveryDialog' source='The autosave copy no longer exists:
[gate]     %1'
[gate]     FAIL: new untranslated message (missing from tracked .ts): context='sicnu::app::session::RecoveryDialog' source='unreadable notification entry'
[gate]     FAIL: new untranslated message (missing from tracked .ts): context='sicnu::app::session::RecoveryDialog' source='unreadable task entry'
[gate]     FRESHNESS GATE: FAIL (17 problem(s))
[gate] words: PASS
[gate] github: PASS
[gate] ── summary ──
[gate] configure      PASS
[gate] build          PASS
[gate] ctest          PASS
[gate] node           FAIL
[gate] node           FAIL
[gate] translations   FAIL
[gate] words          PASS
[gate] github         PASS
[gate] failed steps: node translations
[gate] exit=1 (0 all passed / 1 failures / 2 usage)
```


## R5 — cross-review and the fixes it caused

Three read-only sub-agents reviewed the tree of `c0d8a4b3d7` (baseline audit replication, adversarial correctness, standards + spec + completion gate). Their findings, severities and dispositions are in REVIEW_LOG.md: P0 = 0; P1 = 5 rows, 4 fixed, 1 not fixed (the strict reading of completion gate 2); P2/P3 fixed or justified. The decisions behind the fixes are D-022 and D-023.

What changed after the reviews:

| Change | Why | Verified by |
| --- | --- | --- |
| `artifact_digest.cpp`: `std::ifstream file( sicnu::portable::pathFromUtf8( path ), std::ios::binary )` | review 2, P1 — the migration off `QFile` had dropped UTF-8 path decoding on Windows | rebuild; `test_digest_unification` file-digest case (covers `operators::artifactSha256Hex`) 6/6. No Windows run exists in this track |
| `src/verification/CMakeLists.txt`: layer guard restored on `sicnu_verification` (jsoncpp + `sicnu_contracts` only) | review 2, P2 — the leaf's tripwire was deleted with its CMake file | `cmake --preset linux-dev` exit 0 |
| `scripts/dev/check_includes.py`: angled `#include <…>` scanned, resolved against `src/` only | review 2, P2 — 36 cross-module angled includes were invisible | 3 unit tests added (24 total); undeclared tree 1542 sites (was 1537), declared tree 0 |
| `src/platform/digest.h`, `src/verification/verify_sha256.h`: comments corrected | reviews 2 and 3, P3 — wrong count, a dangling ADR reference, a stale target name, an over-claim about Qt callers | rebuild |
| `verdict_stamp.cpp`, `lab_pack.cpp`: trailing comments removed | review 3, P3 — beyond "include + namespace only" | rebuild |
| `BASELINE.md` §1c, §2a, §3a, §4 corrected; `DECISIONS.md` D-007 / D-019 corrected | review 1, P1 + 3 × P2 — inventory errors | each marked "corrected after review #1" with the evidence |

| Command | Exit | Result |
| --- | --- | --- |
| `cmake --preset linux-dev` | 0 | `SicnuModules: 51 modules, 223 cross-module link edges validated`; the restored guard passes (links are `sicnu_contracts`, `jsoncpp`) |
| `cmake --build --preset linux-dev --target <107 targets: the 92 of R2 + the 11 gate targets + the 4 of the regex family>` (detached) | 0 | 298/298 steps, 0 `FAILED`; afterwards `ninja -n` on the same targets → `no work to do` |
| `python3 -m unittest tests/test_include_root_policy.py` | 0 | 24 tests OK |
| `QT_QPA_PLATFORM=offscreen ctest --preset linux-dev -j1 --tests-from-file /tmp/fix_testnames.txt --output-on-failure` — every case of the 86 executables rebuilt | 8 | **990 passed / 8 failed out of 998**, 850.27 s; the 8 are exactly the base-commit failures of R1 / R2, no new one |
| `ctest -R 'verify\|verification\|lattice\|repro_bundle' -j1` | 0 | 100% passed out of 81 |
| `ctest -R test_digest_unification -j1` | 0 | 6 / 6 |
| `ctest -R '^(module_registry\|include_root_policy)$' -j1` | 0 | 2 / 2 |
| `python3 scripts/dev/check_includes.py --json` | 0 | `cross_module_private_includes=0`, `unmapped_target_includes=0`, `cross_module_includes=2361` |
| gate 8: `grep -cE '\| P0 \|\|\| P1 \|.*open' REVIEW_LOG.md` | — | 0 — see REVIEW_LOG's own reading: one `P1` row is not fixed |

Per-executable counts for the 998-case rerun (final tree):

| Executable | Cases | Passed | Failed |
| --- | --- | --- | --- |
| `cli_history_export_fixture` | 1 | 1 | 0 |
| `cli_history_fixture` | 1 | 1 | 0 |
| `test_agent_ops_core` | 49 | 49 | 0 |
| `test_artifact_store` | 13 | 13 | 0 |
| `test_build_wiring_drift` | 12 | 9 | 3 |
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
| `test_r28_t03_verification_matrix` | 1 | 1 | 0 |
| `test_r32_t02_provenance_verify` | 2 | 2 | 0 |
| `test_r32_t05_ops_sdk` | 8 | 8 | 0 |
| `test_r33_t04_verdict_stamp` | 4 | 4 | 0 |
| `test_r33_t04_verify_roundtrip` | 2 | 2 | 0 |
| `test_repair_planner_completion` | 38 | 38 | 0 |
| `test_repair_planner_schema` | 8 | 8 | 0 |
| `test_run_history_cross_project` | 8 | 8 | 0 |
| `test_run_history_dialog` | 3 | 3 | 0 |
| `test_run_record` | 8 | 8 | 0 |
| `test_run_record_export` | 11 | 11 | 0 |
| `test_run_record_store` | 11 | 11 | 0 |
| `test_run_rerun` | 4 | 4 | 0 |
| `test_science_verification_10` | 5 | 5 | 0 |
| `test_scientific_planner_vocab` | 5 | 5 | 0 |
| `test_swarm_fix_tail` | 11 | 11 | 0 |
| `test_teaching_foundation_e2e` | 4 | 3 | 1 |
| `test_theme_selector_parity` | 4 | 4 | 0 |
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
| `test_verify_core_unification` | 6 | 6 | 0 |

### Where the completion gate honestly stands

| Gate | Status | Why |
| --- | --- | --- |
| 1 one digest implementation | met | R1 |
| 2 per-module build + targeted tests 100% | **not met** | builds 16/16 exit 0; tests 914/919 and 929/937 because of the base-commit failures |
| 3 verification-core merge | met | 81/81; `result_lattice` touchpoints not reduced |
| 4 include sites → 0 | met | 0, no waivers; registry and ctest gates green |
| 5 `local-gate.sh --fast` exit 0 | **not met** | exit 1: `node` (pi SDK not staged on this host) and `translations` (17 untranslated strings), both reproduced on the base commit |
| 6 docs + ADR | met | |
| 7 PR_BODY statements + `.github` zero-diff | met | with the commit that carries this file |
| 8 three reviews, P0/P1 = 0 | **not met as written** | three reviews written, P0 = 0, one P1 not fixed (gate 2's cause) |
| 9 indeterminate words | met | 0 |

Six of nine met; the three that are not share one root — failures that exist on the base commit and lie outside the write scope.


## R6 — rebase + PR

| Step | Exit | Result |
| --- | --- | --- |
| `git fetch origin && git rebase origin/master` after each of the five commits | 0 | every time: `origin/master` unchanged since `33dbcba457` ("当前分支 … 是最新的"); no conflict, no `resolving-merge-conflicts` needed. Once the rebase refused on an uncommitted `docs/repo-layout.md` (between WP B and WP C): stashed that one file, rebase up to date, stash popped |
| final checks on HEAD | — | gate 1 grep → `src/platform/digest.h`; `.github` diff and status empty; ADR non-empty; gate 8 grep 0; 122 files, +5069 / −2609, 6 commits |
| `git push -u origin zcode/arch-debt-layer1-digest-verify-include-202612` (no force) | 0 | `* [new branch] … -> zcode/arch-debt-layer1-digest-verify-include-202612`; no hook or BLOCKED message, so the single permitted retry was not needed |
| `gh pr create --base master --head zcode/arch-debt-layer1-digest-verify-include-202612 --title "refactor: 架构债务第一层 —— 统一 SHA-256 实现、合并双验证核心、收紧跨模块 include" --body-file .planning/…/PR_BODY.md` | 0 | **https://github.com/WindWang2/exp-rs/pull/2879** |

Not merged. No CI run or PR check status was read at any point. This section is the one commit made after the PR was opened: it records the push and the PR, and nothing else.

### Closing summary

- Work packages: all three implemented, built, tested, committed (A `df5cab7213`, B `77b9d02420`, C `c0d8a4b3d7`), then the review fixes `4bc492ba7b` and the planning records `48d34c8cda`.
- Completion gate: six of nine met. Not met: 2 (targeted tests are not 100% because of base-commit failures), 5 (`local-gate.sh --fast` exits 1 on two steps that fail on the base commit too), 8 (one P1 not fixed — gate 2's cause). Each is evidenced against the base commit in R1, R2 and R4.
- Left for the owner, recorded under OUT_OF_SCOPE: the eight base-commit test failures; the two red `local-gate` steps; whether to converge Qt-side SHA-256 callers (68 files, nine helper functions; D-023); `tools/sha256.{h,cpp}`; a README row for `check_includes.py`.
