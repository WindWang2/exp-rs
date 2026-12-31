// test_mcp_http_entry.cpp — wiring follow-up (GOAL 01 WP C): the program
// entry `sicnu_geo_rs --mcp-http <port>` (main.cpp) starts the MCP server on
// the McpHttpBridge Streamable HTTP transport. This suite launches the REAL
// binary as a child process and drives it from the outside:
//
//   1. `--mcp-http 0` → one stdout line {"mcp_http_port":N} (random port);
//   2. POST initialize over loopback → 200 + Mcp-Session-Id + JSON-RPC
//      result (serverInfo / protocolVersion);
//   3. notifications/initialized → 202; tools/list → 200 result.tools;
//   4. SIGTERM → the process exits; nobody listens on the port any more,
//      and a second launch on the SAME fixed port announces it again
//      (a fixed-port launcher is restartable — the released-port contract);
//   5. a missing or malformed port token is refused with EXIT_FAILURE
//      before anything starts.
//
// Loopback only, per the track envelope: the client connects to
// 127.0.0.1 and nothing else. The child runs on an isolated HOME/XDG root —
// a desktop binary driven by a test must not touch the developer's real
// profile — and every forked child is owned by a ChildGuard, so however a
// scope ends (a failed assertion unwinds through Catch2) no server is left
// behind. POSIX-only (fork/exec + sockets), like the popen CLI-spawn family.
#include <catch2/catch_test_macros.hpp>

#include <json/json.h>

#include "support/offline_probe.h"

#include <csignal>
#include <chrono>
#include <cstring>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#ifndef SICNU_TEST_APP
#error "SICNU_TEST_APP must point at sicnu_geo_rs"
#endif

namespace
{

/// A scratch directory under the temp root, unique per test process (so
/// concurrent runs cannot collide), with an empty `home/` inside for the
/// child's profile. Removed on scope exit.
class ScratchDir
{
public:
    explicit ScratchDir( const std::string &name )
        : m_path( std::filesystem::temp_directory_path()
                  / ( name + "-" + std::to_string( ::getpid() ) ) )
    {
        std::filesystem::remove_all( m_path );
        std::filesystem::create_directories( m_path / "home" );
    }
    ~ScratchDir() { std::error_code ec; std::filesystem::remove_all( m_path, ec ); }
    ScratchDir( const ScratchDir & ) = delete;
    ScratchDir &operator=( const ScratchDir & ) = delete;

    const std::filesystem::path &path() const { return m_path; }

private:
    std::filesystem::path m_path;
};

/// Owns a forked child for the rest of the scope. However the scope ends —
/// passed, a failed assertion (Catch2 unwinds it), a launch deadline — the
/// destructor SIGTERMs the child, escalates to SIGKILL after a grace period
/// and reaps it: a red test never leaves a loopback server behind.
class ChildGuard
{
public:
    ChildGuard() = default;
    ~ChildGuard() { reap( std::chrono::seconds( 0 ), std::chrono::seconds( 30 ) ); }
    ChildGuard( const ChildGuard & ) = delete;
    ChildGuard &operator=( const ChildGuard & ) = delete;

    void adopt( pid_t pid ) { m_pid = pid; m_status = -1; m_reaped = false; }

    /// Waits up to @p naturalLimit for a voluntary exit, then SIGTERM and —
    /// after @p grace — SIGKILL. Returns the raw waitpid status, or -1 when
    /// the child outlived every deadline.
    int reap( std::chrono::seconds naturalLimit, std::chrono::seconds grace )
    {
        if ( m_reaped || m_pid <= 0 )
            return m_status;
        if ( !pollExit( naturalLimit ) )
        {
            ::kill( m_pid, SIGTERM );
            if ( !pollExit( grace ) )
            {
                ::kill( m_pid, SIGKILL );
                pollExit( std::chrono::seconds( 10 ) );
            }
        }
        return m_status;
    }

private:
    /// Polls waitpid(WNOHANG) until the child is reaped or @p budget elapses.
    bool pollExit( std::chrono::seconds budget )
    {
        const auto start = std::chrono::steady_clock::now();
        for ( ;; )
        {
            int status = 0;
            if ( ::waitpid( m_pid, &status, WNOHANG ) == m_pid )
            {
                m_status = status;
                m_reaped = true;
                return true;
            }
            if ( std::chrono::steady_clock::now() - start >= budget )
                return false;
            std::this_thread::sleep_for( std::chrono::milliseconds( 100 ) );
        }
    }

