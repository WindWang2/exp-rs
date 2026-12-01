#pragma once

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <deque>
#include <mutex>
#include <thread>

namespace sicnu::app
{

/// Process-wide owner for studio workers that outlive their dock. A single
/// joinable reaper joins workers off the GUI thread; no worker is detached.
/// drain() is safe to retry after a deadline and does not stop registration.
class StudyThreadRegistry
{
  public:
    static StudyThreadRegistry &instance();

    /// Transfer ownership on success. On failure the caller's joinable thread
    /// is untouched, so refusing shutdown cannot trigger std::terminate in a
    /// by-value parameter destructor before the caller can fail closed.
    bool retire( std::thread &thread );

    /// Workers queued or currently being joined (never the reaper itself).
    std::size_t pendingCount() const;

    /// Wait up to timeout for every transferred worker to finish AND be joined.
    bool drain( std::chrono::milliseconds timeout );

    /// After a successful drain, stop and join the reaper. Idempotent.
    bool shutdown( std::chrono::milliseconds timeout );

    StudyThreadRegistry( const StudyThreadRegistry & ) = delete;
    StudyThreadRegistry &operator=( const StudyThreadRegistry & ) = delete;

  private:
    StudyThreadRegistry();
    ~StudyThreadRegistry();

    struct Entry
    {
        std::thread thread;
    };

    mutable std::mutex m_mutex;
    std::condition_variable m_ready;
    std::condition_variable m_drained;
    std::deque<Entry> m_queue;
    std::size_t m_active = 0;
    bool m_stopping = false;
    bool m_reaperExited = false;
    std::thread m_reaper;
};

} // namespace sicnu::app
