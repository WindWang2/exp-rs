// test_app_wave5_export_behavior.cpp — wave-5 behavioral regression for the
// #2725 export-failure fix (offscreen dialog lane, mirrors
// test_data_doctor_dialog.cpp): exportReport writes via QFile (QString path)
// and reports failure instead of silently returning true.
#include <catch2/catch_test_macros.hpp>

#include "app/dialogs/data_doctor_dialog.h"

#include <QCoreApplication>
#include <QFile>
#include <QTemporaryDir>

namespace
{

void ensureQgisApplication()
{
    static int argc = 1;
    static char argv0[] = "test_app_wave5_export_behavior";
    static char *argv[] = { argv0, nullptr };
    if ( !QCoreApplication::instance() )
        new QCoreApplication( argc, argv );
}

} // namespace

TEST_CASE( "wave5 #2725: export to an unwritable path reports failure (wave5)",
           "[data_doctor][dialog][export][wave5]" )
{
    ensureQgisApplication();
    sicnu::app::DataDoctorDialog dialog;

    // A directory path can never be opened WriteOnly by QFile — the pre-#2725
    // ofstream path reported the same refusal, but the caller ignored it.
    CHECK_FALSE( dialog.exportReport( QCoreApplication::instance()->applicationDirPath(),
                                      QStringLiteral( "json" ) ) );
}

TEST_CASE( "wave5 #2725: export to a real path succeeds and writes content (wave5)",
           "[data_doctor][dialog][export][wave5]" )
{
    ensureQgisApplication();
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    sicnu::app::DataDoctorDialog dialog;

    const QString target = dir.filePath( QStringLiteral( "report.json" ) );
    CHECK( dialog.exportReport( target, QStringLiteral( "json" ) ) );
    QFile written( target );
    REQUIRE( written.open( QIODevice::ReadOnly ) );
    const QByteArray bytes = written.readAll();
    CHECK( bytes.size() > 0 );
}
