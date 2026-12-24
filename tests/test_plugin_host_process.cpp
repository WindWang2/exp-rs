// tests/test_plugin_host_process.cpp — out-of-process native plugin host
// (isolation runtime 5.0, M4/M5). Drives the SDK registry seam against the
// REAL exprs_plugin_host_worker binary and the isolation_plugin fixture:
// launch + handshake, execute over proxies, crash → typed failure → bounded
// recovery, hang → kill ladder, flood → frame cap, unload round-trip.
#include <catch2/catch_test_macros.hpp>

#include "exprs/plugin_host_runtime.h"
#include "exprs/plugin_interface.h"
#include "exprs/plugin_registry.h"

#include "operators/framework/rs_operator_context.h"
#include "operators/framework/rs_operator_error.h"

#include "plugins/host/plugin_host_process_runtime.h"
#include "plugins/host/plugin_host_session.h"
#include "support/exprs_test_env.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <future>
#include <sstream>

#ifdef _WIN32
#include <windows.h>
#else
#include <signal.h>
#include <sys/types.h>
#include <unistd.h>
#endif
#include <filesystem>
#include <fstream>
#include <json/json.h>
#include <string>
#include <thread>
#include <type_traits>

using namespace exprs;

namespace {

/// Binary-wide pid-unique user plugin root: the Stack below persists the
/// enable/disable index, which otherwise lands in the REAL
/// $HOME/sicnu_geo_rs/plugins.index.json shared by every parallel process
/// (issue #1364 cross-process trampling class).
const exprs_test::UserRootRedirect kUserRootRedirected;

/// A per-process COPY of the built isolation fixture. writeManifest() and
/// the refresh cases rewrite plugin.json; doing that in the shared build-tree
/// dir let parallel ctest processes of this binary read each other's
/// half-written manifests ("E3001: unknown plugin") (issue #1364).
const exprs_test::ScratchGuard kFixtureScratch{ "exprs_test_isolation_copy" };

std::string privateFixtureCopy()
{
    const std::string dir = kFixtureScratch.path + "/isolation_plugin";
    std::error_code ec;
    std::filesystem::create_directories( dir, ec );
    std::filesystem::copy( SICNU_TEST_ISOLATION_PLUGIN_DIR, dir,
                           std::filesystem::copy_options::recursive
                             | std::filesystem::copy_options::overwrite_existing,
                           ec );
    if ( ec )
    {
        std::fprintf( stderr, "cannot copy the isolation fixture into %s: %s\n", dir.c_str(),
                      ec.message().c_str() );
        std::abort();
    }
    return dir;
}

const std::string kFixtureDir = privateFixtureCopy();
const char *kWorkerPath = SICNU_TEST_PLUGIN_HOST_WORKER;
const char *kPluginId = "org.exprs.test.isolation-plugin";

#ifdef _WIN32
const char *kEntrypoint = "libisolation_plugin.dll";
#elif defined( __APPLE__ )
const char *kEntrypoint = "libisolation_plugin.dylib";
#else
const char *kEntrypoint = "libisolation_plugin.so";

/// Restore a POSIX process environment variable even when a REQUIRE exits
/// the crash/orphan scenario before its success-path unsetenv().
class ScopedPosixEnvVar
{
public:
    explicit ScopedPosixEnvVar( const char *name )
        : mName( name )
    {
        if ( const char *current = std::getenv( name ) )
        {
            mHadValue = true;
            mOldValue = current;
        }
    }
    ~ScopedPosixEnvVar()
    {
        if ( mHadValue )
            ::setenv( mName.c_str(), mOldValue.c_str(), 1 );
        else
            ::unsetenv( mName.c_str() );
    }

    ScopedPosixEnvVar( const ScopedPosixEnvVar & ) = delete;
    ScopedPosixEnvVar &operator=( const ScopedPosixEnvVar & ) = delete;

    int set( const std::string &value ) { return ::setenv( mName.c_str(), value.c_str(), 1 ); }

private:
    std::string mName;
    bool mHadValue = false;
    std::string mOldValue;
};
#endif

/// Minimal sink: collects operator proxy factories (all the test needs);
/// provider/tool/model registrations are accepted no-op.
class TestSink : public PluginContributionSink
{
public:
    std::map<std::string, std::function<std::unique_ptr<sicnu::operators::RSOperator>()>>
        operators;
    // Plugin platform 9.0: store the remaining contribution kinds so the
    // suites can drive ALL worker surfaces through their proxies.
    std::map<std::string, std::shared_ptr<IPluginDataProviderV1>> dataProviders;
    std::map<std::string, std::shared_ptr<IPluginAgentToolV1>> agentTools;
    std::map<std::string, PluginModelRuntimeFactoryV1> modelFactories;

    bool registerOperatorFactory( const std::string &, const std::string &operatorId,
                                  std::function<std::unique_ptr<sicnu::operators::RSOperator>()>
                                      factory ) override
    {
        operators[operatorId] = std::move( factory );
        return true;
    }
    void revokePlugin( const std::string & ) override
    {
        operators.clear();
        dataProviders.clear();
        agentTools.clear();
        modelFactories.clear();
    }
    bool registerDataProvider( const std::string &, const std::string &providerId,
                               std::shared_ptr<IPluginDataProviderV1> provider ) override
    {
        dataProviders[providerId] = std::move( provider );
        return true;
    }
    bool registerModelRuntime( const std::string &, const std::string &framework,
                               PluginModelRuntimeFactoryV1 factory ) override
    {
        modelFactories[framework] = std::move( factory );
        return true;
    }
    bool registerAgentTool( const std::string &, const std::string &toolId,
                            std::shared_ptr<IPluginAgentToolV1> tool ) override
    {
        agentTools[toolId] = std::move( tool );
        return true;
    }
};

/// Writes plugin.json (runtime: host-process) next to the built fixture.
/// @p access is an optional manifest "access" object (capability suites).
void writeManifest( const Json::Value &access = Json::Value() )
{
    Json::Value manifest( Json::objectValue );
    manifest["manifest_version"] = 1;
    manifest["id"] = kPluginId;
    manifest["name"] = "Isolation Test Plugin";
    manifest["version"] = "1.0.0";
    manifest["api_version"] = EXP_RS_PLUGIN_API_VERSION;
    manifest["abi_version"] = pluginAbiVersion();
    manifest["runtime"] = "host-process";
    manifest["entrypoint"] = kEntrypoint;
    manifest["entrypoint_kind"] = "native";
    manifest["capabilities"] = Json::Value( Json::arrayValue );
    for ( const char *kind : { "operator", "data_provider", "model_runtime", "agent_tool", "ui" } )
        manifest["capabilities"].append( kind );
    if ( access.isObject() )
        manifest["access"] = access;
    Json::Value operators( Json::arrayValue );
    for ( const char *id : { "test:iso-echo", "test:iso-crash", "test:iso-hang",
                             "test:iso-flood", "test:iso-gate", "test:iso-spawn",
                             "test:iso-slow" } )
    {
        Json::Value op( Json::objectValue );
        op["id"] = id;
        op["display_name"] = id;
        op["group"] = "test";
        op["description"] = "isolation fixture operator";
        operators.append( op );
    }
    manifest["operators"] = operators;

    // Plugin platform 9.0 (M4/M5): every contribution kind is declared so
    // the worker registration report, the conformance kit and the capability
    // gates have a full-declaration fixture to work against.
    Json::Value providers( Json::arrayValue );
    Json::Value provider( Json::objectValue );
    provider["id"] = "test:iso-store";
    provider["display_name"] = "Isolation Store";
    provider["description"] = "in-memory fixture store";
    Json::Value schemes( Json::arrayValue );
    schemes.append( "isodb://" );
    provider["schemes"] = schemes;
    providers.append( provider );
    manifest["data_providers"] = providers;

    Json::Value runtimes( Json::arrayValue );
    Json::Value runtime( Json::objectValue );
    runtime["framework"] = "iso-identity";
    runtime["display_name"] = "Isolation Identity";
    runtime["description"] = "identity tensor backend (known-answer)";
    runtime["gpu"] = false;
    runtimes.append( runtime );
    // Track 13: the deliberately non-reentrant backend the infer
    // serialization oracle drives (registration is manifest-gated).
    Json::Value stateful( Json::objectValue );
    stateful["framework"] = "iso-stateful";
    stateful["display_name"] = "Isolation Stateful";
    stateful["description"] = "non-reentrant backend (serialization oracle)";
    stateful["gpu"] = false;
    runtimes.append( stateful );
    manifest["model_runtimes"] = runtimes;

    Json::Value tools( Json::arrayValue );
    Json::Value tool( Json::objectValue );
    tool["id"] = "test:iso-tool";
    tool["display_name"] = "Isolation Tool";
    tool["category"] = "test";
    tool["description"] = "echo fixture tool";
    Json::Value inputSchema( Json::objectValue );
    inputSchema["type"] = "object";
    tool["input_schema"] = inputSchema;
    tools.append( tool );
    manifest["agent_tools"] = tools;

    std::ofstream output( std::string( kFixtureDir ) + "/plugin.json", std::ios::trunc );
    Json::StreamWriterBuilder builder;
    builder["indentation"] = "  ";
    std::unique_ptr<Json::StreamWriter> writer( builder.newStreamWriter() );
    writer->write( manifest, &output );
    output << "\n";
}

/// One registry + runtime + sink stack wired the way the framework does.
/// Budget overrides keep escalation suites bounded without touching the
/// default 6 s / 3 s numbers the other tests assume.
struct Stack
{
    TestSink sink;
    std::unique_ptr<sicnu::plugins::PluginHostProcessRuntime> runtime;
    std::string tempDir;

