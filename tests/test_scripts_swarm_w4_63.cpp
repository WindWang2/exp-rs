/***************************************************************************
  tests/test_scripts_swarm_w4_63.cpp — Cluster W4-63 regression cases.

  narrow_targets.py mechanically maps changed paths to build/ctest targets.
  These cases pin the registration-command table shape and the helper-body
  discovery binding that determine which executables may appear in ctest
  suggestions.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QProcess>
#include <QTemporaryDir>
#include <QString>

#include <string>
#include "support/host_python_process.h"

TEST_CASE( "narrow targets: ctest registration command names are unique [R1-scripts-P3-18]",
           "[scripts][w4_63][narrowtargets]" )
{
  const QString probe = QString::fromUtf8( R"py(import ast
from pathlib import Path
tree = ast.parse(Path('scripts/dev/narrow_targets.py').read_text(encoding='utf-8'))
checked = False
for node in ast.walk(tree):
    if not isinstance(node, ast.Compare) or not isinstance(node.left, ast.Name) or node.left.id != 'name':
        continue
    for comp in node.comparators:
        if not isinstance(comp, (ast.Tuple, ast.List, ast.Set)):
            continue
        values = [e.value for e in comp.elts if isinstance(e, ast.Constant) and isinstance(e.value, str)]
        if not {'sicnu_discover_tests', 'gtest_discover_tests'} & set(values):
            continue
        checked = True
        duplicates = sorted({v for v in values if values.count(v) > 1})
        if duplicates:
            raise SystemExit('duplicate command names: %r' % duplicates)
if not checked:
    raise SystemExit('registration command tuple not found')
print('registration-command-names-unique-ok')
)py" );

  QProcess process;
  process.setWorkingDirectory( QString::fromUtf8( CMAKE_SOURCE_DIR ) );
  process.setProcessEnvironment( sicnu::test::hostPythonEnvironment() );
  process.start( QStringLiteral( "python3" ), { QStringLiteral( "-c" ), probe } );
  REQUIRE( process.waitForFinished( 60000 ) );
  const std::string stderrText = process.readAllStandardError().toStdString();

  INFO( "stderr: " << stderrText );
  CHECK( process.exitStatus() == QProcess::NormalExit );
  CHECK( process.exitCode() == 0 );
  CHECK( QString::fromUtf8( process.readAllStandardOutput() ).contains( QStringLiteral( "registration-command-names-unique-ok" ) ) );
}

TEST_CASE( "narrow targets: helper discovery binds the registered parameter [R1-scripts-P3-19]",
           "[scripts][w4_63][narrowtargets]" )
{
  QTemporaryDir tempDir;
  REQUIRE( tempDir.isValid() );

  const QString probe = QString::fromUtf8( R"py(import sys
from pathlib import Path
sys.path.insert(0, 'scripts/dev')
import narrow_targets as m
root = Path(sys.argv[1])
(root / 'CMakeLists.txt').write_text('''function(register_self NAME)
  add_executable(${NAME} ${NAME}.cpp)
  sicnu_discover_tests(${NAME})
endfunction()
function(register_other NAME TARGET)
  add_executable(${NAME} ${NAME}.cpp)
  sicnu_discover_tests(${TARGET})
endfunction()
add_executable(test_registered_elsewhere test_registered_elsewhere.cpp)
register_self(test_self)
register_other(test_wrapper test_registered_elsewhere)
''', encoding='utf-8')
registered = m.Wiring(root).ctest_registered
expected = {'test_self', 'test_registered_elsewhere'}
if registered != expected:
    raise SystemExit('ctest registration mismatch: %r' % sorted(registered))
print('helper-discovery-binding-ok')
)py" );

  QProcess process;
  process.setWorkingDirectory( QString::fromUtf8( CMAKE_SOURCE_DIR ) );
  process.setProcessEnvironment( sicnu::test::hostPythonEnvironment() );
  process.start( QStringLiteral( "python3" ), { QStringLiteral( "-c" ), probe, tempDir.path() } );
  REQUIRE( process.waitForFinished( 60000 ) );
  const std::string stderrText = process.readAllStandardError().toStdString();

  INFO( "stderr: " << stderrText );
  CHECK( process.exitStatus() == QProcess::NormalExit );
  CHECK( process.exitCode() == 0 );
  CHECK( QString::fromUtf8( process.readAllStandardOutput() ).contains( QStringLiteral( "helper-discovery-binding-ok" ) ) );
}
