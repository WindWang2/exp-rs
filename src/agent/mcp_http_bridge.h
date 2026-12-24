// mcp_http_bridge.h — MCP Streamable HTTP transport, LOCAL LOOPBACK ONLY
// (GOAL 04 / WP-D; spec 2025-06-18 basic/transports). A QTcpServer that
// accepts POST (JSON-RPC messages), GET (server→client SSE stream) and
// DELETE (session teardown) on a single endpoint and drives an McpServer
// through its transport seams — the virtual send* frame emitters and the
// protected handleRequest entry — WITHOUT touching mcp_server.{h,cpp}
// (both owned by open PRs; DECISIONS D-7).
//
// Security posture (GOAL Mission + spec security warning):
//   - listens on 127.0.0.1 only: listen() rejects any non-loopback address,
//     typed, and no other binding path exists;
//   - single client session at a time; Mcp-Session-Id is minted from OS
//     entropy at initialize and required on every later request (missing →
//     400, unknown/terminated → 404);
//   - Origin header validated (DNS-rebinding protection per spec MUST);
//   - no authentication BY DESIGN for the loopback single-user posture —
//     networked/auth transports are a follow-up track.
#pragma once

#include <QHostAddress>
#include <QObject>
#include <QPair>
#include <QString>

class McpServer;
class QTcpServer;

class McpHttpBridge : public QObject
{
    Q_OBJECT
public:
    struct Options
    {
        /// 0 → a random free port (GOAL default 1).
        quint16 port = 0;
        /// Single-request body ceiling; larger bodies answer 413.
        qint64 maxBodyBytes = 8 * 1024 * 1024;
        /// Server→client SSE stream closes after this many idle seconds
        /// (GOAL default 4). Clients reconnect; events after the close are
        /// dropped (loopback single-client posture, documented).
        int sseIdleSeconds = 90;
        /// Hard ceiling on concurrently buffered connections: each can hold
        /// up to maxBodyBytes, so unbounded accepts would multiply loopback
        /// memory (past this, a 503 + close is answered).
        int maxConnections = 16;
        /// The single MCP endpoint path (spec: one endpoint, POST + GET).
        QString endpointPath = QStringLiteral( "/mcp" );
    };

    /// Creates the bridge and its transport-adapted McpServer instance.
    /// Wire dependencies (setDataManager / setAgentOpsDriver) on server()
    /// BEFORE listen(); the bridge owns the server.
    explicit McpHttpBridge( QObject *parent = nullptr );
    ~McpHttpBridge() override;

    /// Configures transport limits; call BEFORE listen() (options are read
    /// live from then on, but port selection happens in listen).
    void setOptions( const Options &options );

    /// The transport-adapted server (a McpServer subclass capturing frames
    /// in-process). Dependency injection target.
    McpServer *server() const;

    /// Starts listening. ONLY loopback addresses are accepted — any other
    /// address returns false with a typed message and never binds (gate 4).
    bool listen( const QHostAddress &address, quint16 port, QString *error = nullptr );
    /// Convenience: loopback, random or @p port.
    bool listen( quint16 port = 0 );

    /// The bound port (after listen; random port resolved).
    quint16 port() const;
    /// The session id minted at initialize; empty before/after a session.
    QString sessionId() const;
    /// True while a session is active.
    bool sessionActive() const;

    /// Stops listening, closes every connection and ends the session
    /// (dropResourcesSession on the server, like DELETE).
    void close();

signals:
    void sessionStarted( const QString &sessionId );
    void sessionEnded( const QString &sessionId );
    /// A JSON-RPC notification frame left the server (SSE-relayed when a
    /// client stream is open; dropped with a note otherwise — stdio has the
    /// same fire-and-forget shape).
    void notificationRelayed( const QByteArray &frame );
    /// Typed rejection inside the transport (binding, limits, session rules).
    void transportRejected( const QString &reason );

private:
    struct Connection;
    class HttpServer;

    void onNewConnection();
    void onSocketReadyRead( Connection *connection );
    void onSocketDisconnected( Connection *connection );
    void onConnectionIdle( Connection *connection );
    void processBuffer( Connection *connection );
    void handleGetSse( Connection *connection );
    void handleDelete( Connection *connection );
    void dispatchJson( Connection *connection, const QByteArray &body, bool keepAlive,
                       const QString &sessionHeader, bool hasSessionHeader );
    void onServerResponse( const QByteArray &frame );
    void onServerError( const QByteArray &frame );
    void onServerNotification( const QByteArray &frame );
    void endSession();
    Connection *sseChannel() const;
    void writeSseEvent( const QByteArray &frame );
    void finishResponse( Connection *connection, int statusCode, const QByteArray &reason,
                         const QByteArray &contentType, const QByteArray &body, bool keepAlive,
                         const QList<QPair<QByteArray, QByteArray>> &extraHeaders = {} );

    QTcpServer *m_listener = nullptr;
    HttpServer *m_server = nullptr;
    Options m_options;
    QString m_sessionId;
    QList<Connection *> m_connections;
    Connection *m_sseChannel = nullptr;
    bool m_dispatching = false;
    QList<QByteArray> m_capturedResponses;
    QList<QByteArray> m_capturedNotifications;
};
