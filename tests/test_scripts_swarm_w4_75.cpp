/***************************************************************************
  tests/test_scripts_swarm_w4_75.cpp — Cluster W4-75 regression case.

  process_function_template.quote must materialize lists on Python 3. Returning
  a one-shot map iterator made operator validation exhaust variants and made
  deepcopy(v["arguments"]) fail before any help C++ could be generated.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QProcess>
#include <QString>
#include <QTemporaryDir>

#include <string>
#include "support/host_python_process.h"

TEST_CASE( "function template generator: operator variants survive list quoting [R1-scripts-P3-17]",
           "[scripts][w4_75]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  QDir root( dir.path() );
  REQUIRE( root.mkpath( QStringLiteral( "resources/function_help/json" ) ) );
  QFile fixture( root.filePath( QStringLiteral( "resources/function_help/json/plus.json" ) ) );
  REQUIRE( fixture.open( QIODevice::WriteOnly | QIODevice::Text ) );
  fixture.write( R"json({
  "name": "plus",
  "type": "operator",
  "description": "adds values",
  "variants": [{
    "variant": "plus",
    "variant_description": "adds values",
    "arguments": [
      {"arg": "left", "description": "left value"},
      {"arg": "right", "description": "right value"}
    ]
  }]
}
)json" );
  fixture.close();

  const QString outputPath = root.filePath( QStringLiteral( "help.cpp" ) );
  QProcess process;
  process.setWorkingDirectory( dir.path() );
  process.setProcessEnvironment( sicnu::test::hostPythonEnvironment() );
  process.start( QStringLiteral( "python3" ),
                 { QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "scripts/process_function_template.py" ) ),
                   outputPath } );
  REQUIRE( process.waitForFinished( 60000 ) );
  const QString stderrText = QString::fromUtf8( process.readAllStandardError() );
  INFO( "stderr: " << stderrText.toStdString() );

  CHECK( process.exitStatus() == QProcess::NormalExit );
  CHECK( process.exitCode() == 0 );
  QFile output( outputPath );
  REQUIRE( output.open( QIODevice::ReadOnly ) );
  const QString generated = QString::fromUtf8( output.readAll() );
  CHECK( generated.contains( QStringLiteral( "HelpVariant" ) ) );
  CHECK( generated.contains( QStringLiteral( "HelpArg" ) ) );
  CHECK( generated.contains( QStringLiteral( "left" ) ) );
  CHECK( generated.contains( QStringLiteral( "right" ) ) );
}