    explicit Stack( int deadlineCeilingMs = 6000, int killGraceMs = 3000,
                    bool declareTempWriteRoot = false )
    {
        const int pid =
#ifdef _WIN32
            ::_getpid();
#else
            static_cast<int>( ::getpid() );
#endif
        tempDir = ( std::filesystem::temp_directory_path()
                    / ( "sicnu-iso-" + std::to_string( pid ) ) )
                      .generic_string();
        std::filesystem::create_directories( tempDir );
        Json::Value access( Json::Value::nullSingleton() );
        if ( declareTempWriteRoot )
        {
            Json::Value fs( Json::objectValue );
            fs["write"] = Json::Value( Json::arrayValue );
            fs["write"].append( "${temp}" );
            access["filesystem"] = fs;
        }
        writeManifest( access );

        sicnu::plugins::PluginHostProcessRuntime::Options options;
        options.workerPath = kWorkerPath;
        options.handshakeTimeoutMs = 15000;
        options.quotaCeilings = PluginQuota::fromEnvironment();
        options.quotaCeilings.requestDeadlineMs = deadlineCeilingMs;
        options.killGraceMs = killGraceMs;
        runtime = std::make_unique<sicnu::plugins::PluginHostProcessRuntime>( options );

        auto &registry = PluginRegistry::instance();
        PluginRegistryOptions registryOptions;
        registryOptions.roots = { std::filesystem::path( kFixtureDir ).parent_path().generic_string() };
        registryOptions.tempDirectory = tempDir;
        registryOptions.hostProcessWorkerPath = kWorkerPath;
        registry.setContributionSink( &sink );
        registry.setHostProcessRuntime( runtime.get() );
        registry.configure( registryOptions );
        // The enable/disable index PERSISTS across runs (plugins.index.json);
        // a previous run's cleanup may have disabled the fixture — clear it
        // for this process and restore at teardown (conformance-kit rule).
        mSavedDisabled = registry.userDisabledIds();
        registry.setUserDisabledIds( {} );
    }

    std::vector<std::string> mSavedDisabled;

    ~Stack()
    {
        // The registry is a process-wide singleton: detach THIS test's
        // runtime/sink (and unload hosted workers) so the next Stack starts
        // from clean state with no dangling pointers.
        auto &registry = PluginRegistry::instance();
        registry.unloadAll();
        registry.setHostProcessRuntime( nullptr );
        registry.setContributionSink( nullptr );
        registry.setUserDisabledIds( mSavedDisabled );
        std::error_code ec;
        std::filesystem::remove_all( tempDir, ec );
    }
};

/// Registry.load with diagnostics on failure (test visibility).
bool loadOrExplain( const char *pluginId )
{
    const bool ok = PluginRegistry::instance().load( pluginId );
    if ( !ok )
    {
        const exprs::PluginDiagnosticLog dDiagSnapshot = PluginRegistry::instance().diagnostics();
        for ( const auto &d : dDiagSnapshot.items() )
            WARN( PluginDiagnostic::codeString( d.code ) << ": " << d.message );
    }
    return ok;
}

Json::Value runOperator( Stack &stack, const char *operatorId, const Json::Value &params,
                         sicnu::operators::RSOperatorContext *customContext = nullptr )
{
    auto factoryIterator = stack.sink.operators.find( operatorId );
    if ( factoryIterator == stack.sink.operators.end() )
    {
        Json::Value failure( Json::objectValue );
        failure["__testError"] = "operator not registered: " + std::string( operatorId );
        return failure;
    }
    auto instance = factoryIterator->second();
    sicnu::operators::RSOperatorContext local;
    sicnu::operators::RSOperatorContext &context = customContext ? *customContext : local;
    Json::Value result;
    try
    {
        result = instance->run( params, context );
    }
    catch ( const sicnu::operators::RSOperatorError &error )
    {
        Json::Value failure( Json::objectValue );
        failure["__operatorError"] = true;
        failure["code"] = std::to_string( static_cast<int>( error.code() ) );
        failure["message"] = error.message();
        failure["details"] = error.details();
        return failure;
    }
    return result;
}

// Defined below with the capability-manifest rewrite cases; the earlier model
// gate case needs the same rescan seam.
void refreshRegistry( sicnu::plugins::PluginHostProcessRuntime &runtime, TestSink &sink,
                      const std::string &tempDir );

} // namespace

TEST_CASE( "host-process load does not stall record()/refresh of a peer (issue #928)",
           "[hostprocess][lockdrop]" )
{
    Stack stack;
    auto &registry = PluginRegistry::instance();
    std::thread loader( [] { (void)loadOrExplain( kPluginId ); } );
    bool sawLoading = false;
    const auto waitStart = std::chrono::steady_clock::now();
    while ( std::chrono::steady_clock::now() - waitStart < std::chrono::seconds( 5 ) )
    {
        PluginRecord snapshot;
        if ( registry.copyRecord( kPluginId, snapshot )
             && snapshot.state == PluginState::Loading )
        {
            sawLoading = true;
            break;
        }
        if ( registry.isLoaded( kPluginId ) )
            break;
        std::this_thread::sleep_for( std::chrono::milliseconds( 1 ) );
    }
    REQUIRE( sawLoading );
    const auto t0 = std::chrono::steady_clock::now();
    (void)registry.record( "org.exprs.test.missing-peer" );
    registry.refresh();
    REQUIRE( std::chrono::steady_clock::now() - t0 < std::chrono::milliseconds( 250 ) );
    loader.join();
    if ( registry.isLoaded( kPluginId ) )
        REQUIRE( registry.unload( kPluginId ) );
}

TEST_CASE( "host-process plugin loads and executes over the worker", "[hostprocess]" )
{
    Stack stack;
    auto &registry = PluginRegistry::instance();

    REQUIRE( loadOrExplain( kPluginId ) );
    REQUIRE( registry.isLoaded( kPluginId ) );
    REQUIRE( stack.runtime->isWorkerAlive( kPluginId ) );

    // Healthy round-trip: params over the channel, result back.
    Json::Value params( Json::objectValue );
    params["message"] = "hello worker";
    Json::Value result = runOperator( stack, "test:iso-echo", params );
    REQUIRE( result["success"].asBool() );
    REQUIRE( result["echo"]["message"].asString() == "hello worker" );
    REQUIRE( result["worker"].asString() == "isolation_plugin" );

    // Unregistered method refusal.
    Json::Value missing = runOperator( stack, "test:no-such-operator", params );
    REQUIRE( missing.isMember( "__testError" ) );

    REQUIRE( registry.unload( kPluginId ) );
    REQUIRE_FALSE( registry.isLoaded( kPluginId ) );
    REQUIRE_FALSE( stack.runtime->isWorkerAlive( kPluginId ) );
}

TEST_CASE( "workerPid stays honest across the worker lifecycle (D5 snapshot)",
           "[hostprocess][diagnostics]" )
{
    Stack stack;
    auto &registry = PluginRegistry::instance();
    REQUIRE( loadOrExplain( kPluginId ) );

    // Live worker: diagnostics name its pid (> 0).
    Json::Value snapshot = stack.runtime->diagnosticsSnapshot();
    const Json::Int64 livePid = snapshot["plugins"][ kPluginId ]["workerPid"].asInt64();
    REQUIRE( livePid > 0 );

    // Kill through the typed ladder (deadline), leaving the session dead
    // but loaded — the post-mortem window diagnostics must still speak in.
    Json::Value result = runOperator( stack, "test:iso-hang", Json::Value() );
    REQUIRE( result["__operatorError"].asBool() );
    REQUIRE( result["code"].asString() == "4100" );
    snapshot = stack.runtime->diagnosticsSnapshot();
    REQUIRE( snapshot["plugins"][ kPluginId ]["workerAlive"].asBool() == false );

    // RED on master: the dead session collapsed to workerPid 0 (the close
    // election had already cleared the plain handle member). The spawn-time
    // snapshot keeps naming the worker that actually ran — the same honest
    // post-mortem evidence retiredGroups already carries.
    const Json::Int64 deadPid = snapshot["plugins"][ kPluginId ]["workerPid"].asInt64();
    REQUIRE( deadPid > 0 );

    REQUIRE( registry.unload( kPluginId ) );
}

TEST_CASE( "plugin crash leaves the host alive and recovery is bounded",
           "[hostprocess][crash]" )
{
    Stack stack;
    auto &registry = PluginRegistry::instance();
    REQUIRE( loadOrExplain( kPluginId ) );

    // First crash: the proxy respawns the worker once and retries — the
    // fixture crashes AGAIN, so the second attempt fails typed.
    Json::Value result = runOperator( stack, "test:iso-crash", Json::Value() );
    INFO( "crash result: "
          << Json::writeString( Json::StreamWriterBuilder(), result ) );
    REQUIRE( result["__operatorError"].asBool() );
    // Typed failure after ONE bounded recovery attempt (the fixture crashes
    // again on retry): ErrorCode::NotInitialized (4002) — the E6005 path.
    REQUIRE( result["code"].asString() == "4002" );

    // The host registry is fully functional; a reload brings a fresh worker.
    REQUIRE( registry.unload( kPluginId ) );
    REQUIRE( loadOrExplain( kPluginId ) );
    REQUIRE( stack.runtime->isWorkerAlive( kPluginId ) );
    Json::Value params( Json::objectValue );
    params["after"] = "crash";
    Json::Value echo = runOperator( stack, "test:iso-echo", params );
    REQUIRE( echo["success"].asBool() );
    REQUIRE( registry.unload( kPluginId ) );
}

TEST_CASE( "hung request hits the deadline and the kill ladder", "[hostprocess][hang]" )
{
    Stack stack;
    auto &registry = PluginRegistry::instance();
    REQUIRE( loadOrExplain( kPluginId ) );

    const auto start = std::chrono::steady_clock::now();
    Json::Value result = runOperator( stack, "test:iso-hang", Json::Value() );
    const auto elapsed = std::chrono::steady_clock::now() - start;

    REQUIRE( result["__operatorError"].asBool() );
    REQUIRE( result["code"].asString() == "4100" ); // ExternalProcessTimeout (E6004 path)
    // Deadline (quota ceiling 6 s) + kill-ladder grace — bounded.
    REQUIRE( elapsed < std::chrono::seconds( 12 ) );

    // Recovery: next call respawns and works.
    Json::Value echo = runOperator( stack, "test:iso-echo", Json::Value() );
    INFO( "recovery echo: " << Json::writeString( Json::StreamWriterBuilder(), echo ) );
    REQUIRE( echo["success"].asBool() );
    REQUIRE( registry.unload( kPluginId ) );
}

