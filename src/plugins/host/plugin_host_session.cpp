/***************************************************************************
 * src/plugins/host/plugin_host_session.cpp
 ***************************************************************************/
#include "plugin_host_session.h"

#include "plugin_host_protocol.h"

#include "exprs/ipc_stream.h"
#include "exprs/version.h"
#include "platform/portable.h"

#include <condition_variable>
#include <cstdlib>
#include "platform/portable.h"

#include <cstring>
#include <map>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <signal.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

using namespace exprs;
using namespace sicnu::plugins;
using namespace sicnu::plugins::hostprotocol;

namespace {

constexpr int kKillGraceMs = 3000;

#ifdef _WIN32
std::string handleToString( void *handle )
{
    char buffer[ 32 ];
    std::snprintf( buffer, sizeof( buffer ), "%llx",
                   static_cast<unsigned long long>( reinterpret_cast<uintptr_t>( handle ) ) );
    return buffer;
}
#else
std::string fdToString( int fd )
{
    return std::to_string( fd );
}
#endif

} // namespace

// -- ConcurrencyGate ---------------------------------------------------------

bool ConcurrencyGate::acquire( int timeoutMs )
{
    std::unique_lock<std::mutex> lock( mMutex );
    const unsigned long long ticket = mNextTicket++;
    mWaiters.push_back( ticket );
    const auto deadline = std::chrono::steady_clock::now()
                          + std::chrono::milliseconds( timeoutMs > 0 ? timeoutMs : 0 );
    for ( ;; )
    {
        // FIFO: only the front waiter may take a freed slot.
        if ( mWaiters.front() == ticket && mActive < mSlots )
        {
            mWaiters.pop_front();
            ++mActive;
            if ( mActive > mPeakActive )
                mPeakActive = mActive;
            return true;
        }
        if ( std::chrono::steady_clock::now() >= deadline )
        {
            // #1186: non-front waiters used to ignore the deadline (unbounded
            // mCv.wait). Always honour it — erase this ticket wherever it sits.
            for ( auto it = mWaiters.begin(); it != mWaiters.end(); ++it )
            {
                if ( *it == ticket )
                {
                    mWaiters.erase( it );
                    break;
                }
            }
            mCv.notify_all();
            return false;
        }
        // Someone ahead of us is waiting, or no free slot yet — wait with the
        // same deadline either way (#1186).
        mCv.wait_until( lock, deadline );
    }
}

void ConcurrencyGate::release()
{
    std::lock_guard<std::mutex> lock( mMutex );
    --mActive;
    mCv.notify_all();
}

int ConcurrencyGate::waiting() const
{
    std::lock_guard<std::mutex> lock( mMutex );
    return static_cast<int>( mWaiters.size() );
}

int ConcurrencyGate::peakActive() const
{
    std::lock_guard<std::mutex> lock( mMutex );
    return mPeakActive;
}

PluginHostProcessSession::~PluginHostProcessSession()
{
    killProcess( "session destroyed" );
}

std::shared_ptr<PluginHostProcessSession> PluginHostProcessSession::spawn(
    const SpawnOptions &options, PluginDiagnosticLog &diagnostics )
{
    if ( options.workerPath.empty() || options.pluginId.empty() )
    {
        diagnostics.add( PluginDiagnosticCode::HostProcessUnavailable,
                         PluginDiagnosticSeverity::Error,
                         "host-process runtime is not configured (no worker binary)", options.pluginId );
        return {};
    }
#ifdef _WIN32
    // #2783: the ANSI attribute pre-check read the UTF-8 worker path through
    // the process ACP, so any non-ASCII install/spawn path failed the
    // pre-check with INVALID_FILE_ATTRIBUTES even though CreateProcessW
    // (which correctly widens) would have launched it. Decode through the
    // same UTF-8 boundary helper the spawn contract uses.
    const DWORD attributes = ::GetFileAttributesW(
        portable::widePathFromUtf8( options.workerPath ).c_str() );
    if ( attributes == INVALID_FILE_ATTRIBUTES )
    {
        diagnostics.add( PluginDiagnosticCode::HostProcessUnavailable,
                         PluginDiagnosticSeverity::Error,
                         "worker binary not found: " + options.workerPath, options.pluginId );
        return {};
    }
#else
    // Hardening 15/20: same pre-check as the Windows branch. Without it a
    // missing/unreachable worker only surfaced after the FULL handshake
    // timeout as a misleading IpcProtocolError — and a broken install path
    // burned the whole respawn budget on guaranteed-to-fail spawns.
    if ( ::access( options.workerPath.c_str(), X_OK ) != 0 )
    {
        diagnostics.add( PluginDiagnosticCode::HostProcessUnavailable,
                         PluginDiagnosticSeverity::Error,
                         "worker binary not found or not executable: " + options.workerPath,
                         options.pluginId );
        return {};
    }
#endif

    auto session = std::shared_ptr<PluginHostProcessSession>( new PluginHostProcessSession() );
    session->mOptions = options;
    session->mGate.setWidth( options.quota.maxRequestConcurrency );
    if ( !session->spawnWorkerProcess( diagnostics ) )
        return {};
    if ( !session->awaitHandshake( diagnostics ) )
    {
        session->killProcess( "handshake failed" );
        return {};
    }
    return session;
}

