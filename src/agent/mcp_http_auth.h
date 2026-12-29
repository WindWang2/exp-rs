// mcp_http_auth.h — Qt-free bearer-token core for the MCP HTTP transport
// (GOAL 04 WP-A; ADR 0222). Token sources: a runtime-specified file — the
// server entry's only source (`--mcp-http-token-file`, DECISIONS D-2) —
// loaded via loadFromFile, or a direct setToken for in-process callers.
// The comparison walks a single straight-line path regardless of where
// the first differing byte sits; error strings name the file and the
// reason and never echo token bytes.
#pragma once

#include <cstddef>
#include <string>

namespace mcphttp
{

class McpHttpAuth
{
public:
    struct LoadResult
    {
        bool ok = false;
        std::string error; // path + reason; never contains token bytes
    };

    /// Token file contract (DECISIONS D-2): a regular file of at most
    /// kMaxTokenFileBytes, owner-only permissions on POSIX (any
    /// group/other bit set is refused — a 0644 default-umask file is
    /// deliberately rejected; Windows checks existence/size only, ACL
    /// audit not-executed), exactly one trailing "\n" or "\r\n"
    /// tolerated, no whitespace anywhere inside, at least kMinTokenBytes
    /// after the trim. No hot reload: the file is read at listen() time.
    LoadResult loadFromFile( const std::string &path );

    /// Direct injection (in-process callers / tests). An empty token
    /// disables auth — same meaning as an empty Options::tokenSource.
    void setToken( std::string token );

    /// True when a usable token is loaded.
    bool enabled() const;

    /// Constant-time comparison (DECISIONS D-3): the loop runs over the
    /// longer operand's length only, XOR-accumulates every byte pair and
    /// folds the length difference into the accumulator, so the path and
    /// iteration count depend on the token LENGTHS, never on where the
    /// first differing byte sits. False unless enabled AND every byte
    /// matches.
    bool tokenMatches( const std::string &presented ) const;

    /// "Authorization" value parser: case-insensitive "bearer" scheme,
    /// one or more spaces, the remainder is the token (RFC 7235 shape).
    /// Returns false for an absent scheme separator or an empty token.
    static bool parseBearer( const std::string &authorization, std::string *token );

private:
    std::string m_token;
};

} // namespace mcphttp
