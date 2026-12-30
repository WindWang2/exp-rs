# ADR 0223 — MCP HTTP: per-token scopes, no-restart rotation, per-client caps, remote Origin allow-list

- Status: accepted (2026-12-30)
- Track: mcp-http-network-posture-202612 (GOAL 04)
- Extends ADR 0222. Its PR (#3017) recorded four follow-up items as the
  deliberate non-goals of that track: per-token scopes, rotation without
  restart, the non-loopback posture hardening (pre-auth slot DoS surface,
  per-client session caps, 401 throttling) and the remote-browser
  Origin/CORS shape. **The default posture still does not move**: with no
  new flag given, the transport behaves byte-for-byte as ADR 0222 left it
  — loopback bind, no auth, one session, no reaping, the loopback-shaped
  Origin check, `OPTIONS` → 405, and no CORS headers anywhere.

## Context

ADR 0222 made the transport a "controlled network access" surface, but
one token was (a) the full authority — handing generated products to a
second client meant handing out task-submission and file-write rights too;
(b) read once at `listen()` — revocation after a leak required a restart
that kills every session; (c) unthrottled — online token brute-forcing was
free; and (d) one origin could occupy all 16 pre-auth connection slots
(30 s header idle each) and all sessions (the capacity is global), while a
legitimate remote browser client was unconditionally 403'd by the
loopback-shaped Origin allow-list.

## Decision

1. **Per-token scopes (WP-A).** The token file becomes multi-line: one
   token per line, at most 64 lines, each line `<token>` (scope `full`)
   or `<token> <scope>` with the scope keyword exactly `full` or
   `read-only` (case-sensitive). Byte contract, permission contract, byte
   ceiling and single-line semantics are unchanged — a single-line file
   keeps the #3017 behavior verbatim, including the exact refusal wording
   of any non-conforming content (DECISIONS D-9: a clean
   `<token> [full|read-only]` line parses as scoped; anything else falls
   back to the historical whole-content check). The in-memory
   `SICNU_MCP_HTTP_TOKEN` source keeps full scope and never rotates. A
   read-only token may use exactly `initialize`, `ping`, `tools/list`,
   `resources/list`, `resources/templates/list`, `resources/read`, plus
   `tools/call` filtered per call against `mcphttp::kReadOnlyTools`
   (`spatial:raster_inspect`, `spatial:vector_inspect`,
   `spatial:list_models` — the three tools with a written no-write
   justification in the track BASELINE; both inspectors open GDAL
   datasets read-only, the catalog tool is a pure lookup). Everything
   else answers JSON-RPC `-32001` (`kReadOnlyToolErrorCode` — `-32000`
   already carries transport semantics, `-32002` is the MCP
   "not initialized" code) naming the refused item and the words
   "read-only"; **the session stays connected**. Notifications outside
   the surface are dropped (the spec forbids answering them;
   `notifications/initialized` only logs and `m_initialized` is set by
   `initialize` itself, so the lifecycle is unaffected). The gate runs
   before session resolution — a refusal reveals nothing about session
   existence. Scope enforcement lives in the bridge (`dispatchJson`);
   the scope decision lives in the Qt-free auth core
   (`McpHttpAuth::authenticate` returning `{ok, scope}`).

2. **Rotation without restart (WP-B).** The bridge probes the token
   file's (mtime, size) fingerprint when a request arrives, at most once
   per second per origin (the probe is cheap; a full re-read happens only
   on a fingerprint change). The re-read applies the identical file
   contract; a new token is accepted on the very request that noticed
   the change. Tokens REMOVED from the file move into a grace window:
   they keep authenticating with their ORIGINAL scope for
   `--mcp-http-token-grace <seconds>` (default 300; 0 = none), then fail
   with the uniform 401. An unreadable or invalid rewrite (truncated
   file, bad keyword, permissions widened) keeps the previous token set
   in service and logs a warning that names the reason but never the
   bytes. In-memory token sources have no fingerprint and never rotate.
   Rotation is disabled by doing nothing: the default single-token file
   behaves exactly as before.

3. **Per-client limits and 401 throttling (WP-C).**
   - *Per-client session cap*: `--mcp-http-max-sessions-per-client <n>`
     (1..64) bounds how many concurrent sessions ONE origin address may
     hold; each session records the peer address of the connection that
     initialized it. Default 0 = "follow the global capacity" — the
     per-origin check is skipped entirely and the global capacity check
     keeps its exact #3017 shape. Past an explicit per-client cap the
     initialize answers 503 `session capacity reached for this origin`.
   - *Per-origin connection slots*: of the 16 pre-auth connection slots
     (30 s header idle each), one origin can hold at most
     `kMaxConnectionsPerClient = 8`; past it (and past the global table)
     the accept path answers 503 with `Retry-After: 1` and closes. A
     single host can therefore no longer squat the whole accept table —
     the F3 DoS surface is bounded structurally, not by timing.
   - *401 throttle*: the n-th consecutive authentication failure of one
     origin answers after `min(2000, 100·2^(n−2))` ms (n = 1 answers
     immediately — the first-failure wire shape is unchanged); one
     success resets the origin. The delay is COMPUTED from an injected
     clock in the Qt-free `McpHttpThrottle` (unit tests drive the whole
     sequence with fake timestamps) and APPLIED as a queued single-shot
     on the socket — never a blocking sleep, so a throttled origin
     cannot stall the event loop for everyone else (a synchronous sleep
     would turn the throttle into a DoS amplifier). The state table
     bounds itself: entries idle > 60 s are dropped, past 1024 distinct
     origins the table clears (throttling weakens, it never locks a
     legitimate client out). The key is the socket peer address;
     `X-Forwarded-For` and friends are never consulted (the throttle
     cannot be steered through proxy headers), and TCP handshakes make
     source-address spoofing impractical.

4. **Remote Origin allow-list and CORS (WP-D).**
   `--mcp-http-allowed-origin <origin>` (repeatable) accepts exact
   `scheme://host[:port]` serialized origins (printable ASCII, no
   path/query/userinfo/fragment/wildcard, IPv6 bracketed; a value
   violating the shape is a startup refusal). The ENTRY accepts the flag
   only for a non-loopback `--mcp-http-host` WITH a token source — the
   CLI contract stays tight (loopback keeps its fixed origin shape; the
   flag is for remote clients). The BRIDGE additionally refuses an
   allow-list without a token source (a CORS allow-list over an
   unauthenticated endpoint is a meaningless configuration). On the
   wire: a configured allow-list replaces the loopback shape with the
   exact byte comparison of the serialized Origin (RFC 6454 form —
   case-sensitive, no trailing-slash tolerance, no default-port folding,
   `null` never matches); a matched request's responses (POST
   JSON/SSE/DELETE) carry `Access-Control-Allow-Origin: <that origin>`
   and `Vary: Origin`; a non-matching origin keeps the 403 shape with no
   ACAO. CORS preflight (`OPTIONS`) is answered 204 before
   authentication (browser preflights carry no credentials) with
   `Access-Control-Allow-Methods`/`-Headers`/`-Max-Age`. NO response
   ever carries `Access-Control-Allow-Credentials` — credentials ride
   the bearer header, and reflecting them into CORS would hand any
   allow-listed origin's scripts power they do not otherwise have.
   Without the flag every path is byte-identical to ADR 0222.

