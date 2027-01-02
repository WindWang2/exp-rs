// tests/test_mcp_http_headless_execution.cpp
//
// Headless-execution track (GOAL 04 / ADR 0227): a task submitted through an
// McpHttpBridge session must actually RUN to a typed completed result — the
// leg #3037 declared not-executed ("dispatched tasks never complete headless").
// The in-process wiring mirrors src/app/main.cpp's --mcp-http host: bare
// DataManager, the setServerSetup injection hook, ProcessingJobAdapter +
// the JobEngine fallback executor, TaskCenter::setCatalog. Loopback sockets
// only; the real-process form lives in pi/test/r50_headless_execution_e2e.
//
// Cases:
//   1. execute rs:radiometric_calibration in an HTTP session → typed
//      completed result ≤ 60 s, artifact inside the workspace;
//   2. two concurrent sessions: each receives progress for its own token
//      only on its own SSE channel, and its own declared output + artifact;
//   3. a read-only token gets the typed refusal for tools/call outside
//      kReadOnlyTools and NO task is created;
//   4. a task in flight when the host tears down is canceled and the
//      TaskCenter/JobEngine shutdown drains bounded — with a slow-to-cancel
//      operator, so the join is proven to wait (process-exit parity);
//   5. a real OutputCommitter::commit notifies the subscribed session with
//      the record only after the commit stack attached its provenance.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "agent/mcp_http_bridge.h"
#include "agent/mcp_server.h"
#include "agent/workspace_state.h"
#include "data/data_manager.h"
#include "data/derivation_record.h"
#include "data/governance/workspace_service.h"
#include "jobs/job_engine.h"
#include "operators/framework/rs_operator.h"
#include "operators/framework/rs_operator_context.h"
#include "operators/framework/rs_operator_error.h"
#include "operators/framework/rs_operator_registry.h"
#include "processing/framework/output_committer.h"
#include "processing/framework/atomic_algorithm_registry.h"
#include "processing/framework/atomic_algorithm_adapter.h"
#include "processing/framework/task_center.h"
#include "app/shell/processing_job_adapter.h"
#include "processing/framework/algorithm_engine.h"

#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTcpSocket>
#include <QUuid>
#include <QtGlobal>

#include <gdal_priv.h>
#include <ogr_spatialref.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using Catch::Matchers::ContainsSubstring;

namespace
{

QCoreApplication *ensureApp()
{
    // GDAL drivers must be registered before any GTiff Create (the driver
    // manager is empty until then); GDALAllRegister is idempotent.
    GDALAllRegister();
    if ( QCoreApplication::instance() == nullptr )
    {
        static int argc = 1;
        static char name[] = "test_mcp_http_headless_execution";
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

HttpReply httpRequest( quint16 port, const QByteArray &request, int timeoutMs = 5000 )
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
            if ( okLength && contentLength >= 0 &&
                 received.size() >= headerEnd + 4 + contentLength )
            {
                reply.body = received.mid( headerEnd + 4, static_cast<int>( contentLength ) );
                break;
            }
        }
        else if ( socket.state() == QTcpSocket::UnconnectedState )
        {
            break;
        }
    }
    socket.disconnectFromHost();
    return reply;
}