TEST_CASE( "oversized response is refused by the frame cap", "[hostprocess][quota]" )
{
    Stack stack;
    auto &registry = PluginRegistry::instance();
    REQUIRE( loadOrExplain( kPluginId ) );

    Json::Value result = runOperator( stack, "test:iso-flood", Json::Value() );
    REQUIRE( result["__operatorError"].asBool() );
    // The 64 MiB payload exceeds the negotiated frame cap: the channel dies
    // as a protocol violation, recovery applies once, then the call fails
    // typed (NotInitialized, 4002) — host unharmed throughout.
    REQUIRE( result["code"].asString() == "4002" );

    REQUIRE( registry.unload( kPluginId ) );
}

TEST_CASE( "enable/disable round-trip works with the host-process runtime",
           "[hostprocess][lifecycle]" )
{
    Stack stack;
    auto &registry = PluginRegistry::instance();
    REQUIRE( loadOrExplain( kPluginId ) );
    REQUIRE( registry.unload( kPluginId ) );
    // Reload after unload re-launches a fresh worker (generation bump).
    REQUIRE( loadOrExplain( kPluginId ) );
    Json::Value echo = runOperator( stack, "test:iso-echo", Json::Value() );
    REQUIRE( echo["success"].asBool() );
    REQUIRE( registry.unload( kPluginId ) );

    // Disabled plugins refuse to load with the typed disabled diagnostic.
    REQUIRE( registry.setEnabled( kPluginId, false ) );
    REQUIRE_FALSE( registry.load( kPluginId ) );
    REQUIRE( registry.setEnabled( kPluginId, true ) );
}

TEST_CASE( "concurrent requests run in parallel within the quota", "[hostprocess][concurrency]" )
{
    Stack stack;
    auto &registry = PluginRegistry::instance();
    REQUIRE( loadOrExplain( kPluginId ) );

    // Three gate instances must rendezvous INSIDE the worker: proof that
    // the worker dispatches concurrently (protocol 1.1) instead of the v1
    // serial loop. Each instance blocks until the running peak reaches 3.
    constexpr int kParallel = 3;
    std::vector<Json::Value> results( kParallel );
    std::vector<std::thread> threads;
    for ( int i = 0; i < kParallel; ++i )
    {
        threads.emplace_back( [&stack, &results, i] {
            Json::Value params( Json::objectValue );
            params["expected"] = kParallel;
            params["waitMs"] = 8000;
            results[ i ] = runOperator( stack, "test:iso-gate", params );
        } );
    }
    for ( std::thread &thread : threads )
        thread.join();
    for ( int i = 0; i < kParallel; ++i )
    {
        INFO( "gate " << i << ": "
                      << Json::writeString( Json::StreamWriterBuilder(), results[ i ] ) );
        REQUIRE( results[ i ]["success"].asBool() );
        REQUIRE( results[ i ]["rendezvous"].asBool() );
        REQUIRE( results[ i ]["observedPeak"].asInt() >= kParallel );
    }
    REQUIRE( registry.unload( kPluginId ) );
}

TEST_CASE( "host-side cooperative cancel reaches the worker", "[hostprocess][concurrency][cancel]" )
{
    Stack stack;
    auto &registry = PluginRegistry::instance();
    REQUIRE( loadOrExplain( kPluginId ) );

    sicnu::operators::RSOperatorContext cancelContext;
    std::atomic<int> cancelPolls{ 0 };
    cancelContext.setCancelCallback( [&cancelPolls]() -> bool {
        // Cancel a moment after the call starts (the proxy polls this
        // predicate and converts it into a per-id cancel frame).
        return cancelPolls.fetch_add( 1 ) > 20;
    } );

    Json::Value cancelled = runOperator( stack, "test:iso-slow", Json::Value(), &cancelContext );
    REQUIRE( cancelled["__operatorError"].asBool() );
    REQUIRE( cancelled["code"].asString() == "4000" ); // ErrorCode::Cancelled = 4000

    // A cooperative cancel must NOT have killed the worker (that is the
    // kill ladder's job, not the cancel's).
    REQUIRE( stack.runtime->isWorkerAlive( kPluginId ) );
    Json::Value params( Json::objectValue );
    params["seconds"] = 1;
    Json::Value after = runOperator( stack, "test:iso-slow", params );
    REQUIRE( after["success"].asBool() );
    REQUIRE( registry.unload( kPluginId ) );
}

TEST_CASE( "timeout escalation poisons the session instead of killing a busy worker",
           "[hostprocess][concurrency][poison]" )
{
    // Dedicated budgets: 3 s deadline ceiling, 1 s kill grace.
    Stack stack( 3000, 1000 );
    auto &registry = PluginRegistry::instance();
    REQUIRE( loadOrExplain( kPluginId ) );

    // Sequence (deterministic; escalation decision at t = 3.0 + 1.0 = 4.0 s,
    // B's in-flight window is [1.8, 4.4] s — margins >= 900 ms on BOTH
    // sides so scheduler jitter cannot flip the poison/kill branch):
    //   t=0.0  A starts iso-slow 8 s -> times out at t=3.0 (ceiling);
    //          per-id cancel goes out; grace runs t=3.0..4.0.
    //   t=1.8  B starts iso-slow 2.6 s -> finishes at t=4.4, i.e. B is IN
    //          FLIGHT at A's decision -> poison instead of kill.
    Json::Value aResult;
    Json::Value bResult;
    std::thread threadA( [&] {
        Json::Value params( Json::objectValue );
        params["ms"] = 8000;
        aResult = runOperator( stack, "test:iso-slow", params );
    } );
    std::thread threadB( [&] {
        std::this_thread::sleep_for( std::chrono::milliseconds( 1800 ) );
        Json::Value params( Json::objectValue );
        params["ms"] = 2600;
        bResult = runOperator( stack, "test:iso-slow", params );
    } );
    threadA.join();

    // A timed out (typed E6004 path)...
    REQUIRE( aResult["__operatorError"].asBool() );
    REQUIRE( aResult["code"].asString() == "4100" ); // ExternalProcessTimeout
    // ...and at this moment (B still in flight, decision time passed) the
    // worker must be ALIVE: poison, not the v1 whole-worker kill. The v1
    // ladder would have terminated the worker at A's deadline (t=2.5 s)
    // while B runs until t=4.0 s.
    REQUIRE( stack.runtime->isWorkerAlive( kPluginId ) );

    threadB.join();
    // B was still served to completion by the poisoned worker...
    REQUIRE( bResult["success"].asBool() );
    // ...whose in-flight count then drained to zero: the poison kill fired.
    REQUIRE_FALSE( stack.runtime->isWorkerAlive( kPluginId ) );

    // The next call hits the dead worker (E6005), the proxy applies ONE
    // bounded recovery, and the fresh worker answers — all inside one
    // operator call.
    Json::Value after = runOperator( stack, "test:iso-echo", Json::Value() );
    REQUIRE( after["success"].asBool() );
    REQUIRE( stack.runtime->isWorkerAlive( kPluginId ) );
    REQUIRE( registry.unload( kPluginId ) );
}

TEST_CASE( "ConcurrencyGate is FIFO-fair and bounded", "[hostprocess][gate]" )
{
    // Unit-level contract of the exact quota enforcement primitive: a full
    // gate refuses bounded waiters (session maps that to E6007) and the
    // first waiter always wins the next slot.
    sicnu::plugins::ConcurrencyGate gate( 1 );
    REQUIRE( gate.acquire( 0 ) );
    std::atomic<bool> firstGotSlot{ false };
    std::atomic<bool> secondGotSlot{ false };
    std::atomic<int> order{ 0 };
    std::thread first( [&] {
        if ( gate.acquire( 2000 ) )
        {
            firstGotSlot = order.fetch_add( 1 ) == 0;
            gate.release();
        }
    } );
    std::thread second( [&] {
        std::this_thread::sleep_for( std::chrono::milliseconds( 50 ) );
        if ( gate.acquire( 2000 ) )
        {
            secondGotSlot = order.fetch_add( 1 ) == 1;
            gate.release();
        }
    } );
    std::this_thread::sleep_for( std::chrono::milliseconds( 150 ) );
    REQUIRE( gate.width() == 1 );
    gate.release(); // free the original slot; FIFO: first waiter wins
    first.join();
    second.join();
    REQUIRE( firstGotSlot );
    REQUIRE( secondGotSlot );
}

#ifndef _WIN32
TEST_CASE( "process-group cleanup takes worker-spawned grandchildren with the worker",
           "[hostprocess][orphans]" )
{
    // kill(pid,0) reports zombies as alive; read /proc state so a reaped
    // or zombie process counts as gone (non-reaping PID 1 in containers).
    auto grandchildAlive = []( pid_t pid ) {
        if ( pid <= 0 || ::kill( pid, 0 ) != 0 )
            return false;
        std::ifstream stat( "/proc/" + std::to_string( pid ) + "/stat" );
        if ( !stat.is_open() )
            return true; // cannot inspect: keep the liveness answer
        std::string field;
        for ( int i = 0; i < 3; ++i )
        {
            stat >> field;
            if ( i == 2 )
                return field != "Z";
        }
        return true;
    };
    auto waitReaped = [&grandchildAlive]( pid_t pid ) {
        for ( int i = 0; i < 50; ++i )
        {
            if ( !grandchildAlive( pid ) )
                return true;
            std::this_thread::sleep_for( std::chrono::milliseconds( 100 ) );
        }
        return !grandchildAlive( pid );
    };

    // Scenario 1: GRACEFUL unload. The fixture writes the grandchild pid to
    // $SICNU_ISO_SPAWN_MARKER (read by the WORKER, so set before load).
    pid_t firstChild = -1;
    {
        Stack stack;
        auto &registry = PluginRegistry::instance();
        const std::string marker = ( std::filesystem::path( stack.tempDir ) / "spawn.pid" ).generic_string();
        ScopedPosixEnvVar spawnMarkerEnv( "SICNU_ISO_SPAWN_MARKER" );
        REQUIRE( spawnMarkerEnv.set( marker ) == 0 );
        REQUIRE( loadOrExplain( kPluginId ) );

        Json::Value params( Json::objectValue );
        params["childSeconds"] = 60;
        Json::Value result = runOperator( stack, "test:iso-spawn", params );
        REQUIRE( result["success"].asBool() );
        REQUIRE( result["supported"].asBool() );
        std::ifstream in( marker );
        REQUIRE( in.is_open() );
        in >> firstChild;
        in.close();
        REQUIRE( grandchildAlive( firstChild ) );

        // Graceful unload; the POSIX group reap fires with the shutdown
        // (parity with the Windows job-close semantics).
        REQUIRE( registry.unload( kPluginId ) );
        REQUIRE( waitReaped( firstChild ) );
    }

    // Scenario 2: CRASH. The worker aborts itself; the group survives until
    // the session's confirmed-dead cleanup reaps it.
    {
        Stack stack;
        auto &registry = PluginRegistry::instance();
        const std::string marker = ( std::filesystem::path( stack.tempDir ) / "spawn.pid" ).generic_string();
        ScopedPosixEnvVar spawnMarkerEnv( "SICNU_ISO_SPAWN_MARKER" );
        REQUIRE( spawnMarkerEnv.set( marker ) == 0 );
        REQUIRE( loadOrExplain( kPluginId ) );

        Json::Value params( Json::objectValue );
        params["childSeconds"] = 60;
        Json::Value result = runOperator( stack, "test:iso-spawn", params );
        REQUIRE( result["success"].asBool() );
        pid_t child = -1;
        std::ifstream in( marker );
        REQUIRE( in.is_open() );
        in >> child;
        in.close();
        REQUIRE( grandchildAlive( child ) );

        Json::Value crash = runOperator( stack, "test:iso-crash", Json::Value() );
        REQUIRE( crash["__operatorError"].asBool() );
        REQUIRE( waitReaped( child ) ); // no orphan after the crash path

        // Reload restores a fresh worker (crash test parity).
        REQUIRE( registry.unload( kPluginId ) );
        REQUIRE( loadOrExplain( kPluginId ) );
        REQUIRE( registry.unload( kPluginId ) );
    }
}
#endif

