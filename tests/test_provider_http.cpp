// tests/test_provider_http.cpp — Platform 7.0 HTTP inference provider over a
// QTcpServer loopback fake implementing the exp-rs-infer/1 wire contract:
// known-answer inference, HTTP error mapping, transport failure mapping and
// protocol-mismatch refusal. All through the SAME ModelRuntimeRegistry seam.
#include <QThread>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "operators/framework/model_catalog.h"
#include "operators/framework/rs_operator_error.h"
#include "operators/runtime/http_provider.h"
#include "operators/runtime/model_runtime.h"
#include "operators/runtime/provider_wire.h"

#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QEventLoop>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include "support/offline_probe.h"

#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTimer>

#include <atomic>
#include <cmath>
#include <memory>
#include <string>
#include <thread>
#include <vector>
#include "support/qt_lifecycle.h"

// Track 2 R4 (PR #1335 exit-crash cluster, group 2): ordered teardown via the
// shared listener — drains deferred deletes, runs exitQgis()/invalidateCaches
// while guards are alive, deletes the app before glibc exit().
CATCH_REGISTER_LISTENER( sicnu::test::qtlifecycle::TeardownListener )

namespace {

using namespace sicnu::operators::runtime;
using sicnu::operators::ModelInfo;
using sicnu::operators::ModelReadiness;

/// The provider stack (QNetworkAccessManager) needs a QCoreApplication for
/// event dispatch; Catch2 owns main, so create it lazily per test case.
QCoreApplication &ensureApp()
{
  static int argc = 1;
  static char name[] = "test_provider_http";
  static char *argv[] = { name, nullptr };
  // Heap-owned (Track 2 R4 teardown contract): the shared TeardownListener
  // deletes QCoreApplication::instance() in ordered teardown; a value static
  // here would be atexit-registered AND heap-deleted — double ownership.
  static QCoreApplication *app = new QCoreApplication( argc, argv );
  // Loopback QTcpServer fixtures need the HTTP egress opt-in (OCR-D-001).
  qputenv( "SICNU_HTTP_ALLOW_PRIVATE", "1" );
  return *app;
}

/// Loopback HTTP service implementing the wire contract: outputs = sum of
/// every input tensor's last element as a 1x1x1x1 float32. Configurable
/// failure modes cover the error mappings.
class LoopbackInferServer
{
  public:
    explicit LoopbackInferServer( int httpStatus = 200 )
    {
      m_server = std::make_unique<QTcpServer>();
      m_server->listen( QHostAddress::LocalHost );
      m_port = m_server->serverPort();
      m_httpStatus = httpStatus;
      QObject::connect(
        m_server.get(), &QTcpServer::newConnection, [this] {
          QTcpSocket *socket = m_server->nextPendingConnection();
          requestsServed++;
          QObject::connect( socket, &QTcpSocket::readyRead, [this, socket] {
            m_buffer[socket] += socket->readAll();
            const QByteArray &buf = m_buffer[socket];
            const int headerEnd = buf.indexOf( "\r\n\r\n" );
            if ( headerEnd < 0 )
              return;
            qint64 contentLength = 0;
            for ( const QByteArray &line : buf.split( '\n' ) )
            {
              const QByteArray lowered = line.trimmed().toLower();
              if ( lowered.startsWith( "content-length:" ) )
                contentLength = lowered.mid( 15 ).trimmed().toLongLong();
            }
            if ( buf.size() - headerEnd - 4 < contentLength )
              return; // body not complete yet
            const QByteArray body = buf.mid( headerEnd + 4, static_cast<int>( contentLength ) );
            m_buffer.remove( socket );

            if ( m_hang )
            {
              // Silent endpoint: the request was fully received and then
              // never answered — the client's timeout contract must fire.
              return;
            }

            QByteArray responseBody;
            if ( m_httpStatus != 200 )
            {
              responseBody = "{\"error\":\"injected server failure\"}";
            }
            else
            {
              const QJsonDocument doc = QJsonDocument::fromJson( body );
              const QJsonObject request = doc.object();
              double total = 0.0;
              for ( const auto &entry : request.value( QStringLiteral( "inputs" ) ).toArray() )
              {
                const QJsonObject tensor = entry.toObject();
                total += lastElement( tensor );
              }
              QJsonObject out;
              out.insert( QStringLiteral( "name" ), QStringLiteral( "sum" ) );
              QJsonArray shape;
              shape.append( 1 );
              shape.append( 1 );
              shape.append( 1 );
              shape.append( 1 );
              out.insert( QStringLiteral( "shape" ), shape );
              out.insert( QStringLiteral( "dtype" ), QStringLiteral( "float32" ) );
              out.insert( QStringLiteral( "data_base64" ), encodeFloat( static_cast<float>( total ) ) );
              QJsonArray outputs;
              outputs.append( out );
              QJsonObject response;
              if ( m_protocolMismatch )
                response.insert( QStringLiteral( "protocol" ), QStringLiteral( "bogus/9" ) );
              response.insert( QStringLiteral( "outputs" ), outputs );
              responseBody = QJsonDocument( response ).toJson( QJsonDocument::Compact );
            }

            if ( m_floodBytes > 0 )
            {
              // #1056 flood mode: advertise an enormous body, then stream it
              // chunk by chunk FROM THE EVENT LOOP so the client's cap guard
              // can abort mid-transfer. The socket records how much actually
              // reached the wire before the disconnect.
              QByteArray floodHead;
              floodHead += "HTTP/1.1 200 FLOOD\r\n";
              floodHead += "Content-Type: application/json\r\n";
              floodHead += "Content-Length: " + QByteArray::number( m_floodBytes ) + "\r\n";
              floodHead += "Connection: close\r\n\r\n";
              socket->write( floodHead );
              const QByteArray chunk( 256 * 1024, 'x' );
              auto *pump = new QTimer( socket );
              QObject::connect( pump, &QTimer::timeout, socket, [ socket, chunk, pump, this ] {
                if ( socket->state() != QAbstractSocket::ConnectedState )
                {
                  pump->stop();
                  return;
                }
                socket->write( chunk );
                m_floodQueued += chunk.size();
                if ( m_floodQueued >= m_floodBytes )
                  pump->stop();
              } );
              pump->start( 0 );
              m_buffer.remove( socket );
              return;
            }

            const QByteArray httpOrDelayed = [ & ] {
              QByteArray http;
              http += "HTTP/1.1 " + QByteArray::number( m_httpStatus ) + " FAKE\r\n";
              http += "Content-Type: application/json\r\n";
              http += "Content-Length: " + QByteArray::number( responseBody.size() ) + "\r\n";
              http += "Connection: close\r\n\r\n";
              http += responseBody;
              return http;
            }();
            if ( m_delayMs > 0 )
            {
              // EN-14-F03 mode: the response arrives AFTER the delay, from
              // the event loop — the wire contract is honored, just slowly.
              auto *timer = new QTimer( socket );
              timer->setSingleShot( true );
              const QByteArray bytes = httpOrDelayed;
              QObject::connect( timer, &QTimer::timeout, socket, [ socket, bytes, timer ] {
                socket->write( bytes );
                socket->flush();
                timer->deleteLater();
              } );
              timer->start( m_delayMs );
              m_buffer.remove( socket );
              return;
            }
            socket->write( httpOrDelayed );
            socket->disconnectFromHost();
          } );
          // bytesWritten is a SIGNAL (bytes actually flushed to the OS
          // socket) — accumulate it to see how much of the flood reached
          // the wire before the client hung up.
          QObject::connect( socket, &QTcpSocket::bytesWritten, socket,
                            [ this ]( qint64 n ) { m_floodFlushed += n; } );
          QObject::connect( socket, &QTcpSocket::disconnected, socket, [ this, socket ] {
            m_floodDone = true;
            socket->deleteLater();
          } );
        } );
    }
    void setDelayMs( int delayMs ) { m_delayMs = delayMs; }

