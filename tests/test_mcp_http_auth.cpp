// test_mcp_http_auth.cpp — McpHttpAuth unit contract (GOAL 04 WP-A;
// gate 1/2). Qt-free like the core under test: real files with real
// permission bits, golden token literals, an equal-length/mismatch-
// position matrix, and a timing-distribution check that the comparison
// does not depend on where the first differing byte sits. POSIX-gated in
// tests/CMakeLists.txt (the permission matrix is the heart of the suite;
// Windows ACL semantics are explicitly not-executed, DECISIONS D-2).
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "agent/mcp_http_auth.h"
#include "agent/mcp_http_limits.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <string>
#include <unistd.h>
#include <sys/stat.h>

using Catch::Matchers::ContainsSubstring;

namespace
{

// Golden 64-hex token literal (the shape `openssl rand -hex 32` produces).
const char *kCanaryToken = "3f9a6c1e8d2b47f05a7c93e1648b0d2fae517c83b90d4f2671e8a53c0f9b4d27";
// A same-length but different 64-hex literal.
const char *kOtherToken = "00e1e2e3e4e5e6e7e8e9eaebecedeeef0112233445566778899aabbccddeeff01";

struct ScratchDir
{
    std::filesystem::path path;

    ScratchDir()
    {
        path = std::filesystem::temp_directory_path()
               / ( "mcp_http_auth_test_" + std::to_string( ::getpid() ) );
        std::filesystem::remove_all( path );
        std::filesystem::create_directories( path );
    }
    ~ScratchDir() { std::filesystem::remove_all( path ); }

    std::string file( const char *name ) const { return ( path / name ).string(); }
};

void writeFile( const std::string &path, const std::string &content, mode_t mode )
{
    FILE *file = std::fopen( path.c_str(), "wb" );
    REQUIRE( file != nullptr );
    if ( !content.empty() )
        std::fwrite( content.data(), 1, content.size(), file );
    std::fclose( file );
    REQUIRE( ::chmod( path.c_str(), mode ) == 0 );
}

/// Loads the file and asserts the outcome shape; returns the error text
/// so callers can assert canary non-disclosure on the refusal paths.
std::string loadExpect( const std::string &path, bool expectOk, mcphttp::McpHttpAuth &auth )
{
    const auto loaded = auth.loadFromFile( path );
    if ( expectOk )
        REQUIRE( loaded.ok );
    else
        REQUIRE( !loaded.ok );
    return loaded.error;
}

} // namespace

TEST_CASE( "loadFromFile accepts an owner-only token file and enables matching",
           "[mcp_http_auth]" )
{
    ScratchDir scratch;
    mcphttp::McpHttpAuth auth;
    REQUIRE( !auth.enabled() );

    writeFile( scratch.file( "token.hex" ), std::string( kCanaryToken ) + "\n", 0600 );
    const std::string error = loadExpect( scratch.file( "token.hex" ), true, auth );
    REQUIRE( error.empty() );
    REQUIRE( auth.enabled() );
    REQUIRE( auth.tokenMatches( kCanaryToken ) );
    REQUIRE( !auth.tokenMatches( kOtherToken ) );
    // owner-read-only files are equally valid (group/other bits are zero)
    mcphttp::McpHttpAuth readOnlyAuth;
    writeFile( scratch.file( "token.ro" ), kCanaryToken, 0400 );
    REQUIRE( loadExpect( scratch.file( "token.ro" ), true, readOnlyAuth ).empty() );
    REQUIRE( readOnlyAuth.tokenMatches( kCanaryToken ) );
}

TEST_CASE( "token file permissions are audited: any group/other bit refuses",
           "[mcp_http_auth]" )
{
    ScratchDir scratch;
    const mode_t tooOpen[] = { 0644, 0640, 0604, 0666, 0006 };
    for ( const mode_t mode : tooOpen )
    {
        mcphttp::McpHttpAuth auth;
        const std::string path = scratch.file( "token.open" );
        writeFile( path, std::string( kCanaryToken ) + "\n", mode );
        const std::string error = loadExpect( path, false, auth );
        REQUIRE_THAT( error, ContainsSubstring( "permissions" ) );
        REQUIRE_THAT( error, ContainsSubstring( path ) );
        REQUIRE( !auth.enabled() );
    }
}

