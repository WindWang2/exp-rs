// src/processing/providers/qgis_algorithms/algorithms/raster/raster_resample.cpp
#include "raster_resample.h"
#include "processing/gdal/staged_raster_output.h"

#include <memory>
#include <limits>
#include <processing/qgsprocessingparameters.h>
#include <processing/qgsprocessingoutputs.h>
#include <processing/qgsprocessingcontext.h>
#include <processing/qgsprocessingfeedback.h>
#include <qgsrasterlayer.h>
#include <qgsrasterdataprovider.h>
#include <qgsrasterblock.h>
#include <qgsrasterinterface.h>
#include <qgsrasterpipe.h>
#include <qgsrasterprojector.h>
#include <qgsrasterfilewriter.h>
#include <qgsrectangle.h>

#include "processing/gdal/staged_raster_output.h"

void RasterResampleAlgorithm::initAlgorithm( const QVariantMap & )
{
    addParameter( new QgsProcessingParameterRasterLayer( QStringLiteral( "INPUT" ), QObject::tr( "Input layer" ) ) );
    addParameter( new QgsProcessingParameterNumber( QStringLiteral( "RESAMPLE_FACTOR" ), QObject::tr( "Resample factor" ),
        Qgis::ProcessingNumberParameterType::Double, 2.0, false, 0.1, 10.0 ) );
    addParameter( new QgsProcessingParameterRasterDestination( QStringLiteral( "OUTPUT" ), QObject::tr( "Resampled raster" ) ) );
}

QVariantMap RasterResampleAlgorithm::processAlgorithm( const QVariantMap &parameters, QgsProcessingContext &context, QgsProcessingFeedback *feedback )
{
    QgsRasterLayer *layer = parameterAsRasterLayer( parameters, QStringLiteral( "INPUT" ), context );
    if ( !layer || !layer->dataProvider() )
        throw QgsProcessingException( invalidRasterError( parameters, QStringLiteral( "INPUT" ) ) );

    double factor = parameterAsDouble( parameters, QStringLiteral( "RESAMPLE_FACTOR" ), context );
    if ( factor <= 0.0 )
        throw QgsProcessingException( QObject::tr( "Resample factor must be positive" ) );

    QString dest = parameterAsOutputLayer( parameters, QStringLiteral( "OUTPUT" ), context );

    feedback->setProgressText( QObject::tr( "Resampling raster..." ) );

    QgsRasterDataProvider *provider = layer->dataProvider();
    QgsRectangle extent = layer->extent();

    const double newColsDouble = static_cast<double>( layer->width() ) * factor;
    const double newRowsDouble = static_cast<double>( layer->height() ) * factor;
    constexpr double kMaxOutputPixels = 512.0 * 1024.0 * 1024.0;
    if ( newColsDouble > std::numeric_limits<int>::max()
         || newRowsDouble > std::numeric_limits<int>::max()
         || newColsDouble * newRowsDouble > kMaxOutputPixels )
        throw QgsProcessingException( QObject::tr( "Resample dimensions are too large" ) );

    const int newCols = static_cast<int>( newColsDouble );
    const int newRows = static_cast<int>( newRowsDouble );

    if ( newCols <= 0 || newRows <= 0 )
        throw QgsProcessingException( QObject::tr( "Invalid resample dimensions" ) );

    // Staged publication (#2767): the writer used to create the dataset at
    // the final destination directly, so a cancelled or failed resample
    // truncated the previous product there. Same staged + publish pattern as
    // raster_clip.cpp.
    QString stageError;
    auto staged = sicnu::processing::makeStagedRasterOutput( dest, &stageError );
    if ( !staged )
        throw QgsProcessingException(
          QObject::tr( "Could not stage resampled raster: %1" ).arg( stageError ) );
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

    if ( feedback && feedback->isCanceled() )
        throw QgsProcessingException( QObject::tr( "Resample cancelled" ) );
    QgsRasterBlockFeedback rasterFeedback;
    if ( feedback )
    {
        QObject::connect( feedback, &QgsFeedback::canceled,
                          &rasterFeedback, &QgsFeedback::cancel, Qt::DirectConnection );
        QObject::connect( &rasterFeedback, &QgsFeedback::progressChanged,
                          feedback, &QgsFeedback::setProgress, Qt::DirectConnection );
    }
    Qgis::RasterFileWriterResult err = writer.writeRaster( pipe.get(), newCols, newRows, extent, layer->crs(), context.transformContext(), &rasterFeedback );

    if ( err != Qgis::RasterFileWriterResult::Success )
        throw QgsProcessingException( QObject::tr( "Error writing resampled raster" ) );
    if ( feedback && feedback->isCanceled() )
        throw QgsProcessingException( QObject::tr( "Resample cancelled" ) );
    if ( !staged->publish( &stageError ) )
        throw QgsProcessingException(
          QObject::tr( "Could not publish resampled raster: %1" ).arg( stageError ) );

    feedback->setProgress( 100 );

    QVariantMap results;
    results[QStringLiteral( "OUTPUT" )] = dest;
    return results;
}