    ~LoopbackInferServer() { m_server->close(); }

    quint16 port() const { return m_port; }
    int requestsServed = 0;
    bool m_protocolMismatch = false;
    /// When true the request is read and then never answered (timeout probe).
    bool m_hang = false;
    /// #1056: when > 0, every response is a flood of this advertised size.
    qint64 m_floodBytes = 0;
    /// Bytes that reached the OS socket layer before the client hung up.
    qint64 floodFlushed() const { return m_floodFlushed.load(); }
    /// True once the client-induced disconnect was observed server-side.
    bool floodCompleted() const { return m_floodDone.load(); }

  private:
    static QString encodeFloat( float value )
    {
      return QString::fromLatin1(
        QByteArray( reinterpret_cast<const char *>( &value ), 4 ).toBase64() );
    }

    static double lastElement( const QJsonObject &tensor )
    {
      const QByteArray raw =
        QByteArray::fromBase64( tensor.value( QStringLiteral( "data_base64" ) ).toString().toLatin1() );
      float value = 0.0f;
      if ( tensor.value( QStringLiteral( "dtype" ) ).toString() == QStringLiteral( "float32" )
           && raw.size() >= 4 )
        value = *reinterpret_cast<const float *>( raw.constData() + raw.size() - 4 );
      return value;
    }

