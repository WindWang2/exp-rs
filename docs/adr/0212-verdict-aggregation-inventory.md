# ADR 0212: Verdict aggregation inventory — convergence on the shared result lattice
Status: accepted · Issue #2319 (acceptance criterion 2)

## Context

`src/verification/result_lattice.h` holds the single three-valued verdict
algebra: empty evidence → Indeterminate, any failure → Fail dominates,
unknown/incomplete → Indeterminate. The lattice converges the ALGEBRA, not
the nouns — modules keep their wire spellings (several are persisted
formats). Issue #2319's second acceptance criterion requires the parallel
verdict systems in the repository to either converge on the shared header
or record, per module, why they are kept. This ADR is that record.

## Inventory

### Converged on `result_lattice.h`

1. **`src/verify/verify_status.cpp`** — the harness status lattice. Every
   status maps into `LatticeVerdict` and `latticeCombine` performs the
   roll-up. Persisted wire strings stay in the verify layer; only the
   algebra is shared.

2. **`src/agent/harness/harness_verification.cpp` (`verdictFromChecks`)** —
   the agent harness verification roll-up. Empty check sets, unknown
   severities and vacuous specs map to Indeterminate; severity-error
   failures dominate. Delegates to the shared algebra; probe-failure
   expectations land as Indeterminate checks upstream rather than being
   dropped (X-AG-04-F01).

### Kept, with reasons

3. **`src/dataset/dataset_qa_report.cpp` (`overallVerdict`)** — KEPT. A
   four-valued refinement (`Pass`/`Warn`/`Fail`/`Unknown`) of the lattice:
   empty category set → `Unknown` and worst-of dominance match the lattice
   algebra exactly; the extra `Warn` value (non-blocking concern) is part
   of the persisted QA report wire format (`schema_version` pinned,
   serialized into SQLite/JSON) and cannot move. The algebra is already
   lattice-compatible; mapping through the shared header would only erase
   the `Warn` distinction downstream consumers depend on.

4. **`src/agent/harness/scientific_preflight.cpp`** — KEPT. Not an evidence
   roll-up: the verdict (`ok`/`fixable`/`blocked`) is gate logic over
   requirement structure (missing modalities, repairable gaps), where
   "blocking" is a property of declared requirements, not an aggregation of
   independent check outcomes. The lattice's evidence-emptiness dimension
   does not apply because the preflight inspects declared inputs, not
   sampled evidence. Partial-evidence honesty (X-AG-04-F03) is handled at
   the warning layer, which is a projection, not the verdict algebra.

5. **`src/agent/lab_grader_kernels.cpp`** — KEPT. Score-based grading, not
   a three-valued verdict roll-up: kernels compute numeric comparisons
   (zone means, separation margins) and report `firstFailure` diagnostics.
   The lattice-relevant discipline here is vacuous-check refusal — a
   zero-constraint `zone_stats` spec or an evidence-less probe is rejected
   or lands Indeterminate rather than grading green (X-AG-04-F02) — and
   that refusal happens before any score exists. There is no multi-check
   pass/fail aggregation inside a kernel for the lattice to converge.

6. **`src/planner/planner_proposal.cpp`** — KEPT. The `feasible` verdict is
   a self-consistency statement validated structurally (`kVerdictCode`):
   the planner has complete structural knowledge of its own proposal, so
   there is no evidence-emptiness dimension. What the lattice protects
   against — untrusted self-reported cost — is instead handled by
   recomputation: RAM/cost budgets are re-derived from steps rather than
   trusting proposal-reported aggregates (SP-06-F01), and `numeric_domain`
   preconditions are generated from `currentDomain` facts (SP-06-F02).

7. **`src/faultlab/fault_expectations.cpp`** — KEPT. Expectation matching
   is per-observable typed evaluation: each truth/relation pair produces a
   typed note, and undefined relations fail closed per observable
   (SP-09-F02: `truth_is` on a number observable yields a typed refusal
   note rather than a phantom boolean). There is no cross-observable
   roll-up algebra — a faultlab run reports per-expectation outcomes, not
   one combined verdict.

### Not aggregation systems (out of scope)

8. **`src/agent_loop/`** — consumes preflight verdicts (`ok`/`fixable` /
   blocked gating in `scientific_agent_session.cpp`); aggregates nothing.

9. **`src/verification/render_teaching.cpp`** — a projection layer. Its
   lattice-adjacent defect (unverified reports rendered with trustworthy
   wording, SP-03-F01) was a rendering honesty bug, now fixed; the module
   does not combine verdicts.

10. **`src/verification/verify_types` / output-verifier check kinds** —
    these operate upstream of the lattice: vacuous checks are refused at
    evaluation time so that a missing or zero-constraint check never enters
    a roll-up as a silent Pass. No independent aggregation algebra.

## Consequences

- New verdict roll-ups must use `latticeCombine`/`latticeFromCheck` from
  `src/verification/result_lattice.h` unless they record their exception
  here.
- The "kept" systems above are lattice-compatible by construction or by
  refusal upstream; any future change that introduces evidence sampling
  into systems 4–7 (e.g. preflight over probed rather than declared inputs)
  must revisit this inventory.
