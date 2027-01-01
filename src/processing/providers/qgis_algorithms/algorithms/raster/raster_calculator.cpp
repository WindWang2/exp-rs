// src/processing/providers/qgis_algorithms/algorithms/raster/raster_calculator.cpp
#include "raster_calculator.h"

#include <processing/qgsprocessingparameters.h>
#include <processing/qgsprocessingoutputs.h>
#include <processing/qgsprocessingcontext.h>
#include <processing/qgsprocessingfeedback.h>
#include <qgsrasterlayer.h>
#include <qgsrasterdataprovider.h>
#include <qgsrasterblock.h>
#include <qgsrasterfilewriter.h>
#include <qgsrectangle.h>
#include <qgscoordinatereferencesystem.h>

#include <operators/algorithms/band_math.h>
#include <data/raster/gdal_dataset_wrapper.h>
#include <processing/gdal/staged_raster_output.h>

#include <gdal.h>
#include <cpl_conv.h>
#include <cpl_vsi.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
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

bool readFloatTile( QgsRasterDataProvider *provider, int band, const QgsRectangle &tileExtent,
                    int bw, int bh, QgsRasterBlockFeedback *blockFeedback, std::vector<float> &out )
{
    std::unique_ptr<QgsRasterBlock> block( provider->block( band, tileExtent, bw, bh, blockFeedback ) );
    if ( !block || !block->isValid() )
        return false;
    const size_t n = static_cast<size_t>( bw ) * static_cast<size_t>( bh );
    out.resize( n );
    for ( size_t i = 0; i < n; ++i )
    {
        if ( block->isNoData( i ) )
            out[i] = std::numeric_limits<float>::quiet_NaN();
        else
            out[i] = static_cast<float>( block->value( i ) );
    }
    return true;
}
} // namespace

void RasterCalculatorAlgorithm::initAlgorithm( const QVariantMap & )
{
    addParameter( new QgsProcessingParameterMultipleLayers( QStringLiteral( "INPUT_LAYERS" ), QObject::tr( "Input layers" ),
        Qgis::ProcessingSourceType::Raster ) );
    addParameter( new QgsProcessingParameterString( QStringLiteral( "EXPRESSION" ), QObject::tr( "Expression" ) ) );
    addParameter( new QgsProcessingParameterRasterDestination( QStringLiteral( "OUTPUT" ), QObject::tr( "Output raster" ) ) );
}

