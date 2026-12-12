// tests/support/exit_drain.cpp — see exit_drain.h.
#include "support/exit_drain.h"

#if SICNU_TEST_EXIT_DRAIN

#include <catch2/reporters/catch_reporter_event_listener.hpp>
#include <catch2/reporters/catch_reporter_registrars.hpp>

#include <dirent.h>
#include <fcntl.h>
#include <sys/syscall.h>
#include <unistd.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>
#include <utility>
#include <vector>

namespace
{
  constexpr std::chrono::milliseconds kPoll{ 2 };

  long threadId()
  {
    return syscall( SYS_gettid );
  }

  // The scheduler state letter of one thread (/proc/<pid>/task/<tid>/stat,
  // the field after the command name in parentheses), or -1 when the thread
  // is gone: 'R' running or runnable, 'D' waiting on I/O, 'S' asleep, 'T'
  // and 't' stopped, 'Z', 'X' and 'x' on the way out.
  int threadState( long tid )
  {
    char path[64];
    const int length = std::snprintf( path, sizeof( path ), "/proc/self/task/%ld/stat", tid );
    if ( length <= 0 || static_cast<std::size_t>( length ) >= sizeof( path ) )
      return -1;
    const int fd = open( path, O_RDONLY );
    if ( fd < 0 )
      return -1;
    char text[512];
    std::size_t used = 0;
    for ( ;; )
    {
      const ssize_t count = read( fd, text + used, sizeof( text ) - 1 - used );
      if ( count <= 0 )
        break;
      used += static_cast<std::size_t>( count );
      if ( used >= sizeof( text ) - 1 )
        break;
    }
    close( fd );
    text[used] = '\0';
    const char *end = std::strrchr( text, ')' );
    if ( end == nullptr )
      return -1;
    ++end;
    while ( *end == ' ' )
      ++end;
    return *end == '\0' ? -1 : *end;
  }

  // The other threads of the process. Without /proc there is nothing to go
  // by, and so nothing to wait for.
  void look( std::vector<long> &others )
  {
    others.clear();
    DIR *directory = opendir( "/proc/self/task" );
    if ( directory == nullptr )
      return;
    const long self = threadId();
    while ( const struct dirent *entry = readdir( directory ) )
    {
      const long tid = std::strtol( entry->d_name, nullptr, 10 );
      if ( tid <= 0 || tid == self )
        continue;
      const int state = threadState( tid );
      if ( state == -1 || state == 'Z' || state == 'X' || state == 'x' )
        continue;
      others.push_back( tid );
    }
    closedir( directory );
  }
} // namespace

namespace sicnu
{
  // task_center.h declares this too. It is restated here as a weak reference
  // so that this file needs neither that header nor the library it lives
  // in: a test binary without the library resolves it to null, which keeps
  // the light targets (Catch2 and a small library) light.
  __attribute__( ( weak ) ) bool shutdownTaskCenterIfConstructed();
} // namespace sicnu

namespace sicnu::test::exitdrain
{
  Result waitForBackgroundThreads( std::chrono::milliseconds limit )
  {
    Result result;
    const auto start = std::chrono::steady_clock::now();
    std::vector<long> others;
    for ( ;; )
    {
      look( others );
      result.waited = std::chrono::steady_clock::now() - start;
      result.threadsLeft = static_cast<int>( others.size() );
      // Nothing else is left, or the limit is up.
      if ( others.empty() || result.waited >= limit )
        return result;
      std::this_thread::sleep_for( kPoll );
    }
  }

  Result drain()
  {
    Result result;
    if ( &shutdownTaskCenterIfConstructed != nullptr )
    {
      result.taskCenterLinked = true;
      result.taskCenterShutdown = shutdownTaskCenterIfConstructed();
    }
    const Result waited = waitForBackgroundThreads();
    result.threadsLeft = waited.threadsLeft;
    result.waited = waited.waited;
    if ( std::getenv( "SICNU_TEST_EXIT_DRAIN_TRACE" ) != nullptr )
    {
      const auto milliseconds =
        std::chrono::duration_cast<std::chrono::milliseconds>( result.waited ).count();
      std::fprintf( stderr, "[exit-drain] taskCenter linked=%d shutdown=%d waited=%lldms left=%d\n",
                    result.taskCenterLinked ? 1 : 0, result.taskCenterShutdown ? 1 : 0,
                    static_cast<long long>( milliseconds ), result.threadsLeft );
      std::fflush( stderr );
    }
    return result;
  }

  class ExitDrain final : public Catch::EventListenerBase
  {
    public:
      using EventListenerBase::EventListenerBase;

      void testRunEnded( const Catch::TestRunStats & ) override
      {
        // Registered later than every static initializer, so exit() runs it
        // before any static destructor.
        std::atexit( [] { (void)drain(); } );
      }
  };
} // namespace sicnu::test::exitdrain

CATCH_REGISTER_LISTENER( sicnu::test::exitdrain::ExitDrain )

#endif // SICNU_TEST_EXIT_DRAIN
