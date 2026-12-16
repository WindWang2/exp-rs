#include <catch2/catch_test_macros.hpp>

#include "stac/qgsstacobjectdetailsdialog.h"
#include "qgswebview.h"
#include "stac/qgsstacasset.h"

#include <QApplication>

namespace
{
QApplication *ensureApp()
{
    if ( !QApplication::instance() )
    {
        static int argc = 1;
        static char name[] = "test_stac_object_details_dialog";
        static char *argv[] = { name, nullptr };
        static QApplication app( argc, argv );
        return &app;
    }
    return qobject_cast<QApplication *>( QApplication::instance() );
}
}

TEST_CASE( "STAC object details dialog can display an asset", "[stac][details]" )
{
    ensureApp();
    QgsStacAsset asset( QStringLiteral( "https://example.test/thumb.png" ),
                        QStringLiteral( "thumb" ), QString(),
                        QStringLiteral( "image/png" ), { QStringLiteral( "thumbnail" ) } );

    QgsStacObjectDetailsDialog dialog;
    dialog.setContentFromStacAsset( QStringLiteral( "thumbnail" ), &asset );

    auto *webView = dialog.findChild<QgsWebView *>( QStringLiteral( "mWebView" ) );
    REQUIRE( webView != nullptr );
    CHECK( webView->toHtml().contains( QStringLiteral( "https://example.test/thumb.png" ) ) );
}
