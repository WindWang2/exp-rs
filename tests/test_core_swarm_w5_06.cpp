/***************************************************************************
  tests/test_core_swarm_w5_06.cpp — Cluster W5-06 regression cases.

  Behavioral regressions for the owned geometry, WKB and GPS repairs in
  issue #1937. SIP-only, logging-only, GEOS-backend-exception and optional
  SFCGAL branches are documented in the cluster ledger rather than tested
  here because this C++ target cannot reach them deterministically.
 ***************************************************************************/

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "geometry/qgsbox3d.h"
#include "geometry/qgscircularstring.h"
#include "geometry/qgscompoundcurve.h"
#include "geometry/qgscurvepolygon.h"
#include "geometry/qgsgeometry.h"
#include "geometry/qgsgeometryutils.h"
#include "geometry/qgsgeometryutils_base.h"
#include "geometry/qgsgeos.h"
#include "geometry/qgsinternalgeometryengine.h"
#include "geometry/qgslinestring.h"
#include "geometry/qgsmulticurve.h"
#include "geometry/qgsnurbscurve.h"
#include "geometry/qgstriangle.h"
#include "geometry/qgstriangulatedsurface.h"
#include "geometry/qgswkbptr.h"
#include "geometry/qgswkbtypes.h"
#include "gps/qgsgpsinformation.h"

#include <QByteArray>
#include <QList>
#include <QVector>
#include <cmath>
#include <limits>
#include <memory>

TEST_CASE( "box3d: null detection checks yMaximum [R1-core-P3-71]", "[core][w5_06]" )
{
  const double nan = std::numeric_limits<double>::quiet_NaN();
  const QgsBox3D nullBox( nan, nan, nan, nan, nan, nan, false );
  CHECK( nullBox.isNull() );

  const QgsBox3D finiteYMaximum( nan, nan, nan, nan, 5.0, nan, false );
  CHECK_FALSE( finiteYMaximum.isNull() );
}

TEST_CASE( "circularstring: reversed cached 3D area changes sign [R1-core-P3-80]", "[core][w5_06]" )
{
  const QVector<double> x{ 0.0, 1.0, 2.0 };
  const QVector<double> y{ 0.0, 1.0, 0.0 };
  const QVector<double> z{ 0.0, 0.0, 0.0 };
  QgsCircularString curve( x, y, z );

  double area = 0.0;
  curve.sumUpArea3D( area );
  REQUIRE( area != 0.0 );

  std::unique_ptr<QgsCircularString> reversed( curve.reversed() );
  double reversedArea = 0.0;
  reversed->sumUpArea3D( reversedArea );
  CHECK( reversedArea == Catch::Approx( -area ) );
}

TEST_CASE( "wkb: corrupt child curves are rejected [R1-core-P3-81]", "[core][w5_06]" )
{
  auto *compound = new QgsCompoundCurve();
  compound->addCurve( new QgsLineString( QList<QgsPoint>{
    QgsPoint( 0, 0 ), QgsPoint( 0, 1 ), QgsPoint( 1, 1 ), QgsPoint( 0, 0 )
  } ) );

  QgsCurvePolygon polygon;
  polygon.setExteriorRing( compound );
  QByteArray wkb = polygon.asWkb();
  REQUIRE( wkb.size() > 23 );

  // CurvePolygon header (9), CompoundCurve header+count (9), child endianness
  // (1), then the nested child type at bytes 19-22. Make it unknown.
  for ( int i = 19; i < 23; ++i )
    wkb[i] = char( 0x7f );

  QgsCurvePolygon parsed;
  QgsConstWkbPtr ptr( reinterpret_cast<const unsigned char *>( wkb.constData() ), wkb.size() );
  CHECK_FALSE( parsed.fromWkb( ptr ) );
  CHECK( parsed.isEmpty() );
}

TEST_CASE( "geometry: lineLocatePoint uses the segmentized curved line [R1-core-P3-78]", "[core][w5_06]" )
{
  const QVector<double> x{ 0.0, 1.0, 2.0 };
  const QVector<double> y{ 0.0, 1.0, 0.0 };
  QgsGeometry curved( new QgsCircularString( x, y ) );
  QgsGeometry point( new QgsPoint( 1.0, 1.0 ) );

  const double distance = curved.lineLocatePoint( point );
  CHECK( std::isfinite( distance ) );
  CHECK( distance > 0.0 );
}

