/***************************************************************************
     qgsimagewarper.cpp
     --------------------------------------
    Date                 : Sun Sep 16 12:03:14 AKDT 2007
    Copyright            : (C) 2007 by Gary E. Sherman
    Email                : sherman at mrcc dot com
 ***************************************************************************
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 ***************************************************************************/

#include "qgsimagewarper.h"

#include "core/sicnu_logging.h"
#include "processing/gdal/gdal_dataset_wrapper.h"

#include <cmath>
#include <limits>
#include <cpl_conv.h>
#include <cpl_string.h>
#include <cstdio>
#include <gdal.h>
#include <gdalwarper.h>
#include <ogr_spatialref.h>

#include "qgsfeedback.h"
#include "qgsgeoreftransform.h"
#include "qgslogger.h"
#include "qgsmessagelog.h"
#include "qgsogrutils.h"

#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QString>

#include "geospatial/util/atomic_fs.h"

using namespace Qt::StringLiterals;

QgsImageWarper::QgsImageWarper() = default;

QgsImageWarper::QgsImageWarper( QgsFeedback *feedback )
  : mFeedback( feedback )
{}

bool QgsImageWarper::openSrcDSAndGetWarpOpt(
  const QString &input, ResamplingMethod resampling, const GDALTransformerFunc &pfnTransform, gdal::dataset_unique_ptr &hSrcDS, gdal::warp_options_unique_ptr &psWarpOptions
) const
{
  // Open input file
  ensureGdalInit();
  hSrcDS.reset( GDALOpen( input.toUtf8().constData(), GA_ReadOnly ) );
  if ( !hSrcDS )
    return false;

  // Setup warp options.
  psWarpOptions.reset( GDALCreateWarpOptions() );
  psWarpOptions->hSrcDS = hSrcDS.get();
  psWarpOptions->nBandCount = GDALGetRasterCount( hSrcDS.get() );
  psWarpOptions->panSrcBands = ( int * ) CPLMalloc( sizeof( int ) * psWarpOptions->nBandCount );
  psWarpOptions->panDstBands = ( int * ) CPLMalloc( sizeof( int ) * psWarpOptions->nBandCount );
  for ( int i = 0; i < psWarpOptions->nBandCount; ++i )
  {
    psWarpOptions->panSrcBands[i] = i + 1;
    psWarpOptions->panDstBands[i] = i + 1;
  }
  psWarpOptions->pfnProgress = GDALTermProgress;
  psWarpOptions->pfnTransformer = pfnTransform;
  psWarpOptions->eResampleAlg = toGDALResampleAlg( resampling );

  // Check source bands for NoData values and configure GDALWarpOptions
  if ( psWarpOptions->nBandCount > 0 )
  {
    bool hasAnyNoData = false;
    std::vector<double> srcNoData( static_cast<size_t>( psWarpOptions->nBandCount ) );
    for ( int i = 0; i < psWarpOptions->nBandCount; ++i )
    {
      int success = 0;
      GDALRasterBandH hBand = GDALGetRasterBand( hSrcDS.get(), i + 1 );
      const double nd = GDALGetRasterNoDataValue( hBand, &success );
      if ( success )
      {
        hasAnyNoData = true;
        srcNoData[static_cast<size_t>( i )] = nd;
      }
      else
      {
        srcNoData[static_cast<size_t>( i )] = -9999.0;
      }
    }
    if ( hasAnyNoData )
    {
      psWarpOptions->padfSrcNoDataReal = ( double * ) CPLMalloc( sizeof( double ) * psWarpOptions->nBandCount );
      psWarpOptions->padfDstNoDataReal = ( double * ) CPLMalloc( sizeof( double ) * psWarpOptions->nBandCount );
      for ( int i = 0; i < psWarpOptions->nBandCount; ++i )
      {
        psWarpOptions->padfSrcNoDataReal[i] = srcNoData[static_cast<size_t>( i )];
        psWarpOptions->padfDstNoDataReal[i] = srcNoData[static_cast<size_t>( i )];
      }
    }
  }

  return true;
}

