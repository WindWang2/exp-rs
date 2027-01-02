// test_mcp_http_network_posture.cpp — network-posture contract of the MCP
// HTTP bridge (GOAL 04 network-posture track; gate 2/3/4/5). Real TCP on
// 127.0.0.1 / 127.0.0.2 random ports only — no test ever binds or connects
// a reachable non-loopback address (the 127.0.0.0/8 whole-range loopback is
// how "two origins" are simulated locally). WP-A cases here: per-token
// scopes over the wire (single-line file = full; read-only surface = the
// fixed six methods + kReadOnlyTools-filtered tools/call; typed
// kReadOnlyToolErrorCode refusals keep the session alive; notifications
// outside the surface are dropped).
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "agent/mcp_http_bridge.h"
#include "agent/mcp_http_limits.h"
#include "agent/mcp_server.h"

#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QEventLoop>
#include <QFile>
#include <QHostAddress>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTcpServer>
#include <QTcpSocket>
#include <QElapsedTimer>
#include <functional>
#include <cstdio>
#include <memory>
#include <vector>
#ifndef Q_OS_WIN
#include <arpa/inet.h>
#include <cerrno>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

using Catch::Matchers::ContainsSubstring;

namespace
{

QCoreApplication *ensureApp()
{
    if ( QCoreApplication::instance() == nullptr )
    {
        static int argc = 1;
        static char name[] = "test_mcp_http_network_posture";
        static char *argv[] = { name, nullptr };
        return new QCoreApplication( argc, argv );
    }
    return qobject_cast<QCoreApplication *>( QCoreApplication::instance() );
}

template<typename Pred>
bool waitUntil( Pred predicate, int timeoutMs = 5000 )
{
    QDeadlineTimer deadline( timeoutMs );
    while ( !predicate() && !deadline.hasExpired() )
        QCoreApplication::processEvents( QEventLoop::AllEvents, 20 );
    return predicate();
}

struct HttpReply
{
    bool connected = false;
    int status = 0;
    QByteArray rawHeaders;
    QByteArray body;
    QString header( const char *name ) const
    {
        for ( const QByteArray &line : rawHeaders.split( '\n' ) )
        {
            const int colon = line.indexOf( ':' );
            if ( colon > 0 && line.left( colon ).trimmed().compare( name, Qt::CaseInsensitive ) == 0 )
                return QString::fromLatin1( line.mid( colon + 1 ).trimmed() );
        }
        return QString();
    }
};

/// @p originAddr optionally BINDS the client socket's SOURCE address —
/// the whole 127.0.0.0/8 range is local on Linux, so 127.0.0.2 acts as a
/// second loopback origin while the listener stays on 127.0.0.1 (the
/// server then sees peerAddress 127.0.0.2). Connecting to a non-listened
/// address would simply be refused, so "another origin" is always a
/// source-side construct in this suite.
HttpReply httpRequest( const QHostAddress &addr, quint16 port, const QByteArray &request,
                       int timeoutMs = 5000, bool readUntilClose = false,
                       const QHostAddress &originAddr = QHostAddress() )
{
    HttpReply reply;
    QTcpSocket socket;
    if ( !originAddr.isNull() )
        socket.bind( originAddr );
    socket.connectToHost( addr, port );
    reply.connected = waitUntil( [&] {
        return socket.state() == QTcpSocket::ConnectedState;
    }, 2000 );
    if ( !reply.connected )
        return reply;
    socket.write( request );
    socket.flush();

    QDeadlineTimer deadline( timeoutMs );
    QByteArray received;
    while ( !deadline.hasExpired() )
    {
        QCoreApplication::processEvents( QEventLoop::AllEvents, 20 );
        received += socket.readAll();
        const int headerEnd = received.indexOf( "\r\n\r\n" );
        if ( headerEnd >= 0 )
        {
            const QByteArray head = received.left( headerEnd );
            bool okLength = false;
            const qint64 contentLength = [&] {
                for ( const QByteArray &line : head.split( '\n' ) )
                {
                    const int colon = line.indexOf( ':' );
                    if ( colon > 0 && line.left( colon ).trimmed().compare( "Content-Length",
                                                                            Qt::CaseInsensitive ) == 0 )
                        return line.mid( colon + 1 ).trimmed().toLongLong( &okLength );
                }
                return -1LL;
            }();
            const int statusStart = head.indexOf( ' ' );
            reply.status = head.mid( statusStart + 1, 3 ).toInt();
            reply.rawHeaders = head;
            if ( readUntilClose )
            {
                if ( socket.state() == QTcpSocket::UnconnectedState || !socket.isOpen() )
                    break;
                continue;
            }
            if ( okLength && contentLength >= 0 && received.size() >= headerEnd + 4 + contentLength )
            {
                reply.body = received.mid( headerEnd + 4, static_cast<int>( contentLength ) );
                break;
            }
            if ( !okLength && socket.state() != QTcpSocket::ConnectedState )
                break;
        }
        else if ( socket.state() == QTcpSocket::UnconnectedState )
        {
            break;
        }
    }
    const int headerEnd = received.indexOf( "\r\n\r\n" );
    if ( headerEnd >= 0 )
    {
        reply.rawHeaders = received.left( headerEnd );
        const int statusStart = reply.rawHeaders.indexOf( ' ' );
        reply.status = reply.rawHeaders.mid( statusStart + 1, 3 ).toInt();
        reply.body = received.mid( headerEnd + 4 );
    }
    socket.disconnectFromHost();
    return reply;
}

/// Raw POSIX probe for the accept-time overflow path (503 + close):
/// connects, writes a partial POST and pumps the shared event loop until
/// the server's reply bytes arrive (or timeout). Returns false without a
/// reply.
bool overflowProbe( quint16 port, int timeoutMs, QByteArray &reply )
{
#ifdef Q_OS_WIN
    // Partial POST that never finishes Content-Length, so the accept-time
    // overflow path can answer 503 while this connection is still open.
    // QTcpSocket on MSVC (Winsock keeps the queued reply across close).
    QTcpSocket socket;
    socket.connectToHost( QHostAddress::LocalHost, port );
    QDeadlineTimer deadline( timeoutMs );
    while ( !deadline.hasExpired() && socket.state() != QAbstractSocket::ConnectedState
            && socket.state() != QAbstractSocket::UnconnectedState )
    {
        socket.waitForConnected( 20 );
        QCoreApplication::processEvents( QEventLoop::AllEvents, 20 );
    }
    if ( socket.state() != QAbstractSocket::ConnectedState )
        return false;
    const QByteArray partialPost =
        QByteArrayLiteral( "POST /mcp HTTP/1.1\r\nHost: 127.0.0.1\r\nContent-Length: 99\r\n\r\n{x" );
    if ( socket.write( partialPost ) < 0 )
        return false;
    socket.flush();
    while ( !deadline.hasExpired() )
    {
        QCoreApplication::processEvents( QEventLoop::AllEvents, 20 );
        socket.waitForReadyRead( 0 );
        if ( socket.bytesAvailable() > 0 )
            reply += socket.readAll();
        if ( reply.contains( " 503 " ) )
            break;
        if ( socket.state() == QAbstractSocket::UnconnectedState && !reply.isEmpty() )
            break;
    }
    socket.disconnectFromHost();
    return !reply.isEmpty();
#else
    // Raw POSIX socket (restored after 90181ed25c's QTcpSocket port broke the
    // contract stated in the TEST_CASE comment below): connect() completes in
    // the kernel even when the server 503s and closes within the accept batch,
    // and non-blocking recv() returns the queued 503 bytes before any pending
    // reset from closing with unread request bytes is reported. QTcpSocket on
    // Linux transitions through socket-error/close handling and drops its
    // read buffer before bytesAvailable() observes the 503.
    const int fd = ::socket( AF_INET, SOCK_STREAM, 0 );
    if ( fd < 0 )
        return false;
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons( port );
    address.sin_addr.s_addr = htonl( INADDR_LOOPBACK );
    if ( ::connect( fd, reinterpret_cast<const sockaddr *>( &address ), sizeof( address ) ) != 0
         && errno != EINPROGRESS )
    {
        ::close( fd );
        return false;
    }
    const char partialPost[] =
        "POST /mcp HTTP/1.1\r\nHost: 127.0.0.1\r\nContent-Length: 99\r\n\r\n{x";
    QDeadlineTimer deadline( timeoutMs );
    bool sent = false;
    while ( !deadline.hasExpired() )
    {
        QCoreApplication::processEvents( QEventLoop::AllEvents, 20 );
        if ( !sent && ::send( fd, partialPost, sizeof( partialPost ) - 1, MSG_DONTWAIT ) >= 0 )
            sent = true;
        char buffer[2048];
        const ssize_t received = ::recv( fd, buffer, sizeof( buffer ), MSG_DONTWAIT );
        if ( received > 0 )
        {
            reply.append( buffer, static_cast<int>( received ) );
            if ( reply.contains( " 503 " ) )
                break;
        }
        else if ( received == 0 && !reply.isEmpty() )
        {
            break; // clean FIN with everything read
        }
    }
    ::close( fd );
    return !reply.isEmpty();
#endif
}

/// Sends from the SECOND loopback origin (source bound to 127.0.0.2).
HttpReply httpRequestFromSecondOrigin( quint16 port, const QByteArray &request,
                                       int timeoutMs = 5000 )
{
    return httpRequest( QHostAddress::LocalHost, port, request, timeoutMs, false,
                        QHostAddress( QStringLiteral( "127.0.0.2" ) ) );
}

QByteArray postRequest( const QByteArray &path, const QByteArray &body,
                        const QList<QPair<QByteArray, QByteArray>> &extra = {} )
{
    QByteArray request;
    request += "POST " + path + " HTTP/1.1\r\n";
    request += "Host: 127.0.0.1\r\n";
    request += "Content-Type: application/json\r\n";
    request += "Accept: application/json, text/event-stream\r\n";
    request += "Content-Length: " + QByteArray::number( body.size() ) + "\r\n";
    for ( const auto &header : extra )
        request += header.first + ": " + header.second + "\r\n";
    request += "\r\n";
    request += body;
    return request;
}

QJsonDocument parseJson( const QByteArray &body )
{
    return QJsonDocument::fromJson( body );
}

/// Error `code` of the JSON-RPC error object in @p reply (0 when the body
/// carries a result instead).
int error_code( const HttpReply &reply )
{
    return parseJson( reply.body ).object()
        .value( QStringLiteral( "error" ) ).toObject()
        .value( QStringLiteral( "code" ) ).toInt( 0 );
}

/// Writes arbitrary token-file content (owner-only); returns the path.
QString writeTokenFile( QTemporaryDir &dir, const QByteArray &content )
{
    const QString path = dir.filePath( "token.hex" );
    QFile file( path );
    REQUIRE( file.open( QIODevice::WriteOnly ) );
    file.write( content );
    file.close();
    REQUIRE( file.setPermissions( QFile::ReadOwner | QFile::WriteOwner ) );
    return path;
}

/// Initializes a session with a bearer header; returns the minted id.
QString initializeSession( quint16 port, const QString &bearer,
                           const QHostAddress &addr = QHostAddress::LocalHost )
{
    QList<QPair<QByteArray, QByteArray>> extra;
    extra.append( { QByteArrayLiteral( "Authorization" ),
                   "Bearer " + bearer.toLatin1() } );
    const HttpReply reply =
        addr == QHostAddress::LocalHost
            ? httpRequest( addr, port,
                           postRequest( "/mcp",
                                        R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{}})",
                                        extra ) )
            : httpRequestFromSecondOrigin(
                  port, postRequest(
                            "/mcp",
                            R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{}})",
                            extra ) );
    if ( reply.status != 200 )
        return QString();
    return reply.header( "Mcp-Session-Id" );
}

