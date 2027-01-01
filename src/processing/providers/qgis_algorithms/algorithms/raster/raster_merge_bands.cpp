// src/processing/providers/qgis_algorithms/algorithms/raster/raster_merge_bands.cpp
#include "raster_merge_bands.h"

#include <processing/qgsprocessingparameters.h>
#include <processing/qgsprocessingoutputs.h>
#include <processing/qgsprocessingcontext.h>
#include <processing/qgsprocessingfeedback.h>
#include <qgsrasterlayer.h>
#include <qgsrasterdataprovider.h>
#include <qgsrasterblock.h>
#include <qgsrasterfilewriter.h>
#include <qgsrasterpipe.h>
#include <qgsrasterprojector.h>
#include <qgsrectangle.h>
#include <qgscoordinatereferencesystem.h>
#include <qgsgdalutils.h>
#include <qgsogrutils.h>
#include <gdal.h>
#include <QScopeGuard>

#include "../toolbox_raster_preflight.h"
#include "data/raster/gdal_dataset_wrapper.h"
#include "processing/gdal/staged_raster_output.h"

#include <algorithm>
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

void RasterMergeBandsAlgorithm::initAlgorithm( const QVariantMap & )
{
    addParameter( new QgsProcessingParameterMultipleLayers( QStringLiteral( "INPUT_LAYERS" ), QObject::tr( "Input layers" ),
        Qgis::ProcessingSourceType::Raster ) );
    addParameter( new QgsProcessingParameterRasterDestination( QStringLiteral( "OUTPUT" ), QObject::tr( "Merged raster" ) ) );
}

