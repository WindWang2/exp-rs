// mcp_http_bridge.cpp — Streamable HTTP transport over loopback. See
// mcp_http_bridge.h for the posture; DECISIONS D-7 for the seam reading.
#include "mcp_http_bridge.h"

#include "mcp_server.h"

#include <QByteArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QVariantMap>

#if !defined( Q_OS_WIN )
#include <unistd.h>
#else
#define _CRT_RAND_S
#include <cstdlib>
#include <cstring>
#endif

#include <array>
#include <exception>

namespace
{

constexpr qint64 kMaxHeaderBytes = 16 * 1024; // request line + headers
constexpr int kRequestIdleSeconds = 30;       // header/body idle ceiling
/// Server-side SSE backlog ceiling; past it the client stream is dropped.
constexpr qint64 kMaxSseBacklogBytes = 4 * 1024 * 1024;
const char kCrlfcrlf[] = "\r\n\r\n";
constexpr char kSseEventName[] = "message";

QString headerValue( const QList<QPair<QByteArray, QByteArray>> &headers, const char *name )
{
    const QByteArray lower = QByteArray( name ).toLower();
    for ( const auto &header : headers )
    {
        if ( header.first.toLower() == lower )
            return QString::fromLatin1( header.second );
    }
    return QString();
}

/// The MCP protocol revisions this server actually speaks (spec dates). The
/// Streamable HTTP spec mandates 400 for an invalid OR unsupported
/// MCP-Protocol-Version header, so a well-formed but unknown date is
/// rejected exactly like garbage — no shape-based leniency.
bool isSupportedProtocolVersion( const QString &value )
{
    return value == QLatin1String( "2024-11-05" ) || value == QLatin1String( "2025-03-26" )
           || value == QLatin1String( "2025-06-18" );
}

/// Cryptographically random, spec-conformant session id (visible ASCII,
/// 0x21–0x7E): 32 bytes of OS entropy rendered as 64 hex characters.
/// Returns empty when the OS entropy source fails — the caller must refuse
/// the session rather than fall back to a predictable id.
QString mintSessionId()
{
    std::array<uint8_t, 32> raw{};
#if !defined( Q_OS_WIN )
    if ( ::getentropy( raw.data(), raw.size() ) != 0 )
        return {};
#else
    for ( size_t i = 0; i < raw.size(); i += 4 )
    {
        unsigned int value = 0;
        if ( rand_s( &value ) != 0 )
            return {};
        memcpy( raw.data() + i, &value, 4 );
    }
#endif
    static const char *digits = "0123456789abcdef";
    QString id;
    id.reserve( raw.size() * 2 );
    for ( uint8_t byte : raw )
    {
        id += QLatin1Char( digits[byte >> 4] );
        id += QLatin1Char( digits[byte & 0x0F] );
    }
    return id;
}

QByteArray jsonErrorBody( int code, const char *message )
{
    QJsonObject object;
    object[QStringLiteral( "jsonrpc" )] = QStringLiteral( "2.0" );
    object[QStringLiteral( "id" )] = QJsonValue( QJsonValue::Null );
    QJsonObject error;
    error[QStringLiteral( "code" )] = code;
    error[QStringLiteral( "message" )] = QString::fromLatin1( message );
    object[QStringLiteral( "error" )] = error;
    return QJsonDocument( object ).toJson( QJsonDocument::Compact );
}

} // namespace

/// McpServer subclass capturing the three virtual frame emitters in-process.
/// This is the transport seam the header declares (protected virtual send*)
/// — no modification of mcp_server.{h,cpp}.
class McpHttpBridge::HttpServer final : public McpServer
{
    Q_OBJECT
public:
    explicit HttpServer( QObject *parent = nullptr )
        : McpServer( parent )
    {
    }

    /// HTTP replacement for start(): wires the output lifecycle relays that
    /// start() would have installed, minus the stdio StdinReader.
    void activateTransport() { wireOutputNotifications(); }