QByteArray postRequest( const QByteArray &body,
                        const QList<QPair<QByteArray, QByteArray>> &extra = {} )
{
    QByteArray request;
    request += "POST /mcp HTTP/1.1\r\n";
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

/// Terminal TaskCenter states as reported by get_execution_status.
bool isTerminalStatus( const QString &status )
{
    return status == QLatin1String( "completed" ) || status == QLatin1String( "failed" )
           || status == QLatin1String( "canceled" );
}

/// A fresh bearer for this run (≥ kMinTokenBytes); test material, never logged.
QByteArray freshToken()
{
    return QUuid::createUuid().toString( QUuid::WithoutBraces ).remove( '-' ).toLatin1();
}

/// Production wiring mirror (src/app/main.cpp --mcp-http branch): everything
/// between AlgorithmEngine::initialize and bridge.listen(). Idempotent across
/// cases (all singletons).
struct HostWiring
{
    std::unique_ptr<sicnu::data::DataManager> dataManager;

    HostWiring()
    {
        static const bool engineReady = [] {
            sicnu::AlgorithmEngine::instance().initialize();
            sicnu::jobs::JobEngine::instance().setFallbackExecutor(
                []( const sicnu::jobs::JobRequest &req, sicnu::operators::RSOperatorContext &ctx ) {
                    const auto adapter =
                        sicnu::processing::AtomicAlgorithmRegistry::instance().findAdapter( req.algorithmId );
                    if ( !adapter )
                        throw std::runtime_error( "Unknown algorithm: " + req.algorithmId );
                    sicnu::processing::ProgressCallback progressBridge =
                        [&ctx]( int percent, const std::string &message ) {
                            ctx.reportProgress( percent / 100.0, message );
                        };
                    return adapter->execute( req.params, progressBridge,
                                             [&ctx]() { return ctx.isCancelled(); } );
                } );
            return true;
        }();
        (void)engineReady;

        ProcessingJobAdapter::registerProcessingJobExecutor();
        dataManager = std::make_unique<sicnu::data::DataManager>();
        sicnu::TaskCenter::instance().setCatalog( dataManager.get() );
    }

    // The TaskCenter singleton outlives the case's DataManager: sever the
    // catalog seam before the unique_ptr releases it.
    ~HostWiring() { sicnu::TaskCenter::instance().setCatalog( nullptr ); }

    void attach( McpHttpBridge &bridge ) const
    {
        bridge.setServerSetup( [this]( McpServer *server ) {
            server->setDataManager( dataManager.get() );
        } );
    }
};

/// Single-band 16x16 float GTiff with real DN values + a minimal Landsat-style
/// MTL (non-identity radiance coefficients — the identity pair fails closed).
struct CalibrationInput
{
    QString inputPath;
    QString mtlPath;

    CalibrationInput( const QTemporaryDir &dir )
    {
        inputPath = dir.filePath( QStringLiteral( "dn_input.tif" ) );
        mtlPath = dir.filePath( QStringLiteral( "dn_input_MTL.txt" ) );

        static GDALDriver *driver = nullptr;
        if ( !driver )
            driver = GetGDALDriverManager()->GetDriverByName( "GTiff" );
        REQUIRE( driver != nullptr );
        GDALDataset *ds = driver->Create( inputPath.toUtf8().constData(), 16, 16, 1, GDT_Float32, nullptr );
        REQUIRE( ds != nullptr );
        double gt[6] = { 116.0, 0.001, 0.0, 39.0, 0.0, -0.001 };
        ds->SetGeoTransform( gt );
        OGRSpatialReference srs;
        REQUIRE( srs.SetFromUserInput( "EPSG:4326" ) == OGRERR_NONE );
        ds->SetSpatialRef( &srs );
        GDALRasterBand *band = ds->GetRasterBand( 1 );
        std::vector<float> line( 16 );
        for ( int row = 0; row < 16; ++row )
        {
            for ( int col = 0; col < 16; ++col )
                line[static_cast<std::size_t>( col )] = 100.0f + static_cast<float>( row * 16 + col );
            REQUIRE( band->RasterIO( GF_Write, 0, row, 16, 1, line.data(), 16, 1, GDT_Float32,
                                     0, 0 ) == CE_None );
        }
        GDALClose( ds );

        QFile mtl( mtlPath );
        REQUIRE( mtl.open( QIODevice::WriteOnly | QIODevice::Text ) );
        mtl.write( "GROUP = LANDSAT_METADATA_FILE\n"
                   "  SPACECRAFT_ID = \"LANDSAT_8\"\n"
                   "  DATE_ACQUIRED = \"2027-01-01\"\n"
                   "  RADIANCE_MULT_BAND_1 = 2.0\n"
                   "  RADIANCE_ADD_BAND_1 = -1.0\n"
                   "END_GROUP = LANDSAT_METADATA_FILE\n"
                   "END\n" );
        mtl.close();
    }
};

/// JSON-RPC client speaking to one in-process bridge over loopback HTTP.
struct SessionClient
{
    McpHttpBridge &bridge;
    QString sessionId;
    int nextId = 1;
    /// Sent as `Authorization: Bearer <bytes>` on every request when set
    /// (the token-gated posture answers a uniform 401 otherwise).
    QByteArray bearer;

    explicit SessionClient( McpHttpBridge &b, QByteArray token = {} )
        : bridge( b ), bearer( std::move( token ) ) {}

    QList<QPair<QByteArray, QByteArray>> headers() const
    {
        QList<QPair<QByteArray, QByteArray>> extra;
        if ( !sessionId.isEmpty() )
            extra.append( { QByteArrayLiteral( "Mcp-Session-Id" ), sessionId.toLatin1() } );
        if ( !bearer.isEmpty() )
            extra.append( { QByteArrayLiteral( "Authorization" ), "Bearer " + bearer } );
        return extra;
    }

    HttpReply post( const QByteArray &body )
    {
        return httpRequest( bridge.port(), postRequest( body, headers() ) );
    }

    /// A RAW JSON-RPC method (resources/subscribe — anything that is NOT a
    /// tools/call invocation).
    HttpReply rpc( const QString &method, const QJsonObject &params )
    {
        QJsonObject body;
        body["jsonrpc"] = QStringLiteral( "2.0" );
        body["id"] = nextId++;
        body["method"] = method;
        body["params"] = params;
        return post( QJsonDocument( body ).toJson( QJsonDocument::Compact ) );
    }

    HttpReply initialize()
    {
        const HttpReply reply = post( QByteArrayLiteral(
            R"({"jsonrpc":"2.0","id":1,"method":"initialize",)"
            R"("params":{"protocolVersion":"2025-06-18","capabilities":{},)"
            R"("clientInfo":{"name":"headless-execution-test","version":"0"}}})" ) );
        nextId = 2;
        if ( reply.hasHeader( "Mcp-Session-Id" ) )
            sessionId = reply.header( "Mcp-Session-Id" );
        if ( reply.status == 200 && !sessionId.isEmpty() )
            post( QByteArrayLiteral( R"({"jsonrpc":"2.0","method":"notifications/initialized"})" ) );
        return reply;
    }

    HttpReply call( const QString &toolName, const QJsonObject &arguments,
                    const QJsonObject &meta = {} )
    {
        QJsonObject body;
        body["jsonrpc"] = QStringLiteral( "2.0" );
        body["id"] = nextId++;
        body["method"] = QStringLiteral( "tools/call" );
        QJsonObject params;
        params["name"] = toolName;
        params["arguments"] = arguments;
        if ( !meta.isEmpty() )
            params[QStringLiteral( "_meta" )] = meta;
        body["params"] = params;
        return post( QJsonDocument( body ).toJson( QJsonDocument::Compact ) );
    }

    /// result.content[0].text parsed as JSON (the wire contract for tools/call)
    static QJsonObject resultText( const HttpReply &reply )
    {
        const QJsonDocument doc = QJsonDocument::fromJson( reply.body );
        const QJsonArray content = doc.object().value( "result" ).toObject()
                                       .value( "content" ).toArray();
        if ( content.isEmpty() )
            return QJsonObject();
        return QJsonDocument::fromJson( content.at( 0 ).toObject()
                                            .value( "text" ).toString().toUtf8() ).object();
    }

    /// Polls get_execution_status until the task reports a terminal state
    /// (completed / failed / canceled) or the deadline expires; "" = timeout.
    QString pollTerminal( const QString &executionId, int timeoutMs = 60000 )
    {
        QDeadlineTimer deadline( timeoutMs );
        QString last;
        while ( !deadline.hasExpired() )
        {
            QJsonObject args;
            args["execution_id"] = executionId;
            const HttpReply reply = call( QStringLiteral( "get_execution_status" ), args );
            const QJsonObject info = resultText( reply );
            last = info.value( "status" ).toString();
            if ( isTerminalStatus( last ) )
                return last;
            std::this_thread::sleep_for( std::chrono::milliseconds( 25 ) );
        }
        return QString();
    }
};

/// Opens the session's SSE stream and consumes the 200 response head.
std::unique_ptr<QTcpSocket> openSse( McpHttpBridge &bridge, const SessionClient &client )
{
    auto sse = std::make_unique<QTcpSocket>();
    sse->connectToHost( QHostAddress::LocalHost, bridge.port() );
    if ( !waitUntil( [&] { return sse->state() == QTcpSocket::ConnectedState; }, 2000 ) )
        return nullptr;
    sse->write( "GET /mcp HTTP/1.1\r\nHost: 127.0.0.1\r\nAccept: text/event-stream\r\nMcp-Session-Id: "
                + client.sessionId.toLatin1() + "\r\n\r\n" );
    sse->flush();
    if ( !waitUntil( [&] { return sse->bytesAvailable() > 0; }, 5000 ) )
        return nullptr;
    if ( !sse->readAll().startsWith( "HTTP/1.1 200" ) )
        return nullptr;
    return sse;
}

/// Workspace sandbox guard: points SICNU_MCP_WORKSPACE at the case's temp dir
/// and restores whatever was set before (the suite-level fixture may have
/// installed "/" — tests that NEED their own root set it explicitly).
class WorkspaceGuard
{
public:
    explicit WorkspaceGuard( const QString &workspace )
    {
        m_saved = qEnvironmentVariable( "SICNU_MCP_WORKSPACE" ).toUtf8();
        REQUIRE( qputenv( "SICNU_MCP_WORKSPACE", workspace.toUtf8() ) );
    }
    ~WorkspaceGuard()
    {
        if ( m_saved.isEmpty() )
            qunsetenv( "SICNU_MCP_WORKSPACE" );
        else
            qputenv( "SICNU_MCP_WORKSPACE", m_saved.constData() );
    }
    WorkspaceGuard( const WorkspaceGuard & ) = delete;
    WorkspaceGuard &operator=( const WorkspaceGuard & ) = delete;

private:
    QByteArray m_saved;
};

QString writeTokenFile( QTemporaryDir &dir, const QByteArray &token )
{
    const QString path = dir.filePath( QStringLiteral( "token.hex" ) );
    QFile file( path );
    REQUIRE( file.open( QIODevice::WriteOnly ) );
    file.write( token + "\n" );
    file.close();
    REQUIRE( file.setPermissions( QFile::ReadOwner | QFile::WriteOwner ) );
    return path;
}

/// Long-running cancellable operator: reports progress and polls the cancel
/// flag every 25 ms for up to 30 s. Optional `cancel_delay_ms` keeps it
/// running that long AFTER the flag is first seen — an operator that can only
/// stop at a safe point, so a drain must really wait for it.
class SlowCancellableOperator : public sicnu::operators::RSOperator
{
public:
    static std::atomic<int> &liveCount() { static std::atomic<int> c{ 0 }; return c; }
    std::string name() const override { return "rs:headless_slow_cancellable"; }
    Json::Value run( const Json::Value &params, sicnu::operators::RSOperatorContext &context ) override
    {
        liveCount().fetch_add( 1 );
        const struct Guard
        {
            ~Guard() { liveCount().fetch_sub( 1 ); }
        } guard;
        const auto cancelDelay = std::chrono::milliseconds(
            params.isMember( "cancel_delay_ms" ) ? params["cancel_delay_ms"].asInt() : 0 );
        auto cancelSeen = std::chrono::steady_clock::time_point();
        for ( int step = 0; step < 1200; ++step ) // 1200 × 25 ms = 30 s ceiling
        {
            const auto now = std::chrono::steady_clock::now();
            if ( context.isCancelled() )
            {
                if ( cancelSeen.time_since_epoch().count() == 0 )
                    cancelSeen = now;
                if ( now - cancelSeen >= cancelDelay )
                    throw sicnu::operators::RSOperatorError(
                        sicnu::operators::ErrorCode::Cancelled, "canceled by shutdown drain" );
            }
            std::this_thread::sleep_for( std::chrono::milliseconds( 25 ) );
            context.reportProgress( std::min( 0.99, step / 1200.0 ), "working" );
        }
        Json::Value result( Json::objectValue );
        result["output"] = params.isMember( "output" ) ? params["output"].asString() : "/tmp/slow.tif";
        return result;
    }
};

void registerSlowCancellableOperator()
{
    sicnu::operators::RSOperatorRegistry::instance().registerOperator(
        "rs:headless_slow_cancellable",
        []() { return std::make_unique<SlowCancellableOperator>(); } );
    auto &registry = sicnu::processing::AtomicAlgorithmRegistry::instance();
    if ( !registry.findAdapter( "rs:headless_slow_cancellable" ) )
    {
        auto op = sicnu::operators::RSOperatorRegistry::instance().create( "rs:headless_slow_cancellable" );
        if ( op )
            registry.registerAdapter(
                std::make_shared<sicnu::processing::RsOperatorAdapter>( std::move( op ) ) );
    }
}

} // namespace

