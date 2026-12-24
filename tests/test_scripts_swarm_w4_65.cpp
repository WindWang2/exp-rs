/***************************************************************************
  tests/test_scripts_swarm_w4_65.cpp — Cluster W4-65 regression case.

  review_pack.py must not import EXIT_FAILURE only to re-export it unused;
  the module's public state should contain the exit constants it actually
  uses and nothing more.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QProcess>
#include <QString>

#include <string>
#include "support/host_python_process.h"

TEST_CASE( "review_pack: unused EXIT_FAILURE is not imported [R1-scripts-P3-22]",
           "[scripts][w4_65]" )
{
  const QString code = QStringLiteral(
    "import sys\n"
    "sys.path.insert(0, sys.argv[1])\n"
    "import review_pack\n"
    "print('exit_failure_exported=' + str(hasattr(review_pack, 'EXIT_FAILURE')))\n" );

  QProcess process;
  process.setWorkingDirectory( QString::fromUtf8( CMAKE_SOURCE_DIR ) );
  process.setProcessEnvironment( sicnu::test::hostPythonEnvironment() );
  process.start( QStringLiteral( "python3" ),
                 { QStringLiteral( "-c" ), code,
                   QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "scripts/dev" ) ) } );
  REQUIRE( process.waitForFinished( 60000 ) );
  const QString stdoutText = QString::fromUtf8( process.readAllStandardOutput() );
  const QString stderrText = QString::fromUtf8( process.readAllStandardError() );
  INFO( "stdout: " << stdoutText.toStdString() );
  INFO( "stderr: " << stderrText.toStdString() );

  CHECK( process.exitStatus() == QProcess::NormalExit );
  CHECK( process.exitCode() == 0 );
  CHECK( stdoutText.contains( QStringLiteral( "exit_failure_exported=False" ) ) );
}
