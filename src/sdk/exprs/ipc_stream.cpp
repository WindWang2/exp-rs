/***************************************************************************
 * exprs/ipc_stream.cpp
 ***************************************************************************/
#include "exprs/ipc_stream.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <string>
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
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <time.h>
#include <unistd.h>
#endif

namespace exprs {

// ---------------------------------------------------------------------------
// Memory pipe pair (tests)
// ---------------------------------------------------------------------------

namespace {

class IpcMemoryPipe
{
public:
    void write( const char *data, size_t len )
    {
        std::lock_guard<std::mutex> lock( mMutex );
        mBuffer.insert( mBuffer.end(), data, data + len );
        mCv.notify_all();
    }

    /// Returns >0 bytes read, 0 on timeout, -1 when closed and drained.
    int read( char *data, size_t cap, int timeoutMs )
    {
        std::unique_lock<std::mutex> lock( mMutex );
        auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds( timeoutMs );
        while ( mBuffer.empty() )
        {
            if ( mClosed )
                return -1;
            if ( mCv.wait_until( lock, deadline ) == std::cv_status::timeout )
            {
                if ( mBuffer.empty() )
                    return mClosed ? -1 : 0;
            }
        }
        const size_t n = std::min( cap, mBuffer.size() );
        std::copy( mBuffer.begin(), mBuffer.begin() + static_cast<long>( n ), data );
        mBuffer.erase( mBuffer.begin(), mBuffer.begin() + static_cast<long>( n ) );
        return static_cast<int>( n );
    }

    void closePipe()
    {
        std::lock_guard<std::mutex> lock( mMutex );
        mClosed = true;
        mCv.notify_all();
    }

private:
    std::mutex mMutex;
    std::condition_variable mCv;
    std::deque<char> mBuffer;
    bool mClosed = false;
};

class IpcMemoryStream : public IIpcStream
{
public:
    IpcMemoryStream( std::shared_ptr<IpcMemoryPipe> incoming, std::shared_ptr<IpcMemoryPipe> outgoing )
        : mIncoming( std::move( incoming ) ), mOutgoing( std::move( outgoing ) ) {}

    int readSome( char *data, size_t cap, int timeoutMs ) override
    {
        return mIncoming->read( data, cap, timeoutMs );
    }

    bool writeAll( const char *data, size_t len, std::string &error ) override
    {
        if ( mClosed )
        {
            error = "memory stream closed";
            return false;
        }
        mOutgoing->write( data, len );
        return true;
    }

    void close() override
    {
        if ( mClosed )
            return;
        mClosed = true;
        mOutgoing->closePipe();
        mIncoming->closePipe();
    }

    std::string lastError() const override { return mClosed ? "memory stream closed" : std::string(); }

private:
    std::shared_ptr<IpcMemoryPipe> mIncoming;
    std::shared_ptr<IpcMemoryPipe> mOutgoing;
    std::atomic<bool> mClosed{ false };
};

#ifdef _WIN32
class HandleLease
{
public:
    HandleLease() = default;
    ~HandleLease()
    {
        if ( handle != INVALID_HANDLE_VALUE && handle != nullptr )
            ::CloseHandle( handle );
    }
    HANDLE handle = INVALID_HANDLE_VALUE;
    HandleLease( const HandleLease & ) = delete;
    HandleLease &operator=( const HandleLease & ) = delete;
};

bool duplicateHandleForIo( HANDLE source, HANDLE &out )
{
    out = INVALID_HANDLE_VALUE;
    if ( source == INVALID_HANDLE_VALUE || source == nullptr )
        return false;
    return ::DuplicateHandle( ::GetCurrentProcess(), source, ::GetCurrentProcess(), &out,
                              0, FALSE, DUPLICATE_SAME_ACCESS )
           != 0;
}

class IpcHandleStreamWindows : public IIpcStream
{
public:
    IpcHandleStreamWindows( HANDLE readHandle, HANDLE writeHandle )
        : mRead( readHandle ), mWrite( writeHandle ) {}
    ~IpcHandleStreamWindows() override { close(); }

