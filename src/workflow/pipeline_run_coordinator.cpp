// src/workflow/pipeline_run_coordinator.cpp — checkpointed frontier scheduler (D17)
#include "workflow/pipeline_run_coordinator.h"

#include "workflow/plan_optimizer.h"
#include "workflow/workflow_composer.h"
#include "workflow/workflow_dag_analyzer.h"
#include "workflow/workflow_limits.h"
#include "workflow/workflow_provenance.h"
#include "workflow/workflow_run_lock.h"

#include "runtime/observability/fault_point.h"

#include "platform/durable_sidecar.h"

#include <QCoreApplication>
#include <QEventLoop>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QSet>
#include <QFile>
#include <QFileDevice>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>
#include <QRegularExpression>
#include <QtEndian>
#include <QThread>

#include <QPointer>
#include <QUuid>

#include <algorithm>
#include <atomic>
#include <functional>
#include <optional>
#include <type_traits>

namespace sicnu::workflow {
namespace {

// Each D17 node writes one artifact; the run keeps at most
// (frontier width x artifact size) live plus retained products — bounded by
// the coordinator, never the caller.
constexpr int kMaxPoolWorkers = 8;

/// R30-T04 (swarm #1955 P2-3): the resume attempt counter is a 32-bit int.
/// A corrupted/hostile checkpoint value near INT64_MAX overflowed on `+ 1`
/// (signed-overflow UB) and any value above INT_MAX narrowed on assignment.
/// Attempts are bounded to a range no real run reaches; outside it the
/// checkpoint is refused like any other corrupt field.
constexpr qint64 kMaxResumeAttempt = 1000000;

QString stateKey( ExecutionState state )
{
    return executionStateString( state );
}

/// Fail-closed inverse of stateKey: the checkpoint state vocabulary is part
/// of the format contract — an unknown key means the document is corrupt (or
/// written by a build with a wider vocabulary, which must bump `version`).
std::optional<ExecutionState> stateFromKey( const QString &key )
{
    for ( ExecutionState s :
          { ExecutionState::Pending, ExecutionState::Ready, ExecutionState::Running, ExecutionState::Succeeded,
            ExecutionState::Failed, ExecutionState::Cancelled, ExecutionState::Skipped } )
        if ( executionStateString( s ) == key )
            return s;
    return std::nullopt;
}

/// Checkpoint envelope this build writes; the reader accepts the closed set
/// below. 1.1 adds per-node artifact identity (size / mtime / fingerprint).
const QString kCheckpointKind = QStringLiteral( "d17_pipeline_checkpoint" );
const QString kCheckpointVersionCurrent = QStringLiteral( "1.1" );
const QString kCheckpointVersionLegacy = QStringLiteral( "1.0" );

/// sha256fl: SHA-256 over [8-byte LE size][first <=1MiB][last <=1MiB] — an
/// O(2 MiB) deterministic identity for arbitrarily large artifacts (whole
/// file when <= 2 MiB). Empty string when the file cannot be read.
QString computeArtifactFingerprintFast( const QString &path, qint64 size )
{
    QFile file( path );
    if ( size < 0 || !file.open( QIODevice::ReadOnly ) )
        return {};
    constexpr qint64 kWindow = 1024 * 1024;
    QCryptographicHash hash( QCryptographicHash::Sha256 );
    QByteArray sizeLE( 8, '\0' );
    qToLittleEndian<qint64>( size, sizeLE.data() );
    hash.addData( sizeLE );
    // QFile::read may return a short buffer — loop until the window is
    // filled so the fingerprint is deterministic for a fixed file.
    auto readExactly = [&file]( qint64 count ) -> QByteArray {
        QByteArray out;
        while ( out.size() < count )
        {
            const QByteArray chunk = file.read( count - out.size() );
            if ( chunk.isEmpty() )
                break;
            out.append( chunk );
        }
        return out;
    };
    const QByteArray head = readExactly( qMin( kWindow, size ) );
    if ( head.size() != qMin( kWindow, size ) )
        return {};
    hash.addData( head );
    if ( size > kWindow )
    {
        if ( !file.seek( size - kWindow ) )
            return {};
        const QByteArray tail = readExactly( kWindow );
        if ( tail.size() != kWindow )
            return {};
        hash.addData( tail );
    }
    return QStringLiteral( "sha256fl:%1" ).arg( QString::fromLatin1( hash.result().toHex() ) );
}

/// Chunk granularity for the whole-file hash — also the cancel latency: the
/// loop polls @p cancel once per chunk, so a cancel observed mid-hash aborts
/// within one chunk (≤ 1 MiB of reading) instead of after the whole file.
constexpr qint64 kFullHashChunkBytes = 1024 * 1024;

/// sha256full: SHA-256 over [8-byte LE size][whole file streamed in
/// kFullHashChunkBytes chunks]. Bounded memory for arbitrarily large
/// artifacts; @p cancel (may be null) aborts the computation. Returns
/// cancelled=true when the caller aborted, an empty digest with
/// cancelled=false when the file cannot be read.
struct FingerprintResult
{
    QString digest;
    bool cancelled = false;
};

FingerprintResult computeArtifactFingerprintFull( const QString &path, qint64 size,
                                                  const std::atomic<bool> *cancel )
{
    const auto aborted = [cancel] {
        return cancel && cancel->load( std::memory_order_relaxed );
    };
    if ( aborted() )
        return { {}, true };
    QFile file( path );
    if ( size < 0 || !file.open( QIODevice::ReadOnly ) )
        return {};
    QCryptographicHash hash( QCryptographicHash::Sha256 );
    QByteArray sizeLE( 8, '\0' );
    qToLittleEndian<qint64>( size, sizeLE.data() );
    hash.addData( sizeLE );
    qint64 remaining = size;
    // #1186 / C-F6: when the affinity thread is the GUI thread, a multi-GB
    // hash freezes the event loop so the user cannot click Cancel (phase-1
    // atomic is only set after the click is delivered). Pump events once
    // per chunk so input + the cancel hop can land; the atomic abort check
    // above still bounds cancel latency to one chunk.
    const bool pumpGui = QCoreApplication::instance()
                         && QThread::currentThread() == QCoreApplication::instance()->thread();
    while ( remaining > 0 )
    {
        if ( aborted() )
            return { {}, true };
        if ( pumpGui )
            QCoreApplication::processEvents( QEventLoop::AllEvents, 50 );
        const QByteArray chunk = file.read( qMin( kFullHashChunkBytes, remaining ) );
        if ( chunk.isEmpty() )
            return {}; // short read: the file shrank under us — unverifiable
        hash.addData( chunk );
        remaining -= chunk.size();
    }
    return { QStringLiteral( "sha256full:%1" ).arg( QString::fromLatin1( hash.result().toHex() ) ),
             false };
}

/// Effective scheme for one artifact under @p mode: Full exactly when the
/// artifact is larger than the fast window (where sha256fl stops covering
/// the middle of the file), Fast otherwise.
bool useFullIdentity( ArtifactIdentityMode mode, qint64 size )
{
    switch ( mode )
    {
        case ArtifactIdentityMode::Fast:
            return false;
        case ArtifactIdentityMode::Full:
            return true;
        case ArtifactIdentityMode::Auto:
            return size > 2 * kFullHashChunkBytes;
    }
    return false;
}

FingerprintResult computeArtifactFingerprint( const QString &path, qint64 size,
                                              ArtifactIdentityMode mode,
                                              const std::atomic<bool> *cancel )
{
    if ( useFullIdentity( mode, size ) )
        return computeArtifactFingerprintFull( path, size, cancel );
    const QString digest = computeArtifactFingerprintFast( path, size );
    return { digest, false };
}

/// Re-verifies a RECORDED fingerprint against the live file. The recorded
/// tag selects the algorithm — a legacy "sha256fl:" record verifies with the
/// fast scheme, a "sha256full:" record with the whole-file hash — so mixed
/// and pre-1.1 checkpoints never need migration. An unknown scheme, an
/// unreadable file, or a caller abort fails closed (not verified).
bool verifyRecordedFingerprint( const QString &recordedTag, const QString &path, qint64 size,
                                const std::atomic<bool> *cancel, bool *cancelled = nullptr )
{
    if ( cancelled )
        *cancelled = false;
    if ( recordedTag.startsWith( QLatin1String( "sha256fl:" ) ) )
        return computeArtifactFingerprintFast( path, size ) == recordedTag;
    if ( recordedTag.startsWith( QLatin1String( "sha256full:" ) ) )
    {
        const FingerprintResult full = computeArtifactFingerprintFull( path, size, cancel );
        if ( cancelled )
            *cancelled = full.cancelled;
        return !full.cancelled && full.digest == recordedTag;
    }
    return false; // unknown scheme: never served
}

/// Canonical-path containment: the artifact must resolve (symlinks included)
/// to a path strictly inside the canonical run directory. Unresolvable or
/// empty paths fail closed; the run directory itself does not count.
bool isContainedInDirectory( const QString &artifactPath, const QString &canonicalRunDir )
{
    if ( artifactPath.isEmpty() || canonicalRunDir.isEmpty() )
        return false;
    const QString canonicalArtifact = QFileInfo( artifactPath ).canonicalFilePath();
    if ( canonicalArtifact.isEmpty() )
        return false;
    // #1186: macOS default APFS/HFS+ is case-insensitive — CaseSensitive
    // rejects case-variant spellings of the same run dir (ir2.artifact_outside_run).
    return canonicalArtifact.startsWith( canonicalRunDir + QLatin1Char( '/' ),
#if defined( Q_OS_WIN ) || defined( Q_OS_MACOS )
                                         Qt::CaseInsensitive
#else
                                         Qt::CaseSensitive
#endif
    );
}

/// Absolute lexical form of a declared node output. Relative output values
/// are rooted in the run directory, matching makeRegistryNodeExecutor.
QString resolveDeclaredOutputForValidation( const QString &runDirectory, const QString &path )
{
    const QFileInfo info( path );
    if ( info.isAbsolute() )
        return QDir::cleanPath( info.absoluteFilePath() );
    return QDir::cleanPath( QDir( runDirectory ).absoluteFilePath( path ) );
}

QString outputCollisionKey( const QString &path )
{
#if defined( Q_OS_WIN ) || defined( Q_OS_MACOS )
    return path.toCaseFolded();
#else
    return path;
#endif
}

/// Refuse documents whose nodes can publish the same output path. Executor
/// pre-cleaning otherwise lets parallel nodes delete or overwrite each
/// other's fresh artifacts while both report success. The output namespace
/// includes both output spellings because the executor stages/cleans both;
/// when neither is declared it includes the node-id default.
bool validateUniqueNodeOutputs( const WorkflowDocument &def, const QString &runDirectory,
                                QString *error )
{
    QHash<QString, QString> ownerByOutput;
    for ( const NodeFact &node : def.nodes )
    {
        QVector<QString> outputs;
        const QJsonValue output = node.parameters.value( QStringLiteral( "output" ) );
        const QJsonValue outputPath = node.parameters.value( QStringLiteral( "output_path" ) );
        const bool hasOutput = output.isString() && !output.toString().isEmpty();
        const bool hasOutputPath = outputPath.isString() && !outputPath.toString().isEmpty();
        if ( hasOutput )
            outputs.append( resolveDeclaredOutputForValidation( runDirectory, output.toString() ) );
        if ( hasOutputPath )
            outputs.append( resolveDeclaredOutputForValidation( runDirectory, outputPath.toString() ) );
        // makeRegistryNodeExecutor backfills `output` with the node-id
        // default whenever it is absent/empty — even when output_path is
        // custom — and stages/cleans both spellings. The default therefore
        // remains part of the node's output namespace.
        if ( !hasOutput )
        {
            outputs.append( resolveDeclaredOutputForValidation(
                runDirectory, QStringLiteral( "%1.out.tif" ).arg( node.nodeId ) ) );
        }

        QSet<QString> seenForNode;
        for ( const QString &path : outputs )
        {
            const QString key = outputCollisionKey( path );
            if ( seenForNode.contains( key ) )
                continue;
            seenForNode.insert( key );
            const auto existing = ownerByOutput.constFind( key );
            if ( existing != ownerByOutput.constEnd() && existing.value() != node.nodeId )
            {
                if ( error )
                    *error = QStringLiteral( "ir2.duplicate_output: nodes '%1' and '%2' declare the same output path '%3'" )
                                 .arg( existing.value(), node.nodeId, path );
                return false;
            }
            ownerByOutput.insert( key, node.nodeId );
        }
    }
    return true;
}

/// Runs @p body on the coordinator's affinity thread when the caller lives on
/// another one. onNodeFinished (and therefore every run-state mutation it
/// performs) is delivered to that thread, so a public accessor reading the
/// same fields from a worker/UI thread would race (#1056). Returns true when
/// the body was executed on the caller's behalf; false when the caller is
/// already on the affinity thread and must run the read inline.
bool runOnCoordinatorThread( PipelineRunCoordinator *self, const std::function<void()> &body )
{
    Q_ASSERT( self );
    if ( QThread::currentThread() == self->thread() )
        return false;
    // A false return means the marshal itself failed (e.g. dying object).
    // Callers must NOT run the body on the foreign thread (#1186 / D7).
    return QMetaObject::invokeMethod( self, body, Qt::BlockingQueuedConnection );
}

/// Value-returning form of runOnCoordinatorThread — the ONE marshalling
/// pattern every public entry point uses (Track 13, DECISIONS D7). The
/// affinity thread never blocks on a foreign thread, so a blocking marshal
/// cannot deadlock; a foreign caller simply waits for the owner's current
/// unit of work to finish. A marshal that fails (dying object) yields a
/// default-constructed result, never a torn read.
template <typename F>
auto invokeOnCoordinatorThread( const PipelineRunCoordinator *self, F &&body ) -> decltype( body() )
{
    using Result = decltype( body() );
    auto *owner = const_cast<PipelineRunCoordinator *>( self );
    if ( QThread::currentThread() == self->thread() )
    {
        if constexpr ( std::is_void_v<Result> )
        {
            body();
            return;
        }
        else
        {
            return body();
        }
    }
    if constexpr ( std::is_void_v<Result> )
    {
        // #1186: marshal failure (dying object) drops the call — never run
        // affinity-thread bookkeeping inline on a foreign thread (D7).
        (void) runOnCoordinatorThread( owner, body );
        return;
    }
    else
    {
        Result result{};
        // BlockingQueuedConnection keeps the caller's stack (and @p body's
        // captured references) alive until the functor has run on the owner.
        QMetaObject::invokeMethod( owner, [&result, &body] { result = body(); },
                                   Qt::BlockingQueuedConnection );
        return result;
    }
}

/// Two-phase atomic write (DECISIONS D7), routed through the single sidecar
/// write authority (R6, platform/durable_sidecar.h): O_EXCL staging claim in
/// the target directory, fsync/FlushFileBuffers durability gate, atomic
/// replace, best-effort directory fsync. Returns the final path, empty on
/// failure. The reader (resumeOnAffinity) reads the main artifact directly,
/// so last-good rotation stays disabled — the previous generation IS the
/// last good. @p faultPoint (optional) arms the deterministic crash-at-publish
/// injection: it fires BEFORE the authority runs, so the observable state is
/// the real publish-failure branch — nothing promoted, the previous
/// checkpoint intact, no staged residue.
QString atomicWriteJson( const QString &path, const QJsonObject &document, const char *faultPoint = nullptr )
{
    const QByteArray bytes = QJsonDocument( document ).toJson( QJsonDocument::Indented );
    if ( faultPoint && SICNU_FAULT_POINT( faultPoint ) )
        return {};
    // The writer honours the reader's cap through the authority's maxBytes:
    // a document this build cannot re-read is refused (TooLarge) rather than
    // promoted into a poison checkpoint.
    const sicnu::platform::sidecar::WriteResult result = sicnu::platform::sidecar::write(
        { path.toUtf8().constData(), bytes.toStdString(), "",
          static_cast<std::size_t>( kMaxCheckpointDocumentBytes ) } );
    if ( !result )
        return {};
    return path;
}

} // namespace

NodeExecutor makeSyntheticNodeExecutor()
{
    return []( const NodeFact &node, const QHash<QString, QString> &inputArtifacts,
               const QString &runDirectory,
               const std::atomic<bool> *cancelRequested ) -> NodeExecutionResult {
        NodeExecutionResult result;
        QDir().mkpath( runDirectory );
        const QString artifact =
            QDir( runDirectory ).filePath( QStringLiteral( "%1.artifact" ).arg( node.nodeId ) );
        QFile file( artifact );
        if ( !file.open( QIODevice::WriteOnly | QIODevice::Truncate ) )
        {
            result.errorMessage = QStringLiteral( "cannot write artifact for '%1'" ).arg( node.nodeId );
            return result;
        }
        QByteArray payload;
        payload += QStringLiteral( "d17-node %1 op %2\n" ).arg( node.nodeId, node.operatorId ).toUtf8();
        // Keys are IR2 target port names (D-W6); sorted for determinism.
        QStringList ports = inputArtifacts.keys();
        std::sort( ports.begin(), ports.end() );
        for ( const QString &port : ports )
            payload += QStringLiteral( "in %1=%2\n" )
                           .arg( port, inputArtifacts.value( port ) )
                           .toUtf8();
        file.write( payload );
        file.close();
        result.success = true;
        result.artifactPath = artifact;
        return result;
    };
}

QString executionStateString( ExecutionState state )
{
    switch ( state )
    {
        case ExecutionState::Pending:
            return QStringLiteral( "Pending" );
        case ExecutionState::Ready:
            return QStringLiteral( "Ready" );
        case ExecutionState::Running:
            return QStringLiteral( "Running" );
        case ExecutionState::Succeeded:
            return QStringLiteral( "Succeeded" );
        case ExecutionState::Failed:
            return QStringLiteral( "Failed" );
        case ExecutionState::Cancelled:
            return QStringLiteral( "Cancelled" );
        case ExecutionState::Skipped:
            return QStringLiteral( "Skipped" );
    }
    return QStringLiteral( "Unknown" );
}

struct PipelineRunCoordinator::RunState
{
    WorkflowDocument def;
    QString runDirectory;
    QString runId;
    QString checkpointPath;
    NodeExecutor executor;
    QThreadPool pool;
    int maxParallelism = 2;
    ArtifactIdentityMode identityMode = ArtifactIdentityMode::Auto;
    QString provenancePath;

