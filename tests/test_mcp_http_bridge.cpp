// test_mcp_http_bridge.cpp — MCP Streamable HTTP transport, loopback only
// (GOAL 04 / WP-D; gate 4). Real TCP on 127.0.0.1 random ports: initialize
// and tools/list roundtrips, notification over SSE (via the public
// notifyOutputEvent seam after a real resources/subscribe), session rules
// (400/404), DELETE teardown, 8 MiB body cap, non-loopback binding refusal,
// Origin validation, endpoint/parse errors, header cap.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "agent/mcp_http_bridge.h"
#include "agent/mcp_server.h"
#include "app/diagnostics_bundle.h"

#include <QCoreApplication>
#include <QDeadlineTimer>
#include <cstdio>
#include <QEventLoop>
#include <QFile>
#include <QHostAddress>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>

#include <cstring>
#include <string>

using Catch::Matchers::ContainsSubstring;

namespace
{

QCoreApplication *ensureApp()
{
    if ( QCoreApplication::instance() == nullptr )
    {
        static int argc = 1;
        static char name[] = "test_mcp_http_bridge";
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
    bool hasHeader( const char *name ) const
    {
        return rawHeaders.toLower().contains( QByteArray( name ).toLower() + ":" );
    }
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

/// One blocking loopback HTTP request. Returns whatever arrived (a reply
/// with connected=false when the server closed before answering).
HttpReply httpRequest( quint16 port, const QByteArray &request, int timeoutMs = 5000,
                       bool readUntilClose = false )
{
    HttpReply reply;
    QTcpSocket socket;
    socket.connectToHost( QHostAddress::LocalHost, port );
    // the bridge lives in THIS thread: its QTcpServer only accepts and reads
    // when the thread's event loop spins, so plain waitFor* on the client
    // socket would starve it — drive everything through processEvents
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
            if ( okLength && contentLength >= 0 &&
                 received.size() >= headerEnd + 4 + contentLength )
            {
                reply.body = received.mid( headerEnd + 4, static_cast<int>( contentLength ) );
                break;
            }
            if ( !okLength && socket.state() != QTcpSocket::ConnectedState )
                break; // stream ended without Content-Length (SSE teardown)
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

QByteArray simplePost( const QByteArray &body, const QString &sessionId = QString() )
{
    QList<QPair<QByteArray, QByteArray>> extra;
    if ( !sessionId.isEmpty() )
        extra.append( { QByteArrayLiteral( "Mcp-Session-Id" ), sessionId.toLatin1() } );
    return postRequest( "/mcp", body, extra );
}

QJsonDocument parseJson( const QByteArray &body )
{
    return QJsonDocument::fromJson( body );
}

} // namespace

TEST_CASE( "initialize and tools/list roundtrip over loopback HTTP",
           "[mcp_http_bridge]" )
{
    ensureApp();
    McpHttpBridge bridge;
    QString bindError;
    REQUIRE( bridge.listen( QHostAddress::LocalHost, 0, &bindError ) );
    REQUIRE( bindError.isEmpty() );
    REQUIRE( bridge.port() > 0 );
    REQUIRE_FALSE( bridge.sessionActive() );

    // initialize → 200 + Mcp-Session-Id + result
    const HttpReply initReply = httpRequest(
        bridge.port(),
        simplePost( R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-06-18","capabilities":{},"clientInfo":{"name":"test","version":"0"}}})" ) );
    REQUIRE( initReply.status == 200 );
    REQUIRE( initReply.hasHeader( "Mcp-Session-Id" ) );
    const QString sessionId = initReply.header( "Mcp-Session-Id" );
    REQUIRE( sessionId.size() >= 32 );
    REQUIRE( sessionId == bridge.sessionId() );
    REQUIRE( bridge.sessionActive() );
    const QJsonDocument initJson = parseJson( initReply.body );
    REQUIRE( initJson.isObject() );
    REQUIRE( initJson.object().value( "result" ).isObject() );
    REQUIRE( initJson.object().value( "result" ).toObject().value( "protocolVersion" ).toString()
                 == "2024-11-05" );

    // notifications/initialized → 202, no body
    const HttpReply initedReply = httpRequest(
        bridge.port(),
        simplePost( R"({"jsonrpc":"2.0","method":"notifications/initialized"})", sessionId ) );
    REQUIRE( initedReply.status == 202 );

    // tools/list roundtrip with the session
    const HttpReply toolsReply = httpRequest(
        bridge.port(),
        simplePost( R"({"jsonrpc":"2.0","id":2,"method":"tools/list","params":{}})", sessionId ) );
    REQUIRE( toolsReply.status == 200 );
    const QJsonDocument toolsJson = parseJson( toolsReply.body );
    REQUIRE( toolsJson.isObject() );
    REQUIRE( toolsJson.object().value( "id" ) == 2 );
    REQUIRE( toolsJson.object().value( "result" ).toObject().value( "tools" ).isArray() );

    bridge.close();
    REQUIRE( bridge.port() == 0 );
}

TEST_CASE( "session rules: missing → 400, unknown → 404, second initialize → 400",
           "[mcp_http_bridge]" )
{
    ensureApp();
    McpHttpBridge bridge;
    REQUIRE( bridge.listen( 0 ) );

    // requests before any session are rejected 400
    const HttpReply early = httpRequest(
        bridge.port(), simplePost( R"({"jsonrpc":"2.0","id":1,"method":"tools/list","params":{}})" ) );
    REQUIRE( early.status == 400 );

    const HttpReply initReply = httpRequest(
        bridge.port(),
        simplePost( R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{}})" ) );
    REQUIRE( initReply.status == 200 );
    const QString sessionId = initReply.header( "Mcp-Session-Id" );
    REQUIRE( !sessionId.isEmpty() );

    // unknown session id → 404
    const HttpReply unknown = httpRequest(
        bridge.port(),
        simplePost( R"({"jsonrpc":"2.0","id":2,"method":"tools/list","params":{}})",
                    "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" ) );
    REQUIRE( unknown.status == 404 );

    // a second initialize while a session is live → 400
    const HttpReply again = httpRequest(
        bridge.port(),
        simplePost( R"({"jsonrpc":"2.0","id":3,"method":"initialize","params":{}})", sessionId ) );
    REQUIRE( again.status == 400 );

    bridge.close();
}

TEST_CASE( "DELETE ends the session; later requests answer 404", "[mcp_http_bridge]" )
{
    ensureApp();
    McpHttpBridge bridge;
    REQUIRE( bridge.listen( 0 ) );

    const HttpReply initReply = httpRequest(
        bridge.port(),
        simplePost( R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{}})" ) );
    REQUIRE( initReply.status == 200 );
    const QString sessionId = initReply.header( "Mcp-Session-Id" );

    bool ended = false;
    QObject::connect( &bridge, &McpHttpBridge::sessionEnded,
                      [&]( const QString & ) { ended = true; } );

    const HttpReply deleteReply = httpRequest(
        bridge.port(),
        "DELETE /mcp HTTP/1.1\r\nHost: 127.0.0.1\r\nMcp-Session-Id: " + sessionId.toLatin1()
            + "\r\nContent-Length: 0\r\n\r\n" );
    REQUIRE( deleteReply.status == 200 );
    REQUIRE( ended );
    REQUIRE( bridge.sessionId().isEmpty() );

    // the dead session no longer works
    const HttpReply after = httpRequest(
        bridge.port(),
        simplePost( R"({"jsonrpc":"2.0","id":2,"method":"tools/list","params":{}})", sessionId ) );
    REQUIRE( after.status == 404 );

    bridge.close();
}

TEST_CASE( "server notifications reach the SSE channel (subscribe → notifyOutputEvent)",
           "[mcp_http_bridge][sse]" )
{
    ensureApp();
    McpHttpBridge bridge;
    REQUIRE( bridge.listen( 0 ) );

    const HttpReply initReply = httpRequest(
        bridge.port(),
        simplePost( R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{}})" ) );
    REQUIRE( initReply.status == 200 );
    const QString sessionId = initReply.header( "Mcp-Session-Id" );

    // real subscription over HTTP (session key rebound by the bridge)
    const HttpReply subscribeReply = httpRequest(
        bridge.port(),
        simplePost(
            R"({"jsonrpc":"2.0","id":2,"method":"resources/subscribe","params":{"uri":"exp-rs://outputs/exec-http-1"}})",
            sessionId ) );
    REQUIRE( subscribeReply.status == 200 );
    const QJsonDocument subscribed = parseJson( subscribeReply.body );
    REQUIRE( subscribed.object().value( "result" ).isObject() );

    // open the SSE channel
    QTcpSocket sse;
    sse.connectToHost( QHostAddress::LocalHost, bridge.port() );
    REQUIRE( sse.waitForConnected( 2000 ) );
    sse.write( "GET /mcp HTTP/1.1\r\nHost: 127.0.0.1\r\nAccept: text/event-stream\r\nMcp-Session-Id: "
               + sessionId.toLatin1() + "\r\n\r\n" );
    sse.flush();
    REQUIRE( waitUntil( [&] { return sse.bytesAvailable() > 0; } ) );
    const QByteArray sseHead = sse.readAll();
    REQUIRE( sseHead.startsWith( "HTTP/1.1 200" ) );
    REQUIRE( sseHead.contains( "text/event-stream" ) );

    // a second stream is refused (single-client transport)
    const HttpReply secondStream = httpRequest(
        bridge.port(),
        "GET /mcp HTTP/1.1\r\nHost: 127.0.0.1\r\nAccept: text/event-stream\r\nMcp-Session-Id: "
            + sessionId.toLatin1() + "\r\n\r\n" );
    REQUIRE( secondStream.status == 503 );

    // drive a REAL server notification through the public seam
    sicnu::agent::OutputResourceEvent event;
    event.uri = "exp-rs://outputs/exec-http-1/asset-http-1";
    event.kind = "created";
    event.executionId = "exec-http-1";
    event.assetId = "asset-http-1";
    bridge.server()->notifyOutputEvent( event );

    // accumulate inside the wait predicate: processEvents() drives both the
    // server socket writes and the client-side delivery
    QByteArray sseData;
    REQUIRE( waitUntil(
        [&] {
            sseData += sse.readAll();
            return sseData.contains( "notifications/resources" );
        },
        8000 ) );
    REQUIRE( sseHead.startsWith( "HTTP/1.1 200" ) );
    REQUIRE( sseData.contains( "event: message" ) );
    REQUIRE( sseData.contains( "notifications/resources/updated" ) );
    REQUIRE( sseData.contains( "exp-rs://outputs/exec-http-1/asset-http-1" ) );
    sse.disconnectFromHost();

    bridge.close();
}

TEST_CASE( "8 MiB body cap answers 413", "[mcp_http_bridge]" )
{
    ensureApp();
    McpHttpBridge bridge;
    REQUIRE( bridge.listen( 0 ) );

    // The cap is enforced at header-parse time (Content-Length), before any
    // body byte is read or stored. The client therefore declares the
    // oversized body and holds the bytes back — sending all 8 MiB+1 would
    // race the server's response against a TCP reset from unread data and
    // say nothing about the enforcement point.
    QList<QPair<QByteArray, QByteArray>> none;
    const QByteArray oversizedBody( 8 * 1024 * 1024 + 1, 'x' );
    QByteArray oversizedHead = postRequest( "/mcp", oversizedBody );
    // keep the declared Content-Length but do not transmit the body
    const int headEnd = oversizedHead.indexOf( "\r\n\r\n" );
    REQUIRE( headEnd > 0 );
    const HttpReply reply = httpRequest( bridge.port(), oversizedHead.left( headEnd + 4 ), 15000 );
    REQUIRE( reply.status == 413 );

    bridge.close();
}

TEST_CASE( "non-loopback binding is refused, typed", "[mcp_http_bridge]" )
{
    ensureApp();
    McpHttpBridge bridge;
    QString error;
    REQUIRE_FALSE( bridge.listen( QHostAddress( "10.0.0.5" ), 0, &error ) );
    REQUIRE_THAT( error.toStdString(), ContainsSubstring( "loopback" ) );
    REQUIRE( bridge.port() == 0 );

    QString anyError;
    REQUIRE_FALSE( bridge.listen( QHostAddress::AnyIPv4, 0, &anyError ) );
    REQUIRE_THAT( anyError.toStdString(), ContainsSubstring( "loopback" ) );

    // the loopback binding still works afterwards
    REQUIRE( bridge.listen( 0 ) );
    REQUIRE( bridge.port() > 0 );
    bridge.close();
}

TEST_CASE( "transport errors: unknown endpoint, parse error, bad origin, oversized headers",
           "[mcp_http_bridge]" )
{
    ensureApp();
    McpHttpBridge bridge;
    REQUIRE( bridge.listen( 0 ) );

    // unknown endpoint
    const HttpReply wrongPath = httpRequest(
        bridge.port(),
        simplePost( R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{}})" ) );
    // (simplePost posts /mcp — build a wrong-path request explicitly)
    const HttpReply notFound = httpRequest(
        bridge.port(),
        postRequest( "/other", R"({"jsonrpc":"2.0","id":1,"method":"initialize"})" ) );
    REQUIRE( notFound.status == 404 );
    // simplePost DID reach /mcp and initialize ignores params, so it minted a
    // live session — reuse it below (a second initialize with a session id
    // would be rejected per spec, so the version gate is probed with ping).
    REQUIRE( wrongPath.status == 200 );
    REQUIRE( wrongPath.hasHeader( "Mcp-Session-Id" ) );
    const QString liveSession = wrongPath.header( "Mcp-Session-Id" );

    // parse error → 400
    const HttpReply badJson = httpRequest( bridge.port(), postRequest( "/mcp", "{not json" ) );
    REQUIRE( badJson.status == 400 );
    REQUIRE( parseJson( badJson.body ).object().value( "error" ).toObject().value( "code" ) == -32700 );

    // hostile origin (DNS rebinding shape) → 403
    QList<QPair<QByteArray, QByteArray>> evil;
    evil.append( { QByteArrayLiteral( "Origin" ), QByteArrayLiteral( "http://evil.example:80" ) } );
    const HttpReply originReply = httpRequest(
        bridge.port(),
        postRequest( "/mcp", R"({"jsonrpc":"2.0","id":1,"method":"initialize"})", evil ) );
    REQUIRE( originReply.status == 403 );

    // oversized headers → 431
    QByteArray junkHeader( 20 * 1024, 'a' );
    const HttpReply bigHeaders = httpRequest(
        bridge.port(),
        "POST /mcp HTTP/1.1\r\nHost: 127.0.0.1\r\nX-Junk: " + junkHeader + "\r\n\r\n", 5000 );
    REQUIRE( bigHeaders.status == 431 );

    // malformed protocol-version header → 400 (header gate precedes dispatch,
    // so this is unambiguous even with a valid session attached)
    QList<QPair<QByteArray, QByteArray>> badVersion;
    badVersion.append( { QByteArrayLiteral( "MCP-Protocol-Version" ), QByteArrayLiteral( "banana" ) } );
    badVersion.append( { QByteArrayLiteral( "Mcp-Session-Id" ), liveSession.toLatin1() } );
    const HttpReply versionReply = httpRequest(
        bridge.port(),
        postRequest( "/mcp", R"({"jsonrpc":"2.0","id":1,"method":"ping"})", badVersion ) );
    REQUIRE( versionReply.status == 400 );

    // a supported revision passes the version gate…
    QList<QPair<QByteArray, QByteArray>> goodVersion;
    goodVersion.append( { QByteArrayLiteral( "MCP-Protocol-Version" ), QByteArrayLiteral( "2025-03-26" ) } );
    goodVersion.append( { QByteArrayLiteral( "Mcp-Session-Id" ), liveSession.toLatin1() } );
    const HttpReply goodVersionReply = httpRequest(
        bridge.port(),
        postRequest( "/mcp", R"({"jsonrpc":"2.0","id":2,"method":"ping"})", goodVersion ) );
    REQUIRE( goodVersionReply.status == 200 );

    // …while a date-shaped but unsupported revision is 400 (spec: invalid OR
    // unsupported MCP-Protocol-Version MUST be rejected)
    QList<QPair<QByteArray, QByteArray>> futureVersion;
    futureVersion.append( { QByteArrayLiteral( "MCP-Protocol-Version" ), QByteArrayLiteral( "2030-01-01" ) } );
    futureVersion.append( { QByteArrayLiteral( "Mcp-Session-Id" ), liveSession.toLatin1() } );
    const HttpReply futureVersionReply = httpRequest(
        bridge.port(),
        postRequest( "/mcp", R"({"jsonrpc":"2.0","id":3,"method":"ping"})", futureVersion ) );
    REQUIRE( futureVersionReply.status == 400 );

    // chunked transfer encoding → 400 (loopback clients send Content-Length)
    const HttpReply chunked = httpRequest(
        bridge.port(),
        "POST /mcp HTTP/1.1\r\nHost: 127.0.0.1\r\nTransfer-Encoding: chunked\r\n\r\n"
        "1a\r\n{\"jsonrpc\":\"2.0\",\"id\":9,\"method\":\"ping\"}\r\n0\r\n\r\n" );
    REQUIRE( chunked.status == 400 );

    // error responses echo the request id (JSON-RPC correlation — the
    // transport must not collapse addressable errors to "id": null)
    const HttpReply unknownMethod = httpRequest(
        bridge.port(),
        simplePost( R"({"jsonrpc":"2.0","id":77,"method":"no/such/method"})", liveSession ) );
    REQUIRE( unknownMethod.status == 200 );
    REQUIRE( parseJson( unknownMethod.body ).object().value( "error" ).toObject().value( "code" )
             == -32601 );
    REQUIRE( parseJson( unknownMethod.body ).object().value( "id" ) == 77 );

    bridge.close();
}

TEST_CASE( "a header-less initialize replaces an orphaned session (crash recovery)",
           "[mcp_http_bridge]" )
{
    ensureApp();
    McpHttpBridge bridge;
    REQUIRE( bridge.listen( QHostAddress::LocalHost, 0 ) );

    const QByteArray initBody = R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{}})";
    const HttpReply first = httpRequest( bridge.port(), simplePost( initBody ) );
    REQUIRE( first.status == 200 );
    const QString deadSession = first.header( "Mcp-Session-Id" );
    REQUIRE( !deadSession.isEmpty() );

    // a NEW client (the previous one crashed without DELETE) initializes
    // header-less → the orphaned session is replaced, not refused forever
    const HttpReply second = httpRequest( bridge.port(), simplePost( initBody ) );
    REQUIRE( second.status == 200 );
    const QString newSession = second.header( "Mcp-Session-Id" );
    REQUIRE( !newSession.isEmpty() );
    REQUIRE( newSession != deadSession );

    // the old id is dead immediately; the new one works
    const HttpReply stale = httpRequest(
        bridge.port(), simplePost( R"({"jsonrpc":"2.0","id":3,"method":"ping"})", deadSession ) );
    REQUIRE( stale.status == 404 );
    const HttpReply fresh = httpRequest(
        bridge.port(), simplePost( R"({"jsonrpc":"2.0","id":4,"method":"ping"})", newSession ) );
    REQUIRE( fresh.status == 200 );

    // …while re-initializing WITH the live session id stays a spec 400
    const HttpReply again = httpRequest(
        bridge.port(),
        simplePost( R"({"jsonrpc":"2.0","id":5,"method":"initialize","params":{}})", newSession ) );
    REQUIRE( again.status == 400 );

    bridge.close();
}

TEST_CASE( "connection cap: past maxConnections a 503 is answered and the cap frees up",
           "[mcp_http_bridge]" )
{
    ensureApp();
    McpHttpBridge bridge;
    McpHttpBridge::Options options;
    options.maxConnections = 1;
    bridge.setOptions( options );
    REQUIRE( bridge.listen( QHostAddress::LocalHost, 0 ) );

    // squatter: declared body never completes, so the connection stays
    QTcpSocket squatter;
    squatter.connectToHost( QHostAddress::LocalHost, bridge.port() );
    REQUIRE( waitUntil( [&] { return squatter.state() == QAbstractSocket::ConnectedState; } ) );
    squatter.write( "POST /mcp HTTP/1.1\r\nHost: 127.0.0.1\r\nContent-Length: 99\r\n\r\n{x" );
    waitUntil( [&] { return false; }, 300 ); // let the accept land

    // The cap path answers instantly on accept — the server may write the
    // 503 and close before this socket's own Connected transition is
    // observed through the shared event loop, so the httpRequest helper's
    // connected gate can starve here. Drive the probe socket directly:
    // QTcpSocket queues writes made before the handshake completes.
    QTcpSocket overflowClient;
    overflowClient.connectToHost( QHostAddress::LocalHost, bridge.port() );
    overflowClient.write( "POST /mcp HTTP/1.1\r\nHost: 127.0.0.1\r\nContent-Length: 46\r\n\r\n"
                          "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\"}" );
    QByteArray capReply;
    REQUIRE( waitUntil( [&] {
        capReply += overflowClient.readAll();
        return capReply.contains( " 503 " );
    } ) );

    // once the squatter leaves, the cap frees up and the server works again
    squatter.abort();
    waitUntil( [&] { return false; }, 300 );
    const HttpReply after = httpRequest(
        bridge.port(),
        simplePost( R"({"jsonrpc":"2.0","id":2,"method":"initialize","params":{}})" ) );
    REQUIRE( after.status == 200 );

    bridge.close();
}

TEST_CASE( "close tolerates a still-registered overflow connection without an idle timer",
           "[mcp_http_bridge]" )
{
    ensureApp();
    McpHttpBridge bridge;
    McpHttpBridge::Options options;
    options.maxConnections = 1;
    bridge.setOptions( options );
    REQUIRE( bridge.listen( QHostAddress::LocalHost, 0 ) );

    // The bridge connected its own newConnection slot in the constructor.
    // This second slot therefore runs immediately after accept/overflow
    // handling but before the event loop can deliver the overflow socket's
    // disconnected cleanup — exactly the teardown window that dereferenced
    // the absent idleTimer (#2968).
    QTcpServer *listener = bridge.findChild<QTcpServer *>();
    REQUIRE( listener != nullptr );
    int accepted = 0;
    QObject::connect( listener, &QTcpServer::newConnection, &bridge, [&] {
        ++accepted;
        if ( accepted > 1 )
            bridge.close();
    } );

    QTcpSocket squatter;
    squatter.connectToHost( QHostAddress::LocalHost, bridge.port() );
    REQUIRE( waitUntil( [&] { return squatter.state() == QAbstractSocket::ConnectedState; } ) );
    squatter.write( "POST /mcp HTTP/1.1\r\nHost: 127.0.0.1\r\nContent-Length: 99\r\n\r\n{x" );
    REQUIRE( waitUntil( [&] { return accepted == 1; } ) );

    QTcpSocket overflowClient;
    overflowClient.connectToHost( QHostAddress::LocalHost, bridge.port() );
    overflowClient.write( "POST /mcp HTTP/1.1\r\nHost: 127.0.0.1\r\nContent-Length: 46\r\n\r\n"
                          "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\"}" );
    REQUIRE( waitUntil( [&] { return accepted > 1; } ) );
    CHECK( bridge.port() == 0 ); // close() ran inside the overflow accept window
    bridge.close();              // close stays safe to invoke again
}

namespace
{

/// Writes an owner-only token file (the McpHttpAuth::loadFromFile contract:
/// a 0644 default-umask file would be refused by the bridge outright).
QString writeTokenFile( QTemporaryDir &dir, const QByteArray &token )
{
    const QString path = dir.filePath( "token.hex" );
    QFile file( path );
    REQUIRE( file.open( QIODevice::WriteOnly ) );
    file.write( token + "\n" );
    file.close();
    REQUIRE( file.setPermissions( QFile::ReadOwner | QFile::WriteOwner ) );
    return path;
}

} // namespace

TEST_CASE( "bearer token gate: one uniform 401 envelope, duplicates refused, canary never echoed",
           "[mcp_http_bridge][auth]" )
{
    ensureApp();
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const QByteArray token = QByteArrayLiteral(
        "5a1c9e7b3f2d48069ec41a75b0d8f23e91ac57bd6042ef8913d7c6a0b9e4f528" );
    const QString tokenPath = writeTokenFile( dir, token );

    McpHttpBridge bridge;
    McpHttpBridge::Options options;
    options.tokenSource = tokenPath;
    bridge.setOptions( options );
    REQUIRE( bridge.listen( QHostAddress::LocalHost, 0 ) );

    const QByteArray initializeBody = QByteArrayLiteral(
        R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{}})" );

