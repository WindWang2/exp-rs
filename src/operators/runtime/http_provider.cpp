// src/operators/runtime/http_provider.cpp — HTTP provider implementation
// (Qt6::Network). The #ifdef keeps the no-Network build honest: framework
// "http" stays catalog-visible but surfaces runtime_unavailable.
#include "operators/runtime/http_provider.h"

#include "geospatial/remote/offline_gate.h"
#include "operators/runtime/model_runtime.h"
#include "operators/runtime/provider_wire.h"

#include <QEventLoop>
#include <QFileInfo>
#include <QJsonDocument>
#include <QMetaObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QThread>
#include <QTimer>
#include <QUrl>

#include <atomic>
#include <exception>
#include <memory>
#include <mutex>
#include <stdexcept>

namespace sicnu::operators::runtime {

#ifdef SICNU_WITH_HTTP_PROVIDER

namespace {

/// One HTTP inference endpoint session. The remote service owns the weights;
/// the local artifact file (when any) exists for the content-digest session
/// identity and is announced to the service so it can pin its own weights.
class HttpRuntimeSession final : public IModelRuntime
{
  public:
    HttpRuntimeSession( std::string endpoint, std::string artifact, std::string digest,
                        int timeoutMs, long maxBodyMb )
        : m_endpoint( std::move( endpoint ) )
        , m_artifact( std::move( artifact ) )
        , m_digest( std::move( digest ) )
        , m_timeoutMs( timeoutMs > 0 ? timeoutMs : 30000 )
        , m_maxBodyBytes( maxBodyMb > 0
                            ? static_cast<qint64>( maxBodyMb ) * 1024 * 1024
                            : static_cast<qint64>( 256 ) * 1024 * 1024 )
    {
    }

    std::string framework() const override { return "http"; }
    std::string backendName() const override { return "http"; }
    std::string deviceName() const override { return "remote"; }
    std::string artifactPath() const override { return m_artifact; }

    std::vector<NamedTensor> inferNamed( const std::vector<NamedTensor> &inputs,
                                         const std::vector<std::string> &outputNames ) override
    {
      if ( m_cancelRequested.load( std::memory_order_relaxed ) )
        throw std::runtime_error( "inference canceled before the forward pass" );
      if ( inputs.empty() )
        throw std::runtime_error( "multi-input inference needs at least one input tensor" );

      // The exchange below drives a QNetworkAccessManager through the
      // executing thread's event dispatcher (socket notifiers + the QTimer).
      // JobEngine workers are plain std::threads with no dispatcher: there
      // the timer never fires and the loop can never return — the request
      // would hang FOREVER and the m_timeoutMs contract is void. The
      // historical refusal claimed "the caller routes HTTP models onto a
      // dispatcher thread", but no such routing existed anywhere in the
      // repository, so every worker-side forward was a guaranteed typed
      // refusal. The session now owns the routing itself: a lazily started
      // dispatcher thread executes the exchange for dispatcher-less callers
      // (BlockingQueuedConnection — the calling thread is never the
      // dispatcher thread here, or it would have had a dispatcher), while
      // threads that already carry an event dispatcher execute inline.
      if ( !QThread::currentThread()->eventDispatcher() )
      {
        ensureDispatcherThread();
        std::vector<NamedTensor> marshalled;
        std::exception_ptr failure;
        QMetaObject::invokeMethod(
          m_dispatcherContext,
          [ & ] {
            try
            {
              marshalled = performExchange( inputs, outputNames );
            }
            catch ( ... )
            {
              failure = std::current_exception();
            }
          },
          Qt::BlockingQueuedConnection );
        if ( failure )
          std::rethrow_exception( failure );
        return marshalled;
      }
      return performExchange( inputs, outputNames );
    }

    /// Destructor: the dispatcher thread (when lazily started) is stopped
    /// and joined before the context object dies — quitting is synchronous
    /// here because no forward can be in flight after the session pool
    /// dropped its last reference.
    ~HttpRuntimeSession() override
    {
      if ( m_dispatcherThread )
      {
        m_dispatcherThread->quit();
        m_dispatcherThread->wait();
        delete m_dispatcherContext;
        m_dispatcherContext = nullptr;
      }
    }

