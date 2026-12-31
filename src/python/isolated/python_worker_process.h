// src/python/isolated/python_worker_process.h
#pragma once

#include <QObject>
#include <QProcess>
#include <QString>

#include <QByteArray>

namespace sicnu::python::isolated
{

/// EN-23-F07 (ADR 0224, reading (a)): the 500 ms bounded start wait keeps the
/// synchronous contract (the GUI thread blocks for at most the bound); the
/// outcome of every attempt is recorded as a TYPED result instead of a bare
/// bool, so callers and tests can tell a refused spawn from a timed-out one.
enum class WorkerStartOutcome
{
  NotAttempted,
  Started,
  SpawnFailed,   ///< the executable refused to start (FailedToStart / other QProcess error)
  Timeout,       ///< the 500 ms bounded wait elapsed without a started signal
};

class PythonWorkerProcess : public QObject
{
  Q_OBJECT

  public:
    /// EN-23-F07: the bounded synchronous start wait. The worker start keeps
    /// this contract: the GUI thread blocks for at most this long.
    static constexpr int kStartWaitMs = 500;

    explicit PythonWorkerProcess( QObject *parent = nullptr );
    ~PythonWorkerProcess() override;

    bool startWorker( const QString &socketName, const QString &pythonPath = QString(), const QString &scriptPath = QString() );
    /// EN-23-F07: typed result of the last startWorker() attempt (with the
    /// QProcess error string for SpawnFailed/Timeout diagnostics).
    WorkerStartOutcome lastStartOutcome() const { return m_lastStartOutcome; }
    QString lastStartError() const { return m_lastStartError; }
    void stopWorker();
    /// Re-establish process signal connections after stopWorker()'s blanket
    /// disconnect, so a reused instance keeps crash detection (#523).
    void ensureSignalsConnected();

    bool isRunning() const;
    qint64 processId() const;
    QProcess::ProcessState state() const;

    /// Full worker stderr captured so far (bounded tail; diagnostics for
    /// crash classification). Never truncated within the cap.
    QByteArray capturedStderr() const;
    /// Classification axis of the last finished exit (worker_protocol error
    /// contract family): the raw exit code and whether Qt classified the
    /// death as a crash (CrashExit). Valid after workerFinished.
    int lastExitCode() const { return m_lastExitCode; }
    bool lastExitWasCrash() const { return m_lastExitWasCrash; }
    /// EN-23-F05: stdout bytes drained and discarded so far. A chatty
    /// plugin/library printing to stdout has no consumer — draining keeps the
    /// worker's pipe writable (no block) and the host memory bounded.
    qint64 discardedStdoutBytes() const { return m_discardedStdoutBytes; }

  signals:
    void workerStarted();
    void workerFinished( int exitCode, QProcess::ExitStatus exitStatus );
    void workerCrashed();

  private slots:
    void onProcessFinished( int exitCode, QProcess::ExitStatus exitStatus );
    void onProcessError( QProcess::ProcessError error );

  private:
    /// Best-effort kill of the worker's WHOLE process group (POSIX: the
    /// worker is spawned as its own group leader). TERM-ignoring workers
    /// that spawn grandchildren would otherwise leak them.
    void killProcessTree();
    /// Appends fresh stderr into the bounded tail buffer. A member slot (not
    /// a constructor lambda) so ensureSignalsConnected() can re-arm it after
    /// stopWorker()'s blanket disconnect — a reused instance would otherwise
    /// lose crash diagnostics permanently (#523 family, R5 residual of the
    /// #1353 "stderr re-arm" fix that shipped comment-only).
    void onReadyReadStderr();
    void drainStdout();

    QProcess *m_process = nullptr;
    QByteArray m_stderrBuffer;
    int m_lastExitCode = -1;
    bool m_lastExitWasCrash = false;
    qint64 m_discardedStdoutBytes = 0;
    WorkerStartOutcome m_lastStartOutcome = WorkerStartOutcome::NotAttempted;
    QString m_lastStartError;
};

} // namespace sicnu::python::isolated
