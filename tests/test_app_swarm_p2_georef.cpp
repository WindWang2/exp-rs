// test_app_swarm_p2_georef.cpp — regression case for the georeferencer P2
// finding (issue #2164, goal-01 R7):
//   F-S-app-georeferencer-04-01 — the first run (no QSettings) restored
//                     syncZoom as ON, contradicting the documented safe
//                     default OFF (cross-CRS zoom coupling scrambles pick
//                     coordinates).
#include <catch2/catch_test_macros.hpp>

#include "app/georeferencer/rs_georeferencing_session.h"

#include <QSettings>
#include <QString>

TEST_CASE( "F-S-app-georeferencer-04-01: first-run sync zoom defaults OFF",
           "[app][swarm_p2][georef]" )
{
    // The snapshot's own default.
    RsGeoreferencingSession::WorkflowSnapshot snapshot;
    CHECK( snapshot.syncZoom == false );

    // And the settings restore path with no stored value (first run).
    QSettings().remove( QStringLiteral( "Georeferencer/syncZoom" ) );
    RsGeoreferencingSession session;
    CHECK( session.restoreWorkflow().syncZoom == false );

    // An explicitly stored ON value still wins.
    QSettings().setValue( QStringLiteral( "Georeferencer/syncZoom" ), true );
    CHECK( session.restoreWorkflow().syncZoom == true );
    QSettings().remove( QStringLiteral( "Georeferencer/syncZoom" ) );
}
