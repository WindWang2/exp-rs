// mcp_http_auth.h — Qt-free bearer-token core for the MCP HTTP transport
// (GOAL 04 WP-A; ADR 0222; network-posture additions 202612). Token
// sources: a runtime-specified file — the server entry's file source
// (`--mcp-http-token-file`, DECISIONS D-2) — loaded via loadFromFile, or
// an in-memory token (the entry's SICNU_MCP_HTTP_TOKEN source) installed
// via installToken. Both apply the same byte contract; a file may carry
// up to kMaxTokenFileLines tokens, one per line, each with an optional
// trailing scope keyword (`full`, the default, or `read-only` — DECISIONS
// D-6 of mcp-http-network-posture-202612). The comparison walks
// straight-line paths over every entry regardless of where the first
// differing byte sits; error strings name the source and the reason and
// never echo token bytes.
#pragma once

#include <cstddef>
#include <string>
#include <unordered_map>
#include <vector>

namespace mcphttp
{

/// Authority carried by one token (network-posture track, GOAL WP-A).
/// Full = the historical single-token posture (everything a valid request
/// may do). ReadOnly = the fixed six-method surface plus tools/call
/// filtered against mcphttp::kReadOnlyTools (mcp_http_limits.h).
enum class Scope
{
    Full,
    ReadOnly,
};

/// Per-origin 401 throttle (network-posture WP-C, DECISIONS D-4): the
/// delay before answering the n-th CONSECUTIVE authentication failure of
/// one origin is min(2000, 100·2^(n−2)) ms for n ≥ 2 (n = 1 answers
/// immediately) — monotone non-decreasing, capped at
/// kAuthThrottleMaxMs. A successful authentication clears the origin's
/// counter. The clock is injected by the caller (the bridge passes its
/// monotonic QElapsedTimer value; unit tests pass fake values, which is
/// the gate-4 "fake clock" assertion point). Keyed by socket peer
/// address — X-Forwarded-For and friends are never consulted, so the
/// throttle cannot be steered through proxy headers; TCP handshakes make
/// source-address spoofing impractical.
class McpHttpThrottle
{
public:
    /// Registers one failure of @p peer at monotonic @p nowMs and returns
    /// the delay (ms) the caller must wait before answering it.
    long long authFailureDelayMs( const std::string &peer, long long nowMs );
    /// Clears @p peer's failure counter (a successful authentication).
    void authSucceeded( const std::string &peer );

private:
    struct FailureState
    {
        long long lastFailureMs = -1;
        int consecutive = 0;
    };
    /// Bounds the per-origin table: runs only past a hard 1024-origin
    /// ceiling — entries idle beyond 60 s are dropped then, and a table
    /// still over the ceiling clears (a cleared origin simply restarts
    /// its sequence). Below the ceiling nothing is pruned: per-origin
    /// state is three small fields and origins are bounded by the
    /// connection table anyway.
    void prune( long long nowMs );

    std::unordered_map<std::string, FailureState> m_states;
};

class McpHttpAuth
{
public:
    struct LoadResult
    {
        bool ok = false;
        std::string error; // source + reason; never contains token bytes
    };

    /// Outcome of matching one presented bearer value against the token
    /// table: ok = some entry matched in full, scope = that entry's scope.
    struct AuthResult
    {
        bool ok = false;
        Scope scope = Scope::Full;
    };

    /// Cheap identity of the file behind the last successful loadFromFile
    /// (network-posture WP-B): the fingerprint the rotation probe diffs
    /// against. valid() is false for in-memory sources (no file, never
    /// rotates).
    struct FileIdentity
    {
        /// Nanosecond-resolution mtime (POSIX st_mtim; Windows FILETIME
        /// 100 ns ticks) — a same-size rewrite inside one second must
        /// still change the fingerprint (review #2 F4).
        long long mtimeSeconds = -1;
        long long sizeBytes = -1;
        bool valid() const { return mtimeSeconds >= 0; }
    };

    /// Rotation probe outcome (network-posture WP-B, DECISIONS D-6).
    enum class ReloadOutcome
    {
        Unchanged,     // fingerprint identical — nothing was re-read
        Reloaded,      // new table installed; rotated-away tokens moved
                       // into the grace window
        SourceInvalid, // stat/read/parse failed — previous table KEPT,
                       // @p error carries the reason (never token bytes)
    };

    /// Grace period for tokens rotated away by a reload (default
    /// 300 000 ms; 0 = a rotated-away token dies on the next request).
    void setGracePeriodMs( long long graceMs ) { m_graceMs = graceMs; }