using namespace sicnu;

TEST_CASE( "HTTP session executes rs:radiometric_calibration to a typed completed "
           "result and the artifact lands in the workspace",
           "[mcp_http_headless_execution]" )
{
    ensureApp();
    HostWiring host;
    QTemporaryDir workspace;
    REQUIRE( workspace.isValid() );
    WorkspaceGuard sandbox( workspace.path() );
    CalibrationInput input( workspace );

    McpHttpBridge bridge;
    host.attach( bridge );
    McpHttpBridge::Options options;
    bridge.setOptions( options );
    REQUIRE( bridge.listen( QHostAddress::LocalHost, 0 ) );

    SessionClient client( bridge );
    const HttpReply init = client.initialize();
    REQUIRE( init.status == 200 );
    REQUIRE( !client.sessionId.isEmpty() );

    QJsonObject args;
    args["algorithm_id"] = QStringLiteral( "rs:radiometric_calibration" );
    QJsonObject parameters;
    parameters["input"] = input.inputPath;
    parameters["output"] = workspace.filePath( QStringLiteral( "calibrated.tif" ) );
    parameters["unit"] = QStringLiteral( "radiance" );
    args["parameters"] = parameters;

    const auto started = std::chrono::steady_clock::now();
    const HttpReply call = client.call( QStringLiteral( "execute_algorithm" ), args );
    REQUIRE( call.status == 200 );
    const QJsonObject submitted = SessionClient::resultText( call );
    REQUIRE( submitted.value( "status" ).toString() == QLatin1String( "running" ) );
    const QString executionId = submitted.value( "execution_id" ).toString();
    REQUIRE( executionId.startsWith( QLatin1String( "task-" ) ) );

    const QString terminal = client.pollTerminal( executionId, 60000 );
    const auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                               std::chrono::steady_clock::now() - started )
                               .count();
    INFO( "terminal=" << terminal.toStdString() << " elapsedMs=" << elapsedMs );

    // The typed result: completed, committed output inside the workspace.
    // Status payload shape (executionStatusResponse): `result` = the
    // operator's own payload (declared output path); top-level `asset_id`
    // names the committed asset; the committer's stable file is
    // `<base>_committed.tif`.
    REQUIRE( terminal == QLatin1String( "completed" ) );
    REQUIRE( elapsedMs <= 60000 );
    QJsonObject statusArgs;
    statusArgs["execution_id"] = executionId;
    const QJsonObject info = SessionClient::resultText(
        client.call( QStringLiteral( "get_execution_status" ), statusArgs ) );
    REQUIRE( info.value( "status" ).toString() == QLatin1String( "completed" ) );
    const QString declared = info.value( "result" ).toObject().value( "output" ).toString();
    REQUIRE( declared == workspace.filePath( QStringLiteral( "calibrated.tif" ) ) );
    REQUIRE( info.value( "result" ).toObject().value( "unit" ).toString()
             == QLatin1String( "radiance" ) );
    REQUIRE( info.value( "asset_id" ).toString().isEmpty() == false );
    REQUIRE( QFile::exists( workspace.filePath( QStringLiteral( "calibrated_committed.tif" ) ) ) );
    bridge.close();
}

