/***************************************************************************
 * src/plugins/host/plugin_host_process_runtime.cpp
 ***************************************************************************/
#include "plugin_host_process_runtime.h"

#include "plugin_host_protocol.h"
#include "plugin_host_proxies.h"
#include "operators/framework/rs_operator.h"  // complete type: this TU invokes operator factories (arch-debt-layer2 fwd-decl in plugin_interface.h)

#include "exprs/ipc_frame.h"
#include "exprs/plugin_capabilities.h"
#include "exprs/plugin_loader.h"
#include "exprs/plugin_registry.h"
#include "exprs/plugin_ui_schema.h"
#include "operators/framework/rs_operator.h"
#include "platform/portable.h"

#include <cstring>
#include <filesystem>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#endif

using namespace exprs;
using namespace sicnu::plugins;
using namespace sicnu::plugins::hostprotocol;

namespace sicnu {
namespace plugins {

std::string defaultPluginHostWorkerPath()
{
    std::filesystem::path exePath;
#ifdef _WIN32
    // #2783: the ANSI module-file lookup corrupted non-ASCII install paths
    // (an ACP-encoded lossy narrow buffer) long before the UTF-8 → UTF-16
    // CreateProcessW spawn contract runs, and generic_string() would encode
    // them right back through the ACP. Discover through the wide API and
    // return the path via the single-source utf8 boundary helpers so a
    // Chinese/any-Unicode install directory survives the whole trip.
    for ( DWORD capacity = MAX_PATH; capacity <= 32768; capacity *= 2 )
    {
        std::vector<wchar_t> buffer( capacity, L'\0' );
        const DWORD size = ::GetModuleFileNameW( nullptr, buffer.data(), capacity );
        if ( size == 0 )
            break;
        if ( size < capacity )
        {
            exePath = std::filesystem::path(
                          std::wstring( buffer.data(), size ) ).parent_path();
            break;
        }
    }
#else
    std::error_code ec;
    exePath = std::filesystem::read_symlink( "/proc/self/exe", ec ).parent_path();
    if ( ec )
        exePath.clear();
#endif
    if ( exePath.empty() )
        return {};
#ifdef _WIN32
    return portable::pathToUtf8( exePath / "exprs_plugin_host_worker.exe" );
#else
    {
        const std::u8string leaf = ( exePath / "exprs_plugin_host_worker" ).generic_u8string();
        return std::string( reinterpret_cast<const char *>( leaf.data() ), leaf.size() );
    }
#endif
}

} // namespace plugins
} // namespace sicnu

PluginHostProcessRuntime::PluginHostProcessRuntime( Options options )
    : mOptions( std::move( options ) )
{
    if ( mOptions.workerPath.empty() )
        mOptions.workerPath = defaultPluginHostWorkerPath();
}

namespace {

/// Builds/refreshes the plugin.load "limits" object for ONE peer
/// (plugin-platform 9.0 peer-awareness, see loadPlugin). Reused by respawn
/// so a fresh worker always negotiates against ITS OWN advertised features.
void applyLimitsForPeer( const exprs::PluginQuota &quota, bool peerDirectional,
                         Json::Value &params )
{
    Json::Value limits( Json::objectValue );
    exprs::IpcFrameLimits transport;
    const long long requestBytes = quota.maxRequestBytes > 0
                                       ? quota.maxRequestBytes
                                       : static_cast<long long>( transport.maxFrameBytes );
    const long long responseBytes = quota.maxResponseBytes > 0
                                        ? quota.maxResponseBytes
                                        : static_cast<long long>( transport.maxFrameBytes );
    if ( peerDirectional )
    {
        if ( requestBytes > 0 && requestBytes < static_cast<long long>( transport.maxFrameBytes ) )
            limits["maxRequestBytes"] = static_cast<Json::Int64>( requestBytes );
        if ( responseBytes > 0 && responseBytes < static_cast<long long>( transport.maxFrameBytes ) )
            limits["maxResponseBytes"] = static_cast<Json::Int64>( responseBytes );
    }
    else
    {
        const long long sharedFallback = std::min( requestBytes, responseBytes );
        if ( sharedFallback > 0 && sharedFallback < static_cast<long long>( transport.maxFrameBytes ) )
            limits["maxFrameBytes"] = static_cast<Json::Int64>( sharedFallback );
    }
    limits["maxConcurrentRequests"] = quota.maxRequestConcurrency;
    params["limits"] = limits;
}

} // namespace

