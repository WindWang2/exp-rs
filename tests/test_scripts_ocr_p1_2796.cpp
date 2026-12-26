/***************************************************************************
  tests/test_scripts_ocr_p1_2796.cpp — the ELF dependency reporter must
  degrade corrupt bundles to typed "unparsed" entries (#2796): every read
  length comes from external header fields, so a hostile bundle used to
  drive multi-GB read allocations or an uncaught OverflowError/MemoryError
  (uncaught → traceback → non-zero exit), aborting the packaging/audit flow
  instead of reporting.
 ***************************************************************************/
#include <catch2/catch_test_macros.hpp>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QIODevice>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QProcess>
#include <QTemporaryDir>

namespace {

int &appArgc()
{
    static int argc = 1;
    return argc;
}
char appArgv0[] = "test_scripts_ocr_p1_2796";
char *appArgv[] = {appArgv0, nullptr};

void ensure_app()
{
    if ( !QCoreApplication::instance() )
        new QCoreApplication( appArgc(), appArgv );
}

/// Minimal 64-bit LSB ELF header skeleton with the section header table
/// fields at their fixed offsets.
QByteArray elfSkeleton( quint64 eShoff, quint16 eShentsize, quint16 eShnum )
{
    QByteArray data( 64, '\0' );
    data[0] = 0x7f; data[1] = 'E'; data[2] = 'L'; data[3] = 'F';
    data[4] = 2;  // ELFCLASS64
    data[5] = 1;  // little-endian
    auto put16 = [ &data ]( int offset, quint16 v ) {
        data[offset] = char( v & 0xff );
        data[offset + 1] = char( ( v >> 8 ) & 0xff );
    };
    auto put64 = [ &data ]( int offset, quint64 v ) {
        for ( int i = 0; i < 8; ++i )
            data[offset + i] = char( ( v >> ( 8 * i ) ) & 0xff );
    };
    put16( 0x3A, eShentsize );
    put16( 0x3C, eShnum );
    put64( 0x28, eShoff );
    return data;
}

struct RunResult
{
    int exitCode = -1;
    QString stdoutText;
    QString jsonPath;
};

RunResult runReporter( const QString &bundleDir, const QString &outPath )
{
    ensure_app();
    RunResult run;
    const QString script = QStringLiteral( CMAKE_SOURCE_DIR ) +
                           QStringLiteral( "/scripts/report_bundle_dependencies.py" );
    // The ctest environment pins PYTHONHOME/PYTHONPATH to the managed
    // CPython and exports SICNU_PYTHON_EXECUTABLE for that same tree —
    // launching a bare "python3" there mismatches the interpreter and dies
    // at startup. Use the pinned interpreter when the suite provides one.
    const QString python = qEnvironmentVariable( "SICNU_PYTHON_EXECUTABLE" ).isEmpty()
                               ? QStringLiteral( "python3" )
                               : qEnvironmentVariable( "SICNU_PYTHON_EXECUTABLE" );
    QProcess process;
    process.setProgram( python );
    process.setArguments( { script, QStringLiteral( "--bundle" ), bundleDir,
                            QStringLiteral( "--out" ), outPath } );
    process.start();
    const bool finished = process.waitForFinished( 120000 );
    run.exitCode = finished ? process.exitCode() : -1;
    run.stdoutText = QString::fromUtf8( process.readAllStandardOutput() );
    run.jsonPath = outPath;
    return run;
}

QJsonArray reportEntries( const QString &jsonPath )
{
    QFile file( jsonPath );
    REQUIRE( file.open( QIODevice::ReadOnly ) );
    const QJsonDocument doc = QJsonDocument::fromJson( file.readAll() );
    return doc.object().value( QStringLiteral( "dependencies" ) ).toArray();
}

} // namespace