bool PluginHostProcessSession::spawnWorkerProcess( PluginDiagnosticLog &diagnostics )
{
    // ---- protocol pipes: host->worker (worker reads), worker->host (worker
    // writes). Only the CHILD ends are inheritable; the handshake validates
    // the whole chain before any plugin code runs in the worker.
#ifdef _WIN32
    SECURITY_ATTRIBUTES inherit;
    inherit.nLength = sizeof( inherit );
    inherit.bInheritHandle = TRUE;
    inherit.lpSecurityDescriptor = nullptr;
    HANDLE hostToWorkerRead = nullptr;
    HANDLE hostToWorkerWrite = nullptr;
    HANDLE workerToHostRead = nullptr;
    HANDLE workerToHostWrite = nullptr;
    if ( !::CreatePipe( &hostToWorkerRead, &hostToWorkerWrite, &inherit, 0 )
         || !::CreatePipe( &workerToHostRead, &workerToHostWrite, &inherit, 0 ) )
    {
        // Partial failure: close whatever exists (respawn retries land here).
        const DWORD pipeError = ::GetLastError();
        for ( HANDLE handle : { hostToWorkerRead, hostToWorkerWrite, workerToHostRead,
                                workerToHostWrite } )
            if ( handle )
                ::CloseHandle( handle );
        diagnostics.add( PluginDiagnosticCode::HostProcessUnavailable,
                         PluginDiagnosticSeverity::Error,
                         "CreatePipe failed: " + std::to_string( pipeError ),
                         mOptions.pluginId );
        return false;
    }
    if ( !::SetHandleInformation( hostToWorkerWrite, HANDLE_FLAG_INHERIT, 0 )
         || !::SetHandleInformation( workerToHostRead, HANDLE_FLAG_INHERIT, 0 ) )
    {
        // A failed strip leaves the HOST-side pipe end inheritable: the
        // child would hold it open forever and the channel's EOF detection
        // (worker-death signal) never fires. Refuse the spawn typed instead
        // of silently running a worker whose death is undetectable.
        const DWORD stripError = ::GetLastError();
        for ( HANDLE handle : { hostToWorkerRead, hostToWorkerWrite, workerToHostRead,
                                workerToHostWrite } )
            if ( handle )
                ::CloseHandle( handle );
        diagnostics.add( PluginDiagnosticCode::HostProcessUnavailable,
                         PluginDiagnosticSeverity::Error,
                         "SetHandleInformation failed: " + std::to_string( stripError ),
                         mOptions.pluginId );
        return false;
    }

    mJobHandle = ::CreateJobObjectW( nullptr, nullptr );
    if ( mJobHandle )
    {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits;
        ZeroMemory( &limits, sizeof( limits ) );
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if ( mOptions.quota.maxChildProcesses > 0 )
        {
            limits.BasicLimitInformation.ActiveProcessLimit =
                static_cast<DWORD>( mOptions.quota.maxChildProcesses );
            limits.BasicLimitInformation.LimitFlags |= JOB_OBJECT_LIMIT_ACTIVE_PROCESS;
        }
        if ( mOptions.quota.workerMemoryBytes > 0 )
        {
            limits.ProcessMemoryLimit =
                static_cast<SIZE_T>( mOptions.quota.workerMemoryBytes );
            limits.BasicLimitInformation.LimitFlags |= JOB_OBJECT_LIMIT_PROCESS_MEMORY;
        }
        ::SetInformationJobObject( mJobHandle, JobObjectExtendedLimitInformation, &limits,
                                   sizeof( limits ) );
        if ( mOptions.quota.workerCpuRatePercent > 0 )
        {
            JOBOBJECT_CPU_RATE_CONTROL_INFORMATION cpuRate;
            ZeroMemory( &cpuRate, sizeof( cpuRate ) );
            cpuRate.CpuRate = static_cast<DWORD>( mOptions.quota.workerCpuRatePercent ) * 100;
            cpuRate.ControlFlags =
                JOB_OBJECT_CPU_RATE_CONTROL_ENABLE | JOB_OBJECT_CPU_RATE_CONTROL_HARD_CAP;
            ::SetInformationJobObject( mJobHandle, JobObjectCpuRateControlInformation, &cpuRate,
                                       sizeof( cpuRate ) );
        }
    }

    const std::string commandLine = "\"" + mOptions.workerPath + "\" " + kIpcReadSwitch
                                    + handleToString( hostToWorkerRead ) + " " + kIpcWriteSwitch
                                    + handleToString( workerToHostWrite );
    // Proper UTF-8 widening: naive char-to-wchar_t widening breaks every
    // non-ASCII install path (localized user directories are the norm).
    const int wideLen = MultiByteToWideChar( CP_UTF8, 0, commandLine.c_str(),
                                             static_cast<int>( commandLine.size() ), nullptr, 0 );
    std::wstring commandWide( wideLen > 0 ? static_cast<size_t>( wideLen ) : 0, L'\0' );
    if ( wideLen > 0 )
        MultiByteToWideChar( CP_UTF8, 0, commandLine.c_str(),
                             static_cast<int>( commandLine.size() ), commandWide.data(),
                             wideLen );

    STARTUPINFOEXW startupInfo;
    ZeroMemory( &startupInfo, sizeof( startupInfo ) );
    startupInfo.StartupInfo.cb = sizeof( startupInfo );
    HANDLE inheritList[ 2 ] = { hostToWorkerRead, workerToHostWrite };
    SIZE_T attributeSize = 0;
    ::InitializeProcThreadAttributeList( nullptr, 1, 0, &attributeSize );
    std::vector<char> attributeBuffer( attributeSize );
    startupInfo.lpAttributeList =
        reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>( attributeBuffer.data() );
    const bool attributesOk =
        ::InitializeProcThreadAttributeList( startupInfo.lpAttributeList, 1, 0, &attributeSize )
        && ::UpdateProcThreadAttribute( startupInfo.lpAttributeList, 0,
                                        PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inheritList,
                                        sizeof( inheritList ), nullptr, nullptr );

    // #2838: the worker executes third-party plugin code — a nullptr
    // environment block hands it every credential in the host environment.
    // Pass the same whitelist baseline ExternalProcess uses (PATH,
    // USERPROFILE, TEMP, LANG, SystemRoot — the last is mandatory for the
    // loader itself) as an explicit sorted Unicode block.
    std::map<std::wstring, std::wstring> baselineEnv;
    for ( const wchar_t *name : { L"PATH", L"USERPROFILE", L"TEMP", L"LANG", L"SystemRoot" } )
    {
        const DWORD len = ::GetEnvironmentVariableW( name, nullptr, 0 );
        if ( len == 0 )
            continue;
        std::wstring value( len, L'\0' );
        ::GetEnvironmentVariableW( name, value.data(), len );
        value.resize( len > 0 ? len - 1 : 0 ); // terminating NUL is counted in len
        baselineEnv[std::wstring( name )] = value;
    }
    std::wstring envBlock;
    for ( const auto &entry : baselineEnv )
    {
        envBlock.append( entry.first );
        envBlock.push_back( L'=' );
        envBlock.append( entry.second );
        envBlock.push_back( L'\0' );
    }
    envBlock.push_back( L'\0' );

    PROCESS_INFORMATION processInfo;
    ZeroMemory( &processInfo, sizeof( processInfo ) );
    const BOOL created =
        attributesOk
            ? ::CreateProcessW( nullptr, commandWide.data(), nullptr, nullptr, TRUE,
                                CREATE_SUSPENDED | CREATE_NO_WINDOW
                                    | EXTENDED_STARTUPINFO_PRESENT | CREATE_UNICODE_ENVIRONMENT,
                                nullptr, envBlock.data(), &startupInfo.StartupInfo, &processInfo )
            : FALSE;
    if ( attributesOk )
        ::DeleteProcThreadAttributeList( startupInfo.lpAttributeList );
    auto closeSpawnHandles = [ & ]() {
        ::CloseHandle( hostToWorkerRead );
        ::CloseHandle( hostToWorkerWrite );
        ::CloseHandle( workerToHostRead );
        ::CloseHandle( workerToHostWrite );
        if ( mJobHandle )
        {
            ::CloseHandle( mJobHandle );
            mJobHandle = nullptr;
        }
    };
    if ( !created )
    {
        const DWORD error = ::GetLastError();
        diagnostics.add( PluginDiagnosticCode::HostProcessUnavailable,
                         PluginDiagnosticSeverity::Error,
                         attributesOk ? "spawning exprs_plugin_host_worker failed with error "
                                          + std::to_string( error )
                                      : "worker process attribute list initialization failed",
                         mOptions.pluginId );
        closeSpawnHandles();
        return false;
    }
    if ( mJobHandle )
    {
        // Nested-job CI (and any other assignment failure): the child is
        // still CREATE_SUSPENDED. Do not ResumeThread into an uncontained
        // process — terminate it and fail typed (issue #932).
        if ( !::AssignProcessToJobObject( mJobHandle, processInfo.hProcess ) )
        {
            const DWORD error = ::GetLastError();
            ::TerminateProcess( processInfo.hProcess, 9 );
            ::WaitForSingleObject( processInfo.hProcess, 5000 );
            ::CloseHandle( processInfo.hThread );
            ::CloseHandle( processInfo.hProcess );
            diagnostics.add( PluginDiagnosticCode::HostProcessUnavailable,
                             PluginDiagnosticSeverity::Error,
                             "AssignProcessToJobObject failed: " + std::to_string( error ),
                             mOptions.pluginId );
            closeSpawnHandles();
            return false;
        }
    }
    ::ResumeThread( processInfo.hThread );
    ::CloseHandle( processInfo.hThread );
    mProcessHandle = processInfo.hProcess;
    // Write-once pid snapshot: workerPid()/probes never dereference the
    // mutable handle (close-election discipline, #1644 / R20-03 D5).
    mLastKnownPid = static_cast<long long>( ::GetProcessId( processInfo.hProcess ) );
    mProcessAlive = true;

    // The launcher's copies of the CHILD-side pipe ends MUST be closed now:
    // as long as we hold them, the pipes never break when the worker dies
    // and crash detection (EOF) never fires — the exact external-process
    // bug class external_process.cpp already closes correctly.
    ::CloseHandle( hostToWorkerRead );
    ::CloseHandle( workerToHostWrite );

    // Protocol channel over the launcher-side ends; capture the handshake.
    mChannel = std::make_unique<IpcChannel>(
        makeIpcHandleStream( workerToHostRead, hostToWorkerWrite ) );
    mChannel->setEventSink( [this]( const Ipc::Envelope &event ) {
        if ( event.method != kWorkerHello )
            return;
        std::lock_guard<std::mutex> lock( mHelloMutex );
        mHello = event.params;
        mHelloReceived = true;
        mHelloCv.notify_all();
    } );
    return true;
#else
    int hostToWorker[ 2 ] = { -1, -1 };
    int workerToHost[ 2 ] = { -1, -1 };
#if defined( __linux__ )
    // O_CLOEXEC is applied ATOMICALLY with pipe creation: a concurrent
    // spawn's fork() can never capture these ends in the window between
    // creation and the CLOEXEC mark (a child that inherited OTHER sessions'
    // ends could write frames into their streams and defeat their EOF crash
    // detection). pipe2 needs no feature-gate under g++/glibc (and musl).
    if ( ::pipe2( hostToWorker, O_CLOEXEC ) != 0 || ::pipe2( workerToHost, O_CLOEXEC ) != 0 )
#else
    if ( ::pipe( hostToWorker ) != 0 || ::pipe( workerToHost ) != 0 )
#endif
    {
        for ( int fd : { hostToWorker[ 0 ], hostToWorker[ 1 ], workerToHost[ 0 ],
                         workerToHost[ 1 ] } )
            if ( fd != -1 )
                ::close( fd );
        diagnostics.add( PluginDiagnosticCode::HostProcessUnavailable,
                         PluginDiagnosticSeverity::Error, "pipe() failed",
                         mOptions.pluginId );
        return false;
    }
#if !defined( __linux__ )
    // No pipe2 on this platform: mark all four ends BEFORE fork instead of
    // after. The dup2 into the child clears CLOEXEC on fds 3/4 (dup2
    // semantics, plus the explicit F_SETFD 0 below), so only the parent
    // ends keep the mark — which is exactly the intent.
    ::fcntl( hostToWorker[ 0 ], F_SETFD, FD_CLOEXEC );
    ::fcntl( hostToWorker[ 1 ], F_SETFD, FD_CLOEXEC );
    ::fcntl( workerToHost[ 0 ], F_SETFD, FD_CLOEXEC );
    ::fcntl( workerToHost[ 1 ], F_SETFD, FD_CLOEXEC );
#endif

    // Everything the child touches is computed BEFORE fork: the child
    // between fork and exec must stay allocation-free (a multithreaded
    // parent's heap cannot be safely touched there).
    long long memoryLimit = mOptions.quota.workerMemoryBytes;
    const std::string fdRead = std::string( kIpcReadSwitch ) + fdToString( 3 );
    const std::string fdWrite = std::string( kIpcWriteSwitch ) + fdToString( 4 );
    const std::string workerPath = mOptions.workerPath;
    std::vector<char> execPath( workerPath.begin(), workerPath.end() );
    execPath.push_back( '\0' );
    std::vector<char> execRead( fdRead.begin(), fdRead.end() );
    execRead.push_back( '\0' );
    std::vector<char> execWrite( fdWrite.begin(), fdWrite.end() );
    execWrite.push_back( '\0' );

    // #2838: the worker executes third-party plugin code — handing it the
    // full host environment leaks every API key/token the host carries.
    // Build the same whitelist baseline ExternalProcess uses (PATH/HOME/
    // TMPDIR/LANG), computed BEFORE fork because the child must stay
    // allocation-free between fork and exec. Pointer tables are filled only
    // after the backing strings are final (reallocation would dangle them).
    std::vector<std::string> envStrings;
    for ( const char *name : { "PATH", "HOME", "TMPDIR", "LANG" } )
    {
        if ( const char *value = std::getenv( name ) )
            envStrings.push_back( std::string( name ) + "=" + value );
    }
    std::vector<char *> childEnvp;
    childEnvp.reserve( envStrings.size() + 1 );
    for ( std::string &entry : envStrings )
        childEnvp.push_back( entry.data() );
    childEnvp.push_back( nullptr );
    char *const childArgv[] = { execPath.data(), execRead.data(), execWrite.data(), nullptr };

    // Parent-side memory-ceiling sanity: a request above the hard limit
    // would silently apply no bound in the child.
    if ( memoryLimit > 0 )
    {
        struct ::rlimit addressSpace;
        if ( ::getrlimit( RLIMIT_AS, &addressSpace ) == 0
             && addressSpace.rlim_max != RLIM_INFINITY
             && static_cast<unsigned long long>( memoryLimit )
                    > static_cast<unsigned long long>( addressSpace.rlim_max ) )
        {
            diagnostics.add( PluginDiagnosticCode::ManifestInvalidField,
                             PluginDiagnosticSeverity::Warning,
                             "quota workerMemoryBytes exceeds the RLIMIT_AS hard limit ("
                                 + std::to_string( addressSpace.rlim_max )
                                 + "); no memory bound will apply",
                             mOptions.pluginId );
        }
    }

    const pid_t pid = ::fork();
    if ( pid < 0 )
    {
        for ( int fd : { hostToWorker[ 0 ], hostToWorker[ 1 ], workerToHost[ 0 ],
                         workerToHost[ 1 ] } )
            if ( fd != -1 )
                ::close( fd );
        diagnostics.add( PluginDiagnosticCode::HostProcessUnavailable,
                         PluginDiagnosticSeverity::Error, "fork() failed",
                         mOptions.pluginId );
        return false;
    }
    if ( pid == 0 )
    {
        // Process group of our own: the launcher's kill ladder can take
        // down worker-spawned grandchildren with one kill(-pid). Must run
        // before anything that could fail and leak the group.
        ::setpgid( 0, 0 );
        ::dup2( hostToWorker[ 0 ], 3 );
        ::dup2( workerToHost[ 1 ], 4 );
        ::fcntl( 3, F_SETFD, 0 );
        ::fcntl( 4, F_SETFD, 0 );
        for ( int fd : { hostToWorker[ 0 ], hostToWorker[ 1 ], workerToHost[ 0 ],
                         workerToHost[ 1 ] } )
            if ( fd > 4 )
                ::close( fd );
        if ( memoryLimit > 0 )
        {
            // Coarse best-effort bound (address space, not RSS); enforced
            // by the kernel before exec. Documented in capabilities.md.
            struct ::rlimit addressSpace;
            addressSpace.rlim_cur = static_cast<rlim_t>( memoryLimit );
            addressSpace.rlim_max = static_cast<rlim_t>( memoryLimit );
            ::setrlimit( RLIMIT_AS, &addressSpace );
        }
        ::execve( execPath.data(), const_cast<char *const *>( childArgv ), childEnvp.data() );
        ::_exit( 127 );
    }
    // Host-side ends never leak into later spawns: their FD_CLOEXEC mark
    // was applied atomically-with-creation (Linux pipe2) or before fork
    // (other POSIX) — see spawnWorkerProcess above. A child that inherited
    // OTHER sessions' pipe ends could write frames into their streams and
    // would defeat their EOF crash detection.
    ::close( hostToWorker[ 0 ] );
    ::close( workerToHost[ 1 ] );
    mProcessHandle = reinterpret_cast<void *>( static_cast<intptr_t>( pid ) );
    mProcessGroupId = static_cast<long long>( pid );
    mLastKnownGroup = mProcessGroupId;
    // Write-once pid snapshot: killProcess losers and the EOF probe read
    // this, never the mutable handle member (close-election race, #1644).
    mLastKnownPid = static_cast<long long>( pid );
    mProcessAlive = true;
    mChannel = std::make_unique<IpcChannel>(
        makeIpcHandleStream( reinterpret_cast<void *>( workerToHost[ 0 ] ),
                             reinterpret_cast<void *>( hostToWorker[ 1 ] ) ) );
    mChannel->setEventSink( [this]( const Ipc::Envelope &event ) {
        if ( event.method != kWorkerHello )
            return;
        std::lock_guard<std::mutex> lock( mHelloMutex );
        mHello = event.params;
        mHelloReceived = true;
        mHelloCv.notify_all();
    } );
    return true;
#endif
}

