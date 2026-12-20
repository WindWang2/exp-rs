# DECISIONS — outputs-phase4-publish-convert-202612

Unattended mode: options + taken default are recorded here (AGENTS.md §1 duty
discharged per GOAL precedence). Format: `D-<phase>-<n> · <topic>`.

## Phase 0

### D-0-1 · Build preset name
- Options: (a) follow GOAL's `build-dev`; (b) use the actual development preset.
- Facts: `CMakePresets.json` (schema v6) has NO `build-dev`; AGENTS.md §2 and the preset
  file both name `linux-dev` (Ninja).
- **Taken: `cmake --preset linux-dev` / `cmake --build --preset linux-dev` /
  `ctest --preset linux-dev`.** GOAL's `build-dev` is a stale name (same defect class as
  D-028); the preset file is the authority.

### D-0-2 · ADR number
- `ls docs/adr` top = `0212`; GOAL names 0214; AGENTS.md says "new ADRs start at 0212".
- **Taken: `docs/adr/0214-output-publish-and-convert.md`** — no collision at 0214;
  0213 is intentionally left as the gap for the parallel phase-04 track (session/lineage
  entry overlap named in the GOAL).

### D-0-3 · `review/swarm-full-2026-11-10/FINAL_REPORT.md` missing on this host
- Options: (a) block on locating the file; (b) apply the lessons as summarized inside
  the GOAL itself and hand verification to Phase-6 review subagents.
- **Taken: (b)** — §3.1 #6 (no raw-pointer captures on async paths) and §3.4 #43 (no
  parser-side STAC compensation) applied as design constraints in PLAN.md; §3.5 #50/#51
  content marked UNDETERMINED in BASELINE.md §1.

### D-0-4 · MCP resource-not-found error code
- Spec 2025-06-18 SHOULDs `-32002`; repo uses `-32001` (implementation-defined server
  band), pinned by phase-1..3 tests and documented in `mcp_resources.h`.
- **Taken: keep -32001** (surgical-changes; wire-code change breaks existing contract
  for zero spec gain). Recorded in BASELINE.md §4.

### D-0-5 · Knowledge-page budget (WP E scope)
- `node --test pi/test/scientific_workflow_compiler_11.test.mjs` passes 5/5 on
  `origin/master` (phase-3 recorded the excess on the older master).
- **Taken: WP E = verify + record only**; the page/test is touched solely if the
  Phase-5 re-run regresses. Gate 5 evidence = exit 0 on the re-run.

### D-0-6 · Open-PR overlap
- `gh pr list --state open` = 0 PRs → nothing to exclude from the write scope.

## Phase 1 (pre-implementation rulings)

### D-1-1 · Ledger path resolution inside agent/MCP surfaces (read-only mcp_server.cpp)
- Constraint: `src/agent/mcp_server.cpp` is read-only; its `outputRecordsForResources()`
  and `readOutputResource` call sites must stay byte-identical.
- Options: (a) edit mcp_server.cpp to pass a ledger path (violates read-only); (b) have
  `mcp_resources.cpp` resolve the ledger from `AgentServices` workspace state
  internally; (c) require callers to always pass overlay-projected records.
- **Taken: (b) for `resources/read`** — a helper inside `mcp_resources.cpp` resolves the
  ledger (workspace project path → `<project>.output-archive.json`) when the found
  record is not a regular file at its path but belongs to a ledger entry; (c) for
  `asset:list_outputs` / `asset:export` in governance_tools.cpp which already own the
  WorkspaceService. Exact mechanism confirmed against `workspace_state.h` /
  WorkspaceService project-path availability during implementation.

### D-1-2 · `archived-missing` wire form
- GOAL autonomy default 2: `list_outputs` marks `archived-missing`.
- **Taken: the record's `state` stays `archived` (catalog vocabulary unchanged) and the
  tool row carries `state:"archived"` + `"archivedMissing": true`** — wait, GOAL says
  "在 list_outputs 标 archived-missing"; to honor it verbatim the `state` field emits
  `archived-missing` when the ledger row exists but the cold copy is gone. The
  catalog's internal `OutputState` enum is NOT extended (archive/restore invariants
  keep parsing `archived`); the wire projection downgrades. Documented in
  docs/agent/mcp-resources.md.

