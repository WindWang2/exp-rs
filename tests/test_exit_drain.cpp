// test_exit_drain.cpp — the hook that lets a test process end with nothing
// still running (support/exit_drain.h) is in every Linux test binary, after
// the last assertion has been checked; it has to hold on its own.
#include <catch2/catch_test_macros.hpp>

#include "support/exit_drain.h"

#if SICNU_TEST_EXIT_DRAIN

#include <atomic>
#include <latch>
#include <thread>

namespace
{
  using namespace std::chrono_literals;

  // A second thread that stays until released, so each case decides itself
  // what the hook gets to see.
  class Parked
  {
    public:
      Parked()
      {
        m_thread = std::thread( [this] {
          m_started.count_down();
          while ( !m_release.load() )
            std::this_thread::sleep_for( 5ms );
        } );
        m_started.wait();
      }
      ~Parked() { release(); }
      Parked( const Parked & ) = delete;
      Parked &operator=( const Parked & ) = delete;

      void release()
      {
        m_release.store( true );
        if ( m_thread.joinable() )
          m_thread.join();
      }

    private:
      std::latch m_started{ 1 };
      std::atomic<bool> m_release{ false };
      std::thread m_thread;
  };
} // namespace

TEST_CASE( "the exit drain returns at once when nothing else runs", "[exit_drain]" )
{
  const sicnu::test::exitdrain::Result result = sicnu::test::exitdrain::waitForBackgroundThreads();
  CHECK( result.threadsLeft == 0 );
  CHECK( result.waited < 1s );
}

TEST_CASE( "the exit drain waits for a thread that is on its way out", "[exit_drain]" )
{
  std::thread late( [] { std::this_thread::sleep_for( 120ms ); } );
  const sicnu::test::exitdrain::Result result = sicnu::test::exitdrain::waitForBackgroundThreads( 3s );
  // Returns at once: the thread is gone by now. CHECK, not REQUIRE, so an
  // unexpected result cannot unwind past a joinable thread.
  late.join();
  CHECK( result.threadsLeft == 0 );
  CHECK( result.waited >= 100ms );
  CHECK( result.waited < 3s );
}

TEST_CASE( "the exit drain stops at its limit while a thread stays", "[exit_drain]" )
{
  Parked parked;
  const sicnu::test::exitdrain::Result result = sicnu::test::exitdrain::waitForBackgroundThreads( 150ms );
  CHECK( result.threadsLeft == 1 );
  CHECK( result.waited >= 150ms );
  CHECK( result.waited < 2s );
}

TEST_CASE( "the exit drain finds no Task Center in a binary without it", "[exit_drain]" )
{
  const sicnu::test::exitdrain::Result result = sicnu::test::exitdrain::drain();
  CHECK( result.taskCenterLinked == false );
  CHECK( result.taskCenterShutdown == false );
  CHECK( result.threadsLeft == 0 );
}

#endif // SICNU_TEST_EXIT_DRAIN