bool PluginHostProcessSession::awaitHandshake( PluginDiagnosticLog &diagnostics )
{
    std::unique_lock<std::mutex> lock( mHelloMutex );
    const bool received = mHelloCv.wait_for( lock, std::chrono::milliseconds( mOptions.handshakeTimeoutMs ),
                                             [this] { return mHelloReceived || !mProcessAlive; } );
    if ( !received || !mHelloReceived )
    {
        diagnostics.add( PluginDiagnosticCode::IpcProtocolError,
                         PluginDiagnosticSeverity::Error,
                         "worker did not send worker.hello within "
                             + std::to_string( mOptions.handshakeTimeoutMs ) + " ms",
                         mOptions.pluginId );
        return false;
    }
    // Worker-controlled hello: every field is type-checked BEFORE use — a
    // buggy or hostile worker must fail the handshake with a typed
    // diagnostic, never throw a jsoncpp exception out of spawn(). The const
    // alias forces const operator[] (no accidental insertion).
    const Json::Value &hello = mHello;
    if ( !hello.isObject() )
    {
        diagnostics.add( PluginDiagnosticCode::IpcProtocolError,
                         PluginDiagnosticSeverity::Error,
                         "worker.hello payload is not an object", mOptions.pluginId );
        return false;
    }
    const Json::Value &peerMajorValue = hello[ "protocolMajor" ];
    const Json::Value &peerMinorValue = hello[ "protocolMinor" ];
    if ( !peerMajorValue.isInt() || !peerMinorValue.isInt() )
    {
        diagnostics.add( PluginDiagnosticCode::IpcProtocolError,
                         PluginDiagnosticSeverity::Error,
                         "worker.hello protocol version fields are missing or not integers",
                         mOptions.pluginId );
        return false;
    }
    std::string reason;
    const int peerMajor = peerMajorValue.asInt();
    const int peerMinor = peerMinorValue.asInt();
    if ( !Ipc::isProtocolCompatible( hostProtocolVersionMajor(), hostProtocolVersionMinor(),
                                     peerMajor, peerMinor, reason ) )
    {
        diagnostics.add( PluginDiagnosticCode::IpcProtocolVersionMismatch,
                         PluginDiagnosticSeverity::Error,
                         "worker protocol " + std::to_string( peerMajor ) + "."
                             + std::to_string( peerMinor ) + " incompatible: " + reason,
                         mOptions.pluginId );
        return false;
    }
    // The plugin API/ABI axes must ALSO agree: the worker maps the binary
    // with the same V1 ABI gates the in-process loader enforces.
    const Json::Value &apiValue = hello[ "apiVersion" ];
    const Json::Value &abiValue = hello[ "abiVersion" ];
    if ( !apiValue.isString() || !abiValue.isInt() )
    {
        diagnostics.add( PluginDiagnosticCode::IpcProtocolError,
                         PluginDiagnosticSeverity::Error,
                         "worker.hello api/abi version fields are missing or have the wrong "
                         "type",
                         mOptions.pluginId );
        return false;
    }
    const std::string workerApi = apiValue.asString();
    const int workerAbi = abiValue.asInt();
    if ( workerApi != EXP_RS_PLUGIN_API_VERSION || workerAbi != pluginAbiVersion() )
    {
        diagnostics.add( PluginDiagnosticCode::AbiVersionMismatch,
                         PluginDiagnosticSeverity::Error,
                         "worker SDK (api " + workerApi + ", abi "
                             + std::to_string( workerAbi ) + ") does not match the host SDK (api "
                             + std::string( EXP_RS_PLUGIN_API_VERSION ) + ", abi "
                             + std::to_string( pluginAbiVersion() ) + ")",
                         mOptions.pluginId );
        return false;
    }
    // Protocol 1.1: informational worker dispatch width (a v1.0 worker
    // omits the field → 1, i.e. serialized dispatch; the host gate still
    // protects the host, the worker just serves slower). Omission stays
    // legal (additive field); only a PRESENT-but-wrong-type value refuses.
    const Json::Value &concurrencyValue = hello[ "maxConcurrentRequests" ];
    if ( !concurrencyValue.isNull() && !concurrencyValue.isIntegral() )
    {
        diagnostics.add( PluginDiagnosticCode::IpcProtocolError,
                         PluginDiagnosticSeverity::Error,
                         "worker.hello maxConcurrentRequests is not an integer",
                         mOptions.pluginId );
        return false;
    }
    const int workerConcurrent = concurrencyValue.isInt() ? concurrencyValue.asInt() : 1;
    // Protocol 1.2: optional feature advertisement. A 1.1 worker omits the
    // array entirely; unknown feature names are ignored (additive axis).
    bool directionalCaps = false;
    const Json::Value &features = hello[ "features" ];
    if ( features.isArray() )
    {
        for ( const Json::Value &feature : features )
        {
            if ( feature.isString() && feature.asString() == "directionalFrameCaps" )
                directionalCaps = true;
        }
    }
    {
        std::lock_guard<std::mutex> stateLock( mStateMutex );
        mWorkerMaxConcurrent = workerConcurrent > 0 ? workerConcurrent : 1;
        mPeerDirectionalCaps = directionalCaps;
    }
    return true;
}

