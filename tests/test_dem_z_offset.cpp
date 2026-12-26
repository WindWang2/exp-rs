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

  // Derivation from the fixture coefficients (warper_test_helpers.h) and
  // GDAL's RPC00B term order [1, L, P, H, ...] where L = normalized LONGITUDE
  // and P = normalized latitude (b27edfcfe8 misread the order as
  // [const,Lat,Lon,H] and swapped the expected axes; the pre-b27edfcfe8
  // assertion below is the correct one and matches runtime output).
  // Here LINE_NUM_COEFF index 1 = 1 couples LINE to L (longitude) and index 3
  // = 0.5 to H (height): line_n = L_n + 0.5·H_n. Holding the pixel fixed,
  // RPC_HEIGHT=100 gives H_n = 0.1, so the solve forces L_n = -0.05 →
  // Δlongitude = -0.05 × LONG_SCALE(0.001) = -5e-5 degrees; latitude has no
  // H coupling and must not move.
  CHECK( x0 == Catch::Approx( 116.0 ).margin( 1e-7 ) );
  CHECK( y0 == Catch::Approx( 39.0 ).margin( 1e-7 ) );
  CHECK( x1 - x0 == Catch::Approx( -5e-5 ).margin( 1e-7 ) );
  CHECK( y1 - y0 == Catch::Approx( 0.0 ).margin( 1e-8 ) );
}
