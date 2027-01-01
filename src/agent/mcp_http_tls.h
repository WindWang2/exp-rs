// mcp_http_tls.h — TLS-terminating listener for the MCP HTTP bridge
// (mcp-http-tls-and-push-202612 WP-A; ADR 0225). A QTcpServer whose
// incomingConnection hands the accepted descriptor straight to a
// QSslSocket and starts the server-side handshake; only AFTER the
// handshake completes does the socket become a pending connection, so the
// bridge's newConnection / nextPendingConnection() accept path — written
// against plain QTcpServer — never sees a plaintext client, a failed
// handshake or a stalled one (握手超时、失败即断; DECISIONS D-3). Policy is
// fixed: minimum protocol version TLS 1.2 (mcp_http_limits.h
// kTlsMinProtocolName), ALPN advertises http/1.1 only, handshake ceiling
// kTlsHandshakeTimeoutMs (setHandshakeTimeoutMs exists for tests alone).
#pragma once

#include <QTcpServer>
#include <QSslConfiguration>

class QSslSocket;

class McpHttpTlsServer final : public QTcpServer
{
    Q_OBJECT
public:
    explicit McpHttpTlsServer( QObject *parent = nullptr );
    ~McpHttpTlsServer() override;

    /// Loads and installs the PEM certificate chain and private key from
    /// @p certPath / @p keyPath and fixes the TLS policy. Both files must
    /// satisfy the token-file contract (owner-only POSIX permissions —
    /// probed by a local check that mirrors the McpHttpAuth token-file
    /// rules verbatim; the auth core lives in a different link closure),
    /// the certificate must be unexpired at this moment, and the private
    /// key must be parseable PEM. A key/certificate MISMATCH is not
    /// pre-checked here (Qt exposes no public-key comparison for a private
    /// key): the backend rejects it per handshake, failing that one
    /// connection. Returns false with a reason when any checkable
    /// property fails — the caller refuses the listen, nothing is bound.
    bool setMaterial( const QString &certPath, const QString &keyPath, QString *error );

    /// Test seam for the handshake ceiling (production passes
    /// mcphttp::kTlsHandshakeTimeoutMs inside this class; a 10 s ceiling
    /// would break the ≤10 s per-case budget if tests had to wait it out).
    void setHandshakeTimeoutMs( int timeoutMs );

protected:
    void incomingConnection( qintptr socketDescriptor ) override;

private:
    void abortHandshake( QSslSocket *socket );

    QSslConfiguration m_configuration;
    bool m_configurationValid = false;
    int m_handshakeTimeoutMs = 10 * 1000;
};