TEST_CASE( "loadFromFile refuses non-regular, oversized, short, empty and whitespace tokens",
           "[mcp_http_auth]" )
{
    ScratchDir scratch;
    mcphttp::McpHttpAuth auth;

    // directories and device nodes are not token files
    std::string error = loadExpect( scratch.path.string(), false, auth );
    REQUIRE_THAT( error, ContainsSubstring( "not a regular file" ) );
    error = loadExpect( "/dev/null", false, auth );
    REQUIRE_THAT( error, ContainsSubstring( "not a regular file" ) );

    // one byte past the ceiling is refused (stat size and post-read size)
    error = loadExpect( scratch.file( "big" ), false, auth ); // does not exist
    REQUIRE_THAT( error, ContainsSubstring( "not accessible" ) );
    writeFile( scratch.file( "big" ), std::string( 4097, 'a' ), 0600 );
    error = loadExpect( scratch.file( "big" ), false, auth );
    REQUIRE_THAT( error, ContainsSubstring( "ceiling" ) );
    writeFile( scratch.file( "big2" ), std::string( mcphttp::kMaxTokenFileBytes, 'a' ) + "\n", 0600 );
    error = loadExpect( scratch.file( "big2" ), false, auth );
    REQUIRE_THAT( error, ContainsSubstring( "ceiling" ) );

    // below the minimum length, including the empty file
    writeFile( scratch.file( "short" ), "fifteen bytes!!", 0600 );
    error = loadExpect( scratch.file( "short" ), false, auth );
    REQUIRE_THAT( error, ContainsSubstring( "minimum token length" ) );
    writeFile( scratch.file( "empty" ), "", 0600 );
    error = loadExpect( scratch.file( "empty" ), false, auth );
    REQUIRE_THAT( error, ContainsSubstring( "empty" ) );

    // whitespace or any other non-visible-ASCII byte anywhere inside (tab,
    // space, a second trailing newline, a NUL)
    writeFile( scratch.file( "space" ), "abcdef ghijkl mnop\n", 0600 );
    error = loadExpect( scratch.file( "space" ), false, auth );
    REQUIRE_THAT( error, ContainsSubstring( "whitespace" ) );
    writeFile( scratch.file( "tab" ), "abcdef\tghijkl mnop\n", 0600 );
    error = loadExpect( scratch.file( "tab" ), false, auth );
    REQUIRE_THAT( error, ContainsSubstring( "whitespace" ) );
    writeFile( scratch.file( "two.nl" ), std::string( kCanaryToken ) + "\n\n", 0600 );
    error = loadExpect( scratch.file( "two.nl" ), false, auth );
    REQUIRE_THAT( error, ContainsSubstring( "whitespace" ) );
    writeFile( scratch.file( "nul" ),
               std::string( kCanaryToken ).substr( 0, 32 ) + std::string( 1, '\0' )
                   + std::string( kCanaryToken ).substr( 32 ),
               0600 );
    error = loadExpect( scratch.file( "nul" ), false, auth );
    REQUIRE_THAT( error, ContainsSubstring( "whitespace" ) );
}

TEST_CASE( "exactly one trailing newline (LF or CRLF) is tolerated", "[mcp_http_auth]" )
{
    ScratchDir scratch;
    const std::string bare = kCanaryToken;
    for ( const std::string content : { bare, bare + "\n", bare + "\r\n" } )
    {
        mcphttp::McpHttpAuth auth;
        writeFile( scratch.file( "token.hex" ), content, 0600 );
        REQUIRE( loadExpect( scratch.file( "token.hex" ), true, auth ).empty() );
        REQUIRE( auth.tokenMatches( kCanaryToken ) );
    }
}

