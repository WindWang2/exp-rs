# PLAN — arch-debt-layer1-digest-verify-include-202612

## Phase 0 — baseline audit (done; see BASELINE.md / EVIDENCE.md R0)

## Phase 1 — WP A: unify SHA-256 into `src/platform/digest`

1. **`src/platform/digest.{h,cpp}`** (new, Qt-free, std-only, follows `jsonio.h` pattern):
   - `namespace sicnu::digest`; streaming class `Sha256` (copyable: `update(void*,size_t)`, `update(const std::string&)`, `finalize()→std::vector<unsigned char>` resets, `finalizeHex()→std::string` resets); free one-shots `sha256Hex(const void*,size_t)`, `sha256Hex(const std::string&)`, `sha256Hex(std::string_view)`, `sha256Bytes(const void*,size_t)→vector<unsigned char>`, `toHex(const vector<unsigned char>&)`. Lowercase hex. Semantics byte-identical to `sicnu::geo::Sha256` (the implementation with the widest use + KAT tests) — port its body.
   - `src/platform/CMakeLists.txt`: add `digest.cpp`.
2. **Feature tests FIRST** (`tests/test_digest_unification.cpp`): FIPS 180-4 vectors, empty input, block boundaries (55/56/57/63/64/65/111/112/119 bytes), chunked == one-shot, cross-entry consistency (geo/faultlab/grader/lab/planner/preflight/repair/verify/outputs entry points on same inputs), file streaming. Register in `tests/CMakeLists.txt` (pure C++ shape: links `sicnu_platform` — platform has no leaf guard).
3. **Migrate call sites** (include + namespace only; method renames only where the old class API differed):
   - geospatial: delete `util/sha256.{h,cpp}`; 7 geospatial callers + rs_product_import_plan.cpp → `platform/digest.h` + `sicnu::digest::`; geospatial CMakeLists `util/sha256.cpp` → `${CMAKE_SOURCE_DIR}/src/platform/digest.cpp`.
   - faultlab: `util/sha256.{h,cpp}` → header-only inline wrappers (`sicnu::faultlab::sha256Hex` → `sicnu::digest::sha256Hex`), delete cpp; CMakeLists source swap `util/sha256.cpp` → platform digest.cpp.
   - grader: header keeps one-shot inline wrapper; drop `class Sha256`; grader_engine/grader_types/lab_pack call sites → `sicnu::digest::Sha256` + `finalizeHex()` (was `hexDigest()`); CMakeLists source swap.
   - lab: header keeps `sha256Hex(string_view)` inline wrapper; drop `LabSha256`; spec_runtime + verdict_stamp call sites → `sicnu::digest::Sha256`/`sha256Hex`; CMakeLists source swap (`sicnu_lab_runtime`); add digest.cpp to `sicnu_teaching` sources (verdict_stamp).
   - planner: header keeps `sha256Hex` + `fingerprint16` as inline wrappers; delete cpp; planner CMakeLists source swap; add digest.cpp to `sicnu_science_context` sources.
   - preflight: header keeps `sha256Hex` + `shortDigest` inline wrappers; delete cpp; CMakeLists source swap.
   - repair_planner: header keeps `sha256Hex` inline wrapper; delete cpp; CMakeLists source swap.
   - verify: `verify_sha256.{h,cpp}` → header-only wrapper over `platform/digest.h`; CMakeLists: `geospatial/util/sha256.cpp` → `platform/digest.cpp`.
   - verification: `digest.cpp` include swap; CMakeLists `geospatial sha256.cpp` → `platform/digest.cpp`.
   - processing: output_crypto.cpp + output_export.cpp internals → `sicnu::digest` (public APIs/signatures unchanged; HMAC/PBKDF2 rebuilt on copyable midstates); add `platform/digest.cpp` to `sicnu_processing` sources; add digest.cpp to `test_output_crypto` + `test_export_archive` source-inlined lists.
   - operators: artifact_digest.cpp — replace QCryptographicHash with `sicnu::digest` streaming file hash (header API unchanged, `isSha256Hex` unchanged); add digest.cpp to the target compiling it.
   - agent_ops: repair_approval.cpp internals → `sicnu::digest`; add digest.cpp to `sicnu_agent_ops` sources.
   - sdk: plugin_package.cpp internals → `sicnu::digest`; add digest.cpp to `sicnu_sdk` sources.
   - tests that include `geospatial/util/sha256.h` (5 files) → `platform/digest.h`.
