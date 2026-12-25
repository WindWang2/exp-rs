// native_clip_raster.h
#pragma once

#include <cmath>
#include <limits>
#include <memory>
#include <processing/qgsprocessingalgorithm.h>
#include "processing/algorithm_help_catalog.h"
#include "processing/gdal/staged_raster_output.h"
#include <processing/qgsprocessingparameters.h>
#include <processing/qgsprocessingoutputs.h>
#include <qgsrasterlayer.h>
#include <qgsrasterfilewriter.h>
#include <qgsrasterpipe.h>
#include <qgsrasterprojector.h>
#include <qgsrasterdataprovider.h>
#include <qgsrectangle.h>
#include <qgsprocessingcontext.h>
#include <qgsprocessingfeedback.h>

#include "processing/gdal/staged_raster_output.h"

class QgsClipRasterByExtentAlgorithm : public QgsProcessingAlgorithm
{
public:
    QgsClipRasterByExtentAlgorithm() = default;
    QString name() const override { return QStringLiteral( "cliprasterbyextent" ); }
    QString displayName() const override { return QObject::tr( "Clip Raster by Extent" ); }
    QString group() const override { return QObject::tr( "Raster analysis" ); }
    QString groupId() const override { return QStringLiteral( "rasteranalysis" ); }
    QStringList tags() const override { return { QObject::tr( "clip" ), QObject::tr( "raster" ), QObject::tr( "extent" ), QObject::tr( "crop" ) }; }
    QString shortDescription() const override
    {
        return SicnuAlgorithmHelp::shortDescription( name(), displayName() );
    }
    QString shortHelpString() const override
    {
        return SicnuAlgorithmHelp::shortHelpString( name(), displayName(), QString(), tags() );
    }

    QgsProcessingAlgorithm *createInstance() const override { return new QgsClipRasterByExtentAlgorithm(); }

protected:
    void initAlgorithm( const QVariantMap & ) override
    {
        addParameter( new QgsProcessingParameterRasterLayer( QStringLiteral( "INPUT" ), QObject::tr( "Input layer" ) ) );
        addParameter( new QgsProcessingParameterExtent( QStringLiteral( "EXTENT" ), QObject::tr( "Extent" ) ) );
        addParameter( new QgsProcessingParameterRasterDestination( QStringLiteral( "OUTPUT" ), QObject::tr( "Clipped raster" ) ) );
    }

    QVariantMap processAlgorithm( const QVariantMap &parameters, QgsProcessingContext &context, QgsProcessingFeedback *feedback ) override
    {
        QgsRasterLayer *layer = parameterAsRasterLayer( parameters, QStringLiteral( "INPUT" ), context );
        if ( !layer || !layer->dataProvider() )
            throw QgsProcessingException( invalidRasterError( parameters, QStringLiteral( "INPUT" ) ) );

        QgsRectangle extent = parameterAsExtent( parameters, QStringLiteral( "EXTENT" ), context, layer->crs() );
        QString dest = parameterAsOutputLayer( parameters, QStringLiteral( "OUTPUT" ), context );

        feedback->setProgressText( QObject::tr( "Clipping raster..." ) );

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

        int nCols = static_cast<int>( std::lround( nColsDouble ) );
        int nRows = static_cast<int>( std::lround( nRowsDouble ) );

        if ( nCols <= 0 || nRows <= 0 )
            throw QgsProcessingException( QObject::tr( "Invalid extent for clipping" ) );

        // Staged publication (#2767): the writer used to create the dataset
        // at the final destination directly, so a cancelled or failed clip
        // truncated the previous product there. Same staged + publish pattern
        // as raster_clip.cpp.
        QString stageError;
        auto staged = sicnu::processing::makeStagedRasterOutput( dest, &stageError );
        if ( !staged )
            throw QgsProcessingException(
              QObject::tr( "Could not stage clipped raster: %1" ).arg( stageError ) );
        QgsRasterFileWriter writer( staged->stagedPath() );
        writer.setOutputFormat( "GTiff" );

        auto pipe = std::make_unique<QgsRasterPipe>();
        if ( !pipe->set( layer->dataProvider()->clone() ) )
        {
            throw QgsProcessingException( QObject::tr( "Could not create raster pipe" ) );
        }

        QgsRasterProjector *projector = new QgsRasterProjector();
        projector->setCrs( layer->crs(), layer->crs() );
        pipe->insert( 2, projector );

        // Cancel wiring (mirrors raster_resample.cpp): without it a cancelled
        // run kept writing the whole clip and only the post-hoc check saw the
        // cancellation (#2767).
        if ( feedback && feedback->isCanceled() )
            throw QgsProcessingException( QObject::tr( "Clip cancelled" ) );
        QgsRasterBlockFeedback rasterFeedback;
        if ( feedback )
        {
            QObject::connect( feedback, &QgsFeedback::canceled,
                              &rasterFeedback, &QgsFeedback::cancel, Qt::DirectConnection );
            QObject::connect( &rasterFeedback, &QgsFeedback::progressChanged,
                              feedback, &QgsFeedback::setProgress, Qt::DirectConnection );
        }
        Qgis::RasterFileWriterResult err = writer.writeRaster( pipe.get(), nCols, nRows, extent, layer->crs(), context.transformContext(), &rasterFeedback );

        if ( err != Qgis::RasterFileWriterResult::Success )
            throw QgsProcessingException( QObject::tr( "Error writing clipped raster" ) );
        if ( feedback && feedback->isCanceled() )
            throw QgsProcessingException( QObject::tr( "Clip cancelled" ) );
        if ( !staged->publish( &stageError ) )
            throw QgsProcessingException(
              QObject::tr( "Could not publish clipped raster: %1" ).arg( stageError ) );

        feedback->setProgress( 100 );

        QVariantMap results;
        results[QStringLiteral( "OUTPUT" )] = dest;
        return results;
    }
};