    std::unique_ptr<QTcpServer> m_server;
    quint16 m_port = 0;
    int m_httpStatus = 200;
    QMap<QTcpSocket *, QByteArray> m_buffer;
    std::atomic<qint64> m_floodQueued{ 0 };
    std::atomic<qint64> m_floodFlushed{ 0 };
    std::atomic<bool> m_floodDone{ false };

    // EN-14-F03: answer every request only after m_delayMs (event-loop
    // timers) — a delayed-but-arriving response discriminates a real budget
    // from one that silently collapsed.
    int m_delayMs = 0;
};

/// Builds a ready http model bound to @p endpoint with a local artifact.
/// @p tag makes the artifact bytes unique per test case: the session pool
/// shares sessions by content digest, so equal bytes would silently reuse
/// another case's endpoint.
ModelInfo makeHttpModel( const QTemporaryDir &dir, const std::string &endpoint,
                         const std::string &tag )
{
  const QString weights = dir.filePath( QStringLiteral( "weights.bin" ) );
  QFile file( weights );
  REQUIRE( file.open( QIODevice::WriteOnly ) );
  file.write( QByteArray( "http-fake-weights:" ) + QByteArray::fromStdString( tag ) );
  file.close();

  ModelInfo model;
  model.name = "m5-http";
  model.framework = "http";
  model.readiness = ModelReadiness::Ready;
  model.resolvedArtifactPath = weights.toStdString();
  model.runtime.provider.url = endpoint;
  model.runtime.provider.timeoutMs = 5000;
  return model;
}

const ModelRuntimePtr acquireModel( const ModelInfo &model )
{
  std::string error;
  auto session = ModelRuntimeRegistry::instance().acquire( model, RequestedDevice::cpu(), &error );
  INFO( "acquire error: " << error );
  REQUIRE( session );
  return session;
}

} // namespace

// ADR 0146: never die by timeout when the loopback transport is missing —
// report `sicnu-skip: <reason>` + exit 77 instead.
SICNU_OFFLINE_GUARD()

TEST_CASE( "http provider known answer through the registry seam", "[models][http]" )
{
  ( void )ensureApp();
  LoopbackInferServer server;
  QTemporaryDir dir;
  const ModelInfo model =
    makeHttpModel( dir, "http://127.0.0.1:" + std::to_string( server.port() ) + "/infer",
                  std::to_string( server.port() ) );
  const auto session = acquireModel( model );

  CHECK( session->framework() == "http" );
  CHECK( session->backendName() == "http" );
  CHECK( session->deviceName() == "remote" );
  const auto caps = session->capabilities();
  CHECK( caps.multiInput );
  CHECK( caps.namedBind );

  std::vector<float> a = { 5.0f };
  std::vector<float> b = { 3.0f };
  std::vector<NamedTensor> inputs;
  inputs.push_back( NamedTensor{ "before", TensorBlob::fromFloat32( { 1, 1, 1, 1 }, a.data(), 1 ) } );
  inputs.push_back( NamedTensor{ "after", TensorBlob::fromFloat32( { 1, 1, 1, 1 }, b.data(), 1 ) } );
  const auto outputs = session->inferNamed( inputs, {} );
  REQUIRE( outputs.size() == 1 );
  CHECK( outputs[0].second.rank() == 4 );
  CHECK( outputs[0].second.dataFloat32()[0] == Catch::Approx( 8.0f ) );
  CHECK( server.requestsServed >= 1 );
  CHECK( session->health().ok );
  CHECK( session->health().forwardsCompleted == 1 );
}

