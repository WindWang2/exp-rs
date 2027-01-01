// src/processing/providers/qgis_algorithms/algorithms/raster/raster_ndvi.cpp
#include "raster_ndvi.h"

#include <processing/qgsprocessingparameters.h>
#include <processing/qgsprocessingoutputs.h>
#include <processing/qgsprocessingcontext.h>
#include <processing/qgsprocessingfeedback.h>
#include <qgsrasterlayer.h>
#include <qgsrasterdataprovider.h>
#include <qgsrasterblock.h>
#include <qgsrasterfilewriter.h>
#include <qgsrasterpipe.h>
#include <qgsrectangle.h>
#include <qgscoordinatereferencesystem.h>

#include "operators/algorithms/spectral_indices.h"
#include "data/raster/gdal_dataset_wrapper.h"
#include "processing/gdal/staged_raster_output.h"
#include "processing/providers/qgis_algorithms/algorithms/toolbox_raster_preflight.h"

#include <gdal.h>
#include <cpl_conv.h>
#include <cpl_vsi.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <vector>

namespace
{
constexpr int kSceneTile = 256;

QgsRectangle sceneTileExtent( const QgsRectangle &extent, int nCols, int nRows,
                              int col, int row, int bw, int bh )
{
    const double xmin = extent.xMinimum()
                        + static_cast<double>( col ) / static_cast<double>( nCols ) * extent.width();
    const double xmax = ( col + bw == nCols )
                          ? extent.xMaximum()
                          : extent.xMinimum()
                              + static_cast<double>( col + bw ) / static_cast<double>( nCols ) * extent.width();
    const double ymax = extent.yMaximum()
                        - static_cast<double>( row ) / static_cast<double>( nRows ) * extent.height();
    const double ymin = ( row + bh == nRows )
                          ? extent.yMinimum()
                          : extent.yMaximum()
                              - static_cast<double>( row + bh ) / static_cast<double>( nRows ) * extent.height();
    return QgsRectangle( xmin, ymin, xmax, ymax );
}
} // namespace

void RasterNdviAlgorithm::initAlgorithm( const QVariantMap & )
{
    addParameter( new QgsProcessingParameterRasterLayer( QStringLiteral( "RED_BAND" ), QObject::tr( "Red band layer" ) ) );
    addParameter( new QgsProcessingParameterRasterLayer( QStringLiteral( "NIR_BAND" ), QObject::tr( "Near-infrared band layer" ) ) );
    addParameter( new QgsProcessingParameterRasterDestination( QStringLiteral( "OUTPUT" ), QObject::tr( "NDVI" ) ) );
}

