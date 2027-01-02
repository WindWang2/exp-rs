#include "geospatial/util/atomic_fs.h"
#include "platform/jsonio.h"
#include "task_center.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QMetaObject>
#include <QMutexLocker>
#include <QSet>
#include <QTimer>
#include <QUuid>
#include <algorithm>
#include <utility>

#include "operators/framework/json_params_converter.h"
#include "atomic_algorithm_registry.h"
#include "jobs/job_engine.h"
#include "workflow/workflow_definition.h"
#include "workflow/placeholder_grammar.h"
#include "workflow/artifact_gc.h"
#include "operators/framework/rs_operator.h"
#include "operators/framework/rs_operator_registry.h"
#include "operators/algorithms/temporal/temporal_workspace.h"
#include "framework/fused_chain.h"
#include "framework/worker_execution_route.h"
#include "framework/execution_resource_bridge.h"
#include "framework/run_record_store.h"
#include "runtime/observability/execution_telemetry.h"
#include "runtime/observability/fault_point.h"
#include "runtime/observability/trace.h"
#include "data/data_manager.h"
#include "data/execution_identity_resolver.h"
#include "geospatial/remote/remote_identity_resolver.h"


#include <QCryptographicHash>
#include <QDirIterator>
#include <QEventLoop>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QThread>

