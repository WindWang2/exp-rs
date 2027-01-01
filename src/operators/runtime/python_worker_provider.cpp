// src/operators/runtime/python_worker_provider.cpp — Python worker provider
// (out-of-process QProcess speaking newline-delimited JSON).
#include "operators/runtime/python_worker_provider.h"

#include "operators/runtime/model_runtime.h"
#include "operators/runtime/provider_wire.h"
#include "sdk/exprs/path_policy.h"
#include "sdk/exprs/external_process.h"

#include <QElapsedTimer>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>
#include <QObject>
#include <QProcess>
#include <QRegularExpression>
#include <QStringList>
#include <QThread>

#include <exception>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <memory>
#include <mutex>
#include <stdexcept>

namespace sicnu::operators::runtime {

namespace {

/// One worker process per session. Weights stay wherever the worker keeps
/// them; the local artifact (digest anchor) is announced to the worker.
///
/// Sharing contract (#1056): the registry hands ONE shared session to any
/// number of TaskCenter threads. inferNamed serializes the whole
/// request/response exchange on m_inferMutex (the worker protocol is
/// strictly request/response per process); capabilities/health/
/// providerDetails are concurrent snapshots — m_negotiated under
/// m_stateMutex, m_loaded/m_cancelRequested/m_forwards/m_failures atomic.
/// The QProcess is created and used only on m_ioThread. Callers marshal
/// start/write/read/kill/stop with BlockingQueuedConnection. m_marshalMutex
/// is held across that wait so a nested QProcess event loop cannot queue a
/// second exchange. Lock order: caller m_marshalMutex, then on the io
/// thread m_inferMutex → m_stateMutex, never the reverse.
class PythonWorkerSession final : public IModelRuntime
{
  public:
    PythonWorkerSession( std::string interpreter, std::string workerScript,
                         std::string workingDir, std::string artifact, std::string digest,
                         int timeoutMs, int resolvedCudaIndex = -1, long maxBodyMb = 0 )
        : m_interpreter( std::move( interpreter ) )
        , m_workerScript( std::move( workerScript ) )
        , m_workingDir( std::move( workingDir ) )
        , m_artifact( std::move( artifact ) )
        , m_digest( std::move( digest ) )
        , m_timeoutMs( timeoutMs > 0 ? timeoutMs : 30000 )
        , m_resolvedCudaIndex( resolvedCudaIndex )
        , m_maxReadBytes( maxBodyMb > 0 ? static_cast<qint64>( maxBodyMb ) * 1024 * 1024
                                        : static_cast<qint64>( 256 ) * 1024 * 1024 )
    {
      m_ioThread = std::make_unique<QThread>();
      m_ioThread->setObjectName( QStringLiteral( "sicnu-python-worker" ) );
      m_ioThread->start();
      // QThread::start() is void. A failed create leaves isRunning() false;
      // do not BlockingQueuedConnection onto a thread that never started.
      if ( !m_ioThread->isRunning() )
      {
        m_ioThread.reset();
        return;
      }
      m_ioContext = new QObject;
      m_ioContext->moveToThread( m_ioThread.get() );
    }

    ~PythonWorkerSession() override
    {
      stopWorker();
      if ( !m_ioThread )
        return;
      if ( m_ioThread->isRunning() && QThread::currentThread() != m_ioThread.get() )
      {
        // Delete the context on the io thread (finished is emitted there).
        if ( m_ioContext )
        {
          QObject *ctx = m_ioContext;
          m_ioContext = nullptr;
          QObject::connect( m_ioThread.get(), &QThread::finished, m_ioThread.get(),
                            [ ctx ] { delete ctx; }, Qt::DirectConnection );
        }
        m_ioThread->quit();
        m_ioThread->wait();
      }
      else if ( QThread::currentThread() == m_ioThread.get() )
      {
        delete m_ioContext;
        m_ioContext = nullptr;
        m_ioThread->quit();
      }
      else
      {
        delete m_ioContext;
        m_ioContext = nullptr;
      }
    }

