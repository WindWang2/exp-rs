# PLAN — outputs-phase4-publish-convert-202612

Execution order per GOAL: work packages A→B→C→D→E, then cross-review (3 read-only
subagents), fixes, rebase + PR. One commit per phase. Every work package is TDD-first
(test authored before the production change, per `.agents/skills/tdd/SKILL.md`).

## Phase 1 — WP A 归档产物可读

Core seam: the archive ledger overlay already projects `state=Archived` + cold path onto
records (`applyArchiveOverlay`). WP A wires that projection into the three surfaces and
adds verification against the cold manifest.

1. `output_retention.cpp` (cold-dir query interface only, per GOAL write scope): add
   `findArchiveEntry(ledger, assetId)` + `verifyColdCopy(coldDir, entry)` — loads the
   cold `sicnu.output-manifest/1`, checks the entry's file exists under coldDir with
   matching size+sha256 (reuse `verifyExportedTree` machinery / `sha256HexFile`).
   Qt-free.
2. `asset:list_outputs` (governance_tools.cpp): load
   `<project>.output-archive.json`… — wait, the tool layer has no project path. The
   ledger location comes from the workspace: check how the CLI gets `projectPath`
   (it is the CLI argument). For the TOOL/Dock/MCP side the ledger path must come from
   the same source the archive action used. Phase-3 `outputs archive` is CLI-only; the
   ledger sidecar lives next to the .qgz. Dock/MCP surfaces know the project via
   QgsProject::fileName() — wire the ledger path through `AgentServices`/caller in
   mcp_server's collector wrapper (mcp_server.cpp is read-only! → the wrapper that
   applies the overlay must live in mcp_resources.cpp / governance_tools.cpp and take
   the ledger path as a parameter from the caller that knows it). Resolve in Phase 1:
   the caller-side record collection in mcp_server.cpp:1952 calls
   `spatial_tools::collectOutputRecords`; adding an overlay parameter to a NEW function
   in spatial_tools (governance_tools.cpp, writable) keeps mcp_server.cpp untouched —
   but then mcp_server.cpp would need to CALL the new function → that's an edit to a
   read-only file. Resolution: extend `collectOutputRecords` itself? It is in
   governance_tools.cpp (writable) but has no ledger path. DECISION (D-1-1): the
   ledger overlay joins inside `readOutputResource` / `readOutputResourceWithLedger`
   and `asset:list_outputs`/`asset:export` by taking an optional ledger path resolved
   from the workspace state (WorkspaceService knows the project path — verify in
   Phase 1; fallback: workspace_state.h). mcp_server.cpp:2011 passes only records —
   so `readOutputResource` must resolve the ledger itself from `AgentServices`
   workspace (single line via a new helper IN mcp_resources.cpp; mcp_server.cpp stays
   byte-identical).
3. `resources/read` (mcp_resources.cpp): after record lookup, when
   `record.state == Archived` (overlay-projected) read from `record.path` (= cold
   path) + verify sha256/size against the cold manifest → attach `"archived": true` +
   `"verified"` fields to the read result envelope; missing cold copy → `-32001
   resource missing` (GOAL autonomy default 2). Non-archived records keep the exact
   current behavior byte-for-byte.
4. `asset:export`: overlay-projected archived records export from their cold path
   (existing exportOutputsToDirectory already copies `record.path`; add per-entry
   verification against the ledger/cold manifest and mark entries
   `status:"archived-verified"` / `status:"archived-missing"` in the manifest notes).
5. `asset:list_outputs` output gains `"archived"`-state fidelity: state=archived after
   overlay; ledger-missing cold copy → state stays `archived` + `archivedMissing:true`
   (wire `archived-missing` in the state field per GOAL autonomy default 2).
6. Tests `tests/test_output_archived_read.cpp` (Catch2): ledger+overlay listing,
   cold-copy read + verification, missing-cold-copy `resource missing`,
   non-archived behavior unchanged, symlink-in-cold-dir refusal.

## Phase 2 — WP B 导出即转换