TEST_CASE( "tokenMatches: equal length different content is false at any mismatch position; "
           "prefixes and extensions are not accepted",
           "[mcp_http_auth]" )
{
    mcphttp::McpHttpAuth auth;
    REQUIRE( auth.installToken( kCanaryToken, "test" ).ok );

    // same length, single differing byte, at first / middle / last position
    std::string first = kCanaryToken;
    first[0] = '4';
    std::string middle = kCanaryToken;
    middle[31] = '0';
    std::string last = kCanaryToken;
    last[63] = '8';
    REQUIRE( first != kCanaryToken );
    REQUIRE( auth.tokenMatches( first ) == false );
    REQUIRE( auth.tokenMatches( middle ) == false );
    REQUIRE( auth.tokenMatches( last ) == false );
    REQUIRE( auth.tokenMatches( kOtherToken ) == false );

    // prefix (first half) and a one-byte extension are both rejected
    REQUIRE( auth.tokenMatches( std::string( kCanaryToken ).substr( 0, 32 ) ) == false );
    REQUIRE( auth.tokenMatches( std::string( kCanaryToken ) + "7" ) == false );
    REQUIRE( auth.tokenMatches( "" ) == false );

    // a disabled auth never matches anything (the default-constructed
    // state; installToken refuses an empty token, so nothing can "disable")
    mcphttp::McpHttpAuth disabled;
    REQUIRE( !disabled.enabled() );
    REQUIRE( disabled.tokenMatches( kCanaryToken ) == false );
    REQUIRE( !disabled.installToken( "", "test" ).ok );
    REQUIRE( !disabled.enabled() );
}

TEST_CASE( "comparison timing does not depend on the mismatch position (distribution bound)",
           "[mcp_http_auth]" )
{
    // Gate 1's empirical alternative: the implementation walks one fixed
    // loop over the longer operand (see tokenMatches), so per-iteration
    // cost must be position-independent within a generous noise bound.
    // min-of-5 is the robust statistic on a possibly loaded host.
    mcphttp::McpHttpAuth auth;
    REQUIRE( auth.installToken( kCanaryToken, "test" ).ok );

    const std::string atFirst = [] {
        std::string s = kCanaryToken;
        s[0] = '4';
        return s;
    }();
    const std::string atMiddle = [] {
        std::string s = kCanaryToken;
        s[31] = '0';
        return s;
    }();
    const std::string atLast = [] {
        std::string s = kCanaryToken;
        s[63] = '8';
        return s;
    }();

    const auto sample = [&auth]( const std::string &presented ) {
        double best = -1.0;
        for ( int round = 0; round < 5; ++round )
        {
        const auto started = std::chrono::steady_clock::now();
        bool sink = false;
        for ( int iteration = 0; iteration < 300000; ++iteration )
            sink ^= auth.tokenMatches( presented ); // no short-circuit possible
            const double ms = std::chrono::duration<double, std::milli>(
                                  std::chrono::steady_clock::now() - started )
                                  .count();
            if ( best < 0.0 || ms < best )
                best = ms;
            REQUIRE( sink == false ); // never optimized into a constant
        }
        return best;
    };

    // warm both sides once
    sample( atFirst );
    sample( kCanaryToken );

    const double equalMin = sample( kCanaryToken );
    const double firstMin = sample( atFirst );
    const double middleMin = sample( atMiddle );
    const double lastMin = sample( atLast );
    const double fastest = std::min( { equalMin, firstMin, middleMin, lastMin } );
    const double slowest = std::max( { equalMin, firstMin, middleMin, lastMin } );
    REQUIRE( slowest < fastest * 8.0 );
}