TEST_CASE( "worker-side workDir policy refuses paths outside declared roots",
           "[hostprocess][capabilities]" )
{
    // The manifest declares access.filesystem.write = ["${temp}"]: the
    // containment gate is OPT-IN via declared write roots (a manifest that
    // declares nothing keeps v1 behavior — the executor's default workDir
    // is legitimate and is not gated).
    Stack stack( 6000, 3000, true ); // declare ${temp} as the write root
    auto &registry = PluginRegistry::instance();
    REQUIRE( loadOrExplain( kPluginId ) );

    // workDir inside the plugin-scoped temp directory: allowed.
    sicnu::operators::RSOperatorContext inside( stack.tempDir + "/work" );
    Json::Value ok = runOperator( stack, "test:iso-echo", Json::Value(), &inside );
    REQUIRE( ok["success"].asBool() );

    // workDir outside every declared root: typed E5005 refusal, the
    // operator never runs.
    sicnu::operators::RSOperatorContext outside( "/tmp" );
    Json::Value refused = runOperator( stack, "test:iso-echo", Json::Value(), &outside );
    REQUIRE( refused["__operatorError"].asBool() );
    REQUIRE( refused["code"].asString() == "9999" ); // Unknown (stable E5005 in details)
    REQUIRE( refused["message"].asString().find( "E5005" ) != std::string::npos );
    REQUIRE( refused["message"].asString().find( "outside the declared write roots" )
             != std::string::npos );

    REQUIRE( registry.unload( kPluginId ) );
}

TEST_CASE( "declarative UI schema round-trips through the worker", "[hostprocess][uischema]" )
{
    Stack stack;
    auto &registry = PluginRegistry::instance();
    REQUIRE( loadOrExplain( kPluginId ) );

    // Describe: the worker probes the optional entry point, validates the
    // schema (fail closed) and answers with the normalized schema.
    exprs::PluginDiagnosticLog uiLog;
    Json::Value described = stack.runtime->describeUiSchema( kPluginId, uiLog );
    INFO( "describe: " << Json::writeString( Json::StreamWriterBuilder(), described ) );
    REQUIRE( described["ok"].asBool() );
    const Json::Value &schema = described["schema"];
    REQUIRE( schema["version"].asInt() == 1 );
    REQUIRE( schema["commands"].size() == 1 );
    REQUIRE( schema["commands"][0]["id"].asString() == "fixture.refresh" );
    REQUIRE( schema["settingsPages"][0]["controls"].size() == 5 );
    REQUIRE( schema["dockPanels"][0]["controls"].size() == 2 );

    // Invoke: bounded event in, bounded state update out.
    Json::Value event( Json::objectValue );
    event["contributionId"] = "dock.status";
    event["controlId"] = "ping";
    event["eventType"] = "clicked";
    Json::Value invoked = stack.runtime->invokeUi( kPluginId, event, 5000, uiLog );
    INFO( "invoke: " << Json::writeString( Json::StreamWriterBuilder(), invoked ) );
    REQUIRE( invoked["ok"].asBool() );
    REQUIRE( invoked["response"]["state"]["status"].asString() == "pinged" );

    // The worker itself refuses an INVALID schema (fail closed): point a
    // second registry cycle at the same plugin but mutate nothing — the
    // negative path is covered by the SDK validation suite; here we prove
    // the transport stays alive after UI traffic.
    Json::Value params( Json::objectValue );
    params["seconds"] = 1;
    Json::Value after = runOperator( stack, "test:iso-slow", params );
    REQUIRE( after["success"].asBool() );

    REQUIRE( registry.unload( kPluginId ) );
    REQUIRE_FALSE( stack.runtime->isWorkerAlive( kPluginId ) );
}

TEST_CASE( "declarative UI survives the crash-recovery sequence", "[hostprocess][uischema]" )
{
    Stack stack;
    auto &registry = PluginRegistry::instance();
    REQUIRE( loadOrExplain( kPluginId ) );

    exprs::PluginDiagnosticLog uiLog;
    Json::Value described = stack.runtime->describeUiSchema( kPluginId, uiLog );
    REQUIRE( described["ok"].asBool() );

    // Crash the worker; the proxy recovers (one bounded respawn + reload)
    // and the RETRY crashes again (the fixture always crashes): the hosted
    // session is dead afterwards. A describe on the dead session answers
    // typed E6005 — it never resurrects plugins on its own.
    Json::Value crash = runOperator( stack, "test:iso-crash", Json::Value() );
    REQUIRE( crash["__operatorError"].asBool() );
    described = stack.runtime->describeUiSchema( kPluginId, uiLog );
    INFO( "post-crash describe: "
          << Json::writeString( Json::StreamWriterBuilder(), described ) );
    REQUIRE_FALSE( described["ok"].asBool() );
    REQUIRE( described["error"].asString().find( "E6005" ) != std::string::npos );

    // Restore a healthy worker (the conformance kit does exactly this
    // between PT_RESTART and PT_UI_SCHEMA): unload + load.
    REQUIRE( registry.unload( kPluginId ) );
    REQUIRE( loadOrExplain( kPluginId ) );
    described = stack.runtime->describeUiSchema( kPluginId, uiLog );
    REQUIRE( described["ok"].asBool() );
    REQUIRE( described["schema"]["version"].asInt() == 1 );

    REQUIRE( registry.unload( kPluginId ) );
}

// -- plugin-platform 9.0: M2 concurrency stress --------------------------------

namespace {
/// Runs one caller on an async future so the test can BOUND the wait: a
/// caller that never finishes fails the wait_for (deadlock evidence), it
/// cannot hang the suite.
std::future<Json::Value> callAsync( Stack &stack, const char *operatorId, Json::Value params )
{
    return std::async( std::launch::async, [&stack, operatorId, params]() {
        return runOperator( stack, operatorId, params );
    } );
}
} // namespace

TEST_CASE( "interleaved timeout, crash and cancel keep every caller typed",
           "[hostprocess][stress][p12]" )
{
    // 3 rounds of 7 concurrent callers with deliberately colliding fates
    // (2 hang past the deadline, 2 crash the worker, 3 quick echoes).
    // Deterministic assertions:
    //   1. every caller terminates with a typed envelope (success or
    //      __operatorError) inside a generous wall budget;
    //   2. the session is consistent at quiesce (inFlight back to 0);
    //   3. unload at the end succeeds (barrier close, no leaked lease).
    Stack stack( 3000, 1000 );
    auto &registry = PluginRegistry::instance();
    REQUIRE( loadOrExplain( kPluginId ) );

    for ( int round = 0; round < 3; ++round )
    {
        constexpr int kCallers = 7;
        constexpr auto kWallBudget = std::chrono::seconds( 45 );
        std::vector<std::future<Json::Value>> callers;
        callers.reserve( kCallers );
        for ( int i = 0; i < kCallers; ++i )
        {
            const int role = i % 4; // 0,1 slow (timeout); 2 crash; 3 echo
            Json::Value params;
            if ( role == 0 || role == 1 )
                params["ms"] = 8000; // far past the 3 s ceiling
            const char *op = ( role == 0 || role == 1 ) ? "test:iso-slow"
                             : ( role == 2 )            ? "test:iso-crash"
                                                        : "test:iso-echo";
            callers.push_back( callAsync( stack, op, params ) );
        }

        for ( int i = 0; i < kCallers; ++i )
        {
            REQUIRE( callers[ i ].wait_for( kWallBudget ) == std::future_status::ready );
            const Json::Value result = callers[ i ].get();
            const bool typed = result[ "success" ].asBool() || result[ "__operatorError" ].asBool();
            INFO( "round " << round << " caller " << i << ": "
                           << Json::writeString( Json::StreamWriterBuilder(), result ) );
            REQUIRE( typed );
        }

        // Quiesce: in-flight drained on the CURRENT session (any generation).
        const Json::Value snapshot = stack.runtime->diagnosticsSnapshot();
        if ( snapshot["plugins"].isMember( kPluginId ) )
        {
            INFO( "snapshot: " << Json::writeString( Json::StreamWriterBuilder(), snapshot ) );
            REQUIRE( snapshot["plugins"][ kPluginId ]["inFlight"].asInt() == 0 );
        }
    }

    // Clean teardown after the storm.
    REQUIRE( registry.unload( kPluginId ) );
}

// -- plugin-platform 9.0: M3 orphan detection ----------------------------------

