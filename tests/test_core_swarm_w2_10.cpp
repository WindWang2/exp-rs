/***************************************************************************
  tests/test_core_swarm_w2_10.cpp — Cluster W2-10 regression cases.

  Pins the locally observable repairs from this cluster:
    * removing a coordinate operation detaches the shared state and takes the
      write lock (add/remove round-trip) (R1-core-P2-130);
    * a malformed custom ellipsoid string returns default parameters instead
      of indexing past the split list (R1-core-P2-129);
    * invalid createFromUserInput definitions do not crash or retain the OSR
      handle (leak visible under ASan) (R1-core-P2-121).
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include "proj/qgscoordinatereferencesystem.h"
#include "proj/qgscoordinatetransformcontext.h"
#include "proj/qgsellipsoidutils.h"

#include <QString>

TEST_CASE( "coordinate operations can be added and removed",
           "[core][w2_10][proj]" )
{
    QgsCoordinateReferenceSystem source( QStringLiteral( "EPSG:4326" ) );
    QgsCoordinateReferenceSystem destination( QStringLiteral( "EPSG:3857" ) );
    REQUIRE( source.isValid() );
    REQUIRE( destination.isValid() );

    QgsCoordinateTransformContext context;
    REQUIRE( context.addCoordinateOperation( source, destination, QStringLiteral( "+proj=noop" ), true ) );
    CHECK( context.hasTransform( source, destination ) );

    context.removeCoordinateOperation( source, destination );
    CHECK_FALSE( context.hasTransform( source, destination ) );
}

TEST_CASE( "a malformed custom ellipsoid returns defaults",
           "[core][w2_10][proj]" )
{
    // Only one axis component: the parser used to read paramList[1]/[2].
    const QgsEllipsoidUtils::EllipsoidParameters params =
      QgsEllipsoidUtils::ellipsoidParameters( QStringLiteral( "PARAMETER:6378137" ) );

    CHECK( params.semiMajor == -1.0 );
    CHECK( params.semiMinor == -1.0 );
}

TEST_CASE( "invalid createFromUserInput definitions are refused",
           "[core][w2_10][proj]" )
{
    QgsCoordinateReferenceSystem crs;
    CHECK_FALSE( crs.createFromUserInput( QStringLiteral( "definitely not a crs" ) ) );
    CHECK_FALSE( crs.isValid() );
}
