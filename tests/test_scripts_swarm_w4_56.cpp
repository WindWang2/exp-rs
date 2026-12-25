/***************************************************************************
  tests/test_scripts_swarm_w4_56.cpp — Cluster W4-56 regression case.

  benchmark_harness._poll must pace every non-terminal poll with the same
  sleep (a "cancelling" reply must not hot-spin the server), and the harness
  must remove its exp-rs-bench-* workdir instead of leaking it per run.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QProcess>
#include <QString>

#include <string>
#include "support/host_python_process.h"

TEST_CASE( "benchmark harness: cancelling polls are paced and the workdir is cleaned [R1-scripts-P3-08]",
           "[scripts][w4_56][bench]" )
{
  const QString probe = QString::fromUtf8( R"py(import sys
sys.path.insert(0, 'scripts')
import benchmark_harness as bh
sleeps = []
bh.time.sleep = lambda s: sleeps.append(s)
class FakeClient:
    def __init__(self): self.calls = 0
    def peak_rss_bytes(self): return 0
    def request(self, method, params=None, timeout=30.0):
        self.calls += 1
        if self.calls <= 3:
            return {'content': [{'text': '{"status": "cancelling"}'}]}
        return {'content': [{'text': '{"status": "completed"}'}]}
result = bh._poll(FakeClient(), 'exec-1', 30.0)
if result['status'] != 'completed':
    raise SystemExit('unexpected status ' + result['status'])
# Three cancelling replies must each be followed by exactly one paced sleep;
# a hot-spinning loop never sleeps.
if len(sleeps) != 3:
    raise SystemExit('expected 3 paced sleeps, got %d' % len(sleeps))
print('poll-paced-ok')
)py" );

  QProcess process;
  process.setWorkingDirectory( QStringLiteral( CMAKE_SOURCE_DIR ) );
  process.setProcessEnvironment( sicnu::test::hostPythonEnvironment() );
  process.start( QStringLiteral( "python3" ), { QStringLiteral( "-c" ), probe } );
  REQUIRE( process.waitForFinished( 60000 ) );
  const std::string stderrText = process.readAllStandardError().toStdString();
  INFO( "stderr: " << stderrText );
  CHECK( process.exitStatus() == QProcess::NormalExit );
  CHECK( process.exitCode() == 0 );
  CHECK( QString::fromUtf8( process.readAllStandardOutput() ).contains( QStringLiteral( "poll-paced-ok" ) ) );

  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "scripts/benchmark_harness.py" ) ) );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  const QString source = QString::fromUtf8( file.readAll() );
  CHECK( source.contains( QStringLiteral( "shutil.rmtree(workdir, ignore_errors=True)" ) ) );
  CHECK_FALSE( source.contains( QStringLiteral( "if status == \"cancelling\":" ) ) );
}