    // missing Authorization → the single uniform 401 envelope
    const HttpReply missing =
        httpRequest( bridge.port(), postRequest( "/mcp", initializeBody ), 5000, true );
    REQUIRE( missing.status == 401 );
    REQUIRE( missing.header( "WWW-Authenticate" ) == "Bearer" );
    REQUIRE( missing.header( "Connection" ) == "close" );
    REQUIRE( missing.body.contains( "unauthorized" ) );

    // wrong token (single byte off) / wrong scheme / duplicated header →
    // byte-identical envelope, never distinguishing the cause
    const HttpReply wrong = httpRequest(
        bridge.port(),
        postRequest( "/mcp", initializeBody,
                     { { "Authorization", "Bearer " + token.left( token.size() - 2 ) + "00" } } ),
        5000, true );
    const HttpReply scheme =
        httpRequest( bridge.port(),
                     postRequest( "/mcp", initializeBody, { { "Authorization", "Basic " + token } } ),
                     5000, true );
    const HttpReply duplicated = httpRequest(
        bridge.port(),
        postRequest( "/mcp", initializeBody,
                     { { "Authorization", "Bearer " + token }, { "Authorization", "Bearer " + token } } ),
        5000, true );
    REQUIRE( wrong.status == 401 );
    REQUIRE( wrong.body == missing.body );
    REQUIRE( scheme.status == 401 );
    REQUIRE( scheme.body == missing.body );
    REQUIRE( duplicated.status == 401 );
    REQUIRE( duplicated.body == missing.body );