TEST_CASE( "two concurrent HTTP sessions receive only their own progress and results",
           "[mcp_http_headless_execution]" )
{
    ensureApp();
    HostWiring host;
    QTemporaryDir workspace;
    REQUIRE( workspace.isValid() );
    WorkspaceGuard sandbox( workspace.path() );
    CalibrationInput input( workspace );

    McpHttpBridge bridge;
    host.attach( bridge );
    McpHttpBridge::Options options;
    options.maxSessions = 2;
    bridge.setOptions( options );
    REQUIRE( bridge.listen( QHostAddress::LocalHost, 0 ) );

    SessionClient alpha( bridge );
    SessionClient beta( bridge );
    REQUIRE( alpha.initialize().status == 200 );
    REQUIRE( beta.initialize().status == 200 );
    REQUIRE( alpha.sessionId != beta.sessionId );
    auto alphaSse = openSse( bridge, alpha );
    auto betaSse = openSse( bridge, beta );
    REQUIRE( alphaSse != nullptr );
    REQUIRE( betaSse != nullptr );

    const QString alphaToken = freshToken();
    const QString betaToken = freshToken();
    QJsonObject alphaArgs;
    alphaArgs["algorithm_id"] = QStringLiteral( "rs:radiometric_calibration" );
    QJsonObject alphaParams;
    alphaParams["input"] = input.inputPath;
    alphaParams["output"] = workspace.filePath( QStringLiteral( "alpha_out.tif" ) );
    alphaParams["unit"] = QStringLiteral( "radiance" );
    alphaArgs["parameters"] = alphaParams;
    QJsonObject betaArgs = alphaArgs;
    QJsonObject betaParams = alphaParams;
    betaParams["output"] = workspace.filePath( QStringLiteral( "beta_out.tif" ) );
    betaArgs["parameters"] = betaParams;

    const QJsonObject alphaSubmitted = SessionClient::resultText(
        alpha.call( QStringLiteral( "execute_algorithm" ), alphaArgs,
                    QJsonObject{ { QStringLiteral( "progressToken" ), alphaToken } } ) );
    const QJsonObject betaSubmitted = SessionClient::resultText(
        beta.call( QStringLiteral( "execute_algorithm" ), betaArgs,
                   QJsonObject{ { QStringLiteral( "progressToken" ), betaToken } } ) );
    REQUIRE( alphaSubmitted.value( "status" ).toString() == QLatin1String( "running" ) );
    REQUIRE( betaSubmitted.value( "status" ).toString() == QLatin1String( "running" ) );
    const QString alphaId = alphaSubmitted.value( "execution_id" ).toString();
    const QString betaId = betaSubmitted.value( "execution_id" ).toString();
    REQUIRE( alphaId != betaId );

    // Each session's poll reaches its own task: the terminal waits interleave
    // by checking BOTH sessions every round trip (either order may finish first).
    QString alphaTerminal;
    QString betaTerminal;
    QDeadlineTimer deadline( 60000 );
    while ( !deadline.hasExpired() && ( alphaTerminal.isEmpty() || betaTerminal.isEmpty() ) )
    {
        if ( alphaTerminal.isEmpty() )
        {
            QJsonObject statusArgs;
            statusArgs["execution_id"] = alphaId;
            const QString st = SessionClient::resultText(
                alpha.call( QStringLiteral( "get_execution_status" ), statusArgs ) )
                                   .value( "status" ).toString();
            if ( isTerminalStatus( st ) )
                alphaTerminal = st;
        }
        if ( betaTerminal.isEmpty() )
        {
            QJsonObject statusArgs;
            statusArgs["execution_id"] = betaId;
            const QString st = SessionClient::resultText(
                beta.call( QStringLiteral( "get_execution_status" ), statusArgs ) )
                                   .value( "status" ).toString();
            if ( isTerminalStatus( st ) )
                betaTerminal = st;
        }
        std::this_thread::sleep_for( std::chrono::milliseconds( 25 ) );
    }
    REQUIRE( alphaTerminal == QLatin1String( "completed" ) );
    REQUIRE( betaTerminal == QLatin1String( "completed" ) );

    // Progress routing: the terminal progress frame is always emitted, and
    // onTaskUpdated consults the OWNING instance's m_progressSubscriptions —
    // so alpha's SSE carries alpha's token only, beta's carries beta's only.
    QByteArray alphaSseData;
    QByteArray betaSseData;
    REQUIRE( waitUntil(
        [&] {
            alphaSseData += alphaSse->readAll();
            betaSseData += betaSse->readAll();
            return alphaSseData.contains( "notifications/progress" )
                   && betaSseData.contains( "notifications/progress" )
                   && alphaSseData.contains( alphaToken.toLatin1() )
                   && betaSseData.contains( betaToken.toLatin1() );
        },
        5000 ) );
    REQUIRE( alphaSseData.contains( alphaToken.toLatin1() ) );
    REQUIRE_FALSE( alphaSseData.contains( betaToken.toLatin1() ) );
    REQUIRE( betaSseData.contains( betaToken.toLatin1() ) );
    REQUIRE_FALSE( betaSseData.contains( alphaToken.toLatin1() ) );
    alphaSse->disconnectFromHost();
    betaSse->disconnectFromHost();

    // Tasks are process-global TaskCenter ids (either session may poll
    // either id by design); what must not cross is the RESULT: each session's
    // completed status names its own declared output and its own artifact.
    const auto declaredBy = [&]( SessionClient &session, const QString &executionId ) {
        QJsonObject statusArgs;
        statusArgs["execution_id"] = executionId;
        return SessionClient::resultText(
                   session.call( QStringLiteral( "get_execution_status" ), statusArgs ) )
            .value( "result" ).toObject().value( "output" ).toString();
    };
    REQUIRE( declaredBy( alpha, alphaId ) == workspace.filePath( QStringLiteral( "alpha_out.tif" ) ) );
    REQUIRE( declaredBy( beta, betaId ) == workspace.filePath( QStringLiteral( "beta_out.tif" ) ) );
    REQUIRE( QFile::exists( workspace.filePath( QStringLiteral( "alpha_out_committed.tif" ) ) ) );
    REQUIRE( QFile::exists( workspace.filePath( QStringLiteral( "beta_out_committed.tif" ) ) ) );
    bridge.close();
}