bool PluginHostProcessRuntime::loadParamsFor( const PluginRecord &record,
                                              HostServicesV1 &services, Json::Value &params,
                                              PluginDiagnosticLog &log ) const
{
    (void)log;
    params = Json::Value( Json::objectValue );
    params["entrypoint"] = record.manifest.entrypoint;
    params["pluginDirectory"] = record.directory;
    params["manifest"] = record.manifest.toJson();
    Json::Value serviceValues( Json::objectValue );
    serviceValues["tempDirectory"] = services.tempDirectory();
    serviceValues["workspaceRoot"] = services.workspaceRoot();
    serviceValues["dataDirectory"] = services.dataDirectory();
    serviceValues["pluginDirectory"] = services.pluginDirectory();
    params["services"] = serviceValues;
    return true;
}

bool PluginHostProcessRuntime::loadPlugin( const PluginRecord &record, HostServicesV1 &services,
                                           PluginContributionSink &sink,
                                           PluginDiagnosticLog &log )
{
    const std::string pluginId = record.id();

    Json::Value params;
    if ( !loadParamsFor( record, services, params, log ) )
        return false;

    auto entry = std::make_shared<PluginHostSessionEntry>();
    PluginHostProcessSession::SpawnOptions spawnOptions;
    spawnOptions.workerPath = mOptions.workerPath;
    spawnOptions.pluginId = pluginId;
    spawnOptions.pluginDirectory = record.directory;
    // Manifest quotas clamped to host ceilings; a manifest can lower its own
    // limits but never raise them beyond policy.
    entry->quota = mOptions.quotaCeilings;
    {
        std::vector<std::string> warnings;
        entry->quota.parseManifest( record.manifest.quotas, warnings );
        for ( const std::string &warning : warnings )
            log.add( PluginDiagnosticCode::ManifestInvalidField, PluginDiagnosticSeverity::Warning,
                     warning, pluginId );
        entry->quota.clampTo( mOptions.quotaCeilings );
    }
    spawnOptions.quota = entry->quota;
    spawnOptions.handshakeTimeoutMs = mOptions.handshakeTimeoutMs;
    spawnOptions.killGraceMs = mOptions.killGraceMs;

    auto session = PluginHostProcessSession::spawn( spawnOptions, log );
    if ( !session )
    {
        log.add( PluginDiagnosticCode::HostProcessUnavailable, PluginDiagnosticSeverity::Error,
                 "could not launch the host-process worker", pluginId );
        return false;
    }

    applyLimitsForPeer( entry->quota, session->peerSupportsDirectionalFrameCaps(), params );
    entry->session = session;
    entry->loadParams = params;
    entry->entrypointPath = record.directory + "/" + record.manifest.entrypoint;
    entry->runtime = this;
    entry->pluginId = pluginId;

    IpcChannel::Outcome outcome =
        session->requestControlRaw( kLoadPlugin, params, mOptions.loadTimeoutMs );
    if ( outcome.status != IpcChannel::Outcome::Status::Ok )
    {
        // Parity contract (#1348 D-6 closure): the worker's own loader runs
        // the SAME typed diagnostics as the in-process loader and ships its
        // whole log in IpcError.data (plugin_host_worker_main.cpp, E4002).
        // Re-emit those records with their ORIGINAL codes so the host-process
        // channel reports e.g. InitializationFailed for an id mismatch
        // exactly like dlopen in-process — no folding into LibraryLoadFailed.
        // Unreachable-worker failures (timeout, channel closed) carry no
        // typed log and keep the session-level diagnostic below.
        bool forwardedTyped = false;
        if ( outcome.status == IpcChannel::Outcome::Status::Error
             && outcome.error.data.isArray() )
        {
            for ( const Json::Value &item : outcome.error.data )
            {
                PluginDiagnostic diagnostic = PluginDiagnostic::fromJson( item );
                if ( diagnostic.code == PluginDiagnosticCode::None )
                    continue;
                diagnostic.pluginId = pluginId;
                log.add( diagnostic );
                forwardedTyped = true;
            }
        }
        if ( !forwardedTyped )
        {
            log.add( PluginDiagnosticCode::LibraryLoadFailed, PluginDiagnosticSeverity::Error,
                     "worker plugin.load failed: " + outcome.error.message, pluginId );
        }
        else
        {
            log.add( PluginDiagnosticCode::LibraryLoadFailed, PluginDiagnosticSeverity::Error,
                     "worker plugin.load failed (" + outcome.error.message
                         + "); the worker's typed load diagnostics are recorded above",
                     pluginId );
        }
        session->shutdown( 5000, log );
        return false;
    }

    // Register PROXY contributions from the worker's registration report.
    // The bounds traveled TO the worker with plugin.load; only now may the
    // host cap its own channel per direction (a cap applied earlier could
    // have stranded a large plugin.load frame below the worker's knowledge).
    session->applyQuotaFrameCaps();
    bool registrationsOk = true;
    // swarm-review SDK-2: the registration report arrives from the worker
    // process and is therefore UNTRUSTED input. A forged element that is not a
    // string (e.g. {"operators":[{}]}) would make asString() throw
    // Json::LogicError; loadPlugin has no try/catch, so the throw would escape
    // into the host and terminate it — breaking the process-isolation contract.
    // jsoncpp's find() (behind operator[]/get()) ALSO asserts on a non-object,
    // non-null value, so the report and each section are shape-gated before any
    // member access, every element is type-gated before its cast (the
    // worker_main peerString pattern), and the whole block sits behind a
    // totality boundary so no residual Json::LogicError can escape either.
    auto peerRegisteredString = []( const Json::Value &value ) {
        return value.isNull() || value.isString();
    };
    auto refuseRegistration = [&]( const std::string &what, const char *expected ) {
        log.add( PluginDiagnosticCode::IpcProtocolError, PluginDiagnosticSeverity::Error,
                 "worker registration report '" + what + "' is not " + expected
                     + " (E6002)",
                 pluginId );
        session->shutdown( 5000, log );
        return false;
    };
    try
    {
        // The ROOT must be an object before any member access: operator[]
        // throws Json::LogicError on a string/array reply, and loadPlugin has
        // no outer catch.
        if ( !outcome.result.isNull() && !outcome.result.isObject() )
            return refuseRegistration( "result", "an object" );
        const Json::Value &registered = outcome.result["registered"];
        if ( !registered.isNull() && !registered.isObject() )
            return refuseRegistration( "registered", "an object" );
        for ( const char *section : { "operators", "dataProviders", "modelRuntimes",
                                      "agentTools" } )
        {
            const Json::Value &value =
                registered.get( section, Json::Value( Json::nullValue ) );
            if ( !value.isNull() && !value.isArray() )
                return refuseRegistration( section, "an array" );
        }
        for ( const Json::Value &operatorId :
              registered.get( "operators", Json::Value( Json::arrayValue ) ) )
        {
            if ( !peerRegisteredString( operatorId ) )
                return refuseRegistration( "operators[]", "a string" );
            auto factory = [entry, id = operatorId.asString()]()
                -> std::unique_ptr<sicnu::operators::RSOperator> {
                return makeHostProcessOperatorProxy( entry, entry->pluginId, id );
            };
            if ( !sink.registerOperatorFactory( pluginId, operatorId.asString(), factory ) )
                registrationsOk = false;
        }
        for ( const Json::Value &providerId :
              registered.get( "dataProviders", Json::Value( Json::arrayValue ) ) )
        {
            if ( !peerRegisteredString( providerId ) )
                return refuseRegistration( "dataProviders[]", "a string" );
            auto provider =
                makeHostProcessDataProviderProxy( entry, pluginId, providerId.asString() );
            if ( !sink.registerDataProvider( pluginId, providerId.asString(), provider ) )
                registrationsOk = false;
        }
        for ( const Json::Value &framework :
              registered.get( "modelRuntimes", Json::Value( Json::arrayValue ) ) )
        {
            // Capability gate (9.0): the worker reports frameworks the plugin
            // REGISTERED; the host refuses (typed E5005) any framework the
            // manifest's declared access model does not list — load fails, the
            // worker is torn down (the registry's load path revokes the
            // registrations made so far), nothing stays half-registered.
            // accessDeclarationFor COPIES under the registry lock: a raw
            // record pointer would dangle across a concurrent refresh.
            if ( !peerRegisteredString( framework ) )
                return refuseRegistration( "modelRuntimes[]", "a string" );
            const Json::Value access =
                exprs::PluginRegistry::instance().accessDeclarationFor( pluginId );
            if ( !exprs::modelFrameworkAllowed( access, framework.asString() ) )
            {
                log.add( PluginDiagnosticCode::PermissionDenied, PluginDiagnosticSeverity::Error,
                         "model framework '" + framework.asString()
                             + "' is outside the declared access model (E5005)",
                         pluginId );
                session->shutdown( 5000, log );
                return false;
            }
            auto factory = [entry, frameworkName = framework.asString()](
                               const PluginModelRequestV1 &request,
                               std::string &error ) -> PluginModelRuntimePtrV1 {
                return makeHostProcessModelRuntimeProxy( entry, entry->pluginId, frameworkName,
                                                         request, error );
            };
            if ( !sink.registerModelRuntime( pluginId, framework.asString(), factory ) )
                registrationsOk = false;
        }
        for ( const Json::Value &toolId :
              registered.get( "agentTools", Json::Value( Json::arrayValue ) ) )
        {
            if ( !peerRegisteredString( toolId ) )
                return refuseRegistration( "agentTools[]", "a string" );
            auto tool = makeHostProcessAgentToolProxy( entry, pluginId, toolId.asString() );
            if ( !sink.registerAgentTool( pluginId, toolId.asString(), tool ) )
                registrationsOk = false;
        }
    }
    catch ( const Json::Exception &exception )
    {
        // Totality boundary (swarm-review SDK-2): a residual jsoncpp type error
        // from the untrusted report degrades to a typed load failure — it must
        // never escape loadPlugin, which has no catch on the host side.
        log.add( PluginDiagnosticCode::LibraryLoadFailed, PluginDiagnosticSeverity::Error,
                 std::string( "worker registration report threw: " ) + exception.what(),
                 pluginId );
        session->shutdown( 5000, log );
        return false;
    }
    if ( !registrationsOk )
    {
        log.add( PluginDiagnosticCode::RegistrationFailed, PluginDiagnosticSeverity::Error,
                 "one or more worker registrations were rejected by the sink", pluginId );
        session->shutdown( 5000, log );
        return false;
    }

    std::lock_guard<std::mutex> lock( mMutex );
    mSessions[ pluginId ] = entry;
    return true;
}

