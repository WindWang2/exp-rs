# Network boundaries — entry points, policies and caps

Scope: every first-party entry point that can reach the network on behalf of
user-controlled input, the policy it enforces, and the hard limits it applies.
This document is the review surface for the network-boundary cluster of the
2026-12 OCR deep audit (index issue #2861); fixes marked (this track) land in
the `security-network-and-credentials-202612` PR, fixes marked (#2863/#2864)
live in the open stacked PRs.

Enforcement philosophy:

* **Deny-by-default for private space.** Literal loopback / RFC 1918 / CGNAT /
  link-local / cloud-metadata targets (and well-known names for them) are
  refused before any socket is opened. Hostnames resolve and fail closed: a
  name that cannot be proven public is treated as private (`#1941`).
* **Limits bind at the receive stage.** A response byte budget that runs only
  after the transport buffered the whole answer is not a memory boundary
  (#2778); every cap below is enforced while bytes are still arriving or
  before parsing work starts.
* **Credentials never cross origins.** A manual redirect re-applies Basic /
  authcfg credentials only when scheme, host and effective port all match the
  original authority (#2844/#2753).
* **One redaction implementation.** `sicnu::url::redact()` (alias of
  `ResourceUri::display()`) renders any URL that leaves the process: scheme,
  host and path stay readable; userinfo becomes `user:***` / `***`;
  credential-shaped query values become `key=***`. Local paths pass through
  byte-for-byte.

## Entry-point table

| # | Entry point | Code | Scheme / target policy | Byte / complexity caps | Track |
| --- | --- | --- | --- | --- | --- |
| 1 | GDAL raster safe-open gate | `src/data/providers/gdal_raster_source_provider.cpp` | Composite VSI spellings are unwrapped to the innermost http(s) payload — including GDAL's option form `/vsicurl?url=…` and any nesting depth; a residual `/vsi…` spelling past the unwrap bound (8 wrappers) is REFUSED fail-closed, never raw-opened. `offline::isPrivateHost` runs on the unwrapped URL — nested `/vsizip//vsicurl/http://…` cannot bypass the private-host check (was: outermost spelling only, #2790). The private refusal is UNCONDITIONAL (no `SICNU_ALLOW_PRIVATE_NETWORK` escape at this entry — see residual R2). `/vsirangecache/`-wrapped spellings reassemble as the guarded `/vsirangecache/<url>` path without double wrapping. With the process policy engaged, the open rides `safeRemoteRasterPath` only | — | this track |
| 2 | Safe remote open contract | `src/geospatial/remote/safe_remote_open.cpp` | http(s)-only (`ResourceKind::RemoteHttp`) → offline gate → private-host gate (resolving, blocking `getaddrinfo`, fail-closed; NOT DNS-free — GUI paths stay lookup-free only because entry 1 defers them off the app thread) → guarded transport gate; `/vsicurl_streaming/` spellings are normalized to the bare URL before the contract runs (was: verbatim → `scheme_refused` for every public streaming raster, #2791) | — | this track |
| 3 | `httpFetch*` (CPL transport) | `src/geospatial/remote/http_fetch.cpp` | remote-spelling admission + offline gate before dispatch | `MAX_FILE_SIZE` hint + streaming write callback (`CPLHTTPFetchEx`): the transfer ABORTS at the budget (default 8 MiB) — peak memory ≤ budget + one chunk. Was: budget applied after CPL buffered `pabyData` and the layer copied it (#2778) | this track |
| 4 | `httpFetch*` (guarded transport) | `src/geospatial/remote/http_fetch.cpp` (`guardedFetchImpl`) | per-hop egress policy, redirect guard, DNS pinning when a caller declares `redirectGuard` | `guardedBodySink` aborts at the budget (pre-existing) | pre-existing |
| 5 | WMS GetCapabilities download | `src/providers/wms/qgswmscapabilities.cpp` | — | 8 MiB receive-stage cap: reply read buffer capped at the limit, `downloadProgress` aborts once the answer grows past it (typed limit error), an announced `Content-Length` over the limit is refused without buffering. Was: unbounded `readAll()` on success AND error bodies (#2779) | this track |
| 6 | WMS manual redirects (capabilities / tiles / legend / identify) | `qgswmscapabilities.cpp`, `qgswmsprovider.cpp` | Authorization and authcfg re-application only when the redirect target matches scheme+host+effective port of the ORIGINAL authority — every site anchors on the chain origin (capabilities: `mBaseUrl`; GetFeatureInfo: the origin URL carried on the request and propagated across hops; tile hop: the `TileUrl` attribute; retry: `TileUrl`; legend: `mInitialUrl`), so a second attacker-side hop cannot re-enable credentials (`wmsRedirectSameOrigin` / #2863's capabilities guard); cross-origin hops are followed unauthenticated with a log line. Covers the capabilities hop (#2753, PR #2863), the GetFeatureInfo hop, the tile hop + its retry path, and the legend `startUrl` chain (was: unconditional re-auth → credential replay to the redirect target, #2844) | — | this track |
| 7 | RemoteMap registration probe (transport) | `src/app/display/network_probe.cpp` | http(s)-only + non-resolving private/metadata refusal (`isPrivateHostNonResolving`, GUI-thread safe; `SICNU_REMOTEMAP_ALLOW_PRIVATE` opt-out for intranet labs) | receive-stage byte cap | #2864 (deferred-owned-by-2864 for the receive half; this track owns the parse half) |
| 8 | RemoteMap capabilities parsing | `src/app/display/remote_map_capabilities_parser.cpp` | DOCTYPE/ENTITY refusal — WMS/WMTS capabilities never legitimately carry a DTD (entity expansion = XML bomb) | body ≤ 8 MiB before `QDomDocument::setContent`; DOM nesting depth ≤ 64 (iterative check run AFTER the parse — it bounds consumer traversal, not parser memory; parser memory is bounded by the 8 MiB body cap plus Qt's parser limits). Was: full buffer → DOM, no gates (#2846) | this track |
| 9 | WMS-T / WMTS parsing hardening | `src/providers/wms/qgswmsprovider.cpp` | WMS-T `time` accepts the single-instant form (start == end) instead of an out-of-bounds `at(1)` (#2780); a TileMatrixSet with zero tile matrices is rejected at construction, and `sample()` / `identify()` keep release-safe guards (#2781) | — | this track |
| 10 | Probe output serialization (`io:probe`, CLI) | `src/geospatial/probe/probe.cpp` | `ProbeResult::toJson()` renders `path` / `display_path` through `sicnu::url::redact()` — token-only userinfo and presigned queries are masked; local paths verbatim (was: `withoutUrlCredentials` handled only `user:password@`, #2776) | — | this track |
| 11 | Persisted canonical sources (governance SQLite) | `src/data/governance/workspace_service.cpp` | `source_key` / `canonical_source` are persisted redacted — presigned URLs never reach the database. Redaction is deterministic, so catalog dedup still collapses re-signed URLs of the same material. The in-memory snapshot keeps the openable raw locator | — | this track |
| 12 | Reproduction bundle (`inputs.json`) | `src/data/governance/repro_bundle.cpp` | `locator` is written redacted — bundles are shareable artifacts (was: raw signed URL, #2849) | — | this track |
| 13 | COG batch / remote reports | `src/geospatial/cog/cog_batch.cpp`, `cog_remote.cpp` | report export uses `ResourceUri::display()` (was: raw URL, #2850) | — | PR #2864 |
| 17 | WMS GetMap / GetFeatureInfo response bodies | `src/providers/wms/qgswmsprovider.cpp` | — | GetMap: DERIVED receive-stage cap (ADR 0224 #3) — `w×h×4×2` of the target image with the #2845 fixed 256 MiB as the floor, `abort()` beyond it; GetFeatureInfo: fixed 64 MiB receive cap (was: the last uncapped WMS surface), read buffer capped + progress abort + typed log line naming the cap, wired on the initial reply AND every redirect hop. GetLegend keeps its fixed 16 MiB cap (#2845); the GetTile receive cap lives in the shared tile download manager (`src/core/qgstiledownloadmanager.cpp`, 64 MiB) | ADR 0224 (EN-20-F11) |
| 14 | ops session channel autonomy gate | `src/agent_ops/operations_coordinator.cpp` | the wire `domain` (and its `"research"` default — both model-reachable) never scopes the gate: the channel has no teacher credential, so its callers stay on the research surface; the policy comes from an explicitly injected `Dependencies::autonomyPolicy` or, when untouched, from the installed course policy in `AutonomyPolicyHolder` (was: frozen research-default policy + wire domain — a lab student could re-scope out of the structural rule, #2760) | — | this track |
| 15 | Harness execution gate (reference implementation) | `src/agent/harness/plan_tools.cpp` (`decideToolExecutionImpl`) | role normalized + teacher credential required; domain host-derived; policy = course layer + credentialed session/labspec layers | — | pre-existing |
| 16 | MCP HTTP listener (INBOUND) | `src/agent/mcp_http_bridge.cpp` (+ `mcp_http_auth.cpp`) | The only inbound listener in the table. Binds `127.0.0.1` BY DEFAULT; a non-loopback binding is accepted ONLY with a loaded bearer-token source (`--mcp-http-token-file` / `SICNU_MCP_HTTP_TOKEN` ⇄ address guard in `listen()`, typed startup failure either way). Hostnames are never resolved (literal IPv4/IPv6 only — a resolve-to-loopback rebinding shape cannot form); `0.0.0.0` / `::` count as non-loopback. Origin header validated per the MCP spec MUST — with `--mcp-http-allowed-origin` (non-loopback + token only) the check is an exact serialized-origin allow-list answering CORS headers (never `Allow-Credentials`), otherwise the fixed loopback shape. `Authorization: Bearer` enforced on every request when configured (uniform 401, constant-time compare, duplicate `Authorization` refused); per-token scopes (`read-only` = fixed six methods + inspection-tool `tools/call`, typed `-32003` refusals — `-32001` is taken by the session-not-initialized error); token files rotate WITHOUT restart (mtime/size probe ≤ 1/s per origin; removed tokens keep a configurable grace, then 401); consecutive 401s per origin throttle 0..2000 ms; per-client session ceiling and per-origin connection slots (503 + `Retry-After`); the token never reaches logs or error bodies. Transport encryption is IN-PROCESS since ADR 0225: `--mcp-http-tls-cert <pem>` + `--mcp-http-tls-key <pem>` (pair; key file under the token-file permission contract; min TLS 1.2; ALPN `http/1.1`; 10 s handshake ceiling; plaintext clients and failed handshakes are aborted per connection, never reach the HTTP parser). A non-loopback bind WITHOUT TLS refuses at startup unless `--mcp-http-allow-plaintext` is given explicitly (one stderr warning line with it — the explicit residual replacing old R4). Two adjacent residuals are registered with that refusal: hosts with the `ip_nonlocal_bind` sysctl can bind UNCONFIGURED addresses, which slips past the bindability prediction the guard uses (the token guard still applies there, and the OS bind succeeds silently — DECISIONS D-5); IPv4-mapped IPv6 forms (`::ffff:a.b.c.d`) are decoded before the guard judges them, so they cannot slip past as "not a wildcard, not a local address". The SSE stream carries per-session monotone `id:`s and accepts `Last-Event-ID` verbatim, with NO backlog (no replay). Full posture: section below | 8 MiB body (413); 16 KiB headers (431); 16 concurrent connections (503 + `Retry-After`), ≤ 8 per origin; sessions ≤ `--mcp-http-max-sessions` (1..64, default 1) and ≤ `--mcp-http-max-sessions-per-client` per origin when set (both 503); SSE server backlog 4 MiB; TLS: PEM files ≤ 1 MiB each + key owner-only permissions + handshake ≤ 10 s; token file ≤ 4 KiB + owner-only permissions + ≤ 64 lines + ≥ 16 bytes/token | outputs-mcp-http-sessions-auth-202612 (ADR 0222) + mcp-http-network-posture-202612 (ADR 0223) + mcp-http-tls-and-push-202612 (ADR 0225) |

## MCP HTTP transport (inbound listener — entry 16, ADR 0222)

**Threat model.** The MCP endpoint is an *execution authority*: tools run
processing, read and write the workspace and publish outputs. Whoever can
reach the listener and pass its gate drives that authority. Vectors:
(a) other hosts on the segment once the listener binds a non-loopback
address; (b) DNS rebinding — a web page in the user's browser resolving a
name to `127.0.0.1` and POSTing to the loopback listener (the Origin
allow-list is the spec's MUST-level defense; non-browser clients send no
Origin and are covered by (a) and the token instead); (c) session-id
guessing or fixation — ids are 256 bits of OS entropy, bound to one
`McpServer` instance each, required on every request (400 missing / 404
unknown); (d) credential theft — the bearer token rides plaintext HTTP;
(e) resource exhaustion — the body / header / connection / session caps
in row 16.

**Default posture (no flags).** `--mcp-http <port>` binds `127.0.0.1`,
answers without authentication, holds ONE session and never reaps it (a
header-less `initialize` replaces an orphaned one). Same-user local
processes can drive the endpoint — the historical loopback single-user
posture; ADR 0222 leaves it byte-identical.

**Enabling network access — do ALL of:**

1. Create an owner-only token file (`umask 077 && openssl rand -hex 32 >
   ~/.exp-rs/mcp.token`, i.e. `chmod 600`, ≥ 16 bytes) and pass
   `--mcp-http-token-file` (or export `SICNU_MCP_HTTP_TOKEN` — same
   contract, weaker because `/proc/<pid>/environ` is same-user readable).
   A non-loopback `--mcp-http-host` without a token source is refused at
   startup and names the missing item; a token on loopback is legal and
   simply turns auth on locally.
2. Bind a SPECIFIC interface address (`--mcp-http-host 192.168.1.10`), not
   `0.0.0.0` / `::`; hostnames are refused outright (never resolved).
3. (ADR 0225 — residual R4 CLOSED) Prefer in-process TLS: give
   `--mcp-http-tls-cert <pem>` + `--mcp-http-tls-key <pem>` (PEM pair, key
   file under the same owner-only rule as a token file, minimum TLS 1.2,
   ALPN `http/1.1`, 10 s handshake ceiling — failed handshakes are
   aborted per connection). Without TLS, anything beyond a trusted L2
   segment still needs an SSH tunnel — the token is wire-visible, and a
   non-loopback plaintext bind now REFUSES at startup unless
   `--mcp-http-allow-plaintext` is given explicitly (the new explicit
   residual; the entry writes one stderr warning line when it is).
4. Set `--mcp-http-max-sessions` to the number of concurrent clients you
   actually have; idle sessions are reaped after 30 min only when > 1.
5. Treat the token like a password: rotation no longer needs a restart
   (ADR 0223) — edit the token file and the server re-reads it (probed at
   most once per origin per second; removed tokens keep authenticating
   for `--mcp-http-token-grace` seconds, default 300, then 401). It never
   appears in logs, error responses or diagnostic bundles (the bundle's
   `bearer-token` and `secret-assignment` redaction rules cover a log
   line that ever carried one).
6. (ADR 0223) Hand VIEW-ONLY clients a `read-only` token: append
   `<token> read-only` lines to the token file — the fixed surface
   (initialize / ping / tools/list / resources/*) plus the allow-listed
   inspection tools; everything else answers typed `-32001` and the
   session survives.
7. (ADR 0223) For browser-form clients on a remote bind, pass
   `--mcp-http-allowed-origin <scheme://host[:port]>` per client origin
   (exact matches; preflight answered; no `Allow-Credentials`). The flag
   is refused on loopback or tokenless starts.

## Process-level layers (defense in depth)

* **Process private-network blocking** (`engageProcessPrivateNetworkBlocking`,
  `src/geospatial/remote/process_network_policy.cpp`): wraps the `/vsicurl/`
  and `/vsicurl_streaming/` VSI handlers and installs a process-wide
  `CPLHTTPSetFetchCallback` guard consulted by every GDAL thread. Desktop and
  CLI engage it at startup; `SICNU_ALLOW_PRIVATE_NETWORK` disables it
  explicitly for intranet deployments (the only sanctioned opt-out; there is
  no weak default).
* **Range cache guarded transport** (`RemoteRangeCache`): when installed, VSI
  fetches ride the guarded handler with per-hop policy and DNS pinning.

## Opt-in switches (existing; no new ones)

| Switch | Effect |
| --- | --- |
| `SICNU_ALLOW_PRIVATE_NETWORK` | disables the process private-network blocking for intranet deployments (`src/app/main.cpp`) |
| `SICNU_BLOCK_PRIVATE_NETWORKS` | library-level equivalent of the process flag (`offline_gate.cpp`) |
| `SICNU_STAC_ALLOW_PRIVATE` | STAC client's explicit private-target opt-out |
| `SICNU_COG_ALLOW_PRIVATE` | COG validation's explicit private-target opt-out |
| `SICNU_REMOTEMAP_ALLOW_PRIVATE` | RemoteMap registration probe opt-out (PR #2864) |
| `SICNU_OFFLINE` / `--offline` | refuse every remote target with a typed error |

## Historical credential detection & cleanup (#2849)

Redaction starts with this track; stores written by older builds may already
contain presigned locators. They stay FUNCTIONAL until their signature
expires, but any copy of the database, backup or bundle leaks the token.

Detect — governance store (`gov.db`):

```sql
-- presigned AWS S3 locators
SELECT asset_id, canonical_source FROM assets
  WHERE canonical_source LIKE '%X-Amz-Signature=%'
     OR source_key LIKE '%X-Amz-Signature=%';
-- userinfo-bearing locators (token-only or user:pass)
SELECT asset_id, canonical_source FROM assets
  WHERE canonical_source GLOB '*://*@*';
```

Detect — reproduction bundles and logs:

```sh
grep -rlE 'X-Amz-(Signature|Credential)=' <bundle-dir>       # inputs.json et al.
grep -rlE '://[^/@]+@' <project-dir> --include='*.json'      # userinfo forms
```

Cleanup:

```sql
-- treat the token as COMPROMISED and revoke it at the issuer (S3: rotate the
-- signing key / invalidate via the bucket policy); then scrub the stores:
UPDATE assets
   SET canonical_source = 'REDACTED:re-sign-required',
       source_key       = substr(source_key, 1, instr(source_key, '|'))
                          || 'REDACTED:re-sign-required'
 WHERE canonical_source LIKE '%X-Amz-Signature=%';
DELETE FROM assets
 WHERE canonical_source GLOB '*://*@*';  -- token-userinfo rows carry no other identity
```

Then re-export any reproduction bundle produced before the cleanup (its
`inputs.json` is a copy — deletion of the store row does not scrub exported
bundles).

## Known residuals

* **MCP HTTP shared-address fate (ADR 0223):** the listener's per-origin
  controls (401 throttle, ≤ 8 connection slots, per-client session cap,
  token-probe pacing) key on the socket peer address. Clients behind one
  reverse proxy share one address and share fate — an attacker on the
  same proxy can inflate the shared throttle sequence or hold the
  per-client session cap open, and an attacker with many source
  addresses gets fresh budgets per address. Deploy the proxy with its
  own rate limiting / per-client identity in front (entry 16).

* `network_probe.cpp`'s receive-stage byte cap for the RemoteMap probe is
  owned by open PR #2864 (the parse-side gates of entry 8 land in this track).
* The mirror index (`src/geospatial/fabric/mirror.cpp`) keys on the
  credential-stripped identity URL (`remoteIdentityUrlBasis`), and open PR
  #2863 owns its remaining surface — no raw-URL persistence there.
* GDAL follows redirects unconditionally inside `CPLHTTPFetch` (documented in
  `http_fetch.cpp`'s header comment, #1456); egress-sensitive callers must use
  the guarded transport (entry 4).
* **R1 — check-then-fetch rebinding on the policy-off path (entry 1):**
  `offline::isPrivateHost` resolves at gate time and `GDALOpen` resolves
  again at fetch time; without the guarded transport's DNS pinning a DNS
  rebinding window remains for library callers that never engage
  `SICNU_BLOCK_PRIVATE_NETWORKS` / the range cache. Desktop and CLI always
  engage the guarded path. Multi-A records are safe (any private record →
  refuse).
* **R2 — no private-URL opt-out at entries 1/2:** the private/loopback
  refusal in the GDAL safe-open gate and in `safeRemoteRasterPath` step 3 is
  unconditional; `SICNU_ALLOW_PRIVATE_NETWORK` /
  `SICNU_BLOCK_PRIVATE_NETWORKS` do NOT open these entries for intranet
  raster URLs (the switches scope the process-level layer and the guarded
  transport, not the always-on target refusal). Intranet deployments serving
  private raster URLs over http need a DNS name that does not resolve
  private, or the range-cache handler's own config gate; changing the
  always-on refusal is a deliberate non-goal of this track.
* **R3 — depth gate ordering (entry 8):** the DOM depth check runs after
  `QDomDocument::setContent` has built the tree; the 8 MiB body cap and
  Qt's parser limits bound parser memory, the depth gate bounds what a
  consumer will traverse. A streaming pre-parse depth gate would need a
  non-QDom parser and is a non-goal of this track.
* **R4 — CLOSED by ADR 0225 (tls-and-push track, 2027-01-01):** the MCP
  HTTP listener serves TLS in-process (`--mcp-http-tls-cert/key` →
  `McpHttpTlsServer`: min TLS 1.2, ALPN `http/1.1`, 10 s handshake
  ceiling, key file under the token-file permission contract, expired
  certificates and SSL-less Qt runtimes refuse the start). The residual
  that REPLACES it: `--mcp-http-allow-plaintext` is an explicit opt-in
  that permits a non-loopback plaintext bind (typed refusal without it;
  one stderr warning line with it) — wire visibility of tokens and
  payloads applies exactly when that flag is given. The server→client
  SSE stream now carries per-session monotone event `id:`s and accepts a
  reconnecting client's `Last-Event-ID` verbatim; the transport keeps NO
  event backlog, so events during a disconnect are not replayed (the
  header is bookkeeping, not a redelivery guarantee — "不保证补发").
  OAuth-style authorization remains a follow-up track (unchanged).
* **ADR 0227 (headless-execution track, 2027-01) — the BRIDGE side accepts
  remote endpoints under the same trust discipline:** `EXP_RS_MCP_HTTP`
  (`pi/mcp_bridge.ts` `parseHttpEndpoint`) keeps `http://` loopback-only,
  while a non-loopback `https://` origin is accepted ONLY when
  `EXP_RS_MCP_HTTP_CA_FILE` names a parseable PEM anchor (read and
  validated once at construction; missing/unparseable stays the typed
  `HTTP_CA_INVALID` with zero requests). The pinned CA is what makes a
  named remote host acceptable — hostname/chain verification ride
  node:https' defaults, nothing is allow-listed, and a non-loopback https
  WITHOUT the CA file is a typed refusal (never system trust). Plaintext
  remote origins stay refused (the server must serve TLS or explicitly
  `--mcp-http-allow-plaintext`). The acceptance-matrix row
  `mcp_http_headless_execution` pins the wire behavior.
