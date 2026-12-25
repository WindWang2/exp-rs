// tests/test_plugin_model_bridge.cpp — completion 13/15: the in-process
// plugin model runtime bridge is the host-side implementation of the
// IModelRuntime contract ("hands out shared_ptr sessions that are safe to
// use from any thread — implementations serialize forward passes",
// model_runtime.h). This suite gives the bridge its first direct coverage:
// a fake plugin runtime that DETECTS concurrent infer() entries on the same
// session must never see an overlap, and the acquire-time refusal/generation
// semantics stay wired through the registry seam.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <atomic>
#include <chrono>
#include <memory>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include <opencv2/core.hpp>

#include "operators/framework/model_catalog.h"
#include "operators/runtime/model_runtime.h"
#include "plugins/framework/plugin_execution_barrier.h"
#include "plugins/framework/plugin_model_runtime_bridge.h"
#include "exprs/plugin_registry.h"
#include "exprs/version.h"

#include <QFile>
#include <QTemporaryDir>

using sicnu::operators::ModelInfo;
using sicnu::operators::runtime::IModelRuntime;
using sicnu::operators::runtime::ModelHardwareCapabilities;
using sicnu::operators::runtime::ModelRuntimePtr;
using sicnu::operators::runtime::ModelRuntimeRegistry;

namespace {

/// Fake plugin-side runtime (exprs::IPluginModelRuntimeV1). infer() parks a
/// marker for the duration of the forward pass; a second concurrent entry on
/// the SAME object is the contract violation this suite exists to kill.
class OverlapDetectingRuntime final : public exprs::IPluginModelRuntimeV1
{
  public:
    explicit OverlapDetectingRuntime( std::shared_ptr<std::atomic<int>> inFlight,
                                      std::shared_ptr<std::atomic<bool>> overlapped )
        : m_inFlight( std::move( inFlight ) ), m_overlapped( std::move( overlapped ) )
    {
    }

    std::string backendName() const override { return "overlap_fake"; }
    std::string deviceName() const override { return "cpu"; }
    bool load( const exprs::PluginModelRequestV1 &, std::string & ) override { return true; }

    exprs::PluginInferenceResultV1 infer( const exprs::PluginTensorV1 &input,
                                          const std::string & ) override
    {
        const int now = m_inFlight->fetch_add( 1 ) + 1;
        if ( now > 1 )
            m_overlapped->store( true );
        // Hold the window open so an unsynchronized sibling is guaranteed to
        // enter before we leave: the sleep widens the race far past scheduler
        // noise, making the RED case deterministic in practice.
        std::this_thread::sleep_for( std::chrono::milliseconds( 120 ) );
        m_inFlight->fetch_sub( 1 );

        exprs::PluginInferenceResultV1 result;
        result.success = true;
        result.output.batch = input.batch;
        result.output.channels = 1;
        result.output.rows = 1;
        result.output.cols = 1;
        result.output.data.assign( static_cast<std::size_t>( input.batch ), 1.0f );
        return result;
    }

    std::vector<std::string> outputTensorNames() const override { return { "out" }; }

  private:
    std::shared_ptr<std::atomic<int>> m_inFlight;
    std::shared_ptr<std::atomic<bool>> m_overlapped;
};

struct BridgeFixture
{
    std::shared_ptr<std::atomic<int>> inFlight = std::make_shared<std::atomic<int>>( 0 );
    std::shared_ptr<std::atomic<bool>> overlapped = std::make_shared<std::atomic<bool>>( false );