bool PluginHostProcessRuntime::respawn( const std::string &pluginId,
                                        PluginHostSessionEntry &entry, PluginDiagnosticLog &log )
{
    // Restart policy is GLOBAL (one budget shared by every hosted plugin):
    // apply it under the dedicated counters mutex so the check-and-increment
    // stays atomic across concurrent respawns WITHOUT holding mMutex across
    // the slow work below (spawn handshake + plugin.load may legitimately
    // run up to loadTimeoutMs; that must never stall load/unload/describe
    // of the OTHER entries).
    {
        std::lock_guard<std::mutex> restartLock( mRestartMutex );
        const auto now = std::chrono::steady_clock::now();
        if ( mRestartWindowArmed
             && std::chrono::duration_cast<std::chrono::milliseconds>( now
                                                                       - mFirstRestart )
                    .count()
                    > mOptions.restartWindowMs )
        {
            mRestartWindowArmed = false;
            mRestartCount = 0;
        }
        if ( !mRestartWindowArmed )
        {
            mRestartWindowArmed = true;
            mFirstRestart = now;
            mRestartCount = 0;
        }
        if ( mRestartCount >= mOptions.maxRestarts )
        {
            log.add( PluginDiagnosticCode::HostProcessCrashed,
                     PluginDiagnosticSeverity::Error,
                     "restart policy exhausted (" + std::to_string( mOptions.maxRestarts )
                         + " respawns in " + std::to_string( mOptions.restartWindowMs )
                         + " ms); unload/reload resets it",
                     pluginId );
            return false;
        }
        ++mRestartCount;
    }

    // Per-entry serialization: the spawn/reload/publish sequence below is
    // exclusive against itself per plugin, so a slow respawn stalls only
    // ITS OWN entry. Proxies call respawn OUTSIDE entry.mutex (a
    // non-recursive double-lock would throw), readers snapshot entry.session
    // ONLY under entry.mutex, and mMutex is NOT held here — so taking
    // entry.mutex creates no lock-order inversion. spawn() touches only the
    // fresh session's own pipes/job/process, so concurrent respawns of
    // DISTINCT entries are safe.
    std::lock_guard<std::mutex> entryLock( entry.mutex );

    // The plugin was unloaded while this recovery raced it: the entry is
    // orphaned (out of mSessions), so a spawned worker here would be
    // invisible to diagnostics and outlive the unload contract (#1383).
    if ( entry.retired.load( std::memory_order_acquire ) )
    {
        log.add( PluginDiagnosticCode::HostProcessCrashed, PluginDiagnosticSeverity::Warning,
                 "respawn refused: the plugin was unloaded while recovery was in flight",
                 pluginId );
        return false;
    }

    PluginHostProcessSession::SpawnOptions spawnOptions;
    spawnOptions.workerPath = mOptions.workerPath;
    spawnOptions.pluginId = pluginId;
    spawnOptions.quota = entry.quota;
    spawnOptions.handshakeTimeoutMs = mOptions.handshakeTimeoutMs;
    spawnOptions.killGraceMs = mOptions.killGraceMs;

    auto session = PluginHostProcessSession::spawn( spawnOptions, log );
    if ( !session )
        return false;
    // The fresh worker negotiated ITS OWN features; rebuild the limits for
    // this peer before sending the cached plugin.load params. Only this
    // entry's respawn mutates entry.loadParams (the proxy-side armed flag
    // keeps one respawn per entry), and it is published under entry.mutex.
    applyLimitsForPeer( entry.quota, session->peerSupportsDirectionalFrameCaps(),
                        entry.loadParams );
    IpcChannel::Outcome outcome =
        session->requestControlRaw( kLoadPlugin, entry.loadParams, mOptions.loadTimeoutMs );
    if ( outcome.status != IpcChannel::Outcome::Status::Ok )
    {
        log.add( PluginDiagnosticCode::HostProcessCrashed, PluginDiagnosticSeverity::Error,
                 "respawned worker failed to reload the plugin: " + outcome.error.message,
                 pluginId );
        session->shutdown( 5000, log );
        return false;
    }
    // The bounds traveled TO the fresh worker with plugin.load; cap the
    // host's own channel per direction only now (see loadPlugin).
    session->applyQuotaFrameCaps();
    // Generation continuity: the fresh session reads constant 1 without
    // this, making the generation diagnostic useless for telling restarts
    // apart. entry.mutex is held here, so the predecessor read is race-free.
    if ( entry.session )
        session->inheritGeneration( entry.session->generation() );
    // Publish under the SAME entry.mutex held above: readers get a
    // happens-before edge on the swapped-in session.
    entry.session = session;
    log.add( PluginDiagnosticCode::HostProcessCrashed, PluginDiagnosticSeverity::Info,
             "worker respawned and the plugin was reloaded (restart policy applied)", pluginId );
    return true;
}