QVariantMap RasterNdviAlgorithm::processAlgorithm( const QVariantMap &parameters, QgsProcessingContext &context, QgsProcessingFeedback *feedback )
{
    QgsRasterLayer *redLayer = parameterAsRasterLayer( parameters, QStringLiteral( "RED_BAND" ), context );
    if ( !redLayer || !redLayer->dataProvider() )
        throw QgsProcessingException( invalidRasterError( parameters, QStringLiteral( "RED_BAND" ) ) );

    QgsRasterLayer *nirLayer = parameterAsRasterLayer( parameters, QStringLiteral( "NIR_BAND" ), context );
    if ( !nirLayer || !nirLayer->dataProvider() )
        throw QgsProcessingException( invalidRasterError( parameters, QStringLiteral( "NIR_BAND" ) ) );

    // Stage beside the destination, publish atomically on success (#617).
    const QString destTarget = parameterAsOutputLayer( parameters, QStringLiteral( "OUTPUT" ), context );
    auto staged = sicnu::processing::makeStagedRasterOutput( destTarget );
    if ( !staged )
        throw QgsProcessingException( QObject::tr( "Could not allocate a staging path next to %1" ).arg( destTarget ) );
    const QString dest = staged->stagedPath();

    feedback->setProgressText( QObject::tr( "Calculating NDVI..." ) );

    QgsRasterDataProvider *redProvider = redLayer->dataProvider();
    QgsRasterDataProvider *nirProvider = nirLayer->dataProvider();
    QgsRectangle extent = redLayer->extent();
    int nCols = redLayer->width();
    int nRows = redLayer->height();
    QgsCoordinateReferenceSystem crs = redLayer->crs();

    if ( redLayer->crs() != nirLayer->crs() )
    {
        throw QgsProcessingException(
            QObject::tr( "CRS mismatch: red layer has CRS '%1', but NIR layer has '%2'" )
                .arg( redLayer->crs().authid(), nirLayer->crs().authid() ) );
    }

    sicnu::processing::toolbox::requireCompatibleRasterGrid(
        redLayer, nirLayer, QObject::tr( "NIR band" ) );

    feedback->setProgress( 10 );

    // #1740/#2193: NDVI's ratio cancels SICNU_NUMERIC_SCALE but NOT
    // SICNU_NUMERIC_OFFSET. Subtract each band's stored-space offset before
    // the ratio or the index is silently wrong on imported level-2 products:
    // Sentinel-2 L2A PB >= 04.00 (ESA decode rho = (DN + BOA_ADD_OFFSET)/Q;
    // the stamp is -BOA_ADD_OFFSET = +1000) stores rho 0.4/0.1 as DN
    // 5000/2000 — the offset-blind ratio is 5000/2000 = 2.5, the true NDVI
    // 0.6; Landsat 8/9 C2 L2 (stamped -ADD/MULT) is biased the same way.
    // Offsets are dataset metadata, resolved once and applied per tile.
    const double redOffset = sicnu::processing::toolbox::numericOffsetFromLayer( redLayer );
    const double nirOffset = sicnu::processing::toolbox::numericOffsetFromLayer( nirLayer );
    const float outNodata = std::numeric_limits<float>::quiet_NaN();

    QgsRasterBlockFeedback blockFeedback;
    if ( feedback->isCanceled() )
        blockFeedback.cancel();
    QObject::connect( feedback, &QgsFeedback::canceled,
                      &blockFeedback, &QgsFeedback::cancel, Qt::DirectConnection );

    // Write the block to the output file
    GDALDriverH driver = GDALGetDriverByName( "GTiff" );
    if ( !driver )
        throw QgsProcessingException( QObject::tr( "GTiff driver not available" ) );

    GDALDatasetH dataset = GDALCreate( driver, dest.toUtf8().constData(), nCols, nRows, 1, GDT_Float32, nullptr );
    if ( !dataset )
        throw QgsProcessingException( QObject::tr( "Could not create output file: %1" ).arg( dest ) );
    // EN-08-F17: the row buffer allocation below may throw — the scope then
    // closes the handle instead of leaking it with the output still open.
    sicnu::processing::toolbox::detail::GdalDatasetScope datasetScope( dataset );

    // Set projection and geotransform
    double geoTransform[6] = { extent.xMinimum(), extent.width() / nCols, 0,
                               extent.yMaximum(), 0, -extent.height() / nRows };
    GDALSetGeoTransform( dataset, geoTransform );
    GDALSetProjection( dataset, crs.toWkt().toUtf8().constData() );

    // Write NDVI data
    GDALRasterBandH band = GDALGetRasterBand( dataset, 1 );
    GDALSetRasterNoDataValue( band, outNodata );

    auto discardOutput = [&]() {
        if ( GDALDatasetH handle = datasetScope.release() )
            GDALClose( handle );
        VSIUnlink( dest.toUtf8().constData() );
    };

    const int tilesX = nCols / kSceneTile + ( nCols % kSceneTile ? 1 : 0 );
    const int tilesY = nRows / kSceneTile + ( nRows % kSceneTile ? 1 : 0 );
    const long long tileTotal = std::max<long long>( 1, static_cast<long long>( tilesX ) * tilesY );
    int tileDone = 0;
    std::vector<float> redData;
    std::vector<float> nirData;
    std::vector<float> ndviData;
    std::vector<char> nodataMask;

    for ( int row = 0; row < nRows; row += kSceneTile )
    {
        for ( int col = 0; col < nCols; col += kSceneTile )
        {
            if ( feedback->isCanceled() || blockFeedback.isCanceled() )
            {
                discardOutput();
                return {};
            }

            const int bw = std::min( kSceneTile, nCols - col );
            const int bh = std::min( kSceneTile, nRows - row );
            const QgsRectangle tileExtent = sceneTileExtent( extent, nCols, nRows, col, row, bw, bh );
            const qgssize pixelCount = static_cast<qgssize>( bw ) * static_cast<qgssize>( bh );

            std::unique_ptr<QgsRasterBlock> redBlock( redProvider->block( 1, tileExtent, bw, bh, &blockFeedback ) );
            if ( !redBlock || !redBlock->isValid() )
            {
                discardOutput();
                if ( feedback->isCanceled() || blockFeedback.isCanceled() )
                    return {};
                throw QgsProcessingException( QObject::tr( "Could not read red band" ) );
            }
            std::unique_ptr<QgsRasterBlock> nirBlock( nirProvider->block( 1, tileExtent, bw, bh, &blockFeedback ) );
            if ( !nirBlock || !nirBlock->isValid() )
            {
                discardOutput();
                if ( feedback->isCanceled() || blockFeedback.isCanceled() )
                    return {};
                throw QgsProcessingException( QObject::tr( "Could not read NIR band" ) );
            }

            redData.resize( pixelCount );
            nirData.resize( pixelCount );
            ndviData.resize( pixelCount );
            nodataMask.resize( pixelCount );
            for ( qgssize i = 0; i < pixelCount; i++ )
            {
                const bool missing = redBlock->isNoData( i ) || nirBlock->isNoData( i );
                nodataMask[i] = missing ? 1 : 0;
                if ( missing )
                {
                    redData[i] = outNodata;
                    nirData[i] = outNodata;
                }
                else
                {
                    redData[i] = static_cast<float>( redBlock->value( i ) );
                    nirData[i] = static_cast<float>( nirBlock->value( i ) );
                }
            }
            redBlock.reset();
            nirBlock.reset();

            sicnu::processing::toolbox::applyNumericOffset( redData, redOffset );
            sicnu::processing::toolbox::applyNumericOffset( nirData, nirOffset );
            SpectralIndices::ndvi( nirData.data(), redData.data(), ndviData.data(), pixelCount );
            for ( qgssize i = 0; i < pixelCount; i++ )
            {
                if ( nodataMask[i] )
                    ndviData[i] = outNodata;
            }

            for ( int r = 0; r < bh; ++r )
            {
                // A per-row write error must not be swallowed: the algorithm would
                // report success with a truncated output (#631 P1-25).
                if ( GDALRasterIO( band, GF_Write, col, row + r, bw, 1,
                                   ndviData.data() + static_cast<qgssize>( r ) * bw,
                                   bw, 1, GDT_Float32, 0, 0 )
                     != CE_None )
                {
                    discardOutput();
                    throw QgsProcessingException( QObject::tr( "Failed to write NDVI output row %1" ).arg( row + r ) );
                }
            }

            ++tileDone;
            feedback->setProgress( 10.0 + 60.0 * tileDone / tileTotal );
        }
    }

    // Same close-time flush gate as raster_calculator: the per-row GF_Write
    // checks only covered the driver's cache — GDALClose is where deferred
    // write failures (disk full, quota) surface.
    QString closeError;
    if ( !closeDatasetFailClosed( datasetScope.release(), &closeError ) )
    {
        VSIUnlink( dest.toUtf8().constData() );
        throw QgsProcessingException( closeError.isEmpty()
                                          ? QObject::tr( "Failed to flush NDVI output %1" ).arg( destTarget )
                                          : closeError );
    }
    QString publishError;
    if ( !staged->publish( &publishError ) )
        throw QgsProcessingException( publishError.isEmpty()
                                          ? QObject::tr( "Failed to publish NDVI output %1" ).arg( destTarget )
                                          : publishError );

    feedback->setProgress( 100 );

    QVariantMap results;
    results[QStringLiteral( "OUTPUT" )] = destTarget;
    return results;
}