bool QgsImageWarper::createDestinationDataset(
  const QString &outputName,
  GDALDatasetH hSrcDS,
  gdal::dataset_unique_ptr &hDstDS,
  uint resX,
  uint resY,
  double *adfGeoTransform,
  bool useZeroAsTrans,
  const QStringList &options,
  const QgsCoordinateReferenceSystem &crs,
  int backgroundValue
)
{
  // create the output file
  GDALDriverH driver = GDALGetDriverByName( "GTiff" );
  if ( !driver )
  {
    return false;
  }
  char **papszOptions = nullptr;
  for ( const QString &option : options )
  {
    QStringList tokens = option.split( '=', Qt::SkipEmptyParts );
    if ( tokens.size() < 2 )
      continue;
    papszOptions = CSLSetNameValue( papszOptions, tokens.at( 0 ).toUtf8().constData(), tokens.at( 1 ).toUtf8().constData() );
  }

  // Verify source has at least one band
  if ( GDALGetRasterCount( hSrcDS ) == 0 )
  {
    CSLDestroy( papszOptions );
    return false;
  }

  hDstDS.reset( GDALCreate( driver, outputName.toUtf8().constData(), resX, resY, GDALGetRasterCount( hSrcDS ), GDALGetRasterDataType( GDALGetRasterBand( hSrcDS, 1 ) ), papszOptions ) );
  CSLDestroy( papszOptions );
  if ( !hDstDS )
  {
    return false;
  }

  if ( CE_None != GDALSetGeoTransform( hDstDS.get(), adfGeoTransform ) )
  {
    return false;
  }

  if ( crs.isValid() )
  {
    OGRSpatialReference oTargetSRS;
    oTargetSRS.importFromWkt( crs.toWkt( Qgis::CrsWktVariant::PreferredGdal ).toUtf8().data() );

    char *wkt = nullptr;
    const OGRErr err = oTargetSRS.exportToWkt( &wkt );
    if ( err != CE_None || GDALSetProjection( hDstDS.get(), wkt ) != CE_None )
    {
      CPLFree( wkt );
      return false;
    }
    CPLFree( wkt );
  }

  for ( int i = 0; i < GDALGetRasterCount( hSrcDS ); ++i )
  {
    GDALRasterBandH hSrcBand = GDALGetRasterBand( hSrcDS, i + 1 );
    GDALRasterBandH hDstBand = GDALGetRasterBand( hDstDS.get(), i + 1 );
    GDALColorTableH cTable = GDALGetRasterColorTable( hSrcBand );
    GDALSetRasterColorInterpretation( hDstBand, GDALGetRasterColorInterpretation( hSrcBand ) );
    if ( cTable )
    {
      GDALSetRasterColorTable( hDstBand, cTable );
    }

    int success;
    const double noData = GDALGetRasterNoDataValue( hSrcBand, &success );
    if ( success )
    {
      GDALSetRasterNoDataValue( hDstBand, noData );
    }
    else if ( useZeroAsTrans )
    {
      GDALSetRasterNoDataValue( hDstBand, 0 );
    }
    // If source has no NoData and useZeroAsTrans is false, do NOT stamp a
    // NoData value on the destination — doing so would mark legitimate pixels
    // equal to backgroundValue (typically 0) as missing/transparent.
  }

  // Pre-fill destination with background value so warp holes show the requested fill.
  if ( backgroundValue != 0 )
  {
    for ( int i = 0; i < GDALGetRasterCount( hSrcDS ); ++i )
    {
      GDALRasterBandH hDstBand = GDALGetRasterBand( hDstDS.get(), i + 1 );
      GDALFillRaster( hDstBand, static_cast<double>( backgroundValue ), 0.0 );
    }
  }

  return true;
}