bool PluginHostProcessRuntime::unloadPlugin( const std::string &pluginId,
                                             PluginDiagnosticLog &log )
{
    std::shared_ptr<PluginHostProcessSession> session;
    PluginHostSessionEntryPtr entry;
    {
        std::lock_guard<std::mutex> lock( mMutex );
        auto iterator = mSessions.find( pluginId );
        if ( iterator == mSessions.end() )
            return true; // nothing hosted (failed load) — nothing to tear down
        // respawn() publishes entry->session under entry.mutex; read it under
        // the SAME mutex (a concurrent shared_ptr copy vs store is UB).
        std::lock_guard<std::mutex> entryLock( iterator->second->mutex );
        session = iterator->second->session;
        entry = iterator->second;
        // Retire BEFORE the map erase leaves this lock: any in-flight proxy
        // that later wins tryRecovery sees retired under respawn()'s
        // entry.mutex and cannot resurrect a worker for the unloaded plugin
        // (#1383).
        iterator->second->retired.store( true, std::memory_order_release );
    }
    // Erase the map entry OUTSIDE the entry's own mutex: erase() drops the
    // map's shared_ptr, and when this was the last reference the entry (with
    // its std::mutex member) is destroyed right there — destroying a mutex
    // while this thread still holds it aborts on MSVC ("mutex destroyed while
    // busy") and is silent UB on POSIX. Holding our own reference keeps the
    // entry alive until the lock_guard above has released it; the identity
    // check keeps a concurrent respawn's fresh entry from being evicted.
    {
        std::lock_guard<std::mutex> lock( mMutex );
        auto iterator = mSessions.find( pluginId );
        if ( iterator != mSessions.end() && iterator->second == entry )
            mSessions.erase( iterator );
    }
    entry.reset();
    const bool shutdownOk = session->shutdown( 10000, log );
    // M3 evidence trail: keep the post-shutdown process-group probe result
    // ("no" = group fully reaped, "unknown" = probe could not decide) so
    // doctor/debug-bundle can show cleanup evidence AFTER the session is
    // gone. Recorded for both shutdown outcomes — a forced kill must still
    // prove (or honestly decline to claim) group cleanup.
    {
        std::lock_guard<std::mutex> lock( mMutex );
        // Bounded evidence trail (support surface, not a ledger): the most
        // recent 64 retirements; the oldest entries are dropped.
        if ( mRetiredGroups.size() >= 64 )
            mRetiredGroups.erase( mRetiredGroups.begin() );
        mRetiredGroups[ pluginId ] = session->processGroupState();
    }
    // The restart-exhaustion diagnostic promises "unload/reload resets it".
    // A deliberate unload IS the administrative reset point: without this the
    // reloaded plugin stayed bound by the budget its pre-unload crashes
    // exhausted, contradicting the contract the diagnostic states.
    {
        std::lock_guard<std::mutex> restartLock( mRestartMutex );
        mRestartCount = 0;
        mRestartWindowArmed = false;
    }
    return shutdownOk;
}

