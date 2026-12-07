// src/operators/runtime/opencv_dnn_runtime.cpp
#include "operators/runtime/opencv_dnn_runtime.h"

#include <QFile>
#include <QFileInfo>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace sicnu::operators::runtime {

OpenCvDnnRuntime::OpenCvDnnRuntime( std::string artifactPath, bool modelWantsGpu,
                                    const ModelHardwareCapabilities &hw )
    : m_artifactPath( std::move( artifactPath ) ), m_modelWantsGpu( modelWantsGpu ), m_hw( hw )
{
}

bool OpenCvDnnRuntime::load( std::string *errorMessage )
{
  auto fail = [errorMessage]( const std::string &why ) {
    if ( errorMessage )
      *errorMessage = why;
    return false;
  };

  if ( m_artifactPath.empty() )
    return fail( "no artifact path to load" );
  if ( !QFile::exists( QString::fromStdString( m_artifactPath ) ) )
    return fail( "model artifact not found: " + m_artifactPath );

  try
  {
    m_net = cv::dnn::readNetFromONNX( m_artifactPath );
  }
  catch ( const cv::Exception &e )
  {
    return fail( std::string( "failed to load ONNX model: " ) + e.what() );
  }
  if ( m_net.empty() )
    return fail( "loaded model is empty: " + m_artifactPath );

  // Backend/target selection - the honest version of the manifest's gpu flag:
  // CUDA only when the model wants it AND the OpenCV build offers it. The
  // VRAM budget demotion happens in ModelRuntimeRegistry::acquire (with
  // cpu_fallback enabled, readiness deliberately skips the VRAM check, so
  // the runtime owns the demotion - #646).
  const bool useCuda = m_modelWantsGpu && m_hw.cudaAvailable;
  if ( useCuda )
  {
    m_net.setPreferableBackend( cv::dnn::DNN_BACKEND_CUDA );
    m_net.setPreferableTarget( cv::dnn::DNN_TARGET_CUDA );
    m_deviceName = "cuda";
  }
  else
  {
    m_net.setPreferableBackend( cv::dnn::DNN_BACKEND_OPENCV );
    m_net.setPreferableTarget( cv::dnn::DNN_TARGET_CPU );
    m_deviceName = "cpu";
  }

  m_loaded.store( true, std::memory_order_release );
  return true;
}

cv::Mat OpenCvDnnRuntime::infer( const cv::Mat &nchwBlob )
{
  return infer( nchwBlob, std::string() );
}

cv::Mat OpenCvDnnRuntime::infer( const cv::Mat &nchwBlob, const std::string &outputName )
{
  if ( !m_loaded.load( std::memory_order_acquire ) )
    throw std::runtime_error( "runtime session is not loaded" );
  if ( nchwBlob.empty() || nchwBlob.dims != 4 )
    throw std::runtime_error( "inference input must be a 4-D NCHW blob" );
  if ( nchwBlob.type() != CV_32F )
    throw std::runtime_error( "inference input must be float32 (capabilities() declares "
                              "input_dtypes float32 only), got cv depth "
                              + std::to_string( CV_MAT_DEPTH( nchwBlob.type() ) ) );
  if ( m_cancelRequested.load( std::memory_order_relaxed ) )
    throw std::runtime_error( "inference canceled before the forward pass" );

  const auto started = std::chrono::steady_clock::now();
  cv::Mat output;
  try
  {
    // cv::dnn::Net permits one forward pass at a time per instance; serialize
    // so a cached session is safe to share across TaskCenter workers.
    std::lock_guard<std::mutex> lock( m_inferMutex );
    // Re-check after acquiring the lock: a cancel may have landed while this
    // caller waited for an in-flight forward.
    if ( m_cancelRequested.load( std::memory_order_relaxed ) )
      throw std::runtime_error( "inference canceled before the forward pass" );
    m_net.setInput( nchwBlob );
    output = outputName.empty() ? m_net.forward() : m_net.forward( outputName );
    // forward() returns a header onto the net's internal output blob: the next
    // forward() overwrites it. Detach WHILE THE LOCK IS STILL HELD — cloning
    // after the try block let the next worker's forward on this shared cached
    // session tear the buffer under the clone (inferMulti detaches under the
    // lock for the same reason; one tile-sized copy, negligible next to the
    // forward pass itself).
    output = output.clone();
  }
  catch ( const cv::Exception &e )
  {
    {
      std::lock_guard<std::mutex> healthLock( m_healthMutex );
      m_lastError = e.what();
    }
    m_failures.fetch_add( 1, std::memory_order_relaxed );
    throw std::runtime_error( std::string( "forward pass failed: " ) + e.what() );
  }
  if ( output.empty() )
  {
    {
      std::lock_guard<std::mutex> healthLock( m_healthMutex );
      m_lastError = "inference produced an empty output";
    }
    m_failures.fetch_add( 1, std::memory_order_relaxed );
    throw std::runtime_error( "inference produced an empty output" );
  }
  {
    std::lock_guard<std::mutex> healthLock( m_healthMutex );
    m_lastForwardMs = std::chrono::duration<double, std::milli>(
                        std::chrono::steady_clock::now() - started )
                        .count();
    m_lastError.clear();
  }
  m_forwards.fetch_add( 1, std::memory_order_relaxed );
  return output;
}

