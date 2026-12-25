/***************************************************************************
 * rs_spectral_detection_operators.cpp — Milestone C (matched filter + ACE),
 * Spectral Intelligence 12.0 (CEM) and Spectral Intelligence 13.0
 * (TCIMF, OSP).
 *
 * All detectors share the RX operator's streamed valid-pixel predicate.
 * Background matrix by family:
 *   MF/ACE    mean + covariance (mean-centered), three passes
 *   CEM/TCIMF correlation (raw second moment), two passes
 *   OSP       none — the undesired subspace is an input, one scoring pass
 * Only the per-pixel scoring kernel and the background statistics differ.
 ***************************************************************************/
#include "rs_spectral_detection_operators.h"

#include "operators/framework/rs_json_params.h"
#include "operators/framework/rs_operator_context.h"
#include "operators/framework/rs_operator_error.h"
#include "operators/framework/rs_schema.h"
#include "processing/algorithms/spectral_anomaly.h"
#include "processing/algorithms/primitives/dense_linalg.h"
#include "processing/algorithms/spectral_cem.h"
#include "processing/algorithms/spectral_detection.h"
#include "processing/algorithms/spectral_osp.h"
#include "processing/algorithms/spectral_resampling.h"
#include "processing/algorithms/spectral_tcimf.h"
#include "processing/gdal/gdal_dataset_wrapper.h"
#include "processing/gdal/gdal_multiband_block_stream.h"
#include "rs_spectral_reference_input.h"

#include <QString>

#include <gdal.h>

#include <cmath>
#include <limits>
#include <string>
#include <vector>

