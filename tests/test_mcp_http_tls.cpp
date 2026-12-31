// test_mcp_http_tls.cpp — tls-and-push track WP-A (gate 2): the in-process
// TLS listener over the MCP HTTP bridge. Real TLS on 127.0.0.1 random
// ports: handshake + initialize roundtrip, plaintext client closed without
// an HTTP response, stalled handshake aborted at the (test-shortened)
// ceiling, expired certificate / over-permissive key / half-pair startup
// refusals, the non-loopback plaintext guard, and the unchanged default
// posture without TLS options.
//
// Every certificate/private key is generated IN the test with the openssl
// CLI into a per-case QTemporaryDir and deleted with it (GOAL Autonomy
// default #5 — no key material ever enters the repo); cases that need the
// CLI skip typed when it is absent (not-executed, never counted as pass).
// Loopback connections only.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "agent/mcp_http_bridge.h"
#include "agent/mcp_http_limits.h"
#include "agent/mcp_http_tls.h"

#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QEventLoop>
#include <QFile>
#include <QHostAddress>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSslCertificate>
#include <QSslSocket>
#include <QTemporaryDir>
#include <QTcpSocket>
#include <QTimer>

#include <string>
#include <vector>

using Catch::Matchers::ContainsSubstring;

namespace
{

QCoreApplication *ensureApp()
{
    if ( QCoreApplication::instance() == nullptr )
    {
        static int argc = 1;
        static char name[] = "test_mcp_http_tls";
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

bool opensslAvailable()
{
    static const int cached = [] {
        QProcess probe;
        probe.start( QStringLiteral( "openssl" ), QStringList{ QStringLiteral( "version" ) } );
        probe.waitForFinished( 5000 );
        return probe.exitStatus() == QProcess::NormalExit && probe.exitCode() == 0 ? 1 : 0;
    }();
    return cached == 1;
}

/// Generates a self-signed RSA certificate / key pair into @p dir with the
/// openssl CLI. @p notAfter is passed verbatim when non-empty (an expired
/// pair for the expiry-refusal case needs OpenSSL ≥ 3.4's `-not_after`).
/// Returns empty cert/key paths and fills @p error when the CLI cannot
/// mint the pair — the caller skips typed.
struct TlsMaterial
{
    QString certPath;
    QString keyPath;
    QString error;
};

TlsMaterial generateMaterial( const QTemporaryDir &dir, const char *subject,
                              const QByteArray &notAfter = QByteArray() )
{
    TlsMaterial material;
    material.certPath = dir.filePath( QStringLiteral( "cert.pem" ) );
    material.keyPath = dir.filePath( QStringLiteral( "key.pem" ) );
    QStringList arguments{
        QStringLiteral( "req" ), QStringLiteral( "-x509" ), QStringLiteral( "-newkey" ),
        QStringLiteral( "rsa:2048" ), QStringLiteral( "-nodes" ),
        QStringLiteral( "-keyout" ), material.keyPath,
        QStringLiteral( "-out" ), material.certPath,
        QStringLiteral( "-subj" ), QString::fromLatin1( subject ),
        QStringLiteral( "-addext" ),
        QStringLiteral( "subjectAltName=IP:127.0.0.1,DNS:localhost" ),
    };
    if ( !notAfter.isEmpty() )
    {
        // an explicit past start is required too — the default start is
        // now, and an end before the start is an openssl error
        arguments << QStringLiteral( "-not_before" ) << QStringLiteral( "20190101000000Z" )
                  << QStringLiteral( "-not_after" ) << QString::fromLatin1( notAfter );
    }
    QProcess openssl;
    openssl.start( QStringLiteral( "openssl" ), arguments );
    openssl.waitForFinished( 20000 );
    if ( openssl.exitStatus() != QProcess::NormalExit || openssl.exitCode() != 0
         || !QFile::exists( material.certPath ) || !QFile::exists( material.keyPath ) )
    {
        material.error = QStringLiteral( "openssl could not mint the pair (exit %1)" )
                             .arg( openssl.exitCode() );
        material.certPath.clear();
        material.keyPath.clear();
        return material;
    }
    // openssl writes 0644 by default — the secret-file contract demands
    // owner-only on BOTH files, so tighten before any listen() sees them
    QFile::setPermissions( material.certPath,
                           QFileDevice::ReadOwner | QFileDevice::WriteOwner );
    QFile::setPermissions( material.keyPath,
                           QFileDevice::ReadOwner | QFileDevice::WriteOwner );
    return material;
}

/// One TLS loopback HTTP request: connects encrypted (verifying the peer
/// against the given CA certificate — the same contract the Pi bridge
/// will use in WP-B), sends @p request, returns the full reply text.
struct TlsReply
{
    bool encrypted = false;
    bool closed = false;
    QByteArray text;
};

TlsReply tlsRequest( quint16 port, const QByteArray &request, const QString &certPath,
                     int timeoutMs = 5000 )
{
    TlsReply reply;
    QSslSocket socket;
    QSslConfiguration configuration = QSslConfiguration::defaultConfiguration();
    configuration.setCaCertificates( QSslCertificate::fromPath( certPath ) );
    configuration.setPeerVerifyMode( QSslSocket::PeerVerifyMode::VerifyPeer );
    socket.setSslConfiguration( configuration );
    socket.connectToHostEncrypted( QStringLiteral( "127.0.0.1" ), port );
    reply.encrypted = waitUntil( [&] { return socket.isEncrypted(); }, 3000 );
    if ( !reply.encrypted )
    {
        socket.abort();
        return reply;
    }
    socket.write( request );
    socket.flush();
    QDeadlineTimer deadline( timeoutMs );
    while ( !deadline.hasExpired() )
    {
        QCoreApplication::processEvents( QEventLoop::AllEvents, 20 );
        reply.text += socket.readAll();
        if ( reply.text.contains( "\r\n\r\n" ) && socket.bytesAvailable() == 0
             && reply.text.size() >= 16 )
        {
            // a Content-Length reply is complete once the head arrived and
            // the body follows within the same pump (small bodies only here)
            break;
        }
    }
    socket.abort();
    return reply;
}

QByteArray initializeBody()
{
    return QByteArrayLiteral( R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{}})" );
}

QByteArray simplePost( quint16 port, const QString &session = QString() )
{
    QByteArray request;
    request += "POST /mcp HTTP/1.1\r\nHost: 127.0.0.1\r\nContent-Type: application/json\r\n";
    request += "Accept: application/json, text/event-stream\r\nContent-Length: ";
    request += QByteArray::number( initializeBody().size() );
    request += "\r\n";
    if ( !session.isEmpty() )
        request += "Mcp-Session-Id: " + session.toLatin1() + "\r\n";
    request += "\r\n";
    request += initializeBody();
    return request;
}

/// bridge options carrying a generated pair.
McpHttpBridge::Options tlsOptions( const QString &certPath, const QString &keyPath )
{
    McpHttpBridge::Options options;
    options.tlsCertPath = certPath;
    options.tlsKeyPath = keyPath;
    return options;
}

} // namespace

TEST_CASE( "TLS handshake serves HTTP end to end (initialize roundtrip)",
           "[mcp_http_tls]" )
{
    ensureApp();
    if ( !opensslAvailable() )
        SKIP( "openssl CLI not available — certificate-dependent cases not-executed" );
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const TlsMaterial material = generateMaterial( dir, "/CN=127.0.0.1" );
    REQUIRE( material.error.isEmpty() );

    McpHttpBridge bridge;
    bridge.setOptions( tlsOptions( material.certPath, material.keyPath ) );
    QString error;
    const bool listening = bridge.listen( QHostAddress::LocalHost, 0, &error );
    if ( !listening )
        FAIL( "listen refused: " << error.toStdString() );
    REQUIRE( listening );
    REQUIRE( bridge.port() > 0 );

    const TlsReply reply = tlsRequest(
        bridge.port(),
        simplePost( bridge.port() ),
        material.certPath );
    REQUIRE( reply.encrypted );
    REQUIRE( reply.text.startsWith( "HTTP/1.1 200" ) );
    REQUIRE( reply.text.contains( "Mcp-Session-Id" ) );
    REQUIRE( bridge.sessionActive() );
    bridge.close();
}

TEST_CASE( "a plaintext client on the TLS port is closed without an HTTP response",
           "[mcp_http_tls][downgrade]" )
{
    ensureApp();
    if ( !opensslAvailable() )
        SKIP( "openssl CLI not available — certificate-dependent cases not-executed" );
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const TlsMaterial material = generateMaterial( dir, "/CN=127.0.0.1" );
    REQUIRE( material.error.isEmpty() );

    McpHttpBridge bridge;
    bridge.setOptions( tlsOptions( material.certPath, material.keyPath ) );
    QString error;
    const bool listening = bridge.listen( QHostAddress::LocalHost, 0, &error );
    if ( !listening )
        FAIL( "listen refused: " << error.toStdString() );
    REQUIRE( listening );

    QTcpSocket plaintext;
    plaintext.connectToHost( QHostAddress::LocalHost, bridge.port() );
    REQUIRE( waitUntil( [&] { return plaintext.state() == QAbstractSocket::ConnectedState; } ) );
    plaintext.write( "GET /mcp HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n" );
    plaintext.flush();
    // the handshake fails on the plaintext bytes: the server aborts, the
    // client sees a close (possibly after a binary TLS alert) and NEVER a
    // valid HTTP response
    REQUIRE( waitUntil(
        [&] {
            return plaintext.state() == QAbstractSocket::UnconnectedState
                   || !plaintext.isOpen();
        },
        5000 ) );
    const QByteArray leaked = plaintext.readAll();
    REQUIRE( !leaked.startsWith( "HTTP/1.1" ) );
    REQUIRE( bridge.sessionActive() == false );
    bridge.close();
}

TEST_CASE( "a stalled TLS handshake is aborted at the ceiling",
           "[mcp_http_tls][timeout]" )
{
    ensureApp();
    if ( !opensslAvailable() )
        SKIP( "openssl CLI not available — certificate-dependent cases not-executed" );
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const TlsMaterial material = generateMaterial( dir, "/CN=127.0.0.1" );
    REQUIRE( material.error.isEmpty() );

    // the listener directly: the test-shortened ceiling keeps the case far
    // under the 10 s per-case budget (production passes
    // mcphttp::kTlsHandshakeTimeoutMs)
    McpHttpTlsServer listener;
    QString error;
    REQUIRE( listener.setMaterial( material.certPath, material.keyPath, &error ) );
    listener.setHandshakeTimeoutMs( 300 );
    REQUIRE( listener.listen( QHostAddress::LocalHost ) );
    const quint16 port = listener.serverPort();

    QTcpSocket staller;
    staller.connectToHost( QHostAddress::LocalHost, port );
    REQUIRE( waitUntil( [&] { return staller.state() == QAbstractSocket::ConnectedState; } ) );
    // send NOTHING: the server must close the connection at the ceiling
    REQUIRE( waitUntil(
        [&] {
            return staller.state() == QAbstractSocket::UnconnectedState || !staller.isOpen();
        },
        5000 ) );
    listener.close();
}

TEST_CASE( "an expired certificate refuses startup (typed)",
           "[mcp_http_tls][refusal]" )
{
    ensureApp();
    if ( !opensslAvailable() )
        SKIP( "openssl CLI not available — certificate-dependent cases not-executed" );
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    // -not_after in the past (OpenSSL ≥ 3.4); older CLIs cannot mint an
    // expired pair — the case skips typed instead of failing
    TlsMaterial material = generateMaterial( dir, "/CN=127.0.0.1",
                                             QByteArrayLiteral( "20200101000000Z" ) );
    if ( !material.error.isEmpty() )
        SKIP( "this openssl cannot mint an expired certificate (-not_after unsupported)" );

    McpHttpBridge bridge;
    bridge.setOptions( tlsOptions( material.certPath, material.keyPath ) );
    QString error;
    REQUIRE_FALSE( bridge.listen( QHostAddress::LocalHost, 0, &error ) );
    REQUIRE( bridge.port() == 0 );
    REQUIRE_THAT( error.toStdString(), ContainsSubstring( "expired" ) );
}

TEST_CASE( "an over-permissive private key refuses startup (token-file contract)",
           "[mcp_http_tls][refusal]" )
{
    ensureApp();
    if ( !opensslAvailable() )
        SKIP( "openssl CLI not available — certificate-dependent cases not-executed" );
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const TlsMaterial material = generateMaterial( dir, "/CN=127.0.0.1" );
    REQUIRE( material.error.isEmpty() );

    // the token-file rule: ANY group/other bit is a refusal
    REQUIRE( QFile::setPermissions( material.keyPath,
                                    QFileDevice::ReadOwner | QFileDevice::WriteOwner
                                        | QFileDevice::ReadGroup | QFileDevice::ReadOther ) );

    McpHttpBridge bridge;
    bridge.setOptions( tlsOptions( material.certPath, material.keyPath ) );
    QString error;
    REQUIRE_FALSE( bridge.listen( QHostAddress::LocalHost, 0, &error ) );
    REQUIRE( bridge.port() == 0 );
    REQUIRE_THAT( error.toStdString(), ContainsSubstring( "permissions too open" ) );
}

TEST_CASE( "half a TLS pair refuses startup naming the missing item",
           "[mcp_http_tls][refusal]" )
{
    ensureApp();
    McpHttpBridge bridge;
    QString error;
    McpHttpBridge::Options keyOnly;
    keyOnly.tlsKeyPath = QStringLiteral( "/nonexistent/key.pem" );
    bridge.setOptions( keyOnly );
    REQUIRE_FALSE( bridge.listen( QHostAddress::LocalHost, 0, &error ) );
    REQUIRE( bridge.port() == 0 );
    REQUIRE_THAT( error.toStdString(), ContainsSubstring( "--mcp-http-tls-cert" ) );

    McpHttpBridge::Options certOnly;
    certOnly.tlsCertPath = QStringLiteral( "/nonexistent/cert.pem" );
    bridge.setOptions( certOnly );
    QString error2;
    REQUIRE_FALSE( bridge.listen( QHostAddress::LocalHost, 0, &error2 ) );
    REQUIRE( bridge.port() == 0 );
    REQUIRE_THAT( error2.toStdString(), ContainsSubstring( "--mcp-http-tls-key" ) );

    // the loopback plaintext posture still starts afterwards on the same
    // bridge once the half-pair options are gone (the refusals above must
    // not poison it)
    bridge.setOptions( McpHttpBridge::Options{} );
    REQUIRE( bridge.listen( 0 ) );
    bridge.close();
}

TEST_CASE( "the non-loopback plaintext guard: refused without the allowance, "
           "allowed (with a token) with it",
           "[mcp_http_tls][downgrade]" )
{
    ensureApp();
    // The refusals are exercised on TEST-NET (RFC 5737): never bound, so
    // the typed guard messages are distinguishable from OS bind failures.
    // Guard ORDER preserves the ADR 0222 posture verbatim: without ANY of
    // the new flags the historical "token source" refusal answers first;
    // WITH a token source but without TLS/allowance, the plaintext guard's
    // remedies message follows (DECISIONS D-5).
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const QByteArray token = QByteArrayLiteral(
        "7c1d2e3f4a5b6c7d8e9f0a1b2c3d4e5f6a7b8c9d0e1f2a3b4c5d6e7f8a9b0c1d" );
    QFile tokenFile( dir.filePath( QStringLiteral( "token" ) ) );
    REQUIRE( tokenFile.open( QIODevice::WriteOnly | QIODevice::Truncate ) );
    tokenFile.write( token + "\n" );
    tokenFile.close();
    QFile::setPermissions( tokenFile.fileName(), QFileDevice::ReadOwner | QFileDevice::WriteOwner );

    const QHostAddress testNet( QStringLiteral( "203.0.113.10" ) );
    REQUIRE( !testNet.isLoopback() );
    McpHttpBridge refused;
    QString error;
    // without ANY of the new flags: the ADR 0222 binding guard verbatim
    REQUIRE_FALSE( refused.listen( testNet, 0, &error ) );
    REQUIRE( refused.port() == 0 );
    REQUIRE_THAT( error.toStdString(), ContainsSubstring( "token source" ) );

    // a bindable non-loopback address (the wildcard) with a token but
    // without TLS: the plaintext guard's remedies message. TEST-NET keeps
    // the historical OS bind refusal (DECISIONS D-5 — the guard never
    // shadows observable master behavior), pinned by the existing
    // test_mcp_http_bridge case.
    McpHttpBridge refusedNoTls;
    McpHttpBridge::Options tokenOnly;
    tokenOnly.tokenSource = tokenFile.fileName();
    refusedNoTls.setOptions( tokenOnly );
    REQUIRE_FALSE( refusedNoTls.listen( QHostAddress::AnyIPv4, 0, &error ) );
    REQUIRE( refusedNoTls.port() == 0 );
    REQUIRE_THAT( error.toStdString(), ContainsSubstring( "--mcp-http-allow-plaintext" ) );
    REQUIRE_THAT( error.toStdString(), ContainsSubstring( "--mcp-http-tls-cert" ) );

    // with the explicit allowance (plus a token source — the binding guard
    // still applies) a non-loopback bind is permitted: AnyIPv4 is the only
    // address that is (a) non-loopback per isLoopback() and (b) bindable on
    // every host. The bridge is closed immediately; this test only ever
    // CONNECTS loopback.
    McpHttpBridge allowed;
    QString warning;
    QObject::connect( &allowed, &McpHttpBridge::transportRejected, &allowed,
                      [&]( const QString &reason ) { warning = reason; } );
    McpHttpBridge::Options options;
    options.tokenSource = tokenFile.fileName();
    options.allowPlaintextNonLoopback = true;
    allowed.setOptions( options );
    REQUIRE( allowed.listen( QHostAddress::AnyIPv4, 0, &error ) );
    REQUIRE( allowed.port() > 0 );
    REQUIRE_THAT( warning.toStdString(), ContainsSubstring( "plaintext" ) );
    REQUIRE_THAT( warning.toStdString(), ContainsSubstring( "--mcp-http-allow-plaintext" ) );
    allowed.close();

    // and without the allowance the same AnyIPv4 bind is refused typed
    // (guard fires before the OS sees the bind)
    McpHttpBridge refusedAny;
    McpHttpBridge::Options noAllowance;
    noAllowance.tokenSource = tokenFile.fileName();
    refusedAny.setOptions( noAllowance );
    QString error2;
    REQUIRE_FALSE( refusedAny.listen( QHostAddress::AnyIPv4, 0, &error2 ) );
    REQUIRE( refusedAny.port() == 0 );
    REQUIRE_THAT( error2.toStdString(), ContainsSubstring( "--mcp-http-allow-plaintext" ) );
}

TEST_CASE( "without TLS options the default posture is unchanged (plain HTTP roundtrip)",
           "[mcp_http_tls][posture]" )
{
    ensureApp();
    McpHttpBridge bridge;
    REQUIRE( bridge.listen( 0 ) );
    // a plain QTcpSocket client must get a valid HTTP answer — no TLS
    // upgrade was ever installed
    QTcpSocket socket;
    socket.connectToHost( QHostAddress::LocalHost, bridge.port() );
    REQUIRE( waitUntil( [&] { return socket.state() == QAbstractSocket::ConnectedState; } ) );
    const QByteArray request = simplePost( bridge.port() );
    socket.write( request );
    socket.flush();
    QByteArray reply;
    REQUIRE( waitUntil( [&] {
        reply += socket.readAll();
        return reply.startsWith( "HTTP/1.1 200" ) && reply.contains( "Mcp-Session-Id" );
    } ) );
    socket.abort();
    bridge.close();
}

TEST_CASE( "material files over the byte ceiling are refused (pre-open contract probe)",
           "[mcp_http_tls][contract]" )
{
    ensureApp();
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const QString certPath = dir.filePath( QStringLiteral( "big-cert.pem" ) );
    const QString keyPath = dir.filePath( QStringLiteral( "big-key.pem" ) );
    // junk over the ceiling — the contract probe must refuse before any
    // parsing is attempted; owner-only permissions so the permission rule
    // is not what fires here
    const QByteArray junk( mcphttp::kTlsMaxFileBytes + 1024, 'x' );
    QFile certFile( certPath );
    REQUIRE( certFile.open( QIODevice::WriteOnly ) );
    REQUIRE( certFile.write( junk ) == junk.size() );
    certFile.close();
    QFile keyFile( keyPath );
    REQUIRE( keyFile.open( QIODevice::WriteOnly ) );
    REQUIRE( keyFile.write( junk ) == junk.size() );
    keyFile.close();
    QFile::setPermissions( certPath, QFileDevice::ReadOwner | QFileDevice::WriteOwner );
    QFile::setPermissions( keyPath, QFileDevice::ReadOwner | QFileDevice::WriteOwner );

    McpHttpTlsServer listener;
    QString error;
    REQUIRE( !listener.setMaterial( certPath, keyPath, &error ) );
    REQUIRE_THAT( error.toStdString(), ContainsSubstring( "exceeds the file byte ceiling" ) );
}