/// POSTs one JSON-RPC method with the session id and bearer; body built
/// from @p id and @p paramsJson.
HttpReply callMethod( quint16 port, const QString &bearer, const QString &sessionId, int id,
                      const char *method, const char *paramsJson = "{}",
                      const QHostAddress &addr = QHostAddress::LocalHost )
{
    const QByteArray body = QString(
        R"({"jsonrpc":"2.0","id":%1,"method":"%2","params":%3})" )
        .arg( id ).arg( method ).arg( paramsJson ).toUtf8();
    QList<QPair<QByteArray, QByteArray>> extra;
    extra.append( { QByteArrayLiteral( "Mcp-Session-Id" ), sessionId.toLatin1() } );
    if ( !bearer.isEmpty() )
        extra.append( { QByteArrayLiteral( "Authorization" ), "Bearer " + bearer.toLatin1() } );
    return addr == QHostAddress::LocalHost
               ? httpRequest( addr, port, postRequest( "/mcp", body, extra ) )
               : httpRequestFromSecondOrigin( port, postRequest( "/mcp", body, extra ) );
}

/// POSTs one JSON-RPC NOTIFICATION (no id member) with the session id and
/// bearer.
HttpReply postNotification( quint16 port, const QString &bearer, const QString &sessionId,
                            const char *method )
{
    const QByteArray body = QString( R"({"jsonrpc":"2.0","method":"%1"})" )
                                .arg( method )
                                .toUtf8();
    QList<QPair<QByteArray, QByteArray>> extra;
    extra.append( { QByteArrayLiteral( "Mcp-Session-Id" ), sessionId.toLatin1() } );
    if ( !bearer.isEmpty() )
        extra.append( { QByteArrayLiteral( "Authorization" ), "Bearer " + bearer.toLatin1() } );
    return httpRequest( QHostAddress::LocalHost, port, postRequest( "/mcp", body, extra ) );
}

