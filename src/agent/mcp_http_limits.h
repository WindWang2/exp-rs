// mcp_http_limits.h — transport and session ceilings for the MCP HTTP
// bridge (GOAL 04 outputs-mcp-http-sessions-auth-202612; network-posture
// additions 202612). Qt-free on purpose: mcp_http_auth.h includes this
// header without dragging any Qt type, so the auth core stays buildable in
// Qt-free contexts.
#pragma once

#include <array>
#include <cstddef>
#include <string_view>

namespace mcphttp
{

/// Session capacity: the default keeps today's single-session posture;
/// the ceiling bounds the per-session McpServer instances (one instance
/// per session, KB-scale state each — DECISIONS D-1) and the session
/// table itself.
constexpr int kMaxSessionsDefault = 1;
constexpr int kMaxSessionsCeiling = 64;

/// Per-session idle ceiling for the multi-session reaper. DECISIONS D-4:
/// the reaper runs only when maxSessions > 1, so the default single-
/// session posture stays byte-identical (today a lone session is never
/// reaped; the header-less initialize replaces an orphaned one).
constexpr long long kSessionIdleTimeoutMs = 30LL * 60 * 1000;

/// Single-request body ceiling (413 past it) — the pre-existing
/// McpHttpBridge::Options::maxBodyBytes default, now named here.
constexpr long long kMaxBodyBytes = 8LL * 1024 * 1024;

/// Request line + headers ceiling (431 past it) — the value moved
/// verbatim from mcp_http_bridge.cpp's anonymous namespace.
constexpr long long kMaxHeaderBytes = 16LL * 1024;

/// Bearer token file contract (DECISIONS D-2): a token shorter than
/// kMinTokenBytes is refused at load; the file itself must be a regular
/// file of at most kMaxTokenFileBytes with owner-only permissions
/// (POSIX). Multi-line files (network-posture track, DECISIONS D-6) carry
/// at most kMaxTokenFileLines token lines.
constexpr std::size_t kMinTokenBytes = 16;
constexpr long long kMaxTokenFileBytes = 4096;
constexpr std::size_t kMaxTokenFileLines = 64;

/// Per-origin connection-slot ceiling (network-posture WP-C, DECISIONS
/// D-3): one origin can hold at most this many of the maxConnections
/// pre-auth slots, so a single host can never occupy the whole accept
/// table for the 30 s header idle window. Half the global table.
constexpr int kMaxConnectionsPerClient = 8;
/// Delay ceiling of the per-origin 401 throttle (network-posture WP-C,
/// DECISIONS D-4): the sequence 0, 100, 200, 400, 800, 1600, 2000, 2000…
/// is monotone non-decreasing and never exceeds 2 seconds.
constexpr long long kAuthThrottleMaxMs = 2000;

/// TLS listener ceilings (mcp-http-tls-and-push-202612, DECISIONS D-2).
/// The handshake timeout bounds one QSslSocket server-side handshake — a
/// client that connects and never progresses must not hold the accept
/// path open indefinitely; expiry aborts only that connection. The PEM
/// ceiling bounds one certificate / private-key file at listen() time.
/// The minimum protocol version is pinned as TLS 1.2 (the name rides in
/// refusal messages); the QSsl enum itself lives in mcp_http_tls.cpp —
/// this header stays Qt-free on purpose.
constexpr int kTlsHandshakeTimeoutMs = 10 * 1000;
constexpr long long kTlsMaxFileBytes = 1LL * 1024 * 1024;
constexpr std::string_view kTlsMinProtocolName = "TLS 1.2";

/// JSON-RPC server-error code answered to a read-only token that names a
/// method or tool outside its allow-list (DECISIONS D-5, revised after
/// review #1: -32000 already carries transport semantics, -32002 is the
/// MCP "not initialized" code, and -32001 is ALREADY TAKEN by the
/// mcp_resources "resource missing" typed errors — nine sites that reach
/// the MCP wire through McpServer::sendError(id, read.errorCode), so a
/// read-only resources/read miss and a refused tools/call would be
/// indistinguishable by code). -32003 is unused repo-wide. The message
/// names the refused item and the words "read-only"; the session stays
/// connected.
constexpr int kReadOnlyToolErrorCode = -32003;

/// Tools a read-only token may call through `tools/call` (GOAL Autonomy
/// default #1). The default list carries ONLY the three tools with a
/// written no-write justification in the track BASELINE (§3: both inspect
/// tools open GDAL datasets read-only; list_models is a pure catalog
/// lookup) — nothing that executes algorithms, exports, displays or
/// submits tasks. Extending this list requires the same kind of evidence.
inline constexpr std::array<std::string_view, 3> kReadOnlyTools = {
    "spatial:raster_inspect",
    "spatial:vector_inspect",
    "spatial:list_models",
};

/// Methods a read-only token may use verbatim (GOAL Autonomy default #1).
/// `tools/call` is additionally reachable for read-only tokens with a
/// per-call filter against kReadOnlyTools (the F1 use case: a second
/// client inspects and reads products without task authority) — the pair
/// is the complete read-only surface; every other method is refused with
/// kReadOnlyToolErrorCode, and every notification is dropped (notifications
/// must not be answered; a dropped lifecycle/cancel notification changes
/// no observable protocol state — m_initialized is set by `initialize`
/// itself, mcp_server.cpp:816).
inline constexpr std::array<std::string_view, 6> kReadOnlyMethods = {
    "initialize",
    "ping",
    "tools/list",
    "resources/list",
    "resources/templates/list",
    "resources/read",
};

} // namespace mcphttp