5. **Where the tests live.** `test_mcp_http_auth` (Qt-free unit: multi-line
   grammar, scope case-sensitivity, line ceiling, table-replacement
   semantics), the new `test_mcp_http_network_posture` (wire: scopes,
   rotation + grace with a real 2 s window, per-client caps on
   `127.0.0.1` vs `127.0.0.2` — the whole 127/8 range is loopback, so
   two origins are simulated with zero exposure — slot 503s +
   `Retry-After`, the fake-clock throttle sequence and its wire
   timing, origin/CORS incl. the no-list default), `test_mcp_http_entry`
   (the flag gates), and `pi/test/r48_http_network_posture_e2e.test.mjs`
   over the real `sicnu_geo_rs --mcp-http` process. All tests stay on
   loopback; none binds a reachable non-loopback address (the #3017 D-16
   discipline).

## Consequences

- The default posture is unchanged and provably so: the pre-existing
  `test_mcp_http_bridge` / `test_mcp_http_auth` / `test_mcp_http_sessions`
  / `test_mcp_http_entry` cases and `pi/test/r45` + `no_drift` pass
  without modification; `test_mcp_http_bridge.cpp` gains only new cases.
- Rotation makes revocation an O(file-edit) operation; the grace window
  trades immediacy for zero-disruption rotation. Operators who need
  instant revocation set `--mcp-http-token-grace 0`.
- The read-only surface is intentionally TINY and closed: extending
  `kReadOnlyTools` requires the same written no-write justification the
  BASELINE table records for the initial three tools.
- Scopes, rotation, throttling and origin matching all live in the
  Qt-free auth core or the bridge's parse/dispatch seams;
  `mcp_server.{h,cpp}` remains untouched (ADR 0222's transport-seam
  principle).
- `docs/security/network-boundaries.md` entry row 16 and the MCP HTTP
  section gain the new caps and flags; residual R4 (plaintext) still
  holds — scopes restrict AUTHORITY, not wire visibility.
- **Shared-address fate (review #2 F1/F2 residual).** The per-origin
  controls (401 throttle, 8 connection slots, per-client session cap,
  rotation-probe pacing) key on the SOCKET PEER ADDRESS. Clients behind
  one reverse proxy share one address and therefore share fate: an
  attacker on the same proxy can inflate the shared 401 throttle
  sequence (soft — one legitimate success resets it) or hold the
  per-client session cap open (hard lockout while it keeps its session
  alive), and an attacker with MANY addresses (a /8 alias pool, a DHCP
  pool) gets fresh throttle budgets per address. This is the same trust
  model as ADR 0222's non-loopback posture (trusted segment / TLS-
  terminating proxy in front); deployment guidance: put the proxy in
  front with ITS own rate limiting, or proxy per client identity.
- **Session ids are the session bearer (review #2 F7 residual).**
  DELETE / GET-SSE / POST resolve sessions by id only — no peer-address
  binding. Any authenticated token that LEARNS another principal's
  session id can end or stream that session. Ids are 256 bits of OS
  entropy and R4 already concedes plaintext transport, so the exposure
  is leak-of-id only; peer-binding would break legitimate reconnects
  and add nothing behind a shared-address proxy.
- **Single-session zombie recovery is scope-blind (review #2 F8
  residual).** With `--mcp-http-max-sessions 1` (the default), any
  header-less `initialize` — including one from a read-only token —
  replaces the lone session (the #3017 crash-recovery shape, kept
  byte-identical). Operators mixing full and read-only tokens should
  set `--mcp-http-max-sessions >= 2` so a viewer cannot evict the
  operator's session.
- Follow-up items that remain out of scope (unchanged from the #3017
  list, narrowed only where this ADR decided them): TLS termination,
  OAuth / MCP Resource Server shape, `resources/subscribe` networked
  push, the Pi default backend flip, and per-token scope propagation
  INTO tool handlers (the bridge gates method/tool names; a tool whose
  write depends on its ARGUMENTS and that is not on the read-only list
  is simply unreachable for read-only tokens).
