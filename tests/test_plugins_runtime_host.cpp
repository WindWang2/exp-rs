// tests/test_plugins_runtime_host.cpp — manifest contribution installation,
// external tool operators, and agent tool execution through the host bridge.
#include <catch2/catch_test_macros.hpp>

#include "plugins/framework/data_provider_registry.h"
#include "plugins/framework/external_tool_operator.h"
#include "plugins/framework/plugin_agent_tool_provider.h"
#include "plugins/framework/plugin_execution_barrier.h"
#include "plugins/framework/plugin_runtime_host.h"

#include "exprs/plugin_registry.h"
#include "operators/framework/rs_operator.h"  // complete type: this TU creates/destroys RSOperator instances (arch-debt-layer2 fwd-decl in plugin_interface.h)
#include "operators/framework/rs_operator_context.h"
#include "operators/framework/rs_operator_registry.h"
#include "operators/framework/rs_operator_error.h"
#include "processing/framework/atomic_algorithm_registry.h"
#include "support/exprs_test_env.h"

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace exprs;

namespace {
const exprs_test::UserRootRedirect kUserRootRedirected;

#ifdef _WIN32
const char *kEchoArgvJson = "[\"cmd.exe\", \"/c\", \"echo\", \"ECHOED:${text}\"]";
#else
const char *kEchoArgvJson = "[\"/bin/echo\", \"-n\", \"ECHOED:${text}\"]";
#endif

/// Shell tokens for the writer fixture. Windows cmd parses the raw command
/// line (not argv), so the redirection/separator operators must stay in
/// their own unquoted token positions; POSIX sh receives one -c script.
std::vector<std::string> writerArgv( const std::string &bytes, bool fail )
{
#ifdef _WIN32
    std::vector<std::string> argv{ "cmd.exe", "/c", "echo", bytes + ">", "${output}" };
    if ( fail )
    {
        argv.push_back( "&" );
        argv.push_back( "exit" );
        argv.push_back( "1" );
    }
    return argv;
#else
    std::string command = "printf '" + bytes + "' > \"${output}\"";
    if ( fail )
        command += "; exit 1";
    return { "/bin/sh", "-c", command };
#endif
}

std::string trimTrailingNewlines( std::string text )
{
    while ( !text.empty() && ( text.back() == '\n' || text.back() == '\r' ) )
        text.pop_back();
    return text;
}

std::string makeExternalPlugin( const std::string &root, const std::string &suffix = {} )
{
    // Distinct plugin/operator ids per test: the execution barrier and the
    // process-wide registries keep permanent state for unloaded plugins.
    const std::string pluginId = "org.test.ext-echo" + suffix;
    const std::string operatorId = "test:ext_echo" + suffix;
    const std::string dir = root + "/" + pluginId;
    std::filesystem::create_directories( dir );
    std::ofstream output( dir + "/plugin.json", std::ios::trunc );
    output << R"({
        "manifest_version": 1,
        "id": ")" << pluginId << R"(",
        "name": "Ext Echo",
        "version": "1.0.0",
        "api_version": ")" << EXP_RS_PLUGIN_API_VERSION << R"(",
        "abi_version": 1,
        "entrypoint_kind": "manifest",
        "capabilities": ["operator", "external_tools", "agent_tool"],
        "permissions": ["external_process", "filesystem_read"],
        "operators": [{
            "id": ")" << operatorId << R"(",
            "display_name": "Ext Echo",
            "group": "test",
            "inputs": [{ "name": "text", "type": "string", "required": true }],
            "outputs": [],
            "external": { "argv": )" << kEchoArgvJson << R"(, "timeout_seconds": 30 }
        }],
        "agent_tools": [{
            "id": ")" << operatorId + "_noop" << R"(",
            "display_name": "Noop",
            "input_schema": { "type": "object", "properties": {} }
        }]
    })";
    return dir;
}

struct HostGuard
{
    exprs_test::ScratchGuard scratch{ "exprs_test_runtime_host" };

    ~HostGuard()
    {
        PluginRegistry::instance().unloadAll();
        PluginRegistry::instance().setContributionSink( nullptr );
    }
};
} // namespace