TEST_CASE( "a read-only token gets the typed refusal for execute_algorithm and "
           "no task is created",
           "[mcp_http_headless_execution]" )
{
    ensureApp();
    HostWiring host;
    QTemporaryDir workspace;
    REQUIRE( workspace.isValid() );
    WorkspaceGuard sandbox( workspace.path() );
    CalibrationInput input( workspace );

    const QByteArray bearer = freshToken();
    McpHttpBridge bridge;
    host.attach( bridge );
    McpHttpBridge::Options options;
    options.tokenSource = writeTokenFile( workspace, bearer + " read-only" );
    bridge.setOptions( options );
    REQUIRE( bridge.listen( QHostAddress::LocalHost, 0 ) );

    // The read-only bearer rides every request (uniform 401 without it).
    SessionClient client( bridge, bearer );
    REQUIRE( client.initialize().status == 200 );

    const qsizetype tasksBefore = TaskCenter::instance().allTasks().size();

    QJsonObject args;
    args["algorithm_id"] = QStringLiteral( "rs:radiometric_calibration" );
    QJsonObject parameters;
    parameters["input"] = input.inputPath;
    parameters["output"] = workspace.filePath( QStringLiteral( "denied.tif" ) );
    parameters["unit"] = QStringLiteral( "radiance" );
    args["parameters"] = parameters;
    const HttpReply reply = client.call( QStringLiteral( "execute_algorithm" ), args );

    REQUIRE( reply.status == 200 ); // transport OK, JSON-RPC error envelope inside
    const QJsonDocument doc = QJsonDocument::fromJson( reply.body );
    const QJsonObject error = doc.object().value( "error" ).toObject();
    REQUIRE( error.value( "code" ).toInt() == -32003 );
    REQUIRE_THAT( error.value( "message" ).toString().toStdString(),
                  ContainsSubstring( "read-only" ) );

    REQUIRE( TaskCenter::instance().allTasks().size() == tasksBefore );
    bridge.close();
}

