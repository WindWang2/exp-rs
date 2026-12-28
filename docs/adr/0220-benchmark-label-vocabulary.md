# ADR 0220: Benchmark coverage vocabulary — the truth side is authoritative

Status: accepted (#2883, 2026-12). Transcribed from `.planning/foundation-fast-suite-green-202612c/DECISIONS.md` D-010 / D-030 (vocabulary and denominator) plus D-058 (the `benchmark_no_overlap` sample-ID-overlap criterion, same track's PR_BODY「终跑原始失败去向明细」#1) and the same track's PR_BODY「语义裁决」#1 — working records, not the ledger; this file is the ledger entry.

## Context

`test_experiment_benchmark_r4` (#2865) exposed that two semantics of the coverage label vocabulary had drifted apart: the confusion/coverage matrix built its label set as truth ∪ prediction, while the coverage contract counts predictions whose label is outside the vocabulary (`predictionsWithUnknownPredictedLabel`) — under the union reading that branch is unreachable, so "两种语义必错其一". The union reading traces to the original D19 implementation (`344f26bef3`, 2026-09-15, predating the coverage concept); the coverage contract — "the coverage record names every skip reason and sums to `unmatched_prediction_rows` (#1582)" with a named unknown-predicted count — is the later, explicit one (#1582 review fix `2c45303d37`, 2026-10-19).

## Decision

**The coverage vocabulary comes from the truth side only.** Prediction labels outside the truth vocabulary never extend the matrix axes: the row is skipped and counted by name. The missing-prediction denominator fed to `metricResultsFromConfusion` is the exact `missingEvaluable` quantity (#2785: evaluable truth rows without a prediction row) — not the previous `unmatchedEvaluableTruthRows - predictionsAbstained` approximation — so `ignoreLabels` rows and unknown-vocabulary predictions never enter the OA denominator (`evaluation.h`: "ignoreLabels 从所有分母排除" restored). `benchmark_no_overlap` is judged by sample-ID overlap between truths and predictions, not matrix hits, so a run whose predictions are all skipped completes with honest empty coverage and safe zero-denominator metrics instead of failing.

## Why not the union reading

Union silently scores invented categories as false positives against truth classes, kills the #1582 unknown-predicted branch (dead code in an honest-counting contract), and contradicts #1787/#2785 whose evaluability denominators are all defined on the truth vocabulary. Adopting union would mean rewriting the tests to match an earlier accident over a later contract.

## Consequences

The four contract suites pass simultaneously: EXP-4 (OA = 1.0), the #1582 coverage fixture (OA = 0.5), the abstention fixture (OA = 0.5, support 100) and the #2785 pair (OA = 0.01, support 100). A prediction vocabulary wider than the truth schema is now surfaced by the unknown-predicted counter instead of being silently absorbed.
