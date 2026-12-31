# PLAN — product-contract-rulings-202612

New regression targets (all names match ctest regex `contract_rulings`; TEST_PREFIX `<target>::` per GOAL Tests rule; every TEST_CASE name contains its entry id):

| Target | Entries | Links |
| --- | --- | --- |
| `test_contract_rulings_w1_data` | #1 EN-29-F09, #2 X-EN-06-F15 | Sicnu::data |
| `test_contract_rulings_w1_wms` | #3 EN-20-F11 | qgis_core WMS provider family + http fixture support |
| `test_contract_rulings_w1_python` | #4 EN-23-F07, #5 EN-23-F10 (symbol gate), #6 EN-24-F04 (spawns python3) | sicnu_python_isolated (+ python3 at runtime) |
| `test_contract_rulings_w1_geo` | #7 EN-16-P3-10, #8 EN-17-F07, #9 EN-17-F08, #10 EN-18-F04, #13 alias layer | sicnu_geospatial (+ http_range_server for #7) |
| `test_contract_rulings_w1_app` | #11 UI3-02-F06, #12 UI3-02-F13 | sicnu_geo_rs_shell + session_core |

Updated existing targets (assertion flips, recorded in PR_BODY):
- `test_data_manager` (`:206-207` auth-excluded identity → conditional identity, ruling #2)
- `test_data_source_providers` (`:452-454` different-auth dedup → distinct identities, ruling #2)
- `test_a2_w2` (`:160-183` degrade-and-continue source pins → skip-and-tell pins, ruling #11)

## Round plan

- **R1** (#1, #2): workspace saveStoreAs typed-failure-close + scan-completeness detection (payload degraded marking + probe-cache invalidation on failed scans); SourceKey conditional authConfigId (+ catalog_record_store sourceKeyOf mirror) + flipped assertions + migration notes.
- **R2** (#3, #4): GetFeatureInfo fixed receive cap (+ abort, typed log) following the capabilities precedent; GetMap derived cap w×h×4×slack + abort (replacing the fixed 256 MiB where the handler knows the image dims); GetTile decode-bound note (receive cap lives in src/core — documented); typed start outcome accessor for the bounded waitForStarted + failure-path tests.
- **R3** (#5, #6, #7): embed-python whitelist docs + nm symbol-gate scripted test; plugin.py schema-first validation at the execute boundary (+ python unittest); COG open-phase network classification → "unreachable" badge state with typed NetworkError detection.
- **R4** (#8, #9, #10): virtual-cube semantic CRS comparison (canonical WKT) keeping CrsInfo; descriptor export-variant vs roundtrip fidelity; range-cache latched-size generation check (typed failure) + restart re-latch.
- **R5** (#11, #12, #13): clipboard skip-and-tell (+ QgisApp null guard, message-log observable count, #2316 doc updates, test_a2_w2 flip); AutosaveBackoff state machine (cap 8×, exit after two in-budget writes, deviation notifications) + wiring; cn_products alias table + fixtures.
- **R6**: ADR 0224 (13 rulings), contract-doc updates, master-residuals 13-row rewrite, PR_BODY with the ruling table + deviation table.
- **Phase 5**: full build of new/changed targets, mutation checks recorded, local-gate --fast.
- **Phase 6**: review subagents #2 (adversarial) + #3 (standards) — #1 already consumed in Phase 0.
- **Phase 7**: fixes + rebase + push + PR.

## Out-of-scope (recorded, not done)

- UI3-02-F13 (c) background snapshot write — needs a thread-safe project-snapshot design (ledger-routed to a session/autosave track).
- GetTile receive cap change to derived values — lives in shared `src/core/qgstiledownloadmanager.cpp` (read-only this track); the provider-side decode bound + documentation covers the ruling within scope.
- The serializer-side mid-save refusal for #1's partial-document window (`data_project_serializer.cpp` is out of write scope); the in-scope contract: scan-completeness detection marks the payload + invalidates the probe cache so the NEXT save takes the documented cached/typed paths.