QgsImageWarper::Result QgsImageWarper::warpFile(
  const QString &input,
  const QString &output,
  const QgsGeorefTransform &georefTransform,
  ResamplingMethod resampling,
  bool useZeroAsTrans,
  const QStringList &options,
  const QgsCoordinateReferenceSystem &crs,
  QgsFeedback *feedback,
  double destResX,
  double destResY,
  int backgroundValue
)
{
  if ( !georefTransform.parametersInitialized() )
    return QgsImageWarper::Result::InvalidParameters;

  gdal::dataset_unique_ptr hSrcDS;
  gdal::dataset_unique_ptr hDstDS;
  gdal::warp_options_unique_ptr psWarpOptions;
  if ( !openSrcDSAndGetWarpOpt( input, resampling, georefTransform.GDALTransformer(), hSrcDS, psWarpOptions ) )
  {
    return QgsImageWarper::Result::SourceError;
  }

  double adfGeoTransform[6];
  int destPixels, destLines;
  CPLErr eErr = GDALSuggestedWarpOutput( hSrcDS.get(), georefTransform.GDALTransformer(), georefTransform.GDALTransformerArgs(), adfGeoTransform, &destPixels, &destLines );
  if ( eErr != CE_None )
  {
    return QgsImageWarper::Result::TransformError;
  }

  // If specified, override the suggested resolution with user values
  if ( destResX != 0.0 || destResY != 0.0 )
  {
    if ( destResX == 0.0 )
      destResX = adfGeoTransform[1];
    if ( destResY == 0.0 )
      destResY = adfGeoTransform[5];

    if ( destResX < 0.0 )
      destResX = -destResX;
    if ( destResY > 0.0 )
      destResY = -destResY;

    // Only reject true orientation failure (pixel height not north-up).
    // Origin X may legitimately be ≤ 0 (e.g. western hemisphere / local CRS).
    if ( adfGeoTransform[5] >= 0.0 )
    {
      QgsDebugError( u"Image is not north up after GDALSuggestedWarpOutput, bailing out."_s );
      return QgsImageWarper::Result::InvalidParameters;
    }
    const double minX = adfGeoTransform[0];
    const double maxX = adfGeoTransform[0] + adfGeoTransform[1] * destPixels;
    const double maxY = adfGeoTransform[3];
    const double minY = adfGeoTransform[3] + adfGeoTransform[5] * destLines;

    const double destPixelsD = ( maxX - minX ) / destResX;
    const double destLinesD = ( minY - maxY ) / destResY;
    constexpr double kMaxDestDimension = static_cast<double>( std::numeric_limits<int>::max() - 1 );
    if ( !std::isfinite( destPixelsD ) || !std::isfinite( destLinesD )
         || destPixelsD < 0.5 || destLinesD < 0.5
         || destPixelsD > kMaxDestDimension || destLinesD > kMaxDestDimension )
    {
      QgsDebugError( u"Requested pixel size produces an invalid or unrepresentable warp output dimension."_s );
      return QgsImageWarper::Result::InvalidParameters;
    }
    destPixels = static_cast<int>( destPixelsD + 0.5 );
    destLines = static_cast<int>( destLinesD + 0.5 );
    adfGeoTransform[0] = minX;
    adfGeoTransform[3] = maxY;
    adfGeoTransform[1] = destResX;
    adfGeoTransform[5] = destResY;
  }

  if ( !createDestinationDataset( output, hSrcDS.get(), hDstDS, destPixels, destLines, adfGeoTransform, useZeroAsTrans, options, crs, backgroundValue ) )
  {
    return QgsImageWarper::Result::DestinationCreationError;
  }

  // Set GDAL callbacks for the progress dialog
  psWarpOptions->pProgressArg = reinterpret_cast<void *>( feedback );
  psWarpOptions->pfnProgress = updateWarpProgress;

  psWarpOptions->hSrcDS = hSrcDS.get();
  psWarpOptions->hDstDS = hDstDS.get();

  // Create a transformer which transforms from source to destination pixels (and vice versa)
  psWarpOptions->pfnTransformer = GeoToPixelTransform;
  psWarpOptions->pTransformerArg = addGeoToPixelTransform( georefTransform.GDALTransformer(), georefTransform.GDALTransformerArgs(), adfGeoTransform );
  if ( !psWarpOptions->pTransformerArg )
  {
    return QgsImageWarper::Result::TransformError;
  }

  // Initialize and execute the warp operation.
  GDALWarpOperation oOperation;
  eErr = oOperation.Initialize( psWarpOptions.get() );
  if ( eErr == CE_None )
    eErr = oOperation.ChunkAndWarpImage( 0, 0, destPixels, destLines );

  destroyGeoToPixelTransform( psWarpOptions->pTransformerArg );
  psWarpOptions.reset();

  const bool wasCancelled = feedback && feedback->isCanceled();
  return wasCancelled ? QgsImageWarper::Result::Canceled
                      : eErr == CE_None ? QgsImageWarper::Result::Success
                                        : QgsImageWarper::Result::WarpFailure;
}

