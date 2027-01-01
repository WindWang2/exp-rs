// mcp_http_bridge.h — MCP Streamable HTTP transport (GOAL 04 / WP-D; spec
// 2025-06-18 basic/transports). A QTcpServer that accepts POST (JSON-RPC
// messages), GET (server→client SSE stream) and DELETE (session teardown)
// on a single endpoint and drives McpServer instances through their
// transport seams — the virtual send* frame emitters and the protected
// handleRequest entry — WITHOUT touching mcp_server.{h,cpp} (DECISIONS
// D-7 of outputs-encryption-and-mcp-http-202612).
//
// Security posture (GOAL Mission + spec security warning; ADR 0222):
//   - binds 127.0.0.1 BY DEFAULT; listen() refuses any non-loopback
//     address UNLESS a token source is configured (typed refusal; no
//     other binding path exists). With default options the wire behavior
//     is byte-identical to the historical loopback-only transport;
//   - Mcp-Session-Id is minted from OS entropy at initialize and required
//     on every later request (missing → 400, unknown/terminated → 404);
//     capacity is Options::maxSessions (default 1 = the historical single
//     session with its replace-on-headerless-initialize zombie recovery;
//     past the capacity a new initialize answers 503); idle reaping runs
//     only when maxSessions > 1 and ends a session after
//     Options::idleTimeoutMs of inactivity;
//   - Origin header validated (DNS-rebinding protection per spec MUST);
//   - authentication is OPT-IN via Options::tokenSource: once configured,
//     every request must carry "Authorization: Bearer <token>" (one
//     uniform 401 envelope otherwise, constant-time compare, the token is
//     never logged). Without a token source the posture is exactly the
//     historical loopback single-user no-auth one.
#pragma once

#include "mcp_http_auth.h"
#include "mcp_http_limits.h"

#include <QElapsedTimer>
#include <QHash>
#include <QHostAddress>
#include <QObject>
#include <QPair>
#include <QString>
#include <QStringList>

#include <functional>

class McpHttpTlsServer;
class McpServer;
class QTcpServer;
class QTimer;

class McpHttpBridge : public QObject
{
    Q_OBJECT
public:
    struct Options
    {
        /// 0 → a random free port (GOAL default 1).
        quint16 port = 0;
        /// Default bind address used by the listen(port) convenience and
        /// the entry contract. Literal IPs only — hostnames are never
        /// resolved, so a name that would resolve to loopback cannot
        /// silently widen exposure (DECISIONS D-4). Default keeps today's
        /// loopback-only posture.
        QString host = QStringLiteral( "127.0.0.1" );
        /// Path to a bearer-token file (McpHttpAuth::loadFromFile
        /// contract), OR `token` for an in-memory token — exactly one of
        /// the two; both set is a typed listen() refusal. Neither = no
        /// authentication, the historical loopback single-user posture.
        /// When a source is set, EVERY request must carry
        /// "Authorization: Bearer <token>" and non-loopback binding
        /// becomes possible (a non-loopback address WITHOUT a source is
        /// still refused in listen()).
        QString tokenSource;
        QString token;
        /// Session capacity (1..mcphttp::kMaxSessionsCeiling). 1 = the
        /// historical single session; past the capacity a new initialize
        /// answers 503 (DECISIONS D-7).
        int maxSessions = mcphttp::kMaxSessionsDefault;
        /// Grace window for tokens rotated away by a token-FILE re-read
        /// (network-posture WP-B; `--mcp-http-token-grace`, default
        /// 300 s, 0 = none). In-memory token sources never rotate.
        long long tokenGraceMs = 300LL * 1000;
        /// Per-client session ceiling (network-posture WP-C;
        /// `--mcp-http-max-sessions-per-client`). 0 = follow maxSessions
        /// (the GOAL default: the per-client ceiling equals the global
        /// capacity — no extra restriction); 1..kMaxSessionsCeiling caps
        /// ONE origin's concurrent sessions at that value.
        int maxSessionsPerClient = 0;
        /// Remote Origin allow-list (network-posture WP-D;
        /// `--mcp-http-allowed-origin`, repeatable, exact RFC 6454
        /// serialized matches). Non-empty REQUIRES a token source
        /// (listen() refuses otherwise); the loopback-shaped default
        /// validation applies only while the list is empty.
        QStringList allowedOrigins;
        /// Per-session idle ceiling for the multi-session reaper; runs
        /// only when maxSessions > 1 (DECISIONS D-4 — the default
        /// single-session posture never reaps).
        long long idleTimeoutMs = mcphttp::kSessionIdleTimeoutMs;
        /// Single-request body ceiling; larger bodies answer 413.
        qint64 maxBodyBytes = mcphttp::kMaxBodyBytes;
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
        /// PEM certificate + private key pair (tls-and-push WP-A, ADR
        /// 0225). Both empty = the plaintext default posture (listener is
        /// a plain QTcpServer, byte-identical to the historical shape);
        /// exactly one set is a typed listen() refusal naming the missing
        /// item. When both are set and load cleanly, the listener becomes
        /// an McpHttpTlsServer: every accepted connection is a QSslSocket
        /// after a completed handshake (min TLS 1.2, ALPN http/1.1,
        /// 10 s handshake ceiling — mcp_http_limits.h).
        QString tlsCertPath;
        QString tlsKeyPath;
        /// Explicit plaintext allowance for a NON-loopback bind
        /// (tls-and-push WP-A; `--mcp-http-allow-plaintext`). Without TLS
        /// and without this flag, a non-loopback bind is refused with a
        /// message naming both remedies; with the flag the bind proceeds
        /// and the bridge emits a transportRejected warning (the entry
        /// additionally writes one stderr line — DECISIONS D-5).
        bool allowPlaintextNonLoopback = false;
    };

