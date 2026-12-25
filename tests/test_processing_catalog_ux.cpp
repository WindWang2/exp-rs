// Workbench 10.0 — rs: operator catalog UX (goal WP-F)
//
// Covers: catalog population from the live registry, search over
// name/description/id, modality filter wiring, recent-list persistence cap
// and favorites toggling (QSettings scoped to the test's org/app names so
// the user's real settings are untouched).
#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>

#include "app/shell/rs_operator_catalog_panel.h"

#include "operators/rs/rs_operators_init.h"

#include <QLineEdit>
#include <QApplication>
#include <QListWidget>
#include <QMenu>
#include <QKeyEvent>
#include <QSettings>
#include <QTimer>

using sicnu::app::RsOperatorCatalogPanel;

namespace
{

int fake_argc = 1;
char fake_argv0[] = "test_processing_catalog_ux";
char *fake_argv[] = { fake_argv0, nullptr };

} // namespace

int main( int argc, char *argv[] )
{
    if ( !QCoreApplication::instance() )
    {
        QCoreApplication::setOrganizationName( QStringLiteral( "sicnu-tests" ) );
        QCoreApplication::setApplicationName( QStringLiteral( "rs-catalog-ux-%1" )
                                                  .arg( QCoreApplication::applicationPid() ) );
        new QApplication( fake_argc, fake_argv ); // QT_QPA_PLATFORM=offscreen
    }
    sicnu::operators::rs::initBuiltinRsOperators();
    const int result = Catch::Session().run( argc, argv );
    // Clean the settings this test wrote (org/app names are test-scoped).
    QSettings( QStringLiteral( "sicnu-tests" ),
               QStringLiteral( "rs-catalog-ux-%1" ).arg( QCoreApplication::applicationPid() ) )
        .clear();
    return result;
}

TEST_CASE( "catalog lists registered operators", "[catalog_ux][workbench10]" )
{
    RsOperatorCatalogPanel panel;

    const QStringList all = panel.visibleOperatorIds();
    REQUIRE( all.size() > 0 );
    CHECK( all.contains( QStringLiteral( "rs:spectral_index" ) ) );
}

TEST_CASE( "catalog search narrows to matching ids", "[catalog_ux][workbench10]" )
{
    RsOperatorCatalogPanel panel;
    QLineEdit *search = panel.findChild<QLineEdit *>( QStringLiteral( "rsOperatorCatalogSearch" ) );
    REQUIRE( search != nullptr );

    search->setText( QStringLiteral( "zonal" ) );
    const QStringList narrowed = panel.visibleOperatorIds();
    REQUIRE_FALSE( narrowed.isEmpty() );
    for ( const QString &id : narrowed )
        CHECK( id.contains( QStringLiteral( "zonal" ), Qt::CaseInsensitive ) );

    // Clearing restores the full catalog.
    search->clear();
    CHECK( panel.visibleOperatorIds().size() > narrowed.size() );
}

TEST_CASE( "recent list is capped and settings-backed", "[catalog_ux][workbench10]" )
{
    // Isolate from the favorites case and any earlier write in this process.
    QSettings().clear();

    RsOperatorCatalogPanel panel;
    for ( int i = 0; i < 20; ++i )
        panel.noteOperatorRun( QStringLiteral( "rs:catalog_probe_%1" ).arg( i ) );
    const QStringList recent = panel.recentOperators();
    CHECK( recent.size() <= 12 );
    CHECK( recent.first() == QStringLiteral( "rs:catalog_probe_19" ) );

    // Write-path proof: noteOperatorRun must persist through QSettings, not
    // only mutate the in-memory list. A fresh panel — whose constructor has
    // no access to the first panel — reads back the identical ordered list,
    // and the raw settings key carries the same content.
    RsOperatorCatalogPanel rebuilt;
    CHECK( rebuilt.recentOperators() == recent );
    CHECK( QSettings().value( QStringLiteral( "workbench/processing/recent" ) ).toStringList()
           == recent );

    QSettings().clear();
}

TEST_CASE( "favorites persist through a panel rebuild", "[catalog_ux][workbench10]" )
{
    QSettings().clear();

    QSettings settings;
    settings.setValue( QStringLiteral( "workbench/processing/favorites" ),
                       QStringList{ QStringLiteral( "rs:spectral_index" ) } );

    RsOperatorCatalogPanel panel;
    CHECK( panel.favoriteOperators().contains( QStringLiteral( "rs:spectral_index" ) ) );

    settings.clear();
}

TEST_CASE( "favorite toggling writes settings a rebuilt panel reads back",
           "[catalog_ux][workbench10]" )
{
    QSettings().clear();

    RsOperatorCatalogPanel panel;
    REQUIRE( panel.favoriteOperators().isEmpty() );

    // Drive the real write path: the list's context menu is the only
    // caller of the private toggleFavorite, so the Favorite action must be
    // activated through the menu the way the user does. The single-shot
    // fires inside the menu's nested exec loop.
    QListWidget *list = panel.findChild<QListWidget *>( QStringLiteral( "rsOperatorCatalogList" ) );
    REQUIRE( list != nullptr );
    QListWidgetItem *target = nullptr;
    for ( int i = 0; i < list->count(); ++i )
    {
        if ( list->item( i )->data( Qt::UserRole ).toString() == QStringLiteral( "rs:spectral_index" ) )
        {
            target = list->item( i );
            break;
        }
    }
    REQUIRE( target != nullptr );

    // Offscreen popup activation is not guaranteed before the nested exec
    // loop starts: poll for the visible QMenu and trigger Favorite once shown.
    // A 5 s failsafe closes any menu so the test can never hang on menu.exec().
    QTimer menuDriver;
    menuDriver.setInterval( 20 );
    QObject::connect( &menuDriver, &QTimer::timeout, [ &menuDriver ] {
        for ( QWidget *w : QApplication::topLevelWidgets() )
        {
            auto *menu = qobject_cast<QMenu *>( w );
            if ( menu && menu->isVisible() && !menu->actions().isEmpty() )
            {
                menuDriver.stop();
                QAction *act = menu->actions().first();
                menu->setActiveAction( act );
                // QMenu::exec returns an action via its keyboard/mouse activation
                // path (plain QAction::trigger leaves exec open until close()).
                QKeyEvent press( QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier );
                QCoreApplication::sendEvent( menu, &press );
                if ( menu->isVisible() )
                    menu->close();
                return;
            }
        }
    } );
    menuDriver.start();
    QTimer::singleShot( 5000, [] {
        for ( QWidget *w : QApplication::topLevelWidgets() )
            if ( auto *menu = qobject_cast<QMenu *>( w ) )
                menu->close();
    } );
    emit list->customContextMenuRequested( list->visualItemRect( target ).center() );
    QCoreApplication::processEvents();

    CHECK( panel.favoriteOperators().contains( QStringLiteral( "rs:spectral_index" ) ) );
    CHECK( QSettings().value( QStringLiteral( "workbench/processing/favorites" ) ).toStringList()
               .contains( QStringLiteral( "rs:spectral_index" ) ) );

    // The roundtrip: a panel constructed after the write must read the
    // favorite back from settings alone.
    RsOperatorCatalogPanel rebuilt;
    CHECK( rebuilt.favoriteOperators().contains( QStringLiteral( "rs:spectral_index" ) ) );

    QSettings().clear();
}