std::vector<cv::Mat> OpenCvDnnRuntime::inferMulti( const std::vector<NamedBlob> &namedBlobs )
{
  if ( !m_loaded.load( std::memory_order_acquire ) )
    throw std::runtime_error( "runtime session is not loaded" );
  if ( namedBlobs.empty() )
    throw std::runtime_error( "multi-input inference needs at least one input blob" );
  if ( m_cancelRequested.load( std::memory_order_relaxed ) )
    throw std::runtime_error( "inference canceled before the forward pass" );
  for ( const NamedBlob &nb : namedBlobs )
  {
    if ( nb.second.empty() || nb.second.dims != 4 )
      throw std::runtime_error( "multi-input inference blobs must be 4-D NCHW (input '" +
                                nb.first + "')" );
    if ( nb.second.type() != CV_32F )
      throw std::runtime_error( "multi-input inference blobs must be float32 (input '" + nb.first
                                + "', capabilities() declares input_dtypes float32 only)" );
  }

  const auto started = std::chrono::steady_clock::now();
  std::lock_guard<std::mutex> lock( m_inferMutex );
  // Re-check after acquiring the lock: a cancel may have landed while this
  // caller waited for an in-flight forward (infer() does the same).
  if ( m_cancelRequested.load( std::memory_order_relaxed ) )
    throw std::runtime_error( "inference canceled before the forward pass" );
  std::vector<cv::Mat> outputs;
  try
  {
    // setInput() lives INSIDE the try: an unknown blob name (or an
    // unconvertible depth) throws cv::Exception too, and the interface
    // contract is std::runtime_error-derived failures only.
    for ( const NamedBlob &nb : namedBlobs )
    {
      if ( nb.first.empty() )
        m_net.setInput( nb.second );
      else
        m_net.setInput( nb.second, nb.first );
    }
    m_net.forward( outputs, m_net.getUnconnectedOutLayersNames() );
  }
  catch ( const cv::Exception &e )
  {
    {
      std::lock_guard<std::mutex> healthLock( m_healthMutex );
      m_lastError = e.what();
    }
    m_failures.fetch_add( 1, std::memory_order_relaxed );
    throw std::runtime_error( std::string( "multi-input forward pass failed: " ) + e.what() );
  }
  outputs.erase( std::remove_if( outputs.begin(), outputs.end(),
                                 []( const cv::Mat &m ) { return m.empty(); } ),
                 outputs.end() );
  if ( outputs.empty() )
  {
    {
      std::lock_guard<std::mutex> healthLock( m_healthMutex );
      m_lastError = "multi-input inference produced no usable output";
    }
    m_failures.fetch_add( 1, std::memory_order_relaxed );
    throw std::runtime_error( "multi-input inference produced no usable output" );
  }
  // forward() returns headers onto the net's internal output blobs: the next
  // forward() overwrites them. The lock releases on return — a second worker
  // sharing this cached session would tear the buffers under the first
  // caller's feet. Detach each plane while the lock is still held (same
  // reasoning as infer()'s clone, one tile-sized copy each).
  for ( cv::Mat &m : outputs )
    m = m.clone();
  {
    std::lock_guard<std::mutex> healthLock( m_healthMutex );
    m_lastForwardMs = std::chrono::duration<double, std::milli>(
                        std::chrono::steady_clock::now() - started )
                        .count();
    m_lastError.clear();
  }
  m_forwards.fetch_add( 1, std::memory_order_relaxed );
  return outputs;
}

