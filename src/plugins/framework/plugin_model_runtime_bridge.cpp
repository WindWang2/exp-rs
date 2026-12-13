/***************************************************************************
 * src/plugins/framework/plugin_model_runtime_bridge.cpp
 ***************************************************************************/
#include "plugin_model_runtime_bridge.h"

#include "plugin_execution_barrier.h"

#include "operators/runtime/model_runtime.h"
#include "exprs/plugin_registry.h"

#include <cstring>
#include <limits>
#include <map>
#include <mutex>

namespace sicnu::plugins {

namespace {

std::mutex &factoryMutex()
{
    static std::mutex instance;
    return instance;
}

struct StoredFactory
{
    std::string pluginId;
    exprs::PluginModelRuntimeFactoryV1 factory;
};

std::map<std::string, StoredFactory> &storedFactories()
{
    static std::map<std::string, StoredFactory> instance;
    return instance;
}

#if defined( SICNU_HAS_OPENCV )
/// Adapter: exprs::IPluginModelRuntimeV1 -> sicnu::operators::runtime::IModelRuntime.
class PluginModelRuntimeAdapter : public sicnu::operators::runtime::IModelRuntime
{
public:
    PluginModelRuntimeAdapter( std::string framework, std::string artifactPath,
                               std::string pluginId,
                               std::unique_ptr<exprs::IPluginModelRuntimeV1> runtime )
        : mFramework( std::move( framework ) )
        , mArtifactPath( std::move( artifactPath ) )
        , mPluginId( std::move( pluginId ) )
        , mGeneration( PluginExecutionBarrier::instance().generation( mPluginId ) )
        , mBackendName( runtime->backendName() )
        , mDeviceName( runtime->deviceName() )
        , mOutputTensorNames( runtime->outputTensorNames() )
        , mRuntime( std::move( runtime ) )
    {
    }

    ~PluginModelRuntimeAdapter() override
    {
        // If the owning plugin unloaded while a caller still held this
        // session, mRuntime points into unmapped code: deliberately leak
        // the plugin-owned object (bounded by the session cache) instead of
        // running its destructor after dlclose.
        if ( mRuntime && PluginExecutionBarrier::instance().generation( mPluginId ) != mGeneration )
            (void) mRuntime.release();
    }

    std::string framework() const override { return mFramework; }
    // Snapshotted at construction: these dispatch into plugin code, and the
    // registry may call them after the plugin unloaded (cached session,
    // P0 review finding) — the raw pointer must never be touched here.
    std::string backendName() const override { return mBackendName; }
    std::string deviceName() const override { return mDeviceName; }
    std::string artifactPath() const override { return mArtifactPath; }

    cv::Mat infer( const cv::Mat &nchwBlob ) override
    {
        return infer( nchwBlob, {} );
    }