TEST_CASE( "runtime host installs manifest contributions and executes them", "[plugins][host]" )
{
    HostGuard guard;
    const std::string &root = guard.scratch.path;
    makeExternalPlugin( root );

    exprs::PluginRegistryOptions options;
    options.roots = { root };
    sicnu::plugins::bootstrapPluginRuntime( options );

    // The plugin operator is discoverable through the canonical registry.
    auto adapter = sicnu::processing::AtomicAlgorithmRegistry::instance().findAdapter( "test:ext_echo" );
    REQUIRE( adapter != nullptr );
    REQUIRE( adapter->descriptor().id == "test:ext_echo" );
    REQUIRE( adapter->descriptor().inputs.size() == 1 );

    // Executing through the adapter runs the external tool (lazy plugin path).
    Json::Value params;
    params["text"] = "hello";
    const Json::Value result = adapter->execute( params, nullptr, nullptr );
    REQUIRE( result.get( "success", false ).asBool() );
    // POSIX echo -n has no newline; cmd.exe echo terminates with CRLF.
    REQUIRE( trimTrailingNewlines( result.get( "stdout", "" ).asString() ) == "ECHOED:hello" );

    // Manifest-only external tool missing a parameter fails closed.
    Json::Value emptyParams( Json::objectValue );
    const Json::Value failure = adapter->execute( emptyParams, nullptr, nullptr );
    REQUIRE_FALSE( failure.get( "success", true ).asBool() );
}

TEST_CASE( "external tool operator publishes declared outputs transactionally", "[plugins][host]" )
{
    exprs::ManifestOperator declaration;
    declaration.id = "test:writer";
    declaration.displayName = "Writer";
    declaration.hasExternalTool = true;
    declaration.external.argv = writerArgv( "data", false );
    declaration.external.timeoutSeconds = 30;
    exprs::ManifestPort output;
    output.name = "output";
    output.type = "string";
    output.required = true;
    declaration.outputs.push_back( output );

    exprs_test::ScratchGuard scratch( "exprs_test_runtime_writer" );
    std::filesystem::create_directories( scratch.path );
    sicnu::plugins::ExternalToolOperator writer( "test:writer", declaration, scratch.path );
    sicnu::operators::RSOperatorContext context;

    Json::Value params;
    params["output"] = scratch.path + "/out.txt";

    const Json::Value result = writer.run( params, context );
    REQUIRE( result.get( "success", false ).asBool() );
    REQUIRE( result["output"] == params["output"] );

    std::ifstream check( params["output"].asString() );
    std::string content( ( std::istreambuf_iterator<char>( check ) ),
                         std::istreambuf_iterator<char>() );
    REQUIRE( trimTrailingNewlines( content ) == "data" );

    SECTION( "failing tools leave no published output" )
    {
        Json::Value failParams;
        failParams["output"] = scratch.path + "/fail.txt";
        // The tool DOES write its staged output before failing. If the
        // exited-cleanly gate is lost, publish would move these bytes to the
        // final path and this section must fail.
        declaration.external.argv = writerArgv( "partial", true );
        sicnu::plugins::ExternalToolOperator failing( "test:writer", declaration, scratch.path );
        REQUIRE_THROWS_AS( failing.run( failParams, context ),
                           sicnu::operators::RSOperatorError );
        std::error_code ec;
        REQUIRE_FALSE( std::filesystem::exists( failParams["output"].asString(), ec ) );
    }
}

