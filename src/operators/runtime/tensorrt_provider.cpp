// src/operators/runtime/tensorrt_provider.cpp — optional TensorRT provider.
//
// Framework token "tensorrt": the artifact is a PREBUILT serialized engine
// (.engine/.plan, TRT version-locked by design — a rebuilt engine is a
// different artifact digest, which the package identity already handles).
// Execution: one float32 NCHW input binding, one float32 output binding,
// enqueueV3 + stream sync. GPU-only by nature; the resolved CUDA index from
// the device planner selects the CUDA device through the runtime's own
// device ordinal (TRT has no multi-runtime enumeration here).
//
// HONEST STATUS: this translation unit only compiles when TensorRT is
// present at configure time; on hosts without it the stub below keeps the
// typed-unavailability contract. The compiled path is capability-gated in
// the tests (SKIP with reason when the provider is absent).
#include "operators/runtime/tensorrt_provider.h"

#include "operators/framework/rs_operator_error.h"
#include "platform/portable.h"

#ifdef SICNU_WITH_TENSORRT

#include <NvInfer.h>
#include <cuda_runtime_api.h>

#include <opencv2/core.hpp>

#include <QDebug>
#include <QFileInfo>
#include <QString>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iterator>
#include <memory>
#include <mutex>
#include <vector>

namespace sicnu::operators::runtime {

namespace {

/// TRT v8+ logger sink (error/warning only — the platform logs verdicts).
class TrtLogger final : public nvinfer1::ILogger
{
  public:
    void log( Severity severity, const char *msg ) noexcept override
    {
      if ( severity >= Severity::kWARNING )
        qWarning( "tensorrt: %s", msg );
    }
};

TrtLogger &trtLogger()
{
  static TrtLogger logger;
  return logger;
}

// TRT 8 deprecates and TRT 10 removes the destroy() members — route through
// the API generation so the TU compiles on supported deployment hosts.
template<typename T>
inline void trtDelete( T *obj )
{
  if ( !obj )
    return;
#if NV_TENSORRT_MAJOR >= 10
  delete obj;
#else
  obj->destroy();
#endif
}

struct EngineDeleter
{
    void operator()( nvinfer1::ICudaEngine *e ) const { trtDelete( e ); }
    void operator()( nvinfer1::IExecutionContext *c ) const { trtDelete( c ); }
};

class TensorRtRuntime final : public IModelRuntime
{
  public:
    TensorRtRuntime( const std::string &enginePath, int cudaIndex )
      : mArtifact( enginePath ), m_cudaIndex( cudaIndex ) {}

    bool load( const std::string &enginePath, std::string *error )
    {
      // The device must be selected BEFORE createInferRuntime/deserialize:
      // deserialization allocates device-side engine state, so a late
      // cudaSetDevice put a cuda:N engine on the wrong device (multi-GPU).
      if ( cudaSetDevice( m_cudaIndex ) != cudaSuccess )
      {
        if ( error )
          *error = "cudaSetDevice failed for index " + std::to_string( m_cudaIndex );
        return false;
      }
      std::ifstream file( sicnu::portable::pathFromUtf8( enginePath ), std::ios::binary );
      if ( !file )
      {
        if ( error )
          *error = "cannot open TensorRT engine file: " + enginePath;
        return false;
      }
      std::vector<char> blob( ( std::istreambuf_iterator<char>( file ) ),
                              std::istreambuf_iterator<char>() );
      mRuntime.reset( nvinfer1::createInferRuntime( trtLogger() ) );
      if ( !mRuntime )
      {
        if ( error )
          *error = "createInferRuntime failed";
        return false;
      }
      mEngine.reset( mRuntime->deserializeCudaEngine( blob.data(), blob.size() ) );
      if ( !mEngine )
      {
        if ( error )
          *error = "deserializeCudaEngine failed (engine/plan file does not match this "
                   "TensorRT build or GPU?)";
        return false;
      }
      mContext.reset( mEngine->createExecutionContext() );
      if ( !mContext )
      {
        if ( error )
          *error = "createExecutionContext failed";
        return false;
      }
      if ( cudaStreamCreate( &mStream ) != cudaSuccess )
      {
        if ( error )
          *error = "cudaStreamCreate failed";
        return false;
      }
      mLoaded = true;
      return true;
    }

    ~TensorRtRuntime() override
    {
      if ( mStream )
        cudaStreamDestroy( mStream );
    }

