// mcp_http_auth.cpp — see mcp_http_auth.h. Qt-free: POSIX <sys/stat.h>
// on non-Windows; existence/size checks only on Windows (DECISIONS D-2 —
// the owner-only ACL audit there is explicitly not-executed).
#include "mcp_http_auth.h"

#include "mcp_http_limits.h"

#include <cstdio>

#if defined( _WIN32 )
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <sys/stat.h>
#endif

namespace mcphttp
{
namespace
{

bool isAllowedTokenByte( char byte )
{
    return byte != ' ' && byte != '\t' && byte != '\n' && byte != '\r' && byte != '\v' && byte != '\f';
}

McpHttpAuth::LoadResult refuse( const std::string &path, const char *reason )
{
    McpHttpAuth::LoadResult result;
    result.error = std::string( "token file rejected: " ) + reason + ": " + path;
    return result;
}

} // namespace

McpHttpAuth::LoadResult McpHttpAuth::loadFromFile( const std::string &path )
{
    LoadResult result;
    long long fileSize = 0;
#if defined( _WIN32 )
    WIN32_FILE_ATTRIBUTE_DATA attributes{};
    if ( GetFileAttributesExA( path.c_str(), GetFileExInfoStandard, &attributes ) == 0 )
        return refuse( path, "not accessible" );
    if ( ( attributes.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY ) != 0 )
        return refuse( path, "not a regular file" );
    const long long size =
        ( static_cast<long long>( attributes.nFileSizeHigh ) << 32 ) | attributes.nFileSizeLow;
    if ( size > kMaxTokenFileBytes )
        return refuse( path, "exceeds the token-file byte ceiling" );
    fileSize = size;
#else
    struct stat info {};
    if ( ::stat( path.c_str(), &info ) != 0 )
        return refuse( path, "not accessible" );
    if ( !S_ISREG( info.st_mode ) )
        return refuse( path, "not a regular file" );
    if ( info.st_size > kMaxTokenFileBytes )
        return refuse( path, "exceeds the token-file byte ceiling" );
    if ( ( info.st_mode & 077 ) != 0 )
        return refuse( path, "permissions too open (owner-only required; chmod 600)" );
    fileSize = static_cast<long long>( info.st_size );
#endif

    FILE *file = std::fopen( path.c_str(), "rb" );
    if ( file == nullptr )
        return refuse( path, "not readable" );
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
        return refuse( path, "exceeds the token-file byte ceiling" );
    if ( content.empty() )
        return refuse( path, "empty" );
    // Exactly one trailing newline is tolerated ("token\n", "token\r\n");
    // a second one becomes interior whitespace and is refused below.
    if ( content.back() == '\n' )
        content.pop_back();
    if ( !content.empty() && content.back() == '\r' )
        content.pop_back();
    if ( content.size() < kMinTokenBytes )
        return refuse( path, "shorter than the minimum token length" );
    for ( const char byte : content )
    {
        if ( !isAllowedTokenByte( byte ) )
            return refuse( path, "contains whitespace" );
    }
    m_token = content;
    result.ok = true;
    return result;
}

void McpHttpAuth::setToken( std::string token )
{
    m_token = std::move( token );
}

bool McpHttpAuth::enabled() const
{
    return !m_token.empty();
}

bool McpHttpAuth::tokenMatches( const std::string &presented ) const
{
    if ( m_token.empty() )
        return false;
    const std::size_t loopLength =
        presented.size() > m_token.size() ? presented.size() : m_token.size();
    unsigned int diff = 0;
    for ( std::size_t index = 0; index < loopLength; ++index )
    {
        const unsigned int left =
            index < presented.size() ? static_cast<unsigned char>( presented[index] ) : 0U;
        const unsigned int right =
            index < m_token.size() ? static_cast<unsigned char>( m_token[index] ) : 0U;
        diff |= left ^ right;
    }
    // The XOR padding above handles length mismatch only when the extra
    // bytes are nonzero, so fold the length equality in explicitly.
    diff |= presented.size() == m_token.size() ? 0U : 1U;
    return diff == 0;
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

} // namespace mcphttp