  private:
    /// Starts the session-owned dispatcher thread exactly once. The context
    /// object lives on that thread; forwards from dispatcher-less workers
    /// are marshalled onto it through QMetaObject::invokeMethod.
    void ensureDispatcherThread()
    {
      std::call_once( m_dispatcherOnce, [ this ] {
        m_dispatcherThread = std::make_unique<QThread>();
        m_dispatcherThread->setObjectName( QStringLiteral( "sicnu-http-inference" ) );
        m_dispatcherThread->start();
        m_dispatcherContext = new QObject;
        m_dispatcherContext->moveToThread( m_dispatcherThread.get() );
      } );
    }

    /// The actual request/response cycle. Must run on a thread with a Qt
    /// event dispatcher (inline caller or the session's dispatcher thread).
    std::vector<NamedTensor> performExchange( const std::vector<NamedTensor> &inputs,
                                              const std::vector<std::string> &outputNames )
    {
      // Offline gate (goal D7): this provider carries its own QNetworkAccess
      // HTTP stack and therefore bypasses geospatial's httpFetch choke point —
      // refuse before any request can be dispatched.
      if ( sicnu::geo::offline::enabled() )
        throw std::runtime_error( sicnu::geo::offline::refusalMessage( m_endpoint ) );

      const QJsonObject request = encodeInferRequest( inputs, outputNames, m_artifact, m_digest );
      const QByteArray payload = QJsonDocument( request ).toJson( QJsonDocument::Compact );

      QNetworkAccessManager manager;
      QNetworkRequest httpRequest( QUrl( QString::fromStdString( m_endpoint ) ) );
      httpRequest.setHeader( QNetworkRequest::ContentTypeHeader, QStringLiteral( "application/json" ) );
      httpRequest.setTransferTimeout( m_timeoutMs );

      QEventLoop loop;
      QTimer timeout;
      timeout.setSingleShot( true );
      QObject::connect( &timeout, &QTimer::timeout, &loop, &QEventLoop::quit );
      QNetworkReply *reply = manager.post( httpRequest, payload );

      // #1056: enforce max_body_mb DURING the transfer, not after
      // readAll() has already buffered the full body — a hostile or broken
      // provider must hit a typed refusal at the threshold and have its
      // connection aborted, never balloon host memory while the timeout
      // runs. readyRead delivers only the bytes that arrived, so each
      // append is bounded; the guard fires as soon as the accumulated body
      // crosses the cap.
      QByteArray body;
      bool oversized = false;
      QObject::connect(
        reply, &QNetworkReply::readyRead, &loop, [ & ] {
          body += reply->readAll();
          if ( static_cast<qint64>( body.size() ) > m_maxBodyBytes )
          {
            oversized = true;
            reply->abort(); // finished fires with OperationCanceledError
            loop.quit();
          }
        } );
      QObject::connect( reply, &QNetworkReply::finished, &loop, [ & ] {
        // Drain whatever arrived between the last readyRead and finished —
        // still capped (the guard below re-fires if it crosses).
        body += reply->readAll();
        if ( static_cast<qint64>( body.size() ) > m_maxBodyBytes )
          oversized = true;
        loop.quit();
      } );
      timeout.start( m_timeoutMs );
      loop.exec();
      timeout.stop();

      if ( oversized )
      {
        if ( !reply->isFinished() )
          reply->abort();
        recordFailure( "provider response exceeds the runtime.provider.max_body_mb guard" );
        reply->deleteLater();
        throw std::runtime_error( "provider response exceeds the runtime.provider.max_body_mb "
                                  "guard (output invalid)" );
      }
      if ( !reply->isFinished() )
      {
        reply->abort();
        recordFailure( "no response from provider: request timed out" );
        reply->deleteLater();
        throw std::runtime_error( "no response from provider: request timed out" );
      }

      const QNetworkReply::NetworkError transportError = reply->error();
      const int statusCode =
        reply->attribute( QNetworkRequest::HttpStatusCodeAttribute ).isValid()
          ? reply->attribute( QNetworkRequest::HttpStatusCodeAttribute ).toInt()
          : 0;
      reply->deleteLater();

      if ( transportError != QNetworkReply::NoError && statusCode == 0 )
      {
        // Transport-level failure: the endpoint never answered.
        const std::string detail = transportErrorToString( transportError );
        recordFailure( "connection refused or reset: " + detail );
        throw std::runtime_error( "connection refused or reset: " + detail );
      }
      if ( statusCode < 200 || statusCode >= 300 )
      {
        std::string detail;
        const QJsonDocument doc = QJsonDocument::fromJson( body );
        if ( doc.isObject() )
          detail = doc.object().value( QStringLiteral( "error" ) ).toString().toStdString();
        recordFailure( "provider error HTTP " + std::to_string( statusCode )
                       + ( detail.empty() ? std::string() : ": " + detail ) );
        throw std::runtime_error( "provider error HTTP " + std::to_string( statusCode )
                                  + ( detail.empty() ? std::string() : ": " + detail ) );
      }
      if ( static_cast<qint64>( body.size() ) > m_maxBodyBytes )
      {
        recordFailure( "provider response exceeds the runtime.provider.max_body_mb guard" );
        throw std::runtime_error( "provider response exceeds the runtime.provider.max_body_mb "
                                  "guard (output invalid)" );
      }

      QJsonParseError parseError{};
      const QJsonDocument doc = QJsonDocument::fromJson( body, &parseError );
      if ( parseError.error != QJsonParseError::NoError || !doc.isObject() )
      {
        recordFailure( "provider response is not valid JSON (output invalid)" );
        throw std::runtime_error( "provider response is not valid JSON (output invalid)" );
      }
      const QJsonObject response = doc.object();
      try
      {
        checkWireProtocol( response );
        auto outputs = decodeInferOutputs( response.value( QStringLiteral( "outputs" ) ).toArray() );
        m_forwards.fetch_add( 1, std::memory_order_relaxed );
        return outputs;
      }
      catch ( const std::exception &e )
      {
        recordFailure( e.what() );
        throw;
      }
    }