TEST_CASE( "installToken applies the byte contract: minimum length, visible ASCII only, "
           "origin echoed and bytes never",
           "[mcp_http_auth]" )
{
    // The in-memory source (the entry's SICNU_MCP_HTTP_TOKEN): a token that
    // could forge or break an HTTP header value must be refused here, so a
    // client-side header error can never come to carry the secret.
    mcphttp::McpHttpAuth auth;
    REQUIRE( auth.installToken( kCanaryToken, "SICNU_MCP_HTTP_TOKEN" ).ok );
    REQUIRE( auth.enabled() );
    REQUIRE( auth.tokenMatches( kCanaryToken ) );

    struct RefusalCase
    {
        const char *name;
        std::string token;
        const char *expectedSubstring;
    };
    const std::string canaryWithInterior = std::string( kCanaryToken ) + "\n" + kCanaryToken;
    const RefusalCase cases[] = {
        { "empty", "", "minimum token length" },
        { "fifteen", "fifteen bytes!!", "minimum token length" },
        { "interior-space", std::string( kCanaryToken ).substr( 0, 32 ) + " "
                                 + std::string( kCanaryToken ).substr( 32 ), "whitespace" },
        { "interior-tab", std::string( kCanaryToken ).substr( 0, 32 ) + "\t"
                                + std::string( kCanaryToken ).substr( 32 ), "whitespace" },
        { "interior-newline", canaryWithInterior, "whitespace" },
        { "trailing-space", std::string( kCanaryToken ) + " ", "whitespace" },
        { "nul", std::string( kCanaryToken ).substr( 0, 32 ) + std::string( 1, '\0' )
                      + std::string( kCanaryToken ).substr( 32 ), "whitespace" },
        { "non-ascii", std::string( kCanaryToken ).substr( 0, 32 ) + "\xC3\xA9"
                            + std::string( kCanaryToken ).substr( 32 ), "whitespace" },
    };
    for ( const RefusalCase &testCase : cases )
    {
        INFO( "case: " << testCase.name );
        mcphttp::McpHttpAuth fresh;
        const auto result = fresh.installToken( testCase.token, "SICNU_MCP_HTTP_TOKEN" );
        REQUIRE( !result.ok );
        REQUIRE_THAT( result.error, ContainsSubstring( testCase.expectedSubstring ) );
        REQUIRE_THAT( result.error, ContainsSubstring( "SICNU_MCP_HTTP_TOKEN" ) );
        // the refused bytes never appear in the error — not whole, not as a
        // 16-byte prefix
        REQUIRE( result.error.find( kCanaryToken ) == std::string::npos );
        REQUIRE( result.error.find( std::string( kCanaryToken ).substr( 0, 16 ) ) == std::string::npos );
        REQUIRE( !fresh.enabled() );
    }
    // a failed install leaves a previously loaded token untouched
    REQUIRE( !auth.installToken( "bad token with a space", "SICNU_MCP_HTTP_TOKEN" ).ok );
    REQUIRE( auth.enabled() );
    REQUIRE( auth.tokenMatches( kCanaryToken ) );
}

TEST_CASE( "parseBearer accepts RFC 7235 bearer shapes and rejects everything else",
           "[mcp_http_auth]" )
{
    std::string token;
    REQUIRE( mcphttp::McpHttpAuth::parseBearer( "Bearer abc", &token ) );
    REQUIRE( token == "abc" );
    REQUIRE( mcphttp::McpHttpAuth::parseBearer( "bearer abc", &token ) );
    REQUIRE( token == "abc" );
    REQUIRE( mcphttp::McpHttpAuth::parseBearer( "BEARER abc", &token ) );
    REQUIRE( token == "abc" );
    REQUIRE( mcphttp::McpHttpAuth::parseBearer( "Bearer   abc", &token ) );
    REQUIRE( token == "abc" );
    REQUIRE( mcphttp::McpHttpAuth::parseBearer( std::string( "Bearer " ) + kCanaryToken, &token ) );
    REQUIRE( token == kCanaryToken );

    REQUIRE( !mcphttp::McpHttpAuth::parseBearer( "Bearerabc", &token ) );
    REQUIRE( !mcphttp::McpHttpAuth::parseBearer( "Basic abc", &token ) );
    REQUIRE( !mcphttp::McpHttpAuth::parseBearer( "Bearer", &token ) );
    REQUIRE( !mcphttp::McpHttpAuth::parseBearer( "Bearer ", &token ) );
    REQUIRE( !mcphttp::McpHttpAuth::parseBearer( "", &token ) );
    REQUIRE( !mcphttp::McpHttpAuth::parseBearer( "Bearer\tabc", &token ) );
}