namespace sicnu {

namespace
{

QDateTime taskTimestampUtc()
{
    // Match JobRecord::startedAtMs. Qt 6.8 rounds sub-millisecond times on
    // Unix, which can place a parent's completion after its child's start.
    return QDateTime::fromMSecsSinceEpoch( sicnu::jobs::nowUnixMs(), Qt::UTC );
}

struct TaskCenterModuleAuthority
{
    std::mutex mutex;
    TaskCenter *center = nullptr;
};

TaskCenterModuleAuthority &taskCenterModuleAuthority()
{
    static TaskCenterModuleAuthority authority;
    return authority;
}

/// R29-T02 WP09: one wait slice for waitForTask/waitForPipeline. When the
/// waiting thread IS the Qt application thread, service the event loop for
/// the slice instead of parking on the condition — the job engine's
/// host-thread lane (QGIS layout rendering, H1) executes through queued
/// invocations that only run when the app thread processes events; a GUI
/// thread blocked in a raw condition wait would starve those jobs into the
/// engine's cancel-grace failure. The CLI already followed this pattern
/// around its own waitForPipeline polls. Non-app threads (and Qt-less hosts)
/// keep the plain condition wait; the mutex is released for the duration of
/// the event slice and the caller re-checks state at the top of its loop.
///
/// Re-entrancy note (R1 review P3): with the mutex unlocked, ANY queued
/// handler may run inside the slice — including a nested waitForTask on this
/// same thread, which re-enters processEvents. State is re-read at the top
/// of every loop iteration under the mutex, so nesting converges (each level
/// observes fresh state); callers must not hold expectations across a slice
/// beyond what they re-check.
void waitSliceServicingHostEvents( QMutex &mutex, QWaitCondition &condition,
                                   std::chrono::milliseconds slice )
{
    const auto *app = QCoreApplication::instance();
    if ( app == nullptr || QThread::currentThread() != app->thread() )
    {
        condition.wait( &mutex, static_cast<unsigned long>( slice.count() ) );
        return;
    }
    mutex.unlock();
    // ExcludeUserInputEvents: the caller believes it is blocked waiting; a
    // click landing inside the slice could trigger arbitrary UI actions
    // mid-wait. Queued engine work (the host lane) is not user input and
    // still runs (R2 review P3).
    QCoreApplication::processEvents( QEventLoop::ExcludeUserInputEvents,
                                     static_cast<int>( slice.count() ) );
    mutex.lock();
}

/// Execution Plane 8.0 WP-I: one bounded exp.trace.v1 record per scheduling
/// transition (admitted / held / dispatched / retry / cancel / terminal /
/// cache). Correlation: task id (engine job ids join via the JobEngine's own
/// start/end events). Off by default: one relaxed atomic load when no sink
/// is installed (trace.h hot-path rule).
void traceTaskEvent( const char *event, const char *status, long taskId,
                     const QString &algorithmId, const QString &detail = {} )
{
    namespace trace = sicnu::runtime::observability::trace;
    if ( !trace::Trace::enabled() )
        return;
    trace::TraceEvent record;
    record.task = std::to_string( taskId );
    record.op = algorithmId.toStdString();
    record.event = event;
    record.status = status;
    record.detail = detail.left( 200 ).toStdString();
    trace::Trace::publish( record );
}

/// Temp-root or `.scratch` outputs collected under m_mutex and unlinked
/// after the scheduler lock drops (issue #930). Trailing separator so a
/// sibling like /tmp2/x.tif under a /tmp temp root is never prefix-matched.
bool isScratchOutputPath( const QString &path )
{
    if ( path.isEmpty() )
        return false;
    const QString tempRoot = QDir::tempPath();
    const QString tempPrefix = tempRoot.endsWith( QLatin1Char( '/' ) )
                                   ? tempRoot
                                   : tempRoot + QLatin1Char( '/' );
    return path.startsWith( QStringLiteral( "/tmp/" ) )
           || path.startsWith( tempPrefix )
           || path.contains( QStringLiteral( ".scratch" ) );
}

void unlinkScratchOutputs( const QStringList &paths )
{
    for ( const QString &path : paths )
    {
        if ( !path.isEmpty() )
            QFile::remove( path );
    }
}

/// Per-task log ring (#1454): logBuffer had no truncation anywhere, so a
/// chatty operator under frequent progress snapshots deep-copied an
/// ever-growing QStringList on every queueTaskUpdatedLocked (O(n^2) copies
/// and unbounded session memory). Keep the newest kTaskLogKeep lines,
/// trimming in batches so the amortized append stays O(1); the marker line
/// records each elision so the buffer stays honest evidence. All appends
/// run under m_mutex.
constexpr int kTaskLogKeep = 2000;
constexpr int kTaskLogTrimAt = 2 * kTaskLogKeep;
/// Last fraction copied into a taskUpdated signal. Not part of AlgorithmTaskInfo
/// (that struct is the emit payload). Cleared with the other per-task maps.
QMap<long, double> g_lastEmittedTaskProgress;
constexpr double kTaskProgressEmitStep = 0.02;
void appendTaskLogLocked( QStringList &buffer, const QString &message )
{
    buffer.append( message );
    if ( buffer.size() > kTaskLogTrimAt )
    {
        const int excess = buffer.size() - kTaskLogKeep;
        buffer.erase( buffer.begin(), buffer.begin() + excess );
        buffer.prepend( QStringLiteral( "[%1 earlier log line(s) elided]" ).arg( excess ) );
    }
}

} // namespace

/// 12.0: parse descriptor agentMetadata.execution into AdmissionDims. Shared
/// by the lock-free warm paths (enqueueTask / submitPipeline) — the cached
/// admissionDimsLocked never re-reads a descriptor under m_mutex (#1097).
/// All keys optional; absent = 0/no gate (TaskResourceBudget2 contract).
TaskCenter::AdmissionDims TaskCenter::parseAdmissionDims( const Json::Value &execution )
{
    AdmissionDims dims;
    if ( !execution.isObject() )
        return dims;
    const Json::Value &tempDisk = execution["temporaryDiskBytes"];
    if ( tempDisk.isNumeric() )
        dims.tempDiskMb = static_cast<unsigned int>(
            tempDisk.asUInt64() / ( 1024ull * 1024ull ) );
    const Json::Value &vram = execution["estimatedVramBytes"];
    if ( vram.isNumeric() )
        dims.vramMb = static_cast<unsigned int>(
            vram.asUInt64() / ( 1024ull * 1024ull ) );
    const Json::Value &cpu = execution["cpuThreads"];
    if ( cpu.isNumeric() )
        dims.cpuThreads = static_cast<unsigned int>( cpu.asUInt64() );
    const Json::Value &diskRead = execution["diskReadWeight"];
    if ( diskRead.isNumeric() )
        dims.diskReadWeight = std::min<unsigned int>( diskRead.asUInt64(), 100 );
    const Json::Value &diskWrite = execution["diskWriteWeight"];
    if ( diskWrite.isNumeric() )
        dims.diskWriteWeight = std::min<unsigned int>( diskWrite.asUInt64(), 100 );
    const Json::Value &network = execution["networkWeight"];
    if ( network.isNumeric() )
        dims.networkWeight = std::min<unsigned int>( network.asUInt64(), 100 );
    return dims;
}

static inline int latencyRankForClass( sicnu::LatencyClass lc )
{
    switch ( lc )
    {
    case sicnu::LatencyClass::Interactive: return 0;
    case sicnu::LatencyClass::Background:  return 1;
    case sicnu::LatencyClass::Batch:       return 2;
    }
    return 1;
}

sicnu::ResourceRequest TaskCenter::AdmissionDims::toResourceRequest() const
{
    sicnu::ResourceRequest request;
    request.tempDiskMb = tempDiskMb;
    request.vramMb = vramMb;
    request.cpuThreads = cpuThreads;
    request.diskReadWeight = diskReadWeight;
    request.diskWriteWeight = diskWriteWeight;
    request.networkWeight = networkWeight;
    return request;
}

TaskCenter::AdmissionDims TaskCenter::descriptorDimsForAlgorithm(
    const QString &algorithmId, QString *displayNameOut )
{
    AdmissionDims dims;
    try
    {
        auto adapter =
            processing::AtomicAlgorithmRegistry::instance().findAdapter( algorithmId.toStdString() );
        if ( adapter )
        {
            const auto desc = adapter->descriptor();
            if ( displayNameOut )
                *displayNameOut = QString::fromStdString( desc.displayName );
            dims = parseAdmissionDims( desc.agentMetadata.execution );
            dims.ioHeavy = desc.agentMetadata.ioHeavy;
        }
    }
    catch ( ... )
    {
        dims = AdmissionDims{};
    }
    return dims;
}

unsigned int TaskCenter::estimateMbForAlgorithm( const TaskEstimateResolver &resolver,
                                                 const QString &algorithmId )
{
    try
    {
        const TaskResourceEstimate est =
            resolver ? resolver( algorithmId.toStdString() ) : TaskResourceEstimate{};
        return est.ramMb > 0 ? est.ramMb : defaultEstimateMbForClass( est.memoryClass );
    }
    catch ( ... )
    {
        return 0;
    }
}

static QString findOutputPathInParams( const QVariantMap &params )
{
    // Prefer exact "output"/"OUTPUT" keys before alphabetical scan so modelOut
    // does not shadow the raster output (issue 376).
    auto pathIfValid = []( const QVariant &v ) -> QString {
        const QString p = v.toString();
        if ( !p.isEmpty() && !p.startsWith( QLatin1Char( '$' ) )
             && !p.startsWith( QStringLiteral( "\x01SICNU_ERR\x01" ) ) )
            return p;
        return QString();
    };
    for ( const QString &exact : { QStringLiteral( "output" ), QStringLiteral( "OUTPUT" ) } )
    {
        auto it = params.find( exact );
        if ( it != params.end() )
        {
            const QString p = pathIfValid( it.value() );
            if ( !p.isEmpty() ) return p;
        }
        // case-insensitive fallback for exact name
        for ( auto it2 = params.begin(); it2 != params.end(); ++it2 )
        {
            if ( it2.key().compare( exact, Qt::CaseInsensitive ) == 0 )
            {
                const QString p = pathIfValid( it2.value() );
                if ( !p.isEmpty() ) return p;
            }
        }
    }
    for ( auto it = params.begin(); it != params.end(); ++it )
    {
        // ONE shared vocabulary (sicnu::data::isOutputVocabularyKey, #726) so
        // output detection and the fingerprint's output-key filter cannot
        // drift apart.
        if ( sicnu::data::isOutputVocabularyKey( it.key() ) )
        {
            const QString path = pathIfValid( it.value() );
            if ( !path.isEmpty() )
                return path;
        }
    }
    return QString();
}

static QString declaredOutputPathInParams( const QVariantMap &params, const QString &name )
{
    if ( name.isEmpty() )
        return QString();
    if ( name.compare( QStringLiteral( "output" ), Qt::CaseInsensitive ) == 0 )
        return findOutputPathInParams( params );
    const auto valid = []( const QVariant &value ) {
        const QString path = value.toString();
        return !path.isEmpty() && !path.startsWith( QLatin1Char( '$' ) )
                   && !path.startsWith( QStringLiteral( "\x01SICNU_ERR\x01" ) )
               ? path
               : QString();
    };
    const auto exact = params.constFind( name );
    if ( exact != params.constEnd() )
        return valid( exact.value() );
    for ( auto it = params.constBegin(); it != params.constEnd(); ++it )
        if ( it.key().compare( name, Qt::CaseInsensitive ) == 0 )
            return valid( it.value() );
    return QString();
}

static QStringList declaredFileOutputsForAlgorithm( const QString &algorithmId )
{
    try
    {
        const auto adapter = processing::AtomicAlgorithmRegistry::instance().findAdapter(
            algorithmId.toStdString() );
        if ( !adapter )
            return { QStringLiteral( "output" ) }; // legacy single-output convention
        QStringList names;
        const auto desc = adapter->descriptor();
        for ( const auto &port : desc.outputs )
            if ( port.producesFile )
                names.append( QString::fromStdString( port.name ) );
        return names;
    }
    catch ( ... )
    {
        return { QStringLiteral( "output" ) };
    }
}

static void refreshDeclaredOutputPath( AlgorithmTaskInfo &info )
{
    info.outputDeclarationResolved = true;
    info.outputLayerPath = info.declaredFileOutputNames.size() == 1
                               ? declaredOutputPathInParams( info.parameterMap,
                                                             info.declaredFileOutputNames.front() )
                               : QString();
}

/// Legacy fallback for direct callers whose task predates declaration metadata.
static QString outputPathFromResult( const Json::Value &result )
{
    if ( result.isObject() && result.isMember( "output" ) && result["output"].isString() )
        return QString::fromStdString( result["output"].asString() );
    return QString();
}



bool TaskCenter::bindSharedInstance( TaskCenter &center )
{
    auto &authority = taskCenterModuleAuthority();
    std::lock_guard<std::mutex> guard( authority.mutex );
    if ( authority.center && authority.center != &center )
        return false;
    authority.center = &center;
    return true;
}

TaskCenter& TaskCenter::instance()
{
    auto &authority = taskCenterModuleAuthority();
    std::lock_guard<std::mutex> guard( authority.mutex );
    if ( authority.center )
        return *authority.center;
    // Destruction-order anchors (#1357 exit-phase family): TaskCenter's
    // DESTRUCTOR calls back into process-wide singletons — shutdown() calls
    // JobEngine::instance().shutdown(), and shutdownSharedWorkerPool()
    // records into ExecutionTelemetry::instance(). Static destruction runs
    // in reverse-construction order, so anything the destructor touches
    // must be constructed BEFORE this singleton; otherwise exit() calls
    // into already-destroyed objects (the exit-time heap corruption
    // family). Both anchors are cheap: JobEngine() is defaulted (workers
    // spawn on submit), and the telemetry object is created by the first
    // dispatch anyway.
    static auto& engineAnchor = sicnu::jobs::JobEngine::instance();
    static auto& telemetryAnchor =
        sicnu::runtime::observability::ExecutionTelemetry::instance();
    Q_UNUSED( engineAnchor );
    Q_UNUSED( telemetryAnchor );
    static TaskCenter s_instance;
    authority.center = &s_instance;
    return s_instance;
}

QString TaskCenter::explainDump() const
{
    // 9.0 M7: everything a stuck-run investigation needs, copied under the
    // lock and formatted outside it. Bounded OUTPUT: fixed fields + one line
    // per distinct status — never per-task lines (task maps can hold 100k+).
    // The O(live tasks) status scan inside the critical section is a
    // deliberate diagnostics-only stall: explainDump is a human-paced
    // investigation call, never on a scheduling hot path (review F1/F9).
    struct Snapshot
    {
        bool shuttingDown = false;
        unsigned long long admissionPass = 0;
        ActiveCounters active;
        unsigned int globalLimit = 0;
        unsigned int readyHeapSize = 0;
        int pendingLaunches = 0;
        int pendingSignals = 0;
        int pendingOwnedCancels = 0;
        QMap<TaskStatus, int> statusCounts;
        QMap<ProviderResourceProfile, unsigned int> activeByProfile;
        QMap<ProviderResourceProfile, unsigned int> profileLimits;
    };
    Snapshot snap;
    {
        QMutexLocker locker( &m_mutex );
        snap.shuttingDown = m_isShuttingDown.load();
        snap.admissionPass = m_admissionPass;
        snap.active = m_active;
        snap.globalLimit = m_globalConcurrencyLimit > 0
                               ? m_globalConcurrencyLimit
                               : defaultLimitForProfile( ProviderResourceProfile::InProcessThread );
        snap.readyHeapSize = static_cast<int>( m_readyHeap.size() );
        snap.pendingLaunches = m_pendingLaunches.size();
        snap.pendingSignals = m_pendingTaskAdded.size() + m_pendingTaskUpdated.size()
                              + m_pendingLogs.size();
        snap.pendingOwnedCancels = m_pendingOwnedCancels.size();
        snap.activeByProfile = m_active.byProfile;
        snap.profileLimits = m_profileLimits;
        for ( auto it = m_tasks.constBegin(); it != m_tasks.constEnd(); ++it )
            snap.statusCounts[it->status] += 1;
    }
    // Review F1: resolved per-profile limits come from the snapshot copies —
    // limitForProfileLocked (a ...Locked helper) must never run unlocked.
    auto resolvedProfileLimit = [ this, &snap ]( ProviderResourceProfile profile ) {
        const unsigned int overridden = snap.profileLimits.value( profile, 0u );
        return overridden > 0 ? overridden : defaultLimitForProfile( profile );
    };

    auto statusName = []( TaskStatus s ) -> const char * {
        switch ( s )
        {
        case TaskStatus::Queued: return "Queued";
        case TaskStatus::Running: return "Running";
        case TaskStatus::Paused: return "Paused";
        case TaskStatus::Completed: return "Completed";
        case TaskStatus::Failed: return "Failed";
        case TaskStatus::Canceled: return "Canceled";
        case TaskStatus::WaitingResource: return "WaitingResource";
        case TaskStatus::Dispatching: return "Dispatching";
        case TaskStatus::Cancelling: return "Cancelling";
        }
        return "?";
    };

    QString out;
    out += QStringLiteral( "TaskCenter explain dump\n" );
    out += QStringLiteral( "  shuttingDown: %1\n" ).arg( snap.shuttingDown ? QStringLiteral( "yes" ) : QStringLiteral( "no" ) );
    out += QStringLiteral( "  admissionPass: %1 (scan budget floor %2)\n" )
               .arg( snap.admissionPass )
               .arg( kAdmissionScanFloor );
    out += QStringLiteral( "  active: total=%1/%2 ramMb=%3 isolated=%4 ioHeavy=%5\n" )
               .arg( snap.active.total )
               .arg( snap.globalLimit )
               .arg( snap.active.ramMb )
               .arg( snap.active.isolated )
               .arg( snap.active.ioHeavy );
    out += QStringLiteral( "  transientChildren: %1/%2 (worker-originated allowance, #862)\n" )
               .arg( snap.active.transientChildren )
               .arg( kMaxTransientChildren );
    for ( auto it = snap.activeByProfile.constBegin(); it != snap.activeByProfile.constEnd(); ++it )
        out += QStringLiteral( "  active[%1]: %2 (limit %3)\n" )
                   .arg( int( it.key() ) )
                   .arg( it.value() )
                   .arg( resolvedProfileLimit( it.key() ) );
    out += QStringLiteral( "  queues: readyHeap=%1 pendingLaunches=%2 pendingSignals=%3 pendingOwnedCancels=%4\n" )
               .arg( snap.readyHeapSize )
               .arg( snap.pendingLaunches )
               .arg( snap.pendingSignals )
               .arg( snap.pendingOwnedCancels );
    for ( auto it = snap.statusCounts.constBegin(); it != snap.statusCounts.constEnd(); ++it )
        out += QStringLiteral( "  tasks[%1]: %2\n" ).arg( statusName( it.key() ) ).arg( it.value() );
    if ( snap.active.total >= snap.globalLimit && snap.active.total > 0 )
        out += QStringLiteral( "  NOTE: global slots saturated — only worker-originated transient children may launch.\n" );
    return out;
}

void TaskCenter::shutdown()
{
    m_isShuttingDown.store( true );
    // 12.0 D4: stop the watchdog before teardown — cancelAllForShutdown
    // force-finalizes every non-terminal task anyway, and the join must run
    // with no scheduler lock held.
    stopWatchdog();
    {
        QMutexLocker locker( &m_mutex );
        m_waitCondition.wakeAll();
        // No new staging/flushing once shutdown began (#684): drop anything
        // already staged but not yet submitted to the engine.
        m_pendingLaunches.clear();
    }
    // Cancel every non-terminal task FIRST (engine flags armed while the
    // engine still accepts cancel), then join the engine, then finalize.
    cancelAllForShutdown();
    // X-EN-05-F01: withdraw the engine listener BEFORE the engine shuts down.
    // JobEngine::shutdown() does not clear its listener slot: a worker the
    // bounded join abandoned (#1767) finishes its executor LATER and delivers
    // a record through whatever listener is still installed — which captures
    // `this`. During static destruction this call would fire into an
    // already-destructed TaskCenter. Records that still arrive during the
    // bounded wait are dropped here: the force-finalize pass below is the
    // shutdown's own convergence, exactly as designed (#684).
    sicnu::jobs::JobEngine::instance().setListener( {} );
    sicnu::jobs::JobEngine::instance().shutdown();
    // Execution Plane 7.0: quiesce the isolated worker pool AFTER the engine
    // joined (no more executor runs can start) and before finalization so a
    // GUI/app shutdown never leaves worker processes behind.
    processing::shutdownSharedWorkerPool();

    // The engine is terminated: no further job records can arrive. Force any
    // task still mid-flight (Cancelling, or never-cancelled stragglers) to a
    // terminal state so waiters and completion callbacks always resolve.
    QList<long> toFinalize;
    {
        QMutexLocker locker( &m_mutex );
        const QList<long> keys = m_tasks.keys();
        for ( long id : keys )
        {
            if ( isTerminalStatus( m_tasks[id].status ) )
                continue;
            auto &info = m_tasks[id];
            const bool wasCancelling = ( info.status == TaskStatus::Cancelling );
            info.cancelReason = sicnu::TaskCancelReason::Shutdown;
            setTaskStatusLocked( info, TaskStatus::Canceled );
            info.errorMessage = wasCancelling ? QStringLiteral( "Canceled during shutdown" )
                                              : QStringLiteral( "Canceled: application is shutting down" );
            info.endTime = taskTimestampUtc();
            appendTaskLogLocked( info.logBuffer, info.errorMessage );
            m_taskFingerprints.remove( id );
            m_taskFingerprintParams.remove( id );
            m_taskChainedEdges.remove( id );
            m_taskRegisteredInputStats.remove( id );
            updatePipelineForTaskLocked( id );
            queueTaskUpdatedLocked( id );
            toFinalize.append( id );
        }
        m_waitCondition.wakeAll();
    }
    flushPendingSignals();
    for ( long id : toFinalize )
        fireTaskCompletionCallbacks( id );
    {
        // Everything is terminal now; any registration that survived the
        // finalization pass is stale (defense against the #702 watch-leak
        // family) — nothing can fire it anymore.
        QMutexLocker locker( &m_mutex );
        m_completionCallbacks.clear();
        // Drop the catalog seam: the host may destroy its DataManager before
        // this singleton (tests destroy the fixture right after
        // shutdownForTests; at process exit destruction order is not
        // guaranteed), and a late worker record would dereference the
        // dangling pointer in taskExecutionFingerprintLocked (adversarial
        // review of #724). No execution can follow shutdown().
        // #1454-5 (R9 review P1): sever the destroyed() guard by its stored
        // HANDLE, not by re-deriving it from m_catalog — nulling the pointer
        // alone left the connection live, so a catalog destroyed AFTER a
        // shutdown()+setCatalog(B) ran the stale lambda and cleared the NEW
        // seam (fingerprints silently degraded to "no catalog wired").
        disconnectCatalogGuardLocked();
        m_catalog = nullptr;
    }
}

void TaskCenter::disconnectCatalogGuardLocked()
{
    // Caller holds m_mutex. Severing by handle is idempotent and independent
    // of m_catalog's current value.
    if ( m_catalogGuard )
    {
        disconnect( m_catalogGuard );
        m_catalogGuard = {};
    }
}

void TaskCenter::cancelAllForShutdown()
{
    QList<long> nonTerminal;
    {
        QMutexLocker locker( &m_mutex );
        for ( auto it = m_tasks.begin(); it != m_tasks.end(); ++it )
        {
            if ( !isTerminalStatus( it.value().status ) )
                nonTerminal.append( it.key() );
        }
    }
    // cancelTask is self-contained (lock, cascade, flush); call it per task.
    // Queued/WaitingResource/Dispatching tasks finalize synchronously;
    // dispatched ones go Cancelling and resolve via the terminal record
    // (or the finalization pass in shutdown() after the engine joined).
    // 9.0 M3: the Shutdown reason rides the whole cascade so teardown never
    // reads as a user cancel in observability or downstream policy.
    for ( long id : nonTerminal )
        cancelTask( id, TaskCancelReason::Shutdown );
}

namespace
{
  // The live Task Center, published by its constructor and withdrawn by its
  // destructor, so that shutdownTaskCenterIfConstructed() never constructs
  // the center just to shut it down.
  std::atomic<TaskCenter *> g_liveTaskCenter { nullptr };
}

TaskCenter::~TaskCenter()
{
    // Withdrawn first: the hook must not find a center that is going away.
    (void)g_liveTaskCenter.exchange( nullptr );
    shutdown();
    // Process teardown: the provider lambda calls into ExecutionResultCache
    // (a separate TU's singleton whose destruction order is unspecified) —
    // stop GC sweeps from reaching it once TaskCenter is gone.
    sicnu::workflow::ArtifactGC::installProtectedArtifactProvider( {} );
}

bool shutdownTaskCenterIfConstructed()
{
    TaskCenter *center = g_liveTaskCenter.load( std::memory_order_acquire );
    if ( center == nullptr )
        return false;
    center->shutdown();
    return true;
}

void TaskCenter::shutdownForTests()
{
    shutdown();
    {
        QMutexLocker locker( &m_mutex );
        m_isShuttingDown.store( false );
        m_tasks.clear();
        m_fusedChains.clear();
        m_pipelines.clear();
        m_pendingLaunches.clear();
        m_pendingTaskAdded.clear();
        m_pendingTaskUpdated.clear();
        m_pendingLogs.clear();
        m_taskByJobId.clear();
        m_forwardedLogCounts.clear();
        m_lastForwardedProgress.clear();
        g_lastEmittedTaskProgress.clear();
        m_estimateMbCache.clear(); // task ids restart at 1: stale estimates must not leak across tests
        m_admissionDimsCache.clear();
        m_resolveMbCache.clear(); // algorithm-keyed: stale estimates must not leak across tests
        m_completionCallbacks.clear();
        m_taskFingerprints.clear();
        m_taskFingerprintParams.clear();
        m_taskChainedEdges.clear();
        m_taskRegisteredInputStats.clear();
        // 9.0 M1 ownership index: task ids restart at 1 — stale owner→child
        // edges must not leak across tests (#1089).
        m_ownedChildren.clear();
        m_pendingOwnedCancels.clear();
        // 8.0 WP-A: reset the incremental admission state (task ids restart
        // at 1 — stale heap/serial/counter entries must not leak across tests).
        m_active = ActiveCounters{};
        m_children.clear();
        m_incompleteParentCount.clear();
        std::priority_queue<ReadyEntry, std::vector<ReadyEntry>, ReadyEntryGreater> emptyHeap;
        m_readyHeap.swap( emptyHeap );
        m_readySerial.clear();
        m_nextReadySerial = 1;
        m_admissionPass = 0;
        m_manualQueued.clear();
        m_liveTaskCount = 0;
        m_lastAgingSweepStamp = {};
        m_armedCancelDeadlines = 0;
        m_armedCancelTaskIds.clear();
        m_nextTaskId = 1;
        m_nextPipelineId = 1;
        m_waitCondition.wakeAll();
    }
    // Engine reset must happen outside m_mutex: shutdownForTests joins
    // workers and resets the sticky termination flag (#684).
    sicnu::jobs::JobEngine::instance().shutdownForTests();
    flushPendingSignals();
}

void TaskCenter::deliverJobRecordForTests( const sicnu::jobs::JobRecord &record )
{
    onJobRecord( record );
}

TaskCenter::TaskCenter()
{
    qRegisterMetaType<AlgorithmTaskInfo>("sicnu::AlgorithmTaskInfo");
    resetResourceProfileLimits();
    installDefaultEstimateResolver();
    // Default the RAM budget to the RSS watermark so the new resource-aware gate
    // is consistent with (not independent of) the existing memory-pressure gate.
    m_resourceBudget.setBudgetMb( m_resourceMonitor.memoryLimitMb() );
    // Cache↔GC lifecycle contract (#726): artifacts the execution cache still
    // holds are protected from ArtifactGC sweeps. TaskCenter is the process
    // singleton every execution path touches, so installing here (instead of
    // per-host) keeps the seam alive for GUI, MCP, CLI and tests alike.
    sicnu::workflow::ArtifactGC::installProtectedArtifactProvider(
        []() {
            return sicnu::data::ExecutionResultCache::instance().cachedArtifacts();
        } );

    // Execution Plane 8.0 WP-F: activate the remote-identity seam (7.0 left
    // it SEAM ONLY) with the geospatial strong-ETag resolver as the DEFAULT.
    // Only installs when no resolver is set: a host that explicitly wired its
    // own identity source keeps full authority. The resolver never blocks
    // submission (it is consulted per remote input ONLY when the execution
    // cache is enabled — off by default), and its empty verdicts stay
    // fail-closed (input uncacheable).
    if ( sicnu::data::executionIdentityResolver() == nullptr )
    {
        static const auto remoteResolver = [resolver = sicnu::geo::makeRemoteInputIdentityResolver()](
                                               const QString &path ) -> QString {
            return QString::fromStdString( resolver( path.toStdString() ) );
        };
        sicnu::data::setExecutionIdentityResolver( remoteResolver );
    }
    // Published once fully built.
    g_liveTaskCenter.store( this, std::memory_order_release );
}

ProviderResourceProfile TaskCenter::resolveResourceProfile( const QString &algorithmId ) const
{
    // Managed Python operators use the operator registry, without a provider
    // adapter, but still consume the bounded external-process task slots.
    if ( algorithmId == QStringLiteral( "python:environment" )
         || algorithmId == QStringLiteral( "python:run_script" ) )
        return ProviderResourceProfile::ExternalCliSubprocess;
    const auto providers = AlgorithmEngine::instance().registeredProviders();
    for ( const auto &provider : providers )
    {
        if ( provider && algorithmId.startsWith( provider->providerId() + QStringLiteral( ":" ) ) )
        {
            return provider->resourceProfile();
        }
    }
    return ProviderResourceProfile::InProcessThread;
}

unsigned int TaskCenter::defaultLimitForProfile( ProviderResourceProfile profile ) const
{
    // ONE capacity fact (#686): in-process admission equals the JobEngine
    // worker pool. Previously this was hardware_concurrency()-1 while the
    // engine clamped to 2-4 workers, so TaskCenter staged hw-1 tasks as
    // "Running" that then sat in the engine FIFO behind workers that did
    // not exist — fake Running, FIFO-overridden priority, and a RAM budget
    // charged by tasks holding no memory.
    const unsigned int engineWorkers = static_cast<unsigned int>(
        std::max( 1, sicnu::jobs::JobEngine::instance().maxWorkers() ) );
    switch ( profile )
    {
      case ProviderResourceProfile::ExternalCliSubprocess:
        return std::min( 2u, engineWorkers );
      case ProviderResourceProfile::PythonWorkerProcess:
        return std::min( 2u, engineWorkers );
      case ProviderResourceProfile::QgsTaskThread:
        return std::max( 1u, engineWorkers / 2 );
      case ProviderResourceProfile::InProcessThread:
      default:
        return engineWorkers;
    }
}

unsigned int TaskCenter::limitForProfileLocked( ProviderResourceProfile profile ) const
{
    if ( m_profileLimits.contains( profile ) )
        return std::max( 1u, m_profileLimits.value( profile ) );
    return defaultLimitForProfile( profile );
}

void TaskCenter::setResourceProfileLimit( ProviderResourceProfile profile, unsigned int maxConcurrent )
{
    {
        QMutexLocker locker( &m_mutex );
        m_profileLimits[profile] = std::max( 1u, maxConcurrent );
        // 8.0 WP-B dynamic availability: a limit change re-evaluates held
        // candidates immediately instead of waiting for an unrelated task
        // transition (gates only ever DELAY launches, so a lowered limit
        // never preempts running work).
        processNextQueuedTasks();
    }
    flushPendingLaunches();
    flushPendingSignals();
}

unsigned int TaskCenter::resourceProfileLimit( ProviderResourceProfile profile ) const
{
    QMutexLocker locker( &m_mutex );
    return limitForProfileLocked( profile );
}

void TaskCenter::resetResourceProfileLimits()
{
    QMutexLocker locker( &m_mutex );
    m_profileLimits.clear();
    m_globalConcurrencyLimit = 0;
    m_resourceMonitor = ResourceMonitor{}; // restore default watermark + sampler (ADR 0063)
    // Execution Plane 7.0: restore the multi-dimension gates to their
    // defaults (0 = off) and drop per-task dims so a test reset returns to
    // the master scheduling behavior. Reviewed P2 fix: the purge keeps
    // ACTIVE tasks' entries (their dims are charged into the active sums).
    m_budget2 = TaskResourceBudget2{};
    m_ioHeavyLimit = 0;
    purgeAdmissionCachesForIdleTasksLocked();
    {
        bool ok = false;
        const int envRetries = qEnvironmentVariableIntValue( "SICNU_TASK_MAX_AUTO_RETRIES", &ok );
        m_maxAutoRetries = std::clamp( ok ? envRetries : 1, 0, 3 );
    }
    {
        // 12.0 env-driven defaults (0 = off for each knob).
        bool ok = false;
        const int envAging = qEnvironmentVariableIntValue( "SICNU_TASK_AGING_MS", &ok );
        m_agingIntervalMs = ok ? static_cast<unsigned int>( std::max( 0, envAging ) ) : 5000u;
        const int envPending = qEnvironmentVariableIntValue( "SICNU_TASK_MAX_PENDING", &ok );
        m_maxPendingTasks = ok ? static_cast<unsigned int>( std::max( 0, envPending ) ) : 4096u;
        const int envCancelMs = qEnvironmentVariableIntValue( "SICNU_TASK_CANCEL_TIMEOUT_MS", &ok );
        m_cancelWatchdogMs = ok ? static_cast<unsigned int>( std::max( 0, envCancelMs ) ) : 30000u;
    }
    // Keep the resource-aware budget consistent with the restored watermark so a
    // test reset returns to the default scheduling behavior (perf/architecture goal).
    m_resourceBudget.setBudgetMb( m_resourceMonitor.memoryLimitMb() );
}

void TaskCenter::setGlobalConcurrencyLimit( unsigned int maxConcurrent )
{
    {
        QMutexLocker locker( &m_mutex );
        m_globalConcurrencyLimit = std::max( 1u, maxConcurrent );
        processNextQueuedTasks(); // 8.0 WP-B dynamic availability (see above)
    }
    flushPendingLaunches();
    flushPendingSignals();
}

unsigned int TaskCenter::globalConcurrencyLimit() const
{
    QMutexLocker locker( &m_mutex );
    if ( m_globalConcurrencyLimit > 0 )
        return m_globalConcurrencyLimit;
    return defaultLimitForProfile( ProviderResourceProfile::InProcessThread );
}

void TaskCenter::setMemoryLimitMb( unsigned int mb )
{
    {
        QMutexLocker locker( &m_mutex );
        m_resourceMonitor.setMemoryLimitMb( mb );
        // Keep the resource-aware budget in sync with the watermark (the documented
        // invariant — both gates must use the same cap, perf/architecture goal §7).
        m_resourceBudget.setBudgetMb( mb );
        processNextQueuedTasks(); // 8.0 WP-B dynamic availability
    }
    flushPendingLaunches();
    flushPendingSignals();
}

unsigned int TaskCenter::memoryLimitMb() const
{
    QMutexLocker locker( &m_mutex );
    return m_resourceMonitor.memoryLimitMb();
}

void TaskCenter::setRssSampler( std::function<unsigned int()> sampler )
{
    QMutexLocker locker( &m_mutex );
    m_resourceMonitor.setRssSampler( std::move( sampler ) );
}

void TaskCenter::installDefaultEstimateResolver()
{
    // LSEE 10.0 (ADR 0148 / DECISIONS D-8): identity seams install the shared
    // environment pin provider (closed set v1: GDAL release) — never a local
    // install whose timing could fork identity bytes (F-A-11).
    processing::installExecutionEnvironmentPins();
    // Registry-backed resolver: read the operator's declared memoryPolicy +
    // executionEstimate via the AtomicAlgorithmRegistry descriptor. This is the
    // ONLY runtime consumer of those fields besides the agent tool catalog.
    // Called from the constructor and re-installed if a test clears the resolver.
    m_resourceBudget.setEstimateResolver(
        []( const std::string &algorithmId ) -> TaskResourceEstimate {
            TaskResourceEstimate est;
            try
            {
                auto adapter =
                    processing::AtomicAlgorithmRegistry::instance().findAdapter( algorithmId );
                if ( !adapter )
                    return est;
                const auto desc = adapter->descriptor();
                const std::string &policy = desc.agentMetadata.memoryPolicy;
                if ( policy == "streaming" )
                    est.memoryClass = TaskMemoryClass::Streaming;
                else if ( policy == "multipass_streaming" )
                    est.memoryClass = TaskMemoryClass::MultiPassStreaming;
                else if ( policy == "global_reduction_streaming" )
                    est.memoryClass = TaskMemoryClass::GlobalReductionStreaming;
                else if ( policy == "external_memory_streaming" )
                    est.memoryClass = TaskMemoryClass::ExternalMemoryStreaming;
                else if ( policy == "external_process" )
                    est.memoryClass = TaskMemoryClass::ExternalProcess;
                else if ( policy == "unsupported_for_large_raster" )
                    est.memoryClass = TaskMemoryClass::UnsupportedForLargeRaster;
                else if ( policy == "full_raster" )
                    est.memoryClass = TaskMemoryClass::FullRaster;
                // else: leave Unknown → FullRaster fallback in resolve().

                const Json::Value &exec = desc.agentMetadata.execution;
                if ( exec.isObject() && exec.isMember( "estimatedRamBytes" ) )
                {
                    const Json::UInt64 bytes = exec["estimatedRamBytes"].asUInt64();
                    est.ramMb = static_cast<unsigned int>( bytes / ( 1024ull * 1024ull ) );
                }
            }
            catch ( ... )
            {
                // Resolver must never throw into the scheduler; fall back to Unknown.
            }
            return est;
        } );
}

void TaskCenter::setResourceBudgetMb( unsigned int mb )
{
    {
        QMutexLocker locker( &m_mutex );
        m_resourceBudget.setBudgetMb( mb );
        processNextQueuedTasks(); // 8.0 WP-B dynamic availability
    }
    flushPendingLaunches();
    flushPendingSignals();
}

unsigned int TaskCenter::resourceBudgetMb() const
{
    QMutexLocker locker( &m_mutex );
    return m_resourceBudget.budgetMb();
}

// --- Execution Plane 7.0: multi-dimension admission -------------------------

void TaskCenter::setTempDiskBudgetMb( unsigned int mb )
{
    {
        QMutexLocker locker( &m_mutex );
        sicnu::SchedulerLimits limits = m_budget2.limits();
        limits.tempDiskMb = mb;
        m_budget2.setLimits( limits );
        processNextQueuedTasks(); // 8.0 WP-B dynamic availability
    }
    flushPendingLaunches();
    flushPendingSignals();
}

unsigned int TaskCenter::tempDiskBudgetMb() const
{
    QMutexLocker locker( &m_mutex );
    return m_budget2.limits().tempDiskMb;
}

void TaskCenter::setVramBudgetMb( unsigned int mb )
{
    {
        QMutexLocker locker( &m_mutex );
        sicnu::SchedulerLimits limits = m_budget2.limits();
        limits.vramMb = mb;
        m_budget2.setLimits( limits );
        processNextQueuedTasks(); // 8.0 WP-B dynamic availability
    }
    flushPendingLaunches();
    flushPendingSignals();
}

unsigned int TaskCenter::vramBudgetMb() const
{
    QMutexLocker locker( &m_mutex );
    return m_budget2.limits().vramMb;
}

void TaskCenter::setIoHeavyLimit( unsigned int maxConcurrent )
{
    {
        QMutexLocker locker( &m_mutex );
        m_ioHeavyLimit = maxConcurrent;
        processNextQueuedTasks(); // 8.0 WP-B dynamic availability
    }
    flushPendingLaunches();
    flushPendingSignals();
}

unsigned int TaskCenter::ioHeavyLimit() const
{
    QMutexLocker locker( &m_mutex );
    return m_ioHeavyLimit;
}

// --- Track 12: fairness / bounded queue / cancel watchdog -------------------

void TaskCenter::setAgingIntervalMs( unsigned int intervalMs )
{
    QMutexLocker locker( &m_mutex );
    m_agingIntervalMs = intervalMs;
}

unsigned int TaskCenter::agingIntervalMs() const
{
    QMutexLocker locker( &m_mutex );
    return m_agingIntervalMs;
}

void TaskCenter::setMaxPendingTasks( unsigned int maxTasks )
{
    QMutexLocker locker( &m_mutex );
    m_maxPendingTasks = maxTasks;
}

unsigned int TaskCenter::maxPendingTasks() const
{
    QMutexLocker locker( &m_mutex );
    return m_maxPendingTasks;
}

unsigned int TaskCenter::pendingTaskCount() const
{
    QMutexLocker locker( &m_mutex );
    return m_liveTaskCount;
}

void TaskCenter::setCancelWatchdogMs( unsigned int timeoutMs )
{
    QMutexLocker locker( &m_mutex );
    m_cancelWatchdogMs = timeoutMs;
    if ( timeoutMs == 0 )
    {
        // Disarm honestly: deadlines armed under the old timeout must not
        // keep firing after the watchdog is disabled.
        for ( auto it = m_tasks.begin(); it != m_tasks.end(); ++it )
            it->cancelDeadline = {};
        m_armedCancelDeadlines = 0;
        m_armedCancelTaskIds.clear();
    }
    else
    {
        // Re-arm honestly: tasks that entered Cancelling while the watchdog
        // was disabled carry no deadline — without this they stay unprotected
        // forever and strand on a lost record. Deadline anchors at the
        // original request stamp (cancel latency keeps its meaning); a task
        // whose window already passed is picked up by the very next tick.
        unsigned int armed = 0;
        for ( auto it = m_tasks.begin(); it != m_tasks.end(); ++it )
        {
            AlgorithmTaskInfo &info = it.value();
            if ( info.status != TaskStatus::Cancelling
                 || info.cancelDeadline != std::chrono::steady_clock::time_point{} )
                continue;
            const auto base = info.cancelRequestStamp
                                      != std::chrono::steady_clock::time_point{}
                                  ? info.cancelRequestStamp
                                  : std::chrono::steady_clock::now();
            info.cancelDeadline = base + std::chrono::milliseconds( timeoutMs );
            ++armed;
            m_armedCancelTaskIds.insert( it.key() );
        }
        m_armedCancelDeadlines += armed;
        if ( armed > 0 )
            ensureWatchdogStartedLocked();
    }
}

unsigned int TaskCenter::cancelWatchdogMs() const
{
    QMutexLocker locker( &m_mutex );
    return m_cancelWatchdogMs;
}

void TaskCenter::setCpuThreadLimit( unsigned int maxThreads )
{
    {
        QMutexLocker locker( &m_mutex );
        sicnu::SchedulerLimits limits = m_budget2.limits();
        limits.cpuThreads = maxThreads;
        m_budget2.setLimits( limits );
        processNextQueuedTasks(); // dynamic availability
    }
    flushPendingLaunches();
    flushPendingSignals();
}

void TaskCenter::setIoWeightLimits( unsigned int diskRead, unsigned int diskWrite,
                                    unsigned int network )
{
    {
        QMutexLocker locker( &m_mutex );
        sicnu::SchedulerLimits limits = m_budget2.limits();
        limits.diskReadWeight = diskRead;
        limits.diskWriteWeight = diskWrite;
        limits.networkWeight = network;
        m_budget2.setLimits( limits );
        processNextQueuedTasks(); // dynamic availability
    }
    flushPendingLaunches();
    flushPendingSignals();
}

void TaskCenter::setInteractiveReservePercent( unsigned int percent )
{
    {
        QMutexLocker locker( &m_mutex );
        sicnu::SchedulerLimits limits = m_budget2.limits();
        limits.interactiveReservePercent = std::min( percent, 100u );
        m_budget2.setLimits( limits );
        processNextQueuedTasks(); // dynamic availability — like the other setters
    }
    flushPendingLaunches();
    flushPendingSignals();
}

TaskCenter::AdmissionDims TaskCenter::admissionDimsLocked( const AlgorithmTaskInfo &task ) const
{
    if ( m_admissionDimsCache.contains( task.taskId ) )
        return m_admissionDimsCache[ task.taskId ];
    // #1097 / #930: never lazy-construct QGIS adapters under m_mutex. Unwarmed
    // tasks get conservative zero dims; enqueueTask / submitPipeline seed the
    // cache outside the lock.
    AdmissionDims dims{};
    m_admissionDimsCache[ task.taskId ] = dims;
    return dims;
}

void TaskCenter::setEstimateResolver( TaskEstimateResolver resolver )
{
    QMutexLocker locker( &m_mutex );
    if ( resolver )
        m_resourceBudget.setEstimateResolver( std::move( resolver ) );
    else
        installDefaultEstimateResolver();
    // A different resolver may produce different estimates: drop the per-task
    // cache so subsequent passes re-resolve (#702). Reviewed P2 fix: entries
    // of ACTIVE tasks are KEPT — the active-set sums were charged with the
    // values these caches produce, and re-resolving a leaving task under a
    // new resolver would subtract a different value (unsigned underflow ->
    // admission wedged until restart). Active tasks keep their charged
    // identity; only idle entries re-resolve.
    purgeAdmissionCachesForIdleTasksLocked();
    // The algorithm-keyed snapshot cache has no per-task notion of "active":
    // candidates are not charged yet, so drop it wholesale — new candidates
    // re-resolve under the new resolver while charged active tasks keep the
    // per-task entries above.
    m_resolveMbCache.clear();
}

unsigned int TaskCenter::resolveEstimateMb( const std::string &algorithmId ) const
{
    QMutexLocker locker( &m_mutex );
    return estimateMbForAlgorithmLocked( algorithmId );
}

unsigned int TaskCenter::estimateMbForAlgorithmLocked( const std::string &algorithmId ) const
{
    // Same rationale as m_estimateMbCache (#702): the registry-backed resolver
    // runs a locked registry lookup and parses descriptor JSON. admissionSnapshot
    // resolves per algorithmId (the candidate has no task id yet), so cache per
    // algorithmId — one parse per algorithm for the process lifetime instead of
    // one per snapshot, all under m_mutex.
    const auto cached = m_resolveMbCache.constFind( algorithmId );
    if ( cached != m_resolveMbCache.constEnd() )
        return cached.value();
    const unsigned int mb = m_resourceBudget.resolve( algorithmId ).ramMb;
    m_resolveMbCache.insert( algorithmId, mb );
    return mb;
}

Json::Value TaskCenter::variantMapToJsonParams( const QVariantMap &params )
{
    Json::Value root( Json::objectValue );
    for ( auto it = params.constBegin(); it != params.constEnd(); ++it )
        root[it.key().toStdString()] = processing::variantToJsonValue( it.value() );
    return root;
}

long TaskCenter::addTaskCompletionCallback( long taskId, TaskCompletionCallback callback )
{
    if ( !callback )
        return 0;
    QMutexLocker locker( &m_mutex );
    auto it = m_tasks.find( taskId );
    if ( it == m_tasks.end() )
        return 0;
    if ( isTerminalStatus( it->status ) )
    {
        // Already terminal: fire inline on the calling thread. Nothing is
        // registered, so there is nothing to remove later.
        // The callback may erase this task after unlock. It needs an owned copy.
        // NOLINTNEXTLINE(performance-unnecessary-copy-initialization)
        const AlgorithmTaskInfo snapshot = *it;
        locker.unlock();
        callback( snapshot );
        return 0;
    }
    const long token = m_nextCompletionToken++;
    m_completionCallbacks[taskId][token] = std::move( callback );
    return token;
}

void TaskCenter::removeTaskCompletionCallback( long taskId, long token )
{
    QMutexLocker locker( &m_mutex );
    auto it = m_completionCallbacks.find( taskId );
    if ( it == m_completionCallbacks.end() )
        return;
    it->remove( token );
    if ( it->isEmpty() )
        m_completionCallbacks.erase( it );
}

void TaskCenter::fireTaskCompletionCallbacks( long taskId )
{
    QMap<long, TaskCompletionCallback> toFire;
    AlgorithmTaskInfo snapshot;
    bool deliver = false;
    {
        QMutexLocker locker( &m_mutex );
        auto it = m_completionCallbacks.find( taskId );
        if ( it != m_completionCallbacks.end() )
        {
            toFire = it.value(); // copy…
            m_completionCallbacks.erase( it ); // …then erase: exactly-once even if a callback re-registers
        }
        const auto infoIt = m_tasks.find( taskId );
        if ( infoIt != m_tasks.end() )
        {
            snapshot = infoIt.value();
            deliver = true;
        }
    }
    if ( !deliver )
        return; // task pruned between erase and snapshot: nothing meaningful to deliver
    // GOAL 04 (run history): exactly-once terminal record for every
    // submission surface — GUI dialogs, CLI pipelines, MCP and copilot/Pi
    // all funnel through this chokepoint; dispatcher-noted flows refine the
    // surface via noteTaskSurface. Runs even when no completion callback was
    // registered. The write never affects the task state — failures degrade
    // to the warning sink inside the store.
    sicnu::run_history::TerminalRun run;
    run.taskId = snapshot.taskId;
    run.algorithmId = snapshot.algorithmId.toStdString();
    run.sourceTag = snapshot.source.toStdString();
    run.startedAtMs = snapshot.startTime.isValid() ? snapshot.startTime.toMSecsSinceEpoch() : 0;
    run.finishedAtMs = snapshot.endTime.isValid() ? snapshot.endTime.toMSecsSinceEpoch() : 0;
    run.params = sicnu::processing::variantToJsonValue( snapshot.parameterMap );
    for ( const QString &line : snapshot.logBuffer )
        run.logLines.push_back( line.toStdString() );
    for ( long parent : snapshot.parentTaskIds )
        run.parentTaskIds.push_back( parent );
    run.resultPayload = snapshot.resultPayload;
    run.statusName = snapshot.status == sicnu::TaskStatus::Completed ? "completed"
                     : snapshot.status == sicnu::TaskStatus::Failed  ? "failed"
                     : snapshot.status == sicnu::TaskStatus::Canceled ? "canceled"
                                                                     : "";
    sicnu::run_history::recordTerminalRun( run );
    for ( const auto &cb : toFire )
        cb( snapshot );
}

TaskAdmissionSnapshot TaskCenter::admissionSnapshot( const QString &algorithmId,
                                                     unsigned int resourceEstimateOverrideMb,
                                                     const QString &source,
                                                     std::optional<LatencyClass> latencyClassOverride ) const
{
    // 12.0 (residual #1097): resolve the registry-dependent inputs — profile,
    // admission dims, isolated-route predicate, RAM estimate — OUTSIDE
    // m_mutex. The adapter lookup can lazy-construct QGIS providers and the
    // estimate resolver takes the registry lock; both stalled the scheduler
    // when they ran inside it.
    const ProviderResourceProfile profile = resolveResourceProfile( algorithmId );
    const bool isolateRoute = processing::shouldRunIsolated( algorithmId );
    const AdmissionDims candidateDims = descriptorDimsForAlgorithm( algorithmId );
    unsigned int resolvedMb = resourceEstimateOverrideMb;
    if ( resolvedMb == 0 )
    {
        TaskEstimateResolver resolverCopy;
        {
            QMutexLocker copyLock( &m_mutex );
            resolverCopy = m_resourceBudget.estimateResolver();
        }
        resolvedMb = estimateMbForAlgorithm( resolverCopy, algorithmId );
    }

    TaskAdmissionSnapshot snap;
    QMutexLocker locker( &m_mutex );

    snap.budgetMb = m_resourceBudget.budgetMb();
    snap.globalLimit = m_globalConcurrencyLimit > 0
                         ? m_globalConcurrencyLimit
                         : defaultLimitForProfile( ProviderResourceProfile::InProcessThread );
    snap.pendingCount = m_liveTaskCount;
    snap.pendingCap = m_maxPendingTasks;
    snap.queueFull = m_maxPendingTasks > 0 && m_liveTaskCount >= m_maxPendingTasks;
    if ( snap.queueFull )
    {
        // Refused outright — not a resource hold: the task is never queued.
        snap.reason = QStringLiteral( "Pending task bound reached (%1/%2)." )
                          .arg( m_liveTaskCount )
                          .arg( m_maxPendingTasks );
        return snap;
    }

    unsigned int runningInProfile = 0;
    unsigned int isolatedCount = 0;
    unsigned int ioHeavyCount = 0;
    for ( const auto &t : m_tasks )
    {
        // Mirror the admission pass exactly: Dispatching holds a slot until
        // the worker reports, Paused holds its slot, Cancelling holds the
        // worker until the terminal record.
        if ( t.status != TaskStatus::Running && t.status != TaskStatus::Cancelling
             && t.status != TaskStatus::Dispatching && t.status != TaskStatus::Paused )
            continue;
        snap.runningCount += 1;
        snap.runningMb += taskEstimateMbLocked( t );
        if ( t.resourceProfile == profile )
            ++runningInProfile;
        if ( t.isolatedRoute )
            ++isolatedCount;
        if ( admissionDimsLocked( t ).ioHeavy )
            ++ioHeavyCount;
    }

    snap.candidateMb = resolvedMb;
    snap.transientActive = m_active.transientChildren;
    snap.transientCap = kMaxTransientChildren;

    if ( snap.runningCount >= snap.globalLimit )
    {
        snap.reason = QStringLiteral( "Global worker slots exhausted (%1/%2)." )
                          .arg( snap.runningCount )
                          .arg( snap.globalLimit );
        return snap;
    }
    if ( m_resourceMonitor.memoryPressureHigh() )
    {
        snap.rssHold = true;
        snap.reason = QStringLiteral( "Process RSS at/above the watermark." );
        return snap;
    }
    const unsigned int profileMax = limitForProfileLocked( profile );
    if ( runningInProfile >= profileMax )
    {
        snap.reason = QStringLiteral( "Profile worker slots exhausted (%1/%2)." ).arg( runningInProfile ).arg( profileMax );
        return snap;
    }
    if ( isolateRoute
         && isolatedCount >= static_cast<unsigned int>( std::max( 1, processing::isolatedJobLimit() ) ) )
    {
        snap.reason = QStringLiteral( "Isolated worker slots exhausted (%1/%2)." )
                          .arg( isolatedCount )
                          .arg( std::max( 1, processing::isolatedJobLimit() ) );
        return snap;
    }
    if ( !m_resourceBudget.canLaunch( snap.runningMb, snap.candidateMb ) )
    {
        snap.reason = QStringLiteral( "RAM budget: projected %1 MiB > budget %2 MiB." )
                          .arg( snap.runningMb + snap.candidateMb )
                          .arg( snap.budgetMb );
        return snap;
    }
    // 12.0: the multi-dimension weight gates the real pass consults. The
    // candidate reports its declared lane; a preflight caller has no queue
    // stamp, so the reserve check evaluates the declared class only.
    // Never-starve mirrors the pass (O7/D6 fidelity): with nothing active a
    // declared estimate never blocks the only candidate.
    if ( m_active.total > 0
         && ( candidateDims.tempDiskMb > 0 || candidateDims.vramMb > 0
              || candidateDims.cpuThreads > 0 || candidateDims.diskReadWeight > 0
              || candidateDims.diskWriteWeight > 0 || candidateDims.networkWeight > 0 ) )
    {
        sicnu::ResourceRequest candidateRequest = candidateDims.toResourceRequest();
        // Evaluate the lane the caller actually declares — an interactive
        // preflight must report the reserve verdict it would get at enqueue.
        candidateRequest.latencyClass =
            latencyClassOverride.value_or( latencyClassForSource( source ) );
        candidateRequest.submitStamp = std::chrono::steady_clock::now();
        candidateRequest.priority = static_cast<int>( TaskPriority::Normal );
        if ( !m_budget2.canLaunch( m_active.usage2, candidateRequest,
                                   std::chrono::steady_clock::now() ) )
        {
            snap.reason = QStringLiteral( "Weight admission: declared dimensions exceed the active-set caps." );
            return snap;
        }
    }
    if ( candidateDims.ioHeavy && m_ioHeavyLimit > 0 && ioHeavyCount >= m_ioHeavyLimit )
    {
        snap.reason = QStringLiteral( "IO-heavy slots exhausted (%1/%2)." )
                          .arg( ioHeavyCount )
                          .arg( m_ioHeavyLimit );
        return snap;
    }
    snap.wouldAdmit = true;
    return snap;
}

void TaskCenter::queueTaskAddedLocked( long taskId )
{
    if ( m_tasks.contains( taskId ) )
    {
        m_pendingTaskAdded.append( m_tasks[taskId] );
        m_waitCondition.wakeAll();
    }
}

void TaskCenter::queueTaskUpdatedLocked( long taskId )
{
    if ( m_tasks.contains( taskId ) )
    {
        m_pendingTaskUpdated.append( m_tasks[taskId] );
        m_waitCondition.wakeAll();
    }
}

void TaskCenter::queueTaskLogLocked( long taskId, const QString &message )
{
    m_pendingLogs.append( PendingLog{ taskId, message } );
}

namespace
{

// Unified-trace adapter (Verification Platform 8.0): map every broadcast task
// snapshot onto one exp.trace.v1 record. flushPendingSignals is THE single
// funnel where task state leaves TaskCenter (outside m_mutex), so this link
// of the chain adds no locking, no polling and no second bookkeeping. Cost
// when tracing is off: one relaxed atomic load per snapshot.
void traceTaskSnapshot( const AlgorithmTaskInfo &info )
{
    if ( !sicnu::runtime::observability::trace::Trace::enabled() )
        return;
    using sicnu::runtime::observability::trace::TraceEvent;
    using sicnu::runtime::observability::trace::Trace;
    TraceEvent trace;
    if ( info.pipelineId > 0 )
        trace.run = "pipeline-" + std::to_string( info.pipelineId );
    trace.task = std::to_string( info.taskId );
    trace.job = info.jobId;
    trace.op = info.algorithmId.toStdString();
    trace.event = "task_status";
    switch ( info.status )
    {
    case sicnu::TaskStatus::Completed:
        trace.status = "ok";
        break;
    case sicnu::TaskStatus::Failed:
        trace.status = "error";
        trace.detail = info.errorMessage.toStdString();
        break;
    case sicnu::TaskStatus::Canceled:
        trace.status = "cancelled";
        trace.detail = info.errorMessage.toStdString();
        break;
    case sicnu::TaskStatus::Cancelling:
        // Distinct from the final Canceled so consumers can classify an
        // in-flight cancellation attempt.
        trace.status = "cancelling";
        break;
    case sicnu::TaskStatus::Running:
        trace.phase = "start";
        break;
    case sicnu::TaskStatus::Queued:
    case sicnu::TaskStatus::Paused:
    case sicnu::TaskStatus::WaitingResource:
    case sicnu::TaskStatus::Dispatching:
        // In-flight, not yet running: visible as pending, no status verdict.
        trace.phase = "pending";
        break;
    default:
        break;
    }
    if ( info.status == sicnu::TaskStatus::Completed && info.startTime.isValid()
         && info.endTime.isValid() )
    {
        trace.durationUs = static_cast<long long>(
            info.startTime.msecsTo( info.endTime ) ) * 1000;
    }
    Trace::publish( trace );
}

} // namespace

void TaskCenter::flushPendingSignals()
{
    // Drain until empty so nested mutations from slots still surface.
    for ( ;; )
    {
        QList<AlgorithmTaskInfo> added;
        QList<AlgorithmTaskInfo> updated;
        QList<PendingLog> logs;
        bool havePayloads = false;
        {
            QMutexLocker locker( &m_mutex );
            havePayloads = !m_pendingTaskAdded.isEmpty() || !m_pendingTaskUpdated.isEmpty()
                           || !m_pendingLogs.isEmpty() || !m_pendingOwnedCancels.isEmpty();
            if ( havePayloads )
            {
                added.swap( m_pendingTaskAdded );
                updated.swap( m_pendingTaskUpdated );
                logs.swap( m_pendingLogs );
            }
        }
        if ( !havePayloads )
            return;
        for ( const auto &info : added )
        {
            traceTaskSnapshot( info );
            emit taskAdded( info );
        }
        for ( const auto &info : updated )
        {
            traceTaskSnapshot( info );
            emit taskUpdated( info );
        }
        for ( const auto &log : logs )
            emit taskLogAdded( log.taskId, log.message );
        // 9.0 M1: staged terminal-cancels for orphaned owned children
        // (invariant I9) — processed between signal batches so slots observe
        // a converging lifecycle. A canceled child that owned grandchildren
        // stages them (setTaskStatusLocked terminal hook); this loop keeps
        // going until the staging list is empty.
        flushOwnedCancels();
    }
}

void TaskCenter::flushOwnedCancels()
{
    // Called from flushPendingSignals WITHOUT m_mutex held. Each staged
    // owned child (and its DAG descendants, exactly like cancelTask's target
    // collection) gets the standard cascade-cancel path: terminal Canceled
    // for queued work, Cancelling + lock-free engine cancel for dispatched
    // work, completion callbacks fired. Children staged recursively by the
    // setTaskStatusLocked terminal hook are picked up by the loop below.
    for ( ;; )
    {
        QList<long> ownedCancels;
        std::vector<std::pair<std::string, long>> jobCancelTargets;
        QList<QPointer<QgsTask>> handlesToCancel;
        QList<long> cascadeCanceledIds;
        QStringList scratchPathsToUnlink;
        {
            QMutexLocker locker( &m_mutex );
            ownedCancels.swap( m_pendingOwnedCancels );
            if ( ownedCancels.isEmpty() )
                return;
            QList<long> targets;
            for ( long childId : ownedCancels )
            {
                if ( !targets.contains( childId ) )
                    targets.append( childId );
                const QList<long> descendants = collectTransitiveDescendantsLocked( childId );
                for ( long descendantId : descendants )
                    if ( !targets.contains( descendantId ) )
                        targets.append( descendantId );
            }
            cascadeCancelTargetsLocked( targets, /*userRootId=*/-1,
                                        QStringLiteral( "cancellation" ),
                                        /*cleanupScratchOutputs=*/false,
                                        cascadeCanceledIds, jobCancelTargets,
                                        handlesToCancel, scratchPathsToUnlink,
                                        TaskCancelReason::StructuredJoin );
        }
        unlinkScratchOutputs( scratchPathsToUnlink );
        dispatchPendingCancels( handlesToCancel, jobCancelTargets,
                                QStringLiteral(
                                    "Canceled: owning task reached a terminal state first (structured join)" ),
                                TaskCancelReason::StructuredJoin );
        for ( long id : cascadeCanceledIds )
            fireTaskCompletionCallbacks( id );
    }
}

QList<long> TaskCenter::collectTransitiveDescendantsLocked( long rootTaskId ) const
{
    // Invert the parent links once, then a single BFS from the root: O(V+E)
    // with a small map, instead of the previous iterate-until-no-change scan
    // whose worst case was quadratic in live tasks - all while holding
    // m_mutex on every failure/cancel path.
    // 9.0 M1: the frontier walks BOTH edge families — DAG data-dependency
    // edges (parentTaskIds) and structured-ownership edges (m_ownedChildren)
    // — so cancelling a running owner cancels its submitted children
    // immediately, not only after the owner's executor unwinds to terminal.
    QHash<long, QVector<long>> childrenOf;
    for ( auto it = m_tasks.begin(); it != m_tasks.end(); ++it )
    {
        if ( isTerminalStatus( it.value().status ) )
            continue;
        for ( long parentId : it.value().parentTaskIds )
            childrenOf[parentId].append( it.key() );
    }
    for ( auto it = m_ownedChildren.constBegin(); it != m_ownedChildren.constEnd(); ++it )
        childrenOf[it.key()].append( it.value() );

    QList<long> descendants;
    QSet<long> visited;
    visited.insert( rootTaskId );
    QVector<long> frontier{ rootTaskId };
    while ( !frontier.isEmpty() )
    {
        const long current = frontier.takeLast();
        for ( long childId : childrenOf.value( current ) )
        {
            if ( visited.contains( childId ) )
                continue;
            visited.insert( childId );
            descendants.append( childId );
            frontier.append( childId );
        }
    }
    return descendants;
}

QVariant TaskCenter::substituteVariantRecursive( const QVariant &value,
                                                const std::function<std::string( const sicnu::workflow::PlaceholderRef & )> &resolver,
                                                bool *changed )
{
    if ( value.typeId() == QMetaType::QString )
    {
        const std::string raw = value.toString().toStdString();
        const std::string sub = sicnu::workflow::substitutePlaceholders( raw, resolver );
        if ( sub == raw )
            return value; // no substitution: return the shared original, no detach
        if ( changed )
            *changed = true;
        return QString::fromStdString( sub );
    }
    if ( value.typeId() == QMetaType::QVariantList )
    {
        QVariantList list = value.toList();
        bool mutated = false;
        for ( int i = 0; i < list.size(); ++i )
        {
            const QVariant substituted = substituteVariantRecursive( list[i], resolver, changed );
            if ( substituted != list[i] )
            {
                list[i] = substituted;
                mutated = true;
            }
        }
        return mutated ? list : value; // unchanged tree: keep the COW-shared original
    }
    if ( value.typeId() == QMetaType::QVariantMap )
    {
        QVariantMap map = value.toMap();
        bool mutated = false;
        for ( auto it = map.begin(); it != map.end(); ++it )
        {
            const QVariant substituted = substituteVariantRecursive( it.value(), resolver, changed );
            if ( substituted != it.value() )
            {
                it.value() = substituted;
                mutated = true;
            }
        }
        return mutated ? map : value;
    }
    return value;
}

// #1780 (WE-21): scan substituted task parameters for a step/task
// placeholder that survived resolution. Env refs are excluded — env
// expansion policy lives in the workflow substitution layer (#1776).
QString firstUnresolvedStepPlaceholder( const QVariantMap &params )
{
    std::function<QString( const QVariant & )> visit = [&]( const QVariant &value ) -> QString {
        if ( value.type() == QVariant::Map )
        {
            const QVariantMap map = value.toMap();
            for ( auto it = map.cbegin(); it != map.cend(); ++it )
            {
                const QString hit = visit( it.value() );
                if ( !hit.isEmpty() )
                    return hit;
            }
        }
        else if ( value.type() == QVariant::List )
        {
            const QVariantList list = value.toList();
            for ( const QVariant &item : list )
            {
                const QString hit = visit( item );
                if ( !hit.isEmpty() )
                    return hit;
            }
        }
        else if ( value.type() == QVariant::String )
        {
            const std::string text = value.toString().toStdString();
            for ( const auto &ref : sicnu::workflow::parsePlaceholders( text ) )
            {
                if ( !ref.isEnvVar )
                    return QString::fromStdString( ref.rawRef );
            }
        }
        return QString();
    };
    for ( auto it = params.cbegin(); it != params.cend(); ++it )
    {
        const QString hit = visit( it.value() );
        if ( !hit.isEmpty() )
            return hit;
    }
    return QString();
}

void TaskCenter::applyPlaceholdersForTask( long taskId )
{
    if ( !m_tasks.contains( taskId ) )
        return;

    auto resolveRef = [&]( const sicnu::workflow::PlaceholderRef &ref ) -> std::string {
        // #1779 (WE-20): ${task.parent} with MULTIPLE parents is ambiguous —
        // binding to whichever parent is listed first made the data flow
        // arbitrary. An explicit ref (step id or ${task.<id>}) stays valid;
        // the keyword form only resolves when exactly one parent exists.
        // Ambiguous/unresolvable refs stay raw here and the #1780 launch
        // gate refuses the task with a typed error.
        if ( ref.isParentKeyword && m_tasks[taskId].parentTaskIds.size() > 1 )
            return ref.rawRef;
        for ( long parentId : m_tasks[taskId].parentTaskIds )
        {
            if ( !m_tasks.contains( parentId ) )
                continue;

            const QString parentStepId = m_tasks[parentId].stepId;
            bool isMatch = false;
            if ( !parentStepId.isEmpty() && ref.stepId == parentStepId.toStdString() )
            {
                isMatch = true;
            }
            else if ( ref.parentTaskId == parentId || ref.isParentKeyword )
            {
                isMatch = true;
            }

            if ( isMatch )
            {
                // Port-aware resolution shared with the resume path (#727):
                // exact resultPayload[portName] -> canonical output ->
                // case-insensitive port scan; empty leaves the placeholder
                // unresolved on both paths.
                const std::string resolved = sicnu::workflow::resolvePlaceholderPort(
                    m_tasks[parentId].resultPayload,
                    m_tasks[parentId].outputLayerPath.toStdString(),
                    ref.portName );
                if ( !resolved.empty() )
                    return resolved;
                return ref.rawRef;
            }
        }
        return ref.rawRef;
    };

    QVariantMap &pMap = m_tasks[taskId].parameterMap;
    bool paramsChanged = false;
    for ( auto pIt = pMap.begin(); pIt != pMap.end(); ++pIt )
    {
        const QVariant substituted = substituteVariantRecursive( pIt.value(), resolveRef, &paramsChanged );
        if ( substituted != pIt.value() )
            pIt.value() = substituted;
    }

    // Only re-serialize the seeded JobRequest when a substitution actually
    // changed the parameters: the launch path re-serializes on its own, so
    // paying the map->JSON conversion on every scheduling pass for unchanged
    // parameters is pure overhead.
    if ( m_tasks[taskId].hasJobRequest && paramsChanged )
    {
        sicnu::jobs::JobRequest &req = m_tasks[taskId].jobRequest;
        req.params = variantMapToJsonParams( pMap );
    }

    refreshDeclaredOutputPath( m_tasks[taskId] );
}


void TaskCenter::updatePipelineForTaskLocked( long taskId )
{
    if ( !m_tasks.contains( taskId ) )
        return;

    const long pipelineId = m_tasks[taskId].pipelineId;
    if ( pipelineId < 0 || !m_pipelines.contains( pipelineId ) )
        return;

    PipelineExecutionInfo &pipe = m_pipelines[pipelineId];
    const QString stepId = m_tasks[taskId].stepId;
    if ( !stepId.isEmpty() )
        pipe.stepStatuses[stepId.toStdString()] = m_tasks[taskId].status;

    if ( m_tasks[taskId].status == TaskStatus::Failed
         || m_tasks[taskId].status == TaskStatus::Canceled )
    {
        pipe.isFailed = true;
        if ( pipe.errorMessage.isEmpty() )
            pipe.errorMessage = m_tasks[taskId].errorMessage;
    }

    bool allTerminal = !pipe.stepToTaskId.isEmpty();
    bool anyFailed = false;
    for ( auto it = pipe.stepToTaskId.begin(); it != pipe.stepToTaskId.end(); ++it )
    {
        if ( !m_tasks.contains( it.value() ) )
        {
            allTerminal = false;
            break;
        }
        const TaskStatus st = m_tasks[it.value()].status;
        if ( !isTerminalStatus( st ) )
        {
            // Fused members are never scheduled. Only the member whose
            // declared output is the artifact the fused executor wrote is
            // completed; any other member must not pin the pipeline open.
            const AlgorithmTaskInfo &stepTask = m_tasks[it.value()];
            if ( stepTask.fusedMember )
            {
                QString declared = stepTask.outputLayerPath;
                if ( declared.isEmpty() )
                    declared = findOutputPathInParams( stepTask.parameterMap );
                QString produced;
                for ( auto prodIt = pipe.stepToTaskId.constBegin();
                      prodIt != pipe.stepToTaskId.constEnd(); ++prodIt )
                {
                    const auto prodTask = m_tasks.constFind( prodIt.value() );
                    if ( prodTask == m_tasks.constEnd() || prodTask->fusedMember
                         || prodTask->status != TaskStatus::Completed
                         || !prodTask->resultPayload.isObject()
                         || !prodTask->resultPayload.isMember( "fused" ) )
                        continue;
                    produced = outputPathFromResult( prodTask->resultPayload );
                    if ( !produced.isEmpty() )
                        break;
                }
                if ( produced.isEmpty() || declared != produced )
                    continue;
            }
            allTerminal = false;
            break;
        }
        if ( st == TaskStatus::Failed || st == TaskStatus::Canceled )
            anyFailed = true;
    }

    if ( allTerminal )
    {
        pipe.isCompleted = true;
        pipe.isFailed = anyFailed;
    }
}

long TaskCenter::enqueueTask( const QString &algorithmId,
                              const QVariantMap &params,
                              bool autoLoad,
                              TaskPriority priority,
                              const QList<long> &parentTaskIds,
                              bool autoDispatch,
                              unsigned int resourceEstimateOverrideMb,
                              const QString &source,
                              std::optional<LatencyClass> latencyClassOverride )
{
    if ( m_isShuttingDown.load() )
        return -1; // no new work after shutdown (#684)
    // #1454-5: guarded snapshot — a host destroying its DataManager without
    // shutdown() nulls this between the snapshot and the lock-free use.
    QPointer<sicnu::data::DataManager> catalogForWarm;
    TaskEstimateResolver estimateResolverCopy;
    // 8.0 WP-F (review P1 fix): the remote-identity probe is network I/O —
    // perform it HERE, lock-free on the submitting thread, so the collector's
    // resolver consult under m_mutex resolves from the warm session cache.
    // 12.0: also snapshot the estimate resolver so the RAM estimate resolves
    // lock-free below instead of under m_mutex (residual #1097).
    {
        QMutexLocker catalogLocker( &m_mutex );
        catalogForWarm = m_catalog;
        estimateResolverCopy = m_resourceBudget.estimateResolver();
    }
    sicnu::temporal::warmExecutionIdentityCache( catalogForWarm.data(), params );
    // #1097 / #930: QGIS registry lazy-construction (and descriptor JSON) must
    // not run under m_mutex — first touch of an unknown provider id builds
    // QgsProcessingAlgorithm adapters and would stall every terminal /
    // progress / cancel. Resolve the adapter + admission dims + resource
    // profile + RAM estimate HERE, lock-free.
    QString warmedAlgorithmName = algorithmId;
    const AdmissionDims warmedDims =
        descriptorDimsForAlgorithm( algorithmId, &warmedAlgorithmName );
    const ProviderResourceProfile warmedProfile = resolveResourceProfile( algorithmId );
    const QStringList warmedDeclaredFileOutputs = declaredFileOutputsForAlgorithm( algorithmId );
    const unsigned int warmedEstimateMb =
        estimateMbForAlgorithm( estimateResolverCopy, algorithmId );
    long id = -1;
    std::optional<PendingSubmissionFingerprint> pendingFingerprint;
    {
        QMutexLocker locker( &m_mutex );
        // Recheck under the lock: shutdown()'s finalization pass could have
        // completed between the atomic read above and here, and a task
        // inserted afterwards would strand in Queued forever with its
        // completion callbacks never firing (review P1).
        if ( m_isShuttingDown.load() )
            return -1;
        // 12.0 D3 bounded queue: refuse (never silently drop) when the live
        // task count is saturated — the same -1 sentinel as shutdown, plus a
        // telemetry increment so the refusal is observable.
        if ( m_maxPendingTasks > 0 && m_liveTaskCount >= m_maxPendingTasks )
        {
            sicnu::runtime::observability::ExecutionTelemetry::instance().increment(
                sicnu::runtime::observability::Counter::TasksRefused );
            traceTaskEvent( "admission", "queue_full", -1, algorithmId,
                            QStringLiteral( "pending=%1 cap=%2" )
                                .arg( m_liveTaskCount )
                                .arg( m_maxPendingTasks ) );
            return -1;
        }
        id = m_nextTaskId++;
        AlgorithmTaskInfo info;
        info.taskId = id;
        info.algorithmId = algorithmId;
        info.priority = priority;
        info.parentTaskIds = parentTaskIds;
        info.autoDispatch = autoDispatch;
        info.resourceProfile = warmedProfile;
        info.resourceEstimateOverrideMb = resourceEstimateOverrideMb;
        info.source = source;
        info.enqueueSteadyStamp = std::chrono::steady_clock::now();
        info.effectivePriority = static_cast<int>( priority );
        // 12.0 D2: an explicit lane wins over the source→lane map.
        info.latencyClass = latencyClassOverride.value_or( latencyClassForSource( source ) );
        if ( warmedEstimateMb > 0 )
        {
            info.resolvedEstimateMb = warmedEstimateMb;
            info.estimateResolved = true;
        }

        // 9.0 M0/M1 structured hierarchy stamp (immutable after creation):
        // a submission from a JobEngine worker thread gets the bounded
        // transient admission allowance (#862), and — when the worker is
        // running a tracked task — an explicit ownership edge for join and
        // cancellation propagation.
        info.workerOriginated = sicnu::jobs::JobEngine::isWorkerThread();
        if ( info.workerOriginated )
        {
            const std::string &ownerJobId = sicnu::jobs::JobEngine::currentJobId();
            if ( !ownerJobId.empty() )
            {
                const auto ownerIt = m_taskByJobId.constFind( ownerJobId );
                if ( ownerIt != m_taskByJobId.constEnd() )
                    info.ownerTaskId = ownerIt.value();
            }
        }

        info.algorithmName = warmedAlgorithmName;

        info.status = TaskStatus::Queued;
        info.progressPercentage = 0.0;
        info.startTime = taskTimestampUtc();
        info.parameterMap = params;
        info.autoLoadLayer = autoLoad;

        info.declaredFileOutputNames = warmedDeclaredFileOutputs;
        refreshDeclaredOutputPath( info );

        appendTaskLogLocked( info.logBuffer, QString( QStringLiteral( "[%1] Task queued with priority %2." ) )
                                 .arg( info.startTime.toString( QStringLiteral( "yyyy-MM-dd hh:mm:ss" ) ) )
                                 .arg( static_cast<int>( priority ) ) );

        m_tasks[id] = info;
        ++m_liveTaskCount;
        sicnu::runtime::observability::ExecutionTelemetry::instance().increment(
            sicnu::runtime::observability::Counter::TasksSubmitted );
        // Seed so admissionDimsLocked never re-enters the QGIS registry under
        // m_mutex for this task (#1097).
        m_admissionDimsCache[id] = warmedDims;
        if ( m_tasks[id].ownerTaskId > 0 )
            m_ownedChildren.insert( m_tasks[id].ownerTaskId, id );
        // 8.0 WP-A: derived admission state for the new task (children index,
        // incomplete-parent counts, ready-heap / manual-queue registration).
        registerParentLinksLocked( m_tasks[id] );
        if ( m_tasks[id].autoDispatch )
            pushReadyCandidateLocked( id );
        else if ( parentsSatisfiedLocked( m_tasks[id] ) )
            m_manualQueued.append( id );
        queueTaskAddedLocked( id );

        // Submission-time execution fingerprint (#726): computed ONCE here on
        // the submitting thread (catalog affinity holds), so downstream /
        // re-admitted tasks never fingerprint on JobEngine worker threads. A
        // placeholder reference to a parent task chains the parent's
        // fingerprint as the input identity.
        const QList<long> fingerprintParents = info.parentTaskIds;
        UpstreamResolver resolver =
            [this, fingerprintParents]( const sicnu::workflow::PlaceholderRef &ref,
                                        const QString & ) -> UpstreamResolution {
            // #1779 (WE-20): the keyword parent ref is only meaningful with
            // exactly one parent; with several it must not fingerprint
            // against an arbitrary first pick.
            if ( ref.isParentKeyword && fingerprintParents.size() > 1 )
                return {};
            for ( long parentId : fingerprintParents )
            {
                const auto parentIt = m_tasks.constFind( parentId );
                if ( parentIt == m_tasks.constEnd() )
                    continue;
                const AlgorithmTaskInfo &parent = parentIt.value();
                bool isMatch = false;
                if ( !parent.stepId.isEmpty() && ref.stepId == parent.stepId.toStdString() )
                    isMatch = true;
                else if ( ref.parentTaskId == parentId || ref.isParentKeyword )
                    isMatch = true;
                if ( !isMatch )
                    continue;
                UpstreamResolution upstream;
                upstream.producerTaskId = parentId;
                upstream.declaredOutputPath = findOutputPathInParams( parent.parameterMap );
                if ( upstream.declaredOutputPath.isEmpty() )
                    upstream.declaredOutputPath = parent.outputLayerPath;
                return upstream;
            }
            return {};
        };
        pendingFingerprint = prepareSubmissionFingerprintLocked( id, resolver );
        if ( !pendingFingerprint )
        {
            // Fast path (no fingerprint — the default configuration): nothing
            // to resolve, so the admission pass stays inside this same
            // critical section and the ordering is unchanged.
            processNextQueuedTasks();
        }
    }
    if ( pendingFingerprint )
    {
        // Review P1 (hard): the input-identity collector can invoke the
        // installed execution-identity resolver — a BLOCKING network probe —
        // which must never run under m_mutex (it would stall every
        // admission, progress and cancel for the whole scheduler). Resolve
        // with no lock held; commit re-acquires the mutex only for the
        // in-memory record, so the record still precedes the first
        // admission pass exactly as before.
        commitSubmissionFingerprint( std::move( *pendingFingerprint ) );
        QMutexLocker locker( &m_mutex );
        processNextQueuedTasks();
    }
    flushPendingLaunches();
    flushPendingSignals();
    return id;
}

long TaskCenter::submitJob( const sicnu::jobs::JobRequest &request )
{
    return submitJobImpl( request, {}, {}, true, TaskPriority::Normal, {} );
}

long TaskCenter::submitJob( const sicnu::jobs::JobRequest &request,
                            JobExecutor executor,
                            CancelHook onCancel,
                            bool autoLoad,
                            TaskPriority priority,
                            const QList<long> &parentTaskIds )
{
    return submitJobImpl( request, std::move( executor ), std::move( onCancel ), autoLoad, priority,
                          parentTaskIds );
}

long TaskCenter::submitJobImpl( const sicnu::jobs::JobRequest &request,
                                JobExecutor executor,
                                CancelHook onCancel,
                                bool autoLoad,
                                TaskPriority priority,
                                const QList<long> &parentTaskIds,
                                std::optional<LatencyClass> latencyClassOverride )
{
    ensureJobListener();

    if ( m_isShuttingDown.load() )
        return -1; // no new work after shutdown (#684)

    QVariantMap params = sicnu::processing::jsonParamsToVariantMap( request.params );

    // ONE admission path (#683/#686): submitJob used to bypass the gated
    // auto-dispatch pipeline and hand the job straight to JobEngine (marking
    // the task Running before any worker existed, with no cancel-during-submit
    // recheck). Stage through the same queue as everyone else: the task is
    // enqueued tracking-only, then armed with its request/executor under the
    // lock and admitted by processNextQueuedTasks (slots / RSS / RAM budget /
    // priority). Executors never run before admission because autoDispatch is
    // only flipped inside the same critical section.
    const long taskId = enqueueTask( QString::fromStdString( request.algorithmId ), params, autoLoad,
                                     priority, parentTaskIds, false, 0,
                                     QString::fromStdString( request.source ),
                                     latencyClassOverride );
    if ( taskId < 0 )
        return -1;

    {
        QMutexLocker locker( &m_mutex );
        auto it = m_tasks.find( taskId );
        if ( it == m_tasks.end() )
            return -1; // cleared concurrently (shutdown)
        if ( m_isShuttingDown.load() )
        {
            // Shutdown slipped between enqueue and arming: no launch will
            // ever happen. Finalize inline so callers/waiters resolve.
            it->cancelReason = sicnu::TaskCancelReason::Shutdown;
            setTaskStatusLocked( *it, TaskStatus::Canceled );
            it->errorMessage = QStringLiteral( "Canceled: application is shutting down" );
            it->endTime = taskTimestampUtc();
            queueTaskUpdatedLocked( taskId );
        }
        else
        {
            it->jobRequest = request;
            it->jobRequest.clientTag = "task:" + std::to_string( taskId );
            it->hasJobRequest = true;
            it->jobExecutor = std::move( executor );
            it->jobCancelHook = std::move( onCancel );
            it->autoDispatch = true;
            // Reviewed P1 fix: arming flips the task OUT of the legacy
            // manual-placeholder list (enqueue registered it there because
            // autoDispatch was still false) — a stale entry would be fed to
            // the legacy per-pass placeholder loop forever.
            m_manualQueued.removeOne( taskId );
            // 8.0 WP-A: the task just became a launch candidate.
            pushReadyCandidateLocked( taskId );
            processNextQueuedTasks();
        }
    }
    flushPendingLaunches();
    flushPendingSignals();
    if ( m_isShuttingDown.load() )
        fireTaskCompletionCallbacks( taskId );
    return taskId;
}

void TaskCenter::ensureJobListener()
{
    // Single replacing slot: re-claim it on every submit so a test-side reset
    // (shutdownForTests / EngineGuard) cannot permanently detach bookkeeping.
    sicnu::jobs::JobEngine::instance().setListener(
      [this]( const sicnu::jobs::JobRecord &record ) { onJobRecord( record ); } );
}

void TaskCenter::onJobRecord( const sicnu::jobs::JobRecord &record )
{
    // 12.0 D4: opportunistic watchdog pass — any engine event is a chance to
    // finalize a sibling's stranded Cancelling (early-outs when unarmed).
    enforceCancelDeadlines();
    // 12.0 D8 fault injection: swallowing the listener record exercises the
    // real lost-record path — a dropped terminal record strands the task in
    // Cancelling until the watchdog deadline finalizes it (and any record
    // arriving after that finalization is a foreign-job no-op).
    if ( SICNU_FAULT_POINT( "taskcenter.jobrecord" ) )
        return;
    long taskId = -1;
    {
        QMutexLocker locker( &m_mutex );
        // A job retired by an auto-retry must never resurface: its late
        // Failed/terminal record would otherwise be recovered through the
        // clientTag path while the resurrected task's jobId is still empty,
        // re-delivering the old failure (double retry / duplicate dispatch).
        if ( m_retiredJobIds.contains( QString::fromStdString( record.id ) ) )
            return;
        auto it = m_taskByJobId.find( record.id );
        if ( it != m_taskByJobId.end() )
        {
            taskId = it.value();
        }
        else if ( !record.request.clientTag.empty() )
        {
            // Rapid completion race guard (#799): recover taskId from clientTag if not yet mapped
            std::string tag = record.request.clientTag;
            if ( tag.rfind( "task:", 0 ) == 0 )
                tag = tag.substr( 5 );
            bool ok = false;
            long parsedId = QString::fromStdString( tag ).toLong( &ok );
            // #1097: refuse clientTag recovery when the task already tracks a
            // different (retry) jobId — a late terminal record for the dead job
            // must not overwrite the retry or re-deliver the old failure.
            if ( ok && m_tasks.contains( parsedId ) && !isTerminalStatus( m_tasks[parsedId].status )
                 && ( m_tasks[parsedId].jobId.empty() || m_tasks[parsedId].jobId == record.id ) )
            {
                taskId = parsedId;
                m_taskByJobId[record.id] = taskId;
                m_tasks[taskId].jobId = record.id;
            }
        }
        if ( taskId == -1 )
            return; // job not submitted through Task Center (e.g. direct engine use in tests)
    }
    processJobRecord( taskId, record );
}

void TaskCenter::processJobRecord( long taskId, const sicnu::jobs::JobRecord &record )
{
    // Same delta semantics as the retired watcher thread (ADR 0051): forward
    // changed progress, new log lines, and exactly one terminal transition.
    {
        QMutexLocker locker( &m_mutex );
        if ( !m_tasks.contains( taskId ) || isTerminalStatus( m_tasks[taskId].status ) )
            return; // task gone, or stale/duplicate record (catch-up vs listener)
    }

    // The engine's startedAtMs is the ONLY authoritative "a worker actually
    // started this job" stamp (#686): startTime must reflect it, never the
    // enqueue timestamp seeded at submission. Latch it on the first record that
    // carries it — BEFORE any terminal transition. A fast task whose Succeeded
    // record is processed ahead of its Running record would otherwise keep
    // startTime at the enqueue time, which precedes every parent's endTime and
    // reads back as a spurious DAG ordering violation. startedAtMs is stamped
    // once per job, so the guard makes this monotonic and idempotent across the
    // Running/progress/Succeeded records (order-independent latch).
    if ( record.startedAtMs > 0 )
    {
        QMutexLocker locker( &m_mutex );
        auto it = m_tasks.find( taskId );
        if ( it != m_tasks.end()
             && ( !it->startTime.isValid()
                  || it->startTime.toMSecsSinceEpoch() < record.startedAtMs ) )
        {
            it->startTime = QDateTime::fromMSecsSinceEpoch( record.startedAtMs, Qt::UTC );
        }
    }

    // The engine's Running record is the ONLY sanctioned source for the
    // caller-facing Running status: a worker actually picked the job
    // (#686). Dispatching → Running here. The run-start latch lives above so it
    // survives terminal-record-first delivery and is not repeated here.
    if ( record.state == sicnu::jobs::JobState::Running )
    {
        bool flipped = false;
        {
            QMutexLocker locker( &m_mutex );
            auto it = m_tasks.find( taskId );
            if ( it != m_tasks.end()
                 && ( it->status == TaskStatus::Queued || it->status == TaskStatus::WaitingResource
                      || it->status == TaskStatus::Dispatching ) )
            {
                setTaskStatusLocked( *it, TaskStatus::Running );
                updatePipelineForTaskLocked( taskId );
                queueTaskUpdatedLocked( taskId );
                flipped = true;
            }
        }
        if ( flipped )
            flushPendingSignals(); // deliver the honest Running state promptly
    }

    if ( record.progress >= 0.0 )
    {
        bool changed = false;
        {
            QMutexLocker locker( &m_mutex );
            const double last = m_lastForwardedProgress.value( taskId, -2.0 );
            if ( record.progress != last )
            {
                m_lastForwardedProgress[taskId] = record.progress;
                changed = true;
            }
        }
        if ( changed )
            updateTaskProgress( taskId, record.progress );
    }

    // Copy the not-yet-forwarded slice out under the lock and append it
    // outside: the old check-then-act let two racing updaters (listener
    // record vs. submit-time catch-up record) both read the same `forwarded`
    // count and append the same lines twice (#616).
    std::vector<QString> newLines;
    {
        QMutexLocker locker( &m_mutex );
        const std::size_t forwarded = m_forwardedLogCounts.value( taskId, 0 );
        if ( record.logLinesOffset > 0 )
        {
            // Delta record from the engine (#638): logLines holds only the
            // lines appended since the previous notify, starting at engine
            // index (logLinesOffset - 1); the engine-side cursor guarantees
            // each line is shipped exactly once BY THE ENGINE. The
            // submit-time catch-up snapshot (cumulative) races this consumer
            // from the submitting thread, so skip any delta line whose
            // engine index was already forwarded instead of blindly
            // appending - the two producers must stay idempotent.
            const std::size_t first = record.logLinesOffset - 1;
            std::size_t seen = m_forwardedLogCounts.value( taskId, 0 );
            for ( std::size_t i = 0; i < record.logLines.size(); ++i )
            {
                const std::size_t engineIndex = first + i;
                if ( engineIndex < seen )
                    continue;
                newLines.push_back( QString::fromStdString( record.logLines[i].text ) );
                seen = engineIndex + 1;
            }
            m_forwardedLogCounts[taskId] = seen;
        }
        else
        {
            // Cumulative record (progress copies, engine-internal appends,
            // submit-time catch-up): #1705 retention means size() is only
            // the RETAINED window, not the absolute appended count —
            // droppedLogLines is the base of that window. Translate into
            // the ABSOLUTE line space the delta branch above indexes (R22
            // REVIEW_R2 R2-F3/F6): compare and store droppedLogLines +
            // size(), and slice the window from max(forwarded, dropped).
            // Without eviction (dropped == 0) this degenerates exactly to
            // the historical slice [forwarded, size()). A forwarded <
            // dropped gap means lines the retention already evicted before
            // any consumer saw them — unrecoverable by design, the slice
            // then starts at the window's front.
            const std::size_t absTotal = record.droppedLogLines + record.logLines.size();
            if ( absTotal > forwarded )
            {
                const std::size_t start =
                    std::max( forwarded, record.droppedLogLines ) - record.droppedLogLines;
                for ( std::size_t i = start; i < record.logLines.size(); ++i )
                    newLines.push_back( QString::fromStdString( record.logLines[i].text ) );
                m_forwardedLogCounts[taskId] = absTotal;
            }
        }
    }
    for ( const QString &line : newLines )
        appendTaskLog( taskId, line );

    if ( record.state == sicnu::jobs::JobState::Succeeded )
    {
        QVariantMap results;
        for ( const auto &name : record.result.getMemberNames() )
        {
            // Environment readiness returns paths as metadata, not Data Assets.
            if ( record.request.algorithmId != "python:environment" && record.result[name].isString() )
                results.insert( QString::fromStdString( name ),
                                QString::fromStdString( record.result[name].asString() ) );
        }
        markTaskCompleted( taskId, results, record.result );
    }
    else if ( record.state == sicnu::jobs::JobState::Cancelled )
    {
        // Review A-F6: a Cancelled record with NO TaskCenter request stamp
        // (preserve-on-None below keeps cascades' stamps) is engine-side —
        // labeling it "user" would be exactly the M3 mislabeling.
        markTaskCanceled( taskId, QStringLiteral( "Task canceled" ),
                          TaskCancelReason::Engine );
    }
    else if ( record.state == sicnu::jobs::JobState::Failed )
    {
        markTaskFailed( taskId, QString::fromStdString( record.error ) );
    }
    else
    {
        return; // Queued/Running records keep the per-task dispatch state
    }

    // Terminal job: release per-task dedup/dispatch state.
    QMutexLocker locker( &m_mutex );
    m_forwardedLogCounts.remove( taskId );
    m_lastForwardedProgress.remove( taskId );
    g_lastEmittedTaskProgress.remove( taskId );
    m_taskByJobId.remove( record.id );
}

unsigned int TaskCenter::taskEstimateMbLocked( const AlgorithmTaskInfo &task ) const
{
    if ( task.resourceEstimateOverrideMb > 0 )
        return task.resourceEstimateOverrideMb;
    // 12.0 (residual #1097): production submissions warm the estimate on the
    // submitting thread before the record is inserted — never re-enter the
    // registry under m_mutex.
    if ( task.estimateResolved )
        return task.resolvedEstimateMb;
    // #702: the registry-backed resolver takes the registry mutex (and reads
    // descriptor JSON) — re-running it for every active task on every
    // scheduling pass under m_mutex was pure repeat work. An algorithm's
    // estimate never changes for a given task, so cache it per task id.
    const auto cached = m_estimateMbCache.constFind( task.taskId );
    if ( cached != m_estimateMbCache.constEnd() )
        return cached.value();
    const unsigned int mb = m_resourceBudget.resolve( task.algorithmId.toStdString() ).ramMb;
    m_estimateMbCache.insert( task.taskId, mb );
    return mb;
}

// --- 8.0 WP-A: incremental admission bookkeeping ---------------------------

bool TaskCenter::isActiveStatus( TaskStatus status )
{
    return status == TaskStatus::Running || status == TaskStatus::Cancelling
           || status == TaskStatus::Dispatching || status == TaskStatus::Paused;
}

void TaskCenter::setTaskStatusLocked( AlgorithmTaskInfo &task, TaskStatus newStatus )
{
    if ( task.status == newStatus )
    {
        // Nothing to re-account, but keep the manual-queue/heap invariants
        // untouched: same-status writes are true no-ops.
        return;
    }
    // 9.0 M3 (invariant I2): terminal states are absorbing — a finished task
    // can never return to a non-terminal status. Every sanctioned transition
    // path already refuses terminal tasks upstream (exactly-once callbacks
    // depend on it); this seam-level guard is defense in depth so a future
    // caller cannot resurrect a task without failing loudly in debug builds.
    if ( isTerminalStatus( task.status ) && !isTerminalStatus( newStatus ) )
    {
        traceTaskEvent( "status", "terminal_monotonicity_violation", task.taskId,
                        task.algorithmId );
        Q_ASSERT( !"terminal task status must never transition to a non-terminal status" );
        return;
    }
    const TaskStatus oldStatus = task.status;
    const bool wasActive = isActiveStatus( task.status );
    const bool wasReadyLike = task.status == TaskStatus::Queued
                              || task.status == TaskStatus::WaitingResource;
    const bool willBeActive = isActiveStatus( newStatus );
    const bool willBeReadyLike = newStatus == TaskStatus::Queued
                                 || newStatus == TaskStatus::WaitingResource;

    if ( wasActive && !willBeActive )
    {
        // Leave: subtract exactly what entering added (the estimates/dims are
        // immutable per task, so the unsigned sums can never underflow).
        --m_active.total;
        m_active.ramMb -= taskEstimateMbLocked( task );
        if ( task.isolatedRoute )
            --m_active.isolated;
        if ( task.transientBypass )
            --m_active.transientChildren;
        const AdmissionDims dims = admissionDimsLocked( task );
        m_active.usage2.tempDiskMb -= dims.tempDiskMb;
        m_active.usage2.vramMb -= dims.vramMb;
        m_active.usage2.cpuThreads -= dims.cpuThreads;
        m_active.usage2.diskReadWeight -= dims.diskReadWeight;
        m_active.usage2.diskWriteWeight -= dims.diskWriteWeight;
        m_active.usage2.networkWeight -= dims.networkWeight;
        if ( dims.ioHeavy )
            --m_active.ioHeavy;
        auto &slot = m_active.byProfile[task.resourceProfile];
        if ( slot > 0 )
            --slot;
    }
    else if ( !wasActive && willBeActive )
    {
        ++m_active.total;
        m_active.ramMb += taskEstimateMbLocked( task );
        if ( task.isolatedRoute )
            ++m_active.isolated;
        if ( task.transientBypass )
            ++m_active.transientChildren;
        const AdmissionDims dims = admissionDimsLocked( task );
        m_active.usage2.tempDiskMb += dims.tempDiskMb;
        m_active.usage2.vramMb += dims.vramMb;
        m_active.usage2.cpuThreads += dims.cpuThreads;
        m_active.usage2.diskReadWeight += dims.diskReadWeight;
        m_active.usage2.diskWriteWeight += dims.diskWriteWeight;
        m_active.usage2.networkWeight += dims.networkWeight;
        if ( dims.ioHeavy )
            ++m_active.ioHeavy;
        ++m_active.byProfile[task.resourceProfile];
    }
    task.status = newStatus;

    // 12.0 observability funnel: every terminal transition passes through
    // this seam exactly once (absorbing guard above), so the counters are
    // exact. Completion callbacks / pipeline bookkeeping stay at the
    // callers (they own the snapshot semantics).
    auto &telemetry = sicnu::runtime::observability::ExecutionTelemetry::instance();
    if ( isTerminalStatus( newStatus ) && !isTerminalStatus( oldStatus ) )
    {
        --m_liveTaskCount;
        switch ( newStatus )
        {
        case TaskStatus::Completed:
            telemetry.increment( sicnu::runtime::observability::Counter::TasksCompleted );
            break;
        case TaskStatus::Failed:
            telemetry.increment( sicnu::runtime::observability::Counter::TasksFailed );
            break;
        case TaskStatus::Canceled:
            telemetry.increment( sicnu::runtime::observability::Counter::TasksCanceled );
            break;
        default:
            break;
        }
        if ( task.runStartStamp != std::chrono::steady_clock::time_point{} )
        {
            const auto nanos = std::chrono::duration_cast<std::chrono::nanoseconds>(
                                   std::chrono::steady_clock::now() - task.runStartStamp )
                                   .count();
            telemetry.recordSimple( sicnu::runtime::observability::EventKind::ExecutionEnd,
                                    task.taskId, nanos );
        }
        if ( newStatus == TaskStatus::Canceled
             && task.cancelRequestStamp != std::chrono::steady_clock::time_point{} )
        {
            const auto nanos = std::chrono::duration_cast<std::chrono::nanoseconds>(
                                   std::chrono::steady_clock::now() - task.cancelRequestStamp )
                                   .count();
            telemetry.recordSimple( sicnu::runtime::observability::EventKind::Cancelled,
                                    task.taskId, nanos,
                                    taskCancelReasonName( task.cancelReason ) );
        }
    }
    if ( newStatus == TaskStatus::Dispatching )
    {
        // Queue wait = accepted → staged-for-engine dispatch.
        const auto nanos = std::chrono::duration_cast<std::chrono::nanoseconds>(
                               std::chrono::steady_clock::now() - task.enqueueSteadyStamp )
                               .count();
        telemetry.recordSimple( sicnu::runtime::observability::EventKind::QueueWait,
                                task.taskId, nanos );
        telemetry.recordSimple( sicnu::runtime::observability::EventKind::Dispatched,
                                task.taskId, 0 );
    }
    if ( newStatus == TaskStatus::Running
         && task.runStartStamp == std::chrono::steady_clock::time_point{} )
    {
        task.runStartStamp = std::chrono::steady_clock::now();
        telemetry.recordSimple( sicnu::runtime::observability::EventKind::ExecutionStart,
                                task.taskId, 0 );
    }
    // 12.0 D4 watchdog bookkeeping: arm on Cancelling entry (the only writer
    // is cascadeCancelTargetsLocked, which also stamps cancelRequestStamp);
    // disarm on any exit — the deadline is meaningless outside Cancelling.
    if ( task.status == TaskStatus::Cancelling && oldStatus != TaskStatus::Cancelling
         && task.cancelDeadline != std::chrono::steady_clock::time_point{} )
    {
        ++m_armedCancelDeadlines;
        m_armedCancelTaskIds.insert( task.taskId );
    }
    else if ( oldStatus == TaskStatus::Cancelling && task.status != TaskStatus::Cancelling
              && task.cancelDeadline != std::chrono::steady_clock::time_point{} )
    {
        task.cancelDeadline = {};
        --m_armedCancelDeadlines;
        m_armedCancelTaskIds.remove( task.taskId );
    }

    // 9.0 M5: actual-usage observation — one RSS sample on every terminal
    // transition, into the bounded trace ring. Gated on Trace::enabled()
    // (review B-P2-1): currentRssMb() parses /proc — an eager argument must
    // not run 100k times in the gated stress with tracing off.
    if ( isTerminalStatus( newStatus )
         && sicnu::runtime::observability::trace::Trace::enabled() )
    {
        traceTaskEvent( "resource", "observed_rss_mb", task.taskId, task.algorithmId,
                        QString::number( m_resourceMonitor.currentRssMb() ) );
    }

    // 9.0 M1 join rule (I9): an owner reaching a TERMINAL state orphans its
    // still-non-terminal owned children — stage them for the lock-free
    // cancel flush (flushOwnedCancels). Staging only; no engine calls here.
    if ( isTerminalStatus( newStatus ) )
    {
        const auto ownedRange = m_ownedChildren.equal_range( task.taskId );
        for ( auto childIt = ownedRange.first; childIt != ownedRange.second; ++childIt )
        {
            const auto childTaskIt = m_tasks.constFind( childIt.value() );
            if ( childTaskIt == m_tasks.constEnd() )
                continue;
            if ( !isTerminalStatus( childTaskIt->status ) )
                m_pendingOwnedCancels.append( childIt.value() );
        }
    }

    // Leaving a queued-like status also retires the task's heap entries and
    // its legacy manual-queue registration.
    if ( wasReadyLike && !willBeReadyLike )
        dropReadyCandidateLocked( task.taskId );
    if ( task.autoDispatch )
        return;
    // Manual (non-autoDispatch) task tracking for the legacy per-pass
    // placeholder application.
    if ( willBeReadyLike && !wasReadyLike )
    {
        if ( parentsSatisfiedLocked( task ) && !m_manualQueued.contains( task.taskId ) )
            m_manualQueued.append( task.taskId );
    }
    else if ( !willBeReadyLike && wasReadyLike )
    {
        m_manualQueued.removeAll( task.taskId );
    }
}

void TaskCenter::forgetDerivedTaskStateLocked( long taskId )
{
    dropReadyCandidateLocked( taskId );
    m_incompleteParentCount.remove( taskId );
    m_manualQueued.removeAll( taskId );
    m_fusedChains.remove( taskId );
}

/// Reviewed P2 fix: drops estimate/dims cache entries ONLY for tasks that
/// are not in the active set. The active-set sums were charged from these
/// caches at enter time; re-resolving an active task's values (leave
/// transition) under a swapped resolver would subtract a different amount
/// and wrap the unsigned admission sums. m_mutex held.
void TaskCenter::purgeAdmissionCachesForIdleTasksLocked()
{
    auto isIdle = [this]( long taskId ) {
        const auto it = m_tasks.constFind( taskId );
        return it == m_tasks.constEnd() || !isActiveStatus( it->status );
    };
    for ( auto it = m_estimateMbCache.begin(); it != m_estimateMbCache.end(); )
    {
        if ( isIdle( it.key() ) )
            it = m_estimateMbCache.erase( it );
        else
            ++it;
    }
    for ( auto it = m_admissionDimsCache.begin(); it != m_admissionDimsCache.end(); )
    {
        if ( isIdle( it.key() ) )
            it = m_admissionDimsCache.erase( it );
        else
            ++it;
    }
}

void TaskCenter::registerParentLinksLocked( const AlgorithmTaskInfo &task )
{
    int incomplete = 0;
    for ( long parentId : task.parentTaskIds )
    {
        const auto it = m_tasks.constFind( parentId );
        if ( it == m_tasks.constEnd() )
            continue; // a missing parent counts as satisfied (eligibility rule)
        m_children.insert( parentId, task.taskId );
        if ( it->status != TaskStatus::Completed )
            ++incomplete;
    }
    if ( incomplete > 0 )
        m_incompleteParentCount[task.taskId] = incomplete;
}

void TaskCenter::promoteChildrenOfLocked( long parentTaskId )
{
    const QList<long> children = m_children.values( parentTaskId );
    for ( long childId : children )
    {
        const auto countIt = m_incompleteParentCount.find( childId );
        if ( countIt == m_incompleteParentCount.end() )
            continue; // already satisfied via another edge/pass
        if ( countIt.value() > 0 )
            --countIt.value();
        if ( countIt.value() > 0 )
            continue; // other parents still outstanding
        m_incompleteParentCount.erase( countIt );
        const auto taskIt = m_tasks.constFind( childId );
        if ( taskIt == m_tasks.constEnd() )
            continue;
        if ( taskIt->autoDispatch )
        {
            pushReadyCandidateLocked( childId );
        }
        else if ( taskIt->status == TaskStatus::Queued
                  && !m_manualQueued.contains( childId ) )
        {
            m_manualQueued.append( childId );
        }
    }
    // The parent's edges are consumed: a terminal parent never transitions
    // again, and prune/clear paths drop their own edges.
    m_children.remove( parentTaskId );
}

bool TaskCenter::parentsSatisfiedLocked( const AlgorithmTaskInfo &task ) const
{
    for ( long parentId : task.parentTaskIds )
    {
        const auto it = m_tasks.constFind( parentId );
        if ( it != m_tasks.constEnd() && it->status != TaskStatus::Completed )
            return false;
    }
    return true;
}

bool TaskCenter::isLaunchCandidateLocked( const AlgorithmTaskInfo &task ) const
{
    return ( task.status == TaskStatus::Queued || task.status == TaskStatus::WaitingResource )
           && task.autoDispatch
           && task.jobId.empty()
           && parentsSatisfiedLocked( task );
}

void TaskCenter::pushReadyCandidateLocked( long taskId )
{
    const auto it = m_tasks.find( taskId );
    if ( it == m_tasks.end() || !isLaunchCandidateLocked( *it ) )
        return;
    const int effective = effectivePriorityLocked( *it, std::chrono::steady_clock::now() );
    it->effectivePriority = effective;
    const unsigned long long serial = ++m_nextReadySerial;
    m_readySerial[taskId] = serial;
    const int latencyRank = latencyRankForClass( it->latencyClass );
    m_readyHeap.push( ReadyEntry{ 0, effective, latencyRank, taskId, serial } );
}

void TaskCenter::dropReadyCandidateLocked( long taskId )
{
    m_readySerial.remove( taskId );
}

int TaskCenter::effectivePriorityLocked( const AlgorithmTaskInfo &task,
                                         std::chrono::steady_clock::time_point now ) const
{
    const int base = static_cast<int>( task.priority );
    if ( m_agingIntervalMs == 0
         || task.enqueueSteadyStamp == std::chrono::steady_clock::time_point{} )
        return base;
    // 12.0 D1: delegate to the (previously unwired) budget2 aging helper —
    // one promotion level per interval of queue wait, floored at 0.
    sicnu::ResourceRequest request;
    request.submitStamp = task.enqueueSteadyStamp;
    request.priority = base;
    return sicnu::agedPriority( request, now,
                                std::chrono::milliseconds( m_agingIntervalMs ) );
}

void TaskCenter::applyAgingSweepLocked()
{
    if ( m_agingIntervalMs == 0 )
        return;
    const auto now = std::chrono::steady_clock::now();
    // R7 FM-8: Debounce aging sweeps under rapid burst admissions to eliminate O(N^2) scans.
    if ( m_lastAgingSweepStamp != std::chrono::steady_clock::time_point{} )
    {
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>( now - m_lastAgingSweepStamp ).count();
        if ( elapsed < static_cast<long long>( std::min<unsigned int>( 50, m_agingIntervalMs ) ) )
            return;
    }
    m_lastAgingSweepStamp = now;

    // m_readySerial keys = the live candidate set (stale heap entries share
    // the taskId key; each live candidate is visited once). Collect first —
    // the sweep mutates m_readySerial.
    const QList<long> candidateIds = m_readySerial.keys();
    unsigned int promoted = 0;
    for ( long taskId : candidateIds )
    {
        const auto it = m_tasks.find( taskId );
        if ( it == m_tasks.end() || !isLaunchCandidateLocked( *it ) )
            continue;
        AlgorithmTaskInfo &task = *it;
        const int effective = effectivePriorityLocked( task, now );
        if ( effective >= task.effectivePriority )
            continue; // no promotion this pass (or already at floor 0)
        task.effectivePriority = effective;
        const unsigned long long serial = ++m_nextReadySerial;
        m_readySerial[taskId] = serial;
        const int latencyRank = latencyRankForClass( task.latencyClass );
        // Epoch 0: the promoted candidate rejoins ahead of same-priority
        // entries rotated by per-candidate gate holds — it waited longest.
        m_readyHeap.push( ReadyEntry{ 0, effective, latencyRank, taskId, serial } );
        ++promoted;
    }
    if ( promoted > 0 )
    {
        auto &telemetry = sicnu::runtime::observability::ExecutionTelemetry::instance();
        for ( unsigned int i = 0; i < promoted; ++i )
            telemetry.increment( sicnu::runtime::observability::Counter::TasksAged );
        traceTaskEvent( "admission", "aged_promotion", -1, QString(),
                        QStringLiteral( "promoted=%1" ).arg( promoted ) );
    }
}

sicnu::LatencyClass TaskCenter::latencyClassForSource( const QString &source )
{
    // 12.0 D2: submission-surface → workload lane. Interactive = surfaces a
    // human or agent caller waits on (JobRequest.source vocabulary:
    // ui|task_panel|dialog|toolbox|module|mcp|workflow plus gui/agent/pi/
    // guided_lab); Batch = prefetch-style bulk work; everything else
    // (workflow machinery, dispatcher, cli, plane) = Background.
    if ( source == QLatin1String( "gui" ) || source == QLatin1String( "ui" )
         || source == QLatin1String( "dialog" ) || source == QLatin1String( "toolbox" )
         || source == QLatin1String( "task_panel" ) || source == QLatin1String( "module" )
         || source == QLatin1String( "guided_lab" ) || source == QLatin1String( "app" )
         || source == QLatin1String( "agent" ) || source == QLatin1String( "mcp" )
         || source == QLatin1String( "pi" ) )
        return sicnu::LatencyClass::Interactive;
    if ( source == QLatin1String( "prefetch" ) || source == QLatin1String( "cache" )
         || source == QLatin1String( "batch" ) || source == QLatin1String( "batch_dialog" ) )
        return sicnu::LatencyClass::Batch;
    return sicnu::LatencyClass::Background;
}

void TaskCenter::processNextQueuedTasks()
{
    // Called with m_mutex held. Only stages work; callers must flushPendingLaunches() outside the lock.
    if ( m_isShuttingDown.load() )
        return; // shutdown stages nothing new (#684)
    // 12.0 D1: aging promotion runs BEFORE the pop loop so a long-waiting
    // low-priority candidate competes with fresh high-priority work this
    // very pass (bounded by the live-candidate count, not the task map).
    applyAgingSweepLocked();
    const unsigned int globalMax = m_globalConcurrencyLimit > 0
                                     ? m_globalConcurrencyLimit
                                     : defaultLimitForProfile( ProviderResourceProfile::InProcessThread );

    // 8.0 WP-A: the active-set sums (slots, RAM, isolated, io-heavy, temp
    // disk, VRAM) are maintained incrementally by setTaskStatusLocked and the
    // candidate order lives in m_readyHeap — this pass costs
    // O(examined · log n) instead of a full task-map rescan + re-sort. A pass
    // examines at most the budget below; candidates held by per-candidate
    // gates rotate FIFO across passes, so the cap never strands work.
    const unsigned int scanBudget = std::max( kAdmissionScanFloor, 4u * globalMax );
    const unsigned long long passEpoch = ++m_admissionPass;
    unsigned int scanned = 0;
    unsigned int launchedCount = 0;
    QString globalHoldReason;
    std::vector<ReadyEntry> requeue;
    QList<long> resourceBlockedIds;
    QList<long> dagRegressedIds;

    // 9.0 M0 (#862): the globalMax gate moved INSIDE the pop loop — a
    // worker-originated candidate (its submitter occupies a worker slot that
    // cannot free until the child runs) must be examinable even when
    // globalMax is saturated, mirroring JobEngine's #798 transient worker
    // allowance at the layer below. The bypass is bounded by
    // kMaxTransientChildren concurrent active transient children.
    // Review B-P3-1: pass-level probes are read ONCE here — memory pressure
    // changes on the ~second timescale, never within one transition pass.
    const bool rssPressureHigh = m_resourceMonitor.memoryPressureHigh();
    const bool transientCapacityAtPassStart =
        m_active.transientChildren < kMaxTransientChildren;
    // 12.0 D7: one RSS sample per pass that actually examines candidates —
    // scheduler-decision observability without spamming on empty passes.
    // Gated on isEnabled: currentRssMb() parses /proc (B-P2-1 rule — no
    // eager sampler calls on the hot path when observability is off).
    auto &telemetryForPass =
        sicnu::runtime::observability::ExecutionTelemetry::instance();
    if ( !m_readyHeap.empty() && telemetryForPass.isEnabled() )
        telemetryForPass.recordSimple(
            sicnu::runtime::observability::EventKind::RssSample, -1,
            static_cast<int64_t>( m_resourceMonitor.currentRssMb() ),
            "admission_pass" );
    while ( !m_readyHeap.empty() && scanned < scanBudget )
    {
        ReadyEntry entry = m_readyHeap.top();
        m_readyHeap.pop();

        // Lazy invalidation: superseded entries (dispatched, canceled,
        // retried, re-promoted) are dropped on pop, never erased eagerly.
        const auto serialIt = m_readySerial.constFind( entry.taskId );
        if ( serialIt == m_readySerial.constEnd() || *serialIt != entry.serial )
            continue;

        const auto taskIt = m_tasks.find( entry.taskId );
        if ( taskIt == m_tasks.end() )
        {
            m_readySerial.remove( entry.taskId );
            continue;
        }
        AlgorithmTaskInfo &task = taskIt.value();

        if ( !isLaunchCandidateLocked( task ) )
        {
            m_readySerial.remove( entry.taskId );
            // A candidate held back because its parents regressed (e.g. an
            // upstream step was retried) returns to plain Queued so the
            // status stays truthful (legacy flip-back).
            if ( task.status == TaskStatus::WaitingResource )
                dagRegressedIds.append( entry.taskId );
            continue;
        }

        // Global slot gate (#862): normal candidates stop launching at
        // globalMax. The pass does NOT break here: a deeper worker-originated
        // candidate may still launch (it bypasses this gate — its blocked
        // parent can never free its slot unless the child runs), while every
        // non-bypassed candidate behind the held head is blocked for this
        // pass too and simply requeues (strict priority order preserved).
        const bool transientChild =
            task.workerOriginated && m_active.transientChildren < kMaxTransientChildren;
        if ( !transientChild && m_active.total >= globalMax )
        {
            // Fast path (review B-P3-1): with no bypass capacity at pass
            // start, every deeper candidate is blocked too — the pre-9.0
            // O(1) saturated behavior. (Capacity can only be consumed, never
            // gained, within one pass, so the flag cannot go stale favorably.)
            // The popped head MUST return to the heap before breaking: an
            // entry dropped here kept its m_readySerial, so the aging sweep
            // saw a live candidate that no heap entry backed — an
            // already-top-priority candidate (or aging disabled) would never
            // be re-examined and would strand in Queued after the slots
            // freed (regression: tc12 saturated fast-path oracle).
            if ( !transientCapacityAtPassStart )
            {
                requeue.push_back( entry );
                break;
            }
            globalHoldReason = QStringLiteral( "Global worker slots exhausted." );
            resourceBlockedIds.append( entry.taskId );
            requeue.push_back( entry );
            ++scanned;
            continue;
        }

        // ADR 0063: hold all launches when the process RSS is at/above the
        // watermark. Memory pressure is global, so non-transient candidates
        // are held (requeue, keep scanning: only a deeper transient child may
        // still launch past this hold). When nothing is running a bounded
        // timer re-arms the pass.
        // 9.0 M0 (#862): a transient child bypasses the hold — refusing it
        // would strand its blocked parent forever (the parent's slot frees
        // only when the child completes), trading a bounded 8-task overcommit
        // for guaranteed progress. Same direction as the never-starve rule
        // below and JobEngine's #798 worker allowance.
        if ( rssPressureHigh && !transientChild )
        {
            globalHoldReason = QStringLiteral( "Waiting for memory: process RSS at/above the watermark." );
            resourceBlockedIds.append( entry.taskId );
            requeue.push_back( entry );
            ++scanned;
            continue;
        }

        const ProviderResourceProfile profile = task.resourceProfile;
        const unsigned int profileMax = limitForProfileLocked( profile );
        if ( !transientChild && m_active.byProfile.value( profile, 0u ) >= profileMax )
        {
            entry.epoch = passEpoch;
            requeue.push_back( entry );
            resourceBlockedIds.append( entry.taskId );
            ++scanned;
            continue; // another profile may still launch
        }

        // Execution Plane 7.0: isolated-worker route selection. Tasks with a
        // caller-supplied executor keep it; everything routable that the
        // current mode selects runs in an isolated sicnu_worker process.
        // NOTE: the predicate deliberately does NOT consult hasJobRequest —
        // after a transient auto-retry the flag is already set, and routing
        // must re-engage (a retry silently falling back in-process would
        // break the fail-closed contract).
        const bool isolateRoute =
            !task.jobExecutor && processing::shouldRunIsolated( task.algorithmId );
        if ( !transientChild && isolateRoute
             && m_active.isolated >= static_cast<unsigned int>( std::max( 1, processing::isolatedJobLimit() ) ) )
        {
            entry.epoch = passEpoch;
            requeue.push_back( entry );
            resourceBlockedIds.append( entry.taskId );
            ++scanned;
            continue;
        }

        // Resource-aware gate (perf/architecture goal 2026-08-08): hold the
        // launch when projected (running + candidate) RAM exceeds the budget,
        // UNLESS nothing at all is running (global never-starve: a wrong or
        // missing estimate must not permanently block all work). A budget of
        // 0 disables this gate (legacy behavior). `continue` (not break): a
        // later, lighter eligible task may still fit within the budget.
        // 9.0 M0 (#862): transient children bypass for the same liveness
        // reason (bounded by kMaxTransientChildren).
        const unsigned int candidateMb = taskEstimateMbLocked( task );
        if ( !transientChild && m_active.total > 0
             && !m_resourceBudget.canLaunch( m_active.ramMb, candidateMb ) )
        {
            entry.epoch = passEpoch;
            requeue.push_back( entry );
            resourceBlockedIds.append( entry.taskId );
            ++scanned;
            continue;
        }

        // Execution Plane 7.0 + 12.0: multi-dimension admission
        // (TaskResourceBudget2) over descriptor-declared temp disk, VRAM,
        // cpuThreads and the 0..100 disk/network weights — plus the
        // interactive reserve on weight dims (an Interactive candidate, or
        // one aged to top priority, admits against the full cap). A
        // dimension cap of 0 disables that gate; never-starve mirrors the
        // RAM gate (when nothing is running, a declared estimate never
        // blocks the only candidate).
        const AdmissionDims candidateDims = admissionDimsLocked( task );
        if ( !transientChild && m_active.total > 0
             && ( candidateDims.tempDiskMb > 0 || candidateDims.vramMb > 0
                  || candidateDims.cpuThreads > 0 || candidateDims.diskReadWeight > 0
                  || candidateDims.diskWriteWeight > 0 || candidateDims.networkWeight > 0 ) )
        {
            sicnu::ResourceRequest candidateRequest = candidateDims.toResourceRequest();
            candidateRequest.latencyClass = task.latencyClass;
            // effectivePriority is already heap-aged at the configured
            // interval; stamp now() so canLaunch's internal agedPriority
            // (fixed 5 s default) does not double-age — the reserve bypass
            // must honor the same promotion the heap just applied.
            candidateRequest.submitStamp = std::chrono::steady_clock::now();
            candidateRequest.priority = task.effectivePriority;
            if ( !m_budget2.canLaunch( m_active.usage2, candidateRequest,
                                       std::chrono::steady_clock::now() ) )
            {
                entry.epoch = passEpoch;
                requeue.push_back( entry );
                resourceBlockedIds.append( entry.taskId );
                ++scanned;
                continue;
            }
        }

        // Execution Plane 7.0: io-heavy concurrency gate (descriptor-declared
        // ioHeavy kernels; 0 = off). Delays only, like the isolated-slot gate.
        if ( !transientChild && candidateDims.ioHeavy && m_ioHeavyLimit > 0
             && m_active.ioHeavy >= m_ioHeavyLimit )
        {
            entry.epoch = passEpoch;
            requeue.push_back( entry );
            resourceBlockedIds.append( entry.taskId );
            ++scanned;
            continue;
        }

        // Launch staging. Placeholder substitution + dispatch-fingerprint
        // verification (#726/#766) run HERE, exactly once per task, after
        // every gate passed: the gates read only resource identity (never
        // parameters), so per-candidate per-pass re-substitution — the old
        // pass's dominant per-candidate cost — was pure overhead.
        applyPlaceholdersForTask( entry.taskId );

        // #1780 (WE-21) pre-launch gate: an unresolved step/task placeholder
        // must never be dispatched as a literal "$step.port" parameter — the
        // old path ran the operator with the raw reference and the failure
        // surfaced later as a confusing operator error (or worse, succeeded
        // against a wrong default). Refuse here, at the last point before
        // staging, with the offending ref in the task error.
        {
            const QString unresolved =
                firstUnresolvedStepPlaceholder( task.parameterMap );
            if ( !unresolved.isEmpty() )
            {
                // R1-F2: retire the ready-serial with the popped heap entry —
                // a lingering serial kept the aging sweep re-examining a
                // terminal task every pass until unregister.
                m_readySerial.remove( entry.taskId );
                // This pass runs UNDER m_mutex and markTaskFailed re-locks
                // (non-recursive): defer the terminal transition to
                // flushPendingLaunches(), which performs the full failure
                // path — descendant cascade, engine-job cancel, fingerprint
                // cleanup and completion callbacks. The old inline transition
                // skipped all of those (P1: descendants never terminated).
                m_deferredTaskFailures.append(
                    { entry.taskId,
                      QStringLiteral( "Unresolved workflow placeholder %1 in task parameters "
                                      "(the referenced step/port did not produce a value)" )
                        .arg( unresolved ) } );
                traceTaskEvent( "admission", "unresolved_placeholder", entry.taskId,
                                task.algorithmId );
                ++scanned;
                continue;
            }
        }

        // Dispatch-time verification (#726): the submission-time fingerprint
        // was computed over statically-resolved parameters; if the real
        // substitution diverged, the fingerprint no longer describes this
        // execution — drop it (conservative miss). Pure in-memory comparison:
        // safe on worker threads, no catalog access.
        verifyDispatchFingerprintLocked( entry.taskId );

        // 8.0 WP-A (regression fix): the isolated flag MUST be set BEFORE the
        // status transition — the enter-transition charges m_active.isolated
        // from task.isolatedRoute, and charging late would underflow the
        // counter at the leave transition (blocking every later routed task).
        task.isolatedRoute = isolateRoute;
        // Review A-F3: stamp whether THIS admission actually used the
        // transient bypass — the budget counter charges bypass-admitted
        // tasks only, with the same set-before-transition discipline.
        task.transientBypass = transientChild;
        setTaskStatusLocked( task, TaskStatus::Dispatching );
        if ( task.workerOriginated )
            traceTaskEvent( "admission", "transient_child", entry.taskId, task.algorithmId );
        appendTaskLogLocked( task.logBuffer,
          QString( QStringLiteral( "[%1] Dispatching to JobEngine (profile=%2)." ) )
            .arg( QDateTime::currentDateTimeUtc().toString( QStringLiteral( "hh:mm:ss" ) ) )
            .arg( static_cast<int>( profile ) ) );
        updatePipelineForTaskLocked( entry.taskId );

        PendingLaunch launch;
        launch.taskId = entry.taskId;
        launch.algorithmId = task.algorithmId;
        launch.request.algorithmId = task.algorithmId.toStdString();
        launch.request.title = task.algorithmName.toStdString();
        launch.request.source = task.source.isEmpty()
                                  ? ( task.pipelineId >= 0 ? "pipeline" : "task_center" )
                                  : task.source.toStdString();
        launch.request.params = variantMapToJsonParams( task.parameterMap );
        launch.request.priority = static_cast<int>( task.priority );
        launch.request.clientTag = "task:" + std::to_string( entry.taskId );
        // COPIED, not moved: a transient auto-retry re-stages this task and
        // must re-install the caller's cancel hook (a moved-out hook would
        // leave the retry without its cancellation mechanism).
        launch.onCancel = task.jobCancelHook;
        if ( task.hasJobRequest )
        {
            // Caller-supplied request: only the fields this scheduler owns
            // (params snapshot, priority, client tag) may be overwritten.
            // Rebuilding it from algorithm/title used to drop exclusive,
            // timeoutMs and any other caller field whenever the request had
            // no executor attached.
            launch.request = task.jobRequest;
            launch.request.clientTag = "task:" + std::to_string( entry.taskId );
            launch.request.params = variantMapToJsonParams( task.parameterMap );
            launch.request.priority = static_cast<int>( task.priority );
            if ( task.jobExecutor )
            {
                launch.executor = task.jobExecutor;
                launch.hasExecutor = true;
            }
            else if ( isolateRoute )
            {
                launch.executor = processing::makeIsolatedWorkerExecutor( task.algorithmId );
                launch.hasExecutor = true;
                launch.isolated = true;
                appendTaskLogLocked( task.logBuffer,
                    QStringLiteral( "[%1] Routed to an isolated worker process." )
                        .arg( QDateTime::currentDateTimeUtc().toString( QStringLiteral( "hh:mm:ss" ) ) ) );
            }
        }
        else
        {
            task.jobRequest = launch.request;
            task.hasJobRequest = true;
            if ( isolateRoute )
            {
                // The pool itself is started outside m_mutex at flush time;
                // staging only records the route (already reflected in
                // task.isolatedRoute above for the admission accounting).
                launch.executor = processing::makeIsolatedWorkerExecutor( task.algorithmId );
                launch.hasExecutor = true;
                launch.isolated = true;
                appendTaskLogLocked( task.logBuffer,
                    QStringLiteral( "[%1] Routed to an isolated worker process." )
                        .arg( QDateTime::currentDateTimeUtc().toString( QStringLiteral( "hh:mm:ss" ) ) ) );
            }
        }

        queueTaskUpdatedLocked( entry.taskId );
        m_pendingLaunches.append( std::move( launch ) );
        m_readySerial.remove( entry.taskId ); // consumed: staging owns the task now
        ++scanned;
        ++launchedCount;
    }

    for ( const ReadyEntry &e : requeue )
        m_readyHeap.push( e );

    // Admission outcome bookkeeping: examined candidates that did not launch
    // this pass are waiting on resources (worker slots, RSS watermark, RAM
    // budget or a multi-dimension gate), not on pipeline gating. Surface that
    // as an explicit WaitingResource status so entries, panels and tests can
    // distinguish "queued behind the DAG" from "held for admission". Log only
    // on the Queued → WaitingResource transition to avoid spamming
    // re-evaluations. (Candidates the bounded pass never examined keep Queued
    // until examined — equally truthful.)
    for ( long id : resourceBlockedIds )
    {
        const auto it = m_tasks.find( id );
        if ( it == m_tasks.end() || !it->autoDispatch || !it->jobId.empty() )
            continue;
        if ( it->status == TaskStatus::Queued )
        {
            setTaskStatusLocked( *it, TaskStatus::WaitingResource );
            appendTaskLogLocked( it->logBuffer, QStringLiteral( "Waiting for resources (admission held)." ) );
            updatePipelineForTaskLocked( id );
            queueTaskUpdatedLocked( id );
        }
    }
    for ( long id : dagRegressedIds )
    {
        const auto it = m_tasks.find( id );
        if ( it == m_tasks.end() )
            continue;
        if ( it->status == TaskStatus::WaitingResource )
        {
            setTaskStatusLocked( *it, TaskStatus::Queued );
            updatePipelineForTaskLocked( id );
            queueTaskUpdatedLocked( id );
        }
    }

    // Global-hold parity: when this pass launched nothing because a GLOBAL
    // gate holds (slot saturation or the RSS watermark break above), the old
    // full scan flipped every eligible candidate to WaitingResource. A bounded
    // heap pass vouches for the candidate it can see in O(1): the heap head.
    if ( launchedCount == 0 && resourceBlockedIds.isEmpty() && !m_readyHeap.empty()
         && ( !globalHoldReason.isEmpty() || m_active.total >= globalMax ) )
    {
        const ReadyEntry head = m_readyHeap.top();
        const auto serialIt = m_readySerial.constFind( head.taskId );
        if ( serialIt != m_readySerial.constEnd() && *serialIt == head.serial )
        {
            const auto it = m_tasks.find( head.taskId );
            if ( it != m_tasks.end() && it->status == TaskStatus::Queued
                 && it->autoDispatch && it->jobId.empty() )
            {
                setTaskStatusLocked( *it, TaskStatus::WaitingResource );
                appendTaskLogLocked( it->logBuffer, QStringLiteral( "Waiting for resources (admission held)." ) );
                updatePipelineForTaskLocked( head.taskId );
                queueTaskUpdatedLocked( head.taskId );
            }
        }
    }

    // Legacy manual-task placeholder pass: non-autoDispatch tasks never stage
    // a launch; their placeholder substitution keeps running on every pass as
    // before (the tracked set is user-paced and small).
    const QList<long> manualQueued = m_manualQueued;
    for ( long id : manualQueued )
        applyPlaceholdersForTask( id );

    // RSS watermark re-arm (unchanged semantics): with nothing running and
    // the watermark holding the queue, poll until pressure clears — no task
    // transition will ever fire to re-run admission on its own.
    if ( !globalHoldReason.isEmpty() && m_active.total == 0 && QCoreApplication::instance() )
    {
        QTimer::singleShot( 250, QCoreApplication::instance(), [guard = QPointer<TaskCenter>( this )]() {
            TaskCenter *center = guard.data();
            if ( !center )
                return;
            {
                QMutexLocker locker( &center->m_mutex );
                center->processNextQueuedTasks();
            }
            center->flushPendingLaunches();
            center->flushPendingSignals();
        } );
    }
}

void TaskCenter::flushPendingLaunches()
{
    // Deferred terminal failures (placeholder refusals collected by
    // processNextQueuedTasks under m_mutex) run the FULL failure path here,
    // outside the scheduler lock. Swap first so nested flushes triggered by
    // markTaskFailed() cannot re-process the same entries.
    QList<QPair<long, QString>> deferredFailures;
    {
        QMutexLocker locker( &m_mutex );
        deferredFailures.swap( m_deferredTaskFailures );
    }
    for ( const auto &failure : deferredFailures )
        markTaskFailed( failure.first, failure.second );

    QList<PendingLaunch> launches;
    {
        QMutexLocker locker( &m_mutex );
        if ( m_isShuttingDown.load() )
        {
            // Shutdown in progress: never hand new work to the engine (#684).
            // The staged tasks are canceled by the shutdown pass.
            m_pendingLaunches.clear();
            return;
        }
        launches.swap( m_pendingLaunches );
    }

    if ( launches.isEmpty() )
        return;
    ensureJobListener();

    // Execution Plane 7.0: start the shared worker pool before submitting
    // the first isolated launch. Process spawn + handshake must never happen
    // under m_mutex, so this runs in the flush thread. A pool that cannot
    // start fails ISOLATED launches with a typed error (fail-closed: never a
    // silent in-process fallback); non-isolated launches proceed.
    bool workerPoolReady = true;
    QString workerPoolError;
    if ( std::any_of( launches.cbegin(), launches.cend(), []( const PendingLaunch &l ) { return l.isolated; } ) )
    {
        sicnu::processing::WorkerExecutionConfig routeConfig =
            processing::workerExecutionConfigFromEnvironment();
        // The CONFIGURED mode (host/test API or a previous explicit start)
        // wins over a re-read of the environment: a mode set after startup
        // must stay consistent with the pool that gets (re)started here.
        routeConfig.mode = processing::currentWorkerExecutionMode();
        workerPoolReady = processing::ensureSharedWorkerPoolStarted( routeConfig, &workerPoolError );
        if ( !workerPoolReady )
            workerPoolError = QStringLiteral( "isolated worker execution unavailable: %1" )
                                  .arg( workerPoolError );
    }

    for ( auto &launch : launches )
    {
        if ( launch.isolated && !workerPoolReady )
        {
            markTaskFailed( launch.taskId, workerPoolError );
            continue;
        }
        {
            QMutexLocker lock( &m_mutex );
            if ( !m_tasks.contains( launch.taskId ) || isTerminalStatus( m_tasks[launch.taskId].status ) )
            {
                continue; // Task was canceled/terminated between staging and flush!
            }
        }

        // Execution-cache serve (#667): runs outside m_mutex (file copy +
        // terminal transition). On a miss the fingerprint goes back so the
        // completion path can record the freshly produced output.
        sicnu::data::ExecutionFingerprint fp;
        {
            QMutexLocker lock( &m_mutex );
            fp = m_taskFingerprints.take( launch.taskId );
        }
        if ( fp.isValid() )
        {
            using sicnu::runtime::observability::ExecutionTelemetry;
            using sicnu::runtime::observability::Counter;
            if ( serveFromExecutionCache( launch.taskId, fp ) )
            {
                ExecutionTelemetry::instance().increment( Counter::CacheHits );
                traceTaskEvent( "cache", "hit", launch.taskId, launch.algorithmId );
                continue;
            }
            ExecutionTelemetry::instance().increment( Counter::CacheMisses );
            traceTaskEvent( "cache", "miss", launch.taskId, launch.algorithmId );
        }
        if ( fp.isValid() )
        {
            QMutexLocker lock( &m_mutex );
            if ( m_tasks.contains( launch.taskId ) && !isTerminalStatus( m_tasks[launch.taskId].status ) )
                m_taskFingerprints[launch.taskId] = fp;
        }

        // #799: PRE-REGISTER the task↔job mapping under m_mutex BEFORE the
        // job exists, using a caller-chosen engine id. The old order
        // (submit → register) stranded tasks in Dispatching whenever the job
        // reached a terminal state before registration landed: its terminal
        // record arrived with an id that mapped to no task and was dropped.
        const std::string jobId = QStringLiteral( "task-%1-%2" )
                                      .arg( launch.taskId )
                                      .arg( QUuid::createUuid().toString( QUuid::WithoutBraces )
                                                .left( 8 ) )
                                      .toStdString();
        {
            QMutexLocker preLock( &m_mutex );
            if ( !m_tasks.contains( launch.taskId ) || isTerminalStatus( m_tasks[launch.taskId].status ) )
                continue; // canceled between staging and dispatch — never submit
            // Retired-identity sweep (review follow-up to the auto-retry
            // cancel): if an earlier attempt's jobId still maps here (a late
            // record re-attached it inside the resurrection window), retire
            // it so exactly one live job dispatches records to this task.
            for ( auto mapIt = m_taskByJobId.begin(); mapIt != m_taskByJobId.end(); )
            {
                if ( mapIt.value() == launch.taskId && mapIt.key() != jobId )
                    mapIt = m_taskByJobId.erase( mapIt );
                else
                    ++mapIt;
            }
            m_taskByJobId[jobId] = launch.taskId;
            m_tasks[launch.taskId].jobId = jobId;
        }

        std::string submittedId;
        // 12.0 D8 fault injection: skipping the engine submit exercises the
        // REAL refused-submit branch below — the pre-registration rolls back
        // and the task fails typed instead of stranding in Dispatching.
        if ( !SICNU_FAULT_POINT( "taskcenter.dispatch" ) )
        {
            if ( launch.hasExecutor )
                submittedId = sicnu::jobs::JobEngine::instance().submitWithId(
                    launch.request, jobId, std::move( launch.executor ),
                    std::move( launch.onCancel ) );
            else
                submittedId = sicnu::jobs::JobEngine::instance().submitWithId( launch.request, jobId );
        }

        if ( submittedId.empty() )
        {
            // Refused id (collision — not reachable with a fresh UUID suffix,
            // but never leave the pre-registration dangling).
            {
                QMutexLocker rollback( &m_mutex );
                m_taskByJobId.remove( jobId );
                if ( m_tasks.contains( launch.taskId ) )
                    m_tasks[launch.taskId].jobId.clear();
            }
            markTaskFailed( launch.taskId, QStringLiteral( "Task Center could not submit the job" ) );
            continue;
        }

        bool mapped = false;
        bool finalizeCanceled = false;
        std::string jobToCancel;
        {
            QMutexLocker reLock( &m_mutex );
            if ( m_tasks.contains( launch.taskId ) )
            {
                if ( m_tasks[launch.taskId].status == TaskStatus::Canceled
                     || m_tasks[launch.taskId].status == TaskStatus::Cancelling )
                {
                    // R7 FM-2: Canceled or cancel-requested while submit was in-flight:
                    // cancel the newly submitted engine job and drop the pre-registration.
                    // JobEngine::cancel is deferred outside m_mutex to prevent
                    // self-deadlock when JobEngine::cancel invokes onJobRecord (Issue #851).
                    m_taskByJobId.remove( submittedId );
                    jobToCancel = submittedId;
                    if ( m_tasks[launch.taskId].status == TaskStatus::Cancelling )
                    {
                        // Ensure the task reaches terminal Canceled since JobEngine::cancel
                        // won't deliver a record if mapping is removed.
                        setTaskStatusLocked( m_tasks[launch.taskId], TaskStatus::Canceled );
                        m_tasks[launch.taskId].endTime = taskTimestampUtc();
                        // Detached from the engine's record stream, so this seam is the
                        // finalizer: mirror the sibling close-out paths
                        // (dispatchPendingCancels / enforceCancelDeadlines) which also
                        // settle the pipeline state and let completion callbacks fire —
                        // without them a pipeline whose last task was canceled in the
                        // submit window never reaches all-terminal and waiters strand (#1454).
                        updatePipelineForTaskLocked( launch.taskId );
                        queueTaskUpdatedLocked( launch.taskId );
                        finalizeCanceled = true;
                    }
                }
                else
                {
                    m_tasks[launch.taskId].jobId = submittedId;
                    mapped = true;
                }
            }
            else
            {
                m_taskByJobId.remove( submittedId );
                jobToCancel = submittedId;
            }
        }
        if ( !jobToCancel.empty() )
        {
            sicnu::jobs::JobEngine::instance().cancel( jobToCancel );
        }
        if ( finalizeCanceled )
        {
            // Both take m_mutex internally (non-recursive), so they run outside the
            // lock — same ordering as dispatchPendingCancels: signals first, then
            // exactly-once callbacks (the detached mapping makes a late engine
            // record a foreign-job no-op, so no one else can fire them).
            flushPendingSignals();
            fireTaskCompletionCallbacks( launch.taskId );
        }
        if ( mapped )
        {
            // Catch-up snapshot; see submitJobImpl for the rationale.
            if ( const auto record = sicnu::jobs::JobEngine::instance().snapshot( submittedId ) )
                onJobRecord( *record );
        }
    }
}

void TaskCenter::attachQgsTask( long taskId, QgsTask *qgsTask )
{
    QMutexLocker locker( &m_mutex );
    if ( m_tasks.contains( taskId ) && qgsTask )
        m_tasks[taskId].taskHandle = qgsTask;
}

void TaskCenter::updateTaskProgress( long taskId, double progress )
{
    {
        QMutexLocker locker( &m_mutex );
        if ( !m_tasks.contains( taskId ) || isTerminalStatus( m_tasks[taskId].status ) )
            return;
        m_tasks[taskId].progressPercentage = progress;
        // Progress from a job that is winding down after a cancel request must
        // not overwrite the Cancelling state (the UI shows "cancelling" until
        // the worker's terminal record arrives).
        if ( m_tasks[taskId].status == TaskStatus::Queued
             || m_tasks[taskId].status == TaskStatus::WaitingResource
             || m_tasks[taskId].status == TaskStatus::Dispatching
             || m_tasks[taskId].status == TaskStatus::Running )
        {
            // Progress ticks mean the executor is genuinely running — flip
            // pre-start states (staged/queued) to Running.
            setTaskStatusLocked( m_tasks[taskId], TaskStatus::Running );
        }
        updatePipelineForTaskLocked( taskId );
        // Skip the AlgorithmTaskInfo deep copy unless the fraction moved by
        // 2 points, restarted, or hit an endpoint. State above is still stored.
        const auto emittedIt = g_lastEmittedTaskProgress.constFind( taskId );
        const bool firstEmit = emittedIt == g_lastEmittedTaskProgress.constEnd();
        const double lastEmitted = firstEmit ? 0.0 : emittedIt.value();
        const bool endpoint = progress <= 0.0 || progress >= 1.0;
        const bool restarted = !firstEmit && progress < lastEmitted;
        const bool stepped = !firstEmit && ( progress - lastEmitted ) >= kTaskProgressEmitStep;
        if ( firstEmit || endpoint || restarted || stepped )
        {
            g_lastEmittedTaskProgress[taskId] = progress;
            queueTaskUpdatedLocked( taskId );
        }
    }
    flushPendingSignals();
}

void TaskCenter::appendTaskLog( long taskId, const QString &message )
{
    {
        QMutexLocker locker( &m_mutex );
        if ( !m_tasks.contains( taskId ) )
            return;
        appendTaskLogLocked( m_tasks[taskId].logBuffer, message );
        queueTaskLogLocked( taskId, message );
    }
    flushPendingSignals();
}

void TaskCenter::markTaskRunning( long taskId )
{
    {
        QMutexLocker locker( &m_mutex );
        if ( !m_tasks.contains( taskId ) || isTerminalStatus( m_tasks[taskId].status ) )
            return;
        setTaskStatusLocked( m_tasks[taskId], TaskStatus::Running );
        updatePipelineForTaskLocked( taskId );
        queueTaskUpdatedLocked( taskId );
    }
    flushPendingSignals();
}

void TaskCenter::markTaskCompleted( long taskId,
                                    const QVariantMap &results,
                                    const Json::Value &resultPayload )
{
    QString autoLoadPath;
    bool shouldAutoLoad = false;
    std::optional<ExecutionStoreRequest> storeRequest;
    {
        QMutexLocker locker( &m_mutex );
        // Terminal is final: a late duplicate record (listener vs catch-up) is a no-op.
        if ( !m_tasks.contains( taskId ) || isTerminalStatus( m_tasks[taskId].status ) )
            return;
        setTaskStatusLocked( m_tasks[taskId], TaskStatus::Completed );
        traceTaskEvent( "terminal", "ok", taskId, m_tasks[taskId].algorithmId );
        m_tasks[taskId].resultPayload = resultPayload;
        // 12.0: TasksCompleted is counted at the setTaskStatusLocked seam —
        // one funnel for all terminal transitions.
        m_tasks[taskId].progressPercentage = 1.0;
        m_tasks[taskId].endTime = taskTimestampUtc();
        appendTaskLogLocked( m_tasks[taskId].logBuffer, QString( QStringLiteral( "[%1] Task completed successfully." ) )
                                            .arg( m_tasks[taskId].endTime.toString( QStringLiteral( "hh:mm:ss" ) ) ) );

        auto &task = m_tasks[taskId];
        // A fused-chain head physically materializes only the TAIL output;
        // its own declared intermediate path is never written. Do not retain
        // that pre-declared path merely because it is non-empty: force the
        // completion path below to re-resolve from the fused result payload
        // (whose `output` is the tail artifact) or stay empty.
        if ( m_fusedChains.contains( taskId ) )
            task.outputLayerPath.clear();
        if ( task.outputLayerPath.isEmpty() && !results.isEmpty() )
        {
            if ( task.outputDeclarationResolved )
            {
                if ( task.declaredFileOutputNames.size() == 1 )
                {
                    const auto out = results.constFind( task.declaredFileOutputNames.front() );
                    if ( out != results.constEnd() && out.value().canConvert<QString>() )
                        task.outputLayerPath = out.value().toString();
                }
            }
            else
            {
                auto outIt = results.find( QStringLiteral( "output" ) );
                if ( outIt != results.end() && outIt.value().canConvert<QString>() )
                {
                    task.outputLayerPath = outIt.value().toString();
                }
                else
                {
                    for ( auto it = results.begin(); it != results.end(); ++it )
                        if ( it.value().canConvert<QString>() && !it.value().toString().isEmpty() )
                        {
                            task.outputLayerPath = it.value().toString();
                            break;
                        }
                }
            }
        }
        if ( task.outputLayerPath.isEmpty() )
        {
            if ( task.outputDeclarationResolved )
            {
                if ( task.declaredFileOutputNames.size() == 1 )
                {
                    const QString name = task.declaredFileOutputNames.front();
                    if ( resultPayload.isObject() && resultPayload[name.toStdString()].isString() )
                        task.outputLayerPath = QString::fromStdString(
                            resultPayload[name.toStdString()].asString() );
                }
            }
            else
            {
                task.outputLayerPath = outputPathFromResult( resultPayload );
            }
        }
        if ( task.outputDeclarationResolved && task.declaredFileOutputNames.size() > 1 )
        {
            Json::Value declared( Json::objectValue );
            for ( const QString &name : task.declaredFileOutputNames )
            {
                const std::string key = name.toStdString();
                if ( resultPayload.isObject() && resultPayload[key].isString()
                     && !resultPayload[key].asString().empty() )
                    declared[key] = resultPayload[key];
                else
                {
                    const QString path = declaredOutputPathInParams( task.parameterMap, name );
                    if ( !path.isEmpty() )
                        declared[key] = path.toStdString();
                }
            }
            if ( !declared.empty() )
            {
                if ( !task.resultPayload.isObject() )
                    task.resultPayload = Json::Value( Json::objectValue );
                task.resultPayload["declaredOutputs"] = declared;
            }
        }

        shouldAutoLoad = m_tasks[taskId].autoLoadLayer && !m_tasks[taskId].outputLayerPath.isEmpty();
        autoLoadPath = m_tasks[taskId].outputLayerPath;

        // Terminal transitions own their listener-dispatch mapping: without
        // this, tasks finalized off the listener path (stranded Cancelling,
        // shutdown) leak their jobId→taskId entry forever (review P2).
        if ( !m_tasks[taskId].jobId.empty() )
            m_taskByJobId.remove( m_tasks[taskId].jobId );

        // Execution-cache store (#667/#726): the output of a completed
        // revision-identified task is reusable by a future identical run.
        // The fingerprint hex is stamped into the payload first so consumers
        // (CLI asset registration, provenance) can bind the produced asset to
        // the exact producing execution.
        {
            const auto fpIt = m_taskFingerprints.constFind( taskId );
            if ( fpIt != m_taskFingerprints.constEnd() && fpIt->isValid()
                 && m_tasks[taskId].resultPayload.isObject()
                 && !m_tasks[taskId].resultPayload.isMember( "executionFingerprint" ) )
            {
                m_tasks[taskId].resultPayload["executionFingerprint"] = fpIt->toHex().toStdString();
            }
            storeRequest = takeExecutionStoreRequestLocked( taskId );
        }

        updatePipelineForTaskLocked( taskId );
        queueTaskUpdatedLocked( taskId );
        // 8.0 WP-A: O(children) promotion of unblocked children onto the
        // ready heap before the admission pass runs.
        promoteChildrenOfLocked( taskId );
        processNextQueuedTasks();
    }

    // Execution-cache store is filesystem (stat + optional pool copy) and
    // must not run under m_mutex — same shape as commitSubmissionFingerprint
    // after prepareSubmissionFingerprintLocked (#930).
    if ( storeRequest )
        storeExecutionResult( std::move( *storeRequest ) );

    // Phase C: members never dispatch (see submitPipeline). The tail is
    // completed only when its declared path is the chain result and that
    // file exists. Other members wrote nothing, but once that tail file
    // exists they must leave Queued — a successful pipeline would otherwise
    // keep a live slot per middle step. Their result records the fusion and
    // is not the chain output (fusedMember, no output path of their own).
    QList<long> fusedMembers;
    {
        QMutexLocker locker( &m_mutex );
        const auto bindingIt = m_fusedChains.constFind( taskId );
        if ( bindingIt != m_fusedChains.constEnd() )
        {
            fusedMembers = bindingIt->memberTaskIds;
            m_fusedChains.erase( bindingIt );
        }
    }
    const QString fusedProducedOutput = outputPathFromResult( resultPayload );
    struct FusedMemberSnap
    {
        long taskId = -1;
        QString declared;
        bool open = false;
    };
    QList<FusedMemberSnap> fusedSnaps;
    for ( long memberTaskId : fusedMembers )
    {
        FusedMemberSnap snap;
        snap.taskId = memberTaskId;
        {
            QMutexLocker locker( &m_mutex );
            const auto it = m_tasks.constFind( memberTaskId );
            if ( it != m_tasks.constEnd() && !isTerminalStatus( it->status ) )
            {
                snap.open = true;
                snap.declared = it->outputLayerPath;
                if ( snap.declared.isEmpty() )
                    snap.declared = findOutputPathInParams( it->parameterMap );
            }
        }
        fusedSnaps.append( snap );
    }
    bool tailFileReady = false;
    if ( !fusedProducedOutput.isEmpty() )
    {
        for ( const FusedMemberSnap &snap : fusedSnaps )
        {
            if ( snap.open && snap.declared == fusedProducedOutput
                 && QFile::exists( snap.declared ) )
            {
                tailFileReady = true;
                break;
            }
        }
    }
    if ( tailFileReady )
    {
        for ( const FusedMemberSnap &snap : fusedSnaps )
        {
            if ( !snap.open || snap.declared == fusedProducedOutput )
                continue;
            {
                QMutexLocker locker( &m_mutex );
                const auto it = m_tasks.find( snap.taskId );
                if ( it == m_tasks.end() || isTerminalStatus( it->status ) )
                    continue;
                // No raster of its own: do not auto-load, cache, or publish
                // the tail bytes as this member's output.
                it->outputLayerPath.clear();
                it->autoLoadLayer = false;
                m_taskFingerprints.remove( snap.taskId );
                m_taskFingerprintParams.remove( snap.taskId );
                m_taskChainedEdges.remove( snap.taskId );
                m_taskRegisteredInputStats.remove( snap.taskId );
            }
            Json::Value fusedNote( Json::objectValue );
            fusedNote["fusedIntoTail"] = true;
            fusedNote["tailPath"] = fusedProducedOutput.toStdString();
            markTaskCompleted( snap.taskId, QVariantMap(), fusedNote );
        }
    }
    for ( const FusedMemberSnap &snap : fusedSnaps )
    {
        if ( !snap.open || !tailFileReady || snap.declared != fusedProducedOutput )
            continue;
        markTaskCompleted( snap.taskId, results, resultPayload );
    }

    flushPendingLaunches();
    flushPendingSignals();
    fireTaskCompletionCallbacks( taskId );

    if ( shouldAutoLoad && !autoLoadPath.isEmpty() )
        emit layerAutoLoadRequested( autoLoadPath, taskId );
}

void TaskCenter::cascadeCancelTargetsLocked( const QList<long> &targets, long userRootId,
                                             const QString &upstreamCause, bool cleanupScratchOutputs,
                                             QList<long> &cascadeCanceledIds,
                                             std::vector<std::pair<std::string, long>> &jobCancelTargets,
                                             QList<QPointer<QgsTask>> &handlesToCancel,
                                             QStringList &scratchPathsToUnlink,
                                             TaskCancelReason reason )
{
    for ( long targetId : targets )
    {
        const auto targetIt = m_tasks.find( targetId );
        if ( targetIt == m_tasks.end() )
            continue; // never insert a ghost task via operator[] (#1089)
        auto &info = targetIt.value();
        if ( isTerminalStatus( info.status ) )
            continue;

        if ( info.taskHandle )
            handlesToCancel.append( info.taskHandle );

        const bool isUserRoot = ( targetId == userRootId );
        // 9.0 M3: every target carries the CALLER's typed reason (User /
        // Shutdown / StructuredJoin) — the root must not be hardcoded to
        // User or a shutdown teardown would mislabel its roots. A repeated
        // cancel inside one Cancelling episode keeps the FIRST reason.
        if ( info.status != TaskStatus::Cancelling )
            info.cancelReason = reason;
        if ( !info.jobId.empty() )
        {
            // Dispatched work: the worker observes the cancel flag and the
            // terminal Canceled record arrives via the listener. Track the
            // in-between explicitly so entries/UI can show "cancelling".
            // 12.0 D4: stamp the request + arm the watchdog BEFORE the
            // transition — setTaskStatusLocked counts armed deadlines at the
            // seam. Stamping on Cancelling ENTRY (rather than once-ever)
            // covers resurrection paths (auto-retry, a stray Running record):
            // a task re-canceled after leaving Cancelling gets a fresh
            // deadline, while a repeat cancel inside one episode keeps the
            // FIRST request's deadline (bounded latency measured from the
            // initial request).
            if ( info.status != TaskStatus::Cancelling )
            {
                info.cancelRequestStamp = std::chrono::steady_clock::now();
                if ( m_cancelWatchdogMs > 0 )
                    info.cancelDeadline = info.cancelRequestStamp
                                          + std::chrono::milliseconds( m_cancelWatchdogMs );
            }
            setTaskStatusLocked( info, TaskStatus::Cancelling );
            ensureWatchdogStartedLocked();
            jobCancelTargets.emplace_back( info.jobId, targetId );
            appendTaskLogLocked( info.logBuffer, isUserRoot
                                     ? QStringLiteral( "Cancellation requested by user." )
                                     : QStringLiteral( "Cancellation requested due to upstream parent task %1." ).arg( upstreamCause ) );
        }
        else
        {
            setTaskStatusLocked( info, TaskStatus::Canceled );
            info.errorMessage = isUserRoot
                                  ? QStringLiteral( "Task canceled" )
                                  : QStringLiteral( "Canceled due to upstream parent task %1." ).arg( upstreamCause );
            info.endTime = taskTimestampUtc();
            appendTaskLogLocked( info.logBuffer, isUserRoot
                                     ? QStringLiteral( "Task canceled by user." )
                                     : QStringLiteral( "Canceled due to upstream parent task %1." ).arg( upstreamCause ) );
            cascadeCanceledIds.append( targetId );

            if ( cleanupScratchOutputs && isScratchOutputPath( info.outputLayerPath ) )
                scratchPathsToUnlink.append( info.outputLayerPath );
        }

        updatePipelineForTaskLocked( targetId );
        queueTaskUpdatedLocked( targetId );
    }
}

void TaskCenter::dispatchPendingCancels( const QList<QPointer<QgsTask>> &handlesToCancel,
                                         const std::vector<std::pair<std::string, long>> &jobCancelTargets,
                                         const QString &strandedReason,
                                         TaskCancelReason reason )
{
    // Attached QgsTask objects are owned by the main thread and cancel() has
    // no thread-safety guarantee; marshal the call onto the handle's own
    // thread instead of calling it from whatever worker thread got here.
    for ( const QPointer<QgsTask> &handle : handlesToCancel )
    {
        if ( handle )
        {
            QMetaObject::invokeMethod( handle, [handle]() { if ( handle ) handle->cancel(); },
                                       Qt::QueuedConnection );
        }
    }

    bool finalizedAny = false;
    for ( const auto &[jobId, targetId] : jobCancelTargets )
    {
        if ( sicnu::jobs::JobEngine::instance().cancel( jobId ) )
            continue;

        // The engine no longer knows this job (stale/expired id): no terminal
        // record will arrive via the listener, so the task would strand in
        // Cancelling forever and starve waiters. Finalize it here.
        bool fireCallbacks = false;
        {
            QMutexLocker locker( &m_mutex );
            if ( m_tasks.contains( targetId ) && m_tasks[targetId].status == TaskStatus::Cancelling )
            {
                auto &info = m_tasks[targetId];
                setTaskStatusLocked( info, TaskStatus::Canceled );
                if ( info.cancelReason == TaskCancelReason::None )
                    info.cancelReason = reason;
                info.errorMessage = strandedReason;
                info.endTime = taskTimestampUtc();
                appendTaskLogLocked( info.logBuffer, strandedReason );
                // Drop the listener map immediately — waiting for
                // clearCompletedTasks leaked jobId→taskId for the lifetime of
                // the terminal task entry.
                if ( !info.jobId.empty() )
                {
                    m_taskByJobId.remove( info.jobId );
                    info.jobId.clear();
                }
                updatePipelineForTaskLocked( targetId );
                queueTaskUpdatedLocked( targetId );
                fireCallbacks = true;
            }
        }
        if ( fireCallbacks )
        {
            flushPendingSignals();
            fireTaskCompletionCallbacks( targetId );
            finalizedAny = true;
        }
    }
    // A stranded-cancel finalization frees scheduler capacity: rerun
    // admission here, or the freed slot waits for an unrelated task event
    // (the queue can stay blocked indefinitely when this was the only
    // transition).
    if ( finalizedAny )
    {
        {
            QMutexLocker locker( &m_mutex );
            processNextQueuedTasks();
        }
        flushPendingLaunches();
        flushPendingSignals();
    }
}

void TaskCenter::ensureWatchdogStartedLocked()
{
    // m_mutex held. Thread creation takes no scheduler locks; the new thread
    // blocks on m_mutex until the caller releases — no lock ordering issue.
    // Shutdown early-out: cancelAllForShutdown cascades into here AFTER
    // stopWatchdog() joined the thread — respawning then would leak a live
    // watchdog past shutdown()'s return (review P2).
    if ( m_watchdogThread.joinable() || m_cancelWatchdogMs == 0
         || m_isShuttingDown.load() )
        return;
    m_watchdogStop.store( false );
    m_watchdogThread = std::thread( [this]() { watchdogMain(); } );
}

void TaskCenter::stopWatchdog()
{
    // The stop flag and the thread-object handoff run under m_mutex so a
    // concurrent ensureWatchdogStartedLocked cannot interleave: its
    // check+spawn is one m_mutex critical section, and whichever runs second
    // decides deterministically — a spawn that already committed gets its
    // thread moved out and joined here (the stop flag is set BEFORE the
    // move so the moved thread cannot keep ticking), a later spawn sees
    // m_isShuttingDown and refuses. The JOIN itself runs with no scheduler
    // lock: the watchdog needs m_mutex to finish its current enforce pass.
    std::thread thread;
    {
        QMutexLocker locker( &m_mutex );
        m_watchdogStop.store( true );
        thread = std::move( m_watchdogThread );
    }
    {
        std::lock_guard<std::mutex> lock( m_watchdogMutex );
        m_watchdogCv.notify_all();
    }
    if ( thread.joinable() )
        thread.join();
}

void TaskCenter::watchdogMain()
{
    std::unique_lock<std::mutex> lock( m_watchdogMutex );
    while ( !m_watchdogStop.load( std::memory_order_relaxed ) )
    {
        // Bounded poll: the cv exists for prompt STOP, not for wake-on-arm —
        // a 25 ms tick is far below any configured cancel timeout.
        m_watchdogCv.wait_for( lock, std::chrono::milliseconds( 25 ) );
        if ( m_watchdogStop.load( std::memory_order_relaxed ) )
            break;
        lock.unlock();
        enforceCancelDeadlines();
        lock.lock();
    }
}

void TaskCenter::enforceCancelDeadlines()
{
    QList<long> firedIds;
    {
        QMutexLocker locker( &m_mutex );
        if ( m_armedCancelDeadlines == 0 )
            return; // one comparison when nothing is armed
        const auto now = std::chrono::steady_clock::now();
        // #1159: iterate the armed index, not the whole task map — the
        // aging-sweep design applied to the cancel deadline. setTaskStatusLocked
        // below mutates the set, so the loop runs over a snapshot copy.
        const QList<long> armedIds = m_armedCancelTaskIds.values();
        for ( long armedId : armedIds )
        {
            auto it = m_tasks.find( armedId );
            if ( it == m_tasks.end() )
                continue;
            AlgorithmTaskInfo &info = it.value();
            if ( info.status != TaskStatus::Cancelling
                 || info.cancelDeadline == std::chrono::steady_clock::time_point{}
                 || now < info.cancelDeadline )
                continue;
            // The worker never delivered a terminal record within the
            // cancel window (hung executor, lost record, engine bug) —
            // finalize so waiters, slots and completion callbacks resolve.
            // Detaching the job mapping first turns a late record into a
            // foreign-job no-op instead of a terminal-status violation.
            const std::string jobId = info.jobId;
            if ( !jobId.empty() )
                m_taskByJobId.remove( jobId );
            setTaskStatusLocked( info, TaskStatus::Canceled );
            if ( info.cancelReason == TaskCancelReason::None )
                info.cancelReason = TaskCancelReason::Engine;
            info.errorMessage = QStringLiteral(
                                    "Cancel watchdog: no terminal worker record within %1 ms." )
                                    .arg( m_cancelWatchdogMs );
            info.endTime = taskTimestampUtc();
            appendTaskLogLocked( info.logBuffer,
                QString( QStringLiteral( "[%1] %2" ) )
                    .arg( info.endTime.toString( QStringLiteral( "hh:mm:ss" ) ),
                          info.errorMessage ) );
            updatePipelineForTaskLocked( it.key() );
            queueTaskUpdatedLocked( it.key() );
            traceTaskEvent( "cancel", "watchdog_timeout", it.key(), info.algorithmId );
            sicnu::runtime::observability::ExecutionTelemetry::instance().increment(
                sicnu::runtime::observability::Counter::CancelWatchdogFired );
            firedIds.append( it.key() );
        }
    }
    if ( firedIds.isEmpty() )
        return;
    flushPendingSignals();
    for ( long id : firedIds )
        fireTaskCompletionCallbacks( id );
    // Watchdog finalizations free slots/leases: rerun admission now so the
    // queue cannot stall until some unrelated transition happens.
    {
        QMutexLocker locker( &m_mutex );
        processNextQueuedTasks();
    }
    flushPendingLaunches();
    flushPendingSignals();
}

const char *taskCancelReasonName( TaskCancelReason reason )
{
    switch ( reason )
    {
    case TaskCancelReason::User: return "user";
    case TaskCancelReason::Upstream: return "upstream";
    case TaskCancelReason::Shutdown: return "shutdown";
    case TaskCancelReason::StructuredJoin: return "structured_join";
    case TaskCancelReason::Engine: return "engine";
    case TaskCancelReason::None: break;
    }
    return "none";
}

bool isTransientExecutionError( const QString &error )
{
    const QString message = error.trimmed();
    // Every prefix below is produced by the worker INFRASTRUCTURE only — in
    // all of them the operator provably never produced a result, so a bounded
    // re-run cannot double-produce. (The prefixes are infrastructure-owned
    // namespace; an operator imitating them only widens its own retry
    // budget, which stays bounded by maxAutoRetries.)
    return message.startsWith( QStringLiteral( "worker crashed:" ) )
           || message.startsWith( QStringLiteral( "worker timeout:" ) )
           || message.startsWith( QStringLiteral( "worker protocol: cannot start" ) )
           || message.startsWith( QStringLiteral( "worker protocol: cannot send" ) )
           || message.startsWith( QStringLiteral( "worker protocol: malformed frame" ) );
}

bool TaskCenter::shouldAutoRetryLocked( const AlgorithmTaskInfo &task, const QString &error ) const
{
    // A worker losing its reply does not prove that Python produced no host
    // effects. Replaying a script or environment preparation must be explicit.
    if ( task.algorithmId == QStringLiteral( "python:run_script" )
         || task.algorithmId == QStringLiteral( "python:environment" ) )
        return false;
    // #1182: the user's cancel intent lives in TaskCenter (cancelReason +
    // the Cancelling status); auto-retry must never resurrect a task the
    // user asked to cancel, whatever the engine-side error class says.
    if ( task.status == TaskStatus::Cancelling || task.cancelReason != TaskCancelReason::None )
        return false;
    if ( m_maxAutoRetries <= 0 )
        return false;
    if ( task.autoRetryAttempts >= m_maxAutoRetries )
        return false;
    return isTransientExecutionError( error );
}

void TaskCenter::setMaxAutoRetries( int maxRetries )
{
    QMutexLocker locker( &m_mutex );
    m_maxAutoRetries = std::clamp( maxRetries, 0, 3 );
}

int TaskCenter::maxAutoRetries() const
{
    QMutexLocker locker( &m_mutex );
    return m_maxAutoRetries;
}

void TaskCenter::markTaskFailed( long taskId, const QString &error )
{
    QList<long> cascadeCanceledIds;
    std::vector<std::pair<std::string, long>> jobCancelTargets;
    QList<QPointer<QgsTask>> handlesToCancel;
    QStringList scratchPathsToUnlink;
    // Execution Plane 7.0: set when the task was resurrected by the bounded
    // transient auto-retry. The post-lock section then flushes the staged
    // re-dispatch (a staged launch must NEVER wait for an unrelated terminal
    // transition) but skips the failure cascade and the terminal completion
    // callbacks — the task is alive, not terminal.
    bool autoRetried = false;
    {
        QMutexLocker locker( &m_mutex );
        // Terminal is final: a late duplicate record (listener vs catch-up) is a no-op.
        if ( !m_tasks.contains( taskId ) || isTerminalStatus( m_tasks[taskId].status ) )
            return;

        // Execution Plane 7.0: bounded transient auto-retry. The task is
        // resurrected in place — children keep their DAG edges and no
        // terminal transition fires — with the failed attempt's job identity
        // cleared so the next admission pass dispatches a FRESH job (#799
        // pre-registration applies to the new id). The attempt counter and
        // the hard cap keep the loop bounded; a second transient failure
        // with an exhausted budget takes the normal Failed path below.
        if ( shouldAutoRetryLocked( m_tasks[taskId], error ) )
        {
            AlgorithmTaskInfo &info = m_tasks[taskId];
            const std::string deadJobId = info.jobId;
            ++info.autoRetryAttempts;
            setTaskStatusLocked( info, TaskStatus::Queued );
            info.jobId.clear();
            info.errorMessage.clear();
            info.endTime = QDateTime();
            info.progressPercentage = 0.0;
            // 12.0 review P1: the retried run must cancel cleanly — a stale
            // request stamp would suppress re-stamping in the cascade
            // (stamp-once rule), leaving the new attempt's Cancelling entry
            // with no armed deadline and no watchdog coverage.
            info.cancelRequestStamp = {};
            info.cancelDeadline = {};
            info.cancelReason = TaskCancelReason::None;
            // Fresh attempt: clear the prior run's start stamp so ExecutionEnd
            // telemetry measures this retry, not wall time since first attempt.
            info.runStartStamp = {};
            if ( !deadJobId.empty() )
            {
                m_taskByJobId.remove( deadJobId );
                // Retire the id: a late record for the failed attempt must be
                // discarded, not mapped back onto this resurrected task.
                m_retiredJobIds.insert( QString::fromStdString( deadJobId ) );
            }
            // Drop any staged launch still carrying the dead attempt so the
            // retry dispatches exactly once.
            for ( auto launchIt = m_pendingLaunches.begin();
                  launchIt != m_pendingLaunches.end(); )
            {
                if ( launchIt->taskId == taskId )
                    launchIt = m_pendingLaunches.erase( launchIt );
                else
                    ++launchIt;
            }
            // #702 symmetry with the permanent-failure path below: the dead
            // attempt's engine job must be cancelled, or an externally-driven
            // transient report (markTaskFailed is public — GUI async runner)
            // leaves it running beside the resurrected task, producing into
            // the same outputs. Engine cancel of an already-terminal job is a
            // harmless no-op (the listener path lands here too).
            if ( !deadJobId.empty() )
                jobCancelTargets.emplace_back( deadJobId, taskId );
            // Fresh log/progress dedup keys: the dead attempt's forwarded
            // counts must not suppress the retry's early records (delta
            // records restart at engine index 0; a stale `seen` silently
            // dropped the resurrected attempt's log lines).
            m_forwardedLogCounts.remove( taskId );
            m_lastForwardedProgress.remove( taskId );
            g_lastEmittedTaskProgress.remove( taskId );
            // The retried run records fresh identity: drop the failed
            // attempt's fingerprint bookkeeping (the legacy removals below
            // do not run on this early-return path). Also drop chained-edge /
            // input-stat maps — fingerprints are prepared only at submit, so
            // keeping them would leak forever in long-lived hosts (#1089).
            m_taskFingerprints.remove( taskId );
            m_taskFingerprintParams.remove( taskId );
            m_taskChainedEdges.remove( taskId );
            m_taskRegisteredInputStats.remove( taskId );
            // 8.0 WP-A: resurrect onto the ready heap — its heap entries were
            // dropped when the task was staged/dispatched, so a fresh serial
            // is required or the retry would strand.
            pushReadyCandidateLocked( taskId );
            appendTaskLogLocked( info.logBuffer,
                QString( QStringLiteral( "[%1] Transient failure — auto-retry %2/%3: %4" ) )
                    .arg( QDateTime::currentDateTimeUtc().toString( QStringLiteral( "hh:mm:ss" ) ) )
                    .arg( info.autoRetryAttempts )
                    .arg( m_maxAutoRetries )
                    .arg( error ) );
            // Keep the pipeline step status truthful during the retry window
            // (the legacy path recomputes it below; this early branch does
            // not reach that recompute).
            updatePipelineForTaskLocked( taskId );
            sicnu::runtime::observability::ExecutionTelemetry::instance().increment(
                sicnu::runtime::observability::Counter::TaskAutoRetries );
            traceTaskEvent( "retry", "transient", taskId, info.algorithmId,
                            QStringLiteral( "attempt=%1/%2 class=%3" )
                                .arg( info.autoRetryAttempts )
                                .arg( m_maxAutoRetries )
                                .arg( error.left( 60 ) ) );
            queueTaskUpdatedLocked( taskId );
            processNextQueuedTasks();
            autoRetried = true;
        }
        else
        {
        // The root's own engine job must be cancelled too (#702, symmetric
        // with markTaskCanceled): an externally-driven failure must kill the
        // still-running engine job, or it keeps writing output while the task
        // shows Failed. When the job is already terminal (the listener path),
        // engine cancel is a harmless no-op.
        const std::string rootJobId = m_tasks[taskId].jobId;
        if ( !rootJobId.empty() )
            jobCancelTargets.emplace_back( rootJobId, taskId );
        m_taskFingerprints.remove( taskId );
        m_taskFingerprintParams.remove( taskId );
        m_taskChainedEdges.remove( taskId );
        m_taskRegisteredInputStats.remove( taskId );
        setTaskStatusLocked( m_tasks[taskId], TaskStatus::Failed );
        traceTaskEvent( "terminal", "error", taskId, m_tasks[taskId].algorithmId, error.left( 120 ) );
        m_tasks[taskId].errorMessage = error;
        m_tasks[taskId].endTime = taskTimestampUtc();
        appendTaskLogLocked( m_tasks[taskId].logBuffer, QString( QStringLiteral( "[%1] Task failed: %2" ) )
                                            .arg( m_tasks[taskId].endTime.toString( QStringLiteral( "hh:mm:ss" ) ), error ) );
        // 8.0 WP-D evidence: when this failure ends a retry sequence, the
        // record must say WHY the task was retried and why it stopped.
        if ( m_tasks[taskId].autoRetryAttempts > 0 )
        {
            appendTaskLogLocked( m_tasks[taskId].logBuffer,
                QString( QStringLiteral( "[%1] Auto-retry budget exhausted after %2 transient failure attempt(s); failing permanently (operator errors and cancellations are never auto-retried)." ) )
                    .arg( m_tasks[taskId].endTime.toString( QStringLiteral( "hh:mm:ss" ) ) )
                    .arg( m_tasks[taskId].autoRetryAttempts ) );
        }
        if ( !rootJobId.empty() )
            m_taskByJobId.remove( rootJobId );
        updatePipelineForTaskLocked( taskId );
        queueTaskUpdatedLocked( taskId );

        const QList<long> descendants = collectTransitiveDescendantsLocked( taskId );
        cascadeCancelTargetsLocked( descendants, -1, QStringLiteral( "failure" ), false,
                                    cascadeCanceledIds, jobCancelTargets, handlesToCancel,
                                    scratchPathsToUnlink );

        processNextQueuedTasks();
        }
    }
    // R7 FM-3: Dispatch pending cancellations to free worker slots in JobEngine
    // BEFORE flushing pending launches (such as retries or newly unblocked tasks).
    dispatchPendingCancels( handlesToCancel, jobCancelTargets,
                            QStringLiteral( "Job no longer known to the engine; task canceled after upstream failure." ) );
    flushPendingLaunches();
    flushPendingSignals();
    if ( autoRetried )
    {
        return;
    }

    unlinkScratchOutputs( scratchPathsToUnlink );

    fireTaskCompletionCallbacks( taskId );
    for ( long id : cascadeCanceledIds )
        fireTaskCompletionCallbacks( id );
}

void TaskCenter::markTaskCanceled( long taskId, const QString &reason, TaskCancelReason cancelReason )
{
    QList<long> cascadeCanceledIds;
    std::vector<std::pair<std::string, long>> jobCancelTargets;
    QList<QPointer<QgsTask>> handlesToCancel;
    QStringList scratchPathsToUnlink;
    {
        QMutexLocker locker( &m_mutex );
        // Terminal is final: a late duplicate record (listener vs catch-up) is a no-op.
        if ( !m_tasks.contains( taskId ) || isTerminalStatus( m_tasks[taskId].status ) )
            return;
        // The root's own engine job must be cancelled too (#702): callers of
        // markTaskCanceled other than processJobRecord (e.g. future direct
        // paths) would otherwise orphan a running job that keeps writing
        // output while the task shows Canceled. When the job is already
        // terminal (the listener path), engine cancel is a harmless no-op.
        const std::string rootJobId = m_tasks[taskId].jobId;
        if ( !rootJobId.empty() )
            jobCancelTargets.emplace_back( rootJobId, taskId );
        m_taskFingerprints.remove( taskId );
        m_taskFingerprintParams.remove( taskId );
        m_taskChainedEdges.remove( taskId );
        m_taskRegisteredInputStats.remove( taskId );
        setTaskStatusLocked( m_tasks[taskId], TaskStatus::Canceled );
        traceTaskEvent( "cancel", taskCancelReasonName( cancelReason ), taskId,
                        m_tasks[taskId].algorithmId, reason.left( 120 ) );
        // 9.0 M3: the terminal record often arrives AFTER the cascade already
        // stamped the typed reason (User/Upstream/StructuredJoin) at request
        // time — the engine's generic Cancelled record must not overwrite it
        // with the listener-path default. Only an unstamped task takes the
        // caller's reason.
        if ( m_tasks[taskId].cancelReason == TaskCancelReason::None )
            m_tasks[taskId].cancelReason = cancelReason;
        m_tasks[taskId].errorMessage = reason;
        m_tasks[taskId].endTime = taskTimestampUtc();
        appendTaskLogLocked( m_tasks[taskId].logBuffer, QString( QStringLiteral( "[%1] %2" ) )
                                            .arg( m_tasks[taskId].endTime.toString( QStringLiteral( "hh:mm:ss" ) ), reason ) );
        if ( !rootJobId.empty() )
            m_taskByJobId.remove( rootJobId );
        updatePipelineForTaskLocked( taskId );
        queueTaskUpdatedLocked( taskId );

        const QList<long> descendants = collectTransitiveDescendantsLocked( taskId );
        cascadeCancelTargetsLocked( descendants, -1, QStringLiteral( "cancellation" ), false,
                                    cascadeCanceledIds, jobCancelTargets, handlesToCancel,
                                    scratchPathsToUnlink );

        processNextQueuedTasks();
    }
    dispatchPendingCancels( handlesToCancel, jobCancelTargets,
                            QStringLiteral( "Job no longer known to the engine; task canceled." ) );
    flushPendingLaunches();
    flushPendingSignals();

    unlinkScratchOutputs( scratchPathsToUnlink );

    fireTaskCompletionCallbacks( taskId );
    for ( long id : cascadeCanceledIds )
        fireTaskCompletionCallbacks( id );
}

bool TaskCenter::cancelTask( long taskId, TaskCancelReason reason )
{
    std::vector<std::pair<std::string, long>> jobCancelTargets;
    QList<long> cascadeCanceledIds;
    QList<QPointer<QgsTask>> handlesToCancel;
    QStringList scratchPathsToUnlink;
    {
        QMutexLocker locker( &m_mutex );
        if ( !m_tasks.contains( taskId ) )
            return false;
        if ( isTerminalStatus( m_tasks[taskId].status ) )
            return false;

        QList<long> targets;
        targets.append( taskId );
        targets.append( collectTransitiveDescendantsLocked( taskId ) );

        cascadeCancelTargetsLocked( targets, taskId, QStringLiteral( "cancellation" ), true,
                                    cascadeCanceledIds, jobCancelTargets, handlesToCancel,
                                    scratchPathsToUnlink, reason );

        processNextQueuedTasks();
    }
    dispatchPendingCancels( handlesToCancel, jobCancelTargets,
                            QStringLiteral( "Job no longer known to the engine; task canceled." ),
                            reason );
    flushPendingLaunches();
    flushPendingSignals();

    unlinkScratchOutputs( scratchPathsToUnlink );

    for ( long id : cascadeCanceledIds )
        fireTaskCompletionCallbacks( id );

    return true;
}

bool TaskCenter::cancelPipeline( long pipelineId, TaskCancelReason reason )
{
    if ( pipelineId < 0 )
        return false;

    PipelineExecutionInfo pipeInfo = getPipelineInfo( pipelineId );
    if ( pipeInfo.pipelineId < 0 )
        return false;

    bool canceledAny = false;
    for ( long taskId : pipeInfo.stepToTaskId.values() )
    {
        if ( cancelTask( taskId, reason ) )
            canceledAny = true;
    }
    return canceledAny;
}

bool TaskCenter::pauseTask( long taskId )
{
    bool ok = false;
    {
        QMutexLocker locker( &m_mutex );
        if ( !m_tasks.contains( taskId ) )
            return false;
        if ( m_tasks[taskId].status == TaskStatus::Running
             || m_tasks[taskId].status == TaskStatus::Dispatching )
        {
            // JobEngine has no pause primitive: a worker either runs or is
            // cancelled. Only tasks backed by a QgsTask handle (legacy
            // QgsTask path, where hold() genuinely parks the work) may pause;
            // engine-dispatched tasks must NOT fabricate Paused (#702) — the
            // status would free an admission slot while the worker keeps
            // running at full speed.
            if ( !m_tasks[taskId].taskHandle )
                return false;
            // hold() has the same thread-affinity caveat as cancel()
            // (dispatchPendingCancels marshals that call): invoke it on the
            // handle's own thread instead of the caller's (#616).
            QgsTask *handle = m_tasks[taskId].taskHandle.data();
            QMetaObject::invokeMethod( handle, [handle]() { handle->hold(); },
                                       Qt::QueuedConnection );
            setTaskStatusLocked( m_tasks[taskId], TaskStatus::Paused );
            appendTaskLogLocked( m_tasks[taskId].logBuffer, QStringLiteral( "Task paused." ) );
            updatePipelineForTaskLocked( taskId );
            queueTaskUpdatedLocked( taskId );
            ok = true;
        }
    }
    if ( ok )
        flushPendingSignals();
    return ok;
}

bool TaskCenter::resumeTask( long taskId )
{
    bool ok = false;
    {
        QMutexLocker locker( &m_mutex );
        if ( !m_tasks.contains( taskId ) )
            return false;
        if ( m_tasks[taskId].status == TaskStatus::Paused )
        {
            if ( m_tasks[taskId].taskHandle )
            {
                QgsTask *handle = m_tasks[taskId].taskHandle.data();
                QMetaObject::invokeMethod( handle, [handle]() { handle->unhold(); },
                                           Qt::QueuedConnection );
            }
            setTaskStatusLocked( m_tasks[taskId], TaskStatus::Running );
            appendTaskLogLocked( m_tasks[taskId].logBuffer, QStringLiteral( "Task resumed." ) );
            updatePipelineForTaskLocked( taskId );
            queueTaskUpdatedLocked( taskId );
            ok = true;
        }
    }
    if ( ok )
        flushPendingSignals();
    return ok;
}

long TaskCenter::retryTask( long taskId )
{
    AlgorithmTaskInfo oldInfo;
    {
        QMutexLocker locker( &m_mutex );
        if ( !m_tasks.contains( taskId ) )
            return 0;
        // A non-terminal task is still schedulable/running: enqueueing a
        // retry beside it would execute the same work twice (#616).
        if ( !isTerminalStatus( m_tasks[taskId].status ) )
            return 0;
        oldInfo = m_tasks[taskId];
    }

    // Retry must not strand behind parents that can never satisfy DAG gating
    // (#685): a cascade-canceled/failed parent is terminal-but-not-Completed,
    // so a retry keeping it would sit in Queued forever. Keep parents that
    // completed or are still live; drop the rest (missing parents already
    // count as satisfied).
    QList<long> retryParents;
    {
        QMutexLocker locker( &m_mutex );
        for ( long parentId : oldInfo.parentTaskIds )
        {
            const auto it = m_tasks.find( parentId );
            if ( it == m_tasks.end() )
                continue; // cleared: treated as satisfied, drop from the list
            if ( it->status == TaskStatus::Completed || !isTerminalStatus( it->status ) )
                retryParents.append( parentId );
        }
    }

    long newTaskId = -1;
    if ( oldInfo.hasJobRequest )
    {
        // Dispatched-step retries historically ran parent-free. Keep LIVE
        // parents (still-running upstream steps whose $parent.port
        // placeholders resolve from their payloads) and drop only the
        // unsatisfiable terminal ones — running ahead of a live parent would
        // execute with unresolved placeholder paths (review P1). The staged
        // admission path enforces parent gating at scheduling time.
        newTaskId = submitJobImpl( oldInfo.jobRequest, oldInfo.jobExecutor, {}, oldInfo.autoLoadLayer,
                                   oldInfo.priority, retryParents, oldInfo.latencyClass );
    }
    else
    {
        // 12.0 D2: carry the RESOLVED lane — a lane that came from an
        // explicit override must not silently revert to source mapping.
        newTaskId = enqueueTask( oldInfo.algorithmId, oldInfo.parameterMap, oldInfo.autoLoadLayer,
                                 oldInfo.priority, retryParents, true, oldInfo.resourceEstimateOverrideMb,
                                 oldInfo.source, oldInfo.latencyClass );
    }
    if ( newTaskId <= 0 )
        return 0;

    // Keep the retry attached to its pipeline (#702): without the remap the
    // pipeline kept pointing at the OLD canceled task, so a retried step could
    // never un-fail the pipeline and MCP workflow status stayed wrong.
    bool emitIdentitySnapshot = false;
    if ( oldInfo.pipelineId >= 0 && !oldInfo.stepId.isEmpty() )
    {
        QMutexLocker locker( &m_mutex );
        auto pipeIt = m_pipelines.find( oldInfo.pipelineId );
        auto newIt = m_tasks.find( newTaskId );
        if ( pipeIt != m_pipelines.end() && newIt != m_tasks.end() )
        {
            const std::string stepKey = oldInfo.stepId.toStdString();
            PipelineExecutionInfo &pipe = pipeIt.value();
            pipe.taskToStepId.remove( taskId );
            pipe.taskToStepId[newTaskId] = stepKey;
            pipe.stepToTaskId[stepKey] = newTaskId;
            // #2123: a fast retried task may already be past Queued (it can
            // even be terminal) by the time the identity binds — the step
            // status must mirror the task's ACTUAL state, never a stale
            // Queued that overwrites a real completion.
            pipe.stepStatuses[stepKey] = newIt->status;
            newIt->pipelineId = oldInfo.pipelineId;
            newIt->stepId = oldInfo.stepId;

            // Recompute the roll-up from step statuses: the retried step is
            // queued again, so an all-terminal pipeline reopens; a failure
            // latch from a DIFFERENT step must survive.
            bool allTerminal = !pipe.stepToTaskId.isEmpty();
            bool anyFailed = false;
            for ( auto it = pipe.stepToTaskId.begin(); it != pipe.stepToTaskId.end(); ++it )
            {
                const auto taskIt = m_tasks.find( it.value() );
                if ( taskIt == m_tasks.end() )
                {
                    allTerminal = false;
                    break;
                }
                if ( !isTerminalStatus( taskIt->status ) )
                {
                    allTerminal = false;
                    break;
                }
                if ( taskIt->status == TaskStatus::Failed || taskIt->status == TaskStatus::Canceled )
                    anyFailed = true;
            }
            pipe.isCompleted = allTerminal;
            pipe.isFailed = allTerminal && anyFailed;
            if ( !allTerminal && pipe.errorMessage == oldInfo.errorMessage )
                pipe.errorMessage.clear(); // the only failed step is being retried
            // #2123: submission already flushed the identity-less snapshot
            // (dropped by WorkflowRunCoordinator::onTaskUpdated). Re-queue a
            // snapshot that now carries pipelineId/stepId so the coordinator
            // converges even when the retried task finished before the
            // binding ran — without this the pipeline never reopens and MCP
            // workflow status stays wrong.
            queueTaskUpdatedLocked( newTaskId );
            emitIdentitySnapshot = true;
        }
    }
    // Emitted only when the retry carries pipeline identity — a non-pipeline
    // retry needs no second snapshot (the first flush already delivered it).
    if ( emitIdentitySnapshot )
        flushPendingSignals();
    return newTaskId;
}

QList<AlgorithmTaskInfo> TaskCenter::allTasks() const
{
    QMutexLocker locker( &m_mutex );
    return m_tasks.values();
}

AlgorithmTaskInfo TaskCenter::getTaskInfo( long taskId ) const
{
    QMutexLocker locker( &m_mutex );
    return m_tasks.value( taskId );
}

bool TaskCenter::isExecutionQuiescent( const std::string &jobId ) const
{
    if ( jobId.empty() )
        return true;
    const auto job = sicnu::jobs::JobEngine::instance().snapshot( jobId );
    return !job || ( job->state != sicnu::jobs::JobState::Queued
                     && job->state != sicnu::jobs::JobState::Running );
}

void TaskCenter::clearCompletedTasks()
{
    QList<long> clearedTaskIds;
    std::vector<std::string> clearedJobIds;
    {
        QMutexLocker locker( &m_mutex );
        const QList<long> keys = m_tasks.keys();
        for ( long id : keys )
        {
            if ( !isTerminalStatus( m_tasks[id].status ) )
                continue;
            if ( !m_tasks[id].jobId.empty() )
                clearedJobIds.push_back( m_tasks[id].jobId );
            clearedTaskIds.append( id );
            // 8.0 WP-A: drop the task's derived admission state and its
            // incoming children-index edges BEFORE the map entry is gone.
            for ( long parentId : m_tasks[id].parentTaskIds )
                m_children.remove( parentId, id );
            // 9.0 M1: drop both directions of the ownership index for the
            // pruned task (outgoing owner edges and incoming child edges).
            m_ownedChildren.remove( id );
            // keys(id) returns the OWNER ids for which this pruned task is a
            // child. Remove those reverse edges as (owner, id); removing
            // (id, owner) inverts the direction and leaves the index behind.
            const QList<long> ownerIds = m_ownedChildren.keys( id );
            for ( long ownerId : ownerIds )
                m_ownedChildren.remove( ownerId, id );
            forgetDerivedTaskStateLocked( id );
            m_tasks.remove( id );
        }
        // Drop listener-dispatch / delta-dedup state for the cleared tasks
        // (ADR 0052): a straggler job record for a pruned job must no-op as
        // an unknown jobId instead of re-materializing bookkeeping.
        for ( long id : clearedTaskIds )
        {
            m_forwardedLogCounts.remove( id );
            m_lastForwardedProgress.remove( id );
            g_lastEmittedTaskProgress.remove( id );
            m_estimateMbCache.remove( id ); // keep the per-task estimate cache bounded
            m_admissionDimsCache.remove( id );
            m_completionCallbacks.remove( id ); // defense (#702): stale registrations
            m_taskFingerprints.remove( id );
            m_taskFingerprintParams.remove( id );
            m_taskChainedEdges.remove( id );
            m_taskRegisteredInputStats.remove( id );
        }
        for ( auto it = m_taskByJobId.begin(); it != m_taskByJobId.end(); )
        {
            if ( !m_tasks.contains( it.value() ) )
                it = m_taskByJobId.erase( it );
            else
                ++it;
        }
    }
    // Prune exactly the engine records of the cleared tasks (ADR 0052);
    // untracked engine jobs (direct submissions) are left untouched.
    if ( !clearedJobIds.empty() )
        sicnu::jobs::JobEngine::instance().removeCompleted( clearedJobIds );
}

long TaskCenter::submitPipeline( const sicnu::workflow::WorkflowDefinition &def, bool autoLoad )
{
    if ( m_isShuttingDown.load() )
        return -1; // no new work after shutdown (#684)

    std::vector<std::string> ordered;
    std::string sortError;
    if ( !sicnu::workflow::topologicalSortSteps( def, ordered, sortError ) )
        return -1;

    // Phase C (intermediate materialization elimination): when enabled, plan
    // a fused elementwise chain so its member steps never dispatch to the
    // engine individually — the head executes them as one streaming tile
    // pipeline. A member is completed only when its own output was produced.
    // Identity is preserved (per-step tasks + fingerprints; see fused_chain.h).
    const bool fusedChainsEnabled = [] {
        const char *env = std::getenv( "SICNU_FUSED_CHAIN" );
        return env && ( env[0] == '1' || env[0] == 't' || env[0] == 'T' );
    }();
    sicnu::processing::FusedChainPlan fusedPlan;
    if ( fusedChainsEnabled )
        fusedPlan = sicnu::processing::planFusedChain( def );

    // #1454-5: guarded snapshot (see enqueueTask).
    QPointer<sicnu::data::DataManager> catalogForWarm;
    TaskEstimateResolver estimateResolverCopy;
    // 8.0 WP-F (review P1 fix): warm the remote-identity session cache for
    // every step's params BEFORE the mutex section (network I/O must never
    // run under the scheduler lock).
    {
        QMutexLocker catalogLocker( &m_mutex );
        catalogForWarm = m_catalog;
        estimateResolverCopy = m_resourceBudget.estimateResolver();
    }
    if ( sicnu::data::DataManager *catalogForWarmLive = catalogForWarm.data() )
    {
        for ( const auto &step : def.steps )
            sicnu::temporal::warmExecutionIdentityCache(
                catalogForWarmLive, sicnu::processing::jsonParamsToVariantMap( step.params ) );
    }

    // #1097 / #930 + 12.0: warm admission dims, resource profiles and RAM
    // estimates outside m_mutex (per unique operator id).
    QMap<QString, AdmissionDims> warmedDimsByAlgo;
    QMap<QString, unsigned int> warmedEstimateByAlgo;
    QMap<QString, ProviderResourceProfile> warmedProfileByAlgo;
    QMap<QString, QStringList> warmedDeclaredOutputsByAlgo;
    auto warmDimsFor = [&warmedDimsByAlgo]( const QString &algoId ) -> AdmissionDims {
        if ( warmedDimsByAlgo.contains( algoId ) )
            return warmedDimsByAlgo.value( algoId );
        const AdmissionDims dims = descriptorDimsForAlgorithm( algoId );
        warmedDimsByAlgo.insert( algoId, dims );
        return dims;
    };
    for ( const auto &step : def.steps )
    {
        if ( step.kind == sicnu::workflow::StepKind::Operator && !step.operatorId.empty() )
        {
            const QString algoId = QString::fromStdString( step.operatorId );
            (void) warmDimsFor( algoId );
            if ( !warmedProfileByAlgo.contains( algoId ) )
                warmedProfileByAlgo.insert( algoId, resolveResourceProfile( algoId ) );
            if ( !warmedEstimateByAlgo.contains( algoId ) )
                warmedEstimateByAlgo.insert(
                    algoId, estimateMbForAlgorithm( estimateResolverCopy, algoId ) );
            if ( !warmedDeclaredOutputsByAlgo.contains( algoId ) )
                warmedDeclaredOutputsByAlgo.insert( algoId,
                                                    declaredFileOutputsForAlgorithm( algoId ) );
        }
    }

    long pipelineId = -1;
    // Submission fingerprints prepared under the lock below; their
    // input-identity resolution (potentially a blocking network probe) is
    // committed AFTER the lock is released — see commitSubmissionFingerprint.
    std::vector<PendingSubmissionFingerprint> pendingFingerprints;
    {
        QMutexLocker locker( &m_mutex );
        // Re-check under the lock: shutdown() may have begun after the
        // entry check, and inserting a pipeline now would leave every step
        // permanently Queued with no callbacks (shutdown only cancels
        // already-registered tasks).
        if ( m_isShuttingDown.load() )
            return -1;
        // 12.0 D3: refuse the pipeline ATOMICALLY (before creating any step)
        // when its dispatchable steps would exceed the pending bound — a
        // half-created pipeline would strand DAG children on parents that
        // never ran.
        unsigned int dispatchableCount = 0;
        for ( const auto &s : def.steps )
        {
            if ( s.kind == sicnu::workflow::StepKind::Operator && !s.operatorId.empty() )
                ++dispatchableCount;
        }
        if ( m_maxPendingTasks > 0
             && m_liveTaskCount + dispatchableCount > m_maxPendingTasks )
        {
            sicnu::runtime::observability::ExecutionTelemetry::instance().increment(
                sicnu::runtime::observability::Counter::TasksRefused );
            traceTaskEvent( "admission", "queue_full", -1,
                            QString::fromStdString( def.id ),
                            QStringLiteral( "pipeline steps=%1 pending=%2 cap=%3" )
                                .arg( dispatchableCount )
                                .arg( m_liveTaskCount )
                                .arg( m_maxPendingTasks ) );
            return -1;
        }
        pipelineId = m_nextPipelineId++;
        PipelineExecutionInfo pipeInfo;
        pipeInfo.pipelineId = pipelineId;
        pipeInfo.definitionId = QString::fromStdString( def.id );
        pipeInfo.orderedStepIds = ordered;

        QMap<std::string, long> stepToTaskId;
        QMap<QString, QString> declaredOutputByStepId; // step id → declared output path (#726 chained identity)

        for ( const auto &stepId : ordered )
        {
            const sicnu::workflow::StepDef *step = nullptr;
            for ( const auto &s : def.steps )
            {
                if ( s.id == stepId )
                {
                    step = &s;
                    break;
                }
            }
            if ( !step || step->kind != sicnu::workflow::StepKind::Operator || step->operatorId.empty() )
                continue;

            QList<long> parentTaskIds;
            for ( const auto &conn : step->inputs )
            {
                if ( stepToTaskId.contains( conn.fromStepId ) )
                {
                    long pTaskId = stepToTaskId[conn.fromStepId];
                    if ( !parentTaskIds.contains( pTaskId ) )
                        parentTaskIds.append( pTaskId );
                }
            }

            QVariantMap params = sicnu::processing::jsonParamsToVariantMap( step->params );

            long taskId = m_nextTaskId++;
            AlgorithmTaskInfo info;
            info.taskId = taskId;
            // ADR 0213 follow-up: the submitting entry point's surface tag
            // (e.g. the CLI pipeline runner sets "cli") rides the definition
            // into every step's run record; empty keeps the D-08 machinery
            // fallback. Provenance only — never scheduling/priority/approval.
            info.source = QString::fromStdString( def.surface );
            info.algorithmId = QString::fromStdString( step->operatorId );
            info.algorithmName = step->title.empty() ? QString::fromStdString( step->operatorId )
                                                     : QString::fromStdString( step->title );
            info.status = TaskStatus::Queued;
            info.priority = TaskPriority::Normal;
            info.parentTaskIds = parentTaskIds;
            info.startTime = taskTimestampUtc();
            info.parameterMap = params;
            info.autoLoadLayer = autoLoad;
            info.autoDispatch = true;
            info.resourceProfile = warmedProfileByAlgo.value( info.algorithmId,
                                                              ProviderResourceProfile::InProcessThread );
            // The queue-wait stamp starts at PIPELINE submission, not at
            // dependency unblock: DAG-blocked wait accrues aging credit, so a
            // long-blocked step joins the heap already promoted. Deliberate —
            // "submitted earlier" is the fairness contract (review P3 note).
            info.enqueueSteadyStamp = std::chrono::steady_clock::now();
            info.effectivePriority = static_cast<int>( info.priority );
            info.latencyClass = sicnu::LatencyClass::Background; // pipeline machinery
            const unsigned int warmedMb = warmedEstimateByAlgo.value( info.algorithmId, 0u );
            if ( warmedMb > 0 )
            {
                info.resolvedEstimateMb = warmedMb;
                info.estimateResolved = true;
            }
            info.stepId = QString::fromStdString( stepId );
            info.pipelineId = pipelineId;

            // Fused-chain wiring (Phase C): the head dispatches the fused
            // executor. Every other step in the plan is a member and is never
            // scheduled. A member is Completed only when its output exists.
            const bool inFusedPlan = fusedPlan.stepIds.size() >= 2
                && std::find( fusedPlan.stepIds.begin(), fusedPlan.stepIds.end(), stepId )
                       != fusedPlan.stepIds.end();
            if ( inFusedPlan )
            {
                if ( stepId == fusedPlan.headStepId )
                {
                    info.jobExecutor = [plan = fusedPlan]( const sicnu::jobs::JobRequest &,
                                                          sicnu::operators::RSOperatorContext &ctx ) {
                        return sicnu::processing::executeFusedChain( plan, ctx );
                    };
                    // hasJobRequest flips the staged launch to executor mode;
                    // the staged request re-derives params/priority from the
                    // task, but the identity fields must be present here.
                    info.jobRequest.algorithmId = info.algorithmId.toStdString();
                    info.jobRequest.title = info.algorithmName.toStdString();
                    info.hasJobRequest = true;
                }
                else
                {
                    info.autoDispatch = false;
                    info.fusedMember = true;
                }
            }

            info.declaredFileOutputNames = warmedDeclaredOutputsByAlgo.value( info.algorithmId );
            refreshDeclaredOutputPath( info );

            appendTaskLogLocked( info.logBuffer, QString( QStringLiteral( "[%1] Pipeline step %2 queued." ) )
                                     .arg( info.startTime.toString( QStringLiteral( "yyyy-MM-dd hh:mm:ss" ) ),
                                           QString::fromStdString( stepId ) ) );

            m_tasks[taskId] = info;
            ++m_liveTaskCount;
            sicnu::runtime::observability::ExecutionTelemetry::instance().increment(
                sicnu::runtime::observability::Counter::TasksSubmitted );
            // Under m_mutex: read the PRE-WARMED map only — warmDimsFor's
            // miss branch touches the algorithm registry (lazy QGIS provider
            // construction) and must never run under the scheduler lock
            // (residual #1097). Every operator step was warmed above.
            m_admissionDimsCache[taskId] = warmedDimsByAlgo.value( info.algorithmId );
            // 8.0 WP-A: derived admission state for the pipeline step
            // (children index + ready-heap / manual-queue registration; fused
            // members are autoDispatch=false and land on the manual list,
            // preserving the legacy per-pass placeholder pass for them).
            registerParentLinksLocked( m_tasks[taskId] );
            if ( m_tasks[taskId].autoDispatch )
                pushReadyCandidateLocked( taskId );
            else if ( parentsSatisfiedLocked( m_tasks[taskId] ) )
                m_manualQueued.append( taskId );
            stepToTaskId[stepId] = taskId;
            pipeInfo.stepToTaskId[stepId] = taskId;
            pipeInfo.taskToStepId[taskId] = stepId;
            pipeInfo.stepStatuses[stepId] = TaskStatus::Queued;

            queueTaskAddedLocked( taskId );

            // Submission-time execution fingerprint (#726): computed in
            // topological order on the submitting thread, so each step's
            // chained inputs can key on its producers' already-computed
            // fingerprints — a cold pipeline records a usable cache identity
            // for EVERY deterministic step during its first run, and
            // worker-thread admission never needs the catalog.
            {
                QMap<std::string, long> declaredTaskByStepId;
                for ( auto dIt = declaredOutputByStepId.constBegin();
                      dIt != declaredOutputByStepId.constEnd(); ++dIt )
                    declaredTaskByStepId.insert( dIt.key().toStdString(),
                                                 stepToTaskId.value( dIt.key().toStdString(), -1 ) );
                UpstreamResolver resolver =
                    [this, declaredTaskByStepId, declaredOutputByStepId](
                        const sicnu::workflow::PlaceholderRef &ref,
                        const QString & ) -> UpstreamResolution {
                    if ( ref.stepId.empty() )
                        return {};
                    const QString stepKey = QString::fromStdString( ref.stepId );
                    const auto outIt = declaredOutputByStepId.constFind( stepKey );
                    if ( outIt == declaredOutputByStepId.constEnd() )
                        return {};
                    UpstreamResolution upstream;
                    upstream.producerTaskId = declaredTaskByStepId.value( stepKey.toStdString(), -1 );
                    upstream.declaredOutputPath = outIt.value();
                    return upstream;
                };
                // The fused head's cache identity must cover every stage it
                // executes (tail params included), not just its own map.
                QJsonObject extraHashedParams;
                if ( fusedPlan.stepIds.size() >= 2 && stepId == fusedPlan.headStepId )
                {
                    Json::StreamWriterBuilder writer;
                    QJsonArray stageParams;
                    for ( const Json::Value &stageParam : fusedPlan.stageParams )
                        stageParams.append( QString::fromStdString(
                            Json::writeString( writer, stageParam ) ) );
                    QJsonArray stageIds;
                    for ( const std::string &memberStepId : fusedPlan.stepIds )
                        stageIds.append( QString::fromStdString( memberStepId ) );
                    extraHashedParams.insert( QStringLiteral( "__fused_stage_params" ),
                                              stageParams );
                    extraHashedParams.insert( QStringLiteral( "__fused_step_ids" ), stageIds );
                }
                if ( auto pending = prepareSubmissionFingerprintLocked( taskId, resolver,
                                                                        extraHashedParams ) )
                    pendingFingerprints.push_back( std::move( *pending ) );
            }

            declaredOutputByStepId.insert( QString::fromStdString( stepId ),
                                           findOutputPathInParams( params ) );
        }

        if ( pipeInfo.stepToTaskId.isEmpty() )
        {
            pipeInfo.isCompleted = true;
            if ( def.steps.empty() )
            {
                pipeInfo.isFailed = false;
            }
            else
            {
                pipeInfo.isFailed = true;
                pipeInfo.errorMessage = QStringLiteral( "Pipeline contains no dispatchable operator steps" );
            }
            m_pipelines[pipelineId] = pipeInfo;
            m_waitCondition.wakeAll();
            return pipelineId;
        }

        // Phase C: bind the fused head only after the pipeline has dispatchable
        // steps — binding before the empty-step failure return leaked entries
        // in m_fusedChains for failed fused heads.
        if ( fusedPlan.stepIds.size() >= 2 )
        {
            FusedChainBinding binding;
            for ( const auto &memberStepId : fusedPlan.stepIds )
            {
                if ( memberStepId == fusedPlan.headStepId )
                    continue;
                const long memberTaskId = stepToTaskId.value( memberStepId, -1 );
                if ( memberTaskId > 0 )
                    binding.memberTaskIds.append( memberTaskId );
            }
            if ( !binding.memberTaskIds.isEmpty() )
            {
                const long headTaskId = stepToTaskId.value( fusedPlan.headStepId, -1 );
                if ( headTaskId > 0 )
                    m_fusedChains[headTaskId] = binding;
            }
        }

        m_pipelines[pipelineId] = pipeInfo;
        if ( pendingFingerprints.empty() )
        {
            // Fast path (no fingerprint — the default configuration): the
            // admission pass stays inside this same critical section and the
            // ordering is unchanged.
            processNextQueuedTasks();
        }
    }
    if ( !pendingFingerprints.empty() )
    {
        // Review P1 (hard): input-identity resolution can invoke the
        // installed execution-identity resolver — a BLOCKING network probe —
        // which must never run under m_mutex (it would stall every
        // admission, progress and cancel for the whole scheduler). Commit
        // with no lock held, in submission (topological) order so each
        // step's chained producer fingerprint is already recorded when its
        // consumer commits; commit re-acquires the mutex only for the
        // in-memory record, which still precedes the first admission pass
        // exactly as before.
        for ( auto &pending : pendingFingerprints )
            commitSubmissionFingerprint( std::move( pending ) );
        QMutexLocker locker( &m_mutex );
        processNextQueuedTasks();
    }
    flushPendingLaunches();
    flushPendingSignals();
    return pipelineId;
}

long TaskCenter::submitPipelineJson( const std::string &jsonPipeline, bool autoLoad )
{
    Json::Value root;
    if ( !sicnu::jsonio::parseBounded( jsonPipeline, root, nullptr, 128, 16 * 1024 * 1024 ) )
        return -1;

    sicnu::workflow::WorkflowDefinition def;
    std::string parseErr;
    if ( !sicnu::workflow::workflowDefinitionFromJson( root, def, parseErr ) )
        return -1;

    return submitPipeline( def, autoLoad );
}

PipelineExecutionInfo TaskCenter::getPipelineInfo( long pipelineId ) const
{
    QMutexLocker locker( &m_mutex );
    return m_pipelines.value( pipelineId );
}

long TaskCenter::pipelineStepTaskId( long pipelineId, const std::string &stepId ) const
{
    QMutexLocker locker( &m_mutex );
    const auto pipeline = m_pipelines.constFind( pipelineId );
    return pipeline == m_pipelines.constEnd() ? -1 : pipeline->stepToTaskId.value( stepId, -1 );
}

AlgorithmTaskInfo TaskCenter::waitForTask( long taskId,
                                            std::chrono::milliseconds timeout,
                                            std::chrono::milliseconds pollInterval ) const
{
    // 9.0 M0 (#862): a worker thread must never park on the task center's
    // wait condition — it occupies a pool slot while waiting, which (with
    // globalMax saturated by such parents) deadlocked child admission. The
    // contract mirrors JobEngine::waitForJob (#798): worker threads get an
    // immediate truthful snapshot and must use completion callbacks
    // (addTaskCompletionCallback) instead. Returning the CURRENT snapshot
    // (never a fabricated empty/terminal record) keeps timeout and
    // not-found semantics distinguishable for a caller that ignores the
    // guidance.
    if ( sicnu::jobs::JobEngine::isWorkerThread() )
    {
        traceTaskEvent( "wait", "refused_worker_thread", taskId, QString() );
        QMutexLocker locker( &m_mutex );
        const auto it = m_tasks.constFind( taskId );
        return it != m_tasks.constEnd() ? *it : AlgorithmTaskInfo{};
    }

    using clock = std::chrono::steady_clock;
    const auto deadline = clock::now() + timeout;

    QMutexLocker locker( &m_mutex );
    for ( ;; )
    {
        if ( m_isShuttingDown.load() )
        {
            auto it = m_tasks.find( taskId );
            return it != m_tasks.end() ? *it : AlgorithmTaskInfo{};
        }

        auto it = m_tasks.find( taskId );
        if ( it == m_tasks.end() || isTerminalStatus( it->status ) )
        {
            return it != m_tasks.end() ? *it : AlgorithmTaskInfo{};
        }

        const auto now = clock::now();
        if ( now >= deadline )
        {
            return *it;
        }

        const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>( deadline - now );
        const auto waitTime = std::min( remaining, pollInterval );

        waitSliceServicingHostEvents( m_mutex, m_waitCondition, waitTime );
    }
}

PipelineExecutionInfo TaskCenter::waitForPipeline( long pipelineId,
                                                    std::chrono::milliseconds timeout,
                                                    std::chrono::milliseconds pollInterval ) const
{
    // 9.0 M0 (#862): same worker-thread contract as waitForTask above.
    if ( sicnu::jobs::JobEngine::isWorkerThread() )
    {
        traceTaskEvent( "wait", "refused_worker_thread", pipelineId, QString() );
        QMutexLocker locker( &m_mutex );
        const auto it = m_pipelines.constFind( pipelineId );
        return it != m_pipelines.constEnd() ? *it : PipelineExecutionInfo{};
    }

    using clock = std::chrono::steady_clock;
    const auto deadline = clock::now() + timeout;

    QMutexLocker locker( &m_mutex );
    for ( ;; )
    {
        if ( m_isShuttingDown.load() )
        {
            auto it = m_pipelines.find( pipelineId );
            return it != m_pipelines.end() ? *it : PipelineExecutionInfo{};
        }

        auto it = m_pipelines.find( pipelineId );
        if ( it == m_pipelines.end() || it->isCompleted || it->isFailed )
        {
            return it != m_pipelines.end() ? *it : PipelineExecutionInfo{};
        }

        const auto now = clock::now();
        if ( now >= deadline )
        {
            return *it;
        }

        const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>( deadline - now );
        const auto waitTime = std::min( remaining, pollInterval );

        waitSliceServicingHostEvents( m_mutex, m_waitCondition, waitTime );
    }
}


void TaskCenter::setCatalog( sicnu::data::DataManager *catalog )
{
    QMutexLocker locker( &m_mutex );
    if ( m_catalog.data() == catalog )
        return;
    // Sever the OUTGOING catalog's guard by its stored handle (#1454-5 /
    // R9 review P1): deriving it from m_catalog missed the shutdown()-then-
    // setCatalog(B) case, where a stale ~A cleared B's seam.
    disconnectCatalogGuardLocked();
    m_catalog = catalog;
    // #1454-5: a host that destroys its DataManager without calling
    // shutdown()/setCatalog(nullptr) first must not leave a dangling seam.
    // DirectConnection so the clear runs ON the destroying thread during
    // ~QObject — every later m_mutex-guarded read sees null, and the
    // lock-free warm/fingerprint snapshots (QPointer locals) null out on
    // their own once destruction completes.
    if ( m_catalog )
    {
        m_catalogGuard = connect( m_catalog.data(), &QObject::destroyed, this, [guard = QPointer<TaskCenter>( this )] {
            TaskCenter *center = guard.data();
            if ( !center )
                return;
            QMutexLocker clearLocker( &center->m_mutex );
            center->m_catalog.clear();
        }, Qt::DirectConnection );
    }
}

std::optional<TaskCenter::PendingSubmissionFingerprint>
TaskCenter::prepareSubmissionFingerprintLocked( long taskId,
                                                const UpstreamResolver &resolver,
                                                const QJsonObject &extraHashedParams )
{
    // Disabled cache ⇒ no fingerprint at all (also skips the operator
    // lookup/hash work for every submission in default configurations).
    if ( !sicnu::data::ExecutionResultCache::instance().isEnabled() )
        return std::nullopt;
    if ( !m_catalog )
        return std::nullopt;
    // The catalog is single-thread-affine by contract (its mutators enforce
    // it); identity resolution from a foreign thread would race concurrent
    // mutations — conservatively refuse to fingerprint there. Computing at
    // SUBMISSION time (this call) keeps the affinity check on the submitting
    // thread, so downstream steps admitted later on JobEngine worker threads
    // reuse the recorded fingerprint without any catalog access (#726).
    if ( QThread::currentThread() != m_catalog->thread() )
        return std::nullopt;

    const auto it = m_tasks.constFind( taskId );
    if ( it == m_tasks.constEnd() )
        return std::nullopt;
    const AlgorithmTaskInfo &info = it.value();

    // Operator construction, the determinism gate and schema hashing run in
    // commitSubmissionFingerprint with NO scheduler mutex held (#930). This
    // snapshot is only the in-memory parameter/chaining picture.

    // Statically resolve placeholder references against the DECLARED upstream
    // outputs (#726): the resolved map is what the fingerprint hashes, and the
    // dispatch-time verification compares it against the actually-substituted
    // parameters. Output-vocabulary keys are excluded from the hashed params
    // by KEY — never by string-value equality, which collided
    // {input:x,output:x} with {input:y,output:y} and made the fingerprint
    // non-injective. A destination value under any OTHER key stays hashed.
    PendingSubmissionFingerprint pending;
    pending.taskId = taskId;
    pending.catalog = m_catalog;
    pending.algorithmId = info.algorithmId;
    pending.parameterMap = info.parameterMap;
    QString currentParamKey;
    auto resolveRef = [this, taskId, &resolver, &pending, &currentParamKey](
                          const sicnu::workflow::PlaceholderRef &ref ) -> std::string {
        if ( resolver )
        {
            const UpstreamResolution upstream = resolver( ref, currentParamKey );
            if ( upstream.producerTaskId > 0 && !upstream.declaredOutputPath.isEmpty() )
            {
                if ( !currentParamKey.isEmpty() )
                    pending.chainedProducers.append(
                        { currentParamKey, upstream.producerTaskId,
                          upstream.declaredOutputPath } );
                return upstream.declaredOutputPath.toStdString();
            }
        }
        return ref.rawRef; // unresolved: dispatch verification fails closed
    };
    for ( auto pIt = info.parameterMap.begin(); pIt != info.parameterMap.end(); ++pIt )
    {
        currentParamKey = pIt.key();
        const QVariant substituted = substituteVariantRecursive( pIt.value(), resolveRef );
        pending.resolvedAll.insert( pIt.key(), substituted );
        if ( !sicnu::data::isOutputVocabularyKey( pIt.key() ) )
            pending.hashedParams.insert( pIt.key(), QJsonValue::fromVariant( substituted ) );
    }
    // Revision-aware input identity (#726): chained producer edges are
    // excluded by PARAMETER KEY (their identity is the producer fingerprint
    // appended by the commit phase, not the file's registration revision);
    // a literal key that merely carries the same path stays scanned and
    // revision-stamped.
    {
        QSet<QString> seenKeys;
        for ( const auto &producer : pending.chainedProducers )
            if ( !seenKeys.contains( producer.paramKey ) )
            {
                seenKeys.insert( producer.paramKey );
                pending.chainedKeys.append( producer.paramKey );
            }
    }
    // A fused-chain head executes the WHOLE chain, but its own parameter map
    // only carries the head stage. Fold the tail stages' identity into the
    // cache key, or a changed tail threshold would serve the old artifact
    // (F-S-processing-framework-04b-07).
    for ( auto eIt = extraHashedParams.constBegin(); eIt != extraHashedParams.constEnd(); ++eIt )
        pending.hashedParams.insert( eIt.key(), eIt.value() );
    return pending;
}

void TaskCenter::commitSubmissionFingerprint( PendingSubmissionFingerprint pending )
{
    // Cache disabled since prepare ⇒ nothing to record (and no reason to
    // resolve any input identity).
    if ( !sicnu::data::ExecutionResultCache::instance().isEnabled() )
        return;

    // Operator construct + schema hash OUTSIDE m_mutex (#930): RSOperator
    // factories may do non-trivial work, and hashing the schema document
    // must not stall admission/progress/cancel. Unknown or non-deterministic
    // operators drop here (conservative uncacheable) without re-taking the
    // scheduler lock.
    {
        const auto op = sicnu::operators::RSOperatorRegistry::instance().create(
            pending.algorithmId.toStdString() );
        if ( !op )
            return;
        // Determinism gate — two equivalent opt-in surfaces:
        //   1. metadata()["deterministic"] == true (explicit, e.g. temporal ops);
        //   2. determinismGrade() == "bit-exact" (ADR 0124 / #659 — repeated
        //      identical runs produce byte-identical outputs, so a cached
        //      artifact is exactly what a re-run would write).
        // "tolerance"-grade operators stay uncached: their outputs may
        // legitimately vary within tolerance, and a served artifact must be
        // trustworthy.
        const Json::Value meta = op->metadata();
        const bool deterministicOptIn =
            ( meta.isMember( "deterministic" ) && meta["deterministic"].asBool() )
            || op->determinismGrade() == "bit-exact";
        if ( !deterministicOptIn )
            return;
        // Implementation/version identity (#726): the operator's schema
        // document PLUS the explicit execution-cache contract version and
        // the platform version. 8.0: the canonical recipe lives in
        // makeImplementationIdentity so the resume-side operator stamp
        // (WorkflowRunCoordinator) hashes the SAME identity surface.
        Json::StreamWriterBuilder schemaWriter;
        schemaWriter["indentation"] = "";
        const std::string schemaText = Json::writeString( schemaWriter, op->schema() );
        pending.implementationHash = sicnu::data::makeImplementationIdentity( schemaText ).toHex();
    }

    // Review P1 (hard): the input-identity collector is the only stage that
    // can consult the installed execution-identity resolver — a BLOCKING
    // network probe for unregistered remote inputs (5s budget per input on
    // the shipped bridge). It runs HERE with NO scheduler mutex held, so
    // admission, progress and cancel stay live for the whole scheduler;
    // catalog access stays on the submitting thread, which prepare's
    // affinity gate pinned to the catalog thread. Chained producer
    // fingerprint appends (below) must wait for the record phase: at this
    // point an in-pipeline producer's fingerprint may itself still be
    // pending, so they are resolved under the re-acquired mutex in
    // submission (topological) order.
    QVector<sicnu::data::TaggedDerivationInput> inputs;
    QString reason;
    // Registered-input stat binding (issue #749): captured at submission so
    // the store path can vouch for the exact input bytes this step read.
    QMap<QString, qint64> registeredInputSizes;
    QMap<QString, qint64> registeredInputMsecs;
    if ( !sicnu::temporal::fingerprintInputsForOperatorParams(
             pending.catalog, pending.resolvedAll, &inputs, &reason, pending.chainedKeys,
             &registeredInputSizes, &registeredInputMsecs ) )
    {
        return;
    }

    // Record phase: the only section that re-acquires m_mutex, and it is
    // pure in-memory bookkeeping (no catalog access, no resolver consult).
    QMutexLocker locker( &m_mutex );
    // Staleness gate for the prepare→commit window (tiny race accepted by
    // design): the task may have been removed, reached a terminal state, or
    // another thread's admission pass may already have staged it
    // (placeholder-substituting its parameters). Either way the snapshot no
    // longer describes this execution ⇒ no fingerprint (conservative miss;
    // dispatch verification would fail closed identically).
    const auto taskIt = m_tasks.constFind( pending.taskId );
    if ( taskIt == m_tasks.constEnd() || taskIt->parameterMap != pending.parameterMap
         || isTerminalStatus( taskIt->status ) )
        return;

    // Chained in-pipeline producer identity: an input produced by an upstream
    // step of the same submission is keyed on the producer's own execution
    // fingerprint, not on the file's catalog revision (the file is registered
    // only after the producing run finishes; keying on it would both miss the
    // first cold run and chase spurious revision bumps). The determinism gate
    // makes "same producer fingerprint" ⇒ "same output bytes", so the chained
    // identity is as strong as a revision stamp. An upstream step without a
    // valid fingerprint fails this step closed.
    for ( const auto &producer : pending.chainedProducers )
    {
        const auto producerFp = m_taskFingerprints.constFind( producer.producerTaskId );
        if ( producerFp == m_taskFingerprints.constEnd() || !producerFp->isValid() )
            return;
        sicnu::data::TaggedDerivationInput input;
        input.revision = sicnu::data::AssetRevision::initial();
        input.toPort = producer.paramKey;
        input.valueDomain = QStringLiteral( "pipeline_output" );
        input.producerFingerprint = producerFp->toHex();
        inputs.append( input );
    }

    const sicnu::data::ExecutionFingerprint fp =
        sicnu::data::makeExecutionFingerprintV2( pending.algorithmId, pending.implementationHash,
                                                 pending.hashedParams, inputs );

    if ( fp.isValid() )
    {
        m_taskFingerprints[pending.taskId] = fp;
        m_taskFingerprintParams[pending.taskId] = pending.resolvedAll;
        m_taskRegisteredInputStats[pending.taskId] =
            qMakePair( registeredInputSizes, registeredInputMsecs );
        QVector<ChainedEdge> edges;
        for ( const auto &producer : pending.chainedProducers )
        {
            const auto producerFp = m_taskFingerprints.constFind( producer.producerTaskId );
            if ( producerFp == m_taskFingerprints.constEnd() || !producerFp->isValid() )
                continue;
            ChainedEdge edge;
            edge.paramKey = producer.paramKey;
            edge.producerPath = producer.declaredOutputPath;
            edge.producerTaskId = producer.producerTaskId;
            edge.producerFingerprintHex = producerFp->toHex();
            edges.append( edge );
        }
        m_taskChainedEdges[pending.taskId] = edges;
    }
    else
    {
        m_taskFingerprints.remove( pending.taskId );
        m_taskFingerprintParams.remove( pending.taskId );
        m_taskChainedEdges.remove( pending.taskId );
        m_taskRegisteredInputStats.remove( pending.taskId );
    }
}

void TaskCenter::verifyDispatchFingerprintLocked( long taskId )
{
    const auto fpIt = m_taskFingerprints.constFind( taskId );
    if ( fpIt == m_taskFingerprints.constEnd() )
    {
        m_taskFingerprintParams.remove( taskId );
        m_taskChainedEdges.remove( taskId );
        m_taskRegisteredInputStats.remove( taskId );
        return;
    }
    const auto snapIt = m_taskFingerprintParams.constFind( taskId );
    if ( snapIt == m_taskFingerprintParams.constEnd()
         || snapIt.value() != m_tasks[taskId].parameterMap )
    {
        // The parameters that will actually execute diverge from the snapshot
        // the fingerprint was computed over (placeholder resolved differently,
        // mutated params): the fingerprint no longer describes this execution.
        // Drop it — a real execution is the safe outcome.
        m_taskFingerprints.remove( taskId );
        m_taskFingerprintParams.remove( taskId );
        m_taskChainedEdges.remove( taskId );
        m_taskRegisteredInputStats.remove( taskId );
        return;
    }
    // Re-verify each chained producer edge: the producer's stamped payload
    // fingerprint must equal the hex this consumer's identity was keyed on
    // (#726 review). Absent stamps are tolerated only for producers without
    // an execution identity — but such producers never yield a valid consumer
    // fingerprint at submission time, so a missing stamp here means the edge
    // is unverifiable ⇒ drop.
    const auto edgesIt = m_taskChainedEdges.constFind( taskId );
    if ( edgesIt != m_taskChainedEdges.constEnd() )
    {
        for ( const ChainedEdge &edge : edgesIt.value() )
        {
            const auto producerIt = m_tasks.constFind( edge.producerTaskId );
            if ( producerIt == m_tasks.constEnd()
                 || !producerIt->resultPayload.isObject()
                 || !producerIt->resultPayload.isMember( "executionFingerprint" )
                 || !producerIt->resultPayload["executionFingerprint"].isString()
                 || producerIt->resultPayload["executionFingerprint"].asString()
                        != edge.producerFingerprintHex.toStdString() )
            {
                // The producer's payload no longer vouches for the execution
                // identity this consumer was keyed on.
                m_taskFingerprints.remove( taskId );
                m_taskFingerprintParams.remove( taskId );
                m_taskChainedEdges.remove( taskId );
                m_taskRegisteredInputStats.remove( taskId );
                return;
            }
        }
    }
    // Keep the snapshot and edges until the terminal transition consumes them.
}

namespace
{
QByteArray compactJsonBytes( const Json::Value &value )
{
    Json::StreamWriterBuilder builder;
    builder["indentation"] = "";
    return QByteArray::fromStdString( Json::writeString( builder, value ) );
}

Json::Value jsonValueFromQJson( const QJsonValue &value )
{
    switch ( value.type() )
    {
      case QJsonValue::Null:
        return Json::Value();
      case QJsonValue::Bool:
        return Json::Value( value.toBool() );
      case QJsonValue::Double:
      {
        const double d = value.toDouble();
        if ( d == static_cast<qint64>( d ) && std::fabs( d ) < 9.0e18 )
            return Json::Value( static_cast<Json::Int64>( d ) );
        return Json::Value( d );
      }
      case QJsonValue::String:
        return Json::Value( value.toString().toStdString() );
      case QJsonValue::Array:
      {
        Json::Value out( Json::arrayValue );
        const QJsonArray array = value.toArray();
        for ( const auto &entry : array )
            out.append( jsonValueFromQJson( entry ) );
        return out;
      }
      case QJsonValue::Object:
      {
        Json::Value out( Json::objectValue );
        const QJsonObject object = value.toObject();
        for ( auto it = object.begin(); it != object.end(); ++it )
            out[it.key().toStdString()] = jsonValueFromQJson( it.value() );
        return out;
      }
      case QJsonValue::Undefined:
        break;
    }
    return Json::Value();
}

/// Recursively collects the files an execution PRODUCED, from the result
/// payload (#726). Two guards keep echoed inputs out of the produced set
/// (an input claimed as an artifact would hijack the producing run's cache
/// claim): the string must ride under an output-vocabulary key
/// ("output"/"outputs[*].output"/...), and it must be the declared output or
/// live beside it (the run's output workspace). Single-output steps whose
/// payload carries no such key are still covered — the declared output is
/// added by the caller when it exists.
void collectProducedPayloadPaths( const Json::Value &value, const QString &keyContext,
                                  const QString &declared, QStringList &out )
{
    if ( value.isObject() )
    {
        for ( const auto &name : value.getMemberNames() )
            collectProducedPayloadPaths( value[name], QString::fromStdString( name ),
                                         declared, out );
    }
    else if ( value.isArray() )
    {
        for ( const auto &entry : value )
            collectProducedPayloadPaths( entry, keyContext, declared, out );
    }
    else if ( value.isString() )
    {
        const QString candidate = QString::fromStdString( value.asString() ).trimmed();
        if ( candidate.isEmpty() || !QFile::exists( candidate )
             || out.contains( candidate )
             || !sicnu::data::isOutputVocabularyKey( keyContext ) )
            return;
        if ( candidate == declared
             || QFileInfo( candidate ).absolutePath() == QFileInfo( declared ).absolutePath() )
        {
            out.append( candidate );
        }
    }
}

/// Maps a producing run's artifact path onto the serving run's destination
/// space (#726): the declared output maps onto the new declared output; a
/// sibling artifact (grouped period raster) maps to the new destination's
/// directory with the producer's base name stem substituted — the same
/// convention operators use to derive sibling names (`<base>_<label>.tif`).
/// Unmappable paths are returned unchanged (byte-identical under the
/// determinism gate, so serving the original location stays correct).
QString mapProducedPath( const QString &cachedPath, const QString &cachedDeclared,
                         const QString &servingDeclared )
{
    if ( cachedPath.isEmpty() || cachedDeclared.isEmpty() || cachedPath == cachedDeclared )
    {
        return servingDeclared.isEmpty() ? cachedPath : servingDeclared;
    }
    const QFileInfo declaredFi( cachedDeclared );
    const QFileInfo servingFi( servingDeclared );
    const QString cachedDir = declaredFi.absolutePath();
    if ( !cachedPath.startsWith( cachedDir + QLatin1Char( '/' ) ) )
        return cachedPath;
    const QString relative = cachedPath.mid( cachedDir.size() + 1 );
    const QString cachedStem = declaredFi.completeBaseName();
    const QString servingStem = servingFi.completeBaseName();
    QString mapped = relative;
    if ( !cachedStem.isEmpty() && cachedStem != servingStem
         && relative.startsWith( cachedStem + QLatin1Char( '_' ) ) )
    {
        // Operator sibling convention: <declared-stem>_<label>.<ext>. Prefix
        // (not substring) matching — a file whose name merely CONTAINS the
        // stem is not a sibling artifact, and a sibling can never map onto
        // the declared destination itself (it keeps a suffix after the stem).
        mapped = servingStem + relative.mid( cachedStem.size() );
    }
    return servingFi.absolutePath() + QLatin1Char( '/' ) + mapped;
}

/// Recursively rewrites every payload string that references a producing
/// run's path onto the serving run's destination space, so a served payload
/// is exactly what a real run at this destination would have returned.
void rewriteJsonPaths( QJsonValue &value, const QMap<QString, QString> &pathMap )
{
    if ( value.isObject() )
    {
        QJsonObject object = value.toObject();
        for ( auto it = object.begin(); it != object.end(); ++it )
        {
            QJsonValue rewritten = it.value();
            rewriteJsonPaths( rewritten, pathMap );
            it.value() = rewritten;
        }
        value = object;
    }
    else if ( value.isArray() )
    {
        QJsonArray array = value.toArray();
        for ( int i = 0; i < array.size(); ++i )
        {
            QJsonValue rewritten = array.at( i );
            rewriteJsonPaths( rewritten, pathMap );
            array.replace( i, rewritten );
        }
        value = array;
    }
    else if ( value.isString() )
    {
        const auto mapped = pathMap.constFind( value.toString() );
        if ( mapped != pathMap.constEnd() )
            value = mapped.value();
    }
}

struct ServeTransfer
{
    QString src; // cached artifact
    QString dst; // this run's destination
    QString tmp; // same-directory staging name (atomic rename source)
};

/// Expected identity of a staged source file, so the serve can detect that
/// the cached artifact was rewritten between lookup and materialization
/// (lookup validation alone has a TOCTOU window against a concurrent
/// execution overwriting the same stable path).
struct SourceExpectation
{
    qint64 size = -1;
    qint64 msecs = 0;
};

/// Transactional materialization (cache contract C7): stage EVERY transfer as
/// a same-directory temp copy first (so a partial stage never touches a
/// destination), then atomically rename each into place. Any staging failure
/// aborts with all temps removed and destinations untouched; a rename
/// failure aborts the serve — the subsequent real execution rewrites every
/// destination, so no half-served state survives. Cross-filesystem safe (the
/// temp lives beside its destination).
bool materializeCachedArtifacts( const QList<ServeTransfer> &transfers,
                                 const QStringList &staleSidecars,
                                 const QString &isolationToken,
                                 const QMap<QString, SourceExpectation> &expected )
{
    QList<ServeTransfer> staged;
    auto cleanupStaged = [ &staged ]() {
        for ( const ServeTransfer &transfer : staged )
            QFile::remove( transfer.tmp );
    };
    // The staging name is isolated per serving execution (fingerprint prefix):
    // two serves targeting the same destination must not consume each other's
    // temp file mid-flight. Identical fingerprints stage identical bytes, but
    // a distinct fingerprint serving the same destination is a legitimate
    // (last-writer-wins) user sequence, and its temp must stay its own.
    // Isolation tokens identify the execution, not this materialization
    // attempt: two identical serves (or two destinations mapped onto the same
    // file) may race. Add a per-attempt unique component so no serve consumes
    // another serve's half-copied temporary.
    const QString attemptToken = QUuid::createUuid().toString( QUuid::WithoutBraces );
    const QString stagingSuffix = isolationToken.isEmpty()
        ? QStringLiteral( ".%1.cacheserve.tmp" ).arg( attemptToken )
        : QStringLiteral( ".%1.%2.cacheserve.tmp" ).arg( isolationToken, attemptToken );
    for ( const ServeTransfer &transfer : transfers )
    {
        ServeTransfer stagedTransfer = transfer;
        stagedTransfer.tmp = transfer.dst + stagingSuffix;
        QFile::remove( stagedTransfer.tmp );
        if ( !QFile::copy( transfer.src, stagedTransfer.tmp ) )
        {
            cleanupStaged();
            return false;
        }
        staged.append( stagedTransfer );
    }
    // Post-stage source revalidation (closes the lookup→copy TOCTOU): if any
    // cached source changed size or mtime while being copied, the staged copy
    // may not be what this fingerprint vouches for — abort the serve and fall
    // through to a real execution. Never rename questionable bytes.
    for ( const ServeTransfer &transfer : staged )
    {
        const auto expectation = expected.constFind( transfer.src );
        if ( expectation == expected.constEnd() )
            continue; // sidecars have no recorded expectation
        const QFileInfo info( transfer.src );
        if ( !info.isFile() || info.size() != expectation->size
             || info.lastModified().toMSecsSinceEpoch() != expectation->msecs )
        {
            cleanupStaged();
            return false;
        }
    }
    // Stale sidecars of the destinations that the cached execution does not
    // carry (e.g. an .aux.xml from an unrelated earlier run) must not survive
    // the replacement.
    for ( const QString &stale : staleSidecars )
        QFile::remove( stale );
    for ( const ServeTransfer &transfer : staged )
    {
        // Atomic replace on both platforms (X-EN-04-F14):
        // renameReplaceQuiet is rename(2)/MoveFileExW(REPLACE_EXISTING) —
        // the destination is never absent, and a failed publish leaves the
        // previous output untouched. The remove-then-rename fallback it
        // replaces could lose the old target entirely.
        if ( !sicnu::geo::atomic_fs::renameReplaceQuiet( transfer.tmp.toUtf8().toStdString(),
                                                         transfer.dst.toUtf8().toStdString() ) )
        {
            cleanupStaged();
            return false;
        }
    }
    return true;
}
} // namespace

std::optional<TaskCenter::ExecutionStoreRequest>
TaskCenter::takeExecutionStoreRequestLocked( long taskId )
{
    const auto fpIt = m_taskFingerprints.constFind( taskId );
    if ( fpIt == m_taskFingerprints.constEnd() || !fpIt->isValid() )
    {
        m_taskFingerprintParams.remove( taskId );
        m_taskChainedEdges.remove( taskId );
        m_taskRegisteredInputStats.remove( taskId );
        return std::nullopt;
    }
    ExecutionStoreRequest request;
    request.taskId = taskId;
    request.fingerprint = *fpIt;
    m_taskFingerprints.erase( fpIt );
    m_taskFingerprintParams.remove( taskId );
    request.edges = m_taskChainedEdges.value( taskId );
    m_taskChainedEdges.remove( taskId );
    // Registered-input stat bindings captured at submission (issue #749) —
    // read BEFORE the cleanup removes them.
    const QPair<QMap<QString, qint64>, QMap<QString, qint64>> registeredStats =
        m_taskRegisteredInputStats.value( taskId );
    m_taskRegisteredInputStats.remove( taskId );
    request.registeredInputSizes = registeredStats.first;
    request.registeredInputMsecs = registeredStats.second;

    const auto taskIt = m_tasks.constFind( taskId );
    if ( taskIt == m_tasks.constEnd() )
        return std::nullopt;
    request.declaredOutputPath = taskIt->outputLayerPath;
    if ( request.declaredOutputPath.isEmpty() )
        return std::nullopt;
    request.resultPayload = taskIt->resultPayload;
    return request;
}

void TaskCenter::storeExecutionResult( ExecutionStoreRequest request )
{
    if ( request.taskId < 0 || !request.fingerprint.isValid()
         || request.declaredOutputPath.isEmpty() )
        return;

    sicnu::data::ExecutionResultCache::CachedExecution execution;
    execution.declaredOutputPath = request.declaredOutputPath;

    QStringList produced;
    collectProducedPayloadPaths( request.resultPayload, QString(), request.declaredOutputPath,
                                 produced );
    if ( QFile::exists( request.declaredOutputPath )
         && !produced.contains( request.declaredOutputPath ) )
        produced.append( request.declaredOutputPath );
    execution.producedArtifacts = produced;

    // Stat every produced artifact so a lookup can refuse an entry whose
    // files were replaced by a different execution (destination reuse
    // poisoning, #726). Runs WITHOUT m_mutex (#930).
    for ( const QString &artifact : produced )
    {
        const QFileInfo info( artifact );
        if ( !info.isFile() )
            continue;
        execution.artifactSizes.insert( artifact, info.size() );
        execution.artifactMsecs.insert( artifact, info.lastModified().toMSecsSinceEpoch() );
    }
    if ( execution.artifactSizes.isEmpty() )
        return; // nothing materialized to vouch for — never store a claim
    // Bind the consumer's entry to the chained input bytes it actually read:
    // an intermediate rewritten out-of-band must invalidate this entry on the
    // next lookup, or the producer's self-heal would silently mask the
    // poisoning (#726 review).
    for ( const ChainedEdge &edge : request.edges )
    {
        const QFileInfo info( edge.producerPath );
        if ( !info.isFile() )
            continue;
        execution.inputSizes.insert( edge.producerPath, info.size() );
        execution.inputMsecs.insert( edge.producerPath,
                                     info.lastModified().toMSecsSinceEpoch() );
    }
    // Bind registered (non-chained) inputs to the bytes observed at
    // submission (issue #749) — the same moment the fingerprint identity was
    // computed, so stat + identity describe one provable state. An
    // out-of-band rewrite of a registered input now invalidates this entry
    // at lookup, exactly like a chained intermediate rewrite always did.
    for ( auto it = request.registeredInputSizes.constBegin();
          it != request.registeredInputSizes.constEnd(); ++it )
    {
        execution.inputSizes.insert( it.key(), it.value() );
    }
    for ( auto it = request.registeredInputMsecs.constBegin();
          it != request.registeredInputMsecs.constEnd(); ++it )
    {
        execution.inputMsecs.insert( it.key(), it.value() );
    }

    execution.resultPayload = QJsonDocument::fromJson( compactJsonBytes( request.resultPayload ) );

    // Stale-task gate: a concurrent clear/reset may have removed the task
    // or moved it off Completed since the snapshot was taken. Drop the
    // store rather than recording a result that no longer describes a
    // live Completed execution.
    {
        QMutexLocker locker( &m_mutex );
        const auto taskIt = m_tasks.constFind( request.taskId );
        if ( taskIt == m_tasks.constEnd() || taskIt->status != TaskStatus::Completed )
            return;
    }
    sicnu::data::ExecutionResultCache::instance().storeExecution( request.fingerprint, execution );
}

bool TaskCenter::serveFromExecutionCache( long taskId, const sicnu::data::ExecutionFingerprint &fp )
{
    const auto cached =
        sicnu::data::ExecutionResultCache::instance().lookupExecution( fp );
    if ( !cached )
        return false;

    QString outputPath;
    bool fusedHeadServe = false;
    {
        QMutexLocker locker( &m_mutex );
        const auto it = m_tasks.constFind( taskId );
        if ( it == m_tasks.constEnd() || isTerminalStatus( it->status ) )
            return false;
        outputPath = it->outputLayerPath;
        // A fused head's cached artifact is the chain tail. Publishing it
        // onto the head path H leaves the tail path T unwritten, so the tail
        // stays Queued and a later step parented on the tail never starts.
        const auto chainIt = m_fusedChains.constFind( taskId );
        if ( chainIt != m_fusedChains.constEnd() )
        {
            if ( chainIt->memberTaskIds.isEmpty() )
                return false;
            const auto tailIt = m_tasks.constFind( chainIt->memberTaskIds.back() );
            if ( tailIt == m_tasks.constEnd() )
                return false;
            QString tailPath = tailIt->outputLayerPath;
            if ( tailPath.isEmpty() )
                tailPath = findOutputPathInParams( tailIt->parameterMap );
            if ( tailPath.isEmpty() )
                return false;
            outputPath = tailPath;
            fusedHeadServe = true;
        }
    }
    if ( outputPath.isEmpty() )
        return false;

    // Map the producing run's artifacts onto this run's destination space
    // (cache contract C6): the declared output onto the declared output, a
    // grouped/period sibling onto its mapped sibling name. Artifacts at the
    // exact producing location (the common identical-resubmission case) need
    // no transfer.
    QMap<QString, QString> pathMap; // producing path → serving path
    QList<ServeTransfer> transfers;
    QStringList staleSidecars;
    // Phase E: when the entry was reconstructed from the persistent
    // content-addressed tier, bytes are copied from the pool object (digest
    // verified at lookup) while payload mapping keeps the original paths.
    const bool fromPool = !cached->sourceOverrides.isEmpty();
    for ( const QString &artifact : cached->producedArtifacts )
    {
        if ( artifact.isEmpty() )
            continue;
        const QString copySource = cached->sourceOverrides.value( artifact, artifact );
        const QString mapped = ( artifact == cached->declaredOutputPath )
                                   ? outputPath
                                   : mapProducedPath( artifact, cached->declaredOutputPath,
                                                      outputPath );
        pathMap.insert( artifact, mapped );
        // In-place serving is only safe when the bytes are the ones the
        // in-memory entry validated. A pool-reconstructed entry vouches for
        // the POOL object, never for whatever currently sits at the original
        // path — always transfer in that case.
        if ( !fromPool
             && QFileInfo( artifact ).absoluteFilePath() == QFileInfo( mapped ).absoluteFilePath()
             && QFile::exists( mapped ) )
            continue; // same file, still in place — nothing to materialize
        // Sidecar contract: sidecars present beside the cached artifact are
        // carried over; destination sidecars the cached execution does not
        // carry are stale (from an unrelated earlier run) and must not
        // survive the replacement. Pool objects carry no sidecars — a served
        // execution therefore clears stale destination sidecars.
        // #2124 (R33-T04 WP03): the sidecar name is derived from the STEM
        // (scene.shp → scene.dbf), exactly like artifact_gc and
        // output_committer; only PAM (.aux.xml) rides the FULL name
        // (scene.tif.aux.xml). The old artifact+suffix concatenation looked
        // for scene.shp.dbf — sidecars were never carried and stale ones
        // were never cleared.
        for ( const QString &suffix : sicnu::workflow::ArtifactGC::sidecarSuffixes() )
        {
            const QString srcSidecar =
                sicnu::workflow::ArtifactGC::sidecarPathForMain( artifact, suffix );
            const QString dstSidecar =
                sicnu::workflow::ArtifactGC::sidecarPathForMain( mapped, suffix );
            if ( !fromPool && QFile::exists( srcSidecar ) )
            {
                pathMap.insert( srcSidecar, dstSidecar );
                transfers.append( { srcSidecar, dstSidecar, QString() } );
            }
            else if ( QFile::exists( dstSidecar ) )
            {
                staleSidecars.append( dstSidecar );
            }
        }
        transfers.append( { copySource, mapped, QString() } );
    }
    // The declared output itself is never written by grouped executions; only
    // the produced artifact set is materialized and only produced paths land
    // in the payload, so a served run never creates a file the producing run
    // did not declare.
    QMap<QString, SourceExpectation> expected;
    const auto recordExpectation = [ &expected ]( const QString &path,
                                                  const QMap<QString, qint64> &sizes,
                                                  const QMap<QString, qint64> &msecs ) {
        const auto sizeIt = sizes.constFind( path );
        if ( sizeIt == sizes.constEnd() )
            return;
        SourceExpectation e;
        e.size = sizeIt.value();
        const auto msecsIt = msecs.constFind( path );
        e.msecs = msecsIt == msecs.constEnd() ? 0 : msecsIt.value();
        expected.insert( path, e );
    };
    for ( const ServeTransfer &transfer : transfers )
    {
        recordExpectation( transfer.src, cached->artifactSizes, cached->artifactMsecs );
    }
    if ( ( !transfers.isEmpty() || !staleSidecars.isEmpty() )
         && !materializeCachedArtifacts( transfers, staleSidecars, fp.toHex().left( 16 ),
                                         expected ) )
        return false; // fall through to a real execution (cache contract C7)

    // Execution Plane 7.0: post-serve destination verification. The in-memory
    // tier's bytes were stat-bound at store time; a transfer that landed
    // short (disk pressure, concurrent writer at the destination) must not
    // surface as a successful cache hit. Compare every transferred
    // destination against the entry's stat binding for its producing source;
    // any mismatch falls through to a real execution — a cache hit is only
    // served when the output it vouches for is verifiably at the destination.
    for ( auto srcIt = pathMap.constBegin(); srcIt != pathMap.constEnd(); ++srcIt )
    {
        const QString &produced = srcIt.key();
        const QString &served = srcIt.value();
        if ( QFileInfo( produced ).absoluteFilePath() == QFileInfo( served ).absoluteFilePath() )
            continue; // in-place: validated by lookupExecution
        const auto sizeIt = cached->artifactSizes.constFind( produced );
        if ( sizeIt == cached->artifactSizes.constEnd() )
            continue; // sidecar or unmapped sibling: no binding to check
        if ( !QFile::exists( served ) || QFileInfo( served ).size() != sizeIt.value() )
            return false; // fall through to a real execution (cache contract C7)
    }

    // Restore the producing run's full result payload with this run's paths,
    // so GUI auto-load, agents and workflow placeholder resolution see
    // exactly what a real execution at this destination returns.
    QJsonDocument restored = cached->resultPayload;
    if ( restored.isObject() )
    {
        QJsonValue payloadValue( restored.object() );
        rewriteJsonPaths( payloadValue, pathMap );
        QJsonObject payloadObject = payloadValue.toObject();
        payloadObject.insert( QStringLiteral( "cache" ), QStringLiteral( "hit" ) );
        payloadObject.insert( QStringLiteral( "cachedFrom" ),
                              cached->declaredOutputPath );
        payloadObject.insert( QStringLiteral( "executionFingerprint" ), fp.toHex() );
        restored = QJsonDocument( payloadObject );
    }

    Json::Value payload = jsonValueFromQJson( QJsonValue( restored.object() ) );
    if ( fusedHeadServe )
    {
        if ( !payload.isObject() )
            payload = Json::Value( Json::objectValue );
        // Chain result is the tail path, not the head's declared path.
        payload["output"] = outputPath.toStdString();
        if ( !payload.isMember( "fused" ) )
            payload["fused"] = true;
    }
    QVariantMap results{ { QStringLiteral( "output" ), outputPath } };
    markTaskCompleted( taskId, results, payload );
    return true;
}

} // namespace sicnu