    pid_t m_pid = -1;
    int m_status = -1;
    bool m_reaped = true;
};

/// Points a forked child's profile away from the developer's real one: HOME
/// and every XDG root land under @p home, so QSettings, QGIS state and caches
/// follow them and the desktop binary writes nothing outside the scratch
/// directory. Child-side, between fork and exec.
void isolateHome( const std::filesystem::path &home )
{
    ::setenv( "HOME", home.string().c_str(), 1 );
    ::setenv( "XDG_CONFIG_HOME", ( home / ".config" ).string().c_str(), 1 );
    ::setenv( "XDG_DATA_HOME", ( home / ".local" / "share" ).string().c_str(), 1 );
    ::setenv( "XDG_CACHE_HOME", ( home / ".cache" ).string().c_str(), 1 );
    ::setenv( "XDG_STATE_HOME", ( home / ".local" / "state" ).string().c_str(), 1 );
}

/// Runs `bin --mcp-http <portArg>` with the workspace under @p scratch, hands
/// the pid to @p child at once, and reads stdout lines until the port JSON
/// arrives (deadline-bounded). @p portArg is the `--mcp-http` value ("0" =
/// random free port); @p extraArgs are appended after it (ADR 0222 flags).
void launchHttpEntry( const ScratchDir &scratch, ChildGuard &child, int *port,
                      std::chrono::seconds deadline, const std::string &portArg = "0",
                      const std::vector<std::string> &extraArgs = {},
                      const std::vector<std::string> &env = {} )
{
    const std::filesystem::path workspace = scratch.path();
    const std::filesystem::path stderrPath = workspace / "entry.stderr";
    const int stderrFd = ::open( stderrPath.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600 );
    REQUIRE( stderrFd >= 0 );

    const int stdoutFd = ::open( ( workspace / "entry.stdout" ).c_str(),
                                 O_WRONLY | O_CREAT | O_TRUNC, 0600 );
    REQUIRE( stdoutFd >= 0 );

    const pid_t pid = ::fork();
    REQUIRE( pid >= 0 );
    if ( pid == 0 )
    {
        ::dup2( stdoutFd, STDOUT_FILENO );
        ::dup2( stderrFd, STDERR_FILENO );
        ::close( stdoutFd );
        ::close( stderrFd );
        isolateHome( workspace / "home" );
        ::setenv( "QT_QPA_PLATFORM", "offscreen", 1 );
        ::setenv( "SICNU_MCP_WORKSPACE", workspace.c_str(), 1 );
        ::unsetenv( "SICNU_MCP_HTTP_TOKEN" );
        for ( const std::string &assignment : env )
        {
            const size_t equals = assignment.find( '=' );
            if ( equals == std::string::npos )
                std::_Exit( 126 ); // malformed test input, not a child outcome
            ::setenv( assignment.substr( 0, equals ).c_str(), assignment.c_str() + equals + 1, 1 );
        }
        std::vector<char *> argv;
        argv.push_back( const_cast<char *>( SICNU_TEST_APP ) );
        argv.push_back( const_cast<char *>( "--mcp-http" ) );
        argv.push_back( const_cast<char *>( portArg.c_str() ) );
        for ( const std::string &arg : extraArgs )
            argv.push_back( const_cast<char *>( arg.c_str() ) );
        argv.push_back( nullptr );
        ::execv( SICNU_TEST_APP, argv.data() );
        // exec failed
        std::_Exit( 127 );
    }
    child.adopt( pid );
    ::close( stdoutFd );
    ::close( stderrFd );

    // Poll the stdout file until the port line lands (the launcher writes it
    // right after listen() and flushes).
    const auto startTime = std::chrono::steady_clock::now();
    *port = 0;
    while ( std::chrono::steady_clock::now() - startTime < deadline )
    {
        std::ifstream out( workspace / "entry.stdout", std::ios::binary );
        std::string line;
        while ( std::getline( out, line ) )
        {
            const size_t braceAt = line.find( '{' );
            if ( braceAt == std::string::npos )
                continue;
            Json::Value root;
            Json::Reader reader;
            if ( !reader.parse( line.substr( braceAt ), root, false ) || !root.isObject() )
                continue;
            if ( root.isMember( "mcp_http_port" ) )
            {
                *port = root.get( "mcp_http_port", 0 ).asInt();
                break;
            }
        }
        if ( *port > 0 )
            return;
        std::this_thread::sleep_for( std::chrono::milliseconds( 100 ) );
    }
    // Deadline: take the server down before reporting, whatever it is doing.
    child.reap( std::chrono::seconds( 0 ), std::chrono::seconds( 30 ) );
    std::ifstream errFile( stderrPath, std::ios::binary );
    std::string errText( ( std::istreambuf_iterator<char>( errFile ) ),
                         std::istreambuf_iterator<char>() );
    FAIL( "the entry did not announce its port within the deadline; stderr tail: "
          << errText.substr( errText.size() > 2000 ? errText.size() - 2000 : 0 ) );
}

/// Minimal loopback HTTP client: one request, one response (Content-Length
/// delimited), bounded by @p timeoutMs.
struct HttpReply
{
    int status = 0;
    std::string headers;
    std::string body;
    std::string sessionId;  // Mcp-Session-Id response header, if present
};

HttpReply httpRequest( int port, const std::string &rawRequest, int timeoutMs = 15000 )
{
    const int fd = ::socket( AF_INET, SOCK_STREAM, 0 );
    REQUIRE( fd >= 0 );
    timeval tv{};
    tv.tv_sec = timeoutMs / 1000;
    tv.tv_usec = 0;
    ::setsockopt( fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof( tv ) );
    ::setsockopt( fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof( tv ) );
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons( static_cast<uint16_t>( port ) );
    REQUIRE( ::inet_pton( AF_INET, "127.0.0.1", &addr.sin_addr ) == 1 );
    REQUIRE( ::connect( fd, reinterpret_cast<sockaddr *>( &addr ), sizeof( addr ) ) == 0 );

    REQUIRE( ::send( fd, rawRequest.data(), rawRequest.size(), 0 ) ==
             static_cast<ssize_t>( rawRequest.size() ) );

    HttpReply reply;
    std::string raw;
    char buffer[8192];
    const auto startTime = std::chrono::steady_clock::now();
    while ( std::chrono::steady_clock::now() - startTime < std::chrono::milliseconds( timeoutMs ) )
    {
        const ssize_t got = ::recv( fd, buffer, sizeof( buffer ), 0 );
        if ( got <= 0 )
            break;
        raw.append( buffer, static_cast<size_t>( got ) );
        const size_t headerEnd = raw.find( "\r\n\r\n" );
        if ( headerEnd != std::string::npos )
        {
            const size_t contentAt = raw.find( "Content-Length: " );
            const size_t contentAtLower = raw.find( "content-length: " );
            size_t valueAt = std::string::npos;
            if ( contentAt != std::string::npos )
                valueAt = contentAt + strlen( "Content-Length: " );
            else if ( contentAtLower != std::string::npos )
                valueAt = contentAtLower + strlen( "content-length: " );
            if ( valueAt != std::string::npos )
            {
                const int contentLength = std::atoi( raw.c_str() + valueAt );
                if ( static_cast<size_t>( contentLength ) <= raw.size() - ( headerEnd + 4 ) )
                    break; // full body arrived
            }
        }
    }
    ::close( fd );

    const size_t headerEnd = raw.find( "\r\n\r\n" );
    REQUIRE( headerEnd != std::string::npos );
    reply.headers = raw.substr( 0, headerEnd );
    reply.body = raw.substr( headerEnd + 4 );
    {
        std::istringstream stream( reply.headers );
        std::string line;
        std::getline( stream, line );
        if ( line.size() >= 12 )
            reply.status = std::atoi( line.c_str() + 9 );
        while ( std::getline( stream, line ) )
        {
            const size_t colon = line.find( ':' );
            if ( colon == std::string::npos )
                continue;
            std::string name = line.substr( 0, colon );
            for ( char &c : name )
                c = static_cast<char>( ::tolower( static_cast<unsigned char>( c ) ) );
            if ( name == "mcp-session-id" )
                reply.sessionId = line.substr( colon + 1 );
        }
        // trim CRs and spaces on the session id
        while ( !reply.sessionId.empty() &&
                ( reply.sessionId.back() == '\r' || reply.sessionId.back() == ' ' ) )
            reply.sessionId.pop_back();
    }
    return reply;
}

std::string postRequest( const std::string &body, const std::string &sessionId = {},
                         const std::string &authorization = {} )
{
    std::string request = "POST /mcp HTTP/1.1\r\nHost: 127.0.0.1\r\n"
                          "Content-Type: application/json\r\n"
                          "Accept: application/json, text/event-stream\r\n";
    if ( !sessionId.empty() )
        request += "Mcp-Session-Id: " + sessionId + "\r\n";
    if ( !authorization.empty() )
        request += "Authorization: " + authorization + "\r\n";
    request += "Content-Length: " + std::to_string( body.size() ) + "\r\nConnection: close\r\n\r\n";
    request += body;
    return request;
}

/// One run of the entry with arbitrary argv (after the binary name) that is
/// expected to EXIT rather than serve: the child's wait status plus its
/// complete stderr text. Isolated profile/workspace like launchHttpEntry.
struct RefusalRun
{
    int status = -1;
    std::string stderrText;
};

RefusalRun runEntry( const ScratchDir &scratch, const std::vector<std::string> &args,
                     std::chrono::seconds naturalLimit,
                     const std::vector<std::string> &env = {} )
{
    const std::filesystem::path stderrPath = scratch.path() / "refusal.stderr";
    const int stderrFd = ::open( stderrPath.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600 );
    REQUIRE( stderrFd >= 0 );
    ChildGuard child;
    const pid_t pid = ::fork();
    REQUIRE( pid >= 0 );
    if ( pid == 0 )
    {
        const int devNull = ::open( "/dev/null", O_WRONLY );
        ::dup2( devNull, STDOUT_FILENO );
        ::dup2( stderrFd, STDERR_FILENO );
        isolateHome( scratch.path() / "home" );
        ::setenv( "QT_QPA_PLATFORM", "offscreen", 1 );
        ::setenv( "SICNU_MCP_WORKSPACE", scratch.path().c_str(), 1 );
        ::unsetenv( "SICNU_MCP_HTTP_TOKEN" );
        for ( const std::string &assignment : env )
        {
            const size_t equals = assignment.find( '=' );
            if ( equals == std::string::npos )
                std::_Exit( 126 ); // malformed test input, not a child outcome
            ::setenv( assignment.substr( 0, equals ).c_str(), assignment.c_str() + equals + 1, 1 );
        }
        std::vector<char *> argv;
        argv.push_back( const_cast<char *>( SICNU_TEST_APP ) );
        for ( const std::string &arg : args )
            argv.push_back( const_cast<char *>( arg.c_str() ) );
        argv.push_back( nullptr );
        ::execv( SICNU_TEST_APP, argv.data() );
        std::_Exit( 127 );
    }
    ::close( stderrFd );
    child.adopt( pid );
    RefusalRun run;
    run.status = child.reap( naturalLimit, std::chrono::seconds( 30 ) );
    std::ifstream errFile( stderrPath, std::ios::binary );
    run.stderrText.assign( std::istreambuf_iterator<char>( errFile ),
                           std::istreambuf_iterator<char>() );
    return run;
}

/// Asserts the shape every ADR 0222 startup refusal shares: a normal exit
/// with EXIT_FAILURE and a stderr line naming @p reason.
void requireRefusal( const RefusalRun &run, const std::string &argsForInfo, const char *reason )
{
    INFO( "args: " << argsForInfo << "\nstderr tail:\n"
                   << run.stderrText.substr( run.stderrText.size() > 1500
                                                 ? run.stderrText.size() - 1500
                                                 : 0 ) );
    REQUIRE( run.status != -1 );
    REQUIRE( WIFEXITED( run.status ) );
    REQUIRE( WEXITSTATUS( run.status ) == EXIT_FAILURE );
    REQUIRE( run.stderrText.find( reason ) != std::string::npos );
}

/// Writes @p content to @p path with exactly @p mode (umask-independent).
void writeFileMode( const std::filesystem::path &path, const std::string &content, mode_t mode )
{
    const int fd = ::open( path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600 );
    REQUIRE( fd >= 0 );
    REQUIRE( ::write( fd, content.data(), content.size() ) ==
             static_cast<ssize_t>( content.size() ) );
    ::close( fd );
    REQUIRE( ::chmod( path.c_str(), mode ) == 0 );
}

/// True once nobody listens on @p port any more and a listener can take the
/// port back immediately. The connections this test opened were closed by
/// the SERVER first (`Connection: close`), which leaves TIME_WAIT entries
/// on the server side of the port for ~60 s; a bind() without SO_REUSEADDR
/// is refused by those entries regardless of the listener being gone — so
/// the bind carries SO_REUSEADDR exactly like QTcpServer does.
bool portReleased( int port )
{
    // 1) Nobody is listening: a fresh connect is refused.
    {
        const int fd = ::socket( AF_INET, SOCK_STREAM, 0 );
        REQUIRE( fd >= 0 );
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_port = htons( static_cast<uint16_t>( port ) );
        addr.sin_addr.s_addr = htonl( INADDR_LOOPBACK );
        const bool connected = ::connect( fd, reinterpret_cast<sockaddr *>( &addr ), sizeof( addr ) ) == 0;
        ::close( fd );
        if ( connected )
            return false;
    }
    // 2) A listener can bind the port again right away.
    const int fd = ::socket( AF_INET, SOCK_STREAM, 0 );
    REQUIRE( fd >= 0 );
    const int reuse = 1;
    ::setsockopt( fd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof( reuse ) );
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons( static_cast<uint16_t>( port ) );
    addr.sin_addr.s_addr = htonl( INADDR_LOOPBACK );
    const bool bound = ::bind( fd, reinterpret_cast<sockaddr *>( &addr ), sizeof( addr ) ) == 0;
    ::close( fd );
    return bound;
}

} // namespace