#ifndef _WIN32
TEST_CASE( "processGroupState gives honest group evidence across the lifecycle",
           "[hostprocess][orphans][p12]" )
{
    Stack stack;
    auto &registry = PluginRegistry::instance();
    REQUIRE( loadOrExplain( kPluginId ) );

    // Live worker: its process group HAS a member (the worker itself).
    Json::Value snapshot = stack.runtime->diagnosticsSnapshot();
    REQUIRE( snapshot["plugins"][ kPluginId ]["processGroupState"].asString() == "yes" );

    // After a clean unload the group must be GONE — recorded as evidence in
    // the retiredGroups trail (kill(-pgid, 0) answered ESRCH).
    REQUIRE( registry.unload( kPluginId ) );
    snapshot = stack.runtime->diagnosticsSnapshot();
    REQUIRE( snapshot["retiredGroups"].isMember( kPluginId ) );
    const std::string state = snapshot["retiredGroups"][ kPluginId ].asString();
    // EPERM containers report "unknown" honestly; a false "yes" would be
    // a lie and a "no" without ESRCH evidence impossible.
    REQUIRE( ( state == "no" || state == "unknown" ) );
    if ( state == "unknown" )
        WARN( "process-group probe could not decide (EPERM?); honest unknown recorded" );
}
#endif

// -- plugin-platform 9.0: M4/M5 full contribution surfaces ----------------------

TEST_CASE( "dataProvider round-trip and declared-scheme gate over the worker",
           "[hostprocess][providers][p12]" )
{
    Stack stack;
    auto &registry = PluginRegistry::instance();
    REQUIRE( loadOrExplain( kPluginId ) );
    REQUIRE( stack.sink.dataProviders.count( "test:iso-store" ) == 1 );
    auto &provider = stack.sink.dataProviders.at( "test:iso-store" );

    // discover: the enumeration surface (unfiltered by the scheme gate).
    // The data-provider proxy wraps worker answers in {"result": ...}.
    Json::Value items = provider->discover( Json::Value( Json::objectValue ) )["result"];
    REQUIRE( items.isArray() );
    REQUIRE( items.size() == 2 );

    // inspect/open on a DECLARED scheme: honest envelope round-trip.
    Json::Value metadata = provider->inspect( "isodb://grid" )["result"];
    REQUIRE( metadata["provider"].asString() == "isolation_plugin" );
    Json::Value reference = provider->open( "isodb://grid" )["result"];
    REQUIRE( reference["kind"].asString() == "table" );
    REQUIRE( std::filesystem::exists( reference["path"].asString() ) );

    // open with an UNDECLARED scheme: typed worker-side policy refusal.
    Json::Value refused = provider->open( "otherscheme://grid" );
    REQUIRE( refused["success"].asBool() == false );
    REQUIRE( refused["error"]["code"].asString() == "E5005" );
    REQUIRE( refused["error"]["message"].asString().find( "otherscheme" )
             != std::string::npos );

    REQUIRE( registry.unload( kPluginId ) );
}

TEST_CASE( "model runtime identity infer is a known-answer round-trip",
           "[hostprocess][model][p12]" )
{
    Stack stack;
    auto &registry = PluginRegistry::instance();
    REQUIRE( loadOrExplain( kPluginId ) );
    REQUIRE( stack.sink.modelFactories.count( "iso-identity" ) == 1 );

    std::string error;
    PluginModelRequestV1 request;
    request.modelName = "identity-fixture";
    auto runtime = stack.sink.modelFactories.at( "iso-identity" )( request, error );
    REQUIRE( runtime != nullptr );
    REQUIRE( runtime->backendName() == "iso-identity" );

    exprs::PluginTensorV1 input;
    input.data = { 1.f, 2.f, 3.f, 4.f, 5.f, 6.f };
    input.batch = 1;
    input.channels = 2;
    input.rows = 1;
    input.cols = 3;
    auto result = runtime->infer( input, "output" );
    REQUIRE( result.success );
    REQUIRE( result.output.data == input.data ); // exact identity, no tolerance
    REQUIRE( result.output.channels == 2 );
    REQUIRE( result.output.cols == 3 );

    REQUIRE( registry.unload( kPluginId ) );
}

TEST_CASE( "worker serializes concurrent model infer into one runtime (Track 13)",
           "[hostprocess][model][concurrency][serialize]" )
{
    Stack stack;
    auto &registry = PluginRegistry::instance();
    REQUIRE( loadOrExplain( kPluginId ) );
    REQUIRE( stack.sink.modelFactories.count( "iso-stateful" ) == 1 );

    std::string error;
    PluginModelRequestV1 request;
    request.modelName = "stateful-fixture";
    // ONE host-side proxy — in production the registry hands every caller
    // the same cached session object, so concurrent infer lands on the same
    // runtime instance inside the worker.
    auto runtime = stack.sink.modelFactories.at( "iso-stateful" )( request, error );
    REQUIRE( runtime );

    // IPluginModelRuntimeV1 documents no thread-safety contract; the
    // worker's ModelRuntimeCache::infer mutex is the serialization. The
    // iso-stateful fixture is deliberately non-reentrant (a shared scratch
    // is verified after an interleaving window), so any torn forward comes
    // back success=false. Removing that mutex makes this test fail in
    // bulk; with it, every request answers with its own pattern.
    constexpr int kThreads = 6;
    constexpr int kRounds = 6;
    std::atomic<int> torn{ 0 };
    std::atomic<int> ok{ 0 };
    std::vector<std::thread> threads;
    for ( int threadIdx = 0; threadIdx < kThreads; ++threadIdx )
    {
        threads.emplace_back( [ &runtime, &torn, &ok, threadIdx ] {
            for ( int round = 0; round < kRounds; ++round )
            {
                exprs::PluginTensorV1 input;
                input.batch = 1;
                input.channels = 1;
                input.rows = 1;
                input.cols = 4;
                const float tag = static_cast<float>( threadIdx * 100 + round ) + 1.0f;
                input.data.assign( 4, tag );
                const auto result = runtime->infer( input, "output" );
                if ( result.success && result.output.data == input.data )
                    ok.fetch_add( 1 );
                else
                    torn.fetch_add( 1 );
            }
        } );
    }
    for ( std::thread &thread : threads )
        thread.join();

    INFO( "torn=" << torn.load() << " ok=" << ok.load() );
    CHECK( ok.load() == kThreads * kRounds );
    REQUIRE( torn.load() == 0 );

    REQUIRE( registry.unload( kPluginId ) );
}

TEST_CASE( "agent tool executes through the SpatialTool envelope",
           "[hostprocess][agenttool][p12]" )
{
    Stack stack;
    auto &registry = PluginRegistry::instance();
    REQUIRE( loadOrExplain( kPluginId ) );
    REQUIRE( stack.sink.agentTools.count( "test:iso-tool" ) == 1 );

    Json::Value params( Json::objectValue );
    params["query"] = "hello";
    Json::Value envelope = stack.sink.agentTools.at( "test:iso-tool" )->execute( params );
    REQUIRE( envelope["success"].asBool() );
    REQUIRE( envelope["result"]["tool"].asString() == "test:iso-tool" );
    REQUIRE( envelope["result"]["echo"]["query"].asString() == "hello" );

    REQUIRE( registry.unload( kPluginId ) );
}

TEST_CASE( "model framework gate refuses frameworks outside the declared access model",
           "[hostprocess][capabilities][p12]" )
{
    // Arm the gate by rewriting access AND rescanning discovery. Declaring
    // both registered frameworks is the positive control: the end-to-end
    // proxy path is healthy before the restrictive negative half.
    Json::Value access( Json::objectValue );
    Json::Value modelProvider( Json::objectValue );
    Json::Value frameworks( Json::arrayValue );
    frameworks.append( "iso-identity" );
    frameworks.append( "iso-stateful" );
    modelProvider["frameworks"] = frameworks;
    access["modelProvider"] = modelProvider;
    access["ui"] = true;

    Stack stack;
    writeManifest( access );
    refreshRegistry( *stack.runtime, stack.sink, stack.tempDir );
    auto &registry = PluginRegistry::instance();
    REQUIRE( loadOrExplain( kPluginId ) );
    REQUIRE( stack.sink.modelFactories.count( "iso-identity" ) == 1 );
    REQUIRE( stack.sink.modelFactories.count( "iso-stateful" ) == 1 );

    std::string error;
    PluginModelRequestV1 request;
    auto runtime = stack.sink.modelFactories.at( "iso-identity" )( request, error );
    REQUIRE( runtime != nullptr );
    REQUIRE( registry.unload( kPluginId ) );

    // Now permit only iso-identity. The fixture still registers iso-stateful
    // first, so an armed host gate must fail the whole load instead of
    // silently keeping the undeclared backend. Without the refresh above this
    // access object never reached the record and the gate was not armed.
    Json::Value restrictiveAccess( Json::objectValue );
    Json::Value restrictiveProvider( Json::objectValue );
    Json::Value restrictiveFrameworks( Json::arrayValue );
    restrictiveFrameworks.append( "iso-identity" );
    restrictiveProvider["frameworks"] = restrictiveFrameworks;
    restrictiveAccess["modelProvider"] = restrictiveProvider;
    writeManifest( restrictiveAccess );
    refreshRegistry( *stack.runtime, stack.sink, stack.tempDir );

    REQUIRE_FALSE( registry.load( kPluginId ) );
    REQUIRE( stack.sink.modelFactories.empty() );
    REQUIRE_FALSE( registry.isLoaded( kPluginId ) );
}

TEST_CASE( "ui.invoke validates events host-side before the worker (E6010)",
           "[hostprocess][uischema][p12]" )
{
    Stack stack;
    auto &registry = PluginRegistry::instance();
    REQUIRE( loadOrExplain( kPluginId ) );

    exprs::PluginDiagnosticLog uiLog;
    // A VALID event travels to the worker and answers (fixture echo).
    Json::Value event( Json::objectValue );
    event["contributionId"] = "dock.status";
    event["controlId"] = "ping";
    event["eventType"] = "clicked";
    auto ok = stack.runtime->invokeUi( kPluginId, event, 10000, uiLog );
    REQUIRE( ok["ok"].asBool() );

    // An UNKNOWN event type is refused host-side, typed E6010, and the
    // channel/worker stay perfectly healthy afterwards.
    event["eventType"] = "teleport";
    auto refused = stack.runtime->invokeUi( kPluginId, event, 10000, uiLog );
    REQUIRE_FALSE( refused["ok"].asBool() );
    REQUIRE( refused["code"].asString() == "E6010" );
    REQUIRE( refused["error"].asString().find( "teleport" ) != std::string::npos );

    // An oversized value is refused too.
    event["eventType"] = "custom";
    event["value"] = std::string( 8192, 'v' );
    auto oversized = stack.runtime->invokeUi( kPluginId, event, 10000, uiLog );
    REQUIRE_FALSE( oversized["ok"].asBool() );
    REQUIRE( oversized["code"].asString() == "E6010" );

    // The worker survived the refusals and still answers a valid event.
    Json::Value recovery( Json::objectValue );
    recovery["contributionId"] = "dock.status";
    recovery["controlId"] = "ping";
    recovery["eventType"] = "clicked";
    auto after = stack.runtime->invokeUi( kPluginId, recovery, 10000, uiLog );
    REQUIRE( after["ok"].asBool() );

    REQUIRE( registry.unload( kPluginId ) );
}