    BridgeFixture()
    {
        // registerPluginModelRuntime's factory lambda calls PluginRegistry::
        // ensureLoaded(pluginId) on first acquisition. Register a pure-manifest
        // plugin record for org.bridge.test so ensureLoaded() resolves through
        // the real registry without dlopen, and restore options on teardown.
        m_savedOptions = exprs::PluginRegistry::instance().options();
        const QString dirPath = m_pluginDir.filePath( QStringLiteral( "org.bridge.test" ) );
        REQUIRE( QDir().mkpath( dirPath ) );
        QFile manifest( dirPath + QStringLiteral( "/plugin.json" ) );
        REQUIRE( manifest.open( QIODevice::WriteOnly | QIODevice::Truncate ) );
        const std::string json =
            "{\n"
            "  \"manifest_version\": 1,\n"
            "  \"id\": \"org.bridge.test\",\n"
            "  \"name\": \"Bridge Test Plugin\",\n"
            "  \"version\": \"1.0.0\",\n"
            "  \"api_version\": \"" EXP_RS_PLUGIN_API_VERSION "\",\n"
            "  \"abi_version\": 1,\n"
            "  \"entrypoint_kind\": \"manifest\",\n"
            "  \"capabilities\": [],\n"
            "  \"permissions\": []\n"
            "}\n";
        REQUIRE( manifest.write( json.data(), static_cast<qint64>( json.size() ) )
                 == static_cast<qint64>( json.size() ) );
        manifest.close();

        exprs::PluginRegistryOptions opts = m_savedOptions;
        opts.roots.push_back( m_pluginDir.path().toStdString() );
        // Test-only plugin is not in any host allow-list (SICNU_PLUGIN_ALLOW).
        opts.policy.allowedPluginIds.clear();
        exprs::PluginRegistry::instance().configure( opts );
        const bool loadedBridge = exprs::PluginRegistry::instance().load( "org.bridge.test" );
        std::string bridgeDiagInfo;
        if ( !loadedBridge )
        {
            exprs::PluginRecord rec;
            const bool hasRec = exprs::PluginRegistry::instance().copyRecord( "org.bridge.test", rec );
            std::string firstDiag;
            if ( hasRec && !rec.diagnostics.items().empty() )
                firstDiag = rec.diagnostics.items().front().message + " @" + rec.diagnostics.items().front().field;
            std::ostringstream os;
            const exprs::PluginDiagnosticLog diagLog = exprs::PluginRegistry::instance().diagnostics();
            for ( const auto &dg : diagLog.items() )
                if ( dg.file.find( "bridge.test" ) != std::string::npos
                     || dg.message.find( "bridge" ) != std::string::npos )
                    os << "[scanDiag: " << dg.field << " " << dg.message << "] ";
            os << "hasRec=" << hasRec
               << " state=" << ( hasRec ? static_cast<int>( rec.state ) : -1 )
               << " path=" << ( hasRec ? rec.manifestPath : std::string() )
               << " diag=" << firstDiag;
            bridgeDiagInfo = os.str();
        }
        INFO( "bridge load detail: " << bridgeDiagInfo );
        REQUIRE( loadedBridge );
        REQUIRE( exprs::PluginRegistry::instance().ensureLoaded( "org.bridge.test" ) );

        sicnu::plugins::storePluginModelRuntimeFactory(
            "bridgefw", "org.bridge.test",
            [ this ]( const exprs::PluginModelRequestV1 &, std::string & )
                -> exprs::PluginModelRuntimePtrV1 {
                auto runtime = std::make_unique<OverlapDetectingRuntime>( inFlight, overlapped );
                runtime->load( exprs::PluginModelRequestV1{}, scratch );
                return runtime;
            } );
        REQUIRE( sicnu::plugins::registerPluginModelRuntime( "bridgefw", "org.bridge.test" ) );
    }

    ~BridgeFixture()
    {
        ModelRuntimeRegistry::instance().releaseAll();
        sicnu::plugins::clearPluginModelRuntimeFactory( "bridgefw" );
        exprs::PluginRegistry::instance().unload( "org.bridge.test" );
        exprs::PluginRegistry::instance().configure( m_savedOptions );
    }

    /// One shared session acquired through the REAL registry seam (the same
    /// path runModelInference and the ensembles use). The artifact file must
    /// exist: the session cache key digests its bytes.
    ModelRuntimePtr acquireSession( const QTemporaryDir &dir )
    {
        ModelInfo model;
        model.name = "bridge-model";
        model.task = "segmentation";
        model.framework = "bridgefw";
        model.readiness = sicnu::operators::ModelReadiness::Ready;
        model.tiling.tileSize = 16;
        model.output.classes = { "a", "b" };
        const QString artifact = dir.filePath( QStringLiteral( "bridge.weights" ) );
        {
            QFile weights( artifact );
            REQUIRE( weights.open( QIODevice::WriteOnly ) );
            weights.write( QByteArray( "bridge-fixture-weights" ) );
        }
        model.resolvedArtifactPath = artifact.toStdString();
        model.artifact.path = artifact.toStdString();
        std::string error;
        auto session = ModelRuntimeRegistry::instance().acquire( model, &error );
        REQUIRE( session );
        return session;
    }