TEST_CASE( "program entry --mcp-http serves MCP over loopback and releases the port",
           "[mcp][http][entry]" )
{
    // Declaration order matters on unwind: the child is reaped before the
    // directory holding its stdout/stderr files is removed.
    ScratchDir scratch( "mcp-http-entry" );
    ChildGuard child;

    const auto startTime = std::chrono::steady_clock::now();
    int port = 0;
    launchHttpEntry( scratch, child, &port, std::chrono::seconds( 60 ) );
    REQUIRE( port > 0 );
    const auto coldStartMs =
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - startTime ).count();
    WARN( "cold start to port announcement: " << coldStartMs << " ms" );

    // initialize → 200 + session id + JSON-RPC result
    const HttpReply initReply = httpRequest( port, postRequest(
        R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-06-18","capabilities":{},"clientInfo":{"name":"entry-test","version":"0"}}})" ) );
    REQUIRE( initReply.status == 200 );
    REQUIRE( initReply.sessionId.size() >= 32 );
    {
        Json::Value root;
        Json::Reader reader;
        REQUIRE( reader.parse( initReply.body, root, false ) );
        REQUIRE( root.isMember( "result" ) );
        REQUIRE( root["result"].isMember( "serverInfo" ) );
        REQUIRE( root["result"].isMember( "protocolVersion" ) );
    }

    // notifications/initialized → 202
    const HttpReply initedReply = httpRequest( port, postRequest(
        R"({"jsonrpc":"2.0","method":"notifications/initialized"})", initReply.sessionId ) );
    REQUIRE( initedReply.status == 202 );

    // tools/list roundtrip with the session
    const HttpReply toolsReply = httpRequest( port, postRequest(
        R"({"jsonrpc":"2.0","id":2,"method":"tools/list","params":{}})", initReply.sessionId ) );
    REQUIRE( toolsReply.status == 200 );
    {
        Json::Value root;
        Json::Reader reader;
        REQUIRE( reader.parse( toolsReply.body, root, false ) );
        REQUIRE( root["result"].isMember( "tools" ) );
        REQUIRE( root["result"]["tools"].isArray() );
    }

    // SIGTERM → the process exits (SIGTERM alone; the SIGKILL escalation
    // was not needed) → nobody listens and the port is free.
    const int status = child.reap( std::chrono::seconds( 0 ), std::chrono::seconds( 30 ) );
    REQUIRE( status != -1 );
    REQUIRE( !( WIFSIGNALED( status ) && WTERMSIG( status ) == SIGKILL ) );
    REQUIRE( portReleased( port ) );

    // The real contract behind "released": a new instance takes the SAME
    // fixed port immediately (a fixed-port launcher must be restartable).
    ChildGuard relaunch;
    int relaunchedPort = 0;
    launchHttpEntry( scratch, relaunch, &relaunchedPort, std::chrono::seconds( 60 ),
                     std::to_string( port ) );
    REQUIRE( relaunchedPort == port );
    REQUIRE( relaunch.reap( std::chrono::seconds( 0 ), std::chrono::seconds( 30 ) ) != -1 );
}