TEST_CASE( "http provider maps HTTP errors to ProviderCrash", "[models][http]" )
{
  ( void )ensureApp();
  LoopbackInferServer server( /*httpStatus*/ 500 );
  QTemporaryDir dir;
  const ModelInfo model =
    makeHttpModel( dir, "http://127.0.0.1:" + std::to_string( server.port() ) + "/infer",
                  std::to_string( server.port() ) );
  const auto session = acquireModel( model );

  std::vector<float> a = { 1.0f };
  std::vector<NamedTensor> inputs;
  inputs.push_back( NamedTensor{ "x", TensorBlob::fromFloat32( { 1, 1, 1, 1 }, a.data(), 1 ) } );
  REQUIRE_THROWS_AS( session->inferNamed( inputs, {} ), std::runtime_error );

  // Classify the actual failure text. The FAIL inside the try arm closes the
  // silent-skip hole: a regression that makes the repeated call SUCCEED can
  // no longer slip past the classification assertions.
  std::string message;
  try
  {
    session->inferNamed( inputs, {} );
    FAIL( "expected ProviderCrash on the repeated HTTP 500 request" );
  }
  catch ( const std::exception &e )
  {
    message = e.what();
  }
  REQUIRE_FALSE( message.empty() );
  CHECK( classifyInferenceError( message ) == InferenceFailureKind::ProviderCrash );
  CHECK( errorCodeForInferenceFailure( InferenceFailureKind::ProviderCrash )
         == sicnu::operators::ErrorCode::RuntimeProviderFailed );
}

TEST_CASE( "http provider maps transport failure to ProviderCrash", "[models][http]" )
{
  ( void )ensureApp();
  // A port with no listener: connect refused.
  QTcpServer probe;
  REQUIRE( probe.listen( QHostAddress::LocalHost ) );
  const quint16 deadPort = probe.serverPort();
  probe.close();

  QTemporaryDir dir;
  const ModelInfo model =
    makeHttpModel( dir, "http://127.0.0.1:" + std::to_string( deadPort ) + "/infer", "dead" );
  const auto session = acquireModel( model );

  std::vector<float> a = { 1.0f };
  std::vector<NamedTensor> inputs;
  inputs.push_back( NamedTensor{ "x", TensorBlob::fromFloat32( { 1, 1, 1, 1 }, a.data(), 1 ) } );
  try
  {
    session->inferNamed( inputs, {} );
    FAIL( "expected a transport refusal" );
  }
  catch ( const std::exception &e )
  {
    CHECK( classifyInferenceError( e.what() ) == InferenceFailureKind::ProviderCrash );
  }
}

TEST_CASE( "http provider refuses foreign wire protocols", "[models][http]" )
{
  ( void )ensureApp();
  LoopbackInferServer server;
  server.m_protocolMismatch = true;
  QTemporaryDir dir;
  const ModelInfo model =
    makeHttpModel( dir, "http://127.0.0.1:" + std::to_string( server.port() ) + "/infer",
                  std::to_string( server.port() ) );
  const auto session = acquireModel( model );

  std::vector<float> a = { 1.0f };
  std::vector<NamedTensor> inputs;
  inputs.push_back( NamedTensor{ "x", TensorBlob::fromFloat32( { 1, 1, 1, 1 }, a.data(), 1 ) } );
  try
  {
    session->inferNamed( inputs, {} );
    FAIL( "expected a protocol refusal" );
  }
  catch ( const std::exception &e )
  {
    CHECK( classifyInferenceError( e.what() ) == InferenceFailureKind::IncompatibleSchema );
  }
}