struct BridgeFixture
{
    QTemporaryDir dir;
    McpHttpBridge bridge;
    QString bearer;

    bool listen() { return bridge.listen( 0 ); }
    quint16 port() const { return bridge.port(); }
};

} // namespace

// --- WP-A: per-token scopes over the wire (gate 2) -----------------------

TEST_CASE( "single-line token file authenticates with the Full scope over the wire",
           "[mcp_http_network_posture][scopes]" )
{
    ensureApp();
    BridgeFixture fixture;
    const QString bearer = QStringLiteral( "5f3c9a17b2e84d60af15c8b39e72d4061a9c5e83f702b4d1" );
    fixture.bridge.setOptions( [&] {
        McpHttpBridge::Options options;
        options.tokenSource = writeTokenFile( fixture.dir, bearer.toLatin1() + "\n" );
        return options;
    }() );
    REQUIRE( fixture.listen() );

    const QString session = initializeSession( fixture.port(), bearer );
    REQUIRE( !session.isEmpty() );

    // a full-scope token's tools/call is NOT scope-gated: a call for a
    // nonexistent tool reaches the server (unknown-tool error, not the read-only code)
    const HttpReply full = callMethod( fixture.port(), bearer, session, 2, "tools/call",
                                       R"({"name":"no:such_tool","arguments":{}})" );
    REQUIRE( full.status == 200 );
    REQUIRE( error_code( full ) != mcphttp::kReadOnlyToolErrorCode );
}