    /// Creates the bridge and its transport-adapted McpServer instance.
    /// Wire dependencies through setServerSetup() BEFORE listen() so every
    /// per-session instance (one McpServer per session, ADR 0222 §2) gets
    /// them; server() stays the dependency-injection target for the FIRST
    /// session only; the bridge owns every instance.
    explicit McpHttpBridge( QObject *parent = nullptr );
    ~McpHttpBridge() override;

    /// Configures transport limits; call BEFORE listen() (options are read
    /// live from then on, but port selection happens in listen).
    void setOptions( const Options &options );

    /// Per-instance wiring hook (setDataManager / setAgentOpsDriver ...):
    /// applied to server() immediately and to every McpServer instance a
    /// later session creates. Without it, instances beyond the first run
    /// unwired — fail-closed, like an un-wired stdio server.
    void setServerSetup( const std::function<void( McpServer * )> &setup );
    /// The transport-adapted server of the FIRST session (a McpServer
    /// subclass capturing frames in-process). It stays alive after that
    /// session ends so the pointer never dangles; later sessions own their
    /// own instances.
    McpServer *server() const;

    /// Starts listening. A loopback address always binds; any other address
    /// binds ONLY when a token source loaded (ADR 0222 binding guard) —
    /// otherwise false with a typed message naming the missing item, and
    /// nothing is ever bound (gate 4). Nothing about the bridge changes
    /// unless the call succeeds: a second listen() on a live listener is
    /// refused outright and never reloads or clears the token (no hot
    /// reload, DECISIONS D-2).
    bool listen( const QHostAddress &address, quint16 port, QString *error = nullptr );
    /// Convenience: Options::host — PARSED, never resolved (a hostname is
    /// a typed refusal; a name that would resolve to loopback must not
    /// silently widen the binding, DECISIONS D-4) — then delegated to the
    /// QHostAddress overload. Random port when @p port is 0. The refusal
    /// reason rides transportRejected().
    bool listen( quint16 port = 0 );

    /// The bound port (after listen; random port resolved).
    quint16 port() const;
    /// The live session id while EXACTLY ONE session is active (the
    /// default posture); empty with none or several.
    QString sessionId() const;
    /// True while at least one session is active.
    bool sessionActive() const;

    /// Stops listening, closes every connection and ends every session
    /// (dropResourcesSession on each server, like DELETE).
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
    struct Session;

