/***************************************************************************
  tests/test_scripts_swarm_w4_67.cpp — Cluster W4-67 regression case.

  test_merge_loss_audit.py must not carry an unused os import justified by a
  stale comment; the identity environment is a plain literal and does not use
  the os module.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QProcess>
#include <QString>

#include <string>
#include "support/host_python_process.h"

TEST_CASE( "merge loss audit test: unused os import is gone [R1-scripts-P3-23]",
           "[scripts][w4_67]" )
{
  const QString code = QStringLiteral(
    "import sys\n"
    "sys.path.insert(0, sys.argv[1])\n"
    "import test_merge_loss_audit\n"
    "print('os_exported=' + str(hasattr(test_merge_loss_audit, 'os')))\n" );

  QProcess process;
  process.setWorkingDirectory( QString::fromUtf8( CMAKE_SOURCE_DIR ) );
  process.setProcessEnvironment( sicnu::test::hostPythonEnvironment() );
  process.start( QStringLiteral( "python3" ),
                 { QStringLiteral( "-c" ), code,
                   QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "scripts/dev/tests" ) ) } );
  REQUIRE( process.waitForFinished( 60000 ) );
  const QString stdoutText = QString::fromUtf8( process.readAllStandardOutput() );
  const QString stderrText = QString::fromUtf8( process.readAllStandardError() );
  INFO( "stdout: " << stdoutText.toStdString() );
  INFO( "stderr: " << stderrText.toStdString() );

  CHECK( process.exitStatus() == QProcess::NormalExit );
  CHECK( process.exitCode() == 0 );
  CHECK( stdoutText.contains( QStringLiteral( "os_exported=False" ) ) );
}