    /// Transport entry: HttpServer legitimately reaches its own protected
    /// handleRequest on behalf of the bridge (the bridge itself is not a
    /// McpServer subclass and must not see protected members).
    void dispatch( const QVariantMap &request ) { handleRequest( request ); }

signals:
    void responseFrame( const QByteArray &json );
    void errorFrame( const QByteArray &json );
    void notificationFrame( const QByteArray &json );

protected:
    void sendResponse( const QVariant &id, const QVariantMap &result ) override
    {
        // Mirror the base wire shape (mcp_server.cpp sendResponse): explicit
        // null ids must survive as "id": null (#644).
        QJsonObject object;
        object[QStringLiteral( "jsonrpc" )] = QStringLiteral( "2.0" );
        object[QStringLiteral( "result" )] = QJsonObject::fromVariantMap( result );
        if ( id.metaType().id() == QMetaType::Nullptr )
            object[QStringLiteral( "id" )] = QJsonValue( QJsonValue::Null );
        else
            object[QStringLiteral( "id" )] = QJsonValue::fromVariant( id );
        emit responseFrame( QJsonDocument( object ).toJson( QJsonDocument::Compact ) );
    }

    using McpServer::sendError;

    void sendError( const QVariant &id, int code, const QString &message,
                    const QVariantMap &data ) override
    {
        // Mirror the base's id semantics (mcp_server.cpp, #644): only an
        // ABSENT id suppresses regular error responses; an explicit null id
        // is answerable and must survive as "id": null; any other id echoes
        // so the client can correlate the response with its request.
        const bool explicitNullId = id.metaType().id() == QMetaType::Nullptr;
        const bool absentId = !id.isValid() || ( id.isNull() && !explicitNullId );
        if ( absentId && code != -32700 && code != -32600 )
            return;
        QJsonObject object;
        object[QStringLiteral( "jsonrpc" )] = QStringLiteral( "2.0" );
        if ( absentId || explicitNullId )
            object[QStringLiteral( "id" )] = QJsonValue( QJsonValue::Null );
        else
            object[QStringLiteral( "id" )] = QJsonValue::fromVariant( id );
        QJsonObject error;
        error[QStringLiteral( "code" )] = code;
        error[QStringLiteral( "message" )] = message;
        if ( !data.isEmpty() )
            error[QStringLiteral( "data" )] = QJsonObject::fromVariantMap( data );
        object[QStringLiteral( "error" )] = error;
        emit errorFrame( QJsonDocument( object ).toJson( QJsonDocument::Compact ) );
    }

    void sendNotification( const QString &method, const QVariantMap &params ) override
    {
        QVariantMap notification;
        notification[QStringLiteral( "jsonrpc" )] = QStringLiteral( "2.0" );
        notification[QStringLiteral( "method" )] = method;
        notification[QStringLiteral( "params" )] = params;
        emit notificationFrame(
            QJsonDocument( QJsonObject::fromVariantMap( notification ) ).toJson( QJsonDocument::Compact ) );
    }
};

struct McpHttpBridge::Connection
{
    QTcpSocket *socket = nullptr;
    QByteArray buffer;
    bool isSse = false;
    qint64 bodyExpected = -1; // -1 = headers not parsed yet
    // per-request state stashed at header-parse time
    QString pendingPath;
    QString pendingSession;
    bool pendingHasSession = false;
    bool pendingKeepAlive = false;
    QTimer *idleTimer = nullptr;
};

McpServer *McpHttpBridge::server() const
{
    return m_server;
}

McpHttpBridge::McpHttpBridge( QObject *parent )
    : QObject( parent )
    , m_listener( new QTcpServer( this ) )
    , m_server( new HttpServer( this ) )
{
    m_server->activateTransport();
    connect( m_server, &HttpServer::responseFrame, this, &McpHttpBridge::onServerResponse );
    connect( m_server, &HttpServer::errorFrame, this, &McpHttpBridge::onServerError );
    connect( m_server, &HttpServer::notificationFrame, this, &McpHttpBridge::onServerNotification );
    connect( m_listener, &QTcpServer::newConnection, this, &McpHttpBridge::onNewConnection );
}

