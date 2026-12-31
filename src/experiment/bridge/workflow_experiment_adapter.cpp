// workflow_experiment_adapter.cpp — see workflow_experiment_adapter.h.
#include "workflow_experiment_adapter.h"

#include "checkpoint_evidence.h"
#include "execution_event_conversion.h"

#include "workflow/workflow_checkpoint.h"
#include "workflow/workflow_definition.h"
#include "workflow/workflow_run.h"
#include "workflow/workflow_run_coordinator.h"
#include "workflow/workflow_run_lock.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QEvent>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QTemporaryFile>
#include <QThread>
#include <QtLogging>

#include <json/json.h>

namespace sicnu::experiment
{

// The WorkflowRun → ExecutionEvent projection (and its bounded jsoncpp →
// QJson helpers) lives in execution_event_conversion.cpp so every recording
// surface produces byte-identical evidence through the same code path.

// --- WorkflowExperimentMonitor -------------------------------------------------

WorkflowExperimentMonitor::WorkflowExperimentMonitor( workflow::WorkflowRunCoordinator &coordinator,
                                                      QObject *parent )
    : QObject( parent )
    , m_coordinator( coordinator )
{
}

WorkflowExperimentMonitor::~WorkflowExperimentMonitor()
{
    if ( m_connected )
        disconnect( &m_coordinator, nullptr, this, nullptr );
}

QString WorkflowExperimentMonitor::checkpointPathFor( const QString &runId ) const
{
    // Same file the coordinator writes (checkpointPathLocked) and the same
    // name WorkflowCheckpointManager archives under <dir>/history/.
    return m_coordinator.checkpointDirectory() + QDir::separator()
           + QStringLiteral( "checkpoint_%1.json" ).arg( runId );
}

bool WorkflowExperimentMonitor::prepare( const QString &experimentDbPath,
                                        const QString &experimentId,
                                        const QString &datasetDbPath, QString *error )
{
    Q_ASSERT( thread() == QThread::currentThread() );
    if ( experimentDbPath.isEmpty() || experimentId.isEmpty() )
    {
        if ( error )
            *error = QStringLiteral( "experiment db path and experiment id are required" );
        return false;
    }
    // One experiment db per monitor (same contract as enable()): a second
    // recording with a DIFFERENT path would silently record into the first
    // db — refuse BEFORE the caller dispatches the run.
    if ( !m_experimentDbPath.isEmpty() && m_experimentDbPath != experimentDbPath )
    {
        if ( error )
            *error = QStringLiteral( "monitor already bound to experiment db %1" )
                         .arg( m_experimentDbPath );
        return false;
    }
    // Writability probe WITHOUT side effects: enable() (the commit) opens
    // the store READWRITE|CREATE and writes the experiment row only after
    // the recorded run is dispatched, so the common refusals must be
    // decided here, before dispatch — a locked or read-only db file, a
    // missing or unwritable parent directory. Nothing is created and no
    // row is written: a pipeline rejected after prepare() leaves no
    // experiment artifacts behind (#1448).
    const QFileInfo dbInfo( experimentDbPath );
    if ( dbInfo.exists() )
    {
        if ( !dbInfo.isReadable() || !dbInfo.isWritable() )
        {
            if ( error )
                *error = QStringLiteral( "experiment db %1 is not readable+writable" )
                             .arg( experimentDbPath );
            return false;
        }
        // Permissions can lie (Windows ACLs, network shares) and a db
        // locked by another process only refuses at open: probe the real
        // handle and release it immediately. Opening for ReadWrite writes
        // nothing, so an existing sqlite file is untouched.
        QFile probe( experimentDbPath );
        if ( !probe.open( QIODevice::ReadWrite ) )
        {
            if ( error )
                *error = QStringLiteral( "experiment db %1 cannot be opened for writing: %2" )
                             .arg( experimentDbPath, probe.errorString() );
            return false;
        }
        probe.close();
    }
    else
    {
        const QDir parent = dbInfo.dir();
        if ( !parent.exists() )
        {
            if ( error )
                *error = QStringLiteral( "experiment db directory %1 does not exist" )
                             .arg( parent.absolutePath() );
            return false;
        }
        // Creating the db is part of enable()'s contract, but only on the
        // commit side: probe that the parent would accept the create with
        // a self-removing temporary file instead.
        QTemporaryFile createProbe(
            parent.filePath( QStringLiteral( "recording_probe_XXXXXX" ) ) );
        if ( !createProbe.open() )
        {
            if ( error )
                *error = QStringLiteral( "experiment db directory %1 is not writable: %2" )
                             .arg( parent.absolutePath(), createProbe.errorString() );
            return false;
        }
    }
    // The dataset db is verification-ONLY in enable(): a store that fails
    // to open disables pin verification and never refuses recording, so it
    // is deliberately not probed here.
    Q_UNUSED( datasetDbPath );
    return true;
}

bool WorkflowExperimentMonitor::enable( const QString &experimentDbPath,
                                        const QString &experimentId,
                                        const QString &experimentName,
                                        const QString &objective,
                                        const QString &datasetDbPath, QString *error )
{
    Q_ASSERT( thread() == QThread::currentThread() );
    if ( experimentDbPath.isEmpty() || experimentId.isEmpty() )
    {
        if ( error )
            *error = QStringLiteral( "experiment db path and experiment id are required" );
        return false;
    }
    // One experiment db per monitor: a second enable() with a DIFFERENT path
    // would silently record into the first db — refuse instead.
    if ( !m_experimentDbPath.isEmpty() && m_experimentDbPath != experimentDbPath )
    {
        if ( error )
            *error = QStringLiteral( "monitor already bound to experiment db %1" )
                         .arg( m_experimentDbPath );
        return false;
    }
    if ( !m_store.isOpen() && !m_store.open( experimentDbPath, error ) )
        return false;
    m_experimentDbPath = experimentDbPath;

    if ( !m_bridge )
        m_bridge = std::make_unique<ExperimentRunBridge>( m_store );

    if ( datasetDbPath.isEmpty() )
    {
        // An absent dataset db disables pin VERIFICATION for subsequent
        // submissions; it never keeps a stale store from an earlier call.
        m_datasetStore.reset();
    }
    else if ( !m_datasetStore )
    {
        m_datasetStore = std::make_unique<sicnu::dataset::DatasetStore>();
        if ( !m_datasetStore->open( datasetDbPath, error ) )
            m_datasetStore.reset();
    }

    m_bridge->setDatasetStore( m_datasetStore.get() );
    const auto ensured = m_bridge->ensureExperiment( experimentId, experimentName, objective );
    if ( !ensured )
    {
        if ( error )
            *error = ensured.diagnostics().isEmpty()
                         ? QStringLiteral( "failed without a diagnostic" )
                         : ensured.diagnostics().first().message;
        // EN-26-F13: an enable whose experiment upsert failed (disk full,
        // constraint, …) must not leave a half-bound monitor — the caller
        // legitimately retries with a different DB path, and the stale
        // open store/path binding would reject it with "already bound".
        m_bridge.reset();
        m_store.close();
        m_experimentDbPath.clear();
        return false;
    }

    if ( !m_connected )
    {
        // The coordinator emits with its internal mutex held: queued delivery
        // only (mirrors the governance mirror wiring in ProjectContext).
        connect( &m_coordinator, &workflow::WorkflowRunCoordinator::runStateChanged, this,
                 &WorkflowExperimentMonitor::onRunStateChanged, Qt::QueuedConnection );
        m_connected = true;
    }

    // Interrupted/stale reconciliation where supported (goal 8.0 §A): at
    // enable time, runs recorded non-terminal whose execution is provably
    // dead get their truthful close; live owners (this process or elsewhere)
    // are never touched. Bounded: only non-terminal records are inspected.
    reconcileStaleRuns();
    return true;
}

bool WorkflowExperimentMonitor::isEnabled() const
{
    return m_bridge && !m_bridge->targetExperiment().isEmpty();
}

void WorkflowExperimentMonitor::setWorkflowPins( const QString &workflowId, const RunPins &pins )
{
    if ( m_bridge )
        m_bridge->setWorkflowPins( workflowId, pins );
}

Result<QString> WorkflowExperimentMonitor::recordSubmission( const workflow::WorkflowRun &run,
                                                             const RunPins &pins )
{
    Q_ASSERT( thread() == QThread::currentThread() );
    if ( !m_bridge )
    {
        return Result<QString>::failure( Diagnostic{
            QStringLiteral( "experiment.bridge_no_target" ),
            QStringLiteral( "monitor is not enabled" ), DiagnosticSeverity::Error } );
    }
    const QString runId = QString::fromStdString( run.runId() );
    // Per-submission opt-in: only this run's lifecycle is recorded.
    m_enabledRefs.insert( runId );
    // Pins bind to THIS run before the start transition lands — immune to
    // queued-signal reordering or later submissions of the same workflow.
    if ( !pins.isEmpty() )
    {
        const auto attached = m_bridge->attachExecutionPins( runId, pins );
        if ( !attached )
            return Result<QString>::failure( attached.diagnostics() );
    }
    const ExecutionEvent event =
        workflowRunToExecutionEvent( run, QStringLiteral( "Running" ), 0, 0 );
    return m_bridge->handleExecutionEvent( event );
}

void WorkflowExperimentMonitor::optInResume( const QString &executionRef )
{
    Q_ASSERT( thread() == QThread::currentThread() );
    if ( !executionRef.isEmpty() )
        m_enabledRefs.insert( executionRef );
}

Result<QString> WorkflowExperimentMonitor::recordAggregateState(
    const workflow::WorkflowRun &run )
{
    Q_ASSERT( thread() == QThread::currentThread() );
    if ( !m_bridge )
    {
        return Result<QString>::failure( Diagnostic{
            QStringLiteral( "experiment.bridge_no_target" ),
            QStringLiteral( "monitor is not enabled" ), DiagnosticSeverity::Error } );
    }
    const QString runId = QString::fromStdString( run.runId() );
    if ( !m_enabledRefs.contains( runId ) )
    {
        return Result<QString>::failure( Diagnostic{
            QStringLiteral( "experiment.bridge_unknown_execution" ),
            QStringLiteral( "execution %1 was never enabled for recording" ).arg( runId ),
            DiagnosticSeverity::Error } );
    }
    const QString state = QString::fromStdString( workflowRunStateToString( run.state() ) );
    // Transitional states carry no experiment meaning: ignoring records
    // nothing and fabricates nothing (same rule as the signal path).
    if ( !bridgeExecutionStates().contains( state ) )
    {
        return Result<QString>::failure( Diagnostic{
            QStringLiteral( "experiment.bridge_invalid_event" ),
            QStringLiteral( "state %1 is transitional; nothing recorded" ).arg( state ),
            DiagnosticSeverity::Error } );
    }
    const ExecutionEvent event = workflowRunToExecutionEvent( run, state, 0, 0 );
    return m_bridge->handleExecutionEvent( event );
}

QVector<ExperimentRunBridge::StaleDecision> WorkflowExperimentMonitor::reconcileStaleRuns()
{
    QVector<ExperimentRunBridge::StaleDecision> decisions;
    if ( !m_bridge )
        return decisions;

    // Live executions = this process's tracked runs + any execution whose run
    // lock is held by a live process anywhere (cross-process protection — a
    // run owned elsewhere is never closed behind its owner's back).
    QSet<QString> live;
    for ( const auto &run : m_coordinator.runs() )
    {
        if ( run && !workflow::isTerminalRunState( run->state() ) )
            live.insert( QString::fromStdString( run->runId() ) );
    }

    decisions = m_bridge->reconcileStale( live, checkpointEvidenceLookup( m_coordinator ) );
    for ( const auto &decision : decisions )
    {
        qWarning( "experiment recording: stale reconciliation %s (%s): %s",
                  qUtf8Printable( decision.executionRef ), qUtf8Printable( decision.action ),
                  qUtf8Printable( decision.detail ) );
    }
    return decisions;
}

void WorkflowExperimentMonitor::flush()
{
    if ( !m_bridge )
        return;
    // Drain queued runStateChanged meta-calls targeted at THIS object without
    // spinning unrelated work (test/CLI shutdown paths may have no loop).
    QCoreApplication::sendPostedEvents( this, QEvent::MetaCall );
}

void WorkflowExperimentMonitor::onRunStateChanged( const QString &runId,
                                                   const QString &workflowId,
                                                   const QString &state, qint64 startedMs,
                                                   qint64 finishedMs )
{
    if ( !m_bridge )
        return;
    // Per-submission scope: submissions that never opted in are never
    // recorded (enabling the monitor is not consent for the whole process).
    if ( !m_enabledRefs.contains( runId ) )
        return;
    if ( !bridgeExecutionStates().contains( state ) )
        return; // transitional workflow state: no experiment meaning

    const long pipelineId = m_coordinator.pipelineIdForRun( runId.toStdString() );
    if ( pipelineId <= 0 && state == QStringLiteral( "Running" ) )
    {
        // An untracked Running event for an ENABLED ref is ambiguous: either
        // a resume-swap ghost or a real registration race. The checkpoint
        // disambiguates: real runs persist theirs BEFORE dispatch, ghosts
        // lose theirs at the resume swap. (Terminal/Interrupted events are
        // always recorded — startup recovery reconciles from disk, not from
        // the live map.)
        if ( !QFile::exists( checkpointPathFor( runId ) ) )
            return;
    }

    ExecutionEvent event;
    event.executionRef = runId;
    event.workflowId = workflowId;
    event.state = state;
    event.startedMs = startedMs;
    event.finishedMs = finishedMs;

    // Enrich from the authoritative run aggregate when it is still tracked
    // (terminal runs stay registered, so this answers for the whole story).
    if ( pipelineId > 0 )
    {
        if ( const auto run = m_coordinator.runForPipeline( pipelineId ) )
            event = workflowRunToExecutionEvent( *run, state, startedMs, finishedMs );
    }

    const auto recorded = m_bridge->handleExecutionEvent( event );
    if ( !recorded )
    {
        qWarning( "experiment recording: %s event for %s not recorded: %s",
                  qUtf8Printable( state ), qUtf8Printable( runId ),
                  qUtf8Printable( recorded.diagnostics().isEmpty()
                                      ? QStringLiteral( "failed without a diagnostic" )
                                      : recorded.diagnostics().first().message ) );
    }
}

} // namespace sicnu::experiment