void PluginHostProcessSession::applyQuotaFrameCaps()
{
    bool directional = false;
    {
        std::lock_guard<std::mutex> stateLock( mStateMutex );
        directional = mPeerDirectionalCaps;
    }
    if ( !directional || !mChannel )
        return;
    const uint32_t sendCap = static_cast<uint32_t>(
        std::min<long long>( std::max<long long>( mOptions.quota.maxRequestBytes, 0 ),
                             0xFFFFFFFFll ) );
    const uint32_t recvCap = static_cast<uint32_t>(
        std::min<long long>( std::max<long long>( mOptions.quota.maxResponseBytes, 0 ),
                             0xFFFFFFFFll ) );
    if ( sendCap > 0 || recvCap > 0 )
        mChannel->setDirectionalFrameCaps( sendCap, recvCap );
}

bool PluginHostProcessSession::isAlive() const
{
    return mProcessAlive;
}

int PluginHostProcessSession::effectiveConcurrency() const
{
    std::lock_guard<std::mutex> stateLock( mStateMutex );
    return std::min( mOptions.quota.maxRequestConcurrency, mWorkerMaxConcurrent );
}

int PluginHostProcessSession::inFlight() const
{
    std::lock_guard<std::mutex> stateLock( mStateMutex );
    return mInFlight;
}