McpHttpBridge::~McpHttpBridge()
{
    close();
}

void McpHttpBridge::setOptions( const Options &options )
{
    m_options = options;
}

bool McpHttpBridge::listen( quint16 port )
{
    return listen( QHostAddress::LocalHost, port );
}

bool McpHttpBridge::listen( const QHostAddress &address, quint16 port, QString *error )
{
    const auto reject = [&]( const QString &reason ) {
        if ( error != nullptr )
            *error = reason;
        emit transportRejected( reason );
        return false;
    };
    if ( !address.isLoopback() )
        return reject( QStringLiteral(
            "MCP HTTP transport refuses non-loopback binding: %1 (loopback-only by design)" )
                           .arg( address.toString() ) );
    if ( m_listener->isListening() )
        return reject( QStringLiteral( "already listening" ) );
    if ( !m_listener->listen( address, port ) )
        return reject( QStringLiteral( "listen failed: %1" ).arg( m_listener->errorString() ) );
    return true;
}

quint16 McpHttpBridge::port() const
{
    return m_listener->isListening() ? m_listener->serverPort() : 0;
}

QString McpHttpBridge::sessionId() const
{
    return m_sessionId;
}

bool McpHttpBridge::sessionActive() const
{
    return !m_sessionId.isEmpty();
}

void McpHttpBridge::close()
{
    if ( m_listener->isListening() )
        m_listener->close();
    endSession();
    // abort() emits disconnected SYNCHRONOUSLY; onSocketDisconnected already
    // removes and deletes the Connection, so just drive sockets to that path
    // and never delete here (double-delete segfaulted the first build).
    m_sseChannel = nullptr;
    while ( !m_connections.isEmpty() )
    {
        Connection *connection = m_connections.first();
        if ( connection->idleTimer != nullptr ) // overflow-503 connections have none
            connection->idleTimer->stop();
        connection->socket->abort();
        if ( m_connections.contains( connection ) )
        {
            // socket was already unconnected and will not emit again
            m_connections.removeAll( connection );
            connection->socket->deleteLater();
            if ( connection->idleTimer != nullptr )
                connection->idleTimer->deleteLater();
            delete connection;
        }
    }
}

void McpHttpBridge::endSession()
{
    if ( m_sessionId.isEmpty() )
        return;
    // Phase-3 WP B seam: drop THIS connection's subscriptions before the id
    // disappears (R2-11 ordering; public API on McpServer).
    m_server->dropResourcesSession();
    const QString id = m_sessionId;
    m_sessionId.clear();
    if ( m_sseChannel != nullptr )
    {
        m_sseChannel->socket->disconnectFromHost();
        m_sseChannel = nullptr;
    }
    emit sessionEnded( id );
}

void McpHttpBridge::writeSseEvent( const QByteArray &frame )
{
    Connection *channel = m_sseChannel;
    if ( channel == nullptr )
        return;
    // Backpressure ceiling: a loopback client that stops reading must not
    // make the server buffer notifications without bound — drop the client
    // (it reconnects and resubscribes, like the idle close).
    if ( channel->socket->bytesToWrite() > kMaxSseBacklogBytes )
    {
        m_sseChannel = nullptr;
        emit transportRejected( QStringLiteral( "SSE client not reading; dropping the backlogged stream" ) );
        channel->socket->disconnectFromHost();
        return;
    }
    QByteArray event;
    event += "event: ";
    event += kSseEventName;
    event += "\r\ndata: ";
    event += frame;
    event += "\r\n\r\n";
    channel->socket->write( event );
}