// -- 9.0 review remediation: end-to-end refusal + negotiation evidence --------

namespace {
/// Re-runs discovery against the CURRENT fixture manifest so capability-gate
/// tests can rewrite plugin.json after the Stack was constructed.
void refreshRegistry( sicnu::plugins::PluginHostProcessRuntime &runtime, TestSink &sink,
                      const std::string &tempDir )
{
    auto &registry = PluginRegistry::instance();
    PluginRegistryOptions options;
    options.roots = { std::filesystem::path( kFixtureDir ).parent_path().generic_string() };
    options.tempDirectory = tempDir;
    options.hostProcessWorkerPath = kWorkerPath;
    registry.setContributionSink( &sink );
    registry.setHostProcessRuntime( &runtime );
    registry.configure( options );
}
} // namespace

TEST_CASE( "protocol 1.2 directional caps survive the negotiated path end-to-end",
           "[hostprocess][p12][caps]" )
{
    // THE regression evidence for the 1.1 defect fix: a manifest declaring
    // ONLY a small maxRequestBytes must NOT cap worker->host responses.
    // Old behavior: limits.maxFrameBytes = min(req, resp) = 64 KiB was sent
    // and applied to BOTH worker directions -> the ~1 MiB flood response hit
    // the worker's send cap (E6003) and tore the channel down.
    Stack stack;
    // Re-write the manifest with the quota declared (writeManifest has no
    // quotas parameter, so extend the JSON after writing): ONLY a small
    // request quota; the response direction keeps a 4 MiB quota so the
    // probe response (~1 MiB) is legal.
    Json::Value quotas( Json::objectValue );
    quotas["maxRequestBytes"] = Json::Value( Json::Int64( 65536 ) );
    quotas["maxResponseBytes"] = Json::Value( Json::Int64( 4L * 1024L * 1024L ) );
    writeManifest( Json::Value() );
    {
        std::ifstream in( std::string( kFixtureDir ) + "/plugin.json" );
        Json::Value manifest;
        Json::Reader reader;
        REQUIRE( reader.parse( in, manifest, false ) );
        in.close();
        manifest["quotas"] = quotas;
        Json::StreamWriterBuilder builder;
        builder["indentation"] = "  ";
        std::ofstream out( std::string( kFixtureDir ) + "/plugin.json", std::ios::trunc );
        std::unique_ptr<Json::StreamWriter> writer( builder.newStreamWriter() );
        writer->write( manifest, &out );
        out << "\n";
    }
    refreshRegistry( *stack.runtime, stack.sink, stack.tempDir );

    auto &registry = PluginRegistry::instance();
    REQUIRE( loadOrExplain( kPluginId ) );

    // SMALL request, ~1 MiB response: the 64 KiB request cap governs only
    // the host->worker direction. Old behavior applied the shared fallback
    // min(req, resp) = 64 KiB to BOTH worker directions, so this response
    // was refused E6003 and tore the channel down.
    Json::Value params( Json::objectValue );
    params["bytes"] = Json::Value( Json::Int64( 1024 * 1024 ) );
    Json::Value flooded = runOperator( stack, "test:iso-flood", params );
    INFO( "flood result: " << Json::writeString( Json::StreamWriterBuilder(), flooded ) );
    REQUIRE( flooded["success"].asBool() );
    REQUIRE( flooded["blob"].asString().size() == 1024u * 1024u );

    REQUIRE( registry.unload( kPluginId ) );
}

TEST_CASE( "explicit access ui:false refuses declarative UI end-to-end (E5005)",
           "[hostprocess][capabilities][p12]" )
{
    Stack stack;
    Json::Value access( Json::objectValue );
    access["ui"] = false;
    writeManifest( access );
    refreshRegistry( *stack.runtime, stack.sink, stack.tempDir );

    auto &registry = PluginRegistry::instance();
    REQUIRE( loadOrExplain( kPluginId ) );

    exprs::PluginDiagnosticLog uiLog;
    Json::Value described = stack.runtime->describeUiSchema( kPluginId, uiLog );
    REQUIRE_FALSE( described["ok"].asBool() );
    REQUIRE( described["code"].asString() == "E5005" );

    Json::Value event( Json::objectValue );
    event["contributionId"] = "dock.status";
    event["controlId"] = "ping";
    event["eventType"] = "clicked";
    Json::Value invoked = stack.runtime->invokeUi( kPluginId, event, 5000, uiLog );
    REQUIRE_FALSE( invoked["ok"].asBool() );
    REQUIRE( invoked["code"].asString() == "E5005" );

    // The refusal is policy, not breakage: the worker is still alive.
    REQUIRE( stack.runtime->isWorkerAlive( kPluginId ) );
    REQUIRE( registry.unload( kPluginId ) );
}

TEST_CASE( "model framework outside the declared access model fails the load typed",
           "[hostprocess][capabilities][p12]" )
{
    // The fixture registers framework "iso-identity"; declaring a DIFFERENT
    // framework list means the worker's registration report contains a
    // framework the declared access model does not allow -> the host gate
    // refuses the whole load (typed E5005), nothing stays registered.
    Stack stack;
    Json::Value access( Json::objectValue );
    Json::Value modelProvider( Json::objectValue );
    Json::Value frameworks( Json::arrayValue );
    frameworks.append( "some-other-framework" );
    modelProvider["frameworks"] = frameworks;
    access["modelProvider"] = modelProvider;
    writeManifest( access );
    refreshRegistry( *stack.runtime, stack.sink, stack.tempDir );

    auto &registry = PluginRegistry::instance();
    REQUIRE_FALSE( registry.load( kPluginId ) );
    bool sawTypedRefusal = false;
    const exprs::PluginDiagnosticLog itemDiagSnapshot = registry.diagnostics();
    for ( const auto &item : itemDiagSnapshot.items() )
    {
        if ( item.code == PluginDiagnosticCode::PermissionDenied
             && item.message.find( "E5005" ) != std::string::npos )
            sawTypedRefusal = true;
    }
    REQUIRE( sawTypedRefusal );
    REQUIRE( stack.sink.modelFactories.empty() ); // nothing half-registered
    REQUIRE_FALSE( stack.runtime->isWorkerAlive( kPluginId ) );
}

// -- plugin-platform 12.0: repeated lifecycle cycles return to baseline -------------

/// Counts live host-process worker entries from the runtime snapshot.
int liveWorkerEntries( sicnu::plugins::PluginHostProcessRuntime &runtime )
{
    const Json::Value snapshot = runtime.diagnosticsSnapshot();
    int live = 0;
    if ( snapshot.isMember( "plugins" ) && snapshot[ "plugins" ].isObject() )
    {
        for ( const std::string &key : snapshot[ "plugins" ].getMemberNames() )
        {
            const Json::Value &entry = snapshot[ "plugins" ][ key ];
            if ( entry.isObject() && entry.isMember( "workerAlive" )
                 && entry[ "workerAlive" ].asBool() )
                ++live;
        }
    }
    return live;
}

TEST_CASE( "repeated load/unload cycles return handles and workers to baseline",
           "[hostprocess][lifecycle][p12]" )
{
    Stack stack;
    auto &registry = PluginRegistry::instance();

    // Baseline: fresh registry, nothing loaded, no live worker entry.
    REQUIRE( liveWorkerEntries( *stack.runtime ) == 0 );
    REQUIRE( registry.loadedPluginIds().empty() );

    // Five clean cycles: load registers the proxy contributions, unload
    // revokes them and reaps the worker.
    for ( int cycle = 0; cycle < 5; ++cycle )
    {
        REQUIRE( loadOrExplain( kPluginId ) );
        REQUIRE( stack.sink.operators.count( "test:iso-echo" ) == 1 );
        REQUIRE( liveWorkerEntries( *stack.runtime ) == 1 );
        Json::Value params( Json::objectValue );
        params["after"] = "cycle";
        Json::Value echo = runOperator( stack, "test:iso-echo", params );
        REQUIRE( echo["success"].asBool() );
        REQUIRE( registry.unload( kPluginId ) );
        REQUIRE( stack.sink.operators.empty() );
        REQUIRE( liveWorkerEntries( *stack.runtime ) == 0 );
        REQUIRE( registry.loadedPluginIds().empty() );
    }
    REQUIRE( liveWorkerEntries( *stack.runtime ) == 0 );
    REQUIRE( registry.loadedPluginIds().empty() );
}