TEST_CASE( "program entry --mcp-http with a missing or malformed port refuses to start",
           "[mcp][http][entry]" )
{
    // The port is a decimal literal in 0..65535: nothing else parses — not a
    // signed, padded, hex or overflowing number (each refusal happens before
    // the QGIS application is constructed, so nothing starts).
    const char *const refused[] = { nullptr, "", "+80", " 80", "65536", "-1", "0x50", "80abc" };
    for ( const char *token : refused )
    {
        ScratchDir scratch( "mcp-http-entry-badarg" );
        ChildGuard child;
        const pid_t pid = ::fork();
        REQUIRE( pid >= 0 );
        if ( pid == 0 )
        {
            const int devNull = ::open( "/dev/null", O_WRONLY );
            ::dup2( devNull, STDOUT_FILENO );
            ::dup2( devNull, STDERR_FILENO );
            isolateHome( scratch.path() / "home" );
            ::setenv( "QT_QPA_PLATFORM", "offscreen", 1 );
            ::execl( SICNU_TEST_APP, SICNU_TEST_APP, "--mcp-http", token,
                     static_cast<char *>( nullptr ) );
            std::_Exit( 127 );
        }
        child.adopt( pid );
        // A refusal returns before the QGIS application is constructed
        // (milliseconds); the bounds keep the whole table under the default
        // ctest timeout even if every child hung and ignored SIGTERM.
        const int status = child.reap( std::chrono::seconds( 10 ), std::chrono::seconds( 10 ) );
        INFO( "port token: " << ( token ? "'" + std::string( token ) + "'" : "<missing>" ) );
        REQUIRE( status != -1 );
        REQUIRE( WIFEXITED( status ) );
        REQUIRE( WEXITSTATUS( status ) == EXIT_FAILURE );
    }
}

// ── ADR 0222: binding guard, bearer auth and session capacity at the real
// entry. Every launch below is isolated like the cases above; nothing here
// ever binds a non-loopback address (the refusals happen before bind()).

namespace
{
const char *const kEntryToken =
    "b7e2f4a6c8d0419eab35c7f2d94e6081c3a5b7d9f1e3c5a7b9d2f4e6a8c0b1d3";
const char *const kEntryInitialize =
    R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{}})";

std::string joinArgs( const std::vector<std::string> &args )
{
    std::string joined;
    for ( const std::string &arg : args )
        joined += ( joined.empty() ? "" : " " ) + arg;
    return joined;
}
} // namespace

TEST_CASE( "program entry --mcp-http-max-sessions outside 1..64 refuses to start",
           "[mcp][http][entry][auth]" )
{
    // Parsed like the port: a decimal literal, nothing else. The refusal is
    // pre-QGIS (fast), exactly like a malformed port.
    const char *const refused[] = { nullptr, "0", "65", "1000", "-1", "+8", "8x", "", " 8" };
    for ( const char *token : refused )
    {
        ScratchDir scratch( "mcp-http-entry-badcount" );
        std::vector<std::string> args = { "--mcp-http", "0", "--mcp-http-max-sessions" };
        if ( token != nullptr )
            args.push_back( token );
        const RefusalRun run = runEntry( scratch, args, std::chrono::seconds( 10 ) );
        INFO( "session-count token: "
              << ( token ? "'" + std::string( token ) + "'" : "<missing>" ) );
        REQUIRE( run.status != -1 );
        REQUIRE( WIFEXITED( run.status ) );
        REQUIRE( WEXITSTATUS( run.status ) == EXIT_FAILURE );
        REQUIRE( run.stderrText.find( "mcp-http-max-sessions" ) != std::string::npos );
    }
}

TEST_CASE( "program entry --mcp-http-host: a non-loopback address without a token source refuses to start",
           "[mcp][http][entry][auth]" )
{
    // The guard lives in McpHttpBridge::listen() (the single binding path),
    // AFTER the QGIS application is constructed — hence the longer bound.
    // `0.0.0.0` and `::` are wildcards, i.e. non-loopback: refused before
    // any bind(), with the missing item named.
    for ( const char *host : { "10.0.0.5", "0.0.0.0", "::", "192.168.1.2" } )
    {
        ScratchDir scratch( "mcp-http-entry-guard" );
        const std::vector<std::string> args = { "--mcp-http", "0", "--mcp-http-host", host };
        const RefusalRun run = runEntry( scratch, args, std::chrono::seconds( 120 ) );
        requireRefusal( run, joinArgs( args ), "token source" );
    }
}

TEST_CASE( "program entry --mcp-http-host refuses a hostname without resolving it",
           "[mcp][http][entry][auth]" )
{
    // `localhost` would resolve to loopback — the name is refused outright
    // so no resolver can ever widen a binding.
    for ( const char *host : { "localhost", "example.invalid", "" } )
    {
        ScratchDir scratch( "mcp-http-entry-hostname" );
        const std::vector<std::string> args = { "--mcp-http", "0", "--mcp-http-host", host };
        const RefusalRun run = runEntry( scratch, args, std::chrono::seconds( 120 ) );
        requireRefusal( run, joinArgs( args ), "literal IPv4/IPv6 only" );
    }
}

