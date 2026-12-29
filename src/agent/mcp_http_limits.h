// mcp_http_limits.h — transport and session ceilings for the MCP HTTP
// bridge (GOAL 04 outputs-mcp-http-sessions-auth-202612). Qt-free on
// purpose: mcp_http_auth.h includes this header without dragging any Qt
// type, so the auth core stays buildable in Qt-free contexts.
#pragma once

#include <cstddef>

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
/// (POSIX).
constexpr std::size_t kMinTokenBytes = 16;
constexpr long long kMaxTokenFileBytes = 4096;

} // namespace mcphttp