    int readSome( char *data, size_t cap, int timeoutMs ) override
    {
        HandleLease readCopy;
        {
            // Duplicate while close() is excluded. The original handle may be
            // released immediately afterwards, but the duplicate keeps the
            // same kernel object pinned, so no syscall below can land on a
            // recycled unrelated handle.
            std::lock_guard<std::mutex> lock( mHandleMutex );
            if ( mClosed || mRead == INVALID_HANDLE_VALUE )
                return -1;
            if ( !duplicateHandleForIo( mRead, readCopy.handle ) )
            {
                setError( "DuplicateHandle(read) failed" );
                return -1;
            }
        }
        // Peek+sleep poll: keeps the deadline semantics identical to the
        // POSIX poll() path and avoids overlapped-I/O complexity.
        const auto deadline =
            std::chrono::steady_clock::now() + std::chrono::milliseconds( timeoutMs );
        for ( ;; )
        {
            DWORD available = 0;
            if ( !PeekNamedPipe( readCopy.handle, nullptr, 0, nullptr, &available, nullptr ) )
            {
                setError( broken( "PeekNamedPipe" ) );
                return -1;
            }
            if ( available > 0 )
            {
                if ( mClosed )
                    return -1;
                DWORD chunk = available;
                if ( chunk > static_cast<DWORD>( cap ) )
                    chunk = static_cast<DWORD>( cap );
                DWORD got = 0;
                if ( !ReadFile( readCopy.handle, data, chunk, &got, nullptr ) )
                {
                    setError( broken( "ReadFile" ) );
                    return -1;
                }
                return got > 0 ? static_cast<int>( got ) : -1;
            }
            if ( std::chrono::steady_clock::now() >= deadline || mClosed )
                return 0;
            Sleep( 5 );
        }
    }

    bool writeAll( const char *data, size_t len, std::string &error ) override
    {
        HandleLease writeCopy;
        {
            std::lock_guard<std::mutex> lock( mHandleMutex );
            if ( mClosed || mWrite == INVALID_HANDLE_VALUE )
            {
                error = "handle stream closed";
                return false;
            }
            if ( !duplicateHandleForIo( mWrite, writeCopy.handle ) )
            {
                error = "DuplicateHandle(write) failed";
                setError( error );
                return false;
            }
        }
        size_t written = 0;
        while ( written < len )
        {
            if ( mClosed )
            {
                error = "handle stream closed";
                return false;
            }
            DWORD chunk = static_cast<DWORD>( len - written );
            DWORD wrote = 0;
            if ( !WriteFile( writeCopy.handle, data + written, chunk, &wrote, nullptr ) )
            {
                error = broken( "WriteFile" );
                setError( error );
                return false;
            }
            if ( wrote == 0 )
            {
                error = "WriteFile wrote 0 bytes";
                return false;
            }
            written += wrote;
        }
        return true;
    }

    void close() override
    {
        // The stream OWNS both pipe ends (issue #1036): every session
        // lifecycle (close / kill / destruction) must release them or the
        // host descriptor table drains across worker respawns. The exchange
        // elects exactly one closer, so a concurrent close() cannot
        // double-CloseHandle a recycled value.
        if ( mClosed.exchange( true ) )
            return;
        // Invalidation happens only while mHandleMutex is held; in-flight
        // operations use duplicates, so the original OS handle is still
        // closed exactly once and can never be recycled beneath a syscall.
        if ( mWrite != INVALID_HANDLE_VALUE )
        {
            // Break the pipe from the write side so a blocked peer read fails.
            ::CancelIoEx( mWrite, nullptr );
        }
        {
            std::lock_guard<std::mutex> lock( mHandleMutex );
            if ( mWrite != INVALID_HANDLE_VALUE )
            {
                ::CloseHandle( mWrite );
                mWrite = INVALID_HANDLE_VALUE;
            }
            if ( mRead != INVALID_HANDLE_VALUE )
            {
                ::CloseHandle( mRead );
                mRead = INVALID_HANDLE_VALUE;
            }
        }
    }

    std::string lastError() const override { return errorCopy(); }

private:
    std::string broken( const char *what )
    {
        const DWORD code = GetLastError();
        if ( code == ERROR_BROKEN_PIPE || code == ERROR_NO_DATA )
            return std::string( what ) + ": pipe broken (peer exited)";
        return std::string( what ) + " failed with error " + std::to_string( code );
    }

    void setError( const std::string &value )
    {
        std::lock_guard<std::mutex> lock( mErrorMutex );
        mError = value;
    }
    std::string errorCopy() const
    {
        std::lock_guard<std::mutex> lock( mErrorMutex );
        return mError;
    }

