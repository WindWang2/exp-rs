// src/processing/providers/qgis_algorithms/algorithms/remote_sensing/spectral_index_algorithm.cpp
#include "spectral_index_algorithm.h"

#include "operators/algorithms/spectral_indices.h"
#include "processing/providers/qgis_algorithms/algorithms/toolbox_raster_preflight.h"
#include "data/raster/gdal_dataset_wrapper.h"
#include "processing/gdal/staged_raster_output.h"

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
#include <cmath>
#include <limits>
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

void notePositiveMax( const std::vector<float> &samples, float &maxPos )
{
    for ( float v : samples )
    {
        if ( std::isfinite( v ) && v > maxPos )
            maxPos = v;
    }
}
} // namespace

void SpectralIndexAlgorithm::initAlgorithm( const QVariantMap & )
{
    QStringList indexOptions;
    indexOptions << QStringLiteral( "NDVI" )
                 << QStringLiteral( "EVI" )
                 << QStringLiteral( "SAVI" )
                 << QStringLiteral( "NDWI" )
                 << QStringLiteral( "NDBI" )
                 << QStringLiteral( "MNDWI" );

    addParameter( new QgsProcessingParameterEnum(
        QStringLiteral( "INDEX" ), QObject::tr( "Spectral index" ), indexOptions, false, 0 ) );
    addParameter( new QgsProcessingParameterRasterLayer(
        QStringLiteral( "NIR_BAND" ), QObject::tr( "Near-infrared (NIR) band" ),
        QVariant(), true ) );
    addParameter( new QgsProcessingParameterRasterLayer(
        QStringLiteral( "RED_BAND" ), QObject::tr( "Red band" ),
        QVariant(), true ) );
    addParameter( new QgsProcessingParameterRasterLayer(
        QStringLiteral( "GREEN_BAND" ), QObject::tr( "Green band" ),
        QVariant(), true ) );
    addParameter( new QgsProcessingParameterRasterLayer(
        QStringLiteral( "BLUE_BAND" ), QObject::tr( "Blue band" ),
        QVariant(), true ) );
    addParameter( new QgsProcessingParameterRasterLayer(
        QStringLiteral( "SWIR_BAND" ), QObject::tr( "SWIR band" ),
        QVariant(), true ) );
    addParameter( new QgsProcessingParameterRasterDestination(
        QStringLiteral( "OUTPUT" ), QObject::tr( "Output spectral index" ) ) );
}