namespace sicnu::operators::rs {

using namespace params;

namespace {

/// Shared driver. @a kind selects the scoring kernel
/// ("mf", "ace", "cem", "tcimf" or "osp").
Json::Value runDetector( const std::string &kind, const Json::Value &params,
                         RSOperatorContext &context )
{
    const bool isCem = ( kind == "cem" );
    const bool isTcimf = ( kind == "tcimf" );
    const bool isOsp = ( kind == "osp" );
    const bool usesCorrelation = isCem || isTcimf; // second-moment background
    const bool usesInterference = isTcimf || isOsp;
    const std::string inputPath = requireString( params, "input" );
    const std::string outputPath = requireString( params, "output" );
    if ( !fileExists( inputPath ) )
        throw RSOperatorError( ErrorCode::FileNotFound, "Input raster not found: " + inputPath );

    // OSP has no background pass, so a background raster would be silently
    // ignored — refuse instead of letting the caller believe it was used.
    if ( isOsp && params.isMember( "background" ) && params["background"].isString() &&
         !params["background"].asString().empty() )
        throw RSOperatorError( ErrorCode::InvalidParameter,
                               "rs:osp_detection consumes no background statistics: the "
                               "undesired subspace comes from 'interference'; use "
                               "rs:tcimf_detection or rs:cem_detection with 'background' "
                               "for background-driven detection" );

    ensureGdalInit();

    GdalDatasetWrapper ds;
    if ( !ds.open( QString::fromStdString( inputPath ) ) )
        throw RSOperatorError( ErrorCode::GdalError, "Failed to open input raster: " + inputPath );

    const int width = ds.width();
    const int height = ds.height();
    const int bandCount = ds.bandCount();
    if ( bandCount < 2 )
        throw RSOperatorError( ErrorCode::InvalidInputData,
                               kind + " detection requires at least 2 bands, got " +
                                   std::to_string( bandCount ) );

    // Target spectrum via the shared seam: inline array, targetRef artifact
    // (table/library) or libraryPath — exactly one spectrum after resolution.
    std::vector<int> allBands( static_cast<size_t>( bandCount ) );
    for ( int b = 0; b < bandCount; ++b )
        allBands[static_cast<size_t>( b )] = b + 1;
    QString gridError;
    const RasterWavelengthGrid inputGrid = RasterWavelengthGrid::read( ds, allBands, &gridError );
    if ( !gridError.isEmpty() )
        throw RSOperatorError( ErrorCode::InvalidInputData, gridError.toStdString() );
    const ResolvedSpectralReference targetResolved = resolveSpectralReference(
        params, "target", "targetRef", ds, allBands, inputGrid );
    const float *target = targetResolved.single();
    if ( !target )
        throw RSOperatorError( ErrorCode::InvalidParameter,
                               "'target' must resolve to exactly one spectrum, got " +
                                   std::to_string( targetResolved.count ) );

    // Interference (undesired) signatures through the same seam. 'libraryPath'
    // stays reserved for the target: interference uses 'interference' /
    // 'interferenceRef' so a library-sourced target cannot silently double as
    // the interference matrix.
    ResolvedSpectralReference interferenceResolved;
    std::vector<std::vector<float>> interference;
    if ( usesInterference )
    {
        bool hasInterferenceSource =
            ( params.isMember( "interference" ) && params["interference"].isArray() &&
              !params["interference"].empty() ) ||
            ( params.isMember( "interferenceRef" ) && params["interferenceRef"].isString() &&
              !params["interferenceRef"].asString().empty() );
        if ( !hasInterferenceSource )
            throw RSOperatorError(
                ErrorCode::InvalidParameter,
                kind + " detection requires 'interference' (array of spectra) or "
                      "'interferenceRef' (spectral-table/library path); 'libraryPath' is "
                      "reserved for the target" );
        interferenceResolved = resolveSpectralReference(
            params, "interference", "interferenceRef", ds, allBands, inputGrid );
        if ( interferenceResolved.count < 1 )
            throw RSOperatorError( ErrorCode::InvalidParameter,
                                   "'interference' must resolve to at least one spectrum" );
        interference.reserve( static_cast<size_t>( interferenceResolved.count ) );
        for ( int c = 0; c < interferenceResolved.count; ++c )
        {
            const float *row = interferenceResolved.flat.data() +
                               static_cast<size_t>( c ) * interferenceResolved.width;
            interference.emplace_back( row, row + interferenceResolved.width );
        }
    }

    constexpr int kTile = 256;
    GdalMultibandBlockStream stream( ds, bandCount, kTile, kTile );
    const int totalTiles = stream.tileCount();
    const double perTile = totalTiles > 0 ? 1.0 / totalTiles : 0.0;

    // Declared-NoData predicate identical to the RX operator's (scene raster).
    std::vector<float> noDataPerBand( static_cast<size_t>( bandCount ), 0.0f );
    std::vector<uint8_t> hasNoDataPerBand( static_cast<size_t>( bandCount ), 0 );
    for ( int b = 0; b < bandCount; ++b )
    {
        bool hasNoData = false;
        const double nd = ds.bandNoDataValue( b + 1, &hasNoData );
        if ( hasNoData )
        {
            hasNoDataPerBand[static_cast<size_t>( b )] = 1;
            noDataPerBand[static_cast<size_t>( b )] = static_cast<float>( nd );
        }
    }

    // ---- Optional independent background raster (Spectral Intelligence 13.0,
    // WP-B). The detectors need only SPECTRAL statistics from the background,
    // so the raster must be spectrally compatible (same band count, wavelength
    // grid reconcilable onto the scene grid) but NOT spatially co-registered:
    // no shared CRS/size/grid is required. Per-pixel association is not
    // performed by any detector, so none is demanded.
    std::string backgroundPath = getString( params, "background", std::string() );
    bool hasBackground = false;
    bool backgroundResampled = false;
    bool backgroundPartial = false;
    bool backgroundGaussian = false;
    int backgroundBands = bandCount; ///< background raster band count (may differ)
    std::vector<float> backgroundCenters; ///< background grid centers (nm) when resampling
    GdalDatasetWrapper backgroundDs;
    std::vector<float> backgroundNoDataPerBand( static_cast<size_t>( bandCount ), 0.0f );
    std::vector<uint8_t> backgroundHasNoDataPerBand( static_cast<size_t>( bandCount ), 0 );
    if ( !isOsp && !backgroundPath.empty() )
    {
        if ( !fileExists( backgroundPath ) )
            throw RSOperatorError( ErrorCode::FileNotFound,
                                   "Background raster not found: " + backgroundPath );
        if ( !backgroundDs.open( QString::fromStdString( backgroundPath ) ) )
            throw RSOperatorError( ErrorCode::GdalError,
                                   "Failed to open background raster: " + backgroundPath );
        backgroundBands = backgroundDs.bandCount();
        std::vector<int> backgroundAllBands( static_cast<size_t>( backgroundBands ) );
        for ( int b = 0; b < backgroundBands; ++b )
            backgroundAllBands[static_cast<size_t>( b )] = b + 1;
        QString backgroundGridError;
        const RasterWavelengthGrid backgroundGrid =
            RasterWavelengthGrid::read( backgroundDs, backgroundAllBands, &backgroundGridError );
        if ( !backgroundGridError.isEmpty() )
            throw RSOperatorError( ErrorCode::InvalidInputData,
                                   backgroundGridError.toStdString() );

        if ( backgroundGrid.present && inputGrid.present )
        {
            // Both sides carry wavelength grids: the background spectra are
            // reconciled onto the scene grid, so the band counts may DIFFER
            // freely (a finer or coarser background spectral sampling is the
            // normal case). Gaussian SRF when both sides carry FWHM, linear
            // otherwise — the same rule as the reference seam.
            if ( backgroundGrid.grid.centersNm != inputGrid.grid.centersNm )
            {
                const float *dstFwhm =
                    inputGrid.grid.hasFwhm() ? inputGrid.grid.fwhmNm.data() : nullptr;
                SpectralResampling::CoverageReport coverage;
                if ( !SpectralResampling::analyzeResamplingCoverage(
                         backgroundGrid.grid.centersNm.data(), backgroundBands,
                         inputGrid.grid.centersNm.data(), dstFwhm, bandCount, &coverage ) )
                    throw RSOperatorError( ErrorCode::InvalidInputData,
                                           "background wavelength grid is not strictly increasing" );
                if ( coverage.none > 0 )
                    throw RSOperatorError(
                        ErrorCode::InvalidInputData,
                        "background raster wavelength coverage does not reach " +
                            std::to_string( coverage.none ) + " scene band(s): " +
                            std::to_string( inputGrid.grid.centersNm.front() ) + "-" +
                            std::to_string( inputGrid.grid.centersNm.back() ) +
                            " nm scene grid vs background " +
                            std::to_string( backgroundGrid.grid.centersNm.front() ) + "-" +
                            std::to_string( backgroundGrid.grid.centersNm.back() ) + " nm" );
                backgroundResampled = true;
                backgroundGaussian = inputGrid.grid.hasFwhm() && backgroundGrid.grid.hasFwhm();
                // CoverageReport.partial is a Gaussian edge-truncation count;
                // the linear kernel has no partial notion — only report
                // "partial" when the Gaussian path actually runs.
                backgroundPartial = backgroundGaussian && coverage.partial > 0;
                backgroundCenters = backgroundGrid.grid.centersNm;
            }
        }
        else if ( backgroundGrid.present && !inputGrid.present )
        {
            throw RSOperatorError(
                ErrorCode::InvalidInputData,
                "cannot reconcile the background raster: it carries WAVELENGTH metadata "
                "but the scene does not; either stamp the scene grid or drop the "
                "background grid so band-order interpretation applies" );
        }
        else if ( backgroundBands != bandCount )
        {
            // No reconciliation possible (at least one side lacks a grid):
            // band-order interpretation requires matching band counts.
            if ( backgroundBands < 2 )
                throw RSOperatorError(
                    ErrorCode::InvalidInputData,
                    "background raster has " + std::to_string( backgroundBands ) +
                        " band(s); a gridded multi-band background (wavelength "
                        "metadata on both sides) is required to reconcile onto the " +
                        std::to_string( bandCount ) + "-band scene, otherwise "
                        "band-order interpretation needs matching band counts" );
            throw RSOperatorError(
                ErrorCode::InvalidInputData,
                "background raster has " + std::to_string( backgroundBands ) +
                    " bands, the scene has " + std::to_string( bandCount ) +
                    "; without wavelength metadata on both sides the background is "
                    "interpreted in band order, which requires matching band counts" );
        }

        backgroundNoDataPerBand.assign( static_cast<size_t>( backgroundBands ), 0.0f );
        backgroundHasNoDataPerBand.assign( static_cast<size_t>( backgroundBands ), 0 );
        for ( int b = 0; b < backgroundBands; ++b )
        {
            bool hasNoData = false;
            const double nd = backgroundDs.bandNoDataValue( b + 1, &hasNoData );
            if ( hasNoData )
            {
                backgroundHasNoDataPerBand[static_cast<size_t>( b )] = 1;
                backgroundNoDataPerBand[static_cast<size_t>( b )] = static_cast<float>( nd );
            }
        }
        hasBackground = true;
    }

    double loading = 0.0;
    if ( usesCorrelation )
    {
        loading = getDouble( params, "loading", 0.0 );
        if ( !std::isfinite( loading ) || loading < 0.0 )
            throw RSOperatorError( ErrorCode::InvalidParameter,
                                   "'loading' must be a finite value >= 0, got " +
                                       std::to_string( loading ) );
    }

    SpectralAnomaly::BackgroundStats stats;
    size_t backgroundSamples = 0;
    int tilesSeen = 0;
    std::vector<double> invCov;
    std::vector<double> correlation;
    double backgroundCondition = -1.0;
    if ( !isOsp )
    {
        // Background statistics source: the independent background raster when
        // given, otherwise the scene itself. The pass order and accumulators
        // are identical on both paths — only the pixels differ.
        GdalMultibandBlockStream backgroundStream( hasBackground ? backgroundDs : ds,
                                                   hasBackground ? backgroundBands : bandCount,
                                                   kTile, kTile );
        const int backgroundTotalTiles = backgroundStream.tileCount();
        const double backgroundPerTile =
            backgroundTotalTiles > 0 ? 1.0 / backgroundTotalTiles : 0.0;
        // When the background is resampled, the tile buffer is pre-validated
        // (invalid pixels are NaN-filled by resampleTile), so the accumulators
        // must not re-apply the background NoData sentinel: a resampled value
        // could coincidentally equal the sentinel and be excluded wrongly.
        const bool bgPreValidated = hasBackground && backgroundResampled;
        const float *bgNoData =
            bgPreValidated ? nullptr
                           : ( hasBackground ? backgroundNoDataPerBand.data()
                                             : noDataPerBand.data() );
        const uint8_t *bgHasNoData =
            bgPreValidated ? nullptr
                           : ( hasBackground ? backgroundHasNoDataPerBand.data()
                                             : hasNoDataPerBand.data() );
        // Resampled-tile scratch (only touched when the grids differ).
        std::vector<float> resampledTile;
        const float kNaNf = std::numeric_limits<float>::quiet_NaN();

        // Resamples one background tile onto the scene grid, NaN-filling pixels
        // that are invalid under the background NoData predicate or whose
        // resampling fails. Invalid pixels are excluded from the statistics by
        // the non-finite predicate, never scored as if valid.
        auto resampleTile = [&]( const GdalMultibandBlockStream::Tile &tile,
                                 const float *bip ) -> const float * {
            if ( !backgroundResampled )
                return bip;
            const size_t pixels = static_cast<size_t>( tile.width ) * tile.height;
            resampledTile.assign( pixels * bandCount, kNaNf );
            for ( size_t p = 0; p < pixels; ++p )
            {
                const float *x = bip + p * backgroundBands;
                bool pixelValid = true;
                for ( int b = 0; b < backgroundBands; ++b )
                {
                    const float v = x[b];
                    const bool checkNd =
                        backgroundHasNoDataPerBand[static_cast<size_t>( b )] != 0;
                    if ( !std::isfinite( v ) ||
                         ( checkNd &&
                           v == backgroundNoDataPerBand[static_cast<size_t>( b )] ) )
                    {
                        pixelValid = false;
                        break;
                    }
                }
                if ( !pixelValid )
                    continue;
                float *dst = resampledTile.data() + p * bandCount;
                const bool ok =
                    backgroundGaussian
                        ? SpectralResampling::resampleSpectrumGaussian(
                              x, backgroundCenters.data(), backgroundBands,
                              inputGrid.grid.centersNm.data(),
                              inputGrid.grid.fwhmNm.data(), bandCount, dst )
                        : SpectralResampling::resampleSpectrum(
                              x, backgroundCenters.data(), backgroundBands,
                              inputGrid.grid.centersNm.data(), bandCount, dst );
                if ( !ok )
                    continue; // stays NaN → excluded by the predicate
                for ( int b = 0; b < bandCount; ++b )
                    if ( !std::isfinite( dst[b] ) )
                    {
                        for ( int b2 = 0; b2 < bandCount; ++b2 )
                            dst[b2] = kNaNf;
                        break;
                    }
            }
            return resampledTile.data();
        };

        auto forEachBackgroundTile = [&]( auto &&fn ) {
            return backgroundStream.forEach(
                [&]( const GdalMultibandBlockStream::Tile &tile, const float *bip ) {
                    return fn( tile, resampleTile( tile, bip ) );
                } );
        };

        // #1183: the estimator only needs O(bands) samples; full-scene
        // accumulation is O(pixels × bands²). Cap the background sample budget
        // well above the minimum floor so the covariance stays stable without
        // streaming every pixel of a 5k×5k×330 scene.
        const int minSamplesFloor = SpectralCem::minSamplesRequired( bandCount, loading > 0.0 );
        const size_t sampleBudget = static_cast<size_t>(
            std::max( minSamplesFloor * 16, bandCount * 64 ) );

        if ( usesCorrelation )
        {
            // CEM/TCIMF background: one second-moment pass over the raw spectra.
            SpectralCem::CorrelationStats cemStats;
            bool budgetReached = false;
            if ( !forEachBackgroundTile(
                     [&]( const GdalMultibandBlockStream::Tile &tile, const float *bip ) {
                         context.throwIfCancelled();
                         if ( cemStats.count >= sampleBudget )
                         {
                             budgetReached = true;
                             return false;
                         }
                         SpectralCem::accumulateCorrelation(
                             bip, static_cast<size_t>( tile.width ) * tile.height, bandCount,
                             &cemStats, true, bgNoData, bgHasNoData );
                         context.reportProgress( ( ++tilesSeen ) * backgroundPerTile * 0.5,
                                                 "Background correlation" );
                         return true;
                     } ) && !budgetReached )
                throw RSOperatorError( ErrorCode::GdalError,
                                       "Failed to stream background tiles (correlation pass)" );
            if ( cemStats.count == 0 )
                throw RSOperatorError( ErrorCode::InvalidInputData, "No valid pixels found" );
            const int minSamples = SpectralCem::minSamplesRequired( bandCount, loading > 0.0 );
            if ( cemStats.count < static_cast<size_t>( minSamples ) )
                throw RSOperatorError(
                    ErrorCode::InvalidInputData,
                    kind + " background is under-sampled: " + std::to_string( cemStats.count ) +
                        " valid pixels for " + std::to_string( bandCount ) + " bands (minimum " +
                        std::to_string( minSamples ) +
                        "; enable 'loading' to use the regularized floor)" );
            SpectralCem::finalizeCorrelation( &cemStats );
            backgroundSamples = cemStats.count;
            correlation = std::move( cemStats.correlation );
            context.throwIfCancelled();
            backgroundCondition = sicnu::primitives::conditionNumber( correlation, bandCount );
        }
        else
        {
            bool meanBudgetReached = false;
            if ( !forEachBackgroundTile(
                     [&]( const GdalMultibandBlockStream::Tile &tile, const float *bip ) {
                         context.throwIfCancelled();
                         if ( stats.count >= sampleBudget )
                         {
                             meanBudgetReached = true;
                             return false;
                         }
                         SpectralAnomaly::accumulateMean(
                             bip, static_cast<size_t>( tile.width ) * tile.height, bandCount,
                             &stats, true, bgNoData, bgHasNoData );
                         context.reportProgress( ( ++tilesSeen ) * backgroundPerTile * 0.33,
                                                 "Background mean" );
                         return true;
                     } ) && !meanBudgetReached )
                throw RSOperatorError( ErrorCode::GdalError,
                                       "Failed to stream background tiles (mean pass)" );
            if ( stats.count == 0 )
                throw RSOperatorError( ErrorCode::InvalidInputData, "No valid pixels found" );
            SpectralAnomaly::finalizeMean( &stats );
            context.throwIfCancelled();

            tilesSeen = 0;
            // accumulateCovariance resets stats.count on first call — budget
            // against the post-accumulate count, not the mean-pass count.
            bool covBudgetReached = false;
            if ( !forEachBackgroundTile(
                     [&]( const GdalMultibandBlockStream::Tile &tile, const float *bip ) {
                         context.throwIfCancelled();
                         SpectralAnomaly::accumulateCovariance(
                             bip, static_cast<size_t>( tile.width ) * tile.height, bandCount,
                             &stats, true, bgNoData, bgHasNoData );
                         context.reportProgress( 0.33 + ( ++tilesSeen ) * backgroundPerTile * 0.33,
                                                 "Background covariance" );
                         if ( stats.count >= sampleBudget )
                         {
                             covBudgetReached = true;
                             return false;
                         }
                         return true;
                     } ) && !covBudgetReached )
                throw RSOperatorError( ErrorCode::GdalError,
                                       "Failed to stream background tiles (covariance pass)" );
            SpectralAnomaly::finalizeCovariance( &stats );
            context.throwIfCancelled();

            // Minimum-sample floor (the CEM/TCIMF branch above already has
            // one): a handful of spectra gives a near-singular covariance that
            // ridge inversion still "inverts", producing finite but
            // meaningless detection scores (#2159).
            const int anomalyMinSamples =
                SpectralCem::minSamplesRequired( bandCount, loading > 0.0 );
            if ( stats.count < static_cast<size_t>( anomalyMinSamples ) )
                throw RSOperatorError(
                    ErrorCode::InvalidInputData,
                    kind + " background is under-sampled: " +
                        std::to_string( stats.count ) + " valid pixels for " +
                        std::to_string( bandCount ) + " bands (minimum " +
                        std::to_string( anomalyMinSamples ) +
                        "; enable 'loading' to use the regularized floor)" );

            if ( !SpectralAnomaly::invertCovariance( stats.covariance, bandCount, &invCov ) )
                throw RSOperatorError( ErrorCode::ComputationError,
                                       "Background covariance is singular" );
            backgroundSamples = stats.count;
            backgroundCondition = sicnu::primitives::conditionNumber( stats.covariance, bandCount );
        }
    }

    std::vector<double> scratch( static_cast<size_t>( bandCount ), 0.0 );
    SpectralDetection::TargetModel model;
    SpectralCem::Filter cemFilter;
    SpectralTcimf::Filter tcimfFilter;
    SpectralOsp::Filter ospFilter;
    double interferenceCondition = -1.0;
    double projectedTargetNormFraction = -1.0;
    QString buildError;
    if ( isOsp )
    {
        if ( !SpectralOsp::buildFilter( target, bandCount, interference, &ospFilter, &buildError,
                                        &interferenceCondition, &projectedTargetNormFraction ) )
            throw RSOperatorError( ErrorCode::InvalidInputData,
                                   "OSP filter is degenerate: " + buildError.toStdString() );
    }
    else if ( isTcimf )
    {
        if ( !SpectralTcimf::buildFilter( target, bandCount, interference, correlation, loading,
                                          &tcimfFilter, &buildError, &interferenceCondition ) )
            throw RSOperatorError( ErrorCode::InvalidInputData,
                                   "TCIMF filter is degenerate: " + buildError.toStdString() );
    }
    else if ( isCem )
    {
        if ( !SpectralCem::buildFilter( target, bandCount, correlation, loading, &cemFilter ) )
            throw RSOperatorError( ErrorCode::InvalidInputData,
                                   "Target spectrum is degenerate against the background "
                                   "correlation (non-finite values or zero constraint denominator)" );
    }
    else
    {
        if ( !SpectralDetection::buildTargetModel( target, bandCount, stats.mean, invCov, &model ) )
            throw RSOperatorError( ErrorCode::InvalidInputData,
                                   "Target spectrum is degenerate against the background "
                                   "(non-finite values or zero whitened norm)" );
    }

    GdalStreamingOutput out( QString::fromStdString( outputPath ), width, height, 1, GDT_Float32,
                             ds.geoTransform(), ds.projection() );
    if ( !out.isOpen() )
        throw RSOperatorError( ErrorCode::FileNotWritable, "Failed to create output raster: " + outputPath );
    out.setNoDataValue( std::numeric_limits<float>::quiet_NaN() );

    std::vector<float> tileScores;
    tilesSeen = 0;
    const double scoreStart = isOsp ? 0.0 : ( usesCorrelation ? 0.5 : 0.66 );
    const double scoreSpan = isOsp ? 1.0 : ( usesCorrelation ? 0.5 : 0.34 );
    if ( !stream.forEach( [&]( const GdalMultibandBlockStream::Tile &tile, const float *bip ) {
            context.throwIfCancelled();
            const size_t tilePixels = static_cast<size_t>( tile.width ) * tile.height;
            tileScores.assign( tilePixels, 0.0f );
            for ( size_t p = 0; p < tilePixels; ++p )
            {
                // #1150: invalid pixels (non-finite or matching a declared
                // band NoData) propagate to the output as NaN — the raster's
                // NoData — exactly like rs:rx_anomaly. A finite sentinel
                // (e.g. −9999) otherwise scores as an extreme finite outlier
                // that poisons min/max and downstream thresholds.
                const float *x = bip + p * bandCount;
                bool valid = true;
                for ( int b = 0; b < bandCount; ++b )
                {
                    if ( !std::isfinite( x[b] )
                         || ( hasNoDataPerBand[static_cast<size_t>( b )]
                              && x[b] == noDataPerBand[static_cast<size_t>( b )] ) )
                    {
                        valid = false;
                        break;
                    }
                }
                if ( !valid )
                {
                    tileScores[p] = std::numeric_limits<float>::quiet_NaN();
                    continue;
                }
                tileScores[p] =
                    isOsp ? SpectralOsp::ospScore( x, ospFilter, bandCount, &scratch )
                    : isTcimf ? SpectralTcimf::tcimfScore( x, tcimfFilter, bandCount, &scratch )
                    : isCem ? SpectralCem::cemScore( x, cemFilter, bandCount, &scratch )
                    : ( kind == "mf" ) ? SpectralDetection::matchedFilterScore( x, model, stats.mean, bandCount, &scratch )
                                       : SpectralDetection::aceScore( x, model, stats.mean, invCov, bandCount, &scratch );
            }
            if ( !out.writeTile( 1, tile, tileScores.data() ) )
                return false;
            context.reportProgress( scoreStart + ( ++tilesSeen ) * perTile * scoreSpan, "Scoring" );
            return true;
        } ) )
    {
        out.abandon();
        throw RSOperatorError( ErrorCode::GdalError, "Failed to stream/score tiles" );
    }

    QString closeError;
    if ( !out.closeWithError( &closeError ) )
        throw RSOperatorError( ErrorCode::GdalError, "Failed to finalize output: " + closeError.toStdString() );

    Json::Value result( Json::objectValue );
    result["output"] = outputPath;
    result["detector"] = kind;
    result["bandCount"] = bandCount;
    result["width"] = width;
    result["height"] = height;
    if ( !isOsp )
    {
        result["backgroundSamples"] = static_cast<Json::UInt64>( backgroundSamples );
        if ( backgroundCondition >= 0.0 )
            result["backgroundCondition"] = backgroundCondition;
        result["backgroundSource"] =
            hasBackground ? backgroundPath : std::string( "scene" );
        if ( hasBackground && backgroundResampled )
        {
            result["backgroundResampled"] = true;
            result["backgroundCoverage"] =
                backgroundPartial ? std::string( "partial" ) : std::string( "full" );
        }
    }
    if ( usesCorrelation )
        result["loading"] = loading;
    if ( usesInterference )
    {
        result["interferenceCount"] = static_cast<Json::UInt64>( interference.size() );
        if ( interferenceCondition >= 0.0 )
            result["interferenceCondition"] = interferenceCondition;
        if ( projectedTargetNormFraction >= 0.0 )
            result["projectedTargetNormFraction"] = projectedTargetNormFraction;
        result["interferenceSource"] = interferenceResolved.sourceDescription.toStdString();
        if ( interferenceResolved.resampled )
            result["interferenceResampled"] = true;
        if ( !interferenceResolved.license.isEmpty() )
            result["interferenceLicense"] = interferenceResolved.license.toStdString();
    }
    result["targetSource"] = targetResolved.sourceDescription.toStdString();
    if ( targetResolved.resampled )
        result["targetResampled"] = true;
    if ( !targetResolved.license.isEmpty() )
        result["targetLicense"] = targetResolved.license.toStdString();
    context.reportProgress( 1.0, kind + " detection complete" );
    return result;
}

Json::Value detectorSchema( const std::string &displayName, const std::string &description,
                            bool withLoading = false, bool withInterference = false,
                            bool withBackground = false )
{
    using namespace schema;
    Json::Value props( Json::objectValue );
    props["input"] = makeRasterParam( "input", "Input multi-band raster" );
    props["output"] = makeOutputParam( "output", "Single-band detection score raster", "tif" );
    if ( withBackground )
    {
        props["background"] =
            makeRasterParam( "background",
                            "Optional independent background raster for the background "
                            "statistics (same band count; a differing wavelength grid is "
                            "resampled onto the scene grid — no spatial co-registration "
                            "required)",
                            false );
    }
    const Json::Value referenceProps = referenceInputSchemaProps(
        "target", "targetRef", "Target spectrum (one value per input band, same order)" );
    for ( const auto &key : referenceProps.getMemberNames() )
        props[key] = referenceProps[key];
    if ( withLoading )
    {
        Json::Value loading( Json::objectValue );
        loading["type"] = "number";
        loading["minimum"] = 0.0;
        loading["default"] = 0.0;
        loading["description"] =
            "Scaled diagonal loading alpha in R + alpha*(tr(R)/B)*I; enables the "
            "reduced min-sample floor (B+1 instead of 2B+2).";
        props["loading"] = loading;
    }
    if ( withInterference )
    {
        const Json::Value interferenceProps = referenceInputSchemaProps(
            "interference", "interferenceRef",
            "Undesired signatures (array of spectra, one value per input band each; the "
            "first element disambiguates a single flat spectrum)" );
        for ( const auto &key : interferenceProps.getMemberNames() )
        {
            // 'libraryPath'/'libraryMaterials' stay reserved for the target;
            // only the inline and artifact keys are offered for interference.
            if ( key == "libraryPath" || key == "libraryMaterials" )
                continue;
            props[key] = interferenceProps[key];
        }
    }

    Json::Value outputs( Json::objectValue );
    outputs["output"] = makeRasterParam( "output", "Output raster path" );

    Json::Value root = makeRootSchema( displayName, description, props, outputs );
    // #2771: target/interference must NOT be schema-required — the runtime
    // resolveSpectralReference() accepts three mutually exclusive sources
    // (inline, artifact ref, library) and already throws a typed error when
    // none resolve. Requiring the inline spelling here made every legal
    // reference-only call fail dispatcher validation before run().
    std::vector<std::string> required { "input", "output" };
    root["required"] = makeRequired( required );
    return root;
}

Json::Value detectorEstimate()
{
    Json::Value est( Json::objectValue );
    est["tileWidth"] = 256;
    est["tileHeight"] = 256;
    const double tileBytes = 256.0 * 256.0 * 30.0 * sizeof( float );
    const double stateBytes = 30.0 * 30.0 * sizeof( double );
    est["estimatedRamBytes"] = static_cast<Json::UInt64>( tileBytes + stateBytes );
    return est;
}

} // namespace

Json::Value RsMatchedFilterOperator::schema() const
{
    return detectorSchema( displayName(), description(), false, false, true );
}
Json::Value RsMatchedFilterOperator::metadata() const
{
    Json::Value meta( Json::objectValue );
    meta["group"] = group();
    meta["displayName"] = displayName();
    meta["description"] = description();
    meta["tags"].append( "spectral" );
    meta["tags"].append( "detection" );
    meta["tags"].append( "target" );
    meta["task"] = "target-detection";
    meta["notes"] = "Three-pass streaming detection (background mean, covariance, "
                    "score) over the same valid-pixel predicate as rs:rx_anomaly; "
                    "bit-exact grade. Signed scores: threshold downstream.";
    meta["gpu"] = false;
    meta["purpose"] = "Detect pixels spectrally similar to a supplied target spectrum.";
    meta["prerequisites"].append( "'target' must have one finite value per input band." );
    meta["workflowHints"].append( "Chain rs:threshold_raster to binarize scores; combine with rs:rx_anomaly when no target is known." );
    meta["limitations"].append( "Background statistics come from the input scene by default; "
                                "'background' accepts an independent background raster (spectral "
                                "statistics only — no spatial co-registration required)." );
    return meta;
}
Json::Value RsMatchedFilterOperator::executionEstimate() const
{
    return detectorEstimate();
}
Json::Value RsMatchedFilterOperator::run( const Json::Value &params, RSOperatorContext &context )
{
    return runDetector( "mf", params, context );
}

Json::Value RsAceOperator::schema() const
{
    return detectorSchema( displayName(), description(), false, false, true );
}
Json::Value RsAceOperator::metadata() const
{
    Json::Value meta( Json::objectValue );
    meta["group"] = group();
    meta["displayName"] = displayName();
    meta["description"] = description();
    meta["tags"].append( "spectral" );
    meta["tags"].append( "detection" );
    meta["tags"].append( "target" );
    meta["task"] = "target-detection";
    meta["notes"] = "Three-pass streaming detection sharing the matched filter's "
                    "background pipeline; scores in [0,1] (1 = whitened spectrum "
                    "parallel to the target); bit-exact grade.";
    meta["gpu"] = false;
    meta["purpose"] = "Target detection with a normalized, scale-free score." ;
    meta["prerequisites"].append( "'target' must have one finite value per input band." );
    meta["workflowHints"].append( "ACE is brightness-invariant; prefer rs:matched_filter when absolute contrast matters." );
    meta["limitations"].append( "Pixels with degenerate whitened norm (no variance along any direction) score NaN." );
    return meta;
}
Json::Value RsAceOperator::executionEstimate() const
{
    return detectorEstimate();
}
Json::Value RsAceOperator::run( const Json::Value &params, RSOperatorContext &context )
{
    return runDetector( "ace", params, context );
}

Json::Value RsCemOperator::schema() const
{
    return detectorSchema( displayName(), description(), true, false, true );
}
Json::Value RsCemOperator::metadata() const
{
    Json::Value meta( Json::objectValue );
    meta["group"] = group();
    meta["displayName"] = displayName();
    meta["description"] = description();
    meta["tags"].append( "spectral" );
    meta["tags"].append( "detection" );
    meta["tags"].append( "target" );
    meta["task"] = "target-detection";
    meta["notes"] = "Two-pass streaming CEM (background correlation, score) over the "
                    "shared valid-pixel predicate; scores are signed with the target "
                    "scoring exactly 1 (distortionless constraint); bit-exact grade.";
    meta["gpu"] = false;
    meta["purpose"] = "Target detection tolerant of multiplicative brightness scaling; "
                      "complements the signed matched filter and the squared ACE.";
    meta["prerequisites"].append( "'target' must have one finite value per input band." );
    meta["prerequisites"].append( "At least 2*B+2 valid background pixels (B+1 when "
                                  "'loading' > 0) — under-sampled scenes are refused." );
    meta["workflowHints"].append( "Chain rs:threshold_raster to binarize scores; prefer "
                                  "rs:ace for a bounded [0,1] score." );
    meta["limitations"].append( "Background statistics come from the input scene by default; "
                                "'background' accepts an independent background raster (spectral "
                                "statistics only — no spatial co-registration required)." );
    return meta;
}
Json::Value RsCemOperator::executionEstimate() const
{
    return detectorEstimate();
}
Json::Value RsCemOperator::run( const Json::Value &params, RSOperatorContext &context )
{
    return runDetector( "cem", params, context );
}

Json::Value RsTcimfOperator::schema() const
{
    return detectorSchema( displayName(), description(), true, true, true );
}
Json::Value RsTcimfOperator::metadata() const
{
    Json::Value meta( Json::objectValue );
    meta["group"] = group();
    meta["displayName"] = displayName();
    meta["description"] = description();
    meta["tags"].append( "spectral" );
    meta["tags"].append( "detection" );
    meta["tags"].append( "target" );
    meta["task"] = "target-detection";
    meta["notes"] = "Two-pass streaming TCIMF (background correlation, score) over the "
                    "shared valid-pixel predicate: the CEM filter with exact null "
                    "constraints on the interference signatures (target scores 1, "
                    "interference scores 0); bit-exact grade.";
    meta["gpu"] = false;
    meta["purpose"] = "Target detection with known undesired signatures suppressed: "
                      "the constrained companion of CEM.";
    meta["prerequisites"].append( "'target' must have one finite value per input band." );
    meta["prerequisites"].append( "At least 2*B+2 valid background pixels (B+1 when "
                                  "'loading' > 0) — under-sampled scenes are refused." );
    meta["prerequisites"].append( "'interference' (or 'interferenceRef') must resolve to "
                                  "at least one finite, non-zero spectrum per input band." );
    meta["workflowHints"].append( "Feed rs:endmember_extraction or library materials of "
                                  "the undesired classes as interference; when no "
                                  "interference is needed, use rs:cem_detection instead." );
    meta["limitations"].append( "Background statistics come from the input scene by default; "
                                "'background' accepts an independent background raster (spectral "
                                "statistics only — no spatial co-registration required)." );
    meta["limitations"].append( "Interference spectra must be linearly independent under "
                                "the background metric; a target inside the interference "
                                "span is refused." );
    return meta;
}
Json::Value RsTcimfOperator::executionEstimate() const
{
    return detectorEstimate();
}
Json::Value RsTcimfOperator::run( const Json::Value &params, RSOperatorContext &context )
{
    return runDetector( "tcimf", params, context );
}

Json::Value RsOspOperator::schema() const
{
    return detectorSchema( displayName(), description(), false, true );
}
Json::Value RsOspOperator::metadata() const
{
    Json::Value meta( Json::objectValue );
    meta["group"] = group();
    meta["displayName"] = displayName();
    meta["description"] = description();
    meta["tags"].append( "spectral" );
    meta["tags"].append( "detection" );
    meta["tags"].append( "target" );
    meta["task"] = "target-detection";
    meta["notes"] = "Single-pass streaming OSP: orthogonal projection of the target "
                    "onto the complement of the undesired signature subspace; every "
                    "interference signature scores exactly 0; bit-exact grade.";
    meta["gpu"] = false;
    meta["purpose"] = "Target detection when the undesired subspace is known: unlike "
                      "the covariance-based detectors, OSP needs no background pass.";
    meta["prerequisites"].append( "'target' must have one finite value per input band." );
    meta["prerequisites"].append( "'interference' (or 'interferenceRef') must resolve to "
                                  "at least one finite, non-zero spectrum per input band, "
                                  "linearly independent of the others." );
    meta["workflowHints"].append( "Scores are signed and scale with the target "
                                  "magnitude (OSP is not brightness-invariant); chain "
                                  "rs:threshold_raster to binarize." );
    meta["limitations"].append( "A target that lies (numerically) inside the undesired "
                                "subspace is refused — no filter can suppress the "
                                "interference and keep the target at the same time." );
    return meta;
}
Json::Value RsOspOperator::executionEstimate() const
{
    return detectorEstimate();
}
Json::Value RsOspOperator::run( const Json::Value &params, RSOperatorContext &context )
{
    return runDetector( "osp", params, context );
}

} // namespace sicnu::operators::rs