1. `output_export.h/.cpp`: add `ExportFormat {Native, Cog, Pngw, Kmz}` +
   `ExportOptions::format`; per-entry conversion AFTER the source copy into staging
   (convert the staged copy, publish the converted file under the same fileName with
   the format's extension: `.tif` COG / `.png`+`.pgw` / `.kmz`), manifest entries gain
   `derivedFrom` (source assetId) + `format` (`cog|pngw|kmz|native`) additively.
   Conversion via `sicnu::geo::makeCog` / `translateRaster` (KMLSUPEROVERLAY for kmz,
   PNG driver + hand-written 6-line world file for pngw; world file + kmz refuse with
   typed per-entry failure when the source has no CRS — GOAL autonomy default 2).
   Failed conversion → entry `status:"failed"` + reason, run continues → Partial
   (existing Partial semantics). Budgets unchanged (≤120 s/file, ≤2 GiB enforced by
   existing pre-flight + ConvertProgress cancel).
2. `src/processing/CMakeLists.txt`: + `Sicnu::Geospatial` PRIVATE link (D-2-2).
3. CLI `outputs_commands.cpp`: `--format=native|cog|pngw|kmz` (default native;
   invalid value → E-6 usage), report carries format + per-entry conversion status.
4. Dock export dialog (results panel export path): format combo, disabled (greyed)
   options when the linked GDAL lacks the driver (runtime GDALGetDriverByName probe).
5. Tests `tests/test_output_export_convert.cpp`: one per format (fixture raster →
   COG validated by `validateCog`, PNG+world-file numerically checked against the
   geotransform, KMZ via KMLSUPEROVERLAY), conversion-failure partial success, no-CRS
   degradation, manifest derivedFrom/format fields.

## Phase 3 — WP C STAC Item 发布

1. New `src/geospatial/stac/publish/stac_item_writer.{h,cpp}` (Qt-free, jsoncpp):
   input = per-asset record path + display name + metadata (`RasterMetadata` via
   `RasterReader::open`, read-only) + publish options (dest dir, run id, datetime
   fallback policy); output = one STAC 1.0.0 Item JSON per raster/vector asset +
   `catalog.json` (static catalog) + `sicnu.stac-publish/1` manifest (item paths,
   asset list, COG validation results, generatedAtMs). hrefs RELATIVE to the publish
   dir (GOAL autonomy default 1); bbox from RasterMetadata extent; datetime from
   acquisitionTime (fallback: completedAtMs → ISO-8601, recorded as derived);
   COG assets carry `validateCog` results in asset properties; filename-derived hrefs
   are sanitized (no `..`/separators — adversarial-review guard).
   Cap: ≤ 500 items (GOAL autonomy default 4).
2. CLI `outputs publish <project> --execution=<id> --dest=<dir>`: collection through
   the same seam as export; usage errors E-6 (missing --dest → ADR 0211 usage code);
   overlap refusal identical to export (dest outside asset root).
3. ADR `docs/adr/0214-output-publish-and-convert.md`; `docs/agent/output-stac-publish.md`.
4. Tests `tests/test_stac_publish.cpp` (Item required fields: stac_version, id, type
   Feature, geometry, bbox, properties.datetime, assets with relative hrefs; COG
   validation results present; href injection refusal; 500 cap) +
   `tests/cli_outputs_publish.py` e2e (usage, publish, manifest inspection).

## Phase 4 — WP D 血缘图视图

1. New `src/agent/widgets/lineage_graph_widget.{h,cpp}`: Qt Widgets; model = a
   value-vector graph built from `lineageUpstream/lineageDownstream` + asset rows +
   provenance run grouping; four node kinds (input / run / output / downstream-run);
   render with QPainter on a layered DAG layout (topological layers by depth);
   node cap 2,000 — same-run outputs fold beyond it with a visible "+N more" node +
   hint (GOAL autonomy default 4); click → signal `nodeActivated(kind, executionId,
   assetId)`; dock maps it to the existing run/output navigation (results panel
   refresh / selection) — no new top-level windows.
2. Mount as third-party tab in `agent_copilot_dock_widget.{h,cpp}`: objectName
   `LineageTab`, tr("Lineage") label, fed from `AgentServices` (workspace + data
   manager), refreshed on the same lifecycle signals the results panel uses.
3. `src/agent/CMakeLists.txt`: add the widget sources.
4. Tests `tests/test_lineage_graph.cpp` (offscreen): model construction (four node
   kinds), folding beyond the cap, click activation mapping, big-graph layout
   timing budget (2,000 nodes bounded).

## Phase 5 — WP E 收尾

1. Knowledge-page budget: re-run `node --test
   pi/test/scientific_workflow_compiler_11.test.mjs` → on current master it PASSES
   (5/5) — record that the phase-3 excess was fixed upstream; touch the page/test
   only if the re-run regresses.
2. Docs: `docs/agent/mcp-resources.md` (archived-read semantics),
   `docs/cli/outputs.md` (--format, publish), `docs/ui-architecture.md` (LineageTab).
3. CHANGELOG entry; translations `resources/translations/*.ts` via lupdate +
   `check_translation_freshness.py`.

## Phase 6 — 交叉复核（3 只读子代理，逐字按 GOAL 分工）

## Phase 7 — 复核发现修复（P0/P1 must be 0; P2/P3 fixed or justified）

## Phase 8 — Rebase + docs 同步 + PR（runbook 3-8）
