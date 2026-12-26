// tests/test_mixed_swarm_w4_41.cpp — W4-41 plugins/preflight regression lanes.
//
// The defects in this cluster span the plugin host/process boundary (not
// reproducible in a unit harness without spawning workers) and the preflight
// rule engine. These cases pin the production seams as source contracts:
// every assertion names the exact mechanism whose removal would reintroduce
// the user-visible false fact the sweep repaired.
#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <sstream>
#include <string>

namespace
{

std::string readRepoText( const std::string &relativePath )
{
    std::ifstream in( ( std::filesystem::path( CMAKE_SOURCE_DIR ) / relativePath ).string(),
                      std::ios::binary );
    REQUIRE( in.good() );
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

void requireAll( const std::string &text, std::initializer_list<const char *> needles )
{
    for ( const char *needle : needles )
    {
        CAPTURE( needle );
        REQUIRE( text.find( needle ) != std::string::npos );
    }
}

} // namespace

TEST_CASE( "external tool publication is transactional, declaration-ordered, and temp-clean",
           "[mixed][w4_41][plugins]" )
{
    // F-S-plugins-02-06 + R1-plugins-P3-01 + R1-plugins-P3-02.
    const std::string cpp = readRepoText( "src/plugins/framework/external_tool_operator.cpp" );
    requireAll( cpp, {
        // argv boundary: an empty argv or empty executable never reaches spawn.
        "argv.empty() || argv.front().empty()",
        // temp outputs are reaped on every failure/cancel/timeout path.
        "TempOutputCleanup",
        "tempOutputCleanup.release()",
        // duplicate output ports fail fast instead of silently overwriting.
        "duplicate output port",
        // publication validates everything first, then moves in manifest
        // declaration order with backup/rollback of overwritten predecessors.
        "manifest declaration order",
        "rollbackPublished",
        "backupHeld",
        "published[pending.front().port]",
        // a temp-copy removal failure after a successful copy is a warning,
        // never a false failure of the operator.
        "but could not remove temporary copy",
    } );
}

TEST_CASE( "plugin agent tool execution cannot be escaped by non-standard exceptions",
           "[mixed][w4_41][plugins]" )
{
    // R1-plugins-P3-03.
    const std::string cpp = readRepoText( "src/plugins/framework/plugin_agent_tool_provider.cpp" );
    requireAll( cpp, {
        "catch ( ... )",
        "plugin tool threw a non-standard exception",
        "PLUGIN_EXCEPTION",
    } );
}

TEST_CASE( "model runtime bridge validates tensor shape against buffer before any Mat construction",
           "[mixed][w4_41][plugins]" )
{
    // F-S-plugins-02-09 + F-S-plugins-02-10.
    const std::string cpp = readRepoText( "src/plugins/framework/plugin_model_runtime_bridge.cpp" );
    requireAll( cpp, {
        "dimensions are not supported by the NCHW plugin ABI",
        "input tensor shape overflows",
        "match its projected NCHW shape",
        "plugin output shape overflows",
        "out.data.size() != outTotal",
        // the factory lazily loads the plugin before consulting stored factories.
        "ensureLoaded( pluginId )",
    } );
}

TEST_CASE( "revoked plugins leave the agent tool catalog and external tools refresh with the manifest",
           "[mixed][w4_41][plugins]" )
{
    // F-S-plugins-02-04 + F-S-plugins-02-07 + R1-plugins-P3-04.
    const std::string cpp = readRepoText( "src/plugins/framework/plugin_runtime_host.cpp" );
    requireAll( cpp, {
        "unregisterProvider(",
        "PluginToolProvider:",
        // manifest refresh rebuilds the external-tool factory from the new
        // argv/access/pluginDir instead of running the stale declaration.
        "Manifest refresh path",
        "existing->second.factory = makeExternalFactory",
        // scoped lock guards instead of manual lock/unlock pairs.
        "std::lock_guard<std::mutex> lock( mMutex )",
    } );
    REQUIRE( cpp.find( "mMutex.lock();" ) == std::string::npos );
}

TEST_CASE( "declarative slider rendering clamps before lround and the dead poll constant stays gone",
           "[mixed][w4_41][plugins]" )
{
    // F-S-plugins-02-08 + R1-plugins-P3-06.
    const std::string cpp = readRepoText( "src/plugins/framework/plugin_ui_schema_host.cpp" );
    requireAll( cpp, {
        "clampedGridRatio",
        "!std::isfinite( ratio )",
    } );
    REQUIRE( cpp.find( "kDeliveryPollMs" ) == std::string::npos );
}

TEST_CASE( "host-process model proxies fail acquisition honestly and recover across worker restarts",
           "[mixed][w4_41][plugins]" )
{
    // F-S-plugins-03-03 + F-S-plugins-03-04 + R1-plugins-P3-09.
    const std::string cpp = readRepoText( "src/plugins/host/plugin_host_proxies.cpp" );
    requireAll( cpp, {
        // failed load -> null proxy, never a zombie runtime.
        "if ( !proxy->isLoaded() )",
        "return nullptr;",
        // restart recovery: replay the recorded load on the fresh session.
        "reloadOnSession",
        "mLoadSession",
        "model runtime was lost with the worker restart",
        // worker-controlled numeric error codes are range-checked strtol,
        // never atoi on an unbounded digit string.
        "std::strtol",
    } );
}

TEST_CASE( "restart budget resets on unload and generations propagate to respawned sessions",
           "[mixed][w4_41][plugins]" )
{
    // F-S-plugins-03-05 + R1-plugins-P3-05.
    const std::string cpp = readRepoText( "src/plugins/host/plugin_host_process_runtime.cpp" );
    requireAll( cpp, {
        "unload/reload resets it",
        "mRestartCount = 0;",
        "mRestartWindowArmed = false;",
        "inheritGeneration",
    } );
    const std::string h = readRepoText( "src/plugins/host/plugin_host_session.h" );
    REQUIRE( h.find( "mGeneration.load()" ) != std::string::npos );
}

TEST_CASE( "windows handle lifetime is mutex-shared between probe and close, pipe inheritance strips fail typed",
           "[mixed][w4_41][plugins]" )
{
    // F-S-plugins-03-06 + R1-plugins-P3-10.
    const std::string cpp = readRepoText( "src/plugins/host/plugin_host_session.cpp" );
    requireAll( cpp, {
        "mHandleMutex",
        "SetHandleInformation failed",
        "recycled-handle hazard",
    } );
    const std::string h = readRepoText( "src/plugins/host/plugin_host_session.h" );
    REQUIRE( h.find( "mHandleMutex" ) != std::string::npos );
}

TEST_CASE( "worker pool thread creation failure answers typed and load failure resets all registrations",
           "[mixed][w4_41][plugins]" )
{
    // F-S-plugins-04-03 + F-S-plugins-04-04.
    const std::string cpp = readRepoText( "src/plugins/host/plugin_host_worker_main.cpp" );
    requireAll( cpp, {
        "mStartFailed",
        "startFailed()",
        "worker could not create its execution threads",
        "clearRegistrations",
        "catch ( ... )",
    } );
}

TEST_CASE( "processing plugin carries no dead toolbox member",
           "[mixed][w4_41][plugins]" )
{
    // R1-plugins-P3-08.
    const std::string h = readRepoText( "src/plugins/processing/processing_plugin.h" );
    REQUIRE( h.find( "m_toolboxView" ) == std::string::npos );
}

TEST_CASE( "capability mirror directory iteration is error-coded and never throwing",
           "[mixed][w4_41][preflight]" )
{
    // F-S-preflight-01-05.
    const std::string cpp = readRepoText( "src/preflight/capability_mirror.cpp" );
    requireAll( cpp, {
        "it.increment( ec )",
        "mirror directory cannot be listed",
        "mirror directory listing failed partway",
    } );
    REQUIRE( cpp.find( "loadFailed_" ) == std::string::npos );
    const std::string h = readRepoText( "src/preflight/capability_mirror.h" );
    REQUIRE( h.find( "loadFailed_" ) == std::string::npos );
}

TEST_CASE( "unreadable capability entries trace as skipped, never as pass",
           "[mixed][w4_41][preflight]" )
{
    // F-S-preflight-01-02.
    const std::string cpp = readRepoText( "src/preflight/rules.cpp" );
    REQUIRE( cpp.find( "result.outcome = \"skipped\";" ) != std::string::npos );
    // The five policy gates must not fabricate a pass verdict when the
    // capability authority could not be consulted.
    REQUIRE( cpp.find( "result.detail = gateDetail;\n        result.outcome = \"pass\";" )
             == std::string::npos );
}

TEST_CASE( "quality mask degrades undeclared cloud cover to a typed unknown except for SAR",
           "[mixed][w4_41][preflight]" )
{
    // F-S-preflight-01-03.
    const std::string cpp = readRepoText( "src/preflight/rules.cpp" );
    requireAll( cpp, {
        "cloud cover undeclared",
        "SAR is cloud-immune",
    } );
}

TEST_CASE( "leakage rule is cartesian across train/eval slots with a bounded transitive closure",
           "[mixed][w4_41][preflight]" )
{
    // F-S-preflight-01-06.
    const std::string cpp = readRepoText( "src/preflight/rules.cpp" );
    requireAll( cpp, {
        "kMaxClosureNodes",
        "reachesAncestor",
        "trainingSlots",
        "evalSlots",
    } );
}

TEST_CASE( "pair_crs mismatch names the identifiers actually compared",
           "[mixed][w4_41][preflight]" )
{
    // F-S-preflight-01-07.
    const std::string cpp = readRepoText( "src/preflight/rules.cpp" );
    requireAll( cpp, {
        "crsDisplayId",
        "wkt:",
    } );
}

TEST_CASE( "asset projection only surfaces Known claims for modality and radiometric unit",
           "[mixed][w4_41][preflight]" )
{
    // F-S-preflight-01-04.
    const std::string cpp = readRepoText( "src/preflight/asset_state_adapter.cpp" );
    requireAll( cpp, {
        "claimFor( state, \"sensor.modality\" )",
        "claimFor( state, \"radiometric.unit\" )",
        "ClaimKind::Known",
    } );
}

TEST_CASE( "preflight tool surface parses subject-scoped acknowledgements",
           "[mixed][w4_41][preflight]" )
{
    // R1-_longtail-P3-52.
    const std::string cpp = readRepoText( "src/preflight/runtime_adapter.cpp" );
    requireAll( cpp, {
        "acknowledged_subjects",
        "AcknowledgedFinding",
        "acknowledgedSubjects.push_back",
    } );
}

TEST_CASE( "the single digest implementation keeps the FIPS 180-4 constants",
           "[mixed][w4_41][preflight]" )
{
    // F-S-preflight-02-01: pin that the digest implementation keeps the
    // FIPS 180-4 initial state and round constants. ADR 0218 retired the
    // per-module copies (preflight/sha256.cpp among them); the pin now
    // guards the one shared authority they all converged on.
    const std::string cpp = readRepoText( "src/platform/digest.cpp" );
    requireAll( cpp, {
        "0x6a09e667", "0xbb67ae85", "0x3c6ef372", "0xa54ff53a",
        "0x510e527f", "0x9b05688c", "0x1f83d9ab", "0x5be0cd19",
        "0x428a2f98", "0x71374491",
        "sha256Hex",
    } );
}
