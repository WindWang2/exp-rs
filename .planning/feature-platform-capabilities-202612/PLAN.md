# PLAN — feature-platform-capabilities-202612

Order: A → B → C → D → E → 6 → 7 → 8 → 9. Each phase: TDD (offscreen/fixture test first), implement, targeted ctest, commit, fetch+rebase (runbook step 4).

## Phase 1 — WP A Data Doctor
1. `src/geospatial/doctor/` ADD `data_doctor_batch.{h,cpp}`: Qt-free `runBatch(paths, BatchOptions{perFileDeadlineSeconds≤30, includeStatistics=false, includeRemoteProbe=false}, cancelPredicate) → std::vector<DoctorReport> + per-path status`; deadline checked between phases via an additive optional predicate threaded through data_doctor core (default arg — zero change for existing callers).
2. Tests first: `tests/test_data_doctor_batch.cpp` via `sicnu_add_io_test` (fixtures: temp GeoTIFF good/bad/unreadable/missing, cancellation mid-batch, deadline expiry, report JSON shape doctor_version 2).
3. `src/app/dialogs/data_doctor_dialog.{h,cpp}`: `DataDoctorDialog` (objectName `DataDoctorDock` when docked) — input list (files/dataset paths) → run on `RsScanPool` (the sanctioned UI-scan pool) with marshal_ui completion → findings table (check/severity/message, token colors) → remediation pane; 修复动作 → Task Center submission (rs:/gdal: operator if advice maps to one, else disabled with reason). 30 s cap surfaced; cancel button.
4. Dock registration `DataDoctorDock` in main_window_docks.cpp + 窗口 menu toggle (main_window_misc.cpp) + src/app/CMakeLists.txt.
5. `tests/test_data_doctor_dialog.cpp` (offscreen dialog test; add to test_ui_task_center_contract.cpp dialog scan list if that list enumerates files).
6. i18n: all tr() strings → sicnu_zh_CN.ts.

## Phase 2 — WP B MCP prompts
1. Tests first: `tests/agent/test_mcp_prompts.cpp` (register in tests/agent/CMakeLists.txt if separate; else tests/CMakeLists.txt): prompts/list pagination (cursor, limit ≤100 clamp, totals), prompts/get known id renders {name, description, messages[role=prompt user, content.text]}, unknown name → JSON-RPC error -32602, oversize render rejected (64 KiB cap), rendered text contains no local filesystem paths/credentials (redaction), recipe slots → arguments schema.
2. `recipe_catalog.{h,cpp}` ADD read-only projection API: `Json::Value promptSummaries(offset, limit)` / `Json::Value promptDocument(id, HarnessError&)` mapping recipe→MCP prompt {name: "recipe/<id>", title, description, arguments[] {name, description, required}} — NO harness re-initialization (reads the existing singleton; absent catalog → empty list, not error).
3. `mcp_server.h` declare `handlePromptsList`, `handlePromptsGet`; `mcp_server.cpp` replace prompts/list stub body (805–810) and add prompts/get branch; advertise `prompts` capability in initialize result (one line — DECISIONS D-005).
4. `pi/exp-rs-spatial.ts` prompts mapping section: `exprs_list_prompts` / `exprs_get_prompt` bridged tools (read-only, follow existing registerBridgedTools patterns; description + parameters; execute → bridge request).
5. `pi/test/prompts_bridge.test.mjs` (node --test; reuse fake_mcp_server.mjs patterns): mapping names, argument passthrough, error propagation.
6. `docs/agent/mcp-prompts.md`.

