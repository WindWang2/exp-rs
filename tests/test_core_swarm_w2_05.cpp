/***************************************************************************
  tests/test_core_swarm_w2_05.cpp — Cluster W2-05 regression cases.

  Pins the observable geometry repairs from this cluster:
    * three-tangent circle construction when tangents 2 and 3 are parallel
      (R1-core-P2-28);
    * compound-curve assignment replaces instead of concatenating
      (R1-core-P2-31);
    * curve-polygon assignment clears the old interior rings
      (R1-core-P2-32);
    * polyhedral-surface assignment replaces the patch list
      (R1-core-P2-46);
    * deletePart/deleteRing work on PolyhedralSurface/TIN patches
      (R1-core-P2-37);
    * distToInfiniteLine handles coincident defining points
      (R1-core-P2-36);
    * default NURBS knots/weights evaluate to real points, invalid
      tolerances do not convert inf to int, and an empty weight vector
      cannot form an out-of-range rotate iterator (R1-core-P2-45/50/51);
    * a zero-length MultiLineString measuredLine stays finite
      (R1-core-P2-52);
    * the 2D cached bounding box records NaN instead of -DBL_MAX Z
      (R1-core-P2-44).
 ***************************************************************************/

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "geometry/qgscircle.h"
#include "geometry/qgsbox3d.h"
#include "geometry/qgscompoundcurve.h"
#include "geometry/qgscurvepolygon.h"
#include "geometry/qgsgeometryeditutils.h"
#include "geometry/qgsgeometryutils.h"
#include "geometry/qgslinestring.h"
#include "geometry/qgsmultilinestring.h"
#include "geometry/qgsnurbscurve.h"
#include "geometry/qgspoint.h"
#include "geometry/qgspolygon.h"
#include "geometry/qgspolyhedralsurface.h"
#include "geometry/qgsrectangle.h"

#include <QList>
#include <QVector>
#include <cmath>
#include <memory>

namespace
{

QgsLineString *closedSquare( double x0, double y0, double x1, double y1 )
{
    auto *ring = new QgsLineString();
    ring->addVertex( QgsPoint( x0, y0 ) );
    ring->addVertex( QgsPoint( x0, y1 ) );
    ring->addVertex( QgsPoint( x1, y1 ) );
    ring->addVertex( QgsPoint( x1, y0 ) );
    ring->addVertex( QgsPoint( x0, y0 ) );
    return ring;
}

QgsPolygon *squarePatch( double x0, double y0, double x1, double y1 )
{
    auto *polygon = new QgsPolygon();
    polygon->setExteriorRing( closedSquare( x0, y0, x1, y1 ) );
    return polygon;
}

} // namespace

TEST_CASE( "three-tangent circles handle a parallel tangent pair",
           "[core][w2_05][circle]" )
{
    // tg2 (y=0) and tg3 (y=10) are parallel; tg1 (x=5) crosses both.
    const QVector<QgsCircle> circles = QgsCircle::from3TangentsMulti(
                                         QgsPoint( 5, -10 ), QgsPoint( 5, 20 ),
                                         QgsPoint( -10, 0 ), QgsPoint( 20, 0 ),
                                         QgsPoint( -10, 10 ), QgsPoint( 20, 10 ) );

    REQUIRE( circles.size() == 2 );
    bool sawLeft = false;
    bool sawRight = false;
    for ( const QgsCircle &circle : circles )
    {
        CHECK( circle.radius() == Catch::Approx( 5.0 ) );
        CHECK( circle.center().y() == Catch::Approx( 5.0 ) );
        if ( std::abs( circle.center().x() ) < 1e-6 )
            sawLeft = true;
        if ( circle.center().x() == Catch::Approx( 10.0 ) )
            sawRight = true;
    }
    CHECK( sawLeft );
    CHECK( sawRight );
}

TEST_CASE( "compound curve assignment replaces the existing parts",
           "[core][w2_05][compoundcurve]" )
{
    QgsCompoundCurve first;
    auto *firstLine = new QgsLineString( QList<QgsPoint>{ QgsPoint( 0, 0 ), QgsPoint( 1, 1 ) } );
    first.addCurve( firstLine );

    QgsCompoundCurve second;
    second.addCurve( new QgsLineString( QList<QgsPoint>{ QgsPoint( 5, 5 ), QgsPoint( 6, 6 ) } ) );

    first = second;

    CHECK( first.nCurves() == 1 );
    REQUIRE( first.curveAt( 0 ) );
    CHECK( first.curveAt( 0 )->startPoint() == QgsPoint( 5, 5 ) );
}

TEST_CASE( "curve polygon assignment clears old interior rings",
           "[core][w2_05][curvepolygon]" )
{
    QgsPolygon withHole;
    withHole.setExteriorRing( closedSquare( 0, 0, 10, 10 ) );
    withHole.addInteriorRing( closedSquare( 2, 2, 4, 4 ) );
    REQUIRE( withHole.numInteriorRings() == 1 );

    QgsPolygon noHole;
    noHole.setExteriorRing( closedSquare( 20, 20, 30, 30 ) );

    withHole = noHole;

    CHECK( withHole.numInteriorRings() == 0 );
    REQUIRE( withHole.exteriorRing() );
    CHECK( withHole.exteriorRing()->startPoint() == QgsPoint( 20, 20 ) );
}

