// tests/fixtures/isolation_plugin/isolation_plugin.cpp — fixture native
// plugin for the host-process runtime suites (isolation runtime 5.0).
// Operators deliberately exercise the crash/hang/flood/slow paths so the
// launcher's typed failures, kill ladder and restart policy can be tested
// against a REAL misbehaving plugin — the fixture itself is the adversary.
//
//   test:iso-echo    progress + echo (the healthy round-trip)
//   test:iso-crash   abort()s the worker process
//   test:iso-hang    spins until cancelled (deadline/kill-ladder target)
//   test:iso-flood   returns a 64 MiB string (frame-cap target)
//   test:iso-slow    sleeps 3 s, then returns (cancel target)
//   test:iso-gate    blocks until N instances run CONCURRENTLY (protocol
//                    1.1 dispatch-width target; returns the observed peak)
//   test:iso-spawn   spawns a sleeping grandchild process (orphan-kill
//                    target for the process-group kill ladder)
#include "exprs/plugin_interface.h"
#include "exprs/plugin_ui_schema.h"

#include "operators/framework/rs_operator.h"
#include "operators/framework/rs_operator_context.h"
#include "operators/framework/rs_operator_error.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <fstream>
#include <json/json.h>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#else
#include <sys/resource.h>
#include <unistd.h>
#endif

namespace {

using sicnu::operators::RSOperator;
using sicnu::operators::RSOperatorContext;

class EchoOperator : public RSOperator
{
public:
    std::string name() const override { return "test:iso-echo"; }
    std::string displayName() const override { return "Isolation Echo"; }
    std::string group() const override { return "test"; }
    std::string description() const override { return "Host-process round-trip fixture"; }

    Json::Value schema() const override
    {
        Json::Value schema( Json::objectValue );
        schema["type"] = "object";
        return schema;
    }

    Json::Value run( const Json::Value &params, RSOperatorContext &context ) override
    {
        context.reportProgress( 0.5, "halfway" );
        context.reportProgress( 1.0, "done" );
        Json::Value result( Json::objectValue );
        result["success"] = true;
        result["echo"] = params;
        result["worker"] = "isolation_plugin";
        return result;
    }
};

class CrashOperator : public RSOperator
{
public:
    std::string name() const override { return "test:iso-crash"; }
    std::string displayName() const override { return "Isolation Crash"; }
    std::string group() const override { return "test"; }
    std::string description() const override { return "Aborts the worker process"; }

    Json::Value schema() const override
    {
        Json::Value schema( Json::objectValue );
        schema["type"] = "object";
        return schema;
    }

    Json::Value run( const Json::Value &, RSOperatorContext & ) override
    {
        std::fprintf( stderr, "isolation_plugin: deliberate crash\n" );
        std::fflush( stderr );
        // Hard fault (NOT std::abort): the debug CRT turns abort() into a
        // modal report dialog / cooperative exit that would not produce a
        // real crash — the suite needs a genuine fault for the kill and
        // recovery ladder.
#ifdef _WIN32
        *( volatile int * ) nullptr = 0;
#else
        // Keep this a process-death adversary, not a core-dump timing test.
        // abort() does not close the IPC fds until the kernel finishes its
        // core-dump action; a large dump or a host crash helper can therefore
        // exceed the request deadline and turn an otherwise immediate crash
        // into a legitimate E6004/4100 timeout. The fixture never needs a core.
        struct rlimit coreLimit {};
        coreLimit.rlim_cur = 0;
        coreLimit.rlim_max = 0;
        (void)::setrlimit( RLIMIT_CORE, &coreLimit );
        std::abort();
#endif
        return Json::Value( Json::objectValue ); // not reached
    }
};

class HangOperator : public RSOperator
{
public:
    std::string name() const override { return "test:iso-hang"; }
    std::string displayName() const override { return "Isolation Hang"; }
    std::string group() const override { return "test"; }
    std::string description() const override { return "Spins until cancelled"; }

    Json::Value schema() const override
    {
        Json::Value schema( Json::objectValue );
        schema["type"] = "object";
        return schema;
    }

