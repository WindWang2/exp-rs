// test_mcp_http_sessions.cpp — multi-session contract of the MCP HTTP
// bridge (GOAL 04 WP-B; gate 3). Real TCP on 127.0.0.1 random ports:
// two concurrent sessions must not cross-contaminate subscriptions or
// notifications, capacity answers 503, idle reaping frees capacity
// (multi-session only — the default single-session posture never reaps),
// and one session's DELETE never touches another.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "agent/mcp_http_bridge.h"
#include "agent/mcp_server.h"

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
#include <functional>
#include <vector>

using Catch::Matchers::ContainsSubstring;

namespace
{

QCoreApplication *ensureApp()
{
    if ( QCoreApplication::instance() == nullptr )
    {
        static int argc = 1;
        static char name[] = "test_mcp_http_sessions";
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

HttpReply httpRequest( quint16 port, const QByteArray &request, int timeoutMs = 5000,
                       bool readUntilClose = false )
{
    HttpReply reply;
    QTcpSocket socket;
    socket.connectToHost( QHostAddress::LocalHost, port );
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

QByteArray getStreamRequest( const QString &sessionId )
{
    return "GET /mcp HTTP/1.1\r\nHost: 127.0.0.1\r\nAccept: text/event-stream\r\nMcp-Session-Id: "
           + sessionId.toLatin1() + "\r\n\r\n";
}

const char *kInitializeBody =
    R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{}})";
const char *kToolsListBody =
    R"({"jsonrpc":"2.0","id":2,"method":"tools/list","params":{}})";

/// Initializes a session over HTTP and returns the minted id ("" on failure).
QString initializeSession( quint16 port, const QList<QPair<QByteArray, QByteArray>> &extra = {} )
{
    const HttpReply reply = httpRequest( port, postRequest( "/mcp", kInitializeBody, extra ) );
    if ( reply.status != 200 )
        return QString();
    return reply.header( "Mcp-Session-Id" );
}

/// Opens a per-session SSE stream; returns the response head bytes.
QByteArray openStream( QTcpSocket &socket, quint16 port, const QString &sessionId )
{
    socket.connectToHost( QHostAddress::LocalHost, port );
    REQUIRE( waitUntil( [&] { return socket.state() == QTcpSocket::ConnectedState; }, 2000 ) );
    socket.write( getStreamRequest( sessionId ) );
    socket.flush();
    QByteArray head;
    REQUIRE( waitUntil( [&] {
        head += socket.readAll();
        return head.contains( "\r\n\r\n" );
    } ) );
    return head.left( head.indexOf( "\r\n\r\n" ) );
}

/// Drives one REAL server notification through the public seam.
void notifyAsset( McpServer *server, const char *executionId, const char *assetId )
{
    sicnu::agent::OutputResourceEvent event;
    event.uri = QStringLiteral( "exp-rs://outputs/%1/%2" )
                    .arg( QString::fromLatin1( executionId ), QString::fromLatin1( assetId ) )
                    .toStdString();
    event.kind = "created";
    event.executionId = executionId;
    event.assetId = assetId;
    server->notifyOutputEvent( event );
}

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

TEST_CASE( "two concurrent sessions stay isolated (subscriptions, notifications, DELETE)",
           "[mcp_http_sessions]" )
{
    ensureApp();
    McpHttpBridge bridge;
    McpHttpBridge::Options options;
    options.maxSessions = 2;
    bridge.setOptions( options );

    // the setup hook records every per-session McpServer instance so the
    // test can drive notifications through exactly one server at a time
    std::vector<McpServer *> servers;
    int startedCount = 0;
    bridge.setServerSetup( [&]( McpServer *server ) {
        servers.push_back( server );
    } );
    QObject::connect( &bridge, &McpHttpBridge::sessionStarted, &bridge,
                      [&] { ++startedCount; } );
    REQUIRE( bridge.listen( 0 ) );
    REQUIRE( servers.size() == 1 ); // the primary instance, wired by the hook

    const QString sessionA = initializeSession( bridge.port() );
    const QString sessionB = initializeSession( bridge.port() );
    REQUIRE( !sessionA.isEmpty() );
    REQUIRE( !sessionB.isEmpty() );
    REQUIRE( sessionA != sessionB );
    REQUIRE( servers.size() == 2 ); // a second instance was created for B
    REQUIRE( startedCount == 2 );

    // a live session re-initializing itself is the spec's 400
    const HttpReply reinitB = httpRequest( bridge.port(),
        postRequest( "/mcp", kInitializeBody, { { "Mcp-Session-Id", sessionB.toLatin1() } } ) );
    REQUIRE( reinitB.status == 400 );

    // independent subscriptions (distinct URIs per session)
    const HttpReply subscribeA = httpRequest( bridge.port(),
        simplePost( R"({"jsonrpc":"2.0","id":2,"method":"resources/subscribe","params":{"uri":"exp-rs://outputs/exec-sess-a"}})",
                    sessionA ) );
    REQUIRE( subscribeA.status == 200 );
    const HttpReply subscribeB = httpRequest( bridge.port(),
        simplePost( R"({"jsonrpc":"2.0","id":2,"method":"resources/subscribe","params":{"uri":"exp-rs://outputs/exec-sess-b"}})",
                    sessionB ) );
    REQUIRE( subscribeB.status == 200 );

    // each session opens its own SSE stream (the old single-channel 503
    // would fire here — the multi-session transport allows one per session)
    QTcpSocket streamA;
    const QByteArray headA = openStream( streamA, bridge.port(), sessionA );
    REQUIRE( headA.startsWith( "HTTP/1.1 200" ) );
    QTcpSocket streamB;
    const QByteArray headB = openStream( streamB, bridge.port(), sessionB );
    REQUIRE( headB.startsWith( "HTTP/1.1 200" ) );

    // notifications from ONE server reach only THAT session's stream
    QByteArray dataA;
    QByteArray dataB;
    notifyAsset( servers[0], "exec-sess-a", "asset-a-only" );
    REQUIRE( waitUntil( [&] {
        dataA += streamA.readAll();
        return dataA.contains( "asset-a-only" );
    }, 8000 ) );
    dataB += streamB.readAll();
    REQUIRE( !dataB.contains( "asset-a-only" ) );

    notifyAsset( servers[1], "exec-sess-b", "asset-b-only" );
    REQUIRE( waitUntil( [&] {
        dataB += streamB.readAll();
        return dataB.contains( "asset-b-only" );
    }, 8000 ) );
    dataA += streamA.readAll();
    REQUIRE( !dataA.contains( "asset-b-only" ) );

    // interleaved requests route to the right server instance
    const HttpReply toolsA = httpRequest( bridge.port(), simplePost( kToolsListBody, sessionA ) );
    REQUIRE( toolsA.status == 200 );
    const HttpReply toolsB = httpRequest( bridge.port(), simplePost( kToolsListBody, sessionB ) );
    REQUIRE( toolsB.status == 200 );

    // DELETE A: B keeps working, on both request and stream paths
    const HttpReply deleteA = httpRequest( bridge.port(),
        QByteArray( "DELETE /mcp HTTP/1.1\r\nHost: 127.0.0.1\r\nMcp-Session-Id: "
                    + sessionA.toLatin1() + "\r\n\r\n" ) );
    REQUIRE( deleteA.status == 200 );
    const HttpReply toolsAAfter = httpRequest( bridge.port(), simplePost( kToolsListBody, sessionA ) );
    REQUIRE( toolsAAfter.status == 404 );
    const HttpReply toolsBAfter = httpRequest( bridge.port(), simplePost( kToolsListBody, sessionB ) );
    REQUIRE( toolsBAfter.status == 200 );
    dataB += streamB.readAll();
    notifyAsset( servers[1], "exec-sess-b", "asset-b-late" );
    REQUIRE( waitUntil( [&] {
        dataB += streamB.readAll();
        return dataB.contains( "asset-b-late" );
    }, 8000 ) );

    streamA.disconnectFromHost();
    streamB.disconnectFromHost();
    bridge.close();
}

TEST_CASE( "session capacity: a full table answers 503 and frees up on DELETE",
           "[mcp_http_sessions]" )
{
    ensureApp();
    McpHttpBridge bridge;
    McpHttpBridge::Options options;
    options.maxSessions = 2;
    bridge.setOptions( options );
    REQUIRE( bridge.listen( 0 ) );

    const QString sessionA = initializeSession( bridge.port() );
    const QString sessionB = initializeSession( bridge.port() );
    REQUIRE( !sessionA.isEmpty() );
    REQUIRE( !sessionB.isEmpty() );

    // full table → 503 with a typed body (DECISIONS D-7); the request is
    // header-less, i.e. the zombie-recovery shape, and STILL evicts nobody
    const HttpReply overflow = httpRequest( bridge.port(), postRequest( "/mcp", kInitializeBody ) );
    REQUIRE( overflow.status == 503 );
    REQUIRE( overflow.body.contains( "session capacity" ) );
    REQUIRE( httpRequest( bridge.port(), simplePost( kToolsListBody, sessionA ) ).status == 200 );
    REQUIRE( httpRequest( bridge.port(), simplePost( kToolsListBody, sessionB ) ).status == 200 );

    // DELETE one → capacity frees up
    const HttpReply deleteA = httpRequest( bridge.port(),
        QByteArray( "DELETE /mcp HTTP/1.1\r\nHost: 127.0.0.1\r\nMcp-Session-Id: "
                    + sessionA.toLatin1() + "\r\n\r\n" ) );
    REQUIRE( deleteA.status == 200 );
    const QString sessionC = initializeSession( bridge.port() );
    REQUIRE( !sessionC.isEmpty() );
    const HttpReply toolsC = httpRequest( bridge.port(), simplePost( kToolsListBody, sessionC ) );
    REQUIRE( toolsC.status == 200 );
    bridge.close();
}

TEST_CASE( "multi-session idle reaping frees capacity; the single-session default never reaps",
           "[mcp_http_sessions]" )
{
    ensureApp();
    // multi-session: idleTimeoutMs drives the reaper (sweep interval
    // derived from it, DECISIONS D-7)
    McpHttpBridge bridge;
    McpHttpBridge::Options options;
    options.maxSessions = 2;
    options.idleTimeoutMs = 300;
    bridge.setOptions( options );
    REQUIRE( bridge.listen( 0 ) );
    const QString sessionA = initializeSession( bridge.port() );
    REQUIRE( !sessionA.isEmpty() );
    // pump the event loop past the sweep interval (the predicate is false by
    // construction: waitUntil is only a bounded pump here)
    waitUntil( [] { return false; }, 1200 );
    const HttpReply after = httpRequest( bridge.port(), simplePost( kToolsListBody, sessionA ) );
    REQUIRE( after.status == 404 );
    // capacity was freed
    const QString again = initializeSession( bridge.port() );
    REQUIRE( !again.isEmpty() );
    bridge.close();

    // default posture (maxSessions=1): an idle session is NEVER reaped —
    // the historical behavior (zombie recovery replaces instead)
    McpHttpBridge single;
    REQUIRE( single.listen( 0 ) );
    const QString singleSession = initializeSession( single.port() );
    REQUIRE( !singleSession.isEmpty() );
    waitUntil( [] { return false; }, 800 );
    const HttpReply stillThere = httpRequest( single.port(), simplePost( kToolsListBody, singleSession ) );
    REQUIRE( stillThere.status == 200 );
    single.close();
}

TEST_CASE( "failed authentication consumes no session capacity", "[mcp_http_sessions][auth]" )
{
    ensureApp();
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const QByteArray token = QByteArrayLiteral(
        "1a2b3c4d5e6f708192a3b4c5d6e7f8091a2b3c4d5e6f708192a3b4c5d6e7f809" );
    const QString tokenPath = writeTokenFile( dir, token );

    McpHttpBridge bridge;
    McpHttpBridge::Options options;
    options.tokenSource = tokenPath;
    options.maxSessions = 1;
    bridge.setOptions( options );
    int startedCount = 0;
    QObject::connect( &bridge, &McpHttpBridge::sessionStarted, &bridge,
                      [&] { ++startedCount; } );
    REQUIRE( bridge.listen( 0 ) );

    // wrong-token initializes are refused at the gate, before any session
    // state is touched
    for ( int attempt = 0; attempt < 3; ++attempt )
    {
        const HttpReply rejected = httpRequest(
            bridge.port(),
            postRequest( "/mcp", kInitializeBody,
                         { { "Authorization", "Bearer 0000000000000000000000000000000000000000000000000000000000000000" } } ),
            5000, true );
        REQUIRE( rejected.status == 401 );
    }
    REQUIRE( startedCount == 0 );

    // capacity is untouched: the legitimate client initializes normally
    const QString session = initializeSession( bridge.port(),
                                               { { "Authorization", "Bearer " + token } } );
    REQUIRE( !session.isEmpty() );
    REQUIRE( startedCount == 1 );
    bridge.close();
}

TEST_CASE( "each session opens exactly one SSE stream; a second on the same session answers 503",
           "[mcp_http_sessions]" )
{
    ensureApp();
    McpHttpBridge bridge;
    McpHttpBridge::Options options;
    options.maxSessions = 2;
    bridge.setOptions( options );
    REQUIRE( bridge.listen( 0 ) );
    const QString sessionA = initializeSession( bridge.port() );
    const QString sessionB = initializeSession( bridge.port() );
    REQUIRE( !sessionA.isEmpty() );
    REQUIRE( !sessionB.isEmpty() );

    QTcpSocket streamA;
    REQUIRE( openStream( streamA, bridge.port(), sessionA ).startsWith( "HTTP/1.1 200" ) );
    // the SAME session cannot open a second stream (historical 503 shape)
    const HttpReply secondA = httpRequest( bridge.port(), getStreamRequest( sessionA ) );
    REQUIRE( secondA.status == 503 );
    // the OTHER session still can
    QTcpSocket streamB;
    REQUIRE( openStream( streamB, bridge.port(), sessionB ).startsWith( "HTTP/1.1 200" ) );

    streamA.disconnectFromHost();
    streamB.disconnectFromHost();
    bridge.close();
}

/// String-connected spy on the bridge's private transport instance: its
/// responseFrame signal fires synchronously INSIDE a dispatch — exactly
/// where a tool handler's nested event loop (tool_call_dispatcher's await
/// loop) would sit. The test uses it to act "during" session A's dispatch.
class DispatchSpy : public QObject
{
    Q_OBJECT
public:
    int frames = 0;
    std::function<void()> onFrame;
public Q_SLOTS:
    void frame( const QByteArray & )
    {
        ++frames;
        if ( onFrame )
            onFrame();
    }
};

TEST_CASE( "a request arriving while another session's request is dispatching is deferred, "
           "never dropped",
           "[mcp_http_sessions]" )
{
    ensureApp();
    McpHttpBridge bridge;
    McpHttpBridge::Options options;
    options.maxSessions = 2;
    bridge.setOptions( options );
    REQUIRE( bridge.listen( 0 ) );
    const QString sessionA = initializeSession( bridge.port() );
    const QString sessionB = initializeSession( bridge.port() );
    REQUIRE( !sessionA.isEmpty() );
    REQUIRE( !sessionB.isEmpty() );

    // B's socket is connected but its request is only WRITTEN from inside
    // A's dispatch (see the spy below), so its bytes reach the bridge while
    // A's capture is open.
    QTcpSocket late;
    late.connectToHost( QHostAddress::LocalHost, bridge.port() );
    REQUIRE( waitUntil( [&] { return late.state() == QAbstractSocket::ConnectedState; }, 2000 ) );

    DispatchSpy spy;
    // bridge.server() is the first session's transport instance; the old-
    // style string connection reaches its signal without naming the
    // private class.
    const bool connected =
        QObject::connect( bridge.server(), SIGNAL( responseFrame( QByteArray ) ), &spy,
                          SLOT( frame( QByteArray ) ) );
    REQUIRE( connected );
    bool lateStayedConnected = false;
    spy.onFrame = [&] {
        if ( spy.frames != 1 )
            return;
        // Simulated nested loop of an awaiting tool handler: B's request
        // arrives now, then the event loop is pumped — the bridge's read
        // notification for B fires while A's dispatch is still live.
        late.write( simplePost( kToolsListBody, sessionB ) );
        late.flush();
        for ( int round = 0; round < 10; ++round )
            QCoreApplication::processEvents( QEventLoop::AllEvents, 5 );
        // the former reentrancy guard aborted B's connection here
        lateStayedConnected = late.state() == QTcpSocket::ConnectedState;
    };

    const HttpReply replyA = httpRequest( bridge.port(), simplePost( kToolsListBody, sessionA ) );
    REQUIRE( spy.frames >= 1 );
    REQUIRE( replyA.status == 200 );
    REQUIRE( lateStayedConnected );

    // B's request was buffered during A's dispatch and flushed afterwards
    QByteArray dataB;
    REQUIRE( waitUntil( [&] {
        dataB += late.readAll();
        return dataB.contains( "200 OK" ) && dataB.contains( "\"tools\"" );
    } ) );
    late.disconnectFromHost();
    bridge.close();
}

#include "test_mcp_http_sessions.moc"