TEST_CASE( "polyhedral surface assignment replaces the patch list",
           "[core][w2_05][polyhedral]" )
{
    QgsPolyhedralSurface first;
    first.addPatch( squarePatch( 0, 0, 1, 1 ) );
    first.addPatch( squarePatch( 1, 0, 2, 1 ) );
    REQUIRE( first.numPatches() == 2 );

    QgsPolyhedralSurface second;
    second.addPatch( squarePatch( 10, 10, 11, 11 ) );

    first = second;

    CHECK( first.numPatches() == 1 );
    REQUIRE( first.patchN( 0 ) );
    CHECK( first.patchN( 0 )->exteriorRing()->startPoint() == QgsPoint( 10, 10 ) );
}

TEST_CASE( "polyhedral surfaces support part and ring deletion",
           "[core][w2_05][editutils]" )
{
    QgsPolyhedralSurface surface;
    surface.addPatch( squarePatch( 0, 0, 1, 1 ) );
    surface.addPatch( squarePatch( 1, 0, 2, 1 ) );
    REQUIRE( surface.numPatches() == 2 );

    CHECK( QgsGeometryEditUtils::deletePart( &surface, 1 ) );
    CHECK( surface.numPatches() == 1 );
    CHECK_FALSE( QgsGeometryEditUtils::deletePart( &surface, 5 ) );

    QgsPolyhedralSurface holed;
    QgsPolygon *patch = squarePatch( 0, 0, 10, 10 );
    patch->addInteriorRing( closedSquare( 2, 2, 4, 4 ) );
    holed.addPatch( patch );
    REQUIRE( holed.numPatches() == 1 );
    REQUIRE( holed.patchN( 0 )->numInteriorRings() == 1 );

    CHECK( QgsGeometryEditUtils::deleteRing( &holed, 1, 0 ) );
    CHECK( holed.patchN( 0 )->numInteriorRings() == 0 );
}

TEST_CASE( "distance to a degenerate infinite line is the point distance",
           "[core][w2_05][geometryutils]" )
{
    const double distance = QgsGeometryUtils::distToInfiniteLine(
                              QgsPoint( 3, 4 ), QgsPoint( 0, 0 ), QgsPoint( 0, 0 ) );

    CHECK( std::isfinite( distance ) );
    CHECK( distance == Catch::Approx( 5.0 ) );
}

TEST_CASE( "default NURBS knots and weights produce real evaluations",
           "[core][w2_05][nurbs]" )
{
    QgsNurbsCurve curve( QVector<QgsPoint>{ QgsPoint( 0, 0 ), QgsPoint( 1, 2 ), QgsPoint( 3, 1 ) }, 2,
                         QVector<double>(), QVector<double>() );

    const QgsPoint mid = curve.evaluate( 0.5 );
    CHECK( std::isfinite( mid.x() ) );
    CHECK( std::isfinite( mid.y() ) );

    QString error;
    CHECK( curve.isValid( error, Qgis::GeometryValidityFlags() ) );

    // A non-positive tolerance must not convert inf to int.
    std::unique_ptr<QgsLineString> line( curve.curveToLine( 0.0 ) );
    REQUIRE( line );
    CHECK( line->numPoints() >= 3 );
    CHECK( line->numPoints() <= 100001 );
}

TEST_CASE( "NURBS scroll tolerates an empty weight vector",
           "[core][w2_05][nurbs]" )
{
    QgsNurbsCurve curve( QVector<QgsPoint>{ QgsPoint( 0, 0 ), QgsPoint( 1, 1 ), QgsPoint( 0, 0 ) }, 2,
                         QVector<double>(), QVector<double>() );
    curve.setWeights( QVector<double>() );

    curve.scroll( 1 ); // an unrestricted std::rotate on the empty vector was UB
    CHECK( curve.numPoints() == 3 );
}

TEST_CASE( "zero-length multilinestring measured lines stay finite",
           "[core][w2_05][multilinestring]" )
{
    QgsMultiLineString multi;
    multi.addGeometry( new QgsLineString( QList<QgsPoint>{ QgsPoint( 0, 0 ), QgsPoint( 0, 0 ) } ) );
    multi.addGeometry( new QgsLineString( QList<QgsPoint>{ QgsPoint( 1, 1 ), QgsPoint( 1, 1 ) } ) );

    std::unique_ptr<QgsMultiLineString> measured( multi.measuredLine( 0.0, 100.0 ) );
    REQUIRE( measured );
    REQUIRE( measured->numGeometries() == 2 );

    for ( int i = 0; i < measured->numGeometries(); ++i )
    {
        const auto *line = qgsgeometry_cast<const QgsLineString *>( measured->geometryN( i ) );
        REQUIRE( line );
        for ( int k = 0; k < line->numPoints(); ++k )
            CHECK( std::isfinite( line->mAt( k ) ) );
    }
}

TEST_CASE( "a cached 2D line bounding box has no fake Z extent",
           "[core][w2_05][linestring]" )
{
    QgsLineString line( QList<QgsPoint>{ QgsPoint( 0, 0 ), QgsPoint( 10, 10 ) } );

    // A far-away rectangle walks every vertex and caches the bounding box.
    CHECK_FALSE( line.boundingBoxIntersects( QgsRectangle( 100, 100, 101, 101 ) ) );

    const QgsBox3D box = line.boundingBox3D();
    CHECK( std::isnan( box.zMinimum() ) );
    CHECK( std::isnan( box.zMaximum() ) );
}
