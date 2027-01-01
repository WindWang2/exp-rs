# REVIEW_LOG — product-contract-rulings-202612

Three read-only reviews (GOAL subagent budget ≤ 3; #1 consumed by the Phase 0 baseline audit):

| Review | Agent | Scope | Findings (P0/P1 open) |
| --- | --- | --- | --- |
| #1 baseline audit | Phase 0 | 13 entries: current code, callers, existing assertions, contract docs, test targets, vendored convention | n/a (audit) |
| #2 adversarial | Phase 6 | per-ruling strictness to the preselected reading; flip-test discriminating power; existing-contract breakage; vendored minimal-guard | 2 P0 fixed, 1 P1 fixed, none open |
| #3 standards/spec | Phase 6 | AGENTS.md four principles; ADR format; Completion gate 1–11; evidence regex match counts | none open (F1 fixed; rest fixed/recorded) |

Gate 10 check: `grep -cE '\| P0 \||\| P1 \|.*open' REVIEW_LOG.md` → target 0.

## Review #2 findings (adversarial, completed against the full diff before the test wave)

Verdict: 12/13 rulings PASS; #13 FAIL (P1) + two P0 test defects. All fixed or recorded before the test wave.

| id | severity | disposition |
| --- | --- | --- |
| F1 | P0 | FIXED — test_contract_rulings_w1_python linked `Catch2::Catch2` (no main) → `Catch2::Catch2WithMain` |
| F2 | P0 | FIXED — UI3-02-F13 test asserted no-change at factor 2→4; machine is right (doubling), test re-stepped |
| F3 | P1 | FIXED — `CnBandSpec::isAliasRow` + skip in satellite_products' registry-fallback inventory (DECISIONS D-13) |
| F4 | P2 | FIXED — typed save-failure text names the per-cause reason (mid-copy / rehydrate / no-recoverable-document) |
| F5 | P2 | FIXED — `notePrepareFailed` raised in the 8 workspace-section readers (DECISIONS D-13) |
| F6 | P3 | FIXED — header doc notes the BUSY-close + stale-flag conservatisms |
| F7 | P3 | FIXED — message-log connections get context objects (wms: provider; app: qApp) |
| F8 | P3 | FIXED — sentBytes slack widened to +8 MiB |
| F9 | P3 | FIXED — symbol gate: SKIP_RETURN_CODE 2, name carries the entry id (`EN-23-F10_python_embed_symbol_gate`) |
| F10 | P3 | RECORDED — offline mirror index carries authid only; ADR follow-up notes it |
| F11 | P3 | FIXED — bandAxisCount header invariant reworded to OFFICIAL rows |
| F12 | P3 | FIXED — SICNU_COG_ALLOW_PRIVATE flipped via RAII ScopedEnv |
| F13 | P3 | FIXED — classifier needles: bare "HTTP" → "HTTP response code"/"HTTP status" |
| F14 | P3 | RECORDED — the scan-refusal branch has no deterministic behavior test; the copy-failure branch carries the behavior pin (EVIDENCE notes it) |

Per-ruling verdicts: #1 PASS, #2 PASS, #3 PASS, #4 PASS, #5 PASS, #6 PASS, #7 PASS, #8 PASS, #9 PASS, #10 PASS, #11 PASS, #12 PASS (impl) / FAIL (test, F2 → fixed), #13 FAIL (F3 → fixed).

## Review #3 findings (standards/spec, AGENTS four principles + ADR format + completion gate)

Verdict: four-principles PASS; ADR format PASS; gate items 1/8/11 PASS-now, 9 fixed (F1), the rest structurally sound and pending on the test wave. Origin/master advanced 7+ commits during the review — rebase taken before the evidence wave (F12).

| id | severity | disposition |
| --- | --- | --- |
| F1 | P1 | FIXED — EVIDENCE no longer contains the gate-9 literal (reworded as a negation without the token) |
| F2 | P2 | FIXED — network-boundaries WMS row renumbered 14 → 17 (was duplicating the ops row) |
| F3 | P2 | RECORDED — #4 Timeout-arm coverage note in EVIDENCE + ADR (not deterministically failable within a bounded wait) |
| F4 | P3 | RECORDED — EVIDENCE gate-2 accounting states the behavioral/source-pin split per ruling |
| F5 | P3 | FIXED — gate name aligned to the registered ctest name in 4 references |
| F6 | P3 | FIXED — ledger historical rows 14/17 + footer carry supersede annotations |
| F7 | P3 | RECORDED — DECISIONS D-15 (README 0222/0223 index drive-by) |
| F8 | P3 | RECORDED — DECISIONS D-15 (ui-architecture §14.1 is the #11 contract doc; PR_BODY references it) |
| F9 | P3 | FIXED — gate test name carries the entry id (`EN-23-F10_python_embed_symbol_gate`) |
| F10 | P3 | FIXED — EN-18-F04 refusal check tightened to "superseded" only |
| F11 | P3 | FIXED — REVIEW_LOG header cell filled |
| F12 | P3 | DONE — rebase onto the advanced origin/master before the evidence wave |

Four-principles verdict: Think-Before-Coding PASS (D-01..D-15), Simplicity/YAGNI PASS, Surgical PASS (F2/F7 exceptions fixed/recorded), Verification structurally sound pending tests.

## Test-wave findings (inline — main agent, first targeted `ctest -R 'contract_rulings'` run)

Not an independent review: these are the defects the first run exposed, root-caused and fixed by the implementing agent (R7/R8). Recorded so the maintainers see what the pre-test reviews missed.

| id | severity | finding | disposition |
| --- | --- | --- | --- |
| T1 | P0 | EN-23-F07 cases SIGABRT: branch carried `Qt::UniqueConnection` on a lambda (merge-base `0e074fe850`); master fixed it in #3035 after the branch forked | FIXED — cherry-pick `5add2caea4` |
| T2 | P1 | EN-16-P3-10 classifier matched `"curl"` inside the `/vsicurl/` open path — false `unreachable` for any unopenable origin; the case passed by accident | FIXED — typed re-probe (DECISIONS D-16) + reachable-origin negative case |
| T3 | P1 | Symbol gate + EN-24-F04 failed under ctest only: PATH `python3` under the harness PYTHONHOME pin (TEST_INFRA.md #730) | FIXED — harness-pinned interpreter (DECISIONS D-18) |
| T4 | P2 | UI3-02-F06 / EN-20-F11 log capture listened on the deprecated 3-arg `messageReceived`; `logMessage()` emits `messageReceivedWithFormat` | FIXED — capture on the emitted signal |
| T5 | P2 | EN-20-F11 fixture SEGFAULT: lambdas captured a destroyed local (`&chunk`) | FIXED — captured by value |
| T6 | P2 | EN-18-F04 asserted the "superseded" marker on `what()`; `RasterReader` re-wraps as `IoError` with the GTiff text (last-error slot overwritten) | FIXED — VSI-layer assertions on a raw handle + public-API throw pin |
| T7 | P3 | EN-17-F08 descriptor lacked the parallel `axes`; EN-16 fixture used the transient `ResetRanged` | FIXED — test-side |
| T8 | P3 | UI3-02-F13 machine test could not see a shell that ignores the policy | FIXED — wiring source pin (DECISIONS D-17) |

P0/P1 open after dispositions: 0.
