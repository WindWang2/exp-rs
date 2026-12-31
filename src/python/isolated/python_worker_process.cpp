// src/python/isolated/python_worker_process.cpp
#include "python_worker_process.h"

#include "sdk/exprs/external_process.h"

#include <QProcessEnvironment>

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>
#include <QDebug>

#if defined(Q_OS_UNIX)
#include <csignal>
#include <unistd.h>
#endif

namespace sicnu::python::isolated
{
namespace
{
// Bounded stderr tail: crash diagnostics stay readable without unbounded
// memory; within the cap the capture is lossless.
constexpr qint64 kStderrCapBytes = 1024 * 1024;
} // namespace

PythonWorkerProcess::PythonWorkerProcess( QObject *parent )
  : QObject( parent )
{
  m_process = new QProcess( this );
  connect( m_process, QOverload<int, QProcess::ExitStatus>::of( &QProcess::finished ),
           this, &PythonWorkerProcess::onProcessFinished );
  connect( m_process, &QProcess::errorOccurred, this, &PythonWorkerProcess::onProcessError );
  connect( m_process, &QProcess::readyReadStandardError, this, &PythonWorkerProcess::onReadyReadStderr );
  // EN-23-F05: drain-and-discard stdout. A plugin/library printing heavily to
  // stdout used to grow QProcess's internal buffer without bound (or block
  // the worker on a full pipe). stderr is the diagnostics channel with its
  // own bounded tail; stdout has no consumer, so it is counted and dropped.
  connect( m_process, &QProcess::readyReadStandardOutput, this, &PythonWorkerProcess::drainStdout );
#if defined(Q_OS_UNIX)
  // Own process group: lets stopWorker() sweep TERM-ignoring workers WITH
  // their grandchildren (see killProcessTree).
  m_process->setChildProcessModifier( [] { ::setpgid( 0, 0 ); } );
#endif
}

PythonWorkerProcess::~PythonWorkerProcess()
{
  stopWorker();
}

bool PythonWorkerProcess::startWorker( const QString &socketName, const QString &pythonPath, const QString &scriptPath )
{
  if ( isRunning() )
  {
    stopWorker();
  }

  QString pythonExec = pythonPath;
  if ( pythonExec.isEmpty() )
  {
    const QString envExec = qEnvironmentVariable( "SICNU_PYTHON_EXECUTABLE" );
    if ( !envExec.isEmpty() && QFileInfo::exists( envExec ) )
      pythonExec = envExec;
  }
  if ( pythonExec.isEmpty() )
  {
    const QString envExec = qEnvironmentVariable( "PYTHONEXECUTABLE" );
    if ( !envExec.isEmpty() && QFileInfo::exists( envExec ) )
      pythonExec = envExec;
  }
  if ( pythonExec.isEmpty() )
  {
    // Search for available python executable. On Windows python3 commonly
    // resolves to the Microsoft Store alias while python.exe is the real
    // interpreter; prefer the platform-native spelling there.
#ifdef Q_OS_WIN
    const QStringList execCandidates = { QStringLiteral( "python.exe" ), QStringLiteral( "python" ), QStringLiteral( "python3" ) };
#else
    const QStringList execCandidates = { QStringLiteral( "/usr/bin/python3" ), QStringLiteral( "python3" ), QStringLiteral( "python" ), QStringLiteral( "python.exe" ) };
#endif
    for ( const QString &cand : execCandidates )
    {
      // X-AG-02-F03: bare names must resolve through PATH only — a plain
      // exists() probe checks the CWD first, so a stray "python3" file in
      // the working directory would win over the real interpreter. Store
      // the RESOLVED absolute path so execution cannot be shadowed either.
      if ( QDir::isAbsolutePath( cand ) )
      {
        if ( QFileInfo::exists( cand ) )
        {
          pythonExec = cand;
          break;
        }
        continue;
      }
      const QString resolved = QStandardPaths::findExecutable( cand );
      if ( !resolved.isEmpty() )
      {
        pythonExec = resolved;
        break;
      }
    }
    if ( pythonExec.isEmpty() )
      pythonExec = QStringLiteral( "python3" );
  }

  QString workerScript = scriptPath;
  if ( workerScript.isEmpty() )
  {
    QString appDir = QCoreApplication::applicationDirPath();
    const QStringList scriptCandidates = {
      QDir( appDir ).filePath( QStringLiteral( "../src/python/scripts/worker_daemon.py" ) ),
      QDir( appDir ).filePath( QStringLiteral( "../../src/python/scripts/worker_daemon.py" ) ),
      QDir( appDir ).filePath( QStringLiteral( "../share/sicnu_geo_rs/scripts/worker_daemon.py" ) ),
      QDir( appDir ).filePath( QStringLiteral( "share/sicnu_geo_rs/scripts/worker_daemon.py" ) ),
      QDir( appDir ).filePath( QStringLiteral( "scripts/worker_daemon.py" ) ),
      QDir::current().filePath( QStringLiteral( "src/python/scripts/worker_daemon.py" ) )
    };
    for ( const QString &cand : scriptCandidates )
    {
      if ( QFileInfo::exists( cand ) )
      {
        workerScript = QFileInfo( cand ).canonicalFilePath();
        break;
      }
    }
    if ( workerScript.isEmpty() )
    {
      workerScript = QDir( appDir ).filePath( QStringLiteral( "scripts/worker_daemon.py" ) );
    }
  }

  QStringList args;
  args << workerScript << QStringLiteral( "--socket" ) << socketName;

  // #2838: the daemon executes managed script payloads — full inheritance
  // would hand them every credential the host carries. Whitelist baseline
  // plus documented non-credential runtime configuration; the deployment
  // opt-in for full inheritance is SICNU_WORKER_INHERIT_ENV=1 (parity with
  // the model-inference worker).
  {
    const QProcessEnvironment systemEnv = QProcessEnvironment::systemEnvironment();
    QProcessEnvironment env;
    if ( qEnvironmentVariableIntValue( "SICNU_WORKER_INHERIT_ENV" ) == 1 )
    {
      env = systemEnv;
    }
    else
    {
      for ( const auto &entry : exprs::baselineChildEnvironment() )
        env.insert( QString::fromStdString( entry.first ), QString::fromStdString( entry.second ) );
      for ( const QString &name : { QStringLiteral( "LD_LIBRARY_PATH" ),
                                    QStringLiteral( "HF_HOME" ), QStringLiteral( "TORCH_HOME" ),
                                    QStringLiteral( "HF_ENDPOINT" ),
                                    QStringLiteral( "CUDA_VISIBLE_DEVICES" ),
                                    // EN-24-F08: opt-in flag for the worker's
                                    // test-only ui.test_register_action surface.
                                    QStringLiteral( "SICNU_WORKER_TEST_UI" ) } )
      {
        if ( systemEnv.contains( name ) )
          env.insert( name, systemEnv.value( name ) );
      }
    }
    m_process->setProcessEnvironment( env );
  }

  ensureSignalsConnected();
  m_process->start( pythonExec, args );
  // EN-23-F07 (ADR 0224, reading (a)): the bounded synchronous wait is the
  // contract (GUI thread blocks at most kStartWaitMs); the attempt's outcome
  // is recorded typed so callers/tests distinguish a refused spawn from a
  // timed-out bound instead of parsing a bare bool.
  if ( !m_process->waitForStarted( kStartWaitMs ) )
  {
    m_lastStartError = m_process->errorString();
    m_lastStartOutcome = m_process->error() == QProcess::Timedout
                           ? WorkerStartOutcome::Timeout
                           : WorkerStartOutcome::SpawnFailed;
    qWarning() << "PythonWorkerProcess: Failed to start process" << pythonExec << args << m_lastStartError;
    return false;
  }

  m_lastStartError.clear();
  m_lastStartOutcome = WorkerStartOutcome::Started;
  emit workerStarted();
  return true;
}

void PythonWorkerProcess::stopWorker()
{
  if ( m_process && m_process->state() != QProcess::NotRunning )
  {
    m_process->disconnect();
    m_process->terminate();
    if ( !m_process->waitForFinished( 500 ) )
    {
      killProcessTree();
      m_process->kill();
      m_process->waitForFinished( 500 );
    }
    // NOTE: after a clean waitForFinished the child is gone and QProcess
    // reports pid 0, so a group sweep is impossible by that route — helpers
    // a cleanly-exiting worker leaves behind are the worker daemon's own
    // lifecycle concern. The effective sweep is the timeout branch above.
  }
}

void PythonWorkerProcess::killProcessTree()
{
#if defined(Q_OS_UNIX)
  const qint64 pid = m_process ? m_process->processId() : 0;
  if ( pid > 0 )
    ::kill( static_cast<pid_t>( -pid ), SIGKILL ); // negative pid = the group
#endif
}

void PythonWorkerProcess::drainStdout()
{
  m_discardedStdoutBytes += m_process->readAllStandardOutput().size();
}

void PythonWorkerProcess::ensureSignalsConnected()
{
  // stopWorker() blanket-disconnects the QProcess; a reused instance would
  // otherwise lose crash detection entirely (#523) — and, as the R5 residual
  // of #1353's comment-only "stderr re-arm" fix showed, also its bounded
  // stderr capture, which the crash reason depends on. Re-arm all three.
  connect( m_process, QOverload<int, QProcess::ExitStatus>::of( &QProcess::finished ),
           this, &PythonWorkerProcess::onProcessFinished, Qt::UniqueConnection );
  connect( m_process, &QProcess::errorOccurred, this, &PythonWorkerProcess::onProcessError, Qt::UniqueConnection );
  connect( m_process, &QProcess::readyReadStandardError, this, &PythonWorkerProcess::onReadyReadStderr, Qt::UniqueConnection );
  // EN-23-F05: re-arm the stdout drain too (see the constructor lambda).
  connect( m_process, &QProcess::readyReadStandardOutput, this, &PythonWorkerProcess::drainStdout, Qt::UniqueConnection );
}

bool PythonWorkerProcess::isRunning() const
{
  return m_process && m_process->state() == QProcess::Running;
}

qint64 PythonWorkerProcess::processId() const
{
  return m_process ? m_process->processId() : 0;
}

QProcess::ProcessState PythonWorkerProcess::state() const
{
  return m_process ? m_process->state() : QProcess::NotRunning;
}

void PythonWorkerProcess::onProcessFinished( int exitCode, QProcess::ExitStatus exitStatus )
{
  m_lastExitCode = exitCode;
  m_lastExitWasCrash = ( exitStatus == QProcess::CrashExit );
  if ( exitStatus == QProcess::CrashExit || ( exitCode != 0 && exitCode != 137 && exitCode != 15 && exitCode != 9 && exitCode != 1 ) )
  {
    emit workerCrashed();
  }
  emit workerFinished( exitCode, exitStatus );
}

QByteArray PythonWorkerProcess::capturedStderr() const
{
  return m_stderrBuffer;
}

void PythonWorkerProcess::onReadyReadStderr()
{
  if ( !m_process )
    return;
  m_stderrBuffer.append( m_process->readAllStandardError() );
  if ( m_stderrBuffer.size() > kStderrCapBytes )
    m_stderrBuffer.remove( 0, m_stderrBuffer.size() - kStderrCapBytes );
}

void PythonWorkerProcess::onProcessError( QProcess::ProcessError error )
{
  // A crash reports BOTH errorOccurred(Crashed) and finished(CrashExit).
  // workerCrashed is emitted only from onProcessFinished so the pool's
  // handleWorkerCrash runs exactly once per process death; re-emitting here
  // would restart the replacement worker a second time and orphan any
  // crash-recovery bookkeeping (ADR 0064 state recovery).
  Q_UNUSED( error )
}

} // namespace sicnu::python::isolated
