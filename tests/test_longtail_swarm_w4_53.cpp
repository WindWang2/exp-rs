/***************************************************************************
  tests/test_longtail_swarm_w4_53.cpp — Cluster W4-53 regression case.

  snapshot_diff_ref.py must reject a schema member of the wrong type (e.g.
  `nodes` as an object instead of a list) through its documented ValueError
  contract, not crash with an AttributeError while iterating it.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QProcess>
#include <QTemporaryDir>

#include <string>
#include "support/host_python_process.h"

TEST_CASE( "snapshot diff ref: wrongly typed schema members raise ValueError not AttributeError [R1-_longtail-P3-47]",
           "[longtail][w4_53][verification12]" )
{
  QTemporaryDir tmp;
  REQUIRE( tmp.isValid() );
  const QByteArray malformed = R"json({"schema":"exp.contract.graph.v1","nodes":{"a":1},"edges":[]})json";
  for ( const char *name : { "recorded.json", "live.json" } )
  {
    QFile f( tmp.filePath( QString::fromLatin1( name ) ) );
    REQUIRE( f.open( QIODevice::WriteOnly ) );
    REQUIRE( f.write( malformed ) == malformed.size() );
    f.close();
  }

  QProcess process;
  process.setWorkingDirectory( QStringLiteral( CMAKE_SOURCE_DIR ) );
  process.setProcessEnvironment( sicnu::test::hostPythonEnvironment() );
  process.start( qEnvironmentVariable( "SICNU_PYTHON_EXECUTABLE", "python3" ), // TE-07-F09
                 { QStringLiteral( "tools/verification12/snapshot_diff_ref.py" ),
                   tmp.filePath( QStringLiteral( "recorded.json" ) ),
                   tmp.filePath( QStringLiteral( "live.json" ) ) } );
  REQUIRE( process.waitForFinished( 60000 ) );
  const std::string stderrText = process.readAllStandardError().toStdString();

  INFO( "stderr: " << stderrText );
  CHECK( process.exitStatus() == QProcess::NormalExit );
  CHECK( stderrText.find( "ValueError" ) != std::string::npos );
  CHECK( stderrText.find( "document does not match schema" ) != std::string::npos );
  CHECK( stderrText.find( "AttributeError" ) == std::string::npos );
  CHECK( stderrText.find( "TypeError" ) == std::string::npos );
}
