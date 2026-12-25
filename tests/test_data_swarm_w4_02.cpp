/***************************************************************************
  tests/test_data_swarm_w4_02.cpp — Cluster W4-02 regression case.

  The spectral-library smoke gate must diagnose a single-entry family instead
  of crashing in min() when the query itself is the only family member.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QProcess>
#include <QString>

#include <string>
#include "support/host_python_process.h"

TEST_CASE( "spectral library check: single-entry families report a validation problem [R1-data-P3-01]", "[data][w4_02][spectral]" )
{
  const QString scriptPath = QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "data/spectral/tools/generate_library.py" ) );
  const QString probe = QString::fromUtf8( R"py(import importlib.util, sys
spec = importlib.util.spec_from_file_location('generate_library', sys.argv[1])
mod = importlib.util.module_from_spec(spec)
spec.loader.exec_module(mod)
root = {'entries': [
    {'id': 'water-clear-deep', 'material': 'water', 'reflectance': [0.1, 0.1]},
    {'id': 'vegetation-healthy-canopy', 'material': 'vegetation', 'reflectance': [0.2, 0.2]},
    {'id': 'soil-dry', 'material': 'soil', 'reflectance': [0.3, 0.3]},
]}
problems = mod.check_library(root, [400.0, 405.0])
missing = [p for p in problems if 'has no non-self match in family' in p]
if len(missing) != 2:
    raise SystemExit('missing single-family diagnostics: ' + repr(problems))
print('single-family-ok')
)py" );

  QProcess process;
  process.setProcessEnvironment( sicnu::test::hostPythonEnvironment() );
  process.start( QStringLiteral( "python3" ), { QStringLiteral( "-c" ), probe, scriptPath } );
  REQUIRE( process.waitForFinished( 60000 ) );
  const std::string stderrText = process.readAllStandardError().toStdString();
  INFO( "stderr: " << stderrText );
  CHECK( process.exitStatus() == QProcess::NormalExit );
  CHECK( process.exitCode() == 0 );
  CHECK( QString::fromUtf8( process.readAllStandardOutput() ).contains( QStringLiteral( "single-family-ok" ) ) );
  CHECK( stderrText.find( "ValueError" ) == std::string::npos );
}

TEST_CASE( "spectral library generator emits schema-conformant root keys [F-O-data-misc-01-05]", "[data][w4_02][spectral]" )
{
  const QString scriptPath = QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "data/spectral/tools/generate_library.py" ) );
  const QString schemaPath = QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "data/spectral/library.schema.json" ) );
  const QString probe = QString::fromUtf8( R"py(import importlib.util, json, sys
from pathlib import Path
spec = importlib.util.spec_from_file_location('generate_library', sys.argv[1])
mod = importlib.util.module_from_spec(spec)
spec.loader.exec_module(mod)
schema = json.loads(Path(sys.argv[2]).read_text(encoding='utf-8'))
root, _wavelengths = mod.build_library()
allowed = set(schema.get('properties', {}))
extra = sorted(set(root) - allowed)
if '$schema' in root or extra:
    raise SystemExit('generator emits undeclared root keys: ' + repr((['$schema'] if '$schema' in root else []) + extra))
print('generator-schema-ok')
)py" );

  QProcess process;
  process.setProcessEnvironment( sicnu::test::hostPythonEnvironment() );
  process.start( QStringLiteral( "python3" ), { QStringLiteral( "-c" ), probe, scriptPath, schemaPath } );
  REQUIRE( process.waitForFinished( 60000 ) );
  const std::string stderrText = process.readAllStandardError().toStdString();
  INFO( "stderr: " << stderrText );
  CHECK( process.exitStatus() == QProcess::NormalExit );
  CHECK( process.exitCode() == 0 );
  CHECK( QString::fromUtf8( process.readAllStandardOutput() ).contains( QStringLiteral( "generator-schema-ok" ) ) );
}