TEST_CASE( "http provider stops receiving at max_body_mb instead of buffering the flood (#1056)",
           "[models][http]" )
{
  ( void )ensureApp();
  // A hostile provider advertises (and streams) far more than the guard
  // allows. The provider must type-refuse at the threshold and abort the
  // transfer MID-STREAM: the old post-hoc readAll() check buffered the whole
  // body first, so the server always saw its full flood reach the wire.
  constexpr qint64 kFloodBytes = 64 * 1024 * 1024;
  LoopbackInferServer server;
  server.m_floodBytes = kFloodBytes;
  QTemporaryDir dir;
  ModelInfo model =
    makeHttpModel( dir, "http://127.0.0.1:" + std::to_string( server.port() ) + "/infer",
                   std::to_string( server.port() ) );
  model.runtime.provider.maxBodyMb = 1; // 1 MiB guard against a 64 MiB flood
  const auto session = acquireModel( model );

  std::vector<float> a = { 1.0f };
  std::vector<NamedTensor> inputs;
  inputs.push_back( NamedTensor{ "x", TensorBlob::fromFloat32( { 1, 1, 1, 1 }, a.data(), 1 ) } );

  bool typedGuard = false;
  try
  {
    session->inferNamed( inputs, {} );
    FAIL( "expected the max_body_mb guard to refuse the flood" );
  }
  catch ( const std::exception &e )
  {
    typedGuard = classifyInferenceError( e.what() ) == InferenceFailureKind::OutputInvalid
                   || std::string( e.what() ).find( "max_body_mb" ) != std::string::npos;
    CHECK( classifyInferenceError( e.what() ) == InferenceFailureKind::OutputInvalid );
    CHECK_THAT( e.what(), Catch::Matchers::ContainsSubstring( "max_body_mb" ) );
  }
  CHECK( typedGuard );

  // The provider must have hung up mid-transfer. Give the shared event loop
  // a moment to deliver the server-side disconnect, then require that far
  // less than the advertised body was flushed (a full 64 MiB flush is
  // exactly the buffering behavior this guard forbids).
  const QDeadlineTimer deadline( 5000 );
  while ( !server.floodCompleted() && !deadline.hasExpired() )
    QCoreApplication::processEvents( QEventLoop::AllEvents, 50 );
  CHECK( server.floodCompleted() );
  CHECK( server.floodFlushed() < kFloodBytes );
  CHECK( session->health().failures >= 1 );
}

