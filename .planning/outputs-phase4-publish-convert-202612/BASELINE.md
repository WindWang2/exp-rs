# BASELINE — outputs-phase4-publish-convert-202612

Captured: 2026-12-21 (Phase 0). All facts below verified on the worktree at
`origin/master = 07758c42c74ca69b086eec7239b284142fd71fe4`.

## 0. Branch / PR state

- `git fetch origin --prune` → exit 0. `origin/master` = `07758c42c` — identical to the
  GOAL's captured baseline.
- `git log --oneline 07758c42c..origin/master` → **empty** (no commits since capture).
- `gh auth status` → logged in as `WindWang2` (keyring, Linux host — no APPDATA workaround needed).
- `gh pr list --state open --limit 50` → `[]` — **0 open PRs**, matches the GOAL baseline.
  No file-level overlap to exclude from the write scope.

## 1. review/ findings (GOAL step 4)

`review/swarm-full-2026-11-10/FINAL_REPORT.md` **does not exist on this host**: checked
`main/review/` (contains COVERAGE_LEDGER.csv, DEDUPE.md, DEEP_REVIEW_R2.md, findings/,
issues/, r6/…), all worktrees, and `find /home/kevin -name FINAL_REPORT.md` (only
unrelated `zcode-r20-04` hits). Status: **UNDETERMINED for the verbatim text**; the GOAL
itself carries the operative lessons and they are applied as design constraints:

- §3.1 #6 (async paths must not capture raw pointers) → every new async seam
  (`LineageGraphWidget` build, export-convert progress) owns its data by value /
  shared_ptr; no `this`-pointer captures that can outlive the emitter.
- §3.4 #43 (upstream STAC parser defect — do not re-compensate at this layer) → this
  track only WRITES STAC Items (`StacItemWriter`); it adds no parser-side workaround.
- §3.5 #50/#51 content unavailable (file absent) — treated as not-executed reads and
  covered by review subagent #2/#3 in Phase 6 instead.

## 2. ADRs read

- `docs/adr/0130-scientific-algorithms-foundation-4.md` (STAC canonical client at
  `src/geospatial/stac/`; the Qt browser dialog `src/app/stac_client.*` is the adapter).
- `docs/adr/0139-remote-io-cache.md` (range cache; not exercised by this track — publish
  is local-only).
- ADR numbering: `ls docs/adr` top = `0212-result-lattice-shared-algebra.md`. The GOAL
  names `docs/adr/0214-output-publish-and-convert.md` → **no collision at 0214**; 0213 is
  intentionally left as the gap for the parallel phase-04 track. Use 0214 (recorded in
  DECISIONS.md D-0-2).

## 3. Phase-3 assets (`.planning/outputs-management-phase3-202612/`, in the phase-3 worktree)

OUT_OF_SCOPE (four items, from PR_BODY.md): ① export encryption, ② multi-session/network
transport landing, ③ `scientific_workflow_compiler_11.test.mjs` knowledge-page budget
excess, ④ MCP `resources/read` on archived assets answering RESOURCE_MISSING.
→ ③ and ④ are THIS track's WP E and WP A respectively.

Key decisions carried forward: D-0-4 (archived state visible via ledger overlay — the
shared collector cannot know the ledger), D-3-2 (ledger lives NEXT TO THE PROJECT:
`<projectPath>.output-archive.json`), D-3-4 (archive core stays Qt-free:
std::filesystem + jsoncpp), D-3-5 (cold manifest reuses `sicnu.output-manifest/1`
vocabulary so `outputs verify <cold>` works unchanged).

Justified P2/P3s relevant here: malformed ledger → display-only fail-open documented
(keep that contract when WP A reads the ledger); sensitive-path display acceptable
trust boundary (reuse for lineage node labels).

## 4. MCP spec definitions (2025-06-18, modelcontextprotocol.io) — GOAL step 4 paste

- `resources/read` request: `{method: "resources/read", params: {uri}}`; response
  `result.contents[]` elements: `{uri, mimeType?, text | blob}` (binary = base64 `blob`).
- `resources/subscribe` request: `{params: {uri}}`; server then sends
  `notifications/resources/updated` with `params: {uri}`.
- `notifications/resources/list_changed`: **no params**.
- Spec error handling: "Resource not found: -32002". **The repo deliberately uses
  -32001** (mcp_resources.h: "-32001, implementation-defined MCP server-error range"),
  the server-errors band is -32000..-32099 so this is a documented in-range deviation;
  phases 1–3 tests pin `-32001`. **This track keeps -32001** (surgical-changes rule;
  changing the wire code would break `test_mcp_resources` for zero spec gain — the spec
  says SHOULD for -32002).

## 5. Interface inventory (GOAL step 6)

### 5.1 Archive ledger — `src/processing/framework/output_retention.h`

