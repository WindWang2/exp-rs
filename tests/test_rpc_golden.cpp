// SICNU GEO RS — Task 11.5.6 RPC golden-warp regression test.
//
// Spec: docs/superpowers/specs/2026-06-03-georeferencer-v15-design.md §3.6.
//
// Synthetic path (no external data acquisition):
//   1. Build a 256x256 "synthetic real" RPC raster via
//      `makeSyntheticRpcRasterRealistic()` — non-trivial polynomial that
//      couples line/sample to both column/row AND normalized height.
//   2. Build a 16x16 sloped DEM tile via `makeSyntheticDem()`.
//   3. Warp the source through the RPC+DEM pipeline at fixed parameters
//      (Bilinear, 0.001-degree output pixel size, EPSG:4326).
//   4. SHA256 the output and compare against a committed golden hash in
//      `tests/data/georef/golden/synthetic_rpc_warp.sha256`.
//
// The golden hash is a committed oracle: it must exist and match exactly.
// When an intentional pipeline change alters the output, regenerate the hash
// out-of-band and commit it with that change; the test itself never rewrites
// the oracle.

#include <catch2/catch_test_macros.hpp>

#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QString>
#include <QSize>
#include <QTemporaryDir>
#include <QVector>

#include <gdal.h>
#include <gdal_priv.h>

#include <cstdint>
#include <vector>

#include "qgsfeedback.h"
#include "qgsgeoreftransform.h"
#include "qgsimagewarper.h"
#include "qgspointxy.h"
#include "warper_test_helpers.h"

namespace
{
QString sha256OfFile( const QString &path )
{
  QFile f( path );
  if ( !f.open( QIODevice::ReadOnly ) )
    return QString();
  QCryptographicHash h( QCryptographicHash::Sha256 );
  h.addData( &f );
  return QString::fromLatin1( h.result().toHex() );
}
} // namespace

TEST_CASE( "RPC golden: synthetic non-trivial warp matches captured SHA256",
           "[georef][rpc][golden]" )
{
  QTemporaryDir tmp;
  REQUIRE( tmp.isValid() );

  const QString src = makeSyntheticRpcRasterRealistic( tmp.path() );
  REQUIRE_FALSE( src.isEmpty() );
  const QString dem = makeSyntheticDem( tmp.path() );
  REQUIRE_FALSE( dem.isEmpty() );
  const QString out = tmp.path() + QStringLiteral( "/warp.tif" );

  // Configure the RPC transformer through the QgsGeorefTransform shell via the
  // interface seam (ADR 0057: setRpcOptions on the base-class pointer — no
  // dynamic_cast).
  QgsGeorefTransform transform( QgsGcpTransformerInterface::TransformMethod::RpcPhysical );
  REQUIRE( transform.gcpTransformer() != nullptr );
  REQUIRE( transform.gcpTransformer()->setRpcOptions( src, dem, /*zOffset*/ 0.0, /*useGcpRefinement*/ false ) );
  REQUIRE( transform.updateParametersFromGcps( {}, {}, false ) );
  REQUIRE( transform.parametersInitialized() );

  QgsFeedback fb;
  QgsImageWarper warper( &fb );
  auto result = warper.warpFile(
    src, out, &transform,
    QgsImageWarper::ResamplingMethod::Bilinear,
    /*useZeroAsTrans*/ false, /*zeroIsTransparent*/ false,
    QgsCoordinateReferenceSystem( QStringLiteral( "EPSG:4326" ) ),
    QSize(), /*destResX*/ 0.001, /*destResY*/ 0.001 );

  INFO( "Warp error message: " << result.errorMessage.toStdString() );
  REQUIRE( result.status == QgsImageWarper::WarpStatus::Ok );
  REQUIRE( QFile::exists( out ) );
  REQUIRE( QFileInfo( out ).size() > 0 );

  const QString outSha = sha256OfFile( out );
  REQUIRE_FALSE( outSha.isEmpty() );

  const QString goldPath =
    QStringLiteral( GEOREF_TEST_DATA_DIR ) + QStringLiteral( "/golden/synthetic_rpc_warp.sha256" );

  QFile sha( goldPath );
  REQUIRE( sha.exists() );
  REQUIRE( QFileInfo( sha ).size() > 0 );
  REQUIRE( sha.open( QIODevice::ReadOnly ) );
  const QString goldSha = QString::fromLatin1( sha.readAll() ).trimmed();
  sha.close();

  INFO( "output SHA256: " << outSha.toStdString() );
  INFO( "golden SHA256: " << goldSha.toStdString() );
  REQUIRE( outSha == goldSha );
}