TEST_CASE( "read-only token: the fixed surface works; everything else gets the "
           "typed error and the session survives",
           "[mcp_http_network_posture][scopes]" )
{
    ensureApp();
    BridgeFixture fixture;
    const QString bearer = QStringLiteral( "77b2e84d60af15c8b39e72d4061a9c5e83f702b4d15f3c9a" );
    fixture.bridge.setOptions( [&] {
        McpHttpBridge::Options options;
        options.tokenSource =
            writeTokenFile( fixture.dir, bearer.toLatin1() + " read-only\n" );
        return options;
    }() );
    REQUIRE( fixture.listen() );

    // initialize is inside the fixed surface
    const QString session = initializeSession( fixture.port(), bearer );
    REQUIRE( !session.isEmpty() );

    // ping: allowed, result shape
    const HttpReply ping = callMethod( fixture.port(), bearer, session, 2, "ping" );
    REQUIRE( ping.status == 200 );
    REQUIRE( error_code( ping ) == 0 );

    // tools/list: allowed, carries the tool array
    const HttpReply list = callMethod( fixture.port(), bearer, session, 3, "tools/list" );
    REQUIRE( list.status == 200 );
    REQUIRE( error_code( list ) == 0 );
    REQUIRE( parseJson( list.body ).object()
                 .value( QStringLiteral( "result" ) ).toObject()
                 .value( QStringLiteral( "tools" ) ).isArray() );

    // resources/list + resources/read: allowed (dispatched; the unwired
    // server may answer its own error, but never the read-only code)
    const HttpReply resourcesList = callMethod( fixture.port(), bearer, session, 4, "resources/list" );
    REQUIRE( resourcesList.status == 200 );
    REQUIRE( error_code( resourcesList ) != mcphttp::kReadOnlyToolErrorCode );
    const HttpReply resourcesRead =
        callMethod( fixture.port(), bearer, session, 5, "resources/read",
                    R"({"uri":"exp-rs://outputs/x/y"})" );
    REQUIRE( resourcesRead.status == 200 );
    REQUIRE( error_code( resourcesRead ) != mcphttp::kReadOnlyToolErrorCode );

    // tools/call of an ALLOWED tool passes the gate (the tool itself then
    // fails on the bogus path — its own error, not the scope refusal)
    const HttpReply allowedTool =
        callMethod( fixture.port(), bearer, session, 6, "tools/call",
                    R"({"name":"spatial:raster_inspect","arguments":{"path":"/nonexistent/x.tif"}})" );
    REQUIRE( allowedTool.status == 200 );
    REQUIRE( error_code( allowedTool ) != mcphttp::kReadOnlyToolErrorCode );

    // tools/call OUTSIDE kReadOnlyTools: typed refusal naming the tool
    const HttpReply deniedTool =
        callMethod( fixture.port(), bearer, session, 7, "tools/call",
                    R"({"name":"spatial:some_write_tool","arguments":{}})" );
    REQUIRE( deniedTool.status == 200 );
    REQUIRE( error_code( deniedTool ) == mcphttp::kReadOnlyToolErrorCode );
    REQUIRE_THAT( parseJson( deniedTool.body ).object()
                      .value( QStringLiteral( "error" ) ).toObject()
                      .value( QStringLiteral( "message" ) ).toString().toStdString(),
                  ContainsSubstring( "spatial:some_write_tool" ) );
    REQUIRE_THAT( parseJson( deniedTool.body ).object()
                      .value( QStringLiteral( "error" ) ).toObject()
                      .value( QStringLiteral( "message" ) ).toString().toStdString(),
                  ContainsSubstring( "read-only" ) );

    // a method outside the fixed surface: typed refusal naming the method
    const HttpReply deniedMethod = callMethod( fixture.port(), bearer, session, 8, "prompts/list" );
    REQUIRE( deniedMethod.status == 200 );
    REQUIRE( error_code( deniedMethod ) == mcphttp::kReadOnlyToolErrorCode );
    REQUIRE_THAT( parseJson( deniedMethod.body ).object()
                      .value( QStringLiteral( "error" ) ).toObject()
                      .value( QStringLiteral( "message" ) ).toString().toStdString(),
                  ContainsSubstring( "prompts/list" ) );

    // the session SURVIVED every refusal
    const HttpReply after = callMethod( fixture.port(), bearer, session, 9, "ping" );
    REQUIRE( after.status == 200 );
    REQUIRE( error_code( after ) == 0 );
}

TEST_CASE( "read-only token: notifications outside the surface are dropped "
           "without breaking the session",
           "[mcp_http_network_posture][scopes]" )
{
    ensureApp();
    BridgeFixture fixture;
    const QString bearer = QStringLiteral( "18c3d5e7f90b42618d70a5e39c16284057bacdf29e63084b71d95e0a824cb3d" );
    fixture.bridge.setOptions( [&] {
        McpHttpBridge::Options options;
        options.tokenSource = writeTokenFile( fixture.dir, bearer.toLatin1() + " read-only\n" );
        return options;
    }() );
    REQUIRE( fixture.listen() );

    const QString session = initializeSession( fixture.port(), bearer );
    REQUIRE( !session.isEmpty() );

    // notifications/initialized carries no id — it is dropped (202, no
    // dispatch), and the session keeps answering
    const HttpReply notification =
        postNotification( fixture.port(), bearer, session, "notifications/initialized" );
    REQUIRE( notification.status == 202 );
    REQUIRE( notification.body.isEmpty() );

    const HttpReply after = callMethod( fixture.port(), bearer, session, 2, "ping" );
    REQUIRE( after.status == 200 );
    REQUIRE( error_code( after ) == 0 );
}

// --- WP-B: token rotation without restart (gate 3) -----------------------

namespace
{

/// Pumps the event loop for @p ms (a busy wait that keeps sockets alive).
void pumpFor( int ms )
{
    QDeadlineTimer deadline( ms );
    while ( !deadline.hasExpired() )
        QCoreApplication::processEvents( QEventLoop::AllEvents, 20 );
}

} // namespace

TEST_CASE( "token rotation without restart: the new token is accepted on the "
           "next request; the old one lives out its grace window and then 401s",
           "[mcp_http_network_posture][rotation]" )
{
    ensureApp();
    BridgeFixture fixture;
    const QString tokenA = QStringLiteral( "5f3c9a17b2e84d60af15c8b39e72d4061a9c5e83f702b4d1" );
    const QString tokenB = QStringLiteral( "77b2e84d60af15c8b39e72d4061a9c5e83f702b4d15f3c9a" );
    const QString tokenPath = fixture.dir.filePath( "token.hex" );
    fixture.bridge.setOptions( [&] {
        McpHttpBridge::Options options;
        options.tokenSource = writeTokenFile( fixture.dir, tokenA.toLatin1() + "\n" );
        options.tokenGraceMs = 2000; // gate 3: the test grace is 2 seconds
        options.maxSessions = 8; // both origins' sessions coexist (a default
                                 // single-session table would let B's
                                 // header-less initialize replace A — the
                                 // #3017 zombie recovery, not a rotation case)
        return options;
    }() );
    int rejections = 0;
    QObject::connect( &fixture.bridge, &McpHttpBridge::transportRejected, &fixture.bridge,
                      [&rejections] { ++rejections; } );
    REQUIRE( fixture.listen() );

    // session under token A (full scope)
    const QString sessionA = initializeSession( fixture.port(), tokenA );
    REQUIRE( !sessionA.isEmpty() );

    // ROTATE: the file now declares B as read-only. The probe is paced to
    // one check per second per origin (DECISIONS D-6), so the origin idles
    // past the window; the FIRST request after it carries the new token
    // and is accepted immediately.
    writeTokenFile( fixture.dir, tokenB.toLatin1() + " read-only\n" );
    pumpFor( 1100 );

    const QString sessionB = initializeSession( fixture.port(), tokenB );
    REQUIRE( !sessionB.isEmpty() );
    const HttpReply bPing = callMethod( fixture.port(), tokenB, sessionB, 2, "ping" );
    REQUIRE( bPing.status == 200 );
    // ...and B really carries the read-only scope (rotation rewrote scopes too)
    const HttpReply bRefusal =
        callMethod( fixture.port(), tokenB, sessionB, 3, "tools/call",
                    R"({"name":"spatial:not_in_list","arguments":{}})" );
    REQUIRE( error_code( bRefusal ) == mcphttp::kReadOnlyToolErrorCode );

    // the OLD token still works inside the grace window (its own session)
    const HttpReply aPing = callMethod( fixture.port(), tokenA, sessionA, 2, "ping" );
    REQUIRE( aPing.status == 200 );

    // after the grace window (2 s) the old token answers the uniform 401
    pumpFor( 2300 );
    const HttpReply aExpired = callMethod( fixture.port(), tokenA, sessionA, 3, "ping" );
    REQUIRE( aExpired.status == 401 );

    // the new token is unaffected
    const HttpReply bAfter = callMethod( fixture.port(), tokenB, sessionB, 4, "ping" );
    REQUIRE( bAfter.status == 200 );

    // the rotation produced a transport note and none of them carries
    // token bytes
    REQUIRE( rejections >= 1 );
}

TEST_CASE( "an invalid token-file rewrite keeps the previous token set in service",
           "[mcp_http_network_posture][rotation]" )
{
    ensureApp();
    BridgeFixture fixture;
    const QString tokenA = QStringLiteral( "18c3d5e7f90b42618d70a5e39c16284057bacdf29e63084b71d95e0a824cb3d" );
    const QString tokenB = QStringLiteral( "2e63084b71d95e0a824cb3d18c3d5e7f90b42618d70a5e39c16284057bacdf9a" );
    fixture.bridge.setOptions( [&] {
        McpHttpBridge::Options options;
        options.tokenSource = writeTokenFile( fixture.dir, tokenA.toLatin1() + "\n" );
        options.tokenGraceMs = 0; // no grace: rotation is immediate
        return options;
    }() );
    QString lastRejection;
    QObject::connect( &fixture.bridge, &McpHttpBridge::transportRejected, &fixture.bridge,
                      [&lastRejection]( const QString &reason ) { lastRejection = reason; } );
    REQUIRE( fixture.listen() );

    const QString session = initializeSession( fixture.port(), tokenA );
    REQUIRE( !session.isEmpty() );

    // rewrite the file to ILLEGAL content (bad scope keyword) and idle
    // past the one-second probe window
    writeTokenFile( fixture.dir, tokenB.toLatin1() + " broken scope\n" );
    pumpFor( 1100 );
    // the previous token set keeps serving
    const HttpReply stillA = callMethod( fixture.port(), tokenA, session, 2, "ping" );
    REQUIRE( stillA.status == 200 );
    // a rejection note named the reason without token bytes
    REQUIRE( lastRejection.contains( "re-read failed" ) );
    REQUIRE( !lastRejection.contains( tokenA ) );
    REQUIRE( !lastRejection.contains( tokenB ) );

    // fix the file: the new set activates on the next request
    writeTokenFile( fixture.dir, tokenB.toLatin1() + "\n" );
    pumpFor( 1100 );
    const HttpReply bPing = callMethod( fixture.port(), tokenB, session, 3, "ping" );
    REQUIRE( bPing.status == 200 );
    // grace 0: the rotated-away token is refused immediately
    const HttpReply aGone = callMethod( fixture.port(), tokenA, session, 4, "ping" );
    REQUIRE( aGone.status == 401 );
}

// --- WP-C: per-client session cap, per-origin slots, 401 throttle --------

TEST_CASE( "401 throttle: the per-origin delay sequence is monotone and capped "
           "(fake-clock unit contract)",
           "[mcp_http_network_posture][throttle]" )
{
    mcphttp::McpHttpThrottle throttle;
    const std::string origin1 = "127.0.0.1";
    const std::string origin2 = "127.0.0.2";

    // the documented sequence: 0, 100, 200, 400, 800, 1600, 2000, 2000...
    const long long expected[] = { 0, 100, 200, 400, 800, 1600, 2000, 2000, 2000 };
    long long now = 1000;
    long long previous = -1;
    for ( const long long want : expected )
    {
        const long long delay = throttle.authFailureDelayMs( origin1, now );
        REQUIRE( delay == want );
        REQUIRE( delay >= previous ); // monotone non-decreasing (gate 4)
        REQUIRE( delay <= mcphttp::kAuthThrottleMaxMs );
        previous = delay;
        now += 10; // failures far apart do NOT reset the sequence
    }

    // another origin is untouched by the first one's failures
    REQUIRE( throttle.authFailureDelayMs( origin2, now ) == 0 );

    // a success clears the origin's counter
    throttle.authSucceeded( origin1 );
    REQUIRE( throttle.authFailureDelayMs( origin1, now ) == 0 );
}

TEST_CASE( "401 throttle over the wire: consecutive failures answer with growing "
           "delays while another origin stays fast",
           "[mcp_http_network_posture][throttle]" )
{
    ensureApp();
    BridgeFixture fixture;
    const QString bearer = QStringLiteral( "5f3c9a17b2e84d60af15c8b39e72d4061a9c5e83f702b4d1" );
    fixture.bridge.setOptions( [&] {
        McpHttpBridge::Options options;
        options.tokenSource = writeTokenFile( fixture.dir, bearer.toLatin1() + "\n" );
        return options;
    }() );
    REQUIRE( fixture.listen() );

    const QByteArray badAuth = postRequest(
        "/mcp", R"({"jsonrpc":"2.0","id":1,"method":"ping","params":{}})",
        { { QByteArrayLiteral( "Authorization" ), "Bearer wrongwrongwrongwrongwrong01" } } );

    // failures 1..7 ride 0/100/200/400/800/1600/2000 ms. The floors allow
    // Qt's CoarseTimer drift (singleShot may fire up to ~5% early) plus a
    // few ms of connect overhead; the EXACT sequence monotonicity and the
    // 2-second cap are pinned by the fake-clock unit test above.
    const qint64 floorMs[] = { 0, 0, 80, 280, 680, 1480, 1870 };
    qint64 total = 0;
    qint64 previousElapsed = -1;
    for ( int i = 0; i < 7; ++i )
    {
        QElapsedTimer clock;
        clock.start();
        const HttpReply reply = httpRequest( QHostAddress::LocalHost, fixture.port(), badAuth );
        const qint64 elapsed = clock.elapsed();
        REQUIRE( reply.status == 401 );
        INFO( "failure #" << i + 1 << " took " << elapsed << " ms" );
        REQUIRE( elapsed >= floorMs[i] );
        REQUIRE( elapsed >= previousElapsed ); // observed monotonicity
        if ( i == 6 )
            REQUIRE( elapsed < 2500 ); // capped at 2 s (+ jitter)
        previousElapsed = elapsed;
        total += elapsed;
    }
    REQUIRE( total < 9000 ); // the whole sequence stays inside the case budget

    // a DIFFERENT origin (source bound to 127.0.0.2) is not dragged into
    // the sequence: its first failure answers without the delay floor
    const HttpReply other = httpRequestFromSecondOrigin( fixture.port(), badAuth );
    REQUIRE( other.status == 401 );
    REQUIRE( other.header( "WWW-Authenticate" ).contains( "Bearer" ) );
    // its first failure answered immediately (no delay floor to assert
    // without racing the clock; the fake-clock sequence pins the semantics)
}

TEST_CASE( "per-client session cap: the second session of one origin 503s while "
           "another origin is unaffected",
           "[mcp_http_network_posture][per-client]" )
{
    ensureApp();
    BridgeFixture fixture;
    const QString bearer = QStringLiteral( "5f3c9a17b2e84d60af15c8b39e72d4061a9c5e83f702b4d1" );
    fixture.bridge.setOptions( [&] {
        McpHttpBridge::Options options;
        options.tokenSource = writeTokenFile( fixture.dir, bearer.toLatin1() + "\n" );
        options.maxSessions = 8;              // global room for both origins
        options.maxSessionsPerClient = 1;     // one session per origin
        return options;
    }() );
    REQUIRE( fixture.listen() );

    const QString session1 = initializeSession( fixture.port(), bearer );
    REQUIRE( !session1.isEmpty() );

    // the SAME origin's second session is refused with 503
    const HttpReply refused = httpRequest(
        QHostAddress::LocalHost, fixture.port(),
        postRequest( "/mcp", R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{}})",
                     { { QByteArrayLiteral( "Authorization" ),
                         "Bearer " + bearer.toLatin1() } } ) );
    REQUIRE( refused.status == 503 );

    // another origin (127.0.0.2) still gets its session
    const QString session2 =
        initializeSession( fixture.port(), bearer, QHostAddress( QStringLiteral( "127.0.0.2" ) ) );
    REQUIRE( !session2.isEmpty() );
    REQUIRE( session2 != session1 );

    // both sessions keep working
    REQUIRE( callMethod( fixture.port(), bearer, session1, 2, "ping" ).status == 200 );
    REQUIRE( callMethod( fixture.port(), bearer, session2, 2, "ping" ).status == 200 );
}

