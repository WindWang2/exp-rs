/***************************************************************************
  tests/test_core_swarm_w2_04.cpp — Cluster W2-04 regression cases.

  Pins the locally observable repairs from the fourth vendored-QGIS core
  cluster:
    * attribute editor container clones keep the background colour
      (R1-core-P2-17);
    * spacer clones keep the drawLine flag (R1-core-P2-18);
    * referencedVariables() advances through every variable instead of
      looping on the first match (R1-core-P2-21);
    * the Google Maps bounds parameter uses east longitude as its fourth
      component (R1-core-P2-29).
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include "editform/qgsattributeeditorcontainer.h"
#include "editform/qgsattributeeditorspacerelement.h"
#include "expression/qgsexpression.h"
#include "geocoding/qgsgooglemapsgeocoder.h"

#include <QColor>
#include <QList>
#include <QRectF>
#include <QSet>
#include <QString>
#include <QUrl>
#include <QUrlQuery>

#include <memory>

TEST_CASE( "container clones keep their background colour",
           "[core][w2_04][editform]" )
{
    QgsAttributeEditorContainer container( QStringLiteral( "group" ), nullptr );
    container.setBackgroundColor( QColor( 12, 34, 56 ) );

    std::unique_ptr<QgsAttributeEditorElement> cloned( container.clone( nullptr ) );
    auto *clonedContainer = dynamic_cast<QgsAttributeEditorContainer *>( cloned.get() );
    REQUIRE( clonedContainer );

    CHECK( clonedContainer->backgroundColor() == QColor( 12, 34, 56 ) );
}

TEST_CASE( "spacer clones keep the drawLine flag",
           "[core][w2_04][editform]" )
{
    QgsAttributeEditorSpacerElement spacer( QStringLiteral( "separator" ), nullptr );
    spacer.setDrawLine( true );

    std::unique_ptr<QgsAttributeEditorElement> cloned( spacer.clone( nullptr ) );
    auto *clonedSpacer = dynamic_cast<QgsAttributeEditorSpacerElement *>( cloned.get() );
    REQUIRE( clonedSpacer );

    CHECK( clonedSpacer->drawLine() );
}

TEST_CASE( "referencedVariables walks every variable in the text",
           "[core][w2_04][expression]" )
{
    // Each placeholder holds an expression; referencedVariables() collects
    // the @variables referenced inside them.
    const QSet<QString> variables = QgsExpression::referencedVariables(
                                      QStringLiteral( "[% @first %] + [% @second %] + [% @third %] = [% @first %]" ) );

    CHECK( variables.size() == 3 );
    CHECK( variables.contains( QStringLiteral( "first" ) ) );
    CHECK( variables.contains( QStringLiteral( "second" ) ) );
    CHECK( variables.contains( QStringLiteral( "third" ) ) );
}

TEST_CASE( "Google geocoder bounds use the east longitude",
           "[core][w2_04][geocoding]" )
{
    QgsGoogleMapsGeocoder geocoder( QStringLiteral( "test-key" ) );
    // xMin=1, yMin=2, xMax=3, yMax=4
    const QUrl url = geocoder.requestUrl( QStringLiteral( "somewhere" ), QgsRectangle( 1.0, 2.0, 3.0, 4.0 ) );

    const QUrlQuery query( url.query() );
    CHECK( query.queryItemValue( QStringLiteral( "bounds" ) ) == QStringLiteral( "2,1|4,3" ) );
}
