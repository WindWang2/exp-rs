// src/processing/providers/qgis_algorithms/algorithms/remote_sensing/band_math_algorithm.cpp
#include "band_math_algorithm.h"

#include "operators/algorithms/band_math.h"
#include "operators/algorithms/band_math_simd.h"
#include "data/raster/gdal_dataset_wrapper.h"
#include "processing/gdal/staged_raster_output.h"
#include "processing/providers/qgis_algorithms/algorithms/toolbox_raster_preflight.h" // EN-08-F17: GdalDatasetScope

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

#include <gdal.h>
#include <cpl_conv.h>
#include <cpl_vsi.h>

#include <algorithm>
#include <cstring>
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

void BandMathAlgorithm::initAlgorithm( const QVariantMap & )
{
    addParameter( new QgsProcessingParameterMultipleLayers(
        QStringLiteral( "INPUT_LAYERS" ), QObject::tr( "Input raster layers" ),
        Qgis::ProcessingSourceType::Raster ) );
    addParameter( new QgsProcessingParameterString(
        QStringLiteral( "EXPRESSION" ), QObject::tr( "Expression (e.g., (b1 - b2) / (b1 + b2))" ) ) );
    addParameter( new QgsProcessingParameterRasterDestination(
        QStringLiteral( "OUTPUT" ), QObject::tr( "Output raster" ) ) );
}

