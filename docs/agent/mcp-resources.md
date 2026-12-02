# MCP resources: generated outputs (`resources/list` / `resources/read` / `resources/templates/list`)

Outputs management track (GOAL 05 / WP-B). Before this track the MCP server
answered `resources/list` with an empty array and had no `resources/read`;
external Pi/MCP clients could only slice files through the bounded
`artifact_read` meta tool. The resources surface now exposes the same
generated-outputs seam the agent tools use.

## URI scheme

```
exp-rs://outputs/{executionId}/{assetId}    one artifact
exp-rs://outputs/recent                     virtual head of the recent listing
```

`{executionId}` is the Execution Id wire form `task-<taskId>`; anything else
(the engine jobId form `task-<id>-<uuid8>` included) is rejected as
`-32602`. Parsing lives in `sicnu::agent::parseOutputResourceUri`
(`src/agent/mcp_resources.{h,cpp}`, no QGIS dependency).

## resources/list

- Params: `limit` (1–100, default 50), `cursor` (numeric `nextCursor`
  continuation; a non-numeric cursor is `-32602`, matching the `tools/list`
  contract).
- Entries: `{uri, name, description, mimeType}`. Ordering is stable —
  `completedAtMs` descending, `assetId` ascending — so cursors stay
  meaningful.
- MIME types: `image/tiff` (GTiff), `application/geo+json`, `image/png`,
  `text/csv`, … default `application/octet-stream`.

## resources/read

- `uri` required. Out-of-scope/malformed URI or unknown
  `(executionId, assetId)` → JSON-RPC `-32602`.
- Missing/unreadable backing file, or a NON-REGULAR file at the governed
  path (FIFO/device — reachable via `asset:relink` with a
  workspace-writable path) → `-32001` (implementation-defined MCP
  server-error range; the codebase reserves `-32002` for
  server-not-initialized). Non-regular files are refused before any open,
  so a named pipe can never hang the read.
- **≤ 8 MiB**: one content entry `{uri, mimeType, blob}` — base64 of the
  whole file, plus sha256 over the same bytes (server-computed; the digest
  is cross-implementation-tested against Qt's `QCryptographicHash`). The
  read is bounded at the blob cap even if the file grows between the size
  check and the open — a grown file answers with the manifest form instead
  of allocating past the cap.
- **> 8 MiB**: `{uri, mimeType, text}` where `text` is a
  `sicnu.resource-manifest/1` JSON document carrying `path`, `sizeBytes`,
  `sha256`, `blobLimitBytes` and a `readHint` instructing chunked traversal
  via the `artifact_read` meta tool (256 KiB slices, `next_offset`
  cursor). The bytes are never streamed whole.

## resources/templates/list

Returns the two URI templates above (`{uriTemplate, name, description,
mimeType}`).

## Data source

`McpServer::sendResourceList` / `sendResourceRead` collect the record
snapshot through `collectOutputRecords(DataManager*, WorkspaceService*)`
(`spatial_tools/governance_tools.h`) — the same authoritative collection as
the `asset:*` tools, the Dock outputs panel and the CLI. An unwired service
yields an empty listing (protocol-level success with no resources) rather
than a failed surface.

## Pi bridge

`exp-rs-spatial.ts` projects the methods as shell-owned tools registered
unconditionally beside `exprs_status`:

- `exprs_list_output_resources` → `resources/list` (`limit`, `cursor`)
- `exprs_read_output_resource` → `resources/read` (`uri`)

Tests: `node --test pi/test/resources_bridge.test.mjs`.

## Out of scope (recorded)

`resources/subscribe` (change notifications) is a follow-up item — see the
track EVIDENCE.md `OUT_OF_SCOPE` section.
