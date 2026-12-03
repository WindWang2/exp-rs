# BASELINE — feature-platform-capabilities-202612

Captured 2026-12-03 against `origin/master` = `c728cf9a8026d3f03070a6b755652cbc1a4e591e` (worktree HEAD, clean).
Source: read-only audit (subagent #1, 73 tool calls) + main-agent reads. All line numbers from c728cf9a.

## 0. GOAL assertion re-verification

| GOAL claim | Actual | Verdict |
| --- | --- | --- |
| `prompts/list` returns empty at mcp_server.cpp:795-799 | at **805–810**: `result["prompts"] = QVariantList();` — empty; **no `prompts/get` branch exists at all** | CONFIRMED (line drift only) |
| doctor kernel Qt-free, GUI zero refs | `rg -l -i 'DataDoctor\|data_doctor\|geospatial/doctor' src/app src/gui` → 0 files | CONFIRMED |
| telemetry zero GUI refs | `rg -l -i 'telemetry' src/app` → 0 files | CONFIRMED |
| COG zero UI refs | `rg -l 'CogValidator\|cog::' src/app` → 0 files | CONFIRMED (and: there is no `class CogValidator` — it is a free function `validateCog`) |
| sidecar "59 files" | 59 top-level `*.json` **plus 158 in `capability/`** = 217 files, 161 unique ids (57 `rs-*` duplicated in both dirs); `capability/` also holds `capability_relations.json` | PARTIAL — denominator for coverage is toolbox_manifest.json per GOAL |
| `src/operators/framework/model_runtime_registry.h` | DOES NOT EXIST; the model session pool is `ModelRuntimeRegistry` in **`src/operators/runtime/model_runtime.h:541`** (`framework/` holds `model_catalog.*`, `model_readiness.h`) | CORRECTED |
| CLI env-doctor at cli_commands.cpp:3270 | dispatch at 3265–3266 → `commandEnvDoctor` in `src/cli/cli_env_doctor.cpp` (uses `envcheck::runEnvironmentDoctor`, NOT data_doctor); `data doctor` CLI (cli_commands.cpp:2417) uses `runDoctor` | CONFIRMED w/ correction: env-doctor ≠ data_doctor |

## 1. Work package A — doctor kernel (`src/geospatial/doctor/`)

- `data_doctor.{h,cpp}` (78/552 lines), namespace `sicnu::geo`, Qt-free (includes: geospatial/common.h, canonical_metadata.h, <json/json.h>, GDAL — no Qt).
- Entry points (data_doctor.h): `DoctorReport runDoctor(const std::string &path, const InspectOptions &options = {})`; `Json::Value runInspect(...)`; `Json::Value gdalCapabilityMatrix()`. Callers: CLI `data doctor` (cli_commands.cpp:2417), `io:doctor` operator (io_operators.cpp:968). **No batch API exists.**
- `DoctorReport` (h:30–59): path/kind/driver/readable/errorCount/warningCount/findings(Json array `{check,severity,message,detail?}`)/identity/format/grid/remote/remediation(`std::vector<DoctorRemediation>{check,severity,advice,autoFixable=false}`); `toJson()` → `doctor_version: 2`.
- Findings are string-keyed (no enum): 27 check ids incl. readability, existence, sidecars, format_profile, crs, coordinate_epoch, geotransform, band_nodata, radiometric, resampling_risk, nodata, scale_offset, band_roles, overviews, compression, subdatasets, georeferencing_extras, product_metadata, grid_kind, vector_crs, vector_count, vector_geometry, vector_spatial_index, multidim, multidim_axes, remote_access, cacheability, reproducibility. Severities: `"ok"|"info"|"warning"|"error"`.
- Remediation table kRemediations (cpp:44–73) keys: readability, existence, crs, vector_crs, geotransform, band_nodata, overviews, product_metadata, remote_access, format_profile, resampling_risk, cacheability, reproducibility, multidim_axes. `autoFixable` hardwired false — advice only.
- `InspectOptions` (canonical_metadata.h:262–268): includeStatistics (bounded ≤512² read), includeRemoteProbe, maxSubdatasets=64, maxMetadataItems=128.
- Threading: synchronous, caller-thread, no cancellation, no timeout knobs. → WP A must ADD: Qt-free `runBatch()` with deadline + cancel predicate (recorded as additive API).
- Wire format version: `doctor_version: 2`, findings array; JSON lib jsoncpp.

## 2. Work package B — recipes + MCP server

- `RecipeCatalog` (harness/recipe_catalog.h:48–103, namespace `sicnu::agent::harness`, singleton): `listRecipes()` → jsoncpp array of summaries `{recipe_id, title, intent, step_count, slots[], capabilities?, applicability?}` sorted by id; `recipe(id)` → full doc; `instantiateRecipe(id, bindings, HarnessError&)` → AgentPlan v2; `loaded()`, `loadProblems()`, `reload()`, `setDirectory/directory()`.
- Recipe docs (101 files in data/agent/recipes/): `schema_version` 1.0|1.1|2.0, `kind=="harness_recipe"`, `recipe_id`, title/intent/family/modality/sensors/description, **`slots[]` = `{name, kind, description, required}` (the parameter surface — there are NO `parameters` keys)**, steps[] (`{id, operator_id, params, inputs, when_*, verification}`; 64-step budget), outputs[], verification, map_output, capabilities/limitations (16), applicability, presets (16×32), aliases (16), expected_artifacts (32), quality_gates (8).
- MCP server (src/agent/mcp_server.{h,cpp}): **wire = Qt JSON** (QVariantMap/QJsonDocument, compact); jsoncpp only via `sicnu::processing::jsonValueToVariant` (cpp:854) for internal conversions. Routing: if/else-if on `method` in `handleRequest` (cpp:652+). Error paths: `sendError(id, int code, QString message)` (h:167–170); tools/call failures use result-shaped `isError:true` via `sendToolErrorResult` with redaction through `sicnu::agent::tool_catalog::redaction::redact`. Pagination helpers (cpp:283–316): `mcpPageLimit(requested)` → clamp [1,500] default 50; `mcpTypedCursor(args, name)` throws McpToolError INVALID_PARAMETER. tools/list pattern (811–881): opt-in pagination via `limit`, cursor non-negative int validated (-32602 style message), emits `{items, total, count, cursor, nextCursor?}`.
- Server init advertises **only `tools`** capability (cpp:725–729) — no prompts capability yet.
- GOAL prompt-name contract: `recipe/<id>`; arguments from recipe parameter declarations = `slots[]`.

## 3. Work package C — observability kernels

- `src/runtime/observability/` (namespace `sicnu::runtime::observability`, Qt-free, lib `sicnu_runtime`):
  - `execution_telemetry.h`: `ExecutionTelemetry::instance()` singleton; read APIs `counters()` (map<string,uint64_t> over `Counter` enum: TasksSubmitted/Completed/Failed/Canceled/CacheHits/CacheMisses/TilesProcessed/WorkersSpawned/WorkersCrashed/WorkerCancelAcks/TaskAutoRetries/ArtifactsRegistered/ArtifactsReclaimed/ResourceLeaksDetected/TasksRefused/TasksAged/CancelWatchdogFired), `events()` (TelemetryEvent{timestampMs, kind, taskId, pipelineId, valueNanos, subject, detail}; kinds Submitted…Cancelled), `dumpJson()`, `summaryLines(maxEvents=10)`; kEventCapacity 8192; **disabled by default, enabled via `SICNU_TELEMETRY=1`**; has `clearEvents()` (write — panel must not call).
  - `fault_registry.h`: arm/disarm/shouldFail + `armedFaultCount()`; **NO enumeration of armed faults** → WP C adds read-only snapshot API (explicitly in Write scope: "仅新增只读快照 API").
  - `trace.h`: `Trace::sink()`; `RingTraceSink::snapshot()/size()`; `FileTraceSink::activeFilePath()/droppedCount()`.
  - `diagnostic_report.h`: `DiagnosticReport{code/component/run/task/job, recoverability, suggestedAction, causeChain, artifacts}` schema `exp.diag.v1`.
- `src/runtime/gpu/gpu_plane.h` (namespace `sicnu::runtime::gpu`): `ModelSessionPool` (constructed per-backend — no global instance): read APIs `liveSessionCount()`, `usedVramMb(deviceId)`, `devices()`; `DeviceInfo{deviceId,name,totalVramMb,available}`; `AcquireOutcome{Acquired,AcquiredReduced,CpuFallback,Busy,NoDevice}`.
- Model session pool stats (CONTEXT.md "Model Session Pool" → `ModelRuntimeRegistry`, src/operators/runtime/model_runtime.h:541): `poolStats()` → `PoolStats{cachedSessions, maxSessions, totalLoads, cacheHits, cacheMisses, evictions, coalescedWaits}` (h:596–606); plus `maxCachedSessions()`, `cachedSessionCount()`, `idleEvictionMs()`, `totalSessionsLoaded()`. Qt-free singleton.
- GPU inventory: `src/operators/runtime/nvml_inventory.h` — `NvidiaInventory::probe()` → `{available, unavailableReason, devices[]{index,name,totalVramMb,freeVramMb,computeMajor,computeMinor}}`.
- `agent.run.metrics`: to locate in Phase 3 (agent/workflow metrics emitter); if absent → panel section shows 不可用 per Autonomy default #2.

## 4. Work package D — COG / remote / STAC

- COG: `src/geospatial/cog/cog_validator.h` — `struct CogValidationReport{bool isCog; std::string path; Json::Value checks; Json::Value toJson();}`; free function `CogValidationReport validateCog(const std::string &path)`; structural checks: tiled layout, power-of-two blocks, overviews, compression + predictor, nodata survivability. Sibling `cog_presets.{h,cpp}`. → range validation entry = NEW additive API reading header bytes over HTTP (ADR 0139: CPL VSI is the only network stack; never stream URLs ourselves — use `/vsicurl/` open of remote path so GDAL range-reads, or `httpFetch` with explicit ranges).
- Remote: `remote/range_cache.h` — `RemoteRangeCache::{install,uninstall,installed,telemetryJson,currentConfig,diskCacheStatsJson,cachedPath,isCachePath,invalidateResource,cancelFetches,resumeFetches,clearEntries}`; `RangeCacheConfig` (19 counters in `RangeCacheTelemetry`); `kRangeCachePrefix="/vsirangecache/"`. `remote/http_fetch.h` — `httpFetch/httpFetchStatus/httpFetchJson(url, HttpFetchOptions{timeoutSeconds 15, connectTimeoutSeconds 5, maxRetries 1, maxResponseBytes, headers, range, ...})` → `HttpFetchResult{httpStatus, reachedServer, headers, body, truncated, sizeGuardHit, displayUrl}`; **synchronous; UI-thread callers MUST invoke from a worker thread** (h:20–22). `remote/probe_remote.*` — bounded HEAD/ranged GET → `RemoteReachability` typed {reachable?/size/accepts ranges?}.
- Domain STAC client: `src/geospatial/stac/stac_client.h` (358 lines, `sicnu::geo`) — `StacClient::search(query)/nextPage/requestPageDetached(request, PageCallback)/drainDetachedRequests/fetchItemsConcurrent(hrefs, maxConcurrency=0)/selectCogVsicurlHref(feature)/validateAssetHref/displayAssetHref/resolveAssetHref`; `StacItem::parse/parseText/parseFromFile` (stac_mapper.h); `StacAsset{href,title,mediaType,roles}`; options `{maxConcurrency=1, timeouts, blockPrivateNetworks, cache}`.
- Qt adapter: `src/app/stac_client.{h,cpp}` (global-ns QObject) — GUI-thread object; domain fetch via `requestPageDetached` + generation-stamp late-drop; signals `searchCompleted(QVariantList features, QString error, QUrl nextPage)/searchDropped/searchNextUnavailable`; statics `buildSearchUrl/validateUrlPolicy/validateAssetHref/selectCogHref`.
- Dialog: `src/app/dialogs/stac_browser_dialog.{h,cpp}` (53/254 lines) — `QTableWidget *m_resultsTable` fed from `QList<QVariantMap> m_featureData`; slots searchCatalog/onSearchCompleted/loadSelectedAsset; pagination append via populateResults(features, append).
- Existing tests: tests/test_stac_client.cpp, test_io_stac_client.cpp, test_io_stac.cpp, test_r27_t04_stac_pagination.cpp.
- ADR 0139 proof harness: `tests/support/http_range_server.*` (to verify existence in Phase 4) — local loopback range-request server with byte accounting.

## 5. Work package E — algorithm meta

- Store: `src/processing/framework/algorithm_meta_store.{h,cpp}` — `AlgorithmMetaEntry{id, task, input, output, gpu, gpuDeclared, accuracy(-1=unreported), notes, tags}`; `toJson()`; parsing (cpp:56–98): loads ONLY top-level `*.json` in dir (non-recursive — `capability/` NOT loaded by loadDefaults), requires object + non-empty `id` (else silently skipped), optional task/input/output/gpu/accuracy/notes/tags; **unknown keys ignored** (an `"authoring"` key is inert to the store — GOAL requires it on handcrafted_required algorithms); no other validation. `idToFileName`: `:` and `_` → `-` (rs:spectral_index → rs-spectral-index.json). `resolveAgainstDescriptor` arbitrates drift (descriptor wins task/gpu/accuracy/notes; tags union).
- Denominator: `data/processing/toolbox_manifest.json` (READ-ONLY) = `{"version":1,"categories":{<name>:{target_pct,required[]}}, "handcrafted_required"[]}`; categories gdal_raster_basic(9)+gdal_raster_analysis(10)+gdal_vector(3)+otb_rs(10)+otb_preprocess(10) = 42 required; handcrafted_required 18; **50 unique ids** in `gdal_tools:*|otb_tools:*|qgis_algorithms:*` namespaces.
- **Coverage gap: 0 of the 50 manifest ids have a sidecar** (existing sidecars are `rs:*`, `gdal:*`, `python:*` namespaces — different id space; legacy `gdal-polygonize.json` carries `gdal:polygonize` ≠ `gdal_tools:gdal_polygonize`). Full missing list = 50 files (names in audit §E; e.g. gdal-tools-gdal-calc.json … otb-tools-otb-svm-classification.json, qgis-algorithms-raster-statistics.json, qgis-algorithms-rs-atmospheric-correction.json, qgis-algorithms-rs-band-math.json, qgis-algorithms-rs-spectral-index.json).
- Existing gates: tests/test_algorithm_meta_drift.cpp (sidecars agree with registry descriptors — must read before adding new sidecars), tests/test_toolbox_coverage.cpp (manifest `handcrafted_required` → QgsProcessing registration, not sidecars).
- pi/knowledge/capability-index.md exists (index regen in scope); `docs/processing/` has NO algorithm-meta doc (format documented in data/processing/algorithm_meta/README.md).

## 6. Tests / i18n / pi infra

- Registration helpers in tests/CMakeLists.txt: `sicnu_discover_tests(NAME)`, `sicnu_add_test(NAME)` (heavy: links task_center/agent/operators/...), `sicnu_add_io_test(NAME)` (light: Catch2 + `Sicnu::Geospatial` — right size for doctor/cog/range tests), `sicnu_add_sdk_test`, `sicnu_add_study_test`, `sicnu_add_dialog_test` (offscreen UI dialog tests, ~line 252). Default label FAST.
- None of the GOAL test families exist yet: test_data_doctor*, test_mcp_prompts, test_runtime_observability*, test_stac_cog_validation, test_algorithm_meta_coverage — all new.
- Theme parity: ctest target `test_theme_selector_parity` (4 Catch2 cases: selector parity, C++ tokens mirror QSS, contrast, UI scale).
- Translation freshness gate: `test_r16_E_i18n_translation_freshness` runs `scripts/check_translation_freshness.py` — fails on new untranslated/unfinished messages → every new tr() string must land in resources/translations/sicnu_zh_CN.ts (lupdate via `sicnu_i18n_update` target).
- pi/: `exp-rs-spatial.ts` (980 lines) registers bridged tools from `listAllTools(bridge, {includeSchemas:true})` via `pi.registerTool({name: piName, label, description slice(0,8000), parameters: schema, promptGuidelines(only on first tool), execute})`; dispatch-gate retry loop (R30-T05); `exprs_status` tool; entry at line 297; startup 942–979. `mcp_bridge.ts` is READ-ONLY for this track. pi/test/ has 18 *.test.mjs + fake_mcp_server.mjs helper; none cover prompts.
- MCP test harness: tests/surface_mcp_host_main.cpp exists (to inspect in Phase 2 for prompts test scaffolding).
