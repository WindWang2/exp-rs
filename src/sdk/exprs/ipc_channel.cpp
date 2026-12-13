/***************************************************************************
 * exprs/ipc_channel.cpp
 ***************************************************************************/
#include "exprs/ipc_channel.h"

#include <cstdio>
#include <stdexcept>

namespace exprs {

namespace {

/// Monotonic ceiling: never raises @p atomic above its current value.
void lowerAtomicCap( std::atomic<uint32_t> &atomic, uint32_t maxFrameBytes )
{
    uint32_t current = atomic.load();
    while ( maxFrameBytes < current
            && !atomic.compare_exchange_weak( current, maxFrameBytes ) )
    {
    }
}

} // namespace

IpcChannel::IpcChannel( std::unique_ptr<IIpcStream> stream )
    : IpcChannel( std::move( stream ), Options{} )
{
}

IpcChannel::IpcChannel( std::unique_ptr<IIpcStream> stream, Options options )
    : mStream( std::move( stream ) ), mOptions( options ),
      mMaxSendFrameBytes( options.frameLimits.maxFrameBytes ),
      mMaxRecvFrameBytes( options.frameLimits.maxFrameBytes )
{
    mReader = std::thread( [this] { readerLoop(); } );
}

IpcChannel::~IpcChannel()
{
    close();
}

std::string IpcChannel::Outcome::statusCode() const
{
    switch ( status )
    {
    case Status::Ok:
        return "";
    case Status::Error:
        return error.code;
    case Status::Timeout:
        return "E6004";
    case Status::Cancelled:
        return "E6009";
    case Status::ChannelClosed:
        return "E6005";
    case Status::ProtocolError:
        // Typed protocol failures: the frame-cap violation (E6003) is
        // distinct from a malformed envelope (E6002); report the real code
        // instead of collapsing both into E6002.
        return error.code == "E6003" ? "E6003" : "E6002";
    }
    return "E6002";
}

void IpcChannel::close() noexcept
{
    {
        std::lock_guard<std::mutex> lock( mMutex );
        closeLocked();
    }
    // Reap the reader outside the state lock: it may be waiting for mMutex
    // on its way out, and joining under the lock would deadlock. The reader
    // never calls close() itself, so this cannot self-join.
    // The joinable()/join() pair runs under mJoinMutex: two concurrent
    // closers (e.g. the kill ladder racing confirm-death on a crashed
    // worker) must not both pass joinable() and double-join — the second
    // join() throws std::system_error(errc::no_such_process), which is how
    // an untyped "no such process" escaped killProcess during the
    // timeout+crash+cancel stress. Serializing also preserves the contract
    // for EVERY caller: when close() returns, the reader has been reaped.
    try
    {
        std::lock_guard<std::mutex> joinLock( mJoinMutex );
        if ( mReader.joinable() && mReader.get_id() != std::this_thread::get_id() )
            mReader.join();
    }
    catch ( ... )
    {
        // noexcept boundary: a teardown path must never throw (the
        // destructor calls this; killProcess runs inside request paths that
        // report typed outcomes). Unreachable under mJoinMutex in practice,
        // but if a join ever did fail the reader must not stay joinable —
        // ~thread() on a joinable thread is std::terminate. Detach: the
        // reader exits on its own once the stream is closed.
        if ( mReader.joinable() )
            mReader.detach();
    }
}

void IpcChannel::closeLocked()
{
    if ( mClosed )
        return;
    mClosed = true;
    if ( mStream )
        mStream->close();
    mResponseCv.notify_all();
    mRequestCv.notify_all();
    // Wake readers parked on the event-drain ordering gate and registration
    // attempts waiting behind a drain: both must observe the closure.
    mEventOrderCv.notify_all();
}

bool IpcChannel::isOpen() const
{
    return !mClosed;
}

std::string IpcChannel::protocolFailure() const
{
    std::lock_guard<std::mutex> lock( mMutex );
    return mProtocolFailure;
}

void IpcChannel::setPeerProtocol( int major, int minor )
{
    // Relaxed stores suffice: the values are written once and read as
    // standalone diagnostics (see the accessors' comment).
    mPeerMajor.store( major, std::memory_order_relaxed );
    mPeerMinor.store( minor, std::memory_order_relaxed );
}

void IpcChannel::lowerFrameCap( uint32_t maxFrameBytes )
{
    lowerAtomicCap( mMaxSendFrameBytes, maxFrameBytes );
    lowerAtomicCap( mMaxRecvFrameBytes, maxFrameBytes );
}

void IpcChannel::setDirectionalFrameCaps( uint32_t maxSendBytes, uint32_t maxRecvBytes )
{
    // 0 means "leave this direction unchanged" (it still carries whatever
    // bound it already had — the shared default or a previously lowered
    // cap). A literal cap of 0 would block every frame, which no
    // negotiation ever asks for.
    if ( maxSendBytes > 0 )
        lowerAtomicCap( mMaxSendFrameBytes, maxSendBytes );
    if ( maxRecvBytes > 0 )
        lowerAtomicCap( mMaxRecvFrameBytes, maxRecvBytes );
}

bool IpcChannel::sendEnvelope( const Ipc::Envelope &envelope, std::string &error,
                               std::string *failureCode )
{
    if ( mClosed )
    {
        error = "channel closed";
        if ( failureCode )
            *failureCode = "E6005";
        return false;
    }
    const Json::Value json = Ipc::encodeEnvelope( envelope );
    std::lock_guard<std::mutex> lock( mWriteMutex );
    IpcFrameLimits limits;
    limits.maxFrameBytes = mMaxSendFrameBytes.load();
    std::string frameFailureCode;
    if ( !IpcFrame::writeJson( *mStream, json, limits, error, &frameFailureCode ) )
    {
        // A write failure means the peer is gone or the frame is too large
        // for the cap: both end the channel. The typed code comes from the
        // frame writer (E6003 for a cap violation) so a caller that refused
        // to SEND an oversized frame reports E6003, not the generic E6002 —
        // classified on the code, never on the prose (#1459 lesson).
        if ( failureCode )
            *failureCode = frameFailureCode.empty() ? "E6005" : frameFailureCode;
        std::lock_guard<std::mutex> stateLock( mMutex );
        if ( mProtocolFailure.empty() )
            mProtocolFailure = error;
        closeLocked();
        return false;
    }
    if ( failureCode )
        *failureCode = "";
    return true;
}

IpcChannel::Outcome IpcChannel::request( const std::string &method, const Json::Value &params,
                                         int deadlineMs, const CancelPredicate &cancelPredicate,
                                         const ProgressSink &progressSink )
{
    Outcome outcome;
    if ( method.empty() )
    {
        outcome.status = Outcome::Status::ProtocolError;
        outcome.error.code = "E6002";
        outcome.error.message = "request envelope without method (E6002)";
        return outcome;
    }

    if ( mClosed )
    {
        outcome.status = Outcome::Status::ChannelClosed;
        outcome.error.code = "E6005";
        outcome.error.message = "channel closed before the request was sent";
        return outcome;
    }

    // The decoder refuses scalar request params as a protocol error. Check
    // the same contract locally BEFORE writing a frame: one malformed call
    // must fail this request typed, not poison the whole peer channel.
    if ( !params.isNull() && !params.isObject() )
    {
        outcome.status = Outcome::Status::ProtocolError;
        outcome.error.code = "E6002";
        outcome.error.message = "request params must be an object or null (E6002)";
        return outcome;
    }

    long long id;
    {
        std::lock_guard<std::mutex> lock( mMutex );
        id = mNextId++;
        Pending &pending = mPending[ id ];
        pending.progress = progressSink;
    }

    Ipc::Envelope envelope;
    envelope.type = Ipc::MessageType::Request;
    envelope.id = id;
    envelope.method = method;
    envelope.params = params;
    envelope.deadlineMs = deadlineMs;

    std::string writeError;
    std::string writeCode;
    if ( !sendEnvelope( envelope, writeError, &writeCode ) )
    {
        std::lock_guard<std::mutex> lock( mMutex );
        mPending.erase( id );
        // Keep the typed distinction the frame layer reported: a dead peer
        // is ChannelClosed/E6005 (restartable), a frame-cap refusal is a
        // protocol violation/E6003, anything else stays generic E6002.
        if ( writeCode == "E6005" )
        {
            outcome.status = Outcome::Status::ChannelClosed;
            outcome.error.code = "E6005";
        }
        else
        {
            outcome.status = Outcome::Status::ProtocolError;
            outcome.error.code = writeCode == "E6003" ? "E6003" : "E6002";
        }
        outcome.error.message = writeError;
        return outcome;
    }

    // Well-behaved plugins answer fast, but the deadline is enforced
    // locally regardless: a hung worker must fail typed, not forever.
    using Clock = std::chrono::steady_clock;
    const Clock::time_point deadline =
        Clock::now() + std::chrono::milliseconds( deadlineMs > 0 ? deadlineMs : 60000 );
    bool cancelled = false;
    bool timedOut = false;

    {
        std::unique_lock<std::mutex> lock( mMutex );
        for ( ;; )
        {
            auto it = mPending.find( id );
            if ( it == mPending.end() )
            {
                // Nobody will answer this id anymore (close/protocol fail).
                outcome.status = Outcome::Status::ChannelClosed;
                outcome.error.code = "E6005";
                outcome.error.message = "channel closed while the request was in flight";
                break;
            }
            if ( it->second.done )
            {
                outcome = it->second.outcome;
                mPending.erase( it );
                break;
            }
            if ( cancelPredicate )
            {
                // Invoke the predicate with the state lock RELEASED: a
                // predicate may call back into the channel (close(),
                // protocolFailure(), nextRequest(), ... all take mMutex),
                // and the non-recursive mutex would self-deadlock.
                lock.unlock();
                bool stop = false;
                try
                {
                    stop = cancelPredicate();
                }
                catch ( ... )
                {
                    // A predicate that throws (it runs caller-supplied,
                    // potentially plugin-side code) must not strand this id:
                    // every other exit erases the entry (answer/timeout/
                    // close), so without this the Pending would leak for the
                    // channel's lifetime. Reclaim it before the exception
                    // escapes — the session layer's noexcept boundary still
                    // types the throw as E6005.
                    lock.lock();
                    mPending.erase( id );
                    throw;
                }
                lock.lock();
                // The predicate ran with the mutex released; a response may
                // have arrived in that window. Re-find and consume it before
                // cancellation/deadline ordering so a completed request is
                // never discarded as a Timeout/Cancelled race artifact.
                it = mPending.find( id );
                if ( it == mPending.end() )
                {
                    outcome.status = Outcome::Status::ChannelClosed;
                    outcome.error.code = "E6005";
                    outcome.error.message = "channel closed while the request was in flight";
                    break;
                }
                if ( it->second.done )
                {
                    outcome = it->second.outcome;
                    mPending.erase( it );
                    break;
                }
                if ( stop )
                {
                    cancelled = true;
                    break;
                }
            }
            if ( Clock::now() >= deadline )
            {
                mPending.erase( it );
                outcome.status = Outcome::Status::Timeout;
                outcome.error.code = "E6004";
                outcome.error.message = "request deadline of " + std::to_string( deadlineMs )
                                        + " ms passed without a response";
                timedOut = true;
                break;
            }
            const auto slice = std::chrono::milliseconds( mOptions.cancelPollMs );
            mResponseCv.wait_for( lock, slice );
        }
    }

    if ( timedOut )
    {
        // Protocol 1.1: the deadline only fails the LOCAL wait, but the
        // peer must still be told to stop work on THIS id (per-id cancel;
        // peers in flight are untouched). Kill escalation stays at the
        // session layer, which owns the process.
        cancel( id );
    }

    if ( cancelled )
    {
        // Tell the peer to stop, then give it one short window to finish
        // anyway (a completed execution is a better answer than a typed
        // cancellation). Whatever survives this window is discarded and the
        // caller gets Cancelled; kill escalation is the session's job.
        cancel( id );
        std::unique_lock<std::mutex> lock( mMutex );
        const bool finished = mResponseCv.wait_for(
            lock, std::chrono::milliseconds( mOptions.cancelPollMs ), [&] {
                auto it2 = mPending.find( id );
                return mClosed || ( it2 != mPending.end() && it2->second.done );
            } );
        auto it2 = mPending.find( id );
        if ( finished && it2 != mPending.end() && it2->second.done )
        {
            outcome = it2->second.outcome;
            mPending.erase( it2 );
        }
        else
        {
            if ( it2 != mPending.end() )
                mPending.erase( it2 );
            if ( mClosed )
            {
                outcome.status = Outcome::Status::ChannelClosed;
                outcome.error.code = "E6005";
                outcome.error.message = "channel closed while the request was in flight";
            }
            else
            {
                outcome.status = Outcome::Status::Cancelled;
                outcome.error.code = "E6009";
                outcome.error.message = "request cancelled by the caller";
            }
        }
    }
    return outcome;
}

void IpcChannel::cancel( long long id )
{
    Ipc::Envelope envelope;
    envelope.type = Ipc::MessageType::Cancel;
    envelope.id = id;
    std::string error;
    sendEnvelope( envelope, error );
}

void IpcChannel::cancelAll()
{
    Ipc::Envelope envelope;
    envelope.type = Ipc::MessageType::Cancel;
    envelope.id = -1;
    std::string error;
    sendEnvelope( envelope, error );
}

bool IpcChannel::nextRequest( Ipc::Envelope &request, int timeoutMs )
{
    std::unique_lock<std::mutex> lock( mMutex );
    if ( mIncomingRequests.empty() && !mClosed )
    {
        mRequestCv.wait_for( lock, std::chrono::milliseconds( timeoutMs ) );
    }
    if ( !mIncomingRequests.empty() )
    {
        request = std::move( mIncomingRequests.front() );
        mIncomingRequests.pop_front();
        return true;
    }
    return false;
}

bool IpcChannel::sendResponse( long long id, const Json::Value &result, std::string &error )
{
    Ipc::Envelope envelope;
    envelope.type = Ipc::MessageType::Response;
    envelope.id = id;
    envelope.ok = true;
    envelope.result = result;
    return sendEnvelope( envelope, error );
}

bool IpcChannel::sendError( long long id, const IpcError &error )
{
    Ipc::Envelope envelope = Ipc::makeErrorResponse( id, error.code, error.message,
                                                     error.retryable, error.data );
    std::string writeError;
    return sendEnvelope( envelope, writeError );
}

bool IpcChannel::sendProgress( long long id, double value, const std::string &message )
{
    Ipc::Envelope envelope;
    envelope.type = Ipc::MessageType::Progress;
    envelope.id = id;
    envelope.progress = value;
    envelope.message = message;
    std::string error;
    return sendEnvelope( envelope, error );
}

bool IpcChannel::sendEvent( const std::string &event, const Json::Value &params )
{
    Ipc::Envelope envelope;
    envelope.type = Ipc::MessageType::Event;
    envelope.method = event;
    envelope.params = params;
    std::string error;
    return sendEnvelope( envelope, error );
}

void IpcChannel::setEventSink( std::function<void( const Ipc::Envelope & )> sink )
{
    // Events arriving before a sink is installed are QUEUED and replayed
    // here: the worker.hello handshake races the launcher's registration
    // (the reader thread starts in the channel constructor). The replay
    // runs OUTSIDE the state lock — a sink that re-enters channel APIs
    // (close(), protocolFailure(), request()) used to self-deadlock on the
    // non-recursive mMutex (PR #1469 review). Ordering is preserved by
    // EventDeliveryPhase::Draining instead of the lock: while the replay
    // is in flight the reader parks newer events on mEventOrderCv, so the
    // queued worker.hello still reaches the sink first (#1449).
    std::vector<Ipc::Envelope> pending;
    {
        std::unique_lock<std::mutex> lock( mMutex );
        if ( mEventDeliveryPhase == EventDeliveryPhase::Draining
             && mEventDrainOwner == std::this_thread::get_id() )
        {
        // Re-entrant registration from inside a replay callback: this
        // thread IS the drain, so waiting for it to finish would
        // self-deadlock. The call is REFUSED SILENTLY — no state changes, so
        // the outer drain's ordering stays intact and the events keep
        // flowing to the sink that is still replaying. That includes
        // setEventSink(nullptr) from inside the callback: deregistration
        // takes effect only after the drain ends (hosts register once per
        // channel before traffic, so no production caller relies on it).
        return;
    }
    // A registration from another thread serializes behind an in-flight
    // drain, so the queued events are never split between two sinks.
        mEventOrderCv.wait( lock, [&] {
            return mEventDeliveryPhase != EventDeliveryPhase::Draining || mClosed.load();
        } );
        mEventSink = sink;
        pending.swap( mPendingEvents );
        if ( pending.empty() )
        {
            mEventDeliveryPhase = EventDeliveryPhase::Live;
            mEventOrderCv.notify_all();
            return;
        }
        mEventDeliveryPhase = EventDeliveryPhase::Draining;
        mEventDrainOwner = std::this_thread::get_id();
    }
    try
    {
        for ( const Ipc::Envelope &event : pending )
        {
            if ( sink ) // a null sink deregisters: queued events are dropped
                sink( event );
        }
    }
    catch ( ... )
    {
        // A throwing sink must not strand the reader in the Draining wait
        // forever: publish Live, then propagate exactly like the old
        // under-lock replay did (out of setEventSink, sink stays installed).
        {
            std::lock_guard<std::mutex> lock( mMutex );
            mEventDeliveryPhase = EventDeliveryPhase::Live;
            mEventDrainOwner = std::thread::id{};
        }
        mEventOrderCv.notify_all();
        throw;
    }
    {
        std::lock_guard<std::mutex> lock( mMutex );
        mEventDeliveryPhase = EventDeliveryPhase::Live;
        mEventDrainOwner = std::thread::id{};
    }
    mEventOrderCv.notify_all();
}

void IpcChannel::setCancelSink( std::function<void( long long )> sink )
{
    std::lock_guard<std::mutex> lock( mMutex );
    mCancelSink = std::move( sink );
}

void IpcChannel::failAllPending( Outcome::Status status, const std::string &code,
                                 const std::string &message )
{
    std::lock_guard<std::mutex> lock( mMutex );
    for ( auto &[ id, pending ] : mPending )
    {
        if ( !pending.done )
        {
            pending.done = true;
            pending.outcome.status = status;
            pending.outcome.error.code = code;
            pending.outcome.error.message = message;
        }
    }
    mResponseCv.notify_all();
    mRequestCv.notify_all();
}

void IpcChannel::handleFrame( const std::string &payload )
{
    Ipc::Envelope envelope;
    std::string error;
    if ( !Ipc::decodeEnvelopePayload( payload, envelope, error ) )
    {
        {
            std::lock_guard<std::mutex> lock( mMutex );
            if ( mProtocolFailure.empty() )
                mProtocolFailure = error;
            closeLocked();
        }
        failAllPending( Outcome::Status::ProtocolError, "E6002", error );
        return;
    }

    switch ( envelope.type )
    {
    case Ipc::MessageType::Response:
    {
        std::lock_guard<std::mutex> lock( mMutex );
        auto it = mPending.find( envelope.id );
        if ( it == mPending.end() )
            return; // late answer to an already-failed request: ignore
        Pending &pending = it->second;
        pending.done = true;
        if ( envelope.ok )
        {
            pending.outcome.status = Outcome::Status::Ok;
            pending.outcome.result = envelope.result;
        }
        else
        {
            pending.outcome.status = Outcome::Status::Error;
            pending.outcome.error = envelope.error;
        }
        mResponseCv.notify_all();
        break;
    }
    case Ipc::MessageType::Progress:
    {
        ProgressSink sink;
        {
            std::lock_guard<std::mutex> lock( mMutex );
            auto it = mPending.find( envelope.id );
            if ( it == mPending.end() )
                return;
            sink = it->second.progress;
        }
        if ( sink )
            sink( envelope.progress, envelope.message );
        break;
    }
    case Ipc::MessageType::Request:
    {
        bool overflow = false;
        long long reqId = envelope.id;
        {
            std::lock_guard<std::mutex> lock( mMutex );
            if ( mIncomingRequests.size() >= mOptions.maxQueuedRequests )
            {
                overflow = true;
                mDroppedRequests.fetch_add( 1, std::memory_order_relaxed );
            }
            else
            {
                mIncomingRequests.push_back( std::move( envelope ) );
                mRequestCv.notify_all();
            }
        }
        if ( overflow )
        {
            IpcError err;
            err.code = "E6008";
            err.message = "request queue capacity exceeded (backpressure)";
            err.retryable = true;
            sendError( reqId, err );
        }
        break;
    }
    case Ipc::MessageType::Cancel:
    {
        // Worker side: surface the cancel to the dispatch loop, which owns
        // the cooperative-cancel wiring for its in-flight executions.
        std::function<void( long long )> sink;
        {
            std::lock_guard<std::mutex> lock( mMutex );
            sink = mCancelSink;
        }
        if ( sink )
            sink( envelope.id );
        break;
    }
    case Ipc::MessageType::Event:
    {
        std::function<void( const Ipc::Envelope & )> sink;
        {
            std::unique_lock<std::mutex> lock( mMutex );
            sink = mEventSink;
            if ( !sink )
            {
                // Bounded queue (protocol 1.1): a peer that floods events
                // before a sink is installed cannot exhaust host memory.
                // OLDEST events survive (worker.hello is queued first), the
                // newest are dropped and counted.
                if ( mPendingEvents.size() >= mOptions.maxQueuedEvents )
                {
                    mDroppedEvents.fetch_add( 1 );
                    return;
                }
                mPendingEvents.push_back( std::move( envelope ) );
                return;
            }
            // Park this event while a pre-sink replay is draining: the
            // queued worker.hello must reach the sink first (#1449). The
            // cv wait releases mMutex, and close() during a drain wakes us
            // through closeLocked()'s notify.
            mEventOrderCv.wait( lock, [&] {
                return mEventDeliveryPhase != EventDeliveryPhase::Draining
                       || mClosed.load();
            } );
            if ( mClosed )
                return;
            // NOTE (R9 review): `sink` was copied before the wait. A SECOND
            // setEventSink that lands inside that window takes over the
            // delivery seam, and this event still goes to the snapshot we
            // copied — the new sink never sees it (it is neither queued nor
            // replayed). That stale-delivery window is pre-existing (the old
            // under-lock replay had the same copy-then-call shape) and only
            // reachable by registering twice; the single-registration
            // contract (plugin_host_session registers once per channel) is
            // unaffected. Re-validating mEventSink == sink here would add a
            // lock round-trip to every live event for a case no caller hits.
        }
        sink( envelope );
        break;
    }
    }
}

void IpcChannel::readerLoop()
{
    // Bytes of a frame consumed across reader attempts: on a Timeout the next
    // read() resumes the SAME frame instead of re-reading mid-payload bytes
    // as a fresh length prefix (framing desync — spurious E6003 teardown of
    // a slow-but-valid frame). Every non-Timeout status tears the channel
    // down or delivers the frame, so this buffer never survives those.
    std::string partialFrame;
    for ( ;; )
    {
        if ( mClosed )
            break;
        std::string payload;
        std::string error;
        IpcFrameLimits limits;
        limits.maxFrameBytes = mMaxRecvFrameBytes.load();
        const IpcFrame::ReadStatus status =
            IpcFrame::read( *mStream, payload, limits, 200, error, &partialFrame );
        if ( status == IpcFrame::ReadStatus::Timeout )
            continue;
        if ( status == IpcFrame::ReadStatus::Eof )
        {
            failAllPending( Outcome::Status::ChannelClosed, "E6005",
                            "peer closed the channel" );
            std::lock_guard<std::mutex> lock( mMutex );
            closeLocked();
            break;
        }
        if ( status == IpcFrame::ReadStatus::Error )
        {
            failAllPending( Outcome::Status::ChannelClosed, "E6005",
                            error.empty() ? "stream failure" : error );
            std::lock_guard<std::mutex> lock( mMutex );
            closeLocked();
            break;
        }
        if ( status == IpcFrame::ReadStatus::TooLarge )
        {
            // Hexdump the stream head: a bogus length means framing desynced
            // or a peer wrote unframed bytes — the dump says which.
            std::string head;
            const size_t dumpLen = payload.size() < 32 ? payload.size() : 32;
            for ( size_t i = 0; i < dumpLen; ++i )
            {
                char byte[ 4 ];
                std::snprintf( byte, sizeof( byte ), "%02x ",
                               static_cast<unsigned char>( payload[ i ] ) );
                head += byte;
            }
            std::string detailed = error + "; stream head: " + head;
            {
                std::lock_guard<std::mutex> lock( mMutex );
                if ( mProtocolFailure.empty() )
                    mProtocolFailure = detailed;
                closeLocked();
            }
            failAllPending( Outcome::Status::ProtocolError, "E6003", detailed );
            break;
        }
        try
        {
            handleFrame( payload );
        }
        catch ( const std::exception &exception )
        {
            // A malformed peer frame must never kill the reader thread
            // (uncaught -> terminate -> host dies). Record, close, fail
            // pending typed - the protocol-error contract.
            std::string failure = std::string( "reader exception: " ) + exception.what();
            {
                std::lock_guard<std::mutex> lock( mMutex );
                if ( mProtocolFailure.empty() )
                    mProtocolFailure = failure;
                closeLocked();
            }
            failAllPending( Outcome::Status::ProtocolError, "E6002", failure );
            break;
        }
        if ( mClosed )
            break;
    }
}

} // namespace exprs
