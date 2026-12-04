// test_preferences_outputs.cpp — Outputs management track (GOAL 05 / WP-E):
// the "Generated Outputs" preferences page persists its three keys
// (defaultDownloadDir / retentionDays / quotaMB) and reloads them; the
// policy stays configuration-only (no startup cleanup is wired anywhere).
#include <catch2/catch_test_macros.hpp>

#include <QApplication>
#include <QLineEdit>
#include <QSettings>
#include <QSpinBox>

#include "app/dialogs/preferences_dialog.h"
#include "support/qsettings_redirect.h"

namespace
{

void ensureApp()
{
    static int argc = 1;
    static char name[] = "test_preferences_outputs";
    static char *argv[] = { name, nullptr };
    if ( !QCoreApplication::instance() )
        new QApplication( argc, argv );
    QCoreApplication::setOrganizationName( QStringLiteral( "sicnu-tests" ) );
    QCoreApplication::setApplicationName( QStringLiteral( "preferences-outputs" ) );
    QSettings::setDefaultFormat( QSettings::IniFormat );
}

constexpr const char *kDirKey = "preferences/outputs/defaultDownloadDir";
constexpr const char *kDaysKey = "preferences/outputs/retentionDays";
constexpr const char *kQuotaKey = "preferences/outputs/quotaMB";

} // namespace

TEST_CASE( "the Generated Outputs page persists its three preference keys",
           "[outputs][preferences]" )
{
    ensureApp();
    exprs_test::QSettingsUserRootRedirect redirect;

    // Isolate: clean slate for the three keys.
    QSettings().remove( QStringLiteral( "preferences/outputs" ) );

    {
        PreferencesDialog dialog;
        dialog.setDefaultDownloadDir( QStringLiteral( "/tmp/deliveries" ) );
        dialog.setRetentionDays( 14 );
        dialog.setQuotaMB( 512 );
        dialog.saveSettings();
    }

    QSettings settings;
    REQUIRE( settings.value( QLatin1String( kDirKey ) ).toString() == QStringLiteral( "/tmp/deliveries" ) );
    REQUIRE( settings.value( QLatin1String( kDaysKey ) ).toInt() == 14 );
    REQUIRE( settings.value( QLatin1String( kQuotaKey ) ).toInt() == 512 );

    // A FRESH dialog loads the persisted values (not defaults).
    {
        PreferencesDialog dialog;
        dialog.loadSettings();
        REQUIRE( dialog.defaultDownloadDir() == QStringLiteral( "/tmp/deliveries" ) );
        REQUIRE( dialog.retentionDays() == 14 );
        REQUIRE( dialog.quotaMB() == 512 );
    }

    // Defaults when nothing persisted: 7 days (GOAL), quota off (0).
    QSettings().remove( QStringLiteral( "preferences/outputs" ) );
    {
        PreferencesDialog dialog;
        dialog.loadSettings();
        REQUIRE( dialog.retentionDays() == 7 );
        REQUIRE( dialog.quotaMB() == 0 );
        REQUIRE( dialog.defaultDownloadDir().isEmpty() );
    }

    // Widget objectNames exist as test hooks.
    PreferencesDialog dialog;
    REQUIRE( dialog.findChild<QLineEdit *>( QStringLiteral( "preferencesOutputsDownloadDir" ) ) != nullptr );
    REQUIRE( dialog.findChild<QSpinBox *>( QStringLiteral( "preferencesOutputsRetentionDays" ) ) != nullptr );
    REQUIRE( dialog.findChild<QSpinBox *>( QStringLiteral( "preferencesOutputsQuotaMb" ) ) != nullptr );

    QSettings().remove( QStringLiteral( "preferences/outputs" ) );
}