TEST_CASE( "unload refuses while an execution lease is active (issue #747)",
           "[plugins][host][unload]" )
{
    HostGuard guard;
    const std::string &root = guard.scratch.path;
    makeExternalPlugin( root, "-unload" );

    exprs::PluginRegistryOptions options;
    options.roots = { root };
    sicnu::plugins::bootstrapPluginRuntime( options );

    const std::string pluginId = "org.test.ext-echo-unload";
    const std::string operatorId = "test:ext_echo-unload";
    exprs::PluginRegistry &registry = exprs::PluginRegistry::instance();
    REQUIRE( registry.load( pluginId ) );
    REQUIRE( registry.isLoaded( pluginId ) );
    REQUIRE( sicnu::processing::AtomicAlgorithmRegistry::instance().findAdapter( operatorId )
             != nullptr ); // registered at bootstrap, untouched by load

    // An in-flight execution holds an owner-scoped lease (exactly what
    // PluginOperatorAdapter::execute holds while the plugin's run() is on
    // the stack). Unload must NOT unmap code under it.
    auto &barrier = sicnu::plugins::PluginExecutionBarrier::instance();
    auto lease = barrier.acquire( pluginId );
    REQUIRE( lease );

    REQUIRE_FALSE( registry.unload( pluginId, 200 ) );
    REQUIRE( registry.isLoaded( pluginId ) );
    auto record = registry.record( pluginId );
    REQUIRE( record );
    REQUIRE( record->state == PluginState::Loaded );
    bool sawInUse = false;
    for ( const auto &item : registry.diagnostics().forPlugin( pluginId ) )
        sawInUse = sawInUse || item.code == PluginDiagnosticCode::PluginInUse;
    REQUIRE( sawInUse );
    // Refused unload reopens the barrier: the plugin is still usable, and a
    // re-dispatched execution runs end to end.
    REQUIRE_FALSE( barrier.isRefusing( pluginId ) );
    {
        auto adapter =
            sicnu::processing::AtomicAlgorithmRegistry::instance().findAdapter( operatorId );
        REQUIRE( adapter != nullptr );
        Json::Value params;
        params["text"] = "again";
        const Json::Value result = adapter->execute( params, nullptr, nullptr );
        REQUIRE( result.get( "success", false ).asBool() );
    }

    // The execution drains: unload proceeds, contributions are revoked and
    // the barrier stays closed (stale handles refuse with a typed failure).
    lease.reset();
    REQUIRE( registry.unload( pluginId, 2000 ) );
    REQUIRE_FALSE( registry.isLoaded( pluginId ) );
    REQUIRE( sicnu::processing::AtomicAlgorithmRegistry::instance().findAdapter( operatorId )
             == nullptr );
    REQUIRE( barrier.isRefusing( pluginId ) );
    REQUIRE_FALSE( barrier.acquire( pluginId ) );
}

TEST_CASE( "enable after unload restores contributions and execution (issue #755 round-trip)",
           "[plugins][host][roundtrip]" )
{
    HostGuard guard;
    const std::string &root = guard.scratch.path;
    makeExternalPlugin( root, "-rt" );

    exprs::PluginRegistryOptions options;
    options.roots = { root };
    sicnu::plugins::bootstrapPluginRuntime( options );

    const std::string pluginId = "org.test.ext-echo-rt";
    const std::string operatorId = "test:ext_echo-rt";
    exprs::PluginRegistry &registry = exprs::PluginRegistry::instance();
    auto &atomic = sicnu::processing::AtomicAlgorithmRegistry::instance();
    auto &barrier = sicnu::plugins::PluginExecutionBarrier::instance();

    auto executeOk = [&atomic, &operatorId]( const std::string &text ) {
        auto adapter = atomic.findAdapter( operatorId );
        REQUIRE( adapter != nullptr );
        Json::Value params;
        params["text"] = text;
        return adapter->execute( params, nullptr, nullptr ).get( "success", false ).asBool();
    };

    // Load → execute → unload → enable/load → execute → unload (epic flow).
    REQUIRE( registry.load( pluginId ) );
    REQUIRE( executeOk( "first" ) );
    REQUIRE( registry.unload( pluginId ) );
    REQUIRE( atomic.findAdapter( operatorId ) == nullptr );
    REQUIRE( barrier.isRefusing( pluginId ) );

    // Re-enable: load must reopen the barrier AND reinstall the manifest
    // contributions (P0 review finding — neither happened before).
    REQUIRE( registry.setEnabled( pluginId, true ) );
    REQUIRE( registry.load( pluginId ) );
    REQUIRE_FALSE( barrier.isRefusing( pluginId ) );
    REQUIRE( executeOk( "second" ) );

    // And a full second unload closes cleanly again.
    REQUIRE( registry.unload( pluginId ) );
    REQUIRE( atomic.findAdapter( operatorId ) == nullptr );
}

TEST_CASE( "direct RSOperatorRegistry path is lease-guarded (issue #747)",
           "[plugins][host][direct]" )
{
    HostGuard guard;
    const std::string &root = guard.scratch.path;
    makeExternalPlugin( root, "-direct" );

    exprs::PluginRegistryOptions options;
    options.roots = { root };
    sicnu::plugins::bootstrapPluginRuntime( options );

    const std::string pluginId = "org.test.ext-echo-direct";
    const std::string operatorId = "test:ext_echo-direct";
    exprs::PluginRegistry &registry = exprs::PluginRegistry::instance();
    auto &direct = sicnu::operators::RSOperatorRegistry::instance();
    auto &barrier = sicnu::plugins::PluginExecutionBarrier::instance();

    REQUIRE( registry.load( pluginId ) );

    // Direct creation works while open, and the produced operator holds a
    // lease for its whole lifetime (create → run → destroy).
    {
        auto op = direct.create( operatorId );
        REQUIRE( op != nullptr );
        REQUIRE( barrier.activeCount( pluginId ) == 1 );
        sicnu::operators::RSOperatorContext context;
        Json::Value params;
        params["text"] = "direct";
        const Json::Value result = op->run( params, context );
        REQUIRE( result.get( "success", false ).asBool() );
    }
    REQUIRE( barrier.activeCount( pluginId ) == 0 ); // released on destruction

    // While draining, the direct path refuses with a null operator — the
    // same typed-failure contract JobEngine already handles.
    barrier.beginDrain( pluginId );
    REQUIRE( direct.create( operatorId ) == nullptr );
    barrier.cancelDrain( pluginId );
    REQUIRE( direct.create( operatorId ) != nullptr );
}