- Schema `sicnu.output-archive/1` (`kOutputArchiveSchema`); document = `{schema, coldDir,
  entries[]}`; entry = `{assetId, executionId, originalPath, coldRelativePath,
  archivedAtMs, manifestSha256, kind, sizeBytes}`. `coldRelativePath` is NEVER absolute
  (restore refuses traversal).
- `loadArchiveLedger(path, out)` — missing file = empty ledger + true; malformed/foreign
  schema = false (fail closed). `saveArchiveLedger` = atomic temp+rename.
- `applyArchiveOverlay(records, ledger)` — an asset present in the ledger whose original
  file is gone projects `state=Archived` **with the cold path in `record.path`**. This is
  the sanctioned join point: the shared collector (`collectOutputRecords`) cannot know
  the ledger; the CLI (`outputs list`, outputs_commands.cpp:321-333) already applies it.
- Budgets: `kMaxArchiveFiles` 500, `kMaxArchiveTotalBytes` 2 GiB.
- Cold-dir location: the LEDGER carries `coldDir`; the ledger path convention is
  `<projectPath>.output-archive.json` (sidecar next to the project — D-3-2).

### 5.2 Catalog — `src/processing/framework/output_catalog.h`

- `OutputState {Temp, Committed, Archived, Orphaned}` + `outputStateFromString/ToString`
  (wire: `temp|committed|archived|orphaned`) — the `archived` state already exists.
- `OutputRecord{executionId, assetId, path, displayName, kind, format, state, sizeBytes,
  mtimeMs, completedAtMs, lineageReferenced}`; query/find/queryByExecution;
  `kMaxPageSize` 200; reverse index `sicnu.output-index/1`.

### 5.3 Export — `src/processing/framework/output_export.{h,cpp}`

- `exportOutputsToDirectory(records, destDir, options)` → staging dir + atomic rename;
  manifest `sicnu.output-manifest/1` (`Manifest{schema, destination, entries[], summary}`);
  budgets 2 GiB / 500 files; per-entry `status: ok|missing`; split volumes
  (`sicnu.output-split-manifest/1`) + resume (phase-2 WP C).
- **Manifest extension point for WP B**: `ManifestEntry` fields are a fixed set; the
  JSON document writer lives in output_export.cpp — adding optional `derivedFrom` +
  `format` fields on entries extends the schema additively (parseManifestJson keeps
  accepting the old shape). Qt-free: std::filesystem only today.
- Hashing helpers: `sha256HexBytes` / `sha256HexFile` (64 KiB streaming).
- Overlap guard against the governed tree lives BOTH in the tool layer (pathsOverlap via
  `workspace_containment`) and inside exportOutputsToDirectory (weakly-canonical form).

### 5.4 MCP resources — `src/agent/mcp_resources.{h,cpp}`, read-only caller `mcp_server.cpp`

- URI scheme `exp-rs://outputs/{executionId}/{assetId}` + `exp-rs://outputs/recent`;
  blob cap 8 MiB (larger → manifest + chunked-read guidance); listing cap 100/page.
- `readOutputResource(records, uri)`: record lookup via OutputCatalog; refusal when the
  path is not a non-symlink regular file (`symlink_status`, never follows links; double
  re-check before blob read and before streamed hash — R2-06 TOCTOU guards). Missing →
  `-32001` "resource missing: …". This is the point WP A extends: an archived record
  (overlay-projected, path = cold copy) must read **with verification**, and a missing
  cold copy must answer `resource missing`.
- `mcp_server.cpp` line 1952 `outputRecordsForResources()` collects via
  `spatial_tools::collectOutputRecords` (NO overlay applied today → archived assets
  answer RESOURCE_MISSING: the phase-3 documented gap).