    cv::Mat infer( const cv::Mat &nchwBlob, const std::string &outputName ) override
    {
        // Completion 13/15 — forward-serialization enforcement. The
        // IModelRuntime contract (model_runtime.h: "hands out shared_ptr
        // sessions that are safe to use from any thread — implementations
        // serialize forward passes internally"; the runtime-architecture
        // doc names the same contract) is kept HERE at the host-side gate
        // between the registry pool and plugin code: plugin infer()
        // implementations are not required to be re-entrant, and a shared
        // cached session can be driven from several operator threads at
        // once. One mutex per adapter — the same idiom as the built-in
        // OpenCV DNN provider — instead of scattering locks into callers.
        std::lock_guard<std::mutex> inferLock( m_inferMutex );

        // Execution barrier (#747): the runtime object lives in plugin code.
        // A failed acquisition means the plugin is draining/unloaded — the
        // raw pointer must not be touched.
        PluginExecutionBarrier::LeasePtr lease;
        if ( !mPluginId.empty() )
        {
            // Generation guard: this adapter holds raw plugin memory from
            // its creation. After an unload the barrier reopens for reloads
            // (operators resolve fresh code), but THIS pointer stays dangling
            // — refuse on any generation change, not just closed entries.
            if ( PluginExecutionBarrier::instance().generation( mPluginId ) != mGeneration )
                throw std::runtime_error( "model runtime session was created by a previous "
                                          "load of plugin '" + mPluginId
                                          + "' and is no longer usable; re-acquire the model" );
            lease = PluginExecutionBarrier::instance().acquire( mPluginId );
            if ( !lease )
                throw std::runtime_error( "model runtime plugin '" + mPluginId
                                          + "' is unloading or was unloaded" );
        }
        if ( nchwBlob.dims > 4 )
            throw std::runtime_error( "model runtime bridge: input tensors with more than four "
                                      "dimensions are not supported by the NCHW plugin ABI" );
        exprs::PluginTensorV1 input;
        input.batch = nchwBlob.dims >= 4 ? nchwBlob.size[0] : 1;
        input.channels = nchwBlob.dims >= 4 ? nchwBlob.size[1]
                                            : ( nchwBlob.channels() > 0 ? nchwBlob.channels() : 1 );
        input.rows = nchwBlob.dims >= 4 ? nchwBlob.size[2] : nchwBlob.rows;
        input.cols = nchwBlob.dims >= 4 ? nchwBlob.size[3] : nchwBlob.cols;
        if ( input.batch <= 0 || input.channels <= 0 || input.rows <= 0 || input.cols <= 0 )
            throw std::runtime_error( "model runtime bridge: input tensor has a non-positive "
                                      "dimension" );
        size_t total = static_cast<size_t>( input.batch );
        for ( const int dimension : { input.channels, input.rows, input.cols } )
        {
            const size_t factor = static_cast<size_t>( dimension );
            if ( total > std::numeric_limits<size_t>::max() / factor )
                throw std::runtime_error( "model runtime bridge: input tensor shape overflows "
                                          "the element count" );
            total *= factor;
        }
        if ( nchwBlob.total() != total )
            throw std::runtime_error( "model runtime bridge: input Mat element count does not "
                                      "match its projected NCHW shape" );
        // ptr<float>() walks one contiguous plane: a non-continuous Mat (ROI,
        // sliced column range) must be materialized before the memcpy, or the
        // bridge reads past the planeload it was handed.
        if ( nchwBlob.type() == CV_32F )
        {
            if ( !nchwBlob.isContinuous() )
            {
                const cv::Mat contiguous = nchwBlob.clone();
                input.data.resize( total );
                std::memcpy( input.data.data(), contiguous.ptr<float>(), total * sizeof( float ) );
            }
            else
            {
                input.data.resize( total );
                std::memcpy( input.data.data(), nchwBlob.ptr<float>(), total * sizeof( float ) );
            }
        }
        else
        {
            cv::Mat converted;
            nchwBlob.convertTo( converted, CV_32F );
            if ( !converted.isContinuous() )
                converted = converted.clone();
            input.data.resize( total );
            std::memcpy( input.data.data(), converted.ptr<float>(), total * sizeof( float ) );
        }

        const exprs::PluginInferenceResultV1 result = mRuntime->infer( input, outputName );
        if ( !result.success )
            throw std::runtime_error( result.error );
        const exprs::PluginTensorV1 &out = result.output;
        if ( out.batch <= 0 || out.channels <= 0 || out.rows <= 0 || out.cols <= 0 )
            throw std::runtime_error( "model runtime bridge: plugin returned a tensor with a "
                                      "non-positive dimension" );
        // The header may only be trusted after the buffer proves it holds the
        // declared element count; a hostile/buggy worker returning a short
        // vector used to be read out of bounds by the Mat clone.
        size_t outTotal = static_cast<size_t>( out.batch );
        for ( const int dimension : { out.channels, out.rows, out.cols } )
        {
            const size_t factor = static_cast<size_t>( dimension );
            if ( outTotal > std::numeric_limits<size_t>::max() / factor )
                throw std::runtime_error( "model runtime bridge: plugin output shape overflows "
                                          "the element count" );
            outTotal *= factor;
        }
        if ( out.data.size() != outTotal )
            throw std::runtime_error( "model runtime bridge: plugin returned " +
                                      std::to_string( out.data.size() ) + " values for a " +
                                      std::to_string( outTotal ) + "-element tensor" );
        const int outDims[4] = { out.batch, out.channels, out.rows, out.cols };
        cv::Mat output( 4, outDims, CV_32F, const_cast<float *>( out.data.data() ) );
        return output.clone();
    }

