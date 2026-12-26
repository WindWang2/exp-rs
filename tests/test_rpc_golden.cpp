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
#include <catch2/catch_approx.hpp>

#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QString>
#include <string>
#include <QSize>
#include <QTemporaryDir>
#include <QVector>

#include <gdal.h>
#include <gdal_alg.h>
#include <gdal_priv.h>
#include <gdalwarper.h>
#include <cpl_string.h>
#include <ogr_spatialref.h>

#include <algorithm>
#include <cmath>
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
  REQUIRE( outSha.toStdString() == goldSha.toStdString() );

  // Geometric contract (independent of file-byte encoding): the warped raster
  // must be north-up WGS84 degrees on the 0.001-degree grid and match an
  // independent GDAL GenImgProj warp driven directly by the source's RPC
  // metadata (no QgsRpcGcpTransformer / QgsImageWarper code on the oracle side).
  GDALDataset *outDs = static_cast<GDALDataset *>( GDALOpen( out.toUtf8().constData(), GA_ReadOnly ) );
  REQUIRE( outDs != nullptr );
  const auto closeOut = qScopeGuard( [outDs] { GDALClose( outDs ); } );

  double gt[6] = {};
  REQUIRE( GDALGetGeoTransform( outDs, gt ) == CE_None );
  CHECK( gt[1] == Catch::Approx( 0.001 ).margin( 1e-12 ) );
  CHECK( gt[5] == Catch::Approx( -0.001 ).margin( 1e-12 ) );
  CHECK( gt[2] == 0.0 );
  CHECK( gt[4] == 0.0 );
  const OGRSpatialReference *srs = outDs->GetSpatialRef();
  REQUIRE( srs != nullptr );
  const char *epsg = srs->GetAuthorityCode( "EPSG" );
  if ( !epsg )
    epsg = srs->GetAuthorityCode( nullptr );
  REQUIRE( epsg != nullptr );
  CHECK( std::string( epsg ) == "4326" );

  const int W = GDALGetRasterXSize( outDs );
  const int H = GDALGetRasterYSize( outDs );
  REQUIRE( W > 0 );
  REQUIRE( H > 0 );

  GDALDataset *srcDs = static_cast<GDALDataset *>( GDALOpen( src.toUtf8().constData(), GA_ReadOnly ) );
  REQUIRE( srcDs != nullptr );
  const auto closeSrc = qScopeGuard( [srcDs] { GDALClose( srcDs ); } );

  GDALDriverH memDrv = GDALGetDriverByName( "MEM" );
  REQUIRE( memDrv != nullptr );
  GDALDatasetH refDs = GDALCreate( memDrv, "", W, H, 1, GDT_Byte, nullptr );
  REQUIRE( refDs != nullptr );
  const auto closeRef = qScopeGuard( [refDs] { GDALClose( refDs ); } );
  REQUIRE( GDALSetGeoTransform( refDs, gt ) == CE_None );
  REQUIRE( GDALSetProjection( refDs, GDALGetProjectionRef( outDs ) ) == CE_None );

  char **rpcOpts = nullptr;
  rpcOpts = CSLSetNameValue( rpcOpts, "RPC_DEM", dem.toUtf8().constData() );
  rpcOpts = CSLSetNameValue( rpcOpts, "RPC_DEMINTERPOLATION", "bilinear" );
  void *refTransformer = GDALCreateGenImgProjTransformer2( srcDs, refDs, rpcOpts );
  CSLDestroy( rpcOpts );
  REQUIRE( refTransformer != nullptr );

  GDALWarpOptions *psOpts = GDALCreateWarpOptions();
  REQUIRE( psOpts != nullptr );
  psOpts->hSrcDS = srcDs;
  psOpts->hDstDS = refDs;
  psOpts->nBandCount = 1;
  psOpts->panSrcBands = static_cast<int *>( CPLMalloc( sizeof( int ) ) );
  psOpts->panDstBands = static_cast<int *>( CPLMalloc( sizeof( int ) ) );
  psOpts->panSrcBands[0] = 1;
  psOpts->panDstBands[0] = 1;
  psOpts->pfnTransformer = GDALGenImgProjTransform;
  psOpts->pTransformerArg = refTransformer;
  psOpts->eResampleAlg = GRA_Bilinear;

  GDALWarpOperation op;
  const CPLErr initErr = op.Initialize( psOpts );
  CPLErr warpErr = CE_Failure;
  if ( initErr == CE_None )
    warpErr = op.ChunkAndWarpImage( 0, 0, W, H );
  psOpts->pTransformerArg = nullptr; // GDALDestroyWarpOptions does not free pTransformerArg
  GDALDestroyWarpOptions( psOpts );
  GDALDestroyGenImgProjTransformer( refTransformer );

  REQUIRE( initErr == CE_None );
  REQUIRE( warpErr == CE_None );

  std::vector<uint8_t> warpedPixels( static_cast<size_t>( W ) * H );
  std::vector<uint8_t> refPixels( static_cast<size_t>( W ) * H );
  REQUIRE( GDALRasterIO( GDALGetRasterBand( outDs, 1 ), GF_Read, 0, 0, W, H,
                         warpedPixels.data(), W, H, GDT_Byte, 0, 0 ) == CE_None );
  REQUIRE( GDALRasterIO( GDALGetRasterBand( refDs, 1 ), GF_Read, 0, 0, W, H,
                         refPixels.data(), W, H, GDT_Byte, 0, 0 ) == CE_None );

  const auto [minIt, maxIt] = std::minmax_element( warpedPixels.begin(), warpedPixels.end() );
  CHECK( static_cast<int>( *maxIt ) - static_cast<int>( *minIt ) > 32 );

  int maxDiff = 0;
  for ( size_t i = 0; i < warpedPixels.size(); ++i )
    maxDiff = std::max( maxDiff, std::abs( static_cast<int>( warpedPixels[i] )
                                          - static_cast<int>( refPixels[i] ) ) );
  CHECK( maxDiff == 0 );
}
