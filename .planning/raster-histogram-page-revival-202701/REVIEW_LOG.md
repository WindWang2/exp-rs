# REVIEW_LOG — raster-histogram-page-revival-202701

Three independent read-only reviews land here (Phase 5). Gate: `grep -cE '\| P0 \||\| P1 \|.*open' REVIEW_LOG.md` → 0.

## Review #1 — baseline audit (subagent)

Verdict: core claims verified (dual-definition machinery cleanly removed, dialog
rewired with all four call sites preserved, 12 tests registered, GOAL archived,
5 commits, clean tree). **Not PR-ready: two P0s.**

| ID | Severity | Finding | Evidence |
| --- | --- | --- | --- |
| F-1 | **P0** | sync() double-delete: ctor now constructs the widget into mHistogramStackedWidget (page child tree); ctor calls sync() after construction; sync()'s Size-less branch deletes the PAGE first (cascading into the reparented widget) then `delete mHistogramWidget` on a dangling pointer. Live crash for Size-less providers (WMS reports no Size capability) — inert on master only because mHistogramWidget was always null there. | qgsrasterlayerproperties.cpp:429-433, :580, :809-817; qgswmsprovider.cpp:2557+ |
| F-2 | **P0** | tests/test_vendored_swarm_w6b_05.cpp "[F-VD-gui-04-03] the histogram page is disabled and hidden…" source-contract pins require `mHistogramWidget = nullptr;` + `hide()` + `setEnabled( false )` — all removed by WP B → guaranteed red; branch never touched that file. | test_vendored_swarm_w6b_05.cpp:200-210 |
| F-3 | **P3** | BASELINE.md claim "qwt_plot_renderer not in any CMakeLists" is wrong — it IS listed in QGIS_QWT_SRCS (src/gui/CMakeLists.txt:1773) inside `if(WITH_INTERNAL_QWT)` (:1708), which is defined nowhere, so the substantive conclusion (Qwt never compiled) holds. | CMakeLists.txt:1708, :1773 |
| F-4 | **P3** | Orphan qgsrasterhistogramwidgetbase.ui remains (glob-compiled, zero users) — known, DECISIONS D-4. | src/ui/qgsrasterhistogramwidgetbase.ui |
| F-5 | **P3** | BASELINE test-landing table retains (TBD) placeholders — counts live in EVIDENCE.md. | BASELINE.md tail |

## Review #2 — adversarial + final (subagent)

