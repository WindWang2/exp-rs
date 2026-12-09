// chunk_graph.cpp — Multi-input tile DAG runner (see chunk_graph.h).
#include "chunk_graph.h"

#include "runtime/observability/fault_point.h"

#include <utility>

namespace sicnu::runtime::chunk
{

namespace
{
/// True when the cooperative cancel flag is set (null flag = never).
bool flagCancelled( const std::atomic<bool> *flag )
{
    return flag && flag->load( std::memory_order_relaxed );
}

/// Typed node-id gate for every topology entry point (R35-T04 WP05): the
/// addJoin checks were already runtime-typed (#1743/RIO-1+3), but
/// addStage/addSink/queueFor still relied on asserts — compiled out of
/// NDEBUG, an unchecked id indexes m_nodes out of bounds at run time.
void requireLiveNodeId( ChunkGraph::NodeId id, size_t nodeCount, const char *what )
{
    if ( id < 0 || id >= static_cast<ChunkGraph::NodeId>( nodeCount ) )
        throw std::logic_error( std::string( "chunk graph: " ) + what + " input id "
                                + std::to_string( id ) + " is not a live node" );
}
} // namespace

ChunkGraph::ChunkGraph( Config config ) : m_config( config ) {}

ChunkGraph::~ChunkGraph()
{
    // run() joins its threads; a graph destroyed mid-run is a caller bug —
    // detach nothing, cancel and join defensively instead.
    if ( !m_threads.empty() )
    {
        fail( std::exception_ptr() );
        for ( auto &thread : m_threads )
            if ( thread.joinable() )
                thread.join();
    }
}

ChunkGraph::NodeId ChunkGraph::addSource( SourceFn fn )
{
    if ( !fn )
        throw std::logic_error( "chunk graph: addSource requires a source function" );
    Node node;
    node.kind = Node::Kind::Source;
    node.source = std::move( fn );
    node.out = std::make_shared<BoundedChunkQueue<TilePayload>>( m_config.queueCapacity );
    m_nodes.push_back( std::move( node ) );
    return static_cast<NodeId>( m_nodes.size() ) - 1;
}

void ChunkGraph::requireFreeConsumerLocked( NodeId input ) const
{
    const auto rejectFanOut = [] {
        throw std::logic_error( "chunk graph: node has more than one consumer (fan-out "
                                "would silently split tiles); use an explicit copy stage" );
    };
    for ( const auto &node : m_nodes )
        for ( const NodeId id : node.inputs )
            if ( id == input )
                rejectFanOut();
    // The sink node is materialized only in run(), so its pending input
    // occupies the single-consumer slot from addSink onward: without this
    // check addSink(x) followed by addStage(x)/addJoin({x}) would still fan
    // the queue out to two poppers (F-A-10).
    if ( input == m_sinkInput )
        rejectFanOut();
}

ChunkGraph::NodeId ChunkGraph::addStage( NodeId input, StageFn fn )
{
    // Typed range check in EVERY build type (WP05): the assert below vanished
    // in NDEBUG and the id flowed unchecked into requireFreeConsumerLocked's
    // caller graph and queueFor at run time.
    requireLiveNodeId( input, m_nodes.size(), "addStage" );
    if ( !fn )
        throw std::logic_error( "chunk graph: addStage requires a stage function" );
    requireFreeConsumerLocked( input );
    Node node;
    node.kind = Node::Kind::Stage;
    node.stage = std::move( fn );
    node.inputs = { input };
    node.out = std::make_shared<BoundedChunkQueue<TilePayload>>( m_config.queueCapacity );
    m_nodes.push_back( std::move( node ) );
    return static_cast<NodeId>( m_nodes.size() ) - 1;
}

ChunkGraph::NodeId ChunkGraph::addJoin( std::vector<NodeId> inputs, JoinFn fn )
{
    // Build-time topology contract (#1743 / RIO-1 + RIO-3): the empty and
    // out-of-range cases are runtime rejections (asserts vanish in NDEBUG
    // and an unchecked id indexes m_nodes out of bounds at run time).
    if ( inputs.empty() )
        throw std::logic_error( "chunk graph: addJoin requires at least one input" );
    if ( !fn )
        throw std::logic_error( "chunk graph: addJoin requires a join function" );
    for ( const NodeId id : inputs )
        requireLiveNodeId( id, m_nodes.size(), "addJoin" );
    // Intra-call duplicates ({A,A}) are invisible to requireFreeConsumerLocked
    // — the join node registers only after this loop — but runJoin pops the
    // SAME queue once per declaration, silently pairing tile k with tile k+1
    // (or tripping a bogus partition mismatch). Same typed failure as every
    // other fan-out; both checks run BEFORE any mutation, so a rejected join
    // leaves every input consumable (strong exception guarantee).
    {
        std::vector<NodeId> sorted = inputs;
        std::sort( sorted.begin(), sorted.end() );
        if ( std::adjacent_find( sorted.begin(), sorted.end() ) != sorted.end() )
            throw std::logic_error( "chunk graph: addJoin received the same input twice "
                                    "(each declaration pops its queue; a duplicate would "
                                    "mis-align join tuples); use an explicit copy source "
                                    "per consumed stream" );
    }
    for ( const NodeId id : inputs )
    {
        requireFreeConsumerLocked( id );
    }
    Node node;
    node.kind = Node::Kind::Join;
    node.join = std::move( fn );
    node.inputs = std::move( inputs );
    node.out = std::make_shared<BoundedChunkQueue<TilePayload>>( m_config.queueCapacity );
    m_nodes.push_back( std::move( node ) );
    return static_cast<NodeId>( m_nodes.size() ) - 1;
}

void ChunkGraph::addSink( NodeId input, SinkFn fn )
{
    requireLiveNodeId( input, m_nodes.size(), "addSink" );
    if ( !fn )
        throw std::logic_error( "chunk graph: addSink requires a sink function" );
    // Same single-consumer guard as addStage/addJoin (F-A-10): the sink edge
    // counts as a consumer from build time, in either build order. Replacing
    // the sink with the SAME input is legal (header contract: "calling twice
    // replaces the sink") — the old edge is dropped, not doubled, so only a
    // different input needs the check.
    if ( input != m_sinkInput )
        requireFreeConsumerLocked( input );
    m_sinkInput = input;
    m_sink = std::move( fn );
}

ChunkGraph::QueuePtr ChunkGraph::queueFor( NodeId id ) const
{
    requireLiveNodeId( id, m_nodes.size(), "queueFor" );
    return m_nodes[static_cast<size_t>( id )].out;
}

bool ChunkGraph::isCancelling() const
{
    if ( flagCancelled( m_cancelFlag ) )
        return true;
    std::lock_guard<std::mutex> lock( m_state.mutex );
    return m_state.cancelling;
}

void ChunkGraph::fail( const std::exception_ptr &error )
{
    std::lock_guard<std::mutex> lock( m_state.mutex );
    if ( error && !m_state.firstError )
        m_state.firstError = error;
    m_state.cancelling = true;
    for ( const auto &node : m_nodes )
        if ( node.out )
            node.out->cancel();
}

bool ChunkGraph::cancelUnwind()
{
    // Cooperative cancel unwinds exactly like a failure: EVERY queue is
    // cancelled so a node parked in pop() wakes and drains, then run()
    // reports ChunkGraphCancelled. Never just close-one-queue — a join
    // waiting on a different input would stay parked (deadlock).
    std::lock_guard<std::mutex> lock( m_state.mutex );
    m_state.cancelled = true;
    m_state.cancelling = true;
    for ( const auto &node : m_nodes )
        if ( node.out )
            node.out->cancel();
    return false;
}

void ChunkGraph::runSource( Node &node )
{
    try
    {
        TilePayload payload;
        while ( !isCancelling() && node.source( payload ) )
        {
            // Same typed contract gate as ChunkPipeline::validateBuffer: a
            // source returning true without a pixel buffer is a producer
            // contract breach — a typed error, never a null dereference.
            // WP01: shape-validated first; the count is the checked variant
            // (a wrapped product cannot gate a buffer size).
            validateTileSpec( payload.spec, "chunk graph source" );
            const size_t expected = payload.spec.bufferElementCountChecked();
            const size_t actual = payload.pixels ? payload.pixels->size() : 0;
            // R18-B: a fully-default payload (null pixels, empty spec) used to
            // pass 0 == 0 — the very producer breach this gate exists for.
            if ( !payload.pixels || actual != expected )
                throw std::logic_error( "chunk graph source: producer returned a tile without "
                                        "a pixel buffer ("
                                        + std::to_string( actual ) + " of "
                                        + std::to_string( expected ) + " elements)" );
            if ( !node.out->push( std::move( payload ) ) )
                return; // graph unwinding downstream — drop the tile
            payload = TilePayload{};
            m_sourceTileCount.fetch_add( 1, std::memory_order_relaxed );
            // R15-C C12 (F7): per-source count feeds the join progress
            // denominator (see runSink).
            if ( node.sourceIndex >= 0 && m_perSourceTiles )
                m_perSourceTiles[static_cast<size_t>( node.sourceIndex )].fetch_add(
                    1, std::memory_order_relaxed );
        }
        // Close on BOTH exits (EOF and cancel): downstream pop() must wake.
        node.out->close();
    }
    catch ( ... )
    {
        fail( std::current_exception() );
    }
}

void ChunkGraph::runStage( Node &node )
{
    QueuePtr in = queueFor( node.inputs.front() );
    try
    {
        TilePayload payload;
        while ( in->pop( payload ) )
        {
            if ( isCancelling() )
            {
                cancelUnwind();
                return;
            }
            TilePayload out = node.stage( std::move( payload ) );
            payload = TilePayload{};
            if ( out.pixels )
            {
                validateTileSpec( out.spec, "chunk graph stage" );
                if ( out.spec.bufferElementCountChecked() != out.pixels->size() )
                    throw std::runtime_error( "chunk graph stage buffer/spec mismatch" );
                if ( !node.out->push( std::move( out ) ) )
                    return;
            }
        }
        if ( node.out )
            node.out->close();
    }
    catch ( ... )
    {
        fail( std::current_exception() );
    }
}

void ChunkGraph::runJoin( Node &node )
{
    std::vector<QueuePtr> inputs;
    inputs.reserve( node.inputs.size() );
    for ( const NodeId id : node.inputs )
        inputs.push_back( queueFor( id ) );

    try
    {
        while ( true )
        {
            if ( isCancelling() )
            {
                cancelUnwind();
                return;
            }
            std::vector<TilePayload> tiles( inputs.size() );
            bool anyDelivered = false;
            bool anyDrained = false;
            int firstDrained = -1;
            // Pop in DECLARED order: tile k of input i aligns with tile k of
            // every other input (deterministic tuple). pop() only returns
            // false when that input is closed AND drained, so a drained
            // input beside a delivering one is a real partition breach,
            // never a race — detected in the same iteration either way.
            for ( size_t i = 0; i < inputs.size(); ++i )
            {
                if ( inputs[i]->pop( tiles[i] ) )
                {
                    anyDelivered = true;
                }
                else
                {
                    anyDrained = true;
                    if ( firstDrained < 0 )
                        firstDrained = static_cast<int>( i );
                }
            }
            if ( anyDrained && anyDelivered )
            {
                // A "drained" input beside a delivering one is a partition
                // breach ONLY when the graph is not unwinding: pop() also
                // returns false for a queue that cancel() just emptied
                // (F-A-1). In that case the terminal state is the cancel,
                // never a producer-contract error.
                if ( isCancelling() )
                {
                    cancelUnwind();
                    return;
                }
                throw ChunkPartitionMismatch( firstDrained );
            }
            if ( anyDrained )
                break; // every input closed and drained: clean EOF
            TilePayload out = node.join( std::move( tiles ) );
            if ( out.pixels )
            {
                validateTileSpec( out.spec, "chunk graph join" );
                if ( out.spec.bufferElementCountChecked() != out.pixels->size() )
                    throw std::runtime_error( "chunk graph join buffer/spec mismatch" );
                if ( !node.out->push( std::move( out ) ) )
                    return;
            }
        }
        node.out->close();
    }
    catch ( ... )
    {
        fail( std::current_exception() );
    }
}

void ChunkGraph::runSink( Node &node )
{
    QueuePtr in = queueFor( node.inputs.front() );
    try
    {
        TilePayload payload;
        while ( in->pop( payload ) )
        {
            m_completedTiles.fetch_add( 1, std::memory_order_relaxed );
            if ( m_progress && !isCancelling() )
            {
                // R15-C C12 (F7): the denominator is ONE aligned source's
                // emission when the graph joins (min over sources — the join
                // cannot complete more tiles than its slowest input), and the
                // single source's count otherwise. The old sum-over-sources
                // denominator counted every join tile once per input, capping
                // progress at 1/inputs forever.
                int emitted = m_sourceTileCount.load( std::memory_order_relaxed );
                if ( m_perSourceCount > 1 && m_perSourceTiles )
                {
                    emitted = m_perSourceTiles[0].load( std::memory_order_relaxed );
                    for ( int s = 1; s < m_perSourceCount; ++s )
                        emitted = std::min(
                            emitted, m_perSourceTiles[static_cast<size_t>( s )].load(
                                         std::memory_order_relaxed ) );
                }
                if ( emitted > 0 )
                {
                    // Monotonic clamp (F-A-9): the denominator is a moving
                    // source-emitted count and drop-tile stages make the raw
                    // ratio non-final — never report a regression.
                    const double raw = static_cast<double>( m_completedTiles.load() ) / emitted;
                    double prev = m_lastProgress.load( std::memory_order_relaxed );
                    while ( raw > prev && !m_lastProgress.compare_exchange_weak( prev, raw ) )
                    {
                    }
                    m_progress( std::max( raw, prev ) );
                }
            }
            if ( !node.sink( std::move( payload ) ) )
            {
                // Consumer abort: same unwind path as a cancel.
                cancelUnwind();
                return;
            }
        }
    }
    catch ( ... )
    {
        fail( std::current_exception() );
    }
}

void ChunkGraph::throwTerminalState()
{
    std::lock_guard<std::mutex> lock( m_state.mutex );
    if ( m_state.firstError )
        std::rethrow_exception( m_state.firstError );
    if ( m_state.cancelled || flagCancelled( m_cancelFlag ) )
        throw ChunkGraphCancelled();
}

void ChunkGraph::run()
{
    if ( m_sinkInput < 0 || !m_sink )
        throw std::logic_error( "chunk graph: no sink attached" );
    if ( m_ran )
        throw std::logic_error( "chunk graph: run() called twice" );
    m_ran = true;

    // Sink node is materialized last so it can be replaced during build.
    Node sinkNode;
    sinkNode.kind = Node::Kind::Sink;
    sinkNode.sink = m_sink;
    sinkNode.inputs = { m_sinkInput };
    m_nodes.push_back( std::move( sinkNode ) );

    // A sink replacement can leave an earlier candidate branch disconnected
    // from the final sink. Launching that branch is never benign: its producer
    // parks forever when its bounded output queue fills, and join() then never
    // returns. Compute the live DAG backwards from the materialized sink and
    // run only reachable nodes; unreachable nodes have no threads and no
    // consumers, so their dormant queues cannot deadlock the run.
    std::vector<bool> reachable( m_nodes.size(), false );
    std::vector<size_t> pending{ m_nodes.size() - 1 };
    while ( !pending.empty() )
    {
        const size_t index = pending.back();
        pending.pop_back();
        if ( reachable[index] )
            continue;
        reachable[index] = true;
        for ( const NodeId input : m_nodes[index].inputs )
            pending.push_back( static_cast<size_t>( input ) );
    }

    // Per-source emission counters (R15-C C12 / F7): sized before any source
    // thread starts, indexed by the source's position among the REACHABLE
    // Source nodes. Abandoned branches contribute neither threads nor progress
    // denominators.
    int sourceCount = 0;
    for ( size_t i = 0; i < m_nodes.size(); ++i )
        if ( reachable[i] && m_nodes[i].kind == Node::Kind::Source )
            ++sourceCount;
    m_perSourceCount = sourceCount;
    m_perSourceTiles.reset( sourceCount > 0 ? new std::atomic<int>[static_cast<size_t>( sourceCount )]()
                                            : nullptr );

    // Same startup-failure contract as ChunkPipeline: std::thread construction
    // may fail after earlier node threads are already alive. The guard cancels
    // every queue and joins those threads before the exception leaves run();
    // the normal path disarms it only after every join has completed.
    struct ThreadStartupGuard
    {
        std::vector<std::thread> &threads;
        std::function<void()> cancelAll;
        bool armed = true;
        ~ThreadStartupGuard()
        {
            if ( !armed )
                return;
            cancelAll();
            for ( auto &thread : threads )
                if ( thread.joinable() )
                    thread.join();
        }
    } startupGuard{ m_threads, [this] { fail( std::exception_ptr() ); } };
    auto startThread = [this]( auto &&body ) {
        if ( SICNU_FAULT_POINT( "chunk.graph.threadStart" ) )
            throw std::runtime_error( "chunk graph: injected thread start failure" );
        m_threads.emplace_back( std::move( body ) );
    };

    int nextSourceIndex = 0;
    for ( size_t i = 0; i < m_nodes.size(); ++i )
    {
        if ( !reachable[i] )
            continue;
        Node &node = m_nodes[i];
        switch ( node.kind )
        {
        case Node::Kind::Source:
            node.sourceIndex = nextSourceIndex++;
            startThread( [this, &node] { runSource( node ); } );
            break;
        case Node::Kind::Stage:
            startThread( [this, &node] { runStage( node ); } );
            break;
        case Node::Kind::Join:
            startThread( [this, &node] { runJoin( node ); } );
            break;
        case Node::Kind::Sink:
            startThread( [this, &node] { runSink( node ); } );
            break;
        }
    }

    for ( auto &thread : m_threads )
        thread.join();
    startupGuard.armed = false;
    m_threads.clear();

    try
    {
        throwTerminalState();
    }
    catch ( ... )
    {
        // Leave the graph reusable for a fresh run() only via a new instance;
        // the node vector stays as built for diagnostics.
        throw;
    }
}

} // namespace sicnu::runtime::chunk