Json::Value PluginHostProcessRuntime::diagnosticsSnapshot() const
{
    std::lock_guard<std::mutex> lock( mMutex );
    Json::Value snapshot( Json::objectValue );
    snapshot["protocolVersion"] = EXP_RS_HOST_PROTOCOL_VERSION;
    snapshot["workerPath"] = mOptions.workerPath;
    snapshot["restartPolicy"] = [this] {
        // The counters move under mRestartMutex (respawn no longer holds
        // mMutex while respawning); read them under their own mutex.
        std::lock_guard<std::mutex> restartLock( mRestartMutex );
        Json::Value policy( Json::objectValue );
        policy["maxRestarts"] = mOptions.maxRestarts;
        policy["windowMs"] = static_cast<Json::Int64>( mOptions.restartWindowMs );
        policy["restartCount"] = mRestartCount;
        policy["windowArmed"] = mRestartWindowArmed;
        return policy;
    }();
    Json::Value plugins( Json::objectValue );
    for ( const auto &[ pluginId, entry ] : mSessions )
    {
        // Snapshot the session under entry.mutex: respawn() swaps it in
        // place under that mutex (a concurrent shared_ptr read/write would
        // be UB), then all probes run on the local copy.
        std::shared_ptr<PluginHostProcessSession> session;
        {
            std::lock_guard<std::mutex> entryLock( entry->mutex );
            session = entry->session;
        }
        Json::Value entryJson( Json::objectValue );
        entryJson["workerAlive"] = session->isAlive();
        entryJson["generation"] = session->generation();
        entryJson["poisoned"] = session->isPoisoned();
        entryJson["effectiveConcurrency"] = session->effectiveConcurrency();
        // M10: worker identity + event-drop counter for doctor surfaces.
        entryJson["workerPid"] = static_cast<Json::Int64>( session->workerPid() );
        entryJson["droppedEvents"] = static_cast<Json::Int64>( session->droppedEvents() );
        // M2 observability: in-flight / peak / gate waiters / typed failure.
        entryJson["inFlight"] = session->inFlight();
        entryJson["peakInFlight"] = session->peakInFlight();
        entryJson["gateWaiters"] = session->gateWaiters();
        entryJson["lastFailure"] = session->lastFailure();
        // M3 orphan detection: honest group state ("yes"/"no"/"unknown").
        entryJson["processGroupState"] = session->processGroupState();
        entryJson["quota"] = entry->quota.toJson();
        plugins[ pluginId ] = entryJson;
    }
    snapshot["plugins"] = plugins;
    Json::Value retired( Json::objectValue );
    for ( const auto &[ pluginId, state ] : mRetiredGroups )
        retired[ pluginId ] = state;
    snapshot["retiredGroups"] = retired;
    return snapshot;
}

