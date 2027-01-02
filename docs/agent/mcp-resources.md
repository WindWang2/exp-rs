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

### Archived outputs (phase 4, WP A)

`outputs archive` moves the backing file into a user-named cold dir; the
`<project>.output-archive.json` ledger (`sicnu.output-archive/1`) keeps the
mapping. Reading an archived asset answers from that cold copy:

- The read resolves the ledger next to the open workspace (the spatial-tool
  registration installs the resolver; `mcp_server.cpp` stays untouched).
  An intact LIVE file always wins — archived fallback only fires when the
  direct path is gone.
- Before any byte is served, the cold copy is VERIFIED: the recorded
  relative path must resolve inside the cold dir as a regular file whose
  FINAL component is not a symlink (intermediate-directory symlinks are
  outside the cold dir's trust boundary and follow the operator's own
  filesystem — R2-9 trust model), and the cold batch manifest
  (`sicnu.output-manifest/1`, written at archive time) must declare it with
  matching size + sha256. The manifest proof is read at serve time, so a
  cold copy tampered after any earlier check is still caught (the double
  hash is deliberate, TOCTOU-honest).
- Ledger discovery derives candidates from the open store's sidecar name
  (`<project>.qgz|.qgs.output-archive.json`), then falls back to a sorted
  `<project>*.output-archive.json` glob beside the store for project names
  that do not end in .qgz/.qgs — an archive ledger following neither shape
  is simply not found (archived reads then answer live-only).
- Verified → the normal read envelope (blob ≤ 8 MiB / manifest document)
  with the cold path in `path`; the >8 MiB document also carries
  `"archived": true`. The MCP `contents` element itself stays spec-shaped
  (uri/mimeType/blob|text) — archived-ness is not a new wire field.
- Cold copy missing → `-32001 "resource missing: archived copy is gone
  from the cold dir: …"`; verification failure (size/sha256 mismatch,
  missing/malformed cold manifest, symlink at the cold path) →
  `-32001 "resource missing: archived copy failed verification (…)"`.
  Unproven bytes are never shipped.
- A ledger that exists but is malformed fails closed: archived reads are
  refused rather than silently downgraded to the live-only behavior.

`asset:list_outputs` projects the same ledger: archived rows read
`state: "archived"` (cold copy present) or `"archived-missing"` (gone),
and `asset:export` serves archived sources from the cold dir with the same
verification — a failing cold copy ends as a typed `failed` manifest
entry, the rest of the selection still exports. Tests:
`ctest -R test_output_archived_read` (ledger location, verification,
read envelopes, refusal contracts), with the tool-level projection inside
`ctest -R test_asset_output_tools`.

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

### Pi delivery (phase-3: real-time push, fallback poll)

`pi/mcp_bridge.ts` now FORWARDS inbound server notifications: frames with
a `method` and no `id` route into an `onNotification` handler through a
bounded FIFO queue (≤ 256 entries; overflow drops the OLDEST frame and
counts it in `droppedNotifications` — a storm never wedges the read
loop). The bridge captures the server's capabilities at initialize, so
`pushCapable` (`resources.subscribe === true`) selects the shell's
delivery mode per generation:

- **push** — `notifications/resources/updated` payloads convert directly
  into Pi session messages (`customType: "exp-rs.outputs.updated"`,
  payload `{uri, kind, executionId, assetId}`); a
  `notifications/resources/list_changed` triggers ONE `resources/list`
  re-list + diff (the coalescing window stays server-side, 250 ms). No
  poll timer runs. Unknown `kind` values are ignored + counted, never
  fatal. After a crash respawn the shell re-issues every active
  subscription on the new generation (subscriptions are per-server-process
  state).
- **fallback-polling** — a legacy server without the capability keeps the
  phase-2 bounded `resources/list` diff poll (2 s while ≥ 1 subscription
  exists, self-stopping on bridge failure); `exprs_status` reports
  `outputs push: fallback-polling` (push mode reports
  `outputs push: push` with the forwarding counters).