TEST_CASE( "in-flight proxy cannot respawn a worker after unloadPlugin (#1383)",
           "[hostprocess][lifecycle][unload]" )
{
    Stack stack;
    auto &registry = PluginRegistry::instance();
    REQUIRE( loadOrExplain( kPluginId ) );
    REQUIRE( liveWorkerEntries( *stack.runtime ) == 1 );

    // Hold a proxy instance the way an in-flight call does: the shared
    // entry outlives the unload (plugin_host_session.h:18-21), and this
    // path carries NO execution lease, so the registry drain never waits
    // for it.
    auto factoryIterator = stack.sink.operators.find( "test:iso-echo" );
    REQUIRE( factoryIterator != stack.sink.operators.end() );
    std::unique_ptr<sicnu::operators::RSOperator> proxy = factoryIterator->second();

    REQUIRE( registry.unload( kPluginId ) );
    REQUIRE( liveWorkerEntries( *stack.runtime ) == 0 );

    // The call must refuse typed: the entry is retired, so recovery must
    // not resurrect a worker nobody hosts (pre-fix this echo SUCCEEDED on
    // a respawned orphan worker invisible to diagnostics).
    Json::Value refused;
    bool threw = false;
    try
    {
        sicnu::operators::RSOperatorContext context;
        refused = proxy->run( Json::Value( Json::objectValue ), context );
    }
    catch ( const sicnu::operators::RSOperatorError &error )
    {
        threw = true;
        CHECK( error.message().find( "E6005" ) != std::string::npos );
    }
    CHECK( threw );
    CHECK( ( !refused.isMember( "success" ) || !refused["success"].asBool() ) );

    // And nothing came back alive: the diagnostics surface (mSessions)
    // stays empty — with the fix there is no orphan entry to hide.
    CHECK( liveWorkerEntries( *stack.runtime ) == 0 );
    CHECK( registry.loadedPluginIds().empty() );

    // A clean reload still works afterwards (retirement did not poison the
    // plugin record).
    REQUIRE( loadOrExplain( kPluginId ) );
    Json::Value params( Json::objectValue );
    params["after"] = "reload";
    Json::Value echo = runOperator( stack, "test:iso-echo", params );
    REQUIRE( echo["success"].asBool() );
    REQUIRE( registry.unload( kPluginId ) );
    REQUIRE( liveWorkerEntries( *stack.runtime ) == 0 );
}

TEST_CASE( "repeated crash/restart cycles return handles and workers to baseline",
           "[hostprocess][crash][lifecycle][p12]" )
{
    Stack stack;
    auto &registry = PluginRegistry::instance();

    // Between cycles: load, crash the worker, let the proxy exhaust its
    // bounded recovery, unload cleanly. The worker entry must be gone each
    // time — no leaked sessions across repeated crashes.
    for ( int cycle = 0; cycle < 3; ++cycle )
    {
        REQUIRE( loadOrExplain( kPluginId ) );
        REQUIRE( liveWorkerEntries( *stack.runtime ) == 1 );

        Json::Value crash = runOperator( stack, "test:iso-crash", Json::Value() );
        REQUIRE( crash["__operatorError"].asBool() );

        // unloadAll at the end of each cycle reaps whatever survived the
        // crash (kill ladder) — the registry must report nothing loaded.
        REQUIRE( registry.unload( kPluginId ) );
        REQUIRE( liveWorkerEntries( *stack.runtime ) == 0 );
        REQUIRE( registry.loadedPluginIds().empty() );
        REQUIRE( stack.sink.operators.empty() );

        // A fresh load after the crash works again (bounded recovery did not
        // poison the plugin).
        REQUIRE( loadOrExplain( kPluginId ) );
        Json::Value params( Json::objectValue );
        params["after"] = "recovered";
        Json::Value echo = runOperator( stack, "test:iso-echo", params );
        REQUIRE( echo["success"].asBool() );
        REQUIRE( registry.unload( kPluginId ) );
        REQUIRE( liveWorkerEntries( *stack.runtime ) == 0 );
    }
    REQUIRE( liveWorkerEntries( *stack.runtime ) == 0 );
    REQUIRE( registry.loadedPluginIds().empty() );
}

TEST_CASE( "restart exhaustion keeps the host alive and the state honest",
           "[hostprocess][crash][restart-exhaustion][p12]" )
{
    // A request can span both the original and the restarted worker's exits.
    Stack stack( 20000 );
    auto &registry = PluginRegistry::instance();
    REQUIRE( loadOrExplain( kPluginId ) );

    // Exhaustion is OBSERVABLE, not inferred: the typed refusal the proxy
    // returns once the restart budget is spent names the policy explicitly.
    // (The exact respawn count varies with worker-death timing - a crash and a
    // kill-ladder termination both spend the budget - so the counter is
    // reported for evidence, while the refusal MESSAGE is the contract.)
    bool sawExhaustedRefusal = false;
    for ( int attempt = 0; attempt < 6; ++attempt )
    {
        Json::Value crash = runOperator( stack, "test:iso-crash", Json::Value() );
        INFO( "attempt=" << attempt << ": " << crash.get( "message", "" ).asString() );
        REQUIRE( crash["__operatorError"].asBool() );
        REQUIRE( crash["code"].asString() == "4002" ); // typed E6005 refusal
        const std::string message = crash.get( "message", "" ).asString();
        if ( message.find( "restart policy exhausted" ) != std::string::npos )
            sawExhaustedRefusal = true;
    }
    REQUIRE( sawExhaustedRefusal );
    {
        const Json::Value snapshot = stack.runtime->diagnosticsSnapshot();
        const Json::Value &policy = snapshot[ "restartPolicy" ];
        REQUIRE( policy.isObject() );
        const int restartCount = policy.get( "restartCount", 0 ).asInt();
        INFO( "restartCount=" << restartCount << " maxRestarts="
                                  << policy.get( "maxRestarts", 0 ).asInt() );
        REQUIRE( restartCount >= 1 ); // at least one bounded respawn happened
        // Honest liveness (the other half of "state honest"): the budget is
        // spent, so the last worker's crash must be VISIBLE — a session that
        // still claims alive here is the stuck-liveness bug from CI #1415
        // (EOF-before-zombie window left isAlive() true for a dead worker).
        const Json::Value &entry = snapshot[ "plugins" ][ kPluginId ];
        REQUIRE( entry.isObject() );
        CHECK( entry.get( "workerAlive", true ).asBool() == false );
    }

    // The reload path is the operator: after the policy exhausted, unload +
    // load brings a fresh worker and the plugin is usable again.
    REQUIRE( registry.unload( kPluginId ) );
    REQUIRE( loadOrExplain( kPluginId ) );
    Json::Value params( Json::objectValue );
    params["after"] = "post-exhaustion";
    Json::Value echo = runOperator( stack, "test:iso-echo", params );
    REQUIRE( echo["success"].asBool() );
    REQUIRE( registry.unload( kPluginId ) );
    REQUIRE( liveWorkerEntries( *stack.runtime ) == 0 );
    REQUIRE( registry.loadedPluginIds().empty() );
}

TEST_CASE( "deadline failure remains distinct from crash recovery",
           "[hostprocess][crash][restart-exhaustion][regression]" )
{
    // Negative control for the crash-recovery oracle below: a request that
    // really does exceed its deadline must remain E6004/4100. Collapsing all
    // worker deaths into the crash code would make the recovery test pass for
    // the wrong reason. iso-hang cannot answer before the 50 ms deadline, and
    // a 1 ms grace period makes the forced kill prompt without sleeps.
    Stack stack( 50, 1 );
    auto &registry = PluginRegistry::instance();
    REQUIRE( loadOrExplain( kPluginId ) );

    const Json::Value timeout = runOperator( stack, "test:iso-hang", Json::Value() );
    REQUIRE( timeout[ "__operatorError" ].asBool() );
    REQUIRE( timeout[ "code" ].asString() == "4100" );
    REQUIRE( timeout[ "message" ].asString().find( "E6004" ) != std::string::npos );

    const Json::Value afterTimeout = stack.runtime->diagnosticsSnapshot();
    REQUIRE( afterTimeout[ "plugins" ][ kPluginId ][ "workerAlive" ].asBool() == false );
    REQUIRE( afterTimeout[ "restartPolicy" ][ "restartCount" ].asInt() == 0 );

    // The next call performs the one bounded recovery and proves the killed
    // worker was actually replaced, not merely accounted as dead.
    const Json::Value echo = runOperator( stack, "test:iso-echo", Json::Value() );
    REQUIRE( echo[ "success" ].asBool() );
    const Json::Value recovered = stack.runtime->diagnosticsSnapshot();
    REQUIRE( recovered[ "plugins" ][ kPluginId ][ "lastFailure" ].isNull() );
    REQUIRE( recovered[ "restartPolicy" ][ "restartCount" ].asInt() == 1 );

    REQUIRE( registry.unload( kPluginId ) );
    REQUIRE( liveWorkerEntries( *stack.runtime ) == 0 );
    REQUIRE( registry.loadedPluginIds().empty() );
}