    // canary discipline (gate 2): no token bytes in any header or body
    for ( const HttpReply *reply : { &missing, &wrong, &scheme, &duplicated } )
    {
        REQUIRE( !reply->rawHeaders.contains( token ) );
        REQUIRE( !reply->body.contains( token ) );
        REQUIRE( !reply->rawHeaders.contains( token.left( 16 ) ) );
        REQUIRE( !reply->body.contains( token.left( 16 ) ) );
    }

    // the correct token passes the gate and reaches normal routing
    const HttpReply good = httpRequest(
        bridge.port(), postRequest( "/mcp", initializeBody, { { "Authorization", "Bearer " + token } } ) );
    REQUIRE( good.status == 200 );
    REQUIRE( !good.header( "Mcp-Session-Id" ).isEmpty() );
}

TEST_CASE( "non-loopback binding unlocks only with a token source; loopback clients keep working",
           "[mcp_http_bridge][auth]" )
{
    ensureApp();
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const QByteArray token = QByteArrayLiteral(
        "7c1d2e3f4a5b6c7d8e9f0a1b2c3d4e5f6a7b8c9d0e1f2a3b4c5d6e7f8a9b0c1d" );
    const QString tokenPath = writeTokenFile( dir, token );
    const QByteArray initializeBody = QByteArrayLiteral(
        R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{}})" );

    // The guard is exercised on TEST-NET addresses (RFC 5737 / RFC 3849:
    // guaranteed non-local and non-routable), so no test ever binds a
    // reachable non-loopback interface — "the guard let it through" and
    // "the OS refused the address" are distinguishable by message.
    const QHostAddress testNet( QStringLiteral( "203.0.113.10" ) );
    const QHostAddress testNet6( QStringLiteral( "2001:db8::10" ) );
    REQUIRE( ( !testNet.isNull() && !testNet.isLoopback() ) );
    REQUIRE( ( !testNet6.isNull() && !testNet6.isLoopback() ) );

    // without a token source the historical typed refusal stands, for both
    // families and for the wildcard enums
    McpHttpBridge refused;
    QString bindError;
    REQUIRE( !refused.listen( testNet, 0, &bindError ) );
    REQUIRE_THAT( bindError.toStdString(), ContainsSubstring( "token source" ) );
    REQUIRE( !refused.listen( testNet6, 0, &bindError ) );
    REQUIRE_THAT( bindError.toStdString(), ContainsSubstring( "token source" ) );
    REQUIRE( !refused.listen( QHostAddress::AnyIPv4, 0, &bindError ) );
    REQUIRE_THAT( bindError.toStdString(), ContainsSubstring( "token source" ) );
    REQUIRE( refused.port() == 0 );

    // with a token source the guard lets a non-loopback address THROUGH to
    // the bind (which the OS then refuses: the address is not local) — the
    // error is the bind's, never the guard's
    McpHttpBridge unlocked;
    McpHttpBridge::Options options;
    options.tokenSource = tokenPath;
    unlocked.setOptions( options );
    REQUIRE( !unlocked.listen( testNet, 0, &bindError ) );
    REQUIRE_THAT( bindError.toStdString(), ContainsSubstring( "listen failed" ) );
    REQUIRE( !bindError.contains( "token source" ) );
    REQUIRE( unlocked.port() == 0 );

    // the same token source on loopback serves a loopback client end to end
    // (this test only ever connects 127.0.0.1)
    McpHttpBridge bridge;
    bridge.setOptions( options );
    REQUIRE( bridge.listen( QHostAddress::LocalHost, 0, &bindError ) );
    const HttpReply good = httpRequest(
        bridge.port(), postRequest( "/mcp", initializeBody, { { "Authorization", "Bearer " + token } } ) );
    REQUIRE( good.status == 200 );
    REQUIRE( !good.header( "Mcp-Session-Id" ).isEmpty() );
    REQUIRE( !good.body.contains( token ) );
}

