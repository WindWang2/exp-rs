/***************************************************************************
  tests/test_scripts_swarm_w4_77.cpp — Cluster W4-77 regression case.

  verification_ladder --until must not silently filter an unknown --lanes
  entry away: a typo is a usage error whether or not --until is present.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QFile>
#include <QProcess>
#include <QProcessEnvironment>
#include <QString>
#include <QTemporaryDir>

#include <string>
#include "support/host_python_process.h"

TEST_CASE( "verification ladder: unknown lanes fail before --until filtering [R1-scripts-P3-29]",
           "[scripts][w4_77]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  QFile cache( dir.filePath( QStringLiteral( "CMakeCache.txt" ) ) );
  REQUIRE( cache.open( QIODevice::WriteOnly | QIODevice::Text ) );
  cache.write( "# fake configured tree for argument validation\n" );
  cache.close();

  QProcess process;
  QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
  environment.remove( QStringLiteral( "CMAKE_BUILD_PARALLEL_LEVEL" ) );
  process.setProcessEnvironment( environment );
  process.setWorkingDirectory( QString::fromUtf8( CMAKE_SOURCE_DIR ) );
  process.setProcessEnvironment( [&] { auto e = process.processEnvironment(); e.remove( QStringLiteral( "PYTHONHOME" ) ); e.remove( QStringLiteral( "PYTHONPATH" ) ); return e; }() );
  process.start( QStringLiteral( "python3" ),
                 { QStringLiteral( "scripts/verification_ladder.py" ),
                   QStringLiteral( "--build-dir" ), dir.path(),
                   QStringLiteral( "--lanes" ), QStringLiteral( "NOPE" ),
                   QStringLiteral( "--until" ), QStringLiteral( "L2" ) } );
  REQUIRE( process.waitForFinished( 60000 ) );
  const QString stdoutText = QString::fromUtf8( process.readAllStandardOutput() );
  const QString stderrText = QString::fromUtf8( process.readAllStandardError() );
  INFO( "stdout: " << stdoutText.toStdString() );
  INFO( "stderr: " << stderrText.toStdString() );

  CHECK( process.exitStatus() == QProcess::NormalExit );
  CHECK( process.exitCode() == 2 );
  CHECK( stderrText.contains( QStringLiteral( "error: unknown lane NOPE" ) ) );
  CHECK_FALSE( stderrText.contains( QStringLiteral( "ValueError" ) ) );
}
