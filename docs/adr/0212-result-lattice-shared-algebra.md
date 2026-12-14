# ADR 0212: The shared result lattice — converging the algebra, not the nouns

Status: accepted · Issue #2319 · Extraction baseline `origin/master` post-#2352

## Context

The repository grew at least eight independent verdict vocabularies, each
re-implementing (or failing to implement) the same three questions every
evidence roll-up must answer:

1. **empty evidence** — what does zero checks/artifacts/constraints mean?
2. **mixed outcomes** — does failure dominate, and what dominates what?
3. **unknown vocabulary** — what happens to a verdict outside the closed set?

Where the answers diverge from the honest lattice, the failure mode is
silence: partial evidence reads as success downstream, and a verification
layer whose failure mode is silence is worse than none. Issue #2319 named
two residual-risk instances: harness `class_values` probe-overflow checks
that silently never ran (X-AG-04-F01), and zero-constraint `zone_stats`
declarations accepted as vacuous passes (X-AG-04-F02).

## Decision

Extract the algebra — not the nouns — into one header-only core,
`src/verification/result_lattice.h`:

- `LatticeVerdict{Pass, Fail, Indeterminate}` — wire-free, module-free.
- `latticeCombine(first, last)`: empty range → Indeterminate (vacuous truth
  is not success); any Fail → Fail (failure dominates); else any
  Indeterminate → Indeterminate; else Pass.

Modules keep their own enums and wire spellings — several are persisted
formats that cannot move. What converges is the aggregation logic: each
module maps its verdicts into the lattice, combines, and maps back. The
lattice never carries module-level wire strings.

## Per-system disposition

| System | Enum | Disposition |
|---|---|---|
| `verify::VerificationStatus` (ADR 0172) | Pass/Fail/Indeterminate | **Converged** — wire-stable enum stays; `aggregateStatus` now delegates to `latticeCombine`. It was already lattice-shaped; the extraction removes its private copy of the algebra. |
| `harness::Verdict` (artifact gate) | Pass/PassWithWarnings/Fail/**Indeterminate** | **Converged + extended** — gained the fourth state it structurally lacked; `verdictFromChecks`/`aggregateVerdict` implement the lattice rules (empty → Indeterminate, failure dominance, warning tier as pass-family refinement). Wire gains `"INDETERMINATE"`; unknown wire strings already failed closed to `EvidenceState::Corrupt`. |
| `agent_loop::VerificationReport` | wire strings + `kVerificationIndeterminate` | **Already conformant** — fails closed to the indeterminate sentinel on unknown vocabulary and empty input by design (R28-T03). The session adapter now emits `INDETERMINATE` instead of collapsing unknown harness verdicts into `FAIL`. No further work. |
| `lab::Verdict` (educational scoring) | Pass/Fail/Unverifiable | **Kept, justified** — `Unverifiable` is the lattice's Indeterminate in teaching vocabulary, and grading is a per-assertion human-facing judgment, not a machine roll-up. The lattice rule that DID apply — vacuous declarations — is enforced at the validator: zero-constraint `zone_stats`/`series_separation` are typed usage errors, never evaluated. |
| `grader::ReportVerdict` | Pass/Partial/Fail/Blocked | **Kept, justified** — `Partial`/`Blocked` are scheduling-outcome vocabulary (a stage that never ran is not "evidence absent", it is work not done). Candidate for future convergence if a roll-up algebra ever centralizes here; no silent-pass pathology observed. |
| `dataset::AuditVerdict` | Pass/Fail/Unknown | **Kept, justified** — `Unknown` is already the honest third state; audit aggregation is per-finding, not a fused verdict. |
| `experiment::RunComparison` / `SchemaCompatibility` | Compatible/…/NotComparable | **Kept, justified** — relational judgments (can A be compared to B?), not evidence verification. Different algebra entirely; folding them into the lattice would confuse identity questions with truth questions. |
| `replay_deviation::Verdict` / `DigestVerdict` | Identical/…/Incomplete, Equal/…/OneSided | **Kept, justified** — reproducibility-fidelity classifications; `Incomplete`/`OneSided` already name the partial-evidence states honestly in domain vocabulary. |

## Behavioral changes shipped with this ADR

1. `harness::Verdict::Indeterminate` — new fourth state; wire `"INDETERMINATE"`.
2. `verifyArtifact` class-domain probe overflow: severity `warning` →
   `indeterminate`; the verdict surfaces INDETERMINATE instead of
   PASS_WITH_WARNINGS (X-AG-04-F01).
3. `aggregateVerdict({})` was `Pass` — now `Indeterminate` (vacuous aggregate).
4. Declared-but-unverified plan outputs degrade a clean PASS to
   INDETERMINATE (previously PASS_WITH_WARNINGS) — unevaluated contract
   surface is not a warning-tier blemish.
5. `validateLabKernelParams` refuses empty-constraint arrays for
   `zone_stats`(stat=mean) and `series_separation` bounds/separations with a
   typed usage error naming the vacuity (X-AG-04-F02).
6. `verify::aggregateStatus` delegates to `latticeCombine` — same observable
   behavior, one less copy of the algebra.

## Consequences

- Old binaries reading new `"INDETERMINATE"` sidecars fail closed to
  `EvidenceState::Corrupt` — honest refusal, never misread.
- `doc["status"]` still reports run completion; the verdict field alone
  carries the lattice state. A completed run with INDETERMINATE verdict is
  the correct composite: "ran to completion; cannot vouch for the products".
- Remaining convergence candidates (grader roll-up) are future work, gated
  on whether their algebras ever centralize — the lattice header is the
  ordained home when they do.