TEST_CASE( "the diagnostic bundle's redaction masks the bearer line and the env assignment "
           "(gate 2, bundle clause)",
           "[mcp_http_bridge][auth]" )
{
    // Gate 2 names logs AND diagnostic bundles. Neither the bridge nor the
    // auth core ever writes the token, so the only way a canary could reach
    // the bundle is through a captured text line — which is exactly what
    // sicnu::app::bundle::redactText scrubs before anything is archived.
    const QByteArray token = QByteArrayLiteral(
        "5a1c9e7b3f2d48069ec41a75b0d8f23e91ac57bd6042ef8913d7c6a0b9e4f528" );
    const std::string canary( token.constData(), token.size() );
    const std::string bearerLine = "Authorization: Bearer " + canary;
    const std::string envLine = "SICNU_MCP_HTTP_TOKEN=" + canary;
    const std::string scrubbedBearer = sicnu::app::bundle::redactText( bearerLine );
    const std::string scrubbedEnv = sicnu::app::bundle::redactText( envLine );
    REQUIRE( scrubbedBearer != bearerLine );
    REQUIRE( scrubbedBearer.find( canary ) == std::string::npos );
    REQUIRE( scrubbedBearer.find( canary.substr( 0, 16 ) ) == std::string::npos );
    REQUIRE( scrubbedEnv != envLine );
    REQUIRE( scrubbedEnv.find( canary ) == std::string::npos );
    REQUIRE( scrubbedEnv.find( canary.substr( 0, 16 ) ) == std::string::npos );
}