## Phase 2 (pre-implementation rulings)

### D-2-1 · Linking the convert kernel into sicnu_processing
- `raster_convert`/`makeCog`/`validateCog` live in `Sicnu::Geospatial`; `sicnu_processing`
  links `GDAL::GDAL` but not `Sicnu::Geospatial`.
- Options: (a) add `Sicnu::Geospatial` PRIVATE to sicnu_processing (one CMake line,
  precedent `sicnu_temporal_timeline`); (b) re-implement COG staging in output_export
  (duplicates the sanctioned kernel — rejected); (c) move conversion to the agent layer
  (wrong layer — rejected).
- **Taken: (a)** — `src/processing/CMakeLists.txt` gets one PRIVATE link line with a
  comment; this is a build-graph necessity of the GOAL's "转换经仓库既有内核" requirement
  and is recorded here as the CMakeLists touch-point beyond the listed write scope.

### D-2-2 · Conversion staging placement
- Convert the staged COPY inside the export staging dir (source of truth untouched),
  publish under the export fileName with format extension; world file `.pgw` written
  beside the PNG from the source geotransform read via `RasterReader::open` (read-only).
  KMZ via `translateRaster(outputFormat="KMLSUPEROVERLAY")` on the staged copy.
- Failure semantics per GOAL autonomy default 2: per-entry `status:"failed"` + reason,
  run continues, overall Partial. No-CRS → pngw/kmz entries fail typed, cog still
  attempted (COG keeps pixels; without CRS it stays a plain COG and the manifest notes
  the missing CRS).

### D-2-3 · Driver availability gating
- UI/CLI grey-out follows the LINKED GDAL via runtime `GDALGetDriverByName` probe
  (COG / PNG / KMLSUPEROVERLAY), not the host CLI's `gdalinfo --formats` (which may
  differ from the linked build). Probe wrapped in a tiny helper in output_export.cpp
  (Qt-free) so both surfaces share one truth.

## Phase 3 (pre-implementation rulings)

### D-3-1 · STAC datetime policy
- RasterMetadata.acquisitionTime (ISO-8601, never invented) → primary; fallback =
  record.completedAtMs → ISO-8601 Z; the publish manifest records which source each
  item used (`datetimeSource: "metadata"|"completedAt"`). Items with neither are
  published with `properties.datetime` from completedAtMs only when that is > 0;
  otherwise the asset is skipped with a typed reason (STAC mandates datetime).

### D-3-2 · Item id / collection naming
- Item id = sanitized assetId; collection id = `run-<taskId>` derived from the
  ExecutionId wire form; catalog tree = flat (catalog.json + items/ dir) — simplest
  static-catalog shape that satisfies relative hrefs; no collection.json per run unless
  >1 run published (then per-run collection.json). Finalized at implementation.

## Phase 4 (pre-implementation rulings)

### D-4-1 · Lineage graph data scope
- Graph = for one selected run (executionId): inputs (lineage upstream of the run's
  outputs), the run node, output nodes, downstream runs (lineage downstream of the
  outputs). Whole-store graph rejected (unbounded, violates the 2,000-node cap
  spirit). Default selection = most recent run; a run selector (combo) in the tab.
- Layout: layered DAG (layers = topological depth), edges as cubic bezier; painting on
  a QGraphicsScene-free custom QWidget paint (keeps deps to Qt Widgets, offscreen-testable).

### D-4-2 · Click-through semantics
- Output node → emit activation → dock selects the asset in the results panel (existing
  selection seam); run node → results panel refresh filtered to that execution (same
  panel API the DownloadCenter rerun path uses). No new dialogs.

## Deviations ledger (write-scope additions, each justified)

| File | Why | Decision |
| --- | --- | --- |
| `src/processing/CMakeLists.txt` | link `Sicnu::Geospatial` for the convert kernel | D-2-1 |
| `tests/CMakeLists.txt` | register new test targets | GOAL write scope `tests/**` |
| `docs/adr/0214-output-publish-and-convert.md` | named by GOAL autonomy default 3 | — |
| `CHANGELOG.md` | WP E deliverable | GOAL WP E |