TEST_CASE( "refusal errors never echo token bytes", "[mcp_http_auth]" )
{
    ScratchDir scratch;
    const std::string prefix = std::string( kCanaryToken ).substr( 0, 16 );
    struct RefusalCase
    {
        const char *name;
        std::string content;
        mode_t mode;
        const char *expectedSubstring;
    };
    // Each case exercises a DIFFERENT refusal cause so content-bearing
    // paths (length/whitespace) are actually read before refusing.
    const RefusalCase cases[] = {
        { "perms", std::string( kCanaryToken ) + "\n", 0644, "permissions" },
        { "short", std::string( kCanaryToken ).substr( 0, 8 ), 0600, "minimum token length" },
        { "space",
          std::string( kCanaryToken ).substr( 0, 32 ) + " " + std::string( kCanaryToken ).substr( 32 ),
          0600,
          "whitespace" },
        { "two.nl", std::string( kCanaryToken ) + "\n\n", 0600, "whitespace" },
        { "big", std::string( 4200, 'a' ) + kCanaryToken, 0600, "ceiling" },
    };
    for ( const RefusalCase &testCase : cases )
    {
        mcphttp::McpHttpAuth auth;
        const std::string path = scratch.file( testCase.name );
        writeFile( path, testCase.content, testCase.mode );
        const std::string error = loadExpect( path, false, auth );
        REQUIRE_THAT( error, ContainsSubstring( testCase.expectedSubstring ) );
        REQUIRE( error.find( kCanaryToken ) == std::string::npos );
        REQUIRE( error.find( prefix ) == std::string::npos );
        REQUIRE( !auth.enabled() );
    }
}

// --- network-posture track (GOAL 04 WP-A): per-token scopes -------------

TEST_CASE( "single-line token files keep the #3017 semantics and the Full scope",
           "[mcp_http_auth][scopes]" )
{
    ScratchDir scratch;
    mcphttp::McpHttpAuth auth;
    writeFile( scratch.file( "token.hex" ), std::string( kCanaryToken ) + "\n", 0600 );
    REQUIRE( loadExpect( scratch.file( "token.hex" ), true, auth ).empty() );
    const mcphttp::McpHttpAuth::AuthResult result = auth.authenticate( kCanaryToken );
    REQUIRE( result.ok );
    REQUIRE( result.scope == mcphttp::Scope::Full );
    REQUIRE( !auth.authenticate( kOtherToken ).ok );

    // in-memory source: same Full semantics
    mcphttp::McpHttpAuth memory;
    REQUIRE( memory.installToken( kCanaryToken, "SICNU_MCP_HTTP_TOKEN" ).ok );
    REQUIRE( memory.authenticate( kCanaryToken ).scope == mcphttp::Scope::Full );
}

TEST_CASE( "multi-line token files carry one scope per line", "[mcp_http_auth][scopes]" )
{
    ScratchDir scratch;
    const char *kFullToken = "5f3c9a17b2e84d60af15c8b39e72d4061a9c5e83f702b4d61893ac5f0e72b4d1";
    const char *kRoToken = "77b2e84d60af15c8b39e72d4061a9c5e83f702b4d61893ac5f0e72b4d15f3c9a";
    REQUIRE( std::string( kFullToken ) != std::string( kRoToken ) );

    // bare line = full; "read-only" keyword = read-only; "full" spelled out = full
    {
        mcphttp::McpHttpAuth auth;
        writeFile( scratch.file( "tokens.hex" ),
                   std::string( kFullToken ) + "\n" + kRoToken + " read-only\n", 0600 );
        REQUIRE( loadExpect( scratch.file( "tokens.hex" ), true, auth ).empty() );
        REQUIRE( auth.enabled() );
        const auto full = auth.authenticate( kFullToken );
        REQUIRE( full.ok );
        REQUIRE( full.scope == mcphttp::Scope::Full );
        const auto ro = auth.authenticate( kRoToken );
        REQUIRE( ro.ok );
        REQUIRE( ro.scope == mcphttp::Scope::ReadOnly );
        REQUIRE( !auth.authenticate( kCanaryToken ).ok );
        REQUIRE( !auth.authenticate( "" ).ok );
    }
    // explicit "full" keyword is legal and CRLF files parse per line
    {
        mcphttp::McpHttpAuth auth;
        writeFile( scratch.file( "tokens.crlf" ),
                   std::string( kFullToken ) + " full\r\n" + kRoToken + " read-only\r\n", 0600 );
        REQUIRE( loadExpect( scratch.file( "tokens.crlf" ), true, auth ).empty() );
        REQUIRE( auth.authenticate( kFullToken ).scope == mcphttp::Scope::Full );
        REQUIRE( auth.authenticate( kRoToken ).scope == mcphttp::Scope::ReadOnly );
    }
    // a read-only entry never matches as full: the scope rides the ENTRY
    {
        mcphttp::McpHttpAuth auth;
        writeFile( scratch.file( "tokens.ro" ), std::string( kRoToken ) + " read-only\n", 0600 );
        REQUIRE( loadExpect( scratch.file( "tokens.ro" ), true, auth ).empty() );
        REQUIRE( auth.authenticate( kRoToken ).scope == mcphttp::Scope::ReadOnly );
        REQUIRE( auth.tokenMatches( kRoToken ) );
    }
}