    /// Token file contract (DECISIONS D-2, extended for scopes): a regular
    /// file of at most kMaxTokenFileBytes, owner-only permissions on POSIX
    /// (any group/other bit set is refused — a 0644 default-umask file is
    /// deliberately rejected; Windows checks existence/size only, ACL
    /// audit not-executed). Content: one token per line, at most
    /// kMaxTokenFileLines lines; each line is `<token>` (scope Full) or
    /// `<token> <scope>` with scope exactly "full" or "read-only"
    /// (case-sensitive); every line must satisfy the byte contract of
    /// installToken; empty lines, duplicate tokens and unknown scope
    /// keywords refuse the whole load. Exactly one trailing "\n" or
    /// "\r\n" at end-of-file is tolerated (per-line "\r" tolerated for
    /// CRLF files). No hot reload at this layer: the file is read at
    /// listen() time (the bridge's rotation check re-reads it — network-
    /// posture WP-B).
    LoadResult loadFromFile( const std::string &path );

    /// Installs a single in-memory token after applying the byte contract:
    /// at least kMinTokenBytes, every byte visible ASCII (0x21..0x7E — the
    /// same alphabet the MCP spec reserves for session ids; whitespace,
    /// CR/LF/NUL and non-ASCII are refused, so a token can never forge or
    /// break an HTTP header). The installed scope is Full (the entry's
    /// SICNU_MCP_HTTP_TOKEN keeps its historical single-full-token
    /// semantics verbatim). @p origin names the source in the error (a
    /// path, an environment variable name); it is echoed, the token is
    /// not.
    LoadResult installToken( const std::string &token, const std::string &origin );

    /// True when at least one usable token is loaded.
    bool enabled() const;

    /// Constant-time comparison (DECISIONS D-3): the loop runs over each
    /// entry's longer operand length only, XOR-accumulates every byte pair
    /// and folds the length difference into the accumulator, so the path
    /// and iteration count depend on the token LENGTHS and the (public)
    /// entry count, never on where the first differing byte sits. False
    /// unless enabled AND every byte of some entry matches.
    bool tokenMatches( const std::string &presented ) const;

    /// tokenMatches plus the matched entry's authority scope (the bridge
    /// stores it on the connection and gates the read-only surface with
    /// it). All entries are always walked — no early exit on a match.
    /// @p nowMs drives the grace window of rotated-away tokens (network-
    /// posture WP-B): a revoked entry matches only while
    /// nowMs < revokedAtMs + graceMs; a negative nowMs is fail-closed
    /// (revoked entries never match). Active entries are unaffected.
    AuthResult authenticate( const std::string &presented, long long nowMs = -1 ) const;

    /// True when @p path's current (mtime, size) differs from the
    /// identity of the last successful loadFromFile — the cheap probe the
    /// bridge runs before committing to a full re-read. A missing or
    /// changed-stat file reports true (worth a re-read attempt).
    bool fileChangedSinceLoad( const std::string &path ) const;

    /// Rotation (network-posture WP-B, DECISIONS D-6): stats @p path and,
    /// when its fingerprint differs from the registered one, re-runs the
    /// full file contract. On success the new table REPLACES the old and
    /// tokens that disappeared move into the grace window (revokedAtMs =
    /// @p nowMs; they keep authenticating with their OLD scope until
    /// nowMs reaches revokedAtMs + graceMs, then fail like unknown
    /// tokens); on failure the previous table stays and @p error names
    /// the reason. The registered identity only updates on success, so a
    /// mid-write file is retried on a later probe. Per-origin check
    /// pacing (at most once per second per origin) is the BRIDGE's job —
    /// this layer re-reads whenever asked.
    ReloadOutcome reloadFromFileIfChanged( const std::string &path, long long nowMs,
                                           std::string *error );

    /// "Authorization" value parser: case-insensitive "bearer" scheme,
    /// one or more spaces, the remainder is the token (RFC 7235 shape).
    /// Returns false for an absent scheme separator or an empty token.
    static bool parseBearer( const std::string &authorization, std::string *token );

private:
    struct Entry
    {
        std::string token;
        Scope scope = Scope::Full;
        /// -1 = active; >= 0 = rotated away at that monotonic ms — matches
        /// only within the grace window (network-posture WP-B).
        long long revokedAtMs = -1;
    };
    /// Shared tail of installToken/installEntries: byte-contracts every
    /// token, and only on full success replaces the table (a failed load
    /// leaves previously loaded tokens untouched). @p identity rides the
    /// file identity of file loads; in-memory installs pass
    /// FileIdentity{} (no default argument: the nested struct's default
    /// member initializers are not usable at declaration time).
    LoadResult installEntries( std::vector<Entry> entries, const std::string &origin,
                               const FileIdentity &identity );

    std::vector<Entry> m_tokens;
    FileIdentity m_fileIdentity;
    long long m_graceMs = 300LL * 1000;
};

} // namespace mcphttp