    void onNewConnection();
    void onSocketReadyRead( Connection *connection );
    void onSocketDisconnected( Connection *connection );
    void onConnectionIdle( Connection *connection );
    void processBuffer( Connection *connection );
    void handleGetSse( Connection *connection );
    void handleDelete( Connection *connection );
    void dispatchJson( Connection *connection, const QByteArray &body, bool keepAlive,
                       const QString &sessionHeader, bool hasSessionHeader );
    void onServerResponse( HttpServer *server, const QByteArray &frame );
    void onServerError( HttpServer *server, const QByteArray &frame );
    void onServerNotification( HttpServer *server, const QByteArray &frame );
    /// Session registry (ADR 0222 §2/§3): one McpServer instance per
    /// session, minted at initialize, destroyed (primary: dormant) at end.
    void wireServer( HttpServer *server );
    Session *findSession( const QString &sessionId ) const;
    Session *createSession( const QString &sessionId, const QString &peerAddress );
    void endSession( Session *session );
    void endSession( const QString &sessionId );
    void reapIdleSessions();
    /// Rotation probe (network-posture WP-B): at most one token-FILE
    /// re-read per origin per second — a request arriving from @p peer
    /// triggers the cheap fingerprint check and, when the file changed,
    /// the full re-read with grace-window bookkeeping. The refusal note
    /// never carries token bytes.
    void maybeReloadTokensForPeer( const QString &peer );
    /// 401 throttle (network-posture WP-C): answers the uniform 401 for a
    /// failed authentication, delayed by the per-origin throttle sequence
    /// (0, 100, 200, 400, 800, 1600, 2000, 2000… ms — DECISIONS D-4).
    /// @p nowMs is the bridge's monotonic clock value; success clears the
    /// origin's counter. The wait is a queued single-shot on the socket —
    /// never a blocking sleep (a throttled attacker must not stall the
    /// event loop for everyone else).
    void answerAuthFailure( Connection *connection, long long nowMs );
    /// The per-origin connection-slot count (network-posture WP-C): how
    /// many live connections @p peer already holds.
    int connectionCountForPeer( const QString &peer ) const;
    /// Detaches @p connection from whichever session's SSE slot it holds.
    void releaseSseChannel( Connection *connection );
    /// Requests whose bytes arrived while another request was dispatching
    /// (a tool handler may pump events in a nested loop) wait in their
    /// connection buffer; they are flushed through processBuffer once the
    /// dispatch is over — deferred, never dropped (ADR 0222 §3).
    void scheduleDeferredFlush();
    void flushDeferred();
    void writeSseEvent( const QString &sessionId, const QByteArray &frame );
    void finishResponse( Connection *connection, int statusCode, const QByteArray &reason,
                         const QByteArray &contentType, const QByteArray &body, bool keepAlive,
                         const QList<QPair<QByteArray, QByteArray>> &extraHeaders = {} );

    QTcpServer *m_listener = nullptr;
    HttpServer *m_server = nullptr; // first-session instance (server())
    bool m_primaryTaken = false;
    std::function<void( McpServer * )> m_serverSetup;
    /// Loaded from Options::tokenSource / Options::token in listen(); empty
    /// = auth off. Only ever written by a SUCCESSFUL listen().
    mcphttp::McpHttpAuth m_auth;
    /// The file path behind m_auth when the source is a FILE (network-
    /// posture WP-B); empty for in-memory sources — the rotation probe
    /// runs only while this is non-empty.
    QString m_tokenFilePath;
    /// Peer → last probe time (monotonic ms) for the per-origin re-read
    /// pacing (DECISIONS D-6).
    QHash<QString, qint64> m_lastTokenProbeMs;
    /// Per-origin 401 throttle state (network-posture WP-C, DECISIONS D-4);
    /// Qt-free core in mcp_http_auth, clock injected from m_clock.
    mcphttp::McpHttpThrottle m_throttle;
    Options m_options;
    QHash<QString, Session *> m_sessions;
    QTimer *m_reaper = nullptr;
    /// Monotonic clock for idle accounting (started by a successful
    /// listen(); wall-clock jumps must not reap or pin sessions).
    QElapsedTimer m_clock;
    QList<Connection *> m_connections;
    bool m_dispatching = false;
    bool m_flushScheduled = false;
    HttpServer *m_dispatchingServer = nullptr;
    QList<QByteArray> m_capturedResponses;
    QList<QByteArray> m_capturedNotifications;
};
