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
//      (a fixed-port launcher is restartable — the released-port contract).
//
// Loopback only, per the track envelope: the client connects to
// 127.0.0.1 and nothing else. POSIX-only (fork/exec + sockets), like the
// popen CLI-spawn family.
#include <catch2/catch_test_macros.hpp>

#include <json/json.h>

#include "support/offline_probe.h"

#include <csignal>
#include <cstring>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <thread>

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

#ifndef SICNU_TEST_APP
#error "SICNU_TEST_APP must point at sicnu_geo_rs"
#endif

namespace
{

/// Runs `bin --mcp-http 0`, reads stdout lines until the port JSON arrives
/// (deadline-bounded). Returns the child pid and the announced port; the
/// pipe stays open for the caller to close. @p portArg is the `--mcp-http`
/// value ("0" = random free port).
pid_t launchHttpEntry( const std::filesystem::path &workspace, int *port,
                       std::chrono::seconds deadline, const std::string &portArg = "0" )
{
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
        ::setenv( "QT_QPA_PLATFORM", "offscreen", 1 );
        ::setenv( "SICNU_MCP_WORKSPACE", workspace.c_str(), 1 );
        ::execl( SICNU_TEST_APP, SICNU_TEST_APP, "--mcp-http", portArg.c_str(),
                 static_cast<char *>( nullptr ) );
        // exec failed
        std::_Exit( 127 );
    }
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
            return pid;
        std::this_thread::sleep_for( std::chrono::milliseconds( 100 ) );
    }
    {
        std::ifstream errFile( stderrPath, std::ios::binary );
        std::string errText( ( std::istreambuf_iterator<char>( errFile ) ),
                             std::istreambuf_iterator<char>() );
        FAIL( "the entry did not announce its port within the deadline; stderr tail: "
              << errText.substr( errText.size() > 2000 ? errText.size() - 2000 : 0 ) );
    }
    return pid;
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

std::string postRequest( const std::string &body, const std::string &sessionId = {} )
{
    std::string request = "POST /mcp HTTP/1.1\r\nHost: 127.0.0.1\r\n"
                          "Content-Type: application/json\r\n"
                          "Accept: application/json, text/event-stream\r\n";
    if ( !sessionId.empty() )
        request += "Mcp-Session-Id: " + sessionId + "\r\n";
    request += "Content-Length: " + std::to_string( body.size() ) + "\r\nConnection: close\r\n\r\n";
    request += body;
    return request;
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

/// SIGTERM the child and wait (bounded) for it to exit; returns true when
/// it did. Returns early (false) when the child is already gone.
bool terminateAndWait( pid_t pid, std::chrono::seconds limit )
{
    if ( ::waitpid( pid, nullptr, WNOHANG ) == pid )
        return true;
    if ( ::kill( pid, SIGTERM ) != 0 )
        return false;
    const auto start = std::chrono::steady_clock::now();
    while ( std::chrono::steady_clock::now() - start < limit )
    {
        int status = 0;
        if ( ::waitpid( pid, &status, WNOHANG ) == pid )
            return true;
        std::this_thread::sleep_for( std::chrono::milliseconds( 200 ) );
    }
    return false;
}

} // namespace

TEST_CASE( "program entry --mcp-http serves MCP over loopback and releases the port",
           "[mcp][http][entry]" )
{
    const std::filesystem::path tmp =
        std::filesystem::temp_directory_path() / "mcp-http-entry";
    std::filesystem::remove_all( tmp );
    std::filesystem::create_directories( tmp );

    const auto startTime = std::chrono::steady_clock::now();
    int port = 0;
    const pid_t pid = launchHttpEntry( tmp, &port, std::chrono::seconds( 60 ) );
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

    // SIGTERM → the process exits → nobody listens and the port is free.
    REQUIRE( terminateAndWait( pid, std::chrono::seconds( 60 ) ) );
    REQUIRE( portReleased( port ) );

    // The real contract behind "released": a new instance takes the SAME
    // fixed port immediately (a fixed-port launcher must be restartable).
    {
        int relaunchedPort = 0;
        const pid_t relaunch = launchHttpEntry( tmp, &relaunchedPort, std::chrono::seconds( 60 ),
                                                std::to_string( port ) );
        REQUIRE( relaunchedPort == port );
        REQUIRE( terminateAndWait( relaunch, std::chrono::seconds( 60 ) ) );
    }

    std::filesystem::remove_all( tmp );
}

TEST_CASE( "program entry --mcp-http without a port argument refuses to start",
           "[mcp][http][entry]" )
{
    const std::filesystem::path tmp =
        std::filesystem::temp_directory_path() / "mcp-http-entry-badarg";
    std::filesystem::remove_all( tmp );
    std::filesystem::create_directories( tmp );

    const pid_t pid = ::fork();
    REQUIRE( pid >= 0 );
    if ( pid == 0 )
    {
        const int devNull = ::open( "/dev/null", O_WRONLY );
        ::dup2( devNull, STDOUT_FILENO );
        ::dup2( devNull, STDERR_FILENO );
        ::setenv( "QT_QPA_PLATFORM", "offscreen", 1 );
        ::execl( SICNU_TEST_APP, SICNU_TEST_APP, "--mcp-http", static_cast<char *>( nullptr ) );
        std::_Exit( 127 );
    }
    int status = 0;
    REQUIRE( ::waitpid( pid, &status, 0 ) == pid );
    REQUIRE( WIFEXITED( status ) );
    REQUIRE( WEXITSTATUS( status ) == EXIT_FAILURE );

    std::filesystem::remove_all( tmp );
}