Subscription session keys (phase-3 WP B): the server keys subscriptions
under the per-connection session id (`stdio-<pid>-<seq>` per instance; a
multi-session transport rebinds via `setResourcesSessionId()`), so dual
instances never collide and connection teardown
(`dropResourcesSession`) is scoped to its own session. Tests:
`ctest -R test_mcp_resources_sessions` (isolation) and
`node --test pi/test/r43_push_forward.test.mjs
pi/test/r43_push_fallback.test.mjs pi/test/r43_push_storm.test.mjs`
(push, fallback, backpressure).

HTTP transport push (ADR 0225, tls-and-push track): over
`EXP_RS_MCP_HTTP` the bridge now opens ONE SSE stream per session after
the initialize handshake, so the push mode above works on the HTTP
transport too — the notifications arrive on the SAME dispatch path as
stdio. The server's stream carries per-session monotone event `id:`s and
accepts a reconnecting client's `Last-Event-ID` header verbatim; it keeps
NO event backlog, so events emitted while the stream was down are not
replayed (the bridge reconnects with an exponential backoff — 250 ms ×2,
30 s cap — and closes the channel for good when the session is deleted).
With `--mcp-http-tls-cert/key` (ADR 0225) the same stream rides TLS; the
bridge pins the trust anchor with `EXP_RS_MCP_HTTP_CA_FILE`.
`node --test pi/test/r49_http_tls_push.test.mjs` covers the channel end
to end (push, reconnect + Last-Event-ID, isolation, DELETE teardown, and
the real-process TLS e2e).

## HTTP 传输（本地回环，Streamable HTTP）

Outputs encryption track (GOAL 04 / WP-D); program entry wired in GOAL 01.
Besides stdio, the MCP server can be driven over MCP Streamable HTTP **on
loopback only** through `McpHttpBridge`
(`src/agent/mcp_http_bridge.{h,cpp}`, `QTcpServer` on `127.0.0.1`):

```bash
sicnu_geo_rs --mcp-http 8765 &     # fixed port
sicnu_geo_rs --mcp-http 0 &        # random port; stdout announces
                                   # {"mcp_http_port": 53291} (one JSON line)
```

The entry takes no address argument beyond the port by default — it binds
`127.0.0.1` (ADR 0222: the bridge refuses any non-loopback bind **unless** a
token source is configured, see below). Missing or non-numeric port values
are a startup-time usage error. The Pi bridge connects to such a server by
exporting `EXP_RS_MCP_HTTP=http://127.0.0.1:<port>` (see `pi/README.md`
§ HTTP transport). Since ADR 0227 the bridge also accepts a non-loopback
`https://` origin when `EXP_RS_MCP_HTTP_CA_FILE` pins the server's CA —
`http://` stays loopback-only on the client the same way plaintext remote
binds stay refused on the server. With a reachable headless host a remote
session can dispatch algorithms (`execute_algorithm` → `get_execution_status`
→ committed artifact as an `exp-rs://outputs/...` resource, pushed via the
subscribed notifications channel); the acceptance row
`mcp_http_headless_execution` pins this leg. Lifecycle notes (ADR 0227):
`SIGINT`/`SIGTERM` on `--mcp-http` exits through the shared drain chain
(in-flight tasks cancelled, bounded join) with exit code `0`; `DELETE` on a
session does **not** cancel tasks that session already submitted to the
process-global TaskCenter. The `created` push notification for a committed
output is emitted one event-loop turn after `assetAdded` so it observes the
attached derivation provenance — on both `--mcp-http` and `--mcp` (previously
this lookup ran before provenance existed and dropped the notification on
both).

Sessions/auth track additions (ADR 0222):

```bash
sicnu_geo_rs --mcp-http 8765 \
  --mcp-http-host 127.0.0.1 \          # optional; literal IPv4/IPv6 only, never a hostname
  --mcp-http-token-file ~/.exp-rs/mcp.token \   # chmod 600, ≥16 bytes; opt-in auth
  --mcp-http-max-sessions 8            # 1..64, default 1 = the historical single session
```