TEST_CASE( "installManifestContributionsFor copies the record under the lock (issue #932)",
           "[plugins][host][copy]" )
{
    HostGuard guard;
    const std::string &root = guard.scratch.path;
    makeExternalPlugin( root, "-copy" );

    exprs::PluginRegistryOptions options;
    options.roots = { root };
    sicnu::plugins::bootstrapPluginRuntime( options );

    const std::string pluginId = "org.test.ext-echo-copy";
    exprs::PluginRegistry &registry = exprs::PluginRegistry::instance();
    exprs::PluginRecord snapshot;
    REQUIRE( registry.copyRecord( pluginId, snapshot ) );
    REQUIRE( snapshot.manifest.operators.size() == 1 );
    REQUIRE( snapshot.manifest.operators[0].id == "test:ext_echo-copy" );

    // refresh() reallocates mRecords; a raw record() pointer would dangle.
    registry.refresh();
    REQUIRE( snapshot.id() == pluginId );
    REQUIRE( snapshot.manifest.operators[0].id == "test:ext_echo-copy" );

    sicnu::plugins::PluginRuntimeHost::instance().installManifestContributionsFor( pluginId );
    REQUIRE( sicnu::processing::AtomicAlgorithmRegistry::instance().findAdapter(
                 "test:ext_echo-copy" )
             != nullptr );
}

TEST_CASE( "a different plugin cannot re-register an owned operator id (#1462)",
           "[plugins][host][ownership]" )
{
    // Binary-path twin of installPluginOperator's manifest doctrine: first
    // registration wins. Before the guard, plugin B re-registering A's
    // operator overwrote the factory while the entry kept A's owner id —
    // a silent hijack whose later revoke of A deleted B's registration.
    auto &host = sicnu::plugins::PluginRuntimeHost::instance();
    const std::string opId = "test:r8_owned_op";
    const std::string ownerA = "org.test.r8-owner-a";
    const std::string ownerB = "org.test.r8-owner-b";
    struct RevokeAtEnd
    {
        ~RevokeAtEnd()
        {
            sicnu::plugins::PluginRuntimeHost::instance().revokePlugin( "org.test.r8-owner-a" );
        }
    } cleanup;

    int callsA = 0;
    int callsB = 0;
    int callsA2 = 0;
    auto factoryA = [&callsA]() -> std::unique_ptr<sicnu::operators::RSOperator> {
        ++callsA;
        return nullptr;
    };
    auto factoryB = [&callsB]() -> std::unique_ptr<sicnu::operators::RSOperator> {
        ++callsB;
        return nullptr;
    };
    auto factoryA2 = [&callsA2]() -> std::unique_ptr<sicnu::operators::RSOperator> {
        ++callsA2;
        return nullptr;
    };

    REQUIRE( host.registerOperatorFactory( ownerA, opId, factoryA ) );

    // The hijack attempt is refused, not silently accepted.
    REQUIRE_FALSE( host.registerOperatorFactory( ownerB, opId, factoryB ) );

    // The refusal left the owner's registration untouched: the entry still
    // resolves to A's factory, and B's factory was never installed.
    auto resolved = host.resolveOperatorFactory( opId );
    REQUIRE( resolved != nullptr );
    resolved();
    // >= 1, not == 1: the registration machinery legitimately PROBES the
    // factory while building descriptors; the discriminating facts are that
    // B's factory never ran and A's did.
    CHECK( callsA >= 1 );
    CHECK( callsB == 0 );
    CHECK( host.isPluginOperator( opId ) );

    // The OWNER may re-register — the #755 reload path lands here.
    REQUIRE( host.registerOperatorFactory( ownerA, opId, factoryA2 ) );
    auto updated = host.resolveOperatorFactory( opId );
    REQUIRE( updated != nullptr );
    updated();
    CHECK( callsA2 >= 1 );
}