    bool startWorker( std::string *errorMessage )
    {
      if ( QThread::currentThread() != m_ioThread.get() )
      {
        if ( !m_ioThread || !m_ioThread->isRunning() || !m_ioContext )
        {
          if ( errorMessage )
            *errorMessage = "python worker io thread failed to start";
          return false;
        }
        bool ok = false;
        std::exception_ptr failure;
        std::lock_guard<std::mutex> gate( m_marshalMutex );
        const bool invoked = QMetaObject::invokeMethod(
          m_ioContext,
          [ & ] {
            try
            {
              ok = startWorker( errorMessage );
            }
            catch ( ... )
            {
              failure = std::current_exception();
            }
          },
          Qt::BlockingQueuedConnection );
        if ( !invoked )
        {
          if ( errorMessage )
            *errorMessage = "python worker io thread rejected startup";
          return false;
        }
        if ( failure )
          std::rethrow_exception( failure );
        return ok;
      }
      const QFileInfo scriptInfo( QString::fromStdString( m_workerScript ) );
      if ( !scriptInfo.exists() || !scriptInfo.isFile() )
      {
        if ( errorMessage )
          *errorMessage = "python worker script not found: " + m_workerScript;
        return false;
      }
      m_stdoutCarry.clear();
      m_process = std::make_unique<QProcess>();
      if ( !m_workingDir.empty() )
        m_process->setWorkingDirectory( QString::fromStdString( m_workingDir ) );
      // #2838: the worker loads third-party model artifacts and runs them in
      //-process — full inheritance would hand it every credential the host
      // carries. Start from the ExternalProcess whitelist baseline and pass
      // through documented NON-CREDENTIAL runtime configuration only.
      // SICNU_WORKER_INHERIT_ENV=1 is the explicit deployment opt-in for
      // environments whose inference stacks genuinely need host variables
      // (custom credential injection for hub clients, proprietary runtimes).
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
                                      QStringLiteral( "HF_ENDPOINT" ) } )
        {
          if ( systemEnv.contains( name ) )
            env.insert( name, systemEnv.value( name ) );
        }
        if ( systemEnv.contains( QStringLiteral( "CUDA_VISIBLE_DEVICES" ) ) )
          env.insert( QStringLiteral( "CUDA_VISIBLE_DEVICES" ),
                      systemEnv.value( QStringLiteral( "CUDA_VISIBLE_DEVICES" ) ) );
      }
      // Platform 9.0 (M1): the worker sees EXACTLY the device the registry's
      // resolution picked — CUDA_VISIBLE_DEVICES renumbers it to 0 inside the
      // process, so a worker that asks ORT for cuda:0 cannot land on another
      // card. CPU-resolved sessions leave the environment untouched. An
      // INHERITED mask (deployment-side device restriction) is respected and
      // never clobbered — the worker keeps the deployment's visibility.
      if ( m_resolvedCudaIndex >= 0
           && !systemEnv.contains( QStringLiteral( "CUDA_VISIBLE_DEVICES" ) ) )
      {
        env.insert( QStringLiteral( "CUDA_VISIBLE_DEVICES" ),
                    QString::number( m_resolvedCudaIndex ) );
      }
      m_process->setProcessEnvironment( env );
      m_process->setProgram( QString::fromStdString( m_interpreter ) );
      m_process->setArguments( { QString::fromStdString( m_workerScript ) } );
      m_process->start();
      if ( !m_process->waitForStarted( 10000 ) )
      {
        if ( errorMessage )
          *errorMessage = "failed to start python worker ('" + m_interpreter + " "
                            + m_workerScript + "'): " + m_process->errorString().toStdString();
        stopWorker();
        return false;
      }
      // Handshake: one ready line within the timeout (an oversized or
      // unparseable line fails the handshake exactly like a timeout — the
      // document is meaningless either way).
      QJsonObject ready;
      if ( readLine( ready, m_timeoutMs ) != ReadOutcome::Ok )
      {
        if ( errorMessage )
          *errorMessage = "python worker did not report ready (timed out or exited); "
                          "stderr: " + drainStderr();
        stopWorker();
        return false;
      }
      try
      {
        checkWireProtocol( ready );
      }
      catch ( const std::exception &e )
      {
        if ( errorMessage )
          *errorMessage = e.what();
        stopWorker();
        return false;
      }
      if ( ready.value( QStringLiteral( "event" ) ).toString()
           != QStringLiteral( "ready" ) )
      {
        if ( errorMessage )
          *errorMessage = "python worker handshake failed (expected event=ready)";
        stopWorker();
        return false;
      }
      // Platform 8.0 WP-F capability negotiation: the worker MAY declare its
      // surface in the ready event; declared values replace the historical
      // defaults so consumers negotiate against what THIS worker actually
      // supports (unknown fields keep defaults; lying is the worker's bug).
      // Reset first: a RESTARTED worker must not inherit the dead process's
      // declarations when it declares nothing itself.
      // #1056: capabilities()/providerDetails() snapshot m_negotiated from
      // other threads — publish/reset it under m_stateMutex so a concurrent
      // restart inside inferNamed cannot tear the JSON object.
      {
        std::lock_guard<std::mutex> stateLock( m_stateMutex );
        m_negotiated = QJsonObject();
      }
      const QJsonObject negotiated = ready.value( QStringLiteral( "capabilities" ) ).toObject();
      if ( !negotiated.isEmpty() )
      {
        std::lock_guard<std::mutex> stateLock( m_stateMutex );
        m_negotiated = negotiated;
      }
      m_loaded.store( true, std::memory_order_release );
      return true;
    }

    std::string framework() const override { return "python"; }
    std::string backendName() const override { return "python_worker"; }
    std::string deviceName() const override { return m_interpreter; }
    std::string artifactPath() const override { return m_artifact; }

    std::vector<NamedTensor> inferNamed( const std::vector<NamedTensor> &inputs,
                                         const std::vector<std::string> &outputNames ) override
    {
      if ( QThread::currentThread() != m_ioThread.get() )
      {
        if ( !m_ioThread || !m_ioThread->isRunning() || !m_ioContext )
          throw std::runtime_error( "python worker io thread failed to start" );
        std::vector<NamedTensor> result;
        std::exception_ptr failure;
        std::lock_guard<std::mutex> gate( m_marshalMutex );
        const bool invoked = QMetaObject::invokeMethod(
          m_ioContext,
          [ & ] {
            try
            {
              result = inferOnIo( inputs, outputNames );
            }
            catch ( ... )
            {
              failure = std::current_exception();
            }
          },
          Qt::BlockingQueuedConnection );
        if ( !invoked )
          throw std::runtime_error( "python worker io thread rejected the forward" );
        if ( failure )
          std::rethrow_exception( failure );
        return result;
      }
      return inferOnIo( inputs, outputNames );
    }

    std::vector<NamedTensor> inferOnIo( const std::vector<NamedTensor> &inputs,
                                        const std::vector<std::string> &outputNames )
    {
      // The registry hands the same shared session to any thread; the worker
      // protocol is strictly request/response per process — serialize the
      // whole exchange like the ORT provider serializes Run. The lock is
      // taken on the io thread; callers hold m_marshalMutex across the
      // marshal so this cannot re-enter from a nested QProcess wait.
      std::lock_guard<std::mutex> lock( m_inferMutex );
      // The for-good death is checked BEFORE the loaded guard: a stopped
      // worker leaves !m_process, and without this the exhaustion would
      // surface as the misleading "runtime session is not loaded"
      // (NotLoaded) instead of the typed ProviderCrash the taxonomy
      // demands — external-provider death beats session-state checks.
      if ( m_permanentlyDead.load( std::memory_order_acquire ) )
        throw std::runtime_error( "provider crashed: python worker crashed and the "
                                  "session restart budget is exhausted" );
      if ( !m_loaded.load( std::memory_order_acquire ) || !m_process )
        throw std::runtime_error( "runtime session is not loaded" );
      if ( m_cancelRequested.load( std::memory_order_relaxed ) )
        throw std::runtime_error( "inference canceled before the forward pass" );

      // Platform 8.0 WP-F bounded restart: a worker that DIED mid-exchange
      // (crash between two forwards) gets ONE respawn + replay for the whole
      // SESSION lifetime — never a loop. An exhausted restart budget, or a
      // restart that fails to hand-shake, surfaces as a typed provider-crash
      // diagnostic. The request document is deterministic, so replaying it
      // is safe.
      const QJsonObject request = encodeInferRequest( inputs, outputNames, m_artifact, m_digest );
      for ( int attempt = 0; attempt < 2; ++attempt )
      {
        if ( attempt > 0 )
        {
          if ( m_restartsLeft <= 0 )
          {
            // Mark the session dead-for-good: the registry recycles the
            // cached session on the next acquire instead of handing out a
            // corpse whose every forward throws.
            m_permanentlyDead.store( true, std::memory_order_release );
            stopWorker();
            recordFailure( "worker crashed and the session restart budget is exhausted" );
            throw std::runtime_error( "provider crashed: python worker crashed and the "
                                      "session restart budget is exhausted" );
          }
          --m_restartsLeft;
          stopWorker();
          std::string restartError;
          if ( !startWorker( &restartError ) )
          {
            m_permanentlyDead.store( true, std::memory_order_release );
            recordFailure( "worker crashed and the restart failed: " + restartError );
            throw std::runtime_error( "provider crashed: python worker crashed and the "
                                      "restart failed: " + restartError );
          }
          recordFailure( "worker crashed mid-run; restarted and replayed the forward" );
        }
        const QByteArray line = QJsonDocument( request ).toJson( QJsonDocument::Compact ) + '\n';
        m_process->write( line );
        // waitForBytesWritten() reports PROGRESS, not completion (Qt: "a
        // payload of buffered data was written"). With the worker's stdin pipe
        // full the first pipe-sized chunk already satisfies it, so the R18-B
        // write-deadline branch below never ran: a worker that stopped
        // draining stdin surfaced as a plain read timeout instead (observed on
        // Qt 6.12: true after 0 ms with 5 MiB still pending). Drain the whole
        // request inside ONE overall deadline.
        QElapsedTimer writeClock;
        writeClock.start();
        bool writeTimedOut = false;
        while ( m_process->bytesToWrite() > 0 )
        {
          const qint64 remaining = m_timeoutMs - writeClock.elapsed();
          if ( remaining <= 0 || !m_process->waitForBytesWritten( static_cast<int>( remaining ) ) )
          {
            writeTimedOut = true;
            break;
          }
        }
        if ( writeTimedOut )
        {
          // Only a DEAD worker is restartable — a live-but-stuck worker is a
          // hang, and replaying into it could double-execute the forward.
          // A closing worker's stdin can report EPIPE before QProcess has
          // processed its exit. Allow that notification to settle on write
          // errors, preserving the original deadline for a blocked write.
          if ( attempt == 0 && m_process->state() == QProcess::Running
               && m_process->error() == QProcess::WriteError )
            m_process->waitForFinished( std::min( 500, m_timeoutMs ) );
          if ( attempt == 0 && m_process->state() != QProcess::Running )
            continue; // dead worker → the bounded restart above
          // R18-B: a LIVE worker that missed the write deadline fails the
          // session closed, exactly like the oversized/malformed/read-timeout
          // branches below. The (possibly partial) request line is still in
          // the pipe: the worker will eventually drain and answer it, and the
          // protocol has no request correlation — that stale answer would be
          // served to the NEXT request on this shared session. Stop the
          // worker so the stream dies with it, and mark the session dead for
          // good (a stopped worker is not restartable mid-request).
          recordFailure( "python worker stopped accepting requests (write deadline, broken "
                         "pipe); stderr: "
                         + drainStderr() );
          m_permanentlyDead.store( true, std::memory_order_release );
          stopWorker();
          throw std::runtime_error( "python worker stopped accepting requests (write deadline, "
                                    "broken pipe)" );
        }

        QJsonObject response;
        const ReadOutcome outcome = readLine( response, m_timeoutMs );
        if ( outcome != ReadOutcome::Ok )
        {
          if ( outcome == ReadOutcome::Oversized )
          {
            // The worker is alive but its answer blew the same max_body_mb
            // guard the HTTP transport enforces — fail the forward with the
            // shared output-invalid classification (no truncation into the
            // parser, no replay: the request would produce the same
            // oversized answer). The worker is stopped because the exchange
            // is left mid-stream; an abandoned tail must never be served to
            // the next request (stopWorker drops m_stdoutCarry with the process).
            recordFailure( "python worker response exceeds the runtime.provider.max_body_mb "
                           "guard (output invalid); stderr: " + drainStderr() );
            m_permanentlyDead.store( true, std::memory_order_release );
            stopWorker();
            throw std::runtime_error( "python worker response exceeds the "
                                      "runtime.provider.max_body_mb guard (output invalid)" );
          }
          if ( outcome == ReadOutcome::Malformed )
          {
            // A complete line arrived but is not a JSON object. When the
            // worker is still ALIVE the wire stream is unusable — classify
            // as an output failure, not a crash (the previous catch-all
            // misreported garbage answers as "exited unexpectedly"), and do
            // not replay into an alive worker. Bytes after the newline stay
            // in m_stdoutCarry so a later read stays aligned; stopWorker
            // clears that carry when the process is replaced. Stop
            // the worker fail-closed, like the oversized branch. A DEAD
            // worker, however, means it crashed mid-line: the trailing
            // newline-terminated fragment is leak output of the crash
            // (traceback tail, partial flush), not evidence about the
            // stream — route to the bounded crash restart below, which
            // re-handshakes from byte zero (#1384). The line landing and
            // the exit being observable are separate notifications, so give
            // death a brief settlement window before classifying.
            if ( attempt == 0 )
            {
              if ( m_process->state() == QProcess::Running )
                m_process->waitForFinished( 500 );
              if ( m_process->state() != QProcess::Running )
                continue; // crash-mid-line → restart + replay
            }
            recordFailure( "python worker sent a malformed response (output invalid); stderr: "
                           + drainStderr() );
            m_permanentlyDead.store( true, std::memory_order_release );
            stopWorker();
            throw std::runtime_error( "python worker sent a malformed response (output invalid)" );
          }
          // One snapshot: NotRunning/Starting is an exit (restart, or a
          // replay crash that retires the session). Running is the deadline.
          // Every Failed outcome is one of those two — there is no third
          // "exited unexpectedly" path that would leave a zombie session.
          const QProcess::ProcessState processState = m_process->state();
          if ( attempt == 0 && processState != QProcess::Running )
            continue; // worker EXITED (crash) → restart + replay
          // A crash on the REPLAY attempt exhausts the restart budget: the
          // session is permanently dead (health must not report it usable and
          // the registry must be able to recycle it), never a plain "exited
          // unexpectedly" that leaves a zombie session advertised (#2159).
          if ( processState != QProcess::Running )
          {
            recordFailure( "python worker crashed during the replay (restart budget "
                           "exhausted); stderr: " + drainStderr() );
            m_permanentlyDead.store( true, std::memory_order_release );
            stopWorker();
            throw std::runtime_error( "python worker crashed during the replay "
                                      "(restart budget exhausted)" );
          }
          // Failed with the worker still RUNNING is the DEADLINE, not a
          // crash: classifyInferenceError keys on the message, and
          // "exited unexpectedly" reads ProviderCrash — the live-but-slow
          // case is the Timeout taxonomy the message below pins.
          recordFailure( "python worker did not answer within "
                         + std::to_string( m_timeoutMs ) + " ms (timed out); stderr: "
                         + drainStderr() );
          // The worker is alive and will STILL answer, late: the protocol
          // has no request correlation, so that stale line would be served
          // to the NEXT request on this shared session (outputs of one
          // tile attributed to another — the desync the malformed/oversized
          // branches above refuse). Stop the worker so the stream dies with
          // it. Mark the session dead FOR GOOD (like those branches): a
          // stopped worker is not restartable mid-request — without the
          // flag the next request would fail as "not loaded" forever and
          // the registry (which only recycles on permanentlyUnavailable())
          // could never recycle this session.
          m_permanentlyDead.store( true, std::memory_order_release );
          stopWorker();
          throw std::runtime_error( "python worker did not answer within "
                                    + std::to_string( m_timeoutMs )
                                    + " ms (timed out)" );
        }
        if ( response.contains( QStringLiteral( "error" ) ) )
        {
          const std::string error =
            response.value( QStringLiteral( "error" ) ).toString().toStdString();
          recordFailure( error );
          throw std::runtime_error( error );
        }
        try
        {
          auto outputs = decodeInferOutputs( response.value( QStringLiteral( "outputs" ) ).toArray() );
          m_forwards.fetch_add( 1, std::memory_order_relaxed );
          return outputs;
        }
        catch ( const std::exception &e )
        {
          recordFailure( e.what() );
          throw;
        }
      }
      throw std::runtime_error( "provider crashed: python worker exchange failed (unreachable)" );
    }

    bool supportsMultiInput() const override
    {
      // Platform 8.0 WP-F: the handshake-negotiated capability is
      // authoritative. A worker that declared multi_input:false used to keep
      // claiming the historical seam here, so the engine's capability
      // preflight (R15-C C05/B3) let multi-input manifests through and the
      // request failed on the wire instead. The two seams now agree.
      std::lock_guard<std::mutex> stateLock( m_stateMutex );
      if ( m_negotiated.contains( QStringLiteral( "multi_input" ) ) )
        return m_negotiated.value( QStringLiteral( "multi_input" ) ).toBool( true );
      return true;
    }

    /// Historical cv::Mat fast path (bridges through the named surface).
    cv::Mat infer( const cv::Mat &nchwBlob ) override
    {
      auto outs =
        inferNamed( { NamedTensor{ std::string(), TensorBlob::fromMat( nchwBlob ) } }, {} );
      if ( outs.empty() || outs.front().second.rank() != 4 )
        throw std::runtime_error( "worker output is not rank-4 (the cv::Mat path carries "
                                  "rank-4; use inferNamed)" );
      return outs.front().second.toMat();
    }

    ProviderCapabilities capabilities() const override
    {
      ProviderCapabilities caps;
      caps.multiInput = true;
      caps.namedBind = true;
      caps.maxRank = 6;
      caps.batch = true;
      caps.cancelInForward = false;
      caps.inputDtypes = { "float32", "float64", "int32", "int64", "uint8", "int8" };
      caps.outputDtypes = { "float32", "float64", "int32", "int64", "uint8", "int8" };
      // Platform 8.0 WP-F: worker-declared capabilities override the defaults
      // (handshake negotiation; unknown/absent fields keep the defaults).
      // #1056: work on a COPY taken under m_stateMutex — this method runs on
      // foreign threads concurrently with a restart that rewrites the
      // negotiated block.
      QJsonObject negotiated;
      {
        std::lock_guard<std::mutex> stateLock( m_stateMutex );
        negotiated = m_negotiated;
      }
      if ( !negotiated.isEmpty() )
      {
        const int maxRank = negotiated.value( QStringLiteral( "max_rank" ) ).toInt( caps.maxRank );
        if ( maxRank >= 1 && maxRank <= 8 )
          caps.maxRank = maxRank;
        const bool multiInput =
          negotiated.value( QStringLiteral( "multi_input" ) ).toBool( caps.multiInput );
        caps.multiInput = multiInput;
        const auto dtypeList = [ & ]( const char *key, std::vector<std::string> *out ) {
          const QJsonArray arr = negotiated.value( key ).toArray();
          if ( !arr.isEmpty() )
          {
            out->clear();
            for ( const auto &v : arr )
              out->push_back( v.toString().toStdString() );
          }
        };
        dtypeList( "input_dtypes", &caps.inputDtypes );
        dtypeList( "output_dtypes", &caps.outputDtypes );
      }
      return caps;
    }

    void requestCancel() override { m_cancelRequested.store( true, std::memory_order_relaxed ); }
    void clearCancel() override { m_cancelRequested.store( false, std::memory_order_relaxed ); }

    SessionHealth health() const override
    {
      SessionHealth health;
      health.ok = m_loaded.load( std::memory_order_acquire )
                    && !m_cancelRequested.load( std::memory_order_relaxed );
      health.forwardsCompleted = m_forwards.load( std::memory_order_relaxed );
      health.failures = m_failures.load( std::memory_order_relaxed );
      std::lock_guard<std::mutex> lock( m_healthMutex );
      health.lastError = m_lastError;
      return health;
    }

    // Track 13 crash recovery: true only on the FOR-GOOD death paths (the
    // restart budget exhausted, a restart that failed to hand-shake, and the
    // oversized-response stop — none of which anything can ever come back
    // from). A deliberately explicit flag, never derived from
    // m_loaded/restartsLeft: during a LEGAL restart the worker is
    // transiently stopped, and the registry must not recycle a session that
    // is about to become healthy again.
    bool permanentlyUnavailable() const override
    {
      return m_permanentlyDead.load( std::memory_order_acquire );
    }

    SessionMemoryEstimate memoryEstimate() const override
    {
      SessionMemoryEstimate estimate;
      const QFileInfo info( QString::fromStdString( m_artifact ) );
      if ( info.exists() && info.isFile() )
        estimate.weightsMb = static_cast<int>( ( info.size() + ( 1 << 20 ) - 1 ) >> 20 );
      return estimate;
    }

    ProviderRuntimeDetails providerDetails() const override
    {
      // Platform 9.0 (M1): the worker may declare its execution providers and
      // runtime version in the handshake capabilities block; when it does not,
      // the resolved device still tells the truth about what was requested.
      ProviderRuntimeDetails details;
      // Honesty contract (model_runtime.h): report only what the WORKER
      // declared in its handshake — a resolved CUDA index is a request, not
      // evidence of the EP the worker actually engaged.
      // #1056: negotiated snapshot under m_stateMutex (see capabilities()).
      QJsonObject negotiated;
      {
        std::lock_guard<std::mutex> stateLock( m_stateMutex );
        negotiated = m_negotiated;
      }
      const QStringList providers =
        negotiated.value( QStringLiteral( "providers" ) ).toVariant().toStringList();
      if ( !providers.isEmpty() )
        details.executionProvider = providers.join( QStringLiteral( "," ) ).toStdString();
      details.runtimeVersion =
        negotiated.value( QStringLiteral( "runtime_version" ) ).toString().toStdString();
      return details;
    }

  private:
    /// Outcome of reading one wire document.
    enum class ReadOutcome
    {
      Ok,
      Failed,    // timeout or worker exit; the document is meaningless
      Oversized, // response exceeded the max_body_mb read guard
      Malformed  // a complete line arrived but is not a JSON object — a
                 // wire-protocol violation (alive worker, unusable stream)
    };

    /// Reads ONE newline-terminated JSON document. Failed on timeout or
    /// worker exit; Oversized once the accumulated bytes pass the same
    /// runtime.provider.max_body_mb guard the HTTP transport enforces —
    /// a worker streaming an unbounded stdout must hit a typed failure,
    /// never silently truncate (or OOM the host while the timeout runs).
    /// Malformed when a complete line arrives but does not parse as a JSON
    /// object — kept apart from Failed so an ALIVE worker that answers
    /// garbage is never misreported as "exited unexpectedly". Bytes after
    /// that newline stay in m_stdoutCarry; an alive worker is still stopped
    /// rather than replayed on the same process.
    ReadOutcome readLine( QJsonObject &document, int timeoutMs )
    {
      // Bytes after a previous line's newline were already pulled from the
      // pipe. Dropping them desynchronizes the next response.
      QByteArray line = std::move( m_stdoutCarry );
      m_stdoutCarry.clear();
      // R35-T02 (WP01): the deadline bounds the WHOLE frame exchange. Two
      // pre-fix gaps: (a) it was only checked on the no-data path, so a
      // worker trickling newline-free bytes faster than the 100 ms poll
      // window bypassed it until the max_body_mb cap; (b) it was wall-clock
      // time, which a clock step (NTP) could stretch. QElapsedTimer is
      // monotonic, is checked on EVERY iteration, and its remaining time
      // bounds each wait — a frame that is still incomplete when time runs
      // out fails, while a legal slow frame completing inside the deadline
      // still succeeds (partial-frame semantics preserved).
      QElapsedTimer clock;
      clock.start();
      while ( !line.contains( '\n' ) )
      {
        // Platform 10.0 security audit: drain stderr on the same cadence and
        // keep only a bounded tail — a worker spamming stderr must not grow
        // QProcess-internal buffers without bound while a stdout exchange
        // waits (the stdout side is already bounded by max_body_mb).
        drainStderr();
        const qint64 remainingMs = static_cast<qint64>( timeoutMs ) - clock.elapsed();
        if ( remainingMs <= 0 )
          return ReadOutcome::Failed;
        if ( m_process->bytesAvailable() > 0
             || m_process->waitForReadyRead(
                  static_cast<int>( std::min<qint64>( 100, remainingMs ) ) ) )
        {
          line += m_process->readAll();
          if ( static_cast<qint64>( line.size() ) > m_maxReadBytes )
            return ReadOutcome::Oversized;
          continue;
        }
        if ( m_process->state() != QProcess::Running )
          return ReadOutcome::Failed;
      }
      const int newline = line.indexOf( '\n' );
      m_stdoutCarry = line.mid( newline + 1 );
      QJsonParseError parseError{};
      const QJsonDocument doc =
        QJsonDocument::fromJson( line.left( newline ), &parseError );
      if ( parseError.error != QJsonParseError::NoError || !doc.isObject() )
        return ReadOutcome::Malformed;
      document = doc.object();
      return ReadOutcome::Ok;
    }

    /// Bounded stderr drain: QProcess-internal stderr buffers are drained on
    /// every poll and only the LAST m_maxStderrBytes bytes are kept (with an
    /// explicit truncation marker) — a chatty worker surfaces its tail in
    /// diagnostics without ever being able to balloon host memory.
    std::string drainStderr()
    {
      if ( !m_process )
        return {};
      const QByteArray fresh = m_process->readAllStandardError();
      if ( !fresh.isEmpty() )
      {
        m_stderrTail.append( fresh );
        const qint64 cap = m_maxStderrBytes;
        if ( m_stderrTail.size() > cap )
        {
          m_stderrTail.remove( 0, m_stderrTail.size() - cap );
          m_stderrTruncated = true;
        }
      }
      std::string out;
      if ( m_stderrTruncated )
        out = "...[stderr truncated]...";
      out += QString::fromUtf8( m_stderrTail ).toStdString();
      return out;
    }

    void stopWorker()
    {
      if ( !m_ioThread || !m_ioThread->isRunning() || !m_ioContext )
      {
        m_loaded.store( false, std::memory_order_release );
        return;
      }
      if ( QThread::currentThread() == m_ioThread.get() )
      {
        stopWorkerOnIo();
        return;
      }
      std::lock_guard<std::mutex> gate( m_marshalMutex );
      QMetaObject::invokeMethod( m_ioContext, [ this ] { stopWorkerOnIo(); },
                                Qt::BlockingQueuedConnection );
    }

    void stopWorkerOnIo()
    {
      m_stdoutCarry.clear();
      if ( !m_process )
        return;
      if ( m_process->state() == QProcess::Running )
      {
        m_process->kill();
        m_process->waitForFinished( 5000 );
      }
      m_process.reset();
      m_loaded.store( false, std::memory_order_release );
    }

    void recordFailure( const std::string &what )
    {
      m_failures.fetch_add( 1, std::memory_order_relaxed );
      std::lock_guard<std::mutex> lock( m_healthMutex );
      m_lastError = what;
    }

    std::string m_interpreter;
    std::string m_workerScript;
    std::string m_workingDir;
    std::string m_artifact;
    std::string m_digest;
    int m_timeoutMs = 30000;
    int m_resolvedCudaIndex = -1; // Platform 9.0: -1 = cpu / no device pinning
    /// Wire-read guard (same bound and manifest knob as the HTTP transport's
    /// response guard — runtime.provider.max_body_mb, 256 MiB default).
    qint64 m_maxReadBytes = 256 * 1024 * 1024;
    /// Platform 10.0: bounded stderr tail (see drainStderr).
    qint64 m_maxStderrBytes = 64 * 1024;
    QByteArray m_stderrTail;
    bool m_stderrTruncated = false;
    // #1056: read by health() on foreign threads while a restart inside
    // inferNamed flips it — atomic, acquire/release against the handshake.
    std::atomic<bool> m_loaded{ false };
    std::mutex m_inferMutex;   // one request/response exchange at a time
    std::mutex m_marshalMutex; // held by off-thread callers across BlockingQueuedConnection
    mutable std::mutex m_stateMutex; // guards m_negotiated (snapshot reads)
    std::unique_ptr<QThread> m_ioThread; // owns m_process
    QObject *m_ioContext = nullptr;      // lives on m_ioThread
    std::unique_ptr<QProcess> m_process; // affinity: m_ioThread only
    QByteArray m_stdoutCarry;            // unread tail after the first newline
    std::atomic<bool> m_cancelRequested{ false };
    std::atomic<std::uint64_t> m_forwards{ 0 };
    std::atomic<std::uint64_t> m_failures{ 0 };
    mutable std::mutex m_healthMutex;
    std::string m_lastError;
    QJsonObject m_negotiated; // WP-F: capabilities declared in the ready handshake
                              // (guarded by m_stateMutex)
    // WP-F: ONE bounded restart for the session lifetime.
    std::atomic<int> m_restartsLeft{ 1 };
    /// Track 13: set only on the for-good death paths (see
    /// permanentlyUnavailable()); read by the registry on foreign threads.
    std::atomic<bool> m_permanentlyDead{ false };
};

