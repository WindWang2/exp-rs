// test_app_swarm_p2_georef.cpp — regression case for the georeferencer P2
// finding (issue #2164, goal-01 R7):
//   F-S-app-georeferencer-04-01 — the first run (no QSettings) restored
//                     syncZoom as ON, contradicting the documented safe
//                     default OFF (cross-CRS zoom coupling scrambles pick
//                     coordinates).
#include <QFileInfo>
#include <catch2/catch_test_macros.hpp>

#include "app/georeferencer/rs_georeferencing_session.h"

#include <QSettings>
#include <QTemporaryDir>
#include <QString>

TEST_CASE( "F-S-app-georeferencer-04-01: first-run sync zoom defaults OFF",
           "[app][swarm_p2][georef]" )
{
    // Hermetic settings: redirect every default-constructed QSettings into a
    // temp INI tree so the case never touches the host user store.
    QTemporaryDir settingsDir;
    REQUIRE( settingsDir.isValid() );
    const QSettings::Format prevFormat = QSettings::defaultFormat();
    const QString prevIniDir =
        QFileInfo( QSettings( QSettings::IniFormat, QSettings::UserScope, nullptr ).fileName() ).absolutePath();
    struct SettingsScopeGuard
    {
        QSettings::Format fmt;
        QString iniDir;
        ~SettingsScopeGuard()
        {
            QSettings::setPath( QSettings::IniFormat, QSettings::UserScope, iniDir );
            QSettings::setDefaultFormat( fmt );
        }
    } settingsGuard{ prevFormat, prevIniDir };
    QSettings::setDefaultFormat( QSettings::IniFormat );
    QSettings::setPath( QSettings::IniFormat, QSettings::UserScope, settingsDir.path() );

    // The snapshot's own default.
    RsGeoreferencingSession::WorkflowSnapshot snapshot;
    CHECK( snapshot.syncZoom == false );

    // And the settings restore path with no stored value (first run).
    RsGeoreferencingSession session;
    CHECK( session.restoreWorkflow( 0 ).syncZoom == false );

    // An explicitly stored ON value still wins.
    QSettings().setValue( QStringLiteral( "Georeferencer/ImageToMap/syncZoom" ), true );
    CHECK( session.restoreWorkflow( 0 ).syncZoom == true );

    // default format and IniFormat path restored by settingsGuard above
}
