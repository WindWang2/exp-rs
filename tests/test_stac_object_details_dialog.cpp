#include <catch2/catch_test_macros.hpp>

#include "stac/qgsstacobjectdetailsdialog.h"
#include "qgswebview.h"
#include "stac/qgsstacasset.h"

#include <QApplication>
#include <QFile>
#include <QTemporaryDir>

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
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const QString href = dir.filePath( QStringLiteral( "thumb.png" ) );
    QFile file( href );
    REQUIRE( file.open( QIODevice::WriteOnly ) );
    file.write( QByteArray::fromBase64( "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mNk+M9QDwADhgGAWjR9awAAAABJRU5ErkJggg==" ) );
    file.close();

    QgsStacAsset asset( href, QStringLiteral( "thumb" ), QString(),
                        QStringLiteral( "image/png" ), { QStringLiteral( "thumbnail" ) } );

    QgsStacObjectDetailsDialog dialog;
    dialog.setContentFromStacAsset( QStringLiteral( "thumbnail" ), &asset );

    auto *webView = dialog.findChild<QgsWebView *>( QStringLiteral( "mWebView" ) );
    REQUIRE( webView != nullptr );
    CHECK( webView->toHtml().count( QStringLiteral( "<img" ) ) == 1 );
}

TEST_CASE( "STAC thumbnail href cannot inject markup", "[stac][details]" )
{
    ensureApp();
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const QString href = dir.path() + QStringLiteral( "/thumb.png\"><h1>injected<x x=\"" );
#ifndef _WIN32
    // Windows forbids `"`<`>` in file names, so the payload file cannot exist
    // there. That costs no coverage: the assertion targets HTML escaping of
    // the href STRING, and the generation path never checks file existence.
    QFile file( href );
    REQUIRE( file.open( QIODevice::WriteOnly ) );
    file.write( QByteArray::fromBase64( "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mNk+M9QDwADhgGAWjR9awAAAABJRU5ErkJggg==" ) );
    file.close();
#endif

    QgsStacAsset asset( href, QStringLiteral( "thumb" ), QString(),
                        QStringLiteral( "image/png" ), { QStringLiteral( "thumbnail" ) } );
    QgsStacObjectDetailsDialog dialog;
    dialog.setContentFromStacAsset( QStringLiteral( "thumbnail" ), &asset );

    auto *webView = dialog.findChild<QgsWebView *>( QStringLiteral( "mWebView" ) );
    REQUIRE( webView != nullptr );
    CHECK_FALSE( webView->toHtml().contains( QStringLiteral( ">injected<" ) ) );
}