TEST_CASE( "a second listen() never reloads or clears the token (no hot reload)",
           "[mcp_http_bridge][auth]" )
{
    // Review #2 F1: a re-listen on a live listener used to reset m_auth
    // before refusing — a rotated/removed token file would have turned a
    // live listener unauthenticated. Nothing may change on a refusal.
    ensureApp();
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const QByteArray token = QByteArrayLiteral(
        "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855" );
    const QString tokenPath = writeTokenFile( dir, token );
    const QByteArray initializeBody = QByteArrayLiteral(
        R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{}})" );

    McpHttpBridge bridge;
    McpHttpBridge::Options options;
    options.tokenSource = tokenPath;
    bridge.setOptions( options );
    QString error;
    REQUIRE( bridge.listen( QHostAddress::LocalHost, 0, &error ) );
    REQUIRE( error.isEmpty() );

    // the operator rotates the file out from under the live listener …
    REQUIRE( QFile::remove( tokenPath ) );
    REQUIRE( !bridge.listen( QHostAddress::LocalHost, 0, &error ) );
    REQUIRE_THAT( error.toStdString(), ContainsSubstring( "already listening" ) );
    // … and the loaded token is still the one enforcing the gate
    const HttpReply anonymous = httpRequest( bridge.port(), postRequest( "/mcp", initializeBody ), 5000, true );
    REQUIRE( anonymous.status == 401 );
    const HttpReply good = httpRequest( bridge.port(),
                                        postRequest( "/mcp", initializeBody, { { "Authorization", "Bearer " + token } } ) );
    REQUIRE( good.status == 200 );
}