    Json::Value run( const Json::Value &, RSOperatorContext &context ) override
    {
        while ( !context.isCancelled() )
            std::this_thread::sleep_for( std::chrono::milliseconds( 50 ) );
        throw sicnu::operators::RSOperatorError( sicnu::operators::ErrorCode::Cancelled,
                                                 "hang released by cancel" );
    }
};

class FloodOperator : public RSOperator
{
public:
    std::string name() const override { return "test:iso-flood"; }
    std::string displayName() const override { return "Isolation Flood"; }
    std::string group() const override { return "test"; }
    std::string description() const override { return "Returns a 64 MiB payload"; }

    Json::Value schema() const override
    {
        Json::Value schema( Json::objectValue );
        schema["type"] = "object";
        return schema;
    }

    Json::Value run( const Json::Value &params, RSOperatorContext & ) override
    {
        // Optional "bytes" parameter lets suites probe directional caps with
        // a SMALL request and a LARGE response; the default stays 64 MiB
        // (the frame-cap adversary the original suites rely on).
        long long bytes = params.get( "bytes", Json::Value( Json::Int64( 64L * 1024L * 1024L ) ) )
                              .asInt64();
        bytes = std::max( 1024LL, std::min( 64LL * 1024LL * 1024LL, bytes ) );
        Json::Value result( Json::objectValue );
        result["success"] = true;
        result["blob"] = std::string( static_cast<size_t>( bytes ), 'f' );
        return result;
    }
};

class SlowOperator : public RSOperator
{
public:
    std::string name() const override { return "test:iso-slow"; }
    std::string displayName() const override { return "Isolation Slow"; }
    std::string group() const override { return "test"; }
    std::string description() const override { return "Sleeps 3 s, then returns"; }

    Json::Value schema() const override
    {
        Json::Value schema( Json::objectValue );
        schema["type"] = "object";
        return schema;
    }

    Json::Value run( const Json::Value &params, RSOperatorContext &context ) override
    {
        // Bounded, parameterized duration (protocol 1.1 suites use short
        // slices; "ms" gives sub-second precision for escalation margins).
        int ms = params.isMember( "ms" ) ? params.get( "ms", 3000 ).asInt()
                                         : params.get( "seconds", 3 ).asInt() * 1000;
        ms = std::max( 100, std::min( 30000, ms ) );
        const auto deadline =
            std::chrono::steady_clock::now() + std::chrono::milliseconds( ms );
        while ( std::chrono::steady_clock::now() < deadline && !context.isCancelled() )
            std::this_thread::sleep_for( std::chrono::milliseconds( 50 ) );
        if ( context.isCancelled() )
            throw sicnu::operators::RSOperatorError( sicnu::operators::ErrorCode::Cancelled,
                                                     "slow operator cancelled" );
        Json::Value result( Json::objectValue );
        result["success"] = true;
        result["slept"] = true;
        result["ms"] = ms;
        return result;
    }
};

/// Process-global rendezvous for the concurrency gate: counts instances
/// currently inside run() and tracks the peak.
class GateCounter
{
public:
    static GateCounter &instance()
    {
        static GateCounter counter;
        return counter;
    }

    void enter()
    {
        std::lock_guard<std::mutex> lock( mMutex );
        if ( ++mActive > mPeak )
            mPeak = mActive;
        mCv.notify_all();
    }
    void leave()
    {
        std::lock_guard<std::mutex> lock( mMutex );
        --mActive;
        mCv.notify_all();
    }
    /// Waits until the running peak reaches @p expected (bounded).
    bool awaitPeak( int expected, int waitMs )
    {
        const auto deadline =
            std::chrono::steady_clock::now() + std::chrono::milliseconds( waitMs );
        std::unique_lock<std::mutex> lock( mMutex );
        while ( mPeak < expected && std::chrono::steady_clock::now() < deadline )
            mCv.wait_until( lock, deadline );
        return mPeak >= expected;
    }
    int peak() const
    {
        std::lock_guard<std::mutex> lock( mMutex );
        return mPeak;
    }

private:
    mutable std::mutex mMutex;
    std::condition_variable mCv;
    int mActive = 0;
    int mPeak = 0;
};

class GateOperator : public RSOperator
{
public:
    std::string name() const override { return "test:iso-gate"; }
    std::string displayName() const override { return "Isolation Gate"; }
    std::string group() const override { return "test"; }
    std::string description() const override
    {
        return "Blocks until N instances run concurrently; reports the peak";
    }

