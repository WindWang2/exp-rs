# REVIEW_LOG — foundation-ui-agent-swarm-p2-burn-202612

Three independent reviews (goal-loop protocol). Each entry: reviewer, scope, findings table (`| level | finding | disposition |`), verdict.

## Review 1 — baseline audit (subagent #1, read-only) — DONE 2026-12-16

Reviewer: read-only Explore agent, one duty = per-row presence verification of the P2 universe at the track base (`3c8eb8daca` = origin/master `9af771a925` + planning commit).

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

## Review 2 — adversarial code review (subagent #2, read-only)

- (pending)

## Review 3 — standards / completion-gate review (subagent #3, read-only)

- (pending)
