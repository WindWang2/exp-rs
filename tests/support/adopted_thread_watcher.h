#pragma once
// support/adopted_thread_watcher.h — wait for Qt's adopted-thread watcher (Windows).
//
// Qt adopts a foreign thread (std::thread) the first time it touches Qt, and a
// Qt-internal watcher thread finishes every adopted thread once it has exited
// (qt_adopted_thread_watcher_function, qthread_win.cpp): joining the foreign
// thread does not cover that work. The watcher's first job runs Qt's lazy
// initialisation with Qt's resource registry lock held, and exit() terminates
// it wherever it is, so the static destructors that unregister Qt resources
// wait on that lock forever (test_agent_workflow_executor: 4 hangs in 160 runs
// under parallel load, the registry mutex owned by the watcher thread id each
// time). The watcher exits as soon as it has finished every adopted thread;
// give it that chance before leaving main().

#include <chrono>

#ifdef _WIN32

#include <windows.h>

#include <cstdint>

namespace sicnu::test
{
  // The thread walk needs two ntdll entry points that have no import library.
  // Neither costs a system-wide snapshot, so asking is cheap enough to repeat.
  struct ThreadWalk
  {
    using QueryInformationThreadFn = LONG ( NTAPI * )( HANDLE, ULONG, PVOID, ULONG, PULONG );
    using GetNextThreadFn = LONG ( NTAPI * )( HANDLE, HANDLE, ULONG, ULONG, BOOLEAN, PHANDLE );

    // THREAD_QUERY_INFORMATION | THREAD_QUERY_LIMITED_INFORMATION: the start
    // address query needs the former (limited access alone is refused), the
    // description the latter.
    static constexpr ULONG threadQueryRights = 0x0040 | 0x0800;
    // The warning that ends a walk: every thread of the process was handed out.
    static constexpr ULONG statusNoMoreThreads = 0x8000001A;
    // ThreadQuerySetWin32StartAddress
    static constexpr ULONG threadQuerySetWin32StartAddress = 9;

    QueryInformationThreadFn queryInformationThread = nullptr;
    GetNextThreadFn getNextThread = nullptr;
    const std::uint8_t *qtCoreBegin = nullptr;
    const std::uint8_t *qtCoreEnd = nullptr;

    ThreadWalk()
    {
      const HMODULE ntdll = GetModuleHandleW( L"ntdll.dll" );
      if ( ntdll )
      {
        queryInformationThread = reinterpret_cast<QueryInformationThreadFn>(
            GetProcAddress( ntdll, "NtQueryInformationThread" ) );
        getNextThread = reinterpret_cast<GetNextThreadFn>(
            GetProcAddress( ntdll, "NtGetNextThread" ) );
      }
      for ( const wchar_t *name : { L"Qt6Cored.dll", L"Qt6Core.dll" } )
      {
        const HMODULE module = GetModuleHandleW( name );
        if ( !module )
          continue;
        const auto *base = reinterpret_cast<const std::uint8_t *>( module );
        const auto *dos = reinterpret_cast<const IMAGE_DOS_HEADER *>( base );
        const auto *nt = reinterpret_cast<const IMAGE_NT_HEADERS *>( base + dos->e_lfanew );
        const std::uint8_t *end = base + nt->OptionalHeader.SizeOfImage;
        qtCoreBegin = qtCoreBegin ? qtCoreBegin : base;
        qtCoreEnd = end > qtCoreEnd ? end : qtCoreEnd;
      }
    }

    bool valid() const
    {
      return queryInformationThread && getNextThread && qtCoreBegin;
    }

    bool startsInQtCore( const void *address ) const
    {
      const auto *start = static_cast<const std::uint8_t *>( address );
      return start >= qtCoreBegin && start < qtCoreEnd;
    }
  };

  // A nameless thread that starts inside QtCore: Qt's own QThreads carry a
  // thread description (QThreadPrivate::start), the watcher carries none.
  inline bool isAdoptedThreadWatcher( HANDLE thread, const ThreadWalk &walk )
  {
    PWSTR description = nullptr;
    const bool named = SUCCEEDED( GetThreadDescription( thread, &description ) )
                        && description && *description;
    LocalFree( description );
    if ( named )
      return false;

    void *startAddress = nullptr;
    return walk.queryInformationThread( thread, ThreadWalk::threadQuerySetWin32StartAddress,
                                        &startAddress, sizeof( startAddress ), nullptr ) == 0
           && walk.startsInQtCore( startAddress );
  }

  // NtGetNextThread hands out one handle per thread of this process; each
  // handle is closed once it has served as the cursor for the next call.
  // A thread that has just exited makes a walk fail (STATUS_INVALID_PARAMETER)
  // until its rundown completes, and SkipTerminated is refused on Windows 11;
  // a failed walk is reported as "still running" so the caller asks again.
  inline bool adoptedThreadWatcherIsRunning( const ThreadWalk &walk )
  {
    const DWORD self = GetCurrentThreadId();
    HANDLE previous = nullptr;
    bool running = false;
    while ( !running )
    {
      HANDLE thread = nullptr;
      const LONG status = walk.getNextThread( GetCurrentProcess(), previous, ThreadWalk::threadQueryRights,
                                               0, FALSE, &thread );
      if ( status != 0 )
      {
        running = status != static_cast<LONG>( ThreadWalk::statusNoMoreThreads );
        break;
      }
      if ( previous )
        CloseHandle( previous );
      previous = thread;
      if ( GetThreadId( thread ) == self )
        continue;
      running = isAdoptedThreadWatcher( thread, walk );
    }
    if ( previous )
      CloseHandle( previous );
    return running;
  }

  // Bounded: a foreign thread that is still alive keeps the watcher waiting,
  // and nothing here can finish that thread.
  inline void waitForAdoptedThreadWatcher( std::chrono::milliseconds timeout = std::chrono::seconds( 2 ) )
  {
    static const ThreadWalk walk;
    if ( !walk.valid() )
      return;
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while ( adoptedThreadWatcherIsRunning( walk ) && std::chrono::steady_clock::now() < deadline )
      Sleep( 1 );
  }
} // namespace sicnu::test

#else

namespace sicnu::test
{
  inline void waitForAdoptedThreadWatcher( std::chrono::milliseconds = std::chrono::milliseconds( 0 ) ) {}
} // namespace sicnu::test

#endif