int PluginHostProcessSession::peakInFlight() const
{
    std::lock_guard<std::mutex> stateLock( mStateMutex );
    return mPeakInFlight;
}

long long PluginHostProcessSession::workerPid() const
{
    // Snapshot read (R20-03 D5): the close election may clear/close the
    // plain handle concurrently with this diagnostics poll. The spawn-time
    // pid stays valid — and honest — after the worker died, so post-mortem
    // diagnostics can still name the worker that ran instead of collapsing
    // every dead session to an anonymous 0.
    return mLastKnownPid.load();
}

std::string PluginHostProcessSession::processGroupState() const
{
#ifdef _WIN32
    return "unknown"; // job-object teardown is enforced by the kernel; the
                      // POSIX group probe has no Windows equivalent here
#else
    const long long group = mLastKnownGroup;
    if ( group <= 0 )
        return "unknown";
    // Signal 0 probe on the NEGATED group id: delivery succeeds while any
    // member lives, ESRCH proves the group is empty. EPERM cannot decide.
    if ( ::kill( static_cast<pid_t>( -group ), 0 ) == 0 )
        return "yes";
    return errno == ESRCH ? "no" : "unknown";
#endif
}

void PluginHostProcessSession::recordLastFailure( const IpcChannel::Outcome &outcome )
{
    if ( outcome.status == IpcChannel::Outcome::Status::Ok )
        return;
    Json::Value failure( Json::objectValue );
    failure["status"] = outcome.statusCode();
    failure["code"] = outcome.error.code;
    failure["message"] = outcome.error.message;
    failure["retryable"] = outcome.error.retryable;
    std::lock_guard<std::mutex> lock( mFailureMutex );
    mLastFailure = std::move( failure );
}

