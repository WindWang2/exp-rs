// src/operators/runtime/http_provider.cpp — HTTP provider implementation.
// Dispatch goes through geospatial httpFetch (redirectGuard + DNS pinning)
// so inference shares the same egress choke point as STAC/GDAL remotes.
// The #ifdef keeps the no-Network build honest: framework "http" stays
// catalog-visible but surfaces runtime_unavailable.
#include "operators/runtime/http_provider.h"

#include "geospatial/common.h"
#include "geospatial/remote/http_fetch.h"
#include "geospatial/remote/offline_gate.h"
#include "operators/runtime/model_runtime.h"
#include "operators/runtime/provider_wire.h"

#include <QFileInfo>
#include <QJsonDocument>
#include <QUrl>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cctype>
#include <cstdlib>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>

namespace sicnu::operators::runtime {

#ifdef SICNU_WITH_HTTP_PROVIDER

namespace {

/// SICNU_HTTP_ALLOW_PRIVATE mirrors SICNU_STAC_ALLOW_PRIVATE / SICNU_COG_ALLOW_PRIVATE:
/// loopback fixtures opt in explicitly; production leaves the flag unset so
/// private/loopback/link-local/cloud-metadata endpoints are fail-closed.
bool httpAllowPrivateFromEnv()
{
  const char *raw = std::getenv( "SICNU_HTTP_ALLOW_PRIVATE" );
  if ( raw == nullptr )
    return false;
  std::string value;
  for ( const char *c = raw; *c; ++c )
  {
    if ( *c == ' ' || *c == '\t' )
      continue;
    value += static_cast<char>( std::tolower( static_cast<unsigned char>( *c ) ) );
  }
  return value == "1" || value == "true" || value == "yes" || value == "on";
}

/// Empty = allowed. Non-empty = typed refusal reason (stable UI/test text).
std::string httpInferenceEgressError( const std::string &url )
{
  if ( httpAllowPrivateFromEnv() )
    return {};
  if ( sicnu::geo::offline::isPrivateHost( url ) )
    return "Private / loopback / link-local HTTP inference endpoints are blocked "
           "(set SICNU_HTTP_ALLOW_PRIVATE=1 to allow)";
  return {};
}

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

      // Offline + private-network egress (OCR-D-001): refuse before any
      // socket opens. Dispatch then goes through geospatial httpFetch so
      // redirects share the same choke point (redirectGuard + DNS pin).
      if ( sicnu::geo::offline::enabled() )
        throw std::runtime_error( sicnu::geo::offline::refusalMessage( m_endpoint ) );
      if ( const std::string egress = httpInferenceEgressError( m_endpoint ); !egress.empty() )
      {
        recordFailure( egress );
        throw std::runtime_error( egress );
      }

      const QJsonObject request = encodeInferRequest( inputs, outputNames, m_artifact, m_digest );
      const QByteArray payload = QJsonDocument( request ).toJson( QJsonDocument::Compact );

      sicnu::geo::HttpFetchOptions fetchOptions;
      // Whole-request budget: convert ms → seconds (ceil, at least 1).
      fetchOptions.timeoutSeconds = std::max( 1, ( m_timeoutMs + 999 ) / 1000 );
      fetchOptions.connectTimeoutSeconds = std::min( 5, fetchOptions.timeoutSeconds );
      fetchOptions.maxRetries = 0; // inference is not an idempotent probe
      fetchOptions.maxResponseBytes = static_cast<std::uintmax_t>( m_maxBodyBytes );
      fetchOptions.headers.push_back( "Content-Type: application/json" );
      fetchOptions.postBody.assign( payload.constData(), static_cast<size_t>( payload.size() ) );
      fetchOptions.redirectGuard = []( const std::string &hopUrl ) {
        return httpInferenceEgressError( hopUrl );
      };

      sicnu::geo::HttpFetchResult fetch;
      try
      {
        fetch = sicnu::geo::httpFetchStatus( m_endpoint, fetchOptions );
      }
      catch ( const sicnu::geo::GeoError &error )
      {
        const std::string detail = error.what();
        recordFailure( detail );
        throw std::runtime_error( detail );
      }

      if ( fetch.sizeGuardHit || fetch.truncated
           || static_cast<qint64>( fetch.body.size() ) > m_maxBodyBytes )
      {
        recordFailure( "provider response exceeds the runtime.provider.max_body_mb guard" );
        throw std::runtime_error( "provider response exceeds the runtime.provider.max_body_mb "
                                  "guard (output invalid)" );
      }
      if ( !fetch.reachedServer && fetch.httpStatus == 0 )
      {
        recordFailure( "connection refused or reset: transport failure" );
        throw std::runtime_error( "connection refused or reset: transport failure" );
      }
      const int statusCode = fetch.httpStatus;
      const QByteArray body( reinterpret_cast<const char *>( fetch.body.data() ),
                             static_cast<int>( fetch.body.size() ) );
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
  if ( const std::string egress = httpInferenceEgressError( model.runtime.provider.url );
       !egress.empty() )
  {
    if ( errorMessage )
      *errorMessage = egress;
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
      url.setUserInfo( QString() );
      return url.toString().toStdString() + "|t:" + std::to_string( model.runtime.provider.timeoutMs )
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
