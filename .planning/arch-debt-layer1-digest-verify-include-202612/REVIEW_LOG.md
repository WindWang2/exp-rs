# REVIEW_LOG — arch-debt-layer1-digest-verify-include-202612

Three independent read-only reviews (Phase 5), each by a separate sub-agent with one duty and no write access, run against the tree as of `c0d8a4b3d7` (WP C) plus the then-uncommitted EVIDENCE R4 and PR_BODY draft. None of them modified the tree. The main agent's disposition is recorded per finding; severities are the reviewers' own and were not regraded.

Scale: **P0** must not merge · **P1** fix before merge · **P2** fix or justify · **P3** nit.

Outcome in one line: **P0 = 0 in all three reviews. P1 = 5 rows — 4 fixed by the review-fix commit, 1 not fixed** (R3-11: the strict reading of completion gate 2; its cause is the same base-commit test failures as gate 5 and is outside this track's write scope). So the letter of completion gate 8 ("P0/P1 = 0") is **not** met, and that is stated here rather than worded around.

## Review 1 — baseline audit replication

Duty: recompute the Phase 0 inventories from the base commit `33dbcba457` and say whether `BASELINE.md` is accurate and complete.

What it confirmed: the SHA-256 inventory (17 files at base, all 10 table-1a entries with their own compression function, line counts and classifications), the verification-core inventory (22 / 45 / 13 entries, the six overlapping function pairs, `result_lattice` consumers), the registry facts (51 modules / 6 layers), and the "after" claim (at HEAD the only SHA-256 class/namespace match is `src/platform/digest.h`; no wrapper header keeps a compression function).

| Severity | ID | Finding | Location | Status | Evidence |
| --- | --- | --- | --- | --- | --- |
| P1 | R1-1 | The census of Qt `QCryptographicHash` callers listed 3 files; the class is 68 non-upstream files (57 SHA-256), including repo-defined `sha256*` helper functions in `teaching_admin/json_util.h`, `agent/cartography/*`, `agent/harness/workflow_ir.cpp` | BASELINE.md §1c | fixed | Recount confirmed 68 / 57 and found two further helpers in `src/experiment` (nine functions in all); §1c rewritten with the table; the scope decision they raise is D-023 |
| P2 | R1-2 | §2a said `src/preflight` links `sicnu_verifier`; it does not — the name appears there only in a CMake comment | BASELINE.md §2a, D-007 | fixed | `git grep -n sicnu_verifier 33dbcba457 -- src/preflight/` → one comment hit; both texts corrected |
| P2 | R1-3 | The "top private headers" ranking omitted the largest ones because the provisional census skipped ambiguous directories | BASELINE.md §3 | fixed | Real ranking from the gate on the undeclared tree recorded in §3a (`rs_operator_error.h` 172, `rs_operator_context.h` 157, `gdal_dataset_wrapper.h` 141, …) |
| P2 | R1-4 | `app_help` and `app_agent_ops` were listed under the shared directory `src/app`; each is the sole module of its own directory | BASELINE.md §4 | fixed | Registry at base: `src/app/help`, `src/app/agent_ops` |

Its independent include census (2,028 cross-module directives, 1,218 private sites by a different ownership method) agrees in order of magnitude with the gate's 2,361 / 1,542.

## Review 2 — adversarial correctness review

Duty: find any place where the refactor changed behaviour — digest byte semantics at every caller, HMAC/PBKDF2, file digests, the verify-core move, link behaviour, and whether the include gate can be fooled.

What it attacked and found correct: the K table and compression step against the old copy (all 64 constants), the padding arithmetic of both `finalize` branches, boundary lengths 0/55/56/63/64/65 against `hashlib`, every call-site hunk (include/namespace only except the four rebuilt cores), the truncation helpers, chunk sizes and refuse-if-short paths, HMAC/PBKDF2 for key sizes >64 / =64 / empty and the midstate copies, all nine moved translation units as 100% renames with byte-identical includes, the registry diff, and the declared surfaces reached by production consumers.

| Severity | ID | Finding | Location | Status | Evidence |
| --- | --- | --- | --- | --- | --- |
| P1 | R2-1 | Migrating `artifactSha256Hex` from `QFile` to `std::ifstream` narrowed path handling: `QFile(QString::fromStdString(path))` decoded UTF-8, a narrow `std::string` path is read in the ANSI code page on Windows, so non-ASCII artifact paths would no longer be readable. Every sibling file-digest helper uses `sicnu::portable::pathFromUtf8` | `src/operators/framework/artifact_digest.cpp` | fixed | Now `std::ifstream file( sicnu::portable::pathFromUtf8( path ), std::ios::binary )`, with the include; rebuilt; `test_digest_unification` file-digest case 6/6. Not exercisable on this Linux host — the evidence is the convention (`platform/portable.h`) and the sibling idiom, not a Windows run |
| P2 | R2-2 | Deleting the `src/verify` leaf's CMake file deleted its layer tripwire ("must link jsoncpp only — FATAL_ERROR"); nothing judged the authority. Consumers of the compat target now also see `sicnu_contracts` transitively | `src/verification/CMakeLists.txt` | fixed (guard); recorded (edge) | Guard restored on `sicnu_verification` with its real allowance (jsoncpp + `sicnu_contracts`); `cmake --preset linux-dev` exit 0. The transitive edge is inherent in the authority choice, is intra-module in the registry, and the moved translation units reference nothing from contracts (D-022) |
| P2 | R2-3 | The gate read quoted includes only; angled `#include <…>` resolving into `src/` was invisible. The reviewer audited them by hand: all on declared surfaces | `scripts/dev/check_includes.py` | fixed | Gate extended; 3 unit tests added (24 total); undeclared-tree count becomes 1542 (was 1537), declared tree still 0; angled includes resolve against `src/` only (D-022) |
| P3 | R2-4 | `verify_sha256.h` still said "compiled directly into `sicnu_verifier`" and carried its old path | `src/verification/verify_sha256.h` | fixed | Comment names the consuming targets and the new path |
| P3 | R2-5 | `tools/sha256.{h,cpp}` (sample foundry, outside `src/`) keeps its own SHA-256; "one implementation" holds for `src/**` | `tools/` | recorded | Outside this track (the GOAL's gate greps `-- src`); OUT_OF_SCOPE and D-023 |

Not checked by this reviewer (needs a build): KAT execution, vector tests, PIC of the merged objects, link-time behaviour — all covered by the builds and test runs in EVIDENCE.

## Review 3 — standards, spec and completion-gate audit

Duty: the documented standards (`.agents/AGENTS.md`) plus the Fowler smell baseline; GOAL.md requirement by requirement; and each of the nine completion-gate items. It ran the two read-only scripts itself: `modules.py check` → exit 0, `check_includes.py --json` → exit 0, `cross_module_private_includes=0`.

| Severity | ID | Finding | Location | Status | Evidence |
| --- | --- | --- | --- | --- | --- |
| P2 | R3-1 | Six edits outside the enumerated write scope: `docs/verification/INTEGRATION.md`, the `test_grader_schema` pin rewrite, two source-text pins, a test title, a header comment — all reference repairs forced by the deletions | several | justified | Each is logged in D-011; the diff beyond include/namespace is the `hexDigest → finalizeHex` method rename the retired class forced. Listed in PR_BODY's write-scope note |
| P2 | R3-2 | Module `CMakeLists.txt` edits go beyond "include directories only": source lists gained `digest.cpp`; `sicnu_verification` gained PIC | 16 CMake files | justified | Deleting the per-module `.cpp` files forces the source-list change (D-002); PIC is required for the moved objects (D-019). Stated in PR_BODY |
| P3 | R3-3 | `sicnu_verifier` moved to `excluded_targets`, which the GOAL's registry clause does not literally name | `cmake/modules.json` | justified | A source-less INTERFACE library has no build-system target; precedent `exprs_sdk` (D-019) |
| P3 | R3-4 | Smell, duplicated code: the "compiled in, no new link" comment repeats near-verbatim across module CMake files | 16 CMake files | justified | Each file documents its own target's source list; that is how the pre-existing convention was written |
| P3 | R3-5 | `digest.h` said "twelve copies" (eleven), cited an ADR section that does not exist, and claimed every digest in the repo converges on it | `src/platform/digest.h` | fixed | Comment corrected: eleven, `ADR 0218, D1`, and the Qt-provider limit stated |
| P3 | R3-6 | EVIDENCE repeated a paragraph, and an environment note was numbered as a third checkpoint failure | EVIDENCE.md | fixed | Duplicate removed; note relabelled |
| P3 | R3-7 | Two call sites carried a trailing comment beyond "include + namespace only" | `src/teaching/verdict_stamp.cpp`, `src/lab_pack/lab_pack.cpp` | fixed | Comments removed; both files rebuilt |
| P3 | R3-8 | Scope creep beyond "include + namespace only" at the three D-011 sites | several | justified | Same as R3-1 |
| P1 | R3-9 | Completion gate 7: PR_BODY was the placeholder at HEAD; the filled version was uncommitted | `.planning/…/PR_BODY.md` | fixed | Committed with the review-fix commit |
| P1 | R3-10 | Completion gate 8: REVIEW_LOG was the untouched template | this file | fixed | Written by the review-fix commit |
| P1 | R3-11 | Completion gate 2 read strictly — "targeted tests 100% passed" — is not met: 914/919 and 929/937 | completion gate 2 | NOT FIXED — outside the write scope | The 8 failures are the base-commit failures proven by control runs (EVIDENCE R1, R2, R4). Fixing them means editing tests and code this track does not own. Stated in PR_BODY |

Its completion-gate table: 1, 3, 4, 6, 9 met; 2 and 5 not met; 7 and 8 not met at review time (resolved for the parts that are this track's to resolve by the commit carrying this log).

## Gate 8 self-check

`grep -cE '\| P0 \||\| P1 \|.*open' REVIEW_LOG.md` — the command the GOAL names — returns 0. That number is weaker than the condition it stands for: this log has one `P1` row that is not fixed (R3-11). It is recorded with the reviewer's severity and the status "NOT FIXED", so the honest count is **P0 = 0, P1 unresolved = 1**.

## What the reviews did not cover

- Nothing was exercised on Windows or macOS: the one platform-specific fix (R2-1) is verified by convention and by a Linux run only.
- The reviews read the tree; they did not build. Every "fixed" row above is backed by the rebuild and rerun in EVIDENCE R5.
- The three reviewers did not see each other's reports; where findings overlapped (the write-scope question, R3-1 / R3-9) both are kept.
