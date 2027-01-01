// mcp_http_tls.cpp — see mcp_http_tls.h. The upgrade shape is the
// documented QSslSocket server recipe: take the descriptor, start the
// server-side encryption, and only promote the socket into the accept
// queue once it reports encrypted(). Failures (plaintext bytes, bad
// ClientHello, protocol below the floor, certificate/key mismatch
// reported by the backend, timeout) abort that one connection — the
// listener stays up (失败即断 applies to the connection, not the service).
#include "mcp_http_tls.h"

#include "mcp_http_limits.h"

#include <QFile>
#include <QPointer>
#include <QSslCertificate>
#include <QSslKey>
#include <QSslSocket>
#include <QTimer>

#if !defined( _WIN32 )
#include <sys/stat.h>
#else
#include <windows.h>
#endif

namespace
{

/// The secret-file contract probe (tls-and-push WP-A, DECISIONS D-2): the
/// TLS private key / certificate files must satisfy the SAME owner-only
/// regular-file rules as a bearer-token file. Implemented HERE rather than
/// reusing McpHttpAuth's probe — the TLS listener compiles into
/// sicnu_agent_core while the auth core compiles into the app shell and
/// the test fixtures, so a cross-library call would leave sicnu_agent.so
/// with an unresolvable symbol at link time, and compiling a second copy
/// of the auth core into the .so is exactly what the repo's one-TU-one-
/// symbol discipline forbids. The contract and the refusal wording mirror
/// mcp_http_auth.cpp verbatim (Windows: existence/size only — the
/// owner-only ACL audit is not-executed there by the same DECISIONS D-2).
bool tlsSecretFileContractOk( const std::string &path, const char **reason )
{
#if defined( _WIN32 )
    WIN32_FILE_ATTRIBUTE_DATA attributes{};
    if ( GetFileAttributesExA( path.c_str(), GetFileExInfoStandard, &attributes ) == 0 )
    {
        *reason = "not accessible";
        return false;
    }
    if ( ( attributes.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY ) != 0 )
    {
        *reason = "not a regular file";
        return false;
    }
    const long long size =
        ( static_cast<long long>( attributes.nFileSizeHigh ) << 32 ) | attributes.nFileSizeLow;
    if ( size > mcphttp::kTlsMaxFileBytes )
    {
        *reason = "exceeds the file byte ceiling";
        return false;
    }
#else
    struct stat info {};
    if ( ::stat( path.c_str(), &info ) != 0 )
    {
        *reason = "not accessible";
        return false;
    }
    if ( !S_ISREG( info.st_mode ) )
    {
        *reason = "not a regular file";
        return false;
    }
    if ( info.st_size > mcphttp::kTlsMaxFileBytes )
    {
        *reason = "exceeds the file byte ceiling";
        return false;
    }
    if ( ( info.st_mode & 077 ) != 0 )
    {
        *reason = "permissions too open (owner-only required; chmod 600)";
        return false;
    }
#endif
    return true;
}

} // namespace

McpHttpTlsServer::McpHttpTlsServer( QObject *parent )
    : QTcpServer( parent )
{
}

McpHttpTlsServer::~McpHttpTlsServer() = default;

