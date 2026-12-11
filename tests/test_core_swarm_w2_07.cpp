/***************************************************************************
  tests/test_core_swarm_w2_07.cpp — Cluster W2-07 regression cases.

  Pins the locally observable repairs from this cluster:
    * QgsMapRendererCache's hasAnyCacheImage/dependentLayers take the cache
      mutex (locking is exercised by the calls; the race itself needs TSan)
      (R1-core-P2-80);
    * erasing a layer's results also removes its annotation entries from the
      spatial index, so later queries cannot dereference freed details
      (R1-core-P2-81).
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include "annotations/qgsrenderedannotationitemdetails.h"
#include "maprenderer/qgsmaprenderercache.h"
#include "maprenderer/qgsrendereditemresults.h"
#include "qgsrendercontext.h"
#include "qgsrectangle.h"

#include <QImage>
#include <QList>
#include <QString>

TEST_CASE( "map renderer cache queries use the cache and stay consistent",
           "[core][w2_07][cache]" )
{
    QgsMapRendererCache cache;
    cache.init( QgsRectangle( 0, 0, 100, 100 ), 1000.0 );
    cache.setCacheImage( QStringLiteral( "layer-1" ), QImage( 4, 4, QImage::Format_ARGB32 ) );

    // Both calls take mMutex now; a regression (deadlock or missing cache)
    // fails here.
    CHECK( cache.hasAnyCacheImage( QStringLiteral( "layer-1" ), 0.0, 0.0 ) );
    CHECK( cache.dependentLayers( QStringLiteral( "layer-1" ) ).isEmpty() );
    CHECK_FALSE( cache.hasAnyCacheImage( QStringLiteral( "missing" ), 0.0, 0.0 ) );

    cache.clear();
    CHECK_FALSE( cache.hasAnyCacheImage( QStringLiteral( "layer-1" ), 0.0, 0.0 ) );
}

TEST_CASE( "erasing layer results also drops its annotation index entries",
           "[core][w2_07][rendereditems]" )
{
    QgsRenderedItemResults results( QgsRectangle( 0, 0, 100, 100 ) );

    auto *annotation = new QgsRenderedAnnotationItemDetails( QStringLiteral( "layer-a" ),
                                                             QStringLiteral( "item-1" ) );
    annotation->setBoundingBox( QgsRectangle( 10, 10, 20, 20 ) );

    QgsRenderContext context;
    results.appendResults( QList<QgsRenderedItemDetails *>{ annotation }, context );

    REQUIRE( results.renderedAnnotationItemsInBounds( QgsRectangle( 0, 0, 100, 100 ) ).size() == 1 );

    results.eraseResultsFromLayers( QStringList{ QStringLiteral( "layer-a" ) } );

    // The old code freed the detail while the R-tree kept its pointer, so
    // this query returned (and dereferenced) freed memory.
    CHECK( results.renderedAnnotationItemsInBounds( QgsRectangle( 0, 0, 100, 100 ) ).isEmpty() );
}