void PluginHostProcessSession::killProcess( const char *reason )
{
    (void)reason;
    // NOTE: this must do useful work even when the worker already died by
    // ITSELF (crash): the process group still holds worker-spawned
    // grandchildren, and the Windows job handle must close so kill-on-close
    // reaps them. The early-return guard of v1 orphaned exactly that.
#ifdef _WIN32
    const bool wasAlive = mProcessAlive.exchange( false );
    if ( wasAlive )
    {
        if ( mJobHandle )
            ::TerminateJobObject( mJobHandle, 9 );
        else if ( mProcessHandle )
            ::TerminateProcess( mProcessHandle, 9 );
        if ( mProcessHandle )
            ::WaitForSingleObject( mProcessHandle, 5000 );
        // ONLY the exchange winner touches the handles: a concurrent loser
        // must not close a handle this thread is waiting on (documented UB,
        // recycled-handle hazard). Kill-on-close of the job reaps survivors.
        {
            // Same mutex as the confirmProcessDeath probe: closing while a
            // zero-timeout wait is in flight on another thread is the
            // recycled-handle hazard this election otherwise cannot exclude.
            std::lock_guard<std::mutex> handleLock( mHandleMutex );
            if ( mProcessHandle )
            {
                ::CloseHandle( mProcessHandle );
                mProcessHandle = nullptr;
            }
            if ( mJobHandle )
            {
                // Closing the last job handle fires JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE:
                // every survivor in the job (worker-spawned children included) dies.
                ::CloseHandle( mJobHandle );
                mJobHandle = nullptr;
            }
        }
    }
#else
    const bool wasAlive = mProcessAlive.exchange( false );
    // Snapshot pid (never the mutable handle): a loser of the exchange can
    // be inside this function while the winner clears mProcessHandle — the
    // plain-member read was the #1644-class data race (R20-03 D5).
    const pid_t pid = static_cast<pid_t>( mLastKnownPid.load() );
    // Read the group from mLastKnownGroup, never from mProcessGroupId: the
    // exchange winner clears mProcessGroupId while a loser of the same
    // exchange is still inside this function, and that member is a plain
    // long long guarded by no mutex — reading or writing it here would be a
    // data race (UB) no matter how idempotent POSIX kill() is. mLastKnownGroup
    // is written once at spawn (startWorkerProcess) and never again, so every
    // caller can read it safely; it is the same snapshot processGroupState()
    // probes, and it equals mProcessGroupId for as long as the worker has not
    // been reaped.
    const long long group = mLastKnownGroup;
    if ( wasAlive && pid > 0 )
    {
        // Process-group kill first: worker-spawned grandchildren (fork/exec
        // inside plugin code) die WITH the worker, not as orphans. The
        // group exists because the child ran setpgid(0,0) before exec.
        if ( group > 0 )
            ::kill( static_cast<pid_t>( -group ), SIGKILL );
        ::kill( pid, SIGKILL );
        int status = 0;
        while ( ::waitpid( pid, &status, 0 ) < 0 && errno == EINTR )
        {
        }
        mProcessHandle = nullptr;
        // Only the exchange winner reaches this point, and it is the sole
        // writer of the live member: every other caller is a loser that
        // never touches it (see the snapshot above).
        mProcessGroupId = -1;
    }
    else if ( group > 0 )
    {
        // Worker died by itself (crash): reap the rest of its group. POSIX
        // kills are idempotent (ESRCH), so a concurrent loser of the
        // liveness exchange can safely run this too — and it does so off the
        // write-once snapshot, so no loser ever writes mProcessGroupId.
        ::kill( static_cast<pid_t>( -group ), SIGKILL );
    }
#endif
    if ( mChannel )
        mChannel->close();
}

bool PluginHostProcessSession::confirmProcessDeath()
{
    // Shared Channel-EOF handler (request/requestControlRaw). Probing is safe to
    // run concurrently (waitpid and WaitForSingleObject on the same handle
    // may race); the exchange afterwards elects exactly ONE closer — the
    // same discipline killProcess documents — so two concurrent requesters
    // can never double-close a recycled handle.
    bool dead = false;
#ifdef _WIN32
    {
        // The probe must share the handle mutex with the close paths: a
        // concurrent killProcess/confirmProcessDeath winner closes the plain
        // member handle, and waiting (even zero-timeout) on a handle being
        // closed is the documented recycled-handle hazard.
        std::lock_guard<std::mutex> handleLock( mHandleMutex );
        if ( mProcessHandle )
            dead = ::WaitForSingleObject( mProcessHandle, 0 ) == WAIT_OBJECT_0;
    }
#else
    // Snapshot pid for the same election-race reason as killProcess: the
    // probe may run while a concurrent closer clears the plain member.
    const pid_t pid = static_cast<pid_t>( mLastKnownPid.load() );
    if ( pid > 0 )
    {
        int status = 0;
        const pid_t probe = ::waitpid( pid, &status, WNOHANG );
        // ECHILD: the embedding process auto-reaps its children (SIGCHLD
        // ignored / SA_NOCLDWAIT — a disposition inherited across exec from
        // some CI runners). The worker is GONE even though no exit status
        // can be collected; external_process.cpp reports the same situation
        // honestly. Treating it as "alive" pinned mProcessAlive true
        // forever: isAlive() kept vouching for a dead worker, the proxy
        // never entered recovery, and the restart counter never moved
        // (restartCount=0 with the budget reported exhausted, CI on #1415).
        dead = probe == pid || ( probe < 0 && errno == ECHILD );
    }
#endif
    if ( !dead )
        return false;
    if ( !mProcessAlive.exchange( false ) )
        return true; // a concurrent closer already released everything
#ifdef _WIN32
    {
        std::lock_guard<std::mutex> handleLock( mHandleMutex );
        if ( mJobHandle )
        {
            ::CloseHandle( mJobHandle );
            mJobHandle = nullptr;
        }
        if ( mProcessHandle )
        {
            ::CloseHandle( mProcessHandle );
            mProcessHandle = nullptr;
        }
    }
#else
    mProcessHandle = nullptr;
    // mProcessGroupId deliberately survives: killProcess reaps the
    // worker's process group on the self-dead path (grandchildren).
#endif
    return true;
}

void PluginHostProcessSession::escalateTimeout( long long requestId )
{
    // The channel already sent the per-id cancel frame when its local wait
    // timed out (protocol 1.1); this escalation owns grace and force: wait
    // the grace window (a cooperative worker may still finish or exit),
    // then kill when this was the last request in flight, poison otherwise.
    (void)requestId;

    const int grace = mOptions.killGraceMs > 0 ? mOptions.killGraceMs : kKillGraceMs;
    const auto graceDeadline = std::chrono::steady_clock::now() + std::chrono::milliseconds( grace );
    while ( std::chrono::steady_clock::now() < graceDeadline && mProcessAlive )
        std::this_thread::sleep_for( std::chrono::milliseconds( 20 ) );

    bool forceKill = false;
    {
        std::lock_guard<std::mutex> stateLock( mStateMutex );
        if ( !mProcessAlive )
            return;                       // died during grace: nothing to force
        if ( mInFlight <= 1 )
        {
            forceKill = true;             // last request in flight: v1 ladder
            mPoisoned = false;
        }
        else
        {
            mPoisoned = true;             // peers in flight: kill when drained
            return;                       // kill-on-drain happens in request()
        }
    }
    if ( forceKill )
        killProcess( "request deadline ladder" );
}

IpcChannel::Outcome PluginHostProcessSession::channelClosedOutcome()
{
    // Typed, retryable refusal for a request on a dead/never-spawned
    // worker; shared by every request path so the E6005 contract stays
    // identical everywhere.
    IpcChannel::Outcome outcome;
    outcome.status = IpcChannel::Outcome::Status::ChannelClosed;
    outcome.error.code = "E6005";
    outcome.error.message = "worker process is not running";
    outcome.error.retryable = true;
    return outcome;
}

IpcChannel::Outcome PluginHostProcessSession::request(
    const std::string &method, const Json::Value &params, int deadlineMs,
    const IpcChannel::CancelPredicate &cancelPredicate, const IpcChannel::ProgressSink &progressSink ) noexcept
{
    // Typed boundary (track 13.0 WP4): every externally visible result of a
    // request is a typed Outcome. An exception escaping the session body
    // (historically: a std::system_error "no such process" from a racing
    // channel close inside killProcess) must surface as E6005, never as an
    // untyped throw through runOperator -> future::get().
    try
    {
        return requestImpl( method, params, deadlineMs, cancelPredicate, progressSink );
    }
    catch ( const std::exception &exception )
    {
        IpcChannel::Outcome outcome = channelClosedOutcome();
        outcome.error.message =
            std::string( "session failure (E6005): " ) + exception.what();
        recordLastFailure( outcome );
        return outcome;
    }
    catch ( ... )
    {
        IpcChannel::Outcome outcome = channelClosedOutcome();
        outcome.error.message = "session failure (E6005): unknown exception";
        recordLastFailure( outcome );
        return outcome;
    }
}

