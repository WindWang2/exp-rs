// test_teardown_crash_report.cpp — the reporter that names a crash outside a
// test case (support/teardown_crash_report.h) has to keep working on its own:
// a broken report looks exactly like a crash that leaves no trace.
#include <catch2/catch_test_macros.hpp>

#include "support/teardown_crash_report.h"

#if SICNU_TEST_CRASH_REPORT

#include <signal.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cstdio>
#include <string>

namespace
{
  // Points descriptor 2 at a file for the reporter's write(2)s and reads the
  // file back. Nothing else is buffered: the reporter writes directly.
  class CapturedStderr
  {
    public:
      CapturedStderr()
      {
        std::fflush( stderr );
        m_file = std::tmpfile();
        REQUIRE( m_file != nullptr );
        m_saved = dup( STDERR_FILENO );
        REQUIRE( m_saved >= 0 );
        REQUIRE( dup2( fileno( m_file ), STDERR_FILENO ) >= 0 );
      }

      ~CapturedStderr()
      {
        dup2( m_saved, STDERR_FILENO );
        close( m_saved );
        std::fclose( m_file );
      }

      std::string text()
      {
        std::rewind( m_file );
        char buffer[4096];
        std::string result;
        while ( const std::size_t count = std::fread( buffer, 1, sizeof( buffer ), m_file ) )
          result.append( buffer, count );
        return result;
      }

    private:
      std::FILE *m_file = nullptr;
      int m_saved = -1;
  };

  // The reporter says so itself when it ended up without function names.
  bool symbolsResolved( const std::string &report )
  {
    return report.find( "unresolved" ) == std::string::npos;
  }
} // namespace

TEST_CASE( "crash report: names the calling thread and its stack", "[support][crash_report]" )
{
  CapturedStderr capture;
  sicnu::test::crashreport::report( SIGSEGV, /*mainThread=*/true, nullptr, /*faulted=*/false, 0 );
  const std::string report = capture.text();

  const std::string header = "[test-crash] SIGSEGV in thread "
                             + std::to_string( syscall( SYS_gettid ) ) + " (the main thread)";
  CHECK( report.find( header ) != std::string::npos );
  CHECK( report.find( "fault address" ) == std::string::npos );
  // The first frame is the reporter itself; this case sits right below it.
  CHECK( report.find( "[test-crash] #0 0x" ) != std::string::npos );
  // Function names come from addr2line; a machine without binutils still gets
  // the addresses.
  if ( symbolsResolved( report ) )
    CHECK( report.find( "CATCH2_INTERNAL_TEST" ) != std::string::npos );
}

TEST_CASE( "crash report: a fatal signal is reported and still kills the process",
           "[support][crash_report]" )
{
  // While a case runs, Catch2 owns SIGSEGV and reports a fault itself. The
  // child starts from default dispositions — the state of a process dying
  // after its last case — and installs the reporter the way every test
  // executable does before main().
  int fds[2];
  REQUIRE( pipe( fds ) == 0 );
  const pid_t child = fork();
  if ( child == 0 )
  {
    close( fds[0] );
    dup2( fds[1], STDERR_FILENO );
    signal( SIGSEGV, SIG_DFL );
    sicnu::test::crashreport::install();
    raise( SIGSEGV );
    _exit( 1 );  // unreachable
  }
  close( fds[1] );
  REQUIRE( child > 0 );

  std::string report;
  char buffer[4096];
  ssize_t count = 0;
  while ( ( count = read( fds[0], buffer, sizeof( buffer ) ) ) > 0 )
    report.append( buffer, static_cast<std::size_t>( count ) );
  close( fds[0] );

  // The report never replaces the crash: ctest must still see the signal.
  int status = 0;
  REQUIRE( waitpid( child, &status, 0 ) == child );
  CHECK( WIFSIGNALED( status ) );
  CHECK( WTERMSIG( status ) == SIGSEGV );

  CHECK( report.find( "[test-crash] SIGSEGV in thread " ) != std::string::npos );
  CHECK( report.find( " (the main thread)" ) != std::string::npos );
  // A sent signal has no faulting access, and the handler says so by printing
  // no fault address.
  CHECK( report.find( "fault address" ) == std::string::npos );
  if ( symbolsResolved( report ) )
    CHECK( report.find( "CATCH2_INTERNAL_TEST" ) != std::string::npos );
}
#endif // SICNU_TEST_CRASH_REPORT