Json::Value PluginHostProcessRuntime::describeUiSchema( const std::string &pluginId,
                                                        PluginDiagnosticLog &log )
{
    Json::Value result( Json::objectValue );
    std::shared_ptr<PluginHostProcessSession> session;
    {
        std::lock_guard<std::mutex> lock( mMutex );
        auto iterator = mSessions.find( pluginId );
        if ( iterator == mSessions.end() )
        {
            result["ok"] = false;
            result["error"] = "plugin is not hosted (E4003)";
            return result;
        }
        // Snapshot under entry.mutex (respawn() swaps the session there).
        std::lock_guard<std::mutex> entryLock( iterator->second->mutex );
        session = iterator->second->session;
    }
    // Capability gate (9.0): a manifest whose access object explicitly
    // declares ui:false gets a typed policy refusal, never a rendered
    // surface. Undeclared keeps every pre-9.0 behavior.
    {
        const Json::Value access =
            exprs::PluginRegistry::instance().accessDeclarationFor( pluginId );
        if ( exprs::accessBool( access, "ui" ) == 0 )
        {
            result["ok"] = false;
            result["code"] = "E5005";
            result["error"] =
                "manifest access declares ui:false; declarative UI refused (E5005)";
            log.add( PluginDiagnosticCode::PermissionDenied, PluginDiagnosticSeverity::Warning,
                     result["error"].asString(), pluginId );
            return result;
        }
    }
    if ( !session || !session->isAlive() )
    {
        result["ok"] = false;
        result["error"] = "worker process is not running (E6005)";
        return result;
    }
    IpcChannel::Outcome outcome =
        session->request( kDescribeUi, Json::Value( Json::objectValue ),
                          std::max( 10000, mOptions.handshakeTimeoutMs ) );
    if ( outcome.status == IpcChannel::Outcome::Status::Error
         && outcome.error.code == "E6008" )
    {
        result["ok"] = false;
        result["error"] = "plugin provides no declarative UI (E6008)";
        return result;
    }
    if ( outcome.status != IpcChannel::Outcome::Status::Ok )
    {
        result["ok"] = false;
        result["error"] = outcome.error.message.empty()
                              ? "ui.describe failed"
                              : outcome.error.message;
        if ( !outcome.error.code.empty() )
        {
            result["code"] = outcome.error.code;
            result["error"] = result["error"].asString() + " (" + outcome.error.code + ")";
        }
        log.add( PluginDiagnosticCode::IpcProtocolError, PluginDiagnosticSeverity::Warning,
                 "ui.describe failed: " + outcome.error.message, pluginId );
        return result;
    }
    // Host-side re-validation (issue #1039): the schema comes from the
    // UNTRUSTED worker process, so the host never trusts the worker's own
    // validation. A hostile or buggy schema must fail typed here — an
    // unguarded asBool()/asDouble() on the GUI thread would otherwise
    // terminate the application, and unbounded group nesting would exhaust
    // the stack.
    exprs::PluginUiSchemaParseResult validated;
    try
    {
        validated = exprs::validatePluginUiSchema( outcome.result["schema"] );
    }
    catch ( const std::exception &exception )
    {
        result["ok"] = false;
        result["code"] = "E5005";
        result["error"] = std::string( "worker UI schema validation threw: " )
                          + exception.what();
        log.add( PluginDiagnosticCode::IpcProtocolError, PluginDiagnosticSeverity::Warning,
                 result["error"].asString(), pluginId );
        return result;
    }
    if ( !validated.ok() )
    {
        std::string detail;
        for ( const std::string &error : validated.errors )
            detail += ( detail.empty() ? "" : "; " ) + error;
        result["ok"] = false;
        result["code"] = "E5005";
        result["error"] = "worker UI schema failed host-side validation: " + detail;
        log.add( PluginDiagnosticCode::IpcProtocolError, PluginDiagnosticSeverity::Warning,
                 result["error"].asString(), pluginId );
        return result;
    }
    result["ok"] = true;
    result["schema"] = validated.normalized;
    return result;
}