#ifndef _WIN32
TEST_CASE( "auto-reaped worker death still drives recovery and the restart counter",
           "[hostprocess][crash][restart-exhaustion][p12][regression]" )
{
    // Regression for the CI failure on #1415 (restartCount=0 with the budget
    // reported exhausted). Two environment-dependent paths pinned the
    // session's liveness flag true for a DEAD worker, so the proxy never
    // entered recovery and respawn() never incremented the counter:
    //   1. EOF-before-zombie: a dying task closes its IPC fds (channel EOF)
    //      in exit_files BEFORE it becomes reapable in exit_notify; under
    //      load the window stretches, and waitpid(WNOHANG)==0 was trusted as
    //      "still alive".
    //   2. Auto-reap: when the embedding process ignores SIGCHLD (a
    //      disposition inherited across exec from some CI runners), the
    //      kernel reaps the worker instantly and waitpid() fails with
    //      ECHILD — also treated as "still alive".
    // Path 2 is forced DETERMINISTICALLY here by ignoring SIGCHLD for the
    // duration of this case; the fix (ECHILD = dead, EOF = death evidence)
    // must keep recovery — and the counter — working regardless.
    struct SigchldAutoReapGuard
    {
        struct sigaction previous;
        SigchldAutoReapGuard()
        {
            struct sigaction action = {};
            action.sa_handler = SIG_IGN;
            sigemptyset( &action.sa_mask );
            action.sa_flags = SA_NOCLDWAIT;
            ::sigaction( SIGCHLD, &action, &previous );
        }
        ~SigchldAutoReapGuard() { ::sigaction( SIGCHLD, &previous, nullptr ); }
    } const sigchldGuard;

    Stack stack;
    auto &registry = PluginRegistry::instance();
    REQUIRE( loadOrExplain( kPluginId ) );

    // The crash kills the worker; with auto-reap no waitpid() status can
    // EVER be collected for it. Pre-fix the session stayed "alive", the call
    // spun on the dead channel and refused WITHOUT a respawn (restartCount
    // stayed 0); post-fix recovery runs. A legitimately slow abort/core-dump
    // path may lose the 6 s deadline race first, so both typed outcomes are
    // accepted here; the invariants below are what prove recovery happened.
    const Json::Value crash = runOperator( stack, "test:iso-crash", Json::Value() );
    INFO( "crash result: "
          << Json::writeString( Json::StreamWriterBuilder(), crash ) );
    REQUIRE( crash[ "__operatorError" ].asBool() );
    const std::string crashCode = crash[ "code" ].asString();
    const std::string crashMessage = crash[ "message" ].asString();
    const bool crashed = crashCode == "4002"
                         && crashMessage.find( "E6005" ) != std::string::npos;
    const bool timedOut = crashCode == "4100"
                          && crashMessage.find( "E6004" ) != std::string::npos;
    INFO( "crashCode=" << crashCode << " message=" << crashMessage );
    REQUIRE( ( crashed || timedOut ) );

    // Restarts the crash call itself caused; the echo below must add one more.
    int restartsAfterCrash = -1;
    {
        const Json::Value snapshot = stack.runtime->diagnosticsSnapshot();
        const Json::Value &entry = snapshot[ "plugins" ][ kPluginId ];
        REQUIRE( entry.isObject() );
        CHECK( entry.get( "workerAlive", true ).asBool() == false );
        const Json::Value &failure = entry[ "lastFailure" ];
        REQUIRE( failure.isObject() );
        CHECK( ( failure.get( "status", "" ).asString() == "E6004"
                 || failure.get( "status", "" ).asString() == "E6005" ) );
        CHECK_FALSE( failure.get( "message", "" ).asString().empty() );
        // Immediate crash: the proxy respawned once and replayed the crash.
        // Deadline win: the proxy either threw before entering its retry loop
        // (no respawn yet), or after the respawn, when the replayed crash lost
        // the deadline race as well — a slow abort path under the sanitizers
        // does that. One call recovers at most once, so it is 0 or 1.
        restartsAfterCrash = snapshot[ "restartPolicy" ][ "restartCount" ].asInt();
        INFO( "restartsAfterCrash=" << restartsAfterCrash );
        // A plain bool: Catch2's decomposition cannot print a conditional.
        const bool restartsAsExpected = crashed ? restartsAfterCrash == 1
                                                : ( restartsAfterCrash == 0
                                                    || restartsAfterCrash == 1 );
        CHECK( restartsAsExpected );
    }

    // Recovery must be real, not just accounted: a respawned worker serves
    // a fresh request. This also covers the timeout branch, where the worker
    // the deadline killed is recovered by this call — one more restart.
    const Json::Value echo = runOperator( stack, "test:iso-echo", Json::Value() );
    REQUIRE( echo[ "success" ].asBool() );

    {
        const Json::Value snapshot = stack.runtime->diagnosticsSnapshot();
        const Json::Value &policy = snapshot[ "restartPolicy" ];
        REQUIRE( policy.isObject() );
        INFO( "restartCount=" << policy.get( "restartCount", 0 ).asInt() );
        REQUIRE( policy.get( "restartCount", 0 ).asInt() == restartsAfterCrash + 1 );
        const Json::Value &entry = snapshot[ "plugins" ][ kPluginId ];
        REQUIRE( entry.isObject() );
        CHECK( entry.get( "workerAlive", true ).asBool() );
        CHECK( entry[ "lastFailure" ].isNull() );
    }

    REQUIRE( registry.unload( kPluginId ) );
    REQUIRE( liveWorkerEntries( *stack.runtime ) == 0 );
    REQUIRE( registry.loadedPluginIds().empty() );
}
#endif

TEST_CASE( "concurrent close of a live worker leaves no orphan entries",
           "[hostprocess][lifecycle][concurrency][p12]" )
{
    Stack stack;
    auto &registry = PluginRegistry::instance();
    REQUIRE( loadOrExplain( kPluginId ) );
    REQUIRE( liveWorkerEntries( *stack.runtime ) == 1 );

    // Simultaneous unloads: exactly one wins the drain; every caller must
    // observe a consistent end state (no double-free, no leaked session).
    std::atomic<int> successes{ 0 };
    std::atomic<int> refusals{ 0 };
    std::vector<std::thread> unloaders;
    for ( int i = 0; i < 4; ++i )
    {
        unloaders.emplace_back( [&registry, &successes, &refusals]() {
            if ( registry.unload( kPluginId ) )
                successes.fetch_add( 1 );
            else
                refusals.fetch_add( 1 );
        } );
    }
    for ( auto &thread : unloaders )
        thread.join();
    INFO( "unload successes: " << successes.load() << ", refusals: " << refusals.load() );
    REQUIRE( successes.load() >= 1 );
    REQUIRE( successes.load() + refusals.load() == 4 );
    REQUIRE_FALSE( registry.isLoaded( kPluginId ) );
    REQUIRE( liveWorkerEntries( *stack.runtime ) == 0 );
    REQUIRE( registry.loadedPluginIds().empty() );
}

// ---------------------------------------------------------------------------
// Hardening 15/20: the POSIX spawn path must pre-check the worker binary —
// a missing worker used to burn the FULL handshake timeout and surface as a
// misleading IpcProtocolError instead of the typed HostProcessUnavailable the
// Windows branch already produced.
// ---------------------------------------------------------------------------

TEST_CASE( "missing worker binary fails fast with a typed diagnostic (hardening 15/20)",
           "[hostprocess][p15]" )
{
    sicnu::plugins::PluginHostProcessSession::SpawnOptions options;
    options.workerPath = "/nonexistent/sicnu/exprs_plugin_host_worker_missing";
    options.pluginId = "org.exprs.test.missing-worker-p15";
    options.handshakeTimeoutMs = 15000;

    exprs::PluginDiagnosticLog diagnostics;
    const auto started = std::chrono::steady_clock::now();
    const auto session = sicnu::plugins::PluginHostProcessSession::spawn( options, diagnostics );
    const auto elapsedMs =
        std::chrono::duration_cast<std::chrono::milliseconds>( std::chrono::steady_clock::now()
                                                               - started )
            .count();

    REQUIRE( session == nullptr );
    // Fast typed refusal, with an order-of-magnitude margin below the full
    // handshake deadline. A regression to the wait-for-handshake path cannot
    // pass this bound (and would cost the full 15 s before failing).
    CHECK( elapsedMs < 1000 );
    bool typedFailure = false;
    for ( const PluginDiagnostic &item : diagnostics.items() )
    {
        if ( item.code == PluginDiagnosticCode::HostProcessUnavailable
             && item.message.find( "not found" ) != std::string::npos )
            typedFailure = true;
    }
    CHECK( typedFailure );
}

// ---------------------------------------------------------------------------

TEST_CASE( "record() snapshots stay valid across a refresh (issue #943)",
           "[hostprocess]" )
{
    // API ownership is a compile-time contract: record() hands the caller a
    // shared snapshot, never a pointer into the registry-owned record vector.
    using RecordSnapshot = decltype( PluginRegistry::instance().record( std::string() ) );
    static_assert( std::is_same_v<RecordSnapshot, std::shared_ptr<const PluginRecord>> );

    Stack stack;
    auto &registry = PluginRegistry::instance();
    auto before = registry.record( kPluginId );
    REQUIRE( before != nullptr );
    REQUIRE( before->state == PluginState::Validated );
    const std::string idBefore = before->id();
    const PluginState stateBefore = before->state;

    REQUIRE( loadOrExplain( kPluginId ) );
    auto loaded = registry.record( kPluginId );
    REQUIRE( loaded != nullptr );
    REQUIRE( loaded->state == PluginState::Loaded );

    // Snapshot independence is observable through a real state transition:
    // mutating the registry to Loaded must not rewrite the earlier snapshot.
    CHECK( before->state == stateBefore );

    registry.refresh();

    // Refresh replaces the registry's storage wholesale; the caller-owned
    // snapshot remains coherent and the fresh lookup observes current state.
    CHECK( before->id() == idBefore );
    CHECK( before->state == stateBefore );
    CHECK( registry.record( kPluginId ) != nullptr );
    REQUIRE( registry.unload( kPluginId ) );
}

// #2783: the Windows host-process worker used the ANSI GetModuleFileNameA /
// GetFileAttributesA for default path discovery and the spawn pre-check,
// while the actual spawn rides UTF-8 → UTF-16 CreateProcessW. Non-ASCII
// install paths failed the ANSI pre-check ("worker binary not found") even
// though the wide spawn would have launched. The Windows branches now use
// the wide APIs through the platform UTF-8 boundary helpers; this suite pins
// the contract on POSIX (the runtime branch actually executing here) and on
// the source of the two Windows sites.
TEST_CASE( "host-process worker path discovery keeps the UTF-8 boundary (_ocr_p1_2783)",
           "[plugin][host-process][ocr_p1_2783]" )
{
    SECTION( "POSIX default discovery resolves beside this executable" )
    {
        const std::string worker = sicnu::plugins::defaultPluginHostWorkerPath();
        REQUIRE( !worker.empty() );
        const auto slash = worker.find_last_of( '/' );
        REQUIRE( slash != std::string::npos );
        REQUIRE( worker.substr( slash + 1 ) == "exprs_plugin_host_worker" );
        // The parent is this test binary's directory (runtime output dir).
        const std::string parent = worker.substr( 0, slash );
        REQUIRE( !parent.empty() );
    }

    SECTION( "source contract: the two Windows sites use wide APIs" )
    {
        auto readRepo = []( const char *relative ) {
            std::ifstream in( std::string( CMAKE_SOURCE_DIR ) + "/" + relative );
            REQUIRE( in.good() );
            std::ostringstream ss;
            ss << in.rdbuf();
            return ss.str();
        };
        const std::string runtime =
            readRepo( "src/plugins/host/plugin_host_process_runtime.cpp" );
        const std::string session =
            readRepo( "src/plugins/host/plugin_host_session.cpp" );

        // Default discovery decodes through the wide API and returns UTF-8.
        REQUIRE( runtime.find( "GetModuleFileNameW" ) != std::string::npos );
        REQUIRE( runtime.find( "GetModuleFileNameA" ) == std::string::npos );
        REQUIRE( runtime.find( "portable::pathToUtf8" ) != std::string::npos );
        // The pre-check widens through the UTF-8 boundary helper.
        REQUIRE( session.find( "GetFileAttributesW" ) != std::string::npos );
        REQUIRE( session.find( "portable::widePathFromUtf8" ) != std::string::npos );
        REQUIRE( session.find( "GetFileAttributesA" ) == std::string::npos );
    }
}
