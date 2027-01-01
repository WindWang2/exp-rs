// native_hillshade.h
#pragma once

#include <processing/qgsprocessingalgorithm.h>
#include "processing/algorithm_help_catalog.h"
#include <processing/qgsprocessingparameters.h>
#include <processing/qgsprocessingoutputs.h>
#include <qgsrasterlayer.h>
#include <qgsrasterfilewriter.h>
#include <qgsrasterpipe.h>
#include <qgsrasterdataprovider.h>
#include <qgsrasterblock.h>
#include <qgsrectangle.h>
#include <qgsprocessingcontext.h>
#include <qgsprocessingfeedback.h>

#include "operators/algorithms/terrain_analysis.h"
#include "data/raster/math_utils.h"

#include <QFile>

#include "processing/gdal/staged_raster_output.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>

class QgsHillshadeAlgorithm : public QgsProcessingAlgorithm
{
public:
    QgsHillshadeAlgorithm() = default;
    QString name() const override { return QStringLiteral( "hillshade" ); }
    QString displayName() const override { return QObject::tr( "Hillshade" ); }
    QString group() const override { return QObject::tr( "Raster analysis" ); }
    QString groupId() const override { return QStringLiteral( "rasteranalysis" ); }
    QStringList tags() const override { return { QObject::tr( "hillshade" ), QObject::tr( "terrain" ), QObject::tr( "dem" ), QObject::tr( "shading" ) }; }
    QString shortDescription() const override
    {
        return SicnuAlgorithmHelp::shortDescription( name(), displayName() );
    }
    QString shortHelpString() const override
    {
        return SicnuAlgorithmHelp::shortHelpString( name(), displayName(), QString(), tags() );
    }

    QgsProcessingAlgorithm *createInstance() const override { return new QgsHillshadeAlgorithm(); }

protected:
    void initAlgorithm( const QVariantMap & ) override
    {
        addParameter( new QgsProcessingParameterRasterLayer( QStringLiteral( "INPUT" ), QObject::tr( "Input layer" ) ) );
        addParameter( new QgsProcessingParameterNumber( QStringLiteral( "Z_FACTOR" ), QObject::tr( "Z factor" ),
            Qgis::ProcessingNumberParameterType::Double, 1.0, false, 0.0 ) );
        addParameter( new QgsProcessingParameterNumber( QStringLiteral( "SUN_AZIMUTH" ), QObject::tr( "Sun azimuth (degrees)" ),
            Qgis::ProcessingNumberParameterType::Double, 315.0, false, 0.0, 360.0 ) );
        addParameter( new QgsProcessingParameterNumber( QStringLiteral( "SUN_ELEVATION" ), QObject::tr( "Sun elevation (degrees)" ),
            Qgis::ProcessingNumberParameterType::Double, 45.0, false, 0.0, 90.0 ) );
        addParameter( new QgsProcessingParameterRasterDestination( QStringLiteral( "OUTPUT" ), QObject::tr( "Hillshade" ) ) );
    }

