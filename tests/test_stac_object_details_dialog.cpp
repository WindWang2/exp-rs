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
    // The FILE name stays legal on every platform (#2815): the markup
    // payload is appended to the href AFTER the real path, which is exactly
    // the string the dialog must escape when it builds the <img> markup.
    const QString imagePath = dir.path() + QStringLiteral( "/thumb_inject.png" );
    QFile file( imagePath );
    REQUIRE( file.open( QIODevice::WriteOnly ) );
    file.write( QByteArray::fromBase64( "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mNk+M9QDwADhgGAWjR9awAAAABJRU5ErkJggg==" ) );
    file.close();
    const QString href = imagePath + QStringLiteral( "\"><h1>injected<x x=\"" );

    QgsStacAsset asset( href, QStringLiteral( "thumb" ), QString(),
                        QStringLiteral( "image/png" ), { QStringLiteral( "thumbnail" ) } );
    QgsStacObjectDetailsDialog dialog;
    dialog.setContentFromStacAsset( QStringLiteral( "thumbnail" ), &asset );

    auto *webView = dialog.findChild<QgsWebView *>( QStringLiteral( "mWebView" ) );
    REQUIRE( webView != nullptr );
    CHECK_FALSE( webView->toHtml().contains( QStringLiteral( ">injected<" ) ) );
}
