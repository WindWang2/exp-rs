# ADR 0225 — MCP HTTP: in-process TLS and networked notification push

- Status: accepted (2027-01-01)
- Track: mcp-http-tls-and-push-202612 (GOAL 04)
- Extends ADR 0222 / ADR 0223. Both PRs' bodies (#3017, #3024) left two
  follow-up items open: transport encryption (the bearer token rode
  plaintext HTTP — network-boundaries residual R4) and the networked push
  of `notifications/*` (the Pi bridge never opened the spec's GET stream,
  so subscribed HTTP clients only had polling). **The default posture still
  does not move**: with none of the new flags given, the listener stays a
  plain loopback `QTcpServer`, the bridge transport stays `http://`, and
  the bridge opens no new wire shape beyond the SSE channel an HTTP
  session now gets.

## Context

After #3017/#3024 the transport was a "controlled network access" surface,
but two things kept remote product delivery impractical: (a) every token
and every payload was readable on the wire, so non-loopback exposure still
required a reverse proxy; (b) a remote Pi session that subscribed to
`exp-rs://outputs/...` never received `notifications/resources/updated` —
the bridge deliberately opened no SSE channel, so consumers fell back to
2 s polling and missed the push semantics stdio sessions already had.

## Decision

1. **In-process TLS (WP-A).** `--mcp-http-tls-cert <pem>` /
   `--mcp-http-tls-key <pem>` (accepted only as a pair) make the bridge
   serve through `McpHttpTlsServer` (`src/agent/mcp_http_tls.{h,cpp}`):
   accepted descriptors are upgraded to `QSslSocket` in
   `incomingConnection`, and a socket becomes a pending connection ONLY
   after its handshake completes — plaintext clients, failed handshakes
   and stalled handshakes never reach the HTTP parser (each connection is
   aborted; the listener stays up). Policy is fixed, not configurable:
   minimum protocol version TLS 1.2, ALPN advertises `http/1.1` only,
   handshake ceiling 10 s (`mcp_http_limits.h`), no client certificates
   (the bearer token stays the credential). The key file rides the SAME
   owner-only secret-file contract as a token file (a probe local to
   `mcp_http_tls.cpp`, mirroring the token-file rules verbatim — the
   auth core lives in a different link closure, so a cross-library
   call would leave `libsicnu_agent.so` with an unresolvable symbol);
   an expired certificate or a Qt runtime without SSL support
   (`QSslSocket::supportsSsl()` false) refuse the listen typed. A
   key/certificate MISMATCH is not pre-checked at listen time (Qt
   exposes no public-key comparison for a private key); the backend
   rejects it per handshake instead — each connection fails typed and
   the listener stays up. The
   registration line lives in `src/agent/CMakeLists.txt`
   (`sicnu_agent_core`) so `src/app/CMakeLists.txt` stays untouched; the
   symbol reaches the executable and the tests through `sicnu_agent`.

2. **Plaintext non-loopback stays a refusal — with one explicit relief
   valve.** A non-loopback bind without TLS is refused at `listen()` with
   a message naming BOTH remedies (enable TLS, or pass
   `--mcp-http-allow-plaintext`). With the flag the bind proceeds and the
   entry writes one stderr warning line; the flag is the transport's new
   explicit residual (network-boundaries.md), replacing the old "use a
   reverse proxy" wording of R4. **R4 is closed by WP-A**: in-process TLS
   means loopback and LAN deployments no longer need an external
   terminator.

3. **Bridge TLS client (WP-B).** `https://` selects TLS in
   `EXP_RS_MCP_HTTP` (loopback-only rules are scheme-independent — the
   bridge client deliberately still refuses non-loopback endpoints, the
   #3024 recorded limitation stands; **superseded for `https://` with a
   pinned `EXP_RS_MCP_HTTP_CA_FILE` by ADR 0227 Decision 3** — `http://`
   non-loopback stays refused). The transport moved from global
   `fetch` to `node:http`/`node:https` (built-in modules only — global
   fetch cannot take a runtime CA without a third-party dependency; the
   default agent is disabled per request because node's keep-alive pool
   re-raises a server-closed socket as a spurious "socket hang up").
   `EXP_RS_MCP_HTTP_CA_FILE`, when set, supplies the ONLY trust anchor for
   an https endpoint: read and X509-validated once at construction;
   missing or unparseable is a typed `HTTP_CA_INVALID` failure before any
   request leaves the process — never a silent fallback to another store
   for a pin the operator asked for. Leaving the variable unset keeps
   node's standard system-trust validation (rejectUnauthorized stays on);
   an operator who needs pinned trust names the file. Server
   hostname and chain verification stay on (rejectUnauthorized).

4. **Networked push (WP-C).** After the initialize handshake the bridge
   opens ONE GET SSE stream per session on the same endpoint and feeds
   every id-less JSON-RPC frame into `onNotificationFrame` — the exact
   dispatch path stdio uses (queue cap, drain, handler containment). The
   server now emits `id: <n>` per session (monotone, from 1) and accepts
   a reconnecting client's `Last-Event-ID` header verbatim. **The server
   keeps no event backlog**: the header is bookkeeping, not a redelivery
   guarantee — events during a disconnect are not replayed ("不保证补发";
   a reliable backlog would need new server state and is out of scope).
   Drops reconnect with an exponential backoff (250 ms ×2, 30 s cap) and
   close without reconnecting when the session ends (DELETE, 404,
   stop()). Session isolation is unchanged from ADR 0222: one channel per
   session, routed by owning `McpServer` instance.

5. **Behavioral floors.** Without the new flags the wire behavior,
   entry errors and test suites of ADR 0222/0223 stand unchanged
   (`test_mcp_http_bridge` gained one ADDITION-only case for event ids;
   `r45` moved its `https://` wrong-scheme pin to an acceptance assertion
   because WP-B is exactly that semantic change — recorded there).

## Consequences

- A remote product channel needs only a certificate pair: token + TLS in
  one process, no reverse proxy.
- The TLS listener's handshake work happens on the accept thread of the
  Qt event loop — acceptable for the session-scale loads this transport
  targets (handshake ≤ 10 s ceiling, failed hands aborted, not queued).
- Certificates are loaded once per successful `listen()`; rotation is a
  restart (same discipline as the pre-#3024 token file — the bridge's
  token rotation is the exception, not the rule).
- The bridge's SSE channel adds one long-lived loopback connection per
  HTTP session — it consumes one of the connection-table slots and is
  subject to the same per-origin ceilings as any other connection.