  public:
    bool supportsMultiInput() const override { return true; }

    /// Historical cv::Mat fast path (bridges through the named surface).
    cv::Mat infer( const cv::Mat &nchwBlob ) override
    {
      auto outs =
        inferNamed( { NamedTensor{ std::string(), TensorBlob::fromMat( nchwBlob ) } }, {} );
      if ( outs.empty() || outs.front().second.rank() != 4 )
        throw std::runtime_error( "provider output is not rank-4 (the cv::Mat path carries "
                                  "rank-4; use inferNamed)" );
      return outs.front().second.toMat();
    }

    ProviderCapabilities capabilities() const override
    {
      ProviderCapabilities caps;
      caps.multiInput = true;
      caps.namedBind = true;
      caps.maxRank = 6;
      caps.batch = true;
      caps.cancelInForward = false; // only between requests
      caps.inputDtypes = { "float32", "float64", "int32", "int64", "uint8", "int8" };
      caps.outputDtypes = { "float32", "float64", "int32", "int64", "uint8", "int8" };
      return caps;
    }

    void requestCancel() override { m_cancelRequested.store( true, std::memory_order_relaxed ); }
    void clearCancel() override { m_cancelRequested.store( false, std::memory_order_relaxed ); }

    SessionHealth health() const override
    {
      SessionHealth health;
      health.ok = !m_cancelRequested.load( std::memory_order_relaxed );
      health.forwardsCompleted = m_forwards.load( std::memory_order_relaxed );
      health.failures = m_failures.load( std::memory_order_relaxed );
      std::lock_guard<std::mutex> lock( m_healthMutex );
      health.lastError = m_lastError;
      return health;
    }

    SessionMemoryEstimate memoryEstimate() const override
    {
      // The weights live on the service; a locally present artifact (digest
      // anchor) is the only honest number, the working set is unknown.
      SessionMemoryEstimate estimate;
      const QFileInfo info( QString::fromStdString( m_artifact ) );
      if ( info.exists() && info.isFile() )
        estimate.weightsMb = static_cast<int>( ( info.size() + ( 1 << 20 ) - 1 ) >> 20 );
      return estimate;
    }

  private:
    static const char *transportErrorToString( QNetworkReply::NetworkError error )
    {
      switch ( error )
      {
        case QNetworkReply::ConnectionRefusedError: return "connection refused";
        case QNetworkReply::RemoteHostClosedError: return "remote host closed the connection";
        case QNetworkReply::HostNotFoundError: return "host not found";
        case QNetworkReply::TimeoutError: return "request timed out";
        case QNetworkReply::OperationCanceledError: return "request aborted";
        default: return "transport failure";
      }
    }

