# PLAN — foundation-ui-agent-swarm-p2-burn-202612

Execution plan (inner loop R1–R10 + outer phases 5–8). Detailed per-round evidence goes to EVIDENCE.md; dispositions to PR_BODY.md.

## Phase 0 — baseline audit (DONE at first commit)

- fetch/PR/issue/review inventory; 158-row P2 universe from gist attachments; judgment-system inventory; sleep/ACP/configure-depends residue measured. See BASELINE.md.

## R1 — #2319 result_lattice adoption widening (work package A)

State on base `9af771a925`: `src/verification/result_lattice.h` exists (header-only, `sicnu::verification::{LatticeVerdict, latticeCombine, latticeFromCheck}`); ADR 0212 written; X-AG-04-F01 (class_values probe-overflow → Indeterminate) and X-AG-04-F02 (zero-constraint zone_stats/series_separation typed refusal) already fixed by #2354; `rg -l result_lattice` = 3 files.

Remaining for gate #1 (≥6 files in `src/verification src/verify src/agent_loop src/agent/harness src/agent/lab_grader_kernels.cpp`):

1. `src/verification/status_lattice.cpp` — converge `combineStatus`-family roll-up onto `latticeCombine` (removes the pre-#2354 private copy of the algebra; wire spellings untouched).
2. `src/agent/lab_grader_kernels.cpp` — map per-assertion verdicts through `latticeFromCheck` in the grading roll-up (no wire change; `lab::Verdict` stays).
3. `src/agent_loop/session_seams.cpp` — map harness verdict → report sentinel roll-up through the lattice (no wire change).
4. `src/agent/harness/plan_tools.cpp` (in `src/agent/harness`, distinct file) — declared-output roll-up through the lattice where a local combine remains.
5. Regression tests: new `tests/test_verification_wave4_lattice.cpp` (CTest name identical) covering: empty→Indeterminate, fail dominance, unknown→Indeterminate for each newly-connected system + the two residual validators (probe-overflow, zero-constraint refusal already covered by existing tests — extend, don't duplicate).
- Each connected system keeps its wire spelling (ADR 0212 rule). If a connection would change persisted wire vocabulary → skip, record in DECISIONS.md + PR_BODY (Autonomy default #2).

## R2–R9 — P2 burn-down (work package B), 158-item universe, ≥70 dispositions

Order per GOAL: #2310 (53 P2) → #2311 (10) → #2312 (58) → #2313 (12) → #2314 (25). ≤10 items per round. Per item: ② reproduce/inspect → ③ failing test first (tdd) → ④ minimal fix → ⑤ targeted `ctest -R <family> -j1` → ⑥ commit `fix(<module>): #23xx <one-line>` → ⑦ EVIDENCE/PR_BODY row update.

Disposition vocabulary (exactly one per row): `fixed` (with fail→pass regression), `not-reproduced` (minimal repro attempt recorded), `deferred-<scope>` (read-only layer or another track), `needs-product-fix` (sleep revert case).

Selection bias: prefer items in `src/app/**` `src/agent/**` `src/gui/**` within write scope; items in `src/core`/`src/geospatial` → `deferred-core-geospatial`; items requiring wire/vocabulary redesign beyond local fix → `deferred-<scope>` with reasoning.

## R10 — closure (work package C)

1. sleep: classify each of the 85 tests-pool sites (positive pair / negative oracle / deadline loop); replace positive pairs with `sicnu_test::waitUntil` (predicate, bounded budget, diagnostic); target positive ≤ 37 (raw scanner number over tests/ drops to negatives+deadlines count). Per-file budget ≤ 20 min; unstable-after-replace → revert + `needs-product-fix`.
2. ACP: one helper for the three call sites (name includes `toLocalPath` to satisfy gate #5's grep), portability-correct (UTF-8 → `fs::path`).
3. configure-depends: remove stale `runtime.lock.json` entries in `src/agent/CMakeLists.txt:294-301`; keep `prepare_pi_product.py` digest binding green; verify `cmake --preset dev-default` exit 0.

## Phase 5 — tests + docs + certification

- Broad-ish targeted families re-run (`-j1`, offscreen): lattice/harness/lab_grader + all families touched by R2–R9.
- CHANGELOG entry; ADR 0212 stays authoritative for the lattice (no new ADR needed — Autonomy default #3).
- Certification: run all 7 completion-gate commands, paste outputs into EVIDENCE.md.

## Phase 6 — cross review (3 read-only subagents)

- #1 baseline audit re-check, #2 adversarial review of the diff (lifecycle/threads/integer precision/error types + lattice semantics), #3 standards/spec gate review. Failures → inline review + EVIDENCE note.

## Phase 7 — review findings fixed

## Phase 8 — rebase + PR

- `git fetch origin && git rebase origin/master` per phase commits; existence assertions; push; `gh pr create` with PR_BODY.md. Do not merge.