IpcChannel::Outcome PluginHostProcessSession::requestImpl(
    const std::string &method, const Json::Value &params, int deadlineMs,
    const IpcChannel::CancelPredicate &cancelPredicate, const IpcChannel::ProgressSink &progressSink )
{
    // Quota authority: the ceiling applies regardless of the caller's ask.
    const int effectiveDeadline = deadlineMs > 0 ? std::min( deadlineMs, mOptions.quota.requestDeadlineMs )
                                                 : mOptions.quota.requestDeadlineMs;

    if ( !mChannel || !mProcessAlive )
        return channelClosedOutcome();

    // Drain-check first: a poisoned worker whose peers have finished must
    // die before anything else is sent (the next request then fails E6005
    // and the proxy's restart policy brings a fresh worker).
    // Always take mStateMutex for the mPoisoned / mInFlight check — the flag
    // is a plain bool written under that mutex from escalateTimeout on a peer
    // thread; a lock-free peek is a data race (issue #942 / leftover of #932).
    // killProcess waits (WaitForSingleObject / waitpid) and joins the
    // channel reader — never while holding mStateMutex.
    bool killDrainedPoison = false;
    {
        std::lock_guard<std::mutex> stateLock( mStateMutex );
        if ( mInFlight == 0 && mPoisoned )
        {
            mPoisoned = false;
            killDrainedPoison = true;
        }
    }
    if ( killDrainedPoison )
        killProcess( "poisoned worker drained" );
    if ( !mProcessAlive )
        return channelClosedOutcome();

    // Bounded FIFO gate = maxRequestConcurrency (exact enforcement of the
    // quota; overflow refuses typed instead of queueing without bound).
    const int gateBudget = effectiveDeadline;
    if ( !mGate.acquire( gateBudget ) )
    {
        IpcChannel::Outcome outcome;
        outcome.status = IpcChannel::Outcome::Status::Error;
        outcome.error.code = "E6007";
        outcome.error.message = "plugin request concurrency limit ("
                                + std::to_string( mGate.width() )
                                + ") is saturated; request refused (overload protection)";
        return outcome;
    }

    {
        std::lock_guard<std::mutex> stateLock( mStateMutex );
        ++mInFlight;
        if ( mInFlight > mPeakInFlight )
            mPeakInFlight = mInFlight;
    }

    // The gate slot and the in-flight count return on EVERY exit path —
    // an exception escaping mChannel->request / escalateTimeout / the
    // death-confirm below must never leak a concurrency slot (permanent
    // slot loss = eventual E6007 saturation for every later request).
    struct RequestSlotGuard
    {
        PluginHostProcessSession *self;
        ~RequestSlotGuard()
        {
            bool killDrained = false;
            {
                std::lock_guard<std::mutex> stateLock( self->mStateMutex );
                --self->mInFlight;
                if ( self->mInFlight == 0 && self->mPoisoned && self->mProcessAlive )
                {
                    self->mPoisoned = false;
                    killDrained = true;
                }
            }
            if ( killDrained )
                self->killProcess( "poisoned worker drained" );
            self->mGate.release();
        }
    };
    const RequestSlotGuard slotGuard{ this };

    IpcChannel::Outcome outcome;
    outcome = mChannel->request( method, params, effectiveDeadline, cancelPredicate, progressSink );
    recordLastFailure( outcome );

    if ( outcome.status == IpcChannel::Outcome::Status::Timeout )
    {
        // Per-id cancel already went out (channel); this waits the grace
        // window and then kills (sole request) or poisons (peers in flight).
        escalateTimeout( 0 );
        outcome.error.message += "; the request was cancelled and the worker was killed or poisoned";
    }
    else if ( outcome.status == IpcChannel::Outcome::Status::ChannelClosed && mProcessAlive )
    {
        // Channel EOF is death evidence ON ITS OWN: the worker holds its IPC
        // fds (3/4) for its entire lifetime, so a closed channel means the
        // process is dead, dying, or unrecoverable. The waitpid(WNOHANG)
        // probe inside confirmProcessDeath has an EOF-before-zombie window —
        // the dying task closes its fds in exit_files BEFORE it becomes
        // reapable in exit_notify, and under load that window stretches (the
        // starved task is descheduled mid-exit). Trusting the probe here
        // pinned mProcessAlive true: isAlive() kept reporting a dead worker
        // as alive, the proxy spun on the dead channel and refused with
        // "restart policy exhausted" WITHOUT ever calling respawn() —
        // restartCount stayed 0 while the budget read exhausted (CI #1415).
        // killProcess is ESRCH-safe and reaps via blocking waitpid — bounded,
        // because the task is already committed to exit or is SIGKILLed here.
        confirmProcessDeath();
        if ( mProcessAlive )
            killProcess( "channel closed: worker dead or dying" );
    }
    return outcome;
}

IpcChannel::Outcome PluginHostProcessSession::requestControlRaw(
    const std::string &method, const Json::Value &params, int deadlineMs,
    const IpcChannel::CancelPredicate &cancelPredicate, const IpcChannel::ProgressSink &progressSink ) noexcept
{
    try
    {
        return requestControlRawImpl( method, params, deadlineMs, cancelPredicate,
                                      progressSink );
    }
    catch ( const std::exception &exception )
    {
        IpcChannel::Outcome outcome = channelClosedOutcome();
        outcome.error.message =
            std::string( "session failure (E6005): " ) + exception.what();
        recordLastFailure( outcome );
        return outcome;
    }
    catch ( ... )
    {
        IpcChannel::Outcome outcome = channelClosedOutcome();
        outcome.error.message = "session failure (E6005): unknown exception";
        recordLastFailure( outcome );
        return outcome;
    }
}