- Notifications: `OutputResourceEvent.kind` already includes `"archived"` ("no production
  trigger yet — D-P1-2"); projector payloads: updated = `{uri, kind, executionId,
  assetId}` (spec-minimum `{uri}` + extensions), list_changed coalesced 250 ms.
- mcp_server.cpp protocol dispatch stays UNTOUCHED (read-only per GOAL).

### 5.5 Agent tools — `src/agent/spatial_tools/governance_tools.cpp`

- `asset:list_outputs`: collects records (10,000-row cap, orphan detection at collection:
  missing file → Orphaned; `TaskTemporary` persistence → Temp else Committed), then
  OutputCatalog query; emits per-record `{executionId, assetId, path, displayName, kind,
  format, state, sizeBytes, completedAtMs}`. **No ledger overlay applied** → an archived
  asset currently shows state `orphaned` (file gone) — WP A fixes this by applying the
  overlay + `archived-missing` marking, and adds the state field to the OUTPUT schema
  (`agent_tool.cpp` output schema gets the status field).
- `asset:export`: selection by assetIds/executionId; governed-tree overlap refusal
  (pathsOverlap → weaklyCanonicalPath/canonicalPathWithin from workspace_containment);
  `exportOutputsToDirectory`; optional zip (QgsZipUtils, atomic publish) + verify.
  WP A: archived sources (overlay-projected records whose `path` = cold copy) export
  from the cold dir with sha256 verification; WP B adds `format`.
- `asset:discard` — refusal on lineage-referenced (read-only reference for us).
- `lineage:upstream/downstream` (LineageToolBase) → `WorkspaceService::lineageUpstream/
  lineageDownstream(assetId, maxDepth 1..64, default 25)` → `QVector<QVariantMap>
  {assetId, depth}` — recursive CTE over `lineage_edges(input_asset_id,
  output_asset_id)` in `GovernanceStore` (governance_store.cpp:2690+), cycle-safe,
  root never re-enters. This is the WP D edge source.
- `collectOutputRecords(dataManager, workspace, *truncatedOut)` — shared collector
  (governance mirror `allAssets` + DataManager provenance `taskReference` → ExecutionId
  wire `task-<taskId>`); `applyLineageReferences` sets `lineageReferenced` via
  `lineageDownstream(assetId, 1)`.

### 5.6 STAC — `src/geospatial/stac/` (canonical client, ADR 0130; Qt-free)

- `stac_mapper.h`: `StacItem{stacVersion ("1.0.0" typical), datetime (ISO-8601),
  datetimeUtc, bbox (4 or 6 doubles), geometry, properties, assets}`; `StacAsset{href,
  title, description, type, roles…}`; mapper PARSES (throwing GeoError on invalid) and
  has a write direction (`stac_mapper.cpp:246` writes `stac_version` defaulting
  "1.0.0") — **repo STAC version = 1.0.0**, WP C uses it.
- GOAL-mandated grep `stac.*(publish|writeItem|createItem)|writeStacItem|StacItemWriter`
  on origin/master → 2 files: `src/core/stac/qgsstacdataitems.cpp` (QGIS data-item GUI
  provider — browser refresh, no publish writer) and
  `src/operators/runtime/model_ensemble.cpp` (unrelated identifier match). **No overlap
  with this track's writer.**
- WP C adds `src/geospatial/stac/publish/stac_item_writer.{h,cpp}` (new subdirectory,
  Qt-free; reuses StacItem/StacAsset value models read-only).

### 5.7 COG — `src/geospatial/cog/` + `src/geospatial/convert/`

- `cog_validator.h`: `validateCog(path)` → `CogValidationReport{isCog, path, checks[]
  {check, verdict, detail}}` with `toJson()` — the "COG 校验结果入资产属性" source.
- `cog_presets.h`: `CogPreset` → `cogPresetOptions(preset, expectedDtypeName)` creation
  options; BIGTIFF=IF_SAFER policy; presets are the ONLY sanctioned COG production path.
- `convert/raster_convert.h` — **the existing kernel the GOAL names**: `translateRaster`
  (GDALTranslate semantics, outputFormat + creation options, staged+validated+atomic
  publish), `warpRaster`, `buildOverviews`, `makeCog(input, target, CogPreset)` /
  `makeCogWithOptions` (staged + COG-validated + atomically published), `vectorConvert`.
  ConvertProgress{report, cancelFlag} — cooperative cancel. WP B calls these READ-ONLY
  (no edits inside geospatial/convert).

### 5.8 Metadata sources for STAC / world files — read-only

- `metadata/canonical_metadata.h` `RasterMetadata`: `minX/minY/maxX/maxY` (bbox),
  `geotransform[6]`, `crs`, `acquisitionTime` (ISO-8601 when declared), `gsd`,
  `cloudCover`, `sensor`, `platform`, `driver`, band structure; `RasterReader::open(path)`
  captures it in one read-only open ("inspectRaster fills it without scanning pixels").
  The adapters/products never invent CRS or acquisition times (products/product_adapters.h).
- `src/geospatial/products/**` (product_adapters/cn_product_metadata/sensor_profile):
  read-only `ProductMetadata{acquisitionTime, …}` fallback for acquisition datetime.

### 5.9 GDAL drivers (host truth — `gdalinfo --formats`, GDAL 3.13.4 "Iowa City")

- `GTiff -raster- (rw+uvs)`, `COG -raster- (w+v)`, `PNG -raster- (rwv)`,
  `JPEG -raster- (rwv)`, `KMLSUPEROVERLAY -raster- (rwv) (*.kml, *.kmz)`.
- **LIBKML absent**; plain vector KML driver not offered by this build — KMZ production
  goes through the RASTER KMLSUPEROVERLAY driver (raster overlay, exactly the GOAL's
  "KMZ（栅格叠加）"). PNG world-file sidecars are written by hand from the geotransform
  (6-line `.pgw`), no driver needed. Driver availability is also probed at RUNTIME
  (GDALGetDriverByName) so the UI/CLI grey-out (autonomy default 2) follows the LINKED
  GDAL, not just this host's CLI build.
- Repo linkage: `Sicnu::Geospatial` (static `sicnu_geospatial`) PUBLIC-links
  `GDAL::GDAL` (+ libcurl); `sicnu_processing` PUBLIC-links `GDAL::GDAL` already but NOT
  `Sicnu::Geospatial` — WP B adds one PRIVATE link line (DECISIONS D-2-1). Precedent:
  `sicnu_temporal_timeline` links `Sicnu::Geospatial` the same way.
- GDAL registration: GDAL 3.x registers all built-in drivers at
  `GDALAllRegister`-equivalent init inside the library; repo code fetches drivers with
  `GDALGetDriverByName` (see raster_convert.cpp, raster_writer.cpp) — no plugin dirs.

### 5.10 CLI — `src/cli/outputs_commands.{h,cpp}`

- Dispatch inside `commandOutputs(sub, args, io)`: `verify|list|export|purge|archive|
  restore`. `cli_commands.cpp` untouched in phases 1–3 (GOAL gate 2 requires zero diff).
- Project loading: headless context (`openWorkspaceStore` + `QgsProject::read` +
  `mirrorAllAssets`) → `collectFromProject` = the SAME shared collector as the agent
  tools. `outputs list` applies the ledger overlay (lines 321-333).
- Exit codes = ADR 0211 (`Ok 0`, ValidationFailure 2, ExecutionFailure 3, InvalidInput 6)
  via `io.finish(...)` + `CliErrorDetails{expected, actual, hint}`. Usage errors go
  through `invalidUsage(io, sub, usage, reason)` → E-6. **WP C's missing `--dest` must
  exit with the ADR 0211 usage-error code = E-6 INVALID_INPUT.**

### 5.11 Dock / widget layer — WP D

- `agent_copilot_dock_widget.cpp`: QTabWidget with Chat / Outputs (`ResultsPanelWidget`)
  / Downloads (`DownloadCenterWidget`, objectName `DownloadCenterTab`, phase-3 pattern).
  `LineageTab` follows the same pattern (objectName `LineageTab`, tr() labels,
  `SicnuUi::Tokens` only).
- Lineage node enrichment: `GovernedAsset` rows via `workspace->store().allAssets()`
  (displayName, kind, format, sizeBytes, mtimeMs, state persistence) joined with
  lineage edges; run grouping via provenance `taskReference` → ExecutionId (same
  `executionIdFromTaskReference` normalization as the collector).

### 5.12 Tests & translation infrastructure

- Registration: `tests/CMakeLists.txt` — `add_executable(test_x test_x.cpp)` +
  `target_link_libraries` + `sicnu_discover_tests(test_x TEST_PREFIX "test_x::")`.
  CLI e2e: python drivers (`tests/cli_outputs.py`, `cli_outputs_archive.py`,
  `cli_outputs_split.py`) over the real `sicnu_geo_rs_cli` binary against
  `cli_outputs_fixture`-built projects. Catch2 is the unit-test framework.
- `scripts/check_translation_freshness.py` gates `resources/translations/*.ts`.

### 5.13 GOAL-defect corrections discovered in Phase 0 (all recorded in DECISIONS.md)

1. **Build preset**: GOAL says "development preset `build-dev`"; `CMakePresets.json`
   (schema v6) has NO `build-dev` — the Linux development preset is `linux-dev`
   (AGENTS.md §2 agrees). Use `cmake --preset linux-dev`.
2. **Knowledge-page budget**: `node --test pi/test/scientific_workflow_compiler_11.test.mjs`
   on `origin/master` = **5/5 pass, exit 0** (phase 3 recorded the excess on the then-
   master; a later master commit resolved it). WP E = verify + record; only touch the
   page/test if it regresses at Phase-5 re-run.
3. **`review/swarm-full-2026-11-10/FINAL_REPORT.md` absent on this host** (§1 above).
4. **-32001 vs spec -32002** (§4 above): keep the repo's documented -32001.
5. **ADR 0214 free** despite AGENTS.md's "new ADRs start at 0212" (0212 taken, 0213
   reserved for phase-04) (§2 above).

## 6. Baseline greps (re-verified on the worktree)

- `git grep -l -i -E 'stac.*(publish|writeItem|createItem)|writeStacItem|StacItemWriter'
  origin/master -- src` → 2 files, non-overlapping (§5.6).
- `git grep -l -i -E 'lineage.*(graph|view)|LineageGraph|lineageGraph' origin/master --
  src/app src/agent` → **0 files** (exit 1) — the lineage-graph surface is genuinely new.