TEST_CASE( "a task in flight when the host tears down is canceled and the "
           "TaskCenter/JobEngine shutdown drains bounded",
           "[mcp_http_headless_execution]" )
{
    ensureApp();
    HostWiring host;
    QTemporaryDir workspace;
    REQUIRE( workspace.isValid() );
    WorkspaceGuard sandbox( workspace.path() );
    registerSlowCancellableOperator();

    McpHttpBridge bridge;
    host.attach( bridge );
    McpHttpBridge::Options options;
    bridge.setOptions( options );
    REQUIRE( bridge.listen( QHostAddress::LocalHost, 0 ) );

    SessionClient client( bridge );
    REQUIRE( client.initialize().status == 200 );

    QJsonObject args;
    args["algorithm_id"] = QStringLiteral( "rs:headless_slow_cancellable" );
    QJsonObject parameters;
    parameters["output"] = workspace.filePath( QStringLiteral( "slow.tif" ) );
    parameters["cancel_delay_ms"] = 1500; // only stops 1.5 s after the cancel arm
    args["parameters"] = parameters;
    const QJsonObject submitted = SessionClient::resultText(
        client.call( QStringLiteral( "execute_algorithm" ), args ) );
    REQUIRE( submitted.value( "status" ).toString() == QLatin1String( "running" ) );
    const QString executionId = submitted.value( "execution_id" ).toString();
    const long taskId = executionId.mid( QLatin1String( "task-" ).size() ).toLong();
    REQUIRE( taskId > 0 );

    // Wait until the worker is actually inside the executor.
    REQUIRE( waitUntil( [&] {
        return SlowCancellableOperator::liveCount().load() > 0;
    }, 15000 ) );

    // The host-exit sequence from src/app/main.cpp (the shared post-exec
    // chain): TaskCenter cancel-all + bounded engine join, with the task
    // still mid-flight. The operator's 1.5 s safe-point delay makes the
    // bound non-vacuous: the join must WAIT for it and still return ≤ 5 s.
    bridge.close();
    const auto started = std::chrono::steady_clock::now();
    TaskCenter::instance().shutdown();
    const auto shutdownMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                                std::chrono::steady_clock::now() - started )
                                .count();
    INFO( "shutdownMs=" << shutdownMs );
    REQUIRE( shutdownMs >= 1400 );
    REQUIRE( shutdownMs <= 5000 );
    // TaskCenter::shutdown already ran the engine's bounded join; shutdown()
    // is sticky-terminated, so a second call returns 0 unconditionally — the
    // engine STATE is what can be asserted here.
    REQUIRE( sicnu::jobs::JobEngine::instance().isTerminated() );

    const AlgorithmTaskInfo info = TaskCenter::instance().getTaskInfo( taskId );
    REQUIRE( info.status == TaskStatus::Canceled );
    REQUIRE( SlowCancellableOperator::liveCount().load() == 0 );

    // Restore singletons for later cases in this binary (same discipline as
    // test_mcp_server.cpp).
    TaskCenter::instance().shutdownForTests();
    sicnu::jobs::JobEngine::instance().shutdownForTests();
}

