/***************************************************************************
  tests/test_scripts_swarm_w1_40.cpp — Cluster W1-40 regression case.

  overlap_scan.py --base with an unresolvable ref must fail through its typed
  error path (exit 1 + "overlap scan failed"), not crash with a NameError for
  the missing EXIT_FAILURE import.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <QByteArray>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>
#include <QStringList>

#include <string>

TEST_CASE( "overlap_scan reports an unresolvable base instead of a NameError",
           "[mixed][w1_40][scripts]" )
{
    QProcess process;
    process.setWorkingDirectory( QStringLiteral( CMAKE_SOURCE_DIR ) );
    // CTest pins PYTHONHOME/PYTHONPATH to its configured interpreter. Use
    // that interpreter too; a different python3 from PATH fails before the
    // script runs (SRE module mismatch, TEST_INFRA.md #730).
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    QString python = env.value( QStringLiteral( "SICNU_PYTHON_EXECUTABLE" ) );
    if ( python.isEmpty() )
        python = env.value( QStringLiteral( "PYTHONEXECUTABLE" ) );
    if ( python.isEmpty() || !QFileInfo::exists( python ) )
        python = QStringLiteral( "python3" );
    process.setProcessEnvironment( env );
    process.start( python,
                   { QStringLiteral( "scripts/dev/overlap_scan.py" ),
                     QStringLiteral( "--base" ),
                     QStringLiteral( "origin/definitely-not-a-real-ref" ) } );
    REQUIRE( process.waitForFinished( 60000 ) );
    const std::string stderrText =
      process.readAllStandardError().toStdString();
    const std::string stdoutText =
      process.readAllStandardOutput().toStdString();

    INFO( "stdout: " << stdoutText );
    INFO( "stderr: " << stderrText );
    CHECK( process.exitStatus() == QProcess::NormalExit );
    CHECK( process.exitCode() == 1 );
    // The typed failure path ran; the missing-import crash did not.
    CHECK( stderrText.find( "overlap scan failed" ) != std::string::npos );
    CHECK( stderrText.find( "NameError" ) == std::string::npos );
    CHECK( stderrText.find( "EXIT_FAILURE" ) == std::string::npos );
}
