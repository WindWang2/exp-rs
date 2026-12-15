// tests/support/teardown_crash_report.cpp — see teardown_crash_report.h.
#include "teardown_crash_report.h"

#if SICNU_TEST_CRASH_REPORT

#include <errno.h>
#include <execinfo.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <time.h>
#include <ucontext.h>
#include <unistd.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace sicnu::test::crashreport
{
  namespace
  {
    constexpr char kHexDigits[] = "0123456789abcdef";
    constexpr int kMaxFrames = 64;
    // A test process linked against Qt, QGIS and GDAL maps a few hundred
    // files, and maps lists them by address with the libraries last. The
    // table has to hold all of them, not just the few a backtrace touches:
    // with 32 entries the frames inside Qt were reported as "(no image)".
    constexpr int kMaxImages = 4096;

    struct Signal
    {
      int number;
      const char *name;
    };

    // SIGABRT is how glibc reports heap corruption from inside exit().
    constexpr Signal kSignals[] = {
      { SIGSEGV, "SIGSEGV" }, { SIGBUS, "SIGBUS" }, { SIGABRT, "SIGABRT" },
      { SIGFPE, "SIGFPE" }, { SIGILL, "SIGILL" } };
    constexpr int kSignalCount = 5;

    struct sigaction g_previous[kSignalCount] = {};
    std::atomic<bool> g_reporting{ false };
    char g_addr2line[4096] = {};

    // The handler runs on a stack of its own. After a stack overflow the
    // crashing thread's stack cannot hold a call, and the fault would repeat
    // with the signal blocked — a hang where there was a crash.
    alignas( 16 ) char g_alternateStack[128 * 1024];

    // Everything below runs inside a signal handler: only async-signal-safe
    // calls, and nothing on the heap.

    void appendHex( char *&cursor, std::uintptr_t value )
    {
      char digits[2 * sizeof( value )];
      int count = 0;
      do
      {
        digits[count++] = kHexDigits[value % 16];
        value /= 16;
      } while ( value != 0 );
      *cursor++ = '0';
      *cursor++ = 'x';
      while ( count > 0 )
        *cursor++ = digits[--count];
      *cursor = '\0';
    }

    long threadId()
    {
      return syscall( SYS_gettid );
    }

    // printf is not async-signal-safe; write(2) is. One write per line also
    // keeps a line whole in the pipe ctest reads from.
    class Line
    {
      public:
        Line &text( const char *value )
        {
          while ( *value != '\0' )
            put( *value++ );
          return *this;
        }

        Line &hex( std::uintptr_t value )
        {
          char digits[2 * sizeof( value ) + 3];
          char *cursor = digits;
          appendHex( cursor, value );
          return text( digits );
        }

        Line &decimal( long value )
        {
          char digits[24];
          int count = 0;
          const bool negative = value < 0;
          unsigned long magnitude = negative ? -static_cast<unsigned long>( value )
                                             : static_cast<unsigned long>( value );
          do
          {
            digits[count++] = static_cast<char>( '0' + magnitude % 10 );
            magnitude /= 10;
          } while ( magnitude != 0 );
          if ( negative )
            put( '-' );
          while ( count > 0 )
            put( digits[--count] );
          return *this;
        }

        void emit()
        {
          put( '\n' );
          std::size_t written = 0;
          while ( written < m_size )
          {
            const ssize_t count = write( STDERR_FILENO, m_bytes + written, m_size - written );
            if ( count <= 0 )
              break;
            written += static_cast<std::size_t>( count );
          }
          m_size = 0;
        }

      private:
        void put( char c )
        {
          if ( m_size + 1 < sizeof( m_bytes ) )
            m_bytes[m_size++] = c;
        }

        char m_bytes[1024] = {};
        std::size_t m_size = 0;
    };

    // One frame of the dying thread's stack, placed in its loadable image.
    struct Frame
    {
      std::uintptr_t address = 0;   // runtime address
      const char *image = nullptr;  // loadable image; null for anonymous memory
      std::uintptr_t offset = 0;    // address minus the load bias: what addr2line takes
    };

    // /proc/self/maps places each frame in its image. It is read with plain
    // syscalls: dl_iterate_phdr() takes the loader's lock, which a thread
    // interrupted inside dlopen() still holds.
    class Images
    {
      public:
        // A mapping is only complete once read() returns 0, so the file is read
        // to its end before the last line is used.
        void place( Frame *frames, int count )
        {
          const int fd = open( "/proc/self/maps", O_RDONLY );
          if ( fd < 0 )
            return;
          char buffer[4096];
          std::size_t used = 0;
          for ( ;; )
          {
            const ssize_t readCount = read( fd, buffer + used, sizeof( buffer ) - used - 1 );
            if ( readCount < 0 )
            {
              if ( errno == EINTR )
                continue;
              break;
            }
            buffer[used + static_cast<std::size_t>( readCount )] = '\0';
            char *line = buffer;
            for ( ;; )
            {
              char *end = line;
              while ( *end != '\0' && *end != '\n' )
                ++end;
              if ( *end == '\0' )
                break;
              *end = '\0';
              consume( line, frames, count );
              line = end + 1;
            }
            used = strlen( line );
            if ( used >= sizeof( buffer ) - 1 )
              used = 0;  // a line longer than the buffer is dropped
            else
              memmove( buffer, line, used );
            if ( readCount == 0 )
            {
              if ( used > 0 )
              {
                buffer[used] = '\0';
                consume( buffer, frames, count );
              }
              break;
            }
          }
          close( fd );
        }

        bool exhausted() const { return m_count == kMaxImages; }

      private:
        static std::uintptr_t readHex( const char *&cursor )
        {
          std::uintptr_t value = 0;
          for ( ;; )
          {
            const char c = *cursor;
            int digit = 16;
            if ( c >= '0' && c <= '9' )
              digit = c - '0';
            else if ( c >= 'a' && c <= 'f' )
              digit = c - 'a' + 10;
            else if ( c >= 'A' && c <= 'F' )
              digit = c - 'A' + 10;
            if ( digit == 16 )
              return value;
            value = value * 16 + static_cast<std::uintptr_t>( digit );
            ++cursor;
          }
        }

        // The first mapping of a file is its load bias: PIE executables and
        // shared libraries map their first segment at file offset 0, and maps
        // is ordered by address.
        const char *image( const char *path, std::uintptr_t bias )
        {
          for ( int i = 0; i < m_count; ++i )
            if ( strcmp( m_paths[i], path ) == 0 )
              return m_paths[i];
          if ( m_count == kMaxImages )
            return nullptr;
          char *copy = m_paths[m_count];
          std::size_t size = 0;
          while ( path[size] != '\0' && size + 1 < sizeof( m_paths[0] ) )
          {
            copy[size] = path[size];
            ++size;
          }
          copy[size] = '\0';
          m_biases[m_count] = bias;
          ++m_count;
          return copy;
        }

        // "<start>-<end> <perms> <offset> <dev> <inode>   <path>"
        void consume( const char *line, Frame *frames, int count )
        {
          const char *cursor = line;
          const std::uintptr_t begin = readHex( cursor );
          if ( *cursor != '-' )
            return;
          ++cursor;
          const std::uintptr_t end = readHex( cursor );
          for ( int field = 0; field < 4; ++field )
          {
            while ( *cursor == ' ' )
              ++cursor;
            while ( *cursor != '\0' && *cursor != ' ' )
              ++cursor;
          }
          while ( *cursor == ' ' )
            ++cursor;
          // Anonymous mappings are named "[heap]" and the like, or not at all.
          if ( *cursor == '\0' || *cursor == '[' )
            return;
          const char *image = this->image( cursor, begin );
          if ( image == nullptr )
            return;
          std::uintptr_t bias = begin;
          for ( int i = 0; i < m_count; ++i )
            if ( m_paths[i] == image )
              bias = m_biases[i];
          for ( int i = 0; i < count; ++i )
          {
            if ( frames[i].image == nullptr && frames[i].address >= begin
                 && frames[i].address < end )
            {
              frames[i].image = image;
              frames[i].offset = frames[i].address - bias;
            }
          }
        }

        char m_paths[kMaxImages][256] = {};
        std::uintptr_t m_biases[kMaxImages] = {};
        int m_count = 0;
    };

    // Constant-initialized, so a crash before this file's dynamic
    // initializers run still finds it empty, and never on the alternate
    // stack: the table is larger than that stack. The handler runs under
    // g_reporting, so one table serves every crash.
    Images g_images;

    // addr2line names the frames of one image. vfork + execv get out of a
    // handler without taking a lock or touching the heap: fork() locks every
    // malloc arena, and a thread aborting on heap corruption still holds one.
    // The child shares stderr, so the report lands in the ctest log.
    void printSymbols( const char *image, const Frame *const *frames, int count )
    {
      if ( g_addr2line[0] == '\0' )
      {
        Line().text( "[test-crash]   (no addr2line found; the addresses above are unresolved)" ).emit();
        return;
      }
      const char *arguments[5 + kMaxFrames + 1] = { g_addr2line, "-C", "-f", "-e", image };
      char addresses[kMaxFrames][32];
      for ( int i = 0; i < count; ++i )
      {
        char *cursor = addresses[i];
        appendHex( cursor, frames[i]->offset );
        arguments[5 + i] = addresses[i];
      }
      arguments[5 + count] = nullptr;

      const pid_t child = vfork();
      if ( child == 0 )
      {
        dup2( STDERR_FILENO, STDOUT_FILENO );
        execv( arguments[0], const_cast<char *const *>( arguments ) );
        _exit( 127 );
      }
      if ( child < 0 )
        return;
      // Bounded wait (#2355): addr2line parses the whole image before it
      // prints anything, and the images here are not small — a dev-build
      // qgis_core with debug info is 233 MB and costs ~16 s, qgis_gui ~8 s.
      // An unbounded waitpid turned every crash into minutes of serial
      // symbolization, and a symbolizer that runs away turned it into a
      // census-blocking hang that looked like a frozen test. Kill the child
      // when it outlives its budget; the addresses above stay in the log.
      timespec budget = {};
      clock_gettime( CLOCK_MONOTONIC, &budget );
      budget.tv_sec += 8;
      int status = 0;
      bool resolved = false;
      for ( ;; )
      {
        const pid_t reaped = waitpid( child, &status, WNOHANG );
        if ( reaped == child )
        {
          resolved = true;
          break;
        }
        if ( reaped < 0 && errno != EINTR )
          return;
        timespec now = {};
        clock_gettime( CLOCK_MONOTONIC, &now );
        if ( now.tv_sec > budget.tv_sec
             || ( now.tv_sec == budget.tv_sec && now.tv_nsec >= budget.tv_nsec ) )
        {
          kill( child, SIGKILL );
          while ( waitpid( child, &status, 0 ) < 0 )
          {
            if ( errno != EINTR )
              break;
          }
          Line().text( "[test-crash]   (symbolization exceeded its time budget; the addresses above are unresolved)" ).emit();
          return;
        }
        const timespec pause = { 0, 10 * 1000 * 1000 };
        nanosleep( &pause, nullptr );
      }
      if ( !resolved )
        return;
      if ( WIFEXITED( status ) && WEXITSTATUS( status ) == 127 )
        Line().text( "[test-crash]   (addr2line could not run; the addresses above are unresolved)" ).emit();
    }

    const void *interruptedInstruction( void *context )
    {
#if defined( __x86_64__ )
      const auto *state = static_cast<ucontext_t *>( context );
      return reinterpret_cast<const void *>(
        static_cast<std::uintptr_t>( state->uc_mcontext.gregs[REG_RIP] ) );
#elif defined( __aarch64__ )
      const auto *state = static_cast<ucontext_t *>( context );
      return reinterpret_cast<const void *>(
        static_cast<std::uintptr_t>( state->uc_mcontext.pc ) );
#else
      (void)context;
      return nullptr;
#endif
    }

    // Leaves the report the way the process would have gone down without it:
    // the disposition that was in place before (the default one when
    // `previous` is null), and the signal. The signal is blocked while its own
    // handler runs, so a plain raise() would stay pending and the process would
    // exit with a code instead of dying by the signal that ctest reports on.
    void leaveWith( int number, const struct sigaction *previous )
    {
      if ( previous != nullptr )
        sigaction( number, previous, nullptr );
      else
        signal( number, SIG_DFL );
      sigset_t set;
      sigemptyset( &set );
      sigaddset( &set, number );
      sigprocmask( SIG_UNBLOCK, &set, nullptr );
      raise( number );
      _exit( 128 + number );  // only reached if a handler that returns is in place
    }

    void handle( int number, siginfo_t *info, void *context )
    {
      // A crash inside the report itself: put the default action back and go
      // down the way the process would have without one.
      if ( g_reporting.exchange( true ) )
      {
        leaveWith( number, nullptr );
        return;
      }

      const struct sigaction *previous = nullptr;
      for ( int i = 0; i < kSignalCount; ++i )
        if ( kSignals[i].number == number )
          previous = &g_previous[i];

      // The kernel reports a faulting access with a positive si_code; a signal
      // that was sent (SI_USER, SI_TKILL) carries no meaningful address.
      const bool faulted = info != nullptr && ( number == SIGSEGV || number == SIGBUS )
                           && info->si_code > 0 && info->si_code != SI_KERNEL;
      report( number, threadId() == static_cast<long>( getpid() ), interruptedInstruction( context ),
              faulted, faulted ? reinterpret_cast<std::uintptr_t>( info->si_addr ) : 0 );

      leaveWith( number, previous );
    }

    // Resolved once, outside any handler: execv() must not search PATH, which
    // would need the heap.
    void locateAddr2line()
    {
      const char *path = getenv( "PATH" );
      while ( path != nullptr && *path != '\0' )
      {
        const char *end = path;
        while ( *end != '\0' && *end != ':' )
          ++end;
        const std::size_t size = static_cast<std::size_t>( end - path );
        if ( size > 0 && size + 11 <= sizeof( g_addr2line ) )
        {
          std::memcpy( g_addr2line, path, size );
          g_addr2line[size] = '/';
          std::memcpy( g_addr2line + size + 1, "addr2line", 10 );
          if ( access( g_addr2line, X_OK ) == 0 )
            return;
        }
        path = *end == ':' ? end + 1 : nullptr;
      }
      g_addr2line[0] = '\0';
    }
  } // namespace

  void report( int signalNumber, bool mainThread, const void *instruction, bool faulted,
               std::uintptr_t faultAddress )
  {
    const char *name = "signal";
    for ( const Signal &entry : kSignals )
      if ( entry.number == signalNumber )
        name = entry.name;

    {
      Line line;
      line.text( "[test-crash] " ).text( name ).text( " in thread " ).decimal( threadId() );
      line.text( mainThread ? " (the main thread)" : " (a worker thread)" );
      if ( instruction != nullptr )
        line.text( "; instruction " ).hex( reinterpret_cast<std::uintptr_t>( instruction ) );
      if ( faulted )
        line.text( "; fault address " ).hex( faultAddress );
      line.emit();
    }

    void *frames[kMaxFrames];
    const int count = backtrace( frames, kMaxFrames );

    Frame placed[kMaxFrames];
    for ( int i = 0; i < count; ++i )
      placed[i].address = reinterpret_cast<std::uintptr_t>( frames[i] );
    g_images.place( placed, count );
    if ( g_images.exhausted() )
    {
      Line line;
      line.text( "[test-crash] (the image table is full; frames in the files mapped last are unresolved)" );
      line.emit();
    }

    Line title;
    title.text( "[test-crash] backtrace of thread " ).decimal( threadId() ).text( ":" );
    title.emit();
    for ( int i = 0; i < count; ++i )
    {
      Line line;
      line.text( "[test-crash] #" ).decimal( i ).text( " " ).hex( placed[i].address ).text( " " );
      if ( placed[i].image != nullptr )
        line.text( placed[i].image ).text( "+" ).hex( placed[i].offset );
      else
        line.text( "(no image)" );
      line.emit();
    }

    // addr2line works on one image at a time. The total walk is bounded
    // (#2355): a deep crash spans several 100-200 MB dev-build images, and at
    // roughly 65 ms per megabyte of debug info the serial walk otherwise
    // outlives the test time budget it was meant to diagnose.
    timespec walkBudget = {};
    clock_gettime( CLOCK_MONOTONIC, &walkBudget );
    walkBudget.tv_sec += 20;
    bool walkTruncated = false;
    for ( int first = 0; first < count; ++first )
    {
      timespec now = {};
      clock_gettime( CLOCK_MONOTONIC, &now );
      if ( now.tv_sec > walkBudget.tv_sec
           || ( now.tv_sec == walkBudget.tv_sec && now.tv_nsec >= walkBudget.tv_nsec ) )
      {
        walkTruncated = true;
        break;
      }
      const char *image = placed[first].image;
      if ( image == nullptr )
        continue;
      bool earlier = false;
      for ( int i = 0; i < first; ++i )
        earlier = earlier || placed[i].image == image;
      if ( earlier )
        continue;

      const Frame *group[kMaxFrames];
      int size = 0;
      for ( int i = first; i < count; ++i )
        if ( placed[i].image == image )
          group[size++] = &placed[i];

      Line line;
      line.text( "[test-crash] symbols for " ).text( image ).text( ":" );
      line.emit();
      printSymbols( image, group, size );
    }
    if ( walkTruncated )
      Line().text( "[test-crash] (symbolization budget exhausted; remaining images unresolved)" ).emit();
  }

  void install()
  {
    struct sigaction action = {};
    action.sa_sigaction = handle;
    action.sa_flags = SA_SIGINFO;
    sigemptyset( &action.sa_mask );

    stack_t stack = {};
    stack.ss_sp = g_alternateStack;
    stack.ss_size = sizeof( g_alternateStack );
    if ( sigaltstack( &stack, nullptr ) == 0 )
      action.sa_flags |= SA_ONSTACK;

    for ( int i = 0; i < kSignalCount; ++i )
      sigaction( kSignals[i].number, &action, &g_previous[i] );
    locateAddr2line();
  }
} // namespace sicnu::test::crashreport

namespace
{
  // Runs before main(), so the handlers are in place before Catch2 starts —
  // and before any static destructor gets a chance to fault at exit().
  [[maybe_unused]] const bool g_installed = [] {
    sicnu::test::crashreport::install();
    return true;
  }();
}
#endif // SICNU_TEST_CRASH_REPORT