TEST_CASE( "geometryutils: degenerate arc line and circle inputs stay finite [R1-core-P3-86]", "[core][w5_06]" )
{
  QgsPointXY intersection;
  CHECK_FALSE( QgsGeometryUtils::lineCircleIntersection( QgsPointXY( 0, 0 ), 1.0, QgsPointXY( 1, 1 ), QgsPointXY( 1, 1 ), intersection ) );

  const QgsPoint zero( 0, 0 );
  const QgsPoint arcPoint = QgsGeometryUtils::interpolatePointOnArc( zero, zero, zero, 1.0 );
  CHECK( std::isfinite( arcPoint.x() ) );
  CHECK( std::isfinite( arcPoint.y() ) );

  const QgsPoint linePoint = QgsGeometryUtils::pointOnLineWithDistance( zero, zero, 2.0 );
  CHECK( std::isfinite( linePoint.x() ) );
  CHECK( std::isfinite( linePoint.y() ) );

  CHECK( QgsGeometryUtilsBase::calculateArcLength( 0, 0, 0, 0, 0, 1, 0, 1, 1, 0, 2 ) == 0.0 );
}

TEST_CASE( "geos: distance rejects a null geometry [R1-core-P3-88]", "[core][w5_06]" )
{
  QgsLineString line( QList<QgsPoint>{ QgsPoint( 0, 0 ), QgsPoint( 1, 0 ) } );
  QgsGeos geos( &line );
  geos.prepareGeometry();
  QString error;
  CHECK( geos.distance( nullptr, &error ) == -1.0 );
}

TEST_CASE( "geometry: roundWaves handles a wavelength longer than the line [R1-core-P3-92]", "[core][w5_06]" )
{
  QgsGeometry input( new QgsLineString( QList<QgsPoint>{ QgsPoint( 0, 0 ), QgsPoint( 1, 0 ) } ) );
  const QgsInternalGeometryEngine engine( input );
  const QgsGeometry output = engine.roundWaves( 10.0, 0.5, true );

  REQUIRE( output.constGet() );
  const int count = output.constGet()->vertexCount();
  REQUIRE( count > 0 );
  for ( int i = 0; i < count; ++i )
  {
    const QgsPoint point = output.constGet()->vertexAt( QgsVertexId( 0, 0, i ) );
    CHECK( std::isfinite( point.x() ) );
    CHECK( std::isfinite( point.y() ) );
  }
}

TEST_CASE( "linestring: short z and m arrays preserve dimensionality with NaN padding [R1-core-P3-93]", "[core][w5_06]" )
{
  const QVector<double> x{ 0.0, 1.0, 2.0 };
  const QVector<double> y{ 0.0, 0.0, 0.0 };
  const QVector<double> z{ 5.0 };
  const QVector<double> m{ 7.0 };
  const QgsLineString line( x, y, z, m );

  REQUIRE( line.numPoints() == 3 );
  CHECK( line.is3D() );
  CHECK( line.isMeasure() );
  CHECK( line.zAt( 0 ) == 5.0 );
  CHECK( line.mAt( 0 ) == 7.0 );
  CHECK( std::isnan( line.zAt( 1 ) ) );
  CHECK( std::isnan( line.mAt( 2 ) ) );
}

TEST_CASE( "linestring: extend skips duplicate terminal vertices [R1-core-P3-94]", "[core][w5_06]" )
{
  QgsLineString line( QVector<double>{ 0.0, 0.0, 2.0, 2.0 }, QVector<double>{ 0.0, 0.0, 0.0, 0.0 } );
  line.extend( 1.0, 1.0 );

  CHECK( std::isfinite( line.xAt( 0 ) ) );
  CHECK( std::isfinite( line.xAt( 3 ) ) );
  CHECK( line.xAt( 0 ) == Catch::Approx( -1.0 ) );
  CHECK( line.xAt( 3 ) == Catch::Approx( 3.0 ) );
}