QVariantMap SpectralIndexAlgorithm::processAlgorithm( const QVariantMap &parameters,
    QgsProcessingContext &context, QgsProcessingFeedback *feedback )
{
    int indexType = parameterAsEnum( parameters, QStringLiteral( "INDEX" ), context );

    QgsRasterLayer *nirLayer = parameterAsRasterLayer( parameters, QStringLiteral( "NIR_BAND" ), context );
    QgsRasterLayer *redLayer = parameterAsRasterLayer( parameters, QStringLiteral( "RED_BAND" ), context );
    QgsRasterLayer *greenLayer = parameterAsRasterLayer( parameters, QStringLiteral( "GREEN_BAND" ), context );
    QgsRasterLayer *blueLayer = parameterAsRasterLayer( parameters, QStringLiteral( "BLUE_BAND" ), context );
    QgsRasterLayer *swirLayer = parameterAsRasterLayer( parameters, QStringLiteral( "SWIR_BAND" ), context );

    // Determine which bands are needed based on index type
    // 0=NDVI, 1=EVI, 2=SAVI, 3=NDWI, 4=NDBI, 5=MNDWI
    switch ( indexType )
    {
        case 0: // NDVI
        case 2: // SAVI
            if ( !nirLayer || !nirLayer->dataProvider() )
                throw QgsProcessingException( QObject::tr( "NIR band is required for this index" ) );
            if ( !redLayer || !redLayer->dataProvider() )
                throw QgsProcessingException( QObject::tr( "Red band is required for this index" ) );
            break;
        case 1: // EVI
            if ( !nirLayer || !nirLayer->dataProvider() )
                throw QgsProcessingException( QObject::tr( "NIR band is required for EVI" ) );
            if ( !redLayer || !redLayer->dataProvider() )
                throw QgsProcessingException( QObject::tr( "Red band is required for EVI" ) );
            if ( !blueLayer || !blueLayer->dataProvider() )
                throw QgsProcessingException( QObject::tr( "Blue band is required for EVI" ) );
            break;
        case 3: // NDWI
        case 5: // MNDWI
            if ( !greenLayer || !greenLayer->dataProvider() )
                throw QgsProcessingException( QObject::tr( "Green band is required for this index" ) );
            if ( indexType == 3 && ( !nirLayer || !nirLayer->dataProvider() ) )
                throw QgsProcessingException( QObject::tr( "NIR band is required for NDWI" ) );
            if ( indexType == 5 && ( !swirLayer || !swirLayer->dataProvider() ) )
                throw QgsProcessingException( QObject::tr( "SWIR band is required for MNDWI" ) );
            break;
        case 4: // NDBI
            if ( !swirLayer || !swirLayer->dataProvider() )
                throw QgsProcessingException( QObject::tr( "SWIR band is required for NDBI" ) );
            if ( !nirLayer || !nirLayer->dataProvider() )
                throw QgsProcessingException( QObject::tr( "NIR band is required for NDBI" ) );
            break;
        default:
            throw QgsProcessingException( QObject::tr( "Unknown index type" ) );
    }

    // Use the first available layer as reference for extent/dimensions
    QgsRasterLayer *refLayer = nirLayer ? nirLayer : redLayer ? redLayer : greenLayer;
    if ( !refLayer )
        throw QgsProcessingException( QObject::tr( "No valid reference layer" ) );

    QgsRectangle extent = refLayer->extent();
    int nCols = refLayer->width();
    int nRows = refLayer->height();
    QgsCoordinateReferenceSystem crs = refLayer->crs();

    for ( QgsRasterLayer *l : { nirLayer, redLayer, greenLayer, blueLayer, swirLayer } )
    {
        if ( l && l->crs() != crs )
        {
            throw QgsProcessingException(
                QObject::tr( "CRS mismatch: layer '%1' has CRS '%2', but reference layer has '%3'" )
                    .arg( l->name(), l->crs().authid(), crs.authid() ) );
        }
    }

    auto requireGrid = [refLayer]( QgsRasterLayer *layer, const QString &label ) {
        if ( layer && layer != refLayer )
            sicnu::processing::toolbox::requireCompatibleRasterGrid( refLayer, layer, label );
    };
    requireGrid( nirLayer, QObject::tr( "NIR band" ) );
    requireGrid( redLayer, QObject::tr( "Red band" ) );
    requireGrid( greenLayer, QObject::tr( "Green band" ) );
    requireGrid( blueLayer, QObject::tr( "Blue band" ) );
    requireGrid( swirLayer, QObject::tr( "SWIR band" ) );

    if ( nCols <= 0 || nRows <= 0 )
        throw QgsProcessingException( QObject::tr( "Invalid raster dimensions" ) );

    feedback->setProgressText( QObject::tr( "Reading input bands..." ) );

    enum class BandRole
    {
        Nir,
        Red,
        Green,
        Blue,
        Swir
    };
    struct BandInput
    {
        BandRole role = BandRole::Nir;
        QgsRasterLayer *layer = nullptr;
        QgsRasterDataProvider *provider = nullptr;
        QString failText;
        bool participates = false;
        double offset = 0.0;
        std::vector<float> tile;
    };

    // 0=NDVI, 1=EVI, 2=SAVI, 3=NDWI, 4=NDBI, 5=MNDWI. Layers the caller
    // passed are still read even when the index does not use them, so a
    // corrupt optional band fails with the same message as the full read.
    const bool needNir = indexType == 0 || indexType == 1 || indexType == 2 || indexType == 3 || indexType == 4;
    const bool needRed = indexType == 0 || indexType == 1 || indexType == 2;
    const bool needGreen = indexType == 3 || indexType == 5;
    const bool needBlue = indexType == 1;
    const bool needSwir = indexType == 4 || indexType == 5;
    const bool needsDomain = indexType == 1 || indexType == 2;

    std::vector<BandInput> inputs;
    auto consider = [&]( QgsRasterLayer *layer, BandRole role, const QString &failText, bool needed ) {
        if ( !layer || !layer->dataProvider() )
            return;
        BandInput in;
        in.role = role;
        in.layer = layer;
        in.provider = layer->dataProvider();
        in.failText = failText;
        in.participates = needed;
        // Ratio indices: each band's own stored-space offset (#1740).
        // EVI/SAVI share one offset resolved with the numeric domain below.
        if ( !needsDomain && needed )
            in.offset = sicnu::processing::toolbox::numericOffsetFromLayer( layer );
        inputs.push_back( std::move( in ) );
    };
    consider( nirLayer, BandRole::Nir, QObject::tr( "Could not read NIR band" ), needNir );
    consider( redLayer, BandRole::Red, QObject::tr( "Could not read Red band" ), needRed );
    consider( greenLayer, BandRole::Green, QObject::tr( "Could not read Green band" ), needGreen );
    consider( blueLayer, BandRole::Blue, QObject::tr( "Could not read Blue band" ), needBlue );
    consider( swirLayer, BandRole::Swir, QObject::tr( "Could not read SWIR band" ), needSwir );

    QgsRasterBlockFeedback blockFeedback;
    if ( feedback->isCanceled() )
        blockFeedback.cancel();
    QObject::connect( feedback, &QgsFeedback::canceled,
                      &blockFeedback, &QgsFeedback::cancel, Qt::DirectConnection );

    struct InputRead
    {
        bool ok = false;
        bool canceled = false;
        QString error;
    };
    auto readInputs = [&]( int col, int row, int bw, int bh ) -> InputRead {
        const QgsRectangle tileExtent = sceneTileExtent( extent, nCols, nRows, col, row, bw, bh );
        for ( BandInput &in : inputs )
        {
            if ( feedback->isCanceled() || blockFeedback.isCanceled() )
                return InputRead{ false, true, {} };
            if ( !readFloatTile( in.provider, 1, tileExtent, bw, bh, &blockFeedback, in.tile ) )
            {
                if ( feedback->isCanceled() || blockFeedback.isCanceled() )
                    return InputRead{ false, true, {} };
                return InputRead{ false, false, in.failText };
            }
        }
        return InputRead{ true, false, {} };
    };

    // EVI/SAVI pick DN vs unit reflectance once for the whole scene (#801).
    // A per-tile max would change the additive constant wherever a tile's
    // samples fall on the other side of the threshold.
    sicnu::contracts::NumericDomainContract domain = sicnu::contracts::defaultUnitDomain();
    if ( needsDomain )
    {
        float maxPos = 0.0f;
        for ( int row = 0; row < nRows; row += kSceneTile )
        {
            for ( int col = 0; col < nCols; col += kSceneTile )
            {
                const int bw = std::min( kSceneTile, nCols - col );
                const int bh = std::min( kSceneTile, nRows - row );
                const InputRead read = readInputs( col, row, bw, bh );
                if ( !read.ok )
                {
                    if ( read.canceled )
                        return {};
                    throw QgsProcessingException( read.error );
                }
                for ( BandInput &in : inputs )
                {
                    if ( in.participates )
                        notePositiveMax( in.tile, maxPos );
                    in.tile.clear();
                }
            }
        }
        const float sample = maxPos;
        const float *const probeBands[1] = { &sample };
        double sharedOffset = 0.0;
        domain = sicnu::processing::toolbox::numericDomainFromLayer(
            nirLayer ? nirLayer : redLayer,
            maxPos > 0.0f ? probeBands : nullptr,
            maxPos > 0.0f ? 1 : 0,
            maxPos > 0.0f ? static_cast<size_t>( 1 ) : static_cast<size_t>( 0 ),
            &sharedOffset );
        for ( BandInput &in : inputs )
        {
            if ( in.participates )
                in.offset = sharedOffset;
        }
    }

    feedback->setProgressText( QObject::tr( "Computing spectral index..." ) );
    feedback->setProgress( 60 );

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
    auto tileOf = [&]( BandRole role ) -> std::vector<float> * {
        for ( BandInput &in : inputs )
        {
            if ( in.role == role && in.participates )
                return &in.tile;
        }
        return nullptr;
    };

    const int tilesX = nCols / kSceneTile + ( nCols % kSceneTile ? 1 : 0 );
    const int tilesY = nRows / kSceneTile + ( nRows % kSceneTile ? 1 : 0 );
    const long long tileTotal = std::max<long long>( 1, static_cast<long long>( tilesX ) * tilesY );
    int tileDone = 0;
    std::vector<float> result;
    for ( int row = 0; row < nRows; row += kSceneTile )
    {
        for ( int col = 0; col < nCols; col += kSceneTile )
        {
            const int bw = std::min( kSceneTile, nCols - col );
            const int bh = std::min( kSceneTile, nRows - row );
            const InputRead read = readInputs( col, row, bw, bh );
            if ( !read.ok )
            {
                discardOutput();
                if ( read.canceled )
                    return {};
                throw QgsProcessingException( read.error );
            }
            for ( BandInput &in : inputs )
            {
                if ( !in.participates )
                {
                    in.tile.clear();
                    continue;
                }
                // #1740: physical = ( stored - offset ) / scale. The offset
                // comes off before EVI/SAVI's scale division; ratio indices
                // only need the offset (the scale cancels).
                sicnu::processing::toolbox::applyNumericOffset( in.tile, in.offset );
                if ( needsDomain )
                    sicnu::processing::toolbox::applyNumericDomain( in.tile, domain );
            }

            const size_t tilePixels = static_cast<size_t>( bw ) * static_cast<size_t>( bh );
            result.resize( tilePixels );
            std::vector<float> *nir = tileOf( BandRole::Nir );
            std::vector<float> *red = tileOf( BandRole::Red );
            std::vector<float> *green = tileOf( BandRole::Green );
            std::vector<float> *blue = tileOf( BandRole::Blue );
            std::vector<float> *swir = tileOf( BandRole::Swir );
            bool ok = false;
            switch ( indexType )
            {
                case 0: // NDVI
                    ok = nir && red && SpectralIndices::ndvi( nir->data(), red->data(), result.data(), tilePixels );
                    break;
                case 1: // EVI
                    ok = nir && red && blue
                         && SpectralIndices::eviUnit( nir->data(), red->data(), blue->data(), result.data(), tilePixels );
                    break;
                case 2: // SAVI
                    ok = nir && red && SpectralIndices::saviUnit( nir->data(), red->data(), result.data(), tilePixels );
                    break;
                case 3: // NDWI
                    ok = green && nir && SpectralIndices::ndwi( green->data(), nir->data(), result.data(), tilePixels );
                    break;
                case 4: // NDBI
                    ok = swir && nir && SpectralIndices::ndbi( swir->data(), nir->data(), result.data(), tilePixels );
                    break;
                case 5: // MNDWI
                    ok = green && swir && SpectralIndices::mndwi( green->data(), swir->data(), result.data(), tilePixels );
                    break;
                default:
                    break;
            }
            if ( !ok )
            {
                discardOutput();
                throw QgsProcessingException( QObject::tr( "Failed to compute spectral index" ) );
            }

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
            feedback->setProgress( 60.0 + 20.0 * tileDone / tileTotal );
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

QString SpectralIndexAlgorithm::shortHelpString() const
{
    return QObject::tr( "Computes standard remote sensing vegetation, water, and build-up indices (NDVI, EVI, SAVI, NDWI, NDBI, MNDWI) using red, near-infrared, blue, green, and shortwave infrared bands." );
}

QVariantMap SpectralIndexAlgorithm::metadata() const
{
    return QVariantMap{
        { QStringLiteral( "purpose" ), QObject::tr( "Standard spectral index computation." ) },
        { QStringLiteral( "useCases" ), QStringList{ QObject::tr( "Vegetation health monitoring (NDVI, EVI, SAVI)" ), QObject::tr( "Water body mapping (NDWI, MNDWI)" ), QObject::tr( "Built-up area detection (NDBI)" ) } },
        { QStringLiteral( "prerequisites" ), QStringList{ QObject::tr( "Input raster must contain the bands required for the selected index." ) } },
        { QStringLiteral( "limitations" ), QStringList{ QObject::tr( "Requires correctly mapping red, NIR, blue, green, or SWIR bands depending on the selected index." ) } },
        { QStringLiteral( "workflowHints" ), QStringList{ QObject::tr( "Can be used to generate input features for supervised image classifiers (SVM, Random Forest)." ) } }
    };
}
