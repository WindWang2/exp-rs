/***************************************************************************
  tests/test_scripts_swarm_w4_66.cpp — Cluster W4-66 regression case.

  mutation_checks.py --filter with no value is malformed input and must be
  refused through the usage path, not crash with IndexError while reading
  argv[1].
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QProcess>
#include <QString>

#include <string>
#include "support/host_python_process.h"

TEST_CASE( "mutation_checks: trailing --filter is a usage error [R1-scripts-P3-27]",
           "[scripts][w4_66]" )
{
  QProcess process;
  process.setWorkingDirectory( QString::fromUtf8( CMAKE_SOURCE_DIR ) );
  process.setProcessEnvironment( sicnu::test::hostPythonEnvironment() );
  process.start( QStringLiteral( "python3" ),
                 { QStringLiteral( "scripts/dev/tests/mutation_checks.py" ),
                   QStringLiteral( "--filter" ) } );
  REQUIRE( process.waitForFinished( 60000 ) );
  const QString stdoutText = QString::fromUtf8( process.readAllStandardOutput() );
  const QString stderrText = QString::fromUtf8( process.readAllStandardError() );
  INFO( "stdout: " << stdoutText.toStdString() );
  INFO( "stderr: " << stderrText.toStdString() );

  CHECK( process.exitStatus() == QProcess::NormalExit );
  CHECK( process.exitCode() == 2 );
  CHECK( stderrText.contains( QStringLiteral( "usage: mutation_checks.py [--filter <substring>]" ) ) );
  CHECK_FALSE( stderrText.contains( QStringLiteral( "IndexError" ) ) );
}
