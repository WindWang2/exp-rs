# exp-rs × Pi

This directory holds two integrations with the [Pi agent runtime](https://pi.dev)
(`@earendil-works/pi-coding-agent`). They are not interchangeable.

1. **In-product copilot (vendored foundation).** The desktop Agent dock can
   run a packaged Node process plus the locked Pi 1.12.0 SDK. The wrapper
   lives in `product-runtime/`. Tools are admitted and executed only by the
   Qt `AgentToolHost` over the private `sicnu.pi/1` protocol. This path does
   **not** spawn `exp-rs --mcp`, does not embed the Pi terminal UI, and does
   not require the product user to install Pi, Node, or npm. See
   `docs/development/pi-product-agent/`.
2. **External Pi CLI extension (ADR 0122).** `exp-rs-spatial.ts` is a
   dependency-free extension for a standalone Pi CLI. It spawns the desktop
   binary with `--mcp` and registers server tools with that Pi session. The
   `--mcp` process has its own in-memory DataManager and Task Center; it is
   not the GUI execution authority.

Upstream Pi now documents built-in MCP and Codemode, and since 1.7.0 a
standalone CLI can also connect MCP servers through that built-in client
(`pi mcp` configuration) as an **optional** alternative fragment. The
in-product runtime disables those built-ins (no Shell, arbitrary file I/O,
arbitrary extensions, or Codemode). The external extension below still owns
its own stdio transport so a standalone Pi CLI can drive exp-rs without
relying on Pi's built-in MCP client — that ownership is what the drift guard
(`test/no_drift.test.mjs`) and the per-release e2e pin (r40/r41/r42/r44 are the
frozen 1.7.0 / 1.8.0 / 1.10.0 / 1.11.0 records; r46 pins the current 1.12.0 CLI). Loading with an isolated
configuration directory (`PI_CODING_AGENT_DIR`, or the `--agent-dir`
flag) keeps the CLI's settings, auth and sessions out of the user-level
`~/.pi`; `docs/agent/pi-external-bridge.md` records the full contract. The
original no-MCP-client wording in
[ADR 0122](../docs/adr/0122-pi-spatial-intelligence-layer.md) is historical;
that ADR now points here and to the 2026-11-15 product plan for the current
constraint.

The rest of this file documents the **external** extension only.

```
standalone Pi CLI (agent loop · planning · memory · reasoning)
 │  TypeScript extension (exp-rs-spatial.ts)
 ▼
exp-rs --mcp (stdio JSON-RPC)   // separate process, not the GUI host
 │
 ├─ spatial:* inspection tools      (raster/vector metadata, model catalog)
 ├─ discovery meta tools            (search_algorithms, get_algorithm_schema, …)
 ├─ execution                       (execute_algorithm → TaskCenter, provenance)
 ├─ workflows                       (run_workflow → DAG, get_workflow_status)
 └─ models                          (spatial:list_models, rs:infer by name)
```

## External extension: quick start

```bash
# 1. Build exp-rs (desktop binary carries the MCP server)
cmake --preset dev-default && cmake --build build-dev

# 2. Load the extension in a standalone Pi CLI (1.12.0), isolated:
#    the agent dir keeps settings/auth/sessions out of the user ~/.pi
pi --agent-dir "$PWD/.pi-exp-rs" -e pi/exp-rs-spatial.ts

# 3. Ask for a spatial task, e.g.
#    "Inspect data/samples/landsat_sample.tif, then compute NDVI and
#     polygonize areas above 0.6 as a workflow."
```

Do not use this command line to reason about the in-product copilot. The
product path is started by Qt from the bundled Node and `product-runtime`.

## External extension: configuration

### `mcp.json` schema and the MCP `2026-07-28` revision (pi 1.8.0)

Since 1.8.0 the upstream CLI publishes a JSON schema for its optional
`pi mcp` configuration file, and an editor can validate the optional
built-in-client fragment with:

```json
{
  "$schema": "https://pi.dev/schemas/mcp.schema.json"
}
```

The fragment is optional either way — the external extension below owns its
own stdio transport and never reads `mcp.json`. Upstream 1.8.0 also speaks
the stateless MCP revision `2026-07-28` with servers that reject
`initialize`, or with any server when `"protocol": "2026-07-28"` is set for
it. The exp-rs `--mcp` server keeps the standard `initialize` handshake, so
it works unchanged; `src/agent/mcp_server.cpp` needs no revision switch.

### Pending namespace (pi 1.10.0)

Since 1.10.0 the extension declares the bridge's startup window as a
pending namespace: `pi.registerPendingNamespace({ name: "exprs", … }, ready)`
runs before the `--mcp` server spawns, `ready` resolves once the tools are
registered and rejects with the reason when they will not come (missing
binary, failed startup). Older CLIs (≤1.9) silently skip the declaration.
`exprs_status` reports the state as `pending namespace [exprs]:
pending|resolved|rejected` (text and `details.pendingNamespace`), and
`pi/test/r42_c_e2e_pi_1_10.test.mjs` covers both outcomes on the real CLI;
`pi/test/r44_c_e2e_pi_1_11.test.mjs` re-pins the same lifecycle against
1.11.0 (r42 stays frozen as the 1.10.0 record and skips honestly once the
devDependency moves on).

Known naming-contract limitation: upstream matches *pending calls* by the
strict `<namespace>__<tool>` prefix (pi-codemode `pendingNamespaceOf`).
This bridge registers `exprs_<tool>` names (single underscore,
`mcp_bridge.ts` `piToolName`), so a codemode script cannot prefix-wait on
these tools yet; the declaration still makes the window visible/queryable
and carries the rejection path. Renaming the surface to `exprs__` touches
`mcp_bridge.ts` (owned by the outputs-management track) and is a recorded
follow-up, not a silent gap.

### HTTP transport (`EXP_RS_MCP_HTTP`, GOAL 01 wiring follow-up)

By default the extension spawns `exp-rs --mcp` and speaks JSON-RPC over
stdio. Setting `EXP_RS_MCP_HTTP` switches `McpBridge` to MCP Streamable
HTTP **inside the same class** (the transport stays one implementation;
`pi/test/no_drift.test.mjs` keeps it that way):

```bash
# start the server on a fixed loopback port...
sicnu_geo_rs --mcp-http 8765 &
# ...or port 0 (random); the resolved port is printed as one stdout line:
sicnu_geo_rs --mcp-http 0 &        # → {"mcp_http_port": 53291}
export EXP_RS_MCP_HTTP=http://127.0.0.1:53291
pi                                  # the extension now drives HTTP, not stdio
```

Accepted forms: `http://` stays loopback-only — `http://127.0.0.1:<port>`,
`http://localhost:<port>` and `http://[::1]:<port>`, always with an explicit
port. A REMOTE origin is accepted on `https://` only, and only when
`EXP_RS_MCP_HTTP_CA_FILE` names a PEM certificate/bundle that anchors it
(`https://<host>:<port>` — any host name or literal address; hostname and
chain verification follow node:https' default rules against that pinned CA,
nothing is allow-listed). Without the CA file a non-loopback https origin is
a typed refusal — a named remote host is never trusted through the system
store. Plaintext remote origins stay refused: the server side must either
serve TLS or `--mcp-http-allow-plaintext` explicitly (ADR 0225's residual).
The value names the server's **origin**: the bridge posts to that server's
single `/mcp` endpoint (an empty or root path is normalized onto `/mcp`;
the server answers any other path with 404 `unknown endpoint`). Anything
else is a typed `HTTP_ENDPOINT_INVALID` failure at the first
request; the bridge never silently falls back to spawning a child. With the
loopback forms the check is on the URL text: `localhost` is resolved by the
operating system's resolver, so a host that maps that name off loopback is
outside the bridge's control — the `127.0.0.1` form is the one to use where
that matters. The server side is the `McpHttpBridge`
(`docs/agent/mcp-resources.md` § HTTP 传输): one `/mcp` endpoint, the
session id minted at `initialize` and required afterwards, `DELETE` on
`bridge.stop()`.

When the server was started with `--mcp-http-token-file` (ADR 0222 bearer
auth), export `EXP_RS_MCP_HTTP_TOKEN_FILE` pointing at the same token file
(owner-only `chmod 600`, ≥ 16 bytes, visible ASCII only; one trailing
newline is tolerated):

```bash
export EXP_RS_MCP_HTTP=http://127.0.0.1:53291
export EXP_RS_MCP_HTTP_TOKEN_FILE=~/.exp-rs/mcp.token
```

The client reads the file ONCE at construction, applies the server's byte
contract (≥ 16 bytes, visible ASCII `0x21..0x7E`) and sends `Authorization:
Bearer <token>` on every HTTP request — initialize, requests, and the
stop-time DELETE. A missing, empty or contract-violating file is a typed
`HTTP_ENDPOINT_INVALID` configuration error naming the path only (the
bytes never reach an error message — a CR/LF inside the token would
otherwise make `fetch()` throw with the full `Bearer <secret>` in its
message); a wrong token surfaces the server's `401` as a retryable
`RESTART_FAILED` (the error message carries `HTTP 401`, never the token
bytes). The variable is ignored on the stdio path — the default behavior
is unchanged. Without the variable the bridge sends no `Authorization`
header at all, and a token-gated server answers 401.

Network-posture additions (ADR 0223): the server-side token file may carry
MULTIPLE lines — `<token>` (full) or `<token> <scope>` with scope `full` /
`read-only` — and rotates WITHOUT a server restart (removed tokens keep
working for the server's `--mcp-http-token-grace` seconds, then 401). A
read-only token drives the inspection surface (`tools/list`,
`resources/read`, the allow-listed `spatial:*_inspect` / `list_models`
tools); anything else answers the server's typed JSON-RPC `-32001` error
which the bridge surfaces like any server-originated error while the
session stays usable. The client contract is unchanged: point
`EXP_RS_MCP_HTTP_TOKEN_FILE` at a file containing the ONE token line that
client should present. `pi/test/r48_http_network_posture_e2e.test.mjs`
drives the real entry across scopes, rotation, per-client caps and the
origin-flag refusal (honest skip when the binary is not built).

TLS and push (ADR 0225, tls-and-push track; remote endpoints ADR 0227): point
`EXP_RS_MCP_HTTP` at an `https://` origin to select TLS — loopback origins
need no CA file; a non-loopback origin REQUIRES one (see the accepted forms
above). With https, `EXP_RS_MCP_HTTP_CA_FILE` names a PEM certificate (or
bundle) that becomes the ONLY trust anchor for that endpoint: it is read and
validated ONCE at construction, and a missing or unparseable file is a typed
`HTTP_CA_INVALID` configuration error BEFORE any request leaves the process
— the bridge never falls back to the system store. Server hostname and chain
verification stay on. The transport runs on `node:http`/`node:https` (one
connection per request — no keep-alive pool), so redirects surface as plain
statuses and a pinned CA that does not sign the server certificate is a
typed connection failure.

After the initialize handshake the bridge opens ONE SSE stream per HTTP
session on the same `/mcp` endpoint and parses it with the stdio grammar:
every `notifications/*` frame the server emits is delivered to Pi through
the SAME dispatch path as over stdio (queue cap, drain, handler
containment) — `resources/subscribe` now actually pushes over HTTP. A
dropped stream reconnects with an exponential backoff (250 ms ×2, capped
at 30 s) carrying the last seen event id as `Last-Event-ID`; the server
keeps no backlog, so events emitted during the gap are not replayed. The
channel closes — with no reconnect — when the session ends (DELETE at
`stop()`, a server-side 404, or a re-handshake).
`pi/test/r49_http_tls_push.test.mjs` drives the TLS + push floors against
a fake TLS server and the real `sicnu_geo_rs --mcp-http-tls-*` entry
(honest skip when the binary or the openssl CLI is missing).

Known shape differences over HTTP (all deliberate, documented): a
`bridge.stop()` inside the process-exit hook cannot await the `DELETE`, so
an orphaned loopback session may survive until the server's crash-recovery
rule reaps it (a header-less `initialize` replaces it). Loopback-only is a
**transport invariant**, not just an env check: the `node:http`/`node:https`
transport never follows redirects (node answers them as plain statuses and
the bridge treats a 3xx as a transport failure), so a 307/308 answered by
whatever listens on the loopback port can never forward the request body
elsewhere. Failure
semantics mirror the stdio path's typed contract: a server-originated
JSON-RPC error passes through untyped and keeps the session; a request past
its deadline is `REQUEST_TIMEOUT` and sends `notifications/cancelled`; a
server that went away (connection refused, dropped connection) answers
`CHILD_EXITED` (retryable) and the next request re-initializes — the
lazy-respawn analog. `exprs_status` reports `transport: http|stdio` (and
`details.transport`) so the active transport is observable.
`pi/test/r45_c_http_transport.test.mjs` pins these floors: endpoint parsing,
stdio-unchanged (env unset), HTTP roundtrip + DELETE against a strict
stand-in of the endpoint contract, the four failure semantics, and the real
`--mcp-http 0` entry (honest skip when the binary is not built).

### Compatibility with Pi 1.12.0

The bridge's test-time devDependency (`pi/package.json`) pins the standalone
CLI exactly: `@earendil-works/pi-coding-agent@1.12.0` (npm registry
`dist-tags.latest` at track time, 2026-12-25; `dist.integrity`
`sha512-DI7YaoRnLoudJD1Foj+eN1aqTuXowMkM8Biix+IAstlSNPOMSdcESqQO8/YGLenf/JZOBzt5Cgc4FZs+ZANtXQ==`;
`pi/package-lock.json` is committed so the closure cannot float). 1.12.0 is
a source-compatible release for this extension:

- the extension's single CLI API surface, the optional
  `pi.registerPendingNamespace?.(` declaration, still exists (the optional
  chain keeps ≤1.9 CLIs skipping it silently);
- the `--agent-dir` / `--mode json` / `-e` / `-p` CLI flags the e2e drives
  behave unchanged — `r40_c_agent_dir_isolation` and `r40_c_e2e_pi_1_7`
  carry no version gate and run against 1.12.0 directly, green;
- the pending-namespace lifecycle re-verifies end to end through
  `r46_c_e2e_pi_1_12.test.mjs` (resolved + rejected outcomes) on the real
  CLI with an isolated `PI_CODING_AGENT_DIR`;
- the drift guard (`no_drift.test.mjs`) and the parity/snapshot suites are
  source-pinned and stay green without changes.

The vendored in-product runtime (fragment 1 above) is locked separately
under `vendor/pi/` and is not affected by this devDependency bump.

| Variable | Default | Meaning |
|---|---|---|
| `EXP_RS_MCP_BIN` | auto-detect (`build/sicnu_geo_rs`, `build-dev/…`) | Binary launched with `--mcp` |
| `EXP_RS_MCP_ARGS` | — | Extra CLI args for the server |
| `EXP_RS_TOOL_CATEGORIES` | `meta,spatial,data,temporal,cartography,symbology,workflow,workspace,layout,harness,mission,asset` | Tool prefixes to bridge (case-insensitive). Opt-in families beyond the default: `scientific` (durable scientific agent sessions — `scientific:agent_session` / `scientific:context` / `scientific:capabilities`), and direct algorithm tools `rs,gdal,gdal_tools,otb_tools,qgis_algorithms,opencv,view,raster` (matching the MCP allow-list prefixes). `exprs_status` reports what the current session bridged plus how to opt in. |
| `SICNU_MCP_WORKSPACE` | Pi's working directory | Sandbox root for server file access (default-deny: unset → the directory Pi runs in, or `~/.exp-rs/workspace` when that is `/` or `$HOME`; set `/` to widen deliberately) |
| `SICNU_MODELS_DIR` | `<repo>/models` | Model manifest catalog root |

Tool names are sanitized for provider limits (`rs:spectral_index` →
`exprs_rs_spectral_index`); a mapping table is unnecessary because the
original id is included in each tool description.

## What the external agent gets

- **Discovery**: `exprs_search_algorithms` / `exprs_list_algorithms`
  (catalog sidecars in `data/processing/algorithm_meta/` enrich supported
  algorithms with task/input/output/gpu metadata; coverage is incremental,
  not every catalog entry has one yet).
- **Understanding**: `exprs_spatial_raster_inspect`,
  `exprs_spatial_vector_inspect` (band roles, wavelengths, radiometric
  state, field schemas, sampled features).
- **Planning aid**: `exprs_preflight_algorithm` (schema + grid + RAM
  estimate, no execution).
- **Execution**: `exprs_execute_algorithm` → `execution_id` → poll
  `exprs_get_execution_status` or block in `exprs_wait_for_execution`.
- **Workflows**: `exprs_run_workflow` submits an agent-generated pipeline
  DAG through the Task Center (per-step execution ids, aggregate status via
  `exprs_get_workflow_status`).
- **Scientific sessions (opt-in)**: set
  `EXP_RS_TOOL_CATEGORIES=…,scientific` to bridge
  `exprs_scientific_agent_session` — durable plan→preflight→execute→verify
  sessions over the same production engine the CLI `session` command and the
  desktop Control Center drive (journals, resume, reconcile, typed refusals).
- **Models**: `exprs_spatial_list_models`; `rs:infer` accepts catalog names.
- **Bridge status**: `exprs_status` (always registered) reports live
  connectivity, server generation/protocol, schema-level catalog drift after
  a respawn, rejected name collisions, unmet dependencies, and next actions.

## Knowledge for agents

`knowledge/` holds the task→algorithm selection guide. Pi skills or the
session prompt can point the model at
`pi/knowledge/spatial-algorithm-guide.md` before planning.

## Files

- `product-runtime/` — in-product controlled Pi session, private protocol,
  and checkpoint modules used by the vendored Qt sidecar. See
  `docs/development/pi-product-agent/`.
- `exp-rs-spatial.ts` — the external extension shell (dependency-free
  TypeScript, loaded by a standalone Pi CLI via jiti; no build step). The
  transport lives ONLY in `mcp_bridge.ts` — the shell imports it, and
  `test/no_drift.test.mjs` fails if a second McpBridge copy, constants, or
  teardown hook reappear (Compiler 10.0 drift guard for review findings
  F-PI-1/F-PI-2).
- `mcp_bridge.ts` — the single newline-delimited JSON-RPC transport for the
  external `--mcp` path: lifecycle, cancellation, circuit breaker, and the
  F-PI-1 overflow recovery (a runaway line kills the child so the next
  request lazy-respawns).
- `knowledge/spatial-algorithm-guide.md` — algorithm selection knowledge.
- `roles/` — prompt-only subagent role cards; they are not a second
  execution authority.