TEST_CASE( "program entry --mcp-http-token-file refuses an unusable token file without echoing it",
           "[mcp][http][entry][auth]" )
{
    ScratchDir scratch( "mcp-http-entry-badtoken" );
    // (a) permissions too open — a default-umask 0644 file
    const std::filesystem::path openPath = scratch.path() / "open.token";
    writeFileMode( openPath, std::string( kEntryToken ) + "\n", 0644 );
    std::vector<std::string> args = { "--mcp-http", "0", "--mcp-http-token-file",
                                      openPath.string() };
    RefusalRun run = runEntry( scratch, args, std::chrono::seconds( 120 ) );
    requireRefusal( run, joinArgs( args ), "permissions" );
    REQUIRE( run.stderrText.find( kEntryToken ) == std::string::npos );
    REQUIRE( run.stderrText.find( std::string( kEntryToken ).substr( 0, 16 ) ) == std::string::npos );

    // (b) shorter than the minimum length (owner-only, so only the length is at fault)
    const std::filesystem::path shortPath = scratch.path() / "short.token";
    writeFileMode( shortPath, "tooshort\n", 0600 );
    args = { "--mcp-http", "0", "--mcp-http-token-file", shortPath.string() };
    run = runEntry( scratch, args, std::chrono::seconds( 120 ) );
    requireRefusal( run, joinArgs( args ), "minimum token length" );
    REQUIRE( run.stderrText.find( "tooshort" ) == std::string::npos );

    // (c) missing file
    args = { "--mcp-http", "0", "--mcp-http-token-file",
             ( scratch.path() / "absent.token" ).string() };
    run = runEntry( scratch, args, std::chrono::seconds( 120 ) );
    requireRefusal( run, joinArgs( args ), "not accessible" );
}

TEST_CASE( "program entry with an explicit loopback host and no token keeps the historical posture",
           "[mcp][http][entry][auth]" )
{
    ScratchDir scratch( "mcp-http-entry-loopback" );
    ChildGuard child;
    int port = 0;
    launchHttpEntry( scratch, child, &port, std::chrono::seconds( 60 ), "0",
                     { "--mcp-http-host", "127.0.0.1" } );
    REQUIRE( port > 0 );
    // no Authorization header → still served (auth is opt-in)
    const HttpReply initReply = httpRequest( port, postRequest( kEntryInitialize ) );
    REQUIRE( initReply.status == 200 );
    REQUIRE( initReply.sessionId.size() >= 32 );
    REQUIRE( initReply.headers.find( "WWW-Authenticate" ) == std::string::npos );
    REQUIRE( child.reap( std::chrono::seconds( 0 ), std::chrono::seconds( 30 ) ) != -1 );
}

TEST_CASE( "program entry --mcp-http-token-file gates every request behind the bearer token",
           "[mcp][http][entry][auth]" )
{
    ScratchDir scratch( "mcp-http-entry-token" );
    const std::filesystem::path tokenPath = scratch.path() / "mcp.token";
    writeFileMode( tokenPath, std::string( kEntryToken ) + "\n", 0600 );
    ChildGuard child;
    int port = 0;
    launchHttpEntry( scratch, child, &port, std::chrono::seconds( 60 ), "0",
                     { "--mcp-http-token-file", tokenPath.string() } );
    REQUIRE( port > 0 );

    // no header → the uniform 401 envelope
    const HttpReply anonymous = httpRequest( port, postRequest( kEntryInitialize ) );
    REQUIRE( anonymous.status == 401 );
    REQUIRE( anonymous.headers.find( "WWW-Authenticate: Bearer" ) != std::string::npos );
    // wrong token → byte-identical envelope (no cause distinction)
    const HttpReply wrong = httpRequest( port, postRequest(
        kEntryInitialize, {}, "Bearer " + std::string( 64, '0' ) ) );
    REQUIRE( wrong.status == 401 );
    REQUIRE( wrong.body == anonymous.body );
    // the right token passes the gate
    const HttpReply initReply = httpRequest( port, postRequest(
        kEntryInitialize, {}, std::string( "Bearer " ) + kEntryToken ) );
    REQUIRE( initReply.status == 200 );
    REQUIRE( initReply.sessionId.size() >= 32 );
    // and is required on every later request too
    const HttpReply bareTools = httpRequest( port, postRequest(
        R"({"jsonrpc":"2.0","id":2,"method":"tools/list","params":{}})", initReply.sessionId ) );
    REQUIRE( bareTools.status == 401 );
    const HttpReply tools = httpRequest( port, postRequest(
        R"({"jsonrpc":"2.0","id":2,"method":"tools/list","params":{}})", initReply.sessionId,
        std::string( "Bearer " ) + kEntryToken ) );
    REQUIRE( tools.status == 200 );

    // the token never reaches the process's own stderr (gate 2)
    REQUIRE( child.reap( std::chrono::seconds( 0 ), std::chrono::seconds( 30 ) ) != -1 );
    std::ifstream errFile( scratch.path() / "entry.stderr", std::ios::binary );
    const std::string errText( ( std::istreambuf_iterator<char>( errFile ) ),
                               std::istreambuf_iterator<char>() );
    REQUIRE( errText.find( kEntryToken ) == std::string::npos );
    REQUIRE( errText.find( std::string( kEntryToken ).substr( 0, 16 ) ) == std::string::npos );
}

TEST_CASE( "program entry --mcp-http-max-sessions 2 serves two sessions on separately wired instances",
           "[mcp][http][entry][auth]" )
{
    // The second session owns a FRESH McpServer instance (ADR 0222 §2); its
    // dependencies arrive through the host's setServerSetup hook — proven
    // here by a tools/list roundtrip on BOTH sessions.
    ScratchDir scratch( "mcp-http-entry-multisession" );
    ChildGuard child;
    int port = 0;
    launchHttpEntry( scratch, child, &port, std::chrono::seconds( 60 ), "0",
                     { "--mcp-http-max-sessions", "2" } );
    REQUIRE( port > 0 );

    const HttpReply first = httpRequest( port, postRequest( kEntryInitialize ) );
    REQUIRE( first.status == 200 );
    const HttpReply second = httpRequest( port, postRequest( kEntryInitialize ) );
    REQUIRE( second.status == 200 );
    REQUIRE( first.sessionId.size() >= 32 );
    REQUIRE( second.sessionId.size() >= 32 );
    REQUIRE( first.sessionId != second.sessionId );

    const std::string toolsBody =
        R"({"jsonrpc":"2.0","id":2,"method":"tools/list","params":{}})";
    REQUIRE( httpRequest( port, postRequest( toolsBody, first.sessionId ) ).status == 200 );
    REQUIRE( httpRequest( port, postRequest( toolsBody, second.sessionId ) ).status == 200 );

    // capacity: a third session is refused with 503 and neither live one is evicted
    const HttpReply third = httpRequest( port, postRequest( kEntryInitialize ) );
    REQUIRE( third.status == 503 );
    REQUIRE( httpRequest( port, postRequest( toolsBody, first.sessionId ) ).status == 200 );
    REQUIRE( httpRequest( port, postRequest( toolsBody, second.sessionId ) ).status == 200 );
    REQUIRE( child.reap( std::chrono::seconds( 0 ), std::chrono::seconds( 30 ) ) != -1 );
}

