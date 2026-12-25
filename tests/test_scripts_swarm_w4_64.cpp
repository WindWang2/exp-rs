/***************************************************************************
  tests/test_scripts_swarm_w4_64.cpp — Cluster W4-64 regression case.

  A staged-file O_EXCL collision is not the build lock itself: the foreign
  staged payload must survive, and resource_guard must retry with a fresh
  staged name instead of reporting a free build directory as busy.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QProcess>
#include <QString>
#include <QTemporaryDir>

#include <string>
#include "support/host_python_process.h"

TEST_CASE( "resource_guard: staged name collisions are not lock conflicts [R1-scripts-P3-21]",
           "[scripts][w4_64]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );

  QFile driver( dir.filePath( QStringLiteral( "check_resource_guard.py" ) ) );
  REQUIRE( driver.open( QIODevice::WriteOnly | QIODevice::Text ) );
  driver.write( R"py(import os
import sys
from pathlib import Path

sys.path.insert(0, sys.argv[1])
import resource_guard

root = Path(sys.argv[2])
lock = root / "build.agent-build.lock"
planted = root / f"{lock.name}.{os.getpid()}.1.staged"
second = root / f"{lock.name}.{os.getpid()}.2.staged"
planted.write_bytes(b"foreign-staged")
ok, info = resource_guard.acquire(lock, ["cmake", "--build", "x"], 0, 3600, False)
print(f"ok={ok}")
print(f"planted={planted.read_bytes().decode('utf-8')}")
print(f"lock_exists={lock.is_file()}")
print(f"second_exists={second.exists()}")
print(f"reason={info.get('reason', '')}")
)py" );
  driver.close();

  QProcess process;
  process.setWorkingDirectory( QString::fromUtf8( CMAKE_SOURCE_DIR ) );
  process.setProcessEnvironment( sicnu::test::hostPythonEnvironment() );
  process.start( QStringLiteral( "python3" ),
                 { dir.filePath( QStringLiteral( "check_resource_guard.py" ) ),
                   QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "scripts/dev" ) ),
                   dir.path() } );
  REQUIRE( process.waitForFinished( 60000 ) );
  const QString stdoutText = QString::fromUtf8( process.readAllStandardOutput() );
  const QString stderrText = QString::fromUtf8( process.readAllStandardError() );
  INFO( "stdout: " << stdoutText.toStdString() );
  INFO( "stderr: " << stderrText.toStdString() );

  CHECK( process.exitStatus() == QProcess::NormalExit );
  CHECK( process.exitCode() == 0 );
  CHECK( stdoutText.contains( QStringLiteral( "ok=True" ) ) );
  CHECK( stdoutText.contains( QStringLiteral( "planted=foreign-staged" ) ) );
  CHECK( stdoutText.contains( QStringLiteral( "lock_exists=True" ) ) );
  CHECK( stdoutText.contains( QStringLiteral( "second_exists=False" ) ) );
}