    std::string framework() const override { return "tensorrt"; }
    std::string backendName() const override { return "tensorrt"; }
    std::string deviceName() const override
    {
      // TensorRT always binds a CONCRETE device index (cudaSetDevice pins it
      // at load and again per forward), so the report names that index —
      // the bare "cuda" token is the UNRESOLVED request spelling the other
      // providers only use before binding, and two sessions on cuda:0/cuda:1
      // must never read as the same device class by accident.
      return "cuda:" + std::to_string( m_cudaIndex );
    }
    std::string artifactPath() const override { return mArtifact; }

    ProviderRuntimeDetails providerDetails() const override
    {
      ProviderRuntimeDetails details;
      details.executionProvider = "tensorrt";
      details.runtimeVersion = std::to_string( NV_TENSORRT_MAJOR ) + "."
        + std::to_string( NV_TENSORRT_MINOR ) + "." + std::to_string( NV_TENSORRT_PATCH );
      return details;
    }

    cv::Mat infer( const cv::Mat &nchwBlob ) override
    {
      // The registry hands ONE cached session to any worker thread; the
      // shared IExecutionContext/stream must never run concurrently, and the
      // CUDA current device is THREAD-LOCAL — load()'s cudaSetDevice bound
      // the loading thread only. Pin both per forward (same serialization
      // contract as the ORT/OpenCV providers).
      std::lock_guard<std::mutex> lock( m_inferMutex );
      const cudaError_t devicePin = cudaSetDevice( m_cudaIndex );
      if ( devicePin != cudaSuccess )
        throw RSOperatorError( ErrorCode::RuntimeProviderFailed,
                               "TensorRT cannot pin cuda device "
                                 + std::to_string( m_cudaIndex ) );
      // Depth/dims precede the element math: a CV_8U/CV_64F blob of matching
      // ELEMENT count would memcpy 4x/0.5x the real host buffer (heap
      // overread into device memory).
      if ( nchwBlob.empty() || nchwBlob.dims != 4 || nchwBlob.type() != CV_32F )
        throw RSOperatorError( ErrorCode::InvalidInputData,
                               "TensorRT input must be a 4-D float32 NCHW blob" );
      // Single-input, single-output contract; the engine must declare both
      // bindings statically (dynamic dims are refused, never guessed). Bind
      // by I/O DIRECTION, never by index: an engine serialized with the
      // output first would otherwise swap the two buffers.
#if NV_TENSORRT_MAJOR >= 10
      const int nbBindings = mEngine->getNbIOTensors();
#else
      const int nbBindings = mEngine->getNbBindings();
#endif
      if ( nbBindings != 2 )
        throw RSOperatorError( ErrorCode::InvalidInputData,
                               "TensorRT engine must expose exactly 2 bindings (input, "
                                 "output); got "
                                 + std::to_string( nbBindings ) );
#if NV_TENSORRT_MAJOR >= 10
      int inputIndex = -1;
      int outputIndex = -1;
      for ( int i = 0; i < nbBindings; ++i )
      {
        const char *name = mEngine->getIOTensorName( static_cast<std::size_t>( i ) );
        const bool isInput = mEngine->getTensorIOMode( name ) == nvinfer1::TensorIOMode::kINPUT;
        if ( isInput && inputIndex < 0 )
          inputIndex = i;
        else if ( !isInput && outputIndex < 0 )
          outputIndex = i;
      }
      if ( inputIndex < 0 || outputIndex < 0 )
        throw RSOperatorError( ErrorCode::InvalidInputData,
                               "TensorRT engine bindings are not one input + one output" );
#else
      int inputIndex = -1;
      int outputIndex = -1;
      for ( int i = 0; i < nbBindings; ++i )
      {
        if ( mEngine->bindingIsInput( i ) && inputIndex < 0 )
          inputIndex = i;
        else if ( !mEngine->bindingIsInput( i ) && outputIndex < 0 )
          outputIndex = i;
      }
      if ( inputIndex < 0 || outputIndex < 0 )
        throw RSOperatorError( ErrorCode::InvalidInputData,
                               "TensorRT engine bindings are not one input + one output" );
#endif
      auto dimsCount = []( nvinfer1::Dims dims ) -> std::int64_t {
        std::int64_t n = 1;
        for ( int i = 0; i < dims.nbDims; ++i )
        {
          if ( dims.d[i] <= 0 )
            return -1; // dynamic dim: cannot size the transfer
          n *= dims.d[i];
        }
        return n;
      };
#if NV_TENSORRT_MAJOR >= 10
      const std::int64_t engineInputElems =
        dimsCount( mContext->getTensorShape( mEngine->getIOTensorName( static_cast<std::size_t>( inputIndex ) ) ) );
#else
      const std::int64_t engineInputElems = dimsCount( mContext->getBindingDimensions( inputIndex ) );
#endif
      const std::size_t inputElems = static_cast<std::size_t>( nchwBlob.total() ) * nchwBlob.channels();
      if ( engineInputElems != static_cast<std::int64_t>( inputElems ) )
        throw RSOperatorError( ErrorCode::InvalidInputData,
                               "fed blob size does not match the TensorRT engine input "
                               "binding (engine expects "
                                 + std::to_string( engineInputElems ) + " elements)" );
#if NV_TENSORRT_MAJOR >= 10
      const std::int64_t outputElems =
        dimsCount( mContext->getTensorShape( mEngine->getIOTensorName( static_cast<std::size_t>( outputIndex ) ) ) );
#else
      const std::int64_t outputElems = dimsCount( mContext->getBindingDimensions( outputIndex ) );
#endif
      if ( outputElems <= 0 )
        throw RSOperatorError( ErrorCode::InvalidInputData,
                               "TensorRT engine output binding has dynamic/invalid dims — "
                                 "static output shapes are required" );
      const std::size_t outputBytes = static_cast<std::size_t>( outputElems ) * sizeof( float );

      // RAII device-memory ownership: the plain cudaFree pair at the bottom
      // never ran when the output cv::Mat allocation (or anything else in
      // the readback path) threw — leaking both device buffers per failed
      // forward. The guard frees on EVERY exit, exception or not.
      struct CudaFreeGuard
      {
        void *ptr = nullptr;
        CudaFreeGuard() = default;
        ~CudaFreeGuard()
        {
          if ( ptr )
            cudaFree( ptr );
        }
        CudaFreeGuard( const CudaFreeGuard & ) = delete;
        CudaFreeGuard &operator=( const CudaFreeGuard & ) = delete;
      };
      CudaFreeGuard inputGuard;
      CudaFreeGuard outputGuard;
      if ( cudaMalloc( &inputGuard.ptr, inputElems * sizeof( float ) ) != cudaSuccess )
        throw RSOperatorError( ErrorCode::ComputationError,
                               "TensorRT cudaMalloc failed (input binding)" );
      if ( cudaMalloc( &outputGuard.ptr, outputBytes ) != cudaSuccess )
        throw RSOperatorError( ErrorCode::ComputationError,
                               "TensorRT cudaMalloc failed (output binding)" );
      void *deviceInput = inputGuard.ptr;
      void *deviceOutput = outputGuard.ptr;
      const bool copied = cudaMemcpyAsync( deviceInput, nchwBlob.ptr<const float>(),
                                           inputElems * sizeof( float ), cudaMemcpyHostToDevice,
                                           mStream )
                           == cudaSuccess;
      bool ok = false;
      if ( copied )
      {
#if NV_TENSORRT_MAJOR >= 10
        ok = mContext->setTensorAddress( mEngine->getIOTensorName( static_cast<std::size_t>( inputIndex ) ), deviceInput )
             && mContext->setTensorAddress( mEngine->getIOTensorName( static_cast<std::size_t>( outputIndex ) ), deviceOutput )
             && mContext->enqueueV3( mStream );
#else
        void *bindings[2] = { nullptr, nullptr };
        bindings[static_cast<std::size_t>( inputIndex )] = deviceInput;
        bindings[static_cast<std::size_t>( outputIndex )] = deviceOutput;
        ok = mContext->enqueueV2( bindings, mStream, nullptr );
#endif
        // EN-15-F03: enqueue returning true does not mean the stream
        // finished. A device fault on synchronize must fail the call.
        const cudaError_t syncStatus = cudaStreamSynchronize( mStream );
        ok = ok && syncStatus == cudaSuccess;
      }
      cv::Mat out;
      if ( ok )
      {
#if NV_TENSORRT_MAJOR >= 10
        nvinfer1::Dims dims = mContext->getTensorShape( mEngine->getIOTensorName( static_cast<std::size_t>( outputIndex ) ) );
#else
        nvinfer1::Dims dims = mContext->getBindingDimensions( outputIndex );
#endif
        std::vector<int> shape( dims.d, dims.d + dims.nbDims );
        out.create( static_cast<int>( shape.size() ), shape.data(), CV_32F );
        const cudaError_t readback =
          cudaMemcpy( out.ptr<float>(), deviceOutput, outputBytes, cudaMemcpyDeviceToHost );
        ok = readback == cudaSuccess;
      }
      // The guards free both device buffers here — on the success AND the
      // failure path, including the exception exits between allocate and
      // readback that the historical manual pair never reached.
      if ( !ok )
      {
        m_failures.fetch_add( 1, std::memory_order_relaxed );
        throw RSOperatorError( ErrorCode::RuntimeProviderFailed,
                               "TensorRT inference failed — see the runtime log" );
      }
      m_forwards.fetch_add( 1, std::memory_order_relaxed );
      return out;
    }