IpcChannel::Outcome PluginHostProcessSession::requestControlRawImpl(
    const std::string &method, const Json::Value &params, int deadlineMs,
    const IpcChannel::CancelPredicate &cancelPredicate, const IpcChannel::ProgressSink &progressSink )
{
    if ( !mChannel || !mProcessAlive )
        return channelClosedOutcome();

    // Liveness watchdog: if the process dies mid-request the channel fails
    // the wait with ChannelClosed; a hung process is handled by the ladder.
    IpcChannel::Outcome outcome =
        mChannel->request( method, params, deadlineMs, cancelPredicate, progressSink );
    recordLastFailure( outcome );

    if ( outcome.status == IpcChannel::Outcome::Status::Timeout )
    {
        // Ladder: cancel frame, grace, forced kill. The outcome stays the
        // typed timeout the caller already received. Control requests are
        // never poisoned-away: they are lifecycle-critical, so a stalled
        // worker dies here regardless of other traffic.
        mChannel->cancelAll();
        const auto graceDeadline =
            std::chrono::steady_clock::now() + std::chrono::milliseconds( kKillGraceMs );
        while ( std::chrono::steady_clock::now() < graceDeadline && mProcessAlive )
            std::this_thread::sleep_for( std::chrono::milliseconds( 20 ) );
        if ( mProcessAlive )
        {
            killProcess( "request deadline ladder" );
        }
        outcome.error.message += "; worker did not answer the cancel frame and was killed";
    }
    else if ( outcome.status == IpcChannel::Outcome::Status::ChannelClosed && mProcessAlive )
    {
        // Channel EOF is death evidence on its own — see the identical
        // handler in requestImpl above (EOF-before-zombie window in the
        // WNOHANG probe; CI #1415).
        confirmProcessDeath();
        if ( mProcessAlive )
            killProcess( "channel closed: worker dead or dying" );
    }
    return outcome;
}

bool PluginHostProcessSession::shutdown( int timeoutMs,
                                         PluginDiagnosticLog &diagnostics ) noexcept
{
    // Same typed-boundary contract as request()/requestControlRaw(): the
    // channel request below and the kill ladder can surface
    // std::system_error (historically the racing close() double-join);
    // unloadPlugin callers must see a typed false + diagnostic, never an
    // untyped exception escaping through PluginRegistry::unload().
    try
    {
        return shutdownImpl( timeoutMs, diagnostics );
    }
    catch ( const std::exception &exception )
    {
        diagnostics.add( PluginDiagnosticCode::LibraryLoadFailed,
                         PluginDiagnosticSeverity::Warning,
                         std::string( "session shutdown failed internally: " )
                             + exception.what(),
                         mOptions.pluginId );
        return false;
    }
    catch ( ... )
    {
        diagnostics.add( PluginDiagnosticCode::LibraryLoadFailed,
                         PluginDiagnosticSeverity::Warning,
                         "session shutdown failed internally",
                         mOptions.pluginId );
        return false;
    }
}

bool PluginHostProcessSession::shutdownImpl( int timeoutMs,
                                             PluginDiagnosticLog &diagnostics )
{
    if ( !mChannel || !mProcessAlive )
    {
        killProcess( "shutdown on dead session" );
        return true;
    }
    IpcChannel::Outcome outcome = mChannel->request(
        kShutdownPlugin, Json::Value( Json::objectValue ), timeoutMs > 0 ? timeoutMs : 10000 );
    if ( outcome.status == IpcChannel::Outcome::Status::Ok )
    {
        // Give the worker a moment to exit by itself; then reap.
        const auto graceDeadline =
            std::chrono::steady_clock::now() + std::chrono::milliseconds( kKillGraceMs );
        bool exited = false;
        // Election discipline (#1382): never wait on the raw handle in this
        // loop. A concurrent killProcess()/confirmProcessDeath() winner can
        // close it while we are polling — WaitForSingleObject on a recycled
        // handle value is documented UB on Windows, and on POSIX the loop
        // re-reads mProcessHandle every iteration, so after a winner nulls
        // it, waitpid(0, ...) would reap ANOTHER session's worker. Poll the
        // liveness flag (same shape as escalateTimeout) and route the
        // probe/reap through confirmProcessDeath(), whose exchange elects
        // exactly one closer.
        while ( std::chrono::steady_clock::now() < graceDeadline && mProcessAlive.load() )
        {
            if ( confirmProcessDeath() )
            {
                exited = true;
                break;
            }
            std::this_thread::sleep_for( std::chrono::milliseconds( 10 ) );
        }
        // NOTE: mProcessAlive is deliberately NOT cleared here before the
        // !exited branch: killProcess owns the liveness flip (its exchange
        // elects the single closer). Storing false here first made the
        // exchange in killProcess no-op and disabled the whole escalation —
        // the Windows worker was never terminated (handles leaked) and POSIX
        // never waitpid()ed (zombie).
#ifndef _WIN32
        // Same discipline as killProcess: take the group id from the
        // write-once mLastKnownGroup snapshot, never from mProcessGroupId.
        // This thread can reach here having LOST the close election to a
        // concurrent killProcess() winner (confirmProcessDeath() answering
        // "a concurrent closer already released everything"), and that winner
        // may still sit between its liveness exchange and its
        // mProcessGroupId = -1 store — reading the plain long long here would
        // race with that store. The snapshot equals the live group id for as
        // long as the worker has not been reaped.
        if ( exited && mLastKnownGroup > 0 )
        {
            // The worker exited cleanly, but plugin-spawned grandchildren
            // survive a plain exit (they would be reparented to init).
            // Windows kills them via job close at this same point; reap the
            // group here for parity.
            ::kill( static_cast<pid_t>( -mLastKnownGroup ), SIGKILL );
        }
#endif
        if ( !exited )
        {
            if ( !mProcessAlive.load() )
            {
                // A racing killProcess()/confirmProcessDeath() won the close
                // election while this loop was polling: it owns the
                // termination and already released the handles. Treat the
                // worker as exited — there is nothing left to kill.
                exited = true;
            }
            else
            {
                killProcess( "shutdown grace elapsed" );
                diagnostics.add( PluginDiagnosticCode::LibraryLoadFailed,
                                 PluginDiagnosticSeverity::Warning,
                                 "worker ignored the shutdown reply window and was killed",
                                 mOptions.pluginId );
                return false;
            }
        }
        // Worker exited by itself: release the handles under the SAME
        // exchange-winner discipline killProcess uses — a concurrent killer
        // that won the flip already closed everything; we must not close it
        // again.
        if ( mProcessAlive.exchange( false ) )
        {
#ifdef _WIN32
            if ( mProcessHandle )
            {
                ::CloseHandle( mProcessHandle );
                mProcessHandle = nullptr;
            }
            if ( mJobHandle )
            {
                ::CloseHandle( mJobHandle );
                mJobHandle = nullptr;
            }
#else
            mProcessHandle = nullptr;
            mProcessGroupId = -1;
#endif
        }
        if ( mChannel )
            mChannel->close();
        return true;
    }

    // Shutdown refused/timeout: kill ladder.
    killProcess( "shutdown request failed" );
    diagnostics.add( PluginDiagnosticCode::LibraryLoadFailed,
                     PluginDiagnosticSeverity::Warning,
                     "worker did not answer plugin.shutdown and was killed",
                     mOptions.pluginId );
    return false;
}
