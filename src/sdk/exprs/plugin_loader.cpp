/***************************************************************************
 * exprs/plugin_loader.cpp
 ***************************************************************************/
#include "exprs/plugin_loader.h"

#include "exprs/path_policy.h"
#include "exprs/plugin_diagnostics.h"

#if defined( _WIN32 )
#include <windows.h>
#include <filesystem>

#include "platform/portable.h"
#else
#include <dlfcn.h>
#endif

#include <set>

namespace exprs {

namespace {

// Platform library-loading seam. POSIX: dlopen/dlsym/dlclose. Windows:
// LoadLibraryW/GetProcAddress/FreeLibrary (wide paths via std::filesystem).
#if defined( _WIN32 )

std::string lastWindowsError()
{
    const DWORD code = ::GetLastError();
    LPWSTR buffer = nullptr;
    const DWORD size = ::FormatMessageW(
        FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr, code, MAKELANGID( LANG_NEUTRAL, SUBLANG_DEFAULT ),
        reinterpret_cast<LPWSTR>( &buffer ), 0, nullptr );
    std::string message;
    if ( size && buffer )
    {
        const int bytes = ::WideCharToMultiByte( CP_UTF8, 0, buffer, static_cast<int>( size ),
                                                 nullptr, 0, nullptr, nullptr );
        message.resize( bytes );
        ::WideCharToMultiByte( CP_UTF8, 0, buffer, static_cast<int>( size ), message.data(), bytes,
                               nullptr, nullptr );
        ::LocalFree( buffer );
    }
    while ( !message.empty() && ( message.back() == '\r' || message.back() == '\n' ) )
        message.pop_back();
    if ( message.empty() )
        message = "error " + std::to_string( code );
    return message;
}

/// Windows library-loading seam note: plain LoadLibraryW searches the
/// APPLICATION directory, never the loaded plugin's own directory, so a
/// plugin that ships dependent DLLs next to its entrypoint failed with
/// "module not found" (E4002) on Windows while the same package loaded on
/// POSIX via RPATH $ORIGIN.
///
/// The loader therefore uses the per-call LOAD_WITH_ALTERED_SEARCH_PATH,
/// whose order is the plugin's own directory, then the application
/// directory, then the system directories, then PATH — so BOTH kinds of
/// dependency resolve (plugin-shipped DLLs and host roots such as the
/// QCA/keychain/Qt runtime that live on PATH). The LOAD_LIBRARY_SEARCH_*
/// flag family would disable the PATH half, which is why it is NOT used;
/// AddDllDirectory would likewise be dead weight under this flag and is
/// deliberately absent (no process-global registration, no shared state).

void *openLibrary( const std::string &libraryPath, std::string &error )
{
    // Native (backslash) spelling: manifest/CMake paths carry forward
    // slashes, and LoadLibraryExW is strictest about the absolute form the
    // altered search order requires.
    // UTF-8 -> wide via the shared portable seam: constructing fs::path from
    // a narrow std::string decodes it with the process ACP, so a non-ASCII
    // plugin path either failed to load or resolved to a different file.
    std::filesystem::path path = sicnu::portable::pathFromUtf8( libraryPath );
    path.make_preferred();
    const std::wstring wide = path.wstring();
    HMODULE handle = ::LoadLibraryExW( wide.c_str(), nullptr,
                                       LOAD_WITH_ALTERED_SEARCH_PATH );
    if ( !handle )
    {
        error = "LoadLibraryExW failed: " + lastWindowsError();
        return nullptr;
    }
    return handle;
}

void *findSymbol( void *handle, const char *name )
{
    return reinterpret_cast<void *>( ::GetProcAddress( reinterpret_cast<HMODULE>( handle ), name ) );
}

bool closeLibrary( void *handle )
{
    return ::FreeLibrary( reinterpret_cast<HMODULE>( handle ) ) != 0;
}

// Windows has no lazy-load equivalent; probing loads fully.
void *openLibraryLazy( const std::string &libraryPath, std::string &error )
{
    return openLibrary( libraryPath, error );
}

#else

void *openLibrary( const std::string &libraryPath, std::string &error )
{
    void *handle = ::dlopen( libraryPath.c_str(), RTLD_NOW | RTLD_LOCAL );
    if ( !handle )
    {
        const char *message = ::dlerror();
        error = message ? message : "dlopen failed";
        return nullptr;
    }
    return handle;
}

void *openLibraryLazy( const std::string &libraryPath, std::string &error )
{
    // NOTE: dlopen runs the library's ELF initializers — "probe" means no
    // entrypoint invocation, not zero code execution. See docs/plugins.
    void *handle = ::dlopen( libraryPath.c_str(), RTLD_LAZY | RTLD_LOCAL );
    if ( !handle )
    {
        const char *message = ::dlerror();
        error = message ? message : "dlopen failed";
        return nullptr;
    }
    return handle;
}

void *findSymbol( void *handle, const char *name )
{
    return ::dlsym( handle, name );
}

bool closeLibrary( void *handle )
{
    return ::dlclose( handle ) == 0;
}

#endif

PluginDiagnostic makeError( PluginDiagnosticCode code, const std::string &pluginId,
                            const std::string &message, const std::string &field = {},
                            const std::string &file = {} )
{
    PluginDiagnostic diagnostic;
    diagnostic.code = code;
    diagnostic.severity = PluginDiagnosticSeverity::Error;
    diagnostic.pluginId = pluginId;
    diagnostic.message = message;
    diagnostic.field = field;
    diagnostic.file = file;
    return diagnostic;
}

/// Adapter that tags every contribution with the owning plugin id and
/// forwards into the sink. Also enforces: an id registered twice by the
/// same plugin is a RegistrationFailed error.
class SinkAdapter : public ContributionContextV1
{
public:
    SinkAdapter( const PluginManifest &manifest, const std::string &pluginId,
                 PluginContributionSink &sink, PluginDiagnosticLog &log )
        : mManifest( manifest )
        , mPluginId( pluginId )
        , mSink( sink )
        , mLog( log )
    {
    }

