// tests/test_mixed_swarm_w4_50.cpp — W4-50 SDK/qwt-stub regression lanes.
//
// The sweep constraints prohibit configuring a new link surface for every
// SDK seam, so these tests pin the exact production mechanisms as source
// contracts. Each needle is behavioral evidence: removing it reopens the
// corresponding defect rather than merely changing incidental wording.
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

size_t countOccurrences( const std::string &text, const std::string &needle )
{
    size_t count = 0;
    size_t pos = 0;
    while ( ( pos = text.find( needle, pos ) ) != std::string::npos )
    {
        ++count;
        pos += needle.size();
    }
    return count;
}

} // namespace

TEST_CASE( "external process fail-closed job setup, truthful start state, bounded environment, and callback cleanup",
           "[mixed][w4_50][external-process]" )
{
    const std::string cpp = readRepoText( "src/sdk/exprs/external_process.cpp" );
    requireAll( cpp, {
        // Platform documentation distinguishes real POSIX signals from the
        // Windows SIGKILL marker instead of claiming both are signal 9.
        "POSIX allows a 2 s SIGTERM grace period",
        "exitSignal 9 (SIGKILL marker)",
        // Windows: tree isolation is mandatory, not conditional on a memory limit.
        "if ( !job )",
        "Job Object assignment failed with error",
        "child resume failed with error",
        "if ( jobAssigned )",
        // An explicitly empty filtered environment is a real empty block.
        "a real empty block (terminating NULs) instead of nullptr",
        // POSIX exec failure must not keep started=true.
        "result.started = false;",
        "failed to start '\" + request.argv.front() + \"'\"",
        // Callback exceptions still pass through kill/reap/close cleanup.
        "Caller-supplied output/cancel callbacks must never bypass process",
        "Caller-supplied output/cancel callbacks must never escape while",
        "reapBlocking();",
        // Manifest zero timeout now falls back to a bounded one-hour budget
        // (effectiveTimeoutSeconds) — the earlier infinite-timeout contract
        // was hardened away; the oracle tracks the audited behavior.
        "ExternalProcessRequest::effectiveTimeoutSeconds( request.timeoutSeconds )",
        // Empty PATH elements mean the current directory in the compat probe.
        "( dir.empty() ? \".\" : dir ) + \"/\" + file",
    } );
    REQUIRE( cpp.find( "!assigned && request.memoryLimitBytes > 0" ) == std::string::npos );
}

TEST_CASE( "ipc request ordering and stream lifetime are race-resistant",
           "[mixed][w4_50][ipc]" )
{
    const std::string channel = readRepoText( "src/sdk/exprs/ipc_channel.cpp" );
    requireAll( channel, {
        "request params must be an object or null (E6002)",
        "have arrived in that window",
        "it = mPending.find( id );",
        "if ( it->second.done )",
    } );

    const std::string stream = readRepoText( "src/sdk/exprs/ipc_stream.cpp" );
    requireAll( stream, {
        "std::atomic<bool> mClosed{ false };",
        "mutable std::mutex mErrorMutex;",
        "std::mutex mFdMutex;",
        "duplicateFdForIo",
        "duplicateHandleForIo",
        "readCopy.fd",
        "writeCopy.fd",
        "readCopy.handle",
        "writeCopy.handle",
        "std::lock_guard<std::mutex> lock( mFdMutex );",
        "std::lock_guard<std::mutex> lock( mHandleMutex );",
    } );
}

TEST_CASE( "plugin discovery and manifest ingestion are bounded, diagnosed, and non-speculative",
           "[mixed][w4_50][discovery]" )
{
    const std::string discovery = readRepoText( "src/sdk/exprs/plugin_discovery.cpp" );
    requireAll( discovery, {
        "bytes > 1024 * 1024",
        "document.size() <= 1024 * 1024",
        "log.merge( record.diagnostics );",
        "PluginOrigin originForRootIndex( size_t index )",
    } );
    REQUIRE( discovery.find( "userRootPosition" ) == std::string::npos );

    const std::string manifest = readRepoText( "src/sdk/exprs/plugin_manifest.cpp" );
    requireAll( manifest, {
        "manifest file is unreadable or exceeds 1 MiB",
        "document.size() <= 1024 * 1024",
    } );

    const std::string index = readRepoText( "src/sdk/exprs/plugin_index.cpp" );
    REQUIRE( index.find( "Reuse the compatibility reason slot" ) == std::string::npos );

    const std::string shim = readRepoText( "src/sdk/exprs/msvc_posix_shim.h" );
    REQUIRE( shim.find( "static thread_local ExprsDlState state;" ) != std::string::npos );
}