QVariantMap RasterCalculatorAlgorithm::processAlgorithm( const QVariantMap &parameters, QgsProcessingContext &context, QgsProcessingFeedback *feedback )
{
    QList<QgsMapLayer *> layers = parameterAsLayerList( parameters, QStringLiteral( "INPUT_LAYERS" ), context );
    if ( layers.isEmpty() )
        throw QgsProcessingException( QObject::tr( "No input layers provided" ) );

    QString expression = parameterAsString( parameters, QStringLiteral( "EXPRESSION" ), context );
    if ( expression.isEmpty() )
        throw QgsProcessingException( QObject::tr( "Expression is empty" ) );

    // Stage beside the destination, publish atomically on success: a failed
    // or cancelled run can neither leave a partial product at the destination
    // nor destroy the previous result there (#617).
    const QString destTarget = parameterAsOutputLayer( parameters, QStringLiteral( "OUTPUT" ), context );
    auto staged = sicnu::processing::makeStagedRasterOutput( destTarget );
    if ( !staged )
        throw QgsProcessingException( QObject::tr( "Could not allocate a staging path next to %1" ).arg( destTarget ) );
    const QString dest = staged->stagedPath();

    feedback->setProgressText( QObject::tr( "Evaluating raster expression..." ) );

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

    // Use first layer as spatial reference
    QgsRasterLayer *refLayer = rasterLayers.first();
    QgsRectangle extent = refLayer->extent();
    int nCols = refLayer->width();
    int nRows = refLayer->height();
    QgsCoordinateReferenceSystem crs = refLayer->crs();

    if ( nCols <= 0 || nRows <= 0 )
        throw QgsProcessingException( QObject::tr( "Invalid raster dimensions" ) );

    for ( QgsRasterLayer *rl : rasterLayers )
    {
        if ( rl->crs() != crs )
        {
            throw QgsProcessingException(
                QObject::tr( "CRS mismatch: layer '%1' has CRS '%2', but reference layer has '%3'" )
                    .arg( rl->name(), rl->crs().authid(), crs.authid() ) );
        }
    }

    feedback->setProgress( 10 );

    // 384: only materialize bands referenced by the expression (e.g. "b1+b2" on a
    // 13-band stack reads 2 bands, not 13). Falls back to all bands on parse error.
    QString compileError;
    int compileErrorColumn = 0;
    std::vector<int> required;
    auto bytecode = BandMath::BandMathBytecode::compile( expression, compileError, compileErrorColumn, &required );
    const bool parsed = bytecode.has_value();
    std::sort( required.begin(), required.end() );
    required.erase( std::unique( required.begin(), required.end() ), required.end() );
    const bool filterBands = parsed && !required.empty();

    // Validate referenced band numbers against total band count early
    int totalBandCount = 0;
    for ( QgsRasterLayer *rl : rasterLayers )
        totalBandCount += rl->dataProvider()->bandCount();
    if ( filterBands )
    {
        for ( int b : required )
            if ( b < 1 || b > totalBandCount )
                throw QgsProcessingException( QObject::tr( "Expression references band b%1 but only %2 bands are available" ).arg( b ).arg( totalBandCount ) );
    }

    struct BandSlot
    {
        QgsRasterDataProvider *provider = nullptr;
        int band = 1;
        int globalIndex = 1;
        QString layerName;
    };
    std::vector<BandSlot> bandSlots;
    int bandIndex = 1;
    for ( QgsRasterLayer *rl : rasterLayers )
    {
        QgsRasterDataProvider *provider = rl->dataProvider();
        for ( int band = 1; band <= provider->bandCount(); ++band )
        {
            const int globalIdx = bandIndex++;
            if ( filterBands && std::find( required.begin(), required.end(), globalIdx ) == required.end() )
                continue;
            bandSlots.push_back( BandSlot{ provider, band, globalIdx, rl->name() } );
        }
    }

    QgsRasterBlockFeedback blockFeedback;
    if ( feedback->isCanceled() )
        blockFeedback.cancel();
    QObject::connect( feedback, &QgsFeedback::canceled,
                      &blockFeedback, &QgsFeedback::cancel, Qt::DirectConnection );

    struct TileRead
    {
        bool ok = false;
        bool canceled = false;
        QString error;
    };
    auto readSlots = [&]( int col, int row, int bw, int bh, BandMath::BandData &bandData ) -> TileRead {
        const QgsRectangle tileExtent = sceneTileExtent( extent, nCols, nRows, col, row, bw, bh );
        for ( const BandSlot &slot : bandSlots )
        {
            if ( feedback->isCanceled() || blockFeedback.isCanceled() )
                return TileRead{ false, true, {} };
            if ( !readFloatTile( slot.provider, slot.band, tileExtent, bw, bh, &blockFeedback, bandData[slot.globalIndex] ) )
            {
                if ( feedback->isCanceled() || blockFeedback.isCanceled() )
                    return TileRead{ false, true, {} };
                return TileRead{ false, false,
                                 QObject::tr( "Could not read band %1 from %2" ).arg( slot.band ).arg( slot.layerName ) };
            }
        }
        return TileRead{ true, false, {} };
    };

    // A parse error still walks every source tile so a band that cannot be
    // read fails before the expression error, matching the full-buffer path.
    if ( !parsed )
    {
        BandMath::BandData ignored;
        for ( int row = 0; row < nRows; row += kSceneTile )
        {
            for ( int col = 0; col < nCols; col += kSceneTile )
            {
                const int bw = std::min( kSceneTile, nCols - col );
                const int bh = std::min( kSceneTile, nRows - row );
                const TileRead read = readSlots( col, row, bw, bh, ignored );
                if ( !read.ok )
                {
                    if ( read.canceled )
                        return {};
                    throw QgsProcessingException( read.error );
                }
            }
        }
        throw QgsProcessingException( QObject::tr( "Failed to evaluate expression: %1" ).arg( expression ) );
    }

    feedback->setProgress( 40 );

    // Write output as single-band GeoTIFF
    GDALDriverH driver = GDALGetDriverByName( "GTiff" );
    if ( !driver )
        throw QgsProcessingException( QObject::tr( "GTiff driver not available" ) );

    GDALDatasetH outDs = GDALCreate( driver, dest.toUtf8().constData(), nCols, nRows, 1, GDT_Float32, nullptr );
    if ( !outDs )
        throw QgsProcessingException( QObject::tr( "Could not create output file: %1" ).arg( dest ) );

    auto discardOpenOutput = [&]() {
        if ( !outDs )
            return;
        GDALClose( outDs );
        outDs = nullptr;
        // GDALClose flushes a valid-but-truncated GeoTIFF; remove it so a
        // failed run cannot leave a plausible-looking partial product
        // (#1043).
        VSIUnlink( dest.toUtf8().constData() );
    };

    // Set GeoTransform
    double geoTransform[6] = { extent.xMinimum(), extent.width() / nCols, 0,
                               extent.yMaximum(), 0, -extent.height() / nRows };
    GDALSetGeoTransform( outDs, geoTransform );

    // Set CRS
    std::string wkt = crs.toWkt().toStdString();
    GDALSetProjection( outDs, wkt.c_str() );

    // Write data
    GDALRasterBandH outBand = GDALGetRasterBand( outDs, 1 );
    GDALSetRasterNoDataValue( outBand, std::numeric_limits<float>::quiet_NaN() );

    const int tilesX = nCols / kSceneTile + ( nCols % kSceneTile ? 1 : 0 );
    const int tilesY = nRows / kSceneTile + ( nRows % kSceneTile ? 1 : 0 );
    const long long tileTotal = std::max<long long>( 1, static_cast<long long>( tilesX ) * tilesY );
    int tileDone = 0;
    BandMath::BandData bandData;
    std::vector<float> result;
    for ( int row = 0; row < nRows; row += kSceneTile )
    {
        for ( int col = 0; col < nCols; col += kSceneTile )
        {
            const int bw = std::min( kSceneTile, nCols - col );
            const int bh = std::min( kSceneTile, nRows - row );
            const TileRead read = readSlots( col, row, bw, bh, bandData );
            if ( !read.ok )
            {
                discardOpenOutput();
                if ( read.canceled )
                    return {};
                throw QgsProcessingException( read.error );
            }

            const size_t tilePixels = static_cast<size_t>( bw ) * static_cast<size_t>( bh );
            std::map<int, const float *> bandPtrs;
            for ( int bandNo : required )
            {
                const auto it = bandData.find( bandNo );
                if ( it == bandData.end() || it->second.size() < tilePixels )
                {
                    discardOpenOutput();
                    throw QgsProcessingException( QObject::tr( "Failed to evaluate expression: %1" ).arg( expression ) );
                }
                bandPtrs.emplace( bandNo, it->second.data() );
            }
            result.resize( tilePixels );
            bytecode->evaluateSimd( bandPtrs, result.data(), tilePixels );

            for ( int r = 0; r < bh; ++r )
            {
                if ( GDALRasterIO( outBand, GF_Write, col, row + r, bw, 1,
                                   result.data() + static_cast<size_t>( r ) * static_cast<size_t>( bw ),
                                   bw, 1, GDT_Float32, 0, 0 )
                     != CE_None )
                {
                    discardOpenOutput();
                    throw QgsProcessingException( QObject::tr( "Failed to write output raster at row %1" ).arg( row + r ) );
                }
                if ( feedback->isCanceled() )
                {
                    discardOpenOutput();
                    return {};
                }
            }
            ++tileDone;
            feedback->setProgress( 40.0 + 30.0 * tileDone / tileTotal );
        }
    }

    feedback->setProgress( 70 );

    // GDALClose is where the GTiff driver reports deferred write failures
    // (disk full, quota): the per-row GF_Write checks only covered the
    // driver's cache. A failed final flush must fail the run and remove the
    // partial output, never report success (#617, #1043 contract).
    QString closeError;
    if ( !closeDatasetFailClosed( outDs, &closeError ) )
    {
        VSIUnlink( dest.toUtf8().constData() );
        throw QgsProcessingException( closeError.isEmpty()
                                          ? QObject::tr( "Failed to flush output raster %1" ).arg( destTarget )
                                          : closeError );
    }
    QString publishError;
    if ( !staged->publish( &publishError ) )
        throw QgsProcessingException( publishError.isEmpty()
                                          ? QObject::tr( "Failed to publish output raster %1" ).arg( destTarget )
                                          : publishError );

    feedback->setProgress( 100 );

    QVariantMap results;
    results[QStringLiteral( "OUTPUT" )] = destTarget;
    return results;
}