TEST_CASE( "program entry --mcp-http-token-file with an empty path refuses to start (never a silent no-auth)",
           "[mcp][http][entry][auth]" )
{
    // `--mcp-http-token-file "$unsetVar"` is a usage error, pre-QGIS, like a
    // malformed port — not an unauthenticated server (review #2 F4).
    ScratchDir scratch( "mcp-http-entry-emptytoken" );
    const std::vector<std::string> args = { "--mcp-http", "0", "--mcp-http-token-file", "" };
    const RefusalRun run = runEntry( scratch, args, std::chrono::seconds( 10 ) );
    requireRefusal( run, joinArgs( args ), "non-empty path" );
}

TEST_CASE( "program entry SICNU_MCP_HTTP_TOKEN is the second token source; two sources or an "
           "empty variable refuse to start",
           "[mcp][http][entry][auth]" )
{
    ScratchDir scratch( "mcp-http-entry-envtoken" );
    const std::string tokenAssignment = std::string( "SICNU_MCP_HTTP_TOKEN=" ) + kEntryToken;

    // (a) env alone: every request gated behind the bearer token
    ChildGuard child;
    int port = 0;
    launchHttpEntry( scratch, child, &port, std::chrono::seconds( 60 ), "0", {},
                     { tokenAssignment } );
    REQUIRE( port > 0 );
    REQUIRE( httpRequest( port, postRequest( kEntryInitialize ) ).status == 401 );
    const HttpReply initReply = httpRequest( port, postRequest(
        kEntryInitialize, {}, std::string( "Bearer " ) + kEntryToken ) );
    REQUIRE( initReply.status == 200 );
    REQUIRE( initReply.sessionId.size() >= 32 );
    REQUIRE( httpRequest( port, postRequest(
        R"({"jsonrpc":"2.0","id":2,"method":"tools/list","params":{}})", initReply.sessionId ) ).status == 401 );
    REQUIRE( httpRequest( port, postRequest(
        R"({"jsonrpc":"2.0","id":2,"method":"tools/list","params":{}})", initReply.sessionId,
        std::string( "Bearer " ) + kEntryToken ) ).status == 200 );
    REQUIRE( child.reap( std::chrono::seconds( 0 ), std::chrono::seconds( 30 ) ) != -1 );
    std::ifstream errFile( scratch.path() / "entry.stderr", std::ios::binary );
    const std::string errText( ( std::istreambuf_iterator<char>( errFile ) ),
                               std::istreambuf_iterator<char>() );
    REQUIRE( errText.find( kEntryToken ) == std::string::npos );

    // (b) both sources → pre-QGIS refusal naming the rule
    const std::filesystem::path tokenPath = scratch.path() / "mcp.token";
    writeFileMode( tokenPath, std::string( kEntryToken ) + "\n", 0600 );
    std::vector<std::string> args = { "--mcp-http", "0", "--mcp-http-token-file", tokenPath.string() };
    RefusalRun run = runEntry( scratch, args, std::chrono::seconds( 10 ), { tokenAssignment } );
    requireRefusal( run, joinArgs( args ), "not both" );
    REQUIRE( run.stderrText.find( kEntryToken ) == std::string::npos );

    // (c) set but empty → refusal, never a silent no-auth
    args = { "--mcp-http", "0" };
    run = runEntry( scratch, args, std::chrono::seconds( 10 ), { "SICNU_MCP_HTTP_TOKEN=" } );
    requireRefusal( run, joinArgs( args ) + " SICNU_MCP_HTTP_TOKEN=<empty>", "is set but empty" );

    // (d) a too-short env token is refused at listen time (post-QGIS), with
    // the contract reason and without the bytes
    run = runEntry( scratch, args, std::chrono::seconds( 120 ), { "SICNU_MCP_HTTP_TOKEN=tooshort" } );
    requireRefusal( run, joinArgs( args ), "minimum token length" );
    REQUIRE( run.stderrText.find( "tooshort" ) == std::string::npos );
}

// --- network-posture track (GOAL 04 WP-D): --mcp-http-allowed-origin gate -

TEST_CASE( "program entry --mcp-http-allowed-origin on the loopback posture refuses to start",
           "[mcp][http][entry][origin]" )
{
    // Entry-level rule (DECISIONS D-2): the flag requires a NON-loopback
    // host AND a token source. Loopback + no token is the default posture
    // — giving an allow-list there is a startup refusal naming the rule.
    ScratchDir scratch( "mcp-http-entry-origin-loopback" );
    const std::vector<std::string> args = { "--mcp-http", "0",
                                            "--mcp-http-allowed-origin",
                                            "http://192.0.2.77:8080" };
    const RefusalRun run = runEntry( scratch, args, std::chrono::seconds( 120 ) );
    requireRefusal( run, joinArgs( args ), "non-loopback" );
}

TEST_CASE( "program entry --mcp-http-allowed-origin on loopback with a token source "
           "still refuses (the flag is for remote clients)",
           "[mcp][http][entry][origin]" )
{
    ScratchDir scratch( "mcp-http-entry-origin-loopback-token" );
    const std::filesystem::path tokenPath = scratch.path() / "token.hex";
    writeFileMode( tokenPath, std::string( kEntryToken ) + "\n", 0600 );
    const std::vector<std::string> args = { "--mcp-http", "0",
                                            "--mcp-http-token-file", tokenPath.string(),
                                            "--mcp-http-allowed-origin",
                                            "http://192.0.2.77:8080" };
    const RefusalRun run = runEntry( scratch, args, std::chrono::seconds( 120 ) );
    requireRefusal( run, joinArgs( args ), "non-loopback" );
}

TEST_CASE( "program entry --mcp-http-allowed-origin with a non-loopback host and a token "
           "source passes the origin gate and fails at the kernel bind (documentation address)",
           "[mcp][http][entry][origin]" )
{
    // RFC 5737 documentation address: the origin gate ACCEPTS this
    // configuration (that is the point of the case — the refusal below is
    // the LISTEN failure, not the origin rule), and the bind then fails
    // because the address is not local. No reachable address is ever
    // bound (the #3017 D-16 discipline).
    ScratchDir scratch( "mcp-http-entry-origin-remote" );
    const std::filesystem::path tokenPath = scratch.path() / "token.hex";
    writeFileMode( tokenPath, std::string( kEntryToken ) + "\n", 0600 );
    const std::vector<std::string> args = { "--mcp-http", "0",
                                            "--mcp-http-host", "192.0.2.77",
                                            "--mcp-http-token-file", tokenPath.string(),
                                            "--mcp-http-allowed-origin",
                                            "http://192.0.2.77:8080" };
    const RefusalRun run = runEntry( scratch, args, std::chrono::seconds( 120 ) );
    REQUIRE( run.status != 0 );
    REQUIRE( run.stderrText.find( "could not start" ) != std::string::npos );
    // the ORIGIN gate did not fire — the failure is the bind
    REQUIRE( run.stderrText.find( "requires a non-loopback" ) == std::string::npos );
    REQUIRE( run.stderrText.find( kEntryToken ) == std::string::npos );
}

