# DECISIONS — product-contract-rulings-202612

Unattended mode: every taken decision + its alternatives recorded here (GOAL Operating envelope).

## D-01 · Vendored marker convention (Phase 0 item 7)

Finding: no `// exp-rs <id>:` convention exists in `src/providers/wms/`. Established local-modification conventions: track-id comments (`// EN-20-F07: ...`) and issue-number comments (`// Hard aggregate byte cap (#2845): ...`). Taken default: mark R2's vendored edits with `// EN-20-F11: ...` comments in the established style; NO new `// exp-rs` marker scheme is introduced. Alternative considered (GOAL's fallback `// exp-rs <清单编号>:` line) — rejected because the repo already has a working convention and a second scheme would fragment attribution.

## D-02 · Write-scope interpretation: companion headers

The GOAL's write scope lists `src/app/main_window.cpp` but the #12 ruling needs private members. Taken default: treat a class's own header as the "direct helper" of its .cpp — `src/app/main_window.h` may carry the new private members (autosave backoff state) and no other files are touched. Same interpretation applied to `src/geospatial/products/cn_product_metadata.h` (explicitly listed) and `src/data/source_descriptor.h` (explicitly listed). Alternative (place backoff state in a new header) — rejected: adds a file for no benefit.

## D-03 · Write-scope interpretation: SourceKey identity mirror (#2)

`CatalogRecordStore::sourceKeyOf` (`src/data/internal/catalog_record_store.{h,cpp}`) is the injective serialization OF the SourceKey identity (its comment says so: "serialized equality implies SourceKey equality"). Leaving it auth-less while `SourceKey` gains the conditional auth member would split in-memory vs persisted-index identity — an inconsistency, not a surgical change. Taken default: mirror the conditional auth field in `sourceKeyOf` + update both comments; this is the direct serialization helper of `source_descriptor.h`'s SourceKey. Alternative (edit only source_descriptor.*, leave the store identity stale) — rejected: it silently breaks the ruling and injects a dedup inconsistency (`data_manager.cpp:604-617` consults both identities).

## D-04 · #4 typed result without breaking out-of-scope callers

`startWorker`'s callers (`python_worker_process_pool.cpp:390,677`) are outside the write scope. Taken default: keep the `bool` sync contract (the ruling keeps the synchronous reading anyway) and deliver the typed result as a public typed-outcome accessor (`lastStartOutcome()` + enum {Started, Timeout, SpawnFailed} + error text) recorded on every start attempt; the 500 ms bound stays a named constant documented at the declaration. Alternative (change the signature to Result<T> and edit the pool) — rejected: out-of-scope edits + the ruling itself keeps the sync contract.

## D-05 · #3 stale-ledger reconciliation