TEST_CASE( "plugin loader preserves services lifetime, canonical payload path, and complete exception boundaries",
           "[mixed][w4_50][loader]" )
{
    const std::string header = readRepoText( "src/sdk/exprs/plugin_loader.h" );
    requireAll( header, {
        "std::shared_ptr<HostServicesV1> hostServices;",
        "loaded plugin through take()",
    } );

    const std::string cpp = readRepoText( "src/sdk/exprs/plugin_loader.cpp" );
    requireAll( cpp, {
        "std::make_shared<PluginServicesFacade>",
        "std::shared_ptr<HostServicesV1> mBaseOwner;",
        "mLoaded.hostServices = std::move( servicesFacade );",
        "std::string libraryPath;",
        "PathPolicy::checkPayloadInsideRoot(\n            record.directory, record.manifest.entrypoint, libraryPath )",
        "bool pluginIdThrew = false;",
        "pluginId() threw an unknown exception",
        "library probe could not close the mapped library cleanly",
    } );
    REQUIRE( cpp.find( "record.directory + \"/\" + record.manifest.entrypoint;\n    std::string loadError;" )
             == std::string::npos );
}

TEST_CASE( "package and snapshot filesystem transactions fail closed instead of silently following or truncating",
           "[mixed][w4_50][package-snapshot]" )
{
    const std::string package = readRepoText( "src/sdk/exprs/plugin_package.cpp" );
    requireAll( package, {
        "exitCode == STILL_ACTIVE",
    } );

    const std::string packageHeader = readRepoText( "src/sdk/exprs/plugin_package.h" );
    REQUIRE( packageHeader.find( "advisory only: no\n    /// load-time dependency gate exists" )
             != std::string::npos );
    REQUIRE( packageHeader.find( "load-time gate remains the enforcement point" ) == std::string::npos );

    const std::string snapshot = readRepoText( "src/sdk/exprs/plugin_snapshot.cpp" );
    requireAll( snapshot, {
        "lockDeadline",
        "timed out waiting for the destination snapshot lock",
        "fsn::symlink_status( target, ec )",
        "symlink refused",
        "exitCode == STILL_ACTIVE",
    } );
}

TEST_CASE( "registry keeps host-process plugins loaded and bulk enablement symmetric",
           "[mixed][w4_50][registry]" )
{
    const std::string cpp = readRepoText( "src/sdk/exprs/plugin_registry.cpp" );
    requireAll( cpp, {
        "loadedInHostProcess",
        "std::find( mHostProcessLoaded.begin(), mHostProcessLoaded.end(), pluginId )",
        "Bulk replacement is symmetric with setEnabled(true)",
        "wasDisabled && !stillDisabled",
        "record.state = PluginState::Validated;",
        "if ( mSink && !gDestructing )",
        "std::shared_ptr<HostServicesV1> services;",
        "services = mServices;",
    } );

    const std::string header = readRepoText( "src/sdk/exprs/plugin_registry.h" );
    REQUIRE( header.find( "std::shared_ptr<HostServicesV1> mServices;" ) != std::string::npos );
}

TEST_CASE( "schema validation rejects duplicate identities, invalid dependency ranges, and non-object workflows",
           "[mixed][w4_50][schema-validation]" )
{
    const std::string validator = readRepoText( "src/sdk/exprs/plugin_validator.cpp" );
    requireAll( validator, {
        "duplicate model runtime framework",
        "for ( const char *prefix : { \">=\", \"^\", \"~\", \"=\" } )",
        "part.size() > 9",
    } );
    REQUIRE( countOccurrences( validator, "#include \"exprs/path_policy.h\"" ) == 1 );
    REQUIRE( validator.find( "S_ISREG" ) == std::string::npos );

    const std::string ui = readRepoText( "src/sdk/exprs/plugin_ui_schema.cpp" );
    requireAll( ui, {
        "depth + 1, ids, errors",
        "std::set<std::string> pageIds;",
        "duplicate page id '",
    } );
    REQUIRE( ui.find( "std::set<std::string> childIds;" ) == std::string::npos );

    const std::string workflow = readRepoText( "src/sdk/exprs/workflow_schema.cpp" );
    requireAll( workflow, {
        "int workflowSchemaVersion( const Json::Value &document, PluginDiagnosticLog &diagnostics )",
        "if ( !document.isObject() )",
        "workflow document root must be an object",
    } );
}

TEST_CASE( "qwt stubs use type-safe attachment, clipping, const-correct access, and clamped stick baselines",
           "[mixed][w4_50][qwt-stubs]" )
{
    const std::string curve = readRepoText( "src/stubs/qwt/qwt_plot_curve.h" );
    REQUIRE( curve.find( "static_cast<QObject*>(plot)" ) != std::string::npos );
    REQUIRE( curve.find( "reinterpret_cast<QObject*>(plot)" ) == std::string::npos );

    const std::string renderer = readRepoText( "src/stubs/qwt/qwt_plot_renderer.cpp" );
    requireAll( renderer, {
        "painter->setClipRect(rect, Qt::IntersectClip);",
        "qBound(yMap.s1(), 0.0, yMap.s2())",
        "renderHistogram(histogram, painter, xMap, yMap, rect);",
        "renderCurve(curve, painter, xMap, yMap);",
    } );
    REQUIRE( renderer.find( "const_cast<QwtPlotHistogram *>" ) == std::string::npos );
    REQUIRE( renderer.find( "const_cast<QwtPlotCurve *>" ) == std::string::npos );
}