TEST_CASE( "program entry --mcp-http-allowed-origin refuses malformed origins",
           "[mcp][http][entry][origin]" )
{
    struct BadOrigin
    {
        const char *value;
        const char *reason;
    };
    const BadOrigin cases[] = {
        { "ftp://192.0.2.77", "http/https schemes only" },
        { "192.0.2.77:8080", "no scheme separator" },
        { "http://", "non-empty host" },
        { "http://192.0.2.77:8080/x", "path" },
        { "http://user@192.0.2.77:8080", "userinfo" },
        { "http://*.example.com", "wildcard" },
        { "http://192.0.2.77:notaport", "port must be 1..65535" },
        { "", "non-empty origin" },
    };
    for ( const BadOrigin &bad : cases )
    {
        ScratchDir scratch( "mcp-http-entry-origin-bad" );
        const std::vector<std::string> args = { "--mcp-http", "0",
                                                "--mcp-http-host", "192.0.2.77",
                                                "--mcp-http-token-file", "/unused",
                                                "--mcp-http-allowed-origin", bad.value };
        const RefusalRun run = runEntry( scratch, args, std::chrono::seconds( 120 ) );
        INFO( "origin: " << bad.value );
        requireRefusal( run, joinArgs( args ), bad.reason );
    }
}

// ── tls-and-push track (ADR 0225): TLS material flags, the plaintext
// guard and its explicit relief valve. ADDITION-only: every case below is
// new; no existing case was edited. Certificates are minted IN the test
// with the openssl CLI into the scratch dir (cases needing the CLI skip
// typed when it is absent — never counted as pass).

namespace
{

/// True when the openssl CLI can run (certificate-minting dependency of
/// the TLS cases below).
bool entryOpensslAvailable()
{
    const int rc = std::system( "openssl version >/dev/null 2>&1" );
    return WIFEXITED( rc ) && WEXITSTATUS( rc ) == 0;
}

/// Mints a self-signed RSA pair into the scratch dir. @p notAfter empty =
/// a valid 30-day pair; otherwise an explicit `-not_after` (an expired
/// pair; requires OpenSSL ≥ 3.4). Returns false when the CLI cannot mint.
bool mintPair( const ScratchDir &scratch, std::string *certOut, std::string *keyOut,
               const char *notAfter = nullptr )
{
    const std::string cert = ( scratch.path() / "cert.pem" ).string();
    const std::string key = ( scratch.path() / "key.pem" ).string();
    std::string command = "openssl req -x509 -newkey rsa:2048 -nodes -keyout '";
    command += key + "' -out '" + cert + "' -subj /CN=127.0.0.1 ";
    command += "-addext subjectAltName=IP:127.0.0.1,DNS:localhost -days 30";
    if ( notAfter != nullptr )
    {
        // an explicit past start is required too — the default start is
        // now, and an end before the start is an openssl error
        command += " -not_before 20190101000000Z ";
        command += std::string( " -not_after " ) + notAfter;
    }
    command += " >/dev/null 2>&1";
    const int rc = std::system( command.c_str() );
    if ( !( WIFEXITED( rc ) && WEXITSTATUS( rc ) == 0 )
         || !std::filesystem::exists( cert ) || !std::filesystem::exists( key ) )
        return false;
    // BOTH files ride the token-file contract: owner-only (openssl writes
    // 0644 by default — without this the listen() contract check refuses)
    std::filesystem::permissions( cert, std::filesystem::perms::owner_read
                                            | std::filesystem::perms::owner_write );
    std::filesystem::permissions( key, std::filesystem::perms::owner_read
                                            | std::filesystem::perms::owner_write );
    *certOut = cert;
    *keyOut = key;
    return true;
}

} // namespace

TEST_CASE( "program entry --mcp-http-tls-cert/key: exactly one half refuses to start "
           "naming the missing item",
           "[mcp][http][entry][tls]" )
{
    ScratchDir scratch( "mcp-http-entry-tls-half" );
    std::vector<std::string> args = { "--mcp-http", "0", "--mcp-http-tls-cert",
                                      ( scratch.path() / "cert.pem" ).string() };
    RefusalRun run = runEntry( scratch, args, std::chrono::seconds( 120 ) );
    requireRefusal( run, joinArgs( args ), "--mcp-http-tls-key" );

    args = { "--mcp-http", "0", "--mcp-http-tls-key", ( scratch.path() / "key.pem" ).string() };
    run = runEntry( scratch, args, std::chrono::seconds( 120 ) );
    requireRefusal( run, joinArgs( args ), "--mcp-http-tls-cert" );
}

TEST_CASE( "program entry: a non-loopback plaintext bind refuses without "
           "--mcp-http-allow-plaintext and names both remedies",
           "[mcp][http][entry][tls]" )
{
    // `0.0.0.0` is non-loopback per the guard and bindable on every host —
    // the refusal comes from the GUARD (before any bind), so the message
    // names the remedies, never the OS error.
    ScratchDir scratch( "mcp-http-entry-plain-guard" );
    const std::filesystem::path tokenPath = scratch.path() / "token";
    writeFileMode( tokenPath, std::string( kEntryToken ) + "\n", 0600 );
    const std::vector<std::string> args = { "--mcp-http", "0", "--mcp-http-host", "0.0.0.0",
                                            "--mcp-http-token-file", tokenPath.string() };
    const RefusalRun run = runEntry( scratch, args, std::chrono::seconds( 120 ) );
    requireRefusal( run, joinArgs( args ), "--mcp-http-allow-plaintext" );
    REQUIRE( run.stderrText.find( "--mcp-http-tls-cert" ) != std::string::npos );
}