void McpHttpBridge::onNewConnection()
{
    while ( m_listener->hasPendingConnections() )
    {
        QTcpSocket *socket = m_listener->nextPendingConnection();
        if ( socket == nullptr )
            return;
        // Memory guard: every buffered connection can hold up to
        // maxBodyBytes (8 MiB), so unbounded accepts would multiply
        // loopback memory into unbounded RSS. Past the ceiling, answer
        // 503 and close instead of registering the connection.
        if ( m_connections.size() >= m_options.maxConnections )
        {
            // The overflow connection is registered so its teardown runs
            // through the normal disconnected handler — the socket must
            // stay alive until the 503 is flushed, not be deleteLater'd
            // out from under the queued bytes.
            auto *overflow = new Connection();
            overflow->socket = socket;
            connect( socket, &QTcpSocket::disconnected, this, [this, overflow] {
                onSocketDisconnected( overflow );
            } );
            m_connections.append( overflow );
            finishResponse( overflow, 503, "Service Unavailable", "application/json",
                            jsonErrorBody( -32000, "too many concurrent loopback connections" ),
                            false );
            continue; // write-only connection: no read wiring, no idle timer
        }
        auto *connection = new Connection();
        connection->socket = socket;
        connection->idleTimer = new QTimer( socket );
        connection->idleTimer->setSingleShot( true );
        connect( connection->idleTimer, &QTimer::timeout, this, [this, connection] {
            onConnectionIdle( connection );
        } );
        connection->idleTimer->start( kRequestIdleSeconds * 1000 );
        connect( socket, &QTcpSocket::readyRead, this, [this, connection] {
            onSocketReadyRead( connection );
        } );
        connect( socket, &QTcpSocket::disconnected, this, [this, connection] {
            onSocketDisconnected( connection );
        } );
        m_connections.append( connection );
    }
}

void McpHttpBridge::onConnectionIdle( Connection *connection )
{
    if ( connection->isSse )
    {
        // GOAL default 4: SSE idle ceiling — the client reconnects; events
        // in flight after this point are dropped (loopback posture).
        if ( m_sseChannel == connection )
            m_sseChannel = nullptr;
        connection->socket->disconnectFromHost();
        return;
    }
    connection->socket->abort();
}

void McpHttpBridge::onSocketDisconnected( Connection *connection )
{
    if ( m_sseChannel == connection )
        m_sseChannel = nullptr;
    if ( connection->idleTimer != nullptr ) // overflow-503 connections have none
    {
        connection->idleTimer->stop();
        connection->idleTimer->deleteLater();
    }
    connection->socket->deleteLater();
    m_connections.removeAll( connection );
    delete connection;
}

void McpHttpBridge::onSocketReadyRead( Connection *connection )
{
    connection->idleTimer->start( connection->isSse ? m_options.sseIdleSeconds * 1000
                                                    : kRequestIdleSeconds * 1000 );
    connection->buffer += connection->socket->readAll();
    processBuffer( connection );
}

void McpHttpBridge::finishResponse( Connection *connection, int statusCode, const QByteArray &reason,
                                    const QByteArray &contentType, const QByteArray &body,
                                    bool keepAlive,
                                    const QList<QPair<QByteArray, QByteArray>> &extraHeaders )
{
    QByteArray head;
    head += "HTTP/1.1 " + QByteArray::number( statusCode ) + " " + reason + "\r\n";
    head += "Content-Type: " + contentType + "\r\n";
    head += "Content-Length: " + QByteArray::number( body.size() ) + "\r\n";
    head += keepAlive ? "Connection: keep-alive\r\n" : "Connection: close\r\n";
    for ( const auto &header : extraHeaders )
        head += header.first + ": " + header.second + "\r\n";
    head += "\r\n";
    connection->socket->write( head + body );
    if ( !keepAlive )
    {
        connection->socket->flush();
        connection->socket->disconnectFromHost();
    }
}

