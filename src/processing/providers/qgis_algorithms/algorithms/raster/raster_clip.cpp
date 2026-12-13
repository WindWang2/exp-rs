// src/processing/providers/qgis_algorithms/algorithms/raster/raster_clip.cpp
#include "raster_clip.h"

#include <cmath>
#include <limits>
#include <memory>
#include <processing/qgsprocessingparameters.h>
#include <processing/qgsprocessingoutputs.h>
#include <processing/qgsprocessingcontext.h>
#include <processing/qgsprocessingfeedback.h>
#include <qgsrasterlayer.h>
#include <qgsrasterdataprovider.h>
#include <qgsrasterpipe.h>
#include <qgsrasterprojector.h>
#include <qgsrasterfilewriter.h>
#include <qgsrectangle.h>
#include <qgscoordinatetransform.h>
#include <qgscoordinatereferencesystem.h>

#include "processing/gdal/staged_raster_output.h"

void RasterClipAlgorithm::initAlgorithm( const QVariantMap & )
{
    addParameter( new QgsProcessingParameterRasterLayer( QStringLiteral( "INPUT" ), QObject::tr( "Input layer" ) ) );
    addParameter( new QgsProcessingParameterExtent( QStringLiteral( "EXTENT" ), QObject::tr( "Extent" ) ) );
    addParameter( new QgsProcessingParameterRasterDestination( QStringLiteral( "OUTPUT" ), QObject::tr( "Clipped raster" ) ) );
}

QVariantMap RasterClipAlgorithm::processAlgorithm( const QVariantMap &parameters, QgsProcessingContext &context, QgsProcessingFeedback *feedback )
{
    QgsRasterLayer *layer = parameterAsRasterLayer( parameters, QStringLiteral( "INPUT" ), context );
    if ( !layer || !layer->dataProvider() )
        throw QgsProcessingException( invalidRasterError( parameters, QStringLiteral( "INPUT" ) ) );

    QgsRectangle extent = parameterAsExtent( parameters, QStringLiteral( "EXTENT" ), context, layer->crs() );
    QString dest = parameterAsOutputLayer( parameters, QStringLiteral( "OUTPUT" ), context );

    feedback->setProgressText( QObject::tr( "Clipping raster..." ) );

    QgsRasterDataProvider *provider = layer->dataProvider();
    // rasterUnitsPerPixelX/Y() collapse to 0 for a degenerate (empty-extent)
    // layer: the division then yields inf/NaN and std::lround of a non-finite
    // double is undefined behavior, so validate before dividing.
    const double pixelX = layer->rasterUnitsPerPixelX();
    const double pixelY = layer->rasterUnitsPerPixelY();
    if ( !( pixelX > 0.0 ) || !( pixelY > 0.0 )
         || !std::isfinite( pixelX ) || !std::isfinite( pixelY ) )
        throw QgsProcessingException( QObject::tr( "Input raster has a degenerate pixel size" ) );

    const double nColsDouble = extent.width() / pixelX;
    const double nRowsDouble = extent.height() / pixelY;
    if ( !std::isfinite( nColsDouble ) || !std::isfinite( nRowsDouble )
         || nColsDouble > std::numeric_limits<int>::max()
         || nRowsDouble > std::numeric_limits<int>::max() )
        throw QgsProcessingException( QObject::tr( "Clipped output dimensions are too large" ) );

    int nCols = static_cast<int>( std::lround( nColsDouble ) );  // floor truncated up to 1 px (#631 P1-28)
    int nRows = static_cast<int>( std::lround( nRowsDouble ) );

    if ( nCols <= 0 || nRows <= 0 )
        throw QgsProcessingException( QObject::tr( "Invalid extent for clipping" ) );

    // Staged publication: a failed clip must not leave a partial product at
    // the target nor destroy the previous result there.
    QString stageError;
    auto staged = sicnu::processing::makeStagedRasterOutput( dest, &stageError );
    if ( !staged )
        throw QgsProcessingException(
          QObject::tr( "Could not stage clipped raster: %1" ).arg( stageError ) );
    QgsRasterFileWriter writer( staged->stagedPath() );
    writer.setOutputFormat( QStringLiteral( "GTiff" ) );

    auto pipe = std::make_unique<QgsRasterPipe>();
    if ( !pipe->set( provider->clone() ) )
    {
        throw QgsProcessingException( QObject::tr( "Could not create raster pipe" ) );
    }

    QgsRasterProjector *projector = new QgsRasterProjector();
    projector->setCrs( layer->crs(), layer->crs() );
    pipe->insert( 2, projector );

    Qgis::RasterFileWriterResult err = writer.writeRaster( pipe.get(), nCols, nRows, extent, layer->crs(), context.transformContext() );

    if ( err != Qgis::RasterFileWriterResult::Success )
        throw QgsProcessingException( QObject::tr( "Error writing clipped raster" ) );
    if ( !staged->publish( &stageError ) )
        throw QgsProcessingException(
          QObject::tr( "Could not publish clipped raster: %1" ).arg( stageError ) );

    feedback->setProgress( 100 );

    QVariantMap results;
    results[QStringLiteral( "OUTPUT" )] = dest;
    return results;
}
