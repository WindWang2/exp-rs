/***************************************************************************
  tests/test_scripts_swarm_w4_74.cpp — Cluster W4-74 regression case.

  A benchmark file can match execution-bench/1 yet omit workload (corrupt or
  partially written input). perf_report.load_dir must skip only that record
  instead of letting KeyError abort the whole report.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QProcess>
#include <QString>
#include <QTemporaryDir>

#include <string>
#include "support/host_python_process.h"

TEST_CASE( "perf report: schema-matching record without workload is skipped [R1-scripts-P3-32]",
           "[scripts][w4_74]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  QFile malformed( dir.filePath( QStringLiteral( "malformed.json" ) ) );
  REQUIRE( malformed.open( QIODevice::WriteOnly | QIODevice::Text ) );
  malformed.write( "{\"schema\":\"execution-bench/1\"}\n" );
  malformed.close();

  const QString code = QStringLiteral(
    "import sys\n"
    "sys.path.insert(0, sys.argv[1])\n"
    "import perf_report\n"
    "records = perf_report.load_dir(sys.argv[2])\n"
    "print('record_count=' + str(len(records)))\n" );

  QProcess process;
  process.setWorkingDirectory( QString::fromUtf8( CMAKE_SOURCE_DIR ) );
  process.setProcessEnvironment( sicnu::test::hostPythonEnvironment() );
  process.start( QStringLiteral( "python3" ),
                 { QStringLiteral( "-c" ), code,
                   QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "scripts" ) ),
                   dir.path() } );
  REQUIRE( process.waitForFinished( 60000 ) );
  const QString stdoutText = QString::fromUtf8( process.readAllStandardOutput() );
  const QString stderrText = QString::fromUtf8( process.readAllStandardError() );
  INFO( "stdout: " << stdoutText.toStdString() );
  INFO( "stderr: " << stderrText.toStdString() );

  CHECK( process.exitStatus() == QProcess::NormalExit );
  CHECK( process.exitCode() == 0 );
  CHECK( stdoutText.contains( QStringLiteral( "record_count=0" ) ) );
  CHECK( stderrText.contains( QStringLiteral( "has no workload key" ) ) );
  CHECK_FALSE( stderrText.contains( QStringLiteral( "KeyError" ) ) );
}