TEST_CASE( "multicurve: insertGeometry normalizes z and m dimensions [R1-core-P3-95]", "[core][w5_06]" )
{
  QgsMultiCurve multi;
  multi.addGeometry( new QgsLineString( QVector<double>{ 0.0, 1.0 }, QVector<double>{ 0.0, 0.0 }, QVector<double>{ 3.0, 4.0 } ) );
  REQUIRE( multi.is3D() );

  REQUIRE( multi.insertGeometry( new QgsLineString( QList<QgsPoint>{ QgsPoint( 2, 2 ), QgsPoint( 3, 3 ) } ), 0 ) );
  REQUIRE( multi.geometryN( 0 ) );
  CHECK( multi.geometryN( 0 )->is3D() );
}

TEST_CASE( "nurbscurve: truncated WKB failure leaves no partial control points [R1-core-P3-102]", "[core][w5_06]" )
{
  const QVector<QgsPoint> points{ QgsPoint( 0, 0 ), QgsPoint( 1, 1 ) };
  const QVector<double> knots{ 0.0, 0.0, 1.0, 1.0 };
  const QVector<double> weights{ 1.0, 1.0 };
  const QgsNurbsCurve valid( points, 1, knots, weights );
  QByteArray wkb = valid.asWkb();
  REQUIRE( wkb.size() > 32 );

  // Two 2D control points without custom weights occupy 18 bytes each after
  // the 13-byte header. Corrupt the endianness marker of the second point.
  const int secondEndianOffset = 13 + 18;
  wkb[secondEndianOffset] = wkb[secondEndianOffset] == char( 0 ) ? char( 1 ) : char( 0 );

  QgsNurbsCurve parsed;
  QgsConstWkbPtr ptr( reinterpret_cast<const unsigned char *>( wkb.constData() ), wkb.size() );
  CHECK_FALSE( parsed.fromWkb( ptr ) );
  CHECK( parsed.controlPoints().isEmpty() );
  CHECK( parsed.knots().isEmpty() );
}

TEST_CASE( "triangulatedsurface: malformed child WKB is rejected and cleared [R1-core-P3-106]", "[core][w5_06]" )
{
  const QgsTriangle triangle( QgsPoint( 0, 0 ), QgsPoint( 1, 0 ), QgsPoint( 0, 1 ) );
  const QByteArray triangleWkb = triangle.asWkb();

  QgsTriangulatedSurface valid;
  valid.addPatch( new QgsTriangle( QgsPoint( 0, 0 ), QgsPoint( 1, 0 ), QgsPoint( 0, 1 ) ) );
  QByteArray wkb = valid.asWkb();
  const int childOffset = wkb.indexOf( triangleWkb );
  REQUIRE( childOffset >= 0 );

  // A triangle cannot have more than one ring. Set both end bytes of the
  // four-byte ring count so the value is greater than one in either endianness.
  const int ringCountOffset = childOffset + 5;
  wkb[ringCountOffset] = char( 2 );
  wkb[ringCountOffset + 3] = char( 2 );

  QgsTriangulatedSurface parsed;
  QgsConstWkbPtr ptr( reinterpret_cast<const unsigned char *>( wkb.constData() ), wkb.size() );
  CHECK_FALSE( parsed.fromWkb( ptr ) );
  CHECK( parsed.numPatches() == 0 );
}

TEST_CASE( "wkbtypes: TIN dimensional types use flat TIN metadata [R1-core-P3-108]", "[core][w5_06]" )
{
  CHECK( QgsWkbTypes::flatType( Qgis::WkbType::TINZ ) == Qgis::WkbType::TIN );
  CHECK( QgsWkbTypes::flatType( Qgis::WkbType::TINM ) == Qgis::WkbType::TIN );
  CHECK( QgsWkbTypes::flatType( Qgis::WkbType::TINZM ) == Qgis::WkbType::TIN );
  CHECK( QgsWkbTypes::singleType( Qgis::WkbType::TINZ ) == Qgis::WkbType::TINZ );
  CHECK( QgsWkbTypes::singleType( Qgis::WkbType::TINM ) == Qgis::WkbType::TINM );
  CHECK( QgsWkbTypes::singleType( Qgis::WkbType::TINZM ) == Qgis::WkbType::TINZM );
}

TEST_CASE( "gps information: default constructed fix is invalid [R1-core-P3-115]", "[core][w5_06]" )
{
  QgsGpsInformation information;
  CHECK_FALSE( information.isValid() );

  information.qualityIndicator = Qgis::GpsQualityIndicator::GPS;
  CHECK( information.isValid() );
}