    Json::Value schema() const override
    {
        Json::Value schema( Json::objectValue );
        schema["type"] = "object";
        return schema;
    }

    Json::Value run( const Json::Value &params, RSOperatorContext &context ) override
    {
        const int expected = params.get( "expected", 2 ).asInt();
        const int waitMs = params.get( "waitMs", 5000 ).asInt();
        GateCounter::instance().enter();
        // Report whether the rendezvous was reached before our slice ends.
        for ( int step = 0; step * 50 < waitMs && !context.isCancelled(); ++step )
        {
            if ( GateCounter::instance().peak() >= expected )
                break;
            std::this_thread::sleep_for( std::chrono::milliseconds( 50 ) );
        }
        const int peak = GateCounter::instance().peak();
        GateCounter::instance().leave();
        Json::Value result( Json::objectValue );
        result["success"] = true;
        result["expected"] = expected;
        result["observedPeak"] = peak;
        result["rendezvous"] = peak >= expected;
        return result;
    }
};

class SpawnChildOperator : public RSOperator
{
public:
    std::string name() const override { return "test:iso-spawn"; }
    std::string displayName() const override { return "Isolation Spawn"; }
    std::string group() const override { return "test"; }
    std::string description() const override
    {
        return "Spawns a sleeping grandchild; returns its pid (orphan-kill target)";
    }

    Json::Value schema() const override
    {
        Json::Value schema( Json::objectValue );
        schema["type"] = "object";
        return schema;
    }

    Json::Value run( const Json::Value &params, RSOperatorContext & ) override
    {
        const int childSeconds = params.get( "childSeconds", 120 ).asInt();
        Json::Value result( Json::objectValue );
#ifdef _WIN32
        (void)childSeconds;
        result["supported"] = false; // Windows lane covers the job object instead
#else
        const pid_t pid = ::fork();
        if ( pid == 0 )
        {
            // Grandchild: close the inherited protocol fds 3/4 FIRST —
            // holding them would suppress the worker channel's EOF after a
            // crash and turn the confirm-dead reap into a deadline event.
            ::close( 3 );
            ::close( 4 );
            // Sleep in a signal-safe loop, then _exit.
            for ( int i = 0; i < childSeconds * 10; ++i )
            {
                struct timespec slice { 0, 100 * 1000 * 1000 };
                ::nanosleep( &slice, nullptr );
            }
            ::_exit( 0 );
        }
        if ( pid < 0 )
        {
            result["supported"] = false;
            return result;
        }
        result["supported"] = true;
        result["childPid"] = static_cast<Json::Int64>( pid );
        result["childSeconds"] = childSeconds;
        // Keep the pid findable for the orphan check even after a crash of
        // the worker. The marker path arrives as an operator parameter —
        // the worker runs on a whitelist environment (#2838), so a hidden
        // host env-var channel no longer exists.
        const std::string marker = params.get( "markerPath", "" ).asString();
        if ( !marker.empty() )
        {
            std::ofstream out( marker, std::ios::trunc );
            out << pid << "\n";
        }
#endif
        result["success"] = true;
        return result;
    }
};

// -- plugin-platform 9.0 (M4/M5): remaining contribution kinds -----------------

/// In-memory data provider (scheme-declared: "isodb://"). discover lists the
/// fixed store, inspect returns metadata, open materializes a tiny payload
/// file in the plugin temp directory and hands out the path — the honest
/// "provider returns a host-consumable reference" contract, no raster bytes
/// over the channel.
class IsoStoreProvider : public exprs::IPluginDataProviderV1
{
public:
    explicit IsoStoreProvider( std::string tempDirectory )
        : mTempDirectory( std::move( tempDirectory ) )
    {
    }

