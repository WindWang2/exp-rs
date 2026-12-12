# MCP resources: generated outputs (`resources/list` / `resources/read` / `resources/templates/list` / `resources.subscribe`)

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
- `exprs_subscribe_outputs` → `resources/subscribe` (`uri`) — phase-2
- `exprs_unsubscribe_outputs` → `resources/unsubscribe` (`uri`) — phase-2

Tests: `node --test pi/test/resources_bridge.test.mjs` (phase-1 pair),
`node --test pi/test/resources_subscribe_bridge.test.mjs` (phase-2
subscription pair + event diff).

## resources/subscribe / resources/unsubscribe (phase-2)

Per-resource change notification over the outputs space (MCP spec shape;
GOAL 05 二期 WP-A):

```jsonc
{ "jsonrpc": "2.0", "id": 1, "method": "resources/subscribe",
  "params": { "uri": "exp-rs://outputs/task-7" } }          // → {} on success
{ "jsonrpc": "2.0", "id": 2, "method": "resources/unsubscribe",
  "params": { "uri": "exp-rs://outputs/task-7" } }          // → {} on success
```

- **Subscription targets**: `exp-rs://outputs/{executionId}/{assetId}`
  (one artifact) or `exp-rs://outputs/{executionId}` (every artifact of one
  run — the pre-commit form: subscribe BEFORE launching a run to get pushed
  when it commits files). The virtual `recent` collection is NOT
  subscribable (`-32602`). Unknown/malformed URIs → `-32602`; an
  unsubscribe of a URI that was not subscribed → `-32602 "not subscribed"`.
- **Per-session cap**: 64 subscriptions (`-32602 "too many subscriptions"`
  beyond it). The stdio transport is one session; the table is
  session-keyed so multi-session transports can sit on the same seam.
- **Notifications**:

```jsonc
{ "jsonrpc": "2.0", "method": "notifications/resources/updated",
  "params": { "uri": "exp-rs://outputs/task-7/asset-9",
              "kind": "created",           // created | updated | discarded | archived
              "executionId": "task-7",
              "assetId": "asset-9" } }
{ "jsonrpc": "2.0", "method": "notifications/resources/list_changed" }
```

- **Triggers**: a generated output is committed (`assetAdded` → `created`),
  its content/record changes (`assetChanged` → `updated`), or it is
  discarded/reaped (`assetRemoved` → `discarded`; the record identity is
  captured at `assetAboutToUnload` so the discarded event carries the
  canonical URI after the record is gone). `archived` is supported by the
  projection core (temp→archived retention transition) but has no
  production trigger surface yet.
- **Merge window**: `notifications/resources/list_changed` is coalesced —
  events arriving inside 250 ms of the first pending event fold into ONE
  notification, flushed on the server's timer. `updated` notifications go
  out immediately per event.
- **Implementation**: table + projector live Qt-free in
  `src/agent/mcp_resources.{h,cpp}`
  (`OutputSubscriptionTable` / `OutputNotificationProjector`, synthetic
  clock for deterministic tests); `src/agent/mcp_server.cpp` adapts them to
  JSON-RPC and wires the DataManager lifecycle signals. Tests:
  `ctest -R test_mcp_resources_subscribe`.

### Pi delivery caveat (recorded)

`pi/mcp_bridge.ts` (owned by track 03 / open PRs #2262/#2263) drops
inbound server notifications — it has no server→client dispatch. Until the
bridge forwards `notifications/resources/*`, the shell delivers
subscription events as a bounded `resources/list` diff poll (2 s while ≥ 1
subscription exists), converting each delta into a Pi session message
(`customType: "exp-rs.outputs.updated"`, payload `{uri, kind, executionId,
assetId}`). The poller self-stops on bridge failure and never respawns a
dead server by itself; it re-arms on the next `exprs_subscribe_outputs`.

## Out of scope (recorded)

- Real-time push into Pi requires `mcp_bridge.ts` to forward inbound
  `notifications/resources/*` — see the caveat above (track 03).
- Multi-session/network transports for subscriptions (the table is
  transport-ready; only the stdio session exists).
- Export encryption (no crypto primitive in-repo; GOAL default 6).
