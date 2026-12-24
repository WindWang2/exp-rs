/***************************************************************************
  tests/test_scripts_swarm_w4_55.cpp — Cluster W4-55 regression case.

  perf_observatory_report.py compare --trend must treat a missing
  measurement/wall_ms as "no data" (never a KeyError traceback), and a record
  without a workload key must be skipped with a typed warning instead of
  crashing load_dir. Pins the behavior landed in commit 560ecd953e (#2012).
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QProcess>
#include <QTemporaryDir>

#include <string>
#include "support/host_python_process.h"

namespace
{
void writeJson( const QString &path, const QByteArray &content )
{
  QFile f( path );
  if ( f.open( QIODevice::WriteOnly ) )
    f.write( content );
}
} // namespace

TEST_CASE( "perf observatory compare: missing wall_ms is no data, workload-less records are skipped [R1-scripts-P3-09]",
           "[scripts][w4_55][bench]" )
{
  QTemporaryDir beforeDir, afterDir;
  REQUIRE( beforeDir.isValid() );
  REQUIRE( afterDir.isValid() );
  const QByteArray rec = R"json({"schema":"sicnu-perf-observatory/1","workload":"w1","measurement":{}})json";
  const QByteArray noWorkload = R"json({"schema":"sicnu-perf-observatory/1","measurement":{}})json";
  for ( QTemporaryDir *dir : { &beforeDir, &afterDir } )
  {
    writeJson( dir->filePath( QStringLiteral( "a.json" ) ), rec );
    writeJson( dir->filePath( QStringLiteral( "b.json" ) ), noWorkload );
  }

  QProcess process;
  process.setWorkingDirectory( QStringLiteral( CMAKE_SOURCE_DIR ) );
  process.setProcessEnvironment( sicnu::test::hostPythonEnvironment() );
  process.start( QStringLiteral( "python3" ),
                 { QStringLiteral( "scripts/bench/perf_observatory_report.py" ),
                   QStringLiteral( "compare" ), beforeDir.path(), afterDir.path(),
                   QStringLiteral( "--trend" ) } );
  REQUIRE( process.waitForFinished( 60000 ) );
  const std::string out = process.readAllStandardOutput().toStdString();
  const std::string err = process.readAllStandardError().toStdString();

  INFO( "stdout: " << out );
  INFO( "stderr: " << err );
  CHECK( process.exitStatus() == QProcess::NormalExit );
  CHECK( process.exitCode() == 0 );
  CHECK( err.find( "Traceback" ) == std::string::npos );
  CHECK( err.find( "KeyError" ) == std::string::npos );
  CHECK( err.find( "no workload key" ) != std::string::npos );
  CHECK( out.find( "(no data)" ) != std::string::npos );
}