TEST_CASE( "Options::token (in-memory source) gates like the file; both sources is a typed refusal",
           "[mcp_http_bridge][auth]" )
{
    ensureApp();
    const QByteArray token = QByteArrayLiteral(
        "9f86d081884c7d659a2feaa0c55ad015a3bf4f1b2b0b822cd15d6c15b0f00a08" );
    const QByteArray initializeBody = QByteArrayLiteral(
        R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{}})" );

    McpHttpBridge bridge;
    McpHttpBridge::Options options;
    options.token = QString::fromLatin1( token );
    bridge.setOptions( options );
    QString error;
    REQUIRE( bridge.listen( QHostAddress::LocalHost, 0, &error ) );
    REQUIRE( httpRequest( bridge.port(), postRequest( "/mcp", initializeBody ), 5000, true ).status == 401 );
    REQUIRE( httpRequest( bridge.port(),
                          postRequest( "/mcp", initializeBody, { { "Authorization", "Bearer " + token } } ) )
             .status == 200 );

    // both sources → refused before anything is bound; a short in-memory
    // token → refused with the contract reason and no token bytes
    McpHttpBridge conflicting;
    McpHttpBridge::Options both;
    both.token = QString::fromLatin1( token );
    both.tokenSource = QStringLiteral( "/nonexistent/token" );
    conflicting.setOptions( both );
    REQUIRE( !conflicting.listen( QHostAddress::LocalHost, 0, &error ) );
    REQUIRE_THAT( error.toStdString(), ContainsSubstring( "conflicting token sources" ) );
    REQUIRE( conflicting.port() == 0 );

    McpHttpBridge shortToken;
    McpHttpBridge::Options shortOptions;
    shortOptions.token = QStringLiteral( "tooshort" );
    shortToken.setOptions( shortOptions );
    REQUIRE( !shortToken.listen( QHostAddress::LocalHost, 0, &error ) );
    REQUIRE_THAT( error.toStdString(), ContainsSubstring( "minimum token length" ) );
    REQUIRE( !error.contains( "tooshort" ) );
    REQUIRE( shortToken.port() == 0 );
}

