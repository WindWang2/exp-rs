# BASELINE — product-contract-rulings-202612

Captured 2026-12-31 → 2027-01-01 on `origin/master` = `8610e22ffe0b49871cfa61e70de374575a78dabe`.

## Phase 0 checklist

- `git fetch origin --prune` → ok. `git log --oneline 8610e22ff..origin/master` → empty (baseline unchanged).
- `gh auth status` → logged in (WindWang2, keyring). OK on Linux host directly.
- `gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName` → `[]` (0 open PRs, retried ×3 loop).
- `gh pr view 3020` → title "fix: OCR 深审 P2/P3 清单 wave 2 —— engine / xcut / agent / app / vendored 分片清偿（封闭清单）" (context for the 13 needs-product-track rows).
- Ledger greps (`needs-product-track` / `needs-domain-ruling`) → 14 rows: the 13 of this track + `UI3-03-F04` (magic-wand slot, owned by sibling track 05). Row list at ledger lines 95, 214, 220, 250, 257, 258, 259, 269, 287, 288, 293, 399, 404(→05), 452.
- ADR numbers: `ls docs/adr` top = 0223; 0224 free for this track, 0225 reserved for sibling track 04.

## OWNED_BY_OPEN_PR

Empty — no open PRs at baseline.

## Per-entry evidence (13)