TEST_CASE( "scope keywords are case-sensitive; malformed lines refuse the whole file",
           "[mcp_http_auth][scopes]" )
{
    ScratchDir scratch;
    const std::string token = kCanaryToken;
    const std::string other = kOtherToken;
    struct BadCase
    {
        const char *name;
        std::string content;
        const char *expectedSubstring;
    };
    const BadCase cases[] = {
        // two-line files: the bad line goes through the per-line parser
        { "upper-full", token + " FULL\n" + other + "\n", "unknown scope keyword" },
        { "mixed-ro", token + " Read-Only\n" + other + "\n", "unknown scope keyword" },
        { "nospace-ro", token + " readonly\n" + other + "\n", "unknown scope keyword" },
        { "trailing-space-scope", token + " read-only \n" + other + "\n", "unknown scope keyword" },
        { "double-space", token + "  read-only\n" + other + "\n", "unknown scope keyword" },
        { "empty-line", token + "\n\n" + other + "\n", "whitespace" },
        { "duplicate", token + "\n" + token + " read-only\n", "duplicate token line" },
        { "short-second-line", token + "\nshort-but-fine\n", "minimum token length" },
        { "space-in-second-token", token + "\nabc def ghijkl mn\n", "minimum token length" },
    };
    for ( const BadCase &bad : cases )
    {
        INFO( "case: " << bad.name );
        mcphttp::McpHttpAuth auth;
        const std::string path = scratch.file( bad.name );
        writeFile( path, bad.content, 0600 );
        const std::string error = loadExpect( path, false, auth );
        REQUIRE_THAT( error, ContainsSubstring( bad.expectedSubstring ) );
        REQUIRE( !auth.enabled() );
        // refused bytes never ride the error message
        REQUIRE( error.find( token ) == std::string::npos );
        REQUIRE( error.find( other ) == std::string::npos );
    }
    // 65 lines (one past kMaxTokenFileLines) refuse on the line ceiling;
    // 16-byte minimum tokens keep the file inside the 4 KiB byte ceiling
    // so the LINE ceiling is what fires
    {
        mcphttp::McpHttpAuth auth;
        const std::string base( 16, 'x' );
        std::string content;
        for ( int i = 0; i < 65; ++i )
        {
            std::string line = base;
            line[0] = static_cast<char>( 'a' + ( i % 26 ) );
            line[2] = static_cast<char>( '0' + ( i % 10 ) );
            line[3] = static_cast<char>( '0' + ( i / 10 ) );
            content += line + "\n";
        }
        const std::string path = scratch.file( "lines" );
        writeFile( path, content, 0600 );
        const std::string error = loadExpect( path, false, auth );
        REQUIRE_THAT( error, ContainsSubstring( "token-line ceiling" ) );
        REQUIRE( !auth.enabled() );
    }
    // exactly 64 lines load fine (still under the byte ceiling)
    {
        mcphttp::McpHttpAuth auth;
        const std::string base( 16, 'x' );
        std::string content;
        for ( int i = 0; i < 64; ++i )
        {
            std::string line = base;
            line[0] = static_cast<char>( 'a' + ( i % 26 ) );
            line[2] = static_cast<char>( '0' + ( i % 10 ) );
            line[3] = static_cast<char>( '0' + ( i / 10 ) );
            content += line + ( i % 2 == 1 ? " read-only\n" : "\n" );
        }
        const std::string path = scratch.file( "lines64" );
        writeFile( path, content, 0600 );
        REQUIRE( loadExpect( path, true, auth ).empty() );
        REQUIRE( auth.enabled() );
    }
}