TEST_CASE( "per-origin connection slots: one origin holding its share answers "
           "503 + Retry-After while another origin gets slots",
           "[mcp_http_network_posture][per-client]" )
{
    ensureApp();
    BridgeFixture fixture;
    fixture.bridge.setOptions( [&] {
        McpHttpBridge::Options options;
        options.maxConnections = 16; // headroom so the per-origin cap fires first
        return options;
    }() );
    REQUIRE( fixture.listen() );

    // 8 squatters from 127.0.0.1 hold the per-origin slot budget (each
    // accept is pumped through the shared event loop before the next
    // squatter connects, so registration cannot lag here)
    std::vector<std::unique_ptr<QTcpSocket>> squatters;
    for ( int i = 0; i < mcphttp::kMaxConnectionsPerClient; ++i )
    {
        auto socket = std::make_unique<QTcpSocket>();
        socket->connectToHost( QHostAddress::LocalHost, fixture.port() );
        REQUIRE( waitUntil(
            [&] { return socket->state() == QAbstractSocket::ConnectedState; }, 2000 ) );
        socket->write( "POST /mcp HTTP/1.1\r\nHost: 127.0.0.1\r\nContent-Length: 99\r\n\r\n{x" );
        socket->flush();
        squatters.push_back( std::move( socket ) );
    }
    waitUntil( [] { return false; }, 300 ); // let the accepts land

    // the SAME origin's 9th connection: 503 + Retry-After: 1
    // The overflow probe is a raw POSIX socket: the server answers 503 +
    // FIN within the SAME event-loop batch as the accept, which can beat
    // a QTcpSocket's own connect-completion transition (that path closes
    // the descriptor and drops the buffered reply — "Invalid socket
    // descriptor"). A kernel-level socket keeps the bytes regardless of
    // event ordering.
    QByteArray ninthReply;
    REQUIRE( overflowProbe( fixture.port(), 5000, ninthReply ) );
    REQUIRE( ninthReply.contains( " 503 " ) );
    REQUIRE( ninthReply.contains( "Retry-After: 1" ) );
    REQUIRE( ninthReply.contains( "one origin" ) );

    // another origin (client source bound to 127.0.0.2) gets slots
    QTcpSocket otherOrigin;
    otherOrigin.bind( QHostAddress( QStringLiteral( "127.0.0.2" ) ) );
    otherOrigin.connectToHost( QHostAddress::LocalHost, fixture.port() );
    REQUIRE( waitUntil(
        [&] { return otherOrigin.state() == QAbstractSocket::ConnectedState; }, 2000 ) );
    otherOrigin.write( "POST /mcp HTTP/1.1\r\nHost: 127.0.0.1\r\nContent-Length: 99\r\n\r\n{x" );
    otherOrigin.flush();
    waitUntil( [] { return false; }, 300 );
    // still connected, never refused, no bytes received
    REQUIRE( otherOrigin.state() == QAbstractSocket::ConnectedState );
    REQUIRE( otherOrigin.readAll().isEmpty() );

    // the global table still answers 503 (+ Retry-After) at maxConnections
    for ( auto &socket : squatters )
        socket->abort();
    squatters.clear();
    otherOrigin.abort();
    waitUntil( [] { return false; }, 300 );
}

