// worker_process_guard.cpp — see worker_process_guard.h for the contract.
#include "worker_process_guard.h"

#include <QProcess>
#include <limits>

#if defined( Q_OS_WIN )
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <signal.h>
#include <sys/types.h>
#include <unistd.h>
#endif

namespace sicnu::processing
{

WorkerProcessGuard::~WorkerProcessGuard()
{
#if defined( Q_OS_WIN )
    // Closing the job handle triggers JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE:
    // the kernel terminates any remaining processes in the tree. This also
    // covers host death — an orphaned worker cannot outlive the handle.
    if ( m_platformHandle )
    {
        const HANDLE job = static_cast<HANDLE>( m_platformHandle );
        TerminateJobObject( job, static_cast<UINT>( -1 ) );
        CloseHandle( job );
        m_platformHandle = nullptr;
    }
#endif
}

void WorkerProcessGuard::attach( QProcess &process )
{
#if !defined( Q_OS_WIN )
#if QT_VERSION >= QT_VERSION_CHECK( 6, 7, 0 )
    // setsid(2): the worker becomes a session and process-group leader, so
    // the whole operator tree signals as one group (pgid == pid).
    process.setUnixProcessParameters( QProcess::UnixProcessFlag::CreateNewSession );
    m_armed = true;
#else
    process.setChildProcessModifier( []() { ::setpgid( 0, 0 ); } );
    m_armed = true;
#endif
#else
    Q_UNUSED( process ); // Windows containment arms after start (job object)
#endif
}

bool WorkerProcessGuard::armAfterStart( QProcess &process, quint64 processMemoryLimitBytes )
{
#if defined( Q_OS_WIN )
    if ( m_platformHandle )
        return true; // already armed (defensive)
    const qint64 pid = process.processId();
    if ( pid <= 0 )
        return false;
    HANDLE job = CreateJobObjectW( nullptr, nullptr );
    if ( !job )
        return false;
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if ( processMemoryLimitBytes )
    {
        if ( processMemoryLimitBytes > static_cast<quint64>( std::numeric_limits<SIZE_T>::max() ) )
        {
            CloseHandle( job );
            return false;
        }
        limits.BasicLimitInformation.LimitFlags |= JOB_OBJECT_LIMIT_PROCESS_MEMORY;
        limits.ProcessMemoryLimit = static_cast<SIZE_T>( processMemoryLimitBytes );
    }
    if ( !SetInformationJobObject( job, JobObjectExtendedLimitInformation,
                                   &limits, sizeof( limits ) ) )
    {
        CloseHandle( job );
        return false;
    }
    HANDLE child = OpenProcess( PROCESS_SET_QUOTA | PROCESS_TERMINATE, FALSE,
                                static_cast<DWORD>( pid ) );
    if ( !child )
    {
        CloseHandle( job );
        return false;
    }
    const BOOL assigned = AssignProcessToJobObject( job, child );
    CloseHandle( child );
    if ( !assigned )
    {
        CloseHandle( job );
        return false;
    }
    m_platformHandle = job;
    m_armed = true;
    return true;
#else
    // POSIX: the group was established at spawn; nothing to arm.
    Q_UNUSED( process );
    Q_UNUSED( processMemoryLimitBytes );
    return m_armed;
#endif
}

bool WorkerProcessGuard::terminateTree( QProcess &process, int graceWaitMs, int killWaitMs )
{
    if ( process.state() != QProcess::Running )
    {
#if !defined( Q_OS_WIN )
        // X-EN-03-F04: an exited leader does NOT imply an exited group —
        // operator-spawned grandchildren survive inside the process group
        // the leader created with setsid. The pgid stays valid while any
        // member lives, so sweep it here; every caller's early-exit path
        // (retireWorker skips terminateTree unless the leader still runs,
        // and this very early-return served the shutdown paths) relied on
        // this function doing nothing for a dead leader, which leaked the
        // helpers. SIGTERM-then-SIGKILL mirrors the live-leader ladder;
        // the pid-reuse residual is the same one already documented in the
        // graceful path (a freshly reaped pid recycled as a group leader
        // within milliseconds).
        if ( m_armed )
        {
            const qint64 pid = process.processId();
            if ( pid > 0 )
            {
                ::kill( static_cast<pid_t>( -pid ), SIGTERM );
                ::kill( static_cast<pid_t>( -pid ), SIGKILL );
            }
        }
#endif
        return true;
    }

#if defined( Q_OS_WIN )
    const HANDLE job = m_platformHandle ? static_cast<HANDLE>( m_platformHandle ) : nullptr;
    if ( job )
    {
        // Job termination is immediate and tree-wide; the caller's grace
        // window was already consumed by the cooperative cancel frame.
        TerminateJobObject( job, static_cast<UINT>( -1 ) );
    }
    else
    {
        process.terminate();
    }
    if ( process.waitForFinished( graceWaitMs ) )
        return true;
    if ( job )
        TerminateJobObject( job, static_cast<UINT>( -1 ) );
    process.kill();
    return process.waitForFinished( killWaitMs );
#else
    const qint64 pid = process.processId();
    if ( pid > 0 && m_armed )
    {
        // Group signal first (covers operator-spawned helpers), then the
        // direct pid as belt-and-braces (harmless duplicate for the leader).
        ::kill( static_cast<pid_t>( -pid ), SIGTERM );
        ::kill( static_cast<pid_t>( pid ), SIGTERM );
        if ( process.waitForFinished( graceWaitMs ) )
        {
            // Reviewed P2 fix: even when the LEADER exited cleanly, a helper
            // that ignored/deferred SIGTERM may still be alive in the group.
            // The reaped leader's pgid remains valid until this call (pid
            // recycling within this window is the accepted, documented
            // residual risk), so clear the group before declaring success.
            ::kill( static_cast<pid_t>( -pid ), SIGKILL );
            return true;
        }
        ::kill( static_cast<pid_t>( -pid ), SIGKILL );
        ::kill( static_cast<pid_t>( pid ), SIGKILL );
        return process.waitForFinished( killWaitMs );
    }
    // Containment not armed: pre-8.0 behavior (escalate on the process only).
    process.terminate();
    if ( process.waitForFinished( graceWaitMs ) )
        return true;
    process.kill();
    return process.waitForFinished( killWaitMs );
#endif
}

} // namespace sicnu::processing