/// A manifest that names no interpreter means "this stack's own Python".
/// The harness pins that interpreter through the environment: PYTHONHOME and
/// PYTHONPATH describe the CMake-configured one (cmake/SicnuTestEnv.cmake,
/// TEST_INFRA.md #730), and src/python/isolated/python_worker_process.cpp
/// resolves SICNU_PYTHON_EXECUTABLE / PYTHONEXECUTABLE for exactly that
/// reason. A bare "python3" is merely whatever PATH offers: when that is a
/// DIFFERENT interpreter than PYTHONHOME describes, the child inherits a
/// stdlib it was never built against — PYTHONPATH wins over the home stdlib
/// in sys.path, so it loads one version's `re` package and another version's
/// `_sre` extension and dies at `import re` ("SRE module mismatch") before it
/// can print the ready line. That death lands on the acquire path as a
/// handshake timeout, i.e. every session fails to start. Resolve the same pin
/// here so the worker IS the interpreter the environment describes.
std::string resolveDefaultWorkerInterpreter()
{
  static const char *const kPins[] = { "SICNU_PYTHON_EXECUTABLE", "PYTHONEXECUTABLE" };
  for ( const char *pin : kPins )
  {
    const QString value = qEnvironmentVariable( pin ).trimmed();
    if ( !value.isEmpty() && QFileInfo::exists( value ) )
      return value.toStdString();
  }
  return std::string( "python3" );
}