void McpHttpBridge::processBuffer( Connection *connection )
{
    if ( connection->isSse )
        return; // SSE channels only write; further client bytes are ignored
    // Dispatch is fully synchronous today; a read reentering mid-dispatch
    // would corrupt the captured-frame buffers. Refuse loudly rather than
    // smear frames across two dispatches if that ever changes.
    if ( m_dispatching )
    {
        emit transportRejected( QStringLiteral( "reentrant read during dispatch; connection dropped" ) );
        connection->socket->abort();
        return;
    }

    while ( true )
    {
        if ( connection->bodyExpected < 0 )
        {
            const int headerEnd = connection->buffer.indexOf( kCrlfcrlf );
            if ( headerEnd < 0 )
            {
                if ( connection->buffer.size() > kMaxHeaderBytes )
                    finishResponse( connection, 431, "Request Header Fields Too Large",
                                    "application/json", jsonErrorBody( -32600, "request headers too large" ),
                                    false );
                return;
            }

            const QByteArray headerBlock = connection->buffer.left( headerEnd );
            connection->buffer.remove( 0, headerEnd + 4 );
            // the 16 KiB ceiling applies to COMPLETE header blocks too, not
            // only to unterminated streams
            if ( headerBlock.size() > kMaxHeaderBytes )
            {
                finishResponse( connection, 431, "Request Header Fields Too Large",
                                "application/json", jsonErrorBody( -32600, "request headers too large" ),
                                false );
                return;
            }
            const QList<QByteArray> lines = headerBlock.split( '\n' );
            if ( lines.isEmpty() )
            {
                finishResponse( connection, 400, "Bad Request", "application/json",
                                jsonErrorBody( -32600, "malformed request" ), false );
                return;
            }
            const QByteArray requestLine = lines.first().trimmed();
            const int spaceOne = requestLine.indexOf( ' ' );
            const int spaceTwo = requestLine.lastIndexOf( ' ' );
            if ( spaceOne <= 0 || spaceTwo <= spaceOne )
            {
                finishResponse( connection, 400, "Bad Request", "application/json",
                                jsonErrorBody( -32700, "malformed request line" ), false );
                return;
            }
            const QByteArray method = requestLine.left( spaceOne );
            const QByteArray path = requestLine.mid( spaceOne + 1, spaceTwo - spaceOne - 1 );
            const QByteArray version = requestLine.mid( spaceTwo + 1 ).trimmed();

            QList<QPair<QByteArray, QByteArray>> headers;
            for ( int i = 1; i < lines.size(); ++i )
            {
                const QByteArray line = lines[i].trimmed();
                const int colon = line.indexOf( ':' );
                if ( colon <= 0 )
                    continue;
                headers.append( { line.left( colon ).trimmed(), line.mid( colon + 1 ).trimmed() } );
            }

            // Spec MUST: DNS-rebinding protection.
            const QString origin = headerValue( headers, "Origin" );
            if ( !origin.isEmpty() )
            {
                const QString portSuffix = QStringLiteral( ":%1" ).arg( port() );
                const bool loopbackOrigin =
                    origin == QStringLiteral( "http://127.0.0.1" ) + portSuffix ||
                    origin == QStringLiteral( "http://localhost" ) + portSuffix;
                if ( !loopbackOrigin )
                {
                    finishResponse( connection, 403, "Forbidden", "application/json",
                                    jsonErrorBody( -32600, "origin not allowed" ), false );
                    return;
                }
            }

            const QString protocolVersion = headerValue( headers, "MCP-Protocol-Version" );
            if ( !protocolVersion.isEmpty() && !isSupportedProtocolVersion( protocolVersion ) )
            {
                finishResponse( connection, 400, "Bad Request", "application/json",
                                jsonErrorBody( -32600, "invalid MCP-Protocol-Version" ), false );
                return;
            }

            const QString sessionHeader = headerValue( headers, "Mcp-Session-Id" );
            const QString connectionHeader = headerValue( headers, "Connection" );
            const bool keepAlive =
                version == "HTTP/1.1" && !connectionHeader.contains( "close", Qt::CaseInsensitive );

            const QString transferEncoding = headerValue( headers, "Transfer-Encoding" );
            const QString contentLengthText = headerValue( headers, "Content-Length" );
            // Conflicting duplicate Content-Length headers are a classic
            // request-smuggling shape — refuse instead of taking the first.
            for ( const auto &header : headers )
            {
                if ( header.first.compare( "Content-Length", Qt::CaseInsensitive ) == 0 &&
                     QString::fromLatin1( header.second )
                             .compare( contentLengthText, Qt::CaseInsensitive ) != 0 )
                {
                    finishResponse( connection, 400, "Bad Request", "application/json",
                                    jsonErrorBody( -32600, "conflicting Content-Length headers" ),
                                    false );
                    return;
                }
            }
            qint64 contentLength = 0;
            if ( !contentLengthText.isEmpty() )
            {
                bool ok = false;
                contentLength = contentLengthText.toLongLong( &ok );
                if ( !ok || contentLength < 0 )
                {
                    finishResponse( connection, 400, "Bad Request", "application/json",
                                    jsonErrorBody( -32700, "invalid Content-Length" ), false );
                    return;
                }
            }

            // stash per-request state, then route
            connection->pendingPath = QString::fromLatin1( path );
            connection->pendingSession = sessionHeader;
            connection->pendingHasSession = !sessionHeader.isEmpty();
            connection->pendingKeepAlive = keepAlive;

            if ( !transferEncoding.isEmpty() )
            {
                finishResponse( connection, 400, "Bad Request", "application/json",
                                jsonErrorBody( -32600,
                                    "chunked transfer encoding is not supported on the loopback transport" ),
                                false );
                return;
            }

            if ( method == "POST" )
            {
                if ( contentLength > m_options.maxBodyBytes )
                {
                    finishResponse( connection, 413, "Content Too Large", "application/json",
                                    jsonErrorBody( -32600, "request body exceeds the 8 MiB loopback cap" ),
                                    false );
                    return;
                }
                connection->bodyExpected = contentLength;
            }
            else if ( method == "GET" )
            {
                handleGetSse( connection );
                return;
            }
            else if ( method == "DELETE" )
            {
                handleDelete( connection );
                return;
            }
            else
            {
                finishResponse( connection, 405, "Method Not Allowed", "application/json",
                                jsonErrorBody( -32600, "only POST, GET and DELETE are supported" ), false,
                                { { QByteArrayLiteral( "Allow" ), QByteArrayLiteral( "POST, GET, DELETE" ) } } );
                return;
            }
        }

        if ( connection->bodyExpected < 0 )
            return;
        const qint64 needed = connection->bodyExpected;
        if ( connection->buffer.size() < needed )
            return;
        const QByteArray body = connection->buffer.left( static_cast<int>( needed ) );
        connection->buffer.remove( 0, static_cast<int>( needed ) );
        // Bytes beyond the declared Content-Length are a framing violation on
        // this single-request loopback transport (no pipelining): answer once
        // and close instead of re-parsing the remainder as a new request.
        if ( !connection->buffer.isEmpty() )
        {
            connection->buffer.clear();
            finishResponse( connection, 400, "Bad Request", "application/json",
                            jsonErrorBody( -32600,
                                           "body exceeds the declared Content-Length" ),
                            false );
            return;
        }
        const bool keepAlive = connection->pendingKeepAlive;
        const QString sessionHeader = connection->pendingSession;
        const bool hadSessionHeader = connection->pendingHasSession;
        connection->bodyExpected = -1;
        dispatchJson( connection, body, keepAlive, sessionHeader, hadSessionHeader );
    }
}