// R31-T01 WP18: the provider's own thread/IO contracts, which the error-
// mapping cases above never touch.
TEST_CASE( "http provider marshals worker threads onto the session dispatcher",
           "[models][http][r31t01]" )
{
  ( void )ensureApp();
  // A plain std::thread (JobEngine worker shape) carries no Qt event
  // dispatcher, so an in-place QNetworkAccessManager exchange could never
  // pump socket notifications. The CURRENT contract (#2807) marshals such
  // calls onto the session-owned dispatcher thread instead of refusing them:
  // the worker call succeeds, the loopback endpoint serves exactly the
  // marshalled request, and the result travels back to the calling thread.
  LoopbackInferServer server;
  QTemporaryDir dir;
  ModelInfo model =
    makeHttpModel( dir, "http://127.0.0.1:" + std::to_string( server.port() ) + "/infer",
                   std::to_string( server.port() ) );
  const auto session = acquireModel( model );

  std::vector<float> a = { 1.0f };
  std::vector<NamedTensor> inputs;
  inputs.push_back( NamedTensor{ "x", TensorBlob::fromFloat32( { 1, 1, 1, 1 }, a.data(), 1 ) } );

  std::string message;
  std::vector<NamedTensor> workerOutputs;
  std::atomic<bool> workerDone{ false };
  std::thread worker( [ & ] {
    try
    {
      workerOutputs = session->inferNamed( inputs, {} );
    }
    catch ( const std::exception &e )
    {
      message = e.what();
    }
    workerDone.store( true );
  } );
  // The loopback server lives on THIS thread: joining bare would starve its
  // event delivery and the marshalled request times out — in production the
  // main thread keeps pumping while JobEngine workers infer. Emulate that.
  const QDeadlineTimer joinDeadline( 10000 );
  while ( !workerDone.load() && !joinDeadline.hasExpired() )
  {
    QCoreApplication::processEvents( QEventLoop::AllEvents, 20 );
    QThread::msleep( 1 );
  }
  // Assert before join: if the marshalling path deadlocks, joining first
  // would turn the regression into an indefinitely hung test process rather
  // than a failing assertion.
  REQUIRE( workerDone.load() );
  worker.join();
  // Marshalling contract (#2807): a dispatcher-less worker thread is NOT
  // refused — the forward is marshalled onto the session-owned dispatcher
  // thread, so the loopback IS contacted exactly once and the result is as
  // correct as a direct dispatcher-thread call. The historical refusal
  // assertion dated from before the dispatcher thread existed.
  CHECK( message.empty() );
  CHECK( server.requestsServed == 1 );
  REQUIRE( workerOutputs.size() == 1 );
  CHECK( workerOutputs[0].second.dataFloat32()[0] == Catch::Approx( 1.0f ) );
  // The session stays directly usable on a dispatcher thread afterwards.
  const auto outputs = session->inferNamed( inputs, {} );
  REQUIRE( outputs.size() == 1 );
  CHECK( outputs[0].second.dataFloat32()[0] == Catch::Approx( 1.0f ) );
  // The session stays usable inline on a thread that has a dispatcher.
  const auto inlineOutputs = session->inferNamed( inputs, {} );
  REQUIRE( inlineOutputs.size() == 1 );
  CHECK( inlineOutputs[0].second.dataFloat32()[0] == Catch::Approx( 1.0f ) );
}

TEST_CASE( "http provider cancel lands at the next request and recovery follows clearCancel",
           "[models][http][r31t01]" )
{
  ( void )ensureApp();
  LoopbackInferServer server;
  QTemporaryDir dir;
  ModelInfo model =
    makeHttpModel( dir, "http://127.0.0.1:" + std::to_string( server.port() ) + "/infer",
                   std::to_string( server.port() ) );
  const auto session = acquireModel( model );

  std::vector<float> a = { 5.0f };
  std::vector<float> b = { 3.0f };
  std::vector<NamedTensor> inputs;
  inputs.push_back( NamedTensor{ "before", TensorBlob::fromFloat32( { 1, 1, 1, 1 }, a.data(), 1 ) } );
  inputs.push_back( NamedTensor{ "after", TensorBlob::fromFloat32( { 1, 1, 1, 1 }, b.data(), 1 ) } );

  // A cancelled HTTP session refuses its NEXT forward (coarse provider:
  // cancelInForward is false, an in-flight request is never abandoned) and
  // dispatches nothing.
  session->requestCancel();
  const qint64 servedBefore = server.requestsServed;
  bool refused = false;
  try
  {
    session->inferNamed( inputs, {} );
    FAIL( "expected the cancelled session to refuse the forward" );
  }
  catch ( const std::exception &e )
  {
    refused = std::string( e.what() ).find( "canceled before the forward pass" )
              != std::string::npos;
  }
  CHECK( refused );
  CHECK( server.requestsServed == servedBefore );

  // clearCancel restores the session: the same request now completes with
  // the loopback's known answer (5 + 3 = 8) — recovery, not a poisoned pool.
  session->clearCancel();
  const auto outputs = session->inferNamed( inputs, {} );
  REQUIRE( outputs.size() == 1 );
  CHECK( outputs[0].second.dataFloat32()[0] == Catch::Approx( 8.0f ) );
  CHECK( session->health().ok );
}

