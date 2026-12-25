// test_export_crypto_dialog.cpp — ExportCryptoDialog offscreen suite
// (GOAL 04 / WP-C, gate 3). Headless QApplication: strength hint updates,
// mismatch keeps Pack disabled, runPack() drives the REAL ExportArchive
// path (vault written / typed failure), done() wipes both password fields
// (不记忆口令).
#include <catch2/catch_test_macros.hpp>

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QLineEdit>
#include <QPushButton>
#include <QTemporaryDir>

#include <filesystem>
#include <fstream>

#include "app/dialogs/export_crypto_dialog.h"

namespace
{

/// done() is protected; the wipe-on-close contract needs a test seam.
class TestableExportCryptoDialog : public ExportCryptoDialog
{
public:
    void closeForTest() { done( QDialog::Accepted ); }
};

void ensureQtApplication()
{
    if ( QApplication::instance() != nullptr )
        return;
    static int argc = 1;
    static char name[] = "test_export_crypto_dialog";
    static char *argv[] = { name, nullptr };
    // offscreen platform is pinned by the ctest environment
    static auto *application = new QApplication( argc, argv );
    ( void ) application;
}

} // namespace

TEST_CASE( "ExportCryptoDialog strength hint, confirmation gate, pack path and wipe",
           "[export_crypto_dialog]" )
{
    ensureQtApplication();
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );

    const QString sourceDir = dir.filePath( QStringLiteral( "export" ) );
    REQUIRE( QDir().mkpath( sourceDir ) );
    {
        QFile file( sourceDir + QStringLiteral( "/result.tif" ) );
        REQUIRE( file.open( QIODevice::WriteOnly | QIODevice::Truncate ) );
        REQUIRE( file.write( "fake-payload", 12 ) == 12 );
    }
    const QString vaultPath = dir.filePath( QStringLiteral( "export.vault" ) );

    TestableExportCryptoDialog dialog;
    auto *passwordEdit = dialog.findChild<QLineEdit *>( QStringLiteral( "passwordEdit" ) );
    auto *confirmEdit = dialog.findChild<QLineEdit *>( QStringLiteral( "confirmPasswordEdit" ) );
    auto *packButton = dialog.findChild<QPushButton *>( QStringLiteral( "packVaultButton" ) );
    REQUIRE( passwordEdit != nullptr );
    REQUIRE( confirmEdit != nullptr );
    REQUIRE( packButton != nullptr );

    // initial state: Pack disabled, neutral strength
    CHECK( dialog.strengthLabel() == ExportCryptoDialog::tr( "—" ) );
    CHECK_FALSE( packButton->isEnabled() );

    dialog.setSourceDirectory( sourceDir );
    dialog.setVaultPath( vaultPath );

    SECTION( "weak password hints 弱, strong hints 强" )
    {
        passwordEdit->setText( QStringLiteral( "abc" ) );
        confirmEdit->setText( QStringLiteral( "abc" ) );
        CHECK( dialog.strengthLabel().contains( QObject::tr( "弱" ) ) );
        passwordEdit->setText( QStringLiteral( "Str0ng!Passphrase#2026" ) );
        confirmEdit->setText( QStringLiteral( "Str0ng!Passphrase#2026" ) );
        CHECK( dialog.strengthLabel().contains( QObject::tr( "强" ) ) );
        CHECK( dialog.password() == QStringLiteral( "Str0ng!Passphrase#2026" ) );
        CHECK( dialog.passwordsMatch() );
        CHECK( packButton->isEnabled() );
    }

    SECTION( "mismatch keeps Pack disabled; matching enables it" )
    {
        passwordEdit->setText( QStringLiteral( "one" ) );
        confirmEdit->setText( QStringLiteral( "two" ) );
        CHECK_FALSE( dialog.passwordsMatch() );
        CHECK_FALSE( packButton->isEnabled() );
        confirmEdit->setText( QStringLiteral( "one" ) );
        CHECK( packButton->isEnabled() );
    }

    SECTION( "runPack packs a real vault through ExportArchive" )
    {
        passwordEdit->setText( QStringLiteral( "correct horse battery staple" ) );
        confirmEdit->setText( QStringLiteral( "correct horse battery staple" ) );
        const sicnu::outputs::ExportArchiveResult result = dialog.runPack();
        REQUIRE( result.ok );
        REQUIRE( result.entryCount == 1 );
        REQUIRE( std::filesystem::exists( vaultPath.toStdString() ) );
    }

    SECTION( "runPack reports typed failure on a missing source directory" )
    {
        dialog.setSourceDirectory( dir.filePath( QStringLiteral( "no-such-dir" ) ) );
        passwordEdit->setText( QStringLiteral( "pw" ) );
        confirmEdit->setText( QStringLiteral( "pw" ) );
        const sicnu::outputs::ExportArchiveResult result = dialog.runPack();
        CHECK_FALSE( result.ok );
        CHECK( result.error == sicnu::outputs::VaultError::IoError );
    }

    // 不记忆口令: closing the dialog wipes both fields
    passwordEdit->setText( QStringLiteral( "leaving-secret" ) );
    confirmEdit->setText( QStringLiteral( "leaving-secret" ) );
    dialog.closeForTest();
    CHECK( dialog.password().isEmpty() );
    CHECK( dialog.confirmedPassword().isEmpty() );
}