    QVariantMap processAlgorithm( const QVariantMap &parameters, QgsProcessingContext &context, QgsProcessingFeedback *feedback ) override
    {
        QgsRasterLayer *layer = parameterAsRasterLayer( parameters, QStringLiteral( "INPUT" ), context );
        if ( !layer || !layer->dataProvider() )
            throw QgsProcessingException( invalidRasterError( parameters, QStringLiteral( "INPUT" ) ) );

        const double zFactor = parameterAsDouble( parameters, QStringLiteral( "Z_FACTOR" ), context );
        const double sunAzimuth = parameterAsDouble( parameters, QStringLiteral( "SUN_AZIMUTH" ), context );
        const double sunElevation = parameterAsDouble( parameters, QStringLiteral( "SUN_ELEVATION" ), context );
        QString dest = parameterAsOutputLayer( parameters, QStringLiteral( "OUTPUT" ), context );

        feedback->setProgressText( QObject::tr( "Generating hillshade..." ) );

        const int nCols = layer->width();
        const int nRows = layer->height();
        // Pixel size in the layer's OWN map units — the block extents below
        // must stay in those units (degrees for a geographic CRS).
        const double unitsPerPixelX = layer->rasterUnitsPerPixelX();
        const double unitsPerPixelY = layer->rasterUnitsPerPixelY();
        // swarm-review PROC-F-1: #612's degree→metre conversion covered only
        // the rs: operator family; the toolbox surface still handed
        // rasterUnitsPerPixelX() (DEGREES for EPSG:4326) straight to the
        // Horn kernels, inflating the gradient by ~1e5 and saturating the
        // output silently. A geographic CRS is converted at the DEM centre
        // latitude through the single owner MathUtils::wgs84ArcAtLatitudeDeg
        // (x uses the longitude arc, y the latitude arc), exactly as
        // rs_terrain_analysis_operator does. Projected CRS values are map
        // units (metres) and pass through unchanged.
        double cellSizeX = unitsPerPixelX;
        double cellSizeY = unitsPerPixelY;
        if ( layer->crs().isGeographic() )
        {
            const double phiDeg = 0.5 * ( layer->extent().yMinimum() + layer->extent().yMaximum() );
            const MathUtils::Wgs84ArcMeters arc = MathUtils::wgs84ArcAtLatitudeDeg( phiDeg );
            cellSizeX *= arc.perDegLon;
            cellSizeY *= arc.perDegLat;
        }
        if ( !( cellSizeX > 0.0 ) )
            cellSizeX = 30.0;
        if ( !( cellSizeY > 0.0 ) )
            cellSizeY = cellSizeX;

        // Read band 1 as float. sourceNoDataValue() is only meaningful when
        // the band actually declares a sentinel: without the sourceHasNoDataValue
        // gate a provider that leaves mSrcNoDataValue empty (only the GDAL
        // provider fills it) hands back a default-constructed 0.0, so honest
        // sea-level DEM pixels would be masked out as NoData. Bands without a
        // declared sentinel use NaN, which the downstream isfinite checks
        // already treat as invalid.
        QgsRasterDataProvider *dp = layer->dataProvider();
        const float nodata = dp->sourceHasNoDataValue( 1 )
            ? static_cast<float>( dp->sourceNoDataValue( 1 ) )
            : std::numeric_limits<float>::quiet_NaN();

        if ( nCols <= 0 || nRows <= 0 )
            throw QgsProcessingException( QObject::tr( "Hillshade computation failed" ) );

        // Horn 3x3. A 1-pixel halo keeps every output pixel on the same
        // interior/border path it has in a full-image call: image-edge
        // pixels stay on the buffer edge (out-of-image neighbours are
        // nodata) and interior pixels see their real neighbours.
        constexpr int kTile = 256;
        constexpr int kHalo = 1;

        QgsRasterBlockFeedback blockFeedback;
        if ( feedback->isCanceled() )
            blockFeedback.cancel();
        QObject::connect( feedback, &QgsFeedback::canceled,
                          &blockFeedback, &QgsFeedback::cancel, Qt::DirectConnection );

        // Write output raster through staging: a failed/cancelled run must
        // not leave a partial file at the target nor destroy the old result.
        QString stageError;
        auto staged = sicnu::processing::makeStagedRasterOutput( dest, &stageError );
        if ( !staged )
            throw QgsProcessingException(
                QObject::tr( "Could not stage the hillshade output: %1" ).arg( stageError ) );
        QgsRasterFileWriter writer( staged->stagedPath() );
        writer.setOutputFormat( "GTiff" );

        QgsRasterDataProvider *outDp = writer.createOneBandRaster(
            Qgis::DataType::Float32, nCols, nRows, layer->extent(), layer->crs() );
        if ( !outDp )
        {
            throw QgsProcessingException( QObject::tr( "Could not create output raster" ) );
        }
        // EN-08-F17: the block loop below allocates QgsRasterBlocks — an
        // exception unwinding through them used to leak the provider (and
        // keep the staged output open). The owner deletes it on every path;
        // the explicit reset() calls keep the original close-then-publish
        // order.
        std::unique_ptr<QgsRasterDataProvider> outDpOwner( outDp );
        // NoData pixels must be declared NaN, not left as the source sentinel
        // (−9999/0) in an otherwise 0..255 product.
        outDp->setNoDataValue( 1, std::numeric_limits<double>::quiet_NaN() );

        const int tilesX = nCols / kTile + ( nCols % kTile ? 1 : 0 );
        const int tilesY = nRows / kTile + ( nRows % kTile ? 1 : 0 );
        const long long tileTotal = std::max<long long>( 1, static_cast<long long>( tilesX ) * tilesY );
        int tileDone = 0;
        const bool scaleZ = std::abs( zFactor - 1.0 ) > 1e-6;
        const float zScale = static_cast<float>( zFactor );

        for ( int row = 0; row < nRows; row += kTile )
        {
            for ( int col = 0; col < nCols; col += kTile )
            {
                if ( feedback->isCanceled() || blockFeedback.isCanceled() )
                {
                    outDpOwner.reset();
                    // The stage guard discards the partial file; the target
                    // is untouched (#1043).
                    return {};
                }

                const int bw = std::min( kTile, nCols - col );
                const int bh = std::min( kTile, nRows - row );
                const int row0 = std::max( 0, row - kHalo );
                const int col0 = std::max( 0, col - kHalo );
                const int row1 = std::min( nRows, row + bh + kHalo );
                const int col1 = std::min( nCols, col + bw + kHalo );
                const int rw = col1 - col0;
                const int rh = row1 - row0;

                const double xMin = layer->extent().xMinimum() + col0 * unitsPerPixelX;
                const double xMax = xMin + rw * unitsPerPixelX;
                const double yMax = layer->extent().yMaximum() - row0 * unitsPerPixelY;
                const double yMin = yMax - rh * unitsPerPixelY;
                const QgsRectangle blockExtent( xMin, yMin, xMax, yMax );

                std::unique_ptr<QgsRasterBlock> block( dp->block( 1, blockExtent, rw, rh, &blockFeedback ) );
                // A failed read used to be filled with the NoData sentinel (or
                // 0) and silently produced a hillshade of fabricated heights.
                if ( !block || !block->isValid() )
                {
                    outDpOwner.reset();
                    if ( feedback->isCanceled() || blockFeedback.isCanceled() )
                        return {};
                    throw QgsProcessingException(
                        QObject::tr( "Could not read DEM block at (%1, %2)" ).arg( col ).arg( row ) );
                }

                const size_t windowPixels = static_cast<size_t>( rw ) * static_cast<size_t>( rh );
                QVector<float> demData( static_cast<qsizetype>( windowPixels ) );
                QVector<float> hsData( static_cast<qsizetype>( windowPixels ) );
                for ( int r = 0; r < rh; ++r )
                {
                    for ( int c = 0; c < rw; ++c )
                    {
                        const double val = block->value( r, c );
                        demData[static_cast<qsizetype>( r ) * rw + c] = std::isnan( val ) ? nodata : static_cast<float>( val );
                    }
                }
                block.reset();

                if ( scaleZ )
                {
                    for ( qsizetype i = 0; i < demData.size(); ++i )
                    {
                        if ( demData[i] != nodata && !std::isnan( demData[i] ) )
                            demData[i] *= zScale;
                    }
                }

                // Cell sizes stay in the DEM's own units — metres for a
                // geographic CRS after the PROC-F-1 conversion above.
                if ( !TerrainAnalysis::hillshade( demData.constData(), hsData.data(), rw, rh,
                                                  static_cast<float>( cellSizeX ), static_cast<float>( cellSizeY ), nodata,
                                                  static_cast<float>( sunAzimuth ), static_cast<float>( sunElevation ) ) )
                {
                    outDpOwner.reset();
                    throw QgsProcessingException( QObject::tr( "Hillshade computation failed" ) );
                }

                QgsRasterBlock outBlock( Qgis::DataType::Float32, bw, bh );
                for ( int r = 0; r < bh; ++r )
                {
                    const int srcR = ( row + r ) - row0;
                    for ( int c = 0; c < bw; ++c )
                    {
                        const int srcC = ( col + c ) - col0;
                        const float value = hsData[static_cast<qsizetype>( srcR ) * rw + srcC];
                        outBlock.setValue(
                            r, c, ( value == nodata || !std::isfinite( value ) )
                                     ? std::numeric_limits<double>::quiet_NaN()
                                     : static_cast<double>( value ) );
                    }
                }
                if ( !outDp->writeBlock( &outBlock, 1, col, row ) )
                {
                    outDpOwner.reset();
                    throw QgsProcessingException( QObject::tr( "Failed to write hillshade block at (%1, %2)" ).arg( col ).arg( row ) );
                }
                ++tileDone;
                feedback->setProgress( 100.0 * tileDone / tileTotal );
            }
        }
        outDpOwner.reset();
        if ( !staged->publish( &stageError ) )
            throw QgsProcessingException(
                QObject::tr( "Could not publish the hillshade output: %1" ).arg( stageError ) );

        feedback->setProgress( 100 );
        return QVariantMap{{QStringLiteral( "OUTPUT" ), dest}};
    }
};