- **Binding guard**: a non-loopback host (`0.0.0.0`, `::` and any literal
  IP count) is refused at startup **unless** a token file loaded; hostname
  arguments are refused outright (never resolved), so a name that would
  resolve to loopback cannot silently widen the binding.
- **Bearer auth (opt-in)**: with `--mcp-http-token-file` — or the
  `SICNU_MCP_HTTP_TOKEN` environment variable, exactly one of the two —
  EVERY request (POST/GET/DELETE) must carry `Authorization: Bearer
  <token>`; failures answer one uniform 401 (`WWW-Authenticate: Bearer`)
  before any session or endpoint routing — missing/duplicate/wrong-shape/
  wrong-token are indistinguishable, and the comparison is constant-time.

Network-posture track additions (ADR 0223):

```bash
sicnu_geo_rs --mcp-http 8765 \
  --mcp-http-host 192.168.1.10 \                 # non-loopback literal (binds only with a token source)
  --mcp-http-token-file ~/.exp-rs/mcp.token \    # multi-line: one token per line
  --mcp-http-token-grace 300 \                   # rotation grace seconds (default 300, 0 = none)
  --mcp-http-max-sessions-per-client 2 \          # one origin holds at most 2 sessions
  --mcp-http-allowed-origin http://rs-console.lan:5173 \  # repeatable; exact matches
  --mcp-http-allowed-origin https://viewer.lan
```

- **Token file scopes**: each file line is `<token>` (full authority, the
  #3017 single-line form) or `<token> <scope>` with scope exactly `full`
  or `read-only` (case-sensitive). A read-only token may use `initialize`,
  `ping`, `tools/list`, `resources/list`, `resources/templates/list`,
  `resources/read` and — filtered per call — `tools/call` against the
  allow-listed inspection tools (`spatial:raster_inspect`,
  `spatial:vector_inspect`, `spatial:list_models`); anything else answers
  a JSON-RPC error `-32001` naming the item and "read-only", and the
  session STAYS CONNECTED. Notifications outside the surface are dropped.
- **Rotation without restart**: the file's (mtime, size) is probed at
  most once per second per origin; a changed file re-reads under the same
  contract. New tokens work on the next request; tokens REMOVED from the
  file keep authenticating for `--mcp-http-token-grace` seconds (their
  original scope), then 401. An unreadable/invalid rewrite keeps the
  previous token set in service (a warning names the reason, never the
  bytes).
- **Per-client caps**: `--mcp-http-max-sessions-per-client` bounds one
  origin address's concurrent sessions; the pre-auth connection slots
  (16 / 30 s) are additionally capped at 8 per origin — a single host
  cannot squat the whole accept table, and both overflow shapes answer
  503 with `Retry-After: 1`.
- **Origin allow-list / CORS**: without the flag the loopback-shaped
  origin check is unchanged (a remote origin 403s). With the flag
  (non-loopback bind + token source only), an exactly matching Origin
  gets `Access-Control-Allow-Origin: <that origin>` + `Vary: Origin`;
  CORS preflight (`OPTIONS`) is answered 204 before auth. Responses never
  carry `Access-Control-Allow-Credentials`.
- **401 throttle**: consecutive authentication failures from one origin
  answer with growing delays (0, 100, 200, 400, 800, 1600, 2000 ms —
  capped at 2 s); one success resets the origin. The wait is queued, so a
  throttled origin cannot stall other clients.
- **Mixing scopes**: set `--mcp-http-max-sessions` to at least the number
  of concurrent clients when mixing full and read-only tokens — the
  default single-session posture's crash recovery (a header-less
  initialize replaces the lone session) is scope-blind, so with
  `maxSessions = 1` a read-only viewer could evict the operator's
  session.
  The token file must be a regular file with owner-only permissions
  (`chmod 600`; a 0644 default-umask file is REFUSED), ≤ 4 KiB, ≥ 16
  bytes after trimming one trailing newline, visible ASCII only (both
  sources). An empty path, a set-but-empty variable or both sources at
  once are startup usage errors — never a silent "auth off". No hot
  reload — restart to rotate. Tokens never appear in logs or error
  responses.