    void recordFailure( const std::string &what )
    {
      m_failures.fetch_add( 1, std::memory_order_relaxed );
      std::lock_guard<std::mutex> lock( m_healthMutex );
      m_lastError = what;
    }

    std::string m_endpoint;
    std::string m_artifact;
    std::string m_digest;
    int m_timeoutMs = 30000;
    qint64 m_maxBodyBytes = 256 * 1024 * 1024;
    // Lazily started dispatcher thread for callers without a Qt event
    // dispatcher (JobEngine workers): the session owns the routing the
    // historical contract only claimed existed.
    std::once_flag m_dispatcherOnce;
    std::unique_ptr<QThread> m_dispatcherThread;
    QObject *m_dispatcherContext = nullptr; // lives on m_dispatcherThread
    std::atomic<bool> m_cancelRequested{ false };
    std::atomic<std::uint64_t> m_forwards{ 0 };
    std::atomic<std::uint64_t> m_failures{ 0 };
    mutable std::mutex m_healthMutex;
    std::string m_lastError;
};

ModelRuntimePtr makeHttpRuntime( const ModelInfo &model, const ModelHardwareCapabilities &,
                                 std::string *errorMessage )
{
  if ( model.runtime.provider.url.empty() )
  {
    if ( errorMessage )
      *errorMessage = "framework 'http' requires runtime.provider.url";
    return nullptr;
  }
  return std::make_shared<HttpRuntimeSession>( model.runtime.provider.url,
                                               model.resolvedArtifactPath, model.contentDigest,
                                               model.runtime.provider.timeoutMs,
                                               model.runtime.provider.maxBodyMb );
}

const char *kHttpUnavailable = "";

} // namespace

bool httpProviderAvailable()
{
  return true;
}

void registerHttpProvider( ModelRuntimeRegistry &registry )
{
  // R30-T02 (WP03): the factory pins url/timeout/max-body into the session,
  // so exactly these fields form the loading-contract identity — two models
  // with identical bytes at different endpoints (or limits) must never share
  // a cached session. The URL enters the identity WITHOUT userinfo so the
  // ledger/observability surface never sees credentials.
  ProviderTraits traits;
  traits.loadContractIdentity = []( const ModelInfo &model ) {
    QUrl url( QString::fromStdString( model.runtime.provider.url ) );
    if ( url.isValid() && !url.userInfo().isEmpty() )
    {
      // The PLAINTEXT credentials never enter the identity (the ledger and
      // observability surfaces must not leak them), but two endpoints that
      // differ ONLY in userinfo are different authorities: stripping the
      // userinfo outright made them share one cached session, so the second
      // model's requests carried the first model's credentials. Fold in an
      // irreversible hash of the userinfo instead — distinguishing without
      // disclosing.
      const QString userinfoFingerprint =
        QString::number( qHash( url.userInfo() ), 16 );
      url.setUserInfo( QString() );
      return url.toString().toStdString() + "|u:" + userinfoFingerprint.toStdString()
             + "|t:" + std::to_string( model.runtime.provider.timeoutMs )
             + "|b:" + std::to_string( model.runtime.provider.maxBodyMb );
    }
    return model.runtime.provider.url + "|t:" + std::to_string( model.runtime.provider.timeoutMs )
           + "|b:" + std::to_string( model.runtime.provider.maxBodyMb );
  };
  registry.registerProvider( "http", makeHttpRuntime, traits );
}

std::string httpProviderUnavailableReason()
{
  return kHttpUnavailable;
}

#else // !SICNU_WITH_HTTP_PROVIDER

bool httpProviderAvailable()
{
  return false;
}

void registerHttpProvider( ModelRuntimeRegistry & )
{
  // Graceful degradation: models declaring framework "http" surface
  // runtime_unavailable with the reason below.
}

std::string httpProviderUnavailableReason()
{
  return "this build was compiled without Qt6::Network — the HTTP inference "
         "provider is unavailable";
}

#endif

} // namespace sicnu::operators::runtime
