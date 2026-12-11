// test_teardown_crash_report.cpp — the reporter that names a crash outside a
// test case (support/teardown_crash_report.h) has to keep working on its own:
// a broken report looks exactly like a crash that leaves no trace.
#include <catch2/catch_test_macros.hpp>

#include "support/teardown_crash_report.h"

#if SICNU_TEST_CRASH_REPORT

#include <fcntl.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cstdio>
#include <cstdint>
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

  // The reporter names a frame by looking its address up among the files the
  // process maps, and has room for a fixed number of them. A binary linked
  // against Qt, QGIS and GDAL maps hundreds, with the libraries last. This
  // one maps a handful, so a case that needs the many-files situation creates
  // it: small files of its own, mapped one page each below every library,
  // where /proc lists them ahead of all of them. They are removed again when
  // the object goes away.
  class MappedFiles
  {
    public:
      static constexpr int kCount = 40;
      static constexpr std::uintptr_t kBase = 0x600000000000ULL;
      static constexpr std::size_t kPage = 4096;

      MappedFiles()
      {
        std::snprintf( m_directory, sizeof( m_directory ), "/tmp/sicnu-crash-report-%ld",
                       static_cast<long>( getpid() ) );
        m_made = mkdir( m_directory, 0700 ) == 0 || errno == EEXIST;
        if ( !m_made )
          return;
        for ( int i = 0; i < kCount; ++i )
        {
          char path[128];
          std::snprintf( path, sizeof( path ), "%s/%02x", m_directory, i );
          const int fd = open( path, O_RDWR | O_CREAT | O_TRUNC, 0600 );
          if ( fd < 0 )
            break;
          // A file needs a byte before it can be mapped.
          const bool written = write( fd, "x", 1 ) == 1;
          void *page = MAP_FAILED;
          if ( written )
            page = mmap( reinterpret_cast<void *>( kBase + i * kPage ), kPage, PROT_READ,
                         MAP_PRIVATE | MAP_FIXED_NOREPLACE, fd, 0 );
          close( fd );
          if ( page == MAP_FAILED )
            break;
          m_pages[m_mapped++] = page;
          ++m_files;
        }
      }

      ~MappedFiles()
      {
        while ( m_mapped > 0 )
          munmap( m_pages[--m_mapped], kPage );
        while ( m_files > 0 )
        {
          char path[128];
          std::snprintf( path, sizeof( path ), "%s/%02x", m_directory, --m_files );
          unlink( path );
        }
        if ( m_made )
          rmdir( m_directory );
      }

      MappedFiles( const MappedFiles & ) = delete;
      MappedFiles &operator=( const MappedFiles & ) = delete;

      int mapped() const { return m_mapped; }

    private:
      char m_directory[64] = {};
      void *m_pages[kCount] = {};
      int m_mapped = 0;
      int m_files = 0;
      bool m_made = false;
  };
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

TEST_CASE( "crash report: names frames in libraries mapped after many other files",
           "[support][crash_report]" )
{
  MappedFiles files;
  REQUIRE( files.mapped() > 32 );  // fewer would not push a library past the old limit

  CapturedStderr capture;
  // qsort() calls the comparison from inside libc, so the stack the reporter
  // unwinds has frames there.
  const auto compare = []( const void *left, const void *right ) -> int {
    sicnu::test::crashreport::report( SIGSEGV, /*mainThread=*/true, nullptr, /*faulted=*/false, 0 );
    return *static_cast<const int *>( left ) - *static_cast<const int *>( right );
  };
  int values[2] = { 1, 2 };
  qsort( values, 2, sizeof( int ), compare );
  const std::string report = capture.text();
  CHECK( report.find( "[test-crash] SIGSEGV in thread " ) != std::string::npos );
  // The libraries are named by their path, not left as "(no image)".
  CHECK( report.find( "libc.so" ) != std::string::npos );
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
