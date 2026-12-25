/***************************************************************************
  tests/test_scripts_swarm_w4_54.cpp — Cluster W4-54 regression case.

  audit_i18n_strings.py --auto must fail through a clean typed error when
  ripgrep is absent from PATH (exit 2 + "ripgrep" message), not crash with a
  bare FileNotFoundError traceback; the dead comment regexes stay removed and
  the --files list is read through a closing accessor.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QProcess>
#include <QProcessEnvironment>
#include <QStandardPaths>
#include <QTemporaryDir>

#include <string>
#include "support/host_python_process.h"

TEST_CASE( "audit i18n strings: --auto without ripgrep fails clean, no dead regex, no leaked handle [R1-scripts-P3-10]",
           "[scripts][w4_54][i18n]" )
{
  const QString python = QStandardPaths::findExecutable( QStringLiteral( "python3" ) );
  REQUIRE_FALSE( python.isEmpty() );
  QTemporaryDir emptyBin;
  REQUIRE( emptyBin.isValid() );

  QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
  env.insert( QStringLiteral( "PATH" ), emptyBin.path() );
  QProcess process;
  process.setProcessEnvironment( env );
  process.setWorkingDirectory( QStringLiteral( CMAKE_SOURCE_DIR ) );
  process.setProcessEnvironment( [&] { auto e = process.processEnvironment(); e.remove( QStringLiteral( "PYTHONHOME" ) ); e.remove( QStringLiteral( "PYTHONPATH" ) ); return e; }() );
  process.start( python, { QStringLiteral( "scripts/audit_i18n_strings.py" ),
                           QStringLiteral( "--auto" ) } );
  REQUIRE( process.waitForFinished( 60000 ) );
  const std::string stderrText = process.readAllStandardError().toStdString();

  INFO( "stderr: " << stderrText );
  CHECK( process.exitStatus() == QProcess::NormalExit );
  CHECK( process.exitCode() == 2 );
  CHECK( stderrText.find( "ripgrep" ) != std::string::npos );
  CHECK( stderrText.find( "Traceback" ) == std::string::npos );

  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "scripts/audit_i18n_strings.py" ) ) );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  const QString source = QString::fromUtf8( file.readAll() );
  CHECK_FALSE( source.contains( QStringLiteral( "BLOCK_COMMENT_RE" ) ) );
  CHECK_FALSE( source.contains( QStringLiteral( "LINE_COMMENT_RE" ) ) );
  CHECK_FALSE( source.contains( QStringLiteral( "for l in open(args.files" ) ) );
  CHECK( source.contains( QStringLiteral( "Path(args.files).read_text(" ) ) );
}
