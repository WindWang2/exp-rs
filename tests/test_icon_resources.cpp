/// test_icon_resources.cpp — smoke coverage for every icon alias in the qrc (#2321)
///
/// The vowel-stripped alias vocabulary (r_ster_c_lc) carried no mapping table
/// and no compile-time checking: eighteen bare literals in source pointed at
/// aliases that do not exist and rendered as blank icons. This suite is the
/// runtime half of the contract — every alias the qrc declares must resolve
/// to a non-null icon through the generated SicnuIcons constants. X-UI-01 is
/// the static half (alias files exist, header in sync, no bare literals).
#include <catch2/catch_test_macros.hpp>

#include <QGuiApplication>
#include <QIcon>
#include <QPixmap>

#include "sicnu_icons.h"

namespace
{
// One QGuiApplication per process — QIcon::pixmap needs a GUI backend
// (offscreen in CI).
struct GuiFixture
{
    GuiFixture()
    {
        if ( !qApp )
        {
            static int argc = 1;
            static char arg0[] = "test_icon_resources";
            static char *argv[] = { arg0, nullptr };
            app = new QGuiApplication( argc, argv );
        }
    }
    QGuiApplication *app = nullptr;
};
} // namespace

TEST_CASE( "every qrc alias resolves to a non-null icon", "[icons][resources][smoke]" )
{
    GuiFixture gui;
    // kAliasCensus is generated alongside the constants from the same qrc
    // parse — full coverage by construction, never a hand-maintained list.
    REQUIRE( SicnuIcons::kAliasCensus.size() >= 200 );
    int checked = 0;
    for ( const auto &entry : SicnuIcons::kAliasCensus )
    {
        INFO( entry.first.toStdString() );
        const QIcon icon( entry.second );
        CHECK( !icon.isNull() );
        if ( !icon.isNull() )
            CHECK( !icon.pixmap( 16, 16 ).isNull() );
        ++checked;
    }
    CHECK( checked == SicnuIcons::kAliasCensus.size() );
}
