// gpu_plane.cpp — see gpu_plane.h for the contract.
#include "gpu_plane.h"

#include <algorithm>
#include <atomic>
#include <limits>

namespace sicnu::runtime::gpu
{
namespace
{
constexpr size_t kMaxSessionsPerDevice = 4; // per-device warm+held session bound (see header)

std::string makeSessionId()
{
    static std::atomic<unsigned long long> counter{ 0 };
    return "session-" + std::to_string( counter.fetch_add( 1 ) + 1 );
}

/// Saturating VRAM sum: the ledger must never wrap (a wrapped `used` reads as
/// free capacity and admits requests that cannot be represented). Saturation
/// only ever reads as "full", which every admission check below refuses.
size_t saturatingAddMb( size_t a, size_t b )
{
    constexpr size_t kMax = std::numeric_limits<size_t>::max();
    return a > kMax - b ? kMax : a + b;
}

/// Overflow-free form of `used + mb <= budget` (the pool's admission test).
/// `budget == 0` disables pool accounting — the backend seam owns refusal
/// there, exactly as before. A request larger than the whole budget (e.g.
/// SIZE_MAX against 100 MiB) is inadmissible BEFORE the backend is called:
/// the pool never hands an unrepresentable footprint downstream and never
/// relies on the backend to patch pool arithmetic.
bool admissionFits( size_t used, size_t mb, size_t budget )
{
    if ( budget == 0 )
        return true;
    if ( mb > budget || used > budget )
        return false;
    return used <= budget - mb;
}
} // namespace

struct ModelSessionPool::Impl
{
    std::shared_ptr<GpuBackend> backend;
    size_t vramBudgetMb = 0;

    mutable std::mutex mutex;