    std::vector<std::string> outputTensorNames() const override { return mOutputTensorNames; }

private:
    std::string mFramework;
    std::string mArtifactPath;
    std::string mPluginId;
    unsigned long long mGeneration = 0;
    std::string mBackendName;
    std::string mDeviceName;
    std::vector<std::string> mOutputTensorNames;
    std::unique_ptr<exprs::IPluginModelRuntimeV1> mRuntime;
    // Serializes forward passes through the plugin implementation (the
    // documented IModelRuntime session contract, enforced at the bridge).
    std::mutex m_inferMutex;
};
#endif

} // namespace

bool storePluginModelRuntimeFactory( const std::string &framework, const std::string &pluginId,
                                     exprs::PluginModelRuntimeFactoryV1 factory )
{
    if ( framework.empty() || pluginId.empty() )
        return false;
    std::lock_guard<std::mutex> lock( factoryMutex() );
    const auto existing = storedFactories().find( framework );
    if ( existing != storedFactories().end() && existing->second.pluginId != pluginId )
        return false; // first owner keeps the framework's execution code
    storedFactories()[framework] = StoredFactory{ pluginId, std::move( factory ) };
    return true;
}

void clearPluginModelRuntimeFactory( const std::string &framework )
{
    std::lock_guard<std::mutex> lock( factoryMutex() );
    storedFactories().erase( framework );
}

exprs::PluginModelRuntimeFactoryV1 pluginModelRuntimeFactoryFor( const std::string &framework )
{
    std::lock_guard<std::mutex> lock( factoryMutex() );
    auto iterator = storedFactories().find( framework );
    return iterator != storedFactories().end() ? iterator->second.factory
                                               : exprs::PluginModelRuntimeFactoryV1();
}

#if defined( SICNU_HAS_OPENCV )
bool registerPluginModelRuntime( const std::string &framework, const std::string &pluginId )
{
    sicnu::operators::runtime::ModelRuntimeRegistry::instance().registerProvider(
        framework,
        [framework, pluginId]( const sicnu::operators::ModelInfo &model,
                               const sicnu::operators::runtime::ModelHardwareCapabilities &hw,
                               std::string *errorMessage )
            -> sicnu::operators::runtime::ModelRuntimePtr {
            (void)hw;
            // The bridge contract is lazy acquisition: model runtime use is
            // a first-use of the plugin contribution, so bootstrap-only
            // CLI/headless flows load the plugin here before looking for the
            // factory its registration phase stores.
            if ( !pluginId.empty()
                 && !exprs::PluginRegistry::instance().ensureLoaded( pluginId ) )
            {
                if ( errorMessage )
                    *errorMessage = "model runtime plugin '" + pluginId + "' could not be loaded";
                return nullptr;
            }
            exprs::PluginModelRuntimeFactoryV1 factory;
            {
                std::lock_guard<std::mutex> lock( factoryMutex() );
                auto iterator = storedFactories().find( framework );
                if ( iterator == storedFactories().end() )
                {
                    if ( errorMessage )
                        *errorMessage = "plugin runtime '" + framework
                                        + "' has no loaded plugin backend";
                    return nullptr;
                }
                factory = iterator->second.factory;
            }
            if ( !factory )
            {
                if ( errorMessage )
                    *errorMessage = "plugin runtime factory unavailable";
                return nullptr;
            }
            // Execution barrier (#747): refuse instead of entering plugin
            // code while the owning plugin drains or after it unloaded.
            PluginExecutionBarrier::LeasePtr lease;
            if ( !pluginId.empty() )
            {
                lease = PluginExecutionBarrier::instance().acquire( pluginId );
                if ( !lease )
                {
                    if ( errorMessage )
                        *errorMessage = "model runtime plugin '" + pluginId
                                        + "' is unloading or was unloaded";
                    return nullptr;
                }
            }
            exprs::PluginModelRequestV1 request;
            request.modelName = model.name;
            request.artifactPath = !model.resolvedArtifactPath.empty() ? model.resolvedArtifactPath
                                              : model.artifact.path;
            request.manifest = model.toJson();
            request.gpuRequested = hw.cudaAvailable;
            std::string error;
            exprs::PluginModelRuntimePtrV1 runtime = factory( request, error );
            if ( !runtime )
            {
                if ( errorMessage )
                    *errorMessage = error.empty() ? "plugin runtime factory failed" : error;
                return nullptr;
            }
            return std::make_shared<PluginModelRuntimeAdapter>( framework, model.artifact.path,
                                                                pluginId,
                                                                std::move( runtime ) );
        } );
    (void)pluginId;
    return true;
}
#endif

} // namespace sicnu::plugins
