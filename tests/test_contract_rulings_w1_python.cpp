// test_contract_rulings_w1_python.cpp — ADR 0224 behavior contracts for the
// python-layer rulings: EN-23-F07 (typed result of the bounded synchronous
// worker start) and EN-23-F10 (default builds carry no Py_Initialize symbol
// in the host executable — the scripted gate registers as
// test_contract_rulings_w1_python::EN-23-F10_python_embed_symbol_gate via add_test).
//
// Each TEST_CASE pins ONE reading of the ledger entry; an implementation
// switched to the OTHER reading fails the case (mutation check recorded in
// .planning/product-contract-rulings-202612/EVIDENCE.md).
#include <catch2/catch_test_macros.hpp>

#include "python_ipc_server.h"
#include "python_worker_process.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QProcess>
#include <QStandardPaths>
#include <QString>

using namespace sicnu::python::isolated;

namespace
{

QString workerDaemonScriptPath()
{
  return QDir( QString::fromUtf8( TEST_DATA_DIR ) )
    .filePath( QStringLiteral( "../src/python/scripts/worker_daemon.py" ) );
}

QString findPython3()
{
  // Harness-pinned interpreter first (TEST_INFRA.md #730, the
  // test_lab_data_pack idiom): the CTest env pins PYTHONHOME/PYTHONPATH to
  // the build's Python_EXECUTABLE and exports it as SICNU_PYTHON_EXECUTABLE.
  // Spawning a different python off PATH under that pin dies with
  // "AssertionError: SRE module mismatch" at import time — an environment
  // defect that must never surface as a contract failure. PATH lookup stays
  // the fallback for hosts with no pin.
  for ( const char *var : { "SICNU_PYTHON_EXECUTABLE", "PYTHONEXECUTABLE" } )
  {
    const QString pinned = qEnvironmentVariable( var );
    if ( !pinned.isEmpty() && QFileInfo::exists( pinned ) )
      return pinned;
  }
  return QStandardPaths::findExecutable( QStringLiteral( "python3" ) );
}

} // namespace

TEST_CASE( "EN-23-F07: a refused spawn reports the typed SpawnFailed outcome "
           "and keeps the synchronous bound",
           "[contract_rulings][EN-23-F07]" )
{
  // Reading (a) / ADR 0224: the start stays synchronous (bounded by
  // kStartWaitMs) and every attempt records a typed outcome. Reading (b) (an
  // async start API) would not expose a completed-failure outcome at return
  // time, so the SpawnFailed assertion below fails there.
  PythonWorkerProcess worker;
  CHECK( worker.lastStartOutcome() == WorkerStartOutcome::NotAttempted );

  QElapsedTimer clock;
  clock.start();
  const bool started = worker.startWorker(
    QStringLiteral( "sicnu_py_contract_gate_%1" ).arg( QCoreApplication::applicationPid() ),
    QStringLiteral( "definitely-not-a-python-3f21b7c0" ), QString() );
  const qint64 elapsedMs = clock.elapsed();

  CHECK_FALSE( started );
  CHECK( worker.lastStartOutcome() == WorkerStartOutcome::SpawnFailed );
  CHECK_FALSE( worker.lastStartError().isEmpty() );
  // Synchronous contract: the call returned within the bound plus scheduler
  // slack (a spawn refusal is immediate; a full kStartWaitMs timeout would
  // still stay below 2 s).
  CHECK( elapsedMs < 2000 );
}

TEST_CASE( "EN-23-F07: a successful start reports the typed Started outcome",
           "[contract_rulings][EN-23-F07]" )
{
  const QString python3 = findPython3();
  if ( python3.isEmpty() )
  {
    WARN( "python3 not available on PATH; Started-outcome case skipped" );
    return;
  }

  PythonWorkerProcess worker;
  const bool started = worker.startWorker(
    QStringLiteral( "sicnu_py_contract_gate_%1" ).arg( QCoreApplication::applicationPid() ),
    python3, workerDaemonScriptPath() );
  if ( started )
  {
    CHECK( worker.lastStartOutcome() == WorkerStartOutcome::Started );
    CHECK( worker.lastStartError().isEmpty() );
    worker.stopWorker();
  }
  else
  {
    // A degraded environment (no writable socket path, seccomp) must not
    // misreport the outcome type: a refusal is SpawnFailed, never Started.
    CHECK( worker.lastStartOutcome() == WorkerStartOutcome::SpawnFailed );
  }
}

TEST_CASE( "EN-24-F04: the plugin execute boundary validates against the "
           "declared schema before running the operator",
           "[contract_rulings][EN-24-F04]" )
{
  // Reading (a) / ADR 0224 (descriptor-first): an out-of-declared-bounds
  // parameter REJECTS with a typed error. Reading (b) (the plugin-side clamp
  // wins: silently clamp to the bound and execute) fails the case.
  const QString python3 = findPython3();
  if ( python3.isEmpty() )
  {
    WARN( "python3 not available on PATH; EN-24-F04 case skipped" );
    return;
  }

  QProcess gate;
  gate.setProgram( python3 );
  gate.setArguments( { QString::fromUtf8( TEST_DATA_DIR )
                         + QStringLiteral( "/../tests/support/plugin_schema_first_check.py" ),
                       QString::fromUtf8( TEST_DATA_DIR ) + QStringLiteral( "/.." ) } );
  gate.start();
  REQUIRE( gate.waitForStarted( 10000 ) );
  REQUIRE( gate.waitForFinished( 60000 ) );
  INFO( "gate output: " << QString::fromUtf8( gate.readAllStandardOutput() ).toStdString() );
  INFO( "gate stderr: " << QString::fromUtf8( gate.readAllStandardError() ).toStdString() );
  CHECK( gate.exitCode() == 0 );
}