TEST_CASE( "Options::host drives the convenience listen(); a hostname is refused without resolution",
           "[mcp_http_bridge]" )
{
    ensureApp();
    QString reason;
    const auto capture = [&]( const QString &rejected ) { reason = rejected; };

    McpHttpBridge bridge;
    QObject::connect( &bridge, &McpHttpBridge::transportRejected, &bridge, capture );
    // the default host is the historical loopback
    REQUIRE( bridge.listen( 0 ) );
    REQUIRE( bridge.port() > 0 );
    reason.clear();
    REQUIRE( bridge.listen( 0 ) == false );
    REQUIRE_THAT( reason.toStdString(), ContainsSubstring( "already listening" ) );
    bridge.close();

    McpHttpBridge named;
    QObject::connect( &named, &McpHttpBridge::transportRejected, &named, capture );
    McpHttpBridge::Options options;
    options.host = QStringLiteral( "localhost" );
    named.setOptions( options );
    reason.clear();
    REQUIRE( !named.listen( 0 ) );
    REQUIRE_THAT( reason.toStdString(), ContainsSubstring( "literal IPv4/IPv6 only" ) );
    REQUIRE_THAT( reason.toStdString(), ContainsSubstring( "localhost" ) );
    REQUIRE( named.port() == 0 );
}