std::vector<NamedTensor> OpenCvDnnRuntime::inferNamed(
  const std::vector<NamedTensor> &inputs, const std::vector<std::string> &outputNames )
{
  if ( !m_loaded.load( std::memory_order_acquire ) )
    throw std::runtime_error( "runtime session is not loaded" );
  if ( inputs.empty() )
    throw std::runtime_error( "inferNamed needs at least one input tensor" );

  auto toBlob = []( const NamedTensor &nt ) {
    cv::Mat mat;
    try
    {
      mat = nt.second.toMat();
    }
    catch ( const std::exception &e )
    {
      throw std::runtime_error( std::string( "input '" )
                                + ( nt.first.empty() ? "<default>" : nt.first )
                                + "' cannot cross the cv::dnn bridge: " + e.what() );
    }
    if ( mat.dims != 4 || mat.type() != CV_32F )
      throw std::runtime_error( "input '" + ( nt.first.empty() ? std::string( "<default>" )
                                                               : nt.first )
                                + "' must be a rank-4 float32 NCHW tensor" );
    return mat;
  };

  // No requested heads: keep the historical graph-order contract.
  if ( outputNames.empty() )
  {
    std::vector<NamedBlob> blobs;
    blobs.reserve( inputs.size() );
    for ( const NamedTensor &nt : inputs )
      blobs.push_back( NamedBlob{ nt.first, toBlob( nt ) } );
    std::vector<NamedTensor> named;
    for ( const cv::Mat &m : inferMulti( blobs ) )
      named.push_back( NamedTensor{ std::string(), TensorBlob::fromMat( m ) } );
    return named;
  }

  std::vector<cv::Mat> mats;
  mats.reserve( inputs.size() );
  for ( const NamedTensor &nt : inputs )
    mats.push_back( toBlob( nt ) );

  const auto started = std::chrono::steady_clock::now();
  std::lock_guard<std::mutex> lock( m_inferMutex );
  if ( m_cancelRequested.load( std::memory_order_relaxed ) )
    throw std::runtime_error( "inference canceled before the forward pass" );
  std::vector<cv::Mat> outputs;
  try
  {
    for ( std::size_t i = 0; i < inputs.size(); ++i )
    {
      if ( inputs[i].first.empty() )
        m_net.setInput( mats[i] );
      else
        m_net.setInput( mats[i], inputs[i].first );
    }
    std::vector<cv::String> requested;
    requested.reserve( outputNames.size() );
    for ( const std::string &name : outputNames )
      requested.emplace_back( name );
    m_net.forward( outputs, requested );
  }
  catch ( const cv::Exception &e )
  {
    {
      std::lock_guard<std::mutex> healthLock( m_healthMutex );
      m_lastError = e.what();
    }
    m_failures.fetch_add( 1, std::memory_order_relaxed );
    throw std::runtime_error( std::string( "named forward pass failed: " ) + e.what() );
  }
  // The requested head list IS the output contract: a short or empty answer
  // must not silently shift head positions.
  if ( outputs.size() != outputNames.size() )
  {
    m_failures.fetch_add( 1, std::memory_order_relaxed );
    throw std::runtime_error( "named forward returned " + std::to_string( outputs.size() )
                              + " tensors for " + std::to_string( outputNames.size() )
                              + " requested heads" );
  }
  std::vector<NamedTensor> named;
  named.reserve( outputs.size() );
  for ( std::size_t i = 0; i < outputs.size(); ++i )
  {
    if ( outputs[i].empty() )
      throw std::runtime_error( "requested head '" + outputNames[i]
                                + "' produced an empty tensor" );
    // forward() returns headers onto the net's internal blobs; detach while
    // the lock is still held (same discipline as inferMulti).
    named.push_back(
      NamedTensor{ outputNames[i], TensorBlob::fromMat( outputs[i].clone() ) } );
  }
  {
    std::lock_guard<std::mutex> healthLock( m_healthMutex );
    m_lastForwardMs = std::chrono::duration<double, std::milli>(
                        std::chrono::steady_clock::now() - started )
                        .count();
    m_lastError.clear();
  }
  m_forwards.fetch_add( 1, std::memory_order_relaxed );
  return named;
}

