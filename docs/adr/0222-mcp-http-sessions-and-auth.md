# ADR 0222 — MCP Streamable HTTP: multiple sessions and bearer auth (opt-in network exposure)

- Status: accepted (2026-12-29)
- Track: outputs-mcp-http-sessions-auth-202612 (GOAL 04)
- Extends ADR 0217 (loopback Streamable HTTP in front of the existing
  server). ADR 0217's Decision 5 recorded — on purpose — that
  "authentication and multi-client sessioning remain out of scope"; the
  phase-5 PR (#3013 follow-ups) named "MCP HTTP 的多会话与鉴权" as the
  follow-up item. This ADR lifts exactly that marker. **The default
  posture does not move**: with no new flag given, today's transport
  behaves byte-for-byte as before.

## Context

The loopback transport (ADR 0217) is hard-shaped for a single user: one
session, one SSE channel, no credential. Two use cases were blocked:

- **Multiple clients sharing one execution authority.** stdio gives each
  Pi session its own process with its own in-memory DataManager and Task
  Center; a second client cannot attach to the same workspace authority.
  HTTP could — but `McpHttpBridge` enforced one session at a time.
- **Networked access to `resources/read` and the tool surface** on a
  machine where the client is not the same user session as the server.

Both require widening the network exposure, so the track constraint is:
**nothing changes unless explicitly enabled** — same listen address, no
auth, one session — and every widening step requires an explicit pair of
configurations (address + credential).

## Decision

1. **Default posture is byte-identical (mission invariant).** No
   `--mcp-http-host` / `--mcp-http-token-file` / `--mcp-http-max-sessions`
   given and no `SICNU_MCP_HTTP_TOKEN` exported → bind `127.0.0.1`, no
   authentication, `maxSessions = 1`, no
   session reaping (zombie recovery stays the header-less-initialize
   replace). The existing bridge/entry tests pass unmodified.

2. **One FRESH McpServer instance per session, destroyed at session end.**
   Sharing one instance is not safe: `m_initialized` is a single boolean
   set at any session's initialize, `m_resourcesSessionId` is one slot the
   transport rebinds per initialize, `m_cancelledRequestTasks` /
   `m_cancelledRequestPipelines` are keyed by raw JSON-RPC id (one
   session's `notifications/cancelled` would cancel another's task), and
   the agent-session executor is a per-instance single slot. The header
   itself anticipates the per-instance model
   ("so two server instances in one process never collide; a multi-session
   transport overrides it per connection via setResourcesSessionId()").
   Instances are NOT recycled across sessions either: the cancel tables
   keep their `rpc id → task` rows until the matching cancel arrives and
   the initialized flag has no reset API, so a recycled instance would let
   one client's stale cancel ids reach the next client's tasks. Each
   session therefore constructs its own instance (KB-scale state, a few
   singleton signal connections) and destroys it when the session ends —
   memory follows CONCURRENT sessions, bounded by `maxSessions`, never the
   number of sessions ever created. The bridge's primary instance
   (`server()`) serves the first session and stays alive afterwards so the
   pointer never dangles; hosts wire dependencies through
   `setServerSetup()`, which is applied to every instance a session
   creates. Process-level authorities (Task Center, AgentServices,
   governance store, DataManager) stay shared ON PURPOSE: that is the "one
   execution authority" the multi-session transport exists to provide.
   `setServerSetup()` re-runs the primary instance's transport activation
   after wiring it: the constructor activates before any DataManager
   exists, so without that re-run the FIRST session would lack the
   DataManager-driven output notifications every later instance gets.

3. **Session table with capacity and idle reaping.** `Mcp-Session-Id` →
   session (server instance + SSE channel + last-activity) in a table
   capped by `--mcp-http-max-sessions <1..64>`, default 1. An initialize
   at capacity answers **503** (`session capacity reached`) — a
   header-less initialize at capacity must not evict a victim; the
   single-session replace-on-orphan rule keeps exactly its historical
   shape (it applies only while exactly one session is live). When
   `maxSessions > 1`, a periodic sweep (a quarter of the idle ceiling,
   clamped to 50 ms..60 s) ends sessions idle longer than
   `idleTimeoutMs` (default 30 min) through the DELETE path (drop
   subscriptions first, R2-11); a session with a request in flight is
   never reaped. Reaping is **off in the default posture**
   so today's never-reaped lone session is unchanged. Each session owns
   at most one SSE stream; notifications route per session (spec: never
   broadcast one message across streams). Dispatches are serialized on the
   bridge thread, and a tool handler may pump events in a nested loop
   (`tool_call_dispatcher`'s await loop), so a request from ANOTHER
   session can arrive while one is dispatching: such requests are
   **deferred** — left buffered on their connection and flushed once the
   dispatch is over — never dropped (the pre-existing reentrancy guard
   aborted them, which under multi-session would have starved the other
   client).

4. **Bearer authentication, opt-in, uniform failure.**
   Exactly one of two sources: `--mcp-http-token-file <path>` or the
   `SICNU_MCP_HTTP_TOKEN` environment variable. Both apply the same byte
   contract: at least 16 bytes, every byte visible ASCII (`0x21..0x7E`) —
   whitespace, CR/LF/NUL and non-ASCII are refused, so a token can never
   forge or break a header value. The file additionally must be a regular
   file ≤ 4096 bytes with **owner-only permissions** on POSIX (any
   group/other bit set is refused — a default-umask 0644 file is rejected;
   Windows checks existence/size only, ACL audit not-executed) and may
   carry one trailing newline. The environment source is the weaker one
   (`/proc/<pid>/environ` is same-user readable) and exists for
   deployments that cannot provision a 0600 file; giving both sources, a
   set-but-empty variable or an empty path are startup usage errors —
   never a silent "auth off". Every request (POST/GET/DELETE) must then
   carry `Authorization: Bearer <token>`; failures answer **one uniform
   401** (`WWW-Authenticate: Bearer`, JSON-RPC -32000 `unauthorized`,
   `Connection: close`) before any other routing decision — missing
   header, duplicate `Authorization` header (request-smuggling shape),
   wrong scheme and wrong token are indistinguishable, and no session
   state is ever touched. The compare is constant-time by construction: a
   single XOR-accumulate loop over the longer operand with the length
   difference folded in — no early exit on content. Tokens never reach
   logs, error responses, or diagnostics (the bundle's `bearer-token` and
   `secret-assignment` redaction rules cover a captured line); there is
   no hot reload: the token is loaded ONCE per successful `listen()`, and
   a second `listen()` on a live listener is refused before anything is
   read or cleared (rotation is a restart; clients re-read at
   construction too).

5. **Binding guard: non-loopback ⇔ token source.** `listen()` refuses a
   non-loopback address unless a token source loaded successfully —
   missing either side is a typed startup failure with the missing item
   named. `0.0.0.0` and `::` are non-loopback (wildcard = exposure, no
   aliasing around the check). Hostnames are **never resolved**: only
   literal IPv4/IPv6 addresses are accepted, which removes the
   resolve-to-loopback rebinding shape entirely. The Origin allow-list
   stays loopback-shaped for browser-form clients (`http://127.0.0.1:<port>`
   / `http://localhost:<port>`); non-browser clients send no Origin and
   are gated by the token instead.

6. **Client side.** The Pi bridge reads `EXP_RS_MCP_HTTP_TOKEN_FILE`
   once at construction, trims one trailing newline and applies the same
   byte contract (visible ASCII, ≥ 16 bytes) before anything leaves the
   process — a violating file is a typed `HTTP_ENDPOINT_INVALID`
   configuration error naming the path only, because handing such a value
   to `fetch()` would throw a `TypeError` whose message embeds the full
   `Bearer <secret>`. With a valid token it sends the header on every
   HTTP call including the stop-time DELETE. stdio ignores the variable —
   the default path is untouched. The transport stays ONE implementation
   (`pi/test/no_drift.test.mjs`).

7. **No TLS in this boundary.** The transport is plaintext HTTP; the
   bearer token is a credential visible on the wire between client and
   server. Network exposure therefore means: loopback (no token needed),
   or a trusted L2 segment / reverse proxy that terminates TLS in front
   of this listener. TLS termination, OAuth-style authorization and
   `resources/subscribe` networked push stay follow-up items (recorded in
   `docs/security/network-boundaries.md` row 16 and the track PR's
   后续项).

## Consequences

- `docs/security/network-boundaries.md` gains the inbound-listener row
  (policy: loopback by default; non-loopback only with a bearer token;
  caps: 8 MiB body / 16 KiB headers / 16 connections / sessions ≤
  max-sessions / 4 MiB SSE backlog / 4 KiB token file).
- One uniform 401 (no cause distinction) plus the pre-existing session
  400/404 shapes keep the response surface oracle-free: an unauthenticated
  peer learns only "401", never which session ids exist.
- Token rotation is a restart on both sides; a reaped session behaves
  exactly like a DELETE'd one (404 → client re-initializes per spec).
- One fresh instance per session makes the bridge's memory grow with
  CONCURRENT sessions (KB-scale per instance, bounded at 64), never with
  the number of sessions ever created; the per-initialize cost is one
  `McpServer` construction (a few singleton signal connections).
- Tests: `test_mcp_http_auth` (unit contract incl. the byte contract and a
  timing-distribution bound), `test_mcp_http_sessions` (isolation,
  capacity, reaping, DELETE isolation, cross-session deferral),
  `test_mcp_http_bridge` `[auth]` cases (401 envelope, canary
  non-disclosure, bundle redaction, no-reload re-listen, in-memory token,
  TEST-NET binding guard), `test_mcp_http_entry` (startup guard and both
  token sources e2e), `pi/test/r47_http_auth.test.mjs` (client contract +
  real entry e2e), r45/no_drift unchanged. No test ever binds a reachable
  non-loopback address (the guard is exercised on RFC 5737/3849
  documentation addresses).