void McpHttpBridge::handleGetSse( Connection *connection )
{
    if ( connection->pendingPath != m_options.endpointPath )
    {
        finishResponse( connection, 404, "Not Found", "application/json",
                        jsonErrorBody( -32601, "unknown endpoint" ), false );
        return;
    }
    if ( m_sessionId.isEmpty() || !connection->pendingHasSession )
    {
        finishResponse( connection, 400, "Bad Request", "application/json",
                        jsonErrorBody( -32600, "missing or invalid session" ), false );
        return;
    }
    if ( connection->pendingSession != m_sessionId )
    {
        finishResponse( connection, 404, "Not Found", "application/json",
                        jsonErrorBody( -32600, "session not found" ), false );
        return;
    }
    if ( m_sseChannel != nullptr )
    {
        finishResponse( connection, 503, "Service Unavailable", "application/json",
                        jsonErrorBody( -32600, "single-client transport: a stream is already open" ),
                        false );
        return;
    }
    QByteArray head;
    head += "HTTP/1.1 200 OK\r\n";
    head += "Content-Type: text/event-stream\r\n";
    head += "Cache-Control: no-store\r\n";
    head += "Connection: close\r\n\r\n";
    connection->socket->write( head );
    connection->isSse = true;
    m_sseChannel = connection;
    connection->idleTimer->start( m_options.sseIdleSeconds * 1000 );
}