The ledger row claims GetMap/GetTile/GetLegend have "响应体无上限"; verified: fixed caps + abort landed (#2845/:5058 GetMap 256 MiB, :5676 legend 16 MiB, src/core tiles 64 MiB, capabilities 8 MiB). Taken default: implement the ruling against TODAY's code — GetFeatureInfo gets the missing fixed cap (the genuinely uncapped surface, reading (a)); GetMap gains the derived w×h×4×slack cap (reading (b)) with abort; GetLegend already (a); GetTile receive cap stays fixed in src/core (out of scope) and the provider-side decode point documents the bound. The ledger rewrite (R6) records this reconciliation. Alternative (treat the ruling as pre-#2845 and re-open all four surfaces) — rejected: would churn already-shipped caps.

## D-06 · #1 serializer boundary

`data_project_serializer.cpp` (the liveStore decision + toProjectJson call) is outside the write scope. Taken default (reading (a) within scope): `toProjectJson()` detects incomplete section scans via `GovernanceStore::stepFailed()`, marks the payload degraded, invalidates the positive probe cache (so the next save decision probes), and exposes typed serialization status; `saveStoreAs()` records a typed failure (with the rebuild-index recovery hint) + closes the store when the live snapshot copy fails. The serializer-side immediate refusal is recorded in PLAN/PR_BODY as out-of-scope. Alternative (throw from toProjectJson to abort the save) — rejected: an exception through QgsProject::writeProject changes crash behavior of every save, not a contract this track may flip.

## D-07 · #6 plugin boundary

The host IPC does not carry plugin schemas (worker_daemon.py + app_interface_bridge.cpp out of scope). Taken default (descriptor-first validation at the plugin boundary): plugin.py's execute() wrapper validates params against the DECLARED schema (type/minimum/maximum) and raises a typed ValueError BEFORE calling the operator function; the plugin function's own clamps remain as defense-in-depth. Alternative (silently clamp in the wrapper) — that IS the other reading, explicitly not taken.

## D-08 · #10 stale-handle check precision

A blanket "stale handle fails" would break `test_io_range_cache.cpp:703-744` (reader opened before revalidation completes reads v2 correctly) — the adoption path is a tested, working contract. Taken default: the typed failure applies to the LATCHED-SIZE hazard the ledger names (Read/Seek_END using a size that belongs to a superseded generation); handles without a latched size keep the bounded adoption/restart semantics. Flip test pins exactly the latched-size failure.

## D-09 · #12 backoff state machine placement

`AutosaveBackoff` (cap 8×, floor at configured, exit after two consecutive in-budget writes, deviation notifications) declared in `main_window.h` (namespace sicnu::app::session) next to `desktopAutosaveIntervalSec()`, used by `main_window.cpp`. Rationale: testable without a slow real writer (elapsed values are the injected input), no new files, no speculative API. Alternative (member functions on QgisDesktopWindow only) — rejected: untestable without GUI fixtures driving real slow writes.

## D-10 · #13 alias-layer placement

Alias resolution implemented as additional alias rows appended to the loaded band-role table (`cnBandRoleTable`) from a constant per-sensor table in cn_product_metadata.cpp with a provenance comment; adapters keep exact-match (zero adapter edits). Unknown local numbers stay unmatched → existing "band not present in band-role table" note + role "" (unknown) degradation. Alternative (redaction at adapters / a separate resolver API) — rejected: out-of-scope files or dead API.

## D-11 · #11 test enablement guard

`transformedCopyOf` calls `QgisApp::instance()->askUserForDatumTransform(...)` unguarded; offscreen tests have no QgisApp instance. Taken default: null-guard the QgisApp consults (behavior identical in the real app where the instance exists). Alternative (construct QgisApp in tests) — rejected: heavyweight and unrelated to the ruling.

## D-12 · Contract-rulings test targets

One Catch2 target per link-closure family (`test_contract_rulings_w1_{data,wms,python,geo,app}`) instead of a single monolith — keeps link times bounded under the -j2 cap; all five names match `ctest -R 'contract_rulings'`; every TEST_CASE name carries its entry id. Registered with `sicnu_discover_tests(... TEST_PREFIX <target>::)` per GOAL Tests rule.

## D-13 · Review-forced minimal cross-file edits (review #2)

Two review findings required one-file edits outside the enumerated scope; both follow the D-03 rationale (leaving them broken would ship a regression the rulings did not authorize):

- **F3 (P1)**: alias rows leaked into `satellite_products.cpp`'s registry-fallback band inventory (an inventory-free CBERS sidecar would enumerate official + alias ids against the same TIFF). Fix: `CnBandSpec::isAliasRow` marker (in-scope header) + a 6-line skip in the fallback loop. The adapters' exact-match role resolution is untouched.
- **F5 (P2)**: ruling #1's completeness signal missed PREPARE failures (a dropped/damaged table serializes as "complete" with empty sections — the exact silent-truncation class the ruling targets). Fix: `notePrepareFailed` raised in the 8 workspace-section readers of `governance_store.cpp` (the helper and the flag plumbing already existed for readAsset sub-scans).

## D-14 · Review #2 disposition summary

F1/F2 (P0, test-side) fixed before any test run; F3 (P1) fixed; F4–F9, F11–F13 fixed; F10 (offline-index WKT) and F14 (scan-refusal branch lacks a deterministic behavior test — the copy-failure branch carries the behavior pin) recorded honestly in EVIDENCE/ADR rather than claimed as pinned.

## D-15 · Docs drive-bys recorded (review #3)

- `docs/adr/README.md` gains index rows for 0222 and 0223 — a pre-existing master-side index omission; required for `check_adr_ledger.py` → 0 missing (review #3 F7).
- The #11 clipboard paste contract now has a dedicated docs record: `docs/ui-architecture.md` §14.1 "Feature paste (ADR 0224, UI3-02-F06)" — no standalone doc existed before (the contract lived in code comments, the test header and the ledger row); referenced from PR_BODY row 11 and ADR #11 (review #3 F8).
- Ledger historical a2-wave rows (14/17 + the open counter) carry "(superseded by ADR 0224 #11/#12)" annotations; the id-keyed 13 rows are the authoritative status (review #3 F6).

## D-16 · #7 classifier evidence (test-wave forced, R7)

The first EN-16-P3-10 implementation classified open failures by transport needles in the GeoError text + `gdal_error`. The first test run exposed two defects: (1) the open runs inside `validateCog`'s `QuietCplErrors` handler, so the CPL stream never reaches the caller and the last-error slot is overwritten by driver probes; (2) the needle `"curl"` matched the `/vsicurl/` open PATH — a merely-unopenable origin would have been badged `unreachable` (the test passed by accident). A CPL-handler tap was tried and rejected (it sits BELOW the quiet handler and sees nothing). Taken default: a typed post-failure re-probe — a 64 KiB ranged GET through `probeRemote` on the same budgets/policy as the first probe; transport failure / HTTP error → `unreachable`, complete answer → `fail`. Alternatives (edit `validateCog` to record its error stream; make the shared `QuietCplErrors` forward) — rejected: `cog_validator.cpp` / `gdal_guard.h` are outside the ruling's blast radius and a forwarding quiet handler would un-silence errors globally. Added the reachable-origin negative case so the path-scheme false positive can never return unnoticed. Fixture: persistent `Truncated` (the transient `ResetRanged` fires once and the retry succeeds).

## D-17 · #12 wiring source pin (R7)

The UI3-02-F13 machine test exercises `AutosaveBackoff` directly; a shell that never consulted the policy would pass it. Added a source-level pin on `main_window.cpp` (tick schedules on `effectiveIntervalSec`, every write feeds `onWriteCompleted`, change notified) — same precedent as the GetMap derived-cap markers (#2845 no-local-harness territory for the QTimer path). Recorded as a letter-deviation in EVIDENCE.

## D-18 · Harness-pinned interpreter in the python-lane cases (R8)

`sicnu_discover_tests` pins `PYTHONHOME`/`PYTHONPATH` to the build's `Python_EXECUTABLE` and exports `SICNU_PYTHON_EXECUTABLE` (TEST_INFRA.md #730). A PATH `python3` under that pin is system 3.14 against a 3.12 stdlib pin and dies at import (`SRE module mismatch`) — both python-lane cases failed under ctest and passed from a plain shell. Taken default: follow the repo idiom (`test_lab_data_pack`): `SICNU_PYTHON_EXECUTABLE`/`PYTHONEXECUTABLE` first, PATH fallback; the scripted gate's `add_test` runs `"${Python_EXECUTABLE}"` like every other scripted test. Alternative (unset the pins in the test) — rejected: it would hide the packaged-runtime lane the harness exists to exercise.
