# Agent tools: generated outputs (`asset:list_outputs` / `asset:export` / `asset:discard`)

Outputs management track (GOAL 05 / WP-B). The three tools cover the
"after generation" lifecycle of artifacts committed by agent runs
(GeoTIFF/JSON/report/chart outputs that `OutputCommitter` published into the
governed catalog): list what a run produced, deliver it to a user-named
directory, or clean up a mistaken run.

Identity: an output is `(executionId, assetId)` where `executionId` is the
Execution Id wire form `task-<taskId>` (see `processing/framework/execution_id.h`);
`assetId` is the governed Asset Id. Sources: governance mirror rows +
DataManager provenance (`DerivationRecord.taskReference`), collected by
`collectOutputRecords()` (`src/agent/spatial_tools/governance_tools.h`) into
the Qt-free `OutputCatalog` seam.

## asset:list_outputs — read-only

Lists generated outputs. Inputs (all optional): `executionId`, time window
`fromMs`/`toMs` (epoch ms, inclusive), `state`
(`temp|committed|archived|orphaned`), `kind`, `limit` (1–100), `cursor`
(numeric, from the previous `nextCursor`). Output: `{outputs[], count, total,
nextCursor}` — each record carries `executionId, assetId, path, displayName,
kind, format, state, sizeBytes, completedAtMs`. Ordering is stable
(`completedAtMs` desc, `assetId` asc). A missing file marks the record
`orphaned` (the record is listed, never silently dropped).

Admission: read-only — a member of the host's `readDiscovery` set (no
approval prompt in the copilot surface) and in the MCP allow prefix
`asset:`.

## asset:export — approval category `asset-write`

Delivers outputs to an explicitly user-named destination. Required:
`destPath`. Selection: `assetIds` (array) OR `executionId` — an unbounded
whole-catalog export is refused (`INVALID_PARAMETER`). Optional: `zip`
(bool) + `zipPath` (default `<destPath>.zip`), `verify` (bool — re-opens the
exported tree and re-hashes every `ok` entry).

Behavior: copies every selected artifact into `destPath` and writes
`manifest.json` (schema `sicnu.output-manifest/1`) with lowercase-hex SHA-256
per entry. Budgets: ≤ 2 GiB combined and ≤ 500 files per run — exceeding
either refuses the run with `EXPORT_TOO_LARGE` BEFORE anything is written.
The destination must not exist (`EXPORT_DEST_INVALID` on collision) and must
not overlap the governed asset tree — the comparison runs on the
weakly-canonical (deepest-existing-ancestor) form via the containment
authority, so a symlinked destination cannot smuggle an export into the
tree, and a path that cannot be resolved safely refuses closed. A
failed/missing source is recorded in the manifest as `"status":"missing"`
and the overall result is `EXPORT_PARTIAL` (the rest is still delivered).
Exports are staged and published by an atomic rename — a failed run never
leaves a half-populated directory. A custom `zipPath` must also not land
inside a governed directory (the default `<dest>.zip` inherits the
destination's clearance); the zip is built at a temp path and moved over
the target only on success, so a failed zip never destroys a previous
deliverable. When the zip step fails after the directory export succeeded,
the result stays a success envelope with `zipFailed: true` and the export's
`manifestPath` intact.

Statuses: `EXPORT_OK`, `EXPORT_PARTIAL`, `EXPORT_TOO_LARGE`,
`EXPORT_DEST_INVALID`, `EXPORT_IO_ERROR`.

Approval: the copilot host routes the tool through approval with plan step
`category: "asset-write"`; nothing executes before `resolveApproval(token,
true)`. On the MCP surface the workspace sandbox (`SICNU_MCP_WORKSPACE`)
contains `destPath` at the gate.

## asset:discard — approval category `asset-write` + `confirm`

Cleans up mistaken-run outputs. Required: `confirm: true` (`CONFIRM_REQUIRED`
otherwise) and a selection via `assetIds` or `executionId`. The discard goes
through `DataManager::reap` — the catalog entry is removed and the source
file deleted (DeletableSource-gated). Each discarded entry reports
`fileDeleted`; when the file could not be deleted the entry carries a
`warning` instead of silently overstating the discard.

Reference protection: when ANY selected artifact is referenced by downstream
lineage, the WHOLE discard is refused with `LINEAGE_REFERENCED` — no partial
discard. Orphaned records are NOT exempt: lineage edges live in the
workspace store independent of file existence (and reap prunes dependency
edges), so discarding an orphaned-but-referenced artifact would destroy
downstream provenance — it is refused like any referenced record.

## Registration surfaces

| Surface | Where |
| --- | --- |
| SpatialToolRegistry | `governance_tools.cpp` (`registerGovernanceTools`) |
| Tool taxonomy | `tool_taxonomy.cpp` rows `asset:list_outputs` (data/inspect), `asset:export` / `asset:discard` (data/mutate) |
| Copilot host | `agent_tool_host.cpp` — `readDiscovery` admits `asset:list_outputs`; `spatialOutputsWrite` admits export/discard into catalog + routing, approval-default keeps them behind `approvalRequested` with `category: asset-write` |
| MCP allow prefix | `asset:` (existing `surface_registry.cpp` row covers the whole family) |
| Pi bridge | default `EXP_RS_TOOL_CATEGORIES` now includes `asset` → `exprs_asset_list_outputs`, `exprs_asset_export`, `exprs_asset_discard` |
| CLI | `outputs list|export|verify|purge` (see `docs/cli/outputs.md`) — same seam, ADR 0211 exit codes |

## Phase-2 additions (boundary notes)

- **Change notification**: the MCP surface now supports
  `resources/subscribe` / `resources/unsubscribe` over the
  `exp-rs://outputs/…` space (per-asset or per-execution) with
  `notifications/resources/updated` + coalesced
  `notifications/resources/list_changed` on commit/change/discard — see
  `docs/agent/mcp-resources.md`. The `asset:*` TOOLS themselves are
  unchanged (list/export/discard semantics as documented above).
- **Split volumes / resume** are CLI-only (`outputs export --split-size`
  / `--resume`, see `docs/cli/outputs.md`); the `asset:export` tool keeps
  its single-tree + `manifest.json` contract.
- **Reverse index**: `OutputCatalog::queryByExecution` answers
  execution-filtered queries O(1) (schema `sicnu.output-index/1`,
  stale → linear fallback marked `indexStale` + same-frame rebuild). The
  Dock panel items below consume the same catalog seam.
- **Dock panel**: the 产物 tab adds a preview pane (raster thumbnail /
  read-only JSON text), row drag-out and drop-to-export with a progress
  list — see `docs/ui-architecture.md` §5.1.