void McpHttpBridge::handleDelete( Connection *connection )
{
    if ( connection->pendingPath != m_options.endpointPath )
    {
        finishResponse( connection, 404, "Not Found", "application/json",
                        jsonErrorBody( -32601, "unknown endpoint" ), false );
        return;
    }
    if ( m_sessionId.isEmpty() || !connection->pendingHasSession )
    {
        finishResponse( connection, 400, "Bad Request", "application/json",
                        jsonErrorBody( -32600, "missing or invalid session" ), false );
        return;
    }
    if ( connection->pendingSession != m_sessionId )
    {
        finishResponse( connection, 404, "Not Found", "application/json",
                        jsonErrorBody( -32600, "session not found" ), false );
        return;
    }
    endSession();
    finishResponse( connection, 200, "OK", "application/json", "{}", false );
}

void McpHttpBridge::dispatchJson( Connection *connection, const QByteArray &body, bool keepAlive,
                                  const QString &sessionHeader, bool hasSessionHeader )
{
    if ( connection->pendingPath != m_options.endpointPath )
    {
        finishResponse( connection, 404, "Not Found", "application/json",
                        jsonErrorBody( -32601, "unknown endpoint" ), false );
        return;
    }

    QJsonParseError parseError{};
    const QJsonDocument document = QJsonDocument::fromJson( body, &parseError );
    if ( parseError.error != QJsonParseError::NoError )
    {
        finishResponse( connection, 400, "Bad Request", "application/json",
                        jsonErrorBody( -32700, "parse error" ), false );
        return;
    }
    if ( !document.isObject() )
    {
        finishResponse( connection, 400, "Bad Request", "application/json",
                        jsonErrorBody( -32600, "expected a JSON-RPC message object" ), false );
        return;
    }
    const QJsonObject object = document.object();
    const QString method = object.value( QStringLiteral( "method" ) ).toString();
    const bool hasOutcome =
        object.contains( QStringLiteral( "result" ) ) || object.contains( QStringLiteral( "error" ) );

    // session rules: initialize may start a session; everything else needs one
    const bool isInitialize = method == QStringLiteral( "initialize" );
    if ( !isInitialize )
    {
        // missing header → 400; a stale (terminated) or unknown id → 404
        // (spec: "MUST respond ... 404 Not Found" after termination)
        if ( !hasSessionHeader )
        {
            finishResponse( connection, 400, "Bad Request", "application/json",
                            jsonErrorBody( -32600, "missing or invalid session" ), false );
            return;
        }
        if ( m_sessionId.isEmpty() || sessionHeader != m_sessionId )
        {
            finishResponse( connection, 404, "Not Found", "application/json",
                            jsonErrorBody( -32600, "session not found" ), false );
            return;
        }
    }

    // client→server response frames (this build never issues server-initiated
    // requests) are accepted, not dispatched — transport spec: 202.
    if ( method.isEmpty() && hasOutcome )
    {
        finishResponse( connection, 202, "Accepted", "application/json", QByteArray(), false );
        return;
    }

    if ( isInitialize )
    {
        if ( sessionActive() )
        {
            if ( hasSessionHeader && sessionHeader == m_sessionId )
            {
                finishResponse( connection, 400, "Bad Request", "application/json",
                                jsonErrorBody( -32600, "session already active; DELETE it first" ),
                                false );
                return;
            }
            // Zombie-session recovery (loopback single-user posture): a
            // header-less initialize while a session is live means the
            // previous client crashed without DELETE (or lost its id), which
            // used to wedge the server until restart. Replace the session —
            // the old id stops working immediately.
            emit transportRejected( QStringLiteral(
                "replacing an orphaned loopback session with a new initialize" ) );
            endSession();
        }
        const QString minted = mintSessionId();
        if ( minted.isEmpty() )
        {
            finishResponse( connection, 500, "Internal Server Error", "application/json",
                            jsonErrorBody( -32000, "session id entropy unavailable" ), false );
            return;
        }
        // Phase-3 WP B seam: rebind the resources session key to THIS HTTP
        // session (drop first per R2-11 — the constructor key holds nothing).
        m_server->dropResourcesSession();
        m_server->setResourcesSessionId( minted );
        m_sessionId = minted;
        emit sessionStarted( minted );
    }

    m_capturedResponses.clear();
    m_capturedNotifications.clear();
    m_dispatching = true;
    // The stdio transport inherits whatever exception behavior handlers have;
    // a network transport must not take the process down with a tool error,
    // so the dispatch is bounded by a JSON-RPC -32603 reply.
    try
    {
        m_server->dispatch( object.toVariantMap() );
    }
    catch ( const std::exception &except )
    {
        m_dispatching = false;
        QJsonObject object5;
        object5[QStringLiteral( "jsonrpc" )] = QStringLiteral( "2.0" );
        object5[QStringLiteral( "id" )] = QJsonValue( QJsonValue::Null );
        QJsonObject error;
        error[QStringLiteral( "code" )] = -32603;
        error[QStringLiteral( "message" )] = QString::fromUtf8( except.what() );
        object5[QStringLiteral( "error" )] = error;
        finishResponse( connection, 500, "Internal Server Error", "application/json",
                        QJsonDocument( object5 ).toJson( QJsonDocument::Compact ), false );
        return;
    }
    m_dispatching = false;

    for ( const QByteArray &notification : m_capturedNotifications )
        writeSseEvent( notification );

    QList<QPair<QByteArray, QByteArray>> extra;
    if ( isInitialize )
        extra.append( { QByteArrayLiteral( "Mcp-Session-Id" ), m_sessionId.toLatin1() } );

    if ( m_capturedResponses.isEmpty() )
    {
        // notification (or a handler that stayed silent) → 202, no body
        finishResponse( connection, 202, "Accepted", "application/json", QByteArray(),
                        keepAlive, extra );
        return;
    }
    finishResponse( connection, 200, "OK", "application/json", m_capturedResponses.first(),
                    keepAlive, extra );
}

void McpHttpBridge::onServerResponse( const QByteArray &frame )
{
    if ( m_dispatching )
        m_capturedResponses.append( frame );
    else
    {
        // The server only answers requests, so responses outside a dispatch
        // would be stray (and responses-on-SSE are only defined for server
        // → client requests, which don't exist here). Drop, don't relay.
        emit transportRejected( QStringLiteral( "stray response frame outside dispatch dropped" ) );
    }
}

void McpHttpBridge::onServerError( const QByteArray &frame )
{
    if ( m_dispatching )
        m_capturedResponses.append( frame );
    else
        emit transportRejected( QStringLiteral( "stray error frame outside dispatch dropped" ) );
}

void McpHttpBridge::onServerNotification( const QByteArray &frame )
{
    if ( m_dispatching )
        m_capturedNotifications.append( frame );
    else
    {
        writeSseEvent( frame );
        emit notificationRelayed( frame );
    }
}

// Q_OBJECT class defined in this translation unit
#include "mcp_http_bridge.moc"