// tls-and-push WP-C (gate 5, server half): SSE frames carry monotone
// per-session `id:` lines, a reconnecting client's Last-Event-ID header is
// accepted verbatim (recorded, NOT replayed — the transport keeps no
// backlog), and the next event continues the server's own counter. The
// ADDITION-only rule holds: this case is new, no existing case was edited.
TEST_CASE( "SSE frames carry per-session event ids; Last-Event-ID is accepted without replay",
           "[mcp_http_bridge][sse][tls_push]" )
{
    ensureApp();
    McpHttpBridge bridge;
    REQUIRE( bridge.listen( 0 ) );

    const HttpReply initReply = httpRequest(
        bridge.port(),
        simplePost( R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{}})" ) );
    REQUIRE( initReply.status == 200 );
    const QString sessionId = initReply.header( "Mcp-Session-Id" );

    const HttpReply subscribeReply = httpRequest(
        bridge.port(),
        simplePost(
            R"({"jsonrpc":"2.0","id":2,"method":"resources/subscribe","params":{"uri":"exp-rs://outputs/exec-id-1"}})",
            sessionId ) );
    REQUIRE( subscribeReply.status == 200 );

    // a reconnecting client claims a forged/unknown Last-Event-ID: the
    // stream still opens and the event ids continue from the SERVER's own
    // counter (no replay from a claimed id — there is no backlog)
    QTcpSocket sse;
    sse.connectToHost( QHostAddress::LocalHost, bridge.port() );
    REQUIRE( sse.waitForConnected( 2000 ) );
    sse.write( "GET /mcp HTTP/1.1\r\nHost: 127.0.0.1\r\nAccept: text/event-stream\r\n"
               "Last-Event-ID: 999\r\nMcp-Session-Id: " + sessionId.toLatin1() + "\r\n\r\n" );
    sse.flush();
    QByteArray sseHead;
    REQUIRE( waitUntil( [&] {
        sseHead += sse.readAll();
        return sseHead.contains( "\r\n\r\n" );
    } ) );
    REQUIRE( sseHead.startsWith( "HTTP/1.1 200" ) );

    sicnu::agent::OutputResourceEvent first;
    first.uri = "exp-rs://outputs/exec-id-1/asset-id-1";
    first.kind = "created";
    first.executionId = "exec-id-1";
    first.assetId = "asset-id-1";
    bridge.server()->notifyOutputEvent( first );

    QByteArray frames;
    REQUIRE( waitUntil(
        [&] {
            frames += sse.readAll();
            return frames.contains( "asset-id-1" );
        },
        8000 ) );
    // the frame carries the server's counter (1), never the claimed id
    REQUIRE( frames.contains( "id: 1\r\n" ) );
    REQUIRE( frames.contains( "event: message\r\n" ) );
    REQUIRE( frames.contains( "notifications/resources/updated" ) );

    sicnu::agent::OutputResourceEvent second;
    second.uri = "exp-rs://outputs/exec-id-1/asset-id-2";
    second.kind = "created";
    second.executionId = "exec-id-1";
    second.assetId = "asset-id-2";
    bridge.server()->notifyOutputEvent( second );
    REQUIRE( waitUntil(
        [&] {
            frames += sse.readAll();
            return frames.contains( "id: 2\r\n" );
        },
        8000 ) );
    REQUIRE( frames.contains( "asset-id-2" ) );

    sse.disconnectFromHost();
    // the client reconnects (Last-Event-ID bookkeeping, no replay): the
    // stream opens again and continues at the next counter value
    QTcpSocket sse2;
    sse2.connectToHost( QHostAddress::LocalHost, bridge.port() );
    REQUIRE( sse2.waitForConnected( 2000 ) );
    sse2.write( "GET /mcp HTTP/1.1\r\nHost: 127.0.0.1\r\nAccept: text/event-stream\r\n"
                "Last-Event-ID: 2\r\nMcp-Session-Id: " + sessionId.toLatin1() + "\r\n\r\n" );
    sse2.flush();
    QByteArray head2;
    REQUIRE( waitUntil( [&] {
        head2 += sse2.readAll();
        return head2.contains( "\r\n\r\n" );
    } ) );
    REQUIRE( head2.startsWith( "HTTP/1.1 200" ) );
    sicnu::agent::OutputResourceEvent third;
    third.uri = "exp-rs://outputs/exec-id-1/asset-id-3";
    third.kind = "created";
    third.executionId = "exec-id-1";
    third.assetId = "asset-id-3";
    bridge.server()->notifyOutputEvent( third );
    QByteArray frames2;
    REQUIRE( waitUntil(
        [&] {
            frames2 += sse2.readAll();
            return frames2.contains( "id: 3\r\n" );
        },
        8000 ) );
    REQUIRE( frames2.contains( "asset-id-3" ) );
    sse2.disconnectFromHost();

    bridge.close();
}

TEST_CASE( "the plaintext guard judges the decoded address: an IPv4-mapped IPv6 form "
           "cannot slip past as unbindable",
           "[mcp_http_bridge][tls_and_push]" )
{
    ensureApp();
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const QByteArray token = QByteArrayLiteral(
        "3f8a1c5e7b9d2f4a6c8e0b2d4f6a8c0e2b4d6f8a0c2e4b6d8f0a2c4e6b8d0f3a" );
    const QString tokenPath = writeTokenFile( dir, token );

    // ::ffff:0.0.0.0 is the IPv4-mapped spelling of the wildcard: the raw
    // form matches neither the wildcard enums nor any interface address,
    // but it names the real 0.0.0.0 surface. The guard judges the decoded
    // value (review #2 F-3) — Linux happens to refuse a mapped bind, but
    // the refusal must not rest on that accident.
    const QHostAddress mappedAny( QStringLiteral( "::ffff:0.0.0.0" ) );
    REQUIRE( !mappedAny.isNull() );

    // no token source: the historical binding guard answers first (raw
    // judgment, master verbatim)
    McpHttpBridge refused;
    QString bindError;
    REQUIRE( !refused.listen( mappedAny, 0, &bindError ) );
    REQUIRE_THAT( bindError.toStdString(), ContainsSubstring( "token source" ) );

    // with a token source the NEW guard fires on the decoded wildcard and
    // names both remedies, exactly like the plain 0.0.0.0 form
    McpHttpBridge::Options options;
    options.tokenSource = tokenPath;
    refused.setOptions( options );
    REQUIRE( !refused.listen( mappedAny, 0, &bindError ) );
    REQUIRE_THAT( bindError.toStdString(),
                  ContainsSubstring( "refuses a non-loopback plaintext bind" ) );
    REQUIRE_THAT( bindError.toStdString(), ContainsSubstring( "--mcp-http-allow-plaintext" ) );
    REQUIRE( refused.port() == 0 );

    // the mapped LOOPBACK form stays loopback under the decoded judgment:
    // the new guard must NOT fire (whatever the OS does with the mapped
    // bind is the historical answer)
    McpHttpBridge mappedLoopback;
    mappedLoopback.setOptions( options );
    const bool bound = mappedLoopback.listen(
        QHostAddress( QStringLiteral( "::ffff:127.0.0.1" ) ), 0, &bindError );
    if ( bound )
    {
        REQUIRE( mappedLoopback.port() != 0 );
        mappedLoopback.close();
    }
    else
    {
        REQUIRE_THAT( bindError.toStdString(), ContainsSubstring( "listen failed" ) );
    }
    REQUIRE( !bindError.contains( "plaintext" ) );
}