ModelRuntimePtr makePythonWorkerRuntime( const ModelInfo &model,
                                         const ModelHardwareCapabilities &,
                                         std::string *errorMessage )
{
  const std::string interpreter =
    model.runtime.provider.interpreter.empty() ? resolveDefaultWorkerInterpreter()
                                               : model.runtime.provider.interpreter;
  // Review P1-6: the manifest may not choose an arbitrary program, and the
  // worker script must live inside the manifest directory.
  std::string policyError;
  if ( !modelInterpreterAllowed( interpreter, &policyError ) )
  {
    if ( errorMessage )
      *errorMessage = policyError;
    return nullptr;
  }
  std::string resolvedScript;
  if ( !resolveModelWorkerScript( model.runtime.provider.workerScript, model.sourceManifest,
                                  &resolvedScript, &policyError ) )
  {
    if ( errorMessage )
      *errorMessage = policyError;
    return nullptr;
  }
  const QString script = QString::fromStdString( resolvedScript );
  // R35-T02 (WP05): the catalog rejects typed-bad provider knobs at parse
  // time, but a PROGRAMMATIC ModelInfo reaches this factory without passing
  // any parser — the same non-negative domain applies at this reachable
  // entry, BEFORE a worker process is started. 0 keeps its documented
  // "provider default" meaning (model_catalog.h); only negatives fail.
  if ( model.runtime.provider.timeoutMs < 0 )
  {
    if ( errorMessage )
      *errorMessage = "runtime.provider.timeout_ms must not be negative (got "
                      + std::to_string( model.runtime.provider.timeoutMs ) + ")";
    return nullptr;
  }
  if ( model.runtime.provider.maxBodyMb < 0 )
  {
    if ( errorMessage )
      *errorMessage = "runtime.provider.max_body_mb must not be negative (got "
                      + std::to_string( model.runtime.provider.maxBodyMb ) + ")";
    return nullptr;
  }
  auto session = std::make_shared<PythonWorkerSession>(
    interpreter, script.toStdString(),
    QFileInfo( script ).absolutePath().toStdString(), model.resolvedArtifactPath,
    model.contentDigest, model.runtime.provider.timeoutMs,
    model.runtime.gpu ? model.runtime.resolvedCudaIndex : -1,
    model.runtime.provider.maxBodyMb );
  if ( !session->startWorker( errorMessage ) )
    return nullptr;
  return session;
}

} // namespace