    Json::Value discover( const Json::Value &query ) override
    {
        Json::Value items( Json::arrayValue );
        for ( const char *id : { "isodb://grid", "isodb://points" } )
        {
            Json::Value item( Json::objectValue );
            item["uri"] = id;
            item["kind"] = "table";
            (void)query;
            items.append( item );
        }
        return items;
    }

    Json::Value inspect( const std::string &uri ) override
    {
        Json::Value metadata( Json::objectValue );
        metadata["uri"] = uri;
        metadata["fields"] = 2;
        metadata["provider"] = "isolation_plugin";
        return metadata;
    }

    Json::Value open( const std::string &uri ) override
    {
        Json::Value reference( Json::objectValue );
        reference["kind"] = "table";
        std::string path = mTempDirectory.empty() ? std::string( "/tmp" ) : mTempDirectory;
        path += "/iso-store-payload.csv";
        {
            std::ofstream out( path, std::ios::trunc );
            out << "id,value\n1,10\n2,20\n";
            out.close();
            if ( !out )
                throw std::runtime_error( "isolation plugin failed to write iso-store payload: " + path );
        }
        reference["path"] = path;
        reference["metadata"] = inspect( uri );
        return reference;
    }

    Json::Value capabilities() const override
    {
        Json::Value caps( Json::objectValue );
        caps["schemes"] = Json::Value( Json::arrayValue );
        caps["schemes"].append( "isodb://" );
        caps["maxPageSize"] = 100;
        return caps;
    }

private:
    std::string mTempDirectory;
};

/// Agent tool (M5): schema-validated echo following the SpatialTool envelope
/// contract {"success": true, "result": ...}.
class IsoEchoTool : public exprs::IPluginAgentToolV1
{
public:
    Json::Value execute( const Json::Value &params ) override
    {
        Json::Value envelope( Json::objectValue );
        envelope["success"] = true;
        Json::Value result( Json::objectValue );
        result["tool"] = "test:iso-tool";
        result["echo"] = params;
        envelope["result"] = result;
        return envelope;
    }
};

/// Model runtime (M5): identity tensor backend with a KNOWN ANSWER — infer
/// returns the input tensor unchanged (NCHW), so conformance can assert the
/// exact round trip without any real framework.
class IsoIdentityRuntime : public exprs::IPluginModelRuntimeV1
{
public:
    std::string backendName() const override { return "iso-identity"; }
    std::string deviceName() const override { return "cpu"; }

    bool load( const exprs::PluginModelRequestV1 &, std::string & ) override { return true; }

    exprs::PluginInferenceResultV1 infer( const exprs::PluginTensorV1 &input,
                                          const std::string & ) override
    {
        exprs::PluginInferenceResultV1 result;
        result.success = true;
        result.output = input;
        Json::Value diagnostics( Json::objectValue );
        diagnostics["backend"] = "iso-identity";
        result.diagnostics = diagnostics;
        return result;
    }

    std::vector<std::string> outputTensorNames() const override { return { "output" }; }
};

/// Model runtime (Track 13): deliberately NON-reentrant identity backend.
/// IPluginModelRuntimeV1 documents no thread-safety contract — the worker's
/// ModelRuntimeCache::infer mutex is what makes concurrent requests safe.
/// This runtime violates re-entrancy on purpose: it copies the caller's
/// pattern into a SHARED scratch member, sleeps through an interleaving
/// window, and only answers when the scratch still holds its own pattern.
/// A mutation that removes the worker's infer serialization tears forwards
/// (success=false, diagnostics torn=true), which the concurrency oracle in
/// test_plugin_host_process.cpp kills.
class IsoStatefulRuntime : public exprs::IPluginModelRuntimeV1
{
public:
    std::string backendName() const override { return "iso-stateful"; }
    std::string deviceName() const override { return "cpu"; }

    bool load( const exprs::PluginModelRequestV1 &, std::string & ) override { return true; }

