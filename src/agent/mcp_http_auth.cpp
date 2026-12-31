// mcp_http_auth.cpp — see mcp_http_auth.h. Qt-free: POSIX <sys/stat.h>
// on non-Windows; existence/size checks only on Windows (DECISIONS D-2 —
// the owner-only ACL audit there is explicitly not-executed).
#include "mcp_http_auth.h"

#include "mcp_http_limits.h"

#include <algorithm>
#include <cstdio>

#if !defined( _WIN32 )
#include <sys/stat.h>
#else
#include <windows.h>
#endif

namespace mcphttp
{
namespace
{

constexpr const char *kScopeFull = "full";
constexpr const char *kScopeReadOnly = "read-only";

McpHttpAuth::LoadResult refuse( const std::string &kind, const std::string &origin, const char *reason )
{
    McpHttpAuth::LoadResult result;
    result.error = kind + " rejected: " + reason + ": " + origin;
    return result;
}

/// The byte contract shared by every source. Returns nullptr when the
/// token is acceptable, otherwise the refusal reason (never the bytes).
const char *tokenContractViolation( const std::string &token )
{
    if ( token.size() < kMinTokenBytes )
        return "shorter than the minimum token length";
    for ( const char byte : token )
    {
        const unsigned char value = static_cast<unsigned char>( byte );
        // visible ASCII only: whitespace, CR/LF/NUL and non-ASCII can never
        // ride an HTTP header value safely
        if ( value < 0x21 || value > 0x7E )
            return "contains whitespace or non-visible-ASCII bytes";
    }
    return nullptr;
}

/// Scope keyword parser: exactly "full" or "read-only", case-sensitive
/// (network-posture DECISIONS D-6 — a case-insensitive or prefixed match
/// would make the authority depend on invisible spelling variants).
/// Returns the scope, or -1 when @p text is not a scope keyword.
int scopeKeyword( const std::string &text )
{
    if ( text == kScopeFull )
        return static_cast<int>( Scope::Full );
    if ( text == kScopeReadOnly )
        return static_cast<int>( Scope::ReadOnly );
    return -1;
}

/// One parsed token-file line (cpp-local shape; the class's Entry is
/// private).
struct ParsedLine
{
    std::string token;
    Scope scope = Scope::Full;
};

/// Parses one token-file line. Returns an empty error string on success,
/// otherwise the refusal reason (never token bytes). The token part is
/// byte-contracted FIRST (the length/whitespace reasons predate scope
/// keywords and keep their wording), then the keyword is checked; the
/// FIRST space — when present — separates token and scope keyword, so a
/// second space makes the keyword mismatch and the line is refused.
std::string parseTokenLine( const std::string &line, ParsedLine *parsed )
{
    std::string token = line;
    Scope scope = Scope::Full;
    const std::size_t space = line.find( ' ' );
    if ( space != std::string::npos )
    {
        token = line.substr( 0, space );
        if ( const char *reason = tokenContractViolation( token ) )
            return reason;
        const std::string keyword = line.substr( space + 1 );
        if ( const int keywordScope = scopeKeyword( keyword ); keywordScope >= 0 )
            scope = static_cast<Scope>( keywordScope );
        else
            return "unknown scope keyword (expected \"full\" or \"read-only\", case-sensitive)";
    }
    else if ( const char *reason = tokenContractViolation( token ) )
    {
        return reason;
    }
    parsed->token = token;
    parsed->scope = scope;
    return {};
}

/// The stat probe shared by loadFromFile and the rotation check (same
/// contract, same refusal wording). Returns false with @p reason set on
/// any refusal.
bool statTokenFile( const std::string &path, McpHttpAuth::FileIdentity *identity,
                    const char **reason )
{
#if defined( _WIN32 )
    WIN32_FILE_ATTRIBUTE_DATA attributes{};
    if ( GetFileAttributesExA( path.c_str(), GetFileExInfoStandard, &attributes ) == 0 )
    {
        *reason = "not accessible";
        return false;
    }
    if ( ( attributes.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY ) != 0 )
    {
        *reason = "not a regular file";
        return false;
    }
    const long long size =
        ( static_cast<long long>( attributes.nFileSizeHigh ) << 32 ) | attributes.nFileSizeLow;
    if ( size > kMaxTokenFileBytes )
    {
        *reason = "exceeds the token-file byte ceiling";
        return false;
    }
    identity->sizeBytes = size;
    // Full 64-bit FILETIME (100 ns ticks) — sub-second resolution, same
    // rationale as the POSIX branch above.
    identity->mtimeSeconds =
        ( static_cast<long long>( attributes.ftLastWriteTime.dwHighDateTime ) << 32 )
        | attributes.ftLastWriteTime.dwLowDateTime;
#else
    struct stat info {};
    if ( ::stat( path.c_str(), &info ) != 0 )
    {
        *reason = "not accessible";
        return false;
    }
    if ( !S_ISREG( info.st_mode ) )
    {
        *reason = "not a regular file";
        return false;
    }
    if ( info.st_size > kMaxTokenFileBytes )
    {
        *reason = "exceeds the token-file byte ceiling";
        return false;
    }
    if ( ( info.st_mode & 077 ) != 0 )
    {
        *reason = "permissions too open (owner-only required; chmod 600)";
        return false;
    }
    identity->sizeBytes = static_cast<long long>( info.st_size );
    // Nanosecond mtime resolution (review #2 F4): a same-size rewrite
    // inside one mtime SECOND must still change the fingerprint.
    identity->mtimeSeconds = static_cast<long long>( info.st_mtim.tv_sec ) * 1000000000LL
                             + static_cast<long long>( info.st_mtim.tv_nsec );
#endif
    return true;
}

} // namespace

McpHttpAuth::LoadResult McpHttpAuth::loadFromFile( const std::string &path )
{
    long long fileSize = 0;
    const char *statReason = nullptr;
    FileIdentity identity;
    if ( !statTokenFile( path, &identity, &statReason ) )
        return refuse( "token file", path, statReason );
    fileSize = identity.sizeBytes;

    FILE *file = std::fopen( path.c_str(), "rb" );
    if ( file == nullptr )
        return refuse( "token file", path, "not readable" );
    std::string content;
    if ( fileSize > 0 )
    {
        // Read one byte past the ceiling: growth after the stat above is
        // caught here instead of silently truncating the token.
        content.resize( static_cast<std::size_t>( fileSize ) + 1 );
        const std::size_t read = std::fread( &content[0], 1, content.size(), file );
        content.resize( read );
    }
    std::fclose( file );
    if ( content.size() > static_cast<std::size_t>( kMaxTokenFileBytes ) )
        return refuse( "token file", path, "exceeds the token-file byte ceiling" );
    if ( content.empty() )
        return refuse( "token file", path, "empty" );
    // Exactly one trailing newline is tolerated ("token\n", "token\r\n");
    // a second one becomes interior whitespace and is refused below.
    if ( content.back() == '\n' )
        content.pop_back();
    if ( !content.empty() && content.back() == '\r' )
        content.pop_back();
    // Single-line files keep the #3017 semantics byte for byte: a clean
    // "<token> [full|read-only]" line installs exactly that token (the
    // scope grammar is part of the line contract); ANYTHING else falls
    // back to the historical whole-content installToken so every legacy
    // refusal wording ("minimum token length", "whitespace") survives
    // unchanged (DECISIONS D-6).
    if ( content.find( '\n' ) == std::string::npos )
    {
        ParsedLine parsedLine;
        if ( parseTokenLine( content, &parsedLine ).empty() )
        {
            std::vector<Entry> entries;
            entries.push_back( Entry{ parsedLine.token, parsedLine.scope } );
            return installEntries( std::move( entries ), path, identity );
        }
        return installToken( content, path );
    }
    // Multi-line: one token per line; a per-line "\r" is tolerated (CRLF
    // files). An empty interior line is the second-newline shape the
    // single-line contract refused as whitespace.
    std::vector<Entry> entries;
    std::size_t start = 0;
    while ( true )
    {
        const std::size_t end = content.find( '\n', start );
        std::string line = content.substr(
            start, end == std::string::npos ? std::string::npos : end - start );
        if ( !line.empty() && line.back() == '\r' )
            line.pop_back();
        if ( line.empty() )
            return refuse( "token file", path, "contains an empty line (interior whitespace)" );
        if ( entries.size() >= kMaxTokenFileLines )
            return refuse( "token file", path, "exceeds the token-line ceiling" );
        ParsedLine parsedLine;
        if ( const std::string reason = parseTokenLine( line, &parsedLine ); !reason.empty() )
            return refuse( "token file", path, reason.c_str() );
        Entry entry;
        entry.token = std::move( parsedLine.token );
        entry.scope = parsedLine.scope;
        for ( const Entry &existing : entries )
        {
            if ( existing.token == entry.token )
                return refuse( "token file", path, "contains a duplicate token line" );
        }
        entries.push_back( entry );
        if ( end == std::string::npos )
            break;
        start = end + 1;
    }
    return installEntries( std::move( entries ), path, identity );
}

McpHttpAuth::LoadResult McpHttpAuth::installToken( const std::string &token, const std::string &origin )
{
    Entry entry;
    if ( const char *reason = tokenContractViolation( token ) )
        return refuse( "token", origin, reason );
    entry.token = token;
    entry.scope = Scope::Full;
    std::vector<Entry> entries;
    entries.push_back( std::move( entry ) );
    return installEntries( std::move( entries ), origin, FileIdentity{} );
}

McpHttpAuth::LoadResult McpHttpAuth::installEntries( std::vector<Entry> entries, const std::string &origin,
                                                     const FileIdentity &identity )
{
    LoadResult result;
    if ( entries.empty() )
        return refuse( "token", origin, "empty" );
    m_tokens = std::move( entries );
    m_fileIdentity = identity;
    result.ok = true;
    return result;
}

bool McpHttpAuth::enabled() const
{
    return !m_tokens.empty();
}

McpHttpAuth::AuthResult McpHttpAuth::authenticate( const std::string &presented,
                                                   long long nowMs ) const
{
    AuthResult result;
    if ( m_tokens.empty() )
        return result;
    // Every entry is always walked (DECISIONS D-5): no early exit on a
    // match, so the total work depends on the public entry count and the
    // operand lengths only.
    for ( const Entry &entry : m_tokens )
    {
        const std::size_t loopLength =
            presented.size() > entry.token.size() ? presented.size() : entry.token.size();
        unsigned int diff = 0;
        for ( std::size_t index = 0; index < loopLength; ++index )
        {
            const unsigned int left =
                index < presented.size() ? static_cast<unsigned char>( presented[index] ) : 0U;
            const unsigned int right =
                index < entry.token.size() ? static_cast<unsigned char>( entry.token[index] ) : 0U;
            diff |= left ^ right;
        }
        // The XOR padding above handles length mismatch only when the extra
        // bytes are nonzero, so fold the length equality in explicitly.
        diff |= presented.size() == entry.token.size() ? 0U : 1U;
        if ( diff == 0 )
        {
            // Grace window of rotated-away tokens (network-posture WP-B):
            // active entries pass always; a revoked entry passes only while
            // nowMs sits inside [revokedAt, revokedAt + grace); a negative
            // nowMs is fail-closed.
            if ( entry.revokedAtMs >= 0
                 && ( nowMs < 0 || nowMs >= entry.revokedAtMs + m_graceMs ) )
                continue;
            result.ok = true;
            result.scope = entry.scope;
        }
    }
    return result;
}

bool McpHttpAuth::fileChangedSinceLoad( const std::string &path ) const
{
    const char *reason = nullptr;
    FileIdentity now;
    if ( !statTokenFile( path, &now, &reason ) )
        return true; // gone or unusable: worth a re-read attempt (it fails typed)
    if ( !m_fileIdentity.valid() )
        return true;
    return now.mtimeSeconds != m_fileIdentity.mtimeSeconds
           || now.sizeBytes != m_fileIdentity.sizeBytes;
}

McpHttpAuth::ReloadOutcome McpHttpAuth::reloadFromFileIfChanged( const std::string &path,
                                                                 long long nowMs,
                                                                 std::string *error )
{
    if ( !fileChangedSinceLoad( path ) )
        return ReloadOutcome::Unchanged;
    // The old table rides into the diff before the new load replaces it.
    const std::vector<Entry> previous = m_tokens;
    const LoadResult loaded = loadFromFile( path );
    if ( !loaded.ok )
    {
        // Table and registered identity untouched: a mid-write or
        // permanently-broken file is retried on a later probe; the caller
        // logs the reason (never token bytes).
        if ( error != nullptr )
            *error = loaded.error;
        return ReloadOutcome::SourceInvalid;
    }
    // Tokens that disappeared move into the grace window with their OLD
    // scope (DECISIONS D-6); already-revoked entries whose window has
    // closed are compacted away.
    const long long revokedAt = nowMs < 0 ? 0 : nowMs;
    for ( const Entry &oldEntry : previous )
    {
        if ( oldEntry.revokedAtMs >= 0 )
            continue; // revocation state is not re-derived from the file
        bool stillListed = false;
        for ( const Entry &newEntry : m_tokens )
        {
            if ( newEntry.token == oldEntry.token )
            {
                stillListed = true;
                break;
            }
        }
        if ( !stillListed )
        {
            Entry revoked = oldEntry;
            revoked.revokedAtMs = revokedAt;
            m_tokens.push_back( std::move( revoked ) );
        }
    }
    const auto expired = [this, nowMs]( const Entry &entry ) {
        return entry.revokedAtMs >= 0 && nowMs >= entry.revokedAtMs + m_graceMs;
    };
    m_tokens.erase( std::remove_if( m_tokens.begin(), m_tokens.end(), expired ),
                    m_tokens.end() );
    return ReloadOutcome::Reloaded;
}

bool McpHttpAuth::tokenMatches( const std::string &presented ) const
{
    return authenticate( presented ).ok;
}

bool McpHttpAuth::parseBearer( const std::string &authorization, std::string *token )
{
    // The scheme is not secret (callers know it), so a content-dependent
    // exit here is fine; only the token comparison must be constant-time.
    static const char kScheme[] = "bearer";
    constexpr std::size_t kSchemeLength = sizeof( kScheme ) - 1;
    if ( authorization.size() < kSchemeLength + 1 )
        return false;
    for ( std::size_t index = 0; index < kSchemeLength; ++index )
    {
        char character = authorization[index];
        if ( character >= 'A' && character <= 'Z' )
            character = static_cast<char>( character - 'A' + 'a' );
        if ( character != kScheme[index] )
            return false;
    }
    std::size_t position = kSchemeLength;
    if ( authorization[position] != ' ' )
        return false;
    while ( position < authorization.size() && authorization[position] == ' ' )
        ++position;
    if ( position >= authorization.size() )
        return false;
    if ( token != nullptr )
        *token = authorization.substr( position );
    return true;
}

long long McpHttpThrottle::authFailureDelayMs( const std::string &peer, long long nowMs )
{
    prune( nowMs );
    FailureState &state = m_states[peer];
    ++state.consecutive;
    state.lastFailureMs = nowMs;
    if ( state.consecutive <= 1 )
        return 0; // the first failure answers immediately (wire unchanged)
    const int shift = state.consecutive - 2 > 20 ? 20 : state.consecutive - 2;
    const long long delay = 100LL << shift;
    if ( delay <= 0 || delay > kAuthThrottleMaxMs )
        return kAuthThrottleMaxMs;
    return delay;
}

void McpHttpThrottle::authSucceeded( const std::string &peer )
{
    m_states.erase( peer );
}

void McpHttpThrottle::prune( long long nowMs )
{
    if ( m_states.size() <= 1024 )
        return;
    // Drop entries idle for more than a minute; if a flood of DISTINCT
    // origins still exceeds the table, clear it (a cleared origin simply
    // restarts its sequence at 0 — the throttle weakens, it never locks
    // anyone out permanently).
    std::vector<std::string> idle;
    for ( const auto &entry : m_states )
    {
        if ( entry.second.lastFailureMs >= 0 && nowMs - entry.second.lastFailureMs > 60000 )
            idle.push_back( entry.first );
    }
    for ( const std::string &peer : idle )
        m_states.erase( peer );
    if ( m_states.size() > 1024 )
        m_states.clear();
}

} // namespace mcphttp