QVariantMap BandMathAlgorithm::processAlgorithm( const QVariantMap &parameters,
    QgsProcessingContext &context, QgsProcessingFeedback *feedback )
{
    QList<QgsMapLayer *> layers = parameterAsLayerList( parameters, QStringLiteral( "INPUT_LAYERS" ), context );
    if ( layers.isEmpty() )
        throw QgsProcessingException( QObject::tr( "No input layers provided" ) );

    QString expression = parameterAsString( parameters, QStringLiteral( "EXPRESSION" ), context );
    if ( expression.isEmpty() )
        throw QgsProcessingException( QObject::tr( "Expression is empty" ) );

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

    feedback->setProgressText( QObject::tr( "Reading input bands..." ) );

    for ( QgsRasterLayer *rl : rasterLayers )
    {
        if ( rl->crs() != crs )
        {
            throw QgsProcessingException(
                QObject::tr( "CRS mismatch: layer '%1' has CRS '%2', but reference layer has '%3'" )
                    .arg( rl->name(), rl->crs().authid(), crs.authid() ) );
        }
    }

    // Read REFERENCED bands only (b1, b2, ...): a 13-band 50k x 50k stack
    // materialized ~130 GB when the expression touches two bands. Mirror of
    // the raster_calculator filter (#631; P1-26). An empty reference list is
    // a constant expression and still reads every band.
    QString compileError;
    int compileErrorColumn = 0;
    std::vector<int> referenced;
    auto bytecode = BandMath::BandMathBytecode::compile( expression, compileError, compileErrorColumn, &referenced );
    if ( !bytecode )
        throw QgsProcessingException( QObject::tr( "Failed to parse expression at column %1: %2" )
                                          .arg( compileErrorColumn ).arg( compileError ) );
    const QSet<int> wanted( referenced.begin(), referenced.end() );

    struct BandSlot
    {
        QgsRasterDataProvider *provider = nullptr;
        int band = 1;
        int globalIndex = 1;
        QString layerName;
    };
    std::vector<BandSlot> bandSlots;
    QSet<int> loaded;
    int bandIndex = 1;
    for ( QgsRasterLayer *rl : rasterLayers )
    {
        QgsRasterDataProvider *provider = rl->dataProvider();
        for ( int band = 1; band <= provider->bandCount(); ++band )
        {
            // bN indexes the concatenated band sequence: skip bands the
            // expression never references.
            if ( !wanted.isEmpty() && !wanted.contains( bandIndex ) )
            {
                ++bandIndex;
                continue;
            }
            bandSlots.push_back( BandSlot{ provider, band, bandIndex, rl->name() } );
            loaded.insert( bandIndex );
            ++bandIndex;
        }
    }
    bool allReferencedPresent = true;
    for ( int bandNo : referenced )
    {
        if ( !loaded.contains( bandNo ) )
            allReferencedPresent = false;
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

    // Missing bN still has to attempt the bands that do exist: a read failure
    // outranks the evaluate failure on the full-buffer path.
    if ( !allReferencedPresent )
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

    feedback->setProgressText( QObject::tr( "Evaluating expression: %1" ).arg( expression ) );
    feedback->setProgress( 40 );

    // Write output raster
    feedback->setProgressText( QObject::tr( "Writing output raster..." ) );

    // Stage beside the destination and publish atomically on success: a
    // failed or cancelled run can neither leave a partial product at the
    // destination nor destroy the previous result there (#617) — the same
    // three-piece template raster_calculator / raster_ndvi / raster_merge_bands
    // already use (swarm-review PROC-F-2).
    const QString destTarget = parameterAsOutputLayer( parameters, QStringLiteral( "OUTPUT" ), context );
    auto staged = sicnu::processing::makeStagedRasterOutput( destTarget );
    if ( !staged )
        throw QgsProcessingException( QObject::tr( "Could not allocate a staging path next to %1" ).arg( destTarget ) );
    const QString dest = staged->stagedPath();

    GDALDriverH driver = GDALGetDriverByName( "GTiff" );
    if ( !driver )
        throw QgsProcessingException( QObject::tr( "GTiff driver not available" ) );

    GDALDatasetH outDs = GDALCreate( driver, dest.toUtf8().constData(), nCols, nRows, 1, GDT_Float32, nullptr );
    if ( !outDs )
        throw QgsProcessingException( QObject::tr( "Could not create output file: %1" ).arg( dest ) );
    // EN-08-F17: the row buffer allocation below may throw — the scope then
    // closes the handle instead of leaking it with the output still open.
    sicnu::processing::toolbox::detail::GdalDatasetScope outDsScope( outDs );

    double geoTransform[6] = { extent.xMinimum(), extent.width() / nCols, 0,
                               extent.yMaximum(), 0, -extent.height() / nRows };
    GDALSetGeoTransform( outDs, geoTransform );
    GDALSetProjection( outDs, crs.toWkt().toUtf8().constData() );

    GDALRasterBandH outBand = GDALGetRasterBand( outDs, 1 );
    GDALSetRasterNoDataValue( outBand, std::numeric_limits<double>::quiet_NaN() );

    // Row-by-row write: a per-row failure must not be swallowed, and GDALClose
    // is where the GTiff driver reports deferred write failures (disk full,
    // quota) — a failed final flush must fail the run, never report success
    // (#617, #1043 contract).
    auto discardOutput = [&]() {
        if ( GDALDatasetH handle = outDsScope.release() )
            GDALClose( handle );
        VSIUnlink( dest.toUtf8().constData() );
    };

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
                discardOutput();
                if ( read.canceled )
                    return {};
                throw QgsProcessingException( read.error );
            }

            const size_t tilePixels = static_cast<size_t>( bw ) * static_cast<size_t>( bh );
            std::map<int, const float *> bandPtrs;
            for ( int bandNo : referenced )
            {
                const auto it = bandData.find( bandNo );
                if ( it == bandData.end() || it->second.size() < tilePixels )
                {
                    discardOutput();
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
                    discardOutput();
                    throw QgsProcessingException( QObject::tr( "Failed to write output raster at row %1" ).arg( row + r ) );
                }
                if ( feedback->isCanceled() )
                {
                    discardOutput();
                    return {};
                }
            }
            ++tileDone;
            feedback->setProgress( 40.0 + 30.0 * tileDone / tileTotal );
        }
    }

    QString closeError;
    if ( !closeDatasetFailClosed( outDsScope.release(), &closeError ) )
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

QString BandMathAlgorithm::shortHelpString() const
{
    return QObject::tr( "Evaluates arbitrary mathematical expressions on multi-band raster data. Bands are referenced sequentially as b1, b2, ..., bN across all selected input layers." );
}

QVariantMap BandMathAlgorithm::metadata() const
{
    return QVariantMap{
        { QStringLiteral( "purpose" ), QObject::tr( "Performs band algebra and custom spectral index calculations using mathematical expressions." ) },
        { QStringLiteral( "useCases" ), QStringList{ QObject::tr( "Custom index creation (e.g., customized NDVI)" ), QObject::tr( "Band ratioing" ), QObject::tr( "Thresholding and masking" ) } },
        { QStringLiteral( "prerequisites" ), QStringList{ QObject::tr( "Input layers must be rasters." ), QObject::tr( "Expression must use valid variables (b1, b2, etc.)." ) } },
        { QStringLiteral( "limitations" ), QStringList{ QObject::tr( "All input bands must have matching spatial extents and resolutions, or they will be resampled to the first layer's geometry." ) } },
        { QStringLiteral( "workflowHints" ), QStringList{ QObject::tr( "Usually the first step in creating custom classification features or masks." ) } }
    };
}
