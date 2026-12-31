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

#include <cmath>
#include <limits>
#include <vector>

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

static std::vector<float> readBandData( QgsRasterDataProvider *provider, int band,
    const QgsRectangle &extent, int nCols, int nRows )
{
    std::unique_ptr<QgsRasterBlock> block( provider->block( band, extent, nCols, nRows ) );
    if ( !block || !block->isValid() )
        return {};

    size_t totalPixels = static_cast<size_t>( nCols ) * static_cast<size_t>( nRows );
    std::vector<float> data( totalPixels );
    for ( size_t i = 0; i < totalPixels; ++i )
    {
        if ( block->isNoData( i ) )
            data[i] = std::numeric_limits<float>::quiet_NaN();
        else
            data[i] = static_cast<float>( block->value( i ) );
    }
    return data;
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

    size_t totalPixels = static_cast<size_t>( nCols ) * static_cast<size_t>( nRows );
    feedback->setProgressText( QObject::tr( "Reading input bands..." ) );

    // Read band data as needed
    std::vector<float> nirData, redData, greenData, blueData, swirData;

    if ( nirLayer && nirLayer->dataProvider() )
    {
        nirData = readBandData( nirLayer->dataProvider(), 1, extent, nCols, nRows );
        if ( nirData.empty() )
            throw QgsProcessingException( QObject::tr( "Could not read NIR band" ) );
    }
    feedback->setProgress( 20 );

    if ( redLayer && redLayer->dataProvider() )
    {
        redData = readBandData( redLayer->dataProvider(), 1, extent, nCols, nRows );
        if ( redData.empty() )
            throw QgsProcessingException( QObject::tr( "Could not read Red band" ) );
    }
    feedback->setProgress( 40 );

    if ( greenLayer && greenLayer->dataProvider() )
    {
        greenData = readBandData( greenLayer->dataProvider(), 1, extent, nCols, nRows );
        if ( greenData.empty() )
            throw QgsProcessingException( QObject::tr( "Could not read Green band" ) );
    }
    feedback->setProgress( 50 );

    if ( blueLayer && blueLayer->dataProvider() )
    {
        blueData = readBandData( blueLayer->dataProvider(), 1, extent, nCols, nRows );
        if ( blueData.empty() )
            throw QgsProcessingException( QObject::tr( "Could not read Blue band" ) );
    }

    if ( swirLayer && swirLayer->dataProvider() )
    {
        swirData = readBandData( swirLayer->dataProvider(), 1, extent, nCols, nRows );
        if ( swirData.empty() )
            throw QgsProcessingException( QObject::tr( "Could not read SWIR band" ) );
    }
    feedback->setProgress( 60 );

    // Compute spectral index
    feedback->setProgressText( QObject::tr( "Computing spectral index..." ) );
    std::vector<float> result( totalPixels );
    bool ok = false;

    switch ( indexType )
    {
        case 0: // NDVI
            // #1740: the ratio cancels the scale but not the offset — subtract
            // each band's stored-space SICNU_NUMERIC_OFFSET first (Landsat 8/9
            // C2 L2, Sentinel-2 L2A PB >= 04.00; stamps are -BOA_ADD_OFFSET so
            // (v - offset) matches the ESA (DN + BOA_ADD_OFFSET)/Q decode).
            sicnu::processing::toolbox::applyNumericOffset(
                nirData, sicnu::processing::toolbox::numericOffsetFromLayer( nirLayer ) );
            sicnu::processing::toolbox::applyNumericOffset(
                redData, sicnu::processing::toolbox::numericOffsetFromLayer( redLayer ) );
            ok = SpectralIndices::ndvi( nirData.data(), redData.data(), result.data(), totalPixels );
            break;
        case 1: // EVI
        {
            const float *probe[3] = { nirData.data(), redData.data(), blueData.data() };
            double offset = 0.0;
            const auto domain = sicnu::processing::toolbox::numericDomainFromLayer(
                nirLayer ? nirLayer : redLayer, probe, 3, totalPixels, &offset );
            // #1740: physical = ( stored - offset ) / scale — the affine term
            // must come off BEFORE the scale division, or EVI's additive
            // constants are anchored to a biased reflectance: +0.2 on Landsat
            // 8/9 C2 L2, +0.1 on Sentinel-2 L2A PB >= 04.00 (ESA encodes
            // DN = rho*Q + BOA_ADD_OFFSET, so the stamp is -BOA_ADD_OFFSET).
            sicnu::processing::toolbox::applyNumericOffset( nirData, offset );
            sicnu::processing::toolbox::applyNumericOffset( redData, offset );
            sicnu::processing::toolbox::applyNumericOffset( blueData, offset );
            sicnu::processing::toolbox::applyNumericDomain( nirData, domain );
            sicnu::processing::toolbox::applyNumericDomain( redData, domain );
            sicnu::processing::toolbox::applyNumericDomain( blueData, domain );
            ok = SpectralIndices::eviUnit( nirData.data(), redData.data(), blueData.data(),
                                           result.data(), totalPixels );
            break;
        }
        case 2: // SAVI
        {
            const float *probe[2] = { nirData.data(), redData.data() };
            double offset = 0.0;
            const auto domain = sicnu::processing::toolbox::numericDomainFromLayer(
                nirLayer ? nirLayer : redLayer, probe, 2, totalPixels, &offset );
            sicnu::processing::toolbox::applyNumericOffset( nirData, offset );
            sicnu::processing::toolbox::applyNumericOffset( redData, offset );
            sicnu::processing::toolbox::applyNumericDomain( nirData, domain );
            sicnu::processing::toolbox::applyNumericDomain( redData, domain );
            ok = SpectralIndices::saviUnit( nirData.data(), redData.data(), result.data(), totalPixels );
            break;
        }
        case 3: // NDWI
            sicnu::processing::toolbox::applyNumericOffset(
                greenData, sicnu::processing::toolbox::numericOffsetFromLayer( greenLayer ) );
            sicnu::processing::toolbox::applyNumericOffset(
                nirData, sicnu::processing::toolbox::numericOffsetFromLayer( nirLayer ) );
            ok = SpectralIndices::ndwi( greenData.data(), nirData.data(), result.data(), totalPixels );
            break;
        case 4: // NDBI
            sicnu::processing::toolbox::applyNumericOffset(
                swirData, sicnu::processing::toolbox::numericOffsetFromLayer( swirLayer ) );
            sicnu::processing::toolbox::applyNumericOffset(
                nirData, sicnu::processing::toolbox::numericOffsetFromLayer( nirLayer ) );
            ok = SpectralIndices::ndbi( swirData.data(), nirData.data(), result.data(), totalPixels );
            break;
        case 5: // MNDWI
            sicnu::processing::toolbox::applyNumericOffset(
                greenData, sicnu::processing::toolbox::numericOffsetFromLayer( greenLayer ) );
            sicnu::processing::toolbox::applyNumericOffset(
                swirData, sicnu::processing::toolbox::numericOffsetFromLayer( swirLayer ) );
            ok = SpectralIndices::mndwi( greenData.data(), swirData.data(), result.data(), totalPixels );
            break;
    }

    if ( !ok )
        throw QgsProcessingException( QObject::tr( "Failed to compute spectral index" ) );

    feedback->setProgress( 80 );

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
    std::vector<float> rowBuf( nCols );
    for ( int row = 0; row < nRows; ++row )
    {
        const size_t offset = static_cast<size_t>( row ) * nCols;
        for ( int col = 0; col < nCols; ++col )
            rowBuf[col] = result[offset + col];
        if ( GDALRasterIO( outBand, GF_Write, 0, row, nCols, 1, rowBuf.data(), nCols, 1, GDT_Float32, 0, 0 ) != CE_None )
        {
            GDALClose( outDsScope.release() );
            VSIUnlink( dest.toUtf8().constData() );
            throw QgsProcessingException( QObject::tr( "Failed to write output raster at row %1" ).arg( row ) );
        }
        if ( feedback->isCanceled() )
        {
            GDALClose( outDsScope.release() );
            VSIUnlink( dest.toUtf8().constData() );
            return {};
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
