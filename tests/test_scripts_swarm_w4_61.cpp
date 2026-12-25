/***************************************************************************
  tests/test_scripts_swarm_w4_61.cpp — Cluster W4-61 regression case.

  The translation-freshness gate parses its lupdate scope out of CMake. A
  quoted CMake argument may contain spaces and ')' without terminating the
  add_custom_target invocation, and valued lupdate options must not be
  mistaken for scanned inputs.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QProcess>
#include <QTemporaryDir>
#include <QString>

#include <string>
#include "support/host_python_process.h"

TEST_CASE( "translation freshness parser: quoted CMake arguments preserve the lupdate scope [R1-scripts-P3-15]",
           "[scripts][w4_61][i18n]" )
{
  QTemporaryDir tempDir;
  REQUIRE( tempDir.isValid() );

  const QString probe = QString::fromUtf8( R"py(import sys
from pathlib import Path
sys.path.insert(0, 'scripts')
import check_translation_freshness as m
root = Path(sys.argv[1])
(root / 'CMakeLists.txt').write_text('''add_custom_target(sicnu_i18n_update
  COMMAND Qt6::lupdate -no-obsolete -locations none
          -I "cmake/inc (generated)" "src/app (beta)" src/gui
          -ts resources/translations/sicnu_zh_CN.ts
  COMMENT "lupdate target (keeps parens)"
)
''', encoding='utf-8')
expected = ['src/app (beta)', 'src/gui']
actual = m.lupdate_dirs_from_cmake(root)
if actual != expected:
    raise SystemExit('parsed scope mismatch: %r' % (actual,))
print('cmake-scope-parse-ok')
)py" );

  QProcess process;
  process.setWorkingDirectory( QString::fromUtf8( CMAKE_SOURCE_DIR ) );
  process.setProcessEnvironment( sicnu::test::hostPythonEnvironment() );
  process.start( QStringLiteral( "python3" ),
                 { QStringLiteral( "-c" ), probe, tempDir.path() } );
  REQUIRE( process.waitForFinished( 60000 ) );
  const std::string stderrText = process.readAllStandardError().toStdString();

  INFO( "stderr: " << stderrText );
  CHECK( process.exitStatus() == QProcess::NormalExit );
  CHECK( process.exitCode() == 0 );
  CHECK( QString::fromUtf8( process.readAllStandardOutput() ).contains( QStringLiteral( "cmake-scope-parse-ok" ) ) );
}