    std::string scratch;

private:
    QTemporaryDir m_pluginDir;
    exprs::PluginRegistryOptions m_savedOptions;
};

} // namespace

TEST_CASE( "concurrent infer on one shared plugin session is serialized (completion 13/15)",
           "[plugins][bridge][concurrency][p13c]" )
{
    BridgeFixture fixture;
    QTemporaryDir dir;
    auto session = fixture.acquireSession( dir );
    REQUIRE( session );

    // One warmup forward BEFORE the race: plugin-side lazy init and the
    // execution-barrier entry for this id are established single-threaded,
    // so the race below isolates EXACTLY the forward-serialization contract.
    {
        int warmDims[4] = { 1, 2, 4, 4 };
        cv::Mat warmBlob( 4, warmDims, CV_32F, cv::Scalar( 1.0f ) );
        cv::Mat warm;
        REQUIRE_NOTHROW( warm = session->infer( warmBlob ) );
        CHECK( !warm.empty() );
        CHECK_FALSE( fixture.overlapped->load() );
    }

    const int kThreads = 4;
    std::vector<cv::Mat> results( static_cast<std::size_t>( kThreads ) );
    std::vector<std::thread> workers;
    std::atomic<int> failures{ 0 };
    // A spin gate (not std::barrier: its destructor must not race workers
    // still unwinding their arrive_and_wait) releases every caller INSIDE
    // infer() at the same moment: unsynchronized, the overlap detector fires
    // deterministically.
    std::atomic<int> gate{ 0 };
    for ( int t = 0; t < kThreads; ++t )
    {
        workers.emplace_back( [ &, t ]() {
            gate.fetch_add( 1 );
            while ( gate.load() < kThreads )
                std::this_thread::yield();
            try
            {
                int dims[4] = { 1, 2, 4, 4 };
                cv::Mat blob( 4, dims, CV_32F, cv::Scalar( 1.0f ) );
                results[static_cast<std::size_t>( t )] = session->infer( blob );
            }
            catch ( const std::exception & )
            {
                failures.fetch_add( 1 );
            }
        } );
    }
    for ( std::thread &worker : workers )
        worker.join();

    // Every caller succeeded and the plugin saw exactly ONE forward at a
    // time — the documented contract, now enforced at the bridge gate.
    CHECK( failures.load() == 0 );
    for ( const cv::Mat &result : results )
    {
        REQUIRE( !result.empty() );
        CHECK( result.size[0] == 1 );
    }
    CHECK( fixture.inFlight->load() == 0 );
    CHECK_FALSE( fixture.overlapped->load() );
}

TEST_CASE( "unload closes the barrier: a held bridge session refuses by generation, not by race "
           "(completion 13/15)",
           "[plugins][bridge][concurrency][p13c]" )
{
    // The adapter captures the plugin's generation at construction and must
    // refuse a session whose generation moved — unload/reload does exactly
    // that at the barrier (close + open bumps the generation), so a stale
    // adapter held elsewhere fails typed instead of touching unmapped
    // plugin memory (#747 contract, exercised here for the model lane).
    BridgeFixture fixture;
    QTemporaryDir dir;
    auto session = fixture.acquireSession( dir );
    REQUIRE( session );

    sicnu::plugins::PluginExecutionBarrier::instance().close( "org.bridge.test" );
    sicnu::plugins::PluginExecutionBarrier::instance().open( "org.bridge.test" );

    int dims[4] = { 1, 2, 4, 4 };
    cv::Mat blob( 4, dims, CV_32F, cv::Scalar( 1.0f ) );
    REQUIRE_THROWS_WITH( session->infer( blob ),
                         Catch::Matchers::ContainsSubstring( "no longer usable" ) );
}
