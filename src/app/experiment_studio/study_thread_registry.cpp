#include "study_thread_registry.h"

#include <QCoreApplication>
#include <QObject>

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <utility>

namespace sicnu::app
{
namespace
{
constexpr auto kShutdownBudget = std::chrono::seconds( 90 );
} // namespace

StudyThreadRegistry &StudyThreadRegistry::instance()
{
    static StudyThreadRegistry registry;
    return registry;
}

StudyThreadRegistry::StudyThreadRegistry()
    : m_reaper( [this]() {
        for ( ;; )
        {
            Entry entry;
            {
                std::unique_lock<std::mutex> lock( m_mutex );
                m_ready.wait( lock, [this]() { return m_stopping || !m_queue.empty(); } );
                if ( m_queue.empty() )
                    break;
                entry = std::move( m_queue.front() );
                m_queue.pop_front();
                ++m_active;
            }

            // Joining is deliberately outside the registry lock: retire() and
            // pendingCount() must stay prompt even when a point is mid-flight.
            if ( entry.thread.joinable() )
                entry.thread.join();

            {
                std::lock_guard<std::mutex> lock( m_mutex );
                --m_active;
                if ( m_stopping && m_queue.empty() && m_active == 0 )
                {
                    m_reaperExited = true;
                    m_drained.notify_all();
                }
            }
            m_drained.notify_all();
        }
        {
            std::lock_guard<std::mutex> lock( m_mutex );
            m_reaperExited = true;
        }
        m_drained.notify_all();
    } )
{
}

StudyThreadRegistry::~StudyThreadRegistry()
{
    // Static destruction is not a safe place to discover abandoned workers:
    // Qt/QGIS and the study authorities may already be gone. Fail closed
    // instead of allowing a thread to read objects during static teardown.
    {
        std::lock_guard<std::mutex> lock( m_mutex );
        m_stopping = true;
        if ( !m_queue.empty() || m_active != 0 )
        {
            std::fputs( "study reaper registry: workers still live at static destruction; "
                        "refusing unsafe teardown\n",
                        stderr );
            std::_Exit( EXIT_FAILURE );
        }
    }
    // With no workers left, only the idle reaper remains; this join is bounded
    // by its next wake-up, not by any study/provider operation.
    m_ready.notify_one();
    if ( m_reaper.joinable() )
        m_reaper.join();
}

bool StudyThreadRegistry::retire( std::thread thread )
{
    if ( !thread.joinable() )
        return true;
    {
        std::lock_guard<std::mutex> lock( m_mutex );
        if ( m_stopping )
            return false;
        m_queue.push_back( { std::move( thread ) } );
    }
    m_ready.notify_one();

    // Tests and embedded hosts may never reach main.cpp's explicit shutdown.
    // aboutToQuit runs before Qt/QGIS static destruction, unlike a registry
    // destructor. The main-path drain below is an idempotent second guard.
    static std::atomic<bool> hooked{ false };
    if ( QCoreApplication::instance() && !hooked.exchange( true ) )
    {
        QObject::connect( QCoreApplication::instance(), &QCoreApplication::aboutToQuit,
                          QCoreApplication::instance(), [this]() {
                              if ( !shutdown( kShutdownBudget ) )
                              {
                                  std::fputs( "study reaper registry: shutdown deadline expired\n",
                                              stderr );
                                  std::_Exit( EXIT_FAILURE );
                              }
                          } );
    }
    return true;
}

std::size_t StudyThreadRegistry::pendingCount() const
{
    std::lock_guard<std::mutex> lock( m_mutex );
    return m_queue.size() + m_active;
}

bool StudyThreadRegistry::drain( std::chrono::milliseconds timeout )
{
    std::unique_lock<std::mutex> lock( m_mutex );
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    if ( !m_drained.wait_until( lock, deadline,
                                [this]() { return m_queue.empty() && m_active == 0; } ) )
    {
        const auto pending = m_queue.size() + m_active;
        std::fprintf( stderr, "study reaper registry: %zu worker(s) still running after %lld ms\n",
                      pending, static_cast<long long>( timeout.count() ) );
        return false;
    }
    return true;
}

bool StudyThreadRegistry::shutdown( std::chrono::milliseconds timeout )
{
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    if ( !drain( timeout ) )
        return false;
    std::unique_lock<std::mutex> lock( m_mutex );
    m_stopping = true;
    m_ready.notify_one();
    if ( !m_drained.wait_until( lock, deadline,
                                [this]() { return m_reaperExited; } ) )
        return false;
    lock.unlock();
    if ( m_reaper.joinable() )
        m_reaper.join();
    return true;
}

} // namespace sicnu::app