std::vector<std::string> OpenCvDnnRuntime::outputTensorNames() const
{
  // cv::dnn::Net is not thread-safe: serialize against concurrent forward
  // passes on the shared cached session.
  std::lock_guard<std::mutex> lock( m_inferMutex );
  std::vector<std::string> names;
  if ( !m_loaded.load( std::memory_order_acquire ) )
    return names;
  try
  {
    for ( const auto &name : m_net.getUnconnectedOutLayersNames() )
      names.push_back( name ); // cv::String == std::string
  }
  catch ( const cv::Exception & )
  {
    // Enumeration is best-effort; an empty list reads as "unknown" upstream.
  }
  return names;
}

void OpenCvDnnRuntime::warmup()
{
  if ( !m_loaded.load( std::memory_order_acquire ) )
    return;
  // Throwaway probe input. Graphs with a fixed input shape may reject it —
  // that is recorded, never fatal: warmup is an optimization, and correctness
  // must not depend on it.
  try
  {
    // 4-D NCHW probe blob (infer requires dims == 4).
    const int sizes[4] = { 1, 3, 64, 64 };
    const cv::Mat probe( 4, sizes, CV_32F, cv::Scalar( 0 ) );
    infer( probe );
  }
  catch ( const std::exception &e )
  {
    std::lock_guard<std::mutex> healthLock( m_healthMutex );
    m_lastError = std::string( "warmup skipped: " ) + e.what();
  }
}

SessionHealth OpenCvDnnRuntime::health() const
{
  SessionHealth health;
  health.ok = m_loaded.load( std::memory_order_acquire )
                    && !m_cancelRequested.load( std::memory_order_relaxed );
  health.forwardsCompleted = m_forwards.load( std::memory_order_relaxed );
  health.failures = m_failures.load( std::memory_order_relaxed );
  std::lock_guard<std::mutex> healthLock( m_healthMutex );
  health.lastForwardMs = m_lastForwardMs;
  health.lastError = m_lastError;
  return health;
}

SessionMemoryEstimate OpenCvDnnRuntime::memoryEstimate() const
{
  SessionMemoryEstimate estimate;
  const QFileInfo info( QString::fromStdString( m_artifactPath ) );
  if ( info.exists() )
  {
    constexpr double kMiB = 1024.0 * 1024.0;
    estimate.weightsMb = static_cast<int>( std::ceil( info.size() / kMiB ) );
  }
  // workingSetMb stays 0: cv::dnn exposes no allocation introspection — the
  // tile engine's O(batch × patch) estimate is the documented working-set
  // model, we do not invent numbers here.
  return estimate;
}

ProviderRuntimeDetails OpenCvDnnRuntime::providerDetails() const
{
  ProviderRuntimeDetails details;
  details.executionProvider = m_deviceName == "cuda" ? "cuda" : "cpu";
  details.runtimeVersion = CV_VERSION;
  return details;
}

} // namespace sicnu::operators::runtime
