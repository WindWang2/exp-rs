/***************************************************************************
  tests/test_core_swarm_w2_06.cpp — Cluster W2-06 regression cases.

  Pins the locally observable repairs from this cluster:
    * snappedToGrid tolerates a patch/triangle without an exterior ring
      (R1-core-P2-54/58);
    * setting a triangle's exterior ring from a 3-point compound curve no
      longer reinterpret-casts it to a line string (R1-core-P2-57);
    * a corrupt WKB point count cannot resize the output polygon before the
      remaining buffer is checked (R1-core-P2-59);
    * rejected custom nodes are destroyed instead of leaking
      (R1-core-P2-63);
    * the legend patch scale-to-output-size flag survives XML round trips
      (R1-core-P2-67).
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include "geometry/qgscompoundcurve.h"
#include "geometry/qgsgeometry.h"
#include "geometry/qgswkbptr.h"
#include "geometry/qgslinestring.h"
#include "geometry/qgspolygon.h"
#include "geometry/qgspolyhedralsurface.h"
#include "geometry/qgstriangle.h"
#include "geometry/qgstriangulatedsurface.h"
#include "layertree/qgslegendpatchshape.h"
#include "layertree/qgslayertreecustomnode.h"
#include "layertree/qgslayertreegroup.h"
#include "qgsreadwritecontext.h"

#include <QByteArray>
#include <QDomDocument>
#include <QDomElement>
#include <QString>

#include <memory>

TEST_CASE( "snappedToGrid tolerates empty polyhedral patches",
           "[core][w2_06][geometry]" )
{
    QgsPolyhedralSurface surface;
    surface.addPatch( new QgsPolygon() ); // no exterior ring

    std::unique_ptr<QgsPolyhedralSurface> snapped( surface.snappedToGrid( 1.0, 1.0 ) );
    REQUIRE( snapped );
    CHECK( snapped->numPatches() == 0 );
}

TEST_CASE( "snappedToGrid tolerates empty triangles",
           "[core][w2_06][geometry]" )
{
    QgsTriangulatedSurface surface;
    surface.addPatch( new QgsTriangle() ); // no exterior ring

    std::unique_ptr<QgsTriangulatedSurface> snapped( surface.snappedToGrid( 1.0, 1.0 ) );
    REQUIRE( snapped );
    CHECK( snapped->numPatches() == 0 );
}

TEST_CASE( "a triangle accepts a three-point compound curve ring",
           "[core][w2_06][triangle]" )
{
    auto *compound = new QgsCompoundCurve();
    compound->addCurve( new QgsLineString( QList<QgsPoint>{ QgsPoint( 0, 0 ), QgsPoint( 1, 0 ) } ) );
    compound->addCurve( new QgsLineString( QList<QgsPoint>{ QgsPoint( 1, 0 ), QgsPoint( 0, 1 ) } ) );
    REQUIRE( compound->numPoints() == 3 );

    QgsTriangle triangle;
    triangle.setExteriorRing( compound ); // used to static_cast to QgsLineString*

    REQUIRE( triangle.exteriorRing() );
    CHECK( triangle.exteriorRing()->numPoints() == 3 );
}

TEST_CASE( "a corrupt WKB point count is refused before allocation",
           "[core][w2_06][wkb]" )
{
    QByteArray malicious;
    malicious.append( char( 1 ) ); // little endian
    // LineString type (2), then a bogus 0xFFFFFFFF point count.
    malicious.append( char( 2 ) );
    malicious.append( char( 0 ) );
    malicious.append( char( 0 ) );
    malicious.append( char( 0 ) );
    for ( int i = 0; i < 4; ++i )
        malicious.append( char( 0xFF ) );

    QgsConstWkbPtr wkb( reinterpret_cast<const unsigned char *>( malicious.constData() ), malicious.size() );
    ( void ) wkb.readHeader(); // sets the type used by the polygon reader
    QPolygonF points;

    bool threw = false;
    try
    {
        wkb >> points;
    }
    catch ( ... )
    {
        threw = true;
    }

    CHECK( threw );
    CHECK( points.isEmpty() );
}

TEST_CASE( "rejected custom nodes do not leak",
           "[core][w2_06][layertree]" )
{
    QgsLayerTreeGroup group( QStringLiteral( "root" ) );

    auto *custom = new QgsLayerTreeCustomNode( QStringLiteral( "custom-1" ) );
    CHECK( group.insertCustomNode( 0, custom ) == custom );

    // Duplicate id: the transfer ownership contract means the rejected node
    // must be destroyed by the group (leak-only under ASan).
    CHECK( group.insertCustomNode( 0, new QgsLayerTreeCustomNode( QStringLiteral( "custom-1" ) ) ) == nullptr );
    // Empty id follows the same rule.
    CHECK( group.insertCustomNode( 0, new QgsLayerTreeCustomNode( QString() ) ) == nullptr );

    CHECK( group.findCustomNodeIds() == QStringList{ QStringLiteral( "custom-1" ) } );
}

TEST_CASE( "legend patch scale-to-output-size survives XML",
           "[core][w2_06][legend]" )
{
    QgsLegendPatchShape shape( Qgis::SymbolType::Fill,
                               QgsGeometry::fromWkt( QStringLiteral( "Polygon((0 0,0 1,1 1,0 0))" ) ) );
    shape.setScaleToOutputSize( false );

    QDomDocument doc;
    QDomElement element = doc.createElement( QStringLiteral( "patch" ) );
    shape.writeXml( element, doc, QgsReadWriteContext() );

    QgsLegendPatchShape restored( Qgis::SymbolType::Fill, QgsGeometry() );
    restored.readXml( element, QgsReadWriteContext() );

    CHECK_FALSE( restored.scaleToOutputSize() );
}