- **Multiple sessions (opt-in)**: with `--mcp-http-max-sessions > 1`,
  each `Mcp-Session-Id` addresses its own server instance and SSE
  channel; an initialize at capacity answers 503; sessions idle longer
  than 30 minutes are reaped through the DELETE path (reaping never runs
  in the default single-session posture). Requests are dispatched one at
  a time; a request that arrives while another is dispatching (a tool
  handler may wait on a task with a nested event loop) is buffered and
  answered afterwards — never dropped.

- Single MCP endpoint (`/mcp`): `POST` carries one JSON-RPC message and
  answers `application/json` (or 202 for notifications/responses); `GET`
  with `Accept: text/event-stream` opens the single server→client SSE
  channel; `DELETE` ends the session.
- Sessions: the id is minted from OS entropy in the `initialize` response
  (`Mcp-Session-Id`), required on every later request (missing → 400,
  unknown/terminated → 404), and **rebinds the phase-3 subscription session
  key** — the same `exp-rs://outputs` subscriptions work over both
  transports, and `DELETE`/teardown drops only this session's rows.
- Resource notifications ride the SSE channel
  (`notifications/resources/updated`, coalesced `list_changed` unchanged);
  POST-processed notifications are relayed to the SSE stream per the
  single-stream delivery rule.
- Default posture (by design, documented): **no authentication and one
  client session at a time unless the session/auth flags above say
  otherwise**; Origin header validated (DNS-rebinding MUST), 8 MiB
  request-body cap (413), 16 KiB header cap (431), SSE idle closes at
  90 s; the transport is plaintext loopback HTTP by default — since
  ADR 0225 it can serve TLS in-process (`--mcp-http-tls-cert`/`-key`),
  and a non-loopback plaintext bind refuses at startup unless
  `--mcp-http-allow-plaintext` is passed explicitly (see
  `docs/security/network-boundaries.md`).
- HTTP edge behavior, for client implementers: `Transfer-Encoding: chunked`
  requests are rejected with 400 (loopback clients send `Content-Length`);
  a second concurrent SSE stream is refused with 503 (single-channel
  design); an `MCP-Protocol-Version` header, when present, must name a
  supported revision (`2024-11-05`, `2025-03-26`, `2025-06-18`) or the
  request is rejected with 400 per the spec's invalid-or-unsupported MUST;
  other methods than `POST`/`GET`/`DELETE` get 405 with an `Allow` header;
  conflicting duplicate `Content-Length` headers or body bytes beyond the
  declared length are 400 (no pipelining); past 16 concurrent connections a
  503 is answered; a client that stops reading its SSE stream is dropped at
  a 4 MiB server backlog (it reconnects and resubscribes).
- Crash recovery: a client that died without `DELETE` does not wedge the
  server — a **header-less** `initialize` replaces the orphaned session
  (the old id starts answering 404 immediately); re-initializing with the
  live session id stays a spec 400.

## Out of scope (recorded)

- ~~Multi-session/network transports beyond the loopback single-client
  transport above (authentication, multiple concurrent sessions)~~ →
  closed by the sessions/auth track (ADR 0222): opt-in bearer
  authentication, `--mcp-http-max-sessions` capacity, idle reaping and
  the non-loopback⇄token binding guard. Still open: TLS termination /
  OAuth-style authorization (the transport stays plaintext; see ADR 0222
  §7 and `docs/security/network-boundaries.md` residual R4).
- ~~Export encryption (no crypto primitive in-repo; GOAL default 6)~~ →
  closed by GOAL 04: `sicnu.export-vault/1` (see
  [docs/security/export-encryption.md](../security/export-encryption.md)).