bool modelInterpreterAllowed( const std::string &interpreter, std::string *reason )
{
  const QString value = QString::fromStdString( interpreter ).trimmed();
  if ( value.isEmpty() )
    return true; // default "python3"

  const bool hasSeparator = value.contains( QLatin1Char( '/' ) ) || value.contains( QLatin1Char( '\\' ) );
  if ( !hasSeparator )
  {
    static const QRegularExpression kLauncher(
      QStringLiteral( "^(python|python3|python3\\.[0-9]{1,2}|pythonw|py)(\\.exe)?$" ),
      QRegularExpression::CaseInsensitiveOption );
    if ( kLauncher.match( value ).hasMatch() )
      return true;
    if ( reason )
      *reason = "model interpreter '" + interpreter
                + "' is not allowed: manifests may only name a Python launcher "
                  "(python, python3, python3.N, pythonw, py) or an interpreter configured "
                  "via SICNU_PYTHON_EXECUTABLE / SICNU_MODEL_INTERPRETERS";
    return false;
  }

  const QString canonical = QFileInfo( value ).canonicalFilePath();
  if ( !canonical.isEmpty() )
  {
    QStringList configured;
    const QString pythonExec = qEnvironmentVariable( "SICNU_PYTHON_EXECUTABLE" ).trimmed();
    if ( !pythonExec.isEmpty() )
      configured << pythonExec;
    configured << qEnvironmentVariable( "SICNU_MODEL_INTERPRETERS" )
                    .split( QDir::listSeparator(), Qt::SkipEmptyParts );
    for ( const QString &entry : std::as_const( configured ) )
    {
      const QString entryCanonical = QFileInfo( entry.trimmed() ).canonicalFilePath();
      if ( !entryCanonical.isEmpty() && entryCanonical == canonical )
        return true;
    }
  }
  if ( reason )
    *reason = "model interpreter path '" + interpreter
              + "' is not allowed: add it to SICNU_MODEL_INTERPRETERS (or set "
                "SICNU_PYTHON_EXECUTABLE) to trust it";
  return false;
}

