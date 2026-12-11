/***************************************************************************
  tests/test_core_swarm_w2_14.cpp — Cluster W2-14 regression cases.

  Pins the locally observable repairs from this cluster:
    * the vector field layer releases a refused sub-symbol instead of
      leaking it (R1-core-P2-239);
    * copying a QgsVectorLayerToolsContext without an additional scope
      clears the destination's old scope (R1-core-P2-259);
    * curved text placement returns nullptr for an empty line instead of
      indexing pathDistances[0] (R1-core-P2-252).
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include "textrenderer/qgstextmetrics.h"
#include "textrenderer/qgstextrendererutils.h"
#include "symbology/qgsmarkersymbol.h"
#include "symbology/qgslinesymbol.h"
#include "symbology/qgsvectorfieldsymbollayer.h"
#include "vector/qgsvectorlayertoolscontext.h"

#include <QPolygonF>
#include <QStringList>
#include <QVector>

#include <memory>

TEST_CASE( "vector field symbol layers release a refused sub-symbol",
           "[core][w2_14][symbology]" )
{
    QgsVectorFieldSymbolLayer layer;

    // Non-line symbols are refused (and must be deleted, visible via ASan).
    CHECK_FALSE( layer.setSubSymbol( new QgsMarkerSymbol() ) );
    CHECK_FALSE( layer.setSubSymbol( nullptr ) );

    auto *line = new QgsLineSymbol();
    CHECK( layer.setSubSymbol( line ) );
    CHECK( layer.subSymbol() == line );
}

TEST_CASE( "tools context assignment clears an absent additional scope",
           "[core][w2_14][vector]" )
{
    QgsVectorLayerToolsContext target;
    target.setAdditionalExpressionContextScope( new QgsExpressionContextScope() );
    REQUIRE( target.additionalExpressionContextScope() );

    const QgsVectorLayerToolsContext empty;
    target = empty;
    // The destination used to keep its previous scope when the source had
    // none (the else branch was missing).
    CHECK( target.additionalExpressionContextScope() == nullptr );
}

TEST_CASE( "curved placement of an empty line is refused",
           "[core][w2_14][text]" )
{
    const QgsPrecalculatedTextMetrics metrics{ QStringList{}, QVector<double>{}, QVector<double>{}, QVector<double>{} };
    const std::unique_ptr<QgsTextRendererUtils::CurvePlacementProperties> placement =
      QgsTextRendererUtils::generateCurvedTextPlacement( metrics, QPolygonF(), 0.0 );

    CHECK_FALSE( placement );
}
