#include "rs_template_matcher.h"

#include "core/sicnu_logging.h"
#include "data/raster/gdal_dataset_wrapper.h"

#include "qgscoordinatereferencesystem.h"
#include "qgscoordinatetransform.h"
#include "qgscoordinatetransformcontext.h"
#include "qgsfeedback.h"

#include <QFileInfo>

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <vector>

#include <gdal_priv.h>

#ifdef SICNU_HAS_OPENCV
#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>
#endif

RsTemplateMatcher::RsTemplateMatcher( QgsFeedback *fb )
  : mFb( fb )
{
}

namespace {

bool hasUsableGeoTransform( const double gt[6] )
{
  // Identity (pixel coords as "geo") is not useful for search-region prediction.
  const bool nearIdentity =
    std::abs( gt[0] ) < 1e-9 && std::abs( gt[3] ) < 1e-9
    && std::abs( gt[1] - 1.0 ) < 1e-9 && std::abs( gt[5] - 1.0 ) < 1e-9
    && std::abs( gt[2] ) < 1e-12 && std::abs( gt[4] ) < 1e-12;
  if ( nearIdentity )
    return false;
  // Degenerate pixel size
  const double det = gt[1] * gt[5] - gt[2] * gt[4];
  return std::abs( det ) > 1e-18;
}

void pixelToWorld( const double gt[6], double col, double row, double &x, double &y )
{
  x = gt[0] + gt[1] * col + gt[2] * row;
  y = gt[3] + gt[4] * col + gt[5] * row;
}

bool worldToPixel( const double gt[6], double x, double y, double &col, double &row )
{
  const double det = gt[1] * gt[5] - gt[2] * gt[4];
  if ( std::abs( det ) < 1e-18 )
    return false;
  const double dx = x - gt[0];
  const double dy = y - gt[3];
  col = ( gt[5] * dx - gt[2] * dy ) / det;
  row = ( -gt[4] * dx + gt[1] * dy ) / det;
  return true;
}

int makeOdd( int v )
{
  v = std::max( 9, v );
  if ( v % 2 == 0 )
    ++v;
  return v;
}

#ifdef SICNU_HAS_OPENCV
cv::Mat readBandWindow( GDALDataset *ds, int x0, int y0, int w, int h )
{
  if ( !ds || w <= 0 || h <= 0 )
    return {};
  const int W = ds->GetRasterXSize();
  const int H = ds->GetRasterYSize();
  if ( x0 < 0 || y0 < 0 || x0 + w > W || y0 + h > H )
    return {};

  GDALRasterBand *band = ds->GetRasterBand( 1 );
  // #1839: caller owns ds; fail before RasterIO instead of dereferencing a null band.
  if ( !band )
    return {};
  const GDALDataType dt = band->GetRasterDataType();
  if ( dt == GDT_Byte )
  {
    cv::Mat out( h, w, CV_8UC1 );
    const CPLErr err = band->RasterIO( GF_Read, x0, y0, w, h, out.data, w, h, GDT_Byte, 0, 0 );
    if ( err != CE_None )
      return {};
    return out;
  }
  cv::Mat f( h, w, CV_32FC1 );
  CPLErr err = band->RasterIO( GF_Read, x0, y0, w, h, f.data, w, h, GDT_Float32, 0, 0 );
  if ( err != CE_None )
    return {};
  const int N = w * h;
  float *ptr = reinterpret_cast<float *>( f.data );
  // Fast percentile stretch per window (subsample if large)
  std::vector<float> sample;
  sample.reserve( std::min( N, 20000 ) );
  const int step = std::max( 1, N / 20000 );
  for ( int i = 0; i < N; i += step )
  {
    const float v = ptr[i];
    if ( std::isfinite( v ) )
      sample.push_back( v );
  }
  if ( sample.empty() )
    return cv::Mat( h, w, CV_8UC1, cv::Scalar( 0 ) );
  std::sort( sample.begin(), sample.end() );
  double p2 = sample[sample.size() * 2 / 100];
  double p98 = sample[std::min( sample.size() * 98 / 100, sample.size() - 1 )];
  if ( p98 <= p2 )
  {
    p2 = sample.front();
    p98 = sample.back();
  }
  if ( p98 <= p2 ) p98 = p2 + 1.0;
  cv::Mat out( h, w, CV_8UC1 );
  const double scale = 255.0 / ( p98 - p2 );
  for ( int i = 0; i < N; ++i )
  {
    float v = ptr[i];
    if ( !std::isfinite( v ) ) v = static_cast<float>( p2 );
    double nv = ( v - p2 ) * scale;
    if ( nv < 0 ) nv = 0;
    if ( nv > 255 ) nv = 255;
    out.data[i] = static_cast<uchar>( std::lround( nv ) );
  }
  return out;
}
#endif

} // namespace

