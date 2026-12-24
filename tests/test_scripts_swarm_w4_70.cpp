/***************************************************************************
  tests/test_scripts_swarm_w4_70.cpp — Cluster W4-70 regression case.

  Native plugin manifests generated on Windows or macOS must name the library
  suffix CMake actually produces there; a hard-coded Linux .so entrypoint can
  never match a Windows dll build.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QProcess>
#include <QString>

#include <string>
#include "support/host_python_process.h"

TEST_CASE( "exprs new plugin: native entrypoint suffix follows the platform [R1-scripts-P3-25]",
           "[scripts][w4_70]" )
{
  const QString code = QStringLiteral(
    "import sys\n"
    "sys.path.insert(0, sys.argv[1])\n"
    "import exprs_new_plugin as scaffold\n"
    "parts = scaffold.identifier_parts('org.acme.tool')\n"
    "original_platform = sys.platform\n"
    "checks = []\n"
    "for platform, expected in [('win32', 'liborg_acme_tool.dll'), ('darwin', 'liborg_acme_tool.dylib'), ('linux', 'liborg_acme_tool.so')]:\n"
    "    sys.platform = platform\n"
    "    checks.append(scaffold.native_library_name(parts['target']) == expected)\n"
    "sys.platform = 'win32'\n"
    "manifest = scaffold.build_manifest('cpp_operator', parts, 'x')\n"
    "sys.platform = original_platform\n"
    "print('platform_suffixes=' + str(all(checks)))\n"
    "print('manifest_dll=' + str(manifest.get('entrypoint') == 'liborg_acme_tool.dll'))\n" );

  QProcess process;
  process.setWorkingDirectory( QString::fromUtf8( CMAKE_SOURCE_DIR ) );
  process.setProcessEnvironment( sicnu::test::hostPythonEnvironment() );
  process.start( QStringLiteral( "python3" ),
                 { QStringLiteral( "-c" ), code,
                   QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "scripts" ) ) } );
  REQUIRE( process.waitForFinished( 60000 ) );
  const QString stdoutText = QString::fromUtf8( process.readAllStandardOutput() );
  const QString stderrText = QString::fromUtf8( process.readAllStandardError() );
  INFO( "stdout: " << stdoutText.toStdString() );
  INFO( "stderr: " << stderrText.toStdString() );

  CHECK( process.exitStatus() == QProcess::NormalExit );
  CHECK( process.exitCode() == 0 );
  CHECK( stdoutText.contains( QStringLiteral( "platform_suffixes=True" ) ) );
  CHECK( stdoutText.contains( QStringLiteral( "manifest_dll=True" ) ) );
}