    QHash<QString, NodeStatusSnapshot> statuses;
    QHash<QString, int> remainingParents; // nodeId -> unfinished parent count
    std::atomic<bool> cancelRequested{ false };
    // Set by the destructor's drain (on the affinity thread): stops dispatch
    // and completion handling so a foreign-thread destruction cannot race
    // onNodeFinished touching this state.
    std::atomic<bool> shuttingDown{ false };
    bool finished = false;
    bool success = false;
    // Resume attempt counter: persisted in the checkpoint so each attempt's
    // provenance file gets a distinct location — a resumed run must never
    // overwrite the record of the attempt it reuses artifacts from.
    int attempt = 0;

    // Cross-process resume ownership (#727 parity): held from a successful
    // resumeOnAffinity commit until the run finalizes. Engine-2 holds the
    // same primitive (WorkflowRunLock) for the same reason — two processes
    // resuming one checkpoint would both execute the non-cached remainder
    // and overwrite each other's checkpoints. Null when idle (fresh startRun
    // mints a fresh runId, so there is nothing to own).
    std::unique_ptr<WorkflowRunLock> runLock;

    ~RunState() { pool.waitForDone(); }
};

PipelineRunCoordinator::PipelineRunCoordinator( QObject *parent )
    : QObject( parent )
    , m_state( std::make_shared<RunState>() )
{
    qRegisterMetaType<sicnu::workflow::ExecutionState>( "sicnu::workflow::ExecutionState" );
    m_state->pool.setMaxThreadCount( m_state->maxParallelism );
}

std::shared_ptr<PipelineRunCoordinator::RunState> PipelineRunCoordinator::adoptState() const
{
    std::lock_guard<std::mutex> lock( m_stateMutex );
    return m_state;
}

PipelineRunCoordinator::~PipelineRunCoordinator()
{
    // Adopt the state first: everything below works on the shared record, so
    // a completion frame still unwinding on the affinity thread can keep it
    // alive past this destructor (release at the bottom).
    const std::shared_ptr<RunState> state = adoptState();
    if ( !state )
        return;
    // Trip the cancel flag from ANY thread first: an artifact hash in flight
    // on the affinity thread then aborts within one chunk, so the drain below
    // never waits for a whole-file hash. Destroying on the affinity thread
    // (the documented fast path) runs the drain inline.
    // Phase 1 (lock-free, ANY thread): trip the cancel flag AND the shutdown
    // latch together, BEFORE the marshalled drain. An in-flight whole-file
    // hash aborts within one chunk AND its frame abandons the completion at
    // the next shuttingDown check — with both flags already set there is no
    // window between "cancel observed" and "shutdown observed" for state
    // mutations or emissions to sneak through the frame's tail.
    state->cancelRequested.store( true, std::memory_order_relaxed );
    state->shuttingDown.store( true, std::memory_order_relaxed );
    invokeOnCoordinatorThread( this, [state] {
        state->shuttingDown.store( true, std::memory_order_relaxed ); // idempotent
        state->pool.clear();       // drop queued, not-yet-started node work
        state->pool.waitForDone(); // drain the running workers
    } );
    // Completions already posted to the affinity thread must not be delivered
    // to a dying object. Dropping them AFTER the drain means every worker has
    // already exited, so no straggler post can land past this point.
    // removePostedEvents is thread-safe; the destroying thread may be foreign.
    QCoreApplication::removePostedEvents( this );
    // Release the run state. If a completion frame is still unwinding on the
    // affinity thread — the whole-file hash pumps that thread's event loop,
    // so a queued/timer delete serviced by the pump runs this destructor
    // RE-ENTRANTLY inside the frame — the frame's own adoptState() reference
    // keeps RunState alive until it returns. The state is freed exactly when
    // the last reference drops: never under a live frame, with no busy-wait,
    // no detached threads and no leak on any deletion path.
    std::lock_guard<std::mutex> lock( m_stateMutex );
    m_state.reset();
}

void PipelineRunCoordinator::setExecutor( NodeExecutor executor )
{
    const std::shared_ptr<RunState> state = adoptState();
    if ( !state )
        return;
    invokeOnCoordinatorThread( this, [state, executor = std::move( executor )]() mutable {
        state->executor = std::move( executor );
    } );
}

void PipelineRunCoordinator::setMaxParallelism( int workers )
{
    const std::shared_ptr<RunState> state = adoptState();
    if ( !state )
        return;
    invokeOnCoordinatorThread( this, [state, workers] {
        state->maxParallelism = std::clamp( workers, 1, kMaxPoolWorkers );
        state->pool.setMaxThreadCount( state->maxParallelism );
    } );
}

void PipelineRunCoordinator::setArtifactIdentityMode( ArtifactIdentityMode mode )
{
    const std::shared_ptr<RunState> state = adoptState();
    if ( !state )
        return;
    invokeOnCoordinatorThread( this, [state, mode] { state->identityMode = mode; } );
}

ArtifactIdentityMode PipelineRunCoordinator::artifactIdentityMode() const
{
    const std::shared_ptr<RunState> state = adoptState();
    if ( !state )
        return ArtifactIdentityMode::Auto;
    return invokeOnCoordinatorThread( this, [state] { return state->identityMode; } );
}

QString PipelineRunCoordinator::checkpointPath() const
{
    const std::shared_ptr<RunState> state = adoptState();
    if ( !state )
        return {};
    return invokeOnCoordinatorThread( this, [state] { return state->checkpointPath; } );
}

QString PipelineRunCoordinator::provenancePath() const
{
    // Written on the affinity thread during finalizeIfDone — an unmarshal'd
    // read from a UI thread races the QString assignment.
    const std::shared_ptr<RunState> state = adoptState();
    if ( !state )
        return {};
    return invokeOnCoordinatorThread( this, [state] { return state->provenancePath; } );
}

bool PipelineRunCoordinator::isRunning() const
{
    const std::shared_ptr<RunState> state = adoptState();
    if ( !state )
        return false;
    // Marshal the read onto the affinity thread: onNodeFinished flips
    // state->finished there and an unsynchronised cross-thread read races.
    return invokeOnCoordinatorThread(
        this, [state] { return !state->finished && !state->def.nodes.isEmpty(); } );
}

bool PipelineRunCoordinator::hasCompleted() const
{
    const std::shared_ptr<RunState> state = adoptState();
    if ( !state )
        return false;
    return invokeOnCoordinatorThread( this, [state] { return state->finished; } );
}

QMap<QString, NodeStatusSnapshot> PipelineRunCoordinator::getAllStatuses() const
{
    const std::shared_ptr<RunState> state = adoptState();
    if ( !state )
        return {};
    return invokeOnCoordinatorThread( this, [state] {
        QMap<QString, NodeStatusSnapshot> map;
        for ( auto it = state->statuses.cbegin(); it != state->statuses.cend(); ++it )
            map.insert( it.key(), it.value() );
        return map;
    } );
}

bool PipelineRunCoordinator::startRun( const WorkflowDocument &def, const QString &runDirectory, QString *outError )
{
    // Marshalled like every other public entry point (DECISIONS D7): the run
    // state this body installs is also mutated by onNodeFinished on the
    // affinity thread.
    const std::shared_ptr<RunState> state = adoptState();
    if ( !state )
    {
        if ( outError )
            *outError = QStringLiteral( "coordinator is being destroyed" );
        return false;
    }
    return invokeOnCoordinatorThread(
        this, [&, state] { return startRunOnAffinity( state.get(), def, runDirectory, outError ); } );
}

bool PipelineRunCoordinator::startRunOnAffinity( RunState *state, const WorkflowDocument &def, const QString &runDirectory, QString *outError )
{
    auto fail = [outError]( const QString &message ) {
        if ( outError )
            *outError = message;
        return false;
    };

    if ( !state->finished && !state->def.nodes.isEmpty() )
        return fail( QStringLiteral( "a run is already active on this coordinator" ) );
    QString semanticError;
    if ( !WorkflowIR::validateSemantics( def, &semanticError ) )
        return fail( QStringLiteral( "workflow document is not semantically valid: %1" )
                         .arg( semanticError ) );

    // Composition seam: fragment instances flatten to plain nodes before
    // planning. The executor, checkpoint and lineage signatures only ever
    // see the expanded document — "workflow:subflow" never reaches them.
    WorkflowDocument runDef = def;
    if ( WorkflowComposer::hasSubflowNodes( def ) )
    {
        Result<WorkflowDocument> expanded = WorkflowComposer::expandSubflows( def );
        if ( !expanded.isSuccess() )
            return fail( expanded.error() );
        runDef = expanded.value();
        QString expandedError;
        if ( !WorkflowIR::validateSemantics( runDef, &expandedError ) )
            return fail( QStringLiteral( "expanded workflow document is not semantically valid: %1" )
                             .arg( expandedError ) );
    }

    const DagAnalysisResult dag = WorkflowDagAnalyzer::analyzeDag( runDef );
    if ( !dag.isAcyclic )
        return fail( dag.errorMessage );

    // Own the fresh run like Engine-2 owns a fresh pipeline (#727 parity): a
    // peer resuming this run's checkpoint mid-flight must be refused instead
    // of double-executing the remaining nodes against the same artifact
    // paths. The lock is acquired BEFORE any m_state mutation so the refused
    // path leaves the coordinator reusable. A fresh UUID colliding with a
    // live holder is practically impossible — if it happens, refuse.
    const QString freshRunId = QUuid::createUuid().toString( QUuid::WithoutBraces );
    // Absolute from here on: the checkpoint document, artifact containment
    // and the ownership lock must not depend on the starting process's cwd —
    // a relative runDirectory made the lock path cwd-derived, so two
    // processes resuming from different cwds each "owned" the run.
    const QString absoluteRunDirectory = QDir( runDirectory ).absolutePath();
    QString duplicateOutputError;
    if ( !validateUniqueNodeOutputs( runDef, absoluteRunDirectory, &duplicateOutputError ) )
        return fail( duplicateOutputError );
    auto freshLock = std::make_unique<WorkflowRunLock>(
        WorkflowRunLock::lockPathForRun( absoluteRunDirectory, freshRunId.toStdString() ) );
    {
        QString heldByPid;
        const WorkflowRunLock::TryResult acquired = freshLock->tryAcquire( &heldByPid );
        if ( acquired == WorkflowRunLock::TryResult::HeldByLiveOwner )
            return fail( QStringLiteral( "run '%1' in '%2' is already owned by a live process (pid %3)" )
                             .arg( freshRunId, absoluteRunDirectory,
                                   heldByPid.isEmpty() ? QStringLiteral( "?" ) : heldByPid ) );
        if ( acquired == WorkflowRunLock::TryResult::Error )
            return fail( QStringLiteral( "cannot create the ownership lock for run '%1' in '%2'" )
                             .arg( freshRunId, absoluteRunDirectory ) );
    }

    // Fresh state.
    state->def = runDef;
    state->runDirectory = absoluteRunDirectory;
    state->runId = freshRunId;
    // R30-T04 (swarm #1955 P2-2): the checkpoint path must anchor to the
    // SAME absolute directory the run state records — the raw parameter let
    // a relative caller spelling write a CWD-relative checkpoint that a
    // later resume (or a cwd change) could not find back.
    state->checkpointPath = QDir( absoluteRunDirectory ).filePath( QStringLiteral( "checkpoint_%1.json" ).arg( state->runId ) );
    // Ownership of the fresh run: released when this run finalizes or the
    // coordinator is destroyed.
    state->runLock = std::move( freshLock );
    state->finished = false;
    state->success = false;
    // #1158: do NOT clear the cancel flag here. The previous run is
    // terminal (its finalization cleared the flag), so a set flag can only
    // be a requestCancel whose phase-2 hop is queued behind this start —
    // wiping it would swallow that cancel (nodes completing before the hop
    // would be recorded Succeeded with full artifact identity).
    state->statuses.clear();
    state->remainingParents.clear();
    state->provenancePath.clear();
    state->attempt = 1;

    const QMap<QString, QString> signatures = WorkflowPlanOptimizer::computeLineageSignatures( runDef );
    for ( const NodeFact &node : runDef.nodes )
    {
        NodeStatusSnapshot snapshot;
        snapshot.nodeId = node.nodeId;
        snapshot.lineageSignature = signatures.value( node.nodeId );
        state->statuses.insert( node.nodeId, snapshot );

        int parents = 0;
        for ( const EdgeFact &edge : runDef.edges )
            if ( edge.targetNodeId == node.nodeId )
                ++parents;
        state->remainingParents.insert( node.nodeId, parents );
    }

    QDir().mkpath( absoluteRunDirectory );
    if ( !persistCheckpoint( state ) )
    {
        // A run without its initial durable checkpoint must never start real
        // side effects. Roll the freshly mutated run-specific fields back to
        // the idle shape so the coordinator remains reusable; the cancel flag
        // intentionally survives because it may be a phase-1 cancel already
        // queued behind this start.
        state->runLock.reset();
        state->def = WorkflowDocument();
        state->runDirectory.clear();
        state->runId.clear();
        state->checkpointPath.clear();
        state->statuses.clear();
        state->remainingParents.clear();
        state->provenancePath.clear();
        state->attempt = 0;
        state->finished = false;
        state->success = false;
        return fail( QStringLiteral( "initial checkpoint publish failed; run was not started" ) );
    }
    dispatchReadyNodes( state );
    finalizeIfDone( state ); // empty documents complete synchronously
    return true;
}

void PipelineRunCoordinator::requestCancel()
{
    const std::shared_ptr<RunState> state = adoptState();
    if ( !state )
        return;
    // Phase 1 — lock-free, callable from ANY thread: trip the atomic so a
    // whole-file artifact hash in flight on the affinity thread aborts within
    // one chunk. Phase 2 (status mutation) must never wait on that hash, so
    // the flag is set BEFORE the blocking marshal, not inside it (Track 13).
    state->cancelRequested.store( true, std::memory_order_relaxed );
    // Phase 2 — affinity thread: mutate statuses/bookkeeping. Callers already
    // on the affinity thread run inline; a failed marshal (dying object)
    // drops phase-2 — the atomic above still aborts in-flight hashes (#1186).
    if ( QThread::currentThread() == thread() )
    {
        requestCancelOnAffinity( state.get() );
        return;
    }
    (void) runOnCoordinatorThread( this, [this, &state] { requestCancelOnAffinity( state.get() ); } );
}

void PipelineRunCoordinator::requestCancelOnAffinity( RunState *state )
{
    // Cancelling an idle coordinator must not emit a phantom completion:
    // with no document loaded there is nothing to cancel and finalizeIfDone
    // would emit "0 succeeded" for a run that never existed. The phase-1
    // store this hop followed has already tripped the atomic — un-trip it
    // HERE (#1158): clearing a lock-free foreign-writer flag anywhere on
    // the start/resume paths swallowed cancels that raced the clear.
    if ( state->def.nodes.isEmpty() || state->finished )
    {
        // Nothing to cancel (no document, or the loaded run is already
        // terminal — finalizeIfDone's early return skips its own clear).
        state->cancelRequested.store( false, std::memory_order_relaxed );
        return;
    }
    markRemaining( state, ExecutionState::Cancelled );
    dispatchReadyNodes( state ); // nothing will be dispatched; drive finalization
    finalizeIfDone( state );
}

void PipelineRunCoordinator::markRemaining( RunState *state, ExecutionState stateToMark )
{
    for ( auto it = state->statuses.begin(); it != state->statuses.end(); ++it )
    {
        if ( it.value().state == ExecutionState::Pending || it.value().state == ExecutionState::Ready )
        {
            it.value().state = stateToMark;
            emit nodeStatusChanged( it.key(), stateToMark, 0.0f );
        }
    }
}

void PipelineRunCoordinator::dispatchReadyNodes( RunState *state )
{
    // Cancellation is two-phase: the atomic flag lands first and the
    // affinity-thread sweep marks existing work afterwards. A completion
    // callback can run in that window; it must not launch the next frontier.
    // Phase 2 still owns marking Pending/Ready nodes Cancelled.
    if ( state->finished || state->shuttingDown.load( std::memory_order_relaxed )
         || state->cancelRequested.load( std::memory_order_relaxed ) )
        return;

    bool anySkipped = false;
    QVector<QString> toDispatch;

    // Fixed-point frontier drain: skipping a node releases ITS children, so
    // the cascade propagates transitively. Mutations are collected per pass
    // and applied after the pass — never inside the QHash iteration.
    bool changed = true;
    while ( changed )
    {
        changed = false;
        toDispatch.clear();
        QVector<QString> newlySkipped;

        for ( auto it = state->remainingParents.cbegin(); it != state->remainingParents.cend(); ++it )
        {
            if ( it.value() != 0 )
                continue;
            const NodeStatusSnapshot &snapshot = state->statuses[it.key()];
            if ( snapshot.state != ExecutionState::Pending && snapshot.state != ExecutionState::Ready )
                continue;
            // Skip cascade: any non-Succeeded parent stops this node.
            bool blocked = false;
            for ( const EdgeFact &edge : state->def.edges )
            {
                if ( edge.targetNodeId != it.key() )
                    continue;
                const ExecutionState parentState = state->statuses.value( edge.sourceNodeId ).state;
                if ( parentState != ExecutionState::Succeeded )
                {
                    blocked = true;
                    break;
                }
            }
            if ( blocked )
                newlySkipped.append( it.key() );
            else
                toDispatch.append( it.key() );
        }

        if ( !newlySkipped.isEmpty() )
        {
            for ( const QString &nodeId : newlySkipped )
            {
                NodeStatusSnapshot &snapshot = state->statuses[nodeId];
                snapshot.state = ExecutionState::Skipped;
                emit nodeStatusChanged( nodeId, ExecutionState::Skipped, 0.0f );
                state->remainingParents[nodeId] = -1; // terminal, do not revisit
                // Release the skipped node's children so the cascade drains.
                for ( const EdgeFact &edge : state->def.edges )
                {
                    if ( edge.sourceNodeId != nodeId )
                        continue;
                    const auto child = state->remainingParents.find( edge.targetNodeId );
                    if ( child != state->remainingParents.end() && child.value() > 0 )
                        child.value() -= 1;
                }
            }
            anySkipped = true;
            changed = true;
        }
    }

    if ( anySkipped )
        persistCheckpoint( state );

    // Deterministic dispatch order (QHash iteration order is not).
    std::sort( toDispatch.begin(), toDispatch.end() );
    for ( const QString &nodeId : toDispatch )
    {
        // #2314 SP-01-F01: the emission below is synchronous — a connected
        // slot may cancel or finalize the run mid-loop, and the dispatch
        // list was captured before the first emission. Re-validate the run
        // and the node's own claim state before every dispatch instead of
        // trusting the stale snapshot list.
        if ( state->finished || state->shuttingDown.load( std::memory_order_relaxed )
             || state->cancelRequested.load( std::memory_order_relaxed ) )
            break;
        NodeStatusSnapshot &snapshot = state->statuses[nodeId];
        if ( snapshot.state != ExecutionState::Pending && snapshot.state != ExecutionState::Ready )
            continue;
        snapshot.state = ExecutionState::Running;
        emit nodeStatusChanged( nodeId, ExecutionState::Running, 0.0f );
        state->remainingParents[nodeId] = -1; // claimed

        // Capture for the worker lambda (values, no coordinator access).
        const NodeFact node = *state->def.findNode( nodeId );
        // D-W6: key by target port name (explicit IR2 port→param mapping).
        // Single-source invariant guarantees one edge per input port.
        QHash<QString, QString> inputArtifacts;
        for ( const EdgeFact &edge : state->def.edges )
            if ( edge.targetNodeId == nodeId )
                inputArtifacts.insert( edge.targetPortName,
                                       state->statuses.value( edge.sourceNodeId ).outputArtifactPath );
        const QString runDirectory = state->runDirectory;
        QPointer<PipelineRunCoordinator> self( this );
        // The executor is copied into the worker: no shared mutable state
        // crosses the thread boundary, and no worker blocks on a peer node.
        NodeExecutor executor = state->executor;
        // #1152: hand the run's cooperative cancel flag to the executor so
        // requestCancel() aborts a long-running registry operator mid-run
        // instead of freezing the GUI thread for the node's full duration.
        // RunState's destructor drains the pool before destruction, so the
        // pointer outlives every worker that can read it.
        const std::atomic<bool> *cancelFlag = &state->cancelRequested;
        const qint64 startedAt = QDateTime::currentMSecsSinceEpoch();
        state->pool.start( [self, node, inputArtifacts, runDirectory, startedAt,
                              cancelFlag, executor = std::move( executor )]() {
            NodeExecutionResult result;
            if ( executor )
                result = executor( node, inputArtifacts, runDirectory, cancelFlag );
            else
            {
                // #1006 fail-closed: no bound executor means no silent
                // synthetic success — production binds
                // makeRegistryNodeExecutor(), tests bind makeSyntheticNodeExecutor().
                result.errorMessage =
                    QStringLiteral( "ir2.executor_missing: no NodeExecutor bound (node '%1')" )
                        .arg( node.nodeId );
            }
            const qint64 elapsed = QDateTime::currentMSecsSinceEpoch() - startedAt;
            if ( self )
                QMetaObject::invokeMethod( self, [self, node, result, elapsed]() {
                    self->onNodeFinished( node.nodeId, result, elapsed );
                },
                                           Qt::QueuedConnection );
        } );
    }

    // A terminal skip cascade can finish the run without any node event.
    finalizeIfDone( state );
}

void PipelineRunCoordinator::onNodeFinished( const QString &nodeId, NodeExecutionResult result, qint64 elapsedMs )
{
    // Adopt the state for THIS frame: the whole-file hash below pumps the
    // affinity thread's event loop, so a delete serviced by that pump (a
    // queued functor, a timer, deleteLater) runs the destructor re-entrantly
    // INSIDE this frame. The destructor releases its own reference; the state
    // lives until this frame drops the last one — every access below is
    // memory-safe on any deletion path.
    const std::shared_ptr<RunState> adopted = adoptState();
    if ( !adopted )
        return;
    RunState *state = adopted.get();
    if ( !state->statuses.contains( nodeId ) )
        return;
    // The destructor's drain stops completion handling: no state mutation may
    // outlive the drain that precedes the state's release.
    if ( state->shuttingDown.load( std::memory_order_relaxed ) )
        return;

    NodeStatusSnapshot &snapshot = state->statuses[nodeId];
    // #2314 SP-01-F01: a completion is only meaningful for a node this run
    // actually dispatched. One arriving for a node the skip cascade terminalized,
    // the cancel sweep already accounted, or a terminal run retired must not
    // mutate post-terminal state — discard it.
    if ( snapshot.state != ExecutionState::Running )
        return;
    snapshot.elapsedMs = elapsedMs;

    if ( state->cancelRequested.load( std::memory_order_relaxed ) )
    {
        // A draining worker after a cancel request is Cancelled regardless
        // of its outcome — the run as a whole did not produce it.
        snapshot.state = ExecutionState::Cancelled;
    }
    else if ( result.success && !result.artifactPath.isEmpty() )
    {
        // Artifact contract (DECISIONS D3): a reported product must be a real
        // file that resolves inside the run directory, and it must be
        // fingerprintable — a success we cannot re-verify on resume is a
        // contract violation, not a cacheable result.
        const QFileInfo artifactInfo( result.artifactPath );
        const QString canonicalRunDir = QDir( state->runDirectory ).canonicalPath();
        if ( !artifactInfo.isFile()
             || !isContainedInDirectory( result.artifactPath, canonicalRunDir ) )
        {
            snapshot.state = ExecutionState::Failed;
            snapshot.errorMessage =
                QStringLiteral( "ir2.artifact_outside_run: artifact '%1' is missing or resolves outside run directory '%2' (node '%3')" )
                    .arg( result.artifactPath, state->runDirectory, nodeId );
        }
        else
        {
            // Track 13: the identity is computed here, on the affinity
            // thread. A whole-file hash streams in bounded chunks and polls
            // the cancel flag, so it never blocks unbounded and a cancel
            // landing mid-hash marks the node Cancelled (the run did not
            // produce it) instead of failing it.
            const FingerprintResult fingerprint =
                computeArtifactFingerprint( artifactInfo.canonicalFilePath(), artifactInfo.size(),
                                            state->identityMode, &state->cancelRequested );
            if ( fingerprint.cancelled )
            {
                snapshot.state = ExecutionState::Cancelled;
            }
            else if ( fingerprint.digest.isEmpty() )
            {
                snapshot.state = ExecutionState::Failed;
                snapshot.errorMessage =
                    QStringLiteral( "ir2.artifact_unverifiable: cannot fingerprint artifact '%1' (node '%2')" )
                        .arg( result.artifactPath, nodeId );
            }
            else
            {
                snapshot.state = ExecutionState::Succeeded;
                snapshot.outputArtifactPath = result.artifactPath;
                snapshot.artifactSizeBytes = artifactInfo.size();
                snapshot.artifactLastModifiedMs =
                    artifactInfo.fileTime( QFileDevice::FileModificationTime ).toMSecsSinceEpoch();
                snapshot.artifactFingerprint = fingerprint.digest;
                snapshot.progress = 1.0f;
            }
        }
    }
    else if ( result.success )
    {
        // A sink node may legitimately produce no file; it Succeeds but can
        // never be a cache hit (no artifact to verify on resume).
        snapshot.state = ExecutionState::Succeeded;
        snapshot.progress = 1.0f;
    }
    else
    {
        snapshot.state = ExecutionState::Failed;
        snapshot.errorMessage = result.errorMessage;
    }

    // Release the node's children (frontier bookkeeping). Non-Succeeded
    // terminations still decrement: the skip cascade is decided from the
    // recorded parent states inside dispatchReadyNodes.
    // A drain that ran inside the hash pump marks a coordinator under
    // destruction: abandon the completion here instead of persisting and
    // emitting from a dying object (the frame's adopted reference keeps the
    // accesses above memory-safe either way).
    if ( state->shuttingDown.load( std::memory_order_relaxed ) )
        return;
    for ( const EdgeFact &edge : state->def.edges )
    {
        if ( edge.sourceNodeId != nodeId )
            continue;
        const auto child = state->remainingParents.find( edge.targetNodeId );
        if ( child != state->remainingParents.end() && child.value() > 0 )
            child.value() -= 1;
    }

    emit nodeStatusChanged( nodeId, snapshot.state, snapshot.progress );
    emit nodeFinished( nodeId, snapshot.state == ExecutionState::Succeeded, snapshot.outputArtifactPath );
    persistCheckpoint( state );
    finalizeIfDone( state );
    dispatchReadyNodes( state );
}

void PipelineRunCoordinator::finalizeIfDone( RunState *state )
{
    if ( state->finished )
        return;
    for ( const NodeStatusSnapshot &snapshot : std::as_const( state->statuses ) )
        if ( snapshot.state == ExecutionState::Pending || snapshot.state == ExecutionState::Ready
             || snapshot.state == ExecutionState::Running )
            return;

    state->finished = true;
    bool success = true;
    int succeeded = 0, skipped = 0, failed = 0, cancelled = 0;
    for ( const NodeStatusSnapshot &snapshot : std::as_const( state->statuses ) )
    {
        switch ( snapshot.state )
        {
            case ExecutionState::Succeeded:
                ++succeeded;
                break;
            case ExecutionState::Skipped:
                ++skipped;
                success = false;
                break;
            case ExecutionState::Failed:
                ++failed;
                success = false;
                break;
            case ExecutionState::Cancelled:
                ++cancelled;
                success = false;
                break;
            default:
                break;
        }
    }
    state->success = success;
    const bool terminalPersisted = persistCheckpoint( state );

    // The run is terminal: release the resume-ownership lock AFTER the final
    // checkpoint persist — a peer process may re-verify this checkpoint from
    // here on, but never against a half-published terminal state. A FAILED
    // terminal publish keeps the flock held for this coordinator's lifetime
    // (#1448, Engine-2 lane): the on-disk checkpoint still shows a mid-run
    // generation, so a peer resume must be refused ("owned by a live
    // process") instead of double-owning a run whose terminal state was
    // never made durable. The lock releases on the next startRun, a
    // coordinator destruction, or process exit, mirroring the Engine-1
    // terminal-save retention contract.
    if ( terminalPersisted )
        state->runLock.reset();
    else
        qWarning( "D17 pipeline run '%s' finalized but its terminal checkpoint publish "
                  "failed — run ownership retained, peer resume refused until this "
                  "coordinator exits (#1448)",
                  qPrintable( state->runId ) );

    // Provenance (WP5/D9): one queryable lineage record per terminal ATTEMPT,
    // emitted for successes AND failures — audits need the failure paths
    // most. The attempt suffix keeps a resumed run from overwriting the
    // record whose artifacts it marked reusedFrom. A write failure never
    // fails the run it describes.
    if ( !state->def.nodes.isEmpty() )
    {
        const ProvenanceGraph graph = ProvenanceGraph::fromRunState(
            state->runId, state->def, state->statuses,
            WorkflowPlanOptimizer::computePlanSignature( state->def ) );
        // Attempt 1 keeps the canonical provenance_<runId>.json beside the
        // checkpoint; later attempts live in attempt-<N>/ — the SYSTEM
        // lineage in a path segment and the USER identity in the filename.
        // A valid runId cannot contain '/', so no user-named runId can
        // collide with the attempt encoding (DECISIONS D6); a single-segment
        // suffix could not promise that.
        QString provenanceTarget = QDir( state->runDirectory ).filePath(
            QStringLiteral( "provenance_%1.json" ).arg( state->runId ) );
        if ( state->attempt > 1 )
        {
            const QString attemptDir = QDir( state->runDirectory ).filePath(
                QStringLiteral( "attempt-%1" ).arg( state->attempt ) );
            QDir().mkpath( attemptDir );
            provenanceTarget =
                QDir( attemptDir ).filePath( QStringLiteral( "provenance_%1.json" ).arg( state->runId ) );
        }
        const QString path = atomicWriteJson( provenanceTarget, graph.toJson(), "d17_provenance.publish" );
        if ( !path.isEmpty() )
            state->provenancePath = path;
    }

    emit pipelineCompleted(
        success,
        QStringLiteral( "%1 succeeded, %2 skipped, %3 failed, %4 cancelled" )
            .arg( succeeded )
            .arg( skipped )
            .arg( failed )
            .arg( cancelled ) );

    // The run is terminal: the cancel flag describes THIS run only, so
    // clear it now — never earlier (#1158). A foreign requestCancel that
    // lands after this point takes the idle path, which clears its own
    // phase-1 store.
    state->cancelRequested.store( false, std::memory_order_relaxed );
}

bool PipelineRunCoordinator::persistCheckpoint( RunState *state )
{
    if ( state->def.nodes.isEmpty() )
        return true;

    QJsonObject document;
    document.insert( QLatin1String( "kind" ), kCheckpointKind );
    document.insert( QLatin1String( "version" ), kCheckpointVersionCurrent );
    document.insert( QLatin1String( "runId" ), state->runId );
    document.insert( QLatin1String( "runDirectory" ), state->runDirectory );
    document.insert( QLatin1String( "workflow" ), WorkflowIR::toJson( state->def ) );
    document.insert( QLatin1String( "attempt" ), state->attempt );
    document.insert( QLatin1String( "finished" ), state->finished );
    document.insert( QLatin1String( "success" ), state->success );
    document.insert( QLatin1String( "updatedAt" ),
                     QDateTime::currentDateTimeUtc().toString( Qt::ISODateWithMs ) );

    QJsonArray nodes;
    for ( const NodeFact &node : state->def.nodes ) // document order, deterministic
    {
        const NodeStatusSnapshot &snapshot = state->statuses.value( node.nodeId );
        QJsonObject entry;
        entry.insert( QLatin1String( "nodeId" ), snapshot.nodeId );
        entry.insert( QLatin1String( "state" ), stateKey( snapshot.state ) );
        entry.insert( QLatin1String( "progress" ), static_cast<double>( snapshot.progress ) );
        entry.insert( QLatin1String( "errorMessage" ), snapshot.errorMessage );
        entry.insert( QLatin1String( "elapsedMs" ), snapshot.elapsedMs );
        entry.insert( QLatin1String( "artifact" ), snapshot.outputArtifactPath );
        entry.insert( QLatin1String( "artifactSize" ), snapshot.artifactSizeBytes );
        entry.insert( QLatin1String( "artifactMtimeMs" ), snapshot.artifactLastModifiedMs );
        entry.insert( QLatin1String( "artifactFingerprint" ), snapshot.artifactFingerprint );
        entry.insert( QLatin1String( "isCacheHit" ), snapshot.isCacheHit );
        entry.insert( QLatin1String( "signature" ), snapshot.lineageSignature );
        nodes.append( entry );
    }
    document.insert( QLatin1String( "nodes" ), nodes );

    const QString path = atomicWriteJson( state->checkpointPath, document, "d17_checkpoint.publish" );
    if ( !path.isEmpty() )
        emit checkpointPersisted( path );
    return !path.isEmpty();
}

bool PipelineRunCoordinator::resumeFromCheckpoint( const QString &checkpointFilePath, QString *outError )
{
    // Symmetric with startRun: a live run's queued completions must never
    // mutate a resumed run's state, so the whole body runs on the owner.
    const std::shared_ptr<RunState> state = adoptState();
    if ( !state )
    {
        if ( outError )
            *outError = QStringLiteral( "coordinator is being destroyed" );
        return false;
    }
    const QString pinnedCheckpointPath = QFileInfo( checkpointFilePath ).absoluteFilePath();
    return invokeOnCoordinatorThread(
        this, [&, state, pinnedCheckpointPath] {
            return resumeOnAffinity( state.get(), pinnedCheckpointPath, outError );
        } );
}

bool PipelineRunCoordinator::resumeOnAffinity( RunState *state, const QString &checkpointFilePath, QString *outError )
{
    auto fail = [outError]( const QString &message ) {
        if ( outError )
            *outError = message;
        return false;
    };

    // Symmetric with startRun: a live run's queued completions must never
    // mutate a resumed run's state.
    if ( !state->finished && !state->def.nodes.isEmpty() )
        return fail( QStringLiteral( "a run is already active on this coordinator" ) );

    // #1158: no stale-clear before the verification loop. Stale flags can
    // no longer exist (finalizeIfDone clears at terminal state; the idle
    // requestCancel hop clears its own phase-1 store), so a set flag here
    // is a LIVE cancel — the loop's checks abort on it and the commit
    // below refuses when it is set.

    QFile file( checkpointFilePath );
    if ( !file.open( QIODevice::ReadOnly ) )
        return fail( QStringLiteral( "cannot open checkpoint '%1'" ).arg( checkpointFilePath ) );
    // Bounded read (DECISIONS D5): a checkpoint is a small JSON sidecar —
    // anything past the shared cap is planted or corrupt and must not be
    // buffered unbounded. Read cap+1 rather than size-then-readAll so a file
    // growing between the two calls cannot bypass the bound.
    const QByteArray raw = file.read( kMaxCheckpointDocumentBytes + 1 );
    if ( raw.size() > kMaxCheckpointDocumentBytes )
        return fail( QStringLiteral( "checkpoint '%1' exceeds the %2-byte size cap" )
                         .arg( checkpointFilePath )
                         .arg( kMaxCheckpointDocumentBytes ) );
    const QJsonDocument doc = QJsonDocument::fromJson( raw );
    if ( doc.isNull() || !doc.object().value( QLatin1String( "workflow" ) ).isObject() )
        return fail( QStringLiteral( "checkpoint '%1' is not a valid document" ).arg( checkpointFilePath ) );

    const QJsonObject document = doc.object();
    // Envelope gate (DECISIONS D2): unknown kind or a version outside the
    // closed supported set is refused outright — a checkpoint this build did
    // not write must never be silently reinterpreted.
    if ( document.value( QLatin1String( "kind" ) ).toString() != kCheckpointKind )
        return fail( QStringLiteral( "checkpoint '%1' has unsupported kind '%2'" )
                         .arg( checkpointFilePath,
                               document.value( QLatin1String( "kind" ) ).toString() ) );
    const QString checkpointVersion = document.value( QLatin1String( "version" ) ).toString();
    if ( checkpointVersion != kCheckpointVersionLegacy
         && checkpointVersion != kCheckpointVersionCurrent )
        return fail( QStringLiteral( "checkpoint '%1' has unsupported version '%2'" )
                         .arg( checkpointFilePath, checkpointVersion ) );
    // runId is persisted into provenance artifacts; refuse ids that could not
    // safely name a file. Mirrors isValidRunId in workflow_run.cpp: bounded
    // length, no leading dot, [A-Za-z0-9._-] only (a leading '.' plus '..' is
    // the traversal vector — interior dots are legitimate filename chars).
    const QString runId = document.value( QLatin1String( "runId" ) ).toString();
    if ( runId.isEmpty() || runId.size() > 128 || runId.startsWith( QLatin1Char( '.' ) )
         || !runId.contains( QRegularExpression( QStringLiteral( "\\A[A-Za-z0-9._-]+\\z" ) ) ) )
        return fail( QStringLiteral( "checkpoint '%1' carries an unsafe runId '%2'" )
                         .arg( checkpointFilePath, runId ) );
    // R30-T04 (swarm #1955 P2-3): validate the attempt counter BEFORE the
    // commit — the later `+ 1` and int narrowing need a bounded input.
    const qint64 recordedAttempt = document.value( QLatin1String( "attempt" ) ).toInteger( 1 );
    if ( recordedAttempt < 1 || recordedAttempt > kMaxResumeAttempt )
        return fail( QStringLiteral( "checkpoint '%1' records an out-of-range resume attempt %2" )
                         .arg( checkpointFilePath ).arg( recordedAttempt ) );
    auto parsed = WorkflowIR::fromJson( document.value( QLatin1String( "workflow" ) ).toObject() );
    if ( !parsed.isSuccess() )
        return fail( QStringLiteral( "checkpoint workflow does not parse: %1" ).arg( parsed.error() ) );

    // The checkpoint's embedded workflow gets the SAME gate a fresh document
    // gets in startRun: semantic validity (dangling endpoints, in-degree)
    // plus acyclicity. Without this a mutated checkpoint whose edges form a
    // cycle or reference ghost nodes parses fine, returns true here, and then
    // deadlocks the resumed run — every cycle node keeps remainingParents > 0
    // forever, no completion signal ever fires.
    const WorkflowDocument resumedDef = parsed.value();
    QString semanticError;
    if ( !WorkflowIR::validateSemantics( resumedDef, &semanticError ) )
        return fail( QStringLiteral( "checkpoint workflow is not semantically valid: %1" )
                         .arg( semanticError ) );
    const DagAnalysisResult resumedDag = WorkflowDagAnalyzer::analyzeDag( resumedDef );
    if ( !resumedDag.isAcyclic )
        return fail( QStringLiteral( "checkpoint workflow is not acyclic: %1" )
                         .arg( resumedDag.errorMessage ) );

    // Validate node set + count BEFORE mutating m_state so a corrupt
    // checkpoint cannot wedge the coordinator as "already active" (#1078c).
    const QJsonArray nodes = document.value( QLatin1String( "nodes" ) ).toArray();
    QSet<QString> seenNodeIds;
    for ( const auto &value : nodes )
    {
        const QString nodeId = value.toObject().value( QLatin1String( "nodeId" ) ).toString();
        if ( !resumedDef.findNode( nodeId ) )
            return fail( QStringLiteral( "checkpoint references unknown node '%1'" ).arg( nodeId ) );
        seenNodeIds.insert( nodeId );
    }
    if ( seenNodeIds.size() != resumedDef.nodes.size() )
        return fail( QStringLiteral( "checkpoint is missing node statuses" ) );

    // Replay statuses into a LOCAL map — every remaining fail path (state
    // vocabulary) runs before m_state is touched, so a rejected checkpoint
    // leaves the coordinator reusable instead of half-loaded.
    const QMap<QString, QString> recomputed = WorkflowPlanOptimizer::computeLineageSignatures( resumedDef );
    const QString runDirectory = document.value( QLatin1String( "runDirectory" ) ).toString();
    // Fail closed: an empty or relative runDirectory cannot anchor the
    // ownership lock (a relative path would derive it from the resuming
    // process's cwd, so two processes could each believe they own the run)
    // nor the artifact containment checks below.
    if ( runDirectory.isEmpty() || QDir::isRelativePath( runDirectory ) )
        return fail( QStringLiteral( "checkpoint '%1' records a non-absolute run directory '%2'" )
                         .arg( checkpointFilePath, runDirectory ) );
    QString duplicateOutputError;
    if ( !validateUniqueNodeOutputs( resumedDef, QDir( runDirectory ).absolutePath(),
                                     &duplicateOutputError ) )
        return fail( duplicateOutputError );
    const QString canonicalRunDir = QDir( runDirectory ).canonicalPath();

    // Cross-process resume ownership (#727 parity): the checkpoint's runId is
    // the ownership handle. Two processes resuming the same document would
    // both execute the non-cached remainder and overwrite each other's
    // checkpoints; the second resume is refused while the first holds the
    // lock (Engine-2 holds the same primitive for the same reason). Acquired
    // BEFORE the artifact verification loop so a refused peer fails fast,
    // released when this run finalizes. Every fail path below runs before the
    // commit, so the local unique_ptr releases on any rejection.
    auto acquiredLock = std::make_unique<WorkflowRunLock>(
        WorkflowRunLock::lockPathForRun( QDir( runDirectory ).absolutePath(),
                                         runId.toStdString() ) );
    {
        QString heldByPid;
        const WorkflowRunLock::TryResult acquired = acquiredLock->tryAcquire( &heldByPid );
        if ( acquired == WorkflowRunLock::TryResult::HeldByLiveOwner )
            return fail( QStringLiteral( "checkpoint '%1' is owned by a live process (pid %2) — resume refused" )
                             .arg( checkpointFilePath,
                                   heldByPid.isEmpty() ? QStringLiteral( "?" ) : heldByPid ) );
        if ( acquired == WorkflowRunLock::TryResult::Error )
            return fail( QStringLiteral( "cannot lock checkpoint '%1' for resumption" )
                             .arg( checkpointFilePath ) );
    }

    QHash<QString, NodeStatusSnapshot> restored;
    restored.reserve( nodes.size() );
    for ( const auto &value : nodes )
    {
        const QJsonObject entry = value.toObject();
        const QString nodeId = entry.value( QLatin1String( "nodeId" ) ).toString();

        // A cancel requested while this (possibly whole-file) verification
        // pass runs aborts the resume before anything is dispatched — no
        // partial publish, no phantom run.
        if ( state->cancelRequested.load( std::memory_order_relaxed ) )
            return fail( QStringLiteral( "checkpoint '%1' verification cancelled" )
                             .arg( checkpointFilePath ) );

        NodeStatusSnapshot snapshot;
        snapshot.nodeId = nodeId;
        snapshot.errorMessage = entry.value( QLatin1String( "errorMessage" ) ).toString();
        snapshot.elapsedMs = entry.value( QLatin1String( "elapsedMs" ) ).toInteger();
        snapshot.outputArtifactPath = entry.value( QLatin1String( "artifact" ) ).toString();
        snapshot.progress = static_cast<float>( entry.value( QLatin1String( "progress" ) ).toDouble() );

        const QString recordedStateKey = entry.value( QLatin1String( "state" ) ).toString();
        const std::optional<ExecutionState> recorded = stateFromKey( recordedStateKey );
        if ( !recorded.has_value() )
            return fail( QStringLiteral( "checkpoint '%1' records unknown state '%2' for node '%3'" )
                             .arg( checkpointFilePath, recordedStateKey, nodeId ) );
        const QString recordedSignature = entry.value( QLatin1String( "signature" ) ).toString();
        const bool signatureMatches = recordedSignature == recomputed.value( nodeId );

        // A node becomes CacheHit iff ALL of: recorded state Succeeded,
        // lineage signature still matches, and the recorded artifact
        // re-verifies — exists, resolves inside the recorded run directory,
        // and matches size / mtime / content fingerprint. Anything less
        // reverts to Pending and recomputes: a tampered, moved, or foreign
        // artifact is never served (DECISIONS D3). The recorded fingerprint
        // TAG selects the verification algorithm, so legacy sha256fl records
        // keep the fast scheme and sha256full records get the whole-file
        // hash — mixed checkpoints need no migration. Checkpoints written
        // before format 1.1 carry no identity fields and degrade to a full
        // recompute — correct but cold.
        bool artifactVerified = false;
        if ( *recorded == ExecutionState::Succeeded && !snapshot.outputArtifactPath.isEmpty() )
        {
            const QFileInfo artifactInfo( snapshot.outputArtifactPath );
            const qint64 recordedSize = entry.value( QLatin1String( "artifactSize" ) ).toInteger( -1 );
            const qint64 recordedMtime = entry.value( QLatin1String( "artifactMtimeMs" ) ).toInteger( -1 );
            const QString recordedFingerprint =
                entry.value( QLatin1String( "artifactFingerprint" ) ).toString();
            const qint64 liveMtime =
                artifactInfo.fileTime( QFileDevice::FileModificationTime ).toMSecsSinceEpoch();
            bool hashCancelled = false;
            bool identityMatches = false;
            if ( artifactInfo.isFile() )
            {
                identityMatches =
                    verifyRecordedFingerprint( recordedFingerprint, snapshot.outputArtifactPath,
                                               artifactInfo.size(), &state->cancelRequested,
                                               &hashCancelled );
                if ( hashCancelled )
                    return fail( QStringLiteral( "checkpoint '%1' verification cancelled at node '%2'" )
                                     .arg( checkpointFilePath, nodeId ) );
            }
            artifactVerified =
                identityMatches
                && isContainedInDirectory( snapshot.outputArtifactPath, canonicalRunDir )
                && recordedSize >= 0 && recordedSize == artifactInfo.size() && recordedMtime >= 0
                && recordedMtime == liveMtime && !recordedFingerprint.isEmpty();
            if ( artifactVerified )
            {
                snapshot.artifactSizeBytes = artifactInfo.size();
                snapshot.artifactLastModifiedMs = liveMtime;
                snapshot.artifactFingerprint = recordedFingerprint;
            }
        }

        if ( *recorded == ExecutionState::Succeeded && artifactVerified && signatureMatches )
        {
            snapshot.state = ExecutionState::Succeeded;
            snapshot.isCacheHit = true;
        }
        else
        {
            // Recompute — Skipped re-derives at the frontier; Failed /
            // Cancelled / Running and unverifiable Succeeded all re-run.
            // Stale artifact path AND stale diagnostics are dropped: a
            // Pending node must not carry a previous attempt's error text
            // or progress into this run.
            snapshot.state = ExecutionState::Pending;
            snapshot.outputArtifactPath.clear();
            snapshot.errorMessage.clear();
            snapshot.progress = 0.0f;
            snapshot.elapsedMs = 0;
        }
        snapshot.lineageSignature = recomputed.value( nodeId );
        restored.insert( nodeId, snapshot );
    }
    if ( restored.size() != resumedDef.nodes.size() )
        return fail( QStringLiteral( "checkpoint is missing node statuses" ) );

    // #1158: a cancel that landed during verification must not be wiped by
    // the commit (the pre-fix clear swallowed it — already-dispatched nodes
    // then recorded Succeeded with full artifact identity and poisoned the
    // resume cache). Refuse the resume instead: nothing has run yet.
    if ( state->cancelRequested.load( std::memory_order_relaxed ) )
    {
        // The cancel is honored by this refusal — nothing started, so
        // consume it here rather than leaving it to poison the next resume
        // (finalizeIfDone early-returns on the already-terminal state and
        // would never clear it).
        state->cancelRequested.store( false, std::memory_order_relaxed );
        return fail( QStringLiteral( "resume cancelled before it started" ) );
    }

    // All validation passed — commit to run state in one step. The attempt
    // counter continues from the checkpoint so this resume's provenance file
    // does not overwrite the record of the attempt it reuses artifacts from.
    state->def = resumedDef;
    state->runDirectory = runDirectory;
    state->runId = runId;
    // Ownership transfers to the run state: the lock releases when this run
    // finalizes (finalizeIfDone), when a fresh startRun clears it, or when
    // the coordinator is destroyed.
    state->runLock = std::move( acquiredLock );
    // #1186: attempt-less v1.1 checkpoints must resume as attempt 2 (default
    // 1 + 1), not attempt 1 — otherwise provenance overwrites the original
    // attempt's canonical record under the same path. R30-T04: the value is
    // range-validated above (kMaxResumeAttempt), so +1 cannot overflow and
    // the int narrowing is exact.
    state->attempt = static_cast<int>( recordedAttempt ) + 1;
    state->checkpointPath = checkpointFilePath;
    state->finished = false;
    state->success = false;
    state->statuses = restored;
    state->remainingParents.clear();
    state->provenancePath.clear();

    // Second pass over the FULL status map (never the partially filled one):
    // count only parents that still need to RUN this round — CacheHit
    // (Succeeded) parents release their children immediately, otherwise a
    // fully-cached prefix would stall the resumed frontier. Document order
    // of the checkpoint array is irrelevant.
    // Iterate the stored document directly (state->def was assigned the
    // parsed checkpoint above): the msbuild/clang builds of this file also
    // reject the same-scope redefinition of `resumedDef` (C2373).
    for ( const NodeFact &node : state->def.nodes )
    {
        int parents = 0;
        for ( const EdgeFact &edge : state->def.edges )
        {
            if ( edge.targetNodeId != node.nodeId )
                continue;
            const NodeStatusSnapshot &parentSnapshot = state->statuses.value( edge.sourceNodeId );
            if ( parentSnapshot.state != ExecutionState::Succeeded )
                ++parents;
        }
        state->remainingParents.insert( node.nodeId, parents );
    }

    dispatchReadyNodes( state );
    finalizeIfDone( state );
    return true;
}

} // namespace sicnu::workflow
