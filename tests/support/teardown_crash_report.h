#pragma once
// support/teardown_crash_report.h — say where a test binary died once Catch2
// was no longer guarding it.
//
// The exit-phase family (#1357): a process prints "All tests passed" and then
// dies with SIGSEGV or SIGABRT during testRunEnded() or exit(), leaving nothing
// behind but ctest's "SEGFAULT" or "Subprocess aborted". Catch2 3.7 guards only
// the test-case body (FatalConditionHandlerGuard in
// RunContext::invokeActiveTestCase), so nothing reports a crash anywhere else.
//
// install() puts handlers in place before the run. Catch2 swaps in its own for
// each test case and puts these back afterwards, so a crash after the last test
// case — and one inside a case, right after Catch2 has reported it — prints the
// dying thread, the fault address and a stack:
//
//   [test-crash] SIGSEGV in thread 4211 (the main thread); fault address 0x0
//   [test-crash] #0 0x55d4c0a1f2e7 build/tests/test_x+0x12f2e7
//   [test-crash] symbols for /home/runner/work/exp-rs/exp-rs/build/tests/test_x:
//   sicnu::jobs::JobEngine::workerLoop()
//   /home/runner/work/exp-rs/exp-rs/src/jobs/job_engine.cpp:990
//
// The previous disposition is then restored and the signal re-raised, so ctest
// records what it always recorded. addr2line (binutils) names the frames:
// function names need only the symbol table; file and line need -g.
//
// glibc only. Elsewhere, and under AddressSanitizer (which reports fatal signals
// itself), install() does nothing and SICNU_TEST_CRASH_REPORT is 0.

#include <cstdint>  // brings in the C library's features.h, which defines __GLIBC__

#if defined( __linux__ ) && defined( __GLIBC__ ) && !defined( __SANITIZE_ADDRESS__ )
#  if defined( __has_feature )
#    if __has_feature( address_sanitizer )
#      define SICNU_TEST_CRASH_REPORT 0
#    else
#      define SICNU_TEST_CRASH_REPORT 1
#    endif
#  else
#    define SICNU_TEST_CRASH_REPORT 1
#  endif
#else
#  define SICNU_TEST_CRASH_REPORT 0
#endif

namespace sicnu::test::crashreport
{
#if SICNU_TEST_CRASH_REPORT

/// Handles SIGSEGV, SIGBUS, SIGABRT and SIGFPE for the rest of the process.
void install();

/// The report the handler prints, for the calling thread — the part of it a
/// test can exercise without dying.
void report( int signalNumber, bool mainThread, const void *instruction, bool faulted,
             std::uintptr_t faultAddress );

#else

inline void install() {}
inline void report( int, bool, const void *, bool, std::uintptr_t ) {}

#endif
} // namespace sicnu::test::crashreport
