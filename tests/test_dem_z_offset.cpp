// SICNU GEO RS — Task 11.5.4 tests for QgsRpcGcpTransformer::setRpcOptions().
//
// Verifies that changing the DEM Z-offset propagates into the GDAL
// RPC transformer (via the `RPC_HEIGHT` papszOptions key) and produces
// a measurable shift in the forward transform output.

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <QTemporaryDir>

#include <cmath>

#include "qgsrpcgcptransformer.h"

#include "warper_test_helpers.h"

using Catch::Approx;

TEST_CASE( "RPC Z-offset: changing zOffset shifts forward transform",
           "[georef][rpc][zoffset]" )
{
  QTemporaryDir tmp;
  REQUIRE( tmp.isValid() );
  const QString rpcPath = makeSyntheticRpcRaster( tmp.path() );
  REQUIRE_FALSE( rpcPath.isEmpty() );

  QgsRpcGcpTransformer t0( rpcPath );
  t0.setRpcOptions( rpcPath, QString(), 0.0, false );
  REQUIRE( t0.updateParametersFromGcps( {}, {}, false ) );
  double x0 = 32.0;
  double y0 = 32.0;
  REQUIRE( t0.transform( x0, y0, false ) );

  QgsRpcGcpTransformer t100( rpcPath );
  t100.setRpcOptions( rpcPath, QString(), 100.0, false );
  REQUIRE( t100.updateParametersFromGcps( {}, {}, false ) );
  double x1 = 32.0;
  double y1 = 32.0;
  REQUIRE( t100.transform( x1, y1, false ) );

  // Derivation from the fixture coefficients (warper_test_helpers.h): the
  // line numerator is line_n = X + 0.5·Z_n with denominator 1 and the sample
  // numerator is samp_n = Y — the height coupling lives entirely in the LINE
  // direction. Holding the centre pixel (32,32) fixed, RPC_HEIGHT=100 yields
  // Z_n = (100 - HEIGHT_OFF=0)/HEIGHT_SCALE=1000 = 0.1, so the inverse solve
  // forces X = -0.5·Z_n = -0.05 normalized, i.e.
  //   Δlongitude = -0.05 × LONG_SCALE(0.001) = -5e-5 degrees
  // (about 1.6 line-equivalents — 0.05 × LINE_SCALE=32 rows — expressed in
  // the transform's output units), the negative sign following the positive
  // 0.5 coefficient: a higher ground point must sit at smaller longitude to
  // project onto the same line. Latitude carries no Z term and must not move.
  // Because the fixture polynomials are exactly linear, GDAL's iterative
  // inverse converges to this value essentially exactly.
  CHECK( x0 == Catch::Approx( 116.0 ).margin( 1e-7 ) );
  CHECK( y0 == Catch::Approx( 39.0 ).margin( 1e-7 ) );
  CHECK( x1 - x0 == Catch::Approx( -5e-5 ).margin( 1e-7 ) );
  CHECK( y1 - y0 == Catch::Approx( 0.0 ).margin( 1e-8 ) );
}
