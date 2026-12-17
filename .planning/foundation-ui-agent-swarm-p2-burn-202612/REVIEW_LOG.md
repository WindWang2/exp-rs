# REVIEW_LOG — foundation-ui-agent-swarm-p2-burn-202612

Three independent reviews (goal-loop protocol). Each entry: reviewer, scope, findings table (`| level | finding | disposition |`), verdict.

## Review 1 — baseline audit (subagent #1, read-only) — DONE 2026-12-16

Reviewer: read-only Explore agent, one duty = per-row presence verification of the P2 universe at the track base (`c4c5355543` = origin/master `9af771a925` + planning commit).

Result: **159 rows audited** (gist_2310 carries 53 + 1 X-OLD appendix row), **113 fixed-upstream / 46 still-present / 0 uncertain**. Full per-row evidence table: `triage_subagent1.tsv` (id · status · file:line quote · seam-availability).

Findings (P2-level, disposition):
- The dominant upstream fix waves are tagged `#2315/#2316/#2317/#2339` + the #2354 lattice work — the GOAL's "open umbrella issues hold 158 live P2s" premise was written against the 2026-12-16 snapshot and is now 71% superseded.
- All 10 #2311 (xcut-UI) P2s remain open (theme/threading/pool-contract family).
- 8 of the 46 still-present rows land outside this track's write scope (`src/grader`, `src/workflow`, `src/science_context`, `src/processing`, `src/agent_ops`, `src/recipes`) → `deferred-<scope>` dispositions; 38 are in-scope fix targets.

Verdict: audit accepted as the disposition basis. No P0/P1 findings raised against the track plan itself.

| level | finding | disposition |
|---|---|---|
| P2 | GOAL snapshot staleness: 113/159 P2 rows already fixed upstream | recorded; disposition table counts every row once (fixed-upstream with evidence / fixed-by-track / deferred-<scope>) |
| P2 | GOAL's stale-configure-depends premise half-wrong: `vendor/node/runtime.lock.json` exists, tracked, and is a live digest input (`runtime.load_locks()`) | DECISIONS D-6: relocate block to cmake/PiRecipe.cmake with corrected lock paths (freshness preserved), not deletion |
| P2 | sleep baseline mis-scan (main clone, wrong tree) | corrected: worktree pool = 59 pairs / 27 files (BASELINE §4, DECISIONS D-3) |

## Review 2 — adversarial code review (subagent #2, read-only) — DONE

Reviewer: read-only Explore agent, duty = P0/P1-class defects in the track diff (lifecycle, threading, integer precision, error types, lattice semantics, sleep-oracle fidelity).

Verdict: no P0; **5 P1 findings**, all disposed in Phase 7 (below).

| level | finding | disposition |
|---|---|---|
| P1 | run_workflow dispatch branch called handleRunWorkflow without the X-AG-05-F02 gate (gate only on resume_workflow; unit test could not see dispatch) | **fixed** — gate call added before handleRunWorkflow; dispatch-level source-contract pin added in test_autonomy_gate (both runners, gate-before-handler) |
| P1 | STAC COG validation early stale return skipped restoreOverrideCursor/setEnabled | **void after rebase** — upstream #2631 replaced the same call site with its own sanctioned-pool version; the track's bespoke hunk was dropped on rebase |
| P1 | Measure tool did not check transform.isValid() before reprojecting | **void after rebase** — upstream #2629 landed the abandon-measurement design at the same site; track reproject impl + test dropped on rebase |
| P1 | test_mixed_swarm_w1_28 waitUntil predicate already true before the pump → oracle weakened | **fixed** — reverted to the original bounded pump window; reclassified negative-oracle (survival window) |
| P1 | qdm + render-settlement ×2 waitUntil predicates already true → late deleteLater drain lost | **fixed** — reverted to the original qWait drain windows; reclassified negative-oracle |

## Review 3 — standards / completion-gate review (subagent #3, read-only) — DONE

Reviewer: read-only Explore agent, duty = AGENTS.md four guidelines + GOAL Completion gate + write-scope + planning-file audit.

Verdict: all mechanically checkable gates (1, 2, 3, 4, 5, 7), write-scope (with sanctioned exceptions cmake/PiRecipe.cmake, src/platform/portable.h, src/cli/outputs_commands.cpp comment, CHANGELOG.md, .gitignore), build discipline, and the four AGENTS.md guidelines PASS; blocking gaps were procedural and fixed before push.

| level | finding | disposition |
|---|---|---|
| P2 | REVIEW_LOG Reviews 2/3 missing (gate 6) | **fixed** — this entry + Review 2 above |
| P2 | EVIDENCE had stale pending rows / placeholder | **fixed** — cleaned; final gate table committed |
| P2 | PR_BODY/DECISIONS/EVIDENCE uncommitted; triage TSV gitignored (claim wrong) | **fixed** — triage converted to committed triage_subagent1.md; planning files committed |
| P2 | Gate-1 caveat: result_lattice.h counts itself; lab_grader_kernels has no header ref | **recorded** — PR_BODY adoption table clarifies lab is the vacuous-refusal adoption, not a header reference (gate literal ≥6 files still satisfied by 6) |
| P2 | Gate-5: 2 of 3 files comment-only (upstream healed conversions) | **recorded** — boundary comments name the one helper; EVIDENCE/PR_BODY state the upstream healing |

## Phase 7 — review dispositions summary

- Review 2: 5 P1 → 1 fixed (new gate call + pin), 2 rendered void by the concurrent upstream wave (hunks dropped on rebase), 2 reverted (oracle strength restored; reclassified negative-oracle). P0 = 0.
- Review 3: 5 P2 procedural items → all fixed; 2 informational caveats recorded in PR_BODY/EVIDENCE.
- Rebase 8d14392c7: upstream concurrently fixed 9 of the track's 19 findings (identical or richer implementations, with their own tests); conflict resolution took upstream code, dropped duplicate hunks, adapted/kept track tests where they still add coverage. Final counts: 10 fixed-by-track · 125 fixed-upstream · 24 deferred (9 scope + 15 followup) = 159.
