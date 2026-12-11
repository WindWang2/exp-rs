/***************************************************************************
  tests/test_core_swarm_w2_13.cpp — Cluster W2-13 regression cases.

  Pins the locally observable repairs from this cluster:
    * categorized renderers drop categories with a null symbol instead of
      storing them (R1-core-P2-216);
    * heatmap render quality is clamped to >= 1 both from XML and the setter,
      and legend creation tolerates a null ramp (R1-core-P2-224/228);
    * graduated renderers tolerate null symbols in ranges and addClass
      (R1-core-P2-226).
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include "symbology/qgscategorizedsymbolrenderer.h"
#include "symbology/qgsgraduatedsymbolrenderer.h"
#include "symbology/qgsheatmaprenderer.h"
#include "symbology/qgsmarkersymbol.h"
#include "qgsreadwritecontext.h"

#include <QDomDocument>
#include <QDomElement>
#include <QString>

#include <limits>
#include <memory>

TEST_CASE( "categorized renderers ignore categories with a null symbol",
           "[core][w2_13][symbology]" )
{
    QgsCategoryList categories;
    categories << QgsRendererCategory( QStringLiteral( "a" ), nullptr, QStringLiteral( "A" ) );
    categories << QgsRendererCategory( QStringLiteral( "b" ), new QgsMarkerSymbol(), QStringLiteral( "B" ) );

    QgsCategorizedSymbolRenderer renderer( QStringLiteral( "field" ), categories );
    CHECK( renderer.categories().size() == 1 );
    CHECK( renderer.categories().at( 0 ).label() == QStringLiteral( "B" ) );
}

TEST_CASE( "heatmap render quality is never zero",
           "[core][w2_13][symbology]" )
{
    QDomDocument doc;
    QDomElement element = doc.createElement( QStringLiteral( "heatmap" ) );
    element.setAttribute( QStringLiteral( "quality" ), QStringLiteral( "0" ) );

    std::unique_ptr<QgsFeatureRenderer> renderer( QgsHeatmapRenderer::create( element, QgsReadWriteContext() ) );
    auto *heatmap = dynamic_cast<QgsHeatmapRenderer *>( renderer.get() );
    REQUIRE( heatmap );
    CHECK( heatmap->renderQuality() == 1 );

    heatmap->setRenderQuality( 0 );
    CHECK( heatmap->renderQuality() == 1 );
}

TEST_CASE( "heatmap legend creation tolerates a null ramp",
           "[core][w2_13][symbology]" )
{
    QgsHeatmapRenderer heatmap;
    heatmap.setColorRamp( nullptr );
    CHECK( heatmap.createLegendNodes( nullptr ).isEmpty() );
}

TEST_CASE( "graduated renderers tolerate null symbols",
           "[core][w2_13][symbology]" )
{
    QgsRangeList ranges;
    ranges << QgsRendererRange( 0.0, 1.0, nullptr, QStringLiteral( "empty" ) );

    QgsGraduatedSymbolRenderer renderer( QStringLiteral( "value" ), ranges );
    REQUIRE( renderer.ranges().size() == 1 );

    // These used to dereference the null range symbol.
    CHECK( renderer.minSymbolSize() == std::numeric_limits<double>::max() );
    CHECK( renderer.maxSymbolSize() == 0.0 );

    renderer.addClass( static_cast<QgsSymbol *>( nullptr ) );
    CHECK( renderer.ranges().size() == 1 );
}