QgsImageWarper::WarpResult QgsImageWarper::warpFile(
  const QString &input,
  const QString &output,
  const QgsGeorefTransform *georefTransform,
  ResamplingMethod resampling,
  bool useZeroAsTrans,
  bool zeroIsTransparent,
  const QgsCoordinateReferenceSystem &crs,
  const QSize &outputSize,
  double destResX,
  double destResY,
  int backgroundValue
)
{
  Q_UNUSED( zeroIsTransparent );
  Q_UNUSED( outputSize );

  QElapsedTimer timer;
  timer.start();
  WarpResult result;

  SICNU_LOG_INFO( SicnuLogTags::Georeferencing, QString( "Warp started: %1 -> %2" ).arg( input, output ) );

  if ( !georefTransform )
  {
    result.status = WarpStatus::SingularTransform;
    result.errorMessage = QStringLiteral( "null transform" );
    return result;
  }
  if ( !georefTransform->parametersInitialized() )
  {
    result.status = WarpStatus::SingularTransform;
    result.errorMessage = QStringLiteral( "transform parameters not initialised (likely singular GCP set)" );
    return result;
  }

  // Pre-flight: verify input is readable.
  CPLErrorReset();
  ensureGdalInit();
  GDALDatasetH probe = GDALOpen( input.toUtf8().constData(), GA_ReadOnly );
  if ( !probe )
  {
    result.status = WarpStatus::InputUnavailable;
    result.errorMessage = QStringLiteral( "Cannot open source: %1" ).arg( input );
    const char *msg = CPLGetLastErrorMsg();
    if ( msg && *msg )
      result.errorMessage += QStringLiteral( " (%1)" ).arg( QString::fromUtf8( msg ) );
    return result;
  }
  GDALClose( probe );

  // RPC warp stamping guard (#363): GDAL RPC transformer outputs WGS84 lon/lat
  // but createDestinationDataset stamps the panel destCrs. If destination is
  // projected (e.g. EPSG:32650) the grid remains in degrees while labeled as
  // meters — silent Earth-scale misplacement. Force/correct to EPSG:4326 for
  // RPC and warn, until a composite WGS84→destCrs warp chain exists.
  QgsCoordinateReferenceSystem effectiveCrs = crs;
  if ( georefTransform->method() == QgsGcpTransformerInterface::TransformMethod::RpcPhysical
       && crs.isValid() && crs.authid() != QStringLiteral( "EPSG:4326" ) )
  {
    QgsMessageLog::logMessage(
      QObject::tr( "RPC warp destination CRS %1 is not EPSG:4326; output grid is in WGS84 degrees — forcing output CRS to EPSG:4326 to avoid mislabeling. Reproject afterwards if a projected CRS is required." )
        .arg( crs.authid() ),
      QStringLiteral( "Georeferencer" ),
      Qgis::MessageLevel::Warning );
    effectiveCrs = QgsCoordinateReferenceSystem( QStringLiteral( "EPSG:4326" ) );
  }

  // Task 11.4.8 — RPC mode: if the inner transformer carries a DEM, warn when
  // its CRS does not match the target CRS (results may shift several pixels).
  // The DEM query flows through the interface (ADR 0057) — no downcast.
  const QString demPath = georefTransform->gcpTransformer()->demPath();
  if ( !demPath.isEmpty() )
  {
    GDALDatasetH demDs = GDALOpen( demPath.toUtf8().constData(), GA_ReadOnly );
    if ( demDs )
    {
      const char *proj = GDALGetProjectionRef( demDs );
      QgsCoordinateReferenceSystem demCrs;
      if ( proj && *proj )
        demCrs = QgsCoordinateReferenceSystem::fromWkt( QString::fromUtf8( proj ) );
      GDALClose( demDs );

      if ( demCrs.isValid() && effectiveCrs.isValid() && demCrs != effectiveCrs )
      {
        QgsMessageLog::logMessage(
          QObject::tr( "DEM CRS (%1) differs from target CRS (%2); RPC results may shift" )
            .arg( demCrs.authid(), effectiveCrs.authid() ),
          QStringLiteral( "Georeferencer" ),
          Qgis::MessageLevel::Warning );
      }
    }
  }

  // Atomic write: warp to temp file, rename on success; never delete existing output.
  const QString tmpOutput = output + QStringLiteral( ".tmp~" );
  if ( !output.isEmpty() && tmpOutput != output )
    QFile::remove( tmpOutput );

  Result legacy = warpFile(
    input, tmpOutput.isEmpty() ? output : tmpOutput, *georefTransform, resampling, useZeroAsTrans,
    QStringList(), effectiveCrs, mFeedback, destResX, destResY, backgroundValue
  );

  if ( mFeedback && mFeedback->isCanceled() )
  {
    if ( !tmpOutput.isEmpty() )
      QFile::remove( tmpOutput );
    result.status = WarpStatus::Cancelled;
    result.durationMs = static_cast<int>( timer.elapsed() );
    return result;
  }

  switch ( legacy )
  {
    case Result::Success:
      result.status = WarpStatus::Ok;
      break;
    case Result::Canceled:
      result.status = WarpStatus::Cancelled;
      if ( !tmpOutput.isEmpty() )
        QFile::remove( tmpOutput );
      result.durationMs = static_cast<int>( timer.elapsed() );
      return result;
    case Result::InvalidParameters:
      result.status = WarpStatus::SingularTransform;
      result.errorMessage = QStringLiteral( "invalid warp parameters" );
      break;
    case Result::SourceError:
      result.status = WarpStatus::InputUnavailable;
      result.errorMessage = QStringLiteral( "Cannot open source: %1" ).arg( input );
      break;
    case Result::TransformError:
    case Result::DestinationCreationError:
    case Result::WarpFailure:
    {
      const char *msg = CPLGetLastErrorMsg();
      QString m = QString::fromUtf8( msg ? msg : "unknown GDAL error" );
      if ( m.contains( QStringLiteral( "No space left" ), Qt::CaseInsensitive ) ||
           m.contains( QStringLiteral( "ENOSPC" ), Qt::CaseInsensitive ) )
      {
        result.status = WarpStatus::DiskFull;
      }
      else
      {
        result.status = WarpStatus::GdalError;
      }
      result.errorMessage = m;
      if ( !tmpOutput.isEmpty() )
        QFile::remove( tmpOutput );
      result.durationMs = static_cast<int>( timer.elapsed() );
      return result;
    }
  }

  if ( result.status == WarpStatus::Ok )
  {
    // #1178 / #1093b: publish via atomic_fs (ReplaceFileW / MoveFileExW). Never
    // delete-then-rename — a locked target must fail closed with the previous
    // good output intact.
    if ( !tmpOutput.isEmpty() && tmpOutput != output )
    {
      try
      {
        // Durability gate (atomic_fs.h contract): flush the staged warp
        // output before the rename.
        sicnu::geo::atomic_fs::fsyncFile( tmpOutput.toStdString() );
        sicnu::geo::atomic_fs::publishStagedFile( tmpOutput.toStdString(), output.toStdString() );
      }
      catch ( const sicnu::geo::GeoError &ex )
      {
        result.status = WarpStatus::GdalError;
        result.errorMessage = QStringLiteral( "Failed to publish warped output: %1" )
                                .arg( QString::fromUtf8( ex.what() ) );
        QFile::remove( tmpOutput );
        result.durationMs = static_cast<int>( timer.elapsed() );
        return result;
      }
    }
    QFileInfo fi( output );
    result.outputBytes = fi.size();
    SICNU_LOG_SUCCESS( SicnuLogTags::Georeferencing, QString( "Warp completed: %1 (%2 bytes, %3 ms)" )
      .arg( output ).arg( result.outputBytes ).arg( result.durationMs ) );
  }
  else
  {
    if ( !tmpOutput.isEmpty() )
      QFile::remove( tmpOutput );
  }
  result.durationMs = static_cast<int>( timer.elapsed() );
  return result;
}