    HANDLE mRead = INVALID_HANDLE_VALUE;
    HANDLE mWrite = INVALID_HANDLE_VALUE;
    std::atomic<bool> mClosed{ false };
    std::mutex mHandleMutex;
    mutable std::mutex mErrorMutex;
    std::string mError;
};
#else
#if !defined( F_SETNOSIGPIPE )
/// Suppresses SIGPIPE for writes on THIS thread only. A worker that crashes
/// mid-request leaves the host writing into a pipe with no reader; the
/// kernel then raises a thread-directed SIGPIPE whose default action killed
/// the whole host process (the crash-isolation contract inverted). The
/// process-wide disposition is deliberately left alone (library code): the
/// signal is blocked for the duration of the write and a SIGPIPE raised by
/// it is consumed before the mask is restored, so EPIPE surfaces as a typed
/// write failure instead.
class ScopedSigpipeSuppression
{
public:
    ScopedSigpipeSuppression()
    {
        sigemptyset( &mPipeSet );
        sigaddset( &mPipeSet, SIGPIPE );
        mBlocked = pthread_sigmask( SIG_BLOCK, &mPipeSet, &mOldSet ) == 0;
        sigset_t pending;
        sigemptyset( &pending );
        mWasPending = mBlocked && sigpending( &pending ) == 0 && sigismember( &pending, SIGPIPE ) == 1;
    }
    ~ScopedSigpipeSuppression()
    {
        if ( !mBlocked )
            return;
        if ( mRaised && !mWasPending )
        {
            const timespec zero { 0, 0 };
            while ( sigtimedwait( &mPipeSet, nullptr, &zero ) == -1 && errno == EINTR )
            {
            }
        }
        pthread_sigmask( SIG_SETMASK, &mOldSet, nullptr );
    }
    void noteEpipe() { mRaised = true; }
    ScopedSigpipeSuppression( const ScopedSigpipeSuppression & ) = delete;
    ScopedSigpipeSuppression &operator=( const ScopedSigpipeSuppression & ) = delete;

private:
    sigset_t mPipeSet;
    sigset_t mOldSet;
    bool mBlocked = false;
    bool mWasPending = false;
    bool mRaised = false;
};
#endif

class FdLease
{
public:
    FdLease() = default;
    ~FdLease()
    {
        if ( fd >= 0 )
            ::close( fd );
    }
    int fd = -1;
    FdLease( const FdLease & ) = delete;
    FdLease &operator=( const FdLease & ) = delete;
};

int duplicateFdForIo( int fd )
{
#if defined( F_DUPFD_CLOEXEC )
    return ::fcntl( fd, F_DUPFD_CLOEXEC, 0 );
#else
    const int copy = ::fcntl( fd, F_DUPFD, 0 );
    if ( copy >= 0 )
        ::fcntl( copy, F_SETFD, FD_CLOEXEC );
    return copy;
#endif
}

class IpcHandleStreamPosix : public IIpcStream
{
public:
    IpcHandleStreamPosix( int readFd, int writeFd ) : mRead( readFd ), mWrite( writeFd )
    {
#if defined( F_SETNOSIGPIPE )
        // Darwin: per-descriptor opt-out; EPIPE is returned instead of a
        // process-killing SIGPIPE when the worker end is gone.
        ::fcntl( mWrite, F_SETNOSIGPIPE, 1 );
#endif
    }
    ~IpcHandleStreamPosix() override { close(); }

    int readSome( char *data, size_t cap, int timeoutMs ) override
    {
        FdLease readCopy;
        {
            // Duplicate while close() is excluded. The duplicate pins the
            // pipe object even if close() releases the original immediately
            // afterwards, so the poll/read below can never hit a recycled fd.
            std::lock_guard<std::mutex> lock( mFdMutex );
            if ( mClosed || mRead < 0 )
                return -1;
            readCopy.fd = duplicateFdForIo( mRead );
        }
        if ( readCopy.fd < 0 )
        {
            setError( std::string( "dup(read) failed: " ) + std::strerror( errno ) );
            return -1;
        }
        pollfd pfd { readCopy.fd, POLLIN, 0 };
        const int ready = ::poll( &pfd, 1, timeoutMs );
        if ( ready == 0 )
            return 0;
        if ( ready < 0 )
        {
            if ( errno == EINTR )
                return 0;
            setError( std::string( "poll failed: " ) + std::strerror( errno ) );
            return -1;
        }
        if ( mClosed )
            return -1;
        const ssize_t n = ::read( readCopy.fd, data, cap );
        if ( n > 0 )
            return static_cast<int>( n );
        if ( n == 0 )
        {
            setError( "read: end of stream" );
            return -1;
        }
        if ( errno == EAGAIN || errno == EWOULDBLOCK )
            return 0;
        setError( std::string( "read failed: " ) + std::strerror( errno ) );
        return -1;
    }