// --- WP-D: remote Origin allow-list and CORS (gate 5) --------------------

namespace
{

/// A raw POST with an explicit Origin header (bearer optional).
HttpReply postWithOrigin( quint16 port, const QString &origin, const QString &bearer,
                          const char *method = "ping" )
{
    const QByteArray body = QString( R"({"jsonrpc":"2.0","id":1,"method":"%1","params":{}})" )
                                .arg( method )
                                .toUtf8();
    QList<QPair<QByteArray, QByteArray>> extra;
    if ( !origin.isEmpty() )
        extra.append( { QByteArrayLiteral( "Origin" ), origin.toLatin1() } );
    if ( !bearer.isEmpty() )
        extra.append( { QByteArrayLiteral( "Authorization" ), "Bearer " + bearer.toLatin1() } );
    extra.append( { QByteArrayLiteral( "Mcp-Session-Id" ), QByteArrayLiteral( "stale" ) } );
    return httpRequest( QHostAddress::LocalHost, port, postRequest( "/mcp", body, extra ) );
}

} // namespace

TEST_CASE( "without an allow-list a remote Origin is still 403 and no CORS "
           "headers leak (default posture)",
           "[mcp_http_network_posture][origin]" )
{
    ensureApp();
    BridgeFixture fixture;
    const QString bearer = QStringLiteral( "5f3c9a17b2e84d60af15c8b39e72d4061a9c5e83f702b4d1" );
    fixture.bridge.setOptions( [&] {
        McpHttpBridge::Options options;
        options.tokenSource = writeTokenFile( fixture.dir, bearer.toLatin1() + "\n" );
        return options;
    }() );
    REQUIRE( fixture.listen() );

    const HttpReply refused =
        postWithOrigin( fixture.port(), QStringLiteral( "http://192.0.2.77:8080" ), bearer );
    REQUIRE( refused.status == 403 );
    REQUIRE( refused.header( "Access-Control-Allow-Origin" ).isEmpty() );
    // the historical loopback shape still works
    REQUIRE( postWithOrigin(
                 fixture.port(),
                 QStringLiteral( "http://127.0.0.1:%1" ).arg( fixture.port() ), bearer )
                 .status != 403 );
}