void *QgsImageWarper::addGeoToPixelTransform( GDALTransformerFunc GDALTransformer, void *GDALTransformerArg, double *padfGeotransform ) const
{
  TransformChain *chain = new TransformChain;
  chain->GDALTransformer = GDALTransformer;
  chain->GDALTransformerArg = GDALTransformerArg;
  memcpy( chain->adfGeotransform, padfGeotransform, sizeof( double ) * 6 );
  if ( !GDALInvGeoTransform( chain->adfGeotransform, chain->adfInvGeotransform ) )
  {
    delete chain;
    return nullptr;
  }
  return ( void * ) chain;
}

void QgsImageWarper::destroyGeoToPixelTransform( void *GeoToPixelTransformArg ) const
{
  delete static_cast<TransformChain *>( GeoToPixelTransformArg );
}

int QgsImageWarper::GeoToPixelTransform( void *pTransformerArg, int bDstToSrc, int nPointCount, double *x, double *y, double *z, int *panSuccess )
{
  TransformChain *chain = static_cast<TransformChain *>( pTransformerArg );
  if ( !chain )
  {
    return false;
  }

  if ( !bDstToSrc )
  {
    if ( !chain->GDALTransformer( chain->GDALTransformerArg, bDstToSrc, nPointCount, x, y, z, panSuccess ) )
    {
      return false;
    }
    for ( int i = 0; i < nPointCount; ++i )
    {
      if ( !panSuccess[i] )
        continue;
      const double xP = x[i];
      const double yP = y[i];
      x[i] = chain->adfInvGeotransform[0] + xP * chain->adfInvGeotransform[1] + yP * chain->adfInvGeotransform[2];
      y[i] = chain->adfInvGeotransform[3] + xP * chain->adfInvGeotransform[4] + yP * chain->adfInvGeotransform[5];
    }
  }
  else
  {
    for ( int i = 0; i < nPointCount; ++i )
    {
      const double P = x[i];
      const double L = y[i];
      x[i] = chain->adfGeotransform[0] + P * chain->adfGeotransform[1] + L * chain->adfGeotransform[2];
      y[i] = chain->adfGeotransform[3] + P * chain->adfGeotransform[4] + L * chain->adfGeotransform[5];
    }
    if ( !chain->GDALTransformer( chain->GDALTransformerArg, bDstToSrc, nPointCount, x, y, z, panSuccess ) )
    {
      return false;
    }
  }
  return true;
}

int CPL_STDCALL QgsImageWarper::updateWarpProgress( double dfComplete, const char *pszMessage, void *pProgressArg )
{
  try
  {
    Q_UNUSED( pszMessage )
    QgsFeedback *feedback = static_cast<QgsFeedback *>( pProgressArg );
    if ( !feedback )
      return TRUE;
    feedback->setProgress( std::min( 100.0, dfComplete * 100.0 ) );
    if ( feedback->isCanceled() )
    {
      return FALSE;
    }
    return TRUE;
  }
  catch ( ... )
  {
    return FALSE;
  }
}

GDALResampleAlg QgsImageWarper::toGDALResampleAlg( const QgsImageWarper::ResamplingMethod method ) const
{
  switch ( method )
  {
    case ResamplingMethod::NearestNeighbour:
      return GRA_NearestNeighbour;
    case ResamplingMethod::Bilinear:
      return GRA_Bilinear;
    case ResamplingMethod::Cubic:
      return GRA_Cubic;
    case ResamplingMethod::CubicSpline:
      return GRA_CubicSpline;
    case ResamplingMethod::Lanczos:
      return GRA_Lanczos;
  }

  BUILTIN_UNREACHABLE
}