    struct LiveSession
    {
        std::shared_ptr<ModelSession> session;
        size_t vramMb = 0;
        bool released = false; ///< released = warm for reuse, evictable
    };
    std::vector<LiveSession> sessions;         ///< all live sessions (all devices)
};

ModelSessionPool::ModelSessionPool( std::shared_ptr<GpuBackend> backend,
                                    size_t vramBudgetMbPerDevice )
{
    m_impl = new Impl;
    m_impl->backend = std::move( backend );
    m_impl->vramBudgetMb = vramBudgetMbPerDevice;
}

ModelSessionPool::~ModelSessionPool()
{
    if ( !m_impl )
        return;
    // Same lock discipline as every other method that touches sessions
    // (acquireSession/releaseSession/evictStale — the header promises
    // "Thread-safe."), so a concurrent evictStale cannot freeVram+erase
    // under this walk. The guard's scope ends before delete: unlocking a
    // mutex inside a destroyed Impl would be UB.
    {
        std::lock_guard<std::mutex> lock( m_impl->mutex );
        if ( m_impl->backend )
        {
            // Free all VRAM accounting before teardown.
            for ( const auto &live : m_impl->sessions )
                m_impl->backend->freeVram( live.session->deviceId, live.vramMb );
        }
    }
    delete m_impl;
    m_impl = nullptr;
}

AcquireResult ModelSessionPool::acquireSession( const SessionRequest &request )
{
    AcquireResult result;
    if ( !m_impl )
        return result;

    std::lock_guard<std::mutex> lock( m_impl->mutex );

    // 1) Reuse: identity match ⇒ the loaded model is reused as-is.
    // Honor an explicit device pin: an operator that requested cuda:1 must
    // not silently receive a warm session on cuda:0 (#1094).
    for ( auto &live : m_impl->sessions )
    {
        if ( live.session->model.modelId != request.model.modelId )
            continue;
        if ( live.session->model.signature != request.model.signature )
            continue; // stale — evictStale handles recycling
        if ( live.session->model.modelPath != request.model.modelPath )
            continue; // same logical name/signature at another path is another identity
        if ( request.deviceId >= 0 && live.session->deviceId != request.deviceId )
            continue;
        live.released = false;
        live.session->useCount += 1;
        // Typed honesty: Acquired promises the PREFERRED footprint. A warm
        // session granted a smaller footprint than the request's preferred
        // size is a reduced grant and must read as such.
        result.outcome = live.session->grantedVramMb >= request.vramMb
                             ? AcquireOutcome::Acquired
                             : AcquireOutcome::AcquiredReduced;
        result.session = live.session;
        return result;
    }

    // 2) Device selection. A null backend is "no device", not a crash —
    // the constructor accepts an empty shared_ptr (tests, CPU-only hosts).
    if ( !m_impl->backend )
    {
        result.outcome = AcquireOutcome::NoDevice;
        return result;
    }
    auto devices = m_impl->backend->enumerate();
    if ( request.model.modelId.empty() || devices.empty() )
    {
        result.outcome = AcquireOutcome::NoDevice;
        return result;
    }
    int deviceId = request.deviceId;
    if ( deviceId >= 0 )
    {
        const bool exists = std::any_of( devices.begin(), devices.end(),
                                         [&]( const DeviceInfo &d ) {
                                             return d.deviceId == deviceId && d.available;
                                         } );
        if ( !exists )
        {
            result.outcome = AcquireOutcome::NoDevice;
            return result;
        }
    }
    else
    {
        for ( const auto &device : devices )
        {
            if ( device.available )
            {
                deviceId = device.deviceId;
                break;
            }
        }
        if ( deviceId < 0 )
        {
            result.outcome = AcquireOutcome::NoDevice;
            return result;
        }
    }

    // 3) OOM ladder: preferred size, then the reduction steps, then CPU.
    size_t used = 0;
    for ( const auto &live : m_impl->sessions )
        if ( live.session->deviceId == deviceId )
            used = saturatingAddMb( used, live.vramMb );

    std::vector<size_t> ladder;
    if ( request.vramMb > 0 )
        ladder.push_back( request.vramMb );
    for ( size_t step : request.reducedVramMb )
        if ( step > 0 )
            ladder.push_back( step );

    auto evictWarmSessions = [&]( size_t neededVramMb ) {
        bool freed = false;
        for ( auto it = m_impl->sessions.begin(); it != m_impl->sessions.end(); )
        {
            if ( it->session->deviceId == deviceId && it->released && it->session.use_count() == 1 )
            {
                m_impl->backend->freeVram( deviceId, it->vramMb );
                used = used >= it->vramMb ? used - it->vramMb : 0;
                it = m_impl->sessions.erase( it );
                freed = true;
                // Same early-exit condition as before this fix (the budget
                // test is now overflow-free): only a POSITIVE budget can
                // judge "enough was freed"; budget == 0 keeps sweeping every
                // warm session, exactly as the historical ladder did.
                if ( neededVramMb > 0 && m_impl->vramBudgetMb > 0
                     && admissionFits( used, neededVramMb, m_impl->vramBudgetMb ) )
                    break;
            }
            else
            {
                ++it;
            }
        }
        return freed;
    };

    // Per-device warm-session bound: a secondary fairness guard behind the
    // VRAM budget (which is the primary limiter). Only when budget would
    // still admit a model do we stop the 5th warm session from loading.
    size_t deviceSessionCount =
        std::count_if( m_impl->sessions.begin(), m_impl->sessions.end(),
                       [&]( const Impl::LiveSession &live ) {
                           return live.session->deviceId == deviceId;
                       } );

    if ( deviceSessionCount >= kMaxSessionsPerDevice && !ladder.empty() )
    {
        // Warm sessions keep their slot: recycling is evictStale's job, not a
        // silent bypass of the fairness bound.
        result.outcome = AcquireOutcome::Busy;
        return result;
    }

    for ( size_t mb : ladder )
    {
        if ( !admissionFits( used, mb, m_impl->vramBudgetMb ) )
        {
            evictWarmSessions( mb );
            if ( !admissionFits( used, mb, m_impl->vramBudgetMb ) )
                continue;
        }
        if ( !m_impl->backend->allocateVram( deviceId, mb ) )
        {
            if ( evictWarmSessions( mb ) && m_impl->backend->allocateVram( deviceId, mb ) )
            {
                // Allocated after evicting warm sessions
            }
            else
            {
                continue;
            }
        }
        // EN-21-F21: the reservation is committed — bookkeeping allocations
        // below (make_shared / push_back) must not strand it. The guard frees
        // the reservation on any unwind; it disarms once the session is
        // safely parked in the vector.
        struct VramRollback
        {
            GpuBackend *backend;
            int deviceId;
            size_t mb;
            bool armed = true;
            ~VramRollback() { if ( armed ) backend->freeVram( deviceId, mb ); }
        } rollback{ m_impl->backend.get(), deviceId, mb };

        auto session = std::make_shared<ModelSession>();
        session->sessionId = makeSessionId();
        session->model = request.model;
        session->grantedVramMb = mb;
        session->deviceId = deviceId;
        session->useCount = 1;
        m_impl->sessions.push_back( Impl::LiveSession{ session, mb, false } );
        rollback.armed = false;
        result.outcome = mb == request.vramMb ? AcquireOutcome::Acquired
                                              : AcquireOutcome::AcquiredReduced;
        result.session = session;
        return result;
    }

    // Nothing fit: CPU fallback.
    result.outcome = AcquireOutcome::CpuFallback;
    return result;
}

void ModelSessionPool::releaseSession( const std::string &sessionId )
{
    if ( !m_impl )
        return;
    std::lock_guard<std::mutex> lock( m_impl->mutex );
    for ( auto &live : m_impl->sessions )
    {
        if ( live.session->sessionId == sessionId )
        {
            live.released = true; // stays warm for reuse until evicted
            return;
        }
    }
}

size_t ModelSessionPool::liveSessionCount() const
{
    if ( !m_impl )
        return 0;
    std::lock_guard<std::mutex> lock( m_impl->mutex );
    return m_impl->sessions.size();
}

size_t ModelSessionPool::usedVramMb( int deviceId ) const
{
    if ( !m_impl )
        return 0;
    std::lock_guard<std::mutex> lock( m_impl->mutex );
    size_t used = 0;
    for ( const auto &live : m_impl->sessions )
        if ( live.session->deviceId == deviceId )
            used = saturatingAddMb( used, live.vramMb );
    return used;
}

std::vector<DeviceInfo> ModelSessionPool::devices() const
{
    if ( !m_impl || !m_impl->backend )
        return {};
    return m_impl->backend->enumerate();
}

void ModelSessionPool::evictStale( const std::string &modelId,
                                   const std::string &currentSignature )
{
    if ( !m_impl )
        return;
    std::lock_guard<std::mutex> lock( m_impl->mutex );
    for ( auto it = m_impl->sessions.begin(); it != m_impl->sessions.end(); )
    {
        // Only WARM (released) sessions with no external shared_ptr holders
        // may be recycled: freeing VRAM under a session another operator is
        // still using (released=true after one sharer returned, use_count>1
        // while another still holds the session) would pull device memory
        // out from under a live inference (#1094). use_count()==1 means only
        // the pool's LiveSession copy remains.
        if ( it->session->model.modelId == modelId
             && it->session->model.signature != currentSignature && it->released
             && it->session.use_count() == 1 )
        {
            if ( m_impl->backend )
                m_impl->backend->freeVram( it->session->deviceId, it->vramMb );
            it = m_impl->sessions.erase( it );
        }
        else
        {
            ++it;
        }
    }
}

} // namespace sicnu::runtime::gpu