    bool writeAll( const char *data, size_t len, std::string &error ) override
    {
        FdLease writeCopy;
        {
            std::lock_guard<std::mutex> lock( mFdMutex );
            if ( !mClosed && mWrite >= 0 )
                writeCopy.fd = duplicateFdForIo( mWrite );
        }
        if ( writeCopy.fd < 0 )
        {
            error = mClosed ? "handle stream closed"
                            : std::string( "dup(write) failed: " ) + std::strerror( errno );
            if ( !mClosed )
                setError( error );
            return false;
        }
#if !defined( F_SETNOSIGPIPE )
        ScopedSigpipeSuppression sigpipeGuard;
#endif
        size_t written = 0;
        while ( written < len )
        {
            if ( mClosed )
            {
                error = "handle stream closed";
                return false;
            }
            const ssize_t n = ::write( writeCopy.fd, data + written, len - written );
            if ( n > 0 )
            {
                written += static_cast<size_t>( n );
                continue;
            }
            if ( n < 0 && errno == EINTR )
                continue;
            if ( n < 0 && ( errno == EAGAIN || errno == EWOULDBLOCK ) )
            {
                pollfd pfd { writeCopy.fd, POLLOUT, 0 };
                ::poll( &pfd, 1, 100 );
                continue;
            }
            if ( n < 0 && errno == EPIPE )
            {
#if !defined( F_SETNOSIGPIPE )
                sigpipeGuard.noteEpipe();
#endif
                error = "write: pipe broken (peer exited)";
                setError( error );
                return false;
            }
            error = n == 0 ? "write wrote 0 bytes"
                           : std::string( "write failed: " ) + std::strerror( errno );
            setError( error );
            return false;
        }
        return true;
    }

    void close() override
    {
        // The stream OWNS both pipe ends (issue #1036): every session
        // lifecycle (close / kill / destruction) must release them or the
        // host descriptor table drains across worker respawns. The exchange
        // elects exactly one closer, so a concurrent close() cannot
        // double-close a recycled descriptor. Invalidation is serialized by
        // mFdMutex; in-flight operations hold duplicated descriptors.
        if ( mClosed.exchange( true ) )
            return;
        {
            std::lock_guard<std::mutex> lock( mFdMutex );
            if ( mRead >= 0 )
            {
                ::close( mRead );
                mRead = -1;
            }
            if ( mWrite >= 0 )
            {
                ::close( mWrite );
                mWrite = -1;
            }
        }
    }
    std::string lastError() const override { return errorCopy(); }

private:
    void setError( const std::string &value )
    {
        std::lock_guard<std::mutex> lock( mErrorMutex );
        mError = value;
    }
    std::string errorCopy() const
    {
        std::lock_guard<std::mutex> lock( mErrorMutex );
        return mError;
    }

    int mRead = -1;
    int mWrite = -1;
    std::atomic<bool> mClosed{ false };
    std::mutex mFdMutex;
    mutable std::mutex mErrorMutex;
    std::string mError;
};
#endif

} // namespace

void makeIpcMemoryPipePair( std::unique_ptr<IIpcStream> &a, std::unique_ptr<IIpcStream> &b )
{
    auto pipeAtoB = std::make_shared<IpcMemoryPipe>();
    auto pipeBtoA = std::make_shared<IpcMemoryPipe>();
    a = std::make_unique<IpcMemoryStream>( pipeAtoB, pipeBtoA ); // reads A->B pipe
    b = std::make_unique<IpcMemoryStream>( pipeBtoA, pipeAtoB );
}

std::unique_ptr<IIpcStream> makeIpcHandleStream( void *readHandle, void *writeHandle )
{
#ifdef _WIN32
    return std::make_unique<IpcHandleStreamWindows>(
        static_cast<HANDLE>( readHandle ), static_cast<HANDLE>( writeHandle ) );
#else
    return std::make_unique<IpcHandleStreamPosix>(
        static_cast<int>( reinterpret_cast<intptr_t>( readHandle ) ),
        static_cast<int>( reinterpret_cast<intptr_t>( writeHandle ) ) );
#endif
}

bool ipcHandleStreamHandlesValid( void *readHandle, void *writeHandle )
{
    if ( !readHandle || !writeHandle )
        return false;
#ifdef _WIN32
    return readHandle != INVALID_HANDLE_VALUE && writeHandle != INVALID_HANDLE_VALUE;
#else
    return reinterpret_cast<intptr_t>( readHandle ) >= 0
           && reinterpret_cast<intptr_t>( writeHandle ) >= 0;
#endif
}

} // namespace exprs