TEST_CASE( "a failed multi-line load leaves the previously loaded table untouched",
           "[mcp_http_auth][scopes]" )
{
    ScratchDir scratch;
    const char *kFullToken = "5f3c9a17b2e84d60af15c8b39e72d4061a9c5e83f702b4d61893ac5f0e72b4d1";
    const char *kRoToken = "77b2e84d60af15c8b39e72d4061a9c5e83f702b4d61893ac5f0e72b4d15f3c9a";
    mcphttp::McpHttpAuth auth;
    writeFile( scratch.file( "good.hex" ),
               std::string( kFullToken ) + "\n" + kRoToken + " read-only\n", 0600 );
    REQUIRE( loadExpect( scratch.file( "good.hex" ), true, auth ).empty() );

    // a later bad load must not clobber the working table
    writeFile( scratch.file( "bad.hex" ), std::string( kFullToken ) + "\nBROKEN scope\n", 0600 );
    REQUIRE( !loadExpect( scratch.file( "bad.hex" ), false, auth ).empty() );
    REQUIRE( auth.enabled() );
    REQUIRE( auth.authenticate( kFullToken ).scope == mcphttp::Scope::Full );
    REQUIRE( auth.authenticate( kRoToken ).scope == mcphttp::Scope::ReadOnly );
    // a successful re-load REPLACES the whole table (no accumulation)
    writeFile( scratch.file( "swap.hex" ), std::string( kCanaryToken ) + "\n", 0600 );
    REQUIRE( loadExpect( scratch.file( "swap.hex" ), true, auth ).empty() );
    REQUIRE( !auth.authenticate( kFullToken ).ok );
    REQUIRE( !auth.authenticate( kRoToken ).ok );
    REQUIRE( auth.authenticate( kCanaryToken ).scope == mcphttp::Scope::Full );
}

TEST_CASE( "single-line fallback: a one-line file that is not a clean token line "
           "keeps the legacy refusal wording", "[mcp_http_auth][scopes]" )
{
    ScratchDir scratch;
    // a single-line "token Read-Only" is NOT a clean line (bad keyword) —
    // the legacy whole-content contract refuses it as whitespace
    mcphttp::McpHttpAuth auth;
    writeFile( scratch.file( "legacy-mixed" ),
               std::string( kCanaryToken ) + " Read-Only\n", 0600 );
    const std::string error = loadExpect( scratch.file( "legacy-mixed" ), false, auth );
    REQUIRE_THAT( error, ContainsSubstring( "whitespace" ) );
    REQUIRE( !auth.enabled() );

    // legacy interior-space token still refuses verbatim on one line
    writeFile( scratch.file( "legacy-space" ),
               std::string( kCanaryToken ).substr( 0, 32 ) + " "
                   + std::string( kCanaryToken ).substr( 32 ) + "\n",
               0600 );
    REQUIRE_THAT( loadExpect( scratch.file( "legacy-space" ), false, auth ),
                  ContainsSubstring( "whitespace" ) );

    // a clean single-line scope declaration is accepted with its scope
    mcphttp::McpHttpAuth scoped;
    writeFile( scratch.file( "scoped-one" ), std::string( kCanaryToken ) + " read-only\n", 0600 );
    REQUIRE( loadExpect( scratch.file( "scoped-one" ), true, scoped ).empty() );
    REQUIRE( scoped.authenticate( kCanaryToken ).scope == mcphttp::Scope::ReadOnly );
    REQUIRE( !scoped.authenticate( kOtherToken ).ok );
}