    bool registerOperatorFactory(
        const std::string &operatorId,
        std::function<std::unique_ptr<sicnu::operators::RSOperator>()> factory ) override
    {
        if ( !insert( operatorId ) )
            return false;
        if ( !mSink.registerOperatorFactory( mPluginId, operatorId, std::move( factory ) ) )
        {
            mLog.add( makeError( PluginDiagnosticCode::RegistrationFailed, mPluginId,
                                 "host rejected operator registration for '" + operatorId + "'",
                                 "operators" ) );
            return false;
        }
        return true;
    }

    bool registerDataProvider( const std::string &providerId,
                               std::shared_ptr<IPluginDataProviderV1> provider ) override
    {
        if ( !insert( providerId ) )
            return false;
        if ( !mSink.registerDataProvider( mPluginId, providerId, std::move( provider ) ) )
        {
            mLog.add( makeError( PluginDiagnosticCode::RegistrationFailed, mPluginId,
                                 "host rejected data provider registration for '" + providerId
                                     + "'",
                                 "data_providers" ) );
            return false;
        }
        return true;
    }

    bool registerModelRuntime( const std::string &framework,
                               PluginModelRuntimeFactoryV1 factory ) override
    {
        if ( !insert( framework ) )
            return false;
        if ( !mSink.registerModelRuntime( mPluginId, framework, std::move( factory ) ) )
        {
            mLog.add( makeError( PluginDiagnosticCode::RegistrationFailed, mPluginId,
                                 "host rejected model runtime registration for '" + framework
                                     + "'",
                                 "model_runtimes" ) );
            return false;
        }
        return true;
    }

    bool registerAgentTool( const std::string &toolId,
                            std::shared_ptr<IPluginAgentToolV1> tool ) override
    {
        if ( !insert( toolId ) )
            return false;
        if ( !mSink.registerAgentTool( mPluginId, toolId, std::move( tool ) ) )
        {
            mLog.add( makeError( PluginDiagnosticCode::RegistrationFailed, mPluginId,
                                 "host rejected agent tool registration for '" + toolId + "'",
                                 "agent_tools" ) );
            return false;
        }
        return true;
    }

    const PluginManifest &manifest() const override { return mManifest; }

private:
    bool insert( const std::string &id )
    {
        if ( id.empty() )
        {
            mLog.add( makeError( PluginDiagnosticCode::RegistrationFailed, mPluginId,
                                 "contribution registered with an empty id" ) );
            return false;
        }
        if ( !mSeenIds.insert( id ).second )
        {
            mLog.add( makeError( PluginDiagnosticCode::RegistrationFailed, mPluginId,
                                 "contribution id '" + id + "' registered twice", id ) );
            return false;
        }
        return true;
    }

    const PluginManifest &mManifest;
    std::string mPluginId;
    PluginContributionSink &mSink;
    PluginDiagnosticLog &mLog;
    std::set<std::string> mSeenIds;
};

/// Default host services: workspace/temp/data dirs resolved at construction.
class DefaultHostServices : public HostServicesV1
{
public:
    using HostLogSink = std::function<void( const char *, const std::string & )>;