QVariantMap RasterMergeBandsAlgorithm::processAlgorithm( const QVariantMap &parameters, QgsProcessingContext &context, QgsProcessingFeedback *feedback )
{
    QList<QgsMapLayer *> layers = parameterAsLayerList( parameters, QStringLiteral( "INPUT_LAYERS" ), context );
    if ( layers.isEmpty() )
        throw QgsProcessingException( QObject::tr( "No input layers provided" ) );

    // Filter to valid raster layers
    QList<QgsRasterLayer *> rasterLayers;
    for ( QgsMapLayer *layer : layers )
    {
        QgsRasterLayer *rl = qobject_cast<QgsRasterLayer *>( layer );
        if ( rl && rl->dataProvider() )
            rasterLayers.append( rl );
    }

    if ( rasterLayers.isEmpty() )
        throw QgsProcessingException( QObject::tr( "No valid raster layers found" ) );

    const QString destTarget = parameterAsOutputLayer( parameters, QStringLiteral( "OUTPUT" ), context );

    feedback->setProgressText( QObject::tr( "Merging raster bands..." ) );

    // Use the first layer as reference for extent, CRS and dimensions
    QgsRasterLayer *refLayer = rasterLayers.first();
    QgsRectangle extent = refLayer->extent();
    QgsCoordinateReferenceSystem crs = refLayer->crs();
    int nCols = refLayer->width();
    int nRows = refLayer->height();

    for ( QgsRasterLayer *rl : rasterLayers )
    {
        if ( rl->width() != nCols || rl->height() != nRows )
        {
            throw QgsProcessingException(
                QObject::tr( "Raster layer %1 dimensions (%2x%3) do not match reference (%4x%5)" )
                    .arg( rl->name() ).arg( rl->width() ).arg( rl->height() ).arg( nCols ).arg( nRows ) );
        }
        // Same dimensions are not the same grid: a different CRS or origin
        // silently produced a misaligned stack.
        if ( rl->crs() != crs )
            throw QgsProcessingException(
                QObject::tr( "Raster layer %1 CRS (%2) does not match the reference CRS (%3)" )
                    .arg( rl->name(), rl->crs().authid(), crs.authid() ) );
        sicnu::processing::toolbox::requireCompatibleRasterGrid( refLayer, rl, rl->name() );
    }

    // Calculate total band count across all input layers
    int totalBands = 0;
    for ( QgsRasterLayer *rl : rasterLayers )
        totalBands += rl->bandCount();

    if ( totalBands == 0 )
        throw QgsProcessingException( QObject::tr( "Input layers have no bands" ) );

    if ( feedback->isCanceled() )
        return QVariantMap();

    // Output type contract: the output band type is the GDALDataTypeUnion of all
    // input band types — the narrowest GDAL type that preserves every input band.
    // Same-type inputs therefore keep their type; mixed inputs promote to the
    // wider type (e.g. Byte+Float32 -> Float32) instead of silently truncating
    // wider bands to the first band's type. block() builds each tile with
    // provider->dataType(band), so the union is known before any pixel is read.
    struct SourceBand
    {
        QgsRasterDataProvider *provider = nullptr;
        int band = 1;
        QString layerName;
        Qgis::DataType dataType = Qgis::DataType::UnknownDataType;
    };
    std::vector<SourceBand> sources;
    sources.reserve( static_cast<size_t>( totalBands ) );
    for ( QgsRasterLayer *rl : rasterLayers )
    {
        QgsRasterDataProvider *provider = rl->dataProvider();
        for ( int band = 1; band <= provider->bandCount(); ++band )
            sources.push_back( SourceBand{ provider, band, rl->name(), provider->dataType( band ) } );
    }

    GDALDataType gdalType = GDT_Unknown;
    for ( const SourceBand &src : sources )
    {
        const GDALDataType blockType = QgsGdalUtils::gdalDataTypeFromQgisDataType( src.dataType );
        if ( blockType == GDT_Unknown )
            throw QgsProcessingException( QObject::tr( "Unsupported band data type %1" ).arg( qgsEnumValueToKey( src.dataType ) ) );
        gdalType = ( gdalType == GDT_Unknown ) ? blockType : GDALDataTypeUnion( gdalType, blockType );
    }

    // Write multi-band output using GDAL
    GDALDriverH hDriver = GDALGetDriverByName( "GTiff" );
    if ( !hDriver )
        throw QgsProcessingException( QObject::tr( "GTiff driver not available" ) );

    // Stage beside the destination, publish atomically on success (#617).
    auto staged = sicnu::processing::makeStagedRasterOutput( destTarget );
    if ( !staged )
        throw QgsProcessingException( QObject::tr( "Could not allocate a staging path next to %1" ).arg( destTarget ) );
    const QString dest = staged->stagedPath();
    const QByteArray destUtf8 = dest.toUtf8();
    // dataset_unique_ptr closes the dataset on every exit path (including
    // non-QgsProcessingException).
    gdal::dataset_unique_ptr hOutDs( GDALCreate( hDriver, destUtf8.constData(), nCols, nRows, totalBands, gdalType, nullptr ) );
    if ( !hOutDs )
        throw QgsProcessingException( QObject::tr( "Could not create output file %1" ).arg( dest ) );

    // Deletes the (possibly partial) output file on every early exit —
    // cancellation returns and any exception alike — so failures are not
    // mistaken for results. Dismissed once the dataset is fully written.
    auto deleteOutputOnFailure = qScopeGuard( [&hOutDs, &hDriver, &dest]()
    {
        gdal::fast_delete_and_close( hOutDs, hDriver, dest );
    } );

    double geoTransform[6] = { extent.xMinimum(), extent.width() / nCols, 0,
                               extent.yMaximum(), 0, -extent.height() / nRows };
    if ( GDALSetGeoTransform( hOutDs.get(), geoTransform ) != CE_None )
        throw QgsProcessingException( QObject::tr( "Could not set geotransform on %1" ).arg( dest ) );
    if ( crs.isValid() )
    {
        QByteArray wkt = crs.toWkt( Qgis::CrsWktVariant::Wkt1Gdal ).toUtf8();
        if ( GDALSetProjection( hOutDs.get(), wkt.constData() ) != CE_None )
            throw QgsProcessingException( QObject::tr( "Could not set projection on %1" ).arg( dest ) );
    }

    QgsRasterBlockFeedback blockFeedback;
    if ( feedback->isCanceled() )
        blockFeedback.cancel();
    QObject::connect( feedback, &QgsFeedback::canceled,
                      &blockFeedback, &QgsFeedback::cancel, Qt::DirectConnection );

    const int tilesX = nCols / kSceneTile + ( nCols % kSceneTile ? 1 : 0 );
    const int tilesY = nRows / kSceneTile + ( nRows % kSceneTile ? 1 : 0 );
    const long long tileTotal = std::max<long long>( 1, static_cast<long long>( tilesX ) * tilesY );

    for ( int b = 0; b < totalBands; ++b )
    {
        if ( feedback->isCanceled() )
            return QVariantMap();
        const SourceBand &src = sources[static_cast<size_t>( b )];
        GDALRasterBandH hBand = GDALGetRasterBand( hOutDs.get(), b + 1 );
        if ( !hBand )
            throw QgsProcessingException( QObject::tr( "Could not open output band %1" ).arg( b + 1 ) );

        bool nodataDeclared = false;
        int tileDone = 0;
        for ( int row = 0; row < nRows; row += kSceneTile )
        {
            for ( int col = 0; col < nCols; col += kSceneTile )
            {
                if ( feedback->isCanceled() || blockFeedback.isCanceled() )
                    return QVariantMap();

                const int bw = std::min( kSceneTile, nCols - col );
                const int bh = std::min( kSceneTile, nRows - row );
                const QgsRectangle tileExtent = sceneTileExtent( extent, nCols, nRows, col, row, bw, bh );
                std::unique_ptr<QgsRasterBlock> block(
                    src.provider->block( src.band, tileExtent, bw, bh, &blockFeedback ) );
                if ( !block || !block->isValid() )
                {
                    if ( feedback->isCanceled() || blockFeedback.isCanceled() )
                        return QVariantMap();
                    throw QgsProcessingException(
                        QObject::tr( "Could not read band %1 from %2" ).arg( src.band ).arg( src.layerName ) );
                }
                if ( !nodataDeclared )
                {
                    if ( block->hasNoDataValue() )
                        GDALSetRasterNoDataValue( hBand, block->noDataValue() );
                    nodataDeclared = true;
                }
                // eBufType declares the type of the user buffer — each block's own type,
                // not the output type. GDAL converts buffer -> output band type itself.
                const GDALDataType bufType = QgsGdalUtils::gdalDataTypeFromQgisDataType( block->dataType() );
                if ( bufType == GDT_Unknown )
                    throw QgsProcessingException(
                        QObject::tr( "Unsupported band data type %1" ).arg( qgsEnumValueToKey( block->dataType() ) ) );
                void *data = block->bits();
                if ( GDALRasterIO( hBand, GF_Write, col, row, bw, bh, data, bw, bh, bufType, 0, 0 ) != CE_None )
                    throw QgsProcessingException( QObject::tr( "Error writing band %1" ).arg( b + 1 ) );
                ++tileDone;
                feedback->setProgress( 100.0 * ( static_cast<double>( b ) + static_cast<double>( tileDone ) / tileTotal ) / totalBands );
            }
        }
    }
    // GDALClose is where the GTiff driver reports deferred write failures
    // (disk full, quota): the per-band GF_Write checks only covered the
    // driver's cache. A failed final flush must fail the run and remove the
    // partial output — deleteOutputOnFailure is still armed on this path.
    QString closeError;
    if ( !closeDatasetFailClosed( hOutDs.release(), &closeError ) )
    {
        throw QgsProcessingException( closeError.isEmpty()
                                          ? QObject::tr( "Failed to flush merged output %1" ).arg( destTarget )
                                          : closeError );
    }
    deleteOutputOnFailure.dismiss();
    QString publishError;
    if ( !staged->publish( &publishError ) )
        throw QgsProcessingException( publishError.isEmpty()
                                          ? QObject::tr( "Failed to publish merged output %1" ).arg( destTarget )
                                          : publishError );

    feedback->setProgress( 100 );

    QVariantMap results;
    results[QStringLiteral( "OUTPUT" )] = destTarget;
    return results;
}