4. **Per-module build + targeted tests** (`build_module.py <module>`, `ctest -R <family> -j1`), commit, rebase.

Completion gate 1/2 evidence → EVIDENCE.md R1.

## Phase 2 — WP B: merge dual verification cores (authority = `src/verification`)

1. Feature tests first (`tests/test_verify_core_unification.cpp`): pin verify-engine verdicts (accept/reject/refusal cases incl. digest-seal checks) and verification-side verdicts (empty spec → Indeterminate, pass/fail lattice) before moving code; pin `result_lattice` touchpoints unchanged.
2. Move `src/verify/*.cpp` + headers (projections, verify_context, verify_engine, verify_error_codes, verify_levels, verify_locale, verify_pack, verify_sha256, verify_status, verify_types) into `src/verification/` (filenames kept); fix moved files' self-includes to `verification/…` where they used the `verify/…` prefix.
3. Leave forwarding headers at `src/verify/*.h`: `#pragma once` + `#include "verification/<name>.h"` (compat layer for verify_adapters + tests).
4. Retarget CMake: moved sources compile into `sicnu_verification`; `sicnu_verifier` keeps existing as the compat link target (STATIC, minimal compat TU if required by coverage checks) linking `sicnu_verification`; guards updated with ADR-0218 rationale; verify_adapters untouched (provider seam stays outside the core, per its CMake contract).
5. `ctest -R 'verify|verification|lattice|repro_bundle'` families green; `result_lattice` grep ≥ baseline 6 files; commit, rebase.

## Phase 3 — WP C: tighten include roots

1. `scripts/dev/check_includes.py` (new; mirrors `modules.py include_report` mapping): every cross-module quoted include must hit the target module's `public_headers` globs (new optional registry field; default = top-level `*.h` of module directory; upstream modules all-public). `--json`, exit 1 when hits > 0, `--deferred` lists waived sites with reasons; single run ≤ 2 min.
2. Declare `public_headers` for all 51 modules in `cmake/modules.json`: cover de-facto interfaces (the 153-header census), keep `internal/`, `*_impl.h`, `detail/`, app/python internals private.
3. Drive sites to 0: declare public where the header is genuine cross-module API; fix residual true-privacy violations (small: REVIEW §2 clusters); circular/unsafe fixes → deferred table with reasons.
4. `tests/test_include_root_policy.py` (runs the checker; registered as ctest FAST gate alongside `module_registry`).
5. Regenerate `docs/architecture/module-map.md`; update `docs/repo-layout.md` Modules section; `modules.py check` + `ctest -R '^module_registry$'`; commit, rebase.

## Phase 4 — docs + ADR + local gate

`docs/adr/0218-single-digest-and-verify-core.md`; module-map regeneration (already in WP C, re-verify); repo-layout touch-ups; existence assertions; `bash scripts/local-gate.sh --fast`.

## Phase 5 — cross-review (3 read-only subagents, one duty each)

#1 baseline audit replication (was available from Phase 0; run as verification pass), #2 adversarial (byte semantics / verdict changes / link behavior), #3 standards + completion-gate audit. Failures → inline by main agent, EVIDENCE.md.

## Phase 6 — fixes + rebase + PR

Address P0/P1 (target 0), P2/P3 fix-or-justify; `git fetch && git rebase origin/master`; existence assertions; push; `gh pr create` (runbook step 7); do not merge; report URL.