Verdict: the widget survives every lifetime scenario thrown at it (layer removal
mid-compute, widget destruction mid-compute, refresh-while-running, Qt6 watcher
event semantics); dual-definition elimination verified in the build tree (0
QgsRasterHistogramWidget symbols in the stub object and in libqgis_gui, 0 Qwt
DT_NEEDED, 114 RsRasterHistogramWidget symbols). Dialog integration had one
deterministic double-delete (R1 = review #1 F-1).

| ID | Severity | Finding | Evidence |
| --- | --- | --- | --- |
| R1 | **P0** | sync() double-delete for Size-less providers (WMS/XYZ) — same as review #1 F-1. | qgsrasterlayerproperties.cpp |
| R2 | **P1** | tests/test_mixed_swarm_w5_26.cpp:135 pins the deleted header (readRepoText fail-closed) → red. | test_mixed_swarm_w5_26.cpp:135-136 |
| R3 | **P2** | NaN/inverted-range guard passed NaN bounds through to floor(NaN) UB in the generic binning path. | rsrasterhistogramwidget.cpp:383-391 |
| R4 | **P2** | 1e-4 stdDev tolerance valid only on the GDAL fast path (population stdDev); generic fallback is sample stdDev (n-1) — untested routing. `mean == stats.mean` re-reads provider cache (by design: widget reports provider values; the independent check is the oracle). | qgsgdalprovider.cpp:3196-3232; qgsrasterinterface.cpp:248 |
| R5 | **P3** | cancelCompute() waitForFinished blocks GUI without event processing — bounded by one block read, matches the documented contract. Justified, comment only. | rsrasterhistogramwidget.cpp:313-332 |
| R6 | **P3** | QgsRasterHistogram::nonNullCount is int — >2^31 cells overflow (pre-existing core limitation). | qgsrasterhistogram.h:67,75 |
| R7 | **P3** | Provider fast path can allocate binCount up to INT_MAX bins; mHistograms cache unbounded (pre-existing upstream). | qgsgdalprovider.cpp:2094-2224 |
| R8 | **P3** | Status label stuck on canceled jobs (self-heals on next refresh). | rsrasterhistogramwidget.cpp:412 |
| R9 | **P3** | mRendererName/mRendererWidget stored but unused; orphan .ui remains (D-4). | rsrasterhistogramwidget.h |
| R10 | **P3** | Worker shares mpMutex with the render path — serialized, correctness fine, throughput note. | qgsgdalprovider.cpp:2070 |

## Findings ledger — dispositions

| ID | Review | Severity | Finding | Status |
| --- | --- | --- | --- | --- |
| F-1/R1 | #1+#2 | **P0** | sync() double-delete (widget parented under page deleted first) | **fixed**: sync() deletes mHistogramWidget before mOptsPage_Histogram; construction skipped for Size-less providers |
| F-2 | #1 | **P0** | test_vendored_swarm_w6b_05 pins removed hide/disable block | **fixed**: pin rewritten to the new contract (guard → construct → addWidget; sync() widget-before-page order), pin ID kept |
| R2 | #2 | **P1** | test_mixed_swarm_w5_26 pins deleted header | **fixed**: pin moved to rsrasterhistogramwidget.h (same filename-comment sweep) |
| R3 | #2 | **P2** | NaN/inverted bounds reach provider histogram | **fixed**: non-finite stats → summary invalid (early return); inverted range swapped; degenerate range widened |
| S3-1 | #3 | **P1** | PR_BODY lacks the include_root_policy note EVIDENCE promises | **fixed**: P0 (out of scope) note added to PR_BODY |
| R4 | #2 | **P2** | stdDev tolerance is fast-path dependent | **documented**: tolerance provenance note added to the stats test case |
| R8 | #2 | **P3** | status label stuck on cancel | **fixed**: canceled branch calls updateStatusLabel() |
| R9 | #2 | **P3** | unused renderer-state members | **fixed**: members dropped, setRendererWidget keeps signature (Q_UNUSED) |
| F-3 | #1 | **P3** | BASELINE qwt_plot_renderer wording | **fixed**: corrected (QGIS_QWT_SRCS inside undefined WITH_INTERNAL_QWT) |
| S3-4 | #3 | **P3** | PR_BODY slot count off-by-one | **fixed**: 11 + counting note |
| S3-5 | #3 | **P3** | missing theme-parity -N prior row | **fixed**: recorded in certification section (count 4) |
| S3-3 | #3 | **P3** | 2 lupdate carry-over unfinished translations in other contexts | justified: plain-lupdate regeneration artifact, present mechanism at master, lrelease drops them; not hand-filled by this track |
| S3-6 | #3 | **P3** | blank-line removal in page-change function | justified: histogram-wired function, in scope |
| S3-7 | #3 | **P3** | nm literal-0 nuance | justified: 0 NEEDED/0 undefined documented with master delta (25→24) |
| R5 | #2 | **P3** | waitForFinished plain block | justified: documented bounded contract |
| R6/R7/R10 | #2 | **P3** | pre-existing core limitations | justified: OUT_OF_SCOPE (PR_BODY P2 note for R6/R7) |

## Review #3 — standards / spec / gate-regex (subagent)

Verdict: standards-clean, no P0. Gate items 1-4 and 10 pass on re-run evidence;
evidence regex counts reproduce (12/1/1/1); no CI/no-fast-suite violations.

| ID | Severity | Finding | Evidence |
| --- | --- | --- | --- |
| S3-1 | **P1** | EVIDENCE claims the include_root_policy pre-existing-red note is "PR_BODY flagged" but PR_BODY.md has no such note — add before `gh pr create`. | PR_BODY.md |
| S3-2 | **P2** | include_root_policy red is a justified out-of-scope deviation (3 sites verbatim at origin/master, none touched by this branch); carry the justification into the final certification section. Note: `scripts/local-gate.sh` DEFAULT_TESTS excludes include_root_policy/phase_gates/module_registry → gate 8 not blocked. | EVIDENCE.md OUT_OF_SCOPE |
| S3-3 | **P3** | lupdate regeneration carried 2 same-text translations into other contexts marked unfinished ("Invalid CRS", "Cancel") — pre-existing translations at master, lrelease drops unfinished entries, runtime-inert. | sicnu_zh_CN.ts:6626, :104418 |
| S3-4 | **P3** | PR_BODY member table says "其余 12 个 private slots"; the deleted header has 11. | PR_BODY.md:34 |
| S3-5 | **P3** | EVIDENCE lacks an explicit `ctest -N -R 'test_theme_selector_parity'` prior-count row (count = 4). | EVIDENCE.md |
| S3-6 | **P3** | One blank-line removal in optionsStackedWidget_CurrentChanged — histogram-wired function, scope preserved. | diff hunk :1188 |
| S3-7 | **P3** | Gate 3 literal "0 hits" is not literal: 24 locally-defined stub-type symbols (pre-existing, unrelated stub TUs); 0 NEEDED/0 undefined — intent met, transparently documented. | EVIDENCE.md WP B |

## Findings ledger

| ID | Review | Severity | Finding | Status |
| --- | --- | --- | --- | --- |
| — | — | — | — | — |
