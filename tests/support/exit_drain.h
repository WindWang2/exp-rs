#pragma once
// support/exit_drain.h — let a test process end with nothing still running.
//
// Catch2 guards only the test-case body. Once the run has ended main()
// returns, and exit() runs the static destructors while threads the tests
// started are still there. An idle JobEngine worker is parked on its
// condition variable until ~TaskCenter() wakes it — and that destructor is
// among the first to run, because tests construct the center after every
// static initializer. The worker then exits, and its thread-exit cleanup
// runs against what the main thread is tearing down: Qt finishes a thread
// that touched it (qthread_unix.cpp destroy_current_thread_data), and GDAL,
// OpenCV and TBB free thread-local state the same way. A worker that was
// told to stop just before main() returned can still be in that cleanup
// when exit() starts. The failures of PR #2325 have that shape: "All tests
// passed" followed by SIGSEGV in a worker thread, and processes that
// printed it and never exited, holding the ctest queue.
//
// The listener in exit_drain.cpp registers, when the run ends, a hook that
// exit() runs before any static destructor. The hook shuts the Task Center
// down — when the binary has one and has used it — and then waits for the
// other threads to end, for a bounded time. Threads that the Task Center
// kept are gone within milliseconds of the shutdown. What is left after
// the limit is a thread some library parked for the life of the process
// (a TBB or OpenMP worker, say); /proc cannot tell a thread that will only
// wake on a signal from one that sleeps for a while and runs again, so the
// wait does not stop early for either.
//
// Linux only (the threads are read from /proc/self/task). Elsewhere
// SICNU_TEST_EXIT_DRAIN is 0 and everything here does nothing.

#include <chrono>

#if defined( __linux__ ) && defined( __GLIBC__ )
#  define SICNU_TEST_EXIT_DRAIN 1
#else
#  define SICNU_TEST_EXIT_DRAIN 0
#endif

namespace sicnu::test::exitdrain
{
#if SICNU_TEST_EXIT_DRAIN

/// What the hook found and did.
struct Result
{
    bool taskCenterLinked = false;    ///< the binary links the Task Center library
    bool taskCenterShutdown = false;  ///< ... and the center existed, so it was shut down
    int threadsLeft = 0;              ///< other threads still there when the wait ended
    std::chrono::steady_clock::duration waited{};
};

/// Blocks until no other thread is left — a thread that is dying does not
/// count — or for `limit`. Returns how long it waited and how many threads
/// were left.
Result waitForBackgroundThreads( std::chrono::milliseconds limit = std::chrono::milliseconds( 500 ) );

/// What exit() runs before any static destructor: the Task Center shutdown,
/// then the wait.
Result drain();

#else

struct Result
{
    bool taskCenterLinked = false;
    bool taskCenterShutdown = false;
    int threadsLeft = 0;
    std::chrono::steady_clock::duration waited{};
};

inline Result waitForBackgroundThreads( std::chrono::milliseconds = std::chrono::milliseconds( 0 ) )
{
    return {};
}

inline Result drain() { return {}; }

#endif
} // namespace sicnu::test::exitdrain
