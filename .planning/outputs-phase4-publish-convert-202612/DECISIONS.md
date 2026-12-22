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
- Options: (a) extend the catalog `OutputState` enum; (b) keep the enum untouched and
  downgrade only at the wire projection.
- **Taken: (b)** — the internal `OutputState` stays `{Temp, Committed, Archived,
  Orphaned}` (archive/restore invariants and persisted vocabulary keep parsing
  `archived`); `archivedListState(record, ledger)` emits `archived-missing` at the
  `asset:list_outputs` wire when the ledger row exists but the cold copy is gone.
  Documented in docs/agent/mcp-resources.md.

### D-1-3 · Verification-failure semantics + wire shape (implementation ruling)
- A present-but-corrupted cold copy (sha256/size mismatch vs the cold batch manifest,
  missing/malformed manifest, symlink at the cold path): options — (a) serve bytes with
  a warning; (b) refuse.
- **Taken: (b) refuse with `-32001 resource missing` + typed reason.** `resources/read`
  and `asset:export` never ship unproven bytes ("含校验" read strictly). The MCP
  `contents` element stays spec-shaped — the archived flag rides the struct (and the
  >8 MiB manifest document's `archived: true` field), not a new wire field, because
  `mcp_server.cpp` is read-only and serializes only the spec shape.
- A malformed ledger next to the store FAILS CLOSED (loader returns false) — it must
  not silently downgrade archived reads that verification would catch. (Contrast: the
  phase-3 `outputs list` malformed-ledger display fail-open was for the CLI listing
  only; this track's read surfaces take the stricter branch, recorded here as the
  deliberate difference.)

### D-1-4 · OutputCatalog stays a pure listing seam
- The GOAL assigns "归档状态与冷目录定位" to output_catalog.{h,cpp}; adding ledger IO
  into the catalog would fold a persistence concern into the query seam.
- **Taken: OutputCatalog class unchanged**; `archiveLedgerPathsForStore` (pure path
  math) lands in output_catalog.{h,cpp} per the GOAL's file-role wording, and the
  state annotation flows through the phase-3 `applyArchiveOverlay` join +
  `archivedListState` wire projection in output_retention (cold-dir query interface
  per the same wording). Test evidence: test_output_archived_read.

### D-1-5 · `agent_tool.cpp` needed no edit
- GOAL write scope lists agent_tool.cpp "仅输出 schema 的状态字段" — inspection shows
  the catalog adapter passes `SpatialTool::outputSchema()` through verbatim
  (agent_tool.cpp:99 `root["outputSchema"] = outputSchema`). The state field was added
  to `AssetListOutputsTool::outputSchema()` (governance_tools.cpp) and flows through —
  no agent_tool.cpp change required.

### D-1-6 · MCP ledger resolution without touching mcp_server.cpp
- mcp_resources.cpp must stay Qt-free and cannot link `AgentServices::instance()`
  (workspace_state.cpp drags qgis_core into the Qt-Core-only test binary).
- **Taken: `setArchiveLedgerResolver` hook** in mcp_resources.{h,cpp} (function +
  mutex-guarded storage); governance_tools.cpp installs the resolver inside
  `registerGovernanceTools()` — the seam every host (GUI shell + --mcp main) already
  runs. Tests drive `readOutputResourceWithLedger` directly (pure), and the resolver
  wiring is exercised by the full-stack tool tests.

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
- CLI refusal class for a missing driver: upfront `E-2 VALIDATION_FAILURE`
  ("driver missing: <DRIVER>" + hint), NOT per-entry — a format the build cannot
  deliver is a capability refusal, not a data failure. The GUI greys the option out.

### D-2-4 · KMZ building-name extension discipline (implementation ruling)
- GDAL's KMLSUPEROVERLAY driver decides KMZ vs bare-KML output by the TARGET
  EXTENSION; a generic `.kmz.building` temp name would silently deliver a KML.
  **Taken: building files carry the real extension as SUFFIX
  (`<stem>.building.kmz`), renamed onto the final name after success.**
- The world file is written only AFTER a successful PNG conversion (from the source
  geotransform) — a failed conversion must not leak a stale `.pgw` into the
  published tree.
- Name collisions across converted entries (two sources sharing a stem with
  different extensions) re-disambiguate with the assetId prefix, mirroring
  `exportFileNameFor`.

### D-2-5 · COG preset selection
- `CogPreset::LosslessScientific` for integer/byte dtypes,
  `CogPreset::ContinuousFloat` for Float/CFloat bands — both bit-exact, chosen by
  the staged source's first band dtype via `RasterReader::open`. A preset/dtype
  mismatch surfaces as a typed per-entry failure (partial-run semantics).

### D-2-6 · Write-scope additions (WP B)
- `src/agent/widgets/results_panel_widget.{h,cpp}`: the Dock export dialog lives
  here — the GOAL's "Dock 导出对话框格式选项" deliverable requires touching it
  (the file was absent from the GOAL's write-scope list). Format combo gated by
  `gdalDriverAvailable`; the drag-and-drop path (`startExportToDirectory`) stays
  Native (no dialog on a drop).
- `tests/cli_outputs.py`: `--format` usage-error e2e case (E-6) — deterministic on
  this host; the driver-missing refusal (E-2) is not deterministic here (all three
  drivers present) and stays unit-tested at the format-parse layer.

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

### D-3-3 · Publish v1 asset scope (rasters only)
- v1 publishes RASTER assets only (raster-centric GOAL); vector/report rows skip
  typed ("not a raster asset (v1 publishes rasters only)") and the publish
  continues. bbox/datetime/COG-verdict all ride the same canonical-metadata path
  as the raster items. Recorded here because `stac_item_writer.{h,cpp}` cite
  this ruling by number.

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

### D-4-3 · Lineage graph palette discipline
- Every pen/brush in `LineageGraphWidget::paintEvent` derives from the active
  QPalette (WindowText text, Mid edges/markers, Button node fill, Light/Dark
  contrast pick for the border) — no hard-coded colors, so both shipped themes
  render correctly by construction. Same discipline as the sibling agent
  widgets (results panel, download center). `LineageTab`/lineage code cite
  this ruling by number.

## Deviations ledger (write-scope additions, each justified)

| File | Why | Decision |
| --- | --- | --- |
| `src/processing/CMakeLists.txt` | link `Sicnu::Geospatial` for the convert kernel | D-2-1 |
| `src/cli/CMakeLists.txt` | link `Sicnu::Geospatial` for the STAC publish writer (`outputs publish`) | D-3-1..D-3-3 |
| `src/geospatial/CMakeLists.txt` | register `stac/publish/stac_item_writer.cpp` (WP C canonical home per ADR 0130) | GOAL WP C |
| `tests/CMakeLists.txt` | register new test targets; phase-7: link `Sicnu::Geospatial` into the three framework-TU targets (output_export's conversion kernels) | GOAL write scope `tests/**` |
| `docs/adr/0214-output-publish-and-convert.md` | named by GOAL autonomy default 3 | — |
| `CHANGELOG.md` | WP E deliverable | GOAL WP E |

## Phase 5 (implementation rulings)

### D-5-1 · Translation catalog regeneration scope
- The freshness gate failed with 53 new messages: this track's new tr() strings
  (lineage graph, delivery-format dialog) AND master drift accumulated since
  phase 3 (DataDoctor/GeorefDualWindow/NotificationCenter/OTB segmentation/
  relocate-data-source/ExperimentStudio fault scenarios).
- **Taken: one lupdate regeneration (`-no-obsolete -locations none`, the exact
  sicnu_i18n_update invocation) + full Chinese translations for ALL 53 entries**
  (the phase-3 precedent: the gate must be green on the PR even for drift the
  track did not author).

### D-5-2 · `#rsRibbonQat` theme-parity drift fix
- `test_theme_selector_parity` failed on master: the required selector
  `#rsRibbonQat` exists in NEITHER stylesheet (the ribbon controller's
  `findChild` anticipates a QAT container that carries no styling yet).
- **Taken: add the container rule to BOTH themes** (`background: transparent;
  border: none;` — sibling-consistent chrome) rather than weakening the test's
  required list: the test's contract is the stricter master direction, and the
  rule is inert until the container appears.
- **Superseded after merge (2026-12-22) — this ruling was wrong.** No widget
  carries the objectName `rsRibbonQat` (only `rsRibbonQatBtn/Sep/Brand`), so
  the rule block is dead styling. #2683 (`1aefca77c0`) had already removed the
  dead blocks and added the guard `test_app_swarm_w4_21::x-ui-01-f04` (no
  `#rsRibbonQat {` in either QSS); in parallel GOAL 04 phase 5 (`ad40325874`,
  merged with #2742) dropped `#rsRibbonQat` from the parity test's required
  list — the real fix for the drift this track saw on its base (`07758c42c7`).
  After the batch merge of #2740–#2744 the parity test no longer needs the
  selector, and the blocks added here were the ONLY new failure this track
  left on master (263 failures on `61b0c992dc`, 255 of them shared with the
  #2743 control run). **Corrected in `zcode/fix-ribbonqat-dead-qss-202612`:
  both blocks reverted (byte-identical reversal of `cc2cf3a502`).**