TEST_CASE( "program entry: --mcp-http-allow-plaintext starts a non-loopback plaintext "
           "bind with one stderr warning",
           "[mcp][http][entry][tls]" )
{
    ScratchDir scratch( "mcp-http-entry-plain-allow" );
    const std::filesystem::path tokenPath = scratch.path() / "token";
    writeFileMode( tokenPath, std::string( kEntryToken ) + "\n", 0600 );
    ChildGuard child;
    int port = 0;
    launchHttpEntry( scratch, child, &port, std::chrono::seconds( 120 ), "0",
                     { "--mcp-http-host", "0.0.0.0", "--mcp-http-token-file",
                       tokenPath.string(), "--mcp-http-allow-plaintext" } );
    REQUIRE( port > 0 );
    // the warning line rode stderr (assign, not construction — the direct
    // brace form is a most-vexing-parse function declaration)
    std::ifstream errFile( scratch.path() / "entry.stderr", std::ios::binary );
    std::string errText;
    errText.assign( std::istreambuf_iterator<char>( errFile ),
                    std::istreambuf_iterator<char>() );
    REQUIRE( errText.find( "--mcp-http-allow-plaintext" ) != std::string::npos );
    REQUIRE( errText.find( "plaintext transport on a non-loopback bind" ) != std::string::npos );
    // the loopback client still answers (this test only ever CONNECTS 127.0.0.1)
    const std::string initializeBody =
        R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{}})";
    const std::string initializeRequest =
        "POST /mcp HTTP/1.1\r\nHost: 127.0.0.1\r\nContent-Type: application/json\r\n"
        "Authorization: Bearer " + std::string( kEntryToken ) + "\r\nContent-Length: "
        + std::to_string( initializeBody.size() ) + "\r\n\r\n" + initializeBody;
    const HttpReply init = httpRequest( port, initializeRequest );
    REQUIRE( init.status == 200 );
    REQUIRE( !init.sessionId.empty() );
    const int finalStatus = child.reap( std::chrono::seconds( 0 ), std::chrono::seconds( 30 ) );
    REQUIRE( finalStatus != -1 );
}

TEST_CASE( "program entry --mcp-http-tls-cert/key starts a TLS listener and "
           "announces the port",
           "[mcp][http][entry][tls]" )
{
    if ( !entryOpensslAvailable() )
        SKIP( "openssl CLI not available — TLS entry cases not-executed" );
    ScratchDir scratch( "mcp-http-entry-tls-start" );
    std::string cert;
    std::string key;
    REQUIRE( mintPair( scratch, &cert, &key ) );
    const std::filesystem::path tokenPath = scratch.path() / "token";
    writeFileMode( tokenPath, std::string( kEntryToken ) + "\n", 0600 );
    ChildGuard child;
    int port = 0;
    launchHttpEntry( scratch, child, &port, std::chrono::seconds( 120 ), "0",
                     { "--mcp-http-token-file", tokenPath.string(),
                       "--mcp-http-tls-cert", cert, "--mcp-http-tls-key", key } );
    REQUIRE( port > 0 );
    // no plaintext warning may appear on the TLS path
    std::ifstream errFile( scratch.path() / "entry.stderr", std::ios::binary );
    std::string errText;
    errText.assign( std::istreambuf_iterator<char>( errFile ),
                    std::istreambuf_iterator<char>() );
    REQUIRE( errText.find( "plaintext transport on a non-loopback bind" ) == std::string::npos );
    // a plaintext client must NOT get an HTTP answer (the listener is TLS):
    // the server aborts the handshake and closes — read() returns 0 / error
    // without any "HTTP/1." prefix ever arriving (gate 3, first clause)
    const int fd = ::socket( AF_INET, SOCK_STREAM, 0 );
    REQUIRE( fd >= 0 );
    timeval tv{};
    tv.tv_sec = 5;
    tv.tv_usec = 0;
    ::setsockopt( fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof( tv ) );
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons( static_cast<uint16_t>( port ) );
    REQUIRE( ::inet_pton( AF_INET, "127.0.0.1", &addr.sin_addr ) == 1 );
    REQUIRE( ::connect( fd, reinterpret_cast<sockaddr *>( &addr ), sizeof( addr ) ) == 0 );
    const char *request = "GET /mcp HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n";
    ( void )::write( fd, request, std::strlen( request ) );
    char buffer[64] = {};
    const ssize_t got = ::read( fd, buffer, sizeof( buffer ) - 1 );
    // whatever came back (a binary TLS alert or a bare close), it must not
    // be a valid HTTP response line
    REQUIRE( ( got <= 0 || std::memcmp( buffer, "HTTP/1.", 7 ) != 0 ) );
    ::close( fd );
    const int finalStatus = child.reap( std::chrono::seconds( 0 ), std::chrono::seconds( 30 ) );
    REQUIRE( finalStatus != -1 );
}

TEST_CASE( "program entry --mcp-http-tls-cert/key with an expired certificate refuses",
           "[mcp][http][entry][tls]" )
{
    if ( !entryOpensslAvailable() )
        SKIP( "openssl CLI not available — TLS entry cases not-executed" );
    ScratchDir scratch( "mcp-http-entry-tls-expired" );
    std::string cert;
    std::string key;
    if ( !mintPair( scratch, &cert, &key, "20200101000000Z" ) )
        SKIP( "this openssl cannot mint an expired certificate (-not_after unsupported)" );
    const std::filesystem::path tokenPath = scratch.path() / "token";
    writeFileMode( tokenPath, std::string( kEntryToken ) + "\n", 0600 );
    const std::vector<std::string> args = { "--mcp-http", "0",
                                            "--mcp-http-token-file", tokenPath.string(),
                                            "--mcp-http-tls-cert", cert,
                                            "--mcp-http-tls-key", key };
    const RefusalRun run = runEntry( scratch, args, std::chrono::seconds( 120 ) );
    requireRefusal( run, joinArgs( args ), "expired" );
}

TEST_CASE( "program entry --mcp-http-tls-cert/key with an over-permissive key refuses "
           "(token-file contract)",
           "[mcp][http][entry][tls]" )
{
    if ( !entryOpensslAvailable() )
        SKIP( "openssl CLI not available — TLS entry cases not-executed" );
    ScratchDir scratch( "mcp-http-entry-tls-perm" );
    std::string cert;
    std::string key;
    REQUIRE( mintPair( scratch, &cert, &key ) );
    std::filesystem::permissions( key, std::filesystem::perms::owner_read
                                           | std::filesystem::perms::owner_write
                                           | std::filesystem::perms::group_read
                                           | std::filesystem::perms::others_read );
    const std::filesystem::path tokenPath = scratch.path() / "token";
    writeFileMode( tokenPath, std::string( kEntryToken ) + "\n", 0600 );
    const std::vector<std::string> args = { "--mcp-http", "0",
                                            "--mcp-http-token-file", tokenPath.string(),
                                            "--mcp-http-tls-cert", cert,
                                            "--mcp-http-tls-key", key };
    const RefusalRun run = runEntry( scratch, args, std::chrono::seconds( 120 ) );
    requireRefusal( run, joinArgs( args ), "permissions too open" );
}