Json::Value PluginHostProcessRuntime::invokeUi( const std::string &pluginId,
                                                const Json::Value &event, int timeoutMs,
                                                PluginDiagnosticLog &log )
{
    Json::Value result( Json::objectValue );
    std::shared_ptr<PluginHostProcessSession> session;
    {
        std::lock_guard<std::mutex> lock( mMutex );
        auto iterator = mSessions.find( pluginId );
        if ( iterator == mSessions.end() )
        {
            result["ok"] = false;
            result["error"] = "plugin is not hosted (E4003)";
            return result;
        }
        // Snapshot under entry.mutex (respawn() swaps the session there).
        std::lock_guard<std::mutex> entryLock( iterator->second->mutex );
        session = iterator->second->session;
    }
    if ( !session || !session->isAlive() )
    {
        result["ok"] = false;
        result["error"] = "worker process is not running (E6005)";
        return result;
    }
    // Same capability gate as describeUiSchema (9.0): ui:false refuses
    // event delivery too — a refused surface cannot be invoked either.
    {
        const Json::Value access =
            exprs::PluginRegistry::instance().accessDeclarationFor( pluginId );
        if ( exprs::accessBool( access, "ui" ) == 0 )
        {
            result["ok"] = false;
            result["code"] = "E5005";
            result["error"] = "manifest access declares ui:false; ui.invoke refused (E5005)";
            return result;
        }
    }
    // Host-side event validation (9.0): bounded ids, known event type and a
    // capped value are enforced BEFORE the worker round-trip. The channel is
    // untouched by this refusal (E6010), unlike a protocol-level E6002.
    {
        const exprs::PluginUiEventParseResult eventCheck = exprs::validateUiEvent( event );
        if ( !eventCheck.ok() )
        {
            std::string detail;
            for ( const std::string &error : eventCheck.errors )
                detail += ( detail.empty() ? "" : "; " ) + error;
            result["ok"] = false;
            result["code"] = "E6010";
            result["error"] = "ui event failed host-side validation: " + detail;
            log.add( PluginDiagnosticCode::UiEventInvalid, PluginDiagnosticSeverity::Warning,
                     result["error"].asString(), pluginId );
            return result;
        }
    }
    Json::Value params( Json::objectValue );
    params["event"] = event;
    IpcChannel::Outcome outcome =
        session->request( kInvokeUi, params, timeoutMs > 0 ? timeoutMs : 10000 );
    if ( outcome.status != IpcChannel::Outcome::Status::Ok )
    {
        result["ok"] = false;
        result["error"] = outcome.error.message.empty() ? "ui.invoke failed"
                                                        : outcome.error.message;
        if ( !outcome.error.code.empty() )
            result["code"] = outcome.error.code;
        return result;
    }
    result["ok"] = true;
    // Untrusted reply root: a non-object answer used to throw Json::LogicError
    // here and escape invokeUi into the host.
    if ( !outcome.result.isObject() )
    {
        result["ok"] = false;
        result["code"] = "E6002";
        result["error"] = "worker ui.invoke reply is not an object (E6002)";
        log.add( PluginDiagnosticCode::IpcProtocolError, PluginDiagnosticSeverity::Warning,
                 result["error"].asString(), pluginId );
        return result;
    }
    result["response"] = outcome.result.get( "response", Json::Value( Json::nullValue ) );
    return result;
}

bool PluginHostProcessRuntime::isWorkerAlive( const std::string &pluginId ) const
{
    std::lock_guard<std::mutex> lock( mMutex );
    auto iterator = mSessions.find( pluginId );
    if ( iterator == mSessions.end() )
        return false;
    // Snapshot under entry.mutex (respawn() swaps the session there).
    std::lock_guard<std::mutex> entryLock( iterator->second->mutex );
    const auto &session = iterator->second->session;
    return session && session->isAlive();
}
