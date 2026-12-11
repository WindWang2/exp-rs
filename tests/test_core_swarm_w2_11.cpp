/***************************************************************************
  tests/test_core_swarm_w2_11.cpp — Cluster W2-11 regression cases.

  Pins the locally observable repairs from this cluster:
    * ArcGIS polygon parsing reads the canonical curveRings key
      (R1-core-P2-134);
    * multiPolygonToJson emits the flat ArcGIS rings list (R1-core-P2-135);
    * findGroupForPath returns null for a missing intermediate group instead
      of dereferencing null on the next path component (R1-core-P2-145).
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include "providers/arcgis/qgsarcgisrestutils.h"
#include "providers/qgsprovidersublayermodel.h"
#include "qgsgeometry.h"
#include "qgslinestring.h"
#include "qgsmultipolygon.h"
#include "qgspolygon.h"

#include <QList>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

#include <memory>

TEST_CASE( "ArcGIS curve polygons are read from curveRings",
           "[core][w2_11][arcgis]" )
{
    QVariantList ring;
    ring << ( QVariantList{ 0.0, 0.0 } )
         << ( QVariantList{ 0.0, 1.0 } )
         << ( QVariantList{ 1.0, 1.0 } )
         << ( QVariantList{ 0.0, 0.0 } );

    QVariantMap geometryData;
    geometryData.insert( QStringLiteral( "curveRings" ), QVariantList{ ring } );

    std::unique_ptr<QgsAbstractGeometry> geometry = QgsArcGisRestUtils::convertGeometry(
          geometryData, QStringLiteral( "esriGeometryPolygon" ), false, false, true );

    REQUIRE( geometry );
    CHECK( geometry->wkbType() != Qgis::WkbType::Unknown );
}

TEST_CASE( "multiPolygonToJson flattens part rings",
           "[core][w2_11][arcgis]" )
{
    const QgsGeometry geometry = QgsGeometry::fromWkt(
                                    QStringLiteral( "MultiPolygon(((0 0,0 1,1 1,1 0,0 0)),((10 10,10 11,11 11,11 10,10 10)))" ) );
    REQUIRE( !geometry.isNull() );

    const QVariantMap data = QgsArcGisRestUtils::geometryToJson( geometry, QgsArcGisRestContext() );
    const QVariantList rings = data.value( QStringLiteral( "rings" ) ).toList();

    // Flat ArcGIS rings: two parts, one ring each, each ring a list of
    // coordinate pairs. The buggy version nested one ring-list per part.
    REQUIRE( rings.size() == 2 );
    CHECK( rings.at( 0 ).toList().size() == 5 );
    CHECK( rings.at( 1 ).toList().size() == 5 );
    CHECK( rings.at( 0 ).toList().at( 0 ).toList().size() == 2 );
}

TEST_CASE( "findGroupForPath rejects a missing intermediate group",
           "[core][w2_11][sublayer]" )
{
    QgsProviderSublayerModelGroup root( QStringLiteral( "root" ) );
    root.addChild( std::make_unique<QgsProviderSublayerModelGroup>( QStringLiteral( "child" ) ) );

    CHECK( root.findGroupForPath( QStringList{ QStringLiteral( "child" ) } ) != nullptr );
    // The second component used to be looked up through a null currentGroup.
    CHECK( root.findGroupForPath( QStringList{ QStringLiteral( "missing" ), QStringLiteral( "child" ) } ) == nullptr );
}