    exprs::PluginInferenceResultV1 infer( const exprs::PluginTensorV1 &input,
                                          const std::string & ) override
    {
        exprs::PluginInferenceResultV1 result;
        // Phase 1: capture the caller's pattern in the SHARED scratch.
        m_scratch.assign( input.data.begin(), input.data.end() );
        // Phase 2: the interleaving window — a concurrent forward overwrites
        // m_scratch exactly here. Eight short sleeps keep the window wide
        // without slowing the serialized path meaningfully (8 ms once).
        for ( int i = 0; i < 8; ++i )
            std::this_thread::sleep_for( std::chrono::milliseconds( 1 ) );
        // Phase 3: the scratch must still hold OUR pattern.
        const bool intact = m_scratch.size() == input.data.size()
                            && std::equal( m_scratch.begin(), m_scratch.end(),
                                           input.data.begin() );
        if ( !intact )
        {
            Json::Value diagnostics( Json::objectValue );
            diagnostics[ "backend" ] = "iso-stateful";
            diagnostics[ "torn" ] = true;
            result.diagnostics = diagnostics;
            result.error = "forward was interleaved (shared scratch overwritten mid-run)";
            return result;
        }
        result.success = true;
        result.output = input;
        return result;
    }

    std::vector<std::string> outputTensorNames() const override { return { "output" }; }

private:
    std::vector<float> m_scratch;
};

class IsolationPlugin : public exprs::PluginV1
{
public:
    std::string pluginId() const override { return "org.exprs.test.isolation-plugin"; }
    bool initialize( exprs::HostServicesV1 &services ) override
    {
        mTempDirectory = services.tempDirectory();
        return true;
    }

    void registerContributions( exprs::ContributionContextV1 &context ) override
    {
        auto factory = []( const char *id ) {
            return [id]() -> std::unique_ptr<RSOperator> {
                if ( std::string( id ) == "test:iso-echo" )
                    return std::make_unique<EchoOperator>();
                if ( std::string( id ) == "test:iso-crash" )
                    return std::make_unique<CrashOperator>();
                if ( std::string( id ) == "test:iso-hang" )
                    return std::make_unique<HangOperator>();
                if ( std::string( id ) == "test:iso-flood" )
                    return std::make_unique<FloodOperator>();
                if ( std::string( id ) == "test:iso-gate" )
                    return std::make_unique<GateOperator>();
                if ( std::string( id ) == "test:iso-spawn" )
                    return std::make_unique<SpawnChildOperator>();
                return std::make_unique<SlowOperator>();
            };
        };
        context.registerOperatorFactory( "test:iso-echo", factory( "test:iso-echo" ) );
        context.registerOperatorFactory( "test:iso-crash", factory( "test:iso-crash" ) );
        context.registerOperatorFactory( "test:iso-hang", factory( "test:iso-hang" ) );
        context.registerOperatorFactory( "test:iso-flood", factory( "test:iso-flood" ) );
        context.registerOperatorFactory( "test:iso-gate", factory( "test:iso-gate" ) );
        context.registerOperatorFactory( "test:iso-spawn", factory( "test:iso-spawn" ) );
        context.registerOperatorFactory( "test:iso-slow", factory( "test:iso-slow" ) );
        // Plugin platform 9.0 (M4/M5): every remaining contribution kind so
        // the conformance kit can drive ALL worker surfaces end-to-end.
        context.registerDataProvider( "test:iso-store",
                                      std::make_shared<IsoStoreProvider>( mTempDirectory ) );
        context.registerAgentTool( "test:iso-tool", std::make_shared<IsoEchoTool>() );
        context.registerModelRuntime(
            "iso-stateful",
            []( const exprs::PluginModelRequestV1 &, std::string & )
                -> exprs::PluginModelRuntimePtrV1 {
                return std::make_unique<IsoStatefulRuntime>();
            } );
        context.registerModelRuntime(
            "iso-identity",
            []( const exprs::PluginModelRequestV1 &, std::string & )
                -> exprs::PluginModelRuntimePtrV1 {
                return std::make_unique<IsoIdentityRuntime>();
            } );
    }

