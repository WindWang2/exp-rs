/***************************************************************************
  tests/test_scripts_swarm_w4_62.cpp — Cluster W4-62 regression case.

  merge_loss_audit.py --max-merges documents "the N most recent" with zero
  meaning unbounded. A negative value is not a valid count and must be
  refused rather than silently dropping the oldest tail of the merge list.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QProcess>
#include <QTemporaryDir>
#include <QString>

#include <string>
#include "support/host_python_process.h"

TEST_CASE( "merge loss audit: negative --max-merges is refused [R1-scripts-P3-20]",
           "[scripts][w4_62][mergeaudit]" )
{
  QTemporaryDir tempDir;
  REQUIRE( tempDir.isValid() );

  const QString probe = QString::fromUtf8( R"py(import os
import subprocess
import sys
from pathlib import Path
script = Path(sys.argv[1])
repo = Path(sys.argv[2])
env = dict(os.environ)
env.update({
    'GIT_AUTHOR_NAME': 'Fixture', 'GIT_AUTHOR_EMAIL': 'fixture@example.invalid',
    'GIT_COMMITTER_NAME': 'Fixture', 'GIT_COMMITTER_EMAIL': 'fixture@example.invalid',
    'GIT_CONFIG_GLOBAL': os.devnull, 'GIT_CONFIG_SYSTEM': os.devnull,
})
def git(*args):
    proc = subprocess.run(['git', '-C', str(repo), *args], capture_output=True, text=True, env=env)
    if proc.returncode != 0:
        raise SystemExit('fixture git failed: ' + proc.stderr)
git('init', '--quiet')
git('commit', '--quiet', '--allow-empty', '-m', 'root')
proc = subprocess.run([sys.executable, str(script), '--max-merges', '-1'],
                      cwd=repo, capture_output=True, text=True, env=env)
if proc.returncode != 2 or '--max-merges must be >= 0' not in proc.stderr:
    raise SystemExit('negative bound not refused: exit=%r stderr=%r' % (proc.returncode, proc.stderr))
print('negative-max-refused-ok')
)py" );

  QProcess process;
  process.setWorkingDirectory( QString::fromUtf8( CMAKE_SOURCE_DIR ) );
  process.setProcessEnvironment( sicnu::test::hostPythonEnvironment() );
  process.start( QStringLiteral( "python3" ),
                 { QStringLiteral( "-c" ), probe,
                   QString::fromUtf8( CMAKE_SOURCE_DIR ) + QStringLiteral( "/scripts/dev/merge_loss_audit.py" ),
                   tempDir.path() } );
  REQUIRE( process.waitForFinished( 60000 ) );
  const std::string stderrText = process.readAllStandardError().toStdString();

  INFO( "stderr: " << stderrText );
  CHECK( process.exitStatus() == QProcess::NormalExit );
  CHECK( process.exitCode() == 0 );
  CHECK( QString::fromUtf8( process.readAllStandardOutput() ).contains( QStringLiteral( "negative-max-refused-ok" ) ) );
}