    // R15-C C05 (B9): honest health/memory reporting — the base class
    // defaults marked every healthy TensorRT session UNHEALTHY with unknown
    // weights, so provider-classified diagnostics disagreed with reality.
    SessionHealth health() const override
    {
      SessionHealth health;
      health.ok = mLoaded;
      health.forwardsCompleted = m_forwards.load( std::memory_order_relaxed );
      health.failures = m_failures.load( std::memory_order_relaxed );
      return health;
    }

    SessionMemoryEstimate memoryEstimate() const override
    {
      // Honest estimate: the serialized engine plan is known; the device
      // working set is not discoverable here — 0 = unknown, never invented.
      SessionMemoryEstimate estimate;
      const QFileInfo info( QString::fromStdString( mArtifact ) );
      if ( info.exists() && info.isFile() )
        estimate.weightsMb = static_cast<int>( ( info.size() + ( 1 << 20 ) - 1 ) >> 20 );
      return estimate;
    }

  private:
    std::string mArtifact; ///< the engine file this session loaded (R15-C C05/B8:
                           ///< was the hardcoded placeholder "tensorrt-engine",
                           ///< a fabricated identity for payload consumers)
    int m_cudaIndex = 0;
    cudaStream_t mStream = nullptr;
    std::mutex m_inferMutex;
    std::atomic<bool> mLoaded{ false };
    std::atomic<std::uint64_t> m_forwards{ 0 };
    std::atomic<std::uint64_t> m_failures{ 0 };
    std::unique_ptr<nvinfer1::IRuntime> mRuntime;
    std::unique_ptr<nvinfer1::ICudaEngine, EngineDeleter> mEngine;
    std::unique_ptr<nvinfer1::IExecutionContext, EngineDeleter> mContext;
};

ModelRuntimePtr makeTensorRtRuntime( const ModelInfo &model,
                                     const ModelHardwareCapabilities &hw,
                                     std::string *errorMessage )
{
  // TensorRT is CUDA-only: a CPU resolution must refuse instead of silently
  // executing on cuda:0 and bypassing the VRAM ledger (#2159).
  if ( !model.runtime.gpu || model.runtime.device == "cpu" )
  {
    if ( errorMessage )
      *errorMessage = "tensorrt requires a CUDA device request "
                      "(manifest runtime.gpu=true and runtime.device != cpu)";
    return nullptr;
  }
  if ( model.resolvedArtifactPath.empty() )
  {
    if ( errorMessage )
      *errorMessage = "model has no resolved artifact path";
    return nullptr;
  }
  int cudaIndex = model.runtime.resolvedCudaIndex;
  if ( cudaIndex < 0 )
    cudaIndex = 0;
  auto session = std::make_shared<TensorRtRuntime>( model.resolvedArtifactPath, cudaIndex );
  if ( !session->load( model.resolvedArtifactPath, errorMessage ) )
    return nullptr;
  ( void )hw;
  return session;
}

} // namespace

bool tensorRTProviderAvailable()
{
  return true;
}

void registerTensorRTProvider( ModelRuntimeRegistry &registry )
{
  registry.registerProvider( "tensorrt", makeTensorRtRuntime,
                             ProviderTraits{ /*maxAddressableCudaIndex*/ 63 } );
}

std::string tensorRTUnavailableReason()
{
  return {};
}

} // namespace sicnu::operators::runtime

#else // !SICNU_WITH_TENSORRT

namespace sicnu::operators::runtime
{

bool tensorRTProviderAvailable()
{
  return false;
}

void registerTensorRTProvider( ModelRuntimeRegistry & )
{
  // Graceful degradation: no TensorRT in this build. Models declaring
  // framework "tensorrt" surface runtime_unavailable (UnsupportedRuntime).
}

std::string tensorRTUnavailableReason()
{
  return "this build was compiled without TensorRT (SICNU_WITH_TENSORRT off or the "
         "dependency was not found); prebuilt engines are a GPU-deployment option — "
         "use the onnx/onnxruntime frameworks here";
}

} // namespace sicnu::operators::runtime

#endif