## Phase 3 — WP C Runtime observability panel
1. `src/runtime/observability/` ADD read-only armed-fault snapshot: `fault_registry.h/cpp` +`std::vector<FaultAction> armedFaults()` (mutex-guarded copy; no mutation).
2. Tests first: `tests/test_runtime_observability_dialog.cpp` (offscreen): four sections render, poll stops when hidden, no write calls (source-scan assertion in test), fault snapshot round-trips arm→snapshot→disarm.
3. Locate `agent.run.metrics` emitter (Phase 3 step: rg in src/agent + src/jobs); if absent → section shows 不可用：<原因> (Autonomy default #2).
4. `src/app/dialogs/runtime_observability_dialog.{h,cpp}`: `RuntimeObservabilityDialog`, objectName `RuntimeObservabilityDock`; sections GPU (NvidiaInventory probe + poolStats), 会话池 (ModelRuntimeRegistry poolStats/max/idleEviction), agent.run.metrics (ExecutionTelemetry counters + recent events; disabled-state honest when SICNU_TELEMETRY off), 故障登记 (armed faults snapshot + armedFaultCount). Poll 1000 ms via QTimer, stop on hide(QHideEvent)/destroy; reads only — no clear/remove/delete/reset on kernels.
5. Dock registration + CMake + i18n.

## Phase 4 — WP D STAC COG validation
1. Verify tests/support/http_range_server.* (ADR 0139 harness).
2. `src/geospatial/cog/` ADD range validation entry: `validateCogRemote(url, CogRemoteOptions{timeout≤20s, maxHeaderBytes, fetch probe via RemoteReachability}) → CogValidationReport + reachability state` — implemented over GDAL `/vsicurl/` open (ADR 0139: no second network stack) + httpFetch/probe bounds; failure taxonomy: pass/fail(reason)/checking(UI state)/not-applicable(non-COG media)/unreachable.
3. Tests first: `tests/test_stac_cog_validation.cpp` (sicnu_add_io_test + local http_range_server fixture): four badge states asserted, concurrency ≤4, cancel, per-asset timeout.
4. `src/app/stac_client.{h,cpp}` + `dialogs/stac_browser_dialog.*`: badge column (per-asset state machine, generation-stamped, bounded QThreadPool-free worker via RsScanPool or detached domain fetch ≤4 concurrent), 预览 button (existing loadSelectedAsset path; disabled + reason when unreachable/fail).
5. CMake + i18n.

## Phase 5 — WP E sidecar coverage
1. Read tests/test_algorithm_meta_drift.cpp matching rules first; scripts read toolbox_manifest.json.
2. `scripts/algorithm_meta/coverage.py` (stdlib only): denominator = toolbox_manifest ids (+ optional --include-registry rs:* set from capability dir? NO — GOAL fixes denominator to manifest); missing = manifest ids without sidecar by `idToFileName` canonical match (id field OR filename); `--json` → {"total": N, "present": [], "missing": [...]}.
3. `scripts/algorithm_meta/validate.py`: schema checks per store parsing rules (id required non-empty, task/input/output strings, gpu bool, accuracy [0,1] or absent, tags strings, authoring=="handcrafted" REQUIRED for handcrafted_required ids with --require-handcrafted, coverage:"partial" flag honored); exit 0/1.
4. Author 50 sidecars in batches ≤12 (Autonomy default #4): fields from each algorithm's registration/descriptor in-repo (gdal_tools/otb_tools/qgis_algorithms provider sources); 参数定义找不到 → `"coverage": "partial"` single-listed; handcrafted_required ∩ manifest → `"authoring": "handcrafted"`.
5. `tests/processing/test_algorithm_meta_coverage.cpp` (gates: every manifest id has sidecar; validate rules hold; drift test still green).
6. `pi/knowledge/capability-index.md` regen + `docs/processing/algorithm-meta.md`.

## Phase 6 — cross-cutting
- Full targeted test families; docs/ui-architecture.md sections for the two docks + STAC badge; CHANGELOG entry; translation freshness + theme parity runs; existence assertions (goal-template).

## Phase 7 — review (subagents #2 adversarial, #3 standards; inline fallback per envelope)
## Phase 8 — fixes from REVIEW_LOG.md
## Phase 9 — rebase, docs sync, PR_BODY.md, push, gh pr create (no merge).