RsTemplateMatcher::Result RsTemplateMatcher::run( const QString &srcRaster,
                                                    const QString &refRaster,
                                                    const QgsCoordinateReferenceSystem &refCrsIn,
                                                    const Params &paramsIn,
                                                    const QVector<QgsPointXY> &seedSrcPixels )
{
  Result r;
  Params params = paramsIn;
  params.templateSize = makeOdd( params.templateSize );
  params.searchRadiusPx = std::max( params.templateSize, params.searchRadiusPx );
  params.gridRows = std::max( 1, params.gridRows );
  params.gridCols = std::max( 1, params.gridCols );
  params.edgeMargin = std::max( params.templateSize / 2 + 1, params.edgeMargin );

  SICNU_LOG_INFO( SicnuLogTags::Georeferencing,
                  QStringLiteral( "Template matching started: src=%1 ref=%2 mode=%3" )
                    .arg( QFileInfo( srcRaster ).fileName(),
                          QFileInfo( refRaster ).fileName(),
                          params.seedMode == SeedMode::Grid ? QStringLiteral( "grid" )
                                                            : QStringLiteral( "seeds" ) ) );

  if ( !QFileInfo::exists( srcRaster ) )
  {
    r.errorMessage = QStringLiteral( "Source raster not found: %1" ).arg( srcRaster );
    return r;
  }
  if ( !QFileInfo::exists( refRaster ) )
  {
    r.errorMessage = QStringLiteral( "Reference raster not found: %1" ).arg( refRaster );
    return r;
  }

#ifndef SICNU_HAS_OPENCV
  Q_UNUSED( refCrsIn );
  Q_UNUSED( seedSrcPixels );
  r.errorMessage = QStringLiteral( "OpenCV not available at build time" );
  return r;
#else
  ensureGdalInit();
  GDALDataset *srcDs = static_cast<GDALDataset *>(
    GDALOpen( srcRaster.toUtf8().constData(), GA_ReadOnly ) );
  GDALDataset *refDs = static_cast<GDALDataset *>(
    GDALOpen( refRaster.toUtf8().constData(), GA_ReadOnly ) );
  if ( !srcDs || !refDs )
  {
    if ( srcDs )
      GDALClose( srcDs );
    if ( refDs )
      GDALClose( refDs );
    r.errorMessage = QStringLiteral( "Failed to open SRC or REF raster" );
    return r;
  }
  // #1839: this function owns both datasets; close them before any RasterIO.
  if ( !srcDs->GetRasterBand( 1 ) || !refDs->GetRasterBand( 1 ) )
  {
    GDALClose( srcDs );
    GDALClose( refDs );
    r.errorMessage = QStringLiteral( "SRC or REF raster has no readable band" );
    return r;
  }

  QgsCoordinateReferenceSystem srcCrs;
  const char *srcProj = srcDs->GetProjectionRef();
  if ( srcProj && srcProj[0] != '\0' )
    srcCrs = QgsCoordinateReferenceSystem::fromWkt( QString::fromUtf8( srcProj ) );

  QgsCoordinateReferenceSystem effectiveRefCrs = refCrsIn;
  if ( !effectiveRefCrs.isValid() )
  {
    const char *refProj = refDs->GetProjectionRef();
    if ( refProj && refProj[0] != '\0' )
      effectiveRefCrs = QgsCoordinateReferenceSystem::fromWkt( QString::fromUtf8( refProj ) );
  }

  std::unique_ptr<QgsCoordinateTransform> srcToRefTransform;
  if ( srcCrs.isValid() && effectiveRefCrs.isValid() && srcCrs != effectiveRefCrs )
  {
    try
    {
      srcToRefTransform = std::make_unique<QgsCoordinateTransform>( srcCrs, effectiveRefCrs, QgsCoordinateTransformContext() );
    }
    catch ( ... )
    {
      srcToRefTransform.reset();
    }
  }

  double srcGt[6] = { 0, 1, 0, 0, 0, 1 };
  double refGt[6] = { 0, 1, 0, 0, 0, 1 };
  srcDs->GetGeoTransform( srcGt );
  refDs->GetGeoTransform( refGt );

  const int srcW = srcDs->GetRasterXSize();
  const int srcH = srcDs->GetRasterYSize();
  const int refW = refDs->GetRasterXSize();
  const int refH = refDs->GetRasterYSize();

  if ( params.requireSrcGeo && !hasUsableGeoTransform( srcGt ) )
  {
    GDALClose( srcDs );
    GDALClose( refDs );
    r.errorMessage = QObject::tr("SRC lacks a usable initial geotransform."
      "Template matching predicts the search area from initial coordinates; first give the source image an approximate CRS / georeference,"
      "Or place a few rough GCPs manually first and use the existing-seed mode." );
    return r;
  }
  if ( !hasUsableGeoTransform( refGt ) )
  {
    GDALClose( srcDs );
    GDALClose( refDs );
    r.errorMessage = QObject::tr("REF lacks a usable geotransform; matched points cannot be converted to ground coordinates." );
    return r;
  }

  QVector<QgsPointXY> seeds = seedSrcPixels;
  if ( params.seedMode == SeedMode::Grid || seeds.isEmpty() )
  {
    seeds.clear();
    const int margin = params.edgeMargin;
    if ( srcW <= 2 * margin || srcH <= 2 * margin )
    {
      GDALClose( srcDs );
      GDALClose( refDs );
      r.errorMessage = QObject::tr("The SRC image is too small to generate grid seed points" );
      return r;
    }
    for ( int gy = 0; gy < params.gridRows; ++gy )
    {
      for ( int gx = 0; gx < params.gridCols; ++gx )
      {
        const double fx = ( params.gridCols == 1 )
                            ? 0.5
                            : double( gx ) / double( params.gridCols - 1 );
        const double fy = ( params.gridRows == 1 )
                            ? 0.5
                            : double( gy ) / double( params.gridRows - 1 );
        const double col = margin + fx * ( srcW - 1 - 2 * margin );
        const double row = margin + fy * ( srcH - 1 - 2 * margin );
        seeds.push_back( QgsPointXY( col, row ) );
      }
    }
  }

  const int halfT = params.templateSize / 2;
  const int searchHalf = params.searchRadiusPx;
  if ( params.templateSize <= 0 || searchHalf < 0
       || searchHalf > ( std::numeric_limits<int>::max() - 1 ) / 2 )
  {
    GDALClose( srcDs );
    GDALClose( refDs );
    r.errorMessage = QStringLiteral( "Invalid template matching window parameters" );
    return r;
  }
  r.attempted = int( seeds.size() );

  for ( int i = 0; i < seeds.size(); ++i )
  {
    if ( mFb && mFb->isCanceled() )
    {
      r.errorMessage = QStringLiteral( "cancelled" );
      break;
    }
    if ( mFb )
      mFb->setProgress( 100.0 * double( i ) / double( std::max( 1, int( seeds.size() ) ) ) );

    const double sx = seeds[i].x();
    const double sy = seeds[i].y();
    if ( !std::isfinite( sx ) || !std::isfinite( sy )
         || sx < std::numeric_limits<int>::min() + 1.0 || sx > std::numeric_limits<int>::max() - 1.0
         || sy < std::numeric_limits<int>::min() + 1.0 || sy > std::numeric_limits<int>::max() - 1.0 )
      continue;
    const int sc = int( std::lround( sx ) );
    const int sr = int( std::lround( sy ) );
    // The seed clamp above only bounds sc/sr by INT_MAX-1, so sc + halfT can
    // still exceed INT_MAX for an extreme seed with a large template window;
    // compare in 64-bit to keep the window rejection defined (UI3-01-F14).
    if ( sc < halfT || sr < halfT
         || static_cast<long long>( sc ) + halfT >= srcW
         || static_cast<long long>( sr ) + halfT >= srcH )
      continue;

    cv::Mat templ = readBandWindow( srcDs, sc - halfT, sr - halfT,
                                    params.templateSize, params.templateSize );
    if ( templ.empty() )
      continue;

    double wx = 0, wy = 0;
    pixelToWorld( srcGt, sx, sy, wx, wy );
    if ( srcToRefTransform )
    {
      try
      {
        const QgsPointXY refPt = srcToRefTransform->transform( QgsPointXY( wx, wy ) );
        wx = refPt.x();
        wy = refPt.y();
      }
      catch ( ... )
      {
        continue;
      }
    }
    double predCol = 0, predRow = 0;
    if ( !worldToPixel( refGt, wx, wy, predCol, predRow ) )
      continue;

    // Reject non-finite or implausibly remote predictions before narrowing.
    // A prediction outside this broad overlap envelope cannot produce a
    // search window intersecting the REF raster. The clip below is still
    // done in int64: the envelope alone does not keep pc - searchHalf in int.
    if ( !std::isfinite( predCol ) || !std::isfinite( predRow )
         || predCol < -double( searchHalf ) - 2.0 || predCol > double( refW ) + searchHalf + 2.0
         || predRow < -double( searchHalf ) - 2.0 || predRow > double( refH ) + searchHalf + 2.0 )
      continue;
    // UI3-01-F14: lround-to-int and `pc - searchHalf` / `x0 + sw` overflow
    // signed int when the search radius is near INT_MAX/2. Clip in int64,
    // then narrow only values that already lie inside the REF raster.
    const long long pc64 = std::llround( predCol );
    const long long pr64 = std::llround( predRow );
    const long long search64 = searchHalf;
    const long long x0 = pc64 - search64;
    const long long y0 = pr64 - search64;
    const long long sw = 2 * search64 + 1;
    const long long sh = 2 * search64 + 1;
    const long long rx0_64 = std::max( 0LL, x0 );
    const long long ry0_64 = std::max( 0LL, y0 );
    const long long rx1_64 = std::min( static_cast<long long>( refW ), x0 + sw );
    const long long ry1_64 = std::min( static_cast<long long>( refH ), y0 + sh );
    if ( rx1_64 < rx0_64 || ry1_64 < ry0_64
         || rx0_64 > std::numeric_limits<int>::max()
         || ry0_64 > std::numeric_limits<int>::max() )
      continue;
    const int rx0 = static_cast<int>( rx0_64 );
    const int ry0 = static_cast<int>( ry0_64 );
    const int rw = static_cast<int>( rx1_64 - rx0_64 );
    const int rh = static_cast<int>( ry1_64 - ry0_64 );
    if ( rw < params.templateSize || rh < params.templateSize )
      continue;

    cv::Mat search = readBandWindow( refDs, rx0, ry0, rw, rh );
    if ( search.empty() )
      continue;

    cv::Mat response;
    cv::matchTemplate( search, templ, response, cv::TM_CCOEFF_NORMED );
    double minV = 0, maxV = 0;
    cv::Point minLoc, maxLoc;
    cv::minMaxLoc( response, &minV, &maxV, &minLoc, &maxLoc );
    // A constant template or search window makes TM_CCOEFF_NORMED divide by
    // zero: the response is NaN, and `maxV < minScore` is false for NaN, so
    // the bogus (0,0) peak used to be accepted as a GCP
    // (F-S-app-georeferencer-05-01).
    if ( !std::isfinite( maxV ) || maxV < params.minScore )
      continue;

    // Peak is top-left of template in the (clipped) search image
    const double matchCol = rx0 + maxLoc.x + halfT;
    const double matchRow = ry0 + maxLoc.y + halfT;

    double mx = 0, my = 0;
    pixelToWorld( refGt, matchCol, matchRow, mx, my );

    Match m;
    m.srcPx = QgsPointXY( sx, sy );
    m.dstWorld = QgsPointXY( mx, my );
    m.score = maxV;
    r.matches.push_back( m );
    ++r.accepted;
  }

  GDALClose( srcDs );
  GDALClose( refDs );

  if ( !r.errorMessage.isEmpty() )
    return r;

  if ( r.matches.isEmpty() )
  {
    r.errorMessage = QObject::tr("No matches met the threshold. Increase the search radius or lower the minimum correlation score,"
      "Or check that the SRC initial coordinates are roughly correct.");
    return r;
  }

  if ( mFb )
    mFb->setProgress( 100.0 );
  return r;
#endif
}