TEST_CASE( "http provider times out a silent endpoint", "[models][http][r31t01]" )
{
  ( void )ensureApp();
  // The endpoint reads the request and never answers. The provider must
  // abandon the exchange at its timeout contract, not wait forever.
  LoopbackInferServer server;
  server.m_hang = true;
  QTemporaryDir dir;
  ModelInfo model =
    makeHttpModel( dir, "http://127.0.0.1:" + std::to_string( server.port() ) + "/infer",
                   std::to_string( server.port() ) );
  model.runtime.provider.timeoutMs = 400;
  const auto session = acquireModel( model );

  std::vector<float> a = { 1.0f };
  std::vector<NamedTensor> inputs;
  inputs.push_back( NamedTensor{ "x", TensorBlob::fromFloat32( { 1, 1, 1, 1 }, a.data(), 1 ) } );

  // TE-11-F04: Catch2 FAIL throws TestFailureException which derives from
  // std::exception — throwing it inside a `catch (const std::exception&)` try
  // gets caught by that very handler, losing the FAIL message and feeding it
  // to the error classifier. Record normal return and assert after block.
  bool returnedNormally = false;
  bool timedOut = false;
  try
  {
    session->inferNamed( inputs, {} );
    returnedNormally = true;
  }
  catch ( const std::exception &e )
  {
    timedOut = std::string( e.what() ).find( "timed out" ) != std::string::npos;
    // A live-but-unresponsive provider is its own taxonomy entry — distinct
    // from a crash (Platform 9.0 completion).
    CHECK( classifyInferenceError( e.what() ) == InferenceFailureKind::Timeout );
  }
  CHECK_FALSE( returnedNormally ); // must not return normally
  CHECK( timedOut );
  CHECK( server.requestsServed >= 1 ); // the request did reach the wire
  CHECK( session->health().failures >= 1 );
}


TEST_CASE( "http provider refuses private endpoints without SICNU_HTTP_ALLOW_PRIVATE",
           "[models][http][egress][ocr-d-001]" )
{
  ( void )ensureApp();
  ModelRuntimeRegistry::instance().releaseAll();
  sicnu::operators::runtime::registerHttpProvider( ModelRuntimeRegistry::instance() );

  const QByteArray saved = qgetenv( "SICNU_HTTP_ALLOW_PRIVATE" );
  qunsetenv( "SICNU_HTTP_ALLOW_PRIVATE" );

  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  auto model = makeHttpModel( dir, "http://127.0.0.1:9/infer", "private" );
  std::string error;
  const auto session = ModelRuntimeRegistry::instance().acquire( model, &error );
  CHECK_FALSE( session );
  CHECK( error.find( "Private" ) != std::string::npos );

  if ( saved.isNull() )
    qunsetenv( "SICNU_HTTP_ALLOW_PRIVATE" );
  else
    qputenv( "SICNU_HTTP_ALLOW_PRIVATE", saved );
}

TEST_CASE( "EN-14-F03: an INT_MAX provider timeout keeps its whole declared "
           "budget (a delayed response still arrives)",
           "[models][http][c3_w3]" )
{
  ( void )ensureApp();
  LoopbackInferServer server;
  // The response is honored, just 2.5 s late — longer than the ~2 s budget
  // the overflowed conversion used to collapse INT_MAX into, shorter than
  // any real wait on the declared ~24.8 days.
  server.setDelayMs( 2500 );
  QTemporaryDir dir;
  const std::string tag = "w3-intmax-" + std::to_string( server.port() );
  ModelInfo model =
    makeHttpModel( dir,
                   "http://127.0.0.1:" + std::to_string( server.port() ) + "/infer",
                   tag );
  // The catalog accepts 0..INT_MAX verbatim (model_catalog.cpp
  // typedProviderKnob) — the transport must convert the budget in 64-bit.
  model.runtime.provider.timeoutMs = 2147483647;

  const auto session = acquireModel( model );
  std::vector<float> a = { 5.0f };
  std::vector<NamedTensor> inputs;
  inputs.push_back(
    NamedTensor{ "before", TensorBlob::fromFloat32( { 1, 1, 1, 1 }, a.data(), 1 ) } );
  bool inferOk = false;
  try
  {
    const auto outputs = session->inferNamed( inputs, {} );
    inferOk = !outputs.empty();
  }
  catch ( const std::exception & )
  {
    inferOk = false;
  }
  CHECK( inferOk );   // pre-fix: budget wrapped to ~2 s → 2.5 s response timed out
}