    DefaultHostServices( std::string tempDirectory, std::string workspaceRoot,
                         std::string dataDirectory, HostLogSink sink )
        : mTempDirectory( std::move( tempDirectory ) )
        , mWorkspaceRoot( std::move( workspaceRoot ) )
        , mDataDirectory( std::move( dataDirectory ) )
        , mSink( std::move( sink ) )
    {
    }

    std::string tempDirectory() const override { return mTempDirectory; }
    std::string workspaceRoot() const override { return mWorkspaceRoot; }
    std::string dataDirectory() const override { return mDataDirectory; }
    void log( const char *level, const std::string &message ) override
    {
        if ( mSink )
            mSink( level, message );
    }

private:
    std::string mTempDirectory;
    std::string mWorkspaceRoot;
    std::string mDataDirectory;
    HostLogSink mSink;
};

/// Per-load forwarding facade: exposes the record's plugin directory to the
/// plugin via HostServicesV1::pluginDirectory().
class PluginServicesFacade : public HostServicesV1
{
public:
    PluginServicesFacade( HostServicesV1 &base, std::string pluginDirectory,
                          std::shared_ptr<HostServicesV1> baseOwner = {} )
        : mBase( base )
        , mPluginDirectory( std::move( pluginDirectory ) )
        , mBaseOwner( std::move( baseOwner ) )
    {
    }
    std::string tempDirectory() const override { return mBase.tempDirectory(); }
    std::string workspaceRoot() const override { return mBase.workspaceRoot(); }
    std::string dataDirectory() const override { return mBase.dataDirectory(); }
    void log( const char *level, const std::string &message ) override
    {
        mBase.log( level, message );
    }
    std::string pluginDirectory() const override { return mPluginDirectory; }

private:
    HostServicesV1 &mBase;
    std::string mPluginDirectory;
    // Optional owner for callers that hold services collectively. The facade
    // itself may be retained by plugin code for the whole loaded lifetime.
    std::shared_ptr<HostServicesV1> mBaseOwner;
};

} // namespace

void *PluginLoader::resolveLibrarySymbol( void *libraryHandle, const char *name )
{
    if ( !libraryHandle || !name )
        return nullptr;
    return findSymbol( libraryHandle, name );
}

PluginLoader::~PluginLoader()
{
    if ( mLoaded.instance && mInstanceValid )
    {
        // Best effort: never throw from the destructor.
        try
        {
            mLoaded.instance->shutdown();
        }
        catch ( ... )
        {
        }
        mInstanceValid = false;
        mLoaded.shutdownCalled = true;
    }
    // unload() and take() clear mLoaded before they return, so an instance
    // those paths already released is null here and is not deleted again.
    // Delete while the library is still mapped — same order as unload().
    PluginV1 *instance = mLoaded.instance;
    mLoaded.instance = nullptr;
    delete instance;
    if ( mLoaded.libraryHandle )
    {
        closeLibrary( mLoaded.libraryHandle );
        mLoaded.libraryHandle = nullptr;
    }
}

bool PluginLoader::probeEntrypoint( const std::string &libraryPath, std::string &error )
{
    void *handle = openLibraryLazy( libraryPath, error );
    if ( !handle )
        return false;
    void *symbol = findSymbol( handle, kPluginEntryPointV1 );
    const bool closed = closeLibrary( handle );
    if ( !symbol )
    {
        error = "entrypoint symbol '" + std::string( kPluginEntryPointV1 ) + "' not found";
        return false;
    }
    if ( !closed )
    {
        error = "library probe could not close the mapped library cleanly";
        return false;
    }
    return true;
}

bool PluginLoader::load( const PluginRecord &record, HostServicesV1 &services,
                         PluginContributionSink &sink, PluginDiagnosticLog &log )
{
    // The facade adds HostServicesV1::pluginDirectory() for this record.
    // Ownership is published into LoadedPlugin on success: plugin code is
    // ABI-entitled to retain the HostServicesV1& passed to initialize(), so
    // a stack-local facade would dangle as soon as load() returned.
    auto servicesFacade = std::make_shared<PluginServicesFacade>( services, record.directory );
    mLoadedSink = &sink;
    if ( !loadImpl( record, *servicesFacade, sink, log ) )
        return false;
    mLoaded.hostServices = std::move( servicesFacade );
    return true;
}

bool PluginLoader::load( const PluginRecord &record, std::shared_ptr<HostServicesV1> services,
                         PluginContributionSink &sink, PluginDiagnosticLog &log )
{
    if ( !services )
    {
        log.add( makeError( PluginDiagnosticCode::InitializationFailed, record.id(),
                            "host services are not available" ) );
        return false;
    }
    HostServicesV1 &baseServices = *services;
    auto servicesFacade =
        std::make_shared<PluginServicesFacade>( baseServices, record.directory, std::move( services ) );
    mLoadedSink = &sink;
    if ( !loadImpl( record, *servicesFacade, sink, log ) )
        return false;
    mLoaded.hostServices = std::move( servicesFacade );
    return true;
}

bool PluginLoader::loadImpl( const PluginRecord &record, HostServicesV1 &services,
                             PluginContributionSink &sink, PluginDiagnosticLog &log )
{
    if ( mLoaded.instance )
    {
        log.add( makeError( PluginDiagnosticCode::LibraryLoadFailed, record.id(),
                            "loader instance reused without unload" ) );
        return false;
    }
    if ( record.manifest.entrypointKind != PluginEntrypointKind::Native
         || record.manifest.entrypoint.empty() )
    {
        log.add( makeError( PluginDiagnosticCode::EntrypointMissing, record.id(),
                            "plugin has no native entrypoint" ) );
        return false;
    }

    // Load-time containment re-check (#756): validation and load read the
    // filesystem at different times, so the entrypoint is re-canonicalized
    // and re-confined immediately before the library is mapped. Fail closed.
    std::string libraryPath;
    {
        const PathPolicyRejection rejection = PathPolicy::checkPayloadInsideRoot(
            record.directory, record.manifest.entrypoint, libraryPath );
        if ( rejection != PathPolicyRejection::Accepted )
        {
            log.add( makeError( PluginDiagnosticCode::EntrypointOutsideRoot, record.id(),
                                "entrypoint '" + record.manifest.entrypoint
                                    + "' rejected at load time: "
                                    + pathPolicyRejectionName( rejection ),
                                "entrypoint", record.directory + "/" + record.manifest.entrypoint ) );
            return false;
        }
    }
    std::string loadError;
    void *handle = openLibrary( libraryPath, loadError );
    if ( !handle )
    {
        log.add( makeError( PluginDiagnosticCode::LibraryLoadFailed, record.id(), loadError,
                            "entrypoint", libraryPath ) );
        return false;
    }

    using CreateFn = PluginV1 *( * )();
    void *symbol = findSymbol( handle, kPluginEntryPointV1 );
    if ( !symbol )
    {
        log.add( makeError( PluginDiagnosticCode::SymbolMissing, record.id(),
                            "entrypoint symbol '" + std::string( kPluginEntryPointV1 )
                                + "' not found",
                            kPluginEntryPointV1, libraryPath ) );
        closeLibrary( handle );
        return false;
    }

    PluginV1 *instance = nullptr;
    std::string entrypointError;
    try
    {
        instance = reinterpret_cast<CreateFn>( symbol )();
    }
    catch ( const std::exception &exception )
    {
        entrypointError = std::string( "entrypoint threw: " ) + exception.what();
    }
    catch ( ... )
    {
        entrypointError = "entrypoint threw an unknown exception";
    }
    if ( !instance )
    {
        log.add( makeError( PluginDiagnosticCode::LibraryLoadFailed, record.id(),
                            entrypointError.empty() ? "entrypoint returned nullptr" : entrypointError ) );
        // Unmap only after leaving the handler: destruction of the exception
        // may still invoke code or use unwind metadata from this library.
        closeLibrary( handle );
        return false;
    }

    std::string reportedId;
    bool pluginIdThrew = false;
    try
    {
        reportedId = instance->pluginId();
    }
    catch ( const std::exception &exception )
    {
        pluginIdThrew = true;
        log.add( makeError( PluginDiagnosticCode::InitializationFailed, record.id(),
                            std::string( "pluginId() threw: " ) + exception.what() ) );
    }
    catch ( ... )
    {
        pluginIdThrew = true;
        log.add( makeError( PluginDiagnosticCode::InitializationFailed, record.id(),
                            "pluginId() threw an unknown exception" ) );
    }
    if ( pluginIdThrew )
    {
        delete instance;
        closeLibrary( handle );
        return false;
    }
    if ( reportedId != record.manifest.id )
    {
        log.add( makeError( PluginDiagnosticCode::InitializationFailed, record.id(),
                            "plugin reports id '" + reportedId
                                + "' but the manifest declares '" + record.manifest.id + "'" ) );
        delete instance;
        closeLibrary( handle );
        return false;
    }

    mLoaded.pluginId = record.manifest.id;
    mLoaded.instance = instance;
    mLoaded.libraryHandle = handle;
    mLoaded.initialized = false;
    mLoaded.shutdownCalled = false;
    mInstanceValid = false;

    try
    {
        if ( !instance->initialize( services ) )
        {
            log.add( makeError( PluginDiagnosticCode::InitializationFailed, record.id(),
                                "plugin initialize() returned false" ) );
            delete instance;
            mLoaded = LoadedPlugin{};
            closeLibrary( handle );
            return false;
        }
        mLoaded.initialized = true;
        mInstanceValid = true;

        SinkAdapter adapter( record.manifest, record.manifest.id, sink, log );
        instance->registerContributions( adapter );

        // Optional UI contribution entry point (exprs/plugin_ui.h).
        // Failure here is a warning, not a load failure.
        // NOTE: route through the findSymbol platform seam — a raw ::dlsym
        // here broke MSVC builds (master regression found by Workbench 5.0).
        if ( void *uiSymbol = findSymbol( handle, kUiContributionEntryPointV1 ) )
        {
            using CreateUiFn = void *( * )();
            try
            {
                mLoaded.uiContribution = reinterpret_cast<CreateUiFn>( uiSymbol )();
            }
            catch ( ... )
            {
                mLoaded.uiContribution = nullptr;
            }
            if ( !mLoaded.uiContribution )
            {
                PluginDiagnostic warning;
                warning.code = PluginDiagnosticCode::RegistrationFailed;
                warning.severity = PluginDiagnosticSeverity::Warning;
                warning.pluginId = record.id();
                warning.message = "UI contribution entrypoint returned nullptr";
                log.add( warning );
            }
        }
        return true;
    }
    catch ( const std::exception &exception )
    {
        log.add( makeError( PluginDiagnosticCode::InitializationFailed, record.id(),
                            std::string( "plugin threw during initialize/register: " )
                                + exception.what() ) );
    }
    catch ( ... )
    {
        log.add( makeError( PluginDiagnosticCode::InitializationFailed, record.id(),
                            "plugin threw an unknown exception during initialize/register" ) );
    }
    try
    {
        instance->shutdown();
    }
    catch ( ... )
    {
    }
    delete instance;
    mLoaded = LoadedPlugin{};
    closeLibrary( handle );
    return false;
}

bool PluginLoader::unload( LoadedPlugin &plugin, PluginDiagnosticLog &log )
{
    if ( !plugin.instance && !plugin.libraryHandle )
        return true;
    // Safety net (the registry does this itself before calling unload):
    // revoke contributions registered through the sink used at load time.
    if ( mLoadedSink )
    {
        mLoadedSink->revokePlugin( plugin.pluginId );
        mLoadedSink = nullptr;
    }
    if ( plugin.instance && plugin.initialized && !plugin.shutdownCalled )
    {
        try
        {
            plugin.instance->shutdown();
        }
        catch ( const std::exception &exception )
        {
            log.add( makeError( PluginDiagnosticCode::InitializationFailed, plugin.pluginId,
                                std::string( "shutdown() threw: " ) + exception.what() ) );
        }
        plugin.shutdownCalled = true;
        mInstanceValid = false;
    }
    // The instance was allocated by the plugin (EXPRS_createPluginV1); delete
    // it while the library is still mapped, before dlclose.
    delete plugin.instance;
    plugin.instance = nullptr;
    const bool closed = !plugin.libraryHandle || closeLibrary( plugin.libraryHandle );
    if ( !closed )
    {
        log.add( makeError( PluginDiagnosticCode::LibraryLoadFailed, plugin.pluginId,
                            "dlclose failed" ) );
    }
    plugin = LoadedPlugin{};
    mLoaded = LoadedPlugin{};
    return closed;
}

LoadedPlugin PluginLoader::take()
{
    LoadedPlugin out = mLoaded;
    mLoaded = LoadedPlugin{};
    mInstanceValid = false;
    return out;
}

void PluginLoader::markShutdownCalled( LoadedPlugin &plugin )
{
    plugin.shutdownCalled = true;
    if ( mLoaded.instance == plugin.instance )
        mInstanceValid = false;
}

std::unique_ptr<HostServicesV1> PluginLoader::createDefaultHostServices(
    std::string tempDirectory, std::string workspaceRoot, std::string dataDirectory,
    std::function<void( const char *, const std::string & )> logSink )
{
    return std::make_unique<DefaultHostServices>( std::move( tempDirectory ),
                                                  std::move( workspaceRoot ),
                                                  std::move( dataDirectory ), std::move( logSink ) );
}

} // namespace exprs