Condensed from independent audit (read-only subagent #1) + main-agent verification; line numbers verified at 8610e22ff.

### #1 EN-29-F09 — workspace positive-integrity cache window

- Code: `workspace_service.cpp:194-215` `storeIntegrityOk()` (kProbeCacheMs=2000 positive cache); save path `saveStoreAs` `:133-181`; copy-failure closes store + returns bool at `:167-172`. Ledger pin `:1026` is inside `producerOf()` (stale line; original finding text pinned the toProjectJson serializer flow).
- Original finding (`.planning/swarm-p2p3-wave2-202612/lists/engine.md`): probe passes (cached), a later SQLite scan fails mid-way with I/O error/corruption; `DataProjectSerializer::write()` sees `liveStore==true`, calls `toProjectJson()` and writes the project (partial document written as complete).
- Store scan-failure plumbing EXISTS: `GovernanceStore::stepFailed()` public (`governance_store.h:91`), `noteScan` raises it on CORRUPT/IOERR/BUSY scan tails (`governance_store.cpp:321-347`); reset at the start of each public read.
- Contract docs: `workspace_service.h:56-61` ("A corrupt store must never feed a save — the cached document is used instead (issue #746)"), `:213-215` (m_lastIntegrityOkMs); `data_project_serializer.cpp:108-120` (canWrite refusal), `:167-172` + `:340-362` (stale_document_repersisted warning = the (b) reading already implemented for *detectable* corruption).
- Tests: `test_workspace_project_v3.cpp:388+` (corrupt DB never silently downgrades; openStore refusal), `:630-683` (closed store → cached-doc re-persist + warning; in-file note: corrupt-while-open probe is best-effort, small DBs served from page cache), `test_workspace_services.cpp:752-754`. NO test pins the 2 s window, the copy-failure close, or scan-completeness.
- Callers: `storeIntegrityOk` ← self `:135` + `data_project_serializer.cpp:108,167`; `saveStoreAs` ← app project-save flow; `toProjectJson` ← `saveStoreAs:139` + serializer `:348`.
- Deterministic test harness identified: a second raw sqlite connection holding `BEGIN EXCLUSIVE` makes store reads fail with SQLITE_BUSY (busy-timeout usage to verify in R1) → `stepFailed` set → scan-completeness detection and the cached-probe→copy-failure path both become deterministic.

### #2 X-EN-06-F15 — SourceKey composition / authConfigId

- Code: `source_descriptor.h:11-40` — `SourceKey{providerKey, canonicalSource, subdataset, dataOptions}`, defaulted `operator==`; `SourceDescriptor::authConfigId` member `:35` NOT in key. `source_descriptor.cpp:17-20`. Persisted-identity mirror: `catalog_record_store.cpp:324-341` `sourceKeyOf` (comment: "authConfigId is deliberately excluded"; header `catalog_record_store.h:295`).
- Identity is in-memory-rebuilt (not persisted as string): project XML persists the descriptor incl. `authConfigId` (`data_project_serializer.cpp:78, 208-210, 432-433`); no identity-string migration needed; auth-less descriptors keep the exact old identity string.
- Callers: dedup `data_manager.cpp:482,488,570,604-639,700-741,1615-1676`; index `catalog_record_store.cpp:343-361`; governance persistence `governance_store.cpp:625-638,1056-1078,1136`; display row `workspace_service.cpp:474-476`.
- Existing assertions to FLIP: `test_data_manager.cpp:193-213` "Source identity excludes authentication binding but includes data options" (`:206-207` CHECK same key for different authConfigIds); `test_data_source_providers.cpp:425-455` (different auth still dedups, `:452-454` reusedExisting).
- Docs: ledger `:220`; ADR 0208 (`docs/adr/0208-data-scale-13.md:62-66`) documents the injective dedup serialization.

### #3 EN-20-F11 — WMS response-body caps

- **Ledger claim stale for 3 of 4 surfaces** (caps landed via #2845/#2779/#2781): GetMap fixed 256 MiB + abort (`qgswmsprovider.cpp:5050-5065`, wired `:4921`); GetLegend fixed 16 MiB + abort (`:5674-5685`); GetTile fixed 64 MiB + abort in SHARED CORE `src/core/qgstiledownloadmanager.cpp:111-123`; GetCapabilities receive cap 8 MiB (`qgswmscapabilities.cpp:2589-2594`, receive-stage `:2675`, progress abort `:2706`, re-cap `:2795`, announced-length refusal `:2853`, typed limit msg `:2873-2878`).
- **GetFeatureInfo genuinely uncapped**: `mIdentifyReply` `qgswmsprovider.cpp:3938-3944` — no `setReadBufferSize`, no downloadProgress guard; `identifyReplyFinished` `:4336+`.
- Tile decode point (ledger ~5336): `:5328 QImage::fromData(reply->data())` in `tileReplyFinished`.
- Tests: `test_wms_capabilities_ocr_p1_2779.cpp:111-146` (typed limit error, under-budget passes); no test asserts GetMap/legend/tile caps; #2845 noted "no local harness exists for these GUI-thread network handlers" (compile-level + contract review precedent).
- Docs: `docs/security/network-boundaries.md:16` ("Limits bind at the receive stage"), `:37` entry 5 lists only the capabilities cap — GetMap/legend/tile caps undocumented there.
- Test harnesses that DO drive the provider: `test_wms_provider_ocr_p1_2780/2781`, `test_remote_map_services` (local HTTP fixtures) → behavioral test for the new FeatureInfo cap is feasible.

### #4 EN-23-F07 — synchronous waitForStarted(500)

- Code: `python_worker_process.cpp:171-176` (`m_process->start(...); if (!waitForStarted(500)) { qWarning; return false; }`); header `python_worker_process.h:21` `bool startWorker(...)`. Only error channel = qWarning.
- Callers: `python_worker_process_pool.cpp:390` (initial spawn), `:677` (crash auto-restart). (Unrelated same-name symbols in `python_worker_provider.cpp` and agent_ops dock.)
- Tests: `test_python_plugin_manager.cpp:185-186, 263, 308, 830` happy-path REQUIREs; `:353, :417` pool crash/auto-heal. NO test exercises the failure/timeout branch.
- Pool callers are OUT of write scope → typed result delivered as a typed outcome accessor + the bool contract kept (DECISIONS D-04).

### #5 EN-23-F10 — SICNU_EMBED_PYTHON / Py_Initialize

- Option `CMakeLists.txt:367` (OFF default); `qgis_python.cpp:499-506` Py_Initialize (only site in src); TU compiled ONLY when ON via `src/app/CMakeLists.txt:957-980` (`target_sources(rs_app_shell_core PRIVATE qgis_python.cpp)` + `SICNU_EMBED_PYTHON=1` define at `:975`); CLI lane `src/cli/CMakeLists.txt:169,179,259-274`; consumers guarded `main_window.cpp:21,110,221,249,361,675,754`, `main_window.h:933,943`, `rs_pipeline_runner.cpp:22,455`, `plugin_host.cpp:10,37,221,302`.
- OFF-lane build: `Py_Initialize` symbol cannot exist (TU not compiled, libpython not linked) → gate = nm on the default binary, scriptable via `add_test` + `$<TARGET_FILE:...>`.
- Contract docs: AGENTS.md §5 ("the GUI does not embed Python"); `docs/adr/0219-session-resilience.md:40` (embed channel documented, not gated); `docs/development/test-build-layout.md:121, 215-220` (lane-private define).

### #6 EN-24-F04 — plugin parameter maximum / clamp

- `plugin.py:143-149` = publish call; declaration `schema` (with `minimum/maximum`, cf. `cloud_mask.py:301-302`) stored in OPERATORS `:66-84` but never enforced at the execute boundary; `execute()` `:141-143` calls the function directly. Only clamp in file: progress `:37`.
- Wire contract `worker_daemon.py:457-473` forwards only id/name/group/description (schema never reaches the host IPC) → the host descriptor cannot carry plugin bounds today; changing the wire contract is out of scope.
- Host-side precedent = REJECT-not-clamp: `rs_param_validation.cpp:44-101` (`validateDeclaredRanges` throws InvalidParameter), descriptor bounds `algorithm_descriptor.h:42-47`, manifest adapter `plugin_operator_adapter.cpp:40-43`, serialization `algorithm_descriptor.cpp:173-175`.
- Tests: `test_python_sdk_unit.py:62-71` (registration counts only); `test_operators_swarm_w4_35.cpp:190-209` pins host rejection reading. `python_sdk_unit` is a CTest target (`tests/CMakeLists.txt:6794-6800`).
- In-scope reading: enforce the DECLARED schema in plugin.py's execute() BEFORE the function runs (descriptor-first validation, typed rejection); clamp stays as defense-in-depth (`cloud_mask.py:128`).

### #7 EN-16-P3-10 — validateCog error taxonomy

- `cog_validator.cpp:113-122` throws `GeoError(OpenFailed, ..., details{gdal_error})` for every open failure. Consumer `cog_remote.cpp:191-197` flattens all GeoError to `report.state="fail"` + reason. Original finding: "open 阶段网络错误归 fail 而非 unreachable / 按错误码分类".
- Taxonomy: `common.h:27-52` (ErrorCode incl. NetworkError/Timeout/CorruptData), `:81` open_failed string; `CPLGetLastErrorMsg()` in use; `CPLGetLastErrorType()/CPLErrorNum` unused so far.
- Tests: `test_stac_cog_validation.cpp:225-295` (pass/fail/no-range/unreachable/not-applicable states); `test_io_cog.cpp:127-133`. No test pins error KIND for unopenable remote bodies.
- Docs: header contract `cog_remote.h` (badge taxonomy pass/fail/not-applicable/unreachable); ADR 0139.
- Fault-script fixture exists: `test_io_range_cache.cpp:1387` "the deterministic fault script stages per-request behaviors" (support/http_range_server.h).

### #8 EN-17-F07 — virtual cube CRS validity

- `virtual_cube.cpp:474-476`: `crs.valid = !negotiatedAuthid.empty()`; negotiation `:375-404` only considers non-empty `native.authid` (`:387`); authority-less WKT contributes nothing. `CrsInfo` carries wkt+authid (`canonical_metadata.h:36-48`). `Crs::fromDatasetInfo` (crs_policy.cpp:262-293) DOES consume WKT — contrast. JSON roundtrip `:183` keeps WKT when authid empty.
- No QgsCoordinateReferenceSystem in fabric/multidim; no IsSame/equals helper exists in crs_policy → semantic comparison must be built file-locally (canonical-WKT comparison via `Crs::fromWkt/fromAuthid` + `wkt()` export — verify API in R4).
- Consumers of `crs.valid`: `virtual_cube.cpp:694-699, 718, 768-773` (authid mismatch refusals) — must handle empty-authid grid CRS.
- Tests: `test_geospatial_swarm_w1_18.cpp:407-428` (cross-CRS refusal via authid strings); `test_io_fabric_cube.cpp:322-350` (negotiation, explicit grids `:112,177,225`). NO authority-less-WKT coverage.

### #9 EN-17-F08 — multidim descriptor toJson path fidelity

- `multidim_cube.cpp:249-286` toJson (`:252 json["path"] = path`); `fromJson :289-340` (`:294`). Header contract `multidim_cube.h:19-21`: "the descriptor is JSON-symmetric (toJson/fromJson round-trip is exact) — the serialization is the workspace/temporal-seam contract".
- Redact precedent in-tree: `ResourceUri::parse(...).display()` (`cog_remote.cpp:76`), `object_store.cpp:159`, `mirror.cpp:1109`.
- Consumers: `query_planner.cpp:268` (describeCube), plan staging `:212-216` (display-redacted comment `query_planner.h:135`). Tests: `test_io_multidim.cpp:540-547` (exact roundtrip), `:579-594` (typed fromJson violations).

### #10 EN-18-F04 — range_cache stale handles across generations

- Handle `range_cache.cpp:1348-1352` captures generation at construction; `Seek/SEEK_END :1358-1382` via `ensureSize() :1497-1522` latches mSize once and never re-validates generation; read path `readThroughCache :1528-1557` restarts on generation move (`:1537-1546`, bounded `kMaxGenerationRestarts` → ResourceExhausted). `refreshIdentityLocked` bumps generation + drops blocks on identity change (`:506-527`); `updateEntrySize` (`:876-882`, callers `:1953,1999,2236`) writes size WITHOUT bumping generation.
- Existing test: `test_io_range_cache.cpp:703-744` — stale reader opened AFTER swap (revalidated) reads v2 correctly; comment asserts no blend at EOF. Designed ruling (a) keeps adoption for not-yet-latched handles and fails typed when a LATCHED size belongs to a superseded generation (precise, preserves the existing test).
- Header banner `:17`; comments `:1520-1523, :1564-1566`. Ledger `:293`.

### #11 UI3-02-F06 — clipboard paste with transform failure

- `qgsclipboard.cpp:505-556` transformedCopyOf: transform loop `:515-539`, degrade+count+warn `:531-553`. `unknownSourceCrs` shortcut `:505-509`. `QgisApp::instance()->askUserForDatumTransform` unguarded `:511` (null in offscreen tests → guard needed, DECISIONS).
- Paste consumer `main_window_vector.cpp:224-256` (addFeature loop, partial-landing dialog `:247-251`); callers `main_window_vector.cpp:228`, `qgis_app_facade.cpp:353`; menu `main_window_menus.cpp:270`; ribbon `ribbon_controller.cpp:871`.
- Existing source-pin test to UPDATE: `test_a2_w2.cpp:160-183` ("clipboard transform failures are counted and reported, not silent" — asserts `++failedTransforms;`, `firstFailure = e.what();`, `"pasting untransformed geometry"` marker, `bar->pushMessage(` after `failedTransforms > 0`).
- No behavioral clipboard test exists. Contract docs: ledger `:399`, `:490`; `test_a2_w2.cpp:12-14`.

### #12 UI3-02-F13 — autosave synchronous GUI-thread write / 2 s budget

- Constants `main_window.cpp:401-406` (poll 15 s, default 120, clamp 30–600, budget 2000 ms); `desktopAutosaveIntervalSec() :409-421`; timer `startAutosaveTimer :423-435`; `autosaveTick :437-456`; sync write `:572-574`; post-hoc notify `:602-603`; `notifyAutosaveIssue :626-631` (qWarning + NotificationStore).
- Tests: `test_session_window_wiring.cpp:126-163` (write path via `fx.window`), `:165-181` (interval clamps), `test_autosave_store.cpp`. No budget/backoff test.
- Docs: `docs/adr/0219-session-resilience.md:20` (cadence contract), `docs/development/session-resilience.md:26`, `docs/ui-architecture.md:1073`. Ledger `:452` (three readings), `:493` (D9), `:517` (open=1).
- Header `main_window.h` required for members (direct companion of main_window.cpp — DECISIONS D-02).

### #13 cn_products band alias layer (missing)

- Truth: registry `data/products/sensor_profiles/*.json` — cbers4_mux = B5–B8, cbers4_wfi = B13+; `cn_product_metadata.cpp` projects 1:1 (`profileToBandRoleTable :1391-1435`, `cnBandRoleTable :1465-1468`); consumers exact-match (`cn_product_adapters.cpp:235-255`, note on miss `:250-253`).
- Local-vs-official divergence evidence: docs/products/cn-satellites.md `:23-36` (CBERS-4 "MUX B1–B4; WFI B1–B4" product-local), registry official B5–B8 / B13+, ledger R7 section `:91-95`.
- WFI note in registry data: "product files may number WFI bands differently and unresolved ids degrade to reported 'unknown' notes, never guesses".
- Tests: `test_cn_product_fixtures.cpp:318-338` (golden roles exact match), `test_cn_product_families11.cpp:465-485` (MUX roles + unknown-generation refusal). Targets `test_cn_products` (`:11916`), `test_cn_product_fixtures`, `test_cn_product_families11` (`:11943`).
- In-scope design: alias rows appended to the band-role TABLE at load time (cn_product_metadata.cpp constant table + source comment), so the existing exact-match consumers resolve local ids with zero adapter changes; unknown numbers stay unmatched → "unknown" degradation.

## Contract-documents inventory (to update per ruling in R6)

1. `docs/security/network-boundaries.md` — receive-stage limits table (add FeatureInfo cap + GetMap derived cap + GetTile receive/decode bound).
2. `docs/adr/0219-session-resilience.md` + `docs/development/session-resilience.md` — autosave cadence (add backoff contract) + embed-python note.
3. `docs/development/test-build-layout.md` — embed lane documentation (whitelist exception wording).
4. `docs/adr/0208-data-scale-13.md` — dedup identity fields (authConfigId conditional).
5. `docs/products/cn-satellites.md` — band numbering (alias layer + revisability note).
6. `src/geospatial/cog/cog_remote.h` header contract — badge states (unreachable covers open-phase network failures).
7. `src/data/governance/workspace_service.h` + `workspace_service.cpp` comments — save contract ((a) typed failure).
8. `src/app/qgsclipboard.cpp` / `main_window_vector.cpp` comments — #2316/UI-02-F01 idiom superseded by skip-and-tell.
9. `src/geospatial/multidim/multidim_cube.h` — descriptor JSON symmetry + export-variant contract.
10. `src/python/qgis_python.cpp` + app CMake comments — opt-in lane whitelist note.
11. `docs/development/master-residuals.md` — the 13 rows re-marked "已按 ADR 0224 裁决".

## Vendored-convention finding

NO `// exp-rs <id>:` convention exists in src/providers/wms (grep: zero hits). Established conventions: (1) track-id prefix comments `// EN-20-F07: ...` (`qgswmsprovider.cpp:99,5030,2085,28`), (2) issue-number comments `// Hard aggregate byte cap (#2845): ...` (`:5051-5057`), (3) commit messages noting vendored verification mode (`bf59e4f519`). → R2 uses convention (1)/(2) (`// EN-20-F11: ...`), NOT a new `// exp-rs` marker (DECISIONS D-05).

## Test targets per location file (from tests/CMakeLists.txt at 8610e22ff)

| Location file | Library | Existing targets |
| --- | --- | --- |
| workspace_service.cpp | Sicnu::data (OBJECT sicnu_data_governance) | test_workspace_services (:6727), test_workspace_project_v3 (:11368), test_data_w2_r2, test_gc_retention_plan, test_governance_tools |
| source_descriptor.cpp + catalog_record_store.cpp | Sicnu::data | test_data_manager (:3224), test_data_source_providers, test_data_scale, test_r15_B_stores |
| qgswmsprovider.cpp | qgis_core (vendored, WITH_WMS) | test_wms_provider_ocr_p1_2780 (:10748), 2781, test_wms_redirect_ocr_p1_2844, test_wms_capabilities_ocr_p1_2779 (:10735), test_remote_map_services |
| python_worker_process.cpp | sicnu_python_isolated | test_python_plugin_manager (:11057) |
| qgis_python.cpp | OFF-lane: none; embed lane: test_fixture_python_host (:10972) | OFF-lane source pins: test_mixed_swarm_w4_48 |
| plugin.py | python (CTest) | python_sdk_unit (:6794), r27_t03_python_worker (:22690) |
| cog_remote.cpp / cog_validator.cpp | sicnu_geospatial | test_stac_cog_validation (:962), test_io_cog (:1062), test_geospatial_swarm_w4_31 |
| virtual_cube.cpp | sicnu_geospatial | test_io_fabric_cube (:1610), test_geospatial_swarm_w1_18 |
| multidim_cube.cpp | sicnu_geospatial | test_io_multidim (:1064), test_io_fabric_multidim_11, test_geospatial_swarm_w1_19 |
| range_cache.cpp | sicnu_geospatial | test_io_range_cache (:1204-1223, http_range_server) |
| qgsclipboard.cpp / main_window.cpp | sicnu_geo_rs_shell | test_a2_w2 (:26815, source pins), test_session_window_wiring (:2249), test_r14_D_vector_edit_honesty, test_gui_swarm_w2_18 |
| cn_product_metadata.cpp | sicnu_geospatial | test_cn_products (:11916), test_cn_product_fixtures, test_cn_product_families11 (:11943) |

ctest -N baselines: not runnable at Phase 0 (no build tree yet); first numbers recorded in R1 after `cmake --preset linux-dev`.

## .gitignore three-line pattern (from :174-177)

```gitignore
# <track> planning notes (markdown only; logs stay local).
!.planning/product-contract-rulings-202612/
.planning/product-contract-rulings-202612/*
!.planning/product-contract-rulings-202612/*.md
```