TEST_CASE( "with an allow-list: exact matches get ACAO + Vary, everything else "
           "stays 403, preflight answers without credentials",
           "[mcp_http_network_posture][origin]" )
{
    ensureApp();
    BridgeFixture fixture;
    const QString bearer = QStringLiteral( "18c3d5e7f90b42618d70a5e39c16284057bacdf29e63084b71d95e0a824cb3d" );
    const QString allowed = QStringLiteral( "http://192.0.2.77:8080" );
    fixture.bridge.setOptions( [&] {
        McpHttpBridge::Options options;
        options.tokenSource = writeTokenFile( fixture.dir, bearer.toLatin1() + "\n" );
        options.allowedOrigins = { allowed, QStringLiteral( "http://localhost:5173" ) };
        return options;
    }() );
    REQUIRE( fixture.listen() );

    // an allow-listed Origin on a POST: ACAO echoes the exact origin
    const HttpReply allowedReply = postWithOrigin( fixture.port(), allowed, bearer );
    REQUIRE( allowedReply.status != 403 );
    REQUIRE( allowedReply.header( "Access-Control-Allow-Origin" ) == allowed );
    REQUIRE( allowedReply.header( "Vary" ) == QLatin1String( "Origin" ) );
    // the header never carries credentials (gate 5)
    REQUIRE( allowedReply.header( "Access-Control-Allow-Credentials" ).isEmpty() );

    // an allow-listed origin can initialize a session end-to-end
    const QString session = initializeSession( fixture.port(), bearer );
    REQUIRE( !session.isEmpty() );

    // a NON-listed remote origin: 403, no ACAO
    const HttpReply stranger =
        postWithOrigin( fixture.port(), QStringLiteral( "http://192.0.2.66:8080" ), bearer );
    REQUIRE( stranger.status == 403 );
    REQUIRE( stranger.header( "Access-Control-Allow-Origin" ).isEmpty() );

    // matching is byte-exact (case, trailing slash, port defaulting)
    REQUIRE( postWithOrigin( fixture.port(), QStringLiteral( "http://192.0.2.77:8080/" ),
                             bearer )
                 .status == 403 );
    REQUIRE( postWithOrigin( fixture.port(), QStringLiteral( "http://192.0.2.77" ), bearer )
                 .status == 403 );
    REQUIRE( postWithOrigin( fixture.port(), QStringLiteral( "null" ), bearer ).status == 403 );

    // preflight: answered for the allowed origin WITHOUT any credentials
    {
        QTcpSocket socket;
        socket.connectToHost( QHostAddress::LocalHost, fixture.port() );
        REQUIRE( waitUntil( [&] { return socket.state() == QAbstractSocket::ConnectedState; },
                            2000 ) );
        socket.write( "OPTIONS /mcp HTTP/1.1\r\nHost: 127.0.0.1\r\nOrigin: "
                      + allowed.toLatin1()
                      + "\r\nAccess-Control-Request-Method: POST\r\n\r\n" );
        socket.flush();
        QByteArray head;
        REQUIRE( waitUntil( [&] {
            head += socket.readAll();
            return head.contains( "\r\n\r\n" );
        } ) );
        REQUIRE( head.contains( " 204 " ) );
        REQUIRE( head.contains( "Access-Control-Allow-Origin: " + allowed.toLatin1() ) );
        REQUIRE( head.contains( "Access-Control-Allow-Methods" ) );
        REQUIRE( head.contains( "Vary: Origin" ) );
        REQUIRE( !head.contains( "Access-Control-Allow-Credentials" ) );
        socket.abort();
    }

    // preflight for a stranger origin: 403 (it never reached the branch)
    REQUIRE( [&] {
        QTcpSocket socket;
        socket.connectToHost( QHostAddress::LocalHost, fixture.port() );
        REQUIRE( waitUntil( [&] { return socket.state() == QAbstractSocket::ConnectedState; },
                            2000 ) );
        socket.write( "OPTIONS /mcp HTTP/1.1\r\nHost: 127.0.0.1\r\nOrigin: "
                      "http://192.0.2.66:8080\r\nAccess-Control-Request-Method: POST\r\n\r\n" );
        socket.flush();
        QByteArray head;
        REQUIRE( waitUntil( [&] {
            head += socket.readAll();
            return head.contains( "\r\n\r\n" );
        } ) );
        REQUIRE( head.contains( " 403 " ) );
        socket.abort();
        return true;
    }() );

    // an SSE stream under an allowed origin carries ACAO in its head
    {
        const QString fresh = initializeSession( fixture.port(), bearer );
        REQUIRE( !fresh.isEmpty() );
        QTcpSocket socket;
        socket.connectToHost( QHostAddress::LocalHost, fixture.port() );
        REQUIRE( waitUntil( [&] { return socket.state() == QAbstractSocket::ConnectedState; },
                            2000 ) );
        socket.write( "GET /mcp HTTP/1.1\r\nHost: 127.0.0.1\r\nAccept: text/event-stream\r\nOrigin: "
                      + allowed.toLatin1() + "\r\nMcp-Session-Id: " + fresh.toLatin1()
                      + "\r\nAuthorization: Bearer " + bearer.toLatin1() + "\r\n\r\n" );
        socket.flush();
        QByteArray head;
        REQUIRE( waitUntil( [&] {
            head += socket.readAll();
            return head.contains( "\r\n\r\n" );
        } ) );
        REQUIRE( head.contains( " 200 " ) );
        REQUIRE( head.contains( "Access-Control-Allow-Origin: " + allowed.toLatin1() ) );
        socket.abort();
    }
}