TEST_CASE( "a committed output notifies the subscribed HTTP session AFTER the "
           "commit stack attached its provenance",
           "[mcp_http_headless_execution]" )
{
    ensureApp();
    QTemporaryDir workspace;
    REQUIRE( workspace.isValid() );
    WorkspaceGuard sandbox( workspace.path() );

    // The production wiring: governance store under the workspace root,
    // bound to the bare DataManager (main.cpp:643-666, :663), mirrored into
    // AgentServices so collectOutputRecords can build records.
    auto dataManager = std::make_unique<sicnu::data::DataManager>();
    auto workspaceService = std::make_unique<sicnu::workspace::WorkspaceService>();
    const QString storeDir = QDir( workspace.path() ).filePath( QStringLiteral( ".exp-rs-governance" ) );
    const QString storePath = QDir( storeDir ).filePath( QStringLiteral( "mcp.governance.db" ) );
    REQUIRE( QDir().mkpath( storeDir ) );
    QString storeError;
    REQUIRE( workspaceService->openStore( storePath, &storeError ) );
    workspaceService->bindDataManager( dataManager.get() );
    sicnu::agent::AgentServices::instance().setDataManager( dataManager.get() );
    sicnu::agent::AgentServices::instance().setWorkspaceService( workspaceService.get() );

    McpHttpBridge bridge;
    bridge.setServerSetup( [&]( McpServer *server ) {
        server->setDataManager( dataManager.get() );
    } );
    REQUIRE( bridge.listen( QHostAddress::LocalHost, 0 ) );

    SessionClient client( bridge );
    REQUIRE( client.initialize().status == 200 );
    // Subscribe BEFORE the commit, keyed on the task reference the commit's
    // derivation will carry ("777" → execution wire form "task-777").
    const HttpReply subscribeReply = client.rpc( QStringLiteral( "resources/subscribe" ),
        QJsonObject{ { QStringLiteral( "uri" ), QStringLiteral( "exp-rs://outputs/task-777" ) } } );
    REQUIRE( subscribeReply.status == 200 );

    // Open the SSE channel and read the 200 head.
    auto ssePtr = openSse( bridge, client );
    REQUIRE( ssePtr != nullptr );
    QTcpSocket &sse = *ssePtr;

    // A real commit in the production ORDER: registerSource() emits
    // assetAdded FIRST, attachDerivationRecord() writes the provenance the
    // record snapshot needs SECOND (OutputCommitter::commitImpl). The
    // committed temp is a real GTiff so the structural gate passes.
    const QString tempPath = workspace.filePath( QStringLiteral( "scratch_out.tif" ) );
    const QString stablePath = workspace.filePath( QStringLiteral( "scratch_out_committed.tif" ) );
    {
        static GDALDriver *driver = nullptr;
        if ( !driver )
            driver = GetGDALDriverManager()->GetDriverByName( "GTiff" );
        REQUIRE( driver != nullptr );
        GDALDataset *ds = driver->Create( tempPath.toUtf8().constData(), 8, 8, 1, GDT_Byte, nullptr );
        REQUIRE( ds != nullptr );
        GDALClose( ds );
    }
    sicnu::OutputCommitter committer( dataManager.get() );
    sicnu::AlgorithmOutputRequest request;
    request.kind = sicnu::data::AssetKind::Raster;
    request.tempPath = tempPath;
    request.stablePath = stablePath;
    request.persistence = sicnu::data::PersistencePolicy::TaskTemporary;
    request.autoLoad = false;
    request.derivation = sicnu::data::makeTaskDerivation(
        QStringLiteral( "rs:headless_commit_probe" ), QJsonObject{},
        QStringLiteral( "777" ) );
    const auto commitResult = committer.commit( request );
    REQUIRE( commitResult.operator bool() );
    REQUIRE( QFile::exists( stablePath ) );

    // The queued re-lookup runs when the loop spins: the notification frame
    // must arrive on the subscribed session's channel as a JSON-RPC
    // `notifications/resources/updated` naming the record uri and the
    // committed asset.
    QByteArray sseData;
    REQUIRE( waitUntil(
        [&] {
            sseData += sse.readAll();
            return sseData.contains( "notifications/resources/updated" );
        },
        8000 ) );
    sse.disconnectFromHost();
    const QString committedAssetId = commitResult.value().toString();
    QJsonObject updated;
    for ( const QByteArray &line : sseData.split( '\n' ) )
    {
        if ( !line.startsWith( "data:" ) )
            continue;
        const QJsonObject frame = QJsonDocument::fromJson( line.mid( 5 ).trimmed() ).object();
        if ( frame.value( "method" ).toString() == QLatin1String( "notifications/resources/updated" ) )
            updated = frame;
    }
    const QJsonObject params = updated.value( "params" ).toObject();
    REQUIRE( params.value( "uri" ).toString()
             == QStringLiteral( "exp-rs://outputs/task-777/" ) + committedAssetId );
    REQUIRE( params.value( "kind" ).toString() == QLatin1String( "created" ) );
    REQUIRE( params.value( "assetId" ).toString() == committedAssetId );
    bridge.close();

    sicnu::agent::AgentServices::instance().setWorkspaceService( nullptr );
    sicnu::agent::AgentServices::instance().setDataManager( nullptr );
}