bool resolveModelWorkerScript( const std::string &workerScript, const std::string &manifestPath,
                               std::string *resolved, std::string *reason )
{
  const QString script = QString::fromStdString( workerScript );
  if ( manifestPath.empty() )
  {
    // OCR-D-005: programmatic ModelInfo without a sourceManifest used to
    // accept any absolute worker_script. Fence against the workspace root
    // when configured; otherwise refuse (same strictness as the manifest
    // branch — no unfenced absolute execution path).
    const std::string workspace = exprs::PathPolicy::workspaceRoot();
    if ( workspace.empty() )
    {
      if ( reason )
        *reason = "model worker_script requires a sourceManifest (or "
                  "SICNU_MCP_WORKSPACE) to fence the script path";
      return false;
    }
    if ( workerScript.empty() )
    {
      if ( reason )
        *reason = "python worker script is empty";
      return false;
    }
    const QString joined = QFileInfo( script ).isAbsolute()
                             ? script
                             : QDir( QString::fromStdString( workspace ) ).filePath( script );
    const QString scriptCanonical = QFileInfo( joined ).canonicalFilePath();
    if ( scriptCanonical.isEmpty() )
    {
      if ( reason )
        *reason = "python worker script not found: " + joined.toStdString();
      return false;
    }
    if ( !exprs::PathPolicy::resolvesInsideRoot( workspace, scriptCanonical.toStdString() ) )
    {
      if ( reason )
        *reason = "model worker_script '" + workerScript
                  + "' resolves outside the workspace root";
      return false;
    }
    if ( resolved )
      *resolved = scriptCanonical.toStdString();
    return true;
  }
  const QDir manifestDir = QFileInfo( QString::fromStdString( manifestPath ) ).absoluteDir();
  const QString joined = QFileInfo( script ).isRelative() ? manifestDir.filePath( script ) : script;
  const QString dirCanonical = manifestDir.canonicalPath();
  const QString scriptCanonical = QFileInfo( joined ).canonicalFilePath();
  const bool inside = !dirCanonical.isEmpty() && !scriptCanonical.isEmpty()
                      && scriptCanonical.startsWith( dirCanonical + QLatin1Char( '/' ) );
  if ( !inside )
  {
    if ( reason )
      *reason = scriptCanonical.isEmpty()
                  ? "python worker script not found: " + joined.toStdString()
                  : "model worker_script '" + workerScript
                      + "' resolves outside the manifest directory";
    return false;
  }
  if ( resolved )
    *resolved = scriptCanonical.toStdString();
  return true;
}

void registerPythonWorkerProvider( ModelRuntimeRegistry &registry )
{
  // Platform 9.0 (M2): the worker runs its own runtime (e.g. onnxruntime)
  // inside the subprocess and can address any CUDA device through the
  // CUDA_VISIBLE_DEVICES pin — so its traits are a DIRECT-CUDA provider and
  // the real-driver (NVML) gate promotes GPU resolution for it, exactly like
  // the onnxruntime provider.
  // R30-T02 (WP03): the factory pins interpreter/worker-script/timeout/
  // body-limit into the session — those fields join the loading-contract
  // identity (declared form; two declarations resolving to the same script
  // load twice, never the wrong script once).
  ProviderTraits traits;
  traits.maxAddressableCudaIndex = 63;
  traits.loadContractIdentity = []( const ModelInfo &model ) {
    return model.runtime.provider.interpreter + "|" + model.runtime.provider.workerScript
           + "|t:" + std::to_string( model.runtime.provider.timeoutMs )
           + "|b:" + std::to_string( model.runtime.provider.maxBodyMb );
  };
  registry.registerProvider( "python", makePythonWorkerRuntime, traits );
}

} // namespace sicnu::operators::runtime