bool McpHttpTlsServer::setMaterial( const QString &certPath, const QString &keyPath, QString *error )
{
    const auto reject = [error]( const QString &reason ) {
        if ( error != nullptr )
            *error = reason;
        return false;
    };
    // Both files ride the owner-only secret-file contract (DECISIONS D-2;
    // the probe above mirrors the token-file rules verbatim).
    const char *contractReason = nullptr;
    if ( !tlsSecretFileContractOk( keyPath.toStdString(), &contractReason ) )
        return reject( QStringLiteral( "invalid TLS private key: secret file rejected: %1: %2" )
                           .arg( keyPath, QString::fromLatin1( contractReason ) ) );
    if ( !tlsSecretFileContractOk( certPath.toStdString(), &contractReason ) )
        return reject( QStringLiteral( "invalid TLS certificate: secret file rejected: %1: %2" )
                           .arg( certPath, QString::fromLatin1( contractReason ) ) );
    // Open first, judge on the open handle (review #2 F-6): the pre-open
    // stat above can be raced by a file swap, and an uncapped read would
    // swallow whatever the swap installed — the size ceiling is enforced
    // on the OPEN HANDLE and the bytes come from that same descriptor, so
    // the read is bounded by the value just checked. The permission probe
    // above stays pre-open (a raced permission change is operator-local;
    // whoever can swap the file already controls the material served).
    QFile certFile( certPath );
    if ( !certFile.open( QIODevice::ReadOnly ) )
        return reject( QStringLiteral( "the TLS certificate is not readable: %1" ).arg( certPath ) );
    if ( certFile.size() > mcphttp::kTlsMaxFileBytes )
        return reject( QStringLiteral(
            "invalid TLS certificate: secret file rejected: %1: exceeds the file byte ceiling" )
                           .arg( certPath ) );
    const QList<QSslCertificate> chain =
        QSslCertificate::fromData( certFile.readAll(), QSsl::EncodingFormat::Pem );
    if ( chain.isEmpty() )
        return reject( QStringLiteral( "the TLS certificate is not parseable PEM: %1" )
                           .arg( certPath ) );
    QFile keyFile( keyPath );
    if ( !keyFile.open( QIODevice::ReadOnly ) )
        return reject( QStringLiteral( "the TLS private key is not readable: %1" ).arg( keyPath ) );
    if ( keyFile.size() > mcphttp::kTlsMaxFileBytes )
        return reject( QStringLiteral(
            "invalid TLS private key: secret file rejected: %1: exceeds the file byte ceiling" )
                           .arg( keyPath ) );
    const QByteArray keyBytes = keyFile.readAll();
    QSslKey privateKey;
    for ( const QSsl::KeyAlgorithm algorithm :
          { QSsl::KeyAlgorithm::Rsa, QSsl::KeyAlgorithm::Ec, QSsl::KeyAlgorithm::Dsa } )
    {
        privateKey = QSslKey( keyBytes, algorithm, QSsl::EncodingFormat::Pem,
                              QSsl::KeyType::PrivateKey );
        if ( !privateKey.isNull() )
            break;
    }
    if ( privateKey.isNull() )
        return reject( QStringLiteral(
            "the TLS private key is not parseable PEM (RSA/EC/DSA): %1" )
                           .arg( keyPath ) );
    // A key/certificate MISMATCH is not checked here: Qt exposes no
    // QSslKey::toPublicKey, and QSslKey::operator== compares the DER of a
    // public key against a private key (always unequal). The backend
    // rejects a mismatched pair per handshake instead — 失败即断, typed and
    // observable on every connection (recorded in DECISIONS D-2).
    // The certificate must not be expired at LISTEN time (DECISIONS D-2);
    // expiryDate() is invalid when the backend cannot parse validity —
    // treat that as unusable material too.
    const QDateTime expiry = chain.first().expiryDate();
    if ( !expiry.isValid() || expiry < QDateTime::currentDateTime() )
        return reject( QStringLiteral( "certificate expired at %1 (or validity unreadable); "
                                       "refusing to serve TLS" )
                           .arg( expiry.isValid() ? expiry.toString( Qt::ISODate )
                                                  : QStringLiteral( "<unreadable>" ) ) );
    m_configuration = QSslConfiguration::defaultConfiguration();
    m_configuration.setLocalCertificateChain( chain );
    m_configuration.setPrivateKey( privateKey );
    // Server posture: no client certificates are requested (the bearer
    // token stays the credential); version floor and ALPN per DECISIONS
    // D-2.
    m_configuration.setPeerVerifyMode( QSslSocket::PeerVerifyMode::VerifyNone );
    m_configuration.setProtocol( QSsl::SslProtocol::TlsV1_2OrLater );
    m_configuration.setAllowedNextProtocols( { QByteArrayLiteral( "http/1.1" ) } );
    m_configurationValid = true;
    return true;
}

void McpHttpTlsServer::setHandshakeTimeoutMs( int timeoutMs )
{
    m_handshakeTimeoutMs = timeoutMs > 0 ? timeoutMs : mcphttp::kTlsHandshakeTimeoutMs;
}

void McpHttpTlsServer::abortHandshake( QSslSocket *socket )
{
    socket->abort();
    socket->deleteLater();
}

void McpHttpTlsServer::incomingConnection( qintptr socketDescriptor )
{
    if ( !m_configurationValid )
    {
        // listen() refuses to run a TLS listener without validated
        // material; this branch is a belt-and-braces close.
        QTcpSocket sink;
        sink.setSocketDescriptor( socketDescriptor );
        sink.abort();
        return;
    }
    auto *socket = new QSslSocket( this );
    if ( !socket->setSocketDescriptor( socketDescriptor, QAbstractSocket::ConnectedState,
                                       QAbstractSocket::ReadWrite ) )
    {
        // the descriptor was not adopted: close it via a sink (a leaked fd
        // would hold the peer's connection open forever)
        delete socket;
        QTcpSocket sink;
        sink.setSocketDescriptor( socketDescriptor );
        sink.abort();
        return;
    }
    socket->setSslConfiguration( m_configuration );

    // Handshake ceiling: a client that connects and stalls holds one
    // timer, not the accept path. The timer is parented to the socket, so
    // any exit path (abort, encrypted handover) retires it with the
    // socket; the QPointer guards the fire-after-delete race.
    QTimer *handshakeTimer = new QTimer( socket );
    handshakeTimer->setSingleShot( true );
    const QPointer<QSslSocket> live( socket );
    connect( handshakeTimer, &QTimer::timeout, this, [this, live] {
        if ( live.isNull() )
            return;
        abortHandshake( live );
    } );
    handshakeTimer->start( m_handshakeTimeoutMs );

    // Any socket error BEFORE the handover is a failed handshake (bad
    // ClientHello from a plaintext client, protocol below the floor,
    // backend key mismatch): close that connection. The connection is
    // disconnected on handover so post-handshake socket errors keep their
    // normal QTcpSocket semantics for the bridge.
    const QMetaObject::Connection errorConnection =
        connect( socket, &QSslSocket::errorOccurred, this, [this, live]( QAbstractSocket::SocketError ) {
            if ( !live.isNull() )
                abortHandshake( live );
        } );
    connect( socket, &QSslSocket::encrypted, this, [this, live, handshakeTimer, errorConnection] {
        if ( live.isNull() )
            return;
        handshakeTimer->stop();
        disconnect( errorConnection );
        addPendingConnection( live.data() );
        // QTcpServer::addPendingConnection does not emit newConnection()
        // on its own (the default incomingConnection relies on the socket
        // notifier path); the hand-over must announce itself or the
        // bridge's onNewConnection never fires. A duplicate emission is
        // harmless: nextPendingConnection() then returns null and the
        // accept loop returns.
        emit newConnection();
    } );
    socket->startServerEncryption();
}

#include "moc_mcp_http_tls.cpp"