TEST_CASE( "corrupt ELF bundles degrade to typed unparsed entries (_ocr_p1_2796)",
           "[scripts][ocr_p1_2796]" )
{
    ensure_app();
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    const QString bundle = tmp.filePath( QStringLiteral( "bundle" ) );
    REQUIRE( QDir().mkpath( bundle + QStringLiteral( "/bin" ) ) );

    SECTION( "section header table length beyond the file is typed, not attempted" )
    {
        // e_shentsize * e_shnum = ~4 GiB read request on a 64-byte file: the
        // table bounds check must reject it before any sized read happens.
        QFile elf( bundle + QStringLiteral( "/bin/huge_table" ) );
        REQUIRE( elf.open( QIODevice::WriteOnly ) );
        const QByteArray data = elfSkeleton( 0xFFFFFFFFFFFF0000ULL, 0xFFFF, 0xFFFF );
        REQUIRE( elf.write( data ) == data.size() );
        elf.close();

        const QString out = tmp.filePath( QStringLiteral( "report_table.json" ) );
        const RunResult run = runReporter( bundle, out );
        REQUIRE( run.exitCode == 0 );
        bool sawTyped = false;
        for ( const QJsonValue &value : reportEntries( out ) )
        {
            const QJsonObject entry = value.toObject();
            if ( entry.value( QStringLiteral( "file" ) ).toString()
                 == QStringLiteral( "bin/huge_table" ) )
            {
                sawTyped = true;
                REQUIRE( entry.value( QStringLiteral( "status" ) ).toString()
                         == QStringLiteral( "unparsed" ) );
                REQUIRE( entry.value( QStringLiteral( "reason" ) ).toString()
                         .contains( QStringLiteral( "section header table out of bounds" ) ) );
            }
        }
        REQUIRE( sawTyped );
    }

    SECTION( "64-bit section size beyond the file is typed, no OverflowError escape" )
    {
        // A parseable header table whose only section declares sh_size near
        // 2^64: the old parser handed that straight to read() → uncaught
        // OverflowError → traceback → non-zero exit.
        QFile elf( bundle + QStringLiteral( "/bin/huge_section" ) );
        REQUIRE( elf.open( QIODevice::WriteOnly ) );
        // Header (64 bytes) followed by one real section header entry at
        // offset 64, so the table bounds check passes and the hostile field
        // is caught by the per-section check instead.
        QByteArray data = elfSkeleton( 64, 64, 1 );
        data.resize( 128 ); // zero-filled: one Elf64_Shdr right behind the header
        auto put64 = [ &data ]( int offset, quint64 v ) {
            for ( int i = 0; i < 8; ++i )
                data[offset + i] = char( ( v >> ( 8 * i ) ) & 0xff );
        };
        put64( 96, 0xFFFFFFFFFFFFFF00ULL ); // sh_size at 64 + Elf64_Shdr::sh_size (0x20)
        REQUIRE( elf.write( data ) == data.size() );
        elf.close();

        const QString out = tmp.filePath( QStringLiteral( "report_section.json" ) );
        const RunResult run = runReporter( bundle, out );
        REQUIRE( run.exitCode == 0 );
        bool sawTyped = false;
        for ( const QJsonValue &value : reportEntries( out ) )
        {
            const QJsonObject entry = value.toObject();
            if ( entry.value( QStringLiteral( "file" ) ).toString()
                 == QStringLiteral( "bin/huge_section" ) )
            {
                sawTyped = true;
                REQUIRE( entry.value( QStringLiteral( "status" ) ).toString()
                         == QStringLiteral( "unparsed" ) );
                REQUIRE( entry.value( QStringLiteral( "reason" ) ).toString()
                         .contains( QStringLiteral( "section out of bounds" ) ) );
            }
        }
        REQUIRE( sawTyped );
    }

    SECTION( "control: a real ELF still reports its dependencies" )
    {
        // The test binary itself is a real ELF with DT_NEEDED entries; the
        // reporter must keep classifying it (shipped/host/unresolved), not
        // degrade real products to unparsed.
        QFile self( QCoreApplication::applicationDirPath() +
                    QStringLiteral( "/test_scripts_ocr_p1_2796" ) );
        REQUIRE( self.exists() );
        REQUIRE( self.copy( bundle + QStringLiteral( "/bin/real_binary" ) ) );

        const QString out = tmp.filePath( QStringLiteral( "report_real.json" ) );
        const RunResult run = runReporter( bundle, out );
        REQUIRE( run.exitCode == 0 );
        REQUIRE( run.stdoutText.contains( QStringLiteral( "1 scanned files" ) ) );
    }
}
