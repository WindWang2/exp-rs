/***************************************************************************
  tests/test_scripts_swarm_w4_59.cpp — Cluster W4-59 regression case.

  check_mcp_stdio.py must reap the child on the FAILURE path too: a server
  that never answers and ignores SIGTERM must be killed and waited, not left
  running after the checker exits. (Slow by design: the fixed path waits out
  the 10 s terminate grace before the kill — the verdict is timing-independent.)
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QProcess>
#include <QString>

#include <string>
#include "support/host_python_process.h"

TEST_CASE( "mcp stdio check: failure path kills and reaps a SIGTERM-ignoring child [R1-scripts-P3-12]",
           "[scripts][w4_59][mcp]" )
{
  const QString probe = QString::fromUtf8( R"py(import os, subprocess, sys, tempfile
with tempfile.TemporaryDirectory() as td:
    pidfile = os.path.join(td, 'child.pid')
    fake = os.path.join(td, 'fake_srv')
    with open(fake, 'w') as f:
        f.write('#!/usr/bin/env python3\n'
                'import os, signal\n'
                'signal.signal(signal.SIGTERM, signal.SIG_IGN)\n'
                'with open(%r, "w") as fh:\n'
                '    fh.write(str(os.getpid()))\n'
                'while True:\n'
                '    signal.pause()\n' % pidfile)
    os.chmod(fake, 0o755)
    run = subprocess.run([sys.executable, 'scripts/check_mcp_stdio.py',
                          '--exe', fake, '--timeout', '1'],
                         capture_output=True, text=True, timeout=120)
    if run.returncode != 1:
        raise SystemExit('expected checker rc 1, got %d (%s)' % (run.returncode, run.stderr[-200:]))
    if 'Traceback' in run.stderr:
        raise SystemExit('checker crashed with a traceback')
    with open(pidfile) as fh:
        child = int(fh.read())
    alive = True
    try:
        os.kill(child, 0)
    except ProcessLookupError:
        alive = False
    if alive:
        try:
            os.kill(child, 9)
        except ProcessLookupError:
            pass
        raise SystemExit('child %d survived the failed check — never reaped' % child)
print('child-reaped-ok')
)py" );

  QProcess process;
  process.setWorkingDirectory( QStringLiteral( CMAKE_SOURCE_DIR ) );
  process.setProcessEnvironment( sicnu::test::hostPythonEnvironment() );
  process.start( QStringLiteral( "python3" ), { QStringLiteral( "-c" ), probe } );
  REQUIRE( process.waitForFinished( 150000 ) );
  const std::string stderrText = process.readAllStandardError().toStdString();

  INFO( "stderr: " << stderrText );
  CHECK( process.exitStatus() == QProcess::NormalExit );
  CHECK( process.exitCode() == 0 );
  CHECK( QString::fromUtf8( process.readAllStandardOutput() ).contains( QStringLiteral( "child-reaped-ok" ) ) );
}