    void shutdown() override { mShutdownCalled = true; }
    bool mShutdownCalled = false;

private:
    std::string mTempDirectory;
};

/// Declarative UI provider (protocol 1.1): describes a small schema and
/// answers bounded events with a state update. Deliberately covers the
/// host-renderer surface the conformance kit drives.
class FixtureUiSchemaProvider : public exprs::UiSchemaProviderV1
{
public:
    Json::Value describeUi() override
    {
        Json::Value schema( Json::objectValue );
        schema["version"] = 1;

        Json::Value commands( Json::arrayValue );
        Json::Value command( Json::objectValue );
        command["id"] = "fixture.refresh";
        command["title"] = "Refresh Fixture";
        command["helpId"] = "help.fixture.refresh";
        commands.append( command );
        schema["commands"] = commands;

        Json::Value menuItems( Json::arrayValue );
        Json::Value menuItem( Json::objectValue );
        menuItem["id"] = "menu.refresh";
        menuItem["title"] = "Isolation Fixture";
        menuItem["commandId"] = "fixture.refresh";
        menuItems.append( menuItem );
        schema["menuItems"] = menuItems;

        Json::Value settings( Json::arrayValue );
        Json::Value page( Json::objectValue );
        page["id"] = "page.main";
        page["title"] = "Isolation Fixture";
        Json::Value controls( Json::arrayValue );
        Json::Value text( Json::objectValue );
        text["id"] = "name";
        text["type"] = "text";
        text["label"] = "Name";
        text["defaultValue"] = "world";
        controls.append( text );
        Json::Value number( Json::objectValue );
        number["id"] = "threshold";
        number["type"] = "number";
        number["label"] = "Threshold";
        number["minimum"] = 0;
        number["maximum"] = 10;
        number["step"] = 1;
        number["defaultValue"] = 5;
        controls.append( number );
        Json::Value checkbox( Json::objectValue );
        checkbox["id"] = "enabled";
        checkbox["type"] = "checkbox";
        checkbox["label"] = "Enabled";
        checkbox["defaultValue"] = true;
        controls.append( checkbox );
        Json::Value combo( Json::objectValue );
        combo["id"] = "profile";
        combo["type"] = "combo";
        combo["label"] = "Profile";
        Json::Value options( Json::arrayValue );
        for ( const char *value : { "fast", "safe" } )
        {
            Json::Value option( Json::objectValue );
            option["value"] = value;
            option["label"] = value;
            options.append( option );
        }
        combo["options"] = options;
        combo["defaultValue"] = "safe";
        controls.append( combo );
        Json::Value button( Json::objectValue );
        button["id"] = "apply";
        button["type"] = "button";
        button["label"] = "Apply";
        controls.append( button );
        page["controls"] = controls;
        settings.append( page );
        schema["settingsPages"] = settings;

        Json::Value docks( Json::arrayValue );
        Json::Value dock( Json::objectValue );
        dock["id"] = "dock.status";
        dock["title"] = "Fixture Status";
        Json::Value dockControls( Json::arrayValue );
        Json::Value statusLabel( Json::objectValue );
        statusLabel["id"] = "status";
        statusLabel["type"] = "label";
        statusLabel["label"] = "idle";
        statusLabel["description"] = "Latest ping state";
        statusLabel["accessibilityLabel"] = "Fixture status indicator";
        dockControls.append( statusLabel );
        Json::Value ping( Json::objectValue );
        ping["id"] = "ping";
        ping["type"] = "button";
        ping["label"] = "Ping";
        dockControls.append( ping );
        dock["controls"] = dockControls;
        docks.append( dock );
        schema["dockPanels"] = docks;

        return schema;
    }

    Json::Value handleUiEvent( const Json::Value &event ) override
    {
        Json::Value response( Json::objectValue );
        response["ok"] = true;
        response["echo"] = event;
        const std::string controlId = event.get( "controlId", "" ).asString();
        if ( controlId == "apply" || controlId == "ping" )
        {
            Json::Value state( Json::objectValue );
            state["status"] = controlId == "ping" ? "pinged" : "applied";
            response["state"] = state;
        }
        return response;
    }
};

} // namespace

EXPRS_EXPORT_PLUGIN( IsolationPlugin )
EXPRS_EXPORT_UI_SCHEMA_PROVIDER( FixtureUiSchemaProvider )
