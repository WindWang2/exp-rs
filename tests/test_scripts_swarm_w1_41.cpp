/***************************************************************************
  tests/test_scripts_swarm_w1_41.cpp — Cluster W1-41 regression case.

  verify_bundle_manifest.py walks the bundle to flag unlisted files and
  symlinked directories. Removing a directory from os.walk's dirs while
  iterating dirs itself skips the NEXT sibling, so two adjacent symlinked
  directories used to leave one unreported (the containment guarantee was
  bypassed). Both must appear in the findings.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>
#include <QTextStream>

#include <filesystem>
#include <string>

TEST_CASE( "two adjacent symlinked directories are both reported",
           "[mixed][w1_41][scripts]" )
{
    QTemporaryDir bundle;
    REQUIRE( bundle.isValid() );
    QTemporaryDir outside;
    REQUIRE( outside.isValid() );

    // The manifest lists no files; the two link dirs must be reported as
    // unlisted/escaping even though os.walk prunes them.
    {
        QFile manifest( bundle.filePath( QStringLiteral( "manifest.json" ) ) );
        REQUIRE( manifest.open( QIODevice::WriteOnly | QIODevice::Text ) );
        QTextStream out( &manifest );
        out << R"({"schema":"sicnu.offline_bundle/1","files":[],"required":[]})";
    }
    const std::string a = bundle.filePath( QStringLiteral( "a_link" ) ).toStdString();
    const std::string b = bundle.filePath( QStringLiteral( "b_link" ) ).toStdString();
    std::filesystem::create_directory_symlink(
      outside.path().toStdString(), a );
    std::filesystem::create_directory_symlink(
      outside.path().toStdString(), b );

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
                   { QStringLiteral( "scripts/verify_bundle_manifest.py" ),
                     bundle.path() } );
    REQUIRE( process.waitForFinished( 60000 ) );
    const QString stdoutText = QString::fromUtf8( process.readAllStandardOutput() );
    const QString stderrText = QString::fromUtf8( process.readAllStandardError() );
    INFO( "stdout: " << stdoutText.toStdString() );
    INFO( "stderr: " << stderrText.toStdString() );

    CHECK( process.exitStatus() == QProcess::NormalExit );
    CHECK( process.exitCode() == 1 ); // findings -> FAIL
    CHECK( stdoutText.contains( QStringLiteral( "a_link" ) ) );
    CHECK( stdoutText.contains( QStringLiteral( "b_link" ) ) );
    CHECK( stdoutText.contains( QStringLiteral( "escapes bundle" ) ) );
}
